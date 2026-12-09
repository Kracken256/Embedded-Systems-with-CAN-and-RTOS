#pragma once
// ---------------------------------------------------------------------------
//  J1939 identifier and PGN decoding.
//
//  A J1939 identifier is a 29-bit extended CAN identifier:
//
//    bits 28..26  priority
//    bit  25      extended data page (EDP)
//    bit  24      data page (DP)
//    bits 23..16  PDU format (PF)
//    bits 15..8   PDU specific (PS)
//    bits 7..0    source address (SA)
//
//  PF < 240 selects PDU1, where PS is a destination address and is not part of
//  the PGN. PF >= 240 selects PDU2, where PS is part of the PGN.
// ---------------------------------------------------------------------------

#include <array>

#include "embedded/types.hpp"

namespace embedded::proto::j1939 {

struct Pgn {
  u32 value{0};

  [[nodiscard]] constexpr u8 pdu_format() const noexcept {
    return static_cast<u8>((value >> 8u) & 0xFFu);
  }

  [[nodiscard]] constexpr bool pdu1() const noexcept {
    return pdu_format() < 240u;
  }
};

struct Packet {
  u32 id{0};
  std::array<std::byte, 8> data{};
  u8 length{0};
};

constexpr Pgn pgn_from_id(u32 id) noexcept {
  const auto pf = static_cast<u32>((id >> 16u) & 0xFFu);
  auto pgn = (id >> 8u) & 0x0003'FFFFu;
  if (pf < 240u) {
    pgn &= 0x0003'FF00u;
  }
  return Pgn{pgn};
}

constexpr u8 source_address(u32 id) noexcept {
  return static_cast<u8>(id & 0xFFu);
}

constexpr u8 destination_address(u32 id) noexcept {
  const auto pf = static_cast<u8>((id >> 16u) & 0xFFu);
  return (pf < 240u) ? static_cast<u8>((id >> 8u) & 0xFFu) : 0xFFu;
}

}  // namespace embedded::proto::j1939