#pragma once
// ---------------------------------------------------------------------------
//  Memory-mapped register access.
//
//  This is the only header allowed to cast an integer to a pointer. The address
//  and width are template parameters, so a typo is a compile error rather than
//  a write to the wrong peripheral.
//
//  MISRA deviation: rule 11.4 (integer-to-pointer conversion) is intentionally
//  confined to this header; the public API is address-typed and cannot be used
//  with a runtime integer.
// ---------------------------------------------------------------------------

#include <cstdint>

#include "embedded/types.hpp"

namespace embedded::hal {

enum class Access : u8 {
  read_only,
  write_only,
  read_write,
};

namespace detail {

template <u32 Width>
struct RegisterValue;

template <>
struct RegisterValue<1> {
  using type = u8;
};

template <>
struct RegisterValue<2> {
  using type = u16;
};

template <>
struct RegisterValue<4> {
  using type = u32;
};

template <std::uintptr_t Address, u32 Width>
using register_pointer = volatile typename RegisterValue<Width>::type*;

template <std::uintptr_t Address, u32 Width>
constexpr register_pointer<Address, Width> register_at() noexcept {
  return reinterpret_cast<register_pointer<Address, Width>>(Address);
}

}  // namespace detail

// ---------------------------------------------------------------------------
//  Register
// ---------------------------------------------------------------------------
template <std::uintptr_t Address, u32 Width, Access A = Access::read_write>
class Register {
 public:
  using Value = typename detail::RegisterValue<Width>::type;

  static_assert(Width == 1 || Width == 2 || Width == 4,
                "register width must be 1, 2, or 4 bytes");
  static_assert(Address % Width == 0,
                "register address must be naturally aligned");

  static constexpr std::uintptr_t address = Address;
  static constexpr u32 width = Width;
  static constexpr Access access = A;

  static Value read() noexcept {
    static_assert(A != Access::write_only,
                  "read() is ill-formed on a write-only register");
    return *detail::register_at<Address, Width>();
  }

  static void write(Value value) noexcept {
    static_assert(A != Access::read_only,
                  "write() is ill-formed on a read-only register");
    *detail::register_at<Address, Width>() = value;
  }
};

template <std::uintptr_t Address>
using mmio32 = Register<Address, 4, Access::read_write>;

template <std::uintptr_t Address>
using ro32 = Register<Address, 4, Access::read_only>;

template <std::uintptr_t Address>
using wo32 = Register<Address, 4, Access::write_only>;

// ---------------------------------------------------------------------------
//  Field — a masked view onto a register, with read-modify-write semantics.
// ---------------------------------------------------------------------------
template <typename RegisterType, u32 Mask, u8 Shift = 0>
class Field {
 public:
  using value_type = typename RegisterType::Value;

  static_assert(Mask != 0u, "field mask must not be zero");
  static_assert(Shift < 32u, "field shift must be less than 32");

  static value_type get() noexcept {
    static_assert(RegisterType::access != Access::write_only,
                  "get() is ill-formed on a write-only register");
    const auto raw = static_cast<u32>(RegisterType::read());
    return static_cast<value_type>((raw & Mask) >> Shift);
  }

  static void set(value_type value) noexcept {
    static_assert(RegisterType::access != Access::read_only,
                  "set() is ill-formed on a read-only register");
    const auto raw = static_cast<u32>(RegisterType::read());
    const auto cleared = raw & ~Mask;
    const auto shifted = (static_cast<u32>(value) << Shift) & Mask;
    RegisterType::write(static_cast<value_type>(cleared | shifted));
  }
};

// ---------------------------------------------------------------------------
//  Bit helpers
// ---------------------------------------------------------------------------
constexpr u32 bit(u8 index) noexcept {
  return u32{1} << index;
}

template <u32 Width>
constexpr u32 mask() noexcept {
  static_assert(Width > 0u && Width <= 32u, "mask width must be 1..32");
  if constexpr (Width == 32u) {
    return 0xFFFF'FFFFu;
  } else {
    return (u32{1} << Width) - 1u;
  }
}

constexpr u32 field_value(u32 raw, u32 field_mask, u8 shift) noexcept {
  return (raw & field_mask) >> shift;
}

}  // namespace embedded::hal