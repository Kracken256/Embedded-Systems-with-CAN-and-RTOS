#pragma once
// ---------------------------------------------------------------------------
//  1-Wire, LIN, and SENT — three single-wire protocols on one pin pair.
//
//  The header owns three invariants, one per protocol:
//
//  1-Wire   the bus is a single wire with a pull-up; a slave lives from the
//           charge stored while the wire is idle, and the master must supply
//           a strong pull-up whenever the charge budget cannot cover a slot.
//  LIN      a frame is a break, a sync byte, a protected identifier, data, and
//           a checksum; the break is valid only when it is 13 bit times long
//           *after* the transceiver's asymmetric edge delays.
//  SENT     a nibble is a pulse period of 12 plus the nibble value in ticks;
//           the frame is decoded from tick counts, never from microsecond
//           constants, so a second tick time decodes the same frame.
//
//  All operations are constexpr, allocation-free, and exception-free. The
//  search is O(N) in the 64-bit ROM and O(M) in the number of devices; every
//  other operation is O(1) or O(slot table capacity).
//
//  MISRA C++:2023 intent: explicit-width types, explicit narrowing, no
//  dynamic storage, no exception, no RTTI, no magic number without a name.
//  Namespaces and reserved names are locked in SPEC.md section 16 and 17.
// ---------------------------------------------------------------------------

#include <array>

#include "embedded/expected.hpp"
#include "embedded/types.hpp"
#include "serial/serial_types.hpp"

namespace embedded::hal::serial {

// The reason a single-wire request could not be produced. The enumerators are
// ordered by the stage that rejected the request, not by severity. `none` is
// the healthy value and must not share a value with `SerialError::none`.
enum class OneWireError : u8 {
  none = 0,
  no_presence = 1,
  rom_crc = 2,
  search_exhausted = 3,
  slot_violation = 4,
  sync_break = 5,
  checksum = 6,
};

// ---------------------------------------------------------------------------
//  1-Wire physical layer
// ---------------------------------------------------------------------------

inline constexpr u8 kOneWireRomBytes = 8u;
inline constexpr u8 kOneWireRomBits = 64u;

// CRC-8/1-Wire: generator polynomial x^8 + x^5 + x^4 + 1, written 0x31 in
// normal form. The 1-Wire bus shifts the register right and injects the
// reflected polynomial, 0x8C, which is what the wire actually computes.
inline constexpr u8 kOneWireCrcPoly = 0x31u;
inline constexpr u8 kOneWireCrcReflected = 0x8Cu;
inline constexpr u8 kOneWireSearchRom = 0xF0u;

// A 64-bit 1-Wire ROM code: family (8 bits), serial number (48 bits), and a
// CRC-8 over the first seven bytes. The struct is a value; it carries no
// pointer and no ownership.
struct OneWireRomCode {
  std::array<u8, kOneWireRomBytes> bytes{};

  [[nodiscard]] constexpr u8 family() const noexcept { return bytes[0]; }

  [[nodiscard]] constexpr u8 crc() const noexcept { return bytes[7]; }

  // CRC-8 over the first seven bytes, most significant bit of the byte still
  // shifted out last, reflected register.
  [[nodiscard]] constexpr u8 crc8() const noexcept {
    u8 crc = 0u;
    for (u8 i = 0u; i < static_cast<u8>(kOneWireRomBytes - 1u); ++i) {
      u8 byte = bytes[i];
      for (u8 bit = 0u; bit < 8u; ++bit) {
        const u8 mix = static_cast<u8>(static_cast<u8>(crc ^ byte) & 0x01u);
        crc = static_cast<u8>(crc >> 1u);
        if (mix != 0u) {
          crc = static_cast<u8>(crc ^ kOneWireCrcReflected);
        }
        byte = static_cast<u8>(byte >> 1u);
      }
    }
    return crc;
  }

  [[nodiscard]] constexpr bool crc_ok() const noexcept {
    return crc8() == bytes[7];
  }

  // The bus answer to "read ROM": the master receives all eight bytes and can
  // only trust the device when the CRC of the first seven matches the eighth.
  [[nodiscard]] constexpr bool operator==(const OneWireRomCode& rhs) const noexcept {
    for (u8 i = 0u; i < kOneWireRomBytes; ++i) {
      if (bytes[i] != rhs.bytes[i]) {
        return false;
      }
    }
    return true;
  }
};

// Parasitic power budget of a 1-Wire network. The slave charges while the bus
// is idle and runs from the capacitor while the bus is low; the master's weak
// pull-up is only enough for read slots, and a strong pull-up is required for
// EEPROM writes and conversions.
struct OneWirePower {
  u32 bus_capacitance_pf{6'000u};  // 100 m at 50 pF/m plus ten devices
  u32 supply_mv{5'000u};           // weak pull-up rail
  u32 minimum_mv{3'000u};          // slave's minimum operating voltage
  u32 slot_us{60u};                // one 1-Wire time slot
  u32 strong_pullup_ohm{1'000u};   // master's strong pull-up switch

  // Charge stored in the network while the bus is idle. pF times mV is
  // femto-coulomb, so the division by one million returns nanocoulomb. A rail
  // below the slave's minimum stores no usable charge; the guard keeps the
  // unsigned subtraction from wrapping.
  [[nodiscard]] constexpr u32 charge_nc() const noexcept {
    if (supply_mv <= minimum_mv) {
      return 0u;
    }
    const auto product = static_cast<u64>(bus_capacitance_pf) *
                         static_cast<u64>(supply_mv - minimum_mv);
    return static_cast<u32>(product / 1'000'000u);
  }

  // The largest average slave current that keeps the wire above the slave's
  // minimum voltage for a whole slot with the weak pull-up alone.
  [[nodiscard]] constexpr u32 max_slave_current_ua() const noexcept {
    if (slot_us == 0u) {
      return 0u;
    }
    return static_cast<u32>((static_cast<u64>(charge_nc()) * 1'000u) /
                            static_cast<u64>(slot_us));
  }

  // The current the strong pull-up can deliver at the minimum voltage. This is
  // the number that must beat the slave's active current, not the idle one.
  [[nodiscard]] constexpr u32 strong_pullup_current_ua() const noexcept {
    if (strong_pullup_ohm == 0u || supply_mv <= minimum_mv) {
      return 0u;
    }
    return static_cast<u32>((static_cast<u64>(supply_mv - minimum_mv) * 1'000u) /
                            static_cast<u64>(strong_pullup_ohm));
  }
};

// The 1-Wire binary-tree ROM search. Every device answers with a bit and its
// complement; when the two differ, at least two devices disagree at that
// position and the master has found a discrepancy. The search keeps the path
// chosen so far in `rom_`, the highest discrepancy position in
// `last_discrepancy_`, and a flag that says the all-ones path was completed.
class OneWireSearch {
 public:
  static constexpr u8 kMaxDevices = 8u;

  constexpr OneWireSearch() noexcept = default;

  constexpr OneWireSearch(const std::array<OneWireRomCode, kMaxDevices>& devices,
                          u8 device_count) noexcept
      : devices_{devices},
        device_count_{static_cast<u8>((device_count <= kMaxDevices) ? device_count : 0u)},
        capacity_ok_{device_count <= kMaxDevices} {}

  // The next ROM code on the bus, or the reason there is none. Each successful
  // call takes one pass over 64 bit positions; a call after the last device
  // reports exhaustion in constant time. An over-capacity device count is a
  // configuration error, not a silent search over a truncated table.
  [[nodiscard]] constexpr Expected<OneWireRomCode, OneWireError> next() noexcept {
    if (!capacity_ok_) {
      return unexpected(OneWireError::slot_violation);
    }
    if (device_count_ == 0u) {
      return unexpected(OneWireError::no_presence);
    }
    if (last_device_) {
      return unexpected(OneWireError::search_exhausted);
    }

    u8 last_zero = 0u;
    for (u8 id_bit_number = 1u; id_bit_number <= kOneWireRomBits; ++id_bit_number) {
      const u8 bit_position = static_cast<u8>(id_bit_number - 1u);
      u8 id_bit = 0u;
      u8 cmp_id_bit = 0u;
      for (u8 device = 0u; device < device_count_; ++device) {
        if (device_matches(devices_[device], bit_position)) {
          id_bit = static_cast<u8>(id_bit | bit_of(devices_[device], bit_position));
          cmp_id_bit = static_cast<u8>(
              cmp_id_bit | static_cast<u8>(1u - bit_of(devices_[device], bit_position)));
        }
      }
      if (id_bit == 0u && cmp_id_bit == 0u) {
        return unexpected(OneWireError::no_presence);
      }

      u8 direction = 0u;
      if (id_bit != cmp_id_bit) {
        direction = id_bit;
      } else {
        if (id_bit_number < last_discrepancy_) {
          direction = bit_of_rom(bit_position);
        } else {
          direction = (id_bit_number == last_discrepancy_) ? 1u : 0u;
        }
        if (direction == 0u) {
          last_zero = id_bit_number;
        }
      }
      set_rom_bit(bit_position, direction);
    }

    last_discrepancy_ = last_zero;
    if (last_discrepancy_ == 0u) {
      last_device_ = true;
    }
    const OneWireRomCode found_rom{rom_};
    if (!found_rom.crc_ok()) {
      return unexpected(OneWireError::rom_crc);
    }
    ++found_;
    return found_rom;
  }

  constexpr void reset() noexcept {
    rom_ = std::array<u8, kOneWireRomBytes>{};
    last_discrepancy_ = 0u;
    last_device_ = false;
    found_ = 0u;
  }

  [[nodiscard]] constexpr u8 found() const noexcept { return found_; }

  [[nodiscard]] constexpr bool present() const noexcept {
    return capacity_ok_ && device_count_ != 0u;
  }

 private:
  [[nodiscard]] static constexpr u8 bit_of(const OneWireRomCode& rom_code,
                                           u8 position) noexcept {
    return static_cast<u8>(
        (rom_code.bytes[static_cast<u8>(position >> 3u)] >>
         static_cast<u8>(position & 7u)) &
        0x01u);
  }

  [[nodiscard]] constexpr u8 bit_of_rom(u8 position) const noexcept {
    return static_cast<u8>(
        (rom_[static_cast<u8>(position >> 3u)] >>
         static_cast<u8>(position & 7u)) &
        0x01u);
  }

  constexpr void set_rom_bit(u8 position, u8 value) noexcept {
    const u8 mask = static_cast<u8>(1u << static_cast<u8>(position & 7u));
    const u8 index = static_cast<u8>(position >> 3u);
    if (value != 0u) {
      rom_[index] = static_cast<u8>(rom_[index] | mask);
    } else {
      rom_[index] = static_cast<u8>(rom_[index] & static_cast<u8>(~mask));
    }
  }

  // A device answers the current path only when every bit below the tested
  // position matches the path already chosen.
  [[nodiscard]] constexpr bool device_matches(const OneWireRomCode& device,
                                              u8 position) const noexcept {
    for (u8 bit = 0u; bit < position; ++bit) {
      if (bit_of(device, bit) != bit_of_rom(bit)) {
        return false;
      }
    }
    return true;
  }

  std::array<OneWireRomCode, kMaxDevices> devices_{};
  std::array<u8, kOneWireRomBytes> rom_{};
  u8 device_count_{0};
  bool capacity_ok_{true};
  u8 last_discrepancy_{0};
  bool last_device_{false};
  u8 found_{0};
};

// ---------------------------------------------------------------------------
//  LIN 2.x / 2.2A
// ---------------------------------------------------------------------------

inline constexpr u32 kLinBaudMin = 1'000u;
inline constexpr u32 kLinBaudMax = 20'000u;
inline constexpr u8 kLinIdMax = 63u;
inline constexpr u8 kLinMaxData = 8u;
inline constexpr u8 kLinMaxSlots = 16u;
inline constexpr u8 kLinBreakBits = 13u;
inline constexpr u8 kLinSyncByte = 0x55u;

// CRC-8 with generator x^8 + x^5 + x^3 + x^2 + x + 1, written 0x2F. The LIN
// enhanced checksum runs this generator over the protected identifier and the
// response bytes in transmission order.
inline constexpr u8 kLinCrcPoly = 0x2Fu;
inline constexpr u8 kLinCrcSeed = 0x00u;

// A LIN frame is a value: protected identifier, byte count, payload, and the
// enhanced checksum. `length` is data bytes, never including the checksum.
struct LinFrame {
  u8 pid{0};
  u8 length{0};
  std::array<u8, kLinMaxData> data{};
  u8 checksum{0};

  [[nodiscard]] constexpr u8 id() const noexcept {
    return static_cast<u8>(pid & kLinIdMax);
  }
};

// One schedule slot. `configured` is the state that separates "slot zero is a
// zeroed frame" from "slot zero holds a frame the master will transmit", which
// is the difference between a silent bus and a valid schedule.
struct LinSlot {
  u8 pid{0};
  u8 length{0};
  std::array<u8, kLinMaxData> data{};
  u8 checksum{0};
  u32 slot_time_us{0};
  bool configured{false};
};

// The LIN schedule. The slot table is a fixed array; the frame time, the
// protected identifier, and the checksum are computed, never stored as
// microsecond constants.
class LinSchedule {
 public:
  constexpr LinSchedule() noexcept = default;

  // Set the nominal rate. LIN binds the rate to 1–20 kbit/s; a rate outside
  // that band is a configuration error, not a slower bus.
  [[nodiscard]] constexpr Expected<void, SerialError> set_baud(u32 baud) noexcept {
    if (baud < kLinBaudMin || baud > kLinBaudMax) {
      return unexpected(SerialError::invalid_baud);
    }
    baud_ = baud;
    return {};
  }

  [[nodiscard]] constexpr u32 baud() const noexcept { return baud_; }

  // One nominal bit time in nanoseconds, truncated. The truncation is the
  // documented rounding rule: 1e9/19200 is 52,083.33 ns and the schedule
  // stores 52,083 ns, a rate error of 0.5 bit/s.
  [[nodiscard]] constexpr u32 bit_time_ns() const noexcept {
    if (baud_ == 0u) {
      return 0u;
    }
    return 1'000'000'000u / baud_;
  }

  // Nominal frame time: break (13 bits), break delimiter (1 bit), sync byte
  // (10 bits), protected identifier (10 bits), data bytes (10 bits each), and
  // the checksum byte (10 bits).
  [[nodiscard]] constexpr u32 frame_time_ns(u8 length) const noexcept {
    const u32 bits = static_cast<u32>(kLinBreakBits) + 1u +
                     10u * (2u + static_cast<u32>(length) + 1u);
    return static_cast<u32>(bits * bit_time_ns());
  }

  // The wire break is the pin break minus the transceiver's edge asymmetry:
  // the falling edge is delayed by `fall_ns`, the rising edge by `rise_ns`.
  [[nodiscard]] constexpr bool break_ok(u32 pin_break_ns, u32 fall_ns,
                                        u32 rise_ns) const noexcept {
    const u32 wire_ns = (pin_break_ns + rise_ns >= fall_ns)
                            ? static_cast<u32>(pin_break_ns + rise_ns - fall_ns)
                            : 0u;
    return wire_ns >= static_cast<u32>(kLinBreakBits) * bit_time_ns();
  }

  // The protected identifier: six identifier bits, an even parity bit over
  // bits 0, 1, 2, 4, and an odd parity bit over bits 1, 3, 4, 5.
  [[nodiscard]] static constexpr Expected<u8, OneWireError> protected_id(
      u8 id) noexcept {
    if (id > kLinIdMax) {
      return unexpected(OneWireError::slot_violation);
    }
    const u8 b0 = static_cast<u8>((id >> 0u) & 0x01u);
    const u8 b1 = static_cast<u8>((id >> 1u) & 0x01u);
    const u8 b2 = static_cast<u8>((id >> 2u) & 0x01u);
    const u8 b3 = static_cast<u8>((id >> 3u) & 0x01u);
    const u8 b4 = static_cast<u8>((id >> 4u) & 0x01u);
    const u8 b5 = static_cast<u8>((id >> 5u) & 0x01u);
    const u8 p0 = static_cast<u8>(b0 ^ b1 ^ b2 ^ b4);
    const u8 p1 = static_cast<u8>(static_cast<u8>(b1 ^ b3 ^ b4 ^ b5) ^ 1u);
    return static_cast<u8>(id | static_cast<u8>(p0 << 6u) |
                           static_cast<u8>(p1 << 7u));
  }

  // A received protected identifier is valid when its parity bits agree with
  // the identifier field. This is the frame-level check, not a CRC.
  [[nodiscard]] static constexpr bool parity_ok(u8 pid) noexcept {
    const u8 id = static_cast<u8>(pid & kLinIdMax);
    const u8 b0 = static_cast<u8>((id >> 0u) & 0x01u);
    const u8 b1 = static_cast<u8>((id >> 1u) & 0x01u);
    const u8 b2 = static_cast<u8>((id >> 2u) & 0x01u);
    const u8 b3 = static_cast<u8>((id >> 3u) & 0x01u);
    const u8 b4 = static_cast<u8>((id >> 4u) & 0x01u);
    const u8 b5 = static_cast<u8>((id >> 5u) & 0x01u);
    const u8 p0 = static_cast<u8>(b0 ^ b1 ^ b2 ^ b4);
    const u8 p1 = static_cast<u8>(static_cast<u8>(b1 ^ b3 ^ b4 ^ b5) ^ 1u);
    const u8 seen_p0 = static_cast<u8>((pid >> 6u) & 0x01u);
    const u8 seen_p1 = static_cast<u8>((pid >> 7u) & 0x01u);
    return p0 == seen_p0 && p1 == seen_p1;
  }

  // The enhanced checksum: CRC-8 over the protected identifier and the data
  // bytes. `length` is the number of response bytes, 0 to 8.
  [[nodiscard]] static constexpr u8 checksum8(
      u8 pid, const std::array<u8, kLinMaxData>& data, u8 length) noexcept {
    u8 crc = kLinCrcSeed;
    crc = crc8_byte(crc, pid);
    for (u8 i = 0u; i < length; ++i) {
      crc = crc8_byte(crc, data[i]);
    }
    return crc;
  }

  // Configure one slot. The slot index, the identifier, and the length are
  // validated here; the frame-versus-slot-time check lives in `frame_at`, so a
  // short slot cannot be hidden behind a successful configuration.
  [[nodiscard]] constexpr Expected<void, OneWireError> configure(
      u8 slot, u8 id, const std::array<u8, kLinMaxData>& data, u8 length,
      u32 slot_time_us) noexcept {
    if (slot >= kLinMaxSlots || id > kLinIdMax || length > kLinMaxData) {
      return unexpected(OneWireError::slot_violation);
    }
    const auto protected_value = protected_id(id);
    if (!protected_value.has_value()) {
      return unexpected(OneWireError::slot_violation);
    }
    LinSlot next_slot{};
    next_slot.pid = protected_value.value();
    next_slot.length = length;
    next_slot.data = data;
    next_slot.checksum = checksum8(next_slot.pid, data, length);
    next_slot.slot_time_us = slot_time_us;
    next_slot.configured = true;
    slots_[slot] = next_slot;
    return {};
  }

  // The frame the master transmits in `slot`, or the reason the slot cannot be
  // used. The nominal frame time must fit the slot time; a frame that overruns
  // its slot moves every later frame and truncates the next break.
  [[nodiscard]] constexpr Expected<LinFrame, OneWireError> frame_at(
      u8 slot) const noexcept {
    if (slot >= kLinMaxSlots) {
      return unexpected(OneWireError::slot_violation);
    }
    const LinSlot& configured_slot = slots_[slot];
    if (!configured_slot.configured) {
      return unexpected(OneWireError::slot_violation);
    }
    const auto frame_ns = static_cast<u64>(frame_time_ns(configured_slot.length));
    const auto slot_ns = static_cast<u64>(configured_slot.slot_time_us) * 1'000ull;
    if (frame_ns > slot_ns) {
      return unexpected(OneWireError::slot_violation);
    }
    LinFrame frame{};
    frame.pid = configured_slot.pid;
    frame.length = configured_slot.length;
    frame.data = configured_slot.data;
    frame.checksum = configured_slot.checksum;
    return frame;
  }

  [[nodiscard]] constexpr u32 slot_time_us(u8 slot) const noexcept {
    return (slot < kLinMaxSlots) ? slots_[slot].slot_time_us : 0u;
  }

 private:
  // One byte through the CRC-8 shift register, most significant bit first.
  [[nodiscard]] static constexpr u8 crc8_byte(u8 crc, u8 byte) noexcept {
    u8 value = static_cast<u8>(crc ^ byte);
    for (u8 bit = 0u; bit < 8u; ++bit) {
      if ((value & 0x80u) != 0u) {
        value = static_cast<u8>(static_cast<u8>(value << 1u) ^ kLinCrcPoly);
      } else {
        value = static_cast<u8>(value << 1u);
      }
    }
    return value;
  }

  std::array<LinSlot, kLinMaxSlots> slots_{};
  u32 baud_{19'200u};
};

// ---------------------------------------------------------------------------
//  SAE J2716 SENT
// ---------------------------------------------------------------------------

inline constexpr u8 kSentSlowFrames = 16u;

// A decoded SENT frame. Nibbles are functional values 0–15; the CRC nibble is
// kept separate so a caller can compare it with a recomputation.
struct SentFrame {
  u8 status{0};
  std::array<u8, 6> data{};
  u8 crc{0};
  bool checksum_ok{false};
};

// The SENT decoder works on tick counts, not on microseconds, so the same
// frame decodes at a 3 us tick and at a 6 us tick. The sync pulse anchors the
// tick length; each nibble period is 12 to 27 ticks.
class SentDecoder {
 public:
  static constexpr u8 kSyncTicks = 56u;
  static constexpr u8 kSyncTolerance = 11u;
  static constexpr u8 kNibbleMinTicks = 12u;
  static constexpr u8 kNibbleMaxTicks = 27u;
  static constexpr u8 kNibblePeriods = 8u;  // status, six data, CRC

  // CRC-4 with generator x^4 + x^3 + x^2 + 1 and seed 0101.
  static constexpr u8 kCrcPoly = 0x0Du;
  static constexpr u8 kCrcSeed = 0x05u;

  // CRC-4 over seven nibbles: the status nibble and six data nibbles.
  [[nodiscard]] static constexpr u8 crc4(
      const std::array<u8, 7>& nibbles) noexcept {
    u8 crc = kCrcSeed;
    for (u8 i = 0u; i < static_cast<u8>(nibbles.size()); ++i) {
      crc = static_cast<u8>(crc ^ static_cast<u8>(nibbles[i] & 0x0Fu));
      for (u8 bit = 0u; bit < 4u; ++bit) {
        if ((crc & 0x08u) != 0u) {
          crc = static_cast<u8>(static_cast<u8>(crc << 1u) ^ kCrcPoly);
        } else {
          crc = static_cast<u8>(crc << 1u);
        }
        crc = static_cast<u8>(crc & 0x0Fu);
      }
    }
    return crc;
  }

  // Decode a frame from nine measured periods: the sync pulse and eight nibble
  // periods. Error precedence is sync, slot, checksum: a receiver that cannot
  // find the tick length cannot judge a nibble, and a nibble outside its slot
  // cannot be trusted as data.
  [[nodiscard]] static constexpr Expected<SentFrame, OneWireError> decode(
      const std::array<u8, 9>& tick_counts) noexcept {
    if (tick_counts[0] < static_cast<u8>(kSyncTicks - kSyncTolerance) ||
        tick_counts[0] > static_cast<u8>(kSyncTicks + kSyncTolerance)) {
      return unexpected(OneWireError::sync_break);
    }
    for (u8 i = 0u; i < kNibblePeriods; ++i) {
      const u8 measured = tick_counts[static_cast<u8>(i + 1u)];
      if (measured < kNibbleMinTicks || measured > kNibbleMaxTicks) {
        return unexpected(OneWireError::slot_violation);
      }
    }

    std::array<u8, 7> payload{};
    for (u8 i = 0u; i < static_cast<u8>(payload.size()); ++i) {
      payload[i] = static_cast<u8>(tick_counts[static_cast<u8>(i + 1u)] -
                                   kNibbleMinTicks);
    }
    const u8 crc_nibble =
        static_cast<u8>(tick_counts[8] - kNibbleMinTicks);
    if (crc4(payload) != crc_nibble) {
      return unexpected(OneWireError::checksum);
    }

    SentFrame frame{};
    frame.status = payload[0];
    for (u8 i = 0u; i < static_cast<u8>(frame.data.size()); ++i) {
      frame.data[i] = payload[static_cast<u8>(i + 1u)];
    }
    frame.crc = crc_nibble;
    frame.checksum_ok = true;
    return frame;
  }

  // The frame duration in nanoseconds for a measured tick count and a chosen
  // tick time. This is the reason a decoder compares ticks, not microseconds:
  // the same counts at 6 us are exactly twice the frame at 3 us.
  [[nodiscard]] static constexpr u64 frame_time_ns(
      const std::array<u8, 9>& tick_counts, u32 tick_ns) noexcept {
    u64 total = 0u;
    for (u8 i = 0u; i < static_cast<u8>(tick_counts.size()); ++i) {
      total += static_cast<u64>(tick_counts[i]);
    }
    return total * static_cast<u64>(tick_ns);
  }
};

}  // namespace embedded::hal::serial