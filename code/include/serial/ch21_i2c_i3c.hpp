#pragma once
// ---------------------------------------------------------------------------
//  I2C, SMBus, and I3C: open-drain physics, arbitration, and address assignment.
//
//  The chapter's core invariant is an inequality. An open-drain bus has no
//  active high driver, so the high level is an RC rise through the pull-up:
//
//      t_r = 0.8473 * R_pull * C_bus
//
//  A resistor is legal only when it is strong enough to sink the rated low
//  current and weak enough to charge the bus inside the mode's rise-time
//  limit. When the two bounds cross, no resistor exists and the bus must be
//  slowed down, buffered, or split. The header computes that window in integer
//  arithmetic, models the wired-AND arbitration that lets several masters share
//  the two wires, adds the SMBus 35 ms transaction budget and CRC-8 packet
//  error code, and keeps a fixed-capacity I3C dynamic-address table with one
//  pending in-band interrupt.
//
//  MISRA C++:2023 intent: explicit-width scalars, explicit narrowing casts, no
//  dynamic storage, no exception, no RTTI, no bit-field, no magic number
//  without a name. Every fallible step returns Expected<T, I2cError>; no step
//  sets a global and no error shares a value with a valid result.
// ---------------------------------------------------------------------------

#include <array>

#include "embedded/expected.hpp"
#include "embedded/types.hpp"
#include "serial/serial_types.hpp"

namespace embedded::hal::serial {

// ---------------------------------------------------------------------------
//  Error vocabulary
// ---------------------------------------------------------------------------

// The reason an I2C/SMBus/I3C request was refused, ordered by the stage that
// refused it: the resistor window first, then the wire, then the target.
enum class I2cError : u8 {
  none = 0,
  pullup_low = 1,
  pullup_high = 2,
  rise_time = 3,
  arbitration_lost = 4,
  timeout = 5,
  nack = 6,
};

// ---------------------------------------------------------------------------
//  Open-drain rise time and the pull-up window
// ---------------------------------------------------------------------------

// 0.8473 = ln(0.7 / 0.3), the fraction of an RC constant between the 0.3 V_CC
// and 0.7 V_CC thresholds of the I2C specification. The coefficient is kept as
// an integer numerator over 10^7 so that ohm * picofarad converts to
// nanoseconds without a floating-point type:
//
//     t_r[ns] = 8473 * R[ohm] * C[pF] / 10^7
inline constexpr u32 kI2cRiseCoefficient = 8473u;
inline constexpr u32 kI2cRiseScale = 10'000'000u;

// The reference DC point of the standard-mode and fast-mode specification:
// a 3 mA sink at 0.4 V. A part that is rated differently supplies its own pair
// through the five-argument overload.
inline constexpr u32 kI2cDefaultSinkMa = 3u;
inline constexpr u32 kI2cDefaultVolMv = 400u;

// Rise-time limits of the three bus modes at the standard's worst-case levels.
inline constexpr u32 kI2cStandardModeRiseNs = 1000u;
inline constexpr u32 kI2cFastModeRiseNs = 300u;
inline constexpr u32 kI2cFastModePlusRiseNs = 120u;

// Usable 7-bit addresses. 0x00-0x07 and 0x78-0x7F are reserved by the
// specification for general call, CBUS, 10-bit prefixes, and future use.
inline constexpr u8 kI2cAddressMin = 0x08u;
inline constexpr u8 kI2cAddressMax = 0x77u;

// SMBus measures the whole transaction from START to STOP; the upper bound of
// the specified 25-35 ms window is the master's defence.
inline constexpr u32 kSmbusTimeoutUs = 35'000u;
inline constexpr u32 kSmbusTimeoutMinUs = 25'000u;

// The RC rise time of the bus, rounded up so that any excess over the limit is
// visible in an integer comparison. A zero input yields zero, which the window
// builder rejects as a degenerate budget.
[[nodiscard]] constexpr u32 rise_time_ns(u32 r_ohm, u32 c_bus_pf) noexcept {
  if (r_ohm == 0u || c_bus_pf == 0u) {
    return 0u;
  }
  const u64 product = static_cast<u64>(kI2cRiseCoefficient) *
                      static_cast<u64>(r_ohm) * static_cast<u64>(c_bus_pf);
  const u64 scaled = product + static_cast<u64>(kI2cRiseScale) - 1ull;
  return static_cast<u32>(scaled / static_cast<u64>(kI2cRiseScale));
}

// E24 mantissas, the resistor series that every 1 percent part belongs to.
// A value is mantissa * 10^k; the decade loop below covers 1 ohm to 10 Mohm.
inline constexpr std::array<u16, 24> kI2cE24Mantissas{
    10u, 11u, 12u, 13u, 15u, 16u, 18u, 20u, 22u, 24u, 27u, 30u,
    33u, 36u, 39u, 43u, 47u, 51u, 56u, 62u, 68u, 75u, 82u, 91u};

// The result of sizing a pull-up. `r_min_ohm` is the DC lower bound and
// `r_max_ohm` the RC upper bound; a legal resistor lies in the closed interval.
// When the bounds cross, `reason` explains which physical budget failed:
// `rise_time` when the RC bound fell below the DC bound (too much capacitance
// for the mode), `pullup_low` when the supply or the sink rating cannot
// guarantee V_OL at all.
struct I2cPullupWindow {
  u32 c_bus_pf{0};
  u32 t_r_limit_ns{0};
  u32 v_cc_mv{0};
  u32 i_ol_ma{0};
  u32 v_ol_mv{0};
  u32 r_min_ohm{0};
  u32 r_max_ohm{0};
  I2cError reason{I2cError::none};

  [[nodiscard]] constexpr bool valid() const noexcept {
    return reason == I2cError::none && r_min_ohm <= r_max_ohm;
  }

  [[nodiscard]] constexpr bool contains(u32 r_ohm) const noexcept {
    return valid() && r_ohm >= r_min_ohm && r_ohm <= r_max_ohm;
  }

  // The largest E24 value inside the window, so the sink current stays at its
  // lowest legal value while the rise time still meets the limit. Zero means
  // no E24 part fits, which can happen when the window is narrower than a step.
  [[nodiscard]] constexpr u32 e24_choice() const noexcept {
    if (!valid()) {
      return 0u;
    }
    u32 best = 0u;
    u32 decade = 1u;
    for (u8 step = 0u; step < 8u; ++step) {
      for (const u16 mantissa : kI2cE24Mantissas) {
        const u32 value = static_cast<u32>(mantissa) * decade;
        if (value >= r_min_ohm && value <= r_max_ohm && value > best) {
          best = value;
        }
      }
      decade *= 10u;
    }
    return best;
  }
};

// Build the window from the bus capacitance, the rise-time limit of the mode,
// and the supply. R_min is rounded up and R_max down, so the integer interval
// is conservative: a resistor that passes the integer test also passes the
// real-valued one.
[[nodiscard]] constexpr I2cPullupWindow
pullup_window(u32 c_bus_pf, u32 t_r_ns, u32 v_cc_mv,
              u32 i_ol_ma, u32 v_ol_mv) noexcept {
  I2cPullupWindow window{};
  window.c_bus_pf = c_bus_pf;
  window.t_r_limit_ns = t_r_ns;
  window.v_cc_mv = v_cc_mv;
  window.i_ol_ma = i_ol_ma;
  window.v_ol_mv = v_ol_mv;

  if (c_bus_pf == 0u || t_r_ns == 0u) {
    window.reason = I2cError::rise_time;
    return window;
  }
  if (v_cc_mv <= v_ol_mv || i_ol_ma == 0u) {
    window.reason = I2cError::pullup_low;
    return window;
  }

  const u32 delta_mv = v_cc_mv - v_ol_mv;
  window.r_min_ohm = (delta_mv + i_ol_ma - 1u) / i_ol_ma;
  const u64 numerator = static_cast<u64>(t_r_ns) *
                        static_cast<u64>(kI2cRiseScale);
  const u64 denominator = static_cast<u64>(kI2cRiseCoefficient) *
                          static_cast<u64>(c_bus_pf);
  window.r_max_ohm = static_cast<u32>(numerator / denominator);

  if (window.r_max_ohm < window.r_min_ohm) {
    window.reason = I2cError::rise_time;
  }
  return window;
}

// The three-argument form uses the specification's 3 mA / 0.4 V DC point.
[[nodiscard]] constexpr I2cPullupWindow
pullup_window(u32 c_bus_pf, u32 t_r_ns, u32 v_cc_mv) noexcept {
  return pullup_window(c_bus_pf, t_r_ns, v_cc_mv, kI2cDefaultSinkMa,
                       kI2cDefaultVolMv);
}

// Judge an installed resistor against a window. A window that is already
// invalid returns its own reason: no resistor can repair a capacitance that
// puts R_max below R_min.
[[nodiscard]] constexpr I2cError
check_pullup(const I2cPullupWindow& window, u32 r_ohm) noexcept {
  if (!window.valid()) {
    return window.reason;
  }
  if (r_ohm < window.r_min_ohm) {
    return I2cError::pullup_low;
  }
  if (r_ohm > window.r_max_ohm) {
    return I2cError::pullup_high;
  }
  return I2cError::none;
}

// ---------------------------------------------------------------------------
//  SMBus packet error code
// ---------------------------------------------------------------------------

// CRC-8 with the SMBus polynomial x^8 + x^2 + x + 1 (0x07), initial value 0,
// no reflection, no final XOR. The check vector "123456789" is 0xF4.
inline constexpr u8 kSmbusCrcPolynomial = 0x07u;
inline constexpr u8 kBitsPerByte = 8u;

[[nodiscard]] constexpr u8 smbus_crc8(u8 crc, u8 byte) noexcept {
  crc = static_cast<u8>(crc ^ byte);
  for (u8 index = 0u; index < kBitsPerByte; ++index) {
    const bool top_bit = (crc & 0x80u) != 0u;
    crc = static_cast<u8>(crc << 1);
    if (top_bit) {
      crc = static_cast<u8>(crc ^ kSmbusCrcPolynomial);
    }
  }
  return crc;
}

// The PEC of a complete SMBus frame: address byte, command, and data, in the
// order they appear on the wire.
template <usize N>
[[nodiscard]] constexpr u8 smbus_pec(const std::array<u8, N>& bytes) noexcept {
  u8 crc = 0u;
  for (usize index = 0u; index < N; ++index) {
    crc = smbus_crc8(crc, bytes[index]);
  }
  return crc;
}

// ---------------------------------------------------------------------------
//  SMBus transaction budget
// ---------------------------------------------------------------------------

// A 35 ms countdown in microseconds. The counter saturates instead of
// wrapping, so a late sample cannot undo an expiry, and `expired()` stays true
// until the next start(). The registry name in SPEC.md section 17 is exactly
// SMBusTimeout, and this class carries it.
class SMBusTimeout {
 public:
  static constexpr u32 kLimitUs = kSmbusTimeoutUs;

  constexpr SMBusTimeout() noexcept = default;

  constexpr void start() noexcept {
    elapsed_us_ = 0u;
    expired_ = false;
    running_ = true;
  }

  constexpr void stop() noexcept { running_ = false; }

  constexpr void advance_us(u32 microseconds) noexcept {
    if (!running_) {
      return;
    }
    const u64 sum = static_cast<u64>(elapsed_us_) +
                    static_cast<u64>(microseconds);
    constexpr u64 kSaturation = 0xFFFF'FFFFull;
    elapsed_us_ = (sum > kSaturation) ? 0xFFFF'FFFFu
                                      : static_cast<u32>(sum);
    if (elapsed_us_ >= kLimitUs) {
      expired_ = true;
    }
  }

  [[nodiscard]] constexpr bool expired() const noexcept { return expired_; }
  [[nodiscard]] constexpr bool running() const noexcept { return running_; }
  [[nodiscard]] constexpr u32 elapsed_us() const noexcept {
    return elapsed_us_;
  }
  [[nodiscard]] constexpr u32 remaining_us() const noexcept {
    return expired_ ? 0u : (kLimitUs - elapsed_us_);
  }

 private:
  u32 elapsed_us_{0};
  bool expired_{false};
  bool running_{false};
};

// ---------------------------------------------------------------------------
//  I2C controller: stored state, wired-AND arbitration, SMBus PEC
// ---------------------------------------------------------------------------

// The stored state of one master. `lost` and `timed_out` are fault states, not
// inferred flags: a caller can observe them and a write cannot proceed from
// them. Only `stop()` leaves a fault state, because releasing the bus is the
// only action a defeated master is allowed to take.
enum class I2cState : u8 {
  idle = 0,
  address = 1,
  data = 2,
  stop = 3,
  lost = 4,
  timed_out = 5,
};

class I2cController {
 public:
  constexpr I2cController() noexcept = default;

  // START, or a repeated START when the transfer is already in progress. A
  // repeated START keeps the PEC accumulator and the transaction budget, which
  // is exactly what distinguishes it from a STOP followed by a START.
  [[nodiscard]] constexpr Expected<void, I2cError> start() noexcept {
    if (state_ == I2cState::lost) {
      return unexpected(I2cError::arbitration_lost);
    }
    if (state_ == I2cState::timed_out) {
      return unexpected(I2cError::timeout);
    }
    const bool fresh = (state_ == I2cState::idle) || (state_ == I2cState::stop);
    if (fresh) {
      pec_ = 0u;
      bytes_ = 0u;
      timeout_.start();
    }
    state_ = I2cState::address;
    return {};
  }

  // The address byte: seven address bits plus the read/write bit. The address
  // byte is part of the PEC, so it enters the accumulator here.
  [[nodiscard]] constexpr Expected<void, I2cError>
  address(u8 address7, bool read) noexcept {
    const auto early = fault_state();
    if (early != I2cError::none) {
      return unexpected(early);
    }
    if (state_ != I2cState::address || address7 < kI2cAddressMin ||
        address7 > kI2cAddressMax) {
      return unexpected(I2cError::nack);
    }
    address_ = address7;
    read_ = read;
    const u8 address_byte =
        static_cast<u8>(static_cast<u8>(address7 << 1) |
                        (read ? 1u : 0u));
    pec_ = smbus_crc8(pec_, address_byte);
    ++bytes_;
    state_ = I2cState::data;
    return {};
  }

  // One byte written by the master. A write during a read transfer, or before
  // an address was acknowledged, is refused as a NACK: the transfer the caller
  // believes it is in does not exist on the wire.
  [[nodiscard]] constexpr Expected<void, I2cError> write(u8 byte) noexcept {
    const auto early = fault_state();
    if (early != I2cError::none) {
      return unexpected(early);
    }
    if (state_ != I2cState::data || read_) {
      return unexpected(I2cError::nack);
    }
    pec_ = smbus_crc8(pec_, byte);
    ++bytes_;
    return {};
  }

  // One byte received from the target. The master's ACK/NACK is a property of
  // the next clock, not of this value, so it is not part of the step.
  [[nodiscard]] constexpr Expected<void, I2cError> read(u8 byte) noexcept {
    const auto early = fault_state();
    if (early != I2cError::none) {
      return unexpected(early);
    }
    if (state_ != I2cState::data || !read_) {
      return unexpected(I2cError::nack);
    }
    pec_ = smbus_crc8(pec_, byte);
    ++bytes_;
    return {};
  }

  // STOP releases the bus. It is legal from every state, including a fault
  // state, because a master that lost arbitration or timed out must still let
  // the winner finish.
  [[nodiscard]] constexpr Expected<void, I2cError> stop() noexcept {
    state_ = I2cState::stop;
    timeout_.stop();
    return {};
  }

  // One SDA bit against the wired-AND line. `drive_low` is what this master
  // puts on the line; `line_low` is what it reads back. A master that released
  // the line but reads it low has lost arbitration and must not drive another
  // bit of this transfer.
  [[nodiscard]] constexpr Expected<bool, I2cError>
  arbitrate_bit(bool drive_low, bool line_low) noexcept {
    const auto early = fault_state();
    if (early != I2cError::none) {
      return unexpected(early);
    }
    if (!drive_low && line_low) {
      state_ = I2cState::lost;
      return unexpected(I2cError::arbitration_lost);
    }
    return line_low;
  }

  // Sample SCL after the master released it. The elapsed time drains the
  // transaction budget whether the line is high or low; a slave that stretches
  // the clock is the usual way to exhaust it, and the 35 ms bound is the
  // master's defence against a stuck or wedged target.
  [[nodiscard]] constexpr Expected<bool, I2cError>
  sample_clock(u32 elapsed_us, bool scl_low) noexcept {
    const auto early = fault_state();
    if (early != I2cError::none) {
      return unexpected(early);
    }
    timeout_.advance_us(elapsed_us);
    if (timeout_.expired()) {
      state_ = I2cState::timed_out;
      timeout_.stop();
      return unexpected(I2cError::timeout);
    }
    return scl_low;
  }

  [[nodiscard]] constexpr I2cState state() const noexcept { return state_; }
  [[nodiscard]] constexpr u8 address7() const noexcept { return address_; }
  [[nodiscard]] constexpr bool read_requested() const noexcept {
    return read_;
  }
  [[nodiscard]] constexpr u16 byte_count() const noexcept { return bytes_; }
  [[nodiscard]] constexpr u8 pec() const noexcept { return pec_; }
  [[nodiscard]] constexpr const SMBusTimeout& timeout() const noexcept {
    return timeout_;
  }
  [[nodiscard]] constexpr bool busy() const noexcept {
    return state_ == I2cState::address || state_ == I2cState::data;
  }

 private:
  [[nodiscard]] constexpr I2cError fault_state() const noexcept {
    if (state_ == I2cState::lost) {
      return I2cError::arbitration_lost;
    }
    if (state_ == I2cState::timed_out) {
      return I2cError::timeout;
    }
    return I2cError::none;
  }

  I2cState state_{I2cState::idle};
  u8 address_{0};
  u8 pec_{0};
  u16 bytes_{0};
  bool read_{false};
  SMBusTimeout timeout_{};
};

// ---------------------------------------------------------------------------
//  I3C: common command codes, dynamic addresses, in-band interrupts
// ---------------------------------------------------------------------------

// A representative subset of the common command codes. 0x00-0x7F are
// broadcast codes, which every target on the bus executes; 0x80-0xBF are
// direct codes, which carry a target address.
enum class I3cCcc : u8 {
  enec = 0x00,
  disec = 0x01,
  rstdaa = 0x06,
  entdaa = 0x07,
  setmwl = 0x08,
  setmrl = 0x09,
  setdasa = 0x29,
  setnewda = 0x2A,
  getpid = 0x8D,
  getbcr = 0x8E,
  getdcr = 0x8F,
  getstatus = 0x90,
};

[[nodiscard]] constexpr bool i3c_ccc_is_direct(I3cCcc code) noexcept {
  return static_cast<u8>(code) >= 0x80u;
}

// Fixed capacity of the dynamic-address table. Eight targets is the reference
// backplane: the sensors, the IO expander, and three spare slots.
inline constexpr usize kI3cAddressCapacity = 8u;
inline constexpr u8 kI3cDynamicAddressMin = 0x08u;
inline constexpr u8 kI3cDynamicAddressMax = 0x77u;
inline constexpr u8 kI3cBroadcastAddress = 0x7Eu;

struct I3cDevice {
  u8 static_address{0};
  u8 dynamic_address{0};
  u8 bcr{0};
  u8 dcr{0};
  bool assigned{false};
};

// The bus's address table and pending-interrupt bit. Assignment is a
// fixed-capacity search, never a map: the table is small, the lookup is
// O(kI3cAddressCapacity), and nothing allocates after reset.
class I3cBus {
 public:
  constexpr I3cBus() noexcept = default;

  // SETDASA or the accepted result of ENTDAA. Both addresses must be usable,
  // and neither may already belong to another target; the target that would
  // collide refuses the assignment with a NACK, which is what makes the second
  // assignment fail instead of silently aliasing two devices.
  [[nodiscard]] constexpr Expected<void, I2cError>
  assign_dynamic_address(u8 static_address, u8 dynamic_address,
                         u8 bcr, u8 dcr) noexcept {
    if (!address_usable(static_address) || !address_usable(dynamic_address)) {
      return unexpected(I2cError::nack);
    }
    for (const auto& device : devices_) {
      if (device.assigned &&
          (device.dynamic_address == dynamic_address ||
           device.static_address == static_address)) {
        return unexpected(I2cError::nack);
      }
    }
    for (auto& device : devices_) {
      if (!device.assigned) {
        device = I3cDevice{static_address, dynamic_address, bcr, dcr, true};
        ++count_;
        return {};
      }
    }
    return unexpected(I2cError::nack);
  }

  [[nodiscard]] constexpr Expected<u8, I2cError>
  dynamic_address_of(u8 static_address) const noexcept {
    for (const auto& device : devices_) {
      if (device.assigned && device.static_address == static_address) {
        return device.dynamic_address;
      }
    }
    return unexpected(I2cError::nack);
  }

  [[nodiscard]] constexpr Expected<I3cDevice, I2cError>
  device_at(u8 dynamic_address) const noexcept {
    for (const auto& device : devices_) {
      if (device.assigned && device.dynamic_address == dynamic_address) {
        return device;
      }
    }
    return unexpected(I2cError::nack);
  }

  // RSTDAA: forget every dynamic address. Static addresses remain valid, so
  // the table is cleared but the targets are not.
  constexpr void reset_addresses() noexcept {
    devices_ = {};
    count_ = 0u;
    ibi_pending_ = false;
    ibi_source_ = 0u;
  }

  // A target raises its in-band interrupt by pulling SDA low during the
  // address phase. Only an addressed target may request, and a second request
  // while one is pending loses the arbitration, exactly as a second master
  // would.
  [[nodiscard]] constexpr Expected<void, I2cError>
  request_ibi(u8 dynamic_address) noexcept {
    if (!has_dynamic_address(dynamic_address)) {
      return unexpected(I2cError::nack);
    }
    if (ibi_pending_) {
      return unexpected(I2cError::arbitration_lost);
    }
    ibi_source_ = dynamic_address;
    ibi_pending_ = true;
    return {};
  }

  // The controller's IBI service. No pending request means there is nothing to
  // read, which the controller observes as a timeout rather than a zero
  // address.
  [[nodiscard]] constexpr Expected<u8, I2cError> service_ibi() noexcept {
    if (!ibi_pending_) {
      return unexpected(I2cError::timeout);
    }
    ibi_pending_ = false;
    return ibi_source_;
  }

  [[nodiscard]] constexpr bool ibi_pending() const noexcept {
    return ibi_pending_;
  }
  [[nodiscard]] constexpr usize device_count() const noexcept {
    return static_cast<usize>(count_);
  }

  [[nodiscard]] static constexpr bool address_usable(u8 address) noexcept {
    return address >= kI3cDynamicAddressMin && address <= kI3cDynamicAddressMax;
  }

 private:
  [[nodiscard]] constexpr bool has_dynamic_address(u8 address) const noexcept {
    for (const auto& device : devices_) {
      if (device.assigned && device.dynamic_address == address) {
        return true;
      }
    }
    return false;
  }

  std::array<I3cDevice, kI3cAddressCapacity> devices_{};
  u8 count_{0};
  u8 ibi_source_{0};
  bool ibi_pending_{false};
};

}  // namespace embedded::hal::serial