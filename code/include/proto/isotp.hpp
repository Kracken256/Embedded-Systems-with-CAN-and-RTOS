#pragma once
// ---------------------------------------------------------------------------
//  ISO-TP (ISO 15765-2) frame classification.
//
//  The low nibble of the first byte selects the frame type; the high nibble
//  carries the type-specific length or sequence number. This header classifies
//  a CAN frame payload; reassembly state belongs to Chapter 17.
// ---------------------------------------------------------------------------

#include <array>

#include "embedded/types.hpp"

namespace embedded::proto::isotp {

enum class FrameType : u8 {
  single_frame = 0,
  first_frame = 1,
  consecutive_frame = 2,
  flow_control = 3,
};

struct Pci {
  FrameType type{FrameType::single_frame};
  u8 length{0};        // single frame: payload length; flow control: status
  u8 sequence{0};      // consecutive frame sequence number
  u32 total_length{0}; // first frame: total message length in bytes
};

constexpr Pci classify(const std::array<std::byte, 8>& payload) noexcept {
  const auto first = static_cast<u8>(payload[0]);
  const auto code = static_cast<u8>(first >> 4u);
  const auto low = static_cast<u8>(first & 0x0Fu);

  if (code == 0u) {
    const auto length =
        (low == 0u) ? static_cast<u8>(payload[1]) : low;
    return Pci{FrameType::single_frame, length, 0u, length};
  }
  if (code == 1u) {
    const auto total = (static_cast<u32>(low) << 8u) |
                       static_cast<u32>(payload[1]);
    return Pci{FrameType::first_frame, 0u, 0u, total};
  }
  if (code == 2u) {
    return Pci{FrameType::consecutive_frame, 0u, low, 0u};
  }
  return Pci{FrameType::flow_control, low, 0u, 0u};
}

}  // namespace embedded::proto::isotp