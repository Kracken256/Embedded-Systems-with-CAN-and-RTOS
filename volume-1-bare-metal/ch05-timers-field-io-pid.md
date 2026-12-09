## Timers, Field I/O, PID

::: {.chaptermeta}
Chapter 5 of 17 · Volume I · Time O(1) per tick · Space O(1) state
:::

::: {.draftnote}
Scaffold: the chapter card, the invariant, and the lab ladder are in place. The
prose, the worked examples, and the C++20 implementation notes are still to be
written.
:::

::: {.patterncard title="Core invariant"}
A control loop is a periodic task whose deadline and jitter are determined by the timer that triggers it and by the work done inside the ISR.
:::

### Introduction

A control loop is a periodic task. Its quality depends on the timer that triggers it, the jitter of the ISR, and the arithmetic of the PID update.

This chapter is a self-contained entry in the *Bare Metal Foundations* volume. It
states the problem, the invariant that solves it, and the three labs that turn
the invariant into working firmware.

### The Problem

#### Problem — timers field i o pid

A motor control loop oscillates because the timer jitter is larger than the derivative term's time step.

### The Solution

Use a hardware timer with input capture, timestamp the control sample, and compute the derivative against the measured interval rather than the nominal period.

### Pattern Recognition

| Cue in the statement | What it points at |
|:---|:---|
| input capture | Timers, Field I/O, PID |
| quadrature | Timers, Field I/O, PID |
| PID | Timers, Field I/O, PID |
| jitter | Timers, Field I/O, PID |
| fixed-point | Timers, Field I/O, PID |

### Implementation

```cpp
// C++20 skeleton — header-only, no exceptions, no RTTI.
// The concrete types live in code/include; this block is the shape of the
// implementation the chapter will fill in.
namespace embedded::timers_field_i_o_pid {

struct Config {
  static constexpr std::uint32_t kBase = 0x40000000u;
};

template <typename Derived>
class Facade {
 public:
  constexpr void step() noexcept { static_cast<Derived*>(this)->step_impl(); }
};

}  // namespace embedded::timers_field_i_o_pid
```

### Lab 1 — Guided: Measure timer jitter

Walk through the smallest example that exercises the invariant. Write down the
state before and after the operation, then compile the skeleton and inspect the
generated code.

### Lab 2 — Independent: Decode quadrature in hardware

Extend the skeleton with the real peripheral or protocol data. Keep the
invariant visible in the type system and add a host-side test that fails when
the invariant is broken.

### Lab 3 — Challenge: Tune a PID loop with real deadlines

Remove the safety net: run the same scenario with interrupts enabled, a
different clock, and a fault injected at the least convenient point. Document
the detection mechanism and the safe response.

### Common Pitfalls

::: {.pitfall title="Pitfall"}
Computing PID gains in floating point on a Cortex-M0 and missing the deadline during the software emulation.
:::

### Exercises

1. Capture a PWM period with input capture.
2. Implement a fixed-point PID.
3. Plot jitter against interrupt load.

### Connections

This chapter belongs to Volume I — Bare Metal Foundations. Read the volume
opener first for the shared vocabulary, then follow the neighbouring chapters
for the mechanisms this one assumes. Appendix A holds register maps; Appendix C
holds the worked solutions.
