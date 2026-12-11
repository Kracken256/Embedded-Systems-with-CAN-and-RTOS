#include "eth/ch28_mac_ptp.hpp"

#include "test_support.hpp"

namespace {

using embedded::hal::eth::DescriptorRing;
using embedded::hal::eth::EthDmaDescriptor;
using embedded::hal::eth::EthFrame;
using embedded::hal::eth::EthLatencyBudget;
using embedded::hal::eth::EthMacDma;
using embedded::hal::eth::EthMacError;
using embedded::hal::eth::EthMacState;
using embedded::hal::eth::PhyMode;
using embedded::hal::eth::PhyModeTiming;
using embedded::hal::eth::PtpClock;
using embedded::hal::eth::PtpPiServo;
using embedded::i64;
using embedded::u16;
using embedded::u32;
using embedded::u64;

constexpr u32 kTenMegabit = 10'000'000u;
constexpr u32 kHundredMegabit = 100'000'000u;
constexpr u32 kGigabit = 1'000'000'000u;

[[nodiscard]] EthFrame make_frame(u16 length, embedded::u8 value) {
  EthFrame frame{};
  frame.length = length;
  frame.fill_payload(value);
  return frame;
}

[[nodiscard]] constexpr i64 magnitude(i64 value) noexcept {
  return (value < 0) ? -value : value;
}

}  // namespace

int main() {
  // -----------------------------------------------------------------------
  //  PHY bus clock derivation
  // -----------------------------------------------------------------------
  constexpr auto mii = embedded::hal::eth::phy_mode_timing(PhyMode::mii,
                                                           kHundredMegabit);
  static_assert(mii.has_value());
  CHECK(mii.value().clock_hz == 25'000'000u);
  CHECK(mii.value().data_bits == 4u);
  CHECK(mii.value().edges_per_clock == 1u);
  CHECK(mii.value().bits_per_clock() == 4u);
  CHECK(mii.value().valid());

  constexpr auto rmii = embedded::hal::eth::phy_mode_timing(PhyMode::rmii,
                                                            kHundredMegabit);
  static_assert(rmii.has_value());
  CHECK(rmii.value().clock_hz == 50'000'000u);
  CHECK(rmii.value().bits_per_clock() == 2u);
  CHECK(rmii.value().valid());

  constexpr auto rgmii = embedded::hal::eth::phy_mode_timing(PhyMode::rgmii,
                                                             kGigabit);
  static_assert(rgmii.has_value());
  CHECK(rgmii.value().clock_hz == 125'000'000u);
  CHECK(rgmii.value().bits_per_clock() == 8u);
  CHECK(rgmii.value().edges_per_clock == 2u);
  CHECK(rgmii.value().valid());

  // RGMII at 100 Mbit/s is single-edge: 4 bits per 25 MHz clock.
  constexpr auto rgmii_100 = embedded::hal::eth::phy_mode_timing(
      PhyMode::rgmii, kHundredMegabit);
  static_assert(rgmii_100.has_value());
  CHECK(rgmii_100.value().clock_hz == 25'000'000u);
  CHECK(rgmii_100.value().edges_per_clock == 1u);
  CHECK(rgmii_100.value().valid());

  constexpr auto mii_gigabit = embedded::hal::eth::phy_mode_timing(
      PhyMode::mii, kGigabit);
  CHECK(!mii_gigabit.has_value());
  if (!mii_gigabit.has_value()) {
    CHECK(mii_gigabit.error() == EthMacError::unsupported_rate);
  }

  constexpr auto pam3 = embedded::hal::eth::phy_mode_timing(PhyMode::pam3,
                                                            kGigabit);
  CHECK(!pam3.has_value());
  if (!pam3.has_value()) {
    CHECK(pam3.error() == EthMacError::unsupported_mode);
  }

  constexpr auto zero_rate = embedded::hal::eth::phy_mode_timing(PhyMode::mii,
                                                                 0u);
  CHECK(!zero_rate.has_value());
  if (!zero_rate.has_value()) {
    CHECK(zero_rate.error() == EthMacError::invalid_rate);
  }

  // A ten-megabit MII port still uses a 2.5 MHz clock with four data bits.
  constexpr auto mii_ten = embedded::hal::eth::phy_mode_timing(PhyMode::mii,
                                                               kTenMegabit);
  static_assert(mii_ten.has_value());
  CHECK(mii_ten.value().clock_hz == 2'500'000u);

  // -----------------------------------------------------------------------
  //  Minimum frame time and latency
  // -----------------------------------------------------------------------
  // 84 byte times at 100 Mbit/s: 6.72 us; at 1 Gbit/s: 672 ns.
  CHECK(embedded::hal::eth::eth_min_frame_time_ps(kHundredMegabit) ==
        6'720'000ull);
  CHECK(embedded::hal::eth::eth_min_frame_time_ps(kGigabit) == 672'000ull);
  CHECK(embedded::hal::eth::eth_frame_time_ps(1518u, kHundredMegabit) ==
        123'040'000ull);
  CHECK(embedded::hal::eth::eth_frame_time_ps(64u, kGigabit) == 672'000ull);
  CHECK(embedded::hal::eth::eth_frame_time_ps(64u, 0u) == 0ull);

  constexpr EthLatencyBudget budget{120u, 150u, 800u};
  constexpr u64 store_64_100 = budget.store_and_forward_ns(64u,
                                                           kHundredMegabit);
  static_assert(store_64_100 == 6'830ull);
  constexpr u64 cut_64_100 = budget.cut_through_ns(64u, kHundredMegabit);
  static_assert(cut_64_100 == 6'830ull);
  // A 64-byte lookahead waits for the whole minimum frame, so cut-through and
  // store-and-forward have the same latency. A short lookahead is cheaper.
  CHECK(store_64_100 == cut_64_100);
  CHECK(budget.cut_through_ns(6u, kHundredMegabit) == 2'190ull);
  CHECK(budget.store_and_forward_ns(1518u, kGigabit) == 13'278ull);
  CHECK(budget.cut_through_ns(64u, kGigabit) == 1'646ull);

  // -----------------------------------------------------------------------
  //  Descriptor ring: ownership, order, and exact capacity
  // -----------------------------------------------------------------------
  DescriptorRing<4> ring{};
  CHECK(ring.empty());
  CHECK(!ring.full());
  CHECK(ring.capacity() == 4u);
  CHECK(ring.size() == 0u);

  const auto p0 = ring.produce(0x1000u, 64u);
  const auto p1 = ring.produce(0x1100u, 128u);
  const auto p2 = ring.produce(0x1200u, 256u);
  const auto p3 = ring.produce(0x1300u, 512u);
  CHECK(p0.has_value() && p0.value() == 0u);
  CHECK(p1.has_value() && p1.value() == 1u);
  CHECK(p2.has_value() && p2.value() == 2u);
  CHECK(p3.has_value() && p3.value() == 3u);
  CHECK(ring.size() == 4u);
  CHECK(ring.full());
  CHECK(!ring.empty());
  CHECK(ring.descriptor(0).owner ==
        embedded::hal::eth::EthDescriptorOwner::dma);
  CHECK(ring.descriptor(0).length == 64u);
  CHECK(ring.descriptor(0).buffer_address == 0x1000u);
  CHECK(ring.descriptor(3).control_word() ==
        (embedded::hal::eth::kEthDescOwn | (512u & 0xFFFFu)));

  // The fifth produce is refused at exactly N.
  const auto overflow = ring.produce(0x1400u, 64u);
  CHECK(!overflow.has_value());
  if (!overflow.has_value()) {
    CHECK(overflow.error() == EthMacError::ring_full);
  }

  // Reclaiming before the DMA clears OWN is a distinct error.
  const auto early = ring.consume();
  CHECK(!early.has_value());
  if (!early.has_value()) {
    CHECK(early.error() == EthMacError::descriptor_not_complete);
  }

  const auto completed = ring.complete();
  CHECK(completed.has_value() && completed.value() == 0u);
  CHECK(ring.descriptor(0).complete());
  CHECK(ring.full());

  const auto consumed = ring.consume();
  CHECK(consumed.has_value() && consumed.value() == 0u);
  CHECK(ring.size() == 3u);
  CHECK(!ring.full());

  // The released slot is accepted again, at index 0.
  const auto reused = ring.produce(0x1500u, 100u);
  CHECK(reused.has_value() && reused.value() == 0u);
  CHECK(ring.full());

  // FIFO order across the wrap: 1, 2, 3, then the reused 0.
  for (u32 expected = 1u; expected <= 3u; ++expected) {
    const auto done = ring.complete();
    CHECK(done.has_value() &&
          done.value() == static_cast<embedded::usize>(expected));
    const auto released = ring.consume();
    CHECK(released.has_value() &&
          released.value() == static_cast<embedded::usize>(expected));
  }
  CHECK(ring.size() == 1u);

  // A second ring size proves the modulo arithmetic is not hard-coded to four.
  DescriptorRing<3> small{};
  CHECK(small.produce(0x2000u, 64u).has_value());
  CHECK(small.produce(0x2100u, 64u).has_value());
  CHECK(small.produce(0x2200u, 64u).has_value());
  CHECK(small.full());
  CHECK(!small.produce(0x2300u, 64u).has_value());
  CHECK(small.complete().has_value());
  CHECK(small.consume().has_value());
  CHECK(small.produce(0x2400u, 64u).has_value());

  // Input and empty-ring rejections.
  DescriptorRing<2> reject{};
  CHECK(!reject.consume().has_value());
  CHECK(!reject.complete().has_value());
  const auto null_address = reject.produce(0u, 64u);
  CHECK(!null_address.has_value());
  if (!null_address.has_value()) {
    CHECK(null_address.error() == EthMacError::invalid_address);
  }
  const auto zero_length = reject.produce(0x3000u, 0u);
  CHECK(!zero_length.has_value());
  if (!zero_length.has_value()) {
    CHECK(zero_length.error() == EthMacError::invalid_length);
  }
  const auto long_frame = reject.produce(0x3000u, 1519u);
  CHECK(!long_frame.has_value());
  if (!long_frame.has_value()) {
    CHECK(long_frame.error() == EthMacError::invalid_length);
  }

  // -----------------------------------------------------------------------
  //  MAC/DMA state machine, TX overrun, and RX re-arm
  // -----------------------------------------------------------------------
  EthMacDma<3, 4> mac{};
  const auto before_start = mac.transmit(make_frame(64u, 0x11u));
  CHECK(!before_start.has_value());
  if (!before_start.has_value()) {
    CHECK(before_start.error() == EthMacError::not_started);
  }
  CHECK(mac.start().has_value());
  CHECK(mac.state() == EthMacState::ready);
  CHECK(mac.rx_ring().full());
  CHECK(!mac.start().has_value());

  const auto first = mac.transmit(make_frame(64u, 0x22u));
  CHECK(first.has_value() && first.value() == 0u);
  CHECK(mac.state() == EthMacState::tx_busy);
  CHECK(mac.tx_ring().size() == 1u);
  mac.step();
  CHECK(mac.tx_frames() == 1u);
  CHECK(mac.state() == EthMacState::ready);
  CHECK(mac.tx_ring().empty());

  const auto short_frame = mac.transmit(make_frame(63u, 0x33u));
  CHECK(!short_frame.has_value());
  if (!short_frame.has_value()) {
    CHECK(short_frame.error() == EthMacError::invalid_frame);
  }
  CHECK(mac.tx_ring().empty());

  // Put one frame in flight, then offer a three-frame burst. The ring has
  // three slots: the in-flight frame plus the first two burst frames fill it,
  // and the third burst frame is refused.
  CHECK(mac.transmit(make_frame(64u, 0x30u)).has_value());
  CHECK(mac.tx_ring().size() == 1u);
  CHECK(mac.transmit(make_frame(64u, 0x40u)).has_value());
  CHECK(mac.transmit(make_frame(64u, 0x41u)).has_value());
  CHECK(mac.tx_ring().full());
  const auto overrun = mac.transmit(make_frame(64u, 0x42u));
  CHECK(!overrun.has_value());
  if (!overrun.has_value()) {
    CHECK(overrun.error() == EthMacError::ring_full);
  }
  CHECK(mac.tx_overruns() == 1u);
  CHECK(mac.state() == EthMacState::overrun);
  mac.step();
  CHECK(mac.tx_frames() == 4u);
  CHECK(mac.state() == EthMacState::overrun);
  mac.clear_overrun();
  CHECK(mac.state() == EthMacState::ready);
  CHECK(mac.transmit(make_frame(64u, 0x45u)).has_value());

  EthMacDma<4, 4> rx{};
  CHECK(rx.start().has_value());
  CHECK(rx.deliver(make_frame(128u, 0xA5u)).has_value());
  CHECK(rx.deliver(make_frame(64u, 0x5Au)).has_value());
  const auto received_a = rx.receive();
  CHECK(received_a.has_value());
  if (received_a.has_value()) {
    CHECK(received_a.value().length == 128u);
    CHECK(received_a.value().data[0] == 0xA5u);
    CHECK(received_a.value().data[127] == 0xA5u);
  }
  const auto received_b = rx.receive();
  CHECK(received_b.has_value());
  if (received_b.has_value()) {
    CHECK(received_b.value().length == 64u);
    CHECK(received_b.value().data[0] == 0x5Au);
  }
  CHECK(rx.rx_frames() == 2u);
  CHECK(rx.rx_ring().full());
  const auto empty_rx = rx.receive();
  CHECK(!empty_rx.has_value());
  if (!empty_rx.has_value()) {
    CHECK(empty_rx.error() == EthMacError::ring_empty);
  }
  const auto bad_rx = rx.deliver(make_frame(63u, 0x00u));
  CHECK(!bad_rx.has_value());
  if (!bad_rx.has_value()) {
    CHECK(bad_rx.error() == EthMacError::invalid_frame);
  }

  // Four deliveries without a receive fill the RX ring; the fifth is refused.
  for (u16 i = 0u; i < 4u; ++i) {
    CHECK(rx.deliver(make_frame(64u, static_cast<embedded::u8>(i))).has_value());
  }
  const auto rx_overrun = rx.deliver(make_frame(64u, 0xEEu));
  CHECK(!rx_overrun.has_value());
  if (!rx_overrun.has_value()) {
    CHECK(rx_overrun.error() == EthMacError::ring_full);
  }
  CHECK(rx.rx_overruns() == 1u);

  // -----------------------------------------------------------------------
  //  PTP path delay, offset sign, and asymmetry
  // -----------------------------------------------------------------------
  // Symmetric 100 ns path, slave clock 500 ns ahead of the master.
  constexpr PtpClock ahead{1'000'000ull, 1'000'600ull, 2'000'000ull,
                           1'999'600ull, 0ll};
  static_assert(ahead.valid());
  CHECK(ahead.forward_delay_ns() == 600);
  CHECK(ahead.reverse_delay_ns() == -400);
  CHECK(ahead.path_delay_ns() == 100);
  CHECK(ahead.offset_ns() == 500);
  CHECK(ahead.asymmetry_error_ns() == 0);

  // The same exchange with a 40 ns forward/reverse asymmetry. The raw offset
  // is biased by 20 ns; the correction restores the true 500 ns.
  constexpr PtpClock skewed{1'000'000ull, 1'000'620ull, 2'000'000ull,
                            1'999'580ull, 40ll};
  static_assert(skewed.valid());
  CHECK(skewed.path_delay_ns() == 100);
  CHECK(skewed.offset_ns() == 500);
  CHECK(skewed.asymmetry_error_ns() == 20);

  // A slow slave: 1 us path and the slave 250 ns behind the master.
  constexpr PtpClock behind{5'000'000ull, 5'000'750ull, 6'000'000ull,
                            6'001'250ull, 0ll};
  static_assert(behind.valid());
  CHECK(behind.path_delay_ns() == 1'000);
  CHECK(behind.offset_ns() == -250);

  constexpr PtpClock unordered{100ull, 99ull, 100ull, 200ull, 0ll};
  CHECK(!unordered.valid());

  // -----------------------------------------------------------------------
  //  PI servo: first step, bounded output, and convergence
  // -----------------------------------------------------------------------
  PtpPiServo servo{};
  CHECK(servo.kp_q16() == 65'536);
  CHECK(servo.ki_q16() == 16'384);
  i64 offset = 1'000;
  i64 previous = magnitude(offset);
  const i64 first_correction = servo.update(offset, 1'000'000'000u);
  CHECK(first_correction == 1'250);
  CHECK(servo.integral_ns_s() == 1'000);
  offset -= first_correction;
  CHECK(offset == -250);

  bool monotone = true;
  for (u32 step = 1u; step < 20u; ++step) {
    const i64 correction = servo.update(offset, 1'000'000'000u);
    offset -= correction;
    if (magnitude(offset) > previous) {
      monotone = false;
    }
    previous = magnitude(offset);
  }
  CHECK(monotone);
  CHECK(magnitude(offset) < 5);

  for (u32 step = 20u; step < 60u; ++step) {
    const i64 correction = servo.update(offset, 1'000'000'000u);
    offset -= correction;
  }
  CHECK(magnitude(offset) < 5);
  CHECK(servo.last_output_ppb() == 0);

  PtpPiServo bounded{};
  CHECK(bounded.update(1'000'000'000ll, 1'000'000'000u) == 200'000);
  CHECK(bounded.update(-1'000'000'000ll, 1'000'000'000u) == -200'000);
  const i64 held_integral = bounded.integral_ns_s();
  CHECK(bounded.update(123ll, 0u) == -200'000);
  CHECK(bounded.integral_ns_s() == held_integral);

  return embedded::test::finish("test_ch28");
}