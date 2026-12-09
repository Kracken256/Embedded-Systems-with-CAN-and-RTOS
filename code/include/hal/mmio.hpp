#pragma once
// ---------------------------------------------------------------------------
//  Memory-mapped I/O facade.
//
//  register.hpp owns the single integer-to-pointer conversion. This header adds
//  the masked-write and bit-test helpers that chapters use when a field spans a
//  mask but the surrounding bits must be preserved. It does not add a second
//  pointer conversion.
// ---------------------------------------------------------------------------

#include "embedded/types.hpp"
#include "hal/register.hpp"

namespace embedded::hal {

// Read-modify-write only the bits selected by Mask. The value is masked before
// the shift-free merge, so a caller cannot accidentally write outside the
// field.
template <typename RegisterType, u32 Mask>
void write_masked(u32 value) noexcept {
  static_assert(Mask != 0u, "write_masked needs a non-zero mask");
  static_assert(RegisterType::access != Access::read_only,
                "write_masked is ill-formed on a read-only register");
  const auto raw = static_cast<u32>(RegisterType::read());
  RegisterType::write(static_cast<typename RegisterType::Value>(
      (raw & ~Mask) | (value & Mask)));
}

// Set every bit selected by Mask.
template <typename RegisterType, u32 Mask>
void set_bits() noexcept {
  static_assert(RegisterType::access != Access::read_only,
                "set_bits is ill-formed on a read-only register");
  const auto raw = static_cast<u32>(RegisterType::read());
  RegisterType::write(
      static_cast<typename RegisterType::Value>(raw | Mask));
}

// Clear every bit selected by Mask.
template <typename RegisterType, u32 Mask>
void clear_bits() noexcept {
  static_assert(RegisterType::access != Access::read_only,
                "clear_bits is ill-formed on a read-only register");
  const auto raw = static_cast<u32>(RegisterType::read());
  RegisterType::write(
      static_cast<typename RegisterType::Value>(raw & ~Mask));
}

// Test whether every bit selected by Mask is set.
template <typename RegisterType, u32 Mask>
[[nodiscard]] bool all_set() noexcept {
  static_assert(RegisterType::access != Access::write_only,
                "all_set is ill-formed on a write-only register");
  return (static_cast<u32>(RegisterType::read()) & Mask) == Mask;
}

// Test whether any bit selected by Mask is set.
template <typename RegisterType, u32 Mask>
[[nodiscard]] bool any_set() noexcept {
  static_assert(RegisterType::access != Access::write_only,
                "any_set is ill-formed on a write-only register");
  return (static_cast<u32>(RegisterType::read()) & Mask) != 0u;
}

}  // namespace embedded::hal