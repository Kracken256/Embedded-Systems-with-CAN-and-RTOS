#include "eth/ch32_tsn_opcua.hpp"

#include <array>
#include <span>

#include "test_support.hpp"

namespace {

using embedded::proto::tsn::GptpClock;
using embedded::proto::tsn::OpcUaUadpPublisher;
using embedded::proto::tsn::ShaperPreemption;
using embedded::proto::tsn::TimeAwareShaper;
using embedded::proto::tsn::TsError;
using embedded::proto::tsn::UadpNetworkMessage;
using embedded::proto::tsn::kGptpRateRatioOne;
using embedded::proto::tsn::kTsMaxFrameBytes;
using embedded::u16;
using embedded::u32;
using embedded::u64;
using embedded::u8;
using embedded::usize;

constexpr u8 kClassFive = 0x05u;

}  // namespace

int main() {
  // 1. GCL round-trip: four entries, two open windows for class 5, and a
  // cycle of 600 microseconds. The fixed table returns the same durations and
  // masks that were installed, and the shortest class-5 window is 200 us.
  TimeAwareShaper shaper{600'000ull, 0ull};
  CHECK(shaper.set_entry(0u, 100'000ull, 0x00u).has_value());
  CHECK(shaper.set_entry(1u, 200'000ull, 0x20u).has_value());
  CHECK(shaper.set_entry(2u, 100'000ull, 0x00u).has_value());
  CHECK(shaper.set_entry(3u, 200'000ull, 0x20u).has_value());
  CHECK(shaper.entry_count() == 4u);
  CHECK(shaper.cycle_ns() == 600'000ull);
  CHECK(shaper.base_ns() == 0ull);

  const auto* first = shaper.entry(0u);
  const auto* second = shaper.entry(1u);
  CHECK(first != nullptr);
  CHECK(second != nullptr);
  if (first != nullptr && second != nullptr) {
    CHECK(first->duration_ns == 100'000ull);
    CHECK(first->gate_mask == 0x00u);
    CHECK(!first->opens(kClassFive));
    CHECK(second->duration_ns == 200'000ull);
    CHECK(second->gate_mask == 0x20u);
    CHECK(second->opens(kClassFive));
    CHECK(!second->opens(4u));
  }

  const auto window = shaper.open_window(kClassFive);
  CHECK(window.has_value());
  if (window.has_value()) {
    CHECK(window.value() == 200'000ull);
  }

  // 2. Open-window derivation refuses a class that no entry opens and a list
  // whose durations do not sum to the cycle. A later entry cannot be installed
  // before an earlier one, so a hole is never mistaken for a closed gate.
  const auto class_three = shaper.open_window(3u);
  CHECK(!class_three.has_value());
  if (!class_three.has_value()) {
    CHECK(class_three.error() == TsError::bad_gcl);
  }
  CHECK(!shaper.set_entry(5u, 1'000ull, 0x00u).has_value());

  TimeAwareShaper short_cycle{600'000ull, 0ull};
  CHECK(short_cycle.set_entry(0u, 300'000ull, 0x20u).has_value());
  CHECK(short_cycle.set_entry(1u, 200'000ull, 0x00u).has_value());
  const auto incomplete = short_cycle.open_window(kClassFive);
  CHECK(!incomplete.has_value());
  if (!incomplete.has_value()) {
    CHECK(incomplete.error() == TsError::bad_gcl);
  }

  // 3. Guard band at 1 Gbit/s. A maximum 1522-byte tagged frame plus the
  // 8-byte preamble and 12-byte inter-frame gap is 1542 byte times, or
  // 12,336 ns. A 122-byte frame is 1,136 ns. At 100 Mbit/s the same maximum
  // frame takes ten times as long, 123,360 ns.
  const auto max_guard = TimeAwareShaper::guard_band(kTsMaxFrameBytes, 1000u);
  CHECK(max_guard.has_value());
  if (max_guard.has_value()) {
    CHECK(max_guard.value() == 12'336ull);
  }
  const auto small_guard = TimeAwareShaper::guard_band(122u, 1000u);
  CHECK(small_guard.has_value());
  if (small_guard.has_value()) {
    CHECK(small_guard.value() == 1'136ull);
  }
  const auto slow_guard = TimeAwareShaper::guard_band(kTsMaxFrameBytes, 100u);
  CHECK(slow_guard.has_value());
  if (slow_guard.has_value()) {
    CHECK(slow_guard.value() == 123'360ull);
  }

  const auto too_short = TimeAwareShaper::guard_band(63u, 1000u);
  CHECK(!too_short.has_value());
  if (!too_short.has_value()) {
    CHECK(too_short.error() == TsError::guard_violation);
  }
  const auto too_long = TimeAwareShaper::guard_band(1523u, 1000u);
  CHECK(!too_long.has_value());
  if (!too_long.has_value()) {
    CHECK(too_long.error() == TsError::guard_violation);
  }
  const auto no_link = TimeAwareShaper::guard_band(100u, 0u);
  CHECK(!no_link.has_value());
  if (!no_link.has_value()) {
    CHECK(no_link.error() == TsError::guard_violation);
  }

  // 4. A 100-byte frame fits the 200 us window: 960 ns of frame plus 12,336 ns
  // of maximum-frame guard. A 10 us window cannot hold 13,296 ns and is
  // refused with window_too_small.
  CHECK(shaper.admit_frame(kClassFive, 100u, 1000u).has_value());

  TimeAwareShaper narrow{10'000ull, 0ull};
  CHECK(narrow.set_entry(0u, 10'000ull, 0x20u).has_value());
  const auto narrow_result = narrow.admit_frame(kClassFive, 100u, 1000u);
  CHECK(!narrow_result.has_value());
  if (!narrow_result.has_value()) {
    CHECK(narrow_result.error() == TsError::window_too_small);
  }

  // 5. Preemption fragment minimum: 64 bytes including the fragment mCRC, a
  // six-byte preemption header, and a 127-byte threshold below which a frame
  // cannot yield two legal fragments.
  CHECK(ShaperPreemption::kMinFragmentBytes == 64u);
  CHECK(ShaperPreemption::kPreemptionHeaderBytes == 6u);
  CHECK(!ShaperPreemption::is_preemptable(126u));
  CHECK(ShaperPreemption::is_preemptable(127u));
  CHECK(ShaperPreemption::is_preemptable(kTsMaxFrameBytes));
  const auto short_fragment = ShaperPreemption::minimum_fragment(126u);
  CHECK(!short_fragment.has_value());
  if (!short_fragment.has_value()) {
    CHECK(short_fragment.error() == TsError::preemption_fragment);
  }
  const auto fragment = ShaperPreemption::minimum_fragment(200u);
  CHECK(fragment.has_value());
  if (fragment.has_value()) {
    CHECK(fragment.value() == 64u);
  }

  // 6. gPTP corrected time. With t1 = 1,000,000 ns, t2 = 500,000 ns, a 250 ns
  // peer delay, and ratio 1.0, local 600,000 ns maps to 1,100,250 ns. A 1.25
  // ratio stretches 100,000 ns of local time to 125,000 ns of master time.
  GptpClock clock;
  CHECK(!clock.synchronized());
  const auto before_sync = clock.corrected_time(0u);
  CHECK(!before_sync.has_value());
  if (!before_sync.has_value()) {
    CHECK(before_sync.error() == TsError::sync_lost);
  }

  CHECK(clock
            .on_sync(1'000'000ull, 500'000ull, 250ull, kGptpRateRatioOne)
            .has_value());
  CHECK(clock.synchronized());
  CHECK(!clock.grandmaster());
  CHECK(clock.peer_delay_ns() == 250ull);
  const auto corrected = clock.corrected_time(600'000ull);
  CHECK(corrected.has_value());
  if (corrected.has_value()) {
    CHECK(corrected.value() == 1'100'250ull);
  }

  CHECK(clock
            .on_sync(0ull, 0ull, 0ull,
                     kGptpRateRatioOne + (kGptpRateRatioOne / 4u))
            .has_value());
  CHECK(clock.rate_ratio_q16() == 81'920u);
  const auto stretched = clock.corrected_time(100'000ull);
  CHECK(stretched.has_value());
  if (stretched.has_value()) {
    CHECK(stretched.value() == 125'000ull);
  }

  // 7. A ratio below 0.5 is refused before the timestamp is installed, and a
  // sync loss makes every later corrected-time query return sync_lost.
  const auto bad_ratio =
      clock.on_sync(0ull, 0ull, 0ull, kGptpRateRatioOne / 2u - 1u);
  CHECK(!bad_ratio.has_value());
  if (!bad_ratio.has_value()) {
    CHECK(bad_ratio.error() == TsError::bad_rate_ratio);
  }

  const auto loss = clock.on_sync_loss();
  CHECK(!loss.has_value());
  if (!loss.has_value()) {
    CHECK(loss.error() == TsError::sync_lost);
  }
  CHECK(!clock.synchronized());
  const auto after_loss = clock.corrected_time(1'000'000ull);
  CHECK(!after_loss.has_value());
  if (!after_loss.has_value()) {
    CHECK(after_loss.error() == TsError::sync_lost);
  }

  GptpClock grandmaster;
  CHECK(grandmaster.start_grandmaster().has_value());
  CHECK(grandmaster.grandmaster());
  const auto local = grandmaster.corrected_time(123'456ull);
  CHECK(local.has_value());
  if (local.has_value()) {
    CHECK(local.value() == 123'456ull);
  }

  // 8. UADP round-trip. The first message is 31 bytes: 23 header bytes and an
  // 8-byte payload. The version/flags byte is 0xF1, the ExtendedFlags1 byte is
  // 0x22, and the payload starts at offset 23.
  OpcUaUadpPublisher publisher{0x0000'00A5u, 7u, 3u};
  const std::array<u8, 8> payload{0xA0u, 0xA1u, 0xA2u, 0xA3u,
                                  0xA4u, 0xA5u, 0xA6u, 0xA7u};
  std::array<u8, 64> out{};
  const auto written =
      publisher.publish(payload, 0x0102'0304'0506'0708ull, out);
  CHECK(written.has_value());
  if (written.has_value()) {
    CHECK(written.value() == 31u);
    CHECK(out[0] == 0xF1u);
    CHECK(out[1] == 0x22u);
    CHECK(out[2] == 0xA5u);
    CHECK(out[3] == 0x00u);
    CHECK(out[6] == 0x08u);
    CHECK(out[13] == 0x01u);
    CHECK(out[14] == 0x07u);
    CHECK(out[18] == 0x00u);
    CHECK(out[20] == 0x01u);
    CHECK(out[21] == 0x03u);
    CHECK(out[23] == 0xA0u);
    CHECK(out[30] == 0xA7u);
    CHECK(publisher.next_sequence() == 1u);

    const auto decoded = OpcUaUadpPublisher::decode(
        std::span<const u8>{out.data(), written.value()});
    CHECK(decoded.has_value());
    if (decoded.has_value()) {
      CHECK(decoded.value().publisher_id == 0x0000'00A5u);
      CHECK(decoded.value().writer_group_id == 7u);
      CHECK(decoded.value().dataset_writer_id == 3u);
      CHECK(decoded.value().sequence_number == 0u);
      CHECK(decoded.value().timestamp == 0x0102'0304'0506'0708ull);
      CHECK(decoded.value().payload_size == 8u);
      CHECK(decoded.value().payload_view()[0] == 0xA0u);
      CHECK(decoded.value().payload_view()[7] == 0xA7u);
    }
  }

  // 9. The second message carries sequence 1, and the sequence check accepts
  // only the next value, including the 0xFFFF -> 0x0000 wrap.
  const auto second_written = publisher.publish(payload, 9'000ull, out);
  CHECK(second_written.has_value());
  if (second_written.has_value()) {
    const auto second_message = OpcUaUadpPublisher::decode(
        std::span<const u8>{out.data(), second_written.value()});
    CHECK(second_message.has_value());
    if (second_message.has_value()) {
      CHECK(second_message.value().sequence_number == 1u);
    }
    CHECK(out[18] == 0x01u);
  }
  CHECK(publisher.next_sequence() == 2u);
  CHECK(OpcUaUadpPublisher::check_sequence(0u, 1u).has_value());
  CHECK(OpcUaUadpPublisher::check_sequence(0xFFFFu, 0u).has_value());
  const auto gap = OpcUaUadpPublisher::check_sequence(0u, 2u);
  CHECK(!gap.has_value());
  if (!gap.has_value()) {
    CHECK(gap.error() == TsError::sequence_gap);
  }
  const auto repeat = OpcUaUadpPublisher::check_sequence(5u, 5u);
  CHECK(!repeat.has_value());
  if (!repeat.has_value()) {
    CHECK(repeat.error() == TsError::sequence_gap);
  }

  // 10. Bad version and bad length are distinct. A 22-byte input is one byte
  // short of the header; a version nibble of 2 is uadp_version; a publisher
  // type of 3 is a profile mismatch and is also uadp_version.
  std::array<u8, 22> truncated{};
  const auto short_message = OpcUaUadpPublisher::decode(truncated);
  CHECK(!short_message.has_value());
  if (!short_message.has_value()) {
    CHECK(short_message.error() == TsError::uadp_length);
  }

  std::array<u8, 31> bad_version{};
  for (usize i = 0u; i < bad_version.size(); ++i) {
    bad_version[i] = out[i];
  }
  bad_version[0] = 0xF2u;
  const auto wrong_version = OpcUaUadpPublisher::decode(bad_version);
  CHECK(!wrong_version.has_value());
  if (!wrong_version.has_value()) {
    CHECK(wrong_version.error() == TsError::uadp_version);
  }

  std::array<u8, 31> bad_publisher_type{};
  for (usize i = 0u; i < bad_publisher_type.size(); ++i) {
    bad_publisher_type[i] = out[i];
  }
  bad_publisher_type[1] = 0x23u;
  const auto wrong_profile = OpcUaUadpPublisher::decode(bad_publisher_type);
  CHECK(!wrong_profile.has_value());
  if (!wrong_profile.has_value()) {
    CHECK(wrong_profile.error() == TsError::uadp_version);
  }

  // 11. A failed encode or publish does not consume a sequence number. A
  // 30-byte output buffer cannot hold the 31-byte message, and a 257-byte
  // payload exceeds the fixed message limit.
  std::array<u8, 30> too_small{};
  const auto short_out = publisher.publish(payload, 10'000ull, too_small);
  CHECK(!short_out.has_value());
  if (!short_out.has_value()) {
    CHECK(short_out.error() == TsError::uadp_length);
  }
  CHECK(publisher.next_sequence() == 2u);

  std::array<u8, 257> oversized_payload{};
  const auto oversized = publisher.publish(oversized_payload, 11'000ull, out);
  CHECK(!oversized.has_value());
  if (!oversized.has_value()) {
    CHECK(oversized.error() == TsError::uadp_length);
  }
  CHECK(publisher.next_sequence() == 2u);

  UadpNetworkMessage oversized_message{};
  oversized_message.payload_size = 257u;
  const auto oversized_encode = publisher.encode(oversized_message, out);
  CHECK(!oversized_encode.has_value());
  if (!oversized_encode.has_value()) {
    CHECK(oversized_encode.error() == TsError::uadp_length);
  }

  // 12. Arithmetic identities used by the derivation: a 1522-byte frame at
  // 1 Gbit/s is 12.336 us, the 64-byte minimum fragment at 1 Gbit/s is 672 ns,
  // and the 20-byte wire overhead is preamble plus inter-frame gap.
  CHECK(TimeAwareShaper::guard_band(1522u, 1000u).value() == 12'336ull);
  CHECK(TimeAwareShaper::guard_band(64u, 1000u).value() == 672ull);
  CHECK(embedded::proto::tsn::kTsWireOverheadBytes == 20u);
  CHECK(kTsMaxFrameBytes - embedded::proto::tsn::kTsMinFrameBytes == 1458u);

  return embedded::test::finish("test_ch32");
}