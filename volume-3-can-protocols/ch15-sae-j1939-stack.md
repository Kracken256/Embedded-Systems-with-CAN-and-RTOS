## SAE J1939 Stack

::: {.chaptermeta}
Chapter 15 of 17 · Volume III · Time O(1) per PGN · Space O(1) per connection
:::

::: {.draftnote}
Scaffold: the chapter card, the invariant, and the lab ladder are in place. The
prose, the worked examples, and the C++20 implementation notes are still to be
written.
:::

::: {.patterncard title="Core invariant"}
J1939 is a layered contract over CAN: PGN/SPN identify payload semantics, and the transport protocol fragments messages larger than a frame.
:::

### Introduction

J1939 is a layered contract over CAN. PGNs and SPNs identify payload semantics, and the transport protocol fragments messages larger than one frame.

This chapter is a self-contained entry in the *CAN Protocols* volume. It
states the problem, the invariant that solves it, and the three labs that turn
the invariant into working firmware.

### The Problem

#### Problem — sae j1939 stack

A diagnostic tool sees the wrong engine speed because it decodes the PGN before reassembling the transport protocol.

### The Solution

Reassemble TP.CM/TP.DT sessions before dispatching by PGN, validate the sequence numbers, and apply the SPN scaling after reassembly.

### Pattern Recognition

| Cue in the statement | What it points at |
|:---|:---|
| PGN | SAE J1939 Stack |
| SPN | SAE J1939 Stack |
| transport protocol | SAE J1939 Stack |
| address claim | SAE J1939 Stack |
| J1939 | SAE J1939 Stack |

### Implementation

```cpp
// C++20 skeleton — header-only, no exceptions, no RTTI.
// The concrete types live in code/include; this block is the shape of the
// implementation the chapter will fill in.
namespace embedded::sae_j1939_stack {

struct Config {
  static constexpr std::uint32_t kBase = 0x40000000u;
};

template <typename Derived>
class Facade {
 public:
  constexpr void step() noexcept { static_cast<Derived*>(this)->step_impl(); }
};

}  // namespace embedded::sae_j1939_stack
```

### Lab 1 — Guided: Decode a PGN by hand

Walk through the smallest example that exercises the invariant. Write down the
state before and after the operation, then compile the skeleton and inspect the
generated code.

### Lab 2 — Independent: Build a TP.CM reassembly

Extend the skeleton with the real peripheral or protocol data. Keep the
invariant visible in the type system and add a host-side test that fails when
the invariant is broken.

### Lab 3 — Challenge: Stress the address-claim state machine

Remove the safety net: run the same scenario with interrupts enabled, a
different clock, and a fault injected at the least convenient point. Document
the detection mechanism and the safe response.

### Common Pitfalls

::: {.pitfall title="Pitfall"}
Assuming a PGN fits in one frame and ignoring the transport protocol.
:::

### Exercises

1. Decode a PGN and its SPNs.
2. Implement a TP.CM receiver.
3. Run an address-claim simulation.

### Connections

This chapter belongs to Volume III — CAN Protocols. Read the volume
opener first for the shared vocabulary, then follow the neighbouring chapters
for the mechanisms this one assumes. Appendix A holds register maps; Appendix C
holds the worked solutions.
