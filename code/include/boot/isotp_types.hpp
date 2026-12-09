#pragma once
// ---------------------------------------------------------------------------
//  ISO-TP transport vocabulary shared by the ISO-TP engine and the bootloader.
//
//  The PCI classifier is in proto/isotp.hpp. This header adds the flow-control
//  encoding, the minimum-separation-time conversion, and the maximum message
//  length imposed by the 12-bit first-frame length field.
// ---------------------------------------------------------------------------

#include "embedded/types.hpp"
#include "proto/isotp.hpp"

namespace embedded::boot {

inline constexpr usize kMaxIsoTpPayload = 4095u;
inline constexpr u8 kStMinReserved = 0x80u;

enum class FlowStatus : u8 {
  continue_to_send = 0,
  wait = 1,
  overflow = 2,
};

struct FlowControl {
  FlowStatus status{FlowStatus::continue_to_send};
  u8 block_size{0};
  u8 separation_time{0};
};

// ISO 15765-2 encodes STmin in milliseconds for 0x00..0x7F and in
// hundreds of microseconds for 0xF1..0xF9. Every other value is reserved.
// The function returns microseconds and reports validity through the second
// component of the pair.
[[nodiscard]] constexpr bool st_min_microseconds(u8 encoded,
                                                 u32& microseconds) noexcept {
  if (encoded <= 0x7Fu) {
    microseconds = static_cast<u32>(encoded) * 1000u;
    return true;
  }
  if (encoded >= 0xF1u && encoded <= 0xF9u) {
    microseconds = static_cast<u32>(encoded - 0xF0u) * 100u;
    return true;
  }
  microseconds = 0u;
  return false;
}

[[nodiscard]] constexpr u8 flow_control_status_code(
    FlowStatus status) noexcept {
  return static_cast<u8>(status);
}

}  // namespace embedded::boot