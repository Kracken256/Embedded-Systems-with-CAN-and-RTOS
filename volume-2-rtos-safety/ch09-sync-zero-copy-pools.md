## Synchronization, Zero-Copy Pools

::: {.chaptermeta}
Chapter 9 of 37 · Volume II · test_ch09
:::

At 02:14 a battery-management unit on a test bench stopped tripping. The protection task, the highest-priority task in the system, was still running: its trace showed the same loop, ten thousand times a second, waking from a doorbell, finding no sample, and waking again. The ADC interrupt was also running, filling a block and signalling the doorbell every hundred microseconds. Between them, not one sample reached the overcurrent check. The pack stayed connected through a 300 A load step, the logger that kicks the watchdog never ran, and the MCU reset every 240 ms. The defect was not in the ADC, the scheduler, or the watchdog. The producer had published a buffer that the consumer had already returned, and the pool had handed the same buffer to two owners.

::: {.designcard title="Core invariant"}
A buffer has exactly one owner at every instant: free, queued, or checked out. The handoff is a release/acquire publication of an index handle, and a wakeup is valid only after the data it announces is visible.
:::

The target is a Cortex-M4F running a fixed-priority preemptive kernel with the CMSIS priority convention: a numerically lower value is more urgent. The model is header-only C++20, testable on the host, free of exceptions, RTTI, heap allocation, and virtual dispatch. The three types are `BlockPool`, `ZeroCopyQueue`, and `PriorityMutex`; a small `WaitToken` carries the latched wakeup. The chapter derives the ownership invariant, proves the lost-wakeup protocol, bounds priority inversion, and turns each argument into a host test.

### Learning Objectives

By the end of this chapter the reader can:

1. State the three-state ownership invariant \(F + O + Q = N\), trace every transition, and explain why a release of a queued block must fail rather than silently return it to the free list.
2. Decode the 32-bit block handle into a 12-bit slot index, a 19-bit generation, and a valid bit, and compute the number of returns after which a stale handle can alias a live block.
3. Map the queue's release/acquire pair onto ARMv7-M `DMB` and `LDREX`/`STREX`, and explain why the free list needs a critical section while the single-producer/single-consumer ring does not mask interrupts.
4. Derive the lost-wakeup condition as an interleaving of test, signal, publish, and sleep, and show that publish-before-signal plus a re-check after consuming the token removes it.
5. Derive the priority-inheritance boost \(P_{\text{eff}}(o) = \min(P_o, \min_{w} P_w)\) and the blocking bound \(B_i\), and explain what unlock must restore and why an unbounded wait chain is a timing defect.
6. Implement and test `BlockPool`, `ZeroCopyQueue`, and `PriorityMutex`, and diagnose a stale-handle livelock from the ownership counters and the handle generation.

### The Problem

#### Problem — the battery guard that kept the contactor closed

A 48 V battery pack is sampled through a DMA channel at 10 kHz. Each completion interrupt acquires one 64-byte block from a 16-block pool, copies 32 current samples into it, pushes the handle onto a ready queue, and signals a counting semaphore. The protection task, the highest-priority task, waits on the semaphore, computes the RMS current, opens the contactor on overcurrent, returns the block, and waits again. A low-priority logger records the samples and kicks the watchdog.

The firmware used a pool with one `checked_out` bit per block and a `release()` that did not consult the ready queue. When the DMA reported an overrun, the completion handler called `release()` on the block it had just pushed, because a comment claimed the pool owns the buffer after publication. The queue owned it; the pool still recorded it as checked out. The overrun branch freed a block the queue was about to deliver.

The interleaving that followed is short. The producer acquires block \(H\) at generation \(g\), fills it, pushes \(H\), and the overrun branch returns \(H\) to the free list while the queue still holds it. A logging task acquires \(H\) and starts writing. The protection task pops \(H\), reads a block that the logger is overwriting, and returns \(H\) again. The producer then publishes its cached handle \(H(g)\) a second time, but the generation has advanced twice, so the pool rejects the transfer. The interrupt handler ignored the returned error, because the call had no error path in the old API, and signalled the semaphore anyway. The consumer woke to an empty queue, and its wait loop re-tested the queue without blocking. From that instant the highest-priority task in the system was a busy loop.

```text
producer (ADC ISR, priority 5)              consumer (protection, priority 1)
  acquire() -> H(g)
  fill H
  push(H)                 queue owns H
                                              pop() -> H
                                              data(H): logger is writing
                                              release(H)        g -> g+1
  overrun: release(H)     old pool accepts
  publish H(g) again      old ring accepts
                                              pop() -> H
                                              data(H): stale, discard
  signal()                every 100 us
                                              test: empty, spin, never sleep
```

Three errors are visible, each with a different fix. A queue entry is an ownership transfer, not a pointer: the producer kept using \(H\) after giving it away. The old pool could not distinguish queued from checked out, so a double return inserted one slot twice and two acquires returned the same block. And the signal was treated as a notification, not a condition: the producer signalled after a failed publish, and the consumer did not re-check the predicate.

The symptom resembles priority inversion, but no low-priority task holds anything: the high-priority task is runnable and starves everything below it. The logger never runs and the watchdog resets the MCU. A debugger hides the failure because halting the core removes the interleaving; only the counters and the generation field show one block in two states at once.

The pattern recurs wherever a buffer crosses a task boundary: CAN receive queues, audio pipelines, telemetry pools, DMA descriptor rings. A buffer is returned twice, a stale reference is published, or a wakeup precedes its data, and the consumer reads memory it does not own or waits for memory that already arrived.

### The Solution

The solution is an ownership protocol with one sentence: every block is in exactly one of three states, and every state change is a single transfer performed by the side that currently owns the block. The currency is a handle, not a pointer. A handle names a slot and a generation; the slot is an index into a fixed array, and the generation increments on every return to the free list. The payload never moves: the producer writes it, the queue carries four bytes, and the consumer reads it in place.

`BlockHandle` packs a valid bit in bit 31, a 19-bit generation in bits 30 through 12, and a 12-bit index in bits 11 through 0. The index never becomes a pointer, so a forged handle cannot address memory outside the pool. Every operation validates the valid bit, index bound, state, and generation. The generation detects double return: a return increments it, so a second return no longer matches and a retained handle is rejected. The 12/19 split allows 4096 blocks and postpones ABA alias for 524287 returns.

`BlockPool<Capacity, BlockBytes>` keeps an intrusive free list: the link lives in the free block, so the pool needs no separate index array and allocates nothing. `acquire()` moves a block from free to checked out, `transfer_to_queue()` from checked out to queued, `transfer_from_queue()` back to checked out for the consumer, and `release()` from checked out to free. `release()` of a queued handle is rejected with `PoolError::queued`, which is the fix for the battery failure. The counters \(F\), \(O\), and \(Q\) satisfy \(F + O + Q = N\) after every operation.

`ZeroCopyQueue<Pool, Depth>` stores handles in a power-of-two array and reserves one slot so head equal to tail means empty. Only the producer writes the head, only the consumer writes the tail, and a release store of the head after the slot write pairs with an acquire load before the slot read. A bitmap rejects a second enqueue before the pool transfer. The ring does not mask interrupts; the free list does, because any task may acquire or release.

`WaitToken` is a binary latched token: `signal()` release-stores one, and `try_consume()` is an acquire exchange that returns true once per signal. The consumer tests, consumes the token, tests again, and sleeps only if the predicate is still false. A signal arriving between the first test and the sleep stays latched, so the second test sees it. The producer fills the block, pushes the handle with a release publication, then signals; publishing first is necessary but not sufficient, and the re-check makes the token a condition rather than a notification.

`PriorityMutex` tracks the owner, its base priority, its effective priority, and a bounded waiter array. `lock()` acquires, rejects recursion, or registers the caller and reports that the kernel would block it. A waiter more urgent than the owner raises the owner's effective priority. `unlock()` hands the mutex to the most urgent waiter, reports the releasing task's restored base priority, and recomputes the new owner's boost. The chain is bounded by `kMaxWaiters = 8`; a ninth waiter gets `chain_full` rather than an unbounded chain.

::: {.insight title="The semaphore counts wakeups; the handle carries ownership"}
A counting semaphore answers "how many times should I run", not "which buffer may I read". The two have different lifetimes: the count can be consumed by a wakeup whose buffer was already returned, while the handle's generation cannot. Keep the doorbell and the deed separate, and latch the doorbell so a ring between them is harmless.
:::

### Theoretical Foundations & Hardware Architecture

#### The three sets and the conservation law

A pool of \(N\) blocks is a partition, not a set of flags. Each block is in exactly one of three sets: free, checked out, or queued. The operations are the only legal transitions, and each changes two counters by one. The free list is a LIFO list threaded through the blocks; the link matters only while the block is free, so the same bytes hold payload when checked out. A cycle is fatal: two acquires return the same slot and the second owner overwrites the first. The generation check detects reuse, but only the three-state transfer prevents the cycle.

The queue holds handles, not blocks, and its capacity is independent of the pool's. A queued block is owned by the queue, so `data()` returns `PoolError::queued`. The consumer becomes owner only when `pop()` transfers the handle back. Publication is a transfer to the queue, not a return to the pool.

#### Why a handle, not a pointer

A pointer is an address plus permission to dereference it; an index is a capability that must be validated. The pool array is the only object the index can name, so an out-of-range index is a comparison, not a fault. The array can move between builds or SRAM banks without changing a stored handle. A 32-bit handle fits one register and one queue slot, so a handoff copies four bytes. The generation turns a stale reference into a detectable error.

The generation is the ABA defence. Without it a returned and re-acquired handle has identical bits, so a consumer cannot distinguish its buffer from the one just reissued. With it, every return increments the generation and the pool rejects a mismatch. The defence is bounded: after \(2^{19} - 1\) returns of one slot the generation wraps and an ancient handle aliases a live block. The test exercises the bound.

#### Memory ordering on Cortex-M4F

ARMv7-M is weakly ordered. A single-address load or store is atomic, and a dependent load observes its address dependency, but independent accesses may be observed out of program order. The compiler reorders because the C++ abstract machine does not know another agent exists; the store buffer reorders because the core may retire a store before it reaches SRAM. A queue that writes the slot then the head needs a release head store; a consumer that reads the head then the slot needs an acquire head load.

C++20 expresses the contract directly. On ARMv7-M a release store becomes `STR` followed by `DMB SY`, an acquire load `LDR` followed by `DMB SY`, and a read-modify-write such as `try_consume()` an `LDREX`/`STREX` loop with the same barrier. On ARMv8-M the same orders map to `STLR` and `LDAR`. That mapping is why `<atomic>` is permitted: it is the portable spelling of the barrier the hardware requires. The free list instead uses `hal::CriticalSection`, which masks interrupts on the target and increments a nesting counter on the host. The pool is not lock-free because several tasks may acquire and release; the ring is lock-free because exactly one producer and one consumer touch it.

#### Priority inversion and the boost

A mutex shared by tasks of different priorities creates priority inversion. A low-priority owner can be preempted by a medium-priority task that does not need the mutex, and the high-priority waiter then waits for the medium task to finish. With a binary mutex the wait is unbounded. Priority inheritance bounds it: while the owner holds the mutex it runs at the most urgent priority among its base priority and every registered waiter. The high-priority wait is then bounded by the owner's critical section.

The boost must be removed at unlock. Leaving the owner at the inherited priority is a different defect: it runs at high priority for the rest of its life, starving the real high-priority work and distorting every response-time calculation. The unlock report therefore carries the priority the releasing task returns to and the priority the next owner inherits. A mutex that cannot report the restore has implemented a temporary promotion with no end.

#### Lost wakeup and the latched token

A condition wait is a three-step protocol: test the predicate, sleep, re-test after waking. The race lives between test and sleep. If the producer publishes and signals after the consumer's test but before the sleep, the signal is consumed and the sleep has no pending event; the consumer sleeps while the queue is non-empty. A binary semaphore alone does not fix this, because signal and data are two words and the consumer can consume the signal before the data is published. Publishing before signalling removes one order; consuming the token before sleeping and re-testing removes the other. The latch makes the second test meaningful: a signal that arrives early stays pending until examined.

### Mathematical Derivation

#### 1. Conservation and queue occupancy

Each block is in exactly one set, so the counts satisfy a conservation law at every instant. The ring's head and tail satisfy a separate occupancy bound because one slot is reserved.

$$
F + O + Q = N, \qquad 0 \le H - T \le D - 1.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(F\) | blocks on the free list | block |
| \(O\) | blocks checked out to a task | block |
| \(Q\) | blocks owned by the ready queue | block |
| \(N\) | pool capacity, a compile-time constant | block |
| \(H\) | producer head counter, number of handles published | count |
| \(T\) | consumer tail counter, number of handles consumed | count |
| \(D\) | ring storage slots, a power of two | slot |

The conservation law is inductive. `acquire()` moves one block from \(F\) to \(O\), so \(F\) falls and \(O\) rises. `transfer_to_queue()` moves one from \(O\) to \(Q\). `pop()` moves one from \(Q\) to \(O\). `release()` moves one from \(O\) to \(F\). Each step changes two counters by one in opposite directions, so the sum is invariant. A double return would decrement \(O\) twice for one block, making the sum \(N + 1\): the arithmetic signature of aliasing. The queue bound is the reserved-slot argument: \(H = T\) is empty, \(H - T = D - 1\) is full, and a power-of-two \(D\) makes the slot index a mask.

For \(N = 16\) and \(D = 8\), the usable depth is 7 handles. A 10 kHz stream that holds a block for 300 microseconds has at most four blocks in flight, so 16 blocks leave a factor of four in reserve and the ring never limits the publish path. The numbers are a budget, not a proof; the conservation counter is the proof.

#### 2. The lost-wakeup interleaving

Model the consumer's two tests as one event \(T_c\) followed by the sleep \(S\), and the producer's publication \(P\) followed by the signal \(G\). Program order fixes \(T_c \prec S\) and, in the correct protocol, \(P \prec G\). The four events have six linear extensions of the two chains.

$$
p_{\text{lost}} =
\begin{cases}
0, & P \prec G \text{ and the consumer re-tests after consuming the token},\\
\frac{1}{6}, & G \prec P \text{ and the consumer sleeps without re-testing}.
\end{cases}
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(T_c\) | consumer tests the queue and finds it empty | event |
| \(P\) | producer publishes the handle | event |
| \(G\) | producer signals the token | event |
| \(S\) | consumer sleeps | event |
| \(p_{\text{lost}}\) | probability of a lost wakeup under an unordered schedule | 1 |

The \(1/6\) follows from the six interleavings of two two-event chains: only \(T_c, G, P, S\) leaves the consumer asleep with a full queue and the signal consumed. The correct protocol removes that order: with \(P \prec G\), the signal cannot precede publication. The re-test closes the remaining window, because a signal arriving after \(T_c\) is latched when the consumer consumes the token, and the second test sees the published handle. Hence `signal()` is a release store and `try_consume()` an acquire exchange: the exchange linearizes "exactly once per signal".

#### 3. Priority-inheritance blocking bound

Let \(lp(i)\) be the set of tasks with priority numerically lower than \(i\), so they are less urgent, and let \(c_{j,k}\) be the duration of the \(k\)-th critical section of task \(j\). Under priority inheritance, a task can be blocked at most once per mutex it uses, so the total blocking bound is the sum over mutexes of the longest lower-priority critical section.

$$
P_{\text{eff}}(o) = \min\left(P_o, \min_{w \in W(o)} P_w\right),
\qquad
B_i \le \sum_{k=1}^{m} \max_{j \in lp(i)} c_{j,k}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(P_{\text{eff}}(o)\) | effective priority of the owner | rank |
| \(P_o\) | base priority of the owner | rank |
| \(W(o)\) | set of tasks waiting on the mutex owned by \(o\) | set |
| \(P_w\) | base priority of waiter \(w\) | rank |
| \(B_i\) | blocking time of task \(i\) | s |
| \(lp(i)\) | tasks less urgent than \(i\) | set |
| \(c_{j,k}\) | duration of the \(k\)-th critical section of task \(j\) | s |
| \(m\) | number of distinct mutexes task \(i\) uses | count |

For the single mutex in this chapter, \(m = 1\) and the bound collapses to the longest critical section of any less urgent task. The boost formula is the other half: the owner runs at the minimum of its own priority and its waiters' priorities, the numerically lowest value. The restore on unlock returns \(P_{\text{eff}}\) to \(P_o\). Blocking enters the response-time recurrence of Chapter 8 as an additive term:

$$
R_i = C_i + B_i + \sum_{h \in hp(i)} \left\lceil \frac{R_i}{T_h} \right\rceil C_h.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(R_i\) | worst-case response time of task \(i\) | s |
| \(C_i\) | worst-case execution time of task \(i\) | s |
| \(B_i\) | blocking time of task \(i\) | s |
| \(hp(i)\) | tasks more urgent than \(i\) | set |
| \(T_h\) | release period of task \(h\) | s |

A protection task with \(C_i = 120\,\mu s\), one 40 microsecond critical section on a shared telemetry mutex, and one higher-priority task with \(C_h = 15\,\mu s\) and \(T_h = 1\,ms\) has \(R_i\) bounded near \(120 + 40 + 15 = 175\,\mu s\), before the ceiling adds further releases. Without inheritance the blocking term is not 40 microseconds but the unbounded execution of every medium task that can preempt the owner, and the deadline claim disappears.

#### 4. Pool exhaustion and sizing

The conservation law says the pool cannot lose a block; it does not say the pool has enough blocks. A simple occupancy model treats each block as independently in use with probability \(u\), which gives the exhaustion probability and the Little's-law sizing rule.

$$
P_{\text{exhaust}} = u^N, \qquad N \ge \left\lceil \lambda W_{\max} \right\rceil + 1.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(P_{\text{exhaust}}\) | probability that every block is in use | 1 |
| \(u\) | probability that one block is in use | 1 |
| \(N\) | pool capacity | block |
| \(\lambda\) | block acquisition rate | 1/s |
| \(W_{\max}\) | maximum time a block is held | s |

The independence assumption is optimistic; real arrivals cluster, so treat the result as a lower bound on capacity. With \(u = 0.8\), a 16-block pool exhausts with probability \(0.8^{16} = 0.028\), and a 24-block pool with probability \(0.8^{24} = 0.0047\). Little's law is the deterministic cross-check: a 10 kHz stream that holds a block for 300 microseconds has \(\lambda W_{\max} = 3\), so four blocks would suffice on average and eight leaves a factor of two for bursts. The extra blocks cost 76 bytes each, a cheap margin against a dropped sample.

### Pattern Recognition

| Cue in the failure report | Mechanism to inspect | Test that proves the fix |
| :------------------------ | :------------------- | :----------------------- |
| Highest-priority task runs but no work completes | Signal raised although publish failed; stale handle in the ring | `test_lost_wakeup` detects asleep + non-empty + no token |
| Same sample processed twice | Double return, or two queue entries for one handle | `test_double_return` and the queue bitmap |
| Payload changes while the consumer reads it | Producer retained a span after `push()` | `test_queued_ownership` rejects `data()` and `release()` |
| Free count drifts downward | Missing `release()` on an error path | \(F + O + Q = N\) checked after every step |
| Deadline missed only when a low-priority task holds the lock | Unbounded inversion; boost not applied | `test_priority_inheritance` checks boost and restore |
| Interrupt latency spikes at the sample rate | Critical section around the whole copy, not the counters | Measure `CriticalSection` duration with DWT |
| Works at `-O0`, fails at `-O2` | Missing acquire/release around the head | Compile with the normative flags and assert order |
| Fails after hours, not minutes | Generation wrap or a retained ancient handle | Compute the \(2^{19} - 1\) return bound |

The table is a diagnostic ladder, not a list of symptoms. The first question is always: which set owns the block at the instant of the failing access? If the answer is "two sets", a transfer was not a transfer. If it is "the queue, but the producer wrote it", the bug is a retained reference. If it is "the task, but the generation is old", the bug is a double return or an ABA alias. The fix follows from the set, not the trace.

### Structured Diagrams & Register Maps

The pool is a partition with three doors. The diagram shows the legal transitions and the guard that makes each one safe.

```
                 acquire()                 push()
      +--------+  --------->  +-----------+  -------->  +---------+
      |  free  |              | checked   |             | queued  |
      +--------+  <---------  +-----------+  <--------  +---------+
                 release()                 pop()
        ^                                        |
        |  release() of a queued block is rejected with PoolError::queued
        +----------------------------------------+

      counters:  F  +  O  +  Q  =  N     after every transition
```

The ring carries handles, and the queue's ownership is disjoint from the free list and the consumer. The layout shows the three structures and the counter set that ties them together.

```
  pool.blocks_[0 .. N-1]
  +---------+---------+---------+---------+
  | Block 0 | Block 1 | Block 2 | Block 3 |
  +---------+---------+---------+---------+
       ^                     ^
       |                     |
  free_head -> 3 -> 1 -> 7   |         checked out: task owns handle
                             |
  ready queue:  tail -> [ H2 ][ H5 ][ H1 ] -> head
                 consumed <-            <- published

  handle word:  [31]=valid  [30:12]=generation  [11:0]=index
```

The lost-wakeup timeline shows why the order matters. The correct sequence leaves a token pending when the consumer is slow; the inverted sequence leaves a full queue and a sleeping consumer.

```
  correct:  publish head ----+
                             +--> signal token ---> consumer wakes, pops
  broken:   signal token ----+
                             +--> publish head ---> consumer already asleep
```

The handle layout is the contract every operation validates; the table is the bit-level definition, not a commentary on one implementation.

| Bits | Field | Reset | Access | Description |
| :--- | :---- | :---- | :----- | :---------- |
| `[31]` | valid | 0 | RO | 1 for a live handle; 0 is the null handle |
| `[30:12]` | generation | 1 | RO | incremented on every release; 19 bits |
| `[11:0]` | index | 0 | RO | slot in the pool array; 12 bits |
| `[31:0]` | raw | `0` | RO | trivially copyable word carried by the ring |

Publication is a release head store; observation is an acquire head load. On ARMv7-M those orders are barriers around ordinary loads and stores; the token's read-modify-write uses the exclusive monitor.

| Operation | ARMv7-M instruction | Barrier | Use in the protocol |
| :-------- | :------------------ | :------ | :------------------ |
| relaxed load | `LDR` | none | index arithmetic owned by one side |
| acquire load | `LDR` then `DMB SY` | after the load | consumer reads the published head |
| release store | `DMB SY` then `STR` | before the store | producer publishes the head |
| exchange | `LDREX`/`STREX` loop | `DMB SY` both sides | `WaitToken::try_consume()` |
| critical section | `CPSID i` / `CPSIE i` | implicit | free-list mutation in the pool |

### Implementation — Verified C++20

The header is self-contained and defines the three reserved types plus the
handle, token, and error enums. Every fallible operation returns
`Expected<T, E>`; nothing throws, allocates, or returns a sentinel that
overlaps the domain.

`acquire()` pops an intrusive free-list head and returns a handle carrying the
slot generation. `release()` re-checks the state before it mutates: a queued
block cannot be returned to the free list behind the consumer's back, and a
stale generation is refused rather than aliased.

```cpp
@@EXCERPT:code/include/rtos/ch09_zero_copy_pool.hpp:169:208@@
```

`push()` tests the full condition, claims the duplicate bitmap bit with one
`fetch_or`, and only then transfers ownership in the pool. A failed transfer
rolls the bit back. `pop()` releases the slot after the handle leaves the ring
and returns the block to the checked-out state. The ring copies four bytes, not
sixty-four.

```cpp
@@EXCERPT:code/include/rtos/ch09_zero_copy_pool.hpp:384:435@@
```

`WaitToken` is one atomic word. `signal()` is a release store, and
`try_consume()` is an acquire exchange that succeeds exactly once per signal.

```cpp
@@EXCERPT:code/include/rtos/ch09_zero_copy_pool.hpp:476:497@@
```

The test excerpt is the lost wakeup the latch prevents: the producer signals
before it publishes, the consumer consumes the token and re-checks an empty
queue, and the block published afterwards has no pending signal. The
`lost_wakeup` helper detects the sleeping consumer holding no token.

```cpp
@@EXCERPT:code/tests/test_ch09.cpp:513:546@@
```

The verification command is:

```bash
g++ -std=c++20 -Wall -Wextra -Werror -pedantic -Wconversion \
    -Wsign-conversion -Wshadow -Wundef -fno-exceptions -fno-rtti \
    -Icode/include -Icode/tests code/tests/test_ch09.cpp -o /tmp/test_ch09
/tmp/test_ch09
```

The observed result is:

```text
test_ch09: ok
```

The footprint on the Cortex-M ABI follows from the fixed arrays and the 32-bit handle:

| Object | Size on Cortex-M | Contents |
| :----- | :--------------- | :------- |
| `BlockPool<16, 64>` | 1,224 B | 16 blocks of 76 B, free head, three counters |
| `ZeroCopyQueue<Pool, 8>` | 48 B | pool pointer, 8 handles, one bitmap word, head, tail |
| `WaitToken` | 4 B | one atomic word |
| `PriorityMutex` | 20 B | owner, base, effective, waiter count, 8 waiters |
| `BlockHandle` | 4 B | valid bit, generation, index |

Cost is fixed per operation. `acquire()`, `release()`, `transfer_to_queue()`, and `transfer_from_queue()` update a fixed number of fields; `push()` and `pop()` touch one slot and one bitmap word; `lock()` and `unlock()` scan at most `kMaxWaiters` entries, eight on this build.

MISRA C++:2023 rationale for the header:

- every narrowing conversion is an explicit `static_cast`;
- the handle index is range-checked before it indexes the pool array;
- no pointer arithmetic beyond the bound named by `std::array`;
- no `reinterpret_cast`, `goto`, unused parameter, or magic number with semantic meaning outside a named constant;
- no exception, RTTI, virtual dispatch, or dynamic allocation;
- the state and error enums have fixed underlying types, so size and ABI are stable;
- the atomics are limited to the ring indices and the wait token, each with a documented barrier mapping;
- the critical section covers the free-list mutation and not the payload copy;
- `Expected` is trivially copyable and safe in interrupt context;
- the power-of-two ring depth and the 4096-block index bound are compile-time assertions.

::: {.budget title="Handoff budget at 10 kHz"}
A 64-byte block handed off by handle moves 4 bytes through the ring instead of 64, a 16-fold reduction: 40 kB/s instead of 640 kB/s at 10 kHz. The pool's critical section is about 12 cycles or 0.07 microseconds at 170 MHz; the release/acquire pair adds two `DMB` operations. The ring never masks interrupts, so interrupt latency does not grow with the sample rate. The mutex scan is bounded at eight waiters, and nothing allocates.
:::

### Lab 1 — Guided: break the double return

**Goal.** Observe the pool reject a second return, then remove the generation check and watch the same sequence corrupt the free list.

1. Build and run the chapter test with the normative flags. Confirm `test_ch09: ok` and read `test_double_return()`: the second `release()` must return `PoolError::stale_handle`, and a later `acquire()` must show a different generation for the same index.

2. Change `next_generation()` to return the generation unchanged. Rebuild. The second return now succeeds, the free list contains the same slot twice, and `test_double_return()` must fail at the generation comparison. Restore the increment and confirm the test passes again.

3. Add a third return after a re-acquire and record which check rejects it: valid bit, index bound, state, or generation. Explain why the state check alone cannot catch a double return of a block that has been re-acquired.

4. On the target, place a breakpoint in `release()` and inspect `free_head_`, the three counters, and the block's generation before and after the call. Confirm that \(F + O + Q\) changes by zero.

5. Inject the battery failure: call `release()` on a handle after `push()` and confirm `PoolError::queued`. Then remove the queued-state check, rebuild, and show that the queued-ownership test fails before any payload is read.

**Deliverable.** A table with columns: operation, index, generation, \(F\), \(O\), \(Q\), and the guard that accepted or rejected it. Every row must satisfy the conservation law or name the guard that fired.

### Lab 2 — Independent: add a second consumer and a timeout

**Goal.** Extend the model with a logger that shares the same pool but not the same queue, and with a bounded wait in the mutex.

Create a second `ZeroCopyQueue` over the same `BlockPool`, one queue for protection and one for the logger. The producer acquires a block and pushes its handle to both queues only if both pushes succeed; if the second fails, it undoes the first by popping it and returning the block. Add a host test that fills both queues and proves \(F + O + Q = N\) after every failed push. Then add `cancel_wait()` to `PriorityMutex` and use it to model a timeout: a waiter that times out must disappear from the chain and the owner's boost must be recomputed.

Measure the protection task's worst-case blocking time under a single mutex and a nested pair. Explain why the nested case needs the sum and the single-mutex case does not.

**Deliverable.** A test that fails if a failed second push leaks a queued block, if a timed-out waiter still boosts the owner, or if the logger reads a block the protection task owns.

### Lab 3 — Challenge: prove the lost wakeup on hardware

**Goal.** Remove the safety net: run the handoff on the target, invert the publication order, and capture the lost wakeup with a GPIO pin and DWT.

Configure an ADC/DMA stream at 10 kHz and a highest-priority protection task. Toggle a GPIO pin in `push()` after the head store and in the consumer after `pop()`. Measure publication-to-consumption latency with `CYCCNT`. Move `signal()` before the push, keep the re-test, and show the latched token still prevents sleep. Remove the re-test: the consumer must sleep with a non-empty queue, the GPIO trace must show no consumption for one period, and the test must detect the state (asleep, non-empty, no token).

Repeat the run with the pool's critical section enlarged to cover the payload copy and measure the added interrupt latency. State the safe response when the checksum of a consumed block does not match: stop the stream, mark the pool suspect, and reset the channel rather than continue with unverified data.

**Deliverable.** A timing table with the publication-to-consumption latency for the correct, inverted, and no-recheck cases, plus the measured interrupt latency with the enlarged critical section.

### Common Pitfalls

::: {.pitfall title="Pitfall 1 — Treating a semaphore count as buffer ownership"}
**Root cause.** The producer signals once per publication and the consumer treats the count as permission to read the newest buffer. The count tracks wakeups, not which block is valid, so a signal can outlive its block. **Symptom.** The consumer processes the same block twice or reads a block the producer has reused; the failure rate rises with load. **Fix.** Signal only after a successful handle publication, and make the handle carry ownership and generation. Return the publish error instead of signalling through it.
:::

::: {.pitfall title="Pitfall 2 — Releasing a block that the queue still owns"}
**Root cause.** `release()` is called on the error path after `push()`, because the code assumes publication copies or returns the buffer to the pool. **Symptom.** The free list contains the slot twice, two acquires return the same index, and the consumer sees payload change underneath it. **Fix.** Make the pool's three states explicit and reject `release()` of a queued handle with `PoolError::queued`. Pop the handle and release it if the publication must be undone.
:::

::: {.pitfall title="Pitfall 3 — Signalling before publishing"}
**Root cause.** The producer raises the doorbell and then writes the slot, or writes the slot without a release store. The consumer can consume the signal and test an empty queue. **Symptom.** The consumer sleeps while work is queued; the bug disappears under a debugger and returns at full speed. **Fix.** Fill the block, release-store the head, then signal. Consume the token, re-test the predicate, and sleep only if it is still empty.
:::

::: {.pitfall title="Pitfall 4 — Leaving the inherited priority in place"}
**Root cause.** The owner is boosted when a high-priority waiter arrives, but `unlock()` does not restore the base priority and does not report it. **Symptom.** The low-priority task runs at high priority for the rest of its life, high-priority work is delayed, and every response-time calculation is wrong. **Fix.** Store the base priority at acquisition, recompute the effective priority from the waiters on every lock and unlock, and return both the restore value and the next owner's inherited value in the unlock report.
:::

### Chapter Summary

The battery failure was an ownership failure with three faces: a producer returned a block the queue still owned, the pool could not tell queued from checked out, and the producer signalled a wakeup for a publication that had been rejected. The highest-priority consumer spun on an empty queue, starved the logger that fed the watchdog, and the contactor stayed closed because the overcurrent path never saw a sample.

The chapter replaced flags with a protocol. A handle carries an index and generation, so a stale reference is rejected instead of aliasing a live block. A three-state pool moves each block between free, queued, and checked out and rejects a release of a queued block. A single-producer/single-consumer ring publishes handles with a release store and observes them with an acquire load; a bitmap rejects a duplicate enqueue. A latched token turns the wakeup into a condition: publish, signal, consume, re-test, and sleep only if the predicate is still false. A priority-inheritance mutex bounds the blocking term and restores the base priority at unlock.

The invariant outlives any one data structure. At every instant a block has exactly one owner, the counters satisfy \(F + O + Q = N\), and a wakeup is valid only after the data it announces is visible. The host test is the executable form of that statement: it fails when a second return is accepted, a queued block is released, a duplicate handle enters the ring, the boost is not restored, or the consumer sleeps with work pending. The proof is not the absence of a crash but a failing test for each way the protocol can break.

### Exercises

1. **Conservation and sizing.** A pool has \(N = 12\), a ring with \(D = 8\), and a stream that acquires 8,000 blocks per second and holds each for 400 microseconds. Compute the usable ring depth, the mean in flight, the Little's-law minimum pool size, and the exhaustion probability with \(u = 0.75\). State whether 12 blocks suffice and what the extra blocks cost in bytes.

2. **Handle decode.** A handle word is `0x8000_0000 | (0x2A << 12) | 0x0B5`. Decode the valid bit, the index, and the generation. The pool has 64 blocks. State which checks accept the handle, how many returns wrap the generation, and what the pool returns if the handle is presented after 524287 returns.

3. **Mutex timeout and restore.** Add a bounded wait to `PriorityMutex`: a waiter not handed the mutex within a stated number of ticks calls `cancel_wait()`. Design a test proving the owner's effective priority is recomputed when a waiter cancels, a timed-out waiter cannot later become owner, and the unlock report still restores the base priority. Explain why the wait-chain bound is part of the timing argument, not an implementation detail.

4. **Lost-wakeup diagnosis.** A trace shows: consumer tests empty; producer fills and pushes; producer signals; consumer consumes the token; consumer tests empty and sleeps; producer publishes a second block without a second signal. Identify the ordering error, the missing re-check, and the assertions that distinguish this from a normal empty queue. Give the corrected sequence and the one-line change that makes the test fail before the fix.

5. **Multi-producer pool.** A second DMA channel acquires from the same pool. The free list is already mutated under a critical section. Explain why the ring cannot simply add a second producer, what must change in the head update (compare-exchange or critical section), and how the generation still detects a double return. State whether the wait-chain bound and pool capacity change, and justify with the conservation law.

### Connections

Chapter 7 established the context switch and two-stack model that make a blocking wait meaningful; a wait token is useful only when the kernel can remove the task from the ready list. Chapter 8 derived the response-time recurrence and blocking term \(B_i\); this chapter supplies the mutex that bounds it and the pool that keeps payload out of the scheduler's way. Chapter 10 turns the same state discipline into a safety supervisor: a pool that cannot account for its blocks is a plausible fault, and the supervisor needs the counters.

Chapter 11 puts this handoff on a CAN bus, and Chapter 12 applies the ownership argument to the M_CAN message RAM. Chapter 13's gatekeeper is a priority-inheritance mutex at the bus boundary. Appendix A maps the Cortex-M barrier and exclusive-monitor registers, Appendix B maps the STM32 FDCAN message RAM, and Appendix C holds the solutions.