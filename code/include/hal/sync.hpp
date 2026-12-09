#pragma once
// ---------------------------------------------------------------------------
//  Critical sections and lock-free single-producer/single-consumer storage.
//
//  CriticalSection saves the architectural interrupt state and masks interrupts
//  for the lifetime of the object. On Cortex-M the state is PRIMASK; on the host
//  the same nesting contract is modelled by a counter so that the RAII shape and
//  the nesting rules are testable without a target.
//
//  SpscRingBuffer is the other half of the contract: it never masks interrupts.
//  It publishes with release and observes with acquire, and it is correct only
//  with exactly one producer and one consumer. That restriction is a documented
//  precondition, not an assumption hidden in the implementation.
//
//  MISRA C++:2023 intent: no dynamic storage, no exceptions, explicit
//  conversions, one statement per declaration, and no reliance on volatile for
//  inter-thread ordering.
// ---------------------------------------------------------------------------

#include <array>
#include <atomic>
#include <type_traits>

#include "embedded/types.hpp"

namespace embedded::hal {

namespace detail {

#if defined(__arm__) || defined(__ARM_ARCH)
// The architectural interrupt mask. Inline assembly keeps this header free of a
// CMSIS dependency; the instruction is available on every ARMv7-M profile.
[[nodiscard]] inline u32 save_and_disable_interrupts() noexcept {
  u32 primask = 0u;
  __asm volatile("mrs %0, primask" : "=r"(primask) : : "memory");
  __asm volatile("cpsid i" : : : "memory");
  return primask;
}

inline void restore_interrupts(u32 primask) noexcept {
  __asm volatile("msr primask, %0" : : "r"(primask) : "memory");
}
#else
// Host model: a nesting counter, not a claim about a real interrupt controller.
// It exists so that the RAII contract, the nesting rule, and the restoration
// rule can be exercised by a deterministic unit test.
inline u32 g_critical_depth = 0u;

[[nodiscard]] inline u32 save_and_disable_interrupts() noexcept {
  const u32 previous = g_critical_depth;
  ++g_critical_depth;
  return previous;
}

inline void restore_interrupts(u32 previous) noexcept {
  g_critical_depth = previous;
}
#endif

}  // namespace detail

class CriticalSection {
 public:
  CriticalSection() noexcept
      : saved_(detail::save_and_disable_interrupts()) {}

  ~CriticalSection() noexcept { detail::restore_interrupts(saved_); }

  CriticalSection(const CriticalSection&) = delete;
  CriticalSection& operator=(const CriticalSection&) = delete;
  CriticalSection(CriticalSection&&) = delete;
  CriticalSection& operator=(CriticalSection&&) = delete;

 private:
  u32 saved_;
};

// ---------------------------------------------------------------------------
//  SpscRingBuffer<T, N>
//
//  N is the storage size and must be a power of two. One slot is reserved to
//  distinguish full from empty, so the usable capacity is N - 1.
//
//  Producer:  push() only.  Consumer:  pop() only.
//  Publication: the store to data precedes the release store to head_.
//  Observation: the acquire load of head_ precedes the load from data.
// ---------------------------------------------------------------------------
template <typename T, usize N>
class SpscRingBuffer {
  static_assert(N >= 2u, "ring buffer needs at least two slots");
  static_assert((N & (N - 1u)) == 0u, "ring buffer capacity must be a power of two");
  static_assert(std::is_trivially_copyable_v<T>,
                "SpscRingBuffer payload must be trivially copyable");

 public:
  SpscRingBuffer() noexcept = default;

  SpscRingBuffer(const SpscRingBuffer&) = delete;
  SpscRingBuffer& operator=(const SpscRingBuffer&) = delete;

  [[nodiscard]] bool push(const T& value) noexcept {
    const usize head = head_.load(std::memory_order_relaxed);
    const usize next = (head + 1u) & (N - 1u);
    if (next == tail_.load(std::memory_order_acquire)) {
      return false;
    }
    buffer_[head] = value;
    head_.store(next, std::memory_order_release);
    return true;
  }

  [[nodiscard]] bool pop(T& value) noexcept {
    const usize tail = tail_.load(std::memory_order_relaxed);
    if (tail == head_.load(std::memory_order_acquire)) {
      return false;
    }
    value = buffer_[tail];
    tail_.store((tail + 1u) & (N - 1u), std::memory_order_release);
    return true;
  }

  [[nodiscard]] constexpr usize capacity() const noexcept { return N - 1u; }

  [[nodiscard]] usize size() const noexcept {
    const usize head = head_.load(std::memory_order_acquire);
    const usize tail = tail_.load(std::memory_order_acquire);
    return (head + N - tail) & (N - 1u);
  }

  [[nodiscard]] bool empty() const noexcept { return size() == 0u; }
  [[nodiscard]] bool full() const noexcept { return size() == capacity(); }

 private:
  std::array<T, N> buffer_{};
  std::atomic<usize> head_{0u};
  std::atomic<usize> tail_{0u};
};

}  // namespace embedded::hal