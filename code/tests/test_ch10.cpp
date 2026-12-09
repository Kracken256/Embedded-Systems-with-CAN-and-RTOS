// ---------------------------------------------------------------------------
//  test_ch10.cpp — executable form of the Chapter 10 invariants.
//
//  The chapter claims six things that a reader can break:
//    1. A safety claim cannot be marked satisfied until every assumption has
//       evidence that covers it; adding an assumption invalidates the claim.
//    2. The supervisor's state ladder has one legal transition per row; an
//       event with no row leaves the state unchanged.
//    3. The watchdog is kicked only after every required task reported
//       progress in the closed window; one missing bit degrades and a second
//       missing window removes the actuator supply.
//    4. A safe stop that is not confirmed before the next window escalates to
//       a latched fault; a confirmed safe stop never kicks the watchdog.
//    5. The fault bitmap is sticky until reset, while the bounded fault log
//       survives reset and keeps the newest records.
//    6. A monitor read returns a complete value or fails closed; an open or
//       abandoned write can never be consumed as data. A second observation
//       sees a later publication, so a cached sample cannot hide a fault.
//
//  The monitor test makes the tear deterministic: the writer guard is held
//  open between its low and high halves, exactly where a context switch can
//  land on a 32-bit target. The plain-word block shows the torn value that an
//  unprotected reader would consume; the cell refuses it.
// ---------------------------------------------------------------------------

#include "rtos/ch10_safety_supervisor.hpp"

#include "test_support.hpp"

namespace {

using embedded::rtos::FaultCode;
using embedded::rtos::MonitorCell;
using embedded::rtos::PlausibilityVoter;
using embedded::rtos::SafetyClaim;
using embedded::rtos::SafetyConfigError;
using embedded::rtos::SafetyState;
using embedded::rtos::SafetySupervisor;
using embedded::rtos::VoteStatus;
using embedded::u32;
using embedded::u64;
using embedded::u8;
using embedded::usize;

constexpr u32 kThreeTasks = 0b111u;
constexpr u32 kTwoTasks = 0b11u;
constexpr u8 kAgreementTwo = 2u;
constexpr u8 kAgreementThree = 3u;
constexpr u8 kTaskOne = 1u;
constexpr u8 kTaskTwo = 2u;
constexpr u32 kMaxI32 = 2'147'483'647u;
constexpr u32 kMinI32Magnitude = 2'147'483'648u;

void check_configuration_errors() {
  const auto empty = SafetySupervisor<8u, 8u>::make(0u, 10u);
  CHECK(!empty.has_value());
  if (!empty.has_value()) {
    CHECK(empty.error() == SafetyConfigError::empty_required_mask);
  }

  const auto out_of_range =
      SafetySupervisor<8u, 8u>::make(0x100u, 10u);
  CHECK(!out_of_range.has_value());
  if (!out_of_range.has_value()) {
    CHECK(out_of_range.error() == SafetyConfigError::mask_out_of_range);
  }

  const auto zero_window = SafetySupervisor<8u, 8u>::make(1u, 0u);
  CHECK(!zero_window.has_value());
  if (!zero_window.has_value()) {
    CHECK(zero_window.error() == SafetyConfigError::zero_window);
  }

  const auto full =
      SafetySupervisor<32u, 2u>::make(0xFFFF'FFFFu, 1u);
  CHECK(full.has_value());
}

void check_transition_table() {
  auto made = SafetySupervisor<8u, 8u>::make(kThreeTasks, 10u);
  CHECK(made.has_value());
  if (!made.has_value()) {
    return;
  }
  auto& supervisor = made.value();

  CHECK(supervisor.state() == SafetyState::init);
  CHECK(!supervisor.actuators_enabled());
  CHECK(!supervisor.reset(0u));
  CHECK(!supervisor.confirm_safe_state());

  CHECK(supervisor.request_stop(1u));
  CHECK(supervisor.state() == SafetyState::safe_stop);
  CHECK(!supervisor.actuators_enabled());
  CHECK(!supervisor.request_stop(2u));
  CHECK(!supervisor.start(3u));
  CHECK(supervisor.transitions() == 1u);

  CHECK(supervisor.reset(4u));
  CHECK(supervisor.state() == SafetyState::init);
  CHECK(supervisor.start(5u));
  CHECK(supervisor.state() == SafetyState::run);
  CHECK(supervisor.actuators_enabled());
  CHECK(supervisor.transitions() == 3u);

  CHECK(!supervisor.start(6u));
  CHECK(!supervisor.reset(7u));
  CHECK(supervisor.transitions() == 3u);
}

void check_progress_gated_watchdog() {
  auto made = SafetySupervisor<8u, 8u>::make(kThreeTasks, 10u);
  CHECK(made.has_value());
  if (!made.has_value()) {
    return;
  }
  auto& supervisor = made.value();
  CHECK(supervisor.start(0u));
  CHECK(supervisor.watchdog_kicks() == 0u);

  CHECK(supervisor.mark_progress(0u));
  CHECK(supervisor.mark_progress(1u));
  CHECK(supervisor.mark_progress(2u));
  CHECK(!supervisor.mark_progress(3u));
  CHECK(!supervisor.mark_progress(embedded::rtos::kInvalidTask));
  CHECK(supervisor.missing_mask() == 0u);
  CHECK(supervisor.evaluate_window(10u));
  CHECK(supervisor.watchdog_kicks() == 1u);
  CHECK(supervisor.missing_mask() == 0u);

  // One missing task closes the window without a kick and degrades.
  CHECK(supervisor.mark_progress(0u));
  CHECK(supervisor.mark_progress(1u));
  CHECK(!supervisor.evaluate_window(20u));
  CHECK(supervisor.state() == SafetyState::degraded);
  CHECK(supervisor.actuators_enabled());
  CHECK(supervisor.has_fault(FaultCode::task_stalled));
  CHECK(supervisor.missing_mask() == 0b100u);
  CHECK(supervisor.watchdog_kicks() == 1u);

  SafetySupervisor<8u, 8u>::Record record{};
  CHECK(supervisor.fault(supervisor.fault_count() - 1u, record));
  CHECK(record.code == FaultCode::task_stalled);
  CHECK(record.task == kTaskTwo);
  CHECK(record.detail == 0b100u);
  CHECK(record.state == SafetyState::run);

  // Full progress recovers to run and kicks again, but the fault bit stays.
  CHECK(supervisor.mark_progress(0u));
  CHECK(supervisor.mark_progress(1u));
  CHECK(supervisor.mark_progress(2u));
  CHECK(supervisor.evaluate_window(30u));
  CHECK(supervisor.state() == SafetyState::run);
  CHECK(supervisor.watchdog_kicks() == 2u);
  CHECK(supervisor.missing_mask() == 0u);
  CHECK(supervisor.has_fault(FaultCode::task_stalled));

  // A second missing window removes the actuator supply.
  CHECK(!supervisor.evaluate_window(40u));
  CHECK(supervisor.state() == SafetyState::degraded);
  CHECK(supervisor.actuators_enabled());
  CHECK(supervisor.missing_mask() == kThreeTasks);
  CHECK(!supervisor.evaluate_window(50u));
  CHECK(supervisor.state() == SafetyState::safe_stop);
  CHECK(!supervisor.actuators_enabled());
  CHECK(supervisor.watchdog_kicks() == 2u);

  // No confirmation before the next window is a latched fault.
  CHECK(!supervisor.evaluate_window(60u));
  CHECK(supervisor.state() == SafetyState::fault);
  CHECK(supervisor.has_fault(FaultCode::safe_state_unconfirmed));
  CHECK(!supervisor.actuators_enabled());
  CHECK(supervisor.missing_mask() == 0u);

  CHECK(supervisor.reset(70u));
  CHECK(supervisor.state() == SafetyState::init);
  CHECK(supervisor.fault_bits() == 0u);
  CHECK(!supervisor.safe_state_confirmed());
  CHECK(supervisor.fault_count() == 4u);
}

void check_safe_state_confirmation() {
  auto made = SafetySupervisor<8u, 8u>::make(kTwoTasks, 5u);
  CHECK(made.has_value());
  if (!made.has_value()) {
    return;
  }
  auto& supervisor = made.value();
  CHECK(supervisor.start(0u));
  CHECK(!supervisor.confirm_safe_state());
  CHECK(supervisor.request_stop(1u));
  CHECK(supervisor.state() == SafetyState::safe_stop);
  CHECK(supervisor.confirm_safe_state());
  CHECK(supervisor.safe_state_confirmed());

  // A confirmed safe stop keeps the supply off and never kicks the watchdog.
  CHECK(!supervisor.evaluate_window(2u));
  CHECK(supervisor.state() == SafetyState::safe_stop);
  CHECK(supervisor.watchdog_kicks() == 0u);
  CHECK(supervisor.fault_count() == 0u);
  CHECK(!supervisor.evaluate_window(3u));
  CHECK(supervisor.state() == SafetyState::safe_stop);
  CHECK(supervisor.fault_count() == 0u);

  CHECK(supervisor.reset(4u));
  CHECK(supervisor.state() == SafetyState::init);
  CHECK(!supervisor.safe_state_confirmed());
}

void check_bounded_fault_log() {
  auto made = SafetySupervisor<4u, 4u>::make(0b1111u, 1u);
  CHECK(made.has_value());
  if (!made.has_value()) {
    return;
  }
  auto& supervisor = made.value();
  CHECK(supervisor.start(0u));

  // Six reports, four retained slots. The log keeps the newest four and index
  // zero is the oldest retained record.
  for (u32 i = 0u; i < 6u; ++i) {
    (void)supervisor.report_fault(FaultCode::self_test, kTaskOne,
                                  100u + i, i);
  }
  CHECK(supervisor.fault_count() == 4u);
  CHECK(supervisor.has_fault(FaultCode::self_test));

  SafetySupervisor<4u, 4u>::Record record{};
  CHECK(supervisor.fault(0u, record));
  CHECK(record.detail == 102u);
  CHECK(record.timestamp_ms == 2u);
  CHECK(record.code == FaultCode::self_test);
  CHECK(record.task == kTaskOne);
  CHECK(supervisor.fault(3u, record));
  CHECK(record.detail == 105u);
  CHECK(record.timestamp_ms == 5u);
  CHECK(!supervisor.fault(4u, record));

  // The bitmap is cleared by reset; the log is retained across reset.
  CHECK(supervisor.reset(6u));
  CHECK(supervisor.fault_bits() == 0u);
  CHECK(supervisor.fault_count() == 4u);
  CHECK(supervisor.fault(0u, record));
  CHECK(record.detail == 102u);
}

void check_plausibility_voter() {
  PlausibilityVoter voter{2u};
  CHECK(voter.tolerance() == 2u);

  auto result = voter.vote(100, 101, 102);
  CHECK(result.status == VoteStatus::agreed);
  CHECK(result.value == 101);
  CHECK(result.agreement == kAgreementThree);

  result = voter.vote(100, 101, 150);
  CHECK(result.status == VoteStatus::majority);
  CHECK(result.value == 100);
  CHECK(result.agreement == kAgreementTwo);

  result = voter.vote(100, 120, 150);
  CHECK(result.status == VoteStatus::no_majority);
  CHECK(result.value == 0);
  CHECK(result.agreement == 0u);
  CHECK(voter.votes() == 3u);
  CHECK(voter.disagreements() == 1u);
  CHECK(voter.failures() == 1u);

  PlausibilityVoter exact{0u};
  result = exact.vote(5, 5, 6);
  CHECK(result.status == VoteStatus::majority);
  CHECK(result.value == 5);
  CHECK(result.agreement == kAgreementTwo);
  result = exact.vote(5, 6, 7);
  CHECK(result.status == VoteStatus::no_majority);

  // The subtraction is widened to 64 bits, so the extremes cannot overflow
  // into a false agreement.
  const auto max_value = static_cast<embedded::i32>(kMaxI32);
  const auto min_value =
      static_cast<embedded::i32>(-static_cast<embedded::i64>(
          static_cast<embedded::i64>(kMinI32Magnitude)));
  PlausibilityVoter wide{10u};
  result = wide.vote(max_value, min_value, 0);
  CHECK(result.status == VoteStatus::no_majority);
}

void check_claim_requires_evidence() {
  SafetyClaim claim{"Safe stop within 10 ms of a stall"};
  CHECK(claim.valid());
  CHECK(claim.statement() != nullptr);
  CHECK(claim.assumption_count() == 0u);
  CHECK(claim.evidence_count() == 0u);
  CHECK(!claim.mark_satisfied());
  CHECK(!claim.satisfied());

  CHECK(!claim.add_assumption(nullptr));
  CHECK(claim.add_assumption("A1 detection latency is bounded"));
  CHECK(claim.add_assumption("A2 actuator response is bounded"));
  CHECK(!claim.add_evidence("E1", 0b100u));
  CHECK(!claim.add_evidence("E1", 0u));
  CHECK(claim.add_evidence("E1", 0b01u));
  CHECK(!claim.mark_satisfied());
  CHECK(!claim.satisfied());
  CHECK(claim.uncovered() == 0b10u);

  CHECK(claim.add_evidence("E2", 0b10u));
  CHECK(claim.mark_satisfied());
  CHECK(claim.satisfied());
  CHECK(claim.uncovered() == 0u);
  CHECK(claim.evidence_id(1u) != nullptr);

  // A new assumption has no evidence, so satisfaction is withdrawn.
  CHECK(claim.add_assumption("A3 proof-test interval is bounded"));
  CHECK(!claim.satisfied());
  CHECK(!claim.mark_satisfied());
  CHECK(claim.uncovered() == 0b100u);
  CHECK(claim.add_evidence("E3", 0b100u));
  CHECK(claim.mark_satisfied());

  SafetyClaim invalid{nullptr};
  CHECK(!invalid.valid());
  CHECK(!invalid.mark_satisfied());

  SafetyClaim bounded{"Bounded evidence"};
  for (usize i = 0u; i < SafetyClaim::kMaxAssumptions; ++i) {
    CHECK(bounded.add_assumption("assumption"));
  }
  CHECK(!bounded.add_assumption("overflow"));
  CHECK(bounded.assumption(SafetyClaim::kMaxAssumptions) == nullptr);
  for (usize i = 0u; i < SafetyClaim::kMaxEvidence; ++i) {
    CHECK(bounded.add_evidence("evidence", 1u));
  }
  CHECK(!bounded.add_evidence("overflow", 1u));
}

void check_monitor_cell() {
  MonitorCell cell;
  u64 value = 0u;
  CHECK(cell.read(value));
  CHECK(value == 0u);
  CHECK((cell.generation() & 1u) == 0u);

  constexpr u64 kFirst = 0x1111'2222'3333'4444u;
  constexpr u64 kSecond = 0xBBBB'BBBB'AAAA'AAAAu;
  constexpr u64 kSentinel = 0xDEAD'BEEF'DEAD'BEEFu;
  cell.publish(kFirst);
  CHECK((cell.generation() & 1u) == 0u);
  CHECK(cell.read(value));
  CHECK(value == kFirst);

  {
    auto guard = cell.begin_write();
    guard.store_low(0xAAAA'AAAAu);

    // The cell refuses the incomplete publication and leaves the output
    // untouched. Removing the sequence check makes this CHECK fail.
    u64 during = kSentinel;
    CHECK(!cell.read(during));
    CHECK(during == kSentinel);
    CHECK((cell.generation() & 1u) == 1u);

    // The tear is real: an unprotected reader that copies the two 32-bit
    // halves around the writer's first store sees old high + new low.
    const u32 low = 0xAAAA'AAAAu;
    const u32 high = static_cast<u32>(kFirst >> 32u);
    const u64 torn = (static_cast<u64>(high) << 32u) | static_cast<u64>(low);
    CHECK(torn != kFirst);
    CHECK(torn != kSecond);
    CHECK((torn >> 32u) == (kFirst >> 32u));

    guard.store_high(0xBBBB'BBBBu);
    CHECK(!cell.read(during));
  }

  CHECK((cell.generation() & 1u) == 0u);
  CHECK(cell.read(value));
  CHECK(value == kSecond);

  // A writer that dies after one half leaves the sequence odd. Readers fail
  // closed, and the next complete publication recovers the cell.
  {
    auto guard = cell.begin_write();
    guard.store_low(0x1234'5678u);
  }
  CHECK((cell.generation() & 1u) == 1u);
  u64 abandoned = kSentinel;
  CHECK(!cell.read(abandoned));
  CHECK(abandoned == kSentinel);

  constexpr u64 kRecovered = 0x9999'8888'7777'6666u;
  cell.publish(kRecovered);
  CHECK((cell.generation() & 1u) == 0u);
  CHECK(cell.read(value));
  CHECK(value == kRecovered);
}

void check_monitor_observation() {
  auto made = SafetySupervisor<8u, 8u>::make(0b1u, 10u);
  CHECK(made.has_value());
  if (!made.has_value()) {
    return;
  }
  auto& supervisor = made.value();
  CHECK(supervisor.start(0u));

  MonitorCell cell;
  cell.publish(0x1u);
  CHECK(supervisor.observe_monitor(cell, 1u));
  CHECK(supervisor.last_monitor_value() == 0x1u);

  // A second observation must perform a fresh read; a cached first sample
  // would keep the old value and miss the change.
  cell.publish(0x2u);
  CHECK(supervisor.observe_monitor(cell, 2u));
  CHECK(supervisor.last_monitor_value() == 0x2u);

  // An incomplete publication is a detected fault, not a stale sample.
  {
    auto guard = cell.begin_write();
    guard.store_low(0x3u);
    CHECK(!supervisor.observe_monitor(cell, 3u));
  }
  CHECK(supervisor.state() == SafetyState::fault);
  CHECK(supervisor.has_fault(FaultCode::monitor_stale));
  CHECK(!supervisor.actuators_enabled());
  CHECK(supervisor.last_monitor_value() == 0x2u);

  CHECK(supervisor.reset(4u));
  CHECK(supervisor.state() == SafetyState::init);
  CHECK(!supervisor.has_fault(FaultCode::monitor_stale));
}

void check_critical_section_nesting() {
#if !defined(__arm__) && !defined(__ARM_ARCH)
  CHECK(embedded::hal::detail::g_critical_depth == 0u);
  auto made = SafetySupervisor<4u, 2u>::make(1u, 1u);
  CHECK(made.has_value());
  if (!made.has_value()) {
    return;
  }
  auto& supervisor = made.value();
  (void)supervisor.state();
  CHECK(embedded::hal::detail::g_critical_depth == 0u);
  {
    embedded::hal::CriticalSection outer{};
    CHECK(embedded::hal::detail::g_critical_depth == 1u);
    (void)supervisor.state();
    (void)supervisor.fault_bits();
    CHECK(embedded::hal::detail::g_critical_depth == 1u);
  }
  CHECK(embedded::hal::detail::g_critical_depth == 0u);
#endif
}

void check_layout() {
  static_assert(sizeof(SafetySupervisor<8u, 8u>::Record) == 12u,
                "a fault record is three 32-bit words");
  static_assert(MonitorCell::kMaxRetries == 4u,
                "the reader retries a bounded number of times");
  CHECK(sizeof(MonitorCell) == 12u);
  CHECK(sizeof(MonitorCell::WriteGuard) <= 16u);
  CHECK(sizeof(PlausibilityVoter) == 16u);
}

}  // namespace

int main() {
  check_configuration_errors();
  check_transition_table();
  check_progress_gated_watchdog();
  check_safe_state_confirmation();
  check_bounded_fault_log();
  check_plausibility_voter();
  check_claim_requires_evidence();
  check_monitor_cell();
  check_monitor_observation();
  check_critical_section_nesting();
  check_layout();
  return embedded::test::finish("test_ch10");
}