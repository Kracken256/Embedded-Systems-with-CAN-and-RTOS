## Fault Confinement, Gatekeeper

::: {.chaptermeta}
Chapter 13 of 17 · Volume III · Time O(1) state check · Space O(1) counters
:::

::: {.draftnote}
Scaffold: the chapter card, the invariant, and the lab ladder are in place. The
prose, the worked examples, and the C++20 implementation notes are still to be
written.
:::

::: {.patterncard title="Core invariant"}
Fault confinement keeps a defective node from disrupting the bus; error counters are the trigger for state transitions and the gatekeeper decides when to rejoin.
:::

### Introduction

A defective node must not take down the bus. Error counters detect the defect, and a gatekeeper decides when the node may rejoin after a bus-off.

This chapter is a self-contained entry in the *CAN Protocols* volume. It
states the problem, the invariant that solves it, and the three labs that turn
the invariant into working firmware.

### The Problem

#### Problem — fault confinement gatekeeper

A node resets itself after every bus-off and immediately transmits again, causing the bus to oscillate between recovery and failure.

### The Solution

Implement an exponential back-off with a quiet period, gate re-entry on a clean bus sample, and expose the error counters to diagnostics.

### Pattern Recognition

| Cue in the statement | What it points at |
|:---|:---|
| TEC | Fault Confinement, Gatekeeper |
| REC | Fault Confinement, Gatekeeper |
| bus-off | Fault Confinement, Gatekeeper |
| error passive | Fault Confinement, Gatekeeper |
| gatekeeper | Fault Confinement, Gatekeeper |

### Implementation

```cpp
// C++20 skeleton — header-only, no exceptions, no RTTI.
// The concrete types live in code/include; this block is the shape of the
// implementation the chapter will fill in.
namespace embedded::fault_confinement_gatekeeper {

struct Config {
  static constexpr std::uint32_t kBase = 0x40000000u;
};

template <typename Derived>
class Facade {
 public:
  constexpr void step() noexcept { static_cast<Derived*>(this)->step_impl(); }
};

}  // namespace embedded::fault_confinement_gatekeeper
```

### Lab 1 — Guided: Implement TEC/REC transitions

Walk through the smallest example that exercises the invariant. Write down the
state before and after the operation, then compile the skeleton and inspect the
generated code.

### Lab 2 — Independent: Build a bus-off recovery policy

Extend the skeleton with the real peripheral or protocol data. Keep the
invariant visible in the type system and add a host-side test that fails when
the invariant is broken.

### Lab 3 — Challenge: Simulate a babbling node

Remove the safety net: run the same scenario with interrupts enabled, a
different clock, and a fault injected at the least convenient point. Document
the detection mechanism and the safe response.

### Common Pitfalls

::: {.pitfall title="Pitfall"}
Clearing the error counters by reset without waiting for the bus to become idle.
:::

### Exercises

1. Trace the TEC/REC state machine.
2. Implement a recovery timer.
3. Inject dominant bits and observe confinement.

### Connections

This chapter belongs to Volume III — CAN Protocols. Read the volume
opener first for the shared vocabulary, then follow the neighbouring chapters
for the mechanisms this one assumes. Appendix A holds register maps; Appendix C
holds the worked solutions.
