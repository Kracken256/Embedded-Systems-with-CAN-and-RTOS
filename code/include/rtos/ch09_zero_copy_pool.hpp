#pragma once
// ---------------------------------------------------------------------------
//  Chapter 9 — synchronization, ownership, and zero-copy block pools.
//
//  The chapter's invariant is stated once and enforced three times:
//
//    BlockPool       every block is in exactly one of three sets: free,
//                    queued, or checked out to exactly one owner. A handle
//                    carries a slot index and a generation, so a returned
//                    block is not the block a stale handle names.
//    ZeroCopyQueue   a single-producer/single-consumer ring of handles. The
//                    payload is never copied; publication is a release store
//                    of the head, observation an acquire load of the head.
//    PriorityMutex   a non-recursive owner-tracked mutex with a bounded wait
//                    chain. The owner inherits the most urgent waiter's
//                    priority and returns to its base priority on unlock.
//
//  WaitToken is the fourth piece: a binary, latched wake token. A signal that
//  arrives before the consumer sleeps is retained, so the publish-before-signal
//  order cannot turn into a lost wakeup.
//
//  On the target the pool free list is mutated under hal::CriticalSection
//  because several tasks acquire and release. The SPSC ring does not mask
//  interrupts: only the producer writes head_ and only the consumer writes
//  tail_, and the payload slot is ordered by the release/acquire pair. On
//  ARMv7-M the compiler emits a DMB before a release store and after an
//  acquire load; a read-modify-write such as WaitToken::try_consume() becomes
//  an LDREX/STREX loop. The host test is single-threaded and deterministic;
//  the atomics make the protocol observable, not the test concurrent.
//
//  MISRA C++:2023 intent: no dynamic storage, no exceptions, no RTTI, no
//  virtual dispatch, explicit conversions, no pointer arithmetic beyond an
//  array bound, and no reliance on volatile for inter-thread ordering.
// ---------------------------------------------------------------------------

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>

#include "embedded/expected.hpp"
#include "embedded/types.hpp"
#include "hal/sync.hpp"
#include "rtos/scheduler.hpp"

namespace embedded::rtos {

// ---------------------------------------------------------------------------
//  Handle encoding
//
//  A handle is a 32-bit value, not a pointer. Bits [11:0] index the slot,
//  bits [30:12] carry a 19-bit generation, and bit 31 marks a valid handle.
//  The generation is incremented on every release, so a handle that names a
//  block which has since been returned fails the generation check. The index
//  is never used as a pointer, so a forged handle cannot address memory
//  outside the pool's array.
//
//  The split is a design choice, not a constant of nature: 12 index bits cap
//  the pool at 4096 blocks, and the remaining 19 generation bits postpone the
//  ABA alias to 524287 returns of one slot. A larger index field would shorten
//  that period; a smaller pool would lengthen it.
// ---------------------------------------------------------------------------
inline constexpr u32 kHandleValid = 0x8000'0000u;
inline constexpr u32 kHandleIndexMask = 0x0000'0FFFu;
inline constexpr u32 kHandleGenerationMask = 0x7FFF'F000u;
inline constexpr u8 kHandleIndexShift = 12u;
inline constexpr u32 kGenerationModulus = 0x0007'FFFFu;
inline constexpr usize kMaxPoolCapacity = 4096u;

struct BlockHandle {
  u32 raw{0u};

  [[nodiscard]] constexpr bool valid() const noexcept {
    return (raw & kHandleValid) != 0u;
  }

  [[nodiscard]] constexpr usize index() const noexcept {
    return static_cast<usize>(raw & kHandleIndexMask);
  }

  [[nodiscard]] constexpr u32 generation() const noexcept {
    return (raw & kHandleGenerationMask) >> kHandleIndexShift;
  }
};

[[nodiscard]] constexpr bool operator==(BlockHandle lhs,
                                        BlockHandle rhs) noexcept {
  return lhs.raw == rhs.raw;
}

[[nodiscard]] constexpr bool operator!=(BlockHandle lhs,
                                        BlockHandle rhs) noexcept {
  return !(lhs == rhs);
}

[[nodiscard]] constexpr BlockHandle make_block_handle(usize index,
                                                      u32 generation) noexcept {
  return BlockHandle{kHandleValid |
                     ((generation & kGenerationModulus) << kHandleIndexShift) |
                     (static_cast<u32>(index) & kHandleIndexMask)};
}

enum class PoolError : u8 {
  exhausted = 0,
  invalid_handle,
  stale_handle,
  queued,
  not_queued,
};

// ---------------------------------------------------------------------------
//  BlockPool<Capacity, BlockBytes>
//
//  The free list is intrusive: the link lives in the free block itself, so the
//  pool needs no separate index array and no allocation. A LIFO free list is
//  intentional; block selection is not part of the ownership contract.
//
//  Every block is in exactly one of three states: free, queued, or checked out
//  to one task. acquire() moves free to checked out, transfer_to_queue() moves
//  checked out to queued, transfer_from_queue() moves queued back to checked
//  out, and release() moves checked out to free. release() of a queued handle
//  fails, so a producer cannot hand the queue's block to the free list behind
//  the consumer's back.
//
//  Every public operation that touches the free list runs in a critical
//  section. The payload span returned by data() is valid only while the handle
//  is checked out; the caller must not retain it across release().
// ---------------------------------------------------------------------------
template <usize Capacity, usize BlockBytes>
class BlockPool {
  enum class BlockState : u8 { free = 0, checked_out = 1, queued = 2 };

  static constexpr u16 kNoBlock = 0xFFFFu;

  struct Block {
    std::array<u8, BlockBytes> bytes{};
    u16 next_free{kNoBlock};
    u32 generation{1u};
    BlockState state{BlockState::free};
  };

 public:
  static_assert(Capacity > 0u, "a block pool needs at least one block");
  static_assert(Capacity <= kMaxPoolCapacity,
                "the handle index field holds at most 4096 slots");
  static_assert(BlockBytes > 0u, "a block pool needs a non-empty payload");

  using Handle = BlockHandle;

  BlockPool() noexcept {
    for (usize i = 0u; i < Capacity; ++i) {
      blocks_[i].next_free = static_cast<u16>(i + 1u);
      blocks_[i].generation = 1u;
      blocks_[i].state = BlockState::free;
    }
    blocks_[Capacity - 1u].next_free = kNoBlock;
    free_head_ = 0u;
    free_count_ = static_cast<u16>(Capacity);
    checked_out_ = 0u;
    queued_ = 0u;
  }

  BlockPool(const BlockPool&) = delete;
  BlockPool& operator=(const BlockPool&) = delete;

  [[nodiscard]] static constexpr usize capacity() noexcept { return Capacity; }

  [[nodiscard]] Expected<BlockHandle, PoolError> acquire() noexcept {
    hal::CriticalSection guard{};
    if (free_head_ == kNoBlock) {
      return unexpected(PoolError::exhausted);
    }
    const usize index = static_cast<usize>(free_head_);
    Block& block = blocks_[index];
    free_head_ = block.next_free;
    block.next_free = kNoBlock;
    block.state = BlockState::checked_out;
    --free_count_;
    ++checked_out_;
    return make_block_handle(index, block.generation);
  }

  [[nodiscard]] Expected<void, PoolError> release(BlockHandle handle) noexcept {
    if (!handle.valid()) {
      return unexpected(PoolError::invalid_handle);
    }
    const usize index = handle.index();
    if (index >= Capacity) {
      return unexpected(PoolError::invalid_handle);
    }
    hal::CriticalSection guard{};
    Block& block = blocks_[index];
    if (block.state == BlockState::queued) {
      return unexpected(PoolError::queued);
    }
    if (block.state != BlockState::checked_out ||
        block.generation != handle.generation()) {
      return unexpected(PoolError::stale_handle);
    }
    block.state = BlockState::free;
    block.generation = next_generation(block.generation);
    block.next_free = free_head_;
    free_head_ = static_cast<u16>(index);
    --checked_out_;
    ++free_count_;
    return {};
  }

  [[nodiscard]] Expected<void, PoolError>
  transfer_to_queue(BlockHandle handle) noexcept {
    if (!handle.valid()) {
      return unexpected(PoolError::invalid_handle);
    }
    const usize index = handle.index();
    if (index >= Capacity) {
      return unexpected(PoolError::invalid_handle);
    }
    hal::CriticalSection guard{};
    Block& block = blocks_[index];
    if (block.state == BlockState::queued) {
      return unexpected(PoolError::queued);
    }
    if (block.state != BlockState::checked_out ||
        block.generation != handle.generation()) {
      return unexpected(PoolError::stale_handle);
    }
    block.state = BlockState::queued;
    --checked_out_;
    ++queued_;
    return {};
  }

  [[nodiscard]] Expected<BlockHandle, PoolError>
  transfer_from_queue(BlockHandle handle) noexcept {
    if (!handle.valid()) {
      return unexpected(PoolError::invalid_handle);
    }
    const usize index = handle.index();
    if (index >= Capacity) {
      return unexpected(PoolError::invalid_handle);
    }
    hal::CriticalSection guard{};
    Block& block = blocks_[index];
    if (block.state != BlockState::queued ||
        block.generation != handle.generation()) {
      return unexpected(PoolError::not_queued);
    }
    block.state = BlockState::checked_out;
    --queued_;
    ++checked_out_;
    return handle;
  }

  [[nodiscard]] Expected<std::span<u8>, PoolError>
  data(BlockHandle handle) noexcept {
    if (!handle.valid()) {
      return unexpected(PoolError::invalid_handle);
    }
    const usize index = handle.index();
    if (index >= Capacity) {
      return unexpected(PoolError::invalid_handle);
    }
    hal::CriticalSection guard{};
    Block& block = blocks_[index];
    if (block.state == BlockState::queued) {
      return unexpected(PoolError::queued);
    }
    if (block.state != BlockState::checked_out ||
        block.generation != handle.generation()) {
      return unexpected(PoolError::stale_handle);
    }
    return std::span<u8>(block.bytes.data(), block.bytes.size());
  }

  [[nodiscard]] Expected<std::span<const u8>, PoolError>
  data(BlockHandle handle) const noexcept {
    if (!handle.valid()) {
      return unexpected(PoolError::invalid_handle);
    }
    const usize index = handle.index();
    if (index >= Capacity) {
      return unexpected(PoolError::invalid_handle);
    }
    hal::CriticalSection guard{};
    const Block& block = blocks_[index];
    if (block.state == BlockState::queued) {
      return unexpected(PoolError::queued);
    }
    if (block.state != BlockState::checked_out ||
        block.generation != handle.generation()) {
      return unexpected(PoolError::stale_handle);
    }
    return std::span<const u8>(block.bytes.data(), block.bytes.size());
  }

  [[nodiscard]] bool owns(BlockHandle handle) const noexcept {
    if (!handle.valid()) {
      return false;
    }
    const usize index = handle.index();
    if (index >= Capacity) {
      return false;
    }
    hal::CriticalSection guard{};
    const Block& block = blocks_[index];
    return block.state == BlockState::checked_out &&
           block.generation == handle.generation();
  }

  [[nodiscard]] usize free_count() const noexcept {
    hal::CriticalSection guard{};
    return static_cast<usize>(free_count_);
  }

  [[nodiscard]] usize checked_out_count() const noexcept {
    hal::CriticalSection guard{};
    return static_cast<usize>(checked_out_);
  }

  [[nodiscard]] usize queued_count() const noexcept {
    hal::CriticalSection guard{};
    return static_cast<usize>(queued_);
  }

 private:
  [[nodiscard]] static constexpr u32 next_generation(u32 generation) noexcept {
    const u32 next = (generation + 1u) & kGenerationModulus;
    return next == 0u ? 1u : next;
  }

  std::array<Block, Capacity> blocks_{};
  u16 free_head_{kNoBlock};
  u16 free_count_{0u};
  u16 checked_out_{0u};
  u16 queued_{0u};
};

enum class QueueError : u8 {
  full = 0,
  empty,
  invalid_handle,
  not_owned,
  already_queued,
  not_queued,
};

// ---------------------------------------------------------------------------
//  ZeroCopyQueue<Pool, Depth>
//
//  Depth is the storage size and must be a power of two. One slot is reserved
//  to distinguish full from empty, so the usable depth is Depth - 1. Exactly
//  one producer calls push() and exactly one consumer calls pop(). The queue
//  holds handles, never payload bytes, so a transfer copies four bytes and
//  leaves the block where it was.
//
//  The bitmap rejects a second enqueue of a handle that is already in the
//  ring. It is keyed by slot index and sized from Pool::capacity(), so the
//  guard is O(1) and adds one bit per pool block. The generation check in the
//  pool remains the authority for a handle that has been returned and reused.
// ---------------------------------------------------------------------------
template <typename Pool, usize Depth>
class ZeroCopyQueue {
  static_assert(Depth >= 2u, "a queue needs at least two storage slots");
  static_assert((Depth & (Depth - 1u)) == 0u,
                "a queue depth must be a power of two");
  static_assert(Pool::capacity() > 0u, "the pool must have at least one block");
  static_assert(Pool::capacity() <= kMaxPoolCapacity,
                "the queue bitmap is sized for at most 4096 blocks");

  static constexpr usize kBitmapWords = (Pool::capacity() + 31u) / 32u;
  static constexpr u32 kIndexMask = static_cast<u32>(Depth - 1u);

 public:
  explicit ZeroCopyQueue(Pool& pool) noexcept : pool_(&pool) {
    for (usize i = 0u; i < kBitmapWords; ++i) {
      queued_[i].store(0u, std::memory_order_relaxed);
    }
  }

  ZeroCopyQueue(const ZeroCopyQueue&) = delete;
  ZeroCopyQueue& operator=(const ZeroCopyQueue&) = delete;

  [[nodiscard]] Expected<void, QueueError> push(BlockHandle handle) noexcept {
    if (!handle.valid()) {
      return unexpected(QueueError::invalid_handle);
    }
    const usize index = handle.index();
    if (index >= Pool::capacity()) {
      return unexpected(QueueError::invalid_handle);
    }

    const u32 head = head_.load(std::memory_order_relaxed);
    const u32 next = (head + 1u) & kIndexMask;
    if (next == tail_.load(std::memory_order_acquire)) {
      return unexpected(QueueError::full);
    }

    const u32 bit = bit_mask(index);
    const u32 previous =
        queued_[word_index(index)].fetch_or(bit, std::memory_order_relaxed);
    if ((previous & bit) != 0u) {
      return unexpected(QueueError::already_queued);
    }

    const auto transferred = pool_->transfer_to_queue(handle);
    if (!transferred.has_value()) {
      queued_[word_index(index)].fetch_and(
          ~bit, std::memory_order_relaxed);
      return unexpected(QueueError::not_owned);
    }

    slots_[head] = handle;
    head_.store(next, std::memory_order_release);
    return {};
  }

  [[nodiscard]] Expected<BlockHandle, QueueError> pop() noexcept {
    const u32 tail = tail_.load(std::memory_order_relaxed);
    if (tail == head_.load(std::memory_order_acquire)) {
      return unexpected(QueueError::empty);
    }
    const BlockHandle handle = slots_[tail];
    tail_.store((tail + 1u) & kIndexMask, std::memory_order_release);

    const usize index = handle.index();
    const u32 bit = bit_mask(index);
    queued_[word_index(index)].fetch_and(~bit, std::memory_order_relaxed);

    const auto transferred = pool_->transfer_from_queue(handle);
    if (!transferred.has_value()) {
      return unexpected(QueueError::not_queued);
    }
    return handle;
  }

  [[nodiscard]] usize size() const noexcept {
    const u32 head = head_.load(std::memory_order_acquire);
    const u32 tail = tail_.load(std::memory_order_acquire);
    return static_cast<usize>(
        (head + static_cast<u32>(Depth) - tail) & kIndexMask);
  }

  [[nodiscard]] bool empty() const noexcept { return size() == 0u; }

  [[nodiscard]] constexpr usize capacity() const noexcept { return Depth - 1u; }

 private:
  [[nodiscard]] static constexpr usize word_index(usize index) noexcept {
    return index / 32u;
  }

  [[nodiscard]] static constexpr u32 bit_mask(usize index) noexcept {
    return 1u << (static_cast<u32>(index) % 32u);
  }

  Pool* pool_;
  std::array<BlockHandle, Depth> slots_{};
  std::array<std::atomic<u32>, kBitmapWords> queued_{};
  std::atomic<u32> head_{0u};
  std::atomic<u32> tail_{0u};
};

// ---------------------------------------------------------------------------
//  WaitToken
//
//  A binary, latched token. signal() is a release store; try_consume() is an
//  acquire read-modify-write that returns true exactly once per signal. A
//  consumer that checks the predicate, sees it false, and then consumes a
//  token must re-check the predicate before sleeping. Because the producer
//  publishes before it signals, the re-check sees the published item whenever
//  the token was signalled for it. Coalescing two signals into one token is
//  safe for a level predicate such as "queue not empty"; it is not safe for a
//  counted event where every edge carries a distinct payload.
// ---------------------------------------------------------------------------
class WaitToken {
 public:
  WaitToken() noexcept = default;

  WaitToken(const WaitToken&) = delete;
  WaitToken& operator=(const WaitToken&) = delete;

  void signal() noexcept {
    pending_.store(1u, std::memory_order_release);
  }

  [[nodiscard]] bool try_consume() noexcept {
    return pending_.exchange(0u, std::memory_order_acq_rel) != 0u;
  }

  [[nodiscard]] bool pending() const noexcept {
    return pending_.load(std::memory_order_acquire) != 0u;
  }

 private:
  std::atomic<u32> pending_{0u};
};

// ---------------------------------------------------------------------------
//  PriorityMutex
//
//  A non-recursive mutex with owner tracking and a compile-time bounded wait
//  chain. lock() either acquires, reports recursive use, or registers the
//  caller as a waiter and returns blocked; the caller is then blocked by the
//  kernel. The owner runs at the most urgent priority among its base priority
//  and every waiter's priority. unlock() hands the mutex to the most urgent
//  waiter and reports the priority the releasing task returns to, so the
//  restore is observable rather than implied.
//
//  The model does not suspend a host thread. It records the kernel decision:
//  blocked means the scheduler would remove the task from the ready list. The
//  wait chain is bounded by kMaxWaiters; a chain that would exceed the bound is
//  rejected with chain_full instead of growing without limit.
// ---------------------------------------------------------------------------
enum class MutexError : u8 {
  invalid_task = 0,
  recursive,
  chain_full,
  already_waiting,
  not_owner,
  not_waiting,
};

enum class LockOutcome : u8 { acquired = 0, blocked = 1 };

inline constexpr Priority kInvalidPriority = 0xFFu;

struct UnlockReport {
  TaskId next_owner{kInvalidTask};
  Priority restored_priority{kInvalidPriority};
  Priority inherited_priority{kInvalidPriority};
};

class PriorityMutex {
 public:
  static constexpr usize kMaxWaiters = 8u;

  PriorityMutex() noexcept = default;

  PriorityMutex(const PriorityMutex&) = delete;
  PriorityMutex& operator=(const PriorityMutex&) = delete;

  [[nodiscard]] Expected<LockOutcome, MutexError>
  lock(TaskId task, Priority priority) noexcept {
    if (task == kInvalidTask) {
      return unexpected(MutexError::invalid_task);
    }
    if (owner_ == task) {
      return unexpected(MutexError::recursive);
    }
    if (owner_ == kInvalidTask) {
      owner_ = task;
      owner_base_ = priority;
      owner_effective_ = priority;
      return LockOutcome::acquired;
    }
    const usize count = static_cast<usize>(waiter_count_);
    for (usize i = 0u; i < count; ++i) {
      if (waiters_[i].task == task) {
        return unexpected(MutexError::already_waiting);
      }
    }
    if (count >= kMaxWaiters) {
      return unexpected(MutexError::chain_full);
    }
    waiters_[count] = Waiter{task, priority};
    waiter_count_ = static_cast<u8>(count + 1u);
    recompute_effective();
    return LockOutcome::blocked;
  }

  [[nodiscard]] Expected<UnlockReport, MutexError> unlock(TaskId task) noexcept {
    if (task == kInvalidTask || owner_ != task) {
      return unexpected(MutexError::not_owner);
    }
    UnlockReport report{};
    report.restored_priority = owner_base_;

    if (waiter_count_ == 0u) {
      owner_ = kInvalidTask;
      owner_base_ = kInvalidPriority;
      owner_effective_ = kInvalidPriority;
      return report;
    }

    const usize next = most_urgent_waiter();
    const Waiter waiter = waiters_[next];
    remove_waiter(next);
    owner_ = waiter.task;
    owner_base_ = waiter.priority;
    recompute_effective();

    report.next_owner = owner_;
    report.inherited_priority = owner_effective_;
    return report;
  }

  [[nodiscard]] Expected<void, MutexError> cancel_wait(TaskId task) noexcept {
    if (task == kInvalidTask) {
      return unexpected(MutexError::invalid_task);
    }
    const usize count = static_cast<usize>(waiter_count_);
    for (usize i = 0u; i < count; ++i) {
      if (waiters_[i].task == task) {
        remove_waiter(i);
        recompute_effective();
        return {};
      }
    }
    return unexpected(MutexError::not_waiting);
  }

  [[nodiscard]] TaskId owner() const noexcept { return owner_; }

  [[nodiscard]] Priority base_priority() const noexcept { return owner_base_; }

  [[nodiscard]] Priority effective_priority() const noexcept {
    return owner_effective_;
  }

  [[nodiscard]] bool boosted() const noexcept {
    return owner_ != kInvalidTask && owner_effective_ < owner_base_;
  }

  [[nodiscard]] usize waiter_count() const noexcept {
    return static_cast<usize>(waiter_count_);
  }

  [[nodiscard]] bool is_waiting(TaskId task) const noexcept {
    const usize count = static_cast<usize>(waiter_count_);
    for (usize i = 0u; i < count; ++i) {
      if (waiters_[i].task == task) {
        return true;
      }
    }
    return false;
  }

 private:
  struct Waiter {
    TaskId task{kInvalidTask};
    Priority priority{0u};
  };

  [[nodiscard]] usize most_urgent_waiter() const noexcept {
    const usize count = static_cast<usize>(waiter_count_);
    usize best = 0u;
    for (usize i = 1u; i < count; ++i) {
      if (waiters_[i].priority < waiters_[best].priority) {
        best = i;
      }
    }
    return best;
  }

  void remove_waiter(usize position) noexcept {
    const usize count = static_cast<usize>(waiter_count_);
    for (usize i = position; i + 1u < count; ++i) {
      waiters_[i] = waiters_[i + 1u];
    }
    waiters_[count - 1u] = Waiter{};
    waiter_count_ = static_cast<u8>(count - 1u);
  }

  void recompute_effective() noexcept {
    if (owner_ == kInvalidTask) {
      owner_effective_ = kInvalidPriority;
      return;
    }
    Priority effective = owner_base_;
    const usize count = static_cast<usize>(waiter_count_);
    for (usize i = 0u; i < count; ++i) {
      if (waiters_[i].priority < effective) {
        effective = waiters_[i].priority;
      }
    }
    owner_effective_ = effective;
  }

  TaskId owner_{kInvalidTask};
  Priority owner_base_{kInvalidPriority};
  Priority owner_effective_{kInvalidPriority};
  u8 waiter_count_{0u};
  std::array<Waiter, kMaxWaiters> waiters_{};
};

}  // namespace embedded::rtos