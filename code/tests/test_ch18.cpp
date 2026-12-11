// Host test for Chapter 18. Each CHECK is the executable form of one clause of
// the chapter invariant: a baud-rate tuple is valid only while the accumulated
// drift stays inside the sample window, the DE/RE budget covers the first
// character, the framing machine rejects a bad stop bit, and a COBS frame
// round-trips through the worst-case expansion.

#include "serial/ch18_uart_rs485.hpp"

#include "test_support.hpp"

namespace {

using embedded::hal::serial::BaudRateSolution;
using embedded::hal::serial::Duplex;
using embedded::hal::serial::Parity;
using embedded::hal::serial::Rs485Transceiver;
using embedded::hal::serial::SerialConfig;
using embedded::hal::serial::SerialError;
using embedded::hal::serial::UartBaudRateCalculator;
using embedded::hal::serial::UartBaudRateConstraints;
using embedded::hal::serial::UartCobsFrame;
using embedded::hal::serial::UartCobsPayload;
using embedded::hal::serial::UartDriver;
using embedded::hal::serial::UartRxState;
using embedded::hal::serial::uart_cobs_decode;
using embedded::hal::serial::uart_cobs_encode;
using embedded::u32;
using embedded::u8;
using embedded::usize;

constexpr UartBaudRateConstraints make_constraints(
    u32 clock_hz, u32 baud_rate, u8 oversampling, u8 frame_bits,
    u32 relative_rate_ppm = 0u, embedded::u16 target_permille = 500u) {
  UartBaudRateConstraints constraints{};
  constraints.clock_hz = clock_hz;
  constraints.baud_rate = baud_rate;
  constraints.oversampling = oversampling;
  constraints.frame_bits = frame_bits;
  constraints.relative_rate_tolerance_ppm = relative_rate_ppm;
  constraints.target_sample_point_permille = target_permille;
  return constraints;
}

constexpr Rs485Transceiver make_transceiver(u32 baud_rate) {
  Rs485Transceiver transceiver{};
  transceiver.baud_rate = baud_rate;
  return transceiver;
}

// 16 MHz kernel clock, 115.2 kbit/s, 16x oversampling, 8N1 (10 bit times).
constexpr auto k16m =
    make_constraints(16'000'000u, 115'200u, 16u, 10u);
constexpr auto k16m_solution = UartBaudRateCalculator::solve(k16m);

// 8 MHz RC oscillator, Modbus 8E1 (11 bit times), sample at tick 9 of 16.
// The warm-case end-to-end difference is 4.836 percent. The 8 MHz node runs
// 0.644 percent fast from its prescaler and the 16 MHz node runs 0.080 percent
// slow; the two RC oscillators sit at opposite 2 percent corners, so the ratio
// is (1.006441 / 0.999200) * (1.02 / 0.98) = 1.048358.
constexpr auto k8m_warm =
    make_constraints(8'000'000u, 115'200u, 16u, 11u, 48'358u, 562u);
constexpr auto k8m_warm_solution = UartBaudRateCalculator::solve(k8m_warm);

// The two oscillators alone are 4 percent, inside the 4.142 percent phase
// budget; the end-to-end number also carries both prescaler errors.
constexpr auto k8m_oscillators_only =
    make_constraints(8'000'000u, 115'200u, 16u, 11u, 40'000u, 562u);
constexpr auto k8m_oscillators_only_solution =
    UartBaudRateCalculator::solve(k8m_oscillators_only);

// The same tuple at the exact phase budget, then one ppm beyond it.
constexpr auto k8m_at_limit =
    make_constraints(8'000'000u, 115'200u, 16u, 11u, 41'420u, 562u);
constexpr auto k8m_at_limit_solution = UartBaudRateCalculator::solve(k8m_at_limit);
constexpr auto k8m_over_limit =
    make_constraints(8'000'000u, 115'200u, 16u, 11u, 41'421u, 562u);
constexpr auto k8m_over_limit_solution =
    UartBaudRateCalculator::solve(k8m_over_limit);

// A second clock: 24 MHz cannot divide 115.2 kbit/s exactly, so the prescaler
// lands on 208 and the systematic error grows to 1,602 ppm.
constexpr auto k24m =
    make_constraints(24'000'000u, 115'200u, 16u, 10u);
constexpr auto k24m_solution = UartBaudRateCalculator::solve(k24m);

constexpr auto kImpossible =
    make_constraints(16'000'000u, 3'000'000u, 16u, 10u);
constexpr auto kImpossible_solution =
    UartBaudRateCalculator::solve(kImpossible);

constexpr auto kBadOversampling =
    make_constraints(16'000'000u, 115'200u, 3u, 10u);
constexpr auto kBadOversampling_solution =
    UartBaudRateCalculator::solve(kBadOversampling);

constexpr auto kNoSampleWindow = [] {
  auto constraints = make_constraints(16'000'000u, 115'200u, 16u, 10u);
  constraints.sample_point_min_permille = 510u;
  constraints.sample_point_max_permille = 520u;
  constraints.target_sample_point_permille = 515u;
  return constraints;
}();
constexpr auto kNoSampleWindow_solution =
    UartBaudRateCalculator::solve(kNoSampleWindow);

// One character is start, eight data bits LSB first, parity, stop. 0xA5 has
// four ones, so even parity sends 0 and odd parity sends 1.
constexpr u8 kFrameA5Even[11] = {0u, 1u, 0u, 1u, 0u, 0u, 1u, 0u, 1u, 0u, 1u};
constexpr u8 kFrameA5Odd[11] = {0u, 1u, 0u, 1u, 0u, 0u, 1u, 0u, 1u, 1u, 1u};
constexpr u8 kFrameA5BadParity[11] = {0u, 1u, 0u, 1u, 0u, 0u, 1u, 0u, 1u, 1u, 1u};
constexpr u8 kFrameA5BadStop[11] = {0u, 1u, 0u, 1u, 0u, 0u, 1u, 0u, 1u, 0u, 0u};

struct RxOutcome {
  u8 ready_count{0};
  bool errored{false};
  SerialError error{SerialError::none};
  u8 byte{0};
};

RxOutcome feed(UartDriver& driver, const u8* bits, usize count) {
  RxOutcome outcome{};
  for (usize i = 0u; i < count; ++i) {
    const auto result = driver.step(bits[i]);
    if (result.has_value()) {
      ++outcome.ready_count;
      outcome.byte = result.value();
    } else if (result.error() != SerialError::none) {
      outcome.errored = true;
      outcome.error = result.error();
    }
  }
  return outcome;
}

constexpr SerialConfig kEven8N1{16'000'000u, 115'200u, 16u, Parity::even,
                                Duplex::half};
constexpr SerialConfig kOdd8N1{16'000'000u, 115'200u, 16u, Parity::odd,
                               Duplex::half};

}  // namespace

int main() {
  // 1. The corrected 16 MHz tuple: prescaler 139 in sixteenths, 115,107 bit/s
  //    actual, sample at tick 8 of 16, and 52,631 ppm of phase margin.
  CHECK(k16m_solution.has_value());
  if (k16m_solution.has_value()) {
    const BaudRateSolution& solution = k16m_solution.value();
    CHECK(solution.prescaler == 139u);
    CHECK(solution.actual_baud_rate() == 115'107u);
    CHECK(solution.sample_point_permille == 500u);
    CHECK(solution.sample_margin_ppm() == 52'631u);
    CHECK(solution.rate_error_ppm() == 799u);
    CHECK(solution.tolerance_ppm == 52'631u);
    CHECK(solution.valid());
  }

  // 2. An impossible rate cannot produce a prescaler above the 1/16 floor.
  CHECK(!kImpossible_solution.has_value());
  CHECK(kImpossible_solution.error() == SerialError::invalid_baud);

  // 3. The oversampling ratio is part of the contract; 3x is outside 4..32.
  CHECK(!kBadOversampling_solution.has_value());
  CHECK(kBadOversampling_solution.error() == SerialError::invalid_baud);

  // 4. A sample-point window that no tick lands in is a framing rejection,
  //    not a baud-rate rejection: the rate is fine, the phase is not.
  CHECK(!kNoSampleWindow_solution.has_value());
  CHECK(kNoSampleWindow_solution.error() == SerialError::invalid_frame);

  // 5. The phase budget is inclusive at the limit and exclusive one ppm
  //    above it. The 4 percent of the two oscillators alone fits; the 4.836
  //    percent warm-case difference, which includes both prescaler errors,
  //    does not.
  CHECK(k8m_oscillators_only_solution.has_value());
  if (k8m_oscillators_only_solution.has_value()) {
    CHECK(k8m_oscillators_only_solution.value().tolerance_ppm == 41'420u);
  }
  CHECK(k8m_at_limit_solution.has_value());
  if (k8m_at_limit_solution.has_value()) {
    const BaudRateSolution& solution = k8m_at_limit_solution.value();
    CHECK(solution.prescaler == 69u);
    CHECK(solution.sample_tick == 9u);
    CHECK(solution.sample_point_permille == 562u);
    CHECK(solution.sample_margin_ppm() == 41'420u);
    CHECK(solution.rate_error_ppm() == 6'441u);
    CHECK(solution.tolerance_ppm == 41'420u);
    CHECK(solution.valid());
  }
  CHECK(!k8m_over_limit_solution.has_value());
  CHECK(k8m_over_limit_solution.error() == SerialError::clock_drift);
  CHECK(!k8m_warm_solution.has_value());
  CHECK(k8m_warm_solution.error() == SerialError::clock_drift);

  // 6. A second clock changes the prescaler and the systematic error, but the
  //    tuple remains valid: 24 MHz gives 208 sixteenths and 1,602 ppm.
  CHECK(k24m_solution.has_value());
  if (k24m_solution.has_value()) {
    const BaudRateSolution& solution = k24m_solution.value();
    CHECK(solution.prescaler == 208u);
    CHECK(solution.actual_baud_rate() == 115'384u);
    CHECK(solution.sample_point_permille == 500u);
    CHECK(solution.rate_error_ppm() == 1'602u);
    CHECK(solution.tolerance_ppm == 52'631u);
    CHECK(solution.valid());
  }

  // 7. RS-485 turnaround at 115.2 kbit/s: one 8,681 ns bit for DE, one for
  //    RE, plus the 3,000 ns firmware guard. One nanosecond short is a
  //    rejection.
  constexpr Rs485Transceiver kRs485 = make_transceiver(115'200u);
  CHECK(kRs485.bit_time_ns() == 8'681u);
  CHECK(kRs485.driver_enable_time() == 8'681u);
  CHECK(kRs485.receiver_enable_time() == 8'681u);
  CHECK(kRs485.turnaround_time() == 20'362u);
  CHECK(kRs485.turnaround_ok(20'362u));
  CHECK(!kRs485.turnaround_ok(20'361u));

  // 8. The framing machine recovers 0xA5 from an 8N1 frame in even and odd
  //    parity, and only announces the byte at the stop-bit sample.
  UartDriver even_rx{kEven8N1};
  CHECK(even_rx.rx_state() == UartRxState::idle);
  const RxOutcome even = feed(even_rx, kFrameA5Even, 11u);
  CHECK(!even.errored);
  CHECK(even.ready_count == 1u);
  CHECK(even.byte == 0xA5u);
  CHECK(even_rx.rx_state() == UartRxState::idle);

  UartDriver odd_rx{kOdd8N1};
  const RxOutcome odd = feed(odd_rx, kFrameA5Odd, 11u);
  CHECK(!odd.errored);
  CHECK(odd.ready_count == 1u);
  CHECK(odd.byte == 0xA5u);

  // 9. A wrong parity bit faults at the parity sample; the machine stays in
  //    fault until the line returns to idle, then it can start again.
  UartDriver parity_rx{kEven8N1};
  const RxOutcome bad_parity = feed(parity_rx, kFrameA5BadParity, 10u);
  CHECK(bad_parity.ready_count == 0u);
  CHECK(bad_parity.errored);
  CHECK(bad_parity.error == SerialError::parity);
  CHECK(parity_rx.rx_state() == UartRxState::fault);
  const auto parity_recover = parity_rx.step(1u);
  CHECK(!parity_recover.has_value());
  CHECK(parity_rx.rx_state() == UartRxState::idle);

  // 10. A framing error is a stop bit sampled low. It is a different error
  //     value from a parity error because the fix is different.
  UartDriver framing_rx{kEven8N1};
  const RxOutcome bad_stop = feed(framing_rx, kFrameA5BadStop, 11u);
  CHECK(bad_stop.ready_count == 0u);
  CHECK(bad_stop.errored);
  CHECK(bad_stop.error == SerialError::framing);
  CHECK(framing_rx.rx_state() == UartRxState::fault);

  // 11. The silent failure the chapter is about: if the D7 sample slips one
  //     bit into the parity cell, 0xA5 (four ones, even parity 0) becomes
  //     0x25. The parity sample then lands in the stop bit, which is high and
  //     agrees with the recomputed parity, so no error is reported at all.
  constexpr u8 kFrameA5Slipped[11] = {0u, 1u, 0u, 1u, 0u, 0u,
                                      1u, 0u, 0u, 1u, 1u};
  UartDriver slipped_rx{kEven8N1};
  const RxOutcome slipped = feed(slipped_rx, kFrameA5Slipped, 11u);
  CHECK(!slipped.errored);
  CHECK(slipped.ready_count == 1u);
  CHECK(slipped.byte == 0x25u);
  CHECK(slipped_rx.rx_state() == UartRxState::idle);

  // 12. COBS round-trip with embedded zeroes. Each code byte is the distance
  //     to the next zero plus one, and the encoded frame contains no zero.
  UartCobsPayload payload{};
  payload[0] = 0x11u;
  payload[1] = 0x00u;
  payload[2] = 0x22u;
  payload[3] = 0x00u;
  payload[4] = 0x00u;
  payload[5] = 0x33u;
  UartCobsFrame frame{};
  const auto encoded = uart_cobs_encode(payload, 6u, frame);
  CHECK(encoded.has_value());
  CHECK(encoded.value() == 7u);
  CHECK(frame[0] == 2u);
  CHECK(frame[1] == 0x11u);
  CHECK(frame[2] == 2u);
  CHECK(frame[5] == 2u);
  CHECK(frame[6] == 0x33u);
  UartCobsPayload decoded{};
  const auto round_trip = uart_cobs_decode(frame, encoded.value(), decoded);
  CHECK(round_trip.has_value());
  CHECK(round_trip.value() == 6u);
  CHECK(decoded[0] == 0x11u);
  CHECK(decoded[1] == 0x00u);
  CHECK(decoded[2] == 0x22u);
  CHECK(decoded[3] == 0x00u);
  CHECK(decoded[4] == 0x00u);
  CHECK(decoded[5] == 0x33u);

  // 13. Worst-case expansion: 256 nonzero bytes become 258 bytes (two 0xFF
  //     code bytes and no zero separator between the two blocks).
  UartCobsPayload worst{};
  for (usize i = 0u; i < worst.size(); ++i) {
    worst[i] = 0xAAu;
  }
  UartCobsFrame worst_frame{};
  const auto worst_encoded = uart_cobs_encode(worst, worst.size(), worst_frame);
  CHECK(worst_encoded.has_value());
  CHECK(worst_encoded.value() == 258u);
  CHECK(worst_frame[0] == 0xFFu);
  CHECK(worst_frame[255] == 3u);
  UartCobsPayload worst_decoded{};
  const auto worst_round_trip =
      uart_cobs_decode(worst_frame, worst_encoded.value(), worst_decoded);
  CHECK(worst_round_trip.has_value());
  CHECK(worst_round_trip.value() == 256u);
  CHECK(worst_decoded == worst);

  // 14. A payload that ends exactly on a 254-byte block boundary emits no
  //     empty trailing block: 254 bytes become 255, not 256.
  UartCobsPayload full_block{};
  for (usize i = 0u; i < 254u; ++i) {
    full_block[i] = 0x5Au;
  }
  UartCobsFrame block_frame{};
  const auto block_encoded = uart_cobs_encode(full_block, 254u, block_frame);
  CHECK(block_encoded.has_value());
  CHECK(block_encoded.value() == 255u);
  CHECK(block_frame[0] == 0xFFu);
  UartCobsPayload block_decoded{};
  const auto block_round_trip =
      uart_cobs_decode(block_frame, block_encoded.value(), block_decoded);
  CHECK(block_round_trip.has_value());
  CHECK(block_round_trip.value() == 254u);
  CHECK(block_decoded == full_block);

  // 15. A zero code byte and a truncated block are both framing errors; an
  //     encoder input beyond the fixed capacity is rejected before a write.
  UartCobsFrame malformed{};
  malformed[0] = 0u;
  UartCobsPayload scratch{};
  const auto zero_code = uart_cobs_decode(malformed, 1u, scratch);
  CHECK(!zero_code.has_value());
  CHECK(zero_code.error() == SerialError::framing);

  malformed[0] = 5u;
  malformed[1] = 1u;
  malformed[2] = 2u;
  const auto truncated = uart_cobs_decode(malformed, 3u, scratch);
  CHECK(!truncated.has_value());
  CHECK(truncated.error() == SerialError::framing);

  const auto oversized = uart_cobs_encode(payload, 257u, frame);
  CHECK(!oversized.has_value());
  CHECK(oversized.error() == SerialError::invalid_frame);

  return embedded::test::finish("test_ch18");
}