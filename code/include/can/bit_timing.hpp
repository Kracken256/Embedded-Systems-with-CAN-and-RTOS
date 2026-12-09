#pragma once
// ---------------------------------------------------------------------------
//  CAN bit timing.
//
//  One bit is one sync segment plus tseg1 plus tseg2. The sample point is the
//  boundary between tseg1 and tseg2, measured from the start of the bit.
// ---------------------------------------------------------------------------

#include "embedded/types.hpp"

namespace embedded::can {

struct BitTiming {
  u32 clock_hz{0};
  u32 bit_rate_hz{0};
  u16 prescaler{0};
  u16 tseg1{0};
  u16 tseg2{0};
  u16 sjw{0};

  [[nodiscard]] constexpr u32 time_quanta_per_bit() const noexcept {
    return 1u + static_cast<u32>(tseg1) + static_cast<u32>(tseg2);
  }

  [[nodiscard]] constexpr u32 bit_rate() const noexcept {
    if (prescaler == 0u) {
      return 0u;
    }
    const auto divisor = static_cast<u64>(prescaler) * time_quanta_per_bit();
    if (divisor == 0u) {
      return 0u;
    }
    return static_cast<u32>(static_cast<u64>(clock_hz) / divisor);
  }

  [[nodiscard]] constexpr u32 sample_point_permille() const noexcept {
    const auto total = time_quanta_per_bit();
    if (total == 0u) {
      return 0u;
    }
    return (1000u * (1u + static_cast<u32>(tseg1))) / total;
  }

  [[nodiscard]] constexpr bool valid() const noexcept {
    if (clock_hz == 0u || bit_rate_hz == 0u || prescaler == 0u ||
        tseg1 == 0u || tseg2 == 0u || sjw == 0u) {
      return false;
    }
    if (time_quanta_per_bit() > 25u) {
      return false;  // ISO 11898-1 limit
    }
    if (sjw > tseg2) {
      return false;
    }
    return bit_rate() == bit_rate_hz;
  }
};

// Descriptive alias locked in SPEC.md §8: the driver-facing name for the
// prescaler/segment tuple. The compact struct remains the implementation.
using BitTimingConfig = BitTiming;

// Choose the smallest prescaler that yields a total bit time of 8..25 time
// quanta, with the sample point close to 80 %. Returns a default (invalid)
// BitTiming when the clock and rate have no exact solution in that window.
constexpr BitTiming make_bit_timing(u32 clock_hz, u32 bit_rate_hz) noexcept {
  BitTiming result{};
  if (clock_hz == 0u || bit_rate_hz == 0u) {
    return result;
  }
  for (u32 prescaler = 1u; prescaler <= 1024u; ++prescaler) {
    const auto denominator = static_cast<u64>(bit_rate_hz) * prescaler;
    if (static_cast<u64>(clock_hz) % denominator != 0u) {
      continue;
    }
    const auto total = static_cast<u32>(static_cast<u64>(clock_hz) / denominator);
    if (total < 8u || total > 25u) {
      continue;
    }
    const u32 tseg1 = ((total * 4u) / 5u) - 1u;
    if (tseg1 == 0u || tseg1 >= total) {
      continue;
    }
    const u32 tseg2 = total - 1u - tseg1;
    if (tseg2 == 0u) {
      continue;
    }
    const u32 sjw = (tseg2 > 4u) ? 4u : tseg2;
    result = BitTiming{clock_hz, bit_rate_hz,
                       static_cast<u16>(prescaler),
                       static_cast<u16>(tseg1),
                       static_cast<u16>(tseg2),
                       static_cast<u16>(sjw)};
    return result;
  }
  return result;
}

}  // namespace embedded::can