#pragma once
// ---------------------------------------------------------------------------
//  Fault confinement and the CAN gatekeeper.
//
//  The chapter's invariant is enforced by three types:
//    - BusOffManager owns TEC and REC, the error-active/error-passive/bus-off
//      state machine, and the 128 x 11 recessive-bit recovery sequence.
//    - TxMailbox is a fixed-capacity transmit queue with priority ordering,
//      cancellation, and completion. It never allocates and never grows.
//    - CanGatekeeper composes the two. It refuses an application transmit
//      while the node is not error-active or while the quiet window has not
//      been proven, and it grants the rejoin permit only through one path.
//
//  The code is header-only, freestanding C++20. It uses static storage, no
//  exceptions, no RTTI, no virtual dispatch, and no dynamic allocation.
//
//  MISRA C++:2023 intent: every narrowing conversion is explicit; every
//  object is initialized; no pointer arithmetic beyond array bounds; scoped
//  enumerations have fixed underlying types; named constants replace semantic
//  magic numbers; no parameter is unused. The mailbox capacity is a
//  compile-time parameter, so an overflow is a value, not an exception.
// ---------------------------------------------------------------------------

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

#include "can/frame.hpp"
#include "embedded/expected.hpp"
#include "embedded/types.hpp"

namespace embedded::can {

// ---------------------------------------------------------------------------
//  The three fault-confinement states of ISO 11898-1.
// ---------------------------------------------------------------------------
enum class BusOffState : u8 {
  error_active,
  error_passive,
  bus_off,
};

// A recovery request is fallible. The error is a value; there is no global
// flag and no partially recovered manager.
enum class BusOffError : u8 {
  recovery_incomplete,
  not_bus_off,
  counter_frozen,
};

enum class TxMailboxError : u8 {
  full,
  empty,
};

enum class GateError : u8 {
  not_error_active,
  quiet_window_unproven,
  backoff_active,
  mailbox_full,
  mailbox_empty,
  recovery_incomplete,
  not_bus_off,
  reset_refused,
};

// ---------------------------------------------------------------------------
//  BusOffManager — the ISO 11898-1 error counters.
//
//  TEC is incremented by 8 on a transmit error and decremented by 1 on a
//  successful transmission, with a floor at zero. REC is incremented by 8 on
//  a receive error and decremented by 1 on a successful reception; the first
//  successful reception after the error-passive level sets REC to 127 in one
//  step, and a zero counter stays at zero.
//
//  The node is error-passive when TEC > 127 or REC > 127. It is bus-off when
//  TEC > 255. In bus-off the counters freeze and the only exit is 128
//  occurrences of 11 consecutive recessive bits, followed by an explicit
//  recovery that resets both counters.
// ---------------------------------------------------------------------------
class BusOffManager {
 public:
  static constexpr u16 kErrorPassiveThreshold = 127u;
  static constexpr u16 kBusOffThreshold = 255u;
  static constexpr u16 kErrorIncrement = 8u;
  static constexpr u16 kSuccessDecrement = 1u;
  static constexpr u16 kRecoverySequenceCount = 128u;
  static constexpr u8 kSequenceLength = 11u;
  static constexpr u32 kRecoveryBits =
      static_cast<u32>(kRecoverySequenceCount) *
      static_cast<u32>(kSequenceLength);
  static constexpr u32 kBusOffCeiling = 256u;
  static constexpr u32 kReceiveCeiling = 128u;

  constexpr BusOffManager() noexcept = default;

  [[nodiscard]] constexpr BusOffState state() const noexcept { return state_; }

  [[nodiscard]] constexpr u16 tec() const noexcept { return tec_; }

  [[nodiscard]] constexpr u16 rec() const noexcept { return rec_; }

  [[nodiscard]] constexpr u16 recovery_sequences() const noexcept {
    return recovery_sequences_;
  }

  [[nodiscard]] constexpr u8 recessive_run() const noexcept {
    return recessive_run_;
  }

  [[nodiscard]] constexpr bool recovery_complete() const noexcept {
    return recovery_sequences_ >= kRecoverySequenceCount;
  }

  [[nodiscard]] constexpr u32 recovered_bits() const noexcept {
    return static_cast<u32>(recovery_sequences_) *
           static_cast<u32>(kSequenceLength);
  }

  // A transmit error adds eight. At 256 the node enters bus-off and the
  // counters freeze; further errors are ignored until recovery.
  void on_transmit_error() noexcept {
    if (state_ == BusOffState::bus_off) {
      return;
    }
    const u32 next = static_cast<u32>(tec_) +
                     static_cast<u32>(kErrorIncrement);
    tec_ = next > kBusOffCeiling
               ? static_cast<u16>(kBusOffCeiling)
               : static_cast<u16>(next);
    if (tec_ > kBusOffThreshold) {
      state_ = BusOffState::bus_off;
      recovery_sequences_ = 0u;
      recessive_run_ = 0u;
    } else {
      update_passive_state();
    }
  }

  // A receive error adds eight and saturates at 128. It can make the node
  // error-passive but it cannot make it bus-off; only TEC does that.
  void on_receive_error() noexcept {
    if (state_ == BusOffState::bus_off) {
      return;
    }
    const u32 next = static_cast<u32>(rec_) +
                     static_cast<u32>(kErrorIncrement);
    rec_ = next > kReceiveCeiling
               ? static_cast<u16>(kReceiveCeiling)
               : static_cast<u16>(next);
    update_passive_state();
  }

  void on_transmit_success() noexcept {
    if (state_ == BusOffState::bus_off) {
      return;
    }
    if (tec_ > 0u) {
      tec_ = static_cast<u16>(tec_ - kSuccessDecrement);
    }
    update_passive_state();
  }

  // The special first-success rule: a counter above the error-passive level
  // drops to 127 in one step, so a receiver that has been error-passive can
  // become error-active again without 128 separate successes.
  void on_receive_success() noexcept {
    if (state_ == BusOffState::bus_off) {
      return;
    }
    if (rec_ > kErrorPassiveThreshold) {
      rec_ = kErrorPassiveThreshold;
    } else if (rec_ > 0u) {
      rec_ = static_cast<u16>(rec_ - kSuccessDecrement);
    }
    update_passive_state();
  }

  // Feed a run of recessive bits. The arithmetic is O(1): every group of 11
  // completed bits advances one recovery sequence, and the remainder is the
  // current run length. A dominant bit resets the run but not the number of
  // sequences already completed.
  void observe_recessive_bits(u32 count) noexcept {
    if (state_ != BusOffState::bus_off || count == 0u) {
      return;
    }
    const u32 total = static_cast<u32>(recessive_run_) + count;
    const u32 completed = total / static_cast<u32>(kSequenceLength);
    recessive_run_ = static_cast<u8>(
        total % static_cast<u32>(kSequenceLength));
    const u32 remaining = static_cast<u32>(kRecoverySequenceCount) -
                          static_cast<u32>(recovery_sequences_);
    const u32 accepted = completed > remaining ? remaining : completed;
    recovery_sequences_ = static_cast<u16>(
        static_cast<u32>(recovery_sequences_) + accepted);
  }

  void observe_dominant_bit() noexcept {
    if (state_ != BusOffState::bus_off) {
      return;
    }
    recessive_run_ = 0u;
  }

  // The only exit from bus-off. It is refused while the 128 x 11 sequence is
  // incomplete, and it is the only operation that resets the counters after
  // a bus-off. A plain counter reset cannot do this.
  [[nodiscard]] Expected<void, BusOffError> try_recover() noexcept {
    if (state_ != BusOffState::bus_off) {
      return unexpected(BusOffError::not_bus_off);
    }
    if (!recovery_complete()) {
      return unexpected(BusOffError::recovery_incomplete);
    }
    tec_ = 0u;
    rec_ = 0u;
    state_ = BusOffState::error_active;
    recovery_sequences_ = 0u;
    recessive_run_ = 0u;
    return {};
  }

  // A diagnostic reset is legal while the node is not bus-off. It is refused
  // in bus-off because that would bypass the recovery sequence.
  [[nodiscard]] Expected<void, BusOffError> reset_counters() noexcept {
    if (state_ == BusOffState::bus_off) {
      return unexpected(BusOffError::counter_frozen);
    }
    tec_ = 0u;
    rec_ = 0u;
    state_ = BusOffState::error_active;
    return {};
  }

 private:
  void update_passive_state() noexcept {
    if (tec_ > kErrorPassiveThreshold || rec_ > kErrorPassiveThreshold) {
      state_ = BusOffState::error_passive;
    } else {
      state_ = BusOffState::error_active;
    }
  }

  u16 tec_{0u};
  u16 rec_{0u};
  u16 recovery_sequences_{0u};
  u8 recessive_run_{0u};
  BusOffState state_{BusOffState::error_active};
};

// ---------------------------------------------------------------------------
//  TxMailbox — a bounded transmit queue.
//
//  Capacity is a compile-time parameter, so the object has a fixed size. A
//  numerically lower priority is more urgent, following the CMSIS convention.
//  Equal priorities are served first-in first-out. Cancellation removes a
//  pending frame by identifier; completion removes the most urgent frame.
// ---------------------------------------------------------------------------
template <usize Capacity = 8u>
class TxMailbox {
  static_assert(Capacity >= 1u, "TxMailbox needs at least one slot");

 public:
  struct Slot {
    Frame frame{};
    u8 priority{0u};
  };

  constexpr TxMailbox() noexcept = default;

  [[nodiscard]] constexpr usize capacity() const noexcept { return Capacity; }

  [[nodiscard]] constexpr usize size() const noexcept { return size_; }

  [[nodiscard]] constexpr bool empty() const noexcept { return size_ == 0u; }

  [[nodiscard]] constexpr bool full() const noexcept {
    return size_ >= Capacity;
  }

  [[nodiscard]] Expected<void, TxMailboxError> push(const Frame& frame,
                                                  u8 priority) noexcept {
    if (full()) {
      return unexpected(TxMailboxError::full);
    }
    usize position = 0u;
    while (position < size_ && slots_[position].priority <= priority) {
      ++position;
    }
    usize index = size_;
    while (index > position) {
      slots_[index] = slots_[index - 1u];
      --index;
    }
    slots_[position].frame = frame;
    slots_[position].priority = priority;
    ++size_;
    return {};
  }

  [[nodiscard]] Expected<Frame, TxMailboxError> peek() const noexcept {
    if (empty()) {
      return unexpected(TxMailboxError::empty);
    }
    return slots_[0u].frame;
  }

  [[nodiscard]] Expected<Frame, TxMailboxError> pop() noexcept {
    if (empty()) {
      return unexpected(TxMailboxError::empty);
    }
    const Frame frame = slots_[0u].frame;
    for (usize i = 1u; i < size_; ++i) {
      slots_[i - 1u] = slots_[i];
    }
    --size_;
    slots_[size_] = Slot{};
    return frame;
  }

  // Remove the first pending frame whose identifier matches. The return value
  // tells the caller whether a frame was actually cancelled.
  bool cancel(u32 raw_id) noexcept {
    for (usize i = 0u; i < size_; ++i) {
      if (slots_[i].frame.id.raw() == raw_id) {
        for (usize j = i + 1u; j < size_; ++j) {
          slots_[j - 1u] = slots_[j];
        }
        --size_;
        slots_[size_] = Slot{};
        return true;
      }
    }
    return false;
  }

  void clear() noexcept {
    for (usize i = 0u; i < Capacity; ++i) {
      slots_[i] = Slot{};
    }
    size_ = 0u;
  }

 private:
  std::array<Slot, Capacity> slots_{};
  usize size_{0u};
};

// ---------------------------------------------------------------------------
//  CanGatekeeper — the policy on top of the counters.
//
//  The gatekeeper owns the state machine and the mailbox. An application
//  transmit is accepted only when all of the following hold:
//    1. the manager is error-active;
//    2. a rejoin permit has been granted since the last bus-off;
//    3. the quiet window has been proven;
//    4. the back-off deadline has passed;
//    5. the mailbox has a free slot.
//  A rejoin permit is granted only by try_rejoin(), and try_rejoin() itself
//  requires a complete 128 x 11 recovery, an elapsed back-off, and a fresh
//  quiet window. The application cannot manufacture the permit.
// ---------------------------------------------------------------------------
class CanGatekeeper {
 public:
  static constexpr usize kMailboxCapacity = 8u;
  static constexpr u32 kBaseBackoffBits = BusOffManager::kRecoveryBits;
  static constexpr u8 kMaxBackoffExponent = 5u;
  static constexpr u32 kMaxBackoffBits =
      kBaseBackoffBits << static_cast<u32>(kMaxBackoffExponent);
  static constexpr u8 kQuietWindowBits = 11u;

  constexpr CanGatekeeper() noexcept = default;

  [[nodiscard]] constexpr BusOffState state() const noexcept {
    return manager_.state();
  }

  [[nodiscard]] constexpr const BusOffManager& manager() const noexcept {
    return manager_;
  }

  [[nodiscard]] constexpr u64 now_bits() const noexcept { return now_bits_; }

  [[nodiscard]] constexpr u32 backoff_delay_bits() const noexcept {
    return last_backoff_bits_;
  }

  [[nodiscard]] constexpr u8 backoff_exponent() const noexcept {
    return next_exponent_;
  }

  [[nodiscard]] constexpr bool quiet_proven() const noexcept {
    return quiet_run_ >= kQuietWindowBits;
  }

  [[nodiscard]] constexpr usize mailbox_size() const noexcept {
    return mailbox_.size();
  }

  // Time passes on an idle bus. The recovery arithmetic is O(1) and the
  // quiet-run counter saturates at the window length.
  void advance_bits(u32 count) noexcept {
    now_bits_ += static_cast<u64>(count);
    manager_.observe_recessive_bits(count);
    const u32 quiet_total = static_cast<u32>(quiet_run_) + count;
    quiet_run_ = quiet_total >= static_cast<u32>(kQuietWindowBits)
                     ? kQuietWindowBits
                     : static_cast<u8>(quiet_total);
  }

  void observe_dominant() noexcept {
    ++now_bits_;
    manager_.observe_dominant_bit();
    quiet_run_ = 0u;
  }

  void on_transmit_error() noexcept {
    const BusOffState before = manager_.state();
    manager_.on_transmit_error();
    if (before != BusOffState::bus_off &&
        manager_.state() == BusOffState::bus_off) {
      enter_bus_off();
    }
  }

  void on_receive_error() noexcept { manager_.on_receive_error(); }

  void on_transmit_success() noexcept { manager_.on_transmit_success(); }

  void on_receive_success() noexcept { manager_.on_receive_success(); }

  // The one path that can end a bus-off. The error tells the caller which
  // condition is still missing; the state machine is unchanged on failure.
  [[nodiscard]] Expected<void, GateError> try_rejoin() noexcept {
    if (manager_.state() != BusOffState::bus_off) {
      return unexpected(GateError::not_bus_off);
    }
    if (!manager_.recovery_complete()) {
      return unexpected(GateError::recovery_incomplete);
    }
    if (now_bits_ < retry_at_bits_) {
      return unexpected(GateError::backoff_active);
    }
    if (quiet_run_ < kQuietWindowBits) {
      return unexpected(GateError::quiet_window_unproven);
    }
    const auto recovered = manager_.try_recover();
    if (!recovered.has_value()) {
      return unexpected(GateError::recovery_incomplete);
    }
    rejoin_permit_ = true;
    return {};
  }

  [[nodiscard]] Expected<void, GateError> request_transmit(
      const Frame& frame, u8 priority) noexcept {
    if (manager_.state() != BusOffState::error_active) {
      return unexpected(GateError::not_error_active);
    }
    if (!rejoin_permit_) {
      return unexpected(GateError::quiet_window_unproven);
    }
    if (now_bits_ < retry_at_bits_) {
      return unexpected(GateError::backoff_active);
    }
    const auto pushed = mailbox_.push(frame, priority);
    if (!pushed.has_value()) {
      return unexpected(GateError::mailbox_full);
    }
    return {};
  }

  [[nodiscard]] Expected<Frame, GateError> complete_transmit() noexcept {
    const auto popped = mailbox_.pop();
    if (!popped.has_value()) {
      return unexpected(GateError::mailbox_empty);
    }
    return popped.value();
  }

  [[nodiscard]] bool cancel_transmit(u32 raw_id) noexcept {
    return mailbox_.cancel(raw_id);
  }

  // A reset that would jump out of bus-off is refused. When the node is not
  // bus-off, the reset clears the counters and the mailbox and restarts the
  // back-off ladder at its minimum.
  [[nodiscard]] Expected<void, GateError> reset() noexcept {
    if (manager_.state() == BusOffState::bus_off) {
      return unexpected(GateError::reset_refused);
    }
    const auto cleared = manager_.reset_counters();
    if (!cleared.has_value()) {
      return unexpected(GateError::reset_refused);
    }
    mailbox_.clear();
    rejoin_permit_ = true;
    quiet_run_ = kQuietWindowBits;
    next_exponent_ = 0u;
    last_backoff_bits_ = 0u;
    retry_at_bits_ = now_bits_;
    return {};
  }

 private:
  static constexpr u32 delay_for(u8 exponent) noexcept {
    return kBaseBackoffBits << static_cast<u32>(exponent);
  }

  void enter_bus_off() noexcept {
    rejoin_permit_ = false;
    quiet_run_ = 0u;
    last_backoff_bits_ = delay_for(next_exponent_);
    retry_at_bits_ = now_bits_ + static_cast<u64>(last_backoff_bits_);
    if (next_exponent_ < kMaxBackoffExponent) {
      next_exponent_ = static_cast<u8>(next_exponent_ + 1u);
    }
  }

  BusOffManager manager_{};
  TxMailbox<kMailboxCapacity> mailbox_{};
  u64 now_bits_{0u};
  u64 retry_at_bits_{0u};
  u32 last_backoff_bits_{0u};
  u8 next_exponent_{0u};
  u8 quiet_run_{kQuietWindowBits};
  bool rejoin_permit_{true};
};

}  // namespace embedded::can