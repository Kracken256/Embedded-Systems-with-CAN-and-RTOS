// The foundation test. It includes every shared base header in one translation
// unit, which turns a duplicate type definition or an accidental include cycle
// into a build failure. It then exercises the three contracts every later
// chapter depends on: interrupt-state nesting, SPSC publication, and static
// task/queue storage.
#include <cstdint>

#include "boot/isotp_types.hpp"
#include "boot/startup.hpp"
#include "can/can_types.hpp"
#include "embedded/expected.hpp"
#include "hal/mmio.hpp"
#include "hal/sync.hpp"
#include "proto/canopen_types.hpp"
#include "proto/dbc.hpp"
#include "proto/j1939_types.hpp"
#include "rtos/static_rtos.hpp"
#include "test_support.hpp"

namespace {

using namespace embedded;

void test_expected() {
  const auto good = Expected<u32, u8>{42u};
  CHECK(good.has_value());
  CHECK(good.value() == 42u);

  const auto bad = Expected<u32, u8>{unexpected(u8{7u})};
  CHECK(!bad.has_value());
  CHECK(bad.error() == 7u);
  CHECK(bad.value_or(9u) == 9u);
}

void test_critical_nesting() {
  CHECK(hal::detail::g_critical_depth == 0u);
  {
    hal::CriticalSection outer{};
    CHECK(hal::detail::g_critical_depth == 1u);
    {
      hal::CriticalSection inner{};
      CHECK(hal::detail::g_critical_depth == 2u);
    }
    CHECK(hal::detail::g_critical_depth == 1u);
  }
  CHECK(hal::detail::g_critical_depth == 0u);
}

void test_spsc() {
  hal::SpscRingBuffer<u32, 4> ring{};
  CHECK(ring.capacity() == 3u);
  CHECK(ring.empty());

  CHECK(ring.push(10u));
  CHECK(ring.push(20u));
  CHECK(ring.push(30u));
  CHECK(ring.full());
  CHECK(!ring.push(40u));

  u32 value = 0u;
  CHECK(ring.pop(value));
  CHECK(value == 10u);
  CHECK(ring.size() == 2u);
  CHECK(ring.pop(value));
  CHECK(value == 20u);
  CHECK(ring.pop(value));
  CHECK(value == 30u);
  CHECK(ring.empty());
  CHECK(!ring.pop(value));
}

void test_static_queue() {
  rtos::StaticQueue<u32, 4> queue{};
  CHECK(queue.capacity() == 4u);
  CHECK(queue.empty());

  CHECK(queue.push(1u));
  CHECK(queue.push(2u));
  CHECK(queue.push(3u));
  CHECK(queue.push(4u));
  CHECK(queue.full());
  CHECK(!queue.push(5u));

  u32 value = 0u;
  CHECK(queue.pop(value));
  CHECK(value == 1u);
  CHECK(queue.size() == 3u);
  CHECK(queue.push(5u));
  CHECK(queue.size() == 4u);
}

void test_static_task() {
  rtos::StaticTask<64> task{"control", 3u, 10u};
  CHECK(task.stack_words() == 64u);
  CHECK(task.stack().size() == 64u);
  const auto address =
      reinterpret_cast<std::uintptr_t>(task.stack().data());
  CHECK((address % 8u) == 0u);
  CHECK(task.tcb().priority == 3u);
  CHECK(task.tcb().state == rtos::TaskState::dormant);
  CHECK(task.id() == rtos::kInvalidTask);
  task.assign(2u);
  CHECK(task.id() == 2u);
}

void test_canopen_mapping() {
  proto::canopen::PdoMapping mapping{};
  mapping.entries[0] = proto::canopen::PdoMappingEntry{0x2000u, 0u, 32u};
  mapping.entries[1] = proto::canopen::PdoMappingEntry{0x2001u, 1u, 16u};
  mapping.count = 2u;
  CHECK(mapping.valid());
  CHECK(mapping.total_bits() == 48u);

  proto::canopen::PdoMapping empty{};
  CHECK(empty.valid());
  CHECK(empty.total_bits() == 0u);
}

void test_isotp_st_min() {
  u32 microseconds = 0u;
  CHECK(boot::st_min_microseconds(0u, microseconds));
  CHECK(microseconds == 0u);
  CHECK(boot::st_min_microseconds(10u, microseconds));
  CHECK(microseconds == 10000u);
  CHECK(boot::st_min_microseconds(0xF3u, microseconds));
  CHECK(microseconds == 300u);
  CHECK(!boot::st_min_microseconds(0x80u, microseconds));
}

}  // namespace

int main() {
  test_expected();
  test_critical_nesting();
  test_spsc();
  test_static_queue();
  test_static_task();
  test_canopen_mapping();
  test_isotp_st_min();
  return embedded::test::finish("test_base");
}