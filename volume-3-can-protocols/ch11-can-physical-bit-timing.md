## CAN Physical Bit Timing

::: {.chaptermeta}
Chapter 11 of 17 · Volume III · Time O(1) register write · Space O(1) configuration
:::

::: {.draftnote}
Scaffold: the chapter card, the invariant, and the lab ladder are in place. The
prose, the worked examples, and the C++20 implementation notes are still to be
written.
:::

::: {.patterncard title="Core invariant"}
Bit timing is a budget: propagation segment plus phase segments must absorb oscillator tolerance and propagation delay for every node on the bus.
:::

### Introduction

A CAN bit is a budget. The propagation segment, the phase segments, and the oscillator tolerance must fit inside one bit time for every node on the bus.

This chapter is a self-contained entry in the *CAN Protocols* volume. It
states the problem, the invariant that solves it, and the three labs that turn
the invariant into working firmware.

### The Problem

#### Problem — can physical bit timing

A 1 Mbit/s bus works on the bench but fails in the field because the sample point is too early for the cable delay.

### The Solution

Move the sample point to roughly 75–80 % of the bit time, increase the SJW, and verify against the oscillator tolerance of every node.

### Pattern Recognition

| Cue in the statement | What it points at |
|:---|:---|
| bit time | CAN Physical Bit Timing |
| sample point | CAN Physical Bit Timing |
| synchronization jump width | CAN Physical Bit Timing |
| propagation delay | CAN Physical Bit Timing |

### Implementation

```cpp
// C++20 skeleton — header-only, no exceptions, no RTTI.
// The concrete types live in code/include; this block is the shape of the
// implementation the chapter will fill in.
namespace embedded::can_physical_bit_timing {

struct Config {
  static constexpr std::uint32_t kBase = 0x40000000u;
};

template <typename Derived>
class Facade {
 public:
  constexpr void step() noexcept { static_cast<Derived*>(this)->step_impl(); }
};

}  // namespace embedded::can_physical_bit_timing
```

### Lab 1 — Guided: Calculate a 500 kbit/s bit timing

Walk through the smallest example that exercises the invariant. Write down the
state before and after the operation, then compile the skeleton and inspect the
generated code.

### Lab 2 — Independent: Measure sample-point margin

Extend the skeleton with the real peripheral or protocol data. Keep the
invariant visible in the type system and add a host-side test that fails when
the invariant is broken.

### Lab 3 — Challenge: Stress the bus with worst-case stubs

Remove the safety net: run the same scenario with interrupts enabled, a
different clock, and a fault injected at the least convenient point. Document
the detection mechanism and the safe response.

### Common Pitfalls

::: {.pitfall title="Pitfall"}
Computing bit timing with nominal cable delay and ignoring transceiver loop delay.
:::

### Exercises

1. Compute a bit-timing table.
2. Measure the sample-point margin.
3. Vary the bus length to find the limit.

### Connections

This chapter belongs to Volume III — CAN Protocols. Read the volume
opener first for the shared vocabulary, then follow the neighbouring chapters
for the mechanisms this one assumes. Appendix A holds register maps; Appendix C
holds the worked solutions.
