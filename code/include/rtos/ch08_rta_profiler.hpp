#pragma once
// ---------------------------------------------------------------------------
//  Scheduling analysis, WCET measurement, and priority-ceiling locking.
//
//  Four types carry the chapter invariant:
//
//    RtaTask            one periodic task with cycle-denominated C_i, T_i,
//                       D_i, and B_i. The units are in the field names so a
//                       millisecond value cannot be passed as a cycle count.
//    RtaAnalysis<N>     fixed-capacity response-time analysis. It assigns
//                       rate-monotonic priorities (or Audsley priorities),
//                       solves the recurrence by fixed-point iteration, and
//                       reports the first task that misses its deadline or
//                       exhausts the iteration budget.
//    WcetProfiler<N>    a bounded sample record for DWT cycle counts. It
//                       reports the maximum, never the mean, because a mean
//                       cannot bound an execution time.
//    PriorityCeilingMutex<C>
//                       a non-recursive mutex whose ceiling is a template
//                       argument. A holder runs at the ceiling, so a lower-
//                       priority critical section cannot be preempted by a
//                       task that is a declared user of the same mutex.
//
//  The code is header-only, freestanding C++20. It uses static storage, no
//  exceptions, no RTTI, no virtual dispatch, and no dynamic allocation. Every
//  fallible operation returns Expected<T, E>; no function sets a global error
//  flag or returns a sentinel that overlaps the valid domain.
//
//  MISRA C++:2023 intent: explicit conversions at every width change, no
//  pointer arithmetic beyond an array bound, fixed underlying types for every
//  enumeration, every object initialized, no unused parameter, and named
//  constants in place of semantic magic numbers. The only integer-to-pointer
//  conversion is the one already confined to hal/register.hpp.
// ---------------------------------------------------------------------------

#include <array>
#include <cstdint>

#include "embedded/expected.hpp"
#include "embedded/types.hpp"
#include "hal/register.hpp"
#include "rtos/scheduler.hpp"

namespace embedded::rtos {

// ---------------------------------------------------------------------------
//  DWT cycle counter
//
//  The Cortex-M4F Data Watchpoint and Trace unit exposes a free-running
//  32-bit cycle counter. Three registers matter:
//
//    DEMCR      bit 24 TRCENA enables the trace and debug block.
//    DWT_CTRL   bit 0 CYCCNTENA starts the cycle counter.
//    DWT_CYCCNT the counter itself, one count per core clock.
//
//  At 170 MHz the counter wraps every 2^32 / 170e6 = 25.26 s. The subtraction
//  in elapsed() is modulo 2^32, so one wrap inside a measurement is handled.
//  Two wraps are not: the caller must keep every measured interval shorter
//  than 25.26 s, which is more than four orders of magnitude above a task's
//  WCET.
// ---------------------------------------------------------------------------
using DemcrRegister = hal::mmio32<0xE000'EDFCu>;
using DwtControlRegister = hal::mmio32<0xE000'1000u>;
using DwtCycleCountRegister = hal::mmio32<0xE000'1004u>;

inline constexpr u32 kDemcrTraceEnable = u32{1} << 24u;
inline constexpr u32 kDwtCycleCounterEnable = u32{1} << 0u;

struct DwtCycleCounter {
  // Precondition: the debug probe has not locked the DWT. TRCENA must be set
  // before CYCCNTENA; the two writes are ordered by the program.
  static void enable() noexcept {
    DemcrRegister::write(DemcrRegister::read() | kDemcrTraceEnable);
    DwtControlRegister::write(DwtControlRegister::read() |
                              kDwtCycleCounterEnable);
  }

  [[nodiscard]] static u32 read() noexcept {
    return DwtCycleCountRegister::read();
  }

  // Unsigned subtraction is the wrap-safe difference. The result is valid
  // when end_cycles >= start_cycles in the modular sense and fewer than 2^32
  // cycles have elapsed.
  [[nodiscard]] static constexpr u32 elapsed(u32 start_cycles,
                                             u32 end_cycles) noexcept {
    return end_cycles - start_cycles;
  }
};

// ---------------------------------------------------------------------------
//  WCET samples
//
//  A WCET claim is a maximum, so the profiler stores every accepted sample
//  and exposes the maximum. It deliberately has no mean accessor: an average
//  is a property of the observed workload, not a bound on the next release.
//
//  The capacity is the measurement budget. When it is full, add_sample()
//  returns sample_buffer_full instead of overwriting the oldest sample; the
//  campaign either stops with a recorded maximum or is restarted with a
//  larger capacity. Silent overwrite would make the reported maximum depend
//  on the order of the samples.
// ---------------------------------------------------------------------------
enum class WcetError : u8 {
  sample_buffer_full = 0,
  zero_cycles = 1,
  clock_is_zero = 2,
};

struct WcetSummary {
  u32 max_cycles{0};
  u32 min_cycles{0};
  usize samples{0};
  bool buffer_full{false};
};

template <usize MaxSamples>
class WcetProfiler {
 public:
  static_assert(MaxSamples > 0u, "a profiler needs at least one sample slot");
  static_assert(MaxSamples <= 4096u,
                "a larger sample window belongs in a trace buffer");

  WcetProfiler() noexcept = default;

  WcetProfiler(const WcetProfiler&) = delete;
  WcetProfiler& operator=(const WcetProfiler&) = delete;

  [[nodiscard]] Expected<void, WcetError> add_sample(u32 cycles) noexcept {
    if (cycles == 0u) {
      return unexpected(WcetError::zero_cycles);
    }
    if (count_ >= MaxSamples) {
      return unexpected(WcetError::sample_buffer_full);
    }
    samples_[count_] = cycles;
    ++count_;
    if (count_ == 1u || cycles > max_cycles_) {
      max_cycles_ = cycles;
    }
    if (count_ == 1u || cycles < min_cycles_) {
      min_cycles_ = cycles;
    }
    return {};
  }

  // Record one interval whose endpoints came from DwtCycleCounter::read().
  // The subtraction is modulo 2^32, so a single counter wrap is harmless.
  [[nodiscard]] Expected<void, WcetError> record_interval(
      u32 start_cycles, u32 end_cycles) noexcept {
    return add_sample(DwtCycleCounter::elapsed(start_cycles, end_cycles));
  }

  [[nodiscard]] WcetSummary summary() const noexcept {
    return WcetSummary{max_cycles_, min_cycles_, count_, count_ >= MaxSamples};
  }

  [[nodiscard]] u32 max_cycles() const noexcept { return max_cycles_; }
  [[nodiscard]] u32 min_cycles() const noexcept { return min_cycles_; }
  [[nodiscard]] usize sample_count() const noexcept { return count_; }
  [[nodiscard]] constexpr usize capacity() const noexcept { return MaxSamples; }
  [[nodiscard]] bool full() const noexcept { return count_ >= MaxSamples; }

  // Convert the maximum to nanoseconds at the core clock that produced the
  // cycles. The division rounds up, so the duration never understates the
  // measured bound. A zero clock is an error, not an infinite duration.
  [[nodiscard]] Expected<u64, WcetError> max_nanoseconds(
      u32 core_clock_hz) const noexcept {
    if (core_clock_hz == 0u) {
      return unexpected(WcetError::clock_is_zero);
    }
    const u64 numerator =
        static_cast<u64>(max_cycles_) * u64{1'000'000'000};
    const u64 denominator = static_cast<u64>(core_clock_hz);
    return (numerator + denominator - 1u) / denominator;
  }

 private:
  std::array<u32, MaxSamples> samples_{};
  usize count_{0};
  u32 max_cycles_{0};
  u32 min_cycles_{0};
};

// ---------------------------------------------------------------------------
//  Response-time analysis
//
//  RtaTask uses cycles, not milliseconds, because the analysis is exact only
//  when every term is on the same clock. A caller that measured in
//  microseconds converts to cycles before adding the task, and the field names
//  keep that conversion visible.
//
//  The array order is the priority order after assign_rate_monotonic() or
//  assign_audsley(): index 0 is the most urgent task. add_task() validates the
//  constrained-deadline domain D_i <= T_i; an arbitrary-deadline task needs a
//  busy-period analysis that this header does not claim to implement.
// ---------------------------------------------------------------------------
struct RtaTask {
  const char* name{nullptr};
  u32 wcet_cycles{0};      // C_i
  u32 period_cycles{0};    // T_i
  u32 deadline_cycles{0};  // D_i, constrained: D_i <= T_i
  u32 blocking_cycles{0};  // B_i, worst-case blocking by lower-priority work
};

enum class RtaError : u8 {
  task_capacity_full = 0,
  zero_period = 1,
  zero_wcet = 2,
  zero_deadline = 3,
  deadline_exceeds_period = 4,
  empty_task_set = 5,
  no_priority_assignment = 6,
};

enum class RtaVerdict : u8 {
  met = 0,
  missed = 1,
  inconclusive = 2,
};

template <usize Capacity>
class RtaAnalysis {
 public:
  static_assert(Capacity > 0u, "an analysis needs at least one task slot");
  static_assert(Capacity <= 64u,
                "more than 64 tasks needs a different data structure");

  static constexpr usize kNoTask = Capacity;
  static constexpr u32 kIterationLimit = 256u;
  static constexpr u32 kMaxCycles = 0xFFFF'FFFFu;

  struct TaskResult {
    u32 response_cycles{0};  // R_i, saturated at kMaxCycles on a huge miss
    u32 iterations{0};       // recurrence evaluations used for this task
    RtaVerdict verdict{RtaVerdict::inconclusive};
  };

  struct Report {
    bool schedulable{false};
    bool diverged{false};
    usize first_unschedulable{kNoTask};
    u32 first_unschedulable_iterations{0};
    u64 utilisation_ppm{0};  // sum C_i/T_i, rounded up per task
    bool utilisation_feasible{false};
    std::array<TaskResult, Capacity> tasks{};
  };

  RtaAnalysis() noexcept = default;

  [[nodiscard]] Expected<void, RtaError> add_task(
      const RtaTask& entry) noexcept {
    if (count_ >= Capacity) {
      return unexpected(RtaError::task_capacity_full);
    }
    if (entry.period_cycles == 0u) {
      return unexpected(RtaError::zero_period);
    }
    if (entry.wcet_cycles == 0u) {
      return unexpected(RtaError::zero_wcet);
    }
    if (entry.deadline_cycles == 0u) {
      return unexpected(RtaError::zero_deadline);
    }
    if (entry.deadline_cycles > entry.period_cycles) {
      return unexpected(RtaError::deadline_exceeds_period);
    }
    tasks_[count_] = entry;
    ++count_;
    return {};
  }

  // Rate-monotonic order: the shorter period gets the more urgent priority.
  // The sort is stable, so equal periods keep their insertion order. The cost
  // is O(N^2) moves for N tasks; N is a compile-time capacity and is small.
  void assign_rate_monotonic() noexcept {
    for (usize i = 1u; i < count_; ++i) {
      const RtaTask key = tasks_[i];
      usize j = i;
      while (j > 0u && tasks_[j - 1u].period_cycles > key.period_cycles) {
        tasks_[j] = tasks_[j - 1u];
        --j;
      }
      tasks_[j] = key;
    }
  }

  // Audsley's optimal priority assignment. Priorities are assigned from the
  // lowest level upward. At each level, a candidate fits when its response
  // time is at most its deadline while every still-unassigned task is treated
  // as higher priority. If no candidate fits at a level, no fixed-priority
  // assignment can schedule the set under this test.
  //
  // The method is optimal only when the schedulability test is independent of
  // the relative order of the higher-priority tasks. The supplied B_i is such
  // a term: it is a worst-case bound, not a function of the final order.
  [[nodiscard]] Expected<void, RtaError> assign_audsley() noexcept {
    if (count_ == 0u) {
      return unexpected(RtaError::empty_task_set);
    }
    std::array<RtaTask, Capacity> ordered{};
    std::array<bool, Capacity> assigned{};

    for (usize level = count_; level > 0u; --level) {
      const usize slot = level - 1u;
      bool found = false;
      usize candidate = 0u;
      for (usize index = 0u; index < count_; ++index) {
        if (assigned[index]) {
          continue;
        }
        std::array<bool, Capacity> higher{};
        for (usize other = 0u; other < count_; ++other) {
          higher[other] = !assigned[other] && other != index;
        }
        const ResponseOutcome outcome = response_with_higher(index, higher);
        if (outcome.verdict == RtaVerdict::met) {
          candidate = index;
          found = true;
          break;
        }
      }
      if (!found) {
        return unexpected(RtaError::no_priority_assignment);
      }
      ordered[slot] = tasks_[candidate];
      assigned[candidate] = true;
    }
    tasks_ = ordered;
    return {};
  }

  [[nodiscard]] Report analyse() const noexcept {
    Report report{};
    report.utilisation_ppm = utilisation_ppm();
    report.utilisation_feasible = report.utilisation_ppm <= 1'000'000u;
    report.first_unschedulable = kNoTask;

    for (usize index = 0u; index < count_; ++index) {
      std::array<bool, Capacity> higher{};
      for (usize other = 0u; other < index; ++other) {
        higher[other] = true;
      }
      const ResponseOutcome outcome = response_with_higher(index, higher);
      TaskResult result{};
      result.response_cycles = saturate_cycles(outcome.response_cycles);
      result.iterations = outcome.iterations;
      result.verdict = outcome.verdict;
      report.tasks[index] = result;

      if (result.verdict != RtaVerdict::met &&
          report.first_unschedulable == kNoTask) {
        report.first_unschedulable = index;
        report.first_unschedulable_iterations = result.iterations;
      }
      if (result.verdict == RtaVerdict::inconclusive) {
        report.diverged = true;
      }
    }
    report.schedulable =
        count_ > 0u && report.first_unschedulable == kNoTask;
    return report;
  }

  [[nodiscard]] u64 utilisation_ppm() const noexcept {
    u64 sum = 0u;
    for (usize index = 0u; index < count_; ++index) {
      const u64 wcet = static_cast<u64>(tasks_[index].wcet_cycles);
      const u64 period = static_cast<u64>(tasks_[index].period_cycles);
      const u64 term = (wcet * u64{1'000'000} + period - 1u) / period;
      sum += term;
    }
    return sum;
  }

  [[nodiscard]] usize size() const noexcept { return count_; }
  [[nodiscard]] constexpr usize capacity() const noexcept { return Capacity; }
  [[nodiscard]] const RtaTask& at(usize index) const noexcept {
    return tasks_[index];
  }

 private:
  struct ResponseOutcome {
    u64 response_cycles{0};
    u32 iterations{0};
    RtaVerdict verdict{RtaVerdict::inconclusive};
  };

  // The recurrence is evaluated against an explicit higher-priority mask. The
  // same code serves the fixed priority order of analyse() and the
  // unassigned-set test of assign_audsley(); there is no second recurrence.
  [[nodiscard]] ResponseOutcome response_with_higher(
      usize subject, const std::array<bool, Capacity>& higher) const noexcept {
    const RtaTask& entry = tasks_[subject];
    const u64 base = static_cast<u64>(entry.wcet_cycles) +
                     static_cast<u64>(entry.blocking_cycles);
    if (base > static_cast<u64>(entry.deadline_cycles)) {
      return ResponseOutcome{base, 0u, RtaVerdict::missed};
    }

    usize higher_count = 0u;
    for (usize index = 0u; index < count_; ++index) {
      if (higher[index]) {
        ++higher_count;
      }
    }
    if (higher_count == 0u) {
      return ResponseOutcome{base, 0u, RtaVerdict::met};
    }

    u64 response = base;
    for (u32 iteration = 1u; iteration <= kIterationLimit; ++iteration) {
      u64 next = base;
      for (usize index = 0u; index < count_; ++index) {
        if (!higher[index]) {
          continue;
        }
        const u64 period = static_cast<u64>(tasks_[index].period_cycles);
        const u64 releases = (response + period - 1u) / period;
        const u64 term = releases * static_cast<u64>(tasks_[index].wcet_cycles);
        if (term > static_cast<u64>(kMaxCycles) - next) {
          return ResponseOutcome{static_cast<u64>(kMaxCycles), iteration,
                                 RtaVerdict::missed};
        }
        next += term;
        if (next > static_cast<u64>(entry.deadline_cycles)) {
          return ResponseOutcome{next, iteration, RtaVerdict::missed};
        }
      }
      if (next == response) {
        return ResponseOutcome{next, iteration, RtaVerdict::met};
      }
      response = next;
    }
    return ResponseOutcome{response, kIterationLimit, RtaVerdict::inconclusive};
  }

  [[nodiscard]] static u32 saturate_cycles(u64 cycles) noexcept {
    if (cycles > static_cast<u64>(kMaxCycles)) {
      return kMaxCycles;
    }
    return static_cast<u32>(cycles);
  }

  std::array<RtaTask, Capacity> tasks_{};
  usize count_{0};
};

// ---------------------------------------------------------------------------
//  Priority ceiling mutex
//
//  The ceiling is a template argument, which makes it part of the type: a
//  mutex whose ceiling is 10 cannot be constructed with a run-time value of
//  12. A task is a declared user only when its base priority is no more urgent
//  than the ceiling (P_i >= C numerically, because a smaller number is more
//  urgent). The holder runs at the ceiling until it unlocks.
//
//  lock() reports acquired or blocked as a value. The kernel is responsible
//  for removing a blocked task from the ready list; this type records the
//  decision and the priority the owner must run at. unlock() reports the
//  priority the releasing task returns to and the priority inherited by the
//  next owner, so a test can observe the protocol rather than infer it.
// ---------------------------------------------------------------------------
inline constexpr Priority kCeilingNoPriority = 0xFFu;

enum class CeilingError : u8 {
  invalid_task = 0,
  ceiling_violation = 1,
  recursive_lock = 2,
  already_waiting = 3,
  wait_queue_full = 4,
  not_owner = 5,
  not_waiting = 6,
};

enum class CeilingLock : u8 { acquired = 0, blocked = 1 };

struct CeilingUnlockReport {
  TaskId next_owner{kInvalidTask};
  Priority restored_priority{kCeilingNoPriority};
  Priority inherited_priority{kCeilingNoPriority};
};

template <Priority Ceiling>
class PriorityCeilingMutex {
 public:
  static_assert(Ceiling < kCeilingNoPriority,
                "the ceiling must be a real priority, not the sentinel");
  static constexpr usize kMaxWaiters = 4u;

  PriorityCeilingMutex() noexcept = default;

  PriorityCeilingMutex(const PriorityCeilingMutex&) = delete;
  PriorityCeilingMutex& operator=(const PriorityCeilingMutex&) = delete;

  [[nodiscard]] static constexpr Priority ceiling() noexcept { return Ceiling; }

  [[nodiscard]] Expected<CeilingLock, CeilingError> lock(
      TaskId task, Priority base_priority) noexcept {
    if (task == kInvalidTask) {
      return unexpected(CeilingError::invalid_task);
    }
    if (base_priority < Ceiling) {
      // The caller is more urgent than every declared user, so the static
      // ceiling was computed from the wrong task set.
      return unexpected(CeilingError::ceiling_violation);
    }
    if (owner_ == task) {
      return unexpected(CeilingError::recursive_lock);
    }
    if (owner_ == kInvalidTask) {
      owner_ = task;
      owner_base_ = base_priority;
      owner_effective_ = Ceiling;
      return CeilingLock::acquired;
    }
    for (usize index = 0u; index < static_cast<usize>(waiter_count_); ++index) {
      if (waiters_[index].task == task) {
        return unexpected(CeilingError::already_waiting);
      }
    }
    if (static_cast<usize>(waiter_count_) >= kMaxWaiters) {
      return unexpected(CeilingError::wait_queue_full);
    }
    waiters_[static_cast<usize>(waiter_count_)] = Waiter{task, base_priority};
    waiter_count_ = static_cast<u8>(static_cast<usize>(waiter_count_) + 1u);
    recompute_effective();
    return CeilingLock::blocked;
  }

  [[nodiscard]] Expected<CeilingUnlockReport, CeilingError> unlock(
      TaskId task) noexcept {
    if (task == kInvalidTask || owner_ != task) {
      return unexpected(CeilingError::not_owner);
    }
    CeilingUnlockReport report{};
    report.restored_priority = owner_base_;

    if (waiter_count_ == 0u) {
      owner_ = kInvalidTask;
      owner_base_ = kCeilingNoPriority;
      owner_effective_ = kCeilingNoPriority;
      return report;
    }

    const usize next = most_urgent_waiter();
    const Waiter next_waiter = waiters_[next];
    remove_waiter(next);
    owner_ = next_waiter.task;
    owner_base_ = next_waiter.base_priority;
    recompute_effective();
    report.next_owner = owner_;
    report.inherited_priority = owner_effective_;
    return report;
  }

  [[nodiscard]] Expected<void, CeilingError> cancel_wait(TaskId task) noexcept {
    if (task == kInvalidTask) {
      return unexpected(CeilingError::invalid_task);
    }
    for (usize index = 0u; index < static_cast<usize>(waiter_count_); ++index) {
      if (waiters_[index].task == task) {
        remove_waiter(index);
        recompute_effective();
        return {};
      }
    }
    return unexpected(CeilingError::not_waiting);
  }

  [[nodiscard]] TaskId owner() const noexcept { return owner_; }

  [[nodiscard]] Priority base_priority() const noexcept { return owner_base_; }

  [[nodiscard]] Priority effective_priority() const noexcept {
    return owner_effective_;
  }

  [[nodiscard]] bool boosted() const noexcept {
    return owner_ != kInvalidTask && owner_effective_ < owner_base_;
  }

  [[nodiscard]] usize waiter_count() const noexcept {
    return static_cast<usize>(waiter_count_);
  }

  [[nodiscard]] bool is_waiting(TaskId task) const noexcept {
    for (usize index = 0u; index < static_cast<usize>(waiter_count_); ++index) {
      if (waiters_[index].task == task) {
        return true;
      }
    }
    return false;
  }

 private:
  struct Waiter {
    TaskId task{kInvalidTask};
    Priority base_priority{0u};
  };

  // Every waiter has a base priority at least as urgent as the ceiling, so no
  // waiter can pull the owner below the ceiling. The inherited priority is
  // therefore the ceiling itself whenever the base priority is less urgent.
  void recompute_effective() noexcept {
    owner_effective_ = owner_base_ < Ceiling ? owner_base_ : Ceiling;
  }

  [[nodiscard]] usize most_urgent_waiter() const noexcept {
    usize best = 0u;
    for (usize index = 1u; index < static_cast<usize>(waiter_count_); ++index) {
      if (waiters_[index].base_priority < waiters_[best].base_priority) {
        best = index;
      }
    }
    return best;
  }

  void remove_waiter(usize position) noexcept {
    const usize count = static_cast<usize>(waiter_count_);
    for (usize index = position; index + 1u < count; ++index) {
      waiters_[index] = waiters_[index + 1u];
    }
    waiters_[count - 1u] = Waiter{};
    waiter_count_ = static_cast<u8>(count - 1u);
  }

  std::array<Waiter, kMaxWaiters> waiters_{};
  TaskId owner_{kInvalidTask};
  Priority owner_base_{kCeilingNoPriority};
  Priority owner_effective_{kCeilingNoPriority};
  u8 waiter_count_{0u};
};

}  // namespace embedded::rtos