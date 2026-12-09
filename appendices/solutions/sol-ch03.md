### Chapter 3 — Exceptions, NVIC Latency

#### Exercise 1 — Entry and nested latency

The entry latency is the sum of the four phases named in the chapter:

$$
L_{\text{entry}} = c_{\text{stack}} + c_{\text{vec}} + c_{\text{refill}} + c_{\text{first}}
= 12 + 3 + 12 + 7 = 34\ \text{cycles}.
$$

At \(f_{\text{HCLK}} = 170\ \text{MHz}\),

$$
T_{\text{entry}} = \frac{L_{\text{entry}}}{f_{\text{HCLK}}}
= \frac{34}{170\times10^6}
= 200\ \text{ns}.
$$

The handler reaches its critical store 58 cycles after the first handler
instruction, so \(C_{\text{crit}} = 58\) and, with no non-preemptible blocking
interval (\(B = 0\)),

$$
T_{\text{react}} = \frac{L_{\text{entry}} + C_{\text{crit}} + B}{f_{\text{HCLK}}}
= \frac{34 + 58 + 0}{170\times10^6}
= \frac{92}{170\times10^6}
= 541.2\ \text{ns}.
$$

For the nested case, \(N = 3\) higher-group handlers preempt the 250-cycle
target. Each of the four handlers pays one entry and one return, and each
handler's own cost is charged once:

$$
L_{\text{complete}}(3) = (3+1)(L_{\text{entry}} + L_{\text{return}})
+ \sum_{k=0}^{3} C_k
= 4(34 + 12) + (250 + 420 + 380 + 640).
$$

$$
L_{\text{complete}}(3) = 4 \times 46 + 1690 = 184 + 1690 = 1874\ \text{cycles}.
$$

$$
T_{\text{complete}} = \frac{1874}{170\times10^6}
= 11.02\ \mu\text{s}.
$$

The valve adds 3 ms, so the requirement-to-command time is

$$
T_{\text{total}} = 3\ \text{ms} + 11.02\ \mu\text{s}
= 3.011\ \text{ms}.
$$

The 20 ms deadline is met with \(20 - 3.011 = 16.989\ \text{ms}\) of margin.
The useful warning is that the 200 ns entry figure is not the number to report
for an output written late in the handler. One 640-cycle preemptor alone adds
\(46 + 640 = 686\) cycles, or \(4.04\ \mu\text{s}\), which is more than twenty
times the raw entry latency. The deadline still holds because the valve, not the
software, dominates; the software term is bounded rather than negligible by
accident.

#### Exercise 2 — Grouping arithmetic

With `AIRCR.PRIGROUP = 5` on a four-bit implementation,

$$
b_g = \min(7 - 5, 4) = 2, \qquad b_s = 4 - 2 = 2.
$$

The group is the upper two bits of the implemented nibble and the subpriority is
the lower two bits. The bytes decode as follows:

| Entry | Byte | Nibble | Nibble binary | Group | Sub | Decode |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| A | `0x00` | `0x0` | `0000` | 0 | 0 | group 0, sub 0 |
| B | `0x40` | `0x4` | `0100` | 1 | 0 | group 1, sub 0 |
| C | `0x50` | `0x5` | `0101` | 1 | 1 | group 1, sub 1 |
| D | `0x60` | `0x6` | `0110` | 1 | 2 | group 1, sub 2 |
| E | `0xA0` | `0xA` | `1010` | 2 | 2 | group 2, sub 2 |

With B, C, and D pending together, all three are in group 1. No one preempts
another, because preemption requires a strictly lower group number. The
subpriority only orders them when the NVIC has to choose among simultaneously
pending exceptions. B has subpriority 0, C has 1, and D has 2, so the order is
B, then C, then D. B runs to completion; C is selected at B's exception return;
D is selected at C's.

If B is active and C and D are pending, the execution priority is group 1. C and
D are also group 1, so neither satisfies the strict inequality and neither
preempts. At B's return, C runs first (subpriority 1), then D (subpriority 2).
The same rule means that C, arriving while B is active, waits for B even though
the two have different subpriorities.

If A becomes pending while B is active, A's group is 0 and B's group is 1, so
\(0 < 1\) and A preempts at the next instruction boundary. If A, B, C, and D are
all pending together, A runs first, then the B/C/D sequence.

This grouping provides \(2^{b_g} = 2^2 = 4\) preemption levels, one per group,
and \(2^{b_s} = 4\) sublevels within each group. The product is 16, the number
of distinct priority bytes. Subpriority does not create a preemption level: two
exceptions in the same group never preempt each other. E, in group 2, is less
urgent than every group-1 entry and runs only after all of B, C, and D have
completed. The header's `preemption_priority(0x50, PriorityGroup::prigroup5)`
returns 1 and `subpriority(0x50, PriorityGroup::prigroup5)` returns 1, which
confirms the hand decode.

#### Exercise 3 — Compile-time priority proof

The table records the IRQ number, the priority byte as it will be written to
`NVIC->IP[n]`, and whether the entry is a safety function. The predicate extracts
the group with `preemption_priority` and requires every safety group to be
strictly less than every non-safety group:

```cpp
#include <array>

#include "hal/ch03_nvic_fault.hpp"
#include "test_support.hpp"

namespace {

using embedded::hal::PriorityGroup;
using embedded::hal::preemption_priority;
using embedded::u8;

struct PriorityEntry {
  u8 irq;
  u8 priority;
  bool safety;
};

constexpr std::array<PriorityEntry, 4> kPriorityTable{{
    {40u, 0x00u, true},
    {18u, 0x80u, false},
    {19u, 0x90u, false},
    {41u, 0xC0u, false},
}};

constexpr bool safety_dominates(
    const std::array<PriorityEntry, 4>& table) noexcept {
  for (const PriorityEntry& safety : table) {
    if (!safety.safety) {
      continue;
    }
    for (const PriorityEntry& other : table) {
      if (other.safety) {
        continue;
      }
      if (preemption_priority(safety.priority, PriorityGroup::prigroup4) >=
          preemption_priority(other.priority, PriorityGroup::prigroup4)) {
        return false;
      }
    }
  }
  return true;
}

static_assert(safety_dominates(kPriorityTable),
              "a safety IRQ shares a group with a non-safety IRQ");

// A failing static_assert cannot be part of a passing build, so the negative
// case is exercised at run time. It proves the predicate is not vacuous.
constexpr std::array<PriorityEntry, 4> kSharedGroupTable{{
    {40u, 0x00u, true},
    {18u, 0x00u, false},
    {19u, 0x90u, false},
    {41u, 0xC0u, false},
}};

}  // namespace

void test_priority_proof() {
  CHECK(safety_dominates(kPriorityTable));
  CHECK(!safety_dominates(kSharedGroupTable));
  CHECK(preemption_priority(0x00u, PriorityGroup::prigroup4) == 0u);
  CHECK(preemption_priority(0x80u, PriorityGroup::prigroup4) == 4u);
  CHECK(preemption_priority(0x90u, PriorityGroup::prigroup4) == 4u);
  CHECK(preemption_priority(0xC0u, PriorityGroup::prigroup4) == 6u);
}
```

With `PRIGROUP = 4`, \(b_g = 3\), so the group is the implemented nibble shifted
right by one: `0x00` is group 0, `0x80` and `0x90` are both group 4, and `0xC0`
is group 6. The valid table satisfies \(0 < 4\), \(0 < 4\), and \(0 < 6\). The
shared table changes the ADC to `0x00`, making the safety group equal to the
ADC group; the predicate returns false, and the `static_assert` would reject
that table at compile time.

A runtime check cannot replace the `static_assert` for a fixed configuration.
It can be compiled out of a release build, it runs only after startup has
programmed the priorities, and it checks whichever table object the code
happened to reach rather than every build of the table. Worse, the bytes
actually written to `NVIC->IP` can be hand-written in an initialization
function and diverge from the table the check examines. The `static_assert`
makes the invalid configuration unbuildable, before any interrupt can fire, and
the host test's negative case proves the predicate rejects the shared group
rather than accepting everything.

#### Exercise 4 — HardFault diagnosis

Split `CFSR = 0x0000_8200` into its three subregisters:

| Field | Bits | Value | Decode |
| :--- | :--- | :--- | :--- |
| `MMFSR` | `[7:0]` | `0x00` | No MemManage fault; `MMARVALID = 0` |
| `BFSR` | `[15:8]` | `0x82` | `PRECISERR` (bit 1) and `BFARVALID` (bit 7) |
| `UFSR` | `[31:16]` | `0x0000` | No UsageFault |

`BFSR = 0x82` is `1000_0010`: bit 1 is `PRECISERR`, a precise data bus error,
and bit 7 is `BFARVALID`. There is no `IBUSERR`, `IMPRECISERR`, `UNSTKERR`, or
`STKERR`. `HFSR = 0x4000_0000` sets bit 30, `FORCED`, so the BusFault escalated
to HardFault. That is the expected result when `SHCSR.BUSFAULTENA` is clear: the
configurable BusFault handler is disabled, so the processor takes HardFault and
records the original cause in `CFSR`.

`BFAR = 0x5000_0000` is valid because `BFARVALID` is set. `MMFAR` is not valid,
because `MMARVALID` is clear. On the STM32G4, `0x5000_0000` is the ADC register
block, so the first diagnostic question is whether the ADC clock was enabled
before the store. The fault is precise, which means the store did not complete;
the peripheral state is not trustworthy.

`EXC_RETURN = 0xFFFF_FFED` decodes as follows:

| Bit | Value | Meaning |
| :--- | :--- | :--- |
| 4 | 0 | Extended frame, 104 bytes including the 18-word FP area |
| 3 | 1 | Return to thread mode |
| 2 | 1 | The frame is on `PSP` |
| 1 | 0 | Always zero in the valid encodings |
| 0 | 1 | `EXC_RETURN` marker |

The faulting thread used the process stack and had a live FP context. Because
the frame is extended, the basic frame begins 18 words above the captured
`PSP`: `PC` is at `PSP + 0x60`, not `PSP + 0x18`, and `xPSR` is at
`PSP + 0x64`. `frame_from_stack(psp, 0xFFFF_FFED)` performs that adjustment.
The handler itself runs on `MSP`, so it must read `PSP` to find the frame.

The first three actions of the fault handler are:

1. Capture the record before clearing anything: save `LR` (`EXC_RETURN`) and
   `PSP` at handler entry, before any function call can clobber them; read
   `CFSR`, `HFSR`, `MMFAR`, and `BFAR`, copy the stacked `PC` and `xPSR`, then
   clear the write-one-to-clear bits in `CFSR` and `HFSR`. Store the record in
   a `.noinit` region that reset does not erase.
2. Drive the outputs to the hazard-defined safe state: open the hydraulic dump
   valve, disable the motor PWM, and apply the brake. This happens before reset,
   because reset takes time and the ram may still be moving.
3. Reset the MCU or wait for the watchdog. Do not return to the faulting
   instruction; a precise store that faulted has not completed, and the thread's
   register and memory state cannot be trusted to resume.

The safe-state decision is therefore to latch the fault and stop the machine,
not to attempt recovery in place. A bus fault on a peripheral register can mean
a missing clock, a bad address, or a peripheral that has been reset; retrying
the same store in the same context faults again. If reset is suppressed for
diagnostics, the outputs must remain in the safe state for the entire waiting
period.

The `SHCSR` bit that would have kept the fault at BusFault priority is
`BUSFAULTENA`, bit 17 (`0x0002_0000`). With it set, a precise data bus fault in
thread mode enters the BusFault handler with `HFSR.FORCED` clear. If the fault
occurs inside a handler whose priority is equal to or more urgent than the
BusFault priority, the fault can still escalate, so the BusFault priority must
also be more urgent than the handlers that can fault.

#### Exercise 5 — Tail-chain and late-arrival timing

Take cycle 0 as the completion of A's last instruction. B is pending in the same
group.

| Case | Calculation | B or C first instruction |
| :--- | :--- | :--- |
| B tail-chained at A's return | \(0 + 6\) | cycle 6 |
| B after a full return and fresh entry | \(0 + 12 + 34\) | cycle 46 |
| C higher group at cycle 4 of A's stacking | \(12 + 6\) | cycle 18 |
| C higher group at cycle 50, after A's first instruction | \(50 + 34\) | cycle 84 |

The tail-chain reuses the frame already on the stack. It skips the 12-cycle
unstacking and the thread-mode excursion, so B starts 6 cycles after A's last
instruction. A full return plus a fresh entry costs \(12 + 34 = 46\) cycles, so
tail-chaining saves 40 cycles.

Late arrival is different. At cycle 4, A's 12-cycle stacking is already in
progress. The core cannot discard the words it has written; it finishes the
committed stacking and substitutes C's vector before the first handler
instruction. The switch adds about 6 cycles to the entry that was already under
way, so C's first instruction is at \(12 + 6 = 18\). A full second entry after
A's frame completed would have cost \(12 + 34 = 46\) cycles, so late arrival
saves 28 cycles in this case.

At cycle 50, A has already executed its first instruction at cycle 34. C's
arrival is a normal preemption, not a late arrival: the hardware stacks A's
handler context and performs a full 34-cycle entry, so C's first instruction is
at \(50 + 34 = 84\). The 6-cycle late-arrival penalty does not apply because no
stacking was in progress when C asserted.

The press brake is the cycle-50 case with C's group set equal to A's group: the
safety edge arrives while the ADC handler is already running, but the brake is
not in a strictly more urgent group. The higher-group late arrival therefore
never occurs, and the brake does not preempt. At A's return the brake is pending,
but so is the ADC again; both have the same group, and IRQ 18 wins the
exception-number tie-break over IRQ 40. The 6-cycle tail-chain is awarded to the
ADC, not to the brake. In the overloaded case the ADC is pending at every
return, so the brake never becomes the selected exception and its wait is
unbounded. The press brake's 63 ms delay is one observation of that unbounded
wait, not a missing 6-cycle optimization.

The 6-cycle tail-chain is therefore not a safety mechanism. It accelerates
whichever exception wins the group, subpriority, and exception-number
arbitration. Only the strict group inequality makes the safety path independent
of the aggressor's execution time. With that inequality in place, the brake
preempts the ADC directly (34 cycles) or late-arrives during the ADC's entry
(18 cycles), and the tail-chain is no longer needed to bound the safety path.