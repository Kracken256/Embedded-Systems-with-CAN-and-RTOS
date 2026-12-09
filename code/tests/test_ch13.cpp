// ---------------------------------------------------------------------------
//  test_ch13.cpp — executable form of the Chapter 13 invariants.
//
//  The chapter claims six things that a reader can break:
//    1. TEC rises by 8 per transmit error and falls by 1 per success, with a
//       floor at zero; REC does the same with the special first-success rule.
//    2. Error-passive is entered above 127 and bus-off above 255; bus-off
//       freezes the counters and only the 128 x 11 recovery sequence resets
//       them.
//    3. A reset that tries to jump out of bus-off is refused, so the fault
//       cause cannot be cleared by restarting the node.
//    4. The mailbox is bounded, orders by priority, is stable among equal
//       priorities, and reports overflow and cancellation.
//    5. The gatekeeper refuses a transmit while the node is not error-active
//       or while the quiet window has not been proven, and it grants the
//       rejoin permit through exactly one path.
//    6. The back-off delay is monotonic, doubles until the bounded exponent,
//       and clamps at the maximum.
//
//  Every check is a mutation detector: deleting the recovery comparison,
//  the passive threshold, the overflow test, or the quiet-window gate makes
//  the test fail rather than merely execute differently.
// ---------------------------------------------------------------------------

#include "can/ch13_busoff_gatekeeper.hpp"

#include "test_support.hpp"

namespace {

using embedded::can::BusOffError;
using embedded::can::BusOffManager;
using embedded::can::BusOffState;
using embedded::can::CanGatekeeper;
using embedded::can::Frame;
using embedded::can::GateError;
using embedded::can::Id;
using embedded::can::TxMailboxError;
using embedded::can::TxMailbox;
using embedded::u16;
using embedded::u32;
using embedded::u8;
using embedded::u64;
using embedded::usize;

constexpr u32 kErrorsToPassive = 16u;
constexpr u32 kErrorsToBusOff = 32u;
constexpr u32 kRecoveryBits = BusOffManager::kRecoveryBits;
constexpr u32 kBaseBackoff = CanGatekeeper::kBaseBackoffBits;

Frame make_frame(u32 raw_id) noexcept {
  Frame frame{};
  frame.id = Id::standard(static_cast<u16>(raw_id));
  return frame;
}

void check_transmit_error_counter() {
  BusOffManager manager;
  CHECK(manager.state() == BusOffState::error_active);
  CHECK(manager.tec() == 0u);
  CHECK(manager.rec() == 0u);

  for (u32 i = 0u; i < kErrorsToPassive; ++i) {
    manager.on_transmit_error();
  }
  CHECK(manager.tec() == 128u);
  CHECK(manager.state() == BusOffState::error_passive);

  manager.on_transmit_success();
  CHECK(manager.tec() == 127u);
  CHECK(manager.state() == BusOffState::error_active);

  // Decrement stops at zero; the counter never wraps.
  for (u32 i = 0u; i < 200u; ++i) {
    manager.on_transmit_success();
  }
  CHECK(manager.tec() == 0u);

  // 31 errors from zero reach 248 and stay error-passive; the 32nd reaches
  // 256 and drives the node bus-off.
  BusOffManager threshold;
  for (u32 i = 0u; i < (kErrorsToBusOff - 1u); ++i) {
    threshold.on_transmit_error();
  }
  CHECK(threshold.tec() == 248u);
  CHECK(threshold.state() == BusOffState::error_passive);
  threshold.on_transmit_error();
  CHECK(threshold.tec() == 256u);
  CHECK(threshold.state() == BusOffState::bus_off);
}

void check_receive_error_counter() {
  BusOffManager manager;
  for (u32 i = 0u; i < kErrorsToPassive; ++i) {
    manager.on_receive_error();
  }
  CHECK(manager.rec() == 128u);
  CHECK(manager.state() == BusOffState::error_passive);

  // The special first-success rule drops REC from 128 straight to 127, so a
  // successful reception exits the error-passive level in one step.
  manager.on_receive_success();
  CHECK(manager.rec() == 127u);
  CHECK(manager.state() == BusOffState::error_active);

  manager.on_receive_success();
  CHECK(manager.rec() == 126u);
  for (u32 i = 0u; i < 200u; ++i) {
    manager.on_receive_success();
  }
  CHECK(manager.rec() == 0u);

  // A receive error can never produce bus-off, whatever REC reaches.
  BusOffManager saturated;
  for (u32 i = 0u; i < 100u; ++i) {
    saturated.on_receive_error();
  }
  CHECK(saturated.rec() == 128u);
  CHECK(saturated.state() == BusOffState::error_passive);
  CHECK(saturated.tec() == 0u);
}

void check_recovery_sequence() {
  BusOffManager manager;
  for (u32 i = 0u; i < kErrorsToBusOff; ++i) {
    manager.on_transmit_error();
  }
  CHECK(manager.state() == BusOffState::bus_off);

  // No recovery before the sequence completes.
  const auto early = manager.try_recover();
  CHECK(!early.has_value());
  if (!early.has_value()) {
    CHECK(early.error() == BusOffError::recovery_incomplete);
  }

  // A counter reset cannot bypass the recovery, because that is exactly the
  // reset-and-retransmit behaviour the chapter removes.
  const auto cleared = manager.reset_counters();
  CHECK(!cleared.has_value());
  if (!cleared.has_value()) {
    CHECK(cleared.error() == BusOffError::counter_frozen);
  }

  manager.observe_recessive_bits(kRecoveryBits - 1u);
  CHECK(!manager.recovery_complete());
  CHECK(manager.recovered_bits() == (kRecoveryBits - 1u) -
                                         ((kRecoveryBits - 1u) % 11u));
  const auto almost = manager.try_recover();
  CHECK(!almost.has_value());

  manager.observe_recessive_bits(1u);
  CHECK(manager.recovery_complete());
  const auto recovered = manager.try_recover();
  CHECK(recovered.has_value());
  CHECK(manager.state() == BusOffState::error_active);
  CHECK(manager.tec() == 0u);
  CHECK(manager.rec() == 0u);
  CHECK(manager.recovery_sequences() == 0u);
}

void check_dominant_bit_resets_run() {
  BusOffManager manager;
  for (u32 i = 0u; i < kErrorsToBusOff; ++i) {
    manager.on_transmit_error();
  }
  manager.observe_recessive_bits(10u);
  CHECK(manager.recessive_run() == 10u);
  manager.observe_dominant_bit();
  CHECK(manager.recessive_run() == 0u);
  CHECK(manager.recovery_sequences() == 0u);

  // Eleven recessive bits complete one sequence; a dominant bit between
  // sequences does not discard the sequences already counted.
  manager.observe_recessive_bits(11u);
  CHECK(manager.recovery_sequences() == 1u);
  manager.observe_dominant_bit();
  manager.observe_recessive_bits(11u);
  CHECK(manager.recovery_sequences() == 2u);
}

void check_mailbox_priority_and_overflow() {
  TxMailbox<4u> box;
  CHECK(box.capacity() == 4u);
  CHECK(box.empty());
  CHECK(!box.full());

  CHECK(box.push(make_frame(0x103u), 3u).has_value());
  CHECK(box.push(make_frame(0x101u), 1u).has_value());
  CHECK(box.push(make_frame(0x102u), 2u).has_value());
  CHECK(box.push(make_frame(0x104u), 1u).has_value());
  CHECK(box.size() == 4u);
  CHECK(box.full());

  const auto overflow = box.push(make_frame(0x105u), 0u);
  CHECK(!overflow.has_value());
  if (!overflow.has_value()) {
    CHECK(overflow.error() == TxMailboxError::full);
  }

  // Lower numbers are more urgent; equal priorities keep insertion order.
  const auto first = box.peek();
  CHECK(first.has_value());
  CHECK(first.value().id.raw() == 0x101u);
  const auto popped_first = box.pop();
  CHECK(popped_first.value().id.raw() == 0x101u);
  const auto popped_second = box.pop();
  CHECK(popped_second.value().id.raw() == 0x104u);
  const auto popped_third = box.pop();
  CHECK(popped_third.value().id.raw() == 0x102u);
  const auto popped_fourth = box.pop();
  CHECK(popped_fourth.value().id.raw() == 0x103u);
  CHECK(box.empty());

  const auto empty = box.pop();
  CHECK(!empty.has_value());
  if (!empty.has_value()) {
    CHECK(empty.error() == TxMailboxError::empty);
  }
}

void check_mailbox_cancellation() {
  TxMailbox<4u> box;
  CHECK(box.push(make_frame(0x201u), 2u).has_value());
  CHECK(box.push(make_frame(0x202u), 1u).has_value());
  CHECK(box.push(make_frame(0x203u), 1u).has_value());

  CHECK(box.cancel(0x202u));
  CHECK(!box.cancel(0x202u));
  CHECK(box.size() == 2u);

  const auto first = box.pop();
  CHECK(first.value().id.raw() == 0x203u);
  const auto second = box.pop();
  CHECK(second.value().id.raw() == 0x201u);
  CHECK(box.empty());
}

void check_gatekeeper_rejoin_policy() {
  CanGatekeeper gate;
  CHECK(gate.state() == BusOffState::error_active);
  CHECK(gate.quiet_proven());
  CHECK(gate.mailbox_size() == 0u);

  const auto not_bus_off = gate.try_rejoin();
  CHECK(!not_bus_off.has_value());
  if (!not_bus_off.has_value()) {
    CHECK(not_bus_off.error() == GateError::not_bus_off);
  }

  Frame frame = make_frame(0x301u);
  CHECK(gate.request_transmit(frame, 2u).has_value());
  CHECK(gate.mailbox_size() == 1u);
  const auto done = gate.complete_transmit();
  CHECK(done.has_value());
  CHECK(done.value().id.raw() == 0x301u);

  // The babbling-node sequence: 32 transmit errors drive the node bus-off.
  for (u32 i = 0u; i < kErrorsToBusOff; ++i) {
    gate.on_transmit_error();
  }
  CHECK(gate.state() == BusOffState::bus_off);
  CHECK(gate.backoff_delay_bits() == kBaseBackoff);

  // A reset that would jump straight back to transmitting is refused, and
  // so is a transmit request while the node is not error-active.
  const auto reset = gate.reset();
  CHECK(!reset.has_value());
  if (!reset.has_value()) {
    CHECK(reset.error() == GateError::reset_refused);
  }
  const auto refused = gate.request_transmit(frame, 2u);
  CHECK(!refused.has_value());
  if (!refused.has_value()) {
    CHECK(refused.error() == GateError::not_error_active);
  }

  // 1407 recessive bits are one short of the recovery sequence.
  gate.advance_bits(kRecoveryBits - 1u);
  const auto almost = gate.try_rejoin();
  CHECK(!almost.has_value());
  if (!almost.has_value()) {
    CHECK(almost.error() == GateError::recovery_incomplete);
  }

  gate.advance_bits(1u);
  const auto rejoined = gate.try_rejoin();
  CHECK(rejoined.has_value());
  CHECK(gate.state() == BusOffState::error_active);
  CHECK(gate.quiet_proven());
  CHECK(gate.manager().tec() == 0u);

  CHECK(gate.request_transmit(frame, 2u).has_value());
  CHECK(gate.mailbox_size() == 1u);
}

void check_gatekeeper_refuses_passive_transmit() {
  CanGatekeeper gate;
  for (u32 i = 0u; i < kErrorsToPassive; ++i) {
    gate.on_transmit_error();
  }
  CHECK(gate.state() == BusOffState::error_passive);
  const auto refused = gate.request_transmit(make_frame(0x401u), 0u);
  CHECK(!refused.has_value());
  if (!refused.has_value()) {
    CHECK(refused.error() == GateError::not_error_active);
  }
  CHECK(gate.mailbox_size() == 0u);
}

void check_gatekeeper_mailbox_overflow() {
  CanGatekeeper gate;
  for (usize i = 0u; i < CanGatekeeper::kMailboxCapacity; ++i) {
    const u32 raw_id = 0x500u + static_cast<u32>(i);
    CHECK(gate.request_transmit(make_frame(raw_id), 1u).has_value());
  }
  CHECK(gate.mailbox_size() == CanGatekeeper::kMailboxCapacity);
  const auto overflow = gate.request_transmit(make_frame(0x5FFu), 1u);
  CHECK(!overflow.has_value());
  if (!overflow.has_value()) {
    CHECK(overflow.error() == GateError::mailbox_full);
  }
}

void check_backoff_monotonicity() {
  CanGatekeeper gate;
  u32 previous = 0u;
  for (u32 cycle = 0u; cycle < 7u; ++cycle) {
    for (u32 i = 0u; i < kErrorsToBusOff; ++i) {
      gate.on_transmit_error();
    }
    CHECK(gate.state() == BusOffState::bus_off);
    const u32 delay = gate.backoff_delay_bits();
    CHECK(delay <= CanGatekeeper::kMaxBackoffBits);
    if (cycle == 0u) {
      CHECK(delay == kBaseBackoff);
    } else {
      CHECK(delay >= previous);
      if (cycle < 6u) {
        CHECK(delay > previous);
      } else {
        CHECK(delay == previous);
      }
    }
    previous = delay;

    gate.advance_bits(delay);
    CHECK(gate.try_rejoin().has_value());
    CHECK(gate.state() == BusOffState::error_active);
  }
}

void check_backoff_gate_blocks_early_rejoin() {
  CanGatekeeper gate;
  for (u32 i = 0u; i < kErrorsToBusOff; ++i) {
    gate.on_transmit_error();
  }
  // First bus-off: the minimum delay equals the recovery window.
  CHECK(gate.try_rejoin().error() == GateError::recovery_incomplete);
  gate.advance_bits(kBaseBackoff);
  CHECK(gate.try_rejoin().has_value());

  // Second bus-off: the recovery sequence completes at 1408 bits, but the
  // back-off is 2816 bits, so the gate must refuse the early rejoin.
  for (u32 i = 0u; i < kErrorsToBusOff; ++i) {
    gate.on_transmit_error();
  }
  CHECK(gate.backoff_delay_bits() == (kBaseBackoff * 2u));
  gate.advance_bits(kRecoveryBits);
  CHECK(gate.manager().recovery_complete());
  const auto early = gate.try_rejoin();
  CHECK(!early.has_value());
  if (!early.has_value()) {
    CHECK(early.error() == GateError::backoff_active);
  }
  gate.advance_bits(kBaseBackoff);
  CHECK(gate.try_rejoin().has_value());
}

void check_quiet_window_gate() {
  CanGatekeeper gate;
  for (u32 i = 0u; i < kErrorsToBusOff; ++i) {
    gate.on_transmit_error();
  }
  // Complete the recovery sequence and the back-off, then a dominant bit
  // resets the quiet window. The back-off minimum is reached by the recovery
  // run itself, so the gate must refuse rejoin until the window is fresh.
  gate.advance_bits(kBaseBackoff);
  CHECK(gate.manager().recovery_complete());
  gate.observe_dominant();
  gate.advance_bits(9u);
  CHECK(!gate.quiet_proven());
  const auto refused = gate.try_rejoin();
  CHECK(!refused.has_value());
  if (!refused.has_value()) {
    CHECK(refused.error() == GateError::quiet_window_unproven);
  }
  gate.advance_bits(2u);
  CHECK(gate.quiet_proven());
  CHECK(gate.try_rejoin().has_value());
}

void check_layout() {
  CHECK(sizeof(BusOffManager) <= 8u);
  CHECK(sizeof(TxMailbox<4u>) <= 384u);
  CHECK(BusOffManager::kRecoveryBits == 1408u);
  CHECK(CanGatekeeper::kMaxBackoffBits == 45056u);
  static_assert(BusOffManager::kRecoveryBits == 1408u,
                "the recovery sequence is 128 x 11 bit times");
  static_assert(CanGatekeeper::kQuietWindowBits == 11u,
                "the quiet window is one idle sequence");
}

}  // namespace

int main() {
  check_transmit_error_counter();
  check_receive_error_counter();
  check_recovery_sequence();
  check_dominant_bit_resets_run();
  check_mailbox_priority_and_overflow();
  check_mailbox_cancellation();
  check_gatekeeper_rejoin_policy();
  check_gatekeeper_refuses_passive_transmit();
  check_gatekeeper_mailbox_overflow();
  check_backoff_monotonicity();
  check_backoff_gate_blocks_early_rejoin();
  check_quiet_window_gate();
  check_layout();
  return embedded::test::finish("test_ch13");
}