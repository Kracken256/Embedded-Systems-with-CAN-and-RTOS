#pragma once
// ---------------------------------------------------------------------------
//  Functional safety: safety claim, supervisor, plausibility voter, seqlock.
//
//  The chapter's invariant is enforced by four types:
//    - SafetyClaim refuses to be marked satisfied until every assumption has
//      at least one evidence item that covers it.
//    - SafetySupervisor owns the explicit state ladder Init -> Run -> Degraded
//      -> SafeStop -> Fault, a bounded fault bitmap, a bounded fault log, and
//      a watchdog kick that is conditional on every required task reporting
//      progress in the current window.
//    - PlausibilityVoter compares three channels, returns the majority value,
//      and reports agreement, disagreement, or the absence of a majority.
//    - MonitorCell is a sequence-locked 64-bit monitor word. A reader either
//      obtains a complete value or is told that the value is in transition.
//
//  The code is header-only, freestanding C++20. It uses static storage, no
//  exceptions, no RTTI, no virtual dispatch, and no dynamic allocation.
//
//  MISRA C++:2023 intent: every narrowing conversion is explicit; no pointer
//  arithmetic beyond array bounds; scoped enumerations have fixed underlying
//  types; every object is initialized; no parameter is unused; named constants
//  replace semantic magic numbers. The supervisor's critical sections are the
//  only shared-state protocol; the monitor cell uses acquire/release atomics.
// ---------------------------------------------------------------------------

#include <array>
#include <atomic>
#include <optional>

#include "embedded/expected.hpp"
#include "embedded/types.hpp"
#include "hal/sync.hpp"
#include "rtos/scheduler.hpp"

namespace embedded::rtos {

// ---------------------------------------------------------------------------
//  The safety state ladder. Every state has one meaning:
//    init      self-test and configuration; actuators are de-energized.
//    run       every monitored task reports progress; actuators are enabled.
//    degraded  a credible fault has reduced the function; actuators remain
//              enabled only while the reduced function is safe.
//    safe_stop the actuator supply is removed; the state is latched until the
//              safe-state confirmation arrives or the confirmation timeout
//              escalates to fault.
//    fault     the safe state could not be confirmed or an unrecoverable fault
//              was detected; the state is latched until reset.
// ---------------------------------------------------------------------------
enum class SafetyState : u8 {
  init,
  run,
  degraded,
  safe_stop,
  fault,
};

enum class SafetyEvent : u8 {
  start,
  stop,
  fault,
  degrade,
  progress_lost,
  recover,
  reset,
};

// A configuration error is a value, not a global flag. The factory returns it
// so the caller must decide what to do; there is no partially configured
// supervisor in the system.
enum class SafetyConfigError : u8 {
  empty_required_mask,
  mask_out_of_range,
  zero_window,
};

// The fault bitmap has one bit per code. The enum is the single source of the
// bit assignment; adding a code adds a bit without changing the log layout.
enum class FaultCode : u8 {
  none = 0,
  self_test = 1,
  task_stalled = 2,
  channel_disagreement = 3,
  watchdog_missed = 4,
  safe_state_unconfirmed = 5,
  claim_unsupported = 6,
  configuration = 7,
  monitor_stale = 8,
};

enum class VoteStatus : u8 {
  agreed,
  majority,
  no_majority,
};

namespace ch10_detail {

// The transition table is the single source of truth for the state ladder.
// A state with no matching row ignores the event; an event never changes state
// by accident.
struct TransitionEntry {
  SafetyState source;
  SafetyEvent event;
  SafetyState target;
};

inline constexpr std::array<TransitionEntry, 14> kTransitionTable{{
    {SafetyState::init, SafetyEvent::start, SafetyState::run},
    {SafetyState::init, SafetyEvent::stop, SafetyState::safe_stop},
    {SafetyState::init, SafetyEvent::fault, SafetyState::fault},
    {SafetyState::run, SafetyEvent::degrade, SafetyState::degraded},
    {SafetyState::run, SafetyEvent::progress_lost, SafetyState::degraded},
    {SafetyState::run, SafetyEvent::stop, SafetyState::safe_stop},
    {SafetyState::run, SafetyEvent::fault, SafetyState::fault},
    {SafetyState::degraded, SafetyEvent::recover, SafetyState::run},
    {SafetyState::degraded, SafetyEvent::progress_lost,
     SafetyState::safe_stop},
    {SafetyState::degraded, SafetyEvent::stop, SafetyState::safe_stop},
    {SafetyState::degraded, SafetyEvent::fault, SafetyState::fault},
    {SafetyState::safe_stop, SafetyEvent::fault, SafetyState::fault},
    {SafetyState::safe_stop, SafetyEvent::reset, SafetyState::init},
    {SafetyState::fault, SafetyEvent::reset, SafetyState::init},
}};

[[nodiscard]] constexpr std::optional<SafetyState> next_state(
    SafetyState source, SafetyEvent event) noexcept {
  for (const TransitionEntry& entry : kTransitionTable) {
    if (entry.source == source && entry.event == event) {
      return entry.target;
    }
  }
  return std::nullopt;
}

// The first `count` bits, with 32 or more meaning all 32 bits. The function is
// total for every usize input; the shift count is narrowed to u32 only after
// the range test proves it is below 32.
[[nodiscard]] constexpr u32 mask_for(usize count) noexcept {
  if (count >= 32u) {
    return 0xFFFF'FFFFu;
  }
  return (1u << static_cast<u32>(count)) - 1u;
}

[[nodiscard]] constexpr u32 fault_bit(FaultCode code) noexcept {
  const u32 index = static_cast<u32>(code);
  return index == 0u ? 0u : (1u << index);
}

struct FaultRecord {
  u32 timestamp_ms;
  u32 detail;
  FaultCode code;
  TaskId task;
  SafetyState state;
};

}  // namespace ch10_detail

// ---------------------------------------------------------------------------
//  MonitorCell — a sequence lock for the safety monitor's shared word.
//
//  The writer increments the sequence to an odd value, publishes the two
//  halves, and increments again to an even value. The reader takes the
//  sequence before and after the data; it accepts the value only when both
//  reads are even and equal. A writer that is interrupted by a reset leaves
//  the sequence odd, so the next reader fails closed rather than consuming a
//  partially published value; the next writer re-establishes an even base.
//
//  The two halves are atomic so the host test is free of a data race. On a
//  32-bit Cortex-M a 64-bit object is not single-copy atomic: the load is two
//  32-bit loads, which is exactly the tear this sequence detects. A reader
//  that samples the word only once, or that lets the compiler keep a copy in
//  a register across the sampling point, cannot see a later publication. The
//  read function is therefore an opaque call with acquire semantics, and the
//  supervisor calls it on every observation.
// ---------------------------------------------------------------------------
class MonitorCell {
 public:
  static constexpr u32 kMaxRetries = 4u;

  class WriteGuard {
   public:
    explicit WriteGuard(MonitorCell& cell) noexcept : cell_(&cell) {
      u32 sequence = cell_->sequence_.load(std::memory_order_relaxed);
      if ((sequence & 1u) != 0u) {
        // A previous writer died between its two halves. Move to the next
        // even boundary so this complete write can publish again.
        sequence = sequence + 1u;
      }
      cell_->sequence_.store(sequence + 1u, std::memory_order_relaxed);
      std::atomic_thread_fence(std::memory_order_release);
    }

    ~WriteGuard() noexcept {
      if (low_done_ && high_done_) {
        const u32 sequence =
            cell_->sequence_.load(std::memory_order_relaxed);
        cell_->sequence_.store(sequence + 1u, std::memory_order_release);
      }
      // A guard that stored only one half leaves the sequence odd. Readers
      // fail closed until a later complete write publishes an even sequence.
    }

    WriteGuard(const WriteGuard&) = delete;
    WriteGuard& operator=(const WriteGuard&) = delete;
    WriteGuard(WriteGuard&&) = delete;
    WriteGuard& operator=(WriteGuard&&) = delete;

    void store_low(u32 value) noexcept {
      cell_->low_.store(value, std::memory_order_relaxed);
      low_done_ = true;
    }

    void store_high(u32 value) noexcept {
      cell_->high_.store(value, std::memory_order_relaxed);
      high_done_ = true;
    }

    void set(u64 value) noexcept {
      store_low(static_cast<u32>(value & 0xFFFF'FFFFu));
      store_high(static_cast<u32>(value >> 32u));
    }

   private:
    MonitorCell* cell_;
    bool low_done_{false};
    bool high_done_{false};
  };

  MonitorCell() noexcept = default;
  MonitorCell(const MonitorCell&) = delete;
  MonitorCell& operator=(const MonitorCell&) = delete;
  MonitorCell(MonitorCell&&) = delete;
  MonitorCell& operator=(MonitorCell&&) = delete;

  [[nodiscard]] WriteGuard begin_write() noexcept {
    return WriteGuard(*this);
  }

  void publish(u64 value) noexcept {
    WriteGuard guard = begin_write();
    guard.set(value);
  }

  [[nodiscard]] bool read(u64& value) const noexcept {
    for (u32 attempt = 0u; attempt < kMaxRetries; ++attempt) {
      const u32 before = sequence_.load(std::memory_order_acquire);
      if ((before & 1u) != 0u) {
        continue;
      }
      const u32 low = low_.load(std::memory_order_relaxed);
      const u32 high = high_.load(std::memory_order_relaxed);
      std::atomic_thread_fence(std::memory_order_acquire);
      const u32 after = sequence_.load(std::memory_order_relaxed);
      if (before == after) {
        value = (static_cast<u64>(high) << 32u) | static_cast<u64>(low);
        return true;
      }
    }
    return false;
  }

  [[nodiscard]] u32 generation() const noexcept {
    return sequence_.load(std::memory_order_acquire);
  }

 private:
  std::atomic<u32> sequence_{0u};
  std::atomic<u32> low_{0u};
  std::atomic<u32> high_{0u};
};

// ---------------------------------------------------------------------------
//  PlausibilityVoter — three channels, one majority.
//
//  A pair of channels agrees when their absolute difference is at most the
//  configured tolerance. The vote order is a, b, c: the first agreeing pair
//  wins, so an overlapping pair cannot make the result depend on evaluation
//  order inside the compiler. The returned value is the median of three when
//  all agree, and the midpoint of the agreeing pair otherwise. All arithmetic
//  is performed in 64 bits and narrowed only where the result is a valid i32.
// ---------------------------------------------------------------------------
struct VoteResult {
  VoteStatus status;
  i32 value;
  u8 agreement;
};

class PlausibilityVoter {
 public:
  constexpr explicit PlausibilityVoter(u32 tolerance = 0u) noexcept
      : tolerance_(tolerance) {}

  [[nodiscard]] VoteResult vote(i32 a, i32 b, i32 c) noexcept {
    ++votes_;
    const bool ab = close(a, b);
    const bool ac = close(a, c);
    const bool bc = close(b, c);
    if (ab && ac) {
      return VoteResult{VoteStatus::agreed, median3(a, b, c), 3u};
    }
    if (ab) {
      ++disagreements_;
      return VoteResult{VoteStatus::majority, midpoint(a, b), 2u};
    }
    if (ac) {
      ++disagreements_;
      return VoteResult{VoteStatus::majority, midpoint(a, c), 2u};
    }
    if (bc) {
      ++disagreements_;
      return VoteResult{VoteStatus::majority, midpoint(b, c), 2u};
    }
    ++failures_;
    return VoteResult{VoteStatus::no_majority, 0, 0u};
  }

  [[nodiscard]] u32 votes() const noexcept { return votes_; }
  [[nodiscard]] u32 disagreements() const noexcept { return disagreements_; }
  [[nodiscard]] u32 failures() const noexcept { return failures_; }
  [[nodiscard]] constexpr u32 tolerance() const noexcept { return tolerance_; }

 private:
  [[nodiscard]] bool close(i32 a, i32 b) const noexcept {
    const i64 difference = static_cast<i64>(a) - static_cast<i64>(b);
    const i64 magnitude = difference < 0 ? -difference : difference;
    return magnitude <= static_cast<i64>(tolerance_);
  }

  [[nodiscard]] static i32 midpoint(i32 a, i32 b) noexcept {
    const i64 sum = static_cast<i64>(a) + static_cast<i64>(b);
    return static_cast<i32>(sum / 2);
  }

  [[nodiscard]] static i32 median3(i32 a, i32 b, i32 c) noexcept {
    if (((a <= b) && (b <= c)) || ((c <= b) && (b <= a))) {
      return b;
    }
    if (((b <= a) && (a <= c)) || ((c <= a) && (a <= b))) {
      return a;
    }
    return c;
  }

  u32 tolerance_{0u};
  u32 votes_{0u};
  u32 disagreements_{0u};
  u32 failures_{0u};
};

// ---------------------------------------------------------------------------
//  SafetyClaim — a falsifiable safety argument.
//
//  A claim is a statement plus a finite list of assumptions. Each evidence
//  item names the assumption indices it supports, as a bit mask. The claim can
//  be marked satisfied only when:
//    - it has a non-null statement,
//    - it has at least one assumption,
//    - it has at least one evidence item, and
//    - every assumption is covered by at least one evidence item.
//  Adding a new assumption invalidates a previous satisfaction: the new
//  assumption has no evidence yet. Evidence is never inferred from the score
//  of a static-analysis tool.
// ---------------------------------------------------------------------------
class SafetyClaim {
 public:
  static constexpr usize kMaxAssumptions = 6u;
  static constexpr usize kMaxEvidence = 8u;

  struct Evidence {
    const char* id;
    u32 covers;
  };

  constexpr explicit SafetyClaim(const char* statement) noexcept
      : statement_(statement) {}

  [[nodiscard]] constexpr bool valid() const noexcept {
    return statement_ != nullptr;
  }

  [[nodiscard]] constexpr const char* statement() const noexcept {
    return statement_;
  }

  [[nodiscard]] bool add_assumption(const char* text) noexcept {
    if ((text == nullptr) || (assumption_count_ >= kMaxAssumptions)) {
      return false;
    }
    assumptions_[assumption_count_] = text;
    ++assumption_count_;
    satisfied_ = false;
    return true;
  }

  [[nodiscard]] bool add_evidence(const char* id, u32 covers) noexcept {
    if ((id == nullptr) || (evidence_count_ >= kMaxEvidence)) {
      return false;
    }
    const u32 valid = ch10_detail::mask_for(assumption_count_);
    if ((covers == 0u) || ((covers & ~valid) != 0u)) {
      return false;
    }
    evidence_[evidence_count_] = Evidence{id, covers};
    ++evidence_count_;
    return true;
  }

  [[nodiscard]] bool mark_satisfied() noexcept {
    if (!complete()) {
      return false;
    }
    satisfied_ = true;
    return true;
  }

  [[nodiscard]] constexpr bool satisfied() const noexcept { return satisfied_; }

  [[nodiscard]] constexpr usize assumption_count() const noexcept {
    return assumption_count_;
  }

  [[nodiscard]] constexpr usize evidence_count() const noexcept {
    return evidence_count_;
  }

  [[nodiscard]] constexpr const char* assumption(usize index) const noexcept {
    return (index < assumption_count_) && (index < kMaxAssumptions)
        ? assumptions_[index]
        : nullptr;
  }

  [[nodiscard]] constexpr const char* evidence_id(usize index) const noexcept {
    return (index < evidence_count_) && (index < kMaxEvidence)
        ? evidence_[index].id
        : nullptr;
  }

  [[nodiscard]] constexpr u32 uncovered() const noexcept {
    return ch10_detail::mask_for(assumption_count_) & ~covered();
  }

 private:
  [[nodiscard]] constexpr u32 covered() const noexcept {
    u32 mask = 0u;
    for (usize i = 0u; i < evidence_count_; ++i) {
      mask |= evidence_[i].covers;
    }
    return mask;
  }

  [[nodiscard]] constexpr bool complete() const noexcept {
    if (!valid() || (assumption_count_ == 0u) || (evidence_count_ == 0u)) {
      return false;
    }
    const u32 required = ch10_detail::mask_for(assumption_count_);
    return (covered() & required) == required;
  }

  const char* statement_{nullptr};
  std::array<const char*, kMaxAssumptions> assumptions_{};
  std::array<Evidence, kMaxEvidence> evidence_{};
  usize assumption_count_{0u};
  usize evidence_count_{0u};
  bool satisfied_{false};
};

// ---------------------------------------------------------------------------
//  SafetySupervisor — the state ladder, fault bitmap, fault log, and
//  progress-gated watchdog.
//
//  MaxTasks is the number of monitored task ids (1..32). FaultCapacity is the
//  number of records retained in the ring log. Both are compile-time values;
//  there is no allocation in any operation.
//
//  A watchdog kick is issued only by evaluate_window(), and only when every
//  bit in the required mask was marked during the window that just closed.
//  A missing bit is logged with the missing mask, moves Run to Degraded, and
//  moves Degraded to SafeStop. A SafeStop that is not confirmed within the
//  next window moves to Fault. The fault log survives reset; the bitmap does
//  not.
// ---------------------------------------------------------------------------
template <usize MaxTasks = 8u, usize FaultCapacity = 8u>
class SafetySupervisor {
  static_assert(MaxTasks >= 1u, "at least one task must be monitored");
  static_assert(MaxTasks <= 32u, "the progress mask is 32 bits");
  static_assert(FaultCapacity >= 2u, "the fault log needs at least two slots");
  static_assert(FaultCapacity <= 32u, "the fault log is a small static ring");

 public:
  using Record = ch10_detail::FaultRecord;

  [[nodiscard]] static Expected<SafetySupervisor, SafetyConfigError> make(
      u32 required_mask, u32 watchdog_window_ms) noexcept {
    if (required_mask == 0u) {
      return unexpected(SafetyConfigError::empty_required_mask);
    }
    if ((required_mask & ~ch10_detail::mask_for(MaxTasks)) != 0u) {
      return unexpected(SafetyConfigError::mask_out_of_range);
    }
    if (watchdog_window_ms == 0u) {
      return unexpected(SafetyConfigError::zero_window);
    }
    return SafetySupervisor{required_mask, watchdog_window_ms};
  }

  [[nodiscard]] bool start(u32 now_ms) noexcept {
    hal::CriticalSection guard{};
    return dispatch(SafetyEvent::start, now_ms);
  }

  [[nodiscard]] bool request_stop(u32 now_ms) noexcept {
    hal::CriticalSection guard{};
    return dispatch(SafetyEvent::stop, now_ms);
  }

  [[nodiscard]] bool reset(u32 now_ms) noexcept {
    hal::CriticalSection guard{};
    if ((state_ != SafetyState::safe_stop) &&
        (state_ != SafetyState::fault)) {
      return false;
    }
    const bool changed = dispatch(SafetyEvent::reset, now_ms);
    if (changed) {
      fault_bits_ = 0u;
      advanced_ = 0u;
      last_missing_ = 0u;
      safe_state_confirmed_ = false;
    }
    return changed;
  }

  [[nodiscard]] bool confirm_safe_state() noexcept {
    hal::CriticalSection guard{};
    if (state_ != SafetyState::safe_stop) {
      return false;
    }
    safe_state_confirmed_ = true;
    return true;
  }

  [[nodiscard]] bool mark_progress(TaskId id) noexcept {
    if (static_cast<usize>(id) >= MaxTasks) {
      return false;
    }
    hal::CriticalSection guard{};
    const u32 bit = 1u << static_cast<u32>(id);
    if ((required_ & bit) == 0u) {
      return false;
    }
    advanced_ |= bit;
    return true;
  }

  // Close the current window. The watchdog is kicked only when every required
  // task reported progress. The return value is the kick decision.
  [[nodiscard]] bool evaluate_window(u32 now_ms) noexcept {
    hal::CriticalSection guard{};
    last_missing_ = 0u;
    if ((state_ == SafetyState::init) || (state_ == SafetyState::fault)) {
      advanced_ = 0u;
      return false;
    }
    if (state_ == SafetyState::safe_stop) {
      advanced_ = 0u;
      if (!safe_state_confirmed_) {
        record_fault(FaultCode::safe_state_unconfirmed, kInvalidTask, 0u,
                     now_ms);
        fault_bits_ |= ch10_detail::fault_bit(FaultCode::safe_state_unconfirmed);
        (void)dispatch(SafetyEvent::fault, now_ms);
      }
      return false;
    }

    const u32 present = advanced_;
    advanced_ = 0u;
    const u32 missing = required_ & ~present;
    if (missing == 0u) {
      ++watchdog_kicks_;
      if (state_ == SafetyState::degraded) {
        (void)dispatch(SafetyEvent::recover, now_ms);
      }
      return true;
    }

    record_fault(FaultCode::task_stalled, first_missing(missing), missing,
                 now_ms);
    fault_bits_ |= ch10_detail::fault_bit(FaultCode::task_stalled);
    last_missing_ = missing;
    (void)dispatch(SafetyEvent::progress_lost, now_ms);
    return false;
  }

  // Fold a three-channel vote into the ladder. Agreement changes nothing; a
  // majority reduces the function to degraded; no majority is a fault.
  [[nodiscard]] bool observe_vote(const VoteResult& result,
                                  u32 now_ms) noexcept {
    hal::CriticalSection guard{};
    switch (result.status) {
      case VoteStatus::agreed:
        return true;
      case VoteStatus::majority:
        record_fault(FaultCode::channel_disagreement, kInvalidTask,
                     static_cast<u32>(result.value), now_ms);
        fault_bits_ |=
            ch10_detail::fault_bit(FaultCode::channel_disagreement);
        (void)dispatch(SafetyEvent::degrade, now_ms);
        return true;
      case VoteStatus::no_majority:
        record_fault(FaultCode::channel_disagreement, kInvalidTask,
                     static_cast<u32>(result.value), now_ms);
        fault_bits_ |=
            ch10_detail::fault_bit(FaultCode::channel_disagreement);
        (void)dispatch(SafetyEvent::fault, now_ms);
        return false;
      default:
        return false;
    }
  }

  // Sample the shared monitor word through the sequence lock. A read that
  // cannot obtain a complete value is a detected fault, not a stale value.
  [[nodiscard]] bool observe_monitor(MonitorCell& cell, u32 now_ms) noexcept {
    u64 value = 0u;
    if (!cell.read(value)) {
      hal::CriticalSection guard{};
      record_fault(FaultCode::monitor_stale, kInvalidTask, 0u, now_ms);
      fault_bits_ |= ch10_detail::fault_bit(FaultCode::monitor_stale);
      (void)dispatch(SafetyEvent::fault, now_ms);
      return false;
    }
    hal::CriticalSection guard{};
    last_monitor_value_ = value;
    return true;
  }

  [[nodiscard]] bool report_fault(FaultCode code, TaskId task, u32 detail,
                                  u32 now_ms) noexcept {
    if (code == FaultCode::none) {
      return false;
    }
    hal::CriticalSection guard{};
    record_fault(code, task, detail, now_ms);
    fault_bits_ |= ch10_detail::fault_bit(code);
    return dispatch(SafetyEvent::fault, now_ms);
  }

  [[nodiscard]] SafetyState state() const noexcept {
    hal::CriticalSection guard{};
    return state_;
  }

  [[nodiscard]] bool actuators_enabled() const noexcept {
    hal::CriticalSection guard{};
    return (state_ == SafetyState::run) || (state_ == SafetyState::degraded);
  }

  [[nodiscard]] u32 required_mask() const noexcept {
    hal::CriticalSection guard{};
    return required_;
  }

  [[nodiscard]] u32 missing_mask() const noexcept {
    hal::CriticalSection guard{};
    return last_missing_;
  }

  [[nodiscard]] u32 fault_bits() const noexcept {
    hal::CriticalSection guard{};
    return fault_bits_;
  }

  [[nodiscard]] bool has_fault(FaultCode code) const noexcept {
    hal::CriticalSection guard{};
    return (fault_bits_ & ch10_detail::fault_bit(code)) != 0u;
  }

  [[nodiscard]] u32 watchdog_kicks() const noexcept {
    hal::CriticalSection guard{};
    return watchdog_kicks_;
  }

  [[nodiscard]] u32 transitions() const noexcept {
    hal::CriticalSection guard{};
    return transitions_;
  }

  [[nodiscard]] u32 watchdog_window_ms() const noexcept {
    hal::CriticalSection guard{};
    return window_ms_;
  }

  [[nodiscard]] bool safe_state_confirmed() const noexcept {
    hal::CriticalSection guard{};
    return safe_state_confirmed_;
  }

  [[nodiscard]] u64 last_monitor_value() const noexcept {
    hal::CriticalSection guard{};
    return last_monitor_value_;
  }

  [[nodiscard]] usize fault_count() const noexcept {
    hal::CriticalSection guard{};
    return log_count_;
  }

  // Copy the record at `index` out of the log. Index 0 is the oldest retained
  // record. The copy happens under the same critical section as the lookup, so
  // the caller never holds a pointer into the log.
  [[nodiscard]] bool fault(usize index, Record& out) const noexcept {
    hal::CriticalSection guard{};
    if (index >= log_count_) {
      return false;
    }
    const usize start =
        (log_head_ + FaultCapacity - log_count_) % FaultCapacity;
    out = log_[(start + index) % FaultCapacity];
    return true;
  }

 private:
  constexpr SafetySupervisor(u32 required_mask,
                             u32 watchdog_window_ms) noexcept
      : required_{required_mask}, window_ms_{watchdog_window_ms} {}

  [[nodiscard]] bool dispatch(SafetyEvent event, u32 now_ms) noexcept {
    const std::optional<SafetyState> target =
        ch10_detail::next_state(state_, event);
    if (!target.has_value()) {
      return false;
    }
    state_ = *target;
    last_transition_ms_ = now_ms;
    ++transitions_;
    if (state_ == SafetyState::safe_stop) {
      safe_state_confirmed_ = false;
    }
    return true;
  }

  void record_fault(FaultCode code, TaskId task, u32 detail,
                    u32 now_ms) noexcept {
    ch10_detail::FaultRecord record{};
    record.timestamp_ms = now_ms;
    record.detail = detail;
    record.code = code;
    record.task = task;
    record.state = state_;
    log_[log_head_] = record;
    log_head_ = (log_head_ + 1u) % FaultCapacity;
    if (log_count_ < FaultCapacity) {
      ++log_count_;
    }
  }

  [[nodiscard]] static TaskId first_missing(u32 mask) noexcept {
    for (u32 i = 0u; i < static_cast<u32>(MaxTasks); ++i) {
      if ((mask & (1u << i)) != 0u) {
        return static_cast<TaskId>(i);
      }
    }
    return kInvalidTask;
  }

  u32 required_{0u};
  u32 window_ms_{0u};
  SafetyState state_{SafetyState::init};
  u32 advanced_{0u};
  u32 fault_bits_{0u};
  u32 last_missing_{0u};
  std::array<ch10_detail::FaultRecord, FaultCapacity> log_{};
  usize log_count_{0u};
  usize log_head_{0u};
  u32 watchdog_kicks_{0u};
  u32 transitions_{0u};
  u32 last_transition_ms_{0u};
  u64 last_monitor_value_{0u};
  bool safe_state_confirmed_{false};
};

}  // namespace embedded::rtos