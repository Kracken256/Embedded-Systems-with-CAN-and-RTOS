// ---------------------------------------------------------------------------
//  Host test for Chapter 8: scheduling, WCET, and response-time analysis.
//
//  The test is the executable form of the chapter invariant:
//
//    A task set is schedulable only when every response time fits its
//    deadline, with the blocking term included. Utilisation is a filter, not
//    a proof, and a mean execution time is not a WCET.
//
//  The test deliberately includes a set that passes the utilisation test but
//  misses a deadline once the blocking term is added. If the analysis ignored
//  B_i, that case would pass and this executable would fail.
// ---------------------------------------------------------------------------

#include "rtos/ch08_rta_profiler.hpp"

#include "test_support.hpp"

namespace {

using embedded::u32;
using embedded::u64;
using embedded::rtos::CeilingError;
using embedded::rtos::CeilingLock;
using embedded::rtos::DwtCycleCounter;
using embedded::rtos::kCeilingNoPriority;
using embedded::rtos::kInvalidTask;
using embedded::rtos::Priority;
using embedded::rtos::PriorityCeilingMutex;
using embedded::rtos::RtaAnalysis;
using embedded::rtos::RtaError;
using embedded::rtos::RtaTask;
using embedded::rtos::RtaVerdict;
using embedded::rtos::TaskId;
using embedded::rtos::WcetError;
using embedded::rtos::WcetProfiler;

[[nodiscard]] constexpr RtaTask make_task(const char* name, u32 wcet_cycles,
                                          u32 period_cycles,
                                          u32 deadline_cycles,
                                          u32 blocking_cycles) noexcept {
  return RtaTask{name, wcet_cycles, period_cycles, deadline_cycles,
                 blocking_cycles};
}

void test_blocking_changes_verdict() {
  // Three periodic tasks at 170 MHz: 10 %, 10 %, and 75 % utilisation
  // (17,000 cycles = 100 us, 34,000 = 200 us, 510,000 = 3 ms, and the logger
  // period is 680,000 cycles = 4 ms). The set passes every utilisation filter
  // (U = 0.95), and the exact test passes when B = 0. It is deliberately above
  // the three-task Liu-Layland bound of 0.7798, so the bound alone would leave
  // the question open.
  RtaAnalysis<3> clean_analysis;
  CHECK(clean_analysis
            .add_task(make_task("control", 17'000u, 170'000u, 170'000u, 0u))
            .has_value());
  CHECK(clean_analysis
            .add_task(
                make_task("telemetry", 34'000u, 340'000u, 340'000u, 0u))
            .has_value());
  CHECK(clean_analysis
            .add_task(make_task("logger", 510'000u, 680'000u, 680'000u, 0u))
            .has_value());

  const auto clean = clean_analysis.analyse();
  CHECK(clean.utilisation_feasible);
  CHECK(clean.utilisation_ppm == 950000u);
  CHECK(clean.schedulable);
  CHECK(clean.first_unschedulable == RtaAnalysis<3>::kNoTask);
  CHECK(clean.tasks[0].response_cycles == 17'000u);
  CHECK(clean.tasks[0].iterations == 0u);
  CHECK(clean.tasks[1].response_cycles == 51'000u);
  CHECK(clean.tasks[1].iterations == 2u);
  CHECK(clean.tasks[2].response_cycles == 646'000u);
  CHECK(clean.tasks[2].iterations == 3u);

  // The same task set, with one change: the logger holds a mutex for 289,000
  // cycles (1.7 ms at 170 MHz) and the telemetry task can be blocked by it.
  // Utilisation is still 950000 ppm, so the utilisation test still passes. The
  // exact recurrence now exceeds the telemetry deadline on its first
  // evaluation, so the reported 357,000 cycles is a witness of infeasibility,
  // not the exact response time.
  RtaAnalysis<3> blocked_analysis;
  CHECK(blocked_analysis
            .add_task(make_task("control", 17'000u, 170'000u, 170'000u, 0u))
            .has_value());
  CHECK(blocked_analysis
            .add_task(
                make_task("telemetry", 34'000u, 340'000u, 340'000u, 289'000u))
            .has_value());
  CHECK(blocked_analysis
            .add_task(make_task("logger", 510'000u, 680'000u, 680'000u, 0u))
            .has_value());

  const auto blocked = blocked_analysis.analyse();
  CHECK(blocked.utilisation_feasible);
  CHECK(blocked.utilisation_ppm == 950000u);
  CHECK(!blocked.schedulable);
  CHECK(blocked.first_unschedulable == 1u);
  CHECK(blocked.first_unschedulable_iterations == 1u);
  CHECK(blocked.tasks[1].verdict == RtaVerdict::missed);
  CHECK(blocked.tasks[1].response_cycles == 357'000u);
  CHECK(blocked.tasks[1].iterations == 1u);

  // The largest blocking term that still meets the telemetry deadline is
  // 272,000 cycles (1.6 ms at 170 MHz). At 272,000 the recurrence converges at
  // the deadline; at 272,001 the first evaluation crosses it.
  RtaAnalysis<3> boundary;
  CHECK(boundary.add_task(make_task("control", 17'000u, 170'000u, 170'000u, 0u))
            .has_value());
  CHECK(boundary
            .add_task(
                make_task("telemetry", 34'000u, 340'000u, 340'000u, 272'000u))
            .has_value());
  CHECK(boundary.add_task(make_task("logger", 510'000u, 680'000u, 680'000u, 0u))
            .has_value());
  const auto at_boundary = boundary.analyse();
  CHECK(at_boundary.schedulable);
  CHECK(at_boundary.tasks[1].response_cycles == 340'000u);
  CHECK(at_boundary.tasks[1].iterations == 2u);

  RtaAnalysis<3> over_boundary;
  CHECK(over_boundary
            .add_task(make_task("control", 17'000u, 170'000u, 170'000u, 0u))
            .has_value());
  CHECK(over_boundary
            .add_task(
                make_task("telemetry", 34'000u, 340'000u, 340'000u, 272'001u))
            .has_value());
  CHECK(over_boundary
            .add_task(make_task("logger", 510'000u, 680'000u, 680'000u, 0u))
            .has_value());
  const auto past_boundary = over_boundary.analyse();
  CHECK(!past_boundary.schedulable);
  CHECK(past_boundary.tasks[1].response_cycles == 340'001u);
  CHECK(past_boundary.tasks[1].iterations == 1u);
}

void test_rate_monotonic_assignment() {
  RtaAnalysis<3> analysis;
  // Insertion order is deliberately not priority order: the logger has the
  // longest period but is added first.
  CHECK(analysis.add_task(make_task("logger", 510'000u, 680'000u, 680'000u, 0u))
            .has_value());
  CHECK(analysis.add_task(make_task("control", 17'000u, 170'000u, 170'000u, 0u))
            .has_value());
  CHECK(analysis
            .add_task(
                make_task("telemetry", 34'000u, 340'000u, 340'000u, 0u))
            .has_value());

  analysis.assign_rate_monotonic();
  CHECK(analysis.at(0).period_cycles == 170'000u);
  CHECK(analysis.at(1).period_cycles == 340'000u);
  CHECK(analysis.at(2).period_cycles == 680'000u);

  const auto report = analysis.analyse();
  CHECK(report.schedulable);
  CHECK(report.tasks[0].response_cycles == 17'000u);
  CHECK(report.tasks[0].iterations == 0u);
  CHECK(report.tasks[1].response_cycles == 51'000u);
  CHECK(report.tasks[1].iterations == 2u);
  CHECK(report.tasks[2].response_cycles == 646'000u);
  CHECK(report.tasks[2].iterations == 3u);
}

void test_audsley_assignment() {
  // Task C has a long period but a short deadline. Rate-monotonic order puts
  // C last and misses its 5-cycle deadline; Audsley's assignment moves C to
  // the highest priority and produces a schedulable set.
  const auto task_a = make_task("a", 1u, 4u, 4u, 0u);
  const auto task_b = make_task("b", 2u, 6u, 6u, 0u);
  const auto task_c = make_task("c", 2u, 8u, 5u, 0u);

  RtaAnalysis<3> rate_monotonic;
  CHECK(rate_monotonic.add_task(task_a).has_value());
  CHECK(rate_monotonic.add_task(task_b).has_value());
  CHECK(rate_monotonic.add_task(task_c).has_value());
  rate_monotonic.assign_rate_monotonic();
  CHECK(rate_monotonic.at(0).period_cycles == 4u);
  CHECK(rate_monotonic.at(1).period_cycles == 6u);
  CHECK(rate_monotonic.at(2).period_cycles == 8u);

  const auto rm_report = rate_monotonic.analyse();
  CHECK(!rm_report.schedulable);
  CHECK(rm_report.first_unschedulable == 2u);
  CHECK(rm_report.tasks[2].verdict == RtaVerdict::missed);

  RtaAnalysis<3> audsley;
  CHECK(audsley.add_task(task_a).has_value());
  CHECK(audsley.add_task(task_b).has_value());
  CHECK(audsley.add_task(task_c).has_value());
  const auto assigned = audsley.assign_audsley();
  CHECK(assigned.has_value());
  CHECK(audsley.at(0).deadline_cycles == 5u);
  CHECK(audsley.at(1).period_cycles == 4u);
  CHECK(audsley.at(2).period_cycles == 6u);

  const auto opa_report = audsley.analyse();
  CHECK(opa_report.schedulable);
  CHECK(opa_report.tasks[0].response_cycles == 2u);
  CHECK(opa_report.tasks[1].response_cycles == 3u);
  CHECK(opa_report.tasks[2].response_cycles == 6u);

  // Two three-cycle tasks with a five-cycle period cannot both be scheduled:
  // whichever task is assigned the higher priority passes, and the other
  // needs six cycles. Audsley reports that no assignment exists.
  RtaAnalysis<2> impossible;
  CHECK(impossible.add_task(make_task("a", 3u, 5u, 3u, 0u)).has_value());
  CHECK(impossible.add_task(make_task("b", 3u, 5u, 3u, 0u)).has_value());
  const auto impossible_result = impossible.assign_audsley();
  CHECK(!impossible_result.has_value());
  if (!impossible_result.has_value()) {
    CHECK(impossible_result.error() == RtaError::no_priority_assignment);
  }
}

void test_divergence_detection() {
  // The highest-priority task consumes the full processor: 1000 cycles of
  // work every 1000 cycles. The low-priority task has a huge deadline, so the
  // recurrence grows without bound but does not cross the deadline inside the
  // 256-evaluation budget. The analysis must report an inconclusive result,
  // not a pass.
  RtaAnalysis<2> analysis;
  CHECK(analysis.add_task(make_task("saturating", 1000u, 1000u, 1000u, 0u))
            .has_value());
  CHECK(analysis.add_task(make_task("long", 1u, 0xFFFF'FFFFu, 0xFFFF'FFFFu, 0u))
            .has_value());

  const auto report = analysis.analyse();
  CHECK(!report.utilisation_feasible);
  CHECK(!report.schedulable);
  CHECK(report.diverged);
  CHECK(report.first_unschedulable == 1u);
  CHECK(report.first_unschedulable_iterations ==
        RtaAnalysis<2>::kIterationLimit);
  CHECK(report.tasks[1].iterations == RtaAnalysis<2>::kIterationLimit);
  CHECK(report.tasks[1].verdict == RtaVerdict::inconclusive);
}

void test_profiler_reports_max() {
  WcetProfiler<8> profiler;
  CHECK(profiler.add_sample(120u).has_value());
  CHECK(profiler.add_sample(340u).has_value());
  CHECK(profiler.add_sample(220u).has_value());
  CHECK(profiler.max_cycles() == 340u);
  CHECK(profiler.min_cycles() == 120u);
  CHECK(profiler.sample_count() == 3u);
  // The mean of 120, 340, and 220 is 226. The profiler must not report it.
  CHECK(profiler.max_cycles() != 226u);

  const auto summary = profiler.summary();
  CHECK(summary.max_cycles == 340u);
  CHECK(summary.min_cycles == 120u);
  CHECK(summary.samples == 3u);
  CHECK(!summary.buffer_full);

  const auto nanoseconds = profiler.max_nanoseconds(170'000'000u);
  CHECK(nanoseconds.has_value());
  CHECK(nanoseconds.value() == 2000u);

  WcetProfiler<2> wrap_profiler;
  CHECK(wrap_profiler.record_interval(0xFFFF'FFF0u, 0x0000'0010u).has_value());
  CHECK(wrap_profiler.max_cycles() == 32u);
  CHECK(wrap_profiler.add_sample(7u).has_value());
  CHECK(wrap_profiler.full());
  const auto full_result = wrap_profiler.add_sample(99u);
  CHECK(!full_result.has_value());
  if (!full_result.has_value()) {
    CHECK(full_result.error() == WcetError::sample_buffer_full);
  }

  WcetProfiler<1> zero_profiler;
  const auto zero_result = zero_profiler.add_sample(0u);
  CHECK(!zero_result.has_value());
  if (!zero_result.has_value()) {
    CHECK(zero_result.error() == WcetError::zero_cycles);
  }
  const auto bad_clock = zero_profiler.max_nanoseconds(0u);
  CHECK(!bad_clock.has_value());
  if (!bad_clock.has_value()) {
    CHECK(bad_clock.error() == WcetError::clock_is_zero);
  }

  CHECK(DwtCycleCounter::elapsed(0xFFFF'FFFEu, 0x0000'0002u) == 4u);
}

void test_priority_ceiling_mutex() {
  using Mutex = PriorityCeilingMutex<static_cast<Priority>(10u)>;
  static_assert(Mutex::ceiling() == static_cast<Priority>(10u),
                "the ceiling is part of the type");

  Mutex mutex;
  const TaskId low = static_cast<TaskId>(1u);
  const TaskId high = static_cast<TaskId>(2u);
  const TaskId stranger = static_cast<TaskId>(3u);

  const auto acquired = mutex.lock(low, static_cast<Priority>(20u));
  CHECK(acquired.has_value());
  if (acquired.has_value()) {
    CHECK(acquired.value() == CeilingLock::acquired);
  }
  CHECK(mutex.owner() == low);
  CHECK(mutex.base_priority() == static_cast<Priority>(20u));
  CHECK(mutex.effective_priority() == static_cast<Priority>(10u));
  CHECK(mutex.boosted());

  const auto blocked = mutex.lock(high, static_cast<Priority>(10u));
  CHECK(blocked.has_value());
  if (blocked.has_value()) {
    CHECK(blocked.value() == CeilingLock::blocked);
  }
  CHECK(mutex.waiter_count() == 1u);
  CHECK(mutex.is_waiting(high));

  const auto violation = mutex.lock(stranger, static_cast<Priority>(5u));
  CHECK(!violation.has_value());
  if (!violation.has_value()) {
    CHECK(violation.error() == CeilingError::ceiling_violation);
  }

  const auto recursive = mutex.lock(low, static_cast<Priority>(20u));
  CHECK(!recursive.has_value());
  if (!recursive.has_value()) {
    CHECK(recursive.error() == CeilingError::recursive_lock);
  }

  const auto wrong_owner = mutex.unlock(high);
  CHECK(!wrong_owner.has_value());
  if (!wrong_owner.has_value()) {
    CHECK(wrong_owner.error() == CeilingError::not_owner);
  }

  const auto released = mutex.unlock(low);
  CHECK(released.has_value());
  if (released.has_value()) {
    CHECK(released.value().next_owner == high);
    CHECK(released.value().restored_priority == static_cast<Priority>(20u));
    CHECK(released.value().inherited_priority == static_cast<Priority>(10u));
  }
  CHECK(mutex.owner() == high);
  CHECK(mutex.effective_priority() == static_cast<Priority>(10u));
  CHECK(!mutex.boosted());

  const auto final_release = mutex.unlock(high);
  CHECK(final_release.has_value());
  if (final_release.has_value()) {
    CHECK(final_release.value().next_owner == kInvalidTask);
    CHECK(final_release.value().restored_priority ==
          static_cast<Priority>(10u));
  }
  CHECK(mutex.owner() == kInvalidTask);
  CHECK(mutex.effective_priority() == kCeilingNoPriority);
}

void test_ceiling_wait_queue_bound() {
  using Mutex = PriorityCeilingMutex<static_cast<Priority>(10u)>;
  Mutex mutex;
  CHECK(mutex.lock(static_cast<TaskId>(1u), static_cast<Priority>(20u))
            .has_value());
  CHECK(mutex.lock(static_cast<TaskId>(2u), static_cast<Priority>(10u))
            .has_value());
  CHECK(mutex.lock(static_cast<TaskId>(3u), static_cast<Priority>(10u))
            .has_value());
  CHECK(mutex.lock(static_cast<TaskId>(4u), static_cast<Priority>(10u))
            .has_value());
  CHECK(mutex.lock(static_cast<TaskId>(5u), static_cast<Priority>(10u))
            .has_value());
  CHECK(mutex.waiter_count() == Mutex::kMaxWaiters);

  const auto full = mutex.lock(static_cast<TaskId>(6u),
                               static_cast<Priority>(10u));
  CHECK(!full.has_value());
  if (!full.has_value()) {
    CHECK(full.error() == CeilingError::wait_queue_full);
  }

  CHECK(mutex.cancel_wait(static_cast<TaskId>(3u)).has_value());
  CHECK(mutex.waiter_count() == 3u);
  const auto after_cancel = mutex.lock(static_cast<TaskId>(6u),
                                       static_cast<Priority>(10u));
  CHECK(after_cancel.has_value());
  if (after_cancel.has_value()) {
    CHECK(after_cancel.value() == CeilingLock::blocked);
  }
}

}  // namespace

int main() {
  test_blocking_changes_verdict();
  test_rate_monotonic_assignment();
  test_audsley_assignment();
  test_divergence_detection();
  test_profiler_reports_max();
  test_priority_ceiling_mutex();
  test_ceiling_wait_queue_bound();
  return embedded::test::finish("test_ch08");
}