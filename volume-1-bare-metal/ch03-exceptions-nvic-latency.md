## Exceptions, NVIC Latency

::: {.chaptermeta}
Chapter 3 of 17 · Volume I · Time O(1) entry · Space O(1) stack frame
:::

::: {.draftnote}
Scaffold: the chapter card, the invariant, and the lab ladder are in place. The
prose, the worked examples, and the C++20 implementation notes are still to be
written.
:::

::: {.patterncard title="Core invariant"}
NVIC latency is the sum of the stacking sequence, the vector fetch, and the first instruction of the handler; priorities decide which pending exception wins.
:::

### Introduction

An interrupt is a hardware-mediated function call. The latency from the pin edge to the first instruction of the handler is a sum of stacking, vector fetch, and priority selection.

This chapter is a self-contained entry in the *Bare Metal Foundations* volume. It
states the problem, the invariant that solves it, and the three labs that turn
the invariant into working firmware.

### The Problem

#### Problem — exceptions nvic latency

Two peripherals share an interrupt priority and the higher-rate one starves the other under load.

### The Solution

Assign preemption priorities by deadline, group the sub-priorities so the urgent handler preempts, and verify the worst-case stacking depth.

### Pattern Recognition

| Cue in the statement | What it points at |
|:---|:---|
| NVIC | Exceptions, NVIC Latency |
| tail-chaining | Exceptions, NVIC Latency |
| priority grouping | Exceptions, NVIC Latency |
| vector fetch | Exceptions, NVIC Latency |

### Implementation

```cpp
// C++20 skeleton — header-only, no exceptions, no RTTI.
// The concrete types live in code/include; this block is the shape of the
// implementation the chapter will fill in.
namespace embedded::exceptions_nvic_latency {

struct Config {
  static constexpr std::uint32_t kBase = 0x40000000u;
};

template <typename Derived>
class Facade {
 public:
  constexpr void step() noexcept { static_cast<Derived*>(this)->step_impl(); }
};

}  // namespace embedded::exceptions_nvic_latency
```

### Lab 1 — Guided: Measure exception entry latency

Walk through the smallest example that exercises the invariant. Write down the
state before and after the operation, then compile the skeleton and inspect the
generated code.

### Lab 2 — Independent: Configure priority grouping

Extend the skeleton with the real peripheral or protocol data. Keep the
invariant visible in the type system and add a host-side test that fails when
the invariant is broken.

### Lab 3 — Challenge: Build a tail-chained ISR

Remove the safety net: run the same scenario with interrupts enabled, a
different clock, and a fault injected at the least convenient point. Document
the detection mechanism and the safe response.

### Common Pitfalls

::: {.pitfall title="Pitfall"}
Changing priority grouping after interrupts are enabled and leaving a pending exception with an invalid priority.
:::

### Exercises

1. Measure the 12-cycle entry path.
2. Draw a priority-grouping table.
3. Construct a tail-chained sequence.

### Connections

This chapter belongs to Volume I — Bare Metal Foundations. Read the volume
opener first for the shared vocabulary, then follow the neighbouring chapters
for the mechanisms this one assumes. Appendix A holds register maps; Appendix C
holds the worked solutions.
