## Fault Confinement, Gatekeeper

::: {.chaptermeta}
Chapter 13 of 37 · Volume III · test_ch13
:::

At 06:04 on a January morning, Line 4 lost servo axis A for the fourth time
in two weeks. The drive had been replaced after the first failure, the cable
after the second, and the transceiver after the third. Each repair held for a
few days and failed again in the cold. The controller log was identical every
time: the axis sent one bad frame, disappeared for a fraction of a second,
reappeared, sent another bad frame, and took the line down. The oscilloscope
showed a healthy bus between the disappearances. The axis was not losing the
bus. It was leaving it and re-entering at the wrong moment, and every re-entry
corrupted a frame that another node was transmitting.

::: {.designcard title="The rejoin permit"}
A node that has been bus-off may rejoin only after the recovery sequence, an
elapsed bounded back-off, and a freshly observed quiet bus. A controller reset,
a watchdog restart, or an application retry cannot shorten that path. The error
counters are the detector, the state machine is the confinement, and the
gatekeeper is the only door back.
:::

### Learning Objectives

By the end of this chapter you will be able to:

1. Compute the transmit and receive error counter trajectories and identify the
   error-active, error-passive, and bus-off boundaries.
2. Derive the recovery time \(128 \times 11\) bit times, the exponential
   back-off ladder, and the worst-case rejoin latency at a given bit rate.
3. Explain why a single bus-idle gap is not a quiet window, and estimate the
   probability that a faulty bus passes the observation test.
4. Decode the STM32G4 `ECR` and `PSR` fields, including the receive-passive
   bit and the dual use of `REC` during recovery.
5. Use `BusOffManager`, `TxMailbox`, and `CanGatekeeper` to confine a faulty
   node, and write a host test that fails when the recovery path is bypassed.

### The Problem

#### The Line 4 cold-morning rejoin loop

The axis controller transmits an 8-byte torque frame every 2 ms at 500
kbit/s. Its transceiver has a marginal recessive edge when the cabinet is cold:
the driver releases the bus slowly, and the node's own transmissions sample a
dominant level where the protocol expects a recessive one. The fault is in the
transmit path, so the axis receives other nodes' frames without error while
its own frames fail. The first bad frame adds 8 to the transmit error counter.
The sixteenth adds the last 8 that takes `TEC` to 128, above the passive
threshold of 127. The node is now error-passive. It still transmits, but its
error flag is recessive, so it can no longer overrule the bus with a dominant
flag. Sixteen more failures take `TEC` to 256, and the controller enters
bus-off.

The repair that made the failure repeatable was in the application, not the
transceiver. The error callback called the vendor reset function, and the 1 ms
housekeeping task called start. A reset clears `TEC`, `REC`, and the protocol
status flags. The controller comes back error-active with a full budget of 255
counts and waits only for a bus-idle condition: 11 consecutive recessive bits.
That condition occurs in every inter-frame gap, so the axis rejoined after tens
of microseconds, not after the standard's recovery sequence. It immediately
transmitted the pending torque frame, failed again, and answered with an active
error flag: six dominant bits in the middle of whichever frame was on the bus.
Every other node saw a corrupted frame. The axis accumulated 32 transmit errors
in 64 ms, went bus-off, and the watchdog reset it again.

| Time | Event | `TEC` | State |
|:--|:--|--:|:--|
| 06:04:00.000 | first bad torque frame | 8 | error-active |
| 06:04:00.030 | sixteenth bad frame | 128 | error-passive |
| 06:04:00.062 | thirty-second bad frame | 256 | bus-off |
| 06:04:00.063 | watchdog resets controller | 0 | error-active |
| 06:04:00.063 | first frame after rejoin | 8 | error-active |
| 06:04:00.095 | sixteenth frame after rejoin | 128 | error-passive |
| 06:04:00.127 | bus-off again | 256 | bus-off |

The loop period is about 127 ms: 64 ms to burn the counter and 63 ms for the
reset path, the task jitter, and the first retransmission. The axis watchdog is
250 ms, so the drive is declared missing on some cycles and not others. The
line controller reports a missing axis, then a missing I/O block, then a
missing safety frame, because each rejoin destroys a different node's frame.
Maintenance replaces whichever assembly the log names last. The defect is a
cold transceiver and a firmware policy that treats a reset as recovery.

Two properties matter for the design that follows. The counters are node-local
evidence: they rise and fall with that node's own successes and failures, and
they are the only protocol signal that separates a faulty transmitter from a
busy bus. The reset, however, erases the evidence without removing the cause.
After it, `ECR` reads zero and `PSR.LEC` reads 7, so the node looks healthier
than it has been all morning; a fault record that cannot survive a reset cannot
support a maintenance decision.

### The Solution

The solution is to make rejoin a one-way gate with three independent
conditions, and to make the application unable to satisfy them by restarting.
The conditions are checked in this order:

1. **Recovery.** The controller must have monitored 128 occurrences of 11
   consecutive recessive bits since the bus-off entry. In the STM32G4 the
   controller performs this count itself; the firmware must not clear `INIT`
   early, must not reset the controller, and must treat a `PSR.BO` that clears
   before the sequence as a hardware event to be verified, not a permission to
   transmit.
2. **Back-off.** A minimum delay measured in bit times must elapse from the
   bus-off entry. The delay is \(t_k = \min(t_{\min}2^k, t_{\max})\), with
   \(t_{\min}\) equal to the recovery window and \(k\) bounded at five. The
   first rejoin costs one recovery window, the second two, and the sixth and
   later attempts the ceiling of 32 recovery windows. The ladder gives a
   repeatedly failing node a progressively longer rest without letting the
   exponent overflow or the node disappear forever.
3. **Quiet window.** Immediately before the permit is granted, the node must
   observe 11 consecutive recessive bits after the back-off deadline. This is
   the same bus-idle condition that any transmitter integrates, but the gate
   requires it to be fresh: a dominant bit after the deadline resets the window
   and delays the permit by another 11 bits.

`CanGatekeeper` is the only object that can grant the permit. `try_rejoin()`
checks all three conditions, calls the manager's recovery transition, and
latches `rejoin_permit_`. `request_transmit()` refuses the frame unless the
manager is error-active, the permit is latched, the deadline has passed, and the
mailbox has a free slot. `reset()` is refused while the node is bus-off, so the
application cannot use a diagnostic reset to jump the gate. The only way to
clear the permit is to enter bus-off again, and the only way to set it is a
successful `try_rejoin()`.

The transmit side is a fixed-capacity mailbox. `TxMailbox<8>` holds at most
eight frames, orders them by a caller-supplied priority where a lower number is
more urgent, keeps equal priorities first-in first-out, supports cancellation by
identifier, and reports overflow as a value rather than dropping a frame. The
capacity is a compile-time parameter, so the object has a fixed size and the
driver never allocates on the interrupt path. A frame is admitted only while
the gate is open; the mailbox does not re-admit a frame after a state change.

The last part is diagnostic persistence. The counters disappear on reset, so
the firmware copies `TEC`, `REC`, `PSR`, the recovery progress, and the
exponent into a backup domain before the reset path can run. A boot that finds
a bus-off record starts in monitoring mode, observes without transmitting, then
applies the persisted back-off and the quiet-window test; Lab 3 develops this.

### Theoretical Foundations & Hardware Architecture

Fault confinement is the part of ISO 11898-1 that keeps one defective node from
stopping the network. It rests on two counters and three states. The counters
are not a log; they are a leaky integrator with an asymmetric gain. A transmit
error adds 8, a successful transmission subtracts 1, and the result saturates at
zero. A receive error adds 8, a successful reception subtracts 1, and the
counter saturates at 128. The asymmetry is deliberate: a node with a 12.5
percent error rate gains one count per attempt on average, while a node with a
10 percent error rate loses one count every ten attempts. The boundary between
convergence and confinement is an error rate of one ninth, derived in the next
section.

The three states follow from the counters:

| State | Entry condition | Transmit behaviour | Error flag |
|:--|:--|:--|:--|
| error-active | `TEC` ≤ 127 and `REC` ≤ 127 | normal | active, six dominant bits |
| error-passive | `TEC` > 127 or `REC` > 127 | still allowed | passive, six recessive bits |
| bus-off | `TEC` > 255 | disabled | none; node is off the bus |

Error-passive is a partial confinement, not a healthy state. The node can still
transmit and still consume arbitration and acknowledgement slots, but its error
flag cannot overrule another node's dominant bits, so a passive node cannot
destroy a frame that a healthy transmitter is sending. Bus-off is the full
confinement: the controller stops transmitting and receiving, freezes the
counters, and waits for the recovery sequence on the receive pin. Only a
transmit error can drive `TEC` above 255; a receive error can make a node
passive but cannot take it bus-off, which is why a receiver with a broken filter
or a stuck dominant input does not remove itself from the bus.

The receive counter has one special rule that is easy to miss. When `REC` is
above 127, the first successful reception sets it to a value between 119 and
127 in one step instead of subtracting 1. The model chooses 127, the passive
boundary, so one good frame returns a passive receiver to error-active. Without
the rule, a receiver that had reached 128 would need 128 consecutive successes
to leave the passive state, and a node that receives sporadically would stay
passive for a long time. The rule is a deliberate asymmetry in favour of
recovery.

The recovery sequence is defined on the receive pin, not on the transmitter.
After bus-off, the controller monitors the bus and counts occurrences of 11
consecutive recessive bits. ISO 11898-1 specifies 128 occurrences. The STM32G4
reference manual describes 129, an implementation detail of that controller;
the chapter uses the standard value of 128 and the test pins it. A driver that
uses the vendor count is one window more conservative, which is harmless; a
driver that uses fewer than 128 is not. At the end of the sequence the
controller resets both counters and returns to error-active. Clearing `INIT`
does not shorten the sequence; the reference manual is explicit that the
recovery cannot be bypassed by software.

The STM32G4 exposes the counters and the state in two registers. `ECR` at offset
`0x040` has a reset value of `0x0000_0000`:

| Field | Bits | Width | Reset | Meaning |
|:--|--:|--:|--:|:--|
| `TEC[7:0]` | 7:0 | 8 | 0 | transmit error counter, 0–255 |
| `REC[6:0]` | 14:8 | 7 | 0 | receive error counter, 0–127 |
| `RP` | 15 | 1 | 0 | receive error passive, set when `REC` reaches 128 |
| `CEL[7:0]` | 23:16 | 8 | 0 | error logging counter, clears on read, stops at 255 |
| reserved | 31:24 | 8 | 0 | keep at reset value |

`PSR` at offset `0x044` has a reset value of `0x0000_0707`. The two 7 values are
`LEC = 7` and `DLEC = 7`, which mean "no event since the last read", not "error
code 7":

| Field | Bits | Width | Reset | Meaning |
|:--|--:|--:|--:|:--|
| `LEC[2:0]` | 2:0 | 3 | 7 | last error code; 7 means no event since read |
| `ACT[1:0]` | 4:3 | 2 | 0 | activity: 0 sync, 1 idle, 2 receiver, 3 transmitter |
| `EP` | 5 | 1 | 0 | error-passive state |
| `EW` | 6 | 1 | 0 | error-warning state, at least one counter ≥ 96 |
| `BO` | 7 | 1 | 0 | bus-off state |
| `DLEC[2:0]` | 10:8 | 3 | 7 | data-phase last error code |
| `PXE`, `REDL`, `RBRS`, `RESI` | 14:11 | 4 | 0 | protocol exception and last received frame flags |
| `TDCV[6:0]` | 22:16 | 7 | 0 | secondary sample point, in minimum time quanta |
| reserved | 31:23 | 9 | 0 | keep at reset value |

During bus-off recovery the meaning of two fields changes. `REC` counts the
11-bit sequences that the controller has monitored, not receive errors, and
`LEC` is written with code 101 (bit0 error) each time a sequence completes. The
CPU can therefore watch the recovery progress without a separate timer. The
`TEC` field is 8 bits wide, so the value 256 that the standard uses in the
predicate `TEC > 255` is not representable in the register. The controller
detects the increment that would exceed 255, sets `PSR.BO`, and stops the
counter at 255. The host model in this chapter keeps 256 as an internal value so
the predicate is visible to a test; the register view and the model agree on the
state and disagree only on the last count.

The hardware also provides two modes that matter to a gatekeeper. Setting
`CCCR.INIT` stops all bus activity, and the controller sets `INIT` itself when
it enters bus-off. Clearing `INIT` starts the recovery wait. Setting `CCCR.MON`
puts the controller in bus monitoring mode: it receives valid frames, sends only
recessive bits, reroutes any internal dominant request so that it can monitor
it, and holds `TXBRP` in reset. A node that has just booted after an MCU reset
can therefore observe the bus for a full recovery sequence without transmitting
a single dominant bit. The firmware layer exists because the controller's recovery is autonomous: the
FDCAN leaves bus-off on its own, clears the counters, and can transmit the
moment the application queue is armed. The gatekeeper adds the policy the
controller does not implement: a bit-time delay, a permit that only one path
can grant, and a diagnostic record that survives an MCU reset.

### Mathematical Derivation

**Recovery time.** The recovery sequence is \(N_{\text{seq}}\) occurrences of
\(L_{\text{seq}}\) consecutive recessive bits. Each bit lasts \(t_{\text{bit}}\),
so the minimum time from bus-off entry to a recovered controller, assuming the
bus is recessive for the whole interval, is

$$
t_{\text{rec}}
= N_{\text{seq}} \cdot L_{\text{seq}} \cdot t_{\text{bit}}
= 128 \cdot 11 \cdot t_{\text{bit}}
= 1408\, t_{\text{bit}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{\text{rec}}\) | recovery sequence duration | s |
| \(N_{\text{seq}}\) | occurrences of the idle sequence, 128 | 1 |
| \(L_{\text{seq}}\) | bits per idle sequence, 11 | bit |
| \(t_{\text{bit}}\) | nominal bit time, \(1/f_{\text{CAN}}\) | s |

At 500 kbit/s, \(t_{\text{bit}} = 2\,\mu\text{s}\) and
\(t_{\text{rec}} = 2.816\,\text{ms}\). At 250 kbit/s it is 5.632 ms, and at
1 Mbit/s it is 1.408 ms. The recovery time scales linearly with the bit time,
so a slow bus pays more for the same number of windows.

**Back-off ladder.** The delay for failure number \(k\) is

$$
t_k = \min\left(t_{\min} 2^k,\ t_{\max}\right),
\qquad
t_{\min} = t_{\text{rec}},
\qquad
t_{\max} = t_{\min} 2^{5}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_k\) | back-off delay after the \(k\)-th consecutive bus-off | s |
| \(t_{\min}\) | minimum delay, one recovery window | s |
| \(t_{\max}\) | ceiling, 32 recovery windows | s |
| \(k\) | exponent, 0 to 5 | 1 |

The ladder in bit times is 1408, 2816, 5632, 11264, 22528, 45056, and then
45056 for every later failure. At 500 kbit/s those delays are 2.816, 5.632,
11.264, 22.528, 45.056, and 90.112 ms. The ceiling is a design choice, not a
standard value: an unbounded exponent would overflow a 32-bit bit counter after
31 doublings, and an unbounded delay would make a transient fault look like a
dead node.

**Rejoin latency.** The manager counts recovery bits and the back-off deadline
from the same bus-off instant, so the two intervals run concurrently. The
earliest rejoin is therefore

$$
t_{\text{rejoin}}(k)
= \max\left(t_{\text{rec}},\ t_k\right) + t_{\text{quiet}},
\qquad
t_{\text{quiet}} = 11\, t_{\text{bit}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{\text{rejoin}}\) | time from bus-off entry to an accepted rejoin | s |
| \(t_{\text{quiet}}\) | fresh quiet window, 11 bits | s |
| \(t_{\text{rec}}\) | recovery sequence duration | s |
| \(t_k\) | back-off delay | s |

The quiet term is conservative: it assumes a dominant bit arrives at the worst
instant just before the deadline, so the 11-bit window starts after the
deadline. For the sixth failure, \(\max(1408, 45056) + 11 = 45067\) bit times,
which is 90.134 ms at 500 kbit/s. If the integrator holds `INIT` for the
back-off and only then starts the recovery, the intervals are serial and the
bound becomes \(1408 + 45056 + 11 = 46475\) bit times, or 92.95 ms at 500
kbit/s. The host model implements the concurrent form; the serial form is the
conservative policy for a driver that wants a longer rest.

**Counter trajectory.** With a persistent transmit fault, every attempt adds 8
and no success subtracts. Starting from zero, after \(n\) failed attempts,

$$
\mathrm{TEC}_n = \min\left(8n,\ 256\right).
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\mathrm{TEC}_n\) | transmit error counter after \(n\) failures | count |
| \(n\) | number of consecutive failed transmissions | 1 |
| 8 | increment per transmit error | count |
| 256 | internal bus-off evidence value | count |

The passive threshold is crossed when \(8n > 127\), so \(n = 16\). The bus-off
threshold is crossed when \(8n > 255\), so \(n = 32\). With a 2 ms frame
period, the axis in the opening story reaches bus-off in 64 ms. If successes
interleave with failures, let \(e\) be the probability that an attempt fails.
The expected change per attempt is

$$
\Delta \mathrm{TEC} = 8e - (1 - e) = 9e - 1.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\Delta \mathrm{TEC}\) | expected counter change per attempt | count |
| \(e\) | probability that one transmit attempt fails | 1 |
| 8 | increment per transmit error | count |
| 1 | decrement per transmit success | count |

The counter is stationary at \(e = 1/9 = 11.11\) percent. Below that rate the
counter drifts down; above it the counter drifts up and eventually reaches
bus-off. This is the quantitative meaning of "fault confinement": the 8:1 gain
makes the node sensitive to a persistent defect and tolerant of the occasional
bit error that every bus sees.

**False-clean probability.** The quiet window is a statistical test only in the
weak sense that it can be fooled by a fault that is silent for 11 bits. Assume
that dominant disturbances arrive as a Poisson process with rate
\(\lambda\) per bit, independently of the window. The probability that a window
of \(W\) bits contains no disturbance is

$$
P_{\text{clean}}(W) = e^{-\lambda W},
\qquad
P_{\text{false}} = 1 - P_{\text{clean}} = 1 - e^{-\lambda W}
\approx \lambda W.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(P_{\text{clean}}\) | probability that a faulty bus shows a clean window | 1 |
| \(P_{\text{false}}\) | probability that the window is not clean | 1 |
| \(\lambda\) | disturbance rate per bit | bit⁻¹ |
| \(W\) | window length, 11 bits | bit |

For the full recovery plus window, \(W = 1408 + 11 = 1419\) bits. At
\(\lambda = 10^{-3}\) per bit the false-clean probability is
\(e^{-1.419} = 0.242\); at \(\lambda = 10^{-4}\) it is 0.868, and at
\(\lambda = 10^{-2}\) it is \(6.9 \times 10^{-7}\). The model is optimistic for
real faults because thermal and connector failures are bursty, not Poisson: a
burst that starts after the window is invisible to it. The derivation is still
useful because it shows the design pressure. The quiet window is not the
primary detector; the 8:1 counter is. The window is a framing condition that
prevents a rejoin in the middle of a frame, and the back-off is what gives a
bursty fault time to declare itself.

### Pattern Recognition

The cues below recur in field reports, controller manuals, and code review.
The third column is the response this chapter argues for.

| Cue in the statement | Mechanism | Response |
|:--|:--|:--|
| "The node resets after every bus-off and transmits at once" | reset clears `TEC`/`REC` and the controller waits for only one idle gap | never reset out of bus-off; recover, back off, prove quiet, permit |
| "`TEC` rises by 8 and falls by 1" | leaky integrator with a 1/9 equilibrium error rate | treat 12 percent as a confinement threshold, not a nuisance |
| "Only this node's frames fail; it receives fine" | transmit-path defect; `REC` stays low | confinement via `TEC`; the node removes itself |
| "Every node sees errors after one node rejoins" | active error flag destroys the frame in flight | quiet window after the deadline; permit latched |
| "Counters read zero after the reset but the fault returns" | evidence erased, cause unchanged | persist the fault record; boot in monitoring mode |
| "`REC` reads 127 and `RP` reads 1" | `REC` is 7 bits; 128 is shown by `RP` | decode the pair, not the field |
| "`BO` cleared before software saw it" | autonomous hardware recovery | poll or interrupt on `BO`; gate the transmit path separately |
| "A single 11-bit gap passes the test" | every inter-frame gap is 11 recessive bits | require the window after the back-off deadline |

### Structured Diagrams & Register Maps

The state machine has three states and five transitions. The transition labels
are the conditions, not the register names; the register bits in the previous
section are the evidence that the condition occurred.

```text
                    transmit error: TEC += 8
                    receive error:  REC += 8
                    transmit ok:    TEC -= 1, floor 0
                    receive ok:     REC -> 127 if REC > 127, else REC -= 1

        +----------------------+
        |      ERROR ACTIVE    |<---------------------------+
        |  TEC <= 127          |                            |
        |  REC <= 127          |                            |
        +----------+-----------+                            |
                   | TEC > 127 or REC > 127                 |
                   v                                        |
        +----------------------+                            |
        |     ERROR PASSIVE    |  passive error flag:       |
        |  TEC > 127 or        |  six recessive bits,       |
        |  REC > 127           |  cannot overrule the bus   |
        +----------+-----------+                            |
                   | TEC > 255                              |
                   v                                        |
        +----------------------+    128 x 11 recessive bits |
        |        BUS OFF       |    counters reset ---------+
        |  counters frozen     |
        |  TX and RX disabled  |
        +----------+-----------+
                   |
                   | software gate: back-off deadline
                   | fresh quiet window, then permit
                   v
             request_transmit accepted
```

The rejoin timeline shows why the deadline and the recovery count must be
separate. The recovery count proves that the controller has seen enough idle
windows; the deadline proves that the node has waited long enough; the quiet
window proves that the bus is idle at the instant of rejoin.

```text
t = 0                 bus-off entry: TEC = 256, counters frozen,
                      rejoin permit cleared, mailbox closed
                      |
                      | recovery: 128 x 11 recessive bits = 1408 bits
                      | back-off: t_k = min(1408 * 2^k, 45056) bits
                      |
t = max(1408, t_k)    both conditions satisfied
                      |
                      | a dominant bit here restarts the 11-bit window
                      | (completed recovery sequences are not lost)
                      |
t = max(1408, t_k)    quiet window proven: 11 consecutive recessive bits
         + 11         |
                      v
                      try_rejoin() grants the permit exactly once
                      |
                      v
                      request_transmit() admitted while permit, deadline,
                      and mailbox slot all hold
```

The mailbox layout follows from the fixed capacity. `Frame` is 80 bytes, the
priority is one byte, and the slot is padded to 84 bytes so the `Frame` keeps
its natural alignment. An eight-slot mailbox is 680 bytes, which fits the
SRAM budget of a node that also carries a 3-element receive FIFO and a control
block.

| Region | Offset | Size | Content |
|:--|--:|--:|:--|
| `Slot[0].frame` | 0 | 80 | `Frame` value |
| `Slot[0].priority` | 80 | 1 | urgency, 0 is most urgent |
| padding | 81 | 3 | alignment to 4 bytes |
| `Slot[1]` | 84 | 84 | next slot, same layout |
| `Slot[7]` | 588 | 84 | last slot |
| `size_` | 672 | 8 | `usize` element count |
| total | 0 | 680 | `TxMailbox<8>` |

### Implementation — Verified C++20

The three types separate the protocol, the queue, and the policy.
`BusOffManager` owns `TEC`, `REC`, the three-state machine, and the recovery
arithmetic, exposes the counters as const accessors, and advances the recovery
count from a run of recessive bits. `try_recover()` is the only exit from
bus-off. `TxMailbox<Capacity>` is a fixed array with an insertion sort, a
priority-ordered head, cancellation by raw identifier, and a completion pop.
`CanGatekeeper` composes the two, owns the bit-time clock and back-off ladder,
and latches the permit.

The 256 value is deliberate: the standard's predicate is `TEC > 255`, which an
8-bit field cannot hold. The manager keeps a 16-bit counter and saturates at
256; the controller instead sets `PSR.BO` beyond 255 and leaves `ECR.TEC` at
255.

The permit latch is what makes the policy hard to bypass. `request_transmit()`
returns `not_error_active` or `quiet_window_unproven` until `try_rejoin()`
succeeds; the application cannot set the permit, and `reset()` returns
`reset_refused` while the node is bus-off. The mailbox is a queue of admitted
frames, not a second admission path.

TEC saturates at 256 so `TEC > 255` is observable in a 16-bit field; REC
saturates at 128, and the first successful reception above the error-passive
level drops it to 127 in one step rather than decrementing.

```cpp
@@EXCERPT:code/include/can/ch13_busoff_gatekeeper.hpp:123:178@@
```

Recovery is counted in whole recessive-bit groups: every 11 completed bits
advance one sequence, and the remainder is the live run length. `try_recover()`
refuses an incomplete 128 × 11 sequence and a plain counter reset while the
node is bus-off.

```cpp
@@EXCERPT:code/include/can/ch13_busoff_gatekeeper.hpp:184:222@@
```

The mailbox keeps priority order by insertion. It stores at most `Capacity`
frames, so the shift loop and the pop loop are bounded by the capacity.

```cpp
@@EXCERPT:code/include/can/ch13_busoff_gatekeeper.hpp:282:300@@
```

`CanGatekeeper::try_rejoin()` checks the recovery run, the back-off deadline,
and a fresh quiet window before it sets the permit. `request_transmit()` is the
only consumer of that permit and refuses any state except error-active.

```cpp
@@EXCERPT:code/include/can/ch13_busoff_gatekeeper.hpp:435:470@@
```

The test excerpt follows the babbling-node sequence: 32 transmit errors drive
the node bus-off, a reset and a transmit request are refused, 1,407 recessive
bits are one short, and the 1,408th bit plus the quiet window authorizes the
rejoin.

```cpp
@@EXCERPT:code/tests/test_ch13.cpp:258:294@@
```

**Footprint.** `BusOffManager` is 8 bytes: two 16-bit counters, a 16-bit
sequence count, an 8-bit run length, and an 8-bit state. `Frame` is 80 bytes,
`Slot` 84, `TxMailbox<4>` 344, `TxMailbox<8>` 680, and `CanGatekeeper` 712. A
host `-Os` build of a unit calling every public operation is 2,236 bytes of
`.text`; the Cortex-M4 build should stay under 2.5 KiB, as the only wide
arithmetic is the 64-bit bit clock. There is no heap and no lookup table.

**Cost.** `request_transmit()` performs two enum comparisons, two integer
comparisons, and a capacity check. The recovery update performs one division
and one remainder by 11, then one saturating addition. Mailbox insertion moves
at most seven frames; pop and cancel touch at most eight entries. No loop runs
over node count or frame length.

**MISRA C++:2023 rationale.** Every narrowing conversion is explicit:
`static_cast<u16>` and `static_cast<u8>` at the counter and run-length
boundaries, and `static_cast<u32>` before the recovery product. Enumerations
have fixed underlying types, every object has a member initializer, and no
parameter is unused. There is no pointer arithmetic, `reinterpret_cast`,
dynamic allocation, exception, RTTI, or virtual dispatch. The constants 8, 128,
11, 5, and 45056 are named class members, and fallible operations return
`Expected`, so an ignored result is a `[[nodiscard]]` warning rather than a
silent state change. Mailbox capacity is a template parameter, so overflow is a
compile-time-shaped value error rather than a runtime allocation.

### Lab 1 — Guided: Reproduce the counter thresholds

Build the chapter test with the command from the front of the book:

```bash
g++ -std=c++20 -Wall -Wextra -Werror -pedantic -Wconversion \
    -Wsign-conversion -Wshadow -Wundef -fno-exceptions -fno-rtti \
    -Icode/include -Icode/tests code/tests/test_ch13.cpp -o /tmp/test_ch13
/tmp/test_ch13
```

The expected last line is `test_ch13: ok`. Then write a small host program that
constructs a `BusOffManager`, calls `on_transmit_error()` 32 times, and prints
`tec()` and `state()` after each call. Confirm the passive transition at
`TEC = 128` after 16 calls and the bus-off transition at `TEC = 256` after 32.
Repeat with `on_receive_error()` and confirm that `REC` saturates at 128 and
never produces bus-off. Then change `kErrorIncrement` to 4 in a scratch copy
and predict the new thresholds before running: 32 errors to passive and 64 to
bus-off. Restore the header.

The last step is a mutation check. Delete the `tec_ > kBusOffThreshold`
comparison from `on_transmit_error()` in the scratch copy, rebuild the test,
and confirm that `check_transmit_error_counter()` fails at the bus-off
assertion. A test that still passes after the comparison is removed is not
testing the confinement boundary. Restore the comparison and re-run.

### Lab 2 — Independent: Rejoin after a bus-off

Drive a `CanGatekeeper` to bus-off with 32 transmit errors and record
`now_bits()` as zero. Advance 1407 recessive bits and call `try_rejoin()`:
the result must be `GateError::recovery_incomplete`. Advance one more bit and
rejoin: the first bus-off succeeds at 1408 bits, which is 2.816 ms at 500
kbit/s. Rejoin, drive a second bus-off, advance 1408 bits, and confirm that
`try_rejoin()` now returns `GateError::backoff_active`, because the second
delay is 2816 bits. Advance the remaining 1408 bits and confirm success.

Then test the quiet window separately. At 1407 bits of the second recovery,
call `observe_dominant()` and advance 1408 bits. `recovery_complete()` is true
and the deadline has passed, but `try_rejoin()` must return
`GateError::quiet_window_unproven`. Advance 11 recessive bits and confirm the
permit. Record the measured rejoin times for the first six bus-off cycles and
compare them with the ladder table. At 500 kbit/s the expected values are
2.838, 5.654, 11.286, 22.550, 45.078, and 90.134 ms in the concurrent model.

The deliverable is a trace with columns for cycle, delay in bits, delay in
milliseconds, recovery-complete flag, quiet-proven flag, and rejoin result.
Every row must have a one-line explanation of which condition was missing
before the successful call.

### Lab 3 — Challenge: Survive a controller reset

A full MCU reset loses `ECR`, `PSR`, and the in-RAM back-off exponent. The
controller's own recovery is also lost, because the peripheral is reset with
the core. Design the boot path that preserves the invariant anyway. Persist the
bus-off count and the exponent in a backup register or a non-volatile record
before the reset path can run. On boot, configure the FDCAN with `CCCR.INIT`
and `CCCR.MON` set, so the controller observes the bus in monitoring mode and
cannot transmit a dominant bit. Count 128 occurrences of 11 recessive bits,
apply the persisted back-off, prove the quiet window, then clear `MON` and
`INIT` and open the permit.

Measure the time from power-up to the first admitted frame at 500 kbit/s and
compare it with the sum of the persisted delay and 1408 bit times. Inject a
dominant bit during the observation and show that the boot path does not
transmit. Then argue the thermal case: a 90 ms back-off is shorter than the
cold-start transient of the transceiver in the opening story, so the persisted
policy must add a seconds-scale hold-off and a diagnostic trouble code, not
only the protocol delay. The deliverable is a policy table with columns for
reset source, persisted evidence, observation mode, delay, and first-transmit
condition, plus a host test that models the boot state and fails if the permit
is granted before the observation completes.

### Common Pitfalls

::: {.pitfall title="Reset is not recovery"}
A controller reset clears `TEC`, `REC`, and `PSR`, and the controller then waits
for only one bus-idle condition. That is not the 128-occurrence recovery
sequence; it is a shortcut that erases the evidence and rejoins in the first
inter-frame gap. The fix is structural: the error path must call `try_rejoin()`,
and `reset()` must refuse while the node is bus-off. A boot path that finds a
persisted bus-off record must observe the bus in monitoring mode before it arms
the transmitter.
:::

::: {.pitfall title="One idle gap is not a quiet window"}
Eleven recessive bits occur between every pair of frames, so a test that
accepts the first 11-bit gap accepts the bus in normal traffic. The gatekeeper's
window is fresh only if it starts after the back-off deadline and a dominant bit
restarts it. The distinction is invisible in a lab with one transmitter and
obvious on a loaded bus. Test it by injecting a dominant bit at bit 1407 of the
recovery and asserting that the rejoin is refused until 11 clean bits follow.
:::

::: {.pitfall title="Error counters are not a fault log"}
`CEL` clears on read and saturates at 255, `LEC` is the last error rather than
the cause, and the whole register block disappears on reset. A diagnostic that
reads `ECR` once per second and prints it is not a fault record. Latch the
counters and the state transition in RAM, persist the first fault and the
bus-off count in a backup domain, and decode `RP` together with `REC`: the
7-bit field reads 127 when the internal counter has reached 128.
:::

::: {.pitfall title="A back-off shorter than the recovery window"}
If \(t_{\min}\) is smaller than \(t_{\text{rec}}\), the deadline expires before
the recovery sequence completes and the delay adds nothing; the node rejoins as
soon as the controller is ready. If the exponent is unbounded, the shift
overflows the bit counter and the delay wraps to a small value. Tie
\(t_{\min}\) to the recovery window, clamp the exponent at five, and keep the
deadline in a 64-bit bit clock. At 125 kbit/s the clamped delay is 360 ms, so a
250 ms axis watchdog must be raised or the exponent capped at four; the
arithmetic belongs in the network timing budget, not in a comment.
:::

### Chapter Summary

Fault confinement is a protocol-level contract between a node and the bus. The
transmit and receive error counters integrate errors with an 8:1 asymmetry,
which gives a confinement threshold at an 11.1 percent error rate. Above 127 the
node becomes error-passive and can no longer destroy another node's frame with
a dominant error flag. Above 255 transmit errors it becomes bus-off and leaves
the bus. Recovery is 128 occurrences of 11 consecutive recessive bits, or 1408
bit times, after which the controller resets the counters and returns to
error-active.

The gatekeeper turns that protocol into a policy that a reset cannot bypass.
The recovery count proves that the controller has seen enough idle windows; the
exponential back-off, clamped at 32 recovery windows, proves that the node has
waited; the fresh quiet window proves that the bus is idle at the instant of
rejoin. The permit is latched, granted only by `try_rejoin()`, and checked again
at every transmit admission. The mailbox is bounded, priority-ordered, and
cancellable, so the interrupt path never allocates and an overflow is a value.

The opening failure was not a missing counter. The counter worked exactly as
the standard specifies; the firmware reset it at the moment it mattered. The
repair is the one-way gate: a reset is a diagnostic event, not a recovery, and
the only way back to the bus is the sequence, the delay, and the quiet window.

### Exercises

#### Exercise 1

A node transmits a 2 ms cyclic frame at 500 kbit/s. Its transmitter fails each
attempt independently with probability \(e = 0.125\). Compute the expected
change in `TEC` per attempt, the equilibrium error rate, and the number of
consecutive failures that reach the passive and bus-off thresholds. Then repeat
the calculation for \(e = 0.10\) and explain why the node is not confined.
Finally, compute the time to bus-off for a persistent fault at the same frame
period, and the number of successful receptions needed to take a passive
receiver from `REC = 128` to zero under the first-success rule.

#### Exercise 2

Decode `ECR = 0x0000_817F` and `PSR = 0x0000_0071` field by field. State the
node's error state, the last error, and the activity. Then compute the `ECR`
value after one successful reception and after one subsequent transmit error,
and explain why a driver that reads only the `REC` field misdiagnoses the first
value. Finally, explain the reset value `0x0000_0707` of `PSR` and why it does
not mean "error code 7".

#### Exercise 3

At 250 kbit/s, compute the back-off ladder for \(k = 0\) to 6 in bits and
milliseconds, identify the clamp point, and compute the worst-case rejoin
latency in both the concurrent and serialized models. Then show that a 250 ms
axis watchdog is satisfied at 250 kbit/s but not at 125 kbit/s, and propose two
design changes that restore the margin. Explain why \(t_{\min} < t_{\text{rec}}\)
makes the back-off ineffective.

#### Exercise 4

`CanGatekeeper` measures the back-off from the bus-off entry, so the deadline
and the recovery sequence run concurrently. A reviewer wants the conservative
serialized policy: hold `INIT` for the back-off, then recover, then prove the
quiet window. Describe the state that the gatekeeper must add, give the new
deadline formula, and write the three host-test assertions that distinguish the
serialized policy from the concurrent one. Explain which of the two policies
the existing test `check_backoff_gate_blocks_early_rejoin` pins.

#### Exercise 5

A test drives a gate to bus-off, advances 1408 bits, and expects
`try_rejoin()` to succeed. It passes on the first bus-off and fails with
`backoff_active` on the second. Explain the failure, write the corrected
sequence, and then fix the second bug in the same test: a dominant bit is
injected at bit 1407, the test advances to 1408, and it still expects success.
State the exact error values the corrected test must observe and the assertion
that fails if the quiet-window comparison is removed.

### Connections

Chapter 11 derived the bit time that a dominant or recessive sample depends on;
this chapter turns a failed sample into an error counter increment and a state
transition. Chapter 12 configures the FDCAN message RAM and the transmit
buffers; the mailbox in this chapter is the software queue that feeds those
buffers, and the `ECR` and `PSR` offsets in the register maps come from Appendix
B. Chapter 10's `Expected` discipline is the reason every refusal is a value
with a named error rather than a global flag. Chapter 8's response-time analysis
gives the rejoin latency a deadline: a node that needs 90 ms to rejoin must not
own a task with a 20 ms period, or the network must tolerate its absence.
Chapter 9's fixed-capacity pools are the same design rule as `TxMailbox`: the
capacity is known at compile time and overflow is reported, not hidden.

Chapter 14's DBC and serialization work consumes the diagnostic counters as
signals, and Chapter 15's J1939 stack carries them in diagnostic messages.
Chapter 16's CANopen profile uses the same state machine for node guarding and
emergency objects, and Chapter 17's ISO-TP transfer must decide what to do when
a bus-off interrupts a multi-frame message: the correct answer is to keep the
session state and let the gatekeeper decide when the link is allowed back, not
to reset the transfer and retransmit into an unproven bus. Appendix B is the
register reference for every field named here; this chapter is the policy that
makes those fields mean a safe rejoin.

The design rule that survives the chapter is short: a node may lose the bus,
but it may not decide by itself that it has recovered. The counters detect, the
state machine confines, and the gatekeeper grants the permit only after the
protocol's evidence is complete.