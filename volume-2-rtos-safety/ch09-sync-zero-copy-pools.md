## Synchronization, Zero-Copy Pools

::: {.chaptermeta}
Chapter 9 of 17 · Volume II · Time O(1) queue operation · Space O(1) per buffer
:::

::: {.draftnote}
Scaffold: the chapter card, the invariant, and the lab ladder are in place. The
prose, the worked examples, and the C++20 implementation notes are still to be
written.
:::

::: {.patterncard title="Core invariant"}
Shared ownership must be transferred by a protocol; zero-copy is safe only when ownership is unambiguous at every point in the pipeline.
:::

### Introduction

A zero-copy queue transfers ownership of a buffer instead of copying it. That is safe only when the producer and consumer agree on exactly one owner at every point.

This chapter is a self-contained entry in the *RTOS Safety* volume. It
states the problem, the invariant that solves it, and the three labs that turn
the invariant into working firmware.

### The Problem

#### Problem — synchronization zero copy pools

A high-priority consumer spins forever because the producer posted a pointer to a buffer that the consumer had already returned to the pool.

### The Solution

Separate the free list from the ready queue, transfer ownership with a single atomic exchange, and wake the consumer only after the buffer is published.

### Pattern Recognition

| Cue in the statement | What it points at |
|:---|:---|
| mutex | Synchronization, Zero-Copy Pools |
| priority inheritance | Synchronization, Zero-Copy Pools |
| zero-copy | Synchronization, Zero-Copy Pools |
| memory pool | Synchronization, Zero-Copy Pools |

### Implementation

```cpp
// C++20 skeleton — header-only, no exceptions, no RTTI.
// The concrete types live in code/include; this block is the shape of the
// implementation the chapter will fill in.
namespace embedded::synchronization_zero_copy_pools {

struct Config {
  static constexpr std::uint32_t kBase = 0x40000000u;
};

template <typename Derived>
class Facade {
 public:
  constexpr void step() noexcept { static_cast<Derived*>(this)->step_impl(); }
};

}  // namespace embedded::synchronization_zero_copy_pools
```

### Lab 1 — Guided: Build a zero-copy queue

Walk through the smallest example that exercises the invariant. Write down the
state before and after the operation, then compile the skeleton and inspect the
generated code.

### Lab 2 — Independent: Add priority inheritance to a mutex

Extend the skeleton with the real peripheral or protocol data. Keep the
invariant visible in the type system and add a host-side test that fails when
the invariant is broken.

### Lab 3 — Challenge: Find a lost-wakeup race

Remove the safety net: run the same scenario with interrupts enabled, a
different clock, and a fault injected at the least convenient point. Document
the detection mechanism and the safe response.

### Common Pitfalls

::: {.pitfall title="Pitfall"}
Using a counting semaphore for buffer ownership and then freeing the buffer twice.
:::

### Exercises

1. Implement a lock-free single-producer queue.
2. Bound a priority-inheritance chain.
3. Reproduce a lost wakeup.

### Connections

This chapter belongs to Volume II — RTOS Safety. Read the volume
opener first for the shared vocabulary, then follow the neighbouring chapters
for the mechanisms this one assumes. Appendix A holds register maps; Appendix C
holds the worked solutions.
