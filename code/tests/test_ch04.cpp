#include <array>
#include <cstddef>
#include <span>

#include "hal/ch04_dma_spsc.hpp"
#include "test_support.hpp"

namespace {

using namespace embedded;
using namespace embedded::hal;

// ---------------------------------------------------------------------------
//  Recording hooks for the barrier order.
// ---------------------------------------------------------------------------
struct OrderingTrace {
  char events[12];
  usize count;
};

OrderingTrace g_order{};

void record_event(char event) noexcept {
  if (g_order.count < 12u) {
    g_order.events[g_order.count] = event;
    ++g_order.count;
  }
}

void dmb_hook() noexcept { record_event('M'); }
void dsb_hook() noexcept { record_event('S'); }
void isb_hook() noexcept { record_event('I'); }

// ---------------------------------------------------------------------------
//  Descriptor validation and channel state machine.
// ---------------------------------------------------------------------------
void test_descriptor_and_channel() {
  u32 source_data[16]{1u, 2u, 3u, 4u};
  u32 destination_data[16]{};

  DmaDescriptor descriptor{};
  descriptor.source = source_data;
  descriptor.destination = destination_data;
  descriptor.length = 64u;
  descriptor.direction = DmaDirection::peripheral_to_memory;
  descriptor.circular = false;

  CHECK(descriptor.valid());

  DmaDescriptor bad = descriptor;
  bad.length = 0u;
  CHECK(!bad.valid());
  bad = descriptor;
  bad.length = 63u;
  CHECK(!bad.valid());
  bad = descriptor;
  bad.source = nullptr;
  CHECK(!bad.valid());
  bad = descriptor;
  bad.destination = nullptr;
  CHECK(!bad.valid());
  bad = descriptor;
  bad.direction = static_cast<DmaDirection>(9u);
  CHECK(!bad.valid());

  DmaChannel channel{};
  CHECK(channel.state() == DmaState::idle);
  CHECK(channel.configure(descriptor).has_value());
  CHECK(channel.register_value(DmaRegister::cndtr) == 16u);
  CHECK((channel.register_value(DmaRegister::ccr) & kDmaCcrEn) == 0u);
  CHECK((channel.register_value(DmaRegister::ccr) & kDmaCcrPinc) == 0u);
  CHECK((channel.register_value(DmaRegister::ccr) & kDmaCcrMinc) != 0u);
  CHECK((channel.register_value(DmaRegister::ccr) & kDmaCcrCirc) == 0u);
  CHECK(((channel.register_value(DmaRegister::ccr) >> kDmaCcrPsizeShift) &
         0x3u) == kDmaSize32);
  CHECK(((channel.register_value(DmaRegister::ccr) >> kDmaCcrMsizeShift) &
         0x3u) == kDmaSize32);
  CHECK(channel.register_value(DmaRegister::cpar) ==
        detail::host_address(source_data));
  CHECK(channel.register_value(DmaRegister::cmar) ==
        detail::host_address(destination_data));

  // A second configure while the channel is idle is the supported path; a
  // configure while armed is busy and must be rejected before any write.
  CHECK(channel.arm().has_value());
  CHECK(channel.state() == DmaState::armed);
  CHECK((channel.register_value(DmaRegister::ccr) & kDmaCcrEn) != 0u);

  const auto busy = channel.configure(descriptor);
  CHECK(!busy.has_value());
  CHECK(busy.error() == DmaError::busy);

  const auto double_arm = channel.arm();
  CHECK(!double_arm.has_value());
  CHECK(double_arm.error() == DmaError::double_arm);

  CHECK(channel.complete().has_value());
  CHECK(channel.state() == DmaState::complete);
  CHECK(channel.completed());
  CHECK((channel.register_value(DmaRegister::ccr) & kDmaCcrEn) == 0u);
  CHECK(channel.register_value(DmaRegister::cndtr) == 0u);

  const auto again = channel.complete();
  CHECK(!again.has_value());
  CHECK(again.error() == DmaError::not_armed);

  // Re-arming a completed channel reloads CNDTR and starts the next transfer.
  CHECK(channel.arm().has_value());
  CHECK(channel.state() == DmaState::armed);
  CHECK(channel.register_value(DmaRegister::cndtr) == 16u);
  CHECK(channel.error().has_value());
  CHECK(channel.state() == DmaState::error);
  CHECK(channel.failed());
  CHECK((channel.register_value(DmaRegister::ccr) & kDmaCcrEn) == 0u);
  CHECK(!channel.arm().has_value());

  // Circular mode reloads CNDTR and stays armed after completion.
  DmaDescriptor circular = descriptor;
  circular.circular = true;
  DmaChannel circ{};
  CHECK(circ.configure(circular).has_value());
  CHECK((circ.register_value(DmaRegister::ccr) & kDmaCcrCirc) != 0u);
  CHECK(circ.arm().has_value());
  CHECK(circ.complete().has_value());
  CHECK(circ.state() == DmaState::armed);
  CHECK(circ.register_value(DmaRegister::cndtr) == 16u);
  CHECK((circ.register_value(DmaRegister::ccr) & kDmaCcrEn) != 0u);

  // The direction controls which address increments. A peripheral-to-memory
  // transfer increments the memory address only; the peripheral register stays
  // fixed. The reverse holds for memory-to-peripheral, and a memory-to-memory
  // copy increments both sides and sets MEM2MEM.
  DmaDescriptor tx = descriptor;
  tx.direction = DmaDirection::memory_to_peripheral;
  DmaChannel tx_channel{};
  CHECK(tx_channel.configure(tx).has_value());
  CHECK((tx_channel.register_value(DmaRegister::ccr) & kDmaCcrDir) != 0u);
  CHECK((tx_channel.register_value(DmaRegister::ccr) & kDmaCcrPinc) == 0u);
  CHECK((tx_channel.register_value(DmaRegister::ccr) & kDmaCcrMinc) != 0u);
  CHECK(tx_channel.register_value(DmaRegister::cpar) ==
        detail::host_address(destination_data));
  CHECK(tx_channel.register_value(DmaRegister::cmar) ==
        detail::host_address(source_data));

  DmaDescriptor memory_copy = descriptor;
  memory_copy.direction = DmaDirection::memory_to_memory;
  DmaChannel copy_channel{};
  CHECK(copy_channel.configure(memory_copy).has_value());
  CHECK((copy_channel.register_value(DmaRegister::ccr) & kDmaCcrMem2Mem) != 0u);
  CHECK((copy_channel.register_value(DmaRegister::ccr) & kDmaCcrPinc) != 0u);
  CHECK((copy_channel.register_value(DmaRegister::ccr) & kDmaCcrMinc) != 0u);
  CHECK(copy_channel.register_value(DmaRegister::cpar) ==
        detail::host_address(source_data));
  CHECK(copy_channel.register_value(DmaRegister::cmar) ==
        detail::host_address(destination_data));

  // Abort clears the channel and returns it to idle.
  DmaChannel abort_channel{};
  CHECK(abort_channel.configure(descriptor).has_value());
  CHECK(abort_channel.arm().has_value());
  CHECK(abort_channel.abort().has_value());
  CHECK(abort_channel.state() == DmaState::idle);
  CHECK(abort_channel.register_value(DmaRegister::cndtr) == 0u);
  CHECK(!abort_channel.abort().has_value());

  // A channel that was never configured cannot arm.
  DmaChannel unconfigured{};
  const auto not_configured = unconfigured.arm();
  CHECK(!not_configured.has_value());
  CHECK(not_configured.error() == DmaError::invalid_descriptor);
}

// ---------------------------------------------------------------------------
//  Double-buffer ownership: publish once, read the last published half.
// ---------------------------------------------------------------------------
void test_double_buffer() {
  DoubleBuffer<u32, 8> buffer{};
  CHECK(!buffer.published());
  CHECK(buffer.read_span().empty());
  CHECK(!buffer.publish());

  auto write = buffer.write_span();
  CHECK(write.size() == 8u);
  for (usize i = 0u; i < write.size(); ++i) {
    write[i] = static_cast<u32>(i) + 1u;
  }
  CHECK(buffer.publish());
  CHECK(buffer.published());
  CHECK(buffer.write_ready() == false);

  // Publishing twice without a completed write is a no-op, not a second
  // publication of the same half.
  CHECK(!buffer.publish());

  auto read = buffer.read_span();
  CHECK(read.size() == 8u);
  CHECK(read[0] == 1u);
  CHECK(read[7] == 8u);

  // The producer may fill the other half while the consumer reads, but it may
  // not publish until the consumer has released the first half.
  auto second = buffer.write_span();
  for (usize i = 0u; i < second.size(); ++i) {
    second[i] = 100u + static_cast<u32>(i);
  }
  CHECK(!buffer.publish());
  CHECK(buffer.swap());
  CHECK(!buffer.published());
  CHECK(buffer.publish());

  auto latest = buffer.read_span();
  CHECK(latest[0] == 100u);
  CHECK(latest[7] == 107u);

  CHECK(buffer.swap());
  CHECK(buffer.read_span().empty());
  CHECK(!buffer.swap());

  CHECK(buffer.publish_count() == 2u);
  CHECK(buffer.swap_count() == 2u);
}

// ---------------------------------------------------------------------------
//  Barrier placement: release before the flag store, acquire after the load.
// ---------------------------------------------------------------------------
void test_barrier_order() {
  g_order = OrderingTrace{};

  OrderingBarrier barrier{dmb_hook, dsb_hook, isb_hook};
  u32 payload = 0u;
  u32 flag = 0u;

  payload = 0xA5A5'A5A5u;
  record_event('W');
  barrier.release();
  flag = 1u;
  record_event('F');

  CHECK(g_order.count == 3u);
  CHECK(g_order.events[0] == 'W');
  CHECK(g_order.events[1] == 'M');
  CHECK(g_order.events[2] == 'F');
  CHECK(barrier.release_count() == 1u);

  const u32 observed = flag;
  if (observed != 0u) {
    barrier.acquire();
  }
  const u32 read = payload;
  record_event('R');

  CHECK(g_order.count == 5u);
  CHECK(g_order.events[3] == 'M');
  CHECK(g_order.events[4] == 'R');
  CHECK(read == 0xA5A5'A5A5u);
  CHECK(barrier.acquire_count() == 1u);

  // full() is the DSB followed by ISB sequence; order is part of the contract.
  g_order = OrderingTrace{};
  barrier.full();
  CHECK(g_order.count == 2u);
  CHECK(g_order.events[0] == 'S');
  CHECK(g_order.events[1] == 'I');
  CHECK(barrier.full_count() == 1u);

  // The default barrier supplies the architectural stand-ins on the target and
  // counted stand-ins on the host.
  OrderingBarrier default_barrier{};
  default_barrier.release();
  default_barrier.acquire();
  default_barrier.full();
  CHECK(default_barrier.release_count() == 1u);
  CHECK(default_barrier.acquire_count() == 1u);
  CHECK(default_barrier.full_count() == 1u);
  CHECK(detail::g_dmb_calls >= 2u);
  CHECK(detail::g_dsb_calls >= 1u);
  CHECK(detail::g_isb_calls >= 1u);
}

// ---------------------------------------------------------------------------
//  SPSC ring: interleaved producer and consumer, no lost or duplicate item.
// ---------------------------------------------------------------------------
void test_ring_interleaved() {
  SpscRingBuffer<u32, 8> ring{};
  u32 candidate = 0u;
  u32 expected = 0u;
  u64 checksum = 0u;

  for (u32 step = 0u; step < 512u; ++step) {
    if (ring.push(candidate)) {
      ++candidate;
    }

    if ((step % 3u) == 0u) {
      for (usize burst = 0u; burst < 2u; ++burst) {
        u32 value = 0u;
        if (ring.pop(value)) {
          CHECK(value == expected);
          ++expected;
          checksum = checksum * 131u + static_cast<u64>(value);
        }
      }
    }
  }

  u32 value = 0u;
  while (ring.pop(value)) {
    CHECK(value == expected);
    ++expected;
    checksum = checksum * 131u + static_cast<u64>(value);
  }

  CHECK(expected == candidate);
  CHECK(candidate <= 512u);
  CHECK(candidate > 0u);
  CHECK(checksum != 0u);
  CHECK(ring.empty());

  // The same queue carries whole 64-byte frames without a change.
  SpscRingBuffer<std::array<std::byte, 64>, 8> frame_ring{};
  std::array<std::byte, 64> frame{};
  frame[0] = std::byte{0x5Au};
  frame[63] = std::byte{0xC3u};
  CHECK(frame_ring.push(frame));

  std::array<std::byte, 64> out{};
  CHECK(frame_ring.pop(out));
  CHECK(out[0] == std::byte{0x5Au});
  CHECK(out[63] == std::byte{0xC3u});
}

// ---------------------------------------------------------------------------
//  Stress: the consumer must see exactly the bytes the producer published.
// ---------------------------------------------------------------------------
void test_stress() {
  DoubleBuffer<u32, 16> buffer{};
  u64 checksum = 0u;
  u64 expected = 0u;
  u32 value = 0u;

  for (u32 round = 0u; round < 1000u; ++round) {
    auto write = buffer.write_span();
    for (usize i = 0u; i < write.size(); ++i) {
      write[i] = value + static_cast<u32>(i);
    }
    CHECK(buffer.publish());

    auto read = buffer.read_span();
    for (usize i = 0u; i < read.size(); ++i) {
      checksum = checksum * 131u + static_cast<u64>(read[i]);
    }
    for (usize i = 0u; i < 16u; ++i) {
      expected = expected * 131u +
                 static_cast<u64>(value + static_cast<u32>(i));
    }

    value += 16u;
    CHECK(buffer.swap());
  }

  CHECK(value == 16000u);
  CHECK(checksum == expected);
}

}  // namespace

int main() {
  test_descriptor_and_channel();
  test_double_buffer();
  test_barrier_order();
  test_ring_interleaved();
  test_stress();
  return embedded::test::finish("test_ch04");
}