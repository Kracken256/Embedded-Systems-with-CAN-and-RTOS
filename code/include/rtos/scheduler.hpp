#pragma once
// ---------------------------------------------------------------------------
//  A fixed-capacity task model and priority scheduler.
//
//  This is the analysable skeleton the RTOS chapters build on, not a kernel.
//  It uses static storage, performs no allocation, and has no hidden locks.
// ---------------------------------------------------------------------------

#include <array>

#include "embedded/types.hpp"

namespace embedded::rtos {

using TaskId = u8;
inline constexpr TaskId kInvalidTask = 0xFFu;

// Numerically lower is more urgent, matching the CMSIS priority convention.
using Priority = u8;

enum class TaskState : u8 {
  dormant,
  ready,
  running,
  blocked,
  suspended,
};

struct TaskControlBlock {
  const char* name{nullptr};
  Priority priority{0};
  TaskState state{TaskState::dormant};
  u32 period_ticks{0};
  u32 remaining_ticks{0};
  u32 releases{0};
  u32 deadline_misses{0};
};

template <usize Capacity>
class Scheduler {
 public:
  static_assert(Capacity > 0u, "a scheduler needs at least one task slot");
  static_assert(Capacity < static_cast<usize>(kInvalidTask),
                "task capacity must leave room for kInvalidTask");

  Scheduler() noexcept = default;

  [[nodiscard]] TaskId add_task(const char* name, Priority priority,
                                u32 period_ticks) noexcept {
    if (count_ >= Capacity || period_ticks == 0u) {
      return kInvalidTask;
    }
    const auto id = static_cast<TaskId>(count_);
    tasks_[count_] = TaskControlBlock{name, priority, TaskState::ready,
                                      period_ticks, period_ticks, 0u, 0u};
    ++count_;
    return id;
  }

  [[nodiscard]] TaskId highest_ready() const noexcept {
    TaskId best = kInvalidTask;
    for (usize i = 0; i < count_; ++i) {
      const auto& task = tasks_[i];
      if (task.state != TaskState::ready) {
        continue;
      }
      if (best == kInvalidTask ||
          task.priority < tasks_[static_cast<usize>(best)].priority) {
        best = static_cast<TaskId>(i);
      }
    }
    return best;
  }

  // Choose the most urgent ready task and mark it running. A previously
  // running task is returned to ready so that a forced reschedule cannot lose
  // it.
  TaskId dispatch() noexcept {
    if (running_ != kInvalidTask &&
        tasks_[static_cast<usize>(running_)].state == TaskState::running) {
      tasks_[static_cast<usize>(running_)].state = TaskState::ready;
    }
    running_ = highest_ready();
    if (running_ != kInvalidTask) {
      tasks_[static_cast<usize>(running_)].state = TaskState::running;
    }
    return running_;
  }

  void complete(TaskId id) noexcept {
    if (!valid_id(id)) {
      return;
    }
    auto& task = tasks_[static_cast<usize>(id)];
    if (task.state == TaskState::running) {
      task.state = TaskState::ready;
      task.remaining_ticks = task.period_ticks;
      if (running_ == id) {
        running_ = kInvalidTask;
      }
    }
  }

  // Advance the tick counter. Every released task counts down; when the
  // countdown reaches zero it is released again. Deadline accounting is left to
  // the response-time analysis in Chapter 8, which owns the blocking term.
  void tick() noexcept {
    for (usize i = 0; i < count_; ++i) {
      auto& task = tasks_[i];
      if (task.state == TaskState::dormant ||
          task.state == TaskState::suspended || task.remaining_ticks == 0u) {
        continue;
      }
      --task.remaining_ticks;
      if (task.remaining_ticks == 0u) {
        ++task.releases;
        task.remaining_ticks = task.period_ticks;
      }
    }
  }

  [[nodiscard]] const TaskControlBlock* task(TaskId id) const noexcept {
    if (!valid_id(id)) {
      return nullptr;
    }
    return &tasks_[static_cast<usize>(id)];
  }

  [[nodiscard]] TaskId running() const noexcept { return running_; }
  [[nodiscard]] usize size() const noexcept { return count_; }
  static constexpr usize capacity() noexcept { return Capacity; }

 private:
  [[nodiscard]] constexpr bool valid_id(TaskId id) const noexcept {
    return static_cast<usize>(id) < count_;
  }

  std::array<TaskControlBlock, Capacity> tasks_{};
  usize count_{0};
  TaskId running_{kInvalidTask};
};

}  // namespace embedded::rtos