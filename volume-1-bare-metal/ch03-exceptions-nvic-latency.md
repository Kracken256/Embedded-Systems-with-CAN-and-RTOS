## Exceptions, NVIC Latency

::: {.chaptermeta}
Chapter 3 of 17 · Volume I · Time \(O(1)\) entry, \(O(N)\) nested · Space \(O(1)\) frame
:::

::: {.designcard title="Core invariant"}
Interrupt latency is not a datasheet number. It is the sum of the stacking
sequence, the vector fetch, the pipeline refill, and the first instruction of the
handler. That sum is bounded only when the group priority of the safety input is
strictly more urgent than the group priority of every source that can be pending
at the same time. Priorities decide which pending exception wins; subpriority
only breaks a tie between exceptions that are already pending together.
:::

The safety gate on a press brake opens while the ram is moving. The limit switch
asserts and the NVIC sets one pending bit. The handler that drives the hydraulic
dump valve must run before the ram travels another few millimetres. The
requirement is 20 ms from the switch edge to the valve command. On the bench the
response is 180 µs. On the machine, during a high-current cut, the valve command
arrives 63 ms late, and in one test it does not arrive at all.

The difference is not the switch, wiring, or compiler; it is the priority
assignment. The current-loop ADC runs at 20 kHz on the same preemption priority as
the safety input. When the ADC handler
overruns its 50 µs period, the NVIC has two pending exceptions in the same group
at every exception return. It applies the only tie-break it has left, the
exception number, and the ADC has the lower number. The safety input is pending,
enabled, and correctly configured, and it still never runs.

This chapter derives the rules behind that failure and builds a host-testable
C++20 model of them, so the priority table can be tested before it is flashed.

### Learning Objectives

By the end of this chapter the reader can:

1. Decode exception numbers, `VTOR`, `ICSR`, `SHPR1` through `SHPR3`, the NVIC
   enable, pending, active, and priority banks, and `AIRCR.PRIGROUP` from their
   architectural definitions.
2. Compute the effective group and subpriority fields for all eight `PRIGROUP`
   encodings on a part that implements four priority bits, and explain why some
   encodings collapse to the same partition.
3. Distinguish preemption from tail-chaining and late arrival, and calculate the
   entry, return, and nested-preemption costs in cycles and microseconds.
4. Decode a standard or floating-point-extended exception frame from the stack
   pointer and `EXC_RETURN`, including the meaning of `EXC_RETURN` bit 4 and the
   `FPCCR`, `FPCAR`, and `CONTROL.FPCA` state that lazy stacking depends on.
5. Diagnose a HardFault from `CFSR`, `HFSR`, `MMFAR`, and `BFAR`, identify which
   stack held the faulting frame, and choose a safe state instead of returning to
   a corrupt context.
6. Implement and host-test a priority model, a frame decoder, a fault decoder,
   and a `BASEPRI` guard, then prove that a safety input's group priority is
   strictly more urgent than every source that can delay it.

### The Problem

#### Problem — the press brake that arrived 63 ms late

The controller is an STM32G474 running at 170 MHz. Two interrupts matter here:

| Signal | IRQ | Period | Worst-case handler | Old priority byte |
| :--- | :--- | :--- | :--- | :--- |
| Current-loop ADC end of conversion | 18 | 50 µs | 7,000 cycles nominal, 8,900 cycles at high current | `0x80` |
| Safety gate limit switch, EXTI line 12 | 40 | event | 60 cycles to the valve store | `0x80` |

The old firmware uses `AIRCR.PRIGROUP = 3`: four group bits and no subpriority on
this part. Both priority bytes are `0x80`, so both exceptions are in group 8. The
ADC handler is nominally 7,000 cycles, or 41.2 µs at 170 MHz. At high current the
floating-point notch filter takes its slow path and the handler grows to 8,900
cycles, or 52.4 µs. The ADC period is 50 µs, so the ADC is already pending again
when the handler returns. That is 104.7 percent load.

The safety switch is pending during that entire time. It cannot preempt the ADC
because both have group priority 8 and the preemption rule is strict: a new
exception preempts only if its group priority is numerically lower than the
execution priority. At the exception return the NVIC compares both; same group and
subpriority means the lower exception number wins. IRQ 18 beats IRQ 40, so the
ADC re-enters, overruns again, and the cycle repeats.

| Operating point | ADC cycles per period | ADC load | Brake response |
| :--- | :--- | :--- | :--- |
| Nominal | 7,000 / 8,500 | 82.4 % | 0.18 ms |
| High current | 8,900 / 8,500 | 104.7 % | 63 ms |
| Sustained overload test | 8,900 / 8,500 | 104.7 % | no handler entry for 140 ms |

The audit used the headline number from the core datasheet: 12 cycles of
interrupt latency, or 70.6 ns at 170 MHz, and concluded that the safety path had
a margin of more than five orders of magnitude. That figure describes only the
stacking phase on a zero-wait-state memory system. It omits the vector fetch, the
pipeline refill, the first handler instruction, the priority decision, and whether
the selected exception is the one the designer cared about.

The failure has a precise form. Let \(g(x)\) be the group priority of exception
\(x\), where a smaller number is more urgent. Let \(e(t)\) be the exception that
is active at time \(t\). A pending exception \(y\) can preempt at time \(t\) only
if

$$
g(y) < g(e(t)).
$$

If \(g(y) = g(e(t))\), the NVIC will not preempt, however low the subpriority of
\(y\) is. Equal group priority makes the safety path not a scheduling problem with
a large margin but an unbounded one while the ADC overruns.

### The Solution

The fix is a priority assignment by deadline, not by event rate, plus a test that
makes the assignment executable.

1. **Assign every safety function to the most urgent group it can tolerate.** The
   brake switch moves to group 0; it must never wait behind a control loop.
2. **Assign control loops to a lower group.** The ADC moves to group 4. Missing
   its period degrades control quality but does not violate the safety deadline.
3. **Use subpriority only inside a group.** It orders exceptions that become
   pending at the same instant and never grants preemption. Two functions that
   must preempt one another need different groups.
4. **Bound the non-preemptible section.** A `BASEPRI` guard masks only priorities
   numerically greater than or equal to its threshold, so it can protect a
   shared control buffer without blocking the safety group.
5. **Compute the full entry cost and the nested worst case.** Measure with the
   DWT cycle counter; do not infer latency from the datasheet headline.
6. **Make the fault path diagnosable.** Capture `CFSR`, `HFSR`, `MMFAR`, `BFAR`,
   and `EXC_RETURN` before clearing anything, then enter the hazard-defined safe
   state.

The resulting table for the reference controller is:

| Function | IRQ | Deadline | Group | Sub | Priority byte | `PRIGROUP = 4` decode |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| Safety gate | 40 | 20 ms | 0 | 0 | `0x00` | group 0, sub 0 |
| ADC current loop | 18 | 50 µs | 4 | 0 | `0x80` | group 4, sub 0 |
| CAN receive | 19 | 2 ms | 4 | 1 | `0x90` | group 4, sub 1 |
| Housekeeping | 41 | 100 ms | 6 | 0 | `0xC0` | group 6, sub 0 |

`AIRCR.PRIGROUP = 4` gives three group bits and one subpriority bit, hence eight
preemption levels and two sublevels. The safety gate is now strictly more urgent
than every source that can be pending while it waits. The ADC can still overrun;
it can no longer decide whether the brake runs.

The invariant is encoded as a compile-time table. For every safety entry \(s\)
and every entry \(j\) that can be pending at the same time,

$$
g(s) < g(j).
$$

The table is checked by a `static_assert`, and the same table drives the host
model and the target initialization. A runtime comment such as "brake is high
priority" is not a proof. A `static_assert` that fails the build when two rows
share a group is.

::: {.insight title="Priority is a proof obligation, not a preference"}
The NVIC does not know which interrupt is a safety function; it knows a group
number, a subpriority, and an exception number. If safety does not win on the
group number, it relies on timing the hardware does not guarantee. The priority
table is part of the safety argument and belongs in version control next to the
hazard analysis.
:::

### Theoretical Foundations & Hardware Architecture

#### Exception numbers, vectors, and VTOR

ARMv7-M numbers exceptions from 1: Reset 1, NMI 2, HardFault 3, MemManage 4,
BusFault 5, UsageFault 6, SVCall 11, DebugMonitor 12, PendSV 14, and SysTick 15.
External interrupts start at 16, so IRQ \(n\) is exception number \(16+n\).

The vector table is an array of 32-bit addresses: word 0 is the initial stack
pointer, word 1 the reset handler, and word \(16+n\) the handler for IRQ \(n\).
`SCB->VTOR` holds the base in bits `[31:7]`; the low seven bits read as zero.
Entry \(n\) is fetched from `(VTOR & 0xFFFF_FF80) + 4n`, so the table is 128-byte
aligned. Write `VTOR`, then `DSB` and `ISB`, before enabling any interrupt.

System exceptions have their priorities in `SHPR1` through `SHPR3`; external
interrupts have one byte each in `NVIC->IP[n]`. On the STM32G4 only the upper four
bits are implemented; the low four read as zero and ignore writes. Every priority
resets to zero, the most urgent value, so enabling an interrupt before assigning
its priority creates a highest-priority interrupt by accident.

#### Group priority, subpriority, and the execution priority

`AIRCR.PRIGROUP` places a binary point in the eight-bit priority field. The number
of implemented group bits is

$$
b_g = \min(7 - p, 4),
$$

where \(p\) is the `PRIGROUP` value and 4 is the number of implemented priority
bits. The subpriority bits are the remainder, \(b_s = 4 - b_g\). Values 0 through
3 place the point below the implemented nibble, collapsing to four group bits and
no subpriority.

| `PRIGROUP` | Group bits \(b_g\) | Sub bits \(b_s\) | Preemption levels | Sublevels |
| :--- | :--- | :--- | :--- | :--- |
| 0, 1, 2, 3 | 4 | 0 | 16 | 1 |
| 4 | 3 | 1 | 8 | 2 |
| 5 | 2 | 2 | 4 | 4 |
| 6 | 1 | 3 | 2 | 8 |
| 7 | 0 | 4 | 1 | 16 |

The group number is the upper \(b_g\) bits of the implemented nibble and the
subpriority the lower \(b_s\) bits. With `PRIGROUP = 4`, `0x80` is group 4 sub 0
and `0x90` is group 4 sub 1; with `PRIGROUP = 3` both are group 8 and subpriority
does not exist. The same byte means different things under different groupings,
so a runtime change is a system-wide reconfiguration.

The execution priority is the group priority of the active exception; thread
mode is treated as the least urgent value. An exception preempts only when its
group number is strictly less than the execution priority. Within a group, the
lowest subpriority wins; when both are equal, the lowest exception number wins.
Those three rules are the whole policy; no fourth rule promotes a handler by
deadline.

#### Entry, return, tail-chaining, and late arrival

The hardware exception entry sequence writes an eight-word frame to the active
stack: `R0`, `R1`, `R2`, `R3`, `R12`, `LR`, `PC`, and `xPSR`. The stacking phase
is 12 cycles on a zero-wait-state system, limited by the write buffer. The core
then fetches the vector and refills the pipeline. A budget that counts only
stacking omits the vector fetch, the refill, and the first handler instructions,
so this book uses the conservative sum

$$
L_{\text{entry}} = c_{\text{stack}} + c_{\text{vec}} + c_{\text{refill}}
+ c_{\text{first}},
$$

with \(c_{\text{stack}} = 12\) and \(c_{\text{refill}} = 12\) cycles. The vector
fetch \(c_{\text{vec}}\) depends on the memory system; one or two cycles is
typical, and flash wait states add directly. The term \(c_{\text{first}}\) covers
the prologue up to the safety-critical store.

An exception return unstacks the frame in 12 cycles. Tail-chaining skips the
unstacking and thread-mode excursion when another exception is pending: the next
handler enters in about 6 cycles and reuses the frame already on the stack. A
burst of same-group interrupts can therefore consume the CPU without returning to
the main loop.

Late arrival is the other shortcut. If a higher-group exception becomes pending
while the core is stacking a lower-group frame, the core switches vector before
the first handler instruction. The frame is already being written, so the switch
adds about 6 cycles rather than a full second entry. It cannot rescue a design in
which safety and aggressor share a group, because a same-group exception does not
trigger it.

`ICSR` exposes the state: `VECTACTIVE` is the active exception number,
`VECTPENDING` the highest pending number, and `RETTOBASE` is set when no other
exception is active. `NVIC->ISPR` sets a pending bit, `NVIC->ICPR` clears it,
`NVIC->IABR` reads active bits, and `NVIC->STIR` triggers an interrupt by number.
A test can therefore force two pending bits and observe the selection without a
peripheral.

ARMv8-M adds `NVIC_ITNS`, which routes an interrupt to Secure or Non-secure
state. The STM32G4 is ARMv7-M; `0xE000_E380` is reserved and writes are ignored,
so a driver copied from an ARMv8-M example appears to work.

#### The stack frame and lazy floating-point stacking

The basic frame is 32 bytes. With a live FP context, the hardware can build a
104-byte extended frame: 18 additional words below the basic frame, holding `S0`
to `S15`, `FPSCR`, and one reserved word. The handler's stack pointer points to the
lowest address; the basic frame starts 18 words above. `EXC_RETURN` bit 4 is zero
for the extended frame and one for the standard frame. Reversing that polarity
reads the wrong eight words and reports a nonsense `PC`.

Lazy stacking separates reservation from write. On entry with
`FPCCR.LSPEN = 1`, the hardware reserves the 18-word area, records its address in
`FPCAR`, and sets `FPCCR.LSPACT`, but defers the writes. If the handler never
touches the FPU, they never happen. If it executes a floating-point instruction,
the hardware takes a lazy-stacking exception and writes the registers before the
instruction proceeds. `CONTROL.FPCA` records whether the thread has an active FP
context; `FPCCR.ASPEN` enables automatic preservation, and with `ASPEN = 0` and
`LSPEN = 1` preservation is lazy.

Reserve the full 104 bytes for every level that can have an FP context: the
reservation happens on entry even when writes are deferred, and a handler that
uses the FPU adds the write time to its own latency. Configure `ASPEN` and `LSPEN`
deliberately and test both a non-FPU and an FPU handler.

#### Fault escalation and safe-state diagnosis

MemManage, BusFault, and UsageFault are configurable exceptions enabled by
`SHCSR` bits `MEMFAULTENA`, `BUSFAULTENA`, and `USGFAULTENA`. A disabled fault,
or one that occurs while an equal-or-higher-priority fault handler is active,
escalates to HardFault with `HFSR.FORCED` set; a fault during entry or return can
also set `CFSR` stacking bits. The resulting HardFault still identifies the
original cause in `CFSR`.

`CFSR` is three subregisters in one word: `MMFSR` in bits `[7:0]`, `BFSR` in bits
`[15:8]`, and `UFSR` in bits `[31:16]`. `MMFAR` and `BFAR` hold the faulting
address when the corresponding valid bit is set. `HFSR.VECTTBL` means the vector
table read faulted; `HFSR.FORCED` means a configurable fault escalated. The
`CFSR` and `HFSR` status bits are write-one-to-clear: read them, copy them to a
fault record, clear them, and then decide.

`EXC_RETURN` bit 2 selects the stack: zero for `MSP`, one for `PSP`; bit 4 says
whether the frame is extended. A handler that does not decode both may read the
wrong frame or stack. Do not return: capture the record, drive outputs to the
hazard-defined state, then reset or wait for the watchdog. Returning to a faulted
instruction only faults again.

#### PRIMASK, BASEPRI, and FAULTMASK

`PRIMASK` masks every configurable exception except NMI and HardFault. It is the
tool for a short, unconditional critical section. `BASEPRI` masks exceptions
whose priority value is numerically greater than or equal to the threshold, but
it cannot mask priority 0. A threshold of `0x40` leaves groups 0 and 1 running
and masks groups 2 and below. A threshold of zero disables the mask. `FAULTMASK`
masks everything except NMI, including HardFault, and is cleared automatically on
exception return; it belongs in a fault-handling path, not in a normal driver.

`IrqGuard` uses `BASEPRI`. It saves `PRIMASK` and `BASEPRI`, writes the requested
threshold, and restores both in its destructor; because it does not change
`PRIMASK`, a guard nested inside a full critical section stays fully masked. A
full critical section would block the safety input, while a `BASEPRI` threshold
above the safety group would not.

### Mathematical Derivations

#### 1. Entry latency and the reaction budget

The entry latency in cycles is the sum defined above. The time is

$$
T_{\text{entry}} = \frac{L_{\text{entry}}}{f_{\text{HCLK}}}.
$$

For \(c_{\text{stack}} = 12\), \(c_{\text{vec}} = 3\), \(c_{\text{refill}} = 12\),
and \(c_{\text{first}} = 7\), \(L_{\text{entry}} = 34\) cycles. At
\(f_{\text{HCLK}} = 170\) MHz, \(T_{\text{entry}} = 200\) ns. The reaction time to
the safety-critical store adds the cycles \(C_{\text{crit}}\) between the first
instruction and that store, plus the longest non-preemptible blocking interval
\(B\):

$$
T_{\text{react}} = \frac{L_{\text{entry}} + C_{\text{crit}} + B}{f_{\text{HCLK}}}.
$$

With \(C_{\text{crit}} = 60\) and \(B = 0\), the reaction time is 94 cycles, or
553 ns. The hydraulic valve adds milliseconds; the software term is negligible
only because it is bounded by the priority assignment.

| Symbol | Meaning | Unit |
| :--- | :--- | :--- |
| \(L_{\text{entry}}\) | cycles from request to first handler instruction | cycle |
| \(c_{\text{stack}}\) | stacking-phase cycles, 12 on Cortex-M4 | cycle |
| \(c_{\text{vec}}\) | vector fetch cycles, including wait states | cycle |
| \(c_{\text{refill}}\) | pipeline refill cycles, 12 in this budget | cycle |
| \(c_{\text{first}}\) | first handler instructions to the critical store | cycle |
| \(f_{\text{HCLK}}\) | processor clock | Hz |
| \(T_{\text{entry}}\) | entry latency | s |
| \(C_{\text{crit}}\) | cycles from handler entry to the critical store | cycle |
| \(B\) | longest non-preemptible blocking interval | cycle |
| \(T_{\text{react}}\) | request-to-store reaction time | s |

#### 2. Nested preemption and completion time

Let exception 0 be the target handler and let \(N\) higher-group exceptions
preempt it before it completes. Each preemption adds one entry and one return;
the target adds its own entry, handler, and return. With a common entry cost and
return cost,

$$
L_{\text{complete}}(N) = (N+1)(L_{\text{entry}} + L_{\text{return}})
+ \sum_{k=0}^{N} C_k,
$$

where \(C_k\) is the handler cost of exception \(k\). For \(L_{\text{entry}} = 34\),
\(L_{\text{return}} = 12\), \(N = 3\), and handler costs 250, 420, 380, and 640
cycles, the completion time is

$$
4 \times 46 + 1690 = 1874 \text{ cycles},
$$

or 11.02 µs at 170 MHz. The target's own first instruction still arrives after
34 cycles; the nested term measures completion, not entry. A deadline that
applies to an output written late in the handler must use the completion form.

| Symbol | Meaning | Unit |
| :--- | :--- | :--- |
| \(N\) | number of higher-group preemptions | count |
| \(L_{\text{return}}\) | exception return cycles, 12 | cycle |
| \(C_k\) | handler cost of exception \(k\) | cycle |
| \(L_{\text{complete}}\) | request-to-return completion time | cycle |

The design condition for every function \(i\) is

$$
T_{\text{entry}} + \frac{C_i + B_i}{f_{\text{HCLK}}} \le D_i,
$$

and for every safety function \(s\) and every source \(j\) that can be pending
while \(s\) waits, the strict group condition \(g(s) < g(j)\) must hold. The
second condition is not implied by the first. The press brake satisfied a
latency inequality on paper and violated the group condition, which is why its
actual latency had no bound.

#### 3. Priority partition and the number of levels

For a part with \(B\) implemented priority bits, the partition satisfies

$$
b_g(p) + b_s(p) = B, \qquad b_g(p) = \min(7-p, B).
$$

The number of distinct preemption levels is \(2^{b_g}\), and the number of
sublevels within each group is \(2^{b_s}\). The product is \(2^B\), the number of
distinct priority bytes. On the STM32G4, \(B = 4\), so there are at most 16
distinct priorities. With `PRIGROUP = 4`, \(b_g = 3\) and \(b_s = 1\): eight
groups, two sublevels each. With `PRIGROUP = 7`, \(b_g = 0\): every interrupt is
in group 0, so no interrupt can preempt another. That is legal for a cooperative
scheduler but catastrophic for a safety input.

The number of usable preemption levels is also a resource budget. Every
independent deadline that must preempt another needs a distinct group. Eight groups
suffice for safety, current loop, position loop, communications, and housekeeping;
they do not suffice for forty tasks. Then reduce the number of distinct deadlines
rather than share a group and hope that subpriority saves it.

| Symbol | Meaning | Unit |
| :--- | :--- | :--- |
| \(B\) | implemented priority bits, 4 on STM32G4 | bit |
| \(p\) | `AIRCR.PRIGROUP` encoding, 0 to 7 | index |
| \(b_g(p)\) | effective group bits | bit |
| \(b_s(p)\) | effective subpriority bits | bit |
| \(2^{b_g}\) | number of preemption levels | count |
| \(2^{b_s}\) | number of sublevels per group | count |

### Pattern Recognition

| Cue in the failure report | Mechanism to inspect | Test that proves the fix |
| :--- | :--- | :--- |
| Safety input late only under heavy load | Equal group priority; subpriority cannot preempt | Force the aggressor to overrun and measure the safety handler entry |
| Handler runs once, then the system stalls | Tail-chaining between same-group sources; lower IRQ number wins the tie | Force two pending bits and read `ICSR.VECTPENDING` |
| Latency doubles when a float is live | FP-extended frame or lazy stacking; `EXC_RETURN` bit 4 is zero | Decode `EXC_RETURN` in the handler and read `FPCCR.LSPACT` |
| HardFault with no obvious bad instruction | `CFSR` subregister, `HFSR.FORCED`, `MMFAR`/`BFAR` valid bits | Capture the fault record and decode it with `FaultDecoder` |
| Priority write has no effect | Unimplemented low nibble or wrong `PRIGROUP` | Read back `NVIC->IP[n]` and `AIRCR.PRIGROUP` |
| A pending bit disappears after two events | Pending is a bit, not a counter; one handler call serves both events | Force the source twice before the handler and count calls |
| Critical section blocks the safety input | `PRIMASK` instead of a `BASEPRI` threshold | Assert `BASEPRI` and verify the safety IRQ still enters |

### Structured Diagrams & Register Maps

The following trace is the failing schedule. The ADC handler is active; the
brake becomes pending; the return arbitration chooses the ADC again because both
are in the same group and IRQ 18 has the lower number.

```
time  ->
thread        | ADC handler ........................ | ADC handler ..........
ADC pending   |______________________|______________________|___________
brake pending |        |___________________________________________________
              ^ brake edge                  ^ return: both pending
                                            ^ tie-break selects IRQ 18, not IRQ 40
```

With the safety input in group 0 and the ADC in group 4, the brake preempts the
ADC handler at the next instruction boundary. The ADC frame is stacked, the brake
handler runs, and the ADC resumes:

```
thread        | ADC handler ...... |            | ADC handler ..............
brake         |                    | brake ISR  |
              ^ brake edge         ^ preempt    ^ return to ADC
```

The register map for the exception and fault path is:

| Address | Register | Bits | Field | Access | Meaning |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `0xE000_ED08` | `SCB->VTOR` | `[31:7]` | `TBLOFF` | RW | Vector-table base, 128-byte aligned |
| `0xE000_ED0C` | `SCB->AIRCR` | `[31:16]` | `VECTKEY` | WO | Write `0x05FA` to change the register |
| `0xE000_ED0C` | `SCB->AIRCR` | `[10:8]` | `PRIGROUP` | RW | Priority binary point |
| `0xE000_ED18` | `SCB->SHPR1` | `[7:0]`, `[15:8]`, `[23:16]` | `MEM`, `BUS`, `USG` | RW | MemManage, BusFault, UsageFault priorities |
| `0xE000_ED1C` | `SCB->SHPR2` | `[31:24]` | `SVC` | RW | SVCall priority |
| `0xE000_ED20` | `SCB->SHPR3` | `[7:0]`, `[23:16]`, `[31:24]` | `DEBUG`, `PENDSV`, `SYSTICK` | RW | DebugMonitor, PendSV, and SysTick priorities |
| `0xE000_ED24` | `SCB->SHCSR` | `[18:16]` | `USGFAULTENA`, `BUSFAULTENA`, `MEMFAULTENA` | RW | Enable configurable fault handlers |
| `0xE000_E400` + \(n\) | `NVIC->IP[n]` | `[7:4]` | `PRI_n` | RW | Per-IRQ priority; low nibble reads zero |
| `0xE000_E100` + \(4\lfloor n/32\rfloor\) | `NVIC->ISER` | `[n \operatorname{mod} 32]` | `SETENA` | RW | Enable IRQ \(n\) |
| `0xE000_E180` + \(4\lfloor n/32\rfloor\) | `NVIC->ICER` | `[n \operatorname{mod} 32]` | `CLRENA` | RW | Disable IRQ \(n\) |
| `0xE000_E200` + \(4\lfloor n/32\rfloor\) | `NVIC->ISPR` | `[n \operatorname{mod} 32]` | `SETPEND` | RW | Set pending bit |
| `0xE000_E280` + \(4\lfloor n/32\rfloor\) | `NVIC->ICPR` | `[n \operatorname{mod} 32]` | `CLRPEND` | RW | Clear pending bit |
| `0xE000_E300` + \(4\lfloor n/32\rfloor\) | `NVIC->IABR` | `[n \operatorname{mod} 32]` | `ACTIVE` | RO | Active bit |
| `0xE000_EF00` | `NVIC->STIR` | `[8:0]` | `INTID` | WO | Software trigger for an enabled IRQ |
| `0xE000_ED04` | `SCB->ICSR` | `[8:0]` | `VECTACTIVE` | RO | Active exception number |
| `0xE000_ED04` | `SCB->ICSR` | `[20:12]` | `VECTPENDING` | RO | Highest pending exception number |
| `0xE000_ED04` | `SCB->ICSR` | `[11]` | `RETTOBASE` | RO | No other active exception |
| `0xE000_ED28` | `SCB->CFSR` | `[7:0]`, `[15:8]`, `[31:16]` | `MMFSR`, `BFSR`, `UFSR` | R/W1C | Configurable fault status |
| `0xE000_ED2C` | `SCB->HFSR` | `[1]`, `[30]`, `[31]` | `VECTTBL`, `FORCED`, `DEBUGEVT` | R/W1C | HardFault status |
| `0xE000_ED34` | `SCB->MMFAR` | `[31:0]` | `ADDRESS` | RW | MemManage fault address |
| `0xE000_ED38` | `SCB->BFAR` | `[31:0]` | `ADDRESS` | RW | BusFault fault address |
| `0xE000_EF34` | `FPCCR` | `[31]`, `[30]`, `[0]` | `ASPEN`, `LSPEN`, `LSPACT` | RW | FP preservation control and state |
| `0xE000_EF38` | `FPCAR` | `[31:3]` | `ADDRESS` | RW | Address of the reserved FP save area |

The exception frame layout, as offsets from the stack pointer the handler sees,
is:

| Offset | Standard frame | Extended frame | Contents |
| :--- | :--- | :--- | :--- |
| `0x00` | `R0` | `S0` | First stacked register or FP register |
| `0x04` | `R1` | `S1` | Second register |
| `0x08` | `R2` | `S2` | Third register |
| `0x0C` | `R3` | `S3` | Fourth register |
| `0x10` | `R12` | `S4` | Intra-procedure scratch or FP register |
| `0x14` | `LR` | `S5` | Return address or FP register |
| `0x18` | `PC` | `S6` | Interrupted instruction or FP register |
| `0x1C` | `xPSR` | `S7` | Status register or FP register |
| `0x20` | not present | `S8` | FP register |
| `0x24` | not present | `S9` | FP register |
| `0x28` | not present | `S10` | FP register |
| `0x2C` | not present | `S11` | FP register |
| `0x30` | not present | `S12` | FP register |
| `0x34` | not present | `S13` | FP register |
| `0x38` | not present | `S14` | FP register |
| `0x3C` | not present | `S15` | FP register |
| `0x40` | not present | `FPSCR` | FP status and control |
| `0x44` | not present | reserved | Alignment word |
| `0x48` | not present | `R0` | Basic frame begins 18 words above the handler SP |
| `0x4C` | not present | `R1` | Basic frame |
| `0x50` | not present | `R2` | Basic frame |
| `0x54` | not present | `R3` | Basic frame |
| `0x58` | not present | `R12` | Basic frame |
| `0x5C` | not present | `LR` | Return address |
| `0x60` | not present | `PC` | Faulting or interrupted instruction |
| `0x64` | not present | `xPSR` | Thumb bit in bit 24 |

The standard frame occupies offsets `0x00` through `0x1C`; the extended frame
occupies `0x00` through `0x64`. The table is deliberately written from the
handler's stack pointer, because that is the pointer the handler actually holds.
The basic frame is not at a fixed absolute address; it is 18 words above the
extended frame's base.

### Implementation — Verified C++20

The header separates the architectural facts from the behavioural model. `Nvic`
is a compile-time register map with no pointer dereference. `NvicModel` has one
pending bit and one active bit per line, exactly like the hardware, and reproduces
the starvation when two lines share a group. `ExceptionFrame` decodes the eight
basic words from the stack pointer and `EXC_RETURN`; `FaultDecoder` turns `CFSR`,
`HFSR`, `MMFAR`, and `BFAR` into a small report without allocating or printing;
`IrqGuard` is the `BASEPRI` threshold guard described above.

`PriorityGroup` is a scoped enumeration with a `u8` underlying type. A scoped
enumeration cannot carry member functions, so `group_bits`, `sub_bits`, and
`preemption_levels` are `constexpr` free functions over it. This is a language
constraint, not a compromise: the functions are usable in `static_assert`, where
the partition belongs.

```cpp
@@INCLUDE:code/include/hal/ch03_nvic_fault.hpp@@
```

The model's selection rule is the one that matters for latency. It rejects a
candidate that is disabled, not pending, or already active, and it rejects a
candidate whose group priority is greater than or equal to the current execution
priority, so a same-group exception cannot preempt even with a lower subpriority.
Among the rest it selects the lowest group, then the lowest subpriority, then the
lowest IRQ number; the loop is ascending, so the first candidate wins the tie.

The host test is the executable form of the chapter's invariants. It checks the
grouping partition for all eight encodings, the priority selection rules, the
tail-chain and late-arrival bookkeeping, the standard and extended frame
offsets, the fault classifications, and the nesting behavior of `IrqGuard`.

```cpp
@@INCLUDE:code/tests/test_ch03.cpp@@
```

The verification command is:

```bash
g++ -std=c++20 -Wall -Wextra -Werror -pedantic -Wconversion \
    -Wsign-conversion -Wshadow -Wundef -fno-exceptions -fno-rtti \
    -Icode/include -Icode/tests code/tests/test_ch03.cpp \
    -o /tmp/test_ch03
/tmp/test_ch03
```

The observed result is:

```text
test_ch03: ok
```

The target footprint follows from the member sizes. `Nvic` has no storage, and
`NvicModel` is host-only and never linked into the target image.

| Object | Size on Cortex-M | Contents |
| :--- | :--- | :--- |
| `Nvic` | 0 B | compile-time constants only |
| `NvicModel` | 340 B | three 8-word bit banks, 240 priority bytes, one group |
| `ExceptionFrame` | 36 B | eight words, two flags, padding |
| `FaultReport` | 16 B | kind, eight flags, fault address, padding |
| `IrqGuard` | 12 B | saved `PRIMASK`, saved `BASEPRI`, threshold |

`highest_pending()` scans 240 lines in the host model, which is \(O(1)\) because
the line count is fixed by the architecture; on the target the NVIC selects in
combinational logic. `frame_from_stack()` decodes eight words,
`FaultDecoder::decode()` is a fixed mask sequence, and the guard is two register
writes each way. No operation allocates or is superlinear.

MISRA C++:2023 rationale for the header:

- every narrowing conversion is an explicit `static_cast`;
- the register map uses integer constants, not integer-to-pointer conversions;
- the frame decoder is the documented pointer boundary: its caller supplies a
  stack region of at least 26 words, and the function reads only the eight words
  it declares;
- no C++ bit-fields are used; masks and shifts are explicit;
- `FaultKind` and `PriorityGroup` have fixed `u8` underlying types;
- the host interrupt-state functions are inline and have no dynamic storage;
- `IrqGuard` is non-copyable and non-movable, so a guard cannot be duplicated or
  destroyed twice;
- the target assembly boundary is limited to `MRS` and `MSR` for `PRIMASK` and
  `BASEPRI`.

::: {.note title="Why the model is not a queue"}
A hardware pending bit is a latch, not a counter. If the ADC fires twice before
its handler runs, the second event sets the bit that is already set; the handler
runs once and must inspect the peripheral to count the events. Modelling pending
state as a queue would hide the behavior that starves the brake and make the host
test pass on a design that fails on silicon.
:::

### Lab 1 — Guided: Measure exception entry latency

**Goal.** Measure the interval from an interrupt request to the first instruction
of the handler, and compare it with the 34-cycle budget.

1. Configure a timer to toggle a GPIO at a known rate and enable its interrupt at
   group 4. In the handler, make the first instruction toggle a second GPIO.
2. Measure the delay between the edges with an oscilloscope, or capture
   `DWT->CYCCNT` in the handler and subtract the request timestamp. Repeat 1,000
   times; keep minimum, maximum, and mean.
3. Repeat with a floating-point value live in thread mode. The handler must
   capture `EXC_RETURN` at entry, store it, and decode bit 4; the extended frame
   should appear as bit 4 equal to zero.
4. Compare the measured cycles with \(12 + c_{\text{vec}} + 12 + c_{\text{first}}\).
   Attribute the difference to flash wait states, bus contention, and the stack
   write buffer. If it is large, check whether the vector table is in flash or
   SRAM.
5. Repeat with the handler executing one floating-point instruction. Measure the
   additional cost of the lazy FPU save and confirm that `FPCCR.LSPACT` was set
   during the handler.

**Deliverable.** A table of frame type, `EXC_RETURN`, predicted cycles, and
measured minimum, maximum, and mean, with the difference attributed. The lab is
complete when the measured maximum, not just the mean, is below the budget.

### Lab 2 — Independent: Configure priority grouping

**Goal.** Build a priority table that gives the safety input a strict group
advantage, then prove it with the host model and the target registers.

1. Choose `PRIGROUP = 4` (three group bits, one subpriority bit) and write
   `AIRCR` with the `0x05FA` key. Read the register back and confirm the field.
2. Assign `0x00` to the safety gate, `0x80` to the ADC, `0x90` to CAN receive,
   and `0xC0` to housekeeping. Compute each group and subpriority by hand first.
3. Add the same four rows to a `constexpr` table and a `static_assert` that every
   safety group is strictly less than every group that can be pending. Make the
   assertion fail on purpose by changing the ADC to `0x00`, then restore it.
4. Use `NvicModel` to force the ADC and safety bit pending together and confirm
   that the model selects safety. Then force the ADC active and safety pending,
   and confirm no preemption until the ADC completes.
5. On the target, read back all four `NVIC->IP` bytes with interrupts disabled,
   enable them, and repeat Lab 1 with the ADC deliberately overrunning. Confirm
   that safety still enters within budget.

**Deliverable.** The priority table, the `static_assert`, the model's selection
trace, and the measured worst-case safety latency under ADC overload. The lab is
complete when the overload test, not the nominal test, passes.

### Lab 3 — Challenge: Build a tail-chained ISR

**Goal.** Observe tail-chaining and late arrival directly, and show why neither
one can rescue an equal-group design.

1. Configure two timer interrupts in the same group with different subpriorities.
   Force both pending in the same cycle. The lower subpriority runs first, and the
   second is tail-chained when the first returns.
2. Measure the interval between the last instruction of the first handler and
   the first of the second; compare it with a full return plus a fresh entry. Use
   `DWT->CYCCNT` and `ICSR.RETTOBASE` to confirm the core never returned to
   thread mode.
3. Create a late arrival: raise a third interrupt to a more urgent group while
   the first handler is still stacking. Decode `ICSR.VECTACTIVE` in the third
   handler and confirm the vector switched before the first handler executed.
4. Now make the third interrupt share the first interrupt's group. Repeat the
   experiment. The late arrival disappears, and the third handler waits for the
   first to complete. This is the press-brake failure in miniature.
5. Run 1,000 tail-chained pairs, record the maximum stack high-water mark, and
   verify that no pending bit was lost. A pending bit that is set twice must
   still produce one handler entry, not two.

**Deliverable.** A timing trace for each case, the measured tail-chain and
late-arrival costs, and a one-page explanation of why the equal-group case has no
bounded response. The lab is complete when the equal-group trace shows the third
handler waiting behind the first, not preempting it.

### Common Pitfalls

::: {.pitfall title="Pitfall 1 — Budgeting only the 12-cycle headline"}
**Root cause.** The datasheet's 12 cycles describe the stacking phase on a
zero-wait-state system; the vector fetch, pipeline refill, first instructions,
and flash wait states are additional. **Symptom.** A design with a large
paper margin misses its deadline when the vector table or the handler code runs
from slow flash. **Fix.** Use the full entry equation, include the vector fetch
wait states, and measure the maximum with `DWT->CYCCNT`.
:::

::: {.pitfall title="Pitfall 2 — Giving the safety input the same group as a high-rate source"}
**Root cause.** Preemption is decided by group priority; subpriority only breaks
ties among simultaneously pending exceptions. Equal groups mean no preemption,
and the lower exception number wins the return arbitration. **Symptom.** The
safety handler is late only under load, and the delay grows with the aggressor's
rate. **Fix.** Give every safety function a strictly more urgent group, encode
the rule in a `static_assert`, and run an overload test that forces the aggressor
to overrun.
:::

::: {.pitfall title="Pitfall 3 — Changing PRIGROUP with interrupts enabled"}
**Root cause.** `PRIGROUP` reinterprets every priority byte: a pending exception
that was in a lower group can become equal or more urgent than the active
exception, and distinct bytes can collapse into the same group. **Symptom.**
Spurious preemption or new starvation immediately after a runtime grouping
change. **Fix.** Change `PRIGROUP` only during initialization with interrupts
masked, re-evaluate every priority byte, follow the write with `DSB` and `ISB`,
and test the complete table, not one register.
:::

::: {.pitfall title="Pitfall 4 — Enabling lazy FPU stacking without the stack budget"}
**Root cause.** The extended frame reserves 104 bytes per level, and the
reservation happens on entry even when the register writes are deferred.
`EXC_RETURN` bit 4 is zero for the extended frame. **Symptom.** Stack overflow in
a nested FPU handler, or a fault decoder that reads the basic frame from the
wrong offset and reports a nonsense `PC`. **Fix.** Reserve the extended frame at
every level, configure `FPCCR.ASPEN` and `LSPEN` deliberately, decode bit 4
correctly, and test with both FPU and non-FPU handlers.
:::

### Chapter Summary

An exception is a hardware-mediated call with a fixed entry cost and a
programmable arbitration policy. Entry costs stacking, vector fetch, refill, and
the first handler instruction; arbitration is group priority first, subpriority
second, exception number third. Subpriority and exception number order only
exceptions already pending together and never grant preemption.

The press brake failed because its safety input shared a group with a 20 kHz
source that could overrun its period. The NVIC refused to preempt, then chose the
lower-numbered exception at every return. The fix is not a faster handler; it is
a strict group separation, a bounded `BASEPRI` critical section, a full latency
budget, and a test that forces the overload case.

The C++20 header makes the policy executable: `PriorityGroup` and its free
functions encode the partition, `Nvic` records the architectural addresses,
`NvicModel` reproduces pending, active, grouping, and tie-break behavior,
`ExceptionFrame` and `FaultDecoder` make the stack and fault state inspectable,
and `IrqGuard` bounds the non-preemptible section without blocking safety. The
host test fails when any of those statements stops being true.

### Exercises

1. **Entry and nested latency.** A Cortex-M4 runs at 170 MHz with
   \(c_{\text{stack}} = 12\), \(c_{\text{vec}} = 3\), \(c_{\text{refill}} = 12\),
   and \(c_{\text{first}} = 7\). The safety handler reaches its critical store
   58 cycles after entry. Compute \(L_{\text{entry}}\), \(T_{\text{entry}}\), and
   \(T_{\text{react}}\). Then three higher-group handlers of 420, 380, and 640
   cycles preempt a 250-cycle handler. Compute the completion time with a
   12-cycle return and state whether a 20 ms deadline is met when the valve adds
   3 ms.

2. **Grouping arithmetic.** `AIRCR.PRIGROUP = 5` on a four-bit implementation.
   Priority bytes are A = `0x00`, B = `0x40`, C = `0x50`, D = `0x60`, and
   E = `0xA0`. Compute the group and subpriority of each. With B, C, and D
   pending, which runs first? If B is active and C and D are pending, what
   happens at B's return? If A becomes pending while B is active, does it
   preempt? How many preemption levels does this grouping provide?

3. **Compile-time priority proof.** Design a `constexpr` table with fields for
   IRQ number, priority byte, and a safety flag. Write a `constexpr` predicate
   that returns true only when every safety entry's group is strictly less than
   every non-safety entry's group, using `PRIGROUP = 4`. Show a `static_assert`
   for a valid table and explain why a runtime check cannot replace it. Include a
   host test that proves the predicate fails for an invalid table.

4. **HardFault diagnosis.** A target reports `CFSR = 0x0000_8200`,
   `HFSR = 0x4000_0000`, `BFAR = 0x5000_0000`, and
   `EXC_RETURN = 0xFFFF_FFED`. Decode the fault kind, valid address bits,
   escalation, stack, and frame type. State the first three actions of the fault
   handler and the safe-state decision. Which `SHCSR` bit would have kept the
   fault at BusFault priority?

5. **Tail-chain and late-arrival timing.** IRQ A is active and IRQ B is pending
   in the same group. A's handler completes at cycle 0. A full return costs 12
   cycles, a fresh entry costs 34 cycles, and a tail-chain costs 6 cycles.
   Compute B's first-instruction time for tail-chain and return-plus-entry. Then
   place a higher-group IRQ C at cycle 4 of A's 12-cycle stacking, and at cycle 50
   after A's first instruction. Compute C's first-instruction time for each case,
   using a 6-cycle late-arrival penalty. Explain which case is the press brake and
   why the 6-cycle tail-chain did not help.

### Connections

Chapter 1 established `VTOR` and the vector table; this chapter consumes both and
adds the priority and frame rules that startup must leave in a known state.
Chapter 2's register API is the intended way to touch `AIRCR`, `SHPR`, and the
NVIC banks without integer-to-pointer casts. Chapter 4 adds DMA interrupts,
which are additional pending sources with their own deadlines. Chapter 7 uses
PendSV and the same exception frame for RTOS context switching. Chapter 8
measures the cycles predicted here with the DWT. Chapter 17 returns to `VTOR`
when a dual-bank bootloader relocates the table. Appendix A maps the Cortex-M
registers, Appendix B maps the FDCAN interrupt sources, and Appendix C contains
the worked solutions.