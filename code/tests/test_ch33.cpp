#include "auto_net/ch33_flexray.hpp"

#include <array>
#include <span>

#include "test_support.hpp"

namespace {

using embedded::i32;
using embedded::u16;
using embedded::u32;
using embedded::u8;
using embedded::usize;

using embedded::proto::auto_net::AutoNetError;
using embedded::proto::auto_net::FlexRayController;
using embedded::proto::auto_net::FlexRaySlot;
using embedded::proto::auto_net::FrChannel;
using embedded::proto::auto_net::FrCycleConfig;
using embedded::proto::auto_net::FrEvent;
using embedded::proto::auto_net::FrFrame;
using embedded::proto::auto_net::FrSegment;
using embedded::proto::auto_net::MacroTick;
using embedded::proto::auto_net::PocState;

constexpr u32 kNominalHz = 80'000'000u;
constexpr u32 kFastEdgeHz = 80'120'000u;   // +1500 ppm
constexpr u32 kFastOutHz = 80'120'080u;    // +1501 ppm
constexpr u32 kSlowEdgeHz = 79'880'000u;   // -1500 ppm

// A 5 ms cycle at 1 microsecond per macrotick: 60 static slots of 50
// macroticks, 80 dynamic minislots of 5, a 10-macrotick symbol window, and a
// 1590-macrotick network idle time.
constexpr FrCycleConfig kCycle{60u, 50u, 80u, 5u, 10u, 1590u};

// Five sync slots so the fault-tolerant midpoint runs with order k = 1, one
// plain static slot, and one dynamic slot on channel A.
constexpr FlexRaySlot kSync1{1u,  32u, FrSegment::static_segment,
                             FrChannel::both, true,  true};
constexpr FlexRaySlot kSync2{2u,  32u, FrSegment::static_segment,
                             FrChannel::both, true,  true};
constexpr FlexRaySlot kSync3{3u,  32u, FrSegment::static_segment,
                             FrChannel::both, true,  false};
constexpr FlexRaySlot kSync4{4u,  32u, FrSegment::static_segment,
                             FrChannel::both, true,  false};
constexpr FlexRaySlot kSync5{5u,  32u, FrSegment::static_segment,
                             FrChannel::both, true,  false};
constexpr FlexRaySlot kPlain6{6u,  32u, FrSegment::static_segment,
                              FrChannel::both, false, false};
constexpr FlexRaySlot kDynamic61{61u, 16u, FrSegment::dynamic_segment,
                                 FrChannel::a, false, false};

bool install_reference_slots(FlexRayController& controller) {
  return controller.add_slot(kSync1).has_value() &&
         controller.add_slot(kSync2).has_value() &&
         controller.add_slot(kSync3).has_value() &&
         controller.add_slot(kSync4).has_value() &&
         controller.add_slot(kSync5).has_value() &&
         controller.add_slot(kPlain6).has_value() &&
         controller.add_slot(kDynamic61).has_value();
}

}  // namespace

int main() {
  // --- Timing hierarchy -----------------------------------------------------
  constexpr MacroTick nominal{};
  CHECK(nominal.microtick_ps() == 12'500u);
  CHECK(nominal.macrotick_ns() == 1'000u);
  CHECK(nominal.deviation_ppm() == 0);
  CHECK(nominal.nominal_macrotick_ns() == 1'000u);
  CHECK(nominal.validate().has_value());

  // --- Oscillator window: inclusive at +/-1500 ppm, rejects 1501 ------------
  constexpr MacroTick fast_edge{kNominalHz, kFastEdgeHz, 80u};
  constexpr MacroTick fast_out{kNominalHz, kFastOutHz, 80u};
  constexpr MacroTick slow_edge{kNominalHz, kSlowEdgeHz, 80u};
  CHECK(fast_edge.deviation_ppm() == 1500);
  CHECK(fast_edge.validate().has_value());
  CHECK(slow_edge.deviation_ppm() == -1500);
  CHECK(slow_edge.validate().has_value());
  CHECK(fast_out.deviation_ppm() == 1501);
  const auto out_of_window = fast_out.validate();
  CHECK(!out_of_window.has_value());
  if (!out_of_window.has_value()) {
    CHECK(out_of_window.error() == AutoNetError::oscillator_range);
  }

  // --- Cycle and frame arithmetic ------------------------------------------
  CHECK(kCycle.length_mt() == 5'000u);
  CHECK(kCycle.length_ns(1'000u) == 5'000'000u);
  CHECK(embedded::proto::auto_net::fr_frame_bits(
            static_cast<u16>(32u)) == 411u);
  CHECK(embedded::proto::auto_net::fr_required_slot_mt(
            static_cast<u16>(32u), 1'000u) == 43u);
  CHECK(embedded::proto::auto_net::fr_frame_bits(
            static_cast<u16>(254u)) == 2'631u);
  CHECK(embedded::proto::auto_net::fr_required_slot_mt(
            static_cast<u16>(254u), 1'000u) == 265u);

  // A 254-byte frame cannot fit a 50-macrotick static slot.
  FlexRayController tight{MacroTick{}, FrChannel::a, kCycle};
  constexpr FlexRaySlot big_slot{7u, 254u, FrSegment::static_segment,
                                 FrChannel::both, false, false};
  CHECK(tight.add_slot(big_slot).has_value());
  const auto overrun = tight.validate_cycle();
  CHECK(!overrun.has_value());
  if (!overrun.has_value()) {
    CHECK(overrun.error() == AutoNetError::slot_overrun);
  }

  // --- Slot table ----------------------------------------------------------
  FlexRayController controller{MacroTick{}, FrChannel::a, kCycle};
  CHECK(controller.state() == PocState::default_config);
  CHECK(install_reference_slots(controller));
  CHECK(controller.slot_count() == 7u);
  CHECK(controller.validate_cycle().has_value());
  const auto cycle_ns = controller.cycle_length_ns();
  CHECK(cycle_ns.has_value());
  if (cycle_ns.has_value()) {
    CHECK(cycle_ns.value() == 5'000'000u);
  }
  // A duplicate ID is refused instead of silently replacing the slot.
  const auto duplicate = controller.add_slot(kSync1);
  CHECK(!duplicate.has_value());
  if (!duplicate.has_value()) {
    CHECK(duplicate.error() == AutoNetError::bad_frame);
  }

  // --- POC: config -> ready -> startup -> normal active --------------------
  CHECK(controller.step(FrEvent::config_request).has_value());
  CHECK(controller.state() == PocState::config);
  CHECK(controller.configure_startup(2u, 3u).has_value());
  CHECK(controller.step(FrEvent::config_complete).has_value());
  CHECK(controller.state() == PocState::ready);
  const auto rounds = controller.required_startup_rounds();
  CHECK(rounds.has_value());
  if (rounds.has_value()) {
    CHECK(rounds.value() == 6u);
  }
  // startup_round is not legal in ready.
  const auto illegal = controller.step(FrEvent::startup_round);
  CHECK(!illegal.has_value());
  if (!illegal.has_value()) {
    CHECK(illegal.error() == AutoNetError::poc_transition);
  }
  CHECK(controller.step(FrEvent::startup_request).has_value());
  CHECK(controller.state() == PocState::startup);
  // Declaring startup complete before six rounds have elapsed must fail.
  const auto premature = controller.step(FrEvent::startup_complete);
  CHECK(!premature.has_value());
  if (!premature.has_value()) {
    CHECK(premature.error() == AutoNetError::startup_failed);
  }
  // A failed attempt costs one coldstart attempt and returns to ready.
  CHECK(controller.step(FrEvent::startup_failed).has_value());
  CHECK(controller.state() == PocState::ready);
  CHECK(controller.remaining_startup_attempts() == 2u);
  CHECK(controller.step(FrEvent::startup_request).has_value());
  CHECK(controller.state() == PocState::startup);
  CHECK(controller.startup_rounds() == 0u);
  for (u8 round = 0u; round < 6u; ++round) {
    CHECK(controller.step(FrEvent::startup_round).has_value());
  }
  CHECK(controller.startup_rounds() == 6u);
  CHECK(controller.step(FrEvent::startup_complete).has_value());
  CHECK(controller.state() == PocState::normal_active);

  // --- Frame codec round trip ---------------------------------------------
  for (u8 tick = 0u; tick < 9u; ++tick) {
    CHECK(controller.advance_cycle().has_value());
  }
  CHECK(controller.cycle_count() == 9u);

  FrFrame frame{};
  frame.frame_id = 1u;
  frame.payload_words = 16u;
  frame.cycle_count = controller.cycle_count();
  frame.sync_frame = true;
  frame.startup_frame = true;
  for (usize i = 0u; i < 32u; ++i) {
    frame.payload[i] = static_cast<u8>(i + 1u);
  }
  CHECK(frame.valid());

  std::array<u8, 64> wire{};
  const auto encoded = controller.encode_frame(frame, wire);
  CHECK(encoded.has_value());
  if (encoded.has_value()) {
    CHECK(encoded.value() == 40u);
  }
  const auto decoded = controller.decode_frame(wire);
  CHECK(decoded.has_value());
  if (decoded.has_value()) {
    CHECK(decoded.value().frame_id == 1u);
    CHECK(decoded.value().payload_words == 16u);
    CHECK(decoded.value().cycle_count == 9u);
    CHECK(decoded.value().sync_frame);
    CHECK(decoded.value().startup_frame);
    CHECK(decoded.value().payload[0] == 1u);
    CHECK(decoded.value().payload[31] == 32u);
  }
  const auto received = controller.receive(
      static_cast<u16>(1u), FrChannel::a, wire);
  CHECK(received.has_value());

  // A null frame carries no payload and therefore occupies eight bytes.
  FrFrame null_frame{};
  null_frame.frame_id = 4u;
  null_frame.cycle_count = controller.cycle_count();
  null_frame.null_frame = true;
  CHECK(null_frame.valid());
  std::array<u8, 16> null_wire{};
  const auto null_encoded = controller.encode_frame(null_frame, null_wire);
  CHECK(null_encoded.has_value());
  if (null_encoded.has_value()) {
    CHECK(null_encoded.value() == 8u);
  }
  const auto null_decoded = controller.decode_frame(null_wire);
  CHECK(null_decoded.has_value());
  if (null_decoded.has_value()) {
    CHECK(null_decoded.value().null_frame);
    CHECK(null_decoded.value().payload_words == 0u);
  }

  // --- Header CRC and trailer CRC rejects ----------------------------------
  std::array<u8, 64> bad_header = wire;
  bad_header[1] = static_cast<u8>(bad_header[1] ^ 0x01u);
  const auto header_reject = controller.decode_frame(bad_header);
  CHECK(!header_reject.has_value());
  if (!header_reject.has_value()) {
    CHECK(header_reject.error() == AutoNetError::bad_crc);
  }

  std::array<u8, 64> bad_payload = wire;
  bad_payload[5] = static_cast<u8>(bad_payload[5] ^ 0xFFu);
  const auto payload_reject = controller.decode_frame(bad_payload);
  CHECK(!payload_reject.has_value());
  if (!payload_reject.has_value()) {
    CHECK(payload_reject.error() == AutoNetError::bad_crc);
  }

  // A slot on the other channel is refused before the frame is decoded.
  const auto wrong_channel = controller.receive(
      static_cast<u16>(61u), FrChannel::b, wire);
  CHECK(!wrong_channel.has_value());
  if (!wrong_channel.has_value()) {
    CHECK(wrong_channel.error() == AutoNetError::channel_mismatch);
  }

  // A frame from the previous cycle is rejected as stale.
  FrFrame stale = frame;
  stale.cycle_count = 8u;
  std::array<u8, 64> stale_wire{};
  CHECK(controller.encode_frame(stale, stale_wire).has_value());
  const auto stale_rx = controller.receive(
      static_cast<u16>(1u), FrChannel::a, stale_wire);
  CHECK(!stale_rx.has_value());
  if (!stale_rx.has_value()) {
    CHECK(stale_rx.error() == AutoNetError::bad_cycle);
  }

  // A frame in the wrong slot is a schedule error, not a CRC error.
  const auto wrong_slot = controller.receive(
      static_cast<u16>(2u), FrChannel::a, wire);
  CHECK(!wrong_slot.has_value());
  if (!wrong_slot.has_value()) {
    CHECK(wrong_slot.error() == AutoNetError::bad_frame);
  }

  // --- Clock synchronization ----------------------------------------------
  CHECK(controller.update_sync(1u, -2).has_value());
  CHECK(controller.update_sync(2u, 0).has_value());
  CHECK(controller.update_sync(3u, 1).has_value());
  CHECK(controller.update_sync(4u, 2).has_value());
  CHECK(controller.update_sync(5u, 3).has_value());
  const auto corrected = controller.corrected_time();
  CHECK(corrected.has_value());
  if (corrected.has_value()) {
    CHECK(corrected.value() == 1);
  }
  const auto precision = controller.sync_precision_ut();
  CHECK(precision.has_value());
  if (precision.has_value()) {
    CHECK(precision.value() == 2u);
  }
  // A non-sync slot cannot feed the midpoint.
  const auto non_sync = controller.update_sync(6u, 0);
  CHECK(!non_sync.has_value());
  if (!non_sync.has_value()) {
    CHECK(non_sync.error() == AutoNetError::bad_frame);
  }
  // A measurement beyond the 2400-microtick window is loss of sync.
  const auto too_far = controller.update_sync(1u, 2'401);
  CHECK(!too_far.has_value());
  if (!too_far.has_value()) {
    CHECK(too_far.error() == AutoNetError::sync_lost);
  }
  // Two extremes inside the window but far apart fail the precision check.
  CHECK(controller.update_sync(1u, -2'000).has_value());
  CHECK(controller.update_sync(2u, -1'000).has_value());
  CHECK(controller.update_sync(3u, 1).has_value());
  CHECK(controller.update_sync(4u, 1'000).has_value());
  CHECK(controller.update_sync(5u, 2'000).has_value());
  const auto wide = controller.sync_status();
  CHECK(!wide.has_value());
  if (!wide.has_value()) {
    CHECK(wide.error() == AutoNetError::sync_lost);
  }

  // --- POC degradation and reset ------------------------------------------
  CHECK(controller.step(FrEvent::sync_lost).has_value());
  CHECK(controller.state() == PocState::normal_passive);
  CHECK(controller.step(FrEvent::sync_recovered).has_value());
  CHECK(controller.state() == PocState::normal_active);
  CHECK(controller.step(FrEvent::sync_lost).has_value());
  CHECK(controller.state() == PocState::normal_passive);
  CHECK(controller.step(FrEvent::sync_lost).has_value());
  CHECK(controller.state() == PocState::halt);
  const auto halted = controller.step(FrEvent::sync_recovered);
  CHECK(!halted.has_value());
  if (!halted.has_value()) {
    CHECK(halted.error() == AutoNetError::poc_transition);
  }
  CHECK(controller.step(FrEvent::reset).has_value());
  CHECK(controller.state() == PocState::default_config);
  CHECK(controller.cycle_count() == 0u);
  CHECK(controller.remaining_startup_attempts() == 3u);
  const auto frozen = controller.advance_cycle();
  CHECK(!frozen.has_value());
  if (!frozen.has_value()) {
    CHECK(frozen.error() == AutoNetError::poc_transition);
  }

  // --- Rate correction -----------------------------------------------------
  const auto ppm = embedded::proto::auto_net::fr_rate_correction_ppm(
      100, 10'000'000u, 12'500u);
  CHECK(ppm.has_value());
  if (ppm.has_value()) {
    CHECK(ppm.value() == 125);
  }
  const auto bad_rate = embedded::proto::auto_net::fr_rate_correction_ppm(
      0, 0u, 0u);
  CHECK(!bad_rate.has_value());
  if (!bad_rate.has_value()) {
    CHECK(bad_rate.error() == AutoNetError::bad_cycle);
  }

  // --- A second cluster frequency: 40 MHz, 2 microsecond macroticks -------
  constexpr MacroTick kFortyMHz{40'000'000u, 40'000'000u, 80u};
  CHECK(kFortyMHz.microtick_ps() == 25'000u);
  CHECK(kFortyMHz.macrotick_ns() == 2'000u);
  CHECK(kFortyMHz.validate().has_value());
  FlexRayController slow{kFortyMHz, FrChannel::b, kCycle};
  CHECK(install_reference_slots(slow));
  CHECK(slow.validate_cycle().has_value());
  const auto slow_ns = slow.cycle_length_ns();
  CHECK(slow_ns.has_value());
  if (slow_ns.has_value()) {
    CHECK(slow_ns.value() == 10'000'000u);
  }

  return embedded::test::finish("test_ch33");
}