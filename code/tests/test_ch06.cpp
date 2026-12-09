// ---------------------------------------------------------------------------
//  test_ch06.cpp — executable form of the Chapter 6 invariants.
//
//  The chapter claims four things that a reader can break:
//    1. The state machine runs exactly one exit action and one entry action per
//       accepted transition, and ignores events with no row in the table.
//    2. A progress bitmap authorizes a refresh only when every required bit has
//       advanced inside the current window, not merely at some time in the past.
//    3. A refresh is legal only inside the WWDG band and before the IWDG
//       deadline; both edges of the band are exclusive of the illegal sides.
//    4. A fault log survives torn and corrupt records, wraps to a second page,
//       and compacts without losing the newest records.
//
//  The test never touches a peripheral. It evaluates the same constexpr timing
//  formulas the firmware uses and models flash with a two-page array.
// ---------------------------------------------------------------------------

#include <array>
#include <variant>

#include "hal/ch06_hfsm_wdt.hpp"
#include "test_support.hpp"

using embedded::u32;
using embedded::u8;
using embedded::usize;
using embedded::hal::Action;
using embedded::hal::Event;
using embedded::hal::FaultLog;
using embedded::hal::FaultLogError;
using embedded::hal::Hfsm;
using embedded::hal::Idle;
using embedded::hal::ProgressBitmap;
using embedded::hal::Recovering;
using embedded::hal::Running;
using embedded::hal::StateId;
using embedded::hal::WatchdogWindow;

namespace {

void test_hfsm_transitions() {
  Hfsm machine;
  CHECK(machine.state_id() == StateId::idle);
  CHECK(std::holds_alternative<Idle>(machine.state()));
  CHECK(machine.entry_count() == 1u);
  CHECK(machine.exit_count() == 0u);
  CHECK(machine.sequence() == 1u);
  CHECK(machine.last_action() == Action::entry);
  CHECK(Hfsm::state_count() == 4u);

  // Events with no row in the table must not consume a transition.
  machine.dispatch(Event::tick);
  machine.dispatch(Event::recover);
  machine.dispatch(Event::stop);
  CHECK(machine.state_id() == StateId::idle);
  CHECK(machine.entry_count() == 1u);
  CHECK(machine.exit_count() == 0u);
  CHECK(machine.sequence() == 1u);

  machine.dispatch(Event::start);
  CHECK(machine.state_id() == StateId::running);
  CHECK(std::holds_alternative<Running>(machine.state()));
  CHECK(machine.entry_count() == 2u);
  CHECK(machine.exit_count() == 1u);
  CHECK(machine.sequence() == 3u);
  CHECK(machine.last_action() == Action::entry);

  machine.dispatch(Event::fault);
  CHECK(machine.state_id() == StateId::faulted);
  CHECK(machine.entry_count() == 3u);
  CHECK(machine.exit_count() == 2u);
  CHECK(machine.sequence() == 5u);

  machine.dispatch(Event::tick);
  machine.dispatch(Event::start);
  CHECK(machine.state_id() == StateId::faulted);
  CHECK(machine.sequence() == 5u);

  machine.dispatch(Event::recover);
  CHECK(machine.state_id() == StateId::recovering);
  CHECK(machine.entry_count() == 4u);
  CHECK(machine.exit_count() == 3u);
  CHECK(machine.sequence() == 7u);

  machine.dispatch(Event::tick);
  CHECK(machine.state_id() == StateId::running);
  CHECK(machine.entry_count() == 5u);
  CHECK(machine.exit_count() == 4u);
  CHECK(machine.sequence() == 9u);

  machine.dispatch(Event::reset);
  CHECK(machine.state_id() == StateId::idle);
  CHECK(machine.entry_count() == 6u);
  CHECK(machine.exit_count() == 5u);
  CHECK(machine.sequence() == 11u);

  // Dry-run invariant: every concrete state has one more entry than exit, and
  // the action counter equals the sum of both counters.
  CHECK(machine.entry_count() == machine.exit_count() + 1u);
  CHECK(machine.sequence() ==
        machine.entry_count() + machine.exit_count());
}

void test_hfsm_hierarchy() {
  // Recovering has no reset row of its own. The event must be inherited from
  // its parent Faulted, which is the only place the reset arrow is written.
  Hfsm machine;
  machine.dispatch(Event::start);
  machine.dispatch(Event::fault);
  machine.dispatch(Event::recover);
  CHECK(machine.state_id() == StateId::recovering);

  CHECK(machine.state_id() == StateId::recovering);
  const auto inherited = embedded::hal::next_state(StateId::recovering,
                                                    Event::reset);
  CHECK(inherited.has_value());
  CHECK(inherited.value() == StateId::idle);

  const auto absent =
      embedded::hal::next_state(StateId::recovering, Event::stop);
  CHECK(!absent.has_value());
  CHECK(!embedded::hal::next_state(StateId::idle, Event::recover).has_value());

  const u32 before = machine.sequence();
  machine.dispatch(Event::reset);
  CHECK(machine.state_id() == StateId::idle);
  CHECK(machine.sequence() == before + 2u);
}

void test_progress_bitmap() {
  ProgressBitmap progress;
  const ProgressBitmap::Word required{0xBu, 0u};  // tasks 0, 1, and 3

  CHECK(!progress.all_marked(required));
  progress.mark(0u);
  progress.mark(1u);
  CHECK(!progress.all_marked(required));
  progress.mark(3u);
  CHECK(progress.all_marked(required));
  CHECK(progress.generation() == 0u);

  // A completed window is consumed; the history bits stay set, but they are
  // no longer evidence of progress in the next window.
  progress.clear();
  CHECK(progress.generation() == 1u);
  CHECK(!progress.all_marked(required));
  const ProgressBitmap::Snapshot stale = progress.snapshot();
  CHECK((stale.seen[0] & 0xBu) == 0xBu);
  CHECK(stale.advanced[0] == 0u);

  progress.mark(0u);
  progress.mark(1u);
  CHECK(!progress.all_marked(required));
  progress.mark(3u);
  CHECK(progress.all_marked(required));

  // An empty requirement is a configuration error, never a licence to refresh.
  const ProgressBitmap::Word none{0u, 0u};
  CHECK(!progress.all_marked(none));

  // Bit 63 is the top of the range; bit 64 is out of range and is ignored.
  progress.clear();
  progress.mark(63u);
  progress.mark(64u);
  const ProgressBitmap::Word top{0u, 0x8000'0000u};
  CHECK(progress.all_marked(top));
  const ProgressBitmap::Word top_and_zero{0x1u, 0x8000'0000u};
  CHECK(!progress.all_marked(top_and_zero));
}

void test_iwdg_timeout() {
  WatchdogWindow::IwdgConfig config{};
  config.lsi_hz = 32'000u;

  config.prescaler_exp = 0u;
  config.reload = 4'095u;
  CHECK(config.valid());
  CHECK(config.prescaler_divisor() == 4u);
  CHECK(config.timeout_ms() == 512u);

  config.prescaler_exp = 2u;
  config.reload = 999u;
  CHECK(config.prescaler_divisor() == 16u);
  CHECK(config.timeout_ms() == 500u);

  config.prescaler_exp = 3u;
  config.reload = 249u;
  CHECK(config.timeout_ms() == 250u);

  config.prescaler_exp = 6u;
  config.reload = 124u;
  CHECK(config.prescaler_divisor() == 256u);
  CHECK(config.timeout_ms() == 1'000u);

  config.prescaler_exp = 7u;
  CHECK(!config.valid());
  config.prescaler_exp = 0u;
  config.reload = 4'096u;
  CHECK(!config.valid());
  config.reload = 0u;
  CHECK(config.timeout_ms() == 0u);
  CHECK(!config.valid());
  config.reload = 4'095u;
  config.lsi_hz = 0u;
  CHECK(!config.valid());

  // The IWDG window option adds a lower bound: a reload while the counter is
  // still above WIN is a reset. With RL = 999 and WIN = 500 at PR = 4, the
  // earliest legal refresh is 249 ms and the deadline remains 500 ms.
  WatchdogWindow::IwdgConfig windowed{};
  windowed.lsi_hz = 32'000u;
  windowed.prescaler_exp = 2u;
  windowed.reload = 999u;
  windowed.window = 500u;
  CHECK(windowed.valid());
  CHECK(windowed.early_ms() == 249u);
  CHECK(windowed.timeout_ms() == 500u);
  CHECK(windowed.window_ms() == 251u);
  CHECK(!windowed.can_refresh(248u));
  CHECK(windowed.can_refresh(249u));
  CHECK(windowed.can_refresh(499u));
  CHECK(!windowed.can_refresh(500u));
  windowed.window = 1'000u;
  CHECK(!windowed.valid());
}

void test_wwdg_window() {
  WatchdogWindow::WwdgConfig config{};
  config.pclk_hz = 2'048'000u;
  config.prescaler_exp = 0u;
  config.counter = 0x7Fu;
  config.window = 0x5Fu;
  CHECK(config.valid());
  CHECK(config.tick_ms() == 2u);
  CHECK(config.early_ms() == 64u);
  CHECK(config.late_ms() == 126u);
  CHECK(config.window_ms() == 62u);
  CHECK(config.window_ms() == config.late_ms() - config.early_ms());

  WatchdogWindow::IwdgConfig iwdg{};
  iwdg.lsi_hz = 32'000u;
  iwdg.prescaler_exp = 0u;
  iwdg.reload = 4'095u;
  WatchdogWindow guard{iwdg, config};

  CHECK(!guard.can_refresh(63u, true));   // one tick too early
  CHECK(guard.can_refresh(64u, true));    // window opens
  CHECK(guard.can_refresh(90u, true));
  CHECK(guard.can_refresh(126u, true));   // last legal tick
  CHECK(!guard.can_refresh(127u, true));  // counter at the reset guard
  CHECK(!guard.can_refresh(90u, false));  // progress missing
  CHECK(!guard.can_refresh(0u, true));    // no refresh before first tick

  // The IWDG deadline is a second, independent cap. A WWDG window that opens
  // after the IWDG expires has no legal refresh point.
  WatchdogWindow::IwdgConfig short_iwdg{};
  short_iwdg.lsi_hz = 32'000u;
  short_iwdg.prescaler_exp = 0u;
  short_iwdg.reload = 99u;
  CHECK(short_iwdg.timeout_ms() == 12u);
  WatchdogWindow capped{short_iwdg, config};
  CHECK(!capped.can_refresh(12u, true));
  CHECK(!capped.can_refresh(64u, true));

  // A windowed IWDG can also make the joint contract unsatisfiable: an IWDG
  // lower bound of 249 ms cannot be met by a WWDG band that closes at 126 ms.
  WatchdogWindow::IwdgConfig windowed_iwdg{};
  windowed_iwdg.lsi_hz = 32'000u;
  windowed_iwdg.prescaler_exp = 2u;
  windowed_iwdg.reload = 999u;
  windowed_iwdg.window = 500u;
  WatchdogWindow conflict{windowed_iwdg, config};
  CHECK(!conflict.can_refresh(249u, true));

  // Prescaler 8 stretches every tick from 2 ms to 16 ms.
  config.prescaler_exp = 3u;
  CHECK(config.tick_ms() == 16u);
  CHECK(config.early_ms() == 512u);
  CHECK(config.late_ms() == 1'008u);
  CHECK(config.window_ms() == 496u);

  // WDGTB is three bits, so the hardware prescaler reaches 128. The same
  // window then spans 7.936 s of counter time.
  config.prescaler_exp = 7u;
  CHECK(config.tick_ms() == 256u);
  CHECK(config.early_ms() == 8'192u);
  CHECK(config.late_ms() == 16'128u);
  CHECK(config.window_ms() == 7'936u);
  config.prescaler_exp = 8u;
  CHECK(!config.valid());

  // The window register may not sit below the reset guard or above the reload
  // value; both are configuration errors, not clamped inputs.
  config.prescaler_exp = 0u;
  config.window = 0x3Fu;
  CHECK(!config.valid());
  config.window = 0x5Fu;
  config.counter = 0x3Fu;
  CHECK(!config.valid());
  config.counter = 0x7Fu;
  config.pclk_hz = 0u;
  CHECK(!config.valid());

  // A 170 MHz PCLK1 with WDGTB = 1 has a 24.09 us tick, which truncates to
  // zero in this millisecond-resolution model. Reject the configuration
  // instead of turning every window edge into zero.
  config.pclk_hz = 170'000'000u;
  CHECK(config.tick_ms() == 0u);
  CHECK(!config.valid());
}

void test_crc32() {
  using Log = FaultLog<4>;
  const std::array<u8, 9> check{0x31u, 0x32u, 0x33u, 0x34u, 0x35u,
                                0x36u, 0x37u, 0x38u, 0x39u};
  CHECK(Log::crc32(check) == 0xCBF4'3926u);

  Log::Record record{Log::kMagic, 1u, 2u, 3u, 0u, Log::kCommitWord};
  record.crc = Log::record_crc(record);
  CHECK(Log::valid(record));
  record.detail ^= 0x80u;
  CHECK(!Log::valid(record));
  record.detail ^= 0x80u;
  record.commit = 0u;
  CHECK(!Log::valid(record));
}

void test_fault_log_append_and_wrap() {
  using Log = FaultLog<4>;
  Log log;
  CHECK(log.count() == 0u);
  CHECK(log.active_page() == 0u);
  CHECK(!log.latest().has_value());
  const auto empty = log.recover();
  CHECK(!empty.has_value());
  CHECK(empty.error() == FaultLogError::erased);

  for (u32 index = 1u; index <= 4u; ++index) {
    const auto sequence = log.append(0x100u + index, index);
    CHECK(sequence.has_value());
    CHECK(sequence.value() == index);
  }
  CHECK(log.count() == 4u);
  CHECK(log.active_page() == 0u);
  CHECK(log.latest().value().sequence == 4u);

  const auto fifth = log.append(0x200u, 5u);
  CHECK(fifth.has_value());
  CHECK(fifth.value() == 5u);
  CHECK(log.active_page() == 1u);
  CHECK(log.count() == 5u);

  for (u32 index = 6u; index <= 8u; ++index) {
    const auto sequence = log.append(0x200u + index, index);
    CHECK(sequence.has_value());
    CHECK(sequence.value() == index);
  }
  CHECK(log.count() == 8u);
  CHECK(log.active_page() == 1u);
  CHECK(log.latest().value().sequence == 8u);

  const auto ninth = log.append(1u, 9u);
  CHECK(!ninth.has_value());
  CHECK(ninth.error() == FaultLogError::full);
  CHECK(log.count() == 8u);

  const auto compacted = log.compact();
  CHECK(compacted.has_value());
  CHECK(compacted.value() == 4u);
  CHECK(log.count() == 4u);
  CHECK(log.active_page() == 0u);
  CHECK(log.latest().value().sequence == 8u);
  CHECK(log.slot(0u, 0u).sequence == 5u);
  CHECK(log.slot(0u, 3u).sequence == 8u);
  CHECK(log.slot(1u, 0u).magic == 0u);

  const auto after_compact = log.append(0x300u, 9u);
  CHECK(after_compact.has_value());
  CHECK(after_compact.value() == 9u);
  CHECK(log.count() == 5u);
  CHECK(log.active_page() == 1u);
  CHECK(log.slot(1u, 0u).sequence == 9u);
}

void test_fault_log_recovery() {
  using Log = FaultLog<4>;
  Log log;

  // Prepare a record as a power failure would: payload and CRC present, commit
  // word absent. Recovery must ignore it and must not reuse the slot.
  Log::Record torn{Log::kMagic, 7u, 0x10u, 0x20u, 0u, 0u};
  torn.crc = Log::record_crc(torn);
  log.slot(0u, 0u) = torn;
  CHECK(!Log::valid(log.slot(0u, 0u)));
  const auto none = log.recover();
  CHECK(!none.has_value());
  CHECK(none.error() == FaultLogError::erased);
  CHECK(log.count() == 0u);

  const auto first = log.append(0x11u, 0x22u);
  CHECK(first.has_value());
  CHECK(first.value() == 1u);
  CHECK(log.slot(0u, 0u).commit == 0u);
  CHECK(log.slot(0u, 1u).commit == Log::kCommitWord);

  const auto recovered = log.recover();
  CHECK(recovered.has_value());
  CHECK(recovered.value() == 1u);
  CHECK(log.latest().value().sequence == 1u);

  const auto second = log.append(0x33u, 0x44u);
  CHECK(second.has_value());
  CHECK(second.value() == 2u);

  // Flip one payload bit: the CRC now disagrees with the record.
  log.slot(0u, 1u).detail ^= 1u;
  CHECK(!Log::valid(log.slot(0u, 1u)));
  const auto survived = log.recover();
  CHECK(survived.has_value());
  CHECK(survived.value() == 1u);
  CHECK(log.latest().value().sequence == 2u);

  const auto third = log.append(0x55u, 0x66u);
  CHECK(third.has_value());
  CHECK(third.value() == 3u);

  // Erased slots and out-of-range coordinates are errors, not writes.
  CHECK(!log.commit(0u, 4u).has_value());
  CHECK(!log.commit(2u, 0u).has_value());
  CHECK(!log.commit(1u, 0u).has_value());
  CHECK(log.commit(1u, 0u).error() == FaultLogError::erased);
  CHECK(log.commit(2u, 0u).error() == FaultLogError::erased);
}

void test_interrupted_compaction() {
  using Log = FaultLog<4>;
  Log log;

  // The state left by a reset after the destination page was written but
  // before the source page was erased: the same sequence numbers exist twice.
  // Recovery still finds the newest record; the next compaction must remove
  // the duplicates by sequence before it chooses the retained window.
  for (u32 index = 0u; index < 2u; ++index) {
    Log::Record record{Log::kMagic, index + 1u, 0x10u, index, 0u,
                       Log::kCommitWord};
    record.crc = Log::record_crc(record);
    log.slot(0u, index) = record;
    log.slot(1u, index) = record;
  }

  const auto recovered = log.recover();
  CHECK(recovered.has_value());
  CHECK(recovered.value() == 4u);
  CHECK(log.latest().value().sequence == 2u);

  const auto compacted = log.compact();
  CHECK(compacted.has_value());
  CHECK(compacted.value() == 2u);
  CHECK(log.count() == 2u);
  CHECK(log.slot(1u, 0u).sequence == 1u);
  CHECK(log.slot(1u, 1u).sequence == 2u);
  CHECK(log.slot(0u, 0u).magic == 0u);
}

void test_sequence_wrap() {
  using Log = FaultLog<4>;
  Log log;
  Log::Record older{Log::kMagic, 0xFFFF'FFFEu, 0xAAu, 0xBBu, 0u,
                    Log::kCommitWord};
  older.crc = Log::record_crc(older);
  log.slot(0u, 0u) = older;

  Log::Record newer{Log::kMagic, 1u, 0xCCu, 0xDDu, 0u, Log::kCommitWord};
  newer.crc = Log::record_crc(newer);
  log.slot(0u, 1u) = newer;

  const auto recovered = log.recover();
  CHECK(recovered.has_value());
  CHECK(recovered.value() == 2u);
  CHECK(log.latest().value().sequence == 1u);

  const auto next = log.append(0xEEu, 0xFFu);
  CHECK(next.has_value());
  CHECK(next.value() == 2u);
  CHECK(log.latest().value().sequence == 2u);
}

}  // namespace

int main() {
  test_hfsm_transitions();
  test_hfsm_hierarchy();
  test_progress_bitmap();
  test_iwdg_timeout();
  test_wwdg_window();
  test_crc32();
  test_fault_log_append_and_wrap();
  test_fault_log_recovery();
  test_interrupted_compaction();
  test_sequence_wrap();
  return embedded::test::finish("test_ch06");
}