#pragma once
// ---------------------------------------------------------------------------
//  CANopen CiA 301 vocabulary shared by the object dictionary, PDO, SDO, and
//  NMT machinery.
//
//  An object dictionary entry is a typed view: index, sub-index, bit length,
//  access, and a pointer to the storage that the application declared. The
//  dictionary itself is a fixed, sorted table owned by Chapter 16.
//
//  PdoMapping is deliberately small and fixed-capacity. A mapping is accepted
//  only when the total mapped length fits the PDO payload and every referenced
//  object exists; otherwise it is rejected at configuration time.
// ---------------------------------------------------------------------------

#include <array>

#include "embedded/types.hpp"

namespace embedded::proto::canopen {

enum class NmtState : u8 {
  initialising = 0,
  pre_operational = 1,
  operational = 2,
  stopped = 3,
};

enum class OdAccess : u8 {
  read_only,
  write_only,
  read_write,
  constant,
};

struct OdEntry {
  u16 index{0};
  u8 sub_index{0};
  u8 bit_length{0};
  OdAccess access{OdAccess::read_only};
  const u8* data{nullptr};

  [[nodiscard]] constexpr bool valid() const noexcept {
    return index != 0u && bit_length > 0u && bit_length <= 64u &&
           data != nullptr;
  }

  [[nodiscard]] constexpr bool readable() const noexcept {
    return access == OdAccess::read_only ||
           access == OdAccess::read_write ||
           access == OdAccess::constant;
  }

  [[nodiscard]] constexpr bool writable() const noexcept {
    return access == OdAccess::write_only ||
           access == OdAccess::read_write;
  }
};

struct PdoMappingEntry {
  u16 index{0};
  u8 sub_index{0};
  u8 bit_length{0};
};

struct PdoMapping {
  static constexpr usize kMaxEntries = 8u;
  static constexpr u16 kMaxPayloadBits = 512u;

  std::array<PdoMappingEntry, kMaxEntries> entries{};
  u8 count{0};

  [[nodiscard]] constexpr u16 total_bits() const noexcept {
    u32 total = 0u;
    for (usize i = 0; i < static_cast<usize>(count); ++i) {
      total += static_cast<u32>(entries[i].bit_length);
    }
    return static_cast<u16>(total);
  }

  [[nodiscard]] constexpr bool valid() const noexcept {
    if (count > kMaxEntries) {
      return false;
    }
    if (total_bits() > kMaxPayloadBits) {
      return false;
    }
    for (usize i = 0; i < static_cast<usize>(count); ++i) {
      if (entries[i].bit_length == 0u || entries[i].index == 0u) {
        return false;
      }
    }
    return true;
  }
};

// The NMT command byte is the second byte of a frame whose CAN identifier is
// 0x000. The encoding is fixed by CiA 301.
enum class NmtCommand : u8 {
  start_remote_node = 0x01,
  stop_remote_node = 0x02,
  enter_pre_operational = 0x80,
  reset_node = 0x81,
  reset_communication = 0x82,
};

}  // namespace embedded::proto::canopen