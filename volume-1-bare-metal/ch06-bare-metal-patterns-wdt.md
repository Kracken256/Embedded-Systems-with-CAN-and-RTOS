## Bare-Metal Patterns & Watchdogs

::: {.chaptermeta}
Chapter 6 of 17 · Volume I · Time O(1) check · Space O(1) state
:::

::: {.draftnote}
Scaffold: the chapter card, the invariant, and the lab ladder are in place. The
prose, the worked examples, and the C++20 implementation notes are still to be
written.
:::

::: {.patterncard title="Core invariant"}
A watchdog is a liveness contract: refresh it only when every monitored activity has reported progress since the last refresh.
:::

### Introduction

A watchdog is a liveness contract. It must be refreshed only when every monitored activity has reported progress, or it turns a dead subsystem into a reset.

This chapter is a self-contained entry in the *Bare Metal Foundations* volume. It
states the problem, the invariant that solves it, and the three labs that turn
the invariant into working firmware.

### The Problem

#### Problem — bare metal patterns and watchdogs

A watchdog resets a healthy device because a low-priority task never gets CPU time to post its checkpoint.

### The Solution

Make the watchdog depend on a progress bitmap updated by each task, and refresh only when every bit has advanced since the previous window.

### Pattern Recognition

| Cue in the statement | What it points at |
|:---|:---|
| watchdog | Bare-Metal Patterns & Watchdogs |
| state machine | Bare-Metal Patterns & Watchdogs |
| non-blocking | Bare-Metal Patterns & Watchdogs |
| progress bitmap | Bare-Metal Patterns & Watchdogs |

### Implementation

```cpp
// C++20 skeleton — header-only, no exceptions, no RTTI.
// The concrete types live in code/include; this block is the shape of the
// implementation the chapter will fill in.
namespace embedded::bare_metal_patterns_and_watchdogs {

struct Config {
  static constexpr std::uint32_t kBase = 0x40000000u;
};

template <typename Derived>
class Facade {
 public:
  constexpr void step() noexcept { static_cast<Derived*>(this)->step_impl(); }
};

}  // namespace embedded::bare_metal_patterns_and_watchdogs
```

### Lab 1 — Guided: Implement a cooperative scheduler

Walk through the smallest example that exercises the invariant. Write down the
state before and after the operation, then compile the skeleton and inspect the
generated code.

### Lab 2 — Independent: Design a watchdog checkpoint protocol

Extend the skeleton with the real peripheral or protocol data. Keep the
invariant visible in the type system and add a host-side test that fails when
the invariant is broken.

### Lab 3 — Challenge: Inject a hung task and verify reset

Remove the safety net: run the same scenario with interrupts enabled, a
different clock, and a fault injected at the least convenient point. Document
the detection mechanism and the safe response.

### Common Pitfalls

::: {.pitfall title="Pitfall"}
Refreshing the watchdog from the timer ISR, which proves only that the timer works, not that the application does.
:::

### Exercises

1. Build a state-machine framework.
2. Implement a progress bitmap.
3. Fault-inject a blocked task.

### Connections

This chapter belongs to Volume I — Bare Metal Foundations. Read the volume
opener first for the shared vocabulary, then follow the neighbouring chapters
for the mechanisms this one assumes. Appendix A holds register maps; Appendix C
holds the worked solutions.
