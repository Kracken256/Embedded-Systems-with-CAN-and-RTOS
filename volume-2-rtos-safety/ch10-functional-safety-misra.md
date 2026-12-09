## Functional Safety & MISRA

::: {.chaptermeta}
Chapter 10 of 17 · Volume II · Time O(1) safe state · Space O(1) diagnostic
:::

::: {.draftnote}
Scaffold: the chapter card, the invariant, and the lab ladder are in place. The
prose, the worked examples, and the C++20 implementation notes are still to be
written.
:::

::: {.patterncard title="Core invariant"}
Functional safety is the residual risk left after every credible fault has a detection mechanism and a safe response; MISRA limits the language so the analysis stays tractable.
:::

### Introduction

Functional safety is a claim about the residual risk after every credible fault has a detection mechanism and a safe response. MISRA restricts the language so the analysis can stay tractable.

This chapter is a self-contained entry in the *RTOS Safety* volume. It
states the problem, the invariant that solves it, and the three labs that turn
the invariant into working firmware.

### The Problem

#### Problem — functional safety and misra

A safety monitor shares a variable with the control task without a protection mechanism, so the compiler caches the value and the monitor misses a fault.

### The Solution

Declare the shared variable with the appropriate concurrency annotation, use a seqlock or a critical section, and add a static-analysis rule for the pattern.

### Pattern Recognition

| Cue in the statement | What it points at |
|:---|:---|
| hazard analysis | Functional Safety & MISRA |
| safe state | Functional Safety & MISRA |
| MISRA C++ | Functional Safety & MISRA |
| static analysis | Functional Safety & MISRA |

### Implementation

```cpp
// C++20 skeleton — header-only, no exceptions, no RTTI.
// The concrete types live in code/include; this block is the shape of the
// implementation the chapter will fill in.
namespace embedded::functional_safety_and_misra {

struct Config {
  static constexpr std::uint32_t kBase = 0x40000000u;
};

template <typename Derived>
class Facade {
 public:
  constexpr void step() noexcept { static_cast<Derived*>(this)->step_impl(); }
};

}  // namespace embedded::functional_safety_and_misra
```

### Lab 1 — Guided: Write a hazard analysis

Walk through the smallest example that exercises the invariant. Write down the
state before and after the operation, then compile the skeleton and inspect the
generated code.

### Lab 2 — Independent: Enforce MISRA C++ rules in CI

Extend the skeleton with the real peripheral or protocol data. Keep the
invariant visible in the type system and add a host-side test that fails when
the invariant is broken.

### Lab 3 — Challenge: Design a safe-state transition

Remove the safety net: run the same scenario with interrupts enabled, a
different clock, and a fault injected at the least convenient point. Document
the detection mechanism and the safe response.

### Common Pitfalls

::: {.pitfall title="Pitfall"}
Treating a MISRA conformance score as a functional-safety argument without a hazard analysis.
:::

### Exercises

1. Perform a hazard analysis for a watchdog.
2. Add MISRA rule checks to CI.
3. Design a safe-state ladder.

### Connections

This chapter belongs to Volume II — RTOS Safety. Read the volume
opener first for the shared vocabulary, then follow the neighbouring chapters
for the mechanisms this one assumes. Appendix A holds register maps; Appendix C
holds the worked solutions.
