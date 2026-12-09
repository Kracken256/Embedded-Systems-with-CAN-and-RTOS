#pragma once
// ---------------------------------------------------------------------------
//  Aggregator for the SAE J1939 identifier vocabulary.
//
//  The canonical definitions live in proto/j1939.hpp. This header adds the two
//  address constants every J1939 chapter needs and keeps their meaning in one
//  place: 0xFF is the global destination, and 0xFE is the null address used
//  before a node has completed address claiming.
// ---------------------------------------------------------------------------

#include "embedded/types.hpp"
#include "proto/j1939.hpp"

namespace embedded::proto::j1939 {

inline constexpr u8 kGlobalAddress = 0xFFu;
inline constexpr u8 kNullAddress = 0xFEu;
inline constexpr u8 kMaxSourceAddress = 0xFDu;
inline constexpr u8 kAddressClaimPgnLow = 0x00u;
inline constexpr u8 kAddressClaimPgnHigh = 0xEEu;

}  // namespace embedded::proto::j1939