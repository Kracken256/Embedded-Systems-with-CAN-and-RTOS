#pragma once
// ---------------------------------------------------------------------------
//  Static RTOS storage.
//
//  Every object in this header owns its storage as a member. There is no heap,
//  no hidden allocation, and no constructor that can fail. The FreeRTOS chapter
//  binds these types to xTaskCreateStatic() and xQueueCreateStatic() in a
//  platform adapter; the host tests exercise the storage contract directly.
//
//  StaticTask owns exactly StackWords 32-bit stack words, aligned to the AAPCS
//  eight-byte requirement, plus one TaskControlBlock.
//
//  StaticQueue is a fixed-capacity multi-producer/multi-consumer queue guarded
//  by a short critical section. It is the storage model for a FreeRTOS queue,
//  not a lock-free queue; the critical section bounds the operation to a copy
//  and two index updates.
// ---------------------------------------------------------------------------

#include <array>
#include <span>
#include <type_traits>

#include "embedded/types.hpp"
#include "hal/sync.hpp"
#include "rtos/scheduler.hpp"

namespace embedded::rtos {

template <usize StackWords>
class StaticTask {
 public:
  static_assert(StackWords >= 16u, "a task stack needs at least 16 words");
  static_assert(StackWords <= 65536u, "a 256 KiB stack is not a static task");

  StaticTask(const char* name, Priority priority, u32 period_ticks) noexcept
      : tcb_{name, priority, TaskState::dormant, period_ticks, period_ticks, 0u,
             0u} {}

  StaticTask(const StaticTask&) = delete;
  StaticTask& operator=(const StaticTask&) = delete;

  [[nodiscard]] std::span<u32> stack() noexcept {
    return std::span<u32>(stack_.data(), stack_.size());
  }

  [[nodiscard]] std::span<const u32> stack() const noexcept {
    return std::span<const u32>(stack_.data(), stack_.size());
  }

  [[nodiscard]] constexpr usize stack_words() const noexcept {
    return StackWords;
  }

  [[nodiscard]] TaskControlBlock& tcb() noexcept { return tcb_; }
  [[nodiscard]] const TaskControlBlock& tcb() const noexcept { return tcb_; }

  [[nodiscard]] TaskId id() const noexcept { return id_; }

  void assign(TaskId id) noexcept { id_ = id; }

 private:
  alignas(8) std::array<u32, StackWords> stack_{};
  TaskControlBlock tcb_{};
  TaskId id_{kInvalidTask};
};

template <typename T, usize N>
class StaticQueue {
  static_assert(N >= 2u, "a static queue needs at least two slots");
  static_assert(std::is_trivially_copyable_v<T>,
                "StaticQueue payload must be trivially copyable");

 public:
  StaticQueue() noexcept = default;

  StaticQueue(const StaticQueue&) = delete;
  StaticQueue& operator=(const StaticQueue&) = delete;

  [[nodiscard]] bool push(const T& value) noexcept {
    hal::CriticalSection guard{};
    if (count_ == N) {
      return false;
    }
    slots_[head_] = value;
    head_ = (head_ + 1u) % N;
    ++count_;
    return true;
  }

  [[nodiscard]] bool pop(T& value) noexcept {
    hal::CriticalSection guard{};
    if (count_ == 0u) {
      return false;
    }
    value = slots_[tail_];
    tail_ = (tail_ + 1u) % N;
    --count_;
    return true;
  }

  [[nodiscard]] usize size() const noexcept {
    hal::CriticalSection guard{};
    return count_;
  }

  [[nodiscard]] constexpr usize capacity() const noexcept { return N; }
  [[nodiscard]] bool empty() const noexcept { return size() == 0u; }
  [[nodiscard]] bool full() const noexcept { return size() == N; }

 private:
  std::array<T, N> slots_{};
  usize head_{0u};
  usize tail_{0u};
  usize count_{0u};
};

}  // namespace embedded::rtos