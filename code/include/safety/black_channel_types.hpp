#pragma once
// ---------------------------------------------------------------------------
//  Shared functional-safety vocabulary for Volume VII (and the safety
//  appendix of every earlier volume).
//
//  The header names the safety states, the fault classes of IEC 61508, and
//  the CRC profiles that the black-channel chapters use. It deliberately
//  contains no validator: the residual-error derivation belongs to the
//  chapter that owns the SIL claim.
//
//  MISRA C++:2023 intent: explicit-width types, no dynamic storage, no
//  exception, no RTTI, no magic number without a name.
// ---------------------------------------------------------------------------

#include "embedded/types.hpp"

namespace embedded::safety::black_channel {

// The three states a fail-safe supervisor can be in. The order is the order
// of decreasing authority, not the order of increasing severity.
enum class SafetyState : u8 {
  fail_safe = 0,
  fail_degraded = 1,
  fail_operational = 2,
};

// The fault classes of IEC 61508-2, Table A.1, as used by the black-channel
// principle. `none` is the healthy state and is not a fault class.
enum class FaultClass : u8 {
  none = 0,
  corruption = 1,
  repetition = 2,
  incorrect_sequence = 3,
  loss = 4,
  delay = 5,
  insertion = 6,
  masquerade = 7,
};

// The safety integrity level of a claim. `none` means "no SIL claim", which
// is different from SIL 1 and must not be collapsed into it.
enum class SilLevel : u8 { none = 0, sil1 = 1, sil2 = 2, sil3 = 3 };

// The shared error contract for the black-channel chapter. Enumerators are
// ordered by the stage that rejected the frame, not by severity.
enum class BlackChannelError : u8 {
  none = 0,
  bad_length = 1,
  bad_crc,
  sequence_gap,
  sequence_replay,
  sequence_wrap,
  watchdog_expired,
  masquerade,
  sil_mismatch,
  crc_spec_invalid,
  not_armed,
  state_invalid,
  stale_timestamp,
};

// A CRC profile is a polynomial, a width, and an initial value. The profile
// is data so a chapter can select SIL 1 or SIL 3 without a second code path.
struct CrcSpec {
  u32 polynomial{0};
  u8 width{0};
  u32 initial{0};
};

// CRC-8/SAE-J1850 for the short black-channel frames.
inline constexpr CrcSpec kSil1Crc8{0x1Du, 8u, 0xFFu};
// CRC-32C (Castagnoli) for SIL 3 sequence numbers and payloads.
inline constexpr CrcSpec kSil3Crc32{0x1EDC6F41u, 32u, 0xFFFFFFFFu};

[[nodiscard]] constexpr bool is_fail_safe(SafetyState state) noexcept {
  return state == SafetyState::fail_safe;
}

[[nodiscard]] constexpr bool is_sil3(SilLevel level) noexcept {
  return level == SilLevel::sil3;
}

}  // namespace embedded::safety::black_channel