## DMA Memory Ordering

::: {.chaptermeta}
Chapter 4 of 17 · Volume I · Time O(1) per transfer · Space O(1) buffer
:::

::: {.draftnote}
Scaffold: the chapter card, the invariant, and the lab ladder are in place. The
prose, the worked examples, and the C++20 implementation notes are still to be
written.
:::

::: {.patterncard title="Core invariant"}
DMA and CPU share memory; ordering is enforced by ownership transfer and memory barriers, not by the compiler or by a cache that neither side controls.
:::

### Introduction

A DMA controller writes memory while the CPU reads it. Correct firmware must transfer ownership and insert the barriers that make the compiler and the cache agree on the order.

This chapter is a self-contained entry in the *Bare Metal Foundations* volume. It
states the problem, the invariant that solves it, and the three labs that turn
the invariant into working firmware.

### The Problem

#### Problem — dma memory ordering

A UART receive buffer occasionally contains stale bytes because the CPU reads the buffer before the DMA completion flag is observed.

### The Solution

Publish the DMA descriptor with a release barrier, wait for the completion flag with an acquire barrier, and invalidate the data cache before reading.

### Pattern Recognition

| Cue in the statement | What it points at |
|:---|:---|
| DMA | DMA Memory Ordering |
| cache clean | DMA Memory Ordering |
| memory barrier | DMA Memory Ordering |
| double buffering | DMA Memory Ordering |

### Implementation

```cpp
// C++20 skeleton — header-only, no exceptions, no RTTI.
// The concrete types live in code/include; this block is the shape of the
// implementation the chapter will fill in.
namespace embedded::dma_memory_ordering {

struct Config {
  static constexpr std::uint32_t kBase = 0x40000000u;
};

template <typename Derived>
class Facade {
 public:
  constexpr void step() noexcept { static_cast<Derived*>(this)->step_impl(); }
};

}  // namespace embedded::dma_memory_ordering
```

### Lab 1 — Guided: Write a cache-clean DMA handoff

Walk through the smallest example that exercises the invariant. Write down the
state before and after the operation, then compile the skeleton and inspect the
generated code.

### Lab 2 — Independent: Double-buffer an ADC stream

Extend the skeleton with the real peripheral or protocol data. Keep the
invariant visible in the type system and add a host-side test that fails when
the invariant is broken.

### Lab 3 — Challenge: Prove ordering with a stress test

Remove the safety net: run the same scenario with interrupts enabled, a
different clock, and a fault injected at the least convenient point. Document
the detection mechanism and the safe response.

### Common Pitfalls

::: {.pitfall title="Pitfall"}
Relying on `volatile` alone to order a DMA descriptor and a data buffer.
:::

### Exercises

1. Place acquire and release barriers.
2. Measure the cost of cache maintenance.
3. Design a two-buffer ownership protocol.

### Connections

This chapter belongs to Volume I — Bare Metal Foundations. Read the volume
opener first for the shared vocabulary, then follow the neighbouring chapters
for the mechanisms this one assumes. Appendix A holds register maps; Appendix C
holds the worked solutions.
