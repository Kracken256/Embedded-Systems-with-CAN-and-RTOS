## Scheduling, WCET, RTA

::: {.chaptermeta}
Chapter 8 of 17 · Volume II · Time O(N log N) analysis · Space O(N) state
:::

::: {.draftnote}
Scaffold: the chapter card, the invariant, and the lab ladder are in place. The
prose, the worked examples, and the C++20 implementation notes are still to be
written.
:::

::: {.patterncard title="Core invariant"}
A task set is schedulable if and only if every task's worst-case response time is at most its deadline under the chosen priority assignment.
:::

### Introduction

A set of periodic tasks is schedulable only when every task's worst-case response time fits its deadline under the chosen priority assignment.

This chapter is a self-contained entry in the *RTOS Safety* volume. It
states the problem, the invariant that solves it, and the three labs that turn
the invariant into working firmware.

### The Problem

#### Problem — scheduling wcet rta

A task set passes a utilisation test but misses deadlines because blocking on a shared mutex adds unbounded priority inversion.

### The Solution

Add the blocking term to the response-time recurrence, use priority inheritance, and bound the critical section.

### Pattern Recognition

| Cue in the statement | What it points at |
|:---|:---|
| rate-monotonic | Scheduling, WCET, RTA |
| response time | Scheduling, WCET, RTA |
| WCET | Scheduling, WCET, RTA |
| priority inversion | Scheduling, WCET, RTA |

### Implementation

```cpp
// C++20 skeleton — header-only, no exceptions, no RTTI.
// The concrete types live in code/include; this block is the shape of the
// implementation the chapter will fill in.
namespace embedded::scheduling_wcet_rta {

struct Config {
  static constexpr std::uint32_t kBase = 0x40000000u;
};

template <typename Derived>
class Facade {
 public:
  constexpr void step() noexcept { static_cast<Derived*>(this)->step_impl(); }
};

}  // namespace embedded::scheduling_wcet_rta
```

### Lab 1 — Guided: Compute response times by hand

Walk through the smallest example that exercises the invariant. Write down the
state before and after the operation, then compile the skeleton and inspect the
generated code.

### Lab 2 — Independent: Implement rate-monotonic priority assignment

Extend the skeleton with the real peripheral or protocol data. Keep the
invariant visible in the type system and add a host-side test that fails when
the invariant is broken.

### Lab 3 — Challenge: Stress-test a deadline miss

Remove the safety net: run the same scenario with interrupts enabled, a
different clock, and a fault injected at the least convenient point. Document
the detection mechanism and the safe response.

### Common Pitfalls

::: {.pitfall title="Pitfall"}
Using average execution time instead of worst-case execution time in the response-time test.
:::

### Exercises

1. Compute a response-time table.
2. Implement priority inheritance.
3. Construct an unschedulable task set.

### Connections

This chapter belongs to Volume II — RTOS Safety. Read the volume
opener first for the shared vocabulary, then follow the neighbouring chapters
for the mechanisms this one assumes. Appendix A holds register maps; Appendix C
holds the worked solutions.
