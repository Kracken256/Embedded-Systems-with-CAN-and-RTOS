#pragma once
// ---------------------------------------------------------------------------
//  UART / RS-485 framing: baud-rate solving, the oversampled sample-point
//  arithmetic, the half-duplex DE/RE turnaround budget, and COBS
//  byte-stuffing.
//
//  The header answers one question that the shared SerialConfig cannot: does a
//  baud-rate tuple place every sample point inside the same bit over the whole
//  frame, including the systematic prescaler error and the relative drift of
//  two nodes at opposite deviations? It also answers the byte-level questions
//  that follow: does the receiver frame a character from the sampled bits, does
//  the transceiver enable in time to hear the first character, and does a COBS
//  frame survive a lost byte?
//
//  All operations are constexpr, allocation-free, and exception-free. The
//  baud-rate search is O(1): at most 31 sample ticks per call, independent of
//  the clock. The COBS codec is O(N) in the payload length.
//
//  MISRA C++:2023 intent: explicit-width types, explicit narrowing, no dynamic
//  storage, no exception, no RTTI, no magic number without a name.
// ---------------------------------------------------------------------------

#include <array>

#include "embedded/expected.hpp"
#include "embedded/types.hpp"
#include "serial/serial_types.hpp"

namespace embedded::hal::serial {

// ---------------------------------------------------------------------------
//  Baud-rate solution.
//
//  The prescaler is fractional: the register holds 16 times the functional
//  prescaler, so a 16 MHz clock can produce 115.2 kbit/s even though the
//  division leaves a remainder. The remainder is a systematic rate error that
//  must be included in the end-to-end rate difference between the two nodes.
// ---------------------------------------------------------------------------

inline constexpr u32 kUartPrescalerFractionScale = 16u;
inline constexpr u16 kUartPermilleScale = 1'000u;
inline constexpr u32 kUartPpmScale = 1'000'000u;
inline constexpr u16 kUartSamplePointMinPermille = 1u;
inline constexpr u16 kUartSamplePointMaxPermille = 999u;

// Inputs to the baud-rate search. The sample-point window is inclusive and
// expressed in permille so the comparison stays integer.
// `relative_rate_tolerance_ppm` is the end-to-end relative difference between
// the two nodes: both oscillator deviations and both prescaler errors. The
// local prescaler error is reported by BaudRateSolution::rate_error_ppm() so
// the caller can form that number from its own tuple.
struct UartBaudRateConstraints {
  u32 clock_hz{0};
  u32 baud_rate{0};
  u8 oversampling{16};
  u8 frame_bits{10};
  u32 relative_rate_tolerance_ppm{0};
  u16 sample_point_min_permille{kUartSamplePointMinPermille};
  u16 sample_point_max_permille{kUartSamplePointMaxPermille};
  u16 target_sample_point_permille{500};
};

// A baud rate that passed the arithmetic, the sample-point, and the rate
// checks. `tolerance_ppm` is the maximum relative rate difference the tuple
// supports: the phase margin from the sample point to the nearer bit edge,
// spread over the bits before the next start edge.
struct BaudRateSolution {
  u32 clock_hz{0};
  u32 baud_rate{0};
  u8 oversampling{0};
  u8 frame_bits{0};
  u8 sample_tick{0};  // the tick inside the bit, 1 .. oversampling - 1
  u32 prescaler{0};   // 16 times the functional prescaler, the register value
  u16 sample_point_permille{0};
  u32 tolerance_ppm{0};

  // The rate the tuple really produces, floored to bit/s.
  [[nodiscard]] constexpr u32 actual_baud_rate() const noexcept {
    if (clock_hz == 0u || prescaler == 0u || oversampling == 0u) {
      return 0u;
    }
    const u64 numerator = static_cast<u64>(kUartPrescalerFractionScale) *
                          static_cast<u64>(clock_hz);
    const u64 denominator = static_cast<u64>(prescaler) *
                            static_cast<u64>(oversampling);
    return static_cast<u32>(numerator / denominator);
  }

  // The systematic error of the fractional prescaler, in ppm. It is an
  // absolute value: the sign depends on which side the rounding fell.
  [[nodiscard]] constexpr u32 rate_error_ppm() const noexcept {
    if (clock_hz == 0u || baud_rate == 0u || prescaler == 0u ||
        oversampling == 0u) {
      return 0u;
    }
    const u64 actual_scaled =
        (static_cast<u64>(kUartPrescalerFractionScale) *
         static_cast<u64>(clock_hz) * static_cast<u64>(kUartPpmScale)) /
        (static_cast<u64>(prescaler) * static_cast<u64>(oversampling));
    const u64 baud_scaled =
        static_cast<u64>(baud_rate) * static_cast<u64>(kUartPpmScale);
    const u64 difference = (actual_scaled > baud_scaled)
                               ? (actual_scaled - baud_scaled)
                               : (baud_scaled - actual_scaled);
    return static_cast<u32>(difference / static_cast<u64>(baud_rate));
  }

  // The distance from the sample point to the nearer edge of its bit, divided
  // by the number of bit times from the start edge to the last sample point.
  // A frame of B bits samples bit B-1 at (B-1+s) bit times, so the last sample
  // can move by (B-1+s)*delta before it crosses an edge; the usable relative
  // rate difference is therefore min(s, 1-s) / (B-1+s).
  //
  // The arithmetic uses the tick and the oversampling ratio, not the permille
  // display value, so the budget is exact rather than shifted by up to one
  // permille. With s = tick / N, the ratio is min(tick, N - tick) /
  // ((B - 1) * N + tick).
  [[nodiscard]] constexpr u32 sample_margin_ppm() const noexcept {
    if (frame_bits == 0u || oversampling == 0u || sample_tick == 0u ||
        sample_tick >= oversampling) {
      return 0u;
    }
    const u32 tick = static_cast<u32>(sample_tick);
    const u32 ratio = static_cast<u32>(oversampling);
    const u32 numerator =
        ((tick < ratio - tick) ? tick : (ratio - tick)) * kUartPpmScale;
    const u32 denominator =
        (static_cast<u32>(frame_bits) - 1u) * ratio + tick;
    return numerator / denominator;
  }

  // The maximum relative rate difference the tuple supports: the phase margin
  // from the sample point to the nearer bit edge, spread over the bit times
  // before the next start edge. Compare it with the end-to-end rate difference,
  // which includes both oscillators and both prescaler errors.
  [[nodiscard]] constexpr u32 tolerance_ppm_of() const noexcept {
    return sample_margin_ppm();
  }

  [[nodiscard]] constexpr bool valid() const noexcept {
    if (clock_hz == 0u || baud_rate == 0u) {
      return false;
    }
    if (oversampling < kOversamplingMin || oversampling > kOversamplingMax) {
      return false;
    }
    if (frame_bits == 0u || prescaler < kUartPrescalerFractionScale ||
        prescaler > static_cast<u32>(kPrescalerMax) * kUartPrescalerFractionScale) {
      return false;
    }
    if (sample_point_permille < kUartSamplePointMinPermille ||
        sample_point_permille > kUartSamplePointMaxPermille) {
      return false;
    }
    if (sample_tick == 0u || sample_tick >= oversampling) {
      return false;
    }
    if (tolerance_ppm == 0u || tolerance_ppm > kUartPpmScale) {
      return false;
    }
    return tolerance_ppm == tolerance_ppm_of();
  }
};

// Bounded search for a baud-rate tuple. The search order is deterministic: the
// tick closest to the target sample point wins, and a tie goes to the earlier
// tick. Error precedence is invalid input, no legal prescaler, no sample point
// in the window, rate difference beyond the margin.
class UartBaudRateCalculator {
 public:
  [[nodiscard]] static constexpr Expected<BaudRateSolution, SerialError>
  solve(const UartBaudRateConstraints& constraints) noexcept {
    if (!constraints_valid(constraints)) {
      return unexpected(SerialError::invalid_baud);
    }

    // R = round(16 * f_clock / (f_baud * N_OS)), in sixteenths of a prescaler.
    const u64 rate_denominator = static_cast<u64>(constraints.baud_rate) *
                                 static_cast<u64>(constraints.oversampling);
    const u64 rate_numerator = static_cast<u64>(constraints.clock_hz) *
                               static_cast<u64>(kUartPrescalerFractionScale);
    const u64 prescaler_wide =
        (rate_numerator + rate_denominator / 2u) / rate_denominator;
    if (prescaler_wide < static_cast<u64>(kUartPrescalerFractionScale) ||
        prescaler_wide >
            static_cast<u64>(kPrescalerMax) *
                static_cast<u64>(kUartPrescalerFractionScale)) {
      return unexpected(SerialError::invalid_baud);
    }

    bool have_sample_point = false;
    u8 best_tick = 0u;
    u16 best_permille = 0u;
    u32 best_distance = 0u;
    const u32 target = static_cast<u32>(constraints.target_sample_point_permille);
    for (u8 tick = 1u; tick < constraints.oversampling; ++tick) {
      const u32 permille =
          (static_cast<u32>(kUartPermilleScale) * static_cast<u32>(tick)) /
          static_cast<u32>(constraints.oversampling);
      if (permille < static_cast<u32>(constraints.sample_point_min_permille) ||
          permille > static_cast<u32>(constraints.sample_point_max_permille)) {
        continue;
      }
      const u32 distance = (permille > target) ? (permille - target)
                                               : (target - permille);
      if (!have_sample_point || distance < best_distance) {
        best_tick = tick;
        best_permille = static_cast<u16>(permille);
        best_distance = distance;
        have_sample_point = true;
      }
    }
    if (!have_sample_point) {
      return unexpected(SerialError::invalid_frame);
    }

    BaudRateSolution solution{};
    solution.clock_hz = constraints.clock_hz;
    solution.baud_rate = constraints.baud_rate;
    solution.oversampling = constraints.oversampling;
    solution.frame_bits = constraints.frame_bits;
    solution.sample_tick = best_tick;
    solution.prescaler = static_cast<u32>(prescaler_wide);
    solution.sample_point_permille = best_permille;
    solution.tolerance_ppm = solution.tolerance_ppm_of();
    if (solution.tolerance_ppm == 0u) {
      return unexpected(SerialError::invalid_baud);
    }
    if (constraints.relative_rate_tolerance_ppm > solution.tolerance_ppm) {
      return unexpected(SerialError::clock_drift);
    }
    if (!solution.valid()) {
      return unexpected(SerialError::invalid_baud);
    }
    return solution;
  }

 private:
  [[nodiscard]] static constexpr bool
  constraints_valid(const UartBaudRateConstraints& constraints) noexcept {
    if (constraints.clock_hz == 0u || constraints.baud_rate == 0u) {
      return false;
    }
    if (constraints.oversampling < kOversamplingMin ||
        constraints.oversampling > kOversamplingMax) {
      return false;
    }
    if (constraints.frame_bits == 0u) {
      return false;
    }
    if (constraints.sample_point_min_permille == 0u ||
        constraints.sample_point_min_permille >
            constraints.sample_point_max_permille ||
        constraints.sample_point_max_permille >= kUartPermilleScale) {
      return false;
    }
    if (constraints.target_sample_point_permille <
            constraints.sample_point_min_permille ||
        constraints.target_sample_point_permille >
            constraints.sample_point_max_permille) {
      return false;
    }
    if (constraints.relative_rate_tolerance_ppm > kUartPpmScale) {
      return false;
    }
    return true;
  }
};

// ---------------------------------------------------------------------------
//  RS-485 half-duplex turnaround.
//
//  The driver-enable and receiver-enable times come from the transceiver
//  datasheet and are rounded up to a whole bit time, because an enable that
//  lands in the middle of the start bit truncates the first character. The
//  turnaround budget is DE assertion plus RE assertion plus the guard.
// ---------------------------------------------------------------------------

inline constexpr u32 kUartDriverEnableNs = 1'500u;
inline constexpr u32 kUartReceiverEnableNs = 1'250u;
inline constexpr u32 kUartTurnaroundGuardNs = 3'000u;
inline constexpr u32 kUartNanosecondsPerSecond = 1'000'000'000u;

struct Rs485Transceiver {
  u32 baud_rate{0};
  u16 guard_ns{static_cast<u16>(kUartTurnaroundGuardNs)};

  [[nodiscard]] constexpr u32 bit_time_ns() const noexcept {
    if (baud_rate == 0u) {
      return 0u;
    }
    return (kUartNanosecondsPerSecond + baud_rate - 1u) / baud_rate;
  }

  [[nodiscard]] constexpr u32 driver_enable_time() const noexcept {
    const u32 bit = bit_time_ns();
    if (bit == 0u) {
      return 0u;
    }
    return ((kUartDriverEnableNs + bit - 1u) / bit) * bit;
  }

  [[nodiscard]] constexpr u32 receiver_enable_time() const noexcept {
    const u32 bit = bit_time_ns();
    if (bit == 0u) {
      return 0u;
    }
    return ((kUartReceiverEnableNs + bit - 1u) / bit) * bit;
  }

  [[nodiscard]] constexpr u32 turnaround_time() const noexcept {
    return driver_enable_time() + receiver_enable_time() +
           static_cast<u32>(guard_ns);
  }

  [[nodiscard]] constexpr bool turnaround_ok(u32 gap_ns) const noexcept {
    return gap_ns >= turnaround_time();
  }
};

// ---------------------------------------------------------------------------
//  UART receive framing machine.
//
//  The 16x oversampler delivers one bit per call, taken at the configured
//  sample point. The machine stores the state, the assembled byte, the bit
//  counter, and the running parity, so an overrun or a framing error is
//  observable instead of inferred from a counter. `SerialError::none` with no
//  value means "no character ready yet"; it is the healthy idle outcome, not a
//  rejection.
// ---------------------------------------------------------------------------

enum class UartRxState : u8 {
  idle = 0,
  start = 1,
  data = 2,
  parity_check = 3,
  stop = 4,
  fault = 5
};

class UartDriver {
 public:
  constexpr UartDriver() noexcept = default;
  constexpr explicit UartDriver(SerialConfig config) noexcept : config_{config} {}

  [[nodiscard]] constexpr UartRxState rx_state() const noexcept { return state_; }
  [[nodiscard]] constexpr SerialConfig config() const noexcept { return config_; }

  constexpr void reset() noexcept {
    state_ = UartRxState::idle;
    rx_byte_ = 0u;
    bit_count_ = 0u;
    parity_ = 0u;
  }

  [[nodiscard]] constexpr Expected<u8, SerialError> step(u8 sample) noexcept {
    const u8 bit = static_cast<u8>(sample & 1u);
    switch (state_) {
      case UartRxState::idle:
        if (bit == 0u) {
          state_ = UartRxState::start;
          rx_byte_ = 0u;
          bit_count_ = 0u;
          parity_ = 0u;
        }
        return unexpected(SerialError::none);
      case UartRxState::start:
        // The start bit was verified on the previous call. This call carries
        // data bit 0, so the machine advances and stores it immediately.
        state_ = UartRxState::data;
        [[fallthrough]];
      case UartRxState::data:
        rx_byte_ = static_cast<u8>(rx_byte_ | static_cast<u8>(bit << bit_count_));
        parity_ = static_cast<u8>(parity_ ^ bit);
        ++bit_count_;
        if (bit_count_ >= 8u) {
          state_ = (config_.parity == Parity::none) ? UartRxState::stop
                                                    : UartRxState::parity_check;
        }
        return unexpected(SerialError::none);
      case UartRxState::parity_check:
        if (bit != expected_parity_bit()) {
          state_ = UartRxState::fault;
          return unexpected(SerialError::parity);
        }
        state_ = UartRxState::stop;
        return unexpected(SerialError::none);
      case UartRxState::stop:
        if (bit == 0u) {
          state_ = UartRxState::fault;
          return unexpected(SerialError::framing);
        }
        state_ = UartRxState::idle;
        return rx_byte_;
      case UartRxState::fault:
        if (bit == 1u) {
          state_ = UartRxState::idle;
        }
        return unexpected(SerialError::none);
    }
    return unexpected(SerialError::none);
  }

 private:
  [[nodiscard]] constexpr u8 expected_parity_bit() const noexcept {
    return static_cast<u8>((config_.parity == Parity::even) ? parity_
                                                            : (parity_ ^ 1u));
  }

  SerialConfig config_{};
  UartRxState state_{UartRxState::idle};
  u8 rx_byte_{0};
  u8 bit_count_{0};
  u8 parity_{0};
};

// ---------------------------------------------------------------------------
//  COBS byte-stuffing.
//
//  A COBS frame replaces every zero byte with a code byte that carries the
//  distance to the next zero, so the encoded frame contains no zero at all and
//  the receiver can resynchronise on any code byte. The frame is length
//  delimited, so the trailing zero of the classical form is not appended.
// ---------------------------------------------------------------------------

inline constexpr usize kUartCobsPayloadCapacity = 256u;
inline constexpr usize kUartCobsEncodedCapacity =
    kUartCobsPayloadCapacity + kUartCobsPayloadCapacity / 254u + 1u;

using UartCobsPayload = std::array<u8, kUartCobsPayloadCapacity>;
using UartCobsFrame = std::array<u8, kUartCobsEncodedCapacity>;

[[nodiscard]] constexpr Expected<usize, SerialError>
uart_cobs_encode(const UartCobsPayload& input, usize length,
                 UartCobsFrame& output) noexcept {
  if (length > kUartCobsPayloadCapacity) {
    return unexpected(SerialError::invalid_frame);
  }
  usize write = 1u;
  usize code_at = 0u;
  u8 code = 1u;
  for (usize i = 0u; i < length; ++i) {
    // A full block is flushed before the next byte, not after the last one, so
    // a payload that ends exactly on a 254-byte boundary does not grow an
    // empty trailing block.
    if (code == 0xFFu) {
      output[code_at] = code;
      code_at = write;
      ++write;
      code = 1u;
    }
    const u8 byte = input[i];
    if (byte == 0u) {
      output[code_at] = code;
      code_at = write;
      ++write;
      code = 1u;
    } else {
      output[write] = byte;
      ++write;
      ++code;
    }
  }
  output[code_at] = code;
  return write;
}

[[nodiscard]] constexpr Expected<usize, SerialError>
uart_cobs_decode(const UartCobsFrame& input, usize length,
                 UartCobsPayload& output) noexcept {
  usize write = 0u;
  usize read = 0u;
  while (read < length) {
    const u8 code = input[read];
    ++read;
    if (code == 0u) {
      return unexpected(SerialError::framing);
    }
    const usize run = static_cast<usize>(code) - 1u;
    if (run > length - read) {
      return unexpected(SerialError::framing);
    }
    for (usize k = 0u; k < run; ++k) {
      if (write >= kUartCobsPayloadCapacity) {
        return unexpected(SerialError::buffer_full);
      }
      output[write] = input[read];
      ++write;
      ++read;
    }
    if (read < length && code < 0xFFu) {
      if (write >= kUartCobsPayloadCapacity) {
        return unexpected(SerialError::buffer_full);
      }
      output[write] = 0u;
      ++write;
    }
  }
  return write;
}

}  // namespace embedded::hal::serial