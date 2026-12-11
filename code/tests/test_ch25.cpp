#include "fieldbus/ch25_hart.hpp"

#include "test_support.hpp"

#include <array>
#include <span>

namespace {

using embedded::i8;
using embedded::proto::fieldbus::Bell202Fsk;
using embedded::proto::fieldbus::FieldbusError;
using embedded::proto::fieldbus::HartBurstMode;
using embedded::proto::fieldbus::HartBurstState;
using embedded::proto::fieldbus::HartCommandClass;
using embedded::proto::fieldbus::HartFrame;
using embedded::proto::fieldbus::HartLoopBudget;
using embedded::proto::fieldbus::HartModem;
using embedded::proto::fieldbus::hart_command_class;
using embedded::proto::fieldbus::hart_delimiter;
using embedded::proto::fieldbus::hart_delimiter_valid;
using embedded::proto::fieldbus::kHartCharacterTimeUs;
using embedded::proto::fieldbus::kHartMaxFrameBytes;
using embedded::u32;
using embedded::u8;
using embedded::usize;

// A short-address request with an eight-byte preamble, polling address 3, and
// universal command 0. The checksum of 02 03 00 00 is 01.
constexpr HartFrame make_short_frame() {
  HartFrame frame{};
  frame.preamble_count = static_cast<u8>(8u);
  frame.delimiter = hart_delimiter(false, false, false);
  frame.address = 3u;
  frame.command = 0u;
  frame.byte_count = 0u;
  return frame;
}

// A long-address response with two data bytes. The 38-bit identity is
// 0x123456789, the primary-master flag is set, and the burst flag is clear.
constexpr HartFrame make_long_frame() {
  HartFrame frame{};
  frame.preamble_count = static_cast<u8>(8u);
  frame.delimiter = hart_delimiter(true, true, false);
  frame.address = 0x123456789ull;
  frame.primary_master = true;
  frame.command = 1u;
  frame.byte_count = static_cast<u8>(2u);
  frame.data[0] = static_cast<u8>(0x11u);
  frame.data[1] = static_cast<u8>(0x22u);
  return frame;
}

}  // namespace

int main() {
  // The delimiter table: bit 7 selects the long address, bits 2:0 select the
  // frame type, and bits 6:3 must be zero for the asynchronous physical layer.
  CHECK(hart_delimiter(false, false, false) == static_cast<u8>(0x02u));
  CHECK(hart_delimiter(true, false, false) == static_cast<u8>(0x82u));
  CHECK(hart_delimiter(false, true, false) == static_cast<u8>(0x06u));
  CHECK(hart_delimiter(true, true, false) == static_cast<u8>(0x86u));
  CHECK(hart_delimiter(false, false, true) == static_cast<u8>(0x01u));
  CHECK(hart_delimiter(true, false, true) == static_cast<u8>(0x81u));
  CHECK(hart_delimiter_valid(static_cast<u8>(0x82u)));
  CHECK(hart_delimiter_valid(static_cast<u8>(0x01u)));
  CHECK(!hart_delimiter_valid(static_cast<u8>(0x00u)));
  CHECK(!hart_delimiter_valid(static_cast<u8>(0x0Au)));

  // The command classification used by the device descriptor. Commands 31 and
  // 127 are reserved; 38 and 48 are universal additions in HART 6/7.
  CHECK(hart_command_class(0u) == HartCommandClass::universal);
  CHECK(hart_command_class(30u) == HartCommandClass::universal);
  CHECK(hart_command_class(31u) == HartCommandClass::reserved);
  CHECK(hart_command_class(32u) == HartCommandClass::common_practice);
  CHECK(hart_command_class(38u) == HartCommandClass::universal);
  CHECK(hart_command_class(48u) == HartCommandClass::universal);
  CHECK(hart_command_class(126u) == HartCommandClass::common_practice);
  CHECK(hart_command_class(127u) == HartCommandClass::reserved);
  CHECK(hart_command_class(128u) == HartCommandClass::device_specific);

  // The 24 V / 250 ohm loop. The largest admissible loop resistance is
  // (24 V - 12 V) / 22 mA = 545.454 ohm; at 250 ohm the transmitter sees
  // 18.5 V, leaving 6.5 V above its 12 V minimum.
  constexpr HartLoopBudget loop{24000u, 12000u, 22000u};
  constexpr auto maximum = loop.max_loop_milliohm();
  CHECK(maximum.has_value());
  CHECK(maximum.value() == 545'454u);
  constexpr auto margin = loop.margin_mv(250'000u, 22'000u);
  CHECK(margin.has_value());
  CHECK(margin.value() == 6'500u);
  constexpr HartLoopBudget impossible{12000u, 12000u, 22000u};
  CHECK(!impossible.max_loop_milliohm().has_value());
  constexpr HartLoopBudget overloaded{24000u, 12000u, 22000u};
  constexpr auto collapsed = overloaded.margin_mv(2'000'000u, 22'000u);
  CHECK(!collapsed.has_value());
  CHECK(collapsed.error() == FieldbusError::bad_length);

  // A short frame: eight preamble bytes, delimiter 02, address 03, command 00,
  // byte count 00, checksum 01. The XOR covers delimiter through data.
  constexpr HartFrame short_frame = make_short_frame();
  CHECK(short_frame.wire_bytes() == static_cast<usize>(13u));
  CHECK(short_frame.wire_bytes() <= kHartMaxFrameBytes);

  std::array<u8, 64> short_buffer{};
  const auto short_encoded = HartModem::encode(
      short_frame, std::span<u8>{short_buffer.data(), short_buffer.size()});
  CHECK(short_encoded.has_value());
  CHECK(short_encoded.value() == static_cast<usize>(13u));
  CHECK(short_buffer[7] == static_cast<u8>(0xFFu));
  CHECK(short_buffer[8] == static_cast<u8>(0x02u));
  CHECK(short_buffer[9] == static_cast<u8>(0x03u));
  CHECK(short_buffer[12] == static_cast<u8>(0x01u));

  const auto short_parsed = HartModem::parse(std::span<const u8>{
      short_buffer.data(), short_encoded.value()});
  CHECK(short_parsed.has_value());
  if (short_parsed.has_value()) {
    const HartFrame& frame = short_parsed.value();
    CHECK(frame.preamble_count == static_cast<u8>(8u));
    CHECK(frame.delimiter == static_cast<u8>(0x02u));
    CHECK(!frame.long_address());
    CHECK(!frame.slave_to_master());
    CHECK(frame.address == 3u);
    CHECK(frame.command == 0u);
    CHECK(frame.byte_count == 0u);
    CHECK(frame.checksum == static_cast<u8>(0x01u));
    CHECK(frame.checksum ==
          HartModem::checksum(std::span<const u8>{short_buffer.data(), 12u}));
  }

  // A long frame: the 38-bit address, the primary-master and burst flags, and
  // a two-byte payload survive the encode/parse round trip.
  constexpr HartFrame long_frame = make_long_frame();
  CHECK(long_frame.long_address());
  CHECK(long_frame.wire_bytes() == static_cast<usize>(19u));

  std::array<u8, 64> long_buffer{};
  const auto long_encoded = HartModem::encode(
      long_frame, std::span<u8>{long_buffer.data(), long_buffer.size()});
  CHECK(long_encoded.has_value());
  CHECK(long_encoded.value() == static_cast<usize>(19u));
  CHECK(long_buffer[8] == static_cast<u8>(0x86u));

  const auto long_parsed = HartModem::parse(std::span<const u8>{
      long_buffer.data(), long_encoded.value()});
  CHECK(long_parsed.has_value());
  if (long_parsed.has_value()) {
    const HartFrame& frame = long_parsed.value();
    CHECK(frame.long_address());
    CHECK(frame.slave_to_master());
    CHECK(frame.primary_master);
    CHECK(!frame.burst_mode);
    CHECK(frame.address == 0x123456789ull);
    CHECK(frame.command == 1u);
    CHECK(frame.byte_count == static_cast<u8>(2u));
    CHECK(frame.data[0] == static_cast<u8>(0x11u));
    CHECK(frame.data[1] == static_cast<u8>(0x22u));
  }

  // A flipped checksum byte is rejected after the address and length pass.
  std::array<u8, 64> damaged = short_buffer;
  damaged[12] = static_cast<u8>(damaged[12] ^ 0x01u);
  const auto bad_checksum = HartModem::parse(
      std::span<const u8>{damaged.data(), short_encoded.value()});
  CHECK(!bad_checksum.has_value());
  CHECK(bad_checksum.error() == FieldbusError::bad_checksum);

  // The short address is the six-bit HART 6/7 polling address. Address 19 is
  // valid even though HART 5 would have left bits 5:4 at zero, so the same
  // parser reads both generations; an address above 63 is rejected on encode.
  damaged = short_buffer;
  damaged[9] = static_cast<u8>(0x13u);
  damaged[12] = HartModem::checksum(
      std::span<const u8>{damaged.data() + 8u, 4u});
  const auto six_bit_address = HartModem::parse(
      std::span<const u8>{damaged.data(), short_encoded.value()});
  CHECK(six_bit_address.has_value());
  if (six_bit_address.has_value()) {
    CHECK(six_bit_address.value().address == 19u);
  }

  HartFrame out_of_range = make_short_frame();
  out_of_range.address = 64u;
  std::array<u8, 64> out_of_range_buffer{};
  const auto bad_address = HartModem::encode(
      out_of_range, std::span<u8>{out_of_range_buffer.data(),
                                  out_of_range_buffer.size()});
  CHECK(!bad_address.has_value());
  CHECK(bad_address.error() == FieldbusError::bad_address);

  // A delimiter with the frame-type bits set to 011 is not a HART code.
  damaged = short_buffer;
  damaged[8] = static_cast<u8>(0x03u);
  const auto bad_delimiter = HartModem::parse(
      std::span<const u8>{damaged.data(), short_encoded.value()});
  CHECK(!bad_delimiter.has_value());
  CHECK(bad_delimiter.error() == FieldbusError::bad_delimiter);

  // Four preamble bytes are below the five-byte minimum.
  const auto short_preamble = HartModem::parse(
      std::span<const u8>{short_buffer.data() + 4u, 9u});
  CHECK(!short_preamble.has_value());
  CHECK(short_preamble.error() == FieldbusError::preamble_short);

  // A byte count above the fixed buffer, and a frame cut one byte short, are
  // both length errors rather than checksum errors.
  damaged = short_buffer;
  damaged[11] = static_cast<u8>(33u);
  const auto too_long = HartModem::parse(
      std::span<const u8>{damaged.data(), short_encoded.value()});
  CHECK(!too_long.has_value());
  CHECK(too_long.error() == FieldbusError::bad_length);

  const auto truncated = HartModem::parse(std::span<const u8>{
      short_buffer.data(), short_encoded.value() - 1u});
  CHECK(!truncated.has_value());
  CHECK(truncated.error() == FieldbusError::bad_length);

  // Bell 202: 1200 bit/s and eight samples per bit give 9600 sample/s; the
  // mark tone is exactly one cycle per bit and the space tone 1.833 cycles.
  CHECK(kHartCharacterTimeUs == 9167u);
  CHECK(Bell202Fsk<8>::kSampleRateHz == 9600u);
  CHECK(Bell202Fsk<16>::kSampleRateHz == 19'200u);
  CHECK(Bell202Fsk<8>::kMarkCyclesPerBitMilli == 1000u);
  CHECK(Bell202Fsk<8>::kSpaceCyclesPerBitMilli == 1833u);

  constexpr std::array<u8, 5> payload{
      static_cast<u8>(0xA5u), static_cast<u8>(0x3Cu), static_cast<u8>(0x00u),
      static_cast<u8>(0xFFu), static_cast<u8>(0x42u)};

  std::array<i8, 5u * 64u> samples8{};
  const auto encoded8 = Bell202Fsk<8>::encode(payload,
      std::span<i8>{samples8.data(), samples8.size()});
  CHECK(encoded8.has_value());
  CHECK(encoded8.value() == samples8.size());

  std::array<u8, 5> decoded8{};
  const auto decoded8_result = Bell202Fsk<8>::decode(samples8,
      std::span<u8>{decoded8.data(), decoded8.size()});
  CHECK(decoded8_result.has_value());
  CHECK(decoded8_result.value() == payload.size());
  for (usize i = 0u; i < payload.size(); ++i) {
    CHECK(decoded8[i] == payload[i]);
  }

  // The second sampling rate: sixteen samples per bit at 19200 sample/s. The
  // same bytes must survive the wider window and the eleven-step space phase.
  std::array<i8, 5u * 128u> samples16{};
  const auto encoded16 = Bell202Fsk<16>::encode(payload,
      std::span<i8>{samples16.data(), samples16.size()});
  CHECK(encoded16.has_value());
  CHECK(encoded16.value() == samples16.size());

  std::array<u8, 5> decoded16{};
  const auto decoded16_result = Bell202Fsk<16>::decode(samples16,
      std::span<u8>{decoded16.data(), decoded16.size()});
  CHECK(decoded16_result.has_value());
  CHECK(decoded16_result.value() == payload.size());
  for (usize i = 0u; i < payload.size(); ++i) {
    CHECK(decoded16[i] == payload[i]);
  }

  // Every byte value must survive both sample rates. A single-byte frame is
  // enough because the correlator decision is independent of phase and of the
  // previous byte; the two-byte test below pins continuity separately.
  for (u32 value = 0u; value < 256u; ++value) {
    const u8 byte = static_cast<u8>(value);
    const std::array<u8, 1> one{byte};

    std::array<i8, 64> one8{};
    const auto one8_encoded = Bell202Fsk<8>::encode(one,
        std::span<i8>{one8.data(), one8.size()});
    CHECK(one8_encoded.has_value());
    std::array<u8, 1> one8_out{};
    const auto one8_decoded = Bell202Fsk<8>::decode(one8,
        std::span<u8>{one8_out.data(), one8_out.size()});
    CHECK(one8_decoded.has_value());
    CHECK(one8_out[0] == byte);

    std::array<i8, 128> one16{};
    const auto one16_encoded = Bell202Fsk<16>::encode(one,
        std::span<i8>{one16.data(), one16.size()});
    CHECK(one16_encoded.has_value());
    std::array<u8, 1> one16_out{};
    const auto one16_decoded = Bell202Fsk<16>::decode(one16,
        std::span<u8>{one16_out.data(), one16_out.size()});
    CHECK(one16_decoded.has_value());
    CHECK(one16_out[0] == byte);
  }

  // Phase continuity across the byte boundary. Eight space bits advance the
  // accumulator by 8 * (22 * 8 mod 96) = 64 steps, so the first mark sample is
  // low; a modulator that reset the phase at the byte boundary would start the
  // mark bit at phase zero and produce a high sample instead.
  constexpr std::array<u8, 2> transition{
      static_cast<u8>(0x00u), static_cast<u8>(0xFFu)};
  std::array<i8, 2u * 64u> transition_samples{};
  const auto transition_encoded = Bell202Fsk<8>::encode(transition,
      std::span<i8>{transition_samples.data(), transition_samples.size()});
  CHECK(transition_encoded.has_value());
  CHECK(transition_encoded.value() == transition_samples.size());
  CHECK(transition_samples[64] == static_cast<i8>(-1));
  CHECK(transition_samples[65] == static_cast<i8>(-1));
  CHECK(transition_samples[67] == static_cast<i8>(1));

  std::array<u8, 2> transition_decoded{};
  const auto transition_decoded_result = Bell202Fsk<8>::decode(
      transition_samples, std::span<u8>{transition_decoded.data(),
                                         transition_decoded.size()});
  CHECK(transition_decoded_result.has_value());
  CHECK(transition_decoded[0] == transition[0]);
  CHECK(transition_decoded[1] == transition[1]);

  // An all-mark byte is a 1200 Hz square wave: four high samples and four low
  // samples per bit, repeated for all eight bits.
  constexpr std::array<u8, 1> mark_byte{static_cast<u8>(0xFFu)};
  std::array<i8, 64> mark_samples{};
  const auto mark_encoded = Bell202Fsk<8>::encode(mark_byte,
      std::span<i8>{mark_samples.data(), mark_samples.size()});
  CHECK(mark_encoded.has_value());
  for (usize bit = 0u; bit < 8u; ++bit) {
    const usize base = bit * 8u;
    for (usize n = 0u; n < 4u; ++n) {
      CHECK(mark_samples[base + n] == static_cast<i8>(1));
    }
    for (usize n = 4u; n < 8u; ++n) {
      CHECK(mark_samples[base + n] == static_cast<i8>(-1));
    }
  }

  // Silence carries no tone energy, so the correlator refuses to invent bits.
  std::array<i8, 64> silence{};
  std::array<u8, 1> silence_out{};
  const auto silence_decoded = Bell202Fsk<8>::decode(silence,
      std::span<u8>{silence_out.data(), silence_out.size()});
  CHECK(!silence_decoded.has_value());
  CHECK(silence_decoded.error() == FieldbusError::tone_invalid);

  // A partial bit window and a too-small output buffer are length errors.
  std::array<i8, 10> partial{};
  const auto partial_decoded = Bell202Fsk<8>::decode(partial,
      std::span<u8>{silence_out.data(), silence_out.size()});
  CHECK(!partial_decoded.has_value());
  CHECK(partial_decoded.error() == FieldbusError::bad_length);

  const auto too_small = Bell202Fsk<8>::encode(payload,
      std::span<i8>{mark_samples.data(), mark_samples.size()});
  CHECK(!too_small.has_value());
  CHECK(too_small.error() == FieldbusError::bad_length);

  // Burst mode: the transition occurs at the period boundary, not before it,
  // and one microsecond later the frame is still on the wire. The second
  // transmission completes after two repetitions.
  HartBurstMode burst{1'000'000u, 100'000u, static_cast<u8>(2u)};
  CHECK(burst.state() == HartBurstState::idle);
  const auto started = burst.start(0u);
  CHECK(started.has_value());
  CHECK(started.value() == HartBurstState::waiting);

  const auto before = burst.step(999'999u);
  CHECK(before.has_value());
  CHECK(before.value() == HartBurstState::waiting);
  const auto boundary = burst.step(1'000'000u);
  CHECK(boundary.has_value());
  CHECK(boundary.value() == HartBurstState::transmitting);
  const auto just_past = burst.step(1'000'001u);
  CHECK(just_past.has_value());
  CHECK(just_past.value() == HartBurstState::transmitting);
  CHECK(burst.next_due_us() == 1'000'000ull);

  const auto first_end = burst.step(1'100'000u);
  CHECK(first_end.has_value());
  CHECK(first_end.value() == HartBurstState::waiting);
  CHECK(burst.sent() == static_cast<u8>(1u));

  const auto second_start = burst.step(2'000'000u);
  CHECK(second_start.has_value());
  CHECK(second_start.value() == HartBurstState::transmitting);
  const auto second_end = burst.step(2'100'000u);
  CHECK(second_end.has_value());
  CHECK(second_end.value() == HartBurstState::complete);
  CHECK(burst.sent() == static_cast<u8>(2u));

  const auto after_complete = burst.step(9'000'000u);
  CHECK(after_complete.has_value());
  CHECK(after_complete.value() == HartBurstState::complete);

  // A frame that starts after the transmit window has closed is a timeout,
  // and the schedule skips to the next period instead of firing late.
  HartBurstMode late{1'000'000u, 100'000u, static_cast<u8>(2u)};
  CHECK(late.start(0u).has_value());
  const auto missed = late.step(1'200'000u);
  CHECK(!missed.has_value());
  CHECK(missed.error() == FieldbusError::timeout);
  CHECK(late.state() == HartBurstState::waiting);
  CHECK(late.next_due_us() == 2'000'000ull);

  const auto resumed = late.step(2'000'000u);
  CHECK(resumed.has_value());
  CHECK(resumed.value() == HartBurstState::transmitting);

  // A zero period, a zero frame duration, or a frame longer than the period is
  // not a usable schedule.
  HartBurstMode unconfigured{0u, 0u, static_cast<u8>(1u)};
  CHECK(!unconfigured.configured());
  const auto refused = unconfigured.step(0u);
  CHECK(!refused.has_value());
  CHECK(refused.error() == FieldbusError::bad_length);

  return embedded::test::finish("test_ch25");
}