#include "serial/ch20_spi_qspi.hpp"

#include "test_support.hpp"

namespace {

using embedded::hal::serial::QspiMap;
using embedded::hal::serial::SpiDescriptor;
using embedded::hal::serial::SpiDmaState;
using embedded::hal::serial::SpiError;
using embedded::hal::serial::SpiMasterDma;
using embedded::hal::serial::SpiTiming;
using embedded::hal::serial::spi_dma_ring_capacity;
using embedded::u32;
using embedded::usize;

// 16 MHz: half a period is 31.25 ns. The setup budget is 17 ns and the hold
// budget is 13 ns, so both margins are positive.
constexpr SpiTiming kBench16{16'000'000u, 0u, 8u, 4u, 5u, 2u, 1u, 1u};

// A second slave: 20 MHz, mode 3, a 3 ns master delay, 1 ns trace, and 1 ns
// jitter. The maximum clock is derived from an 11 ns budget.
constexpr SpiTiming kSlow20{20'000'000u, 3u, 6u, 6u, 3u, 1u, 1u, 0u};

// 100 MHz: half a period is exactly 5000 ps. The setup budget is 5000 ps, so
// the margin is zero and the configuration is still legal.
constexpr SpiTiming kSetupEdge{100'000'000u, 0u, 2u, 0u, 2u, 1u, 0u, 0u};
constexpr SpiTiming kSetupBeyond{100'000'000u, 0u, 3u, 0u, 2u, 1u, 0u, 0u};

// The hold boundary at the same clock: the budget is 5000 ps with a 2 ns
// slave hold, and one nanosecond more is a violation.
constexpr SpiTiming kHoldEdge{100'000'000u, 0u, 0u, 2u, 2u, 1u, 0u, 0u};
constexpr SpiTiming kHoldBeyond{100'000'000u, 0u, 0u, 3u, 2u, 1u, 0u, 0u};

// The production board: 80 MHz, mode 3, 3 ns of PCB trace, 1 ns jitter. The
// half period is 6250 ps, the setup budget is 7000 ps, and the hold budget is
// 8000 ps.
constexpr SpiTiming kProduction{80'000'000u, 3u, 1u, 2u, 2u, 3u, 1u, 0u};
constexpr SpiTiming kRepair50{50'000'000u, 3u, 1u, 2u, 2u, 3u, 1u, 0u};

constexpr SpiTiming kBadMode{16'000'000u, 4u, 8u, 4u, 5u, 2u, 1u, 1u};
constexpr SpiTiming kNoClock{0u, 0u, 8u, 4u, 5u, 2u, 1u, 1u};

constexpr usize kRing = 4u;

constexpr QspiMap kXip{16u * 1024u * 1024u, 1u, 3u, 8u, 4u, 3u};
constexpr QspiMap kPlain{16u * 1024u * 1024u, 1u, 3u, 0u, 1u, 0u};
constexpr QspiMap kBadWindow{16u * 1024u * 1024u + 2u, 1u, 3u, 8u, 4u, 3u};
constexpr QspiMap kBadLanes{16u * 1024u * 1024u, 1u, 3u, 8u, 3u, 3u};

SpiDescriptor tx_descriptor(u32 address) noexcept {
  SpiDescriptor descriptor{};
  descriptor.address = address;
  descriptor.length = 64u;
  return descriptor;
}

}  // namespace

int main() {
  // -----------------------------------------------------------------------
  // 1. The legal path: both margins are positive at a 16 MHz mode-0 clock.
  // -----------------------------------------------------------------------
  constexpr auto setup16 = kBench16.setup_margin_ns();
  constexpr auto hold16 = kBench16.hold_margin_ns();
  CHECK(setup16.has_value());
  CHECK(hold16.has_value());
  if (setup16.has_value() && hold16.has_value()) {
    CHECK(setup16.value() == 14u);
    CHECK(hold16.value() == 18u);
  }
  CHECK(kBench16.mode_valid());

  // -----------------------------------------------------------------------
  // 2. Maximum clock for a second slave. The binding budget is the setup
  //    budget of 17 ns at 16 MHz, and 11 ns at 20 MHz.
  // -----------------------------------------------------------------------
  constexpr auto max16 = kBench16.max_clock_hz();
  CHECK(max16.has_value());
  if (max16.has_value()) {
    CHECK(max16.value() == 29'411'764u);
  }
  constexpr auto max20 = kSlow20.max_clock_hz();
  CHECK(max20.has_value());
  if (max20.has_value()) {
    CHECK(max20.value() == 45'454'545u);
  }
  constexpr auto slow_setup = kSlow20.setup_margin_ns();
  constexpr auto slow_hold = kSlow20.hold_margin_ns();
  CHECK(slow_setup.has_value());
  CHECK(slow_hold.has_value());
  if (slow_setup.has_value() && slow_hold.has_value()) {
    CHECK(slow_setup.value() == 14u);
    CHECK(slow_hold.value() == 14u);
  }

  // -----------------------------------------------------------------------
  // 3. The exact setup boundary: a zero margin is legal, one nanosecond
  //    beyond it is a setup violation.
  // -----------------------------------------------------------------------
  constexpr auto setup_edge = kSetupEdge.setup_margin_ns();
  CHECK(setup_edge.has_value());
  if (setup_edge.has_value()) {
    CHECK(setup_edge.value() == 0u);
  }
  constexpr auto setup_beyond = kSetupBeyond.setup_margin_ns();
  CHECK(!setup_beyond.has_value());
  if (!setup_beyond.has_value()) {
    CHECK(setup_beyond.error() == SpiError::setup_violation);
  }

  // -----------------------------------------------------------------------
  // 4. The exact hold boundary and one step beyond.
  // -----------------------------------------------------------------------
  constexpr auto hold_edge = kHoldEdge.hold_margin_ns();
  CHECK(hold_edge.has_value());
  if (hold_edge.has_value()) {
    CHECK(hold_edge.value() == 0u);
  }
  constexpr auto hold_beyond = kHoldBeyond.hold_margin_ns();
  CHECK(!hold_beyond.has_value());
  if (!hold_beyond.has_value()) {
    CHECK(hold_beyond.error() == SpiError::hold_violation);
  }

  // -----------------------------------------------------------------------
  // 5. The production failure: at 80 MHz the 3 ns PCB trace pushes both
  //    windows negative, and the hold window goes first. The maximum clock
  //    for the board is 62.5 MHz, so 50 MHz is a legal repair.
  // -----------------------------------------------------------------------
  constexpr auto prod_setup = kProduction.setup_margin_ns();
  constexpr auto prod_hold = kProduction.hold_margin_ns();
  CHECK(!prod_setup.has_value());
  CHECK(!prod_hold.has_value());
  if (!prod_setup.has_value()) {
    CHECK(prod_setup.error() == SpiError::setup_violation);
  }
  if (!prod_hold.has_value()) {
    CHECK(prod_hold.error() == SpiError::hold_violation);
  }
  constexpr auto prod_max = kProduction.max_clock_hz();
  CHECK(prod_max.has_value());
  if (prod_max.has_value()) {
    CHECK(prod_max.value() == 62'500'000u);
  }
  constexpr auto repair_setup = kRepair50.setup_margin_ns();
  constexpr auto repair_hold = kRepair50.hold_margin_ns();
  CHECK(repair_setup.has_value());
  CHECK(repair_hold.has_value());
  if (repair_setup.has_value() && repair_hold.has_value()) {
    CHECK(repair_setup.value() == 3u);
    CHECK(repair_hold.value() == 2u);
  }

  // -----------------------------------------------------------------------
  // 6. Invalid configuration: mode 4 and a zero master clock are rejected at
  //    the configuration gate, not at the arithmetic.
  // -----------------------------------------------------------------------
  constexpr auto bad_mode = kBadMode.setup_margin_ns();
  CHECK(!bad_mode.has_value());
  if (!bad_mode.has_value()) {
    CHECK(bad_mode.error() == SpiError::mode_invalid);
  }
  constexpr auto bad_mode_clock = kBadMode.max_clock_hz();
  CHECK(!bad_mode_clock.has_value());
  if (!bad_mode_clock.has_value()) {
    CHECK(bad_mode_clock.error() == SpiError::mode_invalid);
  }
  constexpr auto no_clock = kNoClock.setup_margin_ns();
  CHECK(!no_clock.has_value());
  if (!no_clock.has_value()) {
    CHECK(no_clock.error() == SpiError::mode_invalid);
  }

  // -----------------------------------------------------------------------
  // 7. Full-duplex DMA: a four-descriptor ring accepts four TX and four RX
  //    descriptors, rejects the fifth of each, and services one pair per
  //    call.
  // -----------------------------------------------------------------------
  SpiMasterDma<kRing> dma{};
  CHECK(dma.capacity() == kRing);
  CHECK(dma.push_tx(tx_descriptor(0x100u)).has_value());
  CHECK(dma.push_tx(tx_descriptor(0x140u)).has_value());
  CHECK(dma.push_tx(tx_descriptor(0x180u)).has_value());
  CHECK(dma.push_tx(tx_descriptor(0x1C0u)).has_value());
  CHECK(dma.push_rx(tx_descriptor(0x200u)).has_value());
  CHECK(dma.push_rx(tx_descriptor(0x240u)).has_value());
  CHECK(dma.push_rx(tx_descriptor(0x280u)).has_value());
  CHECK(dma.push_rx(tx_descriptor(0x2C0u)).has_value());
  CHECK(dma.tx_level() == kRing);
  CHECK(dma.rx_level() == kRing);

  const auto full_tx = dma.push_tx(tx_descriptor(0x300u));
  CHECK(!full_tx.has_value());
  if (!full_tx.has_value()) {
    CHECK(full_tx.error() == SpiError::ring_full);
  }
  const auto full_rx = dma.push_rx(tx_descriptor(0x340u));
  CHECK(!full_rx.has_value());
  if (!full_rx.has_value()) {
    CHECK(full_rx.error() == SpiError::ring_full);
  }

  // Alignment is checked before capacity: an odd address and a zero length
  // are rejected with the alignment error.
  const auto misaligned = dma.push_tx(tx_descriptor(0x402u));
  CHECK(!misaligned.has_value());
  if (!misaligned.has_value()) {
    CHECK(misaligned.error() == SpiError::alignment);
  }
  SpiDescriptor empty_length{};
  empty_length.address = 0x400u;
  const auto no_length = dma.push_tx(empty_length);
  CHECK(!no_length.has_value());
  if (!no_length.has_value()) {
    CHECK(no_length.error() == SpiError::alignment);
  }

  // -----------------------------------------------------------------------
  // 8. Service and pop order: four cycles complete four pairs, then the RX
  //    descriptors come back in the order they were pushed.
  // -----------------------------------------------------------------------
  for (u32 round = 0u; round < kRing; ++round) {
    const auto served = dma.service();
    CHECK(served.has_value());
    if (served.has_value()) {
      CHECK(served.value() == 1u);
    }
  }
  CHECK(dma.state() == SpiDmaState::idle);
  CHECK(dma.tx_level() == 0u);
  CHECK(dma.rx_level() == kRing);

  constexpr u32 kOrder[kRing] = {0x200u, 0x240u, 0x280u, 0x2C0u};
  for (usize index = 0u; index < kRing; ++index) {
    SpiDescriptor out{};
    const auto popped = dma.pop_rx(out);
    CHECK(popped.has_value());
    if (popped.has_value()) {
      CHECK(out.address == kOrder[index]);
      CHECK(!out.owned_by_dma);
    }
  }
  SpiDescriptor drained{};
  const auto empty_pop = dma.pop_rx(drained);
  CHECK(!empty_pop.has_value());
  if (!empty_pop.has_value()) {
    CHECK(empty_pop.error() == SpiError::ring_full);
  }

  // A TX descriptor without a matching RX descriptor is a fault, not a
  // silent stall.
  SpiMasterDma<kRing> one_way{};
  CHECK(one_way.push_tx(tx_descriptor(0x500u)).has_value());
  const auto faulted = one_way.service();
  CHECK(!faulted.has_value());
  if (!faulted.has_value()) {
    CHECK(faulted.error() == SpiError::ring_full);
  }
  CHECK(one_way.state() == SpiDmaState::fault);

  // -----------------------------------------------------------------------
  // 9. Ring capacity from the transfer size and the worst-case service
  //    interval. The interval term is the number of descriptors the DMA
  //    consumes while the CPU is away, plus one free slot.
  // -----------------------------------------------------------------------
  CHECK(spi_dma_ring_capacity(256u, 64u, 1000u, 200u) == 6u);
  CHECK(spi_dma_ring_capacity(65536u, 64u, 1000u, 200u) == 1024u);
  CHECK(spi_dma_ring_capacity(256u, 64u, 2000u, 200u) == 11u);
  CHECK(spi_dma_ring_capacity(256u, 64u, 1000u, 100u) == 11u);
  CHECK(spi_dma_ring_capacity(65536u, 64u, 300'000u, 200u) == 1501u);
  CHECK(spi_dma_ring_capacity(256u, 64u, 2000u, 200u) >
        spi_dma_ring_capacity(256u, 64u, 1000u, 200u));
  CHECK(spi_dma_ring_capacity(256u, 64u, 1000u, 0u) == 0u);

  // -----------------------------------------------------------------------
  // 10. QSPI window fit and reject. The 16 MiB window accepts twenty-two
  //     command clocks of overhead; the burst must be a non-zero multiple of
  //     four bytes.
  // -----------------------------------------------------------------------
  CHECK(kXip.valid());
  CHECK(kXip.instruction_clocks() == 8u);
  CHECK(kXip.address_clocks() == 6u);
  CHECK(kXip.dummy_clocks() == 8u);
  CHECK(kXip.overhead_clocks() == 22u);
  CHECK(kXip.fits(16u * 1024u * 1024u));
  CHECK(!kXip.fits(16u * 1024u * 1024u + 4u));
  CHECK(!kXip.fits(0u));
  CHECK(!kXip.fits(2u));
  CHECK(!kXip.fits(16u * 1024u * 1024u - 2u));

  // A plain single-lane SPI map spends 32 clocks on the same command, which
  // is the visible cost that four-lane QSPI removes.
  CHECK(kPlain.valid());
  CHECK(kPlain.lanes == 1u);
  CHECK(kPlain.address_clocks() == 24u);
  CHECK(kPlain.overhead_clocks() == 32u);

  CHECK(!kBadWindow.valid());
  CHECK(!kBadWindow.fits(4u));
  CHECK(!kBadLanes.valid());
  CHECK(!kBadLanes.fits(4u));

  return embedded::test::finish("test_ch20");
}