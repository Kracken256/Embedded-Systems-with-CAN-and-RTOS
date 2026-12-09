#pragma once
// ---------------------------------------------------------------------------
//  Expected<T, E> — a value-or-error return type for the freestanding subset.
//
//  The storage is a discriminated union, not a pair of optional fields, so
//  the object is exactly max(sizeof(T), sizeof(E)) plus one alignment unit for
//  the discriminator (with padding chosen by the ABI). No exception table, no
//  RTTI descriptor, and no allocation are involved.
//
//  T and E must be trivially copyable and trivially destructible. That keeps
//  the type usable in interrupt context and makes the union's lifetime rules
//  mechanical. A future payload with a non-trivial destructor must not be put
//  in Expected; it belongs in a fixed-capacity owner whose lifetime is explicit.
//
//  MISRA C++:2023 intent: no dynamic storage, no exception propagation, no
//  implicit narrowing. The error is inspected by the caller; ignoring the
//  result is prevented by [[nodiscard]] on the producing functions.
// ---------------------------------------------------------------------------

#include <type_traits>

#include "embedded/types.hpp"

namespace embedded {

// A named error constructor. Using Unexpected avoids an overload ambiguity when
// T and E happen to have the same type.
template <typename E>
struct Unexpected {
  E error;
};

template <typename E>
[[nodiscard]] constexpr Unexpected<E> unexpected(E error) noexcept {
  return Unexpected<E>{error};
}

template <typename T, typename E>
class Expected {
  static_assert(std::is_trivially_copyable_v<T>,
                "Expected<T, E>: T must be trivially copyable");
  static_assert(std::is_trivially_copyable_v<E>,
                "Expected<T, E>: E must be trivially copyable");
  static_assert(std::is_trivially_destructible_v<T>,
                "Expected<T, E>: T must be trivially destructible");
  static_assert(std::is_trivially_destructible_v<E>,
                "Expected<T, E>: E must be trivially destructible");

 public:
  using value_type = T;
  using error_type = E;

  constexpr Expected(T value) noexcept : storage_{value}, has_value_{true} {}

  constexpr Expected(Unexpected<E> error) noexcept
      : storage_{error}, has_value_{false} {}

  constexpr Expected(const Expected&) noexcept = default;
  constexpr Expected(Expected&&) noexcept = default;
  constexpr Expected& operator=(const Expected&) noexcept = default;
  constexpr Expected& operator=(Expected&&) noexcept = default;
  constexpr ~Expected() noexcept = default;

  [[nodiscard]] constexpr bool has_value() const noexcept {
    return has_value_;
  }

  [[nodiscard]] constexpr explicit operator bool() const noexcept {
    return has_value_;
  }

  // Precondition: has_value().
  [[nodiscard]] constexpr T& value() & noexcept {
    return storage_.value;
  }

  // Precondition: has_value().
  [[nodiscard]] constexpr const T& value() const& noexcept {
    return storage_.value;
  }

  // Precondition: !has_value().
  [[nodiscard]] constexpr E& error() & noexcept {
    return storage_.error;
  }

  // Precondition: !has_value().
  [[nodiscard]] constexpr const E& error() const& noexcept {
    return storage_.error;
  }

  [[nodiscard]] constexpr T value_or(T fallback) const noexcept {
    return has_value_ ? storage_.value : fallback;
  }

 private:
  union Storage {
    T value;
    E error;

    constexpr Storage() noexcept : value{} {}
    constexpr explicit Storage(T initial) noexcept : value{initial} {}
    constexpr explicit Storage(Unexpected<E> initial) noexcept
        : error{initial.error} {}
    constexpr ~Storage() noexcept = default;
  };

  Storage storage_;
  bool has_value_;
};

// The void form carries no value; it is the return type of an operation that
// can only succeed or fail.
template <typename E>
class Expected<void, E> {
  static_assert(std::is_trivially_copyable_v<E>,
                "Expected<void, E>: E must be trivially copyable");
  static_assert(std::is_trivially_destructible_v<E>,
                "Expected<void, E>: E must be trivially destructible");

 public:
  using value_type = void;
  using error_type = E;

  constexpr Expected() noexcept : error_{}, has_value_{true} {}

  constexpr Expected(Unexpected<E> error) noexcept
      : error_{error.error}, has_value_{false} {}

  [[nodiscard]] constexpr bool has_value() const noexcept {
    return has_value_;
  }

  [[nodiscard]] constexpr explicit operator bool() const noexcept {
    return has_value_;
  }

  constexpr void value() const noexcept {}

  // Precondition: !has_value().
  [[nodiscard]] constexpr E& error() & noexcept {
    return error_;
  }

  // Precondition: !has_value().
  [[nodiscard]] constexpr const E& error() const& noexcept {
    return error_;
  }

 private:
  E error_;
  bool has_value_;
};

}  // namespace embedded