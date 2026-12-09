#include <array>
#include <cstddef>
#include <type_traits>

#include "rtos/ch09_zero_copy_pool.hpp"
#include "test_support.hpp"

namespace {

using namespace embedded;
using namespace embedded::rtos;

using Pool4x64 = BlockPool<4u, 64u>;
using Queue4 = ZeroCopyQueue<Pool4x64, 4u>;

static_assert(sizeof(BlockHandle) == 4u, "a handle is one 32-bit word");
static_assert(std::is_trivially_copyable_v<BlockHandle>,
              "a handle must be usable in Expected and in a queue slot");

// The lost-wakeup predicate: the consumer is asleep, a block is queued, and no
// signal is pending. The queue cannot make progress without another signal.
[[nodiscard]] bool lost_wakeup(bool asleep, const Queue4& queue,
                               const WaitToken& token) {
  return asleep && !queue.empty() && !token.pending();
}

// ---------------------------------------------------------------------------
//  Handle layout and pool ownership.
// ---------------------------------------------------------------------------
void test_handle_layout() {
  BlockPool<4u, 8u> pool;
  auto acquired = pool.acquire();
  CHECK(acquired.has_value());

  const BlockHandle handle = acquired.value();
  CHECK(handle.valid());
  CHECK(!BlockHandle{}.valid());
  CHECK(handle.index() < decltype(pool)::capacity());
  CHECK(handle.generation() != 0u);
  CHECK((handle.raw & kHandleValid) != 0u);
  CHECK(handle.index() ==
        static_cast<usize>(handle.raw & kHandleIndexMask));
  CHECK(handle.generation() ==
        static_cast<u16>((handle.raw & kHandleGenerationMask) >>
                         kHandleIndexShift));

  auto span = pool.data(handle);
  CHECK(span.has_value());
  CHECK(span.value().size() == 8u);
  CHECK(pool.owns(handle));
  CHECK(pool.checked_out_count() == 1u);
  CHECK(pool.free_count() == decltype(pool)::capacity() - 1u);

  CHECK(pool.release(handle).has_value());
  CHECK(!pool.owns(handle));
  CHECK(pool.free_count() == decltype(pool)::capacity());
}

// ---------------------------------------------------------------------------
//  Exhaustion is a value, not a null pointer, and a released handle is stale.
// ---------------------------------------------------------------------------
void test_pool_exhaustion_and_release() {
  BlockPool<2u, 16u> pool;

  auto first = pool.acquire();
  auto second = pool.acquire();
  CHECK(first.has_value());
  CHECK(second.has_value());
  CHECK(pool.free_count() == 0u);

  auto third = pool.acquire();
  CHECK(!third.has_value());
  CHECK(third.error() == PoolError::exhausted);

  CHECK(pool.release(first.value()).has_value());
  CHECK(pool.free_count() == 1u);

  auto reused = pool.acquire();
  CHECK(reused.has_value());
  CHECK(reused.value().index() == first.value().index());
  CHECK(reused.value().generation() != first.value().generation());

  auto stale_span = pool.data(first.value());
  CHECK(!stale_span.has_value());
  CHECK(stale_span.error() == PoolError::stale_handle);

  auto invalid = pool.release(BlockHandle{});
  CHECK(!invalid.has_value());
  CHECK(invalid.error() == PoolError::invalid_handle);

  const BlockHandle forged{kHandleValid | 9u};
  auto out_of_range = pool.release(forged);
  CHECK(!out_of_range.has_value());
  CHECK(out_of_range.error() == PoolError::invalid_handle);

  CHECK(pool.release(reused.value()).has_value());
  CHECK(pool.release(second.value()).has_value());
  CHECK(pool.free_count() == 2u);
}

// ---------------------------------------------------------------------------
//  A second return of the same handle must fail. This is the double-free
//  invariant: the generation changes on the first return, so the second return
//  no longer names the block the pool holds.
// ---------------------------------------------------------------------------
void test_double_return() {
  BlockPool<2u, 16u> pool;
  auto acquired = pool.acquire();
  CHECK(acquired.has_value());
  const BlockHandle handle = acquired.value();

  auto first = pool.release(handle);
  CHECK(first.has_value());

  auto second = pool.release(handle);
  CHECK(!second.has_value());
  CHECK(second.error() == PoolError::stale_handle);

  auto recycled = pool.acquire();
  CHECK(recycled.has_value());
  CHECK(recycled.value().index() == handle.index());
  CHECK(recycled.value().generation() != handle.generation());

  auto stale_return = pool.release(handle);
  CHECK(!stale_return.has_value());
  CHECK(stale_return.error() == PoolError::stale_handle);
  CHECK(pool.owns(recycled.value()));
}

// ---------------------------------------------------------------------------
//  The generation field is 19 bits. After 524287 returns of one slot the value
//  wraps to its initial encoding, so a handle from the first generation aliases
//  the live block. The test records the documented bound rather than pretending
//  the detector is unbounded.
// ---------------------------------------------------------------------------
void test_generation_wrap() {
  BlockPool<1u, 4u> pool;
  auto first = pool.acquire();
  CHECK(first.has_value());
  const BlockHandle original = first.value();
  CHECK(pool.release(original).has_value());

  for (u32 i = 0u; i + 1u < kGenerationModulus; ++i) {
    auto live = pool.acquire();
    CHECK(live.has_value());
    CHECK(pool.release(live.value()).has_value());
  }

  auto aliased = pool.acquire();
  CHECK(aliased.has_value());
  CHECK(aliased.value() == original);
  CHECK(aliased.value().generation() == 1u);
  CHECK(pool.owns(original));
  CHECK(pool.release(aliased.value()).has_value());
}

// ---------------------------------------------------------------------------
//  Ring capacity, duplicate enqueue rejection, and the not-owned error.
// ---------------------------------------------------------------------------
void test_queue_exhaustion_and_duplicate() {
  Pool4x64 pool;
  Queue4 queue(pool);

  std::array<BlockHandle, 4u> handles{};
  for (usize i = 0u; i < handles.size(); ++i) {
    auto acquired = pool.acquire();
    CHECK(acquired.has_value());
    handles[i] = acquired.value();
  }

  CHECK(queue.push(handles[0]).has_value());
  auto duplicate = queue.push(handles[0]);
  CHECK(!duplicate.has_value());
  CHECK(duplicate.error() == QueueError::already_queued);

  CHECK(queue.push(handles[1]).has_value());
  CHECK(queue.push(handles[2]).has_value());
  CHECK(queue.size() == 3u);

  auto full = queue.push(handles[3]);
  CHECK(!full.has_value());
  CHECK(full.error() == QueueError::full);

  auto first = queue.pop();
  CHECK(first.has_value());
  CHECK(first.value() == handles[0]);
  CHECK(pool.release(first.value()).has_value());

  auto returned = queue.push(handles[0]);
  CHECK(!returned.has_value());
  CHECK(returned.error() == QueueError::not_owned);

  CHECK(queue.push(handles[3]).has_value());

  for (usize i = 0u; i < 3u; ++i) {
    auto queued = queue.pop();
    CHECK(queued.has_value());
    CHECK(pool.release(queued.value()).has_value());
  }
  CHECK(queue.empty());

  auto empty = queue.pop();
  CHECK(!empty.has_value());
  CHECK(empty.error() == QueueError::empty);

  auto invalid = queue.push(BlockHandle{});
  CHECK(!invalid.has_value());
  CHECK(invalid.error() == QueueError::invalid_handle);
}

// ---------------------------------------------------------------------------
//  Ownership while queued. A block pushed to the queue is neither free nor
//  checked out to the producer: the queue owns it. The producer may not read
//  it, and may not return it to the free list behind the consumer's back.
//  The three counters must conserve the capacity at every step.
// ---------------------------------------------------------------------------
void test_queued_ownership() {
  Pool4x64 pool;
  Queue4 queue(pool);

  const auto conserved = [&pool]() {
    return pool.free_count() + pool.checked_out_count() +
               pool.queued_count() ==
           Pool4x64::capacity();
  };

  CHECK(conserved());
  auto acquired = pool.acquire();
  CHECK(acquired.has_value());
  const BlockHandle handle = acquired.value();
  CHECK(conserved());

  CHECK(queue.push(handle).has_value());
  CHECK(pool.queued_count() == 1u);
  CHECK(pool.checked_out_count() == 0u);
  CHECK(conserved());

  auto queued_span = pool.data(handle);
  CHECK(!queued_span.has_value());
  CHECK(queued_span.error() == PoolError::queued);

  auto premature_return = pool.release(handle);
  CHECK(!premature_return.has_value());
  CHECK(premature_return.error() == PoolError::queued);

  auto delivered = queue.pop();
  CHECK(delivered.has_value());
  CHECK(pool.queued_count() == 0u);
  CHECK(pool.checked_out_count() == 1u);
  CHECK(conserved());

  CHECK(pool.data(delivered.value()).has_value());
  CHECK(pool.release(delivered.value()).has_value());
  CHECK(conserved());
}

// ---------------------------------------------------------------------------
//  The ring is FIFO. Three handles pushed in order leave in the same order,
//  and each leaves the queue's ownership before it is returned to the pool.
// ---------------------------------------------------------------------------
void test_fifo_order() {
  Pool4x64 pool;
  Queue4 queue(pool);

  std::array<BlockHandle, 3u> handles{};
  for (usize i = 0u; i < handles.size(); ++i) {
    auto acquired = pool.acquire();
    CHECK(acquired.has_value());
    handles[i] = acquired.value();
  }

  for (usize i = 0u; i < handles.size(); ++i) {
    CHECK(queue.push(handles[i]).has_value());
  }
  CHECK(queue.size() == 3u);

  for (usize i = 0u; i < handles.size(); ++i) {
    auto delivered = queue.pop();
    CHECK(delivered.has_value());
    CHECK(delivered.value() == handles[i]);
    CHECK(pool.release(delivered.value()).has_value());
  }
  CHECK(queue.empty());
}

// ---------------------------------------------------------------------------
//  Zero-copy: the payload address does not change when the handle moves
//  through the ring. The bytes are written once and read once.
// ---------------------------------------------------------------------------
void test_zero_copy_round_trip() {
  Pool4x64 pool;
  Queue4 queue(pool);

  auto acquired = pool.acquire();
  CHECK(acquired.has_value());
  const BlockHandle handle = acquired.value();

  auto writable = pool.data(handle);
  CHECK(writable.has_value());
  u8* const address = writable.value().data();
  for (usize i = 0u; i < writable.value().size(); ++i) {
    writable.value()[i] = static_cast<u8>((i * 7u) & 0xFFu);
  }

  CHECK(queue.push(handle).has_value());
  auto delivered = queue.pop();
  CHECK(delivered.has_value());
  CHECK(delivered.value() == handle);

  auto read_only = pool.data(delivered.value());
  CHECK(read_only.has_value());
  CHECK(read_only.value().data() == address);
  for (usize i = 0u; i < read_only.value().size(); ++i) {
    CHECK(read_only.value()[i] == static_cast<u8>((i * 7u) & 0xFFu));
  }

  CHECK(pool.release(delivered.value()).has_value());
  CHECK(queue.empty());
  CHECK(pool.free_count() == Pool4x64::capacity());
}

// ---------------------------------------------------------------------------
//  A long single-threaded run: acquire, fill, publish, consume, verify, return.
//  Every round uses a new generation, so a block returned twice would be seen.
// ---------------------------------------------------------------------------
void test_stress() {
  Pool4x64 pool;
  Queue4 queue(pool);

  for (u32 round = 0u; round < 4096u; ++round) {
    auto acquired = pool.acquire();
    CHECK(acquired.has_value());
    const BlockHandle handle = acquired.value();

    auto writable = pool.data(handle);
    CHECK(writable.has_value());
    u32 expected = 0u;
    for (usize i = 0u; i < writable.value().size(); ++i) {
      const u8 value =
          static_cast<u8>((round + static_cast<u32>(i)) & 0xFFu);
      writable.value()[i] = value;
      expected = (expected * 31u) + static_cast<u32>(value);
    }

    CHECK(queue.push(handle).has_value());
    auto delivered = queue.pop();
    CHECK(delivered.has_value());
    CHECK(delivered.value() == handle);

    auto readable = pool.data(delivered.value());
    CHECK(readable.has_value());
    u32 actual = 0u;
    for (usize i = 0u; i < readable.value().size(); ++i) {
      actual = (actual * 31u) + static_cast<u32>(readable.value()[i]);
    }
    CHECK(actual == expected);
    CHECK(pool.release(delivered.value()).has_value());
  }

  CHECK(queue.empty());
  CHECK(pool.free_count() == Pool4x64::capacity());
}

// ---------------------------------------------------------------------------
//  Priority inheritance: L owns, H blocks and boosts L, M blocks without
//  displacing H, and unlock restores L's base priority while handing the
//  mutex to H.
// ---------------------------------------------------------------------------
void test_priority_inheritance() {
  constexpr TaskId kLow = 3u;
  constexpr TaskId kHigh = 1u;
  constexpr TaskId kMedium = 2u;
  constexpr Priority kLowPriority = 200u;
  constexpr Priority kHighPriority = 10u;
  constexpr Priority kMediumPriority = 100u;

  PriorityMutex mutex;
  CHECK(mutex.owner() == kInvalidTask);
  CHECK(mutex.effective_priority() == kInvalidPriority);

  auto low = mutex.lock(kLow, kLowPriority);
  CHECK(low.has_value());
  CHECK(low.value() == LockOutcome::acquired);
  CHECK(mutex.owner() == kLow);
  CHECK(!mutex.boosted());

  auto high = mutex.lock(kHigh, kHighPriority);
  CHECK(high.has_value());
  CHECK(high.value() == LockOutcome::blocked);
  CHECK(mutex.owner() == kLow);
  CHECK(mutex.effective_priority() == kHighPriority);
  CHECK(mutex.base_priority() == kLowPriority);
  CHECK(mutex.boosted());
  CHECK(mutex.waiter_count() == 1u);

  auto medium = mutex.lock(kMedium, kMediumPriority);
  CHECK(medium.has_value());
  CHECK(medium.value() == LockOutcome::blocked);
  CHECK(mutex.effective_priority() == kHighPriority);
  CHECK(mutex.waiter_count() == 2u);

  auto recursive = mutex.lock(kLow, kLowPriority);
  CHECK(!recursive.has_value());
  CHECK(recursive.error() == MutexError::recursive);

  auto released = mutex.unlock(kLow);
  CHECK(released.has_value());
  CHECK(released.value().next_owner == kHigh);
  CHECK(released.value().restored_priority == kLowPriority);
  CHECK(released.value().inherited_priority == kHighPriority);
  CHECK(mutex.owner() == kHigh);
  CHECK(mutex.base_priority() == kHighPriority);
  CHECK(mutex.effective_priority() == kHighPriority);
  CHECK(!mutex.boosted());

  auto handed = mutex.unlock(kHigh);
  CHECK(handed.has_value());
  CHECK(handed.value().next_owner == kMedium);
  CHECK(handed.value().restored_priority == kHighPriority);
  CHECK(handed.value().inherited_priority == kMediumPriority);
  CHECK(mutex.owner() == kMedium);
  CHECK(mutex.base_priority() == kMediumPriority);

  auto final_release = mutex.unlock(kMedium);
  CHECK(final_release.has_value());
  CHECK(final_release.value().next_owner == kInvalidTask);
  CHECK(final_release.value().restored_priority == kMediumPriority);
  CHECK(final_release.value().inherited_priority == kInvalidPriority);
  CHECK(mutex.owner() == kInvalidTask);
  CHECK(mutex.waiter_count() == 0u);

  auto stray = mutex.unlock(kLow);
  CHECK(!stray.has_value());
  CHECK(stray.error() == MutexError::not_owner);
}

// ---------------------------------------------------------------------------
//  The wait chain is bounded. The ninth waiter is rejected, and cancelling a
//  wait removes it from the handoff order and recomputes the boost.
// ---------------------------------------------------------------------------
void test_wait_chain_bound() {
  PriorityMutex mutex;
  auto owner = mutex.lock(1u, 50u);
  CHECK(owner.has_value());

  for (TaskId task = 2u; task < 10u; ++task) {
    auto waiter = mutex.lock(task, 60u);
    CHECK(waiter.has_value());
    CHECK(waiter.value() == LockOutcome::blocked);
  }
  CHECK(mutex.waiter_count() == PriorityMutex::kMaxWaiters);
  CHECK(mutex.effective_priority() == 50u);

  auto overflow = mutex.lock(10u, 1u);
  CHECK(!overflow.has_value());
  CHECK(overflow.error() == MutexError::chain_full);

  CHECK(mutex.cancel_wait(2u).has_value());
  CHECK(mutex.waiter_count() == 7u);
  CHECK(!mutex.is_waiting(2u));
  CHECK(mutex.is_waiting(3u));

  auto missing = mutex.cancel_wait(2u);
  CHECK(!missing.has_value());
  CHECK(missing.error() == MutexError::not_waiting);

  auto handoff = mutex.unlock(1u);
  CHECK(handoff.has_value());
  CHECK(handoff.value().next_owner == 3u);
  CHECK(handoff.value().restored_priority == 50u);
  CHECK(handoff.value().inherited_priority == 60u);
}

// ---------------------------------------------------------------------------
//  Lost wakeup, demonstrated in both directions. First the correct order:
//  publish, then signal. The consumer latches the signal and re-checks, so it
//  cannot sleep while a block is queued.
// ---------------------------------------------------------------------------
void test_publish_before_signal() {
  Pool4x64 pool;
  Queue4 queue(pool);
  WaitToken token;

  auto acquired = pool.acquire();
  CHECK(acquired.has_value());
  const BlockHandle handle = acquired.value();

  bool asleep = false;
  auto first = queue.pop();
  if (!first.has_value()) {
    asleep = true;
  }
  CHECK(asleep);

  CHECK(queue.push(handle).has_value());
  token.signal();
  CHECK(token.try_consume());
  asleep = false;

  auto delivered = queue.pop();
  CHECK(delivered.has_value());
  CHECK(delivered.value() == handle);
  CHECK(!lost_wakeup(asleep, queue, token));
  CHECK(pool.release(delivered.value()).has_value());
}

// ---------------------------------------------------------------------------
//  Now the failure. The producer signals before it publishes. The consumer
//  consumes the token, re-checks an empty queue, and sleeps. The producer then
//  publishes without a second signal. The test detects the lost wakeup: the
//  consumer is asleep, one block is queued, and no token is pending.
// ---------------------------------------------------------------------------
void test_lost_wakeup() {
  Pool4x64 pool;
  Queue4 queue(pool);
  WaitToken token;

  auto acquired = pool.acquire();
  CHECK(acquired.has_value());
  const BlockHandle handle = acquired.value();

  auto empty = queue.pop();
  CHECK(!empty.has_value());
  CHECK(empty.error() == QueueError::empty);
  CHECK(!token.pending());

  token.signal();
  CHECK(token.try_consume());

  auto recheck = queue.pop();
  CHECK(!recheck.has_value());
  CHECK(recheck.error() == QueueError::empty);

  const bool asleep = true;
  CHECK(queue.push(handle).has_value());
  CHECK(!token.pending());
  CHECK(lost_wakeup(asleep, queue, token));
  CHECK(queue.size() == 1u);
  CHECK(!pool.owns(handle));
  CHECK(pool.queued_count() == 1u);
  CHECK(pool.checked_out_count() == 0u);

  CHECK(!token.try_consume());
  auto late = queue.pop();
  CHECK(late.has_value());
  CHECK(pool.release(late.value()).has_value());
}

}  // namespace

int main() {
  test_handle_layout();
  test_pool_exhaustion_and_release();
  test_double_return();
  test_generation_wrap();
  test_queue_exhaustion_and_duplicate();
  test_queued_ownership();
  test_fifo_order();
  test_zero_copy_round_trip();
  test_stress();
  test_priority_inheritance();
  test_wait_chain_bound();
  test_publish_before_signal();
  test_lost_wakeup();
  return embedded::test::finish("test_ch09");
}