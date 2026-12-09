#pragma once
// ---------------------------------------------------------------------------
//  DBC signal encoding and decoding.
//
//  DBC bit numbering is deliberately not the same as byte order:
//
//    little-endian (Intel) : start bit = least significant bit, subsequent bits
//                             move to higher bit positions.
//    big-endian (Motorola)  : start bit = most significant bit, subsequent bits
//                             follow the sawtooth within each byte.
//
//  pack_raw/unpack_raw work on the raw signal value. decode applies scale and
//  offset, exactly as a DBC consumer would.
// ---------------------------------------------------------------------------

#include <array>
#include <cstddef>

#include "embedded/types.hpp"

namespace embedded::proto::dbc {

enum class ByteOrder : u8 {
  little_endian,
  big_endian,
};

struct Signal {
  const char* name{nullptr};
  u8 start_bit{0};
  u8 length{0};
  ByteOrder order{ByteOrder::little_endian};
  double scale{1.0};
  double offset{0.0};
  double minimum{0.0};
  double maximum{0.0};
  const char* unit{nullptr};

  [[nodiscard]] constexpr bool valid() const noexcept {
    if (name == nullptr || length == 0u || length > 64u || start_bit > 63u) {
      return false;
    }
    if (order == ByteOrder::little_endian) {
      return (static_cast<u32>(start_bit) + length) <= 64u;
    }
    return big_bit(start_bit, static_cast<u8>(length - 1u)) <= 63u;
  }

  // The bit position of the i-th bit counted from the most significant bit,
  // in DBC Motorola numbering.
  [[nodiscard]] static constexpr u8 big_bit(u8 start, u8 index) noexcept {
    u8 position = start;
    for (u8 i = 0; i < index; ++i) {
      if ((position & 0x07u) == 0u) {
        position = static_cast<u8>(position + 15u);
      } else {
        position = static_cast<u8>(position - 1u);
      }
    }
    return position;
  }
};

namespace detail {

constexpr void set_bit(std::array<std::byte, 8>& payload, u8 position,
                       bool value) noexcept {
  const auto byte_index = static_cast<usize>(position / 8u);
  const auto bit_mask = static_cast<u8>(1u << (position % 8u));
  auto byte = static_cast<u8>(payload[byte_index]);
  if (value) {
    byte = static_cast<u8>(byte | bit_mask);
  } else {
    byte = static_cast<u8>(byte & static_cast<u8>(~bit_mask));
  }
  payload[byte_index] = static_cast<std::byte>(byte);
}

constexpr bool get_bit(const std::array<std::byte, 8>& payload,
                       u8 position) noexcept {
  const auto byte_index = static_cast<usize>(position / 8u);
  const auto bit_mask = static_cast<u8>(1u << (position % 8u));
  return (static_cast<u8>(payload[byte_index]) & bit_mask) != 0u;
}

}  // namespace detail

// Pack a raw signal value into an eight-byte payload word. The returned u64 is
// the payload interpreted little-endian: byte 0 occupies bits 0..7.
constexpr u64 pack_raw(const Signal& signal, u64 value) noexcept {
  if (!signal.valid()) {
    return 0u;
  }
  std::array<std::byte, 8> payload{};
  if (signal.order == ByteOrder::little_endian) {
    for (u8 i = 0; i < signal.length; ++i) {
      const auto source_bit = static_cast<u8>(i);
      const auto target_bit =
          static_cast<u8>(static_cast<u32>(signal.start_bit) + i);
      detail::set_bit(payload, target_bit,
                      ((value >> source_bit) & u64{1}) != 0u);
    }
  } else {
    for (u8 i = 0; i < signal.length; ++i) {
      const auto source_bit = static_cast<u8>(signal.length - 1u - i);
      detail::set_bit(payload, Signal::big_bit(signal.start_bit, i),
                      ((value >> source_bit) & u64{1}) != 0u);
    }
  }
  u64 packed = 0u;
  for (usize i = 0; i < 8u; ++i) {
    packed |= (static_cast<u64>(static_cast<u8>(payload[i])) << (8u * i));
  }
  return packed;
}

// Unpack the raw signal value from an eight-byte payload.
constexpr u64 unpack_raw(const Signal& signal,
                         const std::array<std::byte, 8>& payload) noexcept {
  if (!signal.valid()) {
    return 0u;
  }
  u64 value = 0u;
  if (signal.order == ByteOrder::little_endian) {
    for (u8 i = 0; i < signal.length; ++i) {
      const auto position =
          static_cast<u8>(static_cast<u32>(signal.start_bit) + i);
      if (detail::get_bit(payload, position)) {
        value |= (u64{1} << i);
      }
    }
  } else {
    for (u8 i = 0; i < signal.length; ++i) {
      value <<= 1u;
      if (detail::get_bit(payload, Signal::big_bit(signal.start_bit, i))) {
        value |= u64{1};
      }
    }
  }
  return value;
}

constexpr double decode(const Signal& signal, u64 raw) noexcept {
  return (static_cast<double>(raw) * signal.scale) + signal.offset;
}

}  // namespace embedded::proto::dbc