## CANopen, CiA 301

::: {.chaptermeta}
Chapter 16 of 17 · Volume III · Time O(1) object access · Space O(1) per object
:::

::: {.draftnote}
Scaffold: the chapter card, the invariant, and the lab ladder are in place. The
prose, the worked examples, and the C++20 implementation notes are still to be
written.
:::

::: {.patterncard title="Core invariant"}
CANopen models a device as an object dictionary; PDOs and SDOs are just communication views onto that dictionary.
:::

### Introduction

CANopen models a device as an object dictionary. PDOs and SDOs are communication views onto that dictionary, and NMT controls the state machine.

This chapter is a self-contained entry in the *CAN Protocols* volume. It
states the problem, the invariant that solves it, and the three labs that turn
the invariant into working firmware.

### The Problem

#### Problem — canopen cia 301

A CANopen node ignores a PDO because the mapping is configured after the node enters operational state.

### The Solution

Configure PDO mappings in pre-operational state, validate the mapping length against the object dictionary, and start the heartbeat only after the transition succeeds.

### Pattern Recognition

| Cue in the statement | What it points at |
|:---|:---|
| object dictionary | CANopen, CiA 301 |
| PDO | CANopen, CiA 301 |
| SDO | CANopen, CiA 301 |
| NMT | CANopen, CiA 301 |
| heartbeat | CANopen, CiA 301 |

### Implementation

```cpp
// C++20 skeleton — header-only, no exceptions, no RTTI.
// The concrete types live in code/include; this block is the shape of the
// implementation the chapter will fill in.
namespace embedded::canopen_cia_301 {

struct Config {
  static constexpr std::uint32_t kBase = 0x40000000u;
};

template <typename Derived>
class Facade {
 public:
  constexpr void step() noexcept { static_cast<Derived*>(this)->step_impl(); }
};

}  // namespace embedded::canopen_cia_301
```

### Lab 1 — Guided: Implement an object dictionary

Walk through the smallest example that exercises the invariant. Write down the
state before and after the operation, then compile the skeleton and inspect the
generated code.

### Lab 2 — Independent: Configure a PDO mapping

Extend the skeleton with the real peripheral or protocol data. Keep the
invariant visible in the type system and add a host-side test that fails when
the invariant is broken.

### Lab 3 — Challenge: Run NMT state transitions

Remove the safety net: run the same scenario with interrupts enabled, a
different clock, and a fault injected at the least convenient point. Document
the detection mechanism and the safe response.

### Common Pitfalls

::: {.pitfall title="Pitfall"}
Writing to an object dictionary entry while it is mapped into an active PDO.
:::

### Exercises

1. Build an object dictionary.
2. Map a PDO and trace it.
3. Drive an NMT state machine.

### Connections

This chapter belongs to Volume III — CAN Protocols. Read the volume
opener first for the shared vocabulary, then follow the neighbouring chapters
for the mechanisms this one assumes. Appendix A holds register maps; Appendix C
holds the worked solutions.
