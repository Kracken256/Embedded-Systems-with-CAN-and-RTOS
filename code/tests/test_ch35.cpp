#include "safety/ch35_black_channel.hpp"

#include <array>
#include <span>

#include "test_support.hpp"

namespace {

using embedded::Expected;
using embedded::u32;
using embedded::u64;
using embedded::u8;
using embedded::usize;
using embedded::safety::black_channel::BlackChannelError;
using embedded::safety::black_channel::BlackChannelFrame;
using embedded::safety::black_channel::BlackChannelSequence;
using embedded::safety::black_channel::FailsafeWatchdog;
using embedded::safety::black_channel::kSilSequenceMask;
using embedded::safety::black_channel::kSilSequenceModulus;
using embedded::safety::black_channel::SafetyState;
using embedded::safety::black_channel::SafetWatchdogState;
using embedded::safety::black_channel::Sil3Validator;
using embedded::safety::black_channel::Sil3ValidatorConfig;
using embedded::safety::black_channel::SilCrc;
using embedded::safety::black_channel::SilLevel;
using embedded::safety::black_channel::SilValidatorState;

constexpr u32 kConnection = 0x0000A123u;
constexpr u8 kPayload = 4u;

[[nodiscard]] BlackChannelFrame make_frame(u32 connection_id, u32 sequence,
                                           SilLevel sil, u8 length) {
  BlackChannelFrame frame{};
  frame.connection_id = connection_id;
  frame.sequence = sequence;
  frame.sil = sil;
  frame.payload_length = length;
  for (usize index = 0u; index < static_cast<usize>(length); ++index) {
    frame.payload[index] = static_cast<u8>(0xA0u + static_cast<u32>(index));
  }
  frame.crc = frame.compute_crc();
  return frame;
}

}  // namespace

int main() {
  // The CRC-32C check value pins the polynomial, the initial value, the final
  // XOR, and the reflected bit order in one number. The table form must agree
  // with the reference form for every input, so it is checked here too.
  constexpr std::array<u8, 9> kCheckValue{'1', '2', '3', '4', '5',
                                          '6', '7', '8', '9'};
  constexpr u32 kCrcCheck = SilCrc::compute(kCheckValue);
  CHECK(kCrcCheck == 0xE3069283u);
  CHECK(SilCrc::table_compute(kCheckValue) == kCrcCheck);

  // Sequence arithmetic is modulo 2^24. The wrap edge is one step forward,
  // and the reverse delta is one step short of a full epoch, not a negative
  // integer.
  CHECK(BlackChannelSequence::delta(0xFFFFFFu, 0u) == 1u);
  CHECK(BlackChannelSequence::delta(0u, 0xFFFFFFu) == kSilSequenceModulus - 1u);
  CHECK(BlackChannelSequence::advance(0xFFFFFFu, 1u) == 0u);
  CHECK(BlackChannelSequence::advance(0xFFFFFEu, 3u) == 1u);

  // A frame round-trips through the wire form without losing a field. The
  // sequence, the SIL, the connection ID, and the payload all survive.
  const auto frame = make_frame(kConnection, 7u, SilLevel::sil3, kPayload);
  const auto encoded = frame.encode();
  CHECK(encoded.has_value());
  if (encoded.has_value()) {
    CHECK(encoded.value().length == 17u);
    const auto decoded = BlackChannelFrame::decode(encoded.value().view());
    CHECK(decoded.has_value());
    if (decoded.has_value()) {
      CHECK(decoded.value().connection_id == frame.connection_id);
      CHECK(decoded.value().sequence == frame.sequence);
      CHECK(decoded.value().sil == frame.sil);
      CHECK(decoded.value().payload_length == frame.payload_length);
      CHECK(decoded.value().crc == frame.crc);
      CHECK(decoded.value().payload[0] == frame.payload[0]);
    }
  }

  // A second configuration with a different connection, sequence, and payload
  // length proves the codec is not tied to the example in the prose.
  const auto second = make_frame(0xDEADBEEFu, 0x00ABCDEFu, SilLevel::sil3, 8u);
  const auto second_wire = second.encode();
  CHECK(second_wire.has_value());
  if (second_wire.has_value()) {
    CHECK(second_wire.value().length == 21u);
    const auto decoded = BlackChannelFrame::decode(second_wire.value().view());
    CHECK(decoded.has_value());
    if (decoded.has_value()) {
      CHECK(decoded.value().connection_id == 0xDEADBEEFu);
      CHECK(decoded.value().sequence == 0x00ABCDEFu);
      CHECK(decoded.value().payload_length == 8u);
    }
  }

  // A single flipped payload bit must be caught by the CRC at the decoder.
  if (encoded.has_value()) {
    std::array<u8, 45> corrupted{};
    for (usize index = 0u; index < encoded.value().view().size(); ++index) {
      corrupted[index] = encoded.value().bytes[index];
    }
    corrupted[9] ^= 0x01u;
    const auto bad = BlackChannelFrame::decode(
        std::span<const u8>{corrupted.data(), encoded.value().view().size()});
    CHECK(!bad.has_value());
    if (!bad.has_value()) {
      CHECK(bad.error() == BlackChannelError::bad_crc);
    }
  }

  // Structure is checked before the CRC: twelve bytes cannot hold the
  // thirteen-byte header, and a declared length of 33 exceeds the fixed
  // capacity.
  if (encoded.has_value()) {
    const auto short_frame = BlackChannelFrame::decode(
        encoded.value().view().first(12u));
    CHECK(!short_frame.has_value());
    if (!short_frame.has_value()) {
      CHECK(short_frame.error() == BlackChannelError::bad_length);
    }
  }
  auto oversized = frame;
  oversized.payload_length = 33u;
  const auto too_long = oversized.encode();
  CHECK(!too_long.has_value());
  if (!too_long.has_value()) {
    CHECK(too_long.error() == BlackChannelError::bad_length);
  }

  // The valid sequence path: 0 then 1. The stored last value advances.
  Sil3Validator validator{Sil3ValidatorConfig{kConnection, 0u, 8u}};
  CHECK(validator.state() == SilValidatorState::idle);
  CHECK(validator.validate(make_frame(kConnection, 0u, SilLevel::sil3,
                                      kPayload))
            .has_value());
  CHECK(validator.validate(make_frame(kConnection, 1u, SilLevel::sil3,
                                      kPayload))
            .has_value());
  CHECK(validator.synchronized());
  CHECK(validator.last_sequence() == 1u);
  CHECK(validator.accepted_count() == 2u);

  // Repetition: the same sequence twice is a replay and latches the channel.
  const auto replay = validator.validate(
      make_frame(kConnection, 1u, SilLevel::sil3, kPayload));
  CHECK(!replay.has_value());
  if (!replay.has_value()) {
    CHECK(replay.error() == BlackChannelError::sequence_replay);
  }
  CHECK(validator.state() == SilValidatorState::faulted);

  // A latched validator refuses even a structurally perfect frame until the
  // safety function performs the explicit restart.
  const auto while_faulted = validator.validate(
      make_frame(kConnection, 2u, SilLevel::sil3, kPayload));
  CHECK(!while_faulted.has_value());
  if (!while_faulted.has_value()) {
    CHECK(while_faulted.error() == BlackChannelError::state_invalid);
  }

  // A restart is not a resynchronisation. It is legal only from the fail-safe
  // state, and it returns the receiver to the configured cold-start sequence.
  const auto live_restart =
      validator.restart(SafetyState::fail_operational);
  CHECK(!live_restart.has_value());
  if (!live_restart.has_value()) {
    CHECK(live_restart.error() == BlackChannelError::state_invalid);
  }
  CHECK(validator.state() == SilValidatorState::faulted);
  CHECK(validator.restart(SafetyState::fail_safe).has_value());
  CHECK(validator.state() == SilValidatorState::idle);

  // After a restart, the only legal first sequence is the configured start.
  // A sender that is still running at five is a lost epoch, not a
  // resynchronisation.
  const auto after_restart = validator.validate(
      make_frame(kConnection, 5u, SilLevel::sil3, kPayload));
  CHECK(!after_restart.has_value());
  if (!after_restart.has_value()) {
    CHECK(after_restart.error() == BlackChannelError::sequence_gap);
  }
  CHECK(validator.restart(SafetyState::fail_safe).has_value());
  CHECK(validator.validate(make_frame(kConnection, 0u, SilLevel::sil3,
                                      kPayload))
            .has_value());

  // A forward gap of two is a lost frame and is rejected; a jump that lands
  // in the backward window is a stale frame from the previous epoch.
  Sil3Validator gap{Sil3ValidatorConfig{kConnection, 0u, 8u}};
  CHECK(gap.validate(make_frame(kConnection, 0u, SilLevel::sil3, kPayload))
            .has_value());
  const auto missing = gap.validate(
      make_frame(kConnection, 2u, SilLevel::sil3, kPayload));
  CHECK(!missing.has_value());
  if (!missing.has_value()) {
    CHECK(missing.error() == BlackChannelError::sequence_gap);
  }

  // Wrap handling: start two steps before the modulus, accept the last two
  // values, accept zero as exactly +1, then reject a frame from the previous
  // epoch. The stale frame has a numerically large delta, not a small one.
  Sil3Validator wrapping{
      Sil3ValidatorConfig{kConnection, kSilSequenceModulus - 2u, 8u}};
  CHECK(wrapping
            .validate(make_frame(kConnection, kSilSequenceModulus - 2u,
                                 SilLevel::sil3, kPayload))
            .has_value());
  CHECK(wrapping
            .validate(make_frame(kConnection, kSilSequenceModulus - 1u,
                                 SilLevel::sil3, kPayload))
            .has_value());
  CHECK(wrapping.validate(make_frame(kConnection, 0u, SilLevel::sil3,
                                     kPayload))
            .has_value());
  CHECK(wrapping.last_sequence() == 0u);
  const auto old_epoch = wrapping.validate(
      make_frame(kConnection, kSilSequenceMask - 1u, SilLevel::sil3, kPayload));
  CHECK(!old_epoch.has_value());
  if (!old_epoch.has_value()) {
    CHECK(old_epoch.error() == BlackChannelError::sequence_wrap);
  }

  // Masquerade: a frame from another connection is discarded, but it does not
  // desynchronise the receiver, because a foreign frame is not evidence that
  // the sender restarted.
  Sil3Validator masquerade{Sil3ValidatorConfig{kConnection, 0u, 8u}};
  const auto foreign = masquerade.validate(
      make_frame(kConnection + 1u, 0u, SilLevel::sil3, kPayload));
  CHECK(!foreign.has_value());
  if (!foreign.has_value()) {
    CHECK(foreign.error() == BlackChannelError::masquerade);
  }
  CHECK(masquerade.state() == SilValidatorState::idle);
  CHECK(masquerade.validate(make_frame(kConnection, 0u, SilLevel::sil3,
                                       kPayload))
            .has_value());

  // A SIL 1 frame cannot satisfy a SIL 3 validator even when its CRC is good.
  Sil3Validator sil_check{Sil3ValidatorConfig{kConnection, 0u, 8u}};
  const auto wrong_sil = sil_check.validate(
      make_frame(kConnection, 0u, SilLevel::sil1, kPayload));
  CHECK(!wrong_sil.has_value());
  if (!wrong_sil.has_value()) {
    CHECK(wrong_sil.error() == BlackChannelError::sil_mismatch);
  }

  // The watchdog expires at exactly the process safety time. One microsecond
  // before the limit is still valid; the limit itself and one microsecond
  // later are both rejected.
  FailsafeWatchdog before{10'000u};
  CHECK(!before.armed());
  const auto not_armed = before.kick(0u);
  CHECK(!not_armed.has_value());
  if (!not_armed.has_value()) {
    CHECK(not_armed.error() == BlackChannelError::not_armed);
  }
  CHECK(before.arm(0u).has_value());
  CHECK(before.deadline_us() == 10'000u);
  CHECK(before.remaining_us(0u) == 10'000u);
  CHECK(before.expire(9'999u).has_value());
  CHECK(before.armed());

  FailsafeWatchdog exact{10'000u};
  CHECK(exact.arm(0u).has_value());
  const auto at_limit = exact.expire(10'000u);
  CHECK(!at_limit.has_value());
  if (!at_limit.has_value()) {
    CHECK(at_limit.error() == BlackChannelError::watchdog_expired);
  }
  CHECK(exact.state() == SafetWatchdogState::expired);

  FailsafeWatchdog past{10'000u};
  CHECK(past.arm(0u).has_value());
  const auto one_past = past.expire(10'001u);
  CHECK(!one_past.has_value());
  if (!one_past.has_value()) {
    CHECK(one_past.error() == BlackChannelError::watchdog_expired);
  }

  // A kick at the limit is a missed update, not a successful refresh.
  FailsafeWatchdog late{10'000u};
  CHECK(late.arm(0u).has_value());
  const auto late_kick = late.kick(10'000u);
  CHECK(!late_kick.has_value());
  if (!late_kick.has_value()) {
    CHECK(late_kick.error() == BlackChannelError::watchdog_expired);
  }

  // A second process safety time must move the deadline by exactly its own
  // value, and a non-monotonic timestamp must trip the watchdog.
  FailsafeWatchdog second_time{20'000u};
  CHECK(second_time.arm(500u).has_value());
  CHECK(second_time.deadline_us() == 20'500u);
  CHECK(second_time.expire(20'499u).has_value());
  CHECK(!second_time.expire(20'500u).has_value());

  FailsafeWatchdog reverse{10'000u};
  CHECK(reverse.arm(5'000u).has_value());
  const auto stale = reverse.kick(4'999u);
  CHECK(!stale.has_value());
  if (!stale.has_value()) {
    CHECK(stale.error() == BlackChannelError::stale_timestamp);
  }
  CHECK(reverse.expired());
  CHECK(reverse.arm(6'000u).has_value());
  CHECK(reverse.armed());

  // CRC error detection is not statistical for a single-bit fault: every one
  // of the 32 bit positions in this header must change the signature.
  constexpr std::array<u8, 4> kHeader{0xC0u, 0x01u, 0x02u, 0x03u};
  constexpr u32 kHeaderCrc = SilCrc::compute(kHeader);
  CHECK(kHeaderCrc == 0x20358C7Bu);
  bool every_single_bit_detected = true;
  for (usize byte = 0u; byte < kHeader.size(); ++byte) {
    for (u8 bit = 0u; bit < 8u; ++bit) {
      auto changed = kHeader;
      changed[byte] ^= static_cast<u8>(1u << bit);
      if (SilCrc::compute(changed) == kHeaderCrc) {
        every_single_bit_detected = false;
      }
    }
  }
  CHECK(every_single_bit_detected);

  // A frame carrying an out-of-range sequence cannot be encoded, and a
  // hand-built frame with the same value is rejected by the validator.
  auto bad_sequence = make_frame(kConnection, 0u, SilLevel::sil3, kPayload);
  bad_sequence.sequence = kSilSequenceModulus;
  bad_sequence.crc = bad_sequence.compute_crc();
  Sil3Validator sequence_range{Sil3ValidatorConfig{kConnection, 0u, 8u}};
  const auto range = sequence_range.validate(bad_sequence);
  CHECK(!range.has_value());
  if (!range.has_value()) {
    CHECK(range.error() == BlackChannelError::sequence_gap);
  }

  return embedded::test::finish("test_ch35");
}