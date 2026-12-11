#pragma once
// ---------------------------------------------------------------------------
//  HART / FieldComm — Bell 202 FSK, the HART frame, and burst mode.
//
//  The header is the single source of truth for four things a HART loop must
//  settle before a measurement can be trusted:
//
//    1. whether the loop supply can drive the transmitter at the worst-case
//       current through the sense resistor and the cable;
//    2. whether the phase-continuous Bell 202 modulator produces a tone that
//       a two-tone correlator can slice bit by bit;
//    3. whether a received byte sequence is a well-formed HART frame whose XOR
//       checksum covers delimiter, address, command, count, and data;
//    4. whether a burst-mode publisher is on schedule, late, or finished.
//
//  All arithmetic is integer; the phase accumulator counts 1/96 of a cycle and
//  the demodulator correlates against a quarter-wave cosine table. There is no
//  floating point, no heap, no global mutable state, and no exception.
//
//  MISRA C++:2023 intent: explicit-width types, explicit narrowing at every
//  boundary, no pointer arithmetic, no reinterpret_cast, no dynamic storage,
//  no virtual dispatch. Every fallible operation returns Expected.
// ---------------------------------------------------------------------------

#include <array>
#include <cstddef>
#include <span>

#include "embedded/expected.hpp"
#include "embedded/types.hpp"
#include "fieldbus/fieldbus_types.hpp"

namespace embedded::proto::fieldbus {

// HART wire constants. A HART character is 11 bits on the line: one start bit,
// eight data bits (least significant first), one odd-parity bit, and one stop
// bit. The bit rate is fixed at 1200 bit/s for the FSK layer.
inline constexpr u32 kHartBitRate = 1200u;
inline constexpr u32 kHartCharacterBits = 11u;
inline constexpr u32 kHartCharacterTimeUs = 9167u;  // 11 / 1200 s, rounded

// Frame limits. The book's receiver stores at most 32 data bytes, which is
// above the 25-byte payload of the standard command set and keeps the frame
// object small enough for a Cortex-M4 stack.
inline constexpr usize kHartMaxDataBytes = 32u;
inline constexpr usize kHartMaxFrameBytes = 64u;
inline constexpr u8 kHartMinPreamble = 5u;
inline constexpr u8 kHartMaxPreamble = 20u;

// Delimiter codes. Bits 2:0 select the frame type, bit 7 selects the address
// size, bits 6:5 are expansion bytes, and bits 4:3 are the physical layer.
inline constexpr u8 kHartDelimiterBurst = 0x01u;
inline constexpr u8 kHartDelimiterRequest = 0x02u;
inline constexpr u8 kHartDelimiterResponse = 0x06u;
inline constexpr u8 kHartDelimiterLong = 0x80u;
inline constexpr u8 kHartDelimiterReservedMask = 0x78u;
// HART 6/7 use a six-bit polling address (0 to 63). HART 5 used the lower four
// bits and transmitted zero in bits 5:4, so a six-bit parser accepts every
// HART 5 address as well; the two extra bits are simply zero on a HART 5 loop.
inline constexpr u8 kHartShortAddressMask = 0x3Fu;
inline constexpr u64 kHartLongAddressLimit = (1ull << 38);

// The logical frame after the physical layer has removed the preamble and the
// character framing. `address` holds the 6-bit polling address for a short
// frame or the 38-bit manufacturer/device-type/device-id tuple for a long
// frame. `checksum` is the received value; parse recomputes it.
struct HartFrame {
  u8 preamble_count{0};
  u8 delimiter{0};
  u64 address{0};
  u8 command{0};
  u8 byte_count{0};
  std::array<u8, kHartMaxDataBytes> data{};
  u8 checksum{0};
  bool primary_master{false};
  bool burst_mode{false};

  [[nodiscard]] constexpr bool long_address() const noexcept {
    return (delimiter & kHartDelimiterLong) != 0u;
  }

  [[nodiscard]] constexpr bool burst_frame() const noexcept {
    return (delimiter & 0x07u) == kHartDelimiterBurst;
  }

  [[nodiscard]] constexpr bool slave_to_master() const noexcept {
    return (delimiter & 0x07u) == kHartDelimiterResponse;
  }

  [[nodiscard]] constexpr usize address_bytes() const noexcept {
    return long_address() ? 5u : 1u;
  }

  [[nodiscard]] constexpr usize wire_bytes() const noexcept {
    return static_cast<usize>(preamble_count) + address_bytes() + 4u +
           static_cast<usize>(byte_count);
  }
};

// The delimiter a transmitter should place in a HART 5/6/7 asynchronous frame.
// Burst is a frame type, not a modifier: a burst frame uses code 001 and a
// request or response uses 010 or 110.
[[nodiscard]] constexpr u8 hart_delimiter(bool long_address,
                                          bool slave_to_master,
                                          bool burst) noexcept {
  u8 code = kHartDelimiterRequest;
  if (burst) {
    code = kHartDelimiterBurst;
  } else if (slave_to_master) {
    code = kHartDelimiterResponse;
  }
  if (long_address) {
    code = static_cast<u8>(code | kHartDelimiterLong);
  }
  return code;
}

// A delimiter is valid when the frame-type code is one of the three defined
// values and the expansion and physical-layer fields are zero, which is the
// asynchronous 4-20 mA physical layer of HART 5/6/7.
[[nodiscard]] constexpr bool hart_delimiter_valid(u8 delimiter) noexcept {
  const u8 type = static_cast<u8>(delimiter & 0x07u);
  const bool type_ok = (type == kHartDelimiterBurst) ||
                       (type == kHartDelimiterRequest) ||
                       (type == kHartDelimiterResponse);
  const bool reserved_ok =
      (delimiter & kHartDelimiterReservedMask) == 0u;
  return type_ok && reserved_ok;
}

// Command classes defined by the FieldComm Group command summary. Universal
// commands are implemented by every device, common-practice commands by most,
// and device-specific commands only by the device family named in the long
// address. Codes 31 and 127 are reserved.
enum class HartCommandClass : u8 {
  universal = 0,
  common_practice,
  device_specific,
  reserved
};

struct HartCommand {
  u8 number{0};
  HartCommandClass command_class{HartCommandClass::reserved};
};

[[nodiscard]] constexpr HartCommandClass hart_command_class(
    u8 number) noexcept {
  if (number <= 30u || number == 38u || number == 48u) {
    return HartCommandClass::universal;
  }
  if (number >= 32u && number <= 126u) {
    return HartCommandClass::common_practice;
  }
  if (number >= 128u) {
    return HartCommandClass::device_specific;
  }
  return HartCommandClass::reserved;
}

[[nodiscard]] constexpr HartCommand hart_command(u8 number) noexcept {
  return HartCommand{number, hart_command_class(number)};
}

// The DC loop budget. The transmitter is a current sink: the supply pushes the
// loop current through the sense resistor, the cable, the barriers, and the
// transmitter. The transmitter needs a minimum terminal voltage, so the largest
// admissible loop resistance follows from the supply voltage, that minimum, and
// the worst-case current. Units are millivolts, microamperes, and milliohms so
// that the 24 V / 250 ohm example stays exact in integers.
struct HartLoopBudget {
  u32 supply_mv{24000u};
  u32 transmitter_min_mv{12000u};
  u32 max_current_ua{22000u};

  [[nodiscard]] constexpr Expected<u32, FieldbusError>
  max_loop_milliohm() const noexcept {
    if (supply_mv <= transmitter_min_mv || max_current_ua == 0u) {
      return unexpected(FieldbusError::bad_length);
    }
    const u64 numerator =
        static_cast<u64>(supply_mv - transmitter_min_mv) * 1'000'000ull;
    return static_cast<u32>(numerator / static_cast<u64>(max_current_ua));
  }

  [[nodiscard]] constexpr Expected<u32, FieldbusError>
  margin_mv(u32 loop_milliohm, u32 current_ua) const noexcept {
    if (loop_milliohm == 0u || current_ua == 0u) {
      return unexpected(FieldbusError::bad_length);
    }
    const u64 drop_mv = (static_cast<u64>(loop_milliohm) *
                         static_cast<u64>(current_ua)) /
                        1'000'000ull;
    if (drop_mv >= static_cast<u64>(supply_mv)) {
      return unexpected(FieldbusError::bad_length);
    }
    const u64 terminal_mv = static_cast<u64>(supply_mv) - drop_mv;
    if (terminal_mv <= static_cast<u64>(transmitter_min_mv)) {
      return unexpected(FieldbusError::bad_length);
    }
    return static_cast<u32>(terminal_mv -
                            static_cast<u64>(transmitter_min_mv));
  }
};

// Frame parsing and generation. parse() consumes the bytes after the UART has
// stripped start, parity, and stop bits; encode() produces the same byte
// sequence with a preamble and a checksum. The checksum is the XOR of every
// byte from the delimiter through the last data byte, so the preamble is
// excluded and its length does not change the result.
class HartModem {
 public:
  [[nodiscard]] static constexpr u8 checksum(
      std::span<const u8> from_delimiter) noexcept {
    u8 value = 0u;
    for (const u8 byte : from_delimiter) {
      value = static_cast<u8>(value ^ byte);
    }
    return value;
  }

  [[nodiscard]] static constexpr Expected<HartFrame, FieldbusError>
  parse(std::span<const u8> bytes) noexcept {
    usize index = 0u;
    while (index < bytes.size() && bytes[index] == 0xFFu) {
      ++index;
    }
    if (index < static_cast<usize>(kHartMinPreamble)) {
      return unexpected(FieldbusError::preamble_short);
    }
    if (index > static_cast<usize>(kHartMaxPreamble)) {
      return unexpected(FieldbusError::bad_length);
    }
    if (index >= bytes.size()) {
      return unexpected(FieldbusError::bad_delimiter);
    }

    const u8 delimiter = bytes[index];
    if (!hart_delimiter_valid(delimiter)) {
      return unexpected(FieldbusError::bad_delimiter);
    }
    const bool long_address =
        (delimiter & kHartDelimiterLong) != 0u;
    const usize address_bytes = long_address ? 5u : 1u;
    if (bytes.size() - index < address_bytes + 4u) {
      return unexpected(FieldbusError::bad_length);
    }

    HartFrame frame{};
    frame.preamble_count = static_cast<u8>(index);
    frame.delimiter = delimiter;

    const usize address_index = index + 1u;
    if (long_address) {
      const u8 first = bytes[address_index];
      frame.primary_master = (first & 0x80u) != 0u;
      frame.burst_mode = (first & 0x40u) != 0u;
      frame.address =
          (static_cast<u64>(first & 0x3Fu) << 32) |
          (static_cast<u64>(bytes[address_index + 1u]) << 24) |
          (static_cast<u64>(bytes[address_index + 2u]) << 16) |
          (static_cast<u64>(bytes[address_index + 3u]) << 8) |
          static_cast<u64>(bytes[address_index + 4u]);
    } else {
      const u8 short_address = bytes[address_index];
      frame.primary_master = (short_address & 0x80u) != 0u;
      frame.burst_mode = (short_address & 0x40u) != 0u;
      frame.address = static_cast<u64>(short_address & kHartShortAddressMask);
    }

    const usize command_index = address_index + address_bytes;
    const usize count_index = command_index + 1u;
    frame.command = bytes[command_index];
    frame.byte_count = bytes[count_index];
    if (frame.byte_count > static_cast<u8>(kHartMaxDataBytes)) {
      return unexpected(FieldbusError::bad_length);
    }

    const usize data_index = count_index + 1u;
    const usize count = static_cast<usize>(frame.byte_count);
    const usize checksum_index = data_index + count;
    if (checksum_index >= bytes.size()) {
      return unexpected(FieldbusError::bad_length);
    }
    if (bytes.size() - index != address_bytes + 4u + count) {
      return unexpected(FieldbusError::bad_length);
    }

    for (usize k = 0u; k < count; ++k) {
      frame.data[k] = bytes[data_index + k];
    }
    frame.checksum = bytes[checksum_index];
    const u8 computed = checksum(
        bytes.subspan(index, checksum_index - index));
    if (computed != frame.checksum) {
      return unexpected(FieldbusError::bad_checksum);
    }
    return frame;
  }

  [[nodiscard]] static constexpr Expected<usize, FieldbusError>
  encode(const HartFrame& frame, std::span<u8> out) noexcept {
    if (frame.preamble_count < kHartMinPreamble) {
      return unexpected(FieldbusError::preamble_short);
    }
    if (frame.preamble_count > kHartMaxPreamble ||
        frame.byte_count > static_cast<u8>(kHartMaxDataBytes)) {
      return unexpected(FieldbusError::bad_length);
    }
    if (!hart_delimiter_valid(frame.delimiter)) {
      return unexpected(FieldbusError::bad_delimiter);
    }
    if (frame.long_address()) {
      if (frame.address >= kHartLongAddressLimit) {
        return unexpected(FieldbusError::bad_address);
      }
    } else if (frame.address > static_cast<u64>(kHartShortAddressMask)) {
      return unexpected(FieldbusError::bad_address);
    }

    const usize total = frame.wire_bytes();
    if (out.size() < total) {
      return unexpected(FieldbusError::bad_length);
    }

    usize index = 0u;
    for (u8 k = 0u; k < frame.preamble_count; ++k) {
      out[index] = 0xFFu;
      ++index;
    }
    const usize delimiter_index = index;
    out[index] = frame.delimiter;
    ++index;

    if (frame.long_address()) {
      out[index] = static_cast<u8>(
          0x3Fu & static_cast<u8>(frame.address >> 32));
      out[index] = static_cast<u8>(out[index] |
                                   (frame.primary_master ? 0x80u : 0u) |
                                   (frame.burst_mode ? 0x40u : 0u));
      ++index;
      out[index] = static_cast<u8>((frame.address >> 24) & 0xFFu);
      ++index;
      out[index] = static_cast<u8>((frame.address >> 16) & 0xFFu);
      ++index;
      out[index] = static_cast<u8>((frame.address >> 8) & 0xFFu);
      ++index;
      out[index] = static_cast<u8>(frame.address & 0xFFu);
      ++index;
    } else {
      out[index] = static_cast<u8>(
          static_cast<u8>(frame.address & kHartShortAddressMask) |
          (frame.primary_master ? 0x80u : 0u) |
          (frame.burst_mode ? 0x40u : 0u));
      ++index;
    }

    out[index] = frame.command;
    ++index;
    out[index] = frame.byte_count;
    ++index;
    const usize count = static_cast<usize>(frame.byte_count);
    for (usize k = 0u; k < count; ++k) {
      out[index] = frame.data[k];
      ++index;
    }
    const u8 sum = checksum(out.subspan(delimiter_index,
                                        index - delimiter_index));
    out[index] = sum;
    ++index;
    return index;
  }
};

// Bell 202 FSK. The mark tone is 1200 Hz (logic 1), the space tone 2200 Hz
// (logic 0), and the bit rate is 1200 bit/s. The phase accumulator counts a
// cycle in 96 steps, so the mark advances 96/SamplesPerBit steps per sample
// and the space advances 96*2200/(1200*SamplesPerBit) steps. SamplesPerBit may
// be 8 (9600 sample/s) or 16 (19200 sample/s); both keep the two increments
// integral, which is what makes the modulator and the correlator exact.
//
// encode() writes a square-wave sample stream (+1 or -1) whose phase is
// continuous across every bit and byte boundary. A reset of the phase at a bit
// boundary would create a step in the waveform and splatter energy into the
// other tone, which a band-pass receiver hears as a false symbol. decode()
// assumes the caller has recovered bit timing, evaluates the two tones over one
// bit window with a quadrature correlator, and picks the larger energy.
template <u32 SamplesPerBit = 8u>
class Bell202Fsk {
 public:
  static_assert(SamplesPerBit == 8u || SamplesPerBit == 16u,
                "Bell202Fsk supports 8 or 16 samples per bit");

  static constexpr u32 kMarkHz = 1200u;
  static constexpr u32 kSpaceHz = 2200u;
  static constexpr u32 kBitRate = 1200u;
  static constexpr u32 kSamplesPerBit = SamplesPerBit;
  static constexpr u32 kSampleRateHz = kBitRate * SamplesPerBit;
  static constexpr u32 kPhaseSteps = 96u;
  static constexpr u32 kMarkStep = kPhaseSteps / SamplesPerBit;
  static constexpr u32 kSpaceStep =
      (kPhaseSteps * kSpaceHz) / kSampleRateHz;
  static constexpr u32 kMarkCyclesPerBitMilli = 1000u;
  static constexpr u32 kSpaceCyclesPerBitMilli =
      (1000u * kSpaceHz) / kBitRate;
  static constexpr usize kSamplesPerByte = 8u * SamplesPerBit;

  // A matched square wave produces a correlator magnitude near 0.6 N 1024.
  // The threshold at 0.25 N 1024 is a guard of about 8 dB below the weakest valid
  // symbol and far above the cross-tone leakage of the other frequency.
  static constexpr i64 kMinToneEnergy =
      static_cast<i64>(SamplesPerBit) * 256ll *
      static_cast<i64>(SamplesPerBit) * 256ll;

  [[nodiscard]] static constexpr Expected<usize, FieldbusError>
  encode(std::span<const u8> bytes, std::span<i8> samples) noexcept {
    if (bytes.size() > samples.size() / kSamplesPerByte) {
      return unexpected(FieldbusError::bad_length);
    }
    const usize total = bytes.size() * kSamplesPerByte;
    u32 phase = 0u;
    usize index = 0u;
    for (usize b = 0u; b < bytes.size(); ++b) {
      const u32 value = static_cast<u32>(bytes[b]);
      for (u32 bit = 0u; bit < 8u; ++bit) {
        const u32 step =
            ((value >> bit) & 1u) != 0u ? kMarkStep : kSpaceStep;
        for (u32 n = 0u; n < SamplesPerBit; ++n) {
          samples[index] =
              phase < 48u ? static_cast<i8>(1) : static_cast<i8>(-1);
          ++index;
          phase = (phase + step) % kPhaseSteps;
        }
      }
    }
    return total;
  }

  [[nodiscard]] static constexpr Expected<usize, FieldbusError>
  decode(std::span<const i8> samples, std::span<u8> bytes) noexcept {
    if (samples.size() % kSamplesPerByte != 0u) {
      return unexpected(FieldbusError::bad_length);
    }
    const usize count = samples.size() / kSamplesPerByte;
    if (bytes.size() < count) {
      return unexpected(FieldbusError::bad_length);
    }

    for (usize b = 0u; b < count; ++b) {
      u32 value = 0u;
      for (usize bit = 0u; bit < 8u; ++bit) {
        i32 mark_i = 0;
        i32 mark_q = 0;
        i32 space_i = 0;
        i32 space_q = 0;
        const usize base =
            b * kSamplesPerByte +
            bit * static_cast<usize>(SamplesPerBit);
        for (u32 n = 0u; n < SamplesPerBit; ++n) {
          const i32 sample = static_cast<i32>(samples[base + n]);
          const u32 mark_phase = (kMarkStep * n) % kPhaseSteps;
          const u32 space_phase = (kSpaceStep * n) % kPhaseSteps;
          mark_i += sample * bell202_cos(mark_phase);
          mark_q += sample * bell202_sin(mark_phase);
          space_i += sample * bell202_cos(space_phase);
          space_q += sample * bell202_sin(space_phase);
        }
        const i64 mark_energy =
            static_cast<i64>(mark_i) * mark_i +
            static_cast<i64>(mark_q) * mark_q;
        const i64 space_energy =
            static_cast<i64>(space_i) * space_i +
            static_cast<i64>(space_q) * space_q;
        if (mark_energy < kMinToneEnergy && space_energy < kMinToneEnergy) {
          return unexpected(FieldbusError::tone_invalid);
        }
        if (mark_energy >= space_energy) {
          value |= (1u << bit);
        }
      }
      bytes[b] = static_cast<u8>(value);
    }
    return count;
  }

  [[nodiscard]] static constexpr i32 bell202_cos(u32 phase) noexcept {
    const u32 step = phase % kPhaseSteps;
    const u32 quadrant = step / 24u;
    const u32 j = step % 24u;
    if (quadrant == 0u) {
      return static_cast<i32>(kBell202QuarterCos[j]);
    }
    if (quadrant == 1u) {
      return -static_cast<i32>(kBell202QuarterCos[24u - j]);
    }
    if (quadrant == 2u) {
      return -static_cast<i32>(kBell202QuarterCos[j]);
    }
    return static_cast<i32>(kBell202QuarterCos[24u - j]);
  }

  [[nodiscard]] static constexpr i32 bell202_sin(u32 phase) noexcept {
    return bell202_cos((phase + 72u) % kPhaseSteps);
  }

 private:
  // Cosine of 2*pi*j/96 for j = 0 to 24, scaled by 1024. The remaining
  // quadrants are reflections, so the whole cycle costs 25 constants.
  static constexpr std::array<i16, 25u> kBell202QuarterCos{
      1024, 1022, 1015, 1004, 989, 971, 946, 918, 887, 851, 813, 770,
      724,  675,  623,  569,  512, 453, 392, 329, 265, 200, 134, 67, 0};
};

// Burst-mode publisher. A master arms burst mode with a command; the field
// device then sends the same response every update period until the master
// interrupts it with a new command. The state is stored, never inferred from a
// timestamp comparison scattered through the caller.
enum class HartBurstState : u8 {
  idle = 0,
  waiting,
  transmitting,
  complete
};

class HartBurstMode {
 public:
  constexpr HartBurstMode(u32 update_period_us,
                          u32 frame_duration_us,
                          u8 repetitions) noexcept
      : update_period_us_{update_period_us},
        frame_duration_us_{frame_duration_us},
        repetitions_{repetitions} {}

  [[nodiscard]] constexpr bool configured() const noexcept {
    return update_period_us_ != 0u && frame_duration_us_ != 0u &&
           frame_duration_us_ <= update_period_us_ && repetitions_ != 0u;
  }

  [[nodiscard]] constexpr Expected<HartBurstState, FieldbusError>
  start(u64 now_us) noexcept {
    if (!configured()) {
      return unexpected(FieldbusError::bad_length);
    }
    state_ = HartBurstState::waiting;
    sent_ = 0u;
    next_due_us_ = now_us + static_cast<u64>(update_period_us_);
    last_now_us_ = now_us;
    return state_;
  }

  [[nodiscard]] constexpr Expected<HartBurstState, FieldbusError>
  step(u64 now_us) noexcept {
    if (!configured()) {
      return unexpected(FieldbusError::bad_length);
    }
    if (now_us < last_now_us_) {
      return unexpected(FieldbusError::timeout);
    }
    last_now_us_ = now_us;

    switch (state_) {
      case HartBurstState::idle:
        return state_;
      case HartBurstState::complete:
        return state_;
      case HartBurstState::waiting:
        if (now_us < next_due_us_) {
          return state_;
        }
        if (now_us > next_due_us_ + static_cast<u64>(frame_duration_us_)) {
          u64 due = next_due_us_;
          do {
            due += static_cast<u64>(update_period_us_);
          } while (due <= now_us);
          next_due_us_ = due;
          return unexpected(FieldbusError::timeout);
        }
        state_ = HartBurstState::transmitting;
        tx_end_us_ = next_due_us_ + static_cast<u64>(frame_duration_us_);
        return state_;
      case HartBurstState::transmitting:
        if (now_us < tx_end_us_) {
          return state_;
        }
        ++sent_;
        if (sent_ >= repetitions_) {
          state_ = HartBurstState::complete;
          return state_;
        }
        state_ = HartBurstState::waiting;
        next_due_us_ += static_cast<u64>(update_period_us_);
        return state_;
    }
    return unexpected(FieldbusError::timeout);
  }

  [[nodiscard]] constexpr HartBurstState state() const noexcept {
    return state_;
  }

  [[nodiscard]] constexpr u32 update_period_us() const noexcept {
    return update_period_us_;
  }

  [[nodiscard]] constexpr u64 next_due_us() const noexcept {
    return next_due_us_;
  }

  [[nodiscard]] constexpr u8 sent() const noexcept {
    return sent_;
  }

 private:
  u32 update_period_us_{0};
  u32 frame_duration_us_{0};
  u64 next_due_us_{0};
  u64 tx_end_us_{0};
  u64 last_now_us_{0};
  u8 repetitions_{0};
  u8 sent_{0};
  HartBurstState state_{HartBurstState::idle};
};

}  // namespace embedded::proto::fieldbus