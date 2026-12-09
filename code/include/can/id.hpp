#pragma once
// ---------------------------------------------------------------------------
//  CAN identifiers and data length codes.
// ---------------------------------------------------------------------------

#include "embedded/types.hpp"

namespace embedded::can {

// ---------------------------------------------------------------------------
//  Id — an 11-bit standard or 29-bit extended identifier.
//
//  A default-constructed Id is invalid. The factories never throw; an
//  out-of-range value is represented as an invalid identifier so that a frame
//  carrying it fails Frame::valid() instead of silently truncating.
// ---------------------------------------------------------------------------
class Id {
 public:
  constexpr Id() noexcept = default;

  static constexpr Id standard(u16 raw) noexcept {
    Id id;
    id.raw_ = static_cast<u32>(raw);
    id.extended_ = false;
    id.valid_ = (raw <= 0x07FFu);
    return id;
  }

  static constexpr Id extended(u32 raw) noexcept {
    Id id;
    id.raw_ = raw;
    id.extended_ = true;
    id.valid_ = (raw <= 0x1FFF'FFFFu);
    return id;
  }

  [[nodiscard]] constexpr bool valid() const noexcept { return valid_; }
  [[nodiscard]] constexpr bool is_extended() const noexcept { return extended_; }
  [[nodiscard]] constexpr u32 raw() const noexcept { return raw_; }

  friend constexpr bool operator==(Id lhs, Id rhs) noexcept {
    if (!lhs.valid_ || !rhs.valid_) {
      return lhs.valid_ == rhs.valid_;
    }
    return lhs.raw_ == rhs.raw_ && lhs.extended_ == rhs.extended_;
  }

 private:
  u32 raw_{0};
  bool extended_{false};
  bool valid_{false};
};

// Descriptive alias locked in SPEC.md §8. The compact class name remains the
// implementation; the alias is the name used by the driver-facing prose.
using CanId = Id;

// ---------------------------------------------------------------------------
//  Dlc — the four-bit data length code.
//
//  Values 0..8 are the classic sizes; 9..15 are the CAN FD sizes. The mapping is
//  not linear: 9 means 12 bytes, 10 means 16, and so on up to 15 = 64.
// ---------------------------------------------------------------------------
enum class Dlc : u8 {
  d0 = 0,
  d1 = 1,
  d2 = 2,
  d3 = 3,
  d4 = 4,
  d5 = 5,
  d6 = 6,
  d7 = 7,
  d8 = 8,
  d12 = 9,
  d16 = 10,
  d20 = 11,
  d24 = 12,
  d32 = 13,
  d48 = 14,
  d64 = 15,
};

constexpr u8 dlc_code(Dlc dlc) noexcept {
  return static_cast<u8>(dlc);
}

constexpr bool is_fd_size(Dlc dlc) noexcept {
  return dlc_code(dlc) >= 9u;
}

constexpr u8 payload_size(Dlc dlc) noexcept {
  switch (dlc) {
    case Dlc::d0:  return 0;
    case Dlc::d1:  return 1;
    case Dlc::d2:  return 2;
    case Dlc::d3:  return 3;
    case Dlc::d4:  return 4;
    case Dlc::d5:  return 5;
    case Dlc::d6:  return 6;
    case Dlc::d7:  return 7;
    case Dlc::d8:  return 8;
    case Dlc::d12: return 12;
    case Dlc::d16: return 16;
    case Dlc::d20: return 20;
    case Dlc::d24: return 24;
    case Dlc::d32: return 32;
    case Dlc::d48: return 48;
    case Dlc::d64: return 64;
  }
  return 0;
}

}  // namespace embedded::can