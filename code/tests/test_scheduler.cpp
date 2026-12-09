#include "rtos/scheduler.hpp"
#include "test_support.hpp"

int main() {
  using namespace embedded;
  using namespace embedded::rtos;

  Scheduler<4> scheduler;
  const auto idle = scheduler.add_task("idle", 3u, 10u);
  const auto control = scheduler.add_task("control", 1u, 2u);
  const auto comms = scheduler.add_task("comms", 2u, 4u);

  CHECK(idle != kInvalidTask);
  CHECK(control != kInvalidTask);
  CHECK(comms != kInvalidTask);
  CHECK(scheduler.size() == 3u);

  CHECK(scheduler.highest_ready() == control);
  CHECK(scheduler.dispatch() == control);
  CHECK(scheduler.running() == control);
  CHECK(scheduler.task(control)->state == TaskState::running);

  scheduler.complete(control);
  CHECK(scheduler.running() == kInvalidTask);
  CHECK(scheduler.task(control)->state == TaskState::ready);

  CHECK(scheduler.dispatch() == control);

  // A lower-priority task cannot run while a higher-priority task is ready.
  scheduler.complete(control);
  scheduler.dispatch();
  CHECK(scheduler.running() == control);

  // After a tick, the shortest-period task has made one release.
  scheduler.tick();
  CHECK(scheduler.task(control)->remaining_ticks == 1u);
  scheduler.tick();
  CHECK(scheduler.task(control)->releases == 1u);
  CHECK(scheduler.task(control)->remaining_ticks == 2u);

  Scheduler<1> full;
  CHECK(full.add_task("only", 0u, 1u) != kInvalidTask);
  CHECK(full.add_task("overflow", 1u, 1u) == kInvalidTask);
  CHECK(full.add_task("zero", 1u, 0u) == kInvalidTask);
  CHECK(full.task(kInvalidTask) == nullptr);

  return embedded::test::finish("test_scheduler");
}