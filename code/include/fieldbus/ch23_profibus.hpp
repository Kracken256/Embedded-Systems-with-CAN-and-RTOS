#pragma once
// ---------------------------------------------------------------------------
//  PROFIBUS DP / PA — FDL telegrams, the token-rotation budget, and the MBP
//  intrinsically safe segment.
//
//  The header is the single source of truth for three things a PROFIBUS
//  installation must settle before a cyclic exchange can be trusted:
//
//    1. where a telegram starts and ends, and whether its FCS survived;
//    2. whether the worst-case token rotation fits the configured TTR;
//    3. whether the MBP segment can power its devices inside the FISCO
//       voltage, current, power, spur, and trunk limits.
//
//  MISRA C++:2023 intent: explicit-width types, no dynamic allocation, no
//  exception, no RTTI, no virtual dispatch, no global mutable state. All
//  arithmetic is integer; times are kept in bit times and nanoseconds.
//  Namespaces and reserved public names are locked in SPEC.md section 17.
// ---------------------------------------------------------------------------

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "embedded/expected.hpp"
#include "embedded/types.hpp"
#include "fieldbus/fieldbus_types.hpp"

namespace embedded::proto::fieldbus {

// FDL delimiter values. The Hamming distance of four between them is why a
// single bit error cannot turn one delimiter into another.
inline constexpr u8 kProfibusSd1 = 0x10U;
inline constexpr u8 kProfibusSd2 = 0x68U;
inline constexpr u8 kProfibusSd3 = 0xA2U;
inline constexpr u8 kProfibusSd4 = 0xDCU;
inline constexpr u8 kProfibusEd = 0x16U;
inline constexpr u8 kProfibusSc = 0xE5U;

inline constexpr usize kProfibusMaxData = 246U;
inline constexpr usize kProfibusMaxFrame = 255U;
inline constexpr usize kProfibusSd2Overhead = 6U;  // SD2 LE LEr SD2 + FCS ED
inline constexpr usize kProfibusSd3Length = 14U;
inline constexpr usize kProfibusSd4Length = 3U;

enum class ProfibusFrameKind : u8 {
  sd1 = 0,  // request/response without a data field
  sd2,      // variable data field, 1..246 bytes
  sd3,      // fixed data field, exactly 8 bytes
  token     // SD4, three bytes, no FCS
};

// The logical frame. da and sa are the address bytes as they appear on the
// wire: bits 0..6 are the station address and bit 7 is the SAP-present flag.
struct ProfibusFrame {
  ProfibusFrameKind kind;
  u8 da;
  u8 sa;
  u8 fc;
  std::array<u8, kProfibusMaxData> data;
  u8 length;

  constexpr ProfibusFrame() noexcept
      : kind{ProfibusFrameKind::sd1},
        da{0U},
        sa{0U},
        fc{0U},
        data{},
        length{0U} {}
};

// An encoded frame plus the number of valid bytes at the front of bytes.
struct ProfibusWire {
  std::array<u8, kProfibusMaxFrame> bytes;
  u8 length;

  constexpr ProfibusWire() noexcept : bytes{}, length{0U} {}

  [[nodiscard]] constexpr std::span<const u8> view() const noexcept {
    return std::span<const u8>(bytes.data(), static_cast<usize>(length));
  }
};

// FDL encode/decode. The class owns no state: every telegram is a pure
// function of its bytes, so a receive interrupt and a transmit task can share
// the same code without a lock.
class ProfibusFdl {
 public:
  // FCS is the low byte of the arithmetic sum of DA, SA, FC, and the PDU.
  // It is not a CRC and it is not complemented.
  [[nodiscard]] static constexpr u8 fcs(std::span<const u8> bytes) noexcept {
    u32 sum = 0U;
    for (const u8 byte : bytes) {
      sum += static_cast<u32>(byte);
    }
    return static_cast<u8>(sum & 0xFFU);
  }

  // SD2 length code: LE counts DA, SA, FC, and the PDU. LEr is its bitwise
  // complement, so LE + LEr = 0xFF.
  [[nodiscard]] static constexpr u8 length_code(u8 data_length) noexcept {
    return static_cast<u8>(static_cast<u32>(data_length) + 3U);
  }

  [[nodiscard]] static constexpr Expected<ProfibusWire, FieldbusError> encode(
      const ProfibusFrame& frame) noexcept {
    ProfibusWire out{};

    switch (frame.kind) {
      case ProfibusFrameKind::sd1: {
        if (frame.length != 0U) {
          return unexpected(FieldbusError::bad_length);
        }
        out.bytes[0] = kProfibusSd1;
        out.bytes[1] = frame.da;
        out.bytes[2] = frame.sa;
        out.bytes[3] = frame.fc;
        out.bytes[4] = fcs(std::span<const u8>(out.bytes.data() + 1, 3U));
        out.bytes[5] = kProfibusEd;
        out.length = 6U;
        return out;
      }

      case ProfibusFrameKind::sd2: {
        if (frame.length == 0U || frame.length > kProfibusMaxData) {
          return unexpected(FieldbusError::bad_length);
        }
        const u8 le = length_code(frame.length);
        const u8 ler = static_cast<u8>(le ^ 0xFFU);
        out.bytes[0] = kProfibusSd2;
        out.bytes[1] = le;
        out.bytes[2] = ler;
        out.bytes[3] = kProfibusSd2;
        out.bytes[4] = frame.da;
        out.bytes[5] = frame.sa;
        out.bytes[6] = frame.fc;
        for (usize index = 0U; index < static_cast<usize>(frame.length);
             ++index) {
          out.bytes[7U + index] = frame.data[index];
        }
        const usize fcs_index = 7U + static_cast<usize>(frame.length);
        out.bytes[fcs_index] =
            fcs(std::span<const u8>(out.bytes.data() + 4,
                                    static_cast<usize>(le)));
        out.bytes[fcs_index + 1U] = kProfibusEd;
        out.length = static_cast<u8>(kProfibusSd2Overhead +
                                     static_cast<usize>(le));
        return out;
      }

      case ProfibusFrameKind::sd3: {
        if (frame.length != 8U) {
          return unexpected(FieldbusError::bad_length);
        }
        out.bytes[0] = kProfibusSd3;
        out.bytes[1] = frame.da;
        out.bytes[2] = frame.sa;
        out.bytes[3] = frame.fc;
        for (usize index = 0U; index < 8U; ++index) {
          out.bytes[4U + index] = frame.data[index];
        }
        out.bytes[12] = fcs(std::span<const u8>(out.bytes.data() + 1, 11U));
        out.bytes[13] = kProfibusEd;
        out.length = static_cast<u8>(kProfibusSd3Length);
        return out;
      }

      case ProfibusFrameKind::token: {
        if (frame.length != 0U) {
          return unexpected(FieldbusError::bad_length);
        }
        out.bytes[0] = kProfibusSd4;
        out.bytes[1] = frame.da;
        out.bytes[2] = frame.sa;
        out.length = static_cast<u8>(kProfibusSd4Length);
        return out;
      }
    }

    return unexpected(FieldbusError::bad_delimiter);
  }

  [[nodiscard]] static constexpr Expected<ProfibusFrame, FieldbusError>
  decode(std::span<const u8> bytes) noexcept {
    ProfibusFrame frame{};
    if (bytes.empty()) {
      return unexpected(FieldbusError::truncated);
    }

    const u8 delimiter = bytes[0];

    if (delimiter == kProfibusSd1) {
      if (bytes.size() < 6U) {
        return unexpected(FieldbusError::truncated);
      }
      if (bytes.size() > 6U) {
        return unexpected(FieldbusError::bad_length);
      }
      if (bytes[5] != kProfibusEd) {
        return unexpected(FieldbusError::bad_delimiter);
      }
      if (fcs(bytes.subspan(1U, 3U)) != bytes[4]) {
        return unexpected(FieldbusError::fcs_mismatch);
      }
      frame.kind = ProfibusFrameKind::sd1;
      frame.da = bytes[1];
      frame.sa = bytes[2];
      frame.fc = bytes[3];
      frame.length = 0U;
      return frame;
    }

    if (delimiter == kProfibusSd2) {
      if (bytes.size() < 6U) {
        return unexpected(FieldbusError::truncated);
      }
      if (bytes[3] != kProfibusSd2) {
        return unexpected(FieldbusError::bad_delimiter);
      }
      const u8 le = bytes[1];
      const u8 ler = bytes[2];
      if (le < 4U || le > 249U) {
        return unexpected(FieldbusError::bad_length);
      }
      if (static_cast<u8>(le ^ 0xFFU) != ler) {
        return unexpected(FieldbusError::bad_length);
      }
      const usize total = static_cast<usize>(le) + kProfibusSd2Overhead;
      if (bytes.size() < total) {
        return unexpected(FieldbusError::truncated);
      }
      if (bytes.size() > total) {
        return unexpected(FieldbusError::bad_length);
      }
      if (bytes[total - 1U] != kProfibusEd) {
        return unexpected(FieldbusError::bad_delimiter);
      }
      if (fcs(bytes.subspan(4U, static_cast<usize>(le))) !=
          bytes[total - 2U]) {
        return unexpected(FieldbusError::fcs_mismatch);
      }
      frame.kind = ProfibusFrameKind::sd2;
      frame.da = bytes[4];
      frame.sa = bytes[5];
      frame.fc = bytes[6];
      frame.length = static_cast<u8>(le - 3U);
      for (usize index = 0U; index < static_cast<usize>(frame.length);
           ++index) {
        frame.data[index] = bytes[7U + index];
      }
      return frame;
    }

    if (delimiter == kProfibusSd3) {
      if (bytes.size() < kProfibusSd3Length) {
        return unexpected(FieldbusError::truncated);
      }
      if (bytes.size() > kProfibusSd3Length) {
        return unexpected(FieldbusError::bad_length);
      }
      if (bytes[13] != kProfibusEd) {
        return unexpected(FieldbusError::bad_delimiter);
      }
      if (fcs(bytes.subspan(1U, 11U)) != bytes[12]) {
        return unexpected(FieldbusError::fcs_mismatch);
      }
      frame.kind = ProfibusFrameKind::sd3;
      frame.da = bytes[1];
      frame.sa = bytes[2];
      frame.fc = bytes[3];
      frame.length = 8U;
      for (usize index = 0U; index < 8U; ++index) {
        frame.data[index] = bytes[4U + index];
      }
      return frame;
    }

    if (delimiter == kProfibusSd4) {
      if (bytes.size() < kProfibusSd4Length) {
        return unexpected(FieldbusError::truncated);
      }
      if (bytes.size() > kProfibusSd4Length) {
        return unexpected(FieldbusError::bad_length);
      }
      frame.kind = ProfibusFrameKind::token;
      frame.da = bytes[1];
      frame.sa = bytes[2];
      frame.fc = 0U;
      frame.length = 0U;
      return frame;
    }

    return unexpected(FieldbusError::bad_delimiter);
  }
};

// Timing parameters are kept in bit times, because the standard specifies
// every FDL timer that way. t_bit_ns is the integer nanosecond value used only
// for reporting; no decision in this header uses floating point.
struct ProfibusTiming {
  u32 baud;
  u32 t_bit_ns;
  u32 stations;
  u32 telegram_bits;
  u32 t_slot_bits;
  u32 t_sdr_bits;
  u32 t_idt_bits;
  u32 t_idt2_bits;
  u32 t_token_bits;
  u32 t_tr_bits;
  u32 t_trr_bits;

  constexpr ProfibusTiming() noexcept
      : baud{0U},
        t_bit_ns{0U},
        stations{0U},
        telegram_bits{0U},
        t_slot_bits{0U},
        t_sdr_bits{0U},
        t_idt_bits{0U},
        t_idt2_bits{0U},
        t_token_bits{0U},
        t_tr_bits{0U},
        t_trr_bits{0U} {}

  [[nodiscard]] constexpr u64 tr_ns() const noexcept {
    return static_cast<u64>(t_tr_bits) * static_cast<u64>(t_bit_ns);
  }

  [[nodiscard]] constexpr u64 trr_ns() const noexcept {
    return static_cast<u64>(t_trr_bits) * static_cast<u64>(t_bit_ns);
  }
};

enum class ProfibusMasterState : u8 {
  w_start = 0,  // reset, self-test, parameters not yet admitted
  w_token,      // listening for an SD4 addressed to this master
  w_user,       // owns the token, runs high/low priority cycles
  w_ctrl        // passing the token, checking the pass, gap update
};

struct ProfibusStation {
  u8 address;
  bool active;
  bool present;

  constexpr ProfibusStation() noexcept
      : address{0U}, active{false}, present{false} {}
};

// The logical ring. The station table is fixed at 126 addresses (0..125 are
// usable, 126 and 127 are reserved); the DP segment limit of 32 nodes is a
// topology rule, not a table size. The object stores the master state, the
// measured rotation, and the retry counter, so no global state is needed.
class ProfibusTokenRing {
 public:
  static constexpr usize kMaxStations = 126U;
  static constexpr u8 kMaxStationAddress = 125U;
  static constexpr u32 kDefaultTtrBits = 20000U;
  static constexpr u32 kTokenBits = 33U;
  static constexpr u32 kSyncBits = 33U;
  static constexpr u32 kIdle2Bits = 150U;
  static constexpr u8 kRetryLimit = 2U;

  constexpr explicit ProfibusTokenRing(u8 own_address = 0U) noexcept
      : own_address_{own_address},
        state_{ProfibusMasterState::w_start},
        stations_{},
        station_count_{0U},
        active_count_{0U},
        timing_{},
        rotation_bits_{0U},
        retries_{0U},
        token_target_{own_address} {}

  // The timing model is deliberately explicit:
  //   T_TR = n * (T_token + T_idt2 + T_telegram + T_idt)
  // where T_token is the 33-bit SD4 frame, T_idt2 is 150 bit times, T_idt is
  // the 33-bit synchronisation pause, and T_telegram is the complete
  // request-and-response exchange charged to one station. The model charges
  // every station a token pass, which conservatively over-counts token
  // overhead. The target TTR is supplied by the configuration tool; 20,000 bit
  // times is the default used in this chapter.
  [[nodiscard]] static constexpr Expected<ProfibusTiming, FieldbusError>
  derive_timings(u32 baud, u32 stations, u32 telegram_bits,
                 u32 ttr_bits = kDefaultTtrBits) noexcept {
    if (stations == 0U || stations > 126U) {
      return unexpected(FieldbusError::bad_length);
    }
    if (telegram_bits == 0U || ttr_bits == 0U) {
      return unexpected(FieldbusError::bad_length);
    }
    if (!supported_baud(baud)) {
      return unexpected(FieldbusError::unsupported_baud);
    }

    const u32 slot = slot_bits(baud);
    const u32 sdr = sdr_bits(baud);
    const u32 bit_ns = static_cast<u32>(1000000000ULL / baud);
    const u64 per_station = static_cast<u64>(kTokenBits) +
                            static_cast<u64>(kIdle2Bits) +
                            static_cast<u64>(telegram_bits) +
                            static_cast<u64>(kSyncBits);
    const u64 rotation = per_station * static_cast<u64>(stations);
    if (rotation > 0xFFFFFFFFULL) {
      return unexpected(FieldbusError::timing_overflow);
    }

    ProfibusTiming timing{};
    timing.baud = baud;
    timing.t_bit_ns = bit_ns;
    timing.stations = stations;
    timing.telegram_bits = telegram_bits;
    timing.t_slot_bits = slot;
    timing.t_sdr_bits = sdr;
    timing.t_idt_bits = kSyncBits;
    timing.t_idt2_bits = kIdle2Bits;
    timing.t_token_bits = kTokenBits;
    timing.t_tr_bits = static_cast<u32>(rotation);
    timing.t_trr_bits = ttr_bits;
    return timing;
  }

  [[nodiscard]] constexpr Expected<void, FieldbusError> add_station(
      u8 address, bool active) noexcept {
    if (address > kMaxStationAddress) {
      return unexpected(FieldbusError::bad_address);
    }
    for (usize index = 0U; index < kMaxStations; ++index) {
      if (stations_[index].present &&
          stations_[index].address == address) {
        return unexpected(FieldbusError::duplicate_station);
      }
    }
    for (usize index = 0U; index < kMaxStations; ++index) {
      if (!stations_[index].present) {
        stations_[index].address = address;
        stations_[index].active = active;
        stations_[index].present = true;
        station_count_ = static_cast<u16>(station_count_ + 1U);
        if (active) {
          active_count_ = static_cast<u16>(active_count_ + 1U);
        }
        return {};
      }
    }
    return unexpected(FieldbusError::station_table_full);
  }

  // Admit a timing only if the worst-case rotation fits the target. The
  // transition to W_TOKEN is the point at which the master may listen for
  // the token; no user telegram is sent from W_START.
  [[nodiscard]] constexpr Expected<void, FieldbusError> admit(
      const ProfibusTiming& timing) noexcept {
    if (timing.stations == 0U || timing.telegram_bits == 0U ||
        timing.t_trr_bits == 0U) {
      return unexpected(FieldbusError::bad_length);
    }
    if (timing.t_slot_bits < timing.t_sdr_bits) {
      return unexpected(FieldbusError::slot_too_small);
    }
    if (timing.t_tr_bits > timing.t_trr_bits) {
      return unexpected(FieldbusError::ttr_exceeded);
    }
    timing_ = timing;
    state_ = ProfibusMasterState::w_token;
    rotation_bits_ = 0U;
    retries_ = 0U;
    return {};
  }

  [[nodiscard]] constexpr Expected<void, FieldbusError> receive_token(
      u32 rotation_bits) noexcept {
    if (state_ != ProfibusMasterState::w_token) {
      return unexpected(FieldbusError::bad_state);
    }
    if (rotation_bits == 0U) {
      rotation_bits_ = 0U;
    } else {
      rotation_bits_ = rotation_bits;
    }
    state_ = ProfibusMasterState::w_user;
    retries_ = 0U;
    return {};
  }

  // High-priority cycles are allowed even when the rotation has consumed the
  // whole target; low-priority cycles are not. The budget below is the
  // simplest executable form of that rule.
  [[nodiscard]] constexpr Expected<void, FieldbusError> use_token(
      u32 bits) noexcept {
    if (state_ != ProfibusMasterState::w_user) {
      return unexpected(FieldbusError::bad_state);
    }
    const u32 budget = (rotation_bits_ < timing_.t_trr_bits)
                           ? (timing_.t_trr_bits - rotation_bits_)
                           : 0U;
    if (bits > budget) {
      return unexpected(FieldbusError::token_hold_exceeded);
    }
    rotation_bits_ = rotation_bits_ + bits;
    return {};
  }

  [[nodiscard]] constexpr Expected<u8, FieldbusError> pass_token() noexcept {
    if (state_ != ProfibusMasterState::w_user) {
      return unexpected(FieldbusError::bad_state);
    }
    const Expected<u8, FieldbusError> next = next_active(own_address_);
    if (!next) {
      return unexpected(next.error());
    }
    token_target_ = next.value();
    state_ = ProfibusMasterState::w_ctrl;
    return token_target_;
  }

  [[nodiscard]] constexpr Expected<void, FieldbusError> token_passed()
      noexcept {
    if (state_ != ProfibusMasterState::w_ctrl) {
      return unexpected(FieldbusError::bad_state);
    }
    state_ = ProfibusMasterState::w_token;
    retries_ = 0U;
    return {};
  }

  [[nodiscard]] constexpr Expected<void, FieldbusError> token_failed()
      noexcept {
    if (state_ != ProfibusMasterState::w_ctrl) {
      return unexpected(FieldbusError::bad_state);
    }
    retries_ = static_cast<u8>(retries_ + 1U);
    if (retries_ > kRetryLimit) {
      state_ = ProfibusMasterState::w_start;
      return unexpected(FieldbusError::retry_exhausted);
    }
    return {};
  }

  [[nodiscard]] constexpr Expected<u8, FieldbusError> next_active(
      u8 from) const noexcept {
    if (active_count_ == 0U) {
      return unexpected(FieldbusError::no_active_station);
    }
    for (u16 step = 1U; step <= 126U; ++step) {
      const u8 candidate =
          static_cast<u8>((static_cast<u16>(from) + step) % 126U);
      for (usize index = 0U; index < kMaxStations; ++index) {
        if (stations_[index].present && stations_[index].active &&
            stations_[index].address == candidate) {
          return candidate;
        }
      }
    }
    return unexpected(FieldbusError::no_active_station);
  }

  [[nodiscard]] constexpr ProfibusMasterState state() const noexcept {
    return state_;
  }

  [[nodiscard]] constexpr u8 own_address() const noexcept {
    return own_address_;
  }

  [[nodiscard]] constexpr u8 token_target() const noexcept {
    return token_target_;
  }

  [[nodiscard]] constexpr u16 station_count() const noexcept {
    return station_count_;
  }

  [[nodiscard]] constexpr u16 active_count() const noexcept {
    return active_count_;
  }

  [[nodiscard]] constexpr u32 rotation_bits() const noexcept {
    return rotation_bits_;
  }

  [[nodiscard]] constexpr u8 retries() const noexcept { return retries_; }

  [[nodiscard]] constexpr const ProfibusTiming& timing() const noexcept {
    return timing_;
  }

 private:
  [[nodiscard]] static constexpr bool supported_baud(u32 baud) noexcept {
    return baud == 9600U || baud == 19200U || baud == 93750U ||
           baud == 187500U || baud == 500000U || baud == 1500000U ||
           baud == 3000000U || baud == 6000000U || baud == 12000000U;
  }

  [[nodiscard]] static constexpr u32 slot_bits(u32 baud) noexcept {
    if (baud <= 187500U) {
      return 100U;
    }
    if (baud == 500000U) {
      return 200U;
    }
    if (baud == 1500000U) {
      return 300U;
    }
    if (baud == 3000000U) {
      return 400U;
    }
    if (baud == 6000000U) {
      return 600U;
    }
    return 1000U;  // 12 Mbit/s
  }

  [[nodiscard]] static constexpr u32 sdr_bits(u32 baud) noexcept {
    if (baud <= 187500U) {
      return 60U;
    }
    if (baud == 500000U) {
      return 100U;
    }
    if (baud == 1500000U) {
      return 150U;
    }
    if (baud == 3000000U) {
      return 250U;
    }
    if (baud == 6000000U) {
      return 450U;
    }
    return 800U;  // 12 Mbit/s
  }

  u8 own_address_;
  ProfibusMasterState state_;
  std::array<ProfibusStation, kMaxStations> stations_;
  u16 station_count_;
  u16 active_count_;
  ProfibusTiming timing_;
  u32 rotation_bits_;
  u8 retries_;
  u8 token_target_;
};

enum class MbpGasGroup : u8 {
  iic = 0,  // hydrogen, the most demanding group
  iib       // ethylene
};

// A PROFIBUS PA / MBP segment description. The lengths are metres, the
// currents are milliamperes, and the loop resistance is ohms per kilometre
// for the go-and-return path.
struct MbpSegment {
  u16 devices;
  u16 device_current_ma;
  u16 trunk_length_m;
  u16 max_spur_m;
  u16 total_spur_m;
  u16 loop_resistance_ohm_per_km;
  u8 terminators;
  MbpGasGroup gas_group;
};

// MBP intrinsic-safety budget. The constants are the FISCO entity parameters
// used throughout the chapter: 17.5 V maximum source voltage, 380 mA for IIC
// or 460 mA for IIB, and 5.32 W maximum source power. The minimum device
// voltage is the 9 V PA floor.
class MbpSafety {
 public:
  static constexpr u32 kBaud = 31250U;
  static constexpr u16 kTerminationOhm = 100U;
  // 1.1 mH per kilometre is the conservative lumped cable inductance used by
  // the FISCO screening calculation; the 100 ohm terminator itself is a
  // resistor in series with 1 uF, not an inductor.
  static constexpr u16 kCableInductanceUhPerKm = 1100U;
  static constexpr u16 kTerminationCapacitanceNf = 1000U;
  static constexpr u16 kMaxDevices = 32U;
  static constexpr u16 kMaxSpurM = 30U;
  static constexpr u16 kMaxTotalSpurM = 60U;
  static constexpr u16 kFiscoTrunkMaxM = 1000U;
  static constexpr u16 kPaTrunkMaxM = 1900U;
  static constexpr u32 kSupplyVoltageMv = 17500U;
  static constexpr u32 kMinDeviceVoltageMv = 9000U;
  static constexpr u32 kMaxPowerMw = 5320U;

  [[nodiscard]] static constexpr u16 max_current_ma(
      MbpGasGroup group) noexcept {
    return (group == MbpGasGroup::iic) ? 380U : 460U;
  }

  [[nodiscard]] static constexpr u16 max_trunk_m(
      MbpGasGroup group) noexcept {
    return (group == MbpGasGroup::iic) ? kFiscoTrunkMaxM : kPaTrunkMaxM;
  }

  // A screening limit, not a substitute for the certified FISCO assessment:
  // the cable inductance stores 0.5 * L * I^2, and the result is compared
  // with a conservative spark-energy floor for the gas group. Hydrogen (IIC)
  // is the demanding case at 17 uJ; ethylene (IIB) is 70 uJ.
  [[nodiscard]] static constexpr u32 gas_energy_limit_uj(
      MbpGasGroup group) noexcept {
    return (group == MbpGasGroup::iic) ? 17U : 70U;
  }

  [[nodiscard]] static constexpr u32 cable_energy_uj(
      u32 current_ma, u32 length_m) noexcept {
    const u64 inductance_uh = static_cast<u64>(kCableInductanceUhPerKm) *
                              static_cast<u64>(length_m) / 1000U;
    const u64 numerator = inductance_uh * static_cast<u64>(current_ma) *
                          static_cast<u64>(current_ma);
    return static_cast<u32>(numerator / 2000000ULL);
  }

  // I_seg = n * I_device. Leakage and termination current are deliberately
  // left to the installer's margin; the check below uses the device sum as
  // the load that the source must sustain.
  [[nodiscard]] static constexpr u32 segment_current_ma(
      const MbpSegment& segment) noexcept {
    return static_cast<u32>(segment.devices) *
           static_cast<u32>(segment.device_current_ma);
  }

  // V_far = U_s - I_seg * R_loop * L / 1000, with I in mA, R in ohm/km,
  // and L in metres. The product mA * ohm is mV.
  [[nodiscard]] static constexpr Expected<u32, FieldbusError>
  far_end_voltage_mv(const MbpSegment& segment) noexcept {
    const u32 current = segment_current_ma(segment);
    const u32 length = static_cast<u32>(segment.trunk_length_m) +
                       static_cast<u32>(segment.total_spur_m);
    const u64 drop = static_cast<u64>(current) *
                     static_cast<u64>(segment.loop_resistance_ohm_per_km) *
                     static_cast<u64>(length) / 1000U;
    if (drop >= static_cast<u64>(kSupplyVoltageMv)) {
      return unexpected(FieldbusError::voltage_out_of_range);
    }
    return static_cast<u32>(static_cast<u64>(kSupplyVoltageMv) - drop);
  }

  [[nodiscard]] static constexpr Expected<void, FieldbusError> check(
      const MbpSegment& segment) noexcept {
    if (segment.devices == 0U || segment.devices > kMaxDevices ||
        segment.device_current_ma == 0U) {
      return unexpected(FieldbusError::bad_length);
    }
    if (segment.terminators != 2U) {
      return unexpected(FieldbusError::bad_termination);
    }
    if (segment.max_spur_m > kMaxSpurM ||
        segment.total_spur_m > kMaxTotalSpurM) {
      return unexpected(FieldbusError::spur_too_long);
    }
    if (segment.trunk_length_m > max_trunk_m(segment.gas_group)) {
      return unexpected(FieldbusError::cable_too_long);
    }

    const u32 current = segment_current_ma(segment);
    if (current > static_cast<u32>(max_current_ma(segment.gas_group))) {
      return unexpected(FieldbusError::current_over_budget);
    }

    const u64 power_mw = static_cast<u64>(kSupplyVoltageMv) *
                         static_cast<u64>(current) / 1000U;
    if (power_mw > static_cast<u64>(kMaxPowerMw)) {
      return unexpected(FieldbusError::energy_over_limit);
    }
    const u32 cable_length = static_cast<u32>(segment.trunk_length_m) +
                             static_cast<u32>(segment.total_spur_m);
    if (cable_energy_uj(current, cable_length) >
        gas_energy_limit_uj(segment.gas_group)) {
      return unexpected(FieldbusError::energy_over_limit);
    }

    const Expected<u32, FieldbusError> voltage =
        far_end_voltage_mv(segment);
    if (!voltage) {
      return unexpected(voltage.error());
    }
    if (voltage.value() < kMinDeviceVoltageMv) {
      return unexpected(FieldbusError::voltage_out_of_range);
    }
    return {};
  }
};

}  // namespace embedded::proto::fieldbus