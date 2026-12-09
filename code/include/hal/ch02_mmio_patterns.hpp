#pragma once
// ---------------------------------------------------------------------------
//  Zero-overhead C++20 patterns for memory-mapped I/O.
//
//  The header supplies four compile-time mechanisms:
//
//    RegisterMap      a base address and a word offset folded into one address;
//    PolicyRegister   a register view whose read and write behaviour is a
//                     compile-time policy, not a virtual function;
//    ConstexprTable   a sorted table that is built and searched at compile time
//                     or in constant time per comparison, without a heap;
//    PlacementBuffer  aligned static storage whose object lifetime is explicit.
//
//  Every address is a template argument. No function in this header converts a
//  runtime integer into a pointer, so the one integer-to-pointer conversion in
//  the project remains confined to hal/register.hpp. The target adapter wraps
//  RegisterMap::address in Register<...>; the host test wraps a FakeRegister.
//
//  MISRA C++:2023 intent: explicit conversions, no dynamic allocation, no
//  exceptions, no RTTI, no virtual dispatch in an access path, no magic number
//  without a name, and no unused parameter. MISRA deviations:
//    - placement new in PlacementBuffer is deliberate; it begins the lifetime
//      of an object in static storage and allocates nothing;
//    - the object pointer stored by PlacementBuffer is the value returned by
//      the placement new expression, so no reinterpret_cast and no
//      std::launder are needed in get();
//    - the register address remains an integer until a target adapter feeds it
//      to Register<...>, which owns the only integer-to-pointer conversion.
// ---------------------------------------------------------------------------

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <new>
#include <span>
#include <type_traits>

#include "embedded/types.hpp"
#include "hal/register.hpp"

namespace embedded::hal {

// ---------------------------------------------------------------------------
//  Access policies
//
//  A policy is a stateless type. Its static functions are the only operations
//  the policy permits, and its two flags let PolicyRegister reject an
//  incompatible register at compile time. ReadOnce models a status register
//  whose read has a side effect: exactly one bus read per call, no write.
//  WriteOnly models a command register: exactly one bus write per call, no
//  read. Uncached models a data register: one bus access per call and no
//  shadow copy in the object.
// ---------------------------------------------------------------------------
struct ReadOnce {
  static constexpr bool readable = true;
  static constexpr bool writable = false;

  template <typename RegisterType>
  [[nodiscard]] static typename RegisterType::Value read() noexcept {
    return RegisterType::read();
  }
};

struct WriteOnly {
  static constexpr bool readable = false;
  static constexpr bool writable = true;

  template <typename RegisterType>
  static void write(typename RegisterType::Value value) noexcept {
    RegisterType::write(value);
  }
};

struct Uncached {
  static constexpr bool readable = true;
  static constexpr bool writable = true;

  template <typename RegisterType>
  [[nodiscard]] static typename RegisterType::Value read() noexcept {
    return RegisterType::read();
  }

  template <typename RegisterType>
  static void write(typename RegisterType::Value value) noexcept {
    RegisterType::write(value);
  }
};

// A read policy must expose read<RegisterType>() with the register's value
// type. A write policy must expose write<RegisterType>(Value). The concepts
// turn a missing operation into a readable compile error instead of an
// accidental call to a different overload.
template <typename Policy, typename RegisterType>
concept ReadPolicy = requires {
  typename RegisterType::Value;
  { Policy::template read<RegisterType>() } noexcept
      -> std::convertible_to<typename RegisterType::Value>;
};

template <typename Policy, typename RegisterType>
concept WritePolicy = requires(typename RegisterType::Value value) {
  { Policy::template write<RegisterType>(value) } noexcept;
};

// ---------------------------------------------------------------------------
//  PolicyPair<Policy, Payload>
//
//  A stateless policy is useful as a member as well as a dispatch step. The
//  [[no_unique_address]] attribute lets the policy overlap the payload, so the
//  pair has the size and alignment of the payload alone. This is the member
//  form of the empty-base optimization; PolicyRegister is the static form.
// ---------------------------------------------------------------------------
template <typename Policy, typename Payload>
struct PolicyPair {
  [[no_unique_address]] Policy policy{};
  Payload payload{};
};

// ---------------------------------------------------------------------------
//  PolicyRegister<RegisterType, ReadPolicyType, WritePolicyType>
//
//  The object has no data members: sizeof is one byte only because a complete
//  empty object needs an addressable representation. read() and write() are
//  static, inline, and resolve to the same load or store that a C macro would
//  emit. Register access flags are checked against the policies so a read-only
//  register cannot be given a writable write policy, and a write-only register
//  cannot be given a readable read policy.
// ---------------------------------------------------------------------------
template <typename RegisterType, typename ReadPolicyType, typename WritePolicyType>
  requires(ReadPolicyType::readable || WritePolicyType::writable)
class PolicyRegister {
 public:
  using Value = typename RegisterType::Value;

  static_assert(std::is_integral_v<Value>,
                "a register value must be an integral type");
  static_assert(RegisterType::access != Access::read_only ||
                    !WritePolicyType::writable,
                "a read-only register cannot use a writable policy");
  static_assert(RegisterType::access != Access::write_only ||
                    !ReadPolicyType::readable,
                "a write-only register cannot use a readable policy");

  static constexpr std::uintptr_t address =
      static_cast<std::uintptr_t>(RegisterType::address);
  static constexpr u32 width = RegisterType::width;
  static constexpr Access access = RegisterType::access;
  static constexpr bool readable = ReadPolicyType::readable;
  static constexpr bool writable = WritePolicyType::writable;

  // Precondition: the register is readable and the read policy is valid.
  [[nodiscard]] static Value read() noexcept {
    static_assert(ReadPolicyType::readable,
                  "read() is ill-formed on a write-only policy");
    static_assert(ReadPolicy<ReadPolicyType, RegisterType>,
                  "read policy must provide read<RegisterType>()");
    return ReadPolicyType::template read<RegisterType>();
  }

  // Precondition: the register is writable and the write policy is valid.
  static void write(Value value) noexcept {
    static_assert(WritePolicyType::writable,
                  "write() is ill-formed on a read-only policy");
    static_assert(WritePolicy<WritePolicyType, RegisterType>,
                  "write policy must provide write<RegisterType>(Value)");
    WritePolicyType::template write<RegisterType>(value);
  }
};

// ---------------------------------------------------------------------------
//  RegisterMap<Base, Offset>
//
//  A peripheral base and a register offset are folded into a single address at
//  compile time. The two static assertions that matter are alignment and
//  overflow: a word register must be word aligned on Cortex-M, and a 32-bit
//  address must not wrap. The result is still an integer; Register<...> or a
//  target adapter performs the one permitted conversion to a pointer.
// ---------------------------------------------------------------------------
template <u32 Base, u32 Offset>
struct RegisterMap {
  static_assert(Base % 4u == 0u,
                "peripheral base must be word aligned");
  static_assert(Offset % 4u == 0u,
                "register offset must be word aligned");
  static_assert(Base <= 0xFFFF'FFFFu - Offset,
                "register address must not overflow 32 bits");

  static constexpr u32 base = Base;
  static constexpr u32 offset = Offset;
  static constexpr std::uintptr_t address =
      static_cast<std::uintptr_t>(Base) + static_cast<std::uintptr_t>(Offset);
};

// ---------------------------------------------------------------------------
//  ConstexprTable<T, N>
//
//  The table is an ordinary std::array<T, N> in static storage. The only way
//  to construct one is the static consteval make<Entries>() factory, which
//  evaluates the entries as a non-type template argument and asserts that they
//  are sorted. find() is a lower-bound binary search: 0 comparisons for N = 1,
//  ceil(log2(N)) comparisons in the worst case. A not-found result is nullptr;
//  a found result points into the table and remains valid for the table's
//  lifetime. view() exposes the same storage as a non-owning std::span.
// ---------------------------------------------------------------------------
template <typename T, usize N>
class ConstexprTable {
  static_assert(N > 0u, "ConstexprTable needs at least one entry");

 public:
  template <std::array<T, N> Entries>
  [[nodiscard]] static consteval ConstexprTable make() noexcept {
    static_assert(sorted(Entries),
                  "ConstexprTable entries must be sorted in ascending order");
    return ConstexprTable{Entries};
  }

  // The lower-bound search returns the first index whose entry is not less than
  // the key, or N when no such entry equals the key. find_index() is the
  // primitive: it has no pointer result, so a caller that only needs presence
  // does not compare a pointer with nullptr.
  [[nodiscard]] constexpr usize find_index(const T& key) const noexcept {
    usize low = 0u;
    usize high = N;
    while (low < high) {
      const usize mid = low + ((high - low) / 2u);
      if (entries_[mid] < key) {
        low = mid + 1u;
      } else {
        high = mid;
      }
    }
    if ((low < N) && !(key < entries_[low])) {
      return low;
    }
    return N;
  }

  [[nodiscard]] constexpr const T* find(const T& key) const noexcept {
    const usize index = find_index(key);
    return (index < N) ? &entries_[index] : nullptr;
  }

  [[nodiscard]] constexpr bool contains(const T& key) const noexcept {
    return find_index(key) < N;
  }

  [[nodiscard]] constexpr usize size() const noexcept { return N; }

  [[nodiscard]] constexpr const T& operator[](usize index) const noexcept {
    return entries_[index];
  }

  [[nodiscard]] constexpr std::span<const T> view() const noexcept {
    return std::span<const T>{entries_};
  }

  [[nodiscard]] constexpr const std::array<T, N>& entries() const noexcept {
    return entries_;
  }

 private:
  constexpr explicit ConstexprTable(const std::array<T, N>& entries) noexcept
      : entries_{entries} {}

  [[nodiscard]] static constexpr bool sorted(
      const std::array<T, N>& entries) noexcept {
    for (usize i = 1u; i < N; ++i) {
      if (entries[i] < entries[i - 1u]) {
        return false;
      }
    }
    return true;
  }

  std::array<T, N> entries_;
};

// ---------------------------------------------------------------------------
//  PlacementBuffer<T>
//
//  storage_ is an aligned byte array, not a T. No T exists until emplace()
//  calls placement new; the lifetime ends at destroy(). The destructor of the
//  buffer is trivial on purpose: a static PlacementBuffer must not register a
//  destructor with __cxa_atexit, and the owner's destroy() is the explicit end
//  of the object's lifetime. The pointer stored in object_ is the value
//  returned by the placement new expression, so get() never needs
//  std::launder and never casts an integer or a byte pointer to T*.
//
//  emplace() requires a non-throwing constructor. That is the same rule as
//  Expected<T, E>: a freestanding operation either succeeds or returns an
//  error; it does not unwind.
// ---------------------------------------------------------------------------
template <typename T>
class PlacementBuffer {
  static_assert(std::is_object_v<T> && !std::is_array_v<T>,
                "PlacementBuffer requires a non-array object type");

 public:
  PlacementBuffer() noexcept = default;

  // The buffer does not own the destructor of a constructed T. Call destroy()
  // before the storage is reused or the enclosing object ends its lifetime.
  ~PlacementBuffer() = default;

  PlacementBuffer(const PlacementBuffer&) = delete;
  PlacementBuffer& operator=(const PlacementBuffer&) = delete;
  PlacementBuffer(PlacementBuffer&&) = delete;
  PlacementBuffer& operator=(PlacementBuffer&&) = delete;

  template <typename... Args>
  T& emplace(Args&&... args) noexcept {
    static_assert(std::is_nothrow_constructible_v<T, Args...>,
                  "PlacementBuffer::emplace requires a non-throwing constructor");
    destroy();
    object_ = ::new (static_cast<void*>(storage_))
        T(static_cast<Args&&>(args)...);
    return *object_;
  }

  void destroy() noexcept {
    if (object_ != nullptr) {
      object_->~T();
      object_ = nullptr;
    }
  }

  [[nodiscard]] T* get() noexcept { return object_; }
  [[nodiscard]] const T* get() const noexcept { return object_; }
  [[nodiscard]] bool has_value() const noexcept { return object_ != nullptr; }
  [[nodiscard]] explicit operator bool() const noexcept { return has_value(); }

 private:
  alignas(T) std::byte storage_[sizeof(T)];
  T* object_ = nullptr;
};

}  // namespace embedded::hal