#pragma once
// ---------------------------------------------------------------------------
//  Shared serial vocabulary for Volumes IV and V.
//
//  The header defines the scalar enums and the configuration tuple that the
//  board-level serial chapters share. It does not compute a baud rate, a
//  sample point, or a turnaround: those are chapter invariants and live in
//  the chapter header that owns them.
//
//  MISRA C++:2023 intent: explicit-width types, no dynamic storage, no
//  exception, no RTTI, no magic number without a name. Namespaces are locked
//  in SPEC.md section 16.
// ---------------------------------------------------------------------------

#include "embedded/types.hpp"

namespace embedded::hal::serial {

// The reason a serial request could not be produced. The enumerators are
// ordered by the stage that rejected the request, not by severity.
enum class SerialError : u8 {
  none = 0,
  invalid_baud = 1,
  invalid_frame = 2,
  framing = 3,
  parity = 4,
  overrun = 5,
  clock_drift = 6,
  turnaround = 7,
  buffer_full = 8,
};

// The wire format. `none` is a legal configuration and means "no parity bit";
// it is not an error and must not share a value with `SerialError::none`.
enum class Parity : u8 { none = 0, even = 1, odd = 2 };

// Half-duplex is the RS-485 default; full-duplex is the RS-422/SCI case.
enum class Duplex : u8 { half = 0, full = 1 };

// The receive state machine that every asynchronous decoder shares. The state
// is stored, not inferred from a counter, so an overrun is observable.
enum class RxState : u8 { idle = 0, start = 1, data = 2, parity_check = 3, stop = 4 };

// A configuration is a value, not a driver: the same tuple can be handed to
// the baud-rate solver of Chapter 18 and to the framing machine of Chapter 19.
struct SerialConfig {
  u32 clock_hz{0};
  u32 baud_rate{0};
  u8 oversampling{16};
  Parity parity{Parity::none};
  Duplex duplex{Duplex::half};
};

inline constexpr u8 kOversamplingMin = 4u;
inline constexpr u8 kOversamplingMax = 32u;
inline constexpr u16 kPrescalerMax = 0xFFFFu;

// A cheap range gate. It answers only whether the divisor fits the register;
// it does not answer whether the sample point is reachable.
[[nodiscard]] constexpr bool baud_rate_in_range(u32 clock_hz, u32 baud_rate,
                                                u8 oversampling) noexcept {
  if (clock_hz == 0u || baud_rate == 0u) {
    return false;
  }
  if (oversampling < kOversamplingMin || oversampling > kOversamplingMax) {
    return false;
  }
  const u32 divisor = clock_hz / (baud_rate * static_cast<u32>(oversampling));
  return divisor > 0u && divisor <= static_cast<u32>(kPrescalerMax);
}

}  // namespace embedded::hal::serial