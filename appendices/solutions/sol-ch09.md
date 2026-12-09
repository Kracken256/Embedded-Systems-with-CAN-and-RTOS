### Chapter 9 — Synchronization, Zero-Copy Pools

#### Exercise 1 — Conservation and sizing

The ring reserves one slot to distinguish full from empty, so its usable depth is

$$
D_u = D - 1 = 8 - 1 = 7\ \text{handles}.
$$

The mean number of blocks in flight follows from Little's law:

$$
L = \lambda W = 8000\ \text{s}^{-1} \times 400\times10^{-6}\ \text{s}
= 3.2\ \text{blocks}.
$$

The deterministic pool minimum adds one block to the ceiling of the mean occupancy, because the block being acquired or released is not part of the steady-state in-flight count:

$$
N_{\min} = \left\lceil \lambda W_{\max} \right\rceil + 1
= \left\lceil 3.2 \right\rceil + 1 = 4 + 1 = 5\ \text{blocks}.
$$

The independent-occupancy model gives the exhaustion probability:

$$
P_{\text{exhaust}} = u^N = 0.75^{12}
= 0.031676\ldots \approx 3.17\%.
$$

The quantities are collected below.

| Quantity | Formula | Value |
| :------- | :------ | :---- |
| usable ring depth | \(D - 1\) | 7 handles |
| mean blocks in flight | \(\lambda W\) | 3.2 blocks |
| deterministic pool minimum | \(\lceil \lambda W \rceil + 1\) | 5 blocks |
| blocks above the minimum | \(N - N_{\min}\) | 7 blocks |
| cost of the extra blocks | \(7 \times 76\) | 532 B |
| total pool footprint | \(12 \times 76 + 8\) | 920 B |
| exhaustion probability | \(0.75^{12}\) | 3.17% |

Twelve blocks exceed the deterministic minimum by seven, so the pool itself is sufficient for the stated mean load. Two qualifications matter. First, the ring depth is the tighter constraint: only seven handles can be queued at once, so a burst that acquires more than seven blocks cannot publish all of them until the consumer drains the ring. If all twelve blocks may legitimately be outstanding, the ring must be enlarged to \(D = 16\), whose usable depth is 15. Second, the independent model predicts a 3.17% chance that all twelve blocks are in use, which is too high for a protection path that must not drop a sample. If the loss budget is one percent, the pool needs

$$
N \ge \left\lceil \frac{\ln 0.01}{\ln 0.75} \right\rceil
= \left\lceil \frac{-4.60517}{-0.28768} \right\rceil
= \left\lceil 16.008 \right\rceil = 17\ \text{blocks}.
$$

Seventeen blocks cost \(17 \times 76 + 8 = 1300\) bytes, or 380 bytes more than twelve. If the loss budget is five percent, eleven blocks suffice (\(0.75^{11} = 4.22\%\)). The sizing decision is therefore a loss-budget decision, not a property of the conservation law: conservation says the pool cannot lose a block it owns, not that it owns enough blocks.

#### Exercise 2 — Handle decode

Evaluate the word field by field:

$$
\begin{aligned}
\text{raw} &= \mathtt{0x8000\_0000} \mid (\mathtt{0x2A} \ll 12) \mid \mathtt{0x0B5} \\
&= \mathtt{0x8000\_0000} \mid \mathtt{0x0002\_A000} \mid \mathtt{0x0000\_00B5} \\
&= \mathtt{0x8002\_A0B5}.
\end{aligned}
$$

The decode uses the masks defined by the header:

$$
\text{valid} = (\text{raw} \gg 31) \mathbin{\&} 1 = 1,
$$

$$
\text{index} = \text{raw} \mathbin{\&} \mathtt{0x0FFF} = \mathtt{0x0B5} = 181,
$$

$$
\text{generation} = (\text{raw} \gg 12) \mathbin{\&} \mathtt{0x7FFFF}
= \mathtt{0x2A} = 42.
$$

| Field | Mask | Value | Meaning |
| :---- | :--- | :---- | :------ |
| valid | `0x8000_0000` | 1 | live handle, not the null handle |
| generation | `0x7FFF_F000`, shifted right 12 | 42 | the slot has been returned 41 times |
| index | `0x0000_0FFF` | 181 | names slot 181 of the pool array |

For a pool with 64 blocks, the valid bit passes but the index test fails, because \(181 \ge 64\). The operation returns

```text
PoolError::invalid_handle
```

before it reads the block state or compares the generation. The index is a capability, and the range check is the first gate that makes it safe.

For a pool with at least 182 blocks, the remaining checks are:

1. the block state is `checked_out`; a free block returns `stale_handle`, a queued block returns `queued`;
2. the block generation equals 42; any other value returns `stale_handle`.

The generation field holds 19 bits, so the counter has \(2^{19} - 1 = 524287\) distinct nonzero values. Starting from generation 42, the counter reaches 1 after

$$
524287 - 42 + 1 = 524246\ \text{returns},
$$

and the original value 42 reappears after exactly 524287 returns. At that instant a retained handle with generation 42 is indistinguishable from a freshly acquired handle for the same slot. If the block is checked out, the pool accepts the stale handle and the ABA alias has occurred; if the block is free, the pool returns `stale_handle`; if it is queued, the pool returns `queued`. The alias is the documented limit of the generation defence, not a violation of it: the design promises detection within the wrap horizon, and the test exercises the boundary so the promise is visible.

#### Exercise 3 — Mutex timeout and restore

The timeout is a kernel policy layered on the existing mutex. `PriorityMutex::cancel_wait(task)` removes a registered waiter and recomputes the owner's effective priority. A timer expiry calls it; the waiting task, when it next runs, observes that it is no longer in the waiter array and reports a timeout to its caller. No new mutex state is needed, because the mutex's job is to say who owns the lock and who is waiting, not to measure ticks.

The host test uses three tasks and a fixed event order. The owner runs at priority 6, the high waiter at priority 1, and the medium waiter at priority 3. A lower number is more urgent.

| Event | Owner base | Owner effective | Waiters | Assertion |
| :---- | :--------- | :-------------- | :------ | :-------- |
| owner locks | 6 | 6 | none | `lock(10, 6) == acquired` |
| high locks | 6 | 1 | 20 | `lock(20, 1) == blocked`, `boosted()` |
| medium locks | 6 | 1 | 20, 30 | effective stays 1 |
| high times out | 6 | 3 | 30 | `cancel_wait(20)` succeeds, effective is 3 |
| medium times out | 6 | 6 | none | `boosted()` is false |
| owner unlocks | — | — | none | restore report is 6, next owner invalid |

The test body follows the table directly:

```cpp
PriorityMutex mutex;

CHECK(mutex.lock(10u, 6u).value() == LockOutcome::acquired);
CHECK(mutex.lock(20u, 1u).value() == LockOutcome::blocked);
CHECK(mutex.effective_priority() == 1u);
CHECK(mutex.boosted());

CHECK(mutex.lock(30u, 3u).value() == LockOutcome::blocked);
CHECK(mutex.effective_priority() == 1u);

CHECK(mutex.cancel_wait(20u).has_value());
CHECK(!mutex.is_waiting(20u));
CHECK(mutex.effective_priority() == 3u);

CHECK(mutex.cancel_wait(30u).has_value());
CHECK(mutex.effective_priority() == 6u);
CHECK(!mutex.boosted());
CHECK(mutex.waiter_count() == 0u);

auto report = mutex.unlock(10u);
CHECK(report.has_value());
CHECK(report.value().restored_priority == 6u);
CHECK(report.value().next_owner == kInvalidTask);
CHECK(report.value().inherited_priority == kInvalidPriority);
```

The proof has three parts. First, the boost is recomputed from the remaining waiters, not from a cached maximum: after the priority-1 waiter cancels, the owner falls back to the priority-3 waiter rather than staying at 1. Second, a timed-out waiter cannot become the owner later, because `cancel_wait()` removes its entry before returning; an `unlock()` after both cancellations reports `next_owner == kInvalidTask`, and a stale `unlock(20u)` returns `not_owner`. Third, the restore is explicit: `restored_priority` is the owner's base priority, so the caller has the value it needs to reprogram the kernel's priority field. A test that only checked `effective_priority() == base` after unlock would miss a mutex that restored the field but reported the wrong value, or reported the right value but left the kernel at the inherited level.

The failure injection is one line in `cancel_wait()`: remove the `recompute_effective()` call. The high waiter's cancellation then leaves the owner at priority 1, the assertion `effective_priority() == 3u` fails, and the test names the missing recomputation. A second injection removes the `remove_waiter()` call; `is_waiting(20u)` stays true and the later `unlock()` hands the mutex to the timed-out task, which the `next_owner` assertion catches.

The wait-chain bound is part of the timing argument for two reasons. Operationally, `recompute_effective()` and `most_urgent_waiter()` scan the waiter array, so an unbounded array would make the unlock path's execution time grow with load; at `kMaxWaiters = 8` the scan is a fixed eight comparisons, and the inheritance cost is a constant in the response-time recurrence. Structurally, the bound caps the number of wait-for edges incident on one mutex, so the blocking term \(B_i\) is a finite sum over the mutexes in the task set. A ninth waiter is rejected with `chain_full`; that is a deliberate design limit, not an implementation detail. An unbounded chain can hide a deadlock or make the blocking term a function of the number of tasks, and then the response-time claim of Chapter 8 no longer holds.

#### Exercise 4 — Lost-wakeup diagnosis

The trace has two defects that reinforce each other. The first is ordering: the producer signals the token before the handle publication is visible, so the consumer can consume the signal, load the head with acquire semantics, and still read the old value. The second is liveness: a binary token is an edge, not a count. After the consumer consumes the token for the first block, a second publication without a second signal leaves the consumer asleep with a non-empty queue. The consumer must drain the queue after a wake, and the producer must signal after every successful push; either rule alone leaves a window.

The broken sequence is:

```text
consumer: pop() -> empty
producer: signal()
consumer: try_consume() -> true, token now empty
consumer: pop() -> empty (head not published or not acquired)
consumer: sleep
producer: push(H1), no signal
state:     asleep = true, queue non-empty, token empty
```

The corrected sequence publishes first, signals second, and drains on wake:

```text
producer: fill H1
producer: push(H1)          release-store the head after the slot write
producer: signal()          release-store the token
consumer: pop()             acquire-load the head, observe H1
consumer: process H1
consumer: pop()             keep draining until empty
consumer: try_consume()     consume one token, re-test
consumer: sleep             only if the queue is still empty
```

The exact host predicate is the one in the chapter test:

$$
\text{lost} = \text{asleep} \land (\text{queue.size} > 0)
\land \lnot \text{token.pending}.
$$

A normal empty queue has `queue.size() == 0`, so the predicate is false whether the consumer is asleep or awake. A correctly signalled non-empty queue has `token.pending() == true`, so the predicate is also false. The failure case is the only one with all three terms true: the consumer is asleep, work is queued, and no wakeup is pending. The assertions are:

```cpp
CHECK(asleep);
CHECK(queue.size() == 1u);
CHECK(!token.pending());
CHECK(lost_wakeup(asleep, queue, token));
```

The one-line change that makes the test fail before the fix is to reverse the two operations in the correct-order test:

```cpp
token.signal();
CHECK(queue.push(handle).has_value());
```

The consumer consumes the token, re-tests an empty queue, and sleeps; the later push leaves the block queued with no pending token. The `CHECK(lost_wakeup(asleep, queue, token))` that follows the push now reports the defect. In production the fix has three parts, not one: the producer's head store must be a release after the slot write, the consumer's head load must be an acquire before the slot read, and the consumer must loop over `pop()` after a wake rather than processing exactly one item per token. The latch removes the test-to-sleep race; the drain removes the one-token-per-item assumption; the publish-before-signal order removes the signal-to-data race.

#### Exercise 5 — Multi-producer pool

The single-producer ring has one writer for `head_`, and that is the property the release/acquire proof depends on. Adding a second producer breaks it at the head update. Two producers can read the same head value \(h\), both compute \(h+1\), and both store it:

| Step | Producer A | Producer B | `head_` | `slots_[h]` |
| :--- | :--------- | :--------- | :------ | :---------- |
| 1 | load head = h | | h | old |
| 2 | | load head = h | h | old |
| 3 | write A's handle | | h | A |
| 4 | | write B's handle | h | B, A lost |
| 5 | store h+1 | | h+1 | B |
| 6 | | store h+1 | h+1 | B |

One handle is lost and one slot is overwritten. Making the store a `fetch_add` or a compare-exchange is not sufficient by itself: a producer that reserves a slot can be preempted before writing it, while a second producer reserves the next slot and publishes; the consumer can then observe a head that covers a slot whose payload has not been written. The reservation and the publication must be separated, or the whole push must be serialized.

For this chapter's Cortex-M target, the simplest correct change is to put the entire push under `hal::CriticalSection`: the head check, the queue bitmap set, the pool transfer, the slot write, and the head store. The free list already uses a critical section for `acquire()` and `release()`, and the push is a handful of instructions, so the added latency is the same order as the pool operation. The consumer's `pop()` keeps its acquire load, and the release store on the head remains for the boundary where the consumer is not masked by the producer's critical section. The alternative is a bounded MPMC ring with a reservation counter and a separate publication counter: producers reserve with `fetch_add`, write their slot, and publish in ticket order behind a per-slot sequence number; the consumer advances only over published slots. That is lock-free but needs two counters, per-slot sequence state, and a careful wrap proof. The critical section is the right trade for a 10 kHz ISR on a single-core M4.

The generation check is unchanged and still detects a double return. `release()` increments the block's generation under the same pool critical section, no matter which producer calls it. A second return of the same handle, from either producer, fails the generation comparison with `stale_handle`; a handle retained across a re-acquire fails the same check. The generation is per block, not per producer, so adding a producer does not weaken the double-free detector.

The wait-chain bound does not change, because it bounds tasks waiting on a `PriorityMutex`, not producers pushing handles. If the two producers share a mutex, the bound still applies per mutex and the ninth waiter is still rejected with `chain_full`; the task set must be sized so that the bound is not reached in normal operation. The pool capacity does change in its inputs, not in its invariant. With two channels each acquiring at 8 kHz and holding a block for 400 microseconds,

$$
\lambda_{\text{total}} = \lambda_1 + \lambda_2 = 16000\ \text{s}^{-1},
$$

$$
L = \lambda_{\text{total}} W = 16000 \times 400\times10^{-6} = 6.4\ \text{blocks},
$$

$$
N_{\min} = \left\lceil 6.4 \right\rceil + 1 = 8\ \text{blocks}.
$$

Twelve blocks still clear the deterministic minimum, but the ring's usable depth of seven is now below the mean in-flight count, so the ring becomes the limiting resource before the pool does. Increase \(D\) to 16 (usable 15) or 32, and keep the conservation law \(F + O + Q = N\) as the postcondition after every push, pop, acquire, and release. The law itself is unchanged: a second producer changes the arrival rate and the contention, not the number of states a block can occupy.