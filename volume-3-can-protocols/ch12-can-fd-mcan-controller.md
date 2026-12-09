## CAN FD, M_CAN Controller

::: {.chaptermeta}
Chapter 12 of 17 · Volume III · Time O(1) frame · Space O(1) message RAM
:::

::: {.draftnote}
Scaffold: the chapter card, the invariant, and the lab ladder are in place. The
prose, the worked examples, and the C++20 implementation notes are still to be
written.
:::

::: {.patterncard title="Core invariant"}
CAN FD gains payload efficiency by switching to a faster data phase; the controller must switch bit rate exactly at the BRS edge and keep the CRC coherent across it.
:::

### Introduction

CAN FD gains payload efficiency by switching to a faster data phase. The controller must switch bit rate at the BRS edge and keep the CRC coherent across the switch.

This chapter is a self-contained entry in the *CAN Protocols* volume. It
states the problem, the invariant that solves it, and the three labs that turn
the invariant into working firmware.

### The Problem

#### Problem — can fd m can controller

An M_CAN transmits FD frames with corrupt CRC because the data-phase timing is programmed for the wrong clock divider.

### The Solution

Program the data bit timing from the same clock source as the arbitration timing, verify the BRS polarity, and check the transceiver's FD capability.

### Pattern Recognition

| Cue in the statement | What it points at |
|:---|:---|
| CAN FD | CAN FD, M_CAN Controller |
| BRS | CAN FD, M_CAN Controller |
| M_CAN | CAN FD, M_CAN Controller |
| message RAM | CAN FD, M_CAN Controller |
| DLC | CAN FD, M_CAN Controller |

### Implementation

```cpp
// C++20 skeleton — header-only, no exceptions, no RTTI.
// The concrete types live in code/include; this block is the shape of the
// implementation the chapter will fill in.
namespace embedded::can_fd_m_can_controller {

struct Config {
  static constexpr std::uint32_t kBase = 0x40000000u;
};

template <typename Derived>
class Facade {
 public:
  constexpr void step() noexcept { static_cast<Derived*>(this)->step_impl(); }
};

}  // namespace embedded::can_fd_m_can_controller
```

### Lab 1 — Guided: Configure an M_CAN for FD

Walk through the smallest example that exercises the invariant. Write down the
state before and after the operation, then compile the skeleton and inspect the
generated code.

### Lab 2 — Independent: Map the message RAM

Extend the skeleton with the real peripheral or protocol data. Keep the
invariant visible in the type system and add a host-side test that fails when
the invariant is broken.

### Lab 3 — Challenge: Inject a BRS timing error

Remove the safety net: run the same scenario with interrupts enabled, a
different clock, and a fault injected at the least convenient point. Document
the detection mechanism and the safe response.

### Common Pitfalls

::: {.pitfall title="Pitfall"}
Using a classic CAN transceiver for FD frames and assuming the bit-rate switch is transparent.
:::

### Exercises

1. Configure nominal and data bit timing.
2. Map a filter to message RAM.
3. Compare standard and FD frame traces.

### Connections

This chapter belongs to Volume III — CAN Protocols. Read the volume
opener first for the shared vocabulary, then follow the neighbouring chapters
for the mechanisms this one assumes. Appendix A holds register maps; Appendix C
holds the worked solutions.
