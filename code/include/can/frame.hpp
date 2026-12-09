#pragma once
// ---------------------------------------------------------------------------
//  A CAN / CAN FD frame.
//
//  The frame owns a fixed 64-byte payload array. `size()` derives the number of
//  valid bytes from the DLC; the remaining bytes are unspecified and must not be
//  transmitted or interpreted.
// ---------------------------------------------------------------------------

#include <array>
#include <cstddef>

#include "can/id.hpp"
#include "embedded/types.hpp"

namespace embedded::can {

inline constexpr usize kMaxPayload = 64;

struct Frame {
  Id id{};
  Dlc dlc{Dlc::d0};
  bool fd{false};
  bool brs{false};  // bit-rate switch: data phase uses the fast timing
  bool esi{false};  // error state indicator
  bool rtr{false};  // remote transmission request (classic only)
  std::array<std::byte, kMaxPayload> data{};

  [[nodiscard]] constexpr u8 size() const noexcept {
    return payload_size(dlc);
  }

  [[nodiscard]] constexpr std::byte* bytes() noexcept { return data.data(); }

  [[nodiscard]] constexpr const std::byte* bytes() const noexcept {
    return data.data();
  }

  [[nodiscard]] constexpr bool valid() const noexcept {
    if (!id.valid()) {
      return false;
    }
    if (dlc_code(dlc) > 15u) {
      return false;
    }
    if (fd) {
      // CAN FD has no remote frames and both flags are FD-only.
      return !rtr;
    }
    // Classic CAN: at most eight bytes, and no FD-only flags. Remote frames
    // are legal in classic CAN and are represented by rtr.
    return size() <= 8u && !brs && !esi;
  }
};

using CanFrame = Frame;

constexpr bool operator==(const Frame& lhs, const Frame& rhs) noexcept {
  if (!(lhs.id == rhs.id) || lhs.dlc != rhs.dlc || lhs.fd != rhs.fd ||
      lhs.brs != rhs.brs || lhs.esi != rhs.esi || lhs.rtr != rhs.rtr) {
    return false;
  }
  const auto count = lhs.size();
  for (u8 i = 0; i < count; ++i) {
    if (lhs.data[static_cast<usize>(i)] != rhs.data[static_cast<usize>(i)]) {
      return false;
    }
  }
  return true;
}

}  // namespace embedded::can