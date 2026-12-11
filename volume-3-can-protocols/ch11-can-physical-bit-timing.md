## CAN Physical Bit Timing

::: {.chaptermeta}
Chapter 11 of 37 · Volume III · test_ch11
:::

At 06:12 on a February morning, Line 4 stopped for the third time that week.
The line controller reported servo axis A missing; the drive was healthy, the
cable was healthy, and the same frame that had crossed the cell all summer now
failed whenever the cabinet was cold. The maintenance log called it a
connectivity fault. The oscilloscope called it something else: the axis was
sampling the bit at an instant that drifted with temperature, and the
controller's resynchronisation window was too narrow to pull the sample point
back. The network was not losing frames. It was losing the agreement on where a
bit ends.

::: {.designcard title="The bit-time budget"}
A bit timing is valid only when every node can place its sample point inside
the same bit after the cable, the transceiver, and the oscillator have each
taken their share. The arithmetic identity is necessary but not sufficient:
the register tuple must also satisfy the propagation and resynchronisation
inequalities for the worst node on the bus.
:::

### Learning Objectives

By the end of this chapter you will be able to:

1. Derive the time quantum, bit time, and sample point from the `NBTP` and
   `DBTP` fields, including the minus-one encoding of every segment.
2. Compute the synchronisation jump width a clock source requires and decide
   whether an RC oscillator, a crystal, or a temperature-compensated oscillator
   can join the network.
3. Compute the round-trip propagation budget from trunk length, node count,
   cable velocity, and transceiver loop delay, and allocate it inside segment 1.
4. Configure a CAN FD data phase at a different prescaler and segment split,
   and derive the transmitter delay compensation offset `TDCO`.
5. Use `BitTimingCalculator` and `BusTopology` to reject an unsafe timing at
   compile time in a host test, and explain why a register-valid tuple can
   still fail on the wire.

### The Problem

#### Line 4, 06:12

The cell segment runs CAN FD at 500 kbit/s in the arbitration phase. The line
controller, three servo axes, two I/O blocks, and the safety controller share a
20 m trunk with 120 Ω termination and drop leads shorter than 0.3 m. The FDCAN
kernel clock is 170 MHz. The drive manual specified 17 time quanta per bit, an
87.5 percent sample point, and `SJW = 1 tq`. The prescaler was 20, so the
quantum was

$$
t_q = \frac{20}{170\,\text{MHz}} = 117.647\,\text{ns},
\qquad
t_{\text{bit}} = 17\,t_q = 2\,\mu\text{s}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_q\) | nominal time quantum | s |
| \(t_{\text{bit}}\) | nominal bit time | s |
| 20 | functional prescaler \(P\), `NBRP = 19` | 1 |
| 17 | time quanta per bit, \(N_{\text{bit}}\) | tq |

The specification said 87.5 percent, but 87.5 percent of 17 quanta is 14.875
quanta, and a register cannot hold a quarter quantum. The nearest legal split
above the target was `NTSEG1 = 13`, `NTSEG2 = 1`, which is 15/17 = 88.2 percent
and leaves only two quanta in phase 2. The drive's firmware filter required a
sample point no later than 80 percent, so that split was rejected. The nearest
split at or below 80 percent was `NTSEG1 = 11`, `NTSEG2 = 3`, which is
13/17 = 76.5 percent: six propagation, six phase 1, four phase 2. The
integrator programmed that split with `NSJW = 0`, so the register read
`NBTP = 0x0013_0B03`. The programmed tuple was register-valid and
timing-invalid at the same time: its sample point was 11 points below the
specification, and its jump width was one quantum.

The oscillator was an internal RC rated at ±1.5 percent over temperature. The
transceiver's loop delay was 120 ns at 25 °C and roughly 160 ns at −10 °C. The
cold delay added about 40 ns, or 0.34 tq, but at 500 kbit/s segment 1 is
12 tq = 1.41 µs, so propagation was not the limiter. The limiter was the
oscillator bound derived later in this chapter:

$$
d \le \frac{\text{SJW}}{20\,N_{\text{bit}}}
= \frac{1}{20 \cdot 17}
= 0.00294 = 0.294\,\text{percent}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(d\) | maximum relative deviation of either node's clock | 1 |
| \(\text{SJW}\) | synchronisation jump width, in quanta | tq |
| \(N_{\text{bit}}\) | time quanta per bit | tq |
| 20 | two nodes times the ten-bit worst-case resynchronisation interval | 1 |

A ±1.5 percent RC is five times outside that bound. Raising `NSJW` to the
largest value phase 2 can hold does not repair it: `SJW = 4` gives
\(4/(20\cdot17)=1.18\) percent, still below 1.5 percent. The split cannot carry
the RC at any legal jump width. The receiver resynchronised on an edge, moved
its sample point by at most one quantum, and still sampled the wrong bit. A bit
error incremented the transmit error counter by eight. Sixteen such errors
crossed the error-passive threshold; sixteen more crossed 255 and the
controller went bus-off. It reset, rejoined immediately, and failed again at
the next cold frame. The line controller saw a missing axis, not a timing
violation.

The repair history matters. Maintenance replaced the drive and then the cable;
both replacements failed identically, because the defect was a register value and
a clock specification, not a replaceable assembly. Nothing displayed the sample
point, the SJW, or the oscillator tolerance, so the network reported the symptom
one layer above the cause.

### The Solution

The solution is to make the bit-time budget explicit and reject any
configuration that does not satisfy all of it. The budget has three parts,
checked in order:

1. **Arithmetic.** The kernel clock, prescaler, and total quanta must produce
   the requested bit rate exactly. A rounded prescaler is a different bit rate,
   and two nodes at different rates drift apart until the error counters stop
   the bus.
2. **Sample point and resynchronisation.** The sample point must lie in the
   chosen window, and phase segment 2 must hold the SJW the oscillator
   tolerance requires. Arbitration uses 75–80 percent; the data phase may use
   70–80 percent because only one node transmits.
3. **Propagation.** Segment 1 contains the propagation segment and phase
   segment 1. Its time must cover the round trip from the transmitting driver,
   through the cable and the farthest receiver, back to the sample point.

For Line 4 the arithmetic and propagation checks passed; the resynchronisation
check failed. The repair changes the clock source rather than pretending a
larger SJW can be programmed. A 30 ppm crystal is more than two orders of
magnitude inside the 1.25 percent ceiling that a 75 percent sample point can
support at 20 quanta. The corrected nominal timing at the same 170 MHz clock
is:

| Quantity | Functional | Register field | Register value | Meaning |
|:--|--:|:--|--:|:--|
| Prescaler | \(P=17\) | `NBRP` | 16 | 100 ns quantum |
| Segment 1 | `tseg1=14` | `NTSEG1` | 13 | 14 quanta before sample |
| Segment 2 | `tseg2=5` | `NTSEG2` | 4 | 5 quanta after sample |
| SJW | `SJW=4` | `NSJW` | 3 | 4-quantum jump |
| Total | \(N_{\text{bit}}=20\) | — | — | 2 µs bit time |
| Sample | \(s=0.75\) | — | — | 75 percent |
| Tolerance | \(d_{\max}=1.0\) percent | — | — | 10,000 ppm |
| Encoding | — | — | `NBTP=0x0610_0D04` | nominal register |

The same split at the 160 MHz kernel clock used by Appendix B gives
`NBTP = 0x060F_0D04`; the ratio of clock to bit rate is what matters, not the
absolute clock.

The software half is a bounded search that returns an error instead of a
default timing. `BitTimingCalculator::solve` enumerates the legal quantum
counts and segment splits, rejects a split whose phase 2 cannot hold the
required SJW, rejects a split whose segment 1 cannot cover the topology's
propagation budget, and returns the best candidate as
`embedded::Expected<BitTimingSolution, BitTimingError>`, so a caller cannot
silently use a zeroed structure.

### Theoretical Foundations & Hardware Architecture

#### The quantum and the four segments

A CAN controller never samples a bit at an absolute time. It divides the bit
into an integer number of time quanta derived from the kernel clock and places
the sample point on a quantum boundary. The division is entirely digital; the
analog world enters only through the clock's tolerance and the transceiver's
delay.

The bit has four segments in fixed order. Synchronisation is one quantum and
marks the bit start. The propagation segment absorbs the time for a dominant
level to travel from the transmitting driver to the farthest receiver and back.
Phase segment 1 is the tuning room before the sample point. Phase segment 2 is
the tuning room after it. The first three are counted before the sample; only
phase 2 lies after it. Because the controller has one field for propagation plus
phase 1 and one field for phase 2, the register does not show where propagation
ends and phase 1 begins. The designer chooses that split; the encoder only
stores the totals.

The sample point is the end of phase segment 1. Before it, segment 1 absorbs
cable and transceiver delay; after it, phase 2 absorbs oscillator drift, because
resynchronisation can only shorten phase 2. Arbitration uses a 75–80 percent
window; the CAN FD data phase may use 70–80 percent, because only one
transmitter is active and its own loop delay becomes the constraint.

Every register field stores one less than the functional value. The shared
`BitTiming` type stores functional values; the encoder subtracts one. A prescaler
written as its functional value produces a quantum one kernel period too long,
and a segment written that way moves the sample point by one quantum. This
off-by-one is the first defect in most bring-ups.

#### Resynchronisation is a bounded correction

A receiver hard-synchronises on the frame's falling edge and soft-synchronises
on later edges. If an edge arrives early, it may lengthen phase segment 1 by at
most SJW quanta; if late, it may shorten phase 2 by at most SJW. The correction
is deliberately bounded: without a bound, noise could walk the sample point
across the bit.

Two clocks at opposite deviations drift apart continuously. The stuff-bit rule
guarantees an edge at least every ten bit times, so the phase error cannot
accumulate indefinitely; it is reset at each edge. The oscillator inequality in
Mathematical Derivation balances the drift over those ten bits against the
correction available in SJW. Phase 2 caps SJW, so the sample point determines
the largest clock tolerance a network can accept.

#### The copper, the transceiver, and the round trip

A dominant bit from the farthest node must reach every other node before that
node samples. The path is cable out, receiver, controller, and the return path
back to the transmitting controller's sample point. A twisted pair with 120 Ω
termination propagates at about 5 ns/m. At 20 m that is 100 ns one way; the
round trip is 200 ns before any transceiver delay. A 120 ns transceiver loop
delay adds more than the cable itself, which is why a cable-only budget is
always optimistic.

The pre-sample window must contain the whole round trip. Segment 1 is both
propagation and phase margin, so the conservative rule reserves all of segment 1
for propagation; what remains after the round trip is phase margin.
Mathematical Derivation turns this reserve into the integer ceiling on `tseg1`.
At high rates the same nanoseconds become more quanta, and a budget that rounded
a fraction up to the next quantum can consume its own margin. The cold
transceiver is the usual trigger: its loop delay rises at low temperature, and
the margin was measured at 25 °C.

#### What changes in CAN FD

CAN FD keeps nominal timing for arbitration and switches at the BRS bit to a
second prescaler and segment set for the data phase. The data phase has one
transmitter, so the arbitration round trip no longer constrains the bit; the
transmitter's own loop delay does. The controller compares delayed transmitted
data with received data at a secondary sample point. If the loop delay is a
large fraction of the data bit, the comparison lands after the bit has changed
and a false bit error is reported.

The FDCAN measures the TX-to-RX delay at the start of each FD frame and adds a
programmable offset in kernel-clock periods, not in prescaled data quanta. The
distinction matters: a data quantum is `DBRP+1` kernel periods, so treating the
offset as data quanta under-compensates by that factor. The offset field is
seven bits wide; the sum of loop delay and offset must stay below six data bit
times. Above the desired secondary sample point the offset cannot be negative,
so the SSP collapses to the loop delay and the data rate or the loop must
change.

### Mathematical Derivation

#### Bit rate and prescaler

Start from the requirement that one bit contains an integer number of quanta
and each quantum contains an integer number of kernel clock periods:

$$
t_{\text{bit}} = \frac{1}{f_{\text{CAN}}}
= N_{\text{bit}}\,t_q
= N_{\text{bit}}\,\frac{\text{BRP}+1}{f_{\text{ker}}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{\text{bit}}\) | bit time | s |
| \(f_{\text{CAN}}\) | bit rate | bit/s |
| \(N_{\text{bit}}\) | quanta per bit, 8 to 25 | tq |
| \(t_q\) | time quantum | s |
| \(\text{BRP}\) | prescaler field, functional \(P=\text{BRP}+1\) | 1 |
| \(f_{\text{ker}}\) | kernel clock | Hz |

Solving for the prescaler field gives the only integer that can produce the
requested rate for a chosen \(N_{\text{bit}}\):

$$
\text{BRP} = \frac{f_{\text{ker}}}{f_{\text{CAN}}\,N_{\text{bit}}} - 1.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\text{BRP}\) | required prescaler field | 1 |
| \(f_{\text{ker}}\) | kernel clock | Hz |
| \(f_{\text{CAN}}\) | bit rate | bit/s |
| \(N_{\text{bit}}\) | quanta per bit | tq |

The division must be exact. If it is not, no prescaler at that quantum count
produces the requested rate; the search must try another \(N_{\text{bit}}\) or
return `no_exact_timing`. The controller itself has no fractional prescaler,
and a rounded value creates a systematic rate error that no SJW can repair.
For 160 MHz, 500 kbit/s, and 20 quanta, the field is
\(160\,000\,000/(500\,000\cdot20)-1=15\), a functional prescaler of 16 and a
100 ns quantum. For 2 Mbit/s and 20 quanta it is
\(160\,000\,000/(2\,000\,000\cdot20)-1=3\), a functional prescaler of 4 and a
25 ns quantum.

The legal quantum count is bounded by the controller. The shared `BitTiming`
type caps it at 25, and the calculator searches 8 to 25: fewer than 8 gives
coarse sample-point resolution, while more than 25 makes the propagation
segment too large a fraction of the bit at high rates. The calculator takes the
intersection of that range and the caller's `max_quanta`.

#### Sample point and segment split

For a chosen \(N_{\text{bit}}\), the sample point is determined by the integer
`tseg1`:

$$
s = \frac{1+\text{tseg1}}{N_{\text{bit}}},
\qquad
\text{tseg2} = N_{\text{bit}} - 1 - \text{tseg1}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(s\) | sample point fraction | 1 |
| \(\text{tseg1}\) | functional segment 1, `NTSEG1+1` | tq |
| \(\text{tseg2}\) | functional segment 2, `NTSEG2+1` | tq |
| \(N_{\text{bit}}\) | total quanta | tq |

The sample point window \(s_{\min}\le s\le s_{\max}\) becomes an integer
window on `tseg1`:

$$
s_{\min}N_{\text{bit}} - 1 \le \text{tseg1}
\le s_{\max}N_{\text{bit}} - 1.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(s_{\min}\) | lower sample-point bound, 0.75 for arbitration | 1 |
| \(s_{\max}\) | upper sample-point bound, 0.80 for arbitration | 1 |
| \(N_{\text{bit}}\) | total quanta | tq |
| \(\text{tseg1}\) | functional segment 1 | tq |

For 160 MHz, 500 kbit/s, 20 quanta, and a 75–80 percent window, the admissible
`tseg1` values are 14 and 15: 75 percent with a five-quantum phase 2, or 80
percent with four. The calculator prefers the split closest to the target, then
the larger SJW; that ordering is a design choice, tested rather than assumed.
The corresponding encodings are in the register table below.

#### SJW and oscillator tolerance

The oscillator bound is derived from the worst-case interval between
resynchronisation edges. Five identical bits are followed by a stuff bit of the
opposite polarity, then five more identical bits, so an edge is guaranteed
within ten bit times. Two clocks at opposite deviations \(d\) and \(-d\) drift
by \(2d\) per unit time. Over ten bits the accumulated phase error is

$$
\Delta t_{\text{phase}} = 2d \cdot 10\,N_{\text{bit}}\,t_q
= 20\,d\,N_{\text{bit}}\,t_q.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\Delta t_{\text{phase}}\) | worst phase error at a resynchronisation edge | s |
| \(d\) | one node's relative deviation | 1 |
| \(N_{\text{bit}}\) | quanta per bit | tq |
| \(t_q\) | time quantum | s |

The jump width can correct at most \(\text{SJW}\) quanta at one edge, so the
requirement is

$$
20\,d\,N_{\text{bit}}\,t_q \le \text{SJW}\,t_q
\quad\Longleftrightarrow\quad
\text{SJW} \ge 20\,d\,N_{\text{bit}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\text{SJW}\) | synchronisation jump width | tq |
| \(d\) | relative oscillator deviation | 1 |
| \(N_{\text{bit}}\) | quanta per bit | tq |
| 20 | two nodes times ten bit times | 1 |

The smallest integer SJW that satisfies the bound is

$$
\text{SJW}_{\text{req}} = \left\lceil 20\,d\,N_{\text{bit}} \right\rceil,
\qquad
\text{SJW}_{\text{use}} = \max(\text{SJW}_{\text{req}}, \text{SJW}_{\min}),
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\text{SJW}_{\text{req}}\) | calculated minimum jump width | tq |
| \(\text{SJW}_{\text{use}}\) | programmed jump width | tq |
| \(\text{SJW}_{\min}\) | design floor, 2 by protocol and 4 in production | tq |
| \(d\) | relative oscillator deviation | 1 |
| \(N_{\text{bit}}\) | quanta per bit | tq |

and the programmed value must also fit phase segment 2:
\(\text{SJW}_{\text{use}}\le\text{tseg2}\). If it does not, this quantum count
cannot serve this oscillator and the search must try another split.

Line 4's original tuple has \(N_{\text{bit}}=17\), \(\text{SJW}=1\), so
\(\text{SJW}_{\text{req}}=\lceil20\cdot0.015\cdot17\rceil=\lceil5.1\rceil=6\).
Phase segment 2 is four quanta, so the requirement exceeds the available space
by two quanta. Increasing the total to 20 quanta at 75 percent gives
\(\text{tseg2}=5\) and \(\text{SJW}_{\text{req}}=6\), still one quantum too
large. The maximum tolerance at 75 percent is 1.25 percent, so a ±1.5 percent
RC is outside the window no matter how the 20 quanta are split. A 30 ppm
crystal gives \(\text{SJW}_{\text{req}}=\lceil20\cdot0.00003\cdot20\rceil=1\);
the production floor of 4 supplies a 1.0 percent margin, about 333 times the
crystal's rating.

#### Propagation and the pre-sample window

The cable delay is a function of length and velocity. For a twisted pair with
120 Ω termination, \(t_{\text{cable}}\approx5\,\text{ns/m}\). The round trip
includes the driver and receiver at both ends. The transceiver datasheet's
loop delay already contains one driver and one receiver, so the budget is

$$
t_{\text{prop}} = 2\,L\,t_{\text{cable}} + t_{\text{trx,loop}}
+ n_{\text{node}}\,t_{\text{tap}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{\text{prop}}\) | round-trip propagation budget | s |
| \(L\) | trunk length | m |
| \(t_{\text{cable}}\) | cable delay per metre, 5 | s/m |
| \(t_{\text{trx,loop}}\) | transceiver loop delay | s |
| \(n_{\text{node}}\) | number of drop taps | count |
| \(t_{\text{tap}}\) | tap allowance, 1 | s |

The propagation segment must fit before the sample point. Because segment 1
contains both propagation and phase 1, a conservative allocation reserves the
whole of segment 1 for propagation:

$$
\text{tseg1} \ge \left\lceil \frac{t_{\text{prop}}}{t_q} \right\rceil
= \left\lceil \frac{2L\,t_{\text{cable}}+t_{\text{trx,loop}}
+n_{\text{node}}\,t_{\text{tap}}}{t_q} \right\rceil.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\text{tseg1}\) | functional segment 1 | tq |
| \(t_{\text{prop}}\) | round-trip budget | s |
| \(t_q\) | time quantum | s |
| \(L\) | trunk length | m |
| \(t_{\text{cable}}\) | cable delay per metre | s/m |
| \(t_{\text{trx,loop}}\) | transceiver loop delay | s |
| \(n_{\text{node}}\) | drop taps | count |
| \(t_{\text{tap}}\) | tap allowance | s |

The reserve is conservative—phase 1 also has room—but it is the safe
direction: passing it guarantees the whole round trip precedes the sample
point. The controller may tighten it after measurement, never loosen it below
the round trip.

For Line 4 the budget is 331 ns. At 500 kbit/s and a 100 ns quantum, `tseg1`
must be at least 4; 14 leaves 10.7 tq. At 1 Mbit/s the quantum is 58.8 ns, so
the budget is 5.63 tq and `tseg1` must be at least 6. Twelve quanta leave 6.4
tq, but the minimum 6 leaves 0.37 tq, or 22 ns, which a cold transceiver's
40 ns increase breaks. Budget the measured cold loop delay, not the 25 °C
typical.

#### Transmitter delay compensation in the data phase

In the data phase the bit time is shorter and the transmitter's own loop delay
can exceed a quantum. The controller measures the delay at the FDF edge and
compares the received bit at

$$
t_{\text{SSP}} = t_{\text{loop}} + \text{TDCO}\,t_{\text{mtq}},
\qquad
t_{\text{mtq}} = \frac{1}{f_{\text{ker}}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{\text{SSP}}\) | secondary sample point | s |
| \(t_{\text{loop}}\) | measured TX-to-RX loop delay | s |
| \(\text{TDCO}\) | compensation offset | mtq |
| \(t_{\text{mtq}}\) | kernel clock period | s |
| \(f_{\text{ker}}\) | kernel clock | Hz |

To place the SSP at a desired fraction \(s_d\) of the data bit, solve for the
offset and round down to the register's integer grid:

$$
\text{TDCO} = \left\lfloor
\frac{s_d\,N_d\,t_{q,d} - t_{\text{loop}}}{t_{\text{mtq}}}
\right\rfloor,
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\text{TDCO}\) | compensation offset | mtq |
| \(s_d\) | desired SSP fraction of the data bit | 1 |
| \(N_d\) | data-phase quanta per bit | tq |
| \(t_{q,d}\) | data-phase time quantum | s |
| \(t_{\text{loop}}\) | measured loop delay | s |
| \(t_{\text{mtq}}\) | kernel clock period | s |
| \(\lfloor\cdot\rfloor\) | floor to the next integer | 1 |

subject to

$$
0 \le \text{TDCO} \le 127,
\qquad
t_{\text{loop}}+\text{TDCO}\,t_{\text{mtq}} < 6\,t_{\text{bit},d}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\text{TDCO}\) | offset field, seven bits | mtq |
| \(t_{\text{loop}}\) | measured loop delay | s |
| \(t_{\text{mtq}}\) | kernel clock period | s |
| \(t_{\text{bit},d}\) | data-phase bit time | s |
| 6 | reference-manual upper bound in bit times | bit |
| 127 | field maximum | mtq |

For 2 Mbit/s at 160 MHz, \(t_{\text{bit},d}=500\) ns, \(N_d=20\),
\(t_{q,d}=25\) ns, \(t_{\text{mtq}}=6.25\) ns, and \(t_{\text{loop}}=120\) ns.
The desired SSP at 75 percent is 375 ns, so `TDCO` is
\(\lfloor(375-120)/6.25\rfloor=40\). The actual SSP is 370 ns, and the sum is
59.2 mtq, below 127. If the loop delay rises to 200 ns, `TDCO` becomes 28 and
the SSP returns to 375 ns. If it rises above 375 ns, the subtraction would be
negative; the offset clamps at zero in the driver, the SSP sits at the loop
delay, and the data rate must be reduced.

### Pattern Recognition

| Cue in the failure report | Mechanism to inspect | Check that separates it |
|:--|:--|:--|
| Works on the bench, fails on the machine | Round-trip propagation exceeds the pre-sample window | `tseg1` versus `BusTopology::propagation_budget_ns` |
| Fails cold, recovers warm | RC oscillator tolerance and transceiver loop delay at temperature | SJW bound at the cold oscillator deviation |
| Bus-off after a handful of frames | Timing errors increment TEC by eight each | `BitTiming::valid()` passes but `tolerance_ppm()` is below the clock rating |
| Random bit errors on one node only | That node's clock source or sample point differs | Compare `NBTP` readback on every node |
| 87.5 percent in a design document but not in the register | Integer quantum grid cannot represent the fraction | Compute `s` from `NTSEG1` and `NTSEG2`, not from the document |
| CAN FD CRC or bit errors only after BRS | Data-phase timing or TDC offset | `DBTP`, `TDCR`, and measured loop delay |
| Bus works at 250 kbit/s but not at 1 Mbit/s | Same nanoseconds are more quanta at the higher rate | The budget in quanta at both rates |
| A node joins late and disturbs the bus | SJW too large or sample point too late | Resynchronisation jump versus phase 2 |

### Structured Diagrams & Register Maps

The bit is a sequence of segment boundaries, and the sample point is one
boundary inside it:

```text
one nominal bit time  t_bit = N_bit * t_q
|<------------------------------------------------------------>|
| SYNC |     PROP_SEG      |      PHASE_SEG1      |  PHASE_SEG2  |
| 1 tq |     N_PROP tq     |     N_PHASE1 tq      | N_PHASE2 tq  |
       |                   |                      |
       |<-- t_prop ------> |                      |
       |                   |                      |
       ^                   ^                      ^              ^
    bit start         propagation end      sample point     next bit
```

The same bit at two nodes, with the far node's view delayed by the one-way
propagation time, shows why the round trip and not the cable alone is the
budget:

```text
Node A TX   | SOF | bit n dominant | bit n+1 ...
                     \  t_line + t_trx
                      \
Node B RX              | SOF | bit n dominant | bit n+1 ...
                              ^
                              B samples its delayed copy of bit n; when B
                              answers dominant, that reply must reach A
                              before A samples, so the budget is the round
                              trip, not the one-way delay.
```

The nominal register is `NBTP` at offset `0x01C`. Every field stores one less
than its functional value:

| Bits | Field | Width | Meaning |
|:--|:--|--:|:--|
| 31:25 | `NSJW` | 7 | Nominal SJW minus one |
| 24:16 | `NBRP` | 9 | Nominal prescaler minus one |
| 15:8 | `NTSEG1` | 8 | Nominal segment 1 minus one |
| 7:0 | `NTSEG2` | 7 | Nominal segment 2 minus one |

The data register is `DBTP` at offset `0x00C`. It shares the shape but has
narrower fields, because the data phase runs at a higher rate and needs a
smaller prescaler range:

| Bits | Field | Width | Meaning |
|:--|:--|--:|:--|
| 31:24 | Reserved | 8 | Keep at reset value |
| 23 | `TDC` | 1 | Transmitter delay compensation enable |
| 22:21 | Reserved | 2 | Keep at reset value |
| 20:16 | `DBRP` | 5 | Data prescaler minus one |
| 15:13 | Reserved | 3 | Keep at reset value |
| 12:8 | `DTSEG1` | 5 | Data segment 1 minus one |
| 7:4 | `DTSEG2` | 4 | Data segment 2 minus one |
| 3:0 | `DSJW` | 4 | Data SJW minus one |

`TDCR` at offset `0x048` holds the compensation offset and filter:

| Bits | Field | Width | Meaning |
|:--|:--|--:|:--|
| 31:15 | Reserved | 17 | Keep at reset value |
| 14:8 | `TDCO` | 7 | TX-to-RX delay compensation offset, in mtq |
| 7 | Reserved | 1 | Keep at reset value |
| 6:0 | `TDCF` | 7 | Delay compensation filter window, in mtq |

A secondary table sometimes transposes `TDCO` and `TDCF`; the STM32G4
reference manual and the device header place `TDCO` at 14:8 and `TDCF` at 6:0.
The offset is the field the driver writes from the measured loop delay; the
filter is a validity window around the measurement.

The worked encodings in this chapter are:

| Rate | Field values (functional) | Register fields | Register value | Sample point |
|:--|:--|:--|:--|--:|
| 500 kbit/s at 160 MHz | `P=16`, `tseg1=14`, `tseg2=5`, `SJW=4` | `NBRP=15`, `NTSEG1=13`, `NTSEG2=4`, `NSJW=3` | `NBTP=0x060F_0D04` | 75.0 % |
| 500 kbit/s at 170 MHz | `P=17`, `tseg1=14`, `tseg2=5`, `SJW=4` | `NBRP=16`, `NTSEG1=13`, `NTSEG2=4`, `NSJW=3` | `NBTP=0x0610_0D04` | 75.0 % |
| 500 kbit/s, Line 4 original | `P=20`, `tseg1=12`, `tseg2=4`, `SJW=1` | `NBRP=19`, `NTSEG1=11`, `NTSEG2=3`, `NSJW=0` | `NBTP=0x0013_0B03` | 76.5 % |
| 2 Mbit/s at 160 MHz, TDC on | `P=4`, `tseg1=14`, `tseg2=5`, `SJW=4` | `DBRP=3`, `DTSEG1=13`, `DTSEG2=4`, `DSJW=3` | `DBTP=0x0083_0D43` | 75.0 % |

The Line 4 original value is the one that passed every register readback and
still lost the bus. The corrected value is not a different shape; it is the
same 75 percent shape with a prescaler that matches the clock and a phase 2
that can hold the SJW.

### Implementation — Verified C++20

`BitTimingSolution` is a plain aggregate of six integer fields. It computes the
quantum, sample point, tolerance, and `NBTP` encoding without touching a
register. `BusTopology` turns length, nodes, and loop delay into a nanosecond
budget and compares it with the pre-sample window. `BitTimingCalculator::solve`
is the only function with control flow: a double loop over at most 18 quantum
counts and no more than 23 splits per count, with three rejection gates. It has
no static storage, no allocation, no exception, and no virtual call.

The propagation budget is a conservative allocation of the whole pre-sample
window: cable delay is doubled because the wave travels out and back, and the
sum is rounded up to whole quanta.

```cpp
@@EXCERPT:code/include/can/ch11_bit_timing_calc.hpp:147:184@@
```

The search order is deterministic: closest sample point to `target`, then the
larger SJW, then the larger quantum count. Error precedence is also deliberate:
invalid input, no exact rate, unreachable sample point, oscillator, propagation.
That order tells the engineer which constraint to change first instead of
returning a single `no_solution` that hides the reason.

```cpp
@@EXCERPT:code/include/can/ch11_bit_timing_calc.hpp:193:290@@
```

The host test is the executable form of the invariant. The excerpt pins the
exact 1.25 percent tolerance boundary, the 150 m propagation rejection, and the
126 m/127 m topology edge; it also proves that the original Line 4 tuple is
register-valid while the calculator rejects it at 2,941 ppm.

```cpp
@@EXCERPT:code/tests/test_ch11.cpp:98:156@@
```

**Footprint.** `BitTimingSolution` is 16 bytes (two 32-bit words and four
16-bit fields, naturally aligned). `BusTopology` is 20 bytes and
`TimingConstraints` is 28 bytes. The calculator has no static storage; its
stack frame holds one candidate, one best result, and the loop counters, well
under 100 bytes. Code size is dominated by the two integer divisions in the
search and the `u64` arithmetic in the quantum conversion; an optimized
Cortex-M4 build is under 1 KiB of `.text`.

**Cost.** The outer loop runs at most 18 times (quanta 8 through 25) and the
inner loop at most 23 times (`tseg1` from 1 to `quanta − 2`), so the search
examines at most 261 candidate splits. Each candidate performs one modulo, one
64-bit division, one tolerance multiply, and one topology compare. The count is
fixed: it does not depend on node count, bit rate, or clock, only on the bounded
quantum range.

**MISRA C++:2023 rationale.** Every narrowing conversion is explicit:
`static_cast<u16>` at the register boundary, `static_cast<u32>` for the
computed field values, and `static_cast<u64>` before any product that can
exceed 32 bits. There is no pointer arithmetic, no `reinterpret_cast`, no
dynamic allocation, no exception, no RTTI, and no virtual dispatch. The magic
numbers 8, 25, 20, 1024, 1000, and 1,000,000 are named by context in the
comments and in this chapter; a production driver should lift them into named
constants in its own configuration header rather than duplicate them. The
function returns `Expected`, so a caller that ignores the result gets a
`[[nodiscard]]` warning rather than a zeroed timing.

### Lab 1 — Guided: Calculate a 500 kbit/s bit timing

Work at 160 MHz with a 500 kbit/s nominal rate and a 75–80 percent window.
Compute the quantum for a 20-quantum bit and confirm that the prescaler field
is 15. Fill in the functional and register columns for `NBRP`, `NTSEG1`,
`NTSEG2`, and `NSJW`. Then call `BitTimingCalculator::solve` with a 30 ppm
crystal, a 4-quantum SJW floor, and the 20 m Line 4 topology. The expected
result is `NBTP=0x060F_0D04`, `s=75` percent, and `d=1.0` percent.

Measure the same bit on the scope with a recessive-to-dominant edge at the
start of a frame. Trigger on the edge and place cursors at the bit start and at
the controller's sample point. The measured sample point should be 1.5 µs after
the bit start, within the probe and transceiver tolerances. Then write the
register value to a second node, read it back, and confirm that the readback is
identical. A readback mismatch is an initialisation-mode or clock-enable
problem, not a timing problem.

### Lab 2 — Independent: Add the 2 Mbit/s data phase

Keep the nominal timing from Lab 1 and add a 2 Mbit/s data phase at the same
160 MHz clock. Derive `DBRP`, `DTSEG1`, `DTSEG2`, and `DSJW` for a 20-quantum
data bit at 75 percent. Confirm `DBRP=3`, `DTSEG1=13`, `DTSEG2=4`, `DSJW=3`,
and a 25 ns data quantum.

Enable `DBTP.TDC`. Measure the TX-to-RX loop delay at the FDF edge, compute
`TDCO` in mtq for a 75 percent secondary sample point, and write `TDCR`.
For a 120 ns loop delay the expected offset is 40 mtq and the SSP is 370 ns.
Use the analyser to trigger on a known FD frame and compare the CRC and the
stuff count across the BRS edge. Then repeat the experiment with a 200 ns loop
delay and confirm that the offset becomes 28 mtq. Remove the TDC enable and
show that the same frame produces a data-phase bit error at 2 Mbit/s but not at
1 Mbit/s; that is the evidence that the compensation, not the frame, was
missing.

### Lab 3 — Challenge: Find the cold-corner limit

Take the Line 4 cell segment to −10 °C, or emulate the cold transceiver with a
delay line and a 40 ns increase in loop delay. Keep the 170 MHz clock and the
20 m trunk. Sweep the nominal rate from 500 kbit/s to 1 Mbit/s, then the data
phase from 1 Mbit/s to 2 Mbit/s, and record the first rate at which the far
node reports a bit error. Compute the propagation budget and the SJW bound at
each point, and predict the failure before the sweep reaches it.

Then change one variable at a time: replace the RC oscillator with a 30 ppm
crystal, shorten the trunk to 10 m, and reduce the number of drop taps. For
each change, state which inequality moved and by how much. The deliverable is
a one-page budget table with columns for rate, quantum, `tseg1`, `tseg2`, SJW,
propagation budget, oscillator bound, and margin. The table must show at least
one configuration that passes the register check and fails the timing check,
and the test must fail when that configuration is accepted.

### Common Pitfalls

::: {.pitfall title="Register validity is not timing validity"}
`BitTiming::valid()` proves that the fields multiply to the requested bit rate
and that SJW fits phase 2. It does not know the oscillator, the cable, or the
transceiver. A tuple can pass `valid()` and still lose the bus, as Line 4's
original `NBTP=0x0013_0B03` does. The fix is to make the tolerance and
propagation checks part of the same search, not a comment in a bring-up note.
:::

::: {.pitfall title="The 87.5 percent that cannot be encoded"}
A design document that says "87.5 percent" is not a register specification.
At 17 quanta, 87.5 percent is 14.875 quanta; the nearest legal split is 15/17 =
88.2 percent, which leaves two quanta for phase 2. At 20 quanta, 87.5 percent is
17.5 quanta, equally impossible. Choose a sample point that the integer grid
can represent, then verify the resulting phase 2 against the SJW requirement.
:::

::: {.pitfall title="Propagation budget without the transceiver"}
A cable-only budget of \(2L\cdot5\,\text{ns/m}\) understates the round trip by
the driver and receiver delays, which are often larger than the cable at 20 m.
A 20 m trunk is 200 ns round trip, but the transceiver adds 120 ns, so the real
budget is 320 ns before taps. Use the measured cold loop delay, not the 25 °C
typical, and include one tap allowance per drop.
:::

::: {.pitfall title="Functional values written into register fields"}
`NBRP=15` means a prescaler of 16. `NTSEG1=13` means 14 quanta before the
sample point. `NSJW=3` means a 4-quantum jump. Writing the functional value
directly produces a bit rate that is wrong by one part in the prescaler and a
sample point that is one quantum later than the calculation. Keep the
functional and register columns separate in every table, and read back `NBTP`
and `DBTP` after every configuration write.
:::

### Chapter Summary

A CAN bit is a budget expressed in integer time quanta. The prescaler turns the
kernel clock into a quantum, the segment fields turn the quantum into a bit,
and the sample point divides the bit into a pre-sample window for propagation
and a post-sample window for resynchronisation. The register arithmetic is
necessary but not sufficient: the SJW must cover the worst oscillator drift
over ten bit times, and segment 1 must cover the round-trip cable and
transceiver delay. At a 75 percent sample point the largest oscillator
tolerance is 1.25 percent, so a ±1.5 percent RC oscillator cannot join a
75–80 percent network at any legal rate. The Line 4 failure was that inequality
combined with an unrepresentable 87.5 percent target; the repair was a crystal,
a 75 percent split, and a test that rejects the old tuple.

The code in this chapter makes the budget executable. `BitTimingCalculator`
searches the bounded integer space, rejects the sample-point, SJW, and
propagation failures separately, and returns `Expected` so no caller can use a
default timing by accident. `BusTopology` keeps the physical budget in
nanoseconds and compares it with the quantum, which is the only way to keep the
cable, the transceiver, and the clock in one calculation.

### Exercises

#### Exercise 1

A node runs at 170 MHz, 500 kbit/s, with `NBRP=19`, `NTSEG1=11`, `NTSEG2=3`,
and `NSJW=0`. Compute the quantum, the bit time, the sample point, and the
maximum oscillator deviation the programmed SJW supports. Then find the
smallest integer SJW that would support ±1.5 percent at the same quantum count,
show why the register tuple cannot hold it, and find the latest sample point
that a 17-quantum bit could use with that SJW.

#### Exercise 2

A plant segment is 42 m long, has 12 nodes, a measured cold transceiver loop
delay of 180 ns, and a cable delay of 5 ns/m. At 250 kbit/s with a 170 MHz
clock and 20 quanta per bit, compute the propagation budget, the required
segment 1, and the margin if segment 1 is 14 quanta. Repeat for 1 Mbit/s with a
17-quantum bit and segment 1 of 10 quanta. Which rate fails, and by how many
nanoseconds?

#### Exercise 3

Decode `NBTP=0x0610_0D04` at both the 160 MHz and the 170 MHz kernel clock,
reporting the functional prescaler, segment 1, segment 2, SJW, sample point,
and resulting bit rate for each. Then decode `DBTP=0x0083_0D43` at 160 MHz, and
encode a 500 kbit/s nominal timing with `P=16`, `tseg1=14`, `tseg2=5`, and
`SJW=4`. Explain every minus-one operation and identify the `TDC` bit in the
data register.

#### Exercise 4

A 2 Mbit/s data phase runs at 160 MHz with a 20-quantum bit and a measured loop
delay of 160 ns. Compute the mtq, the loop delay in mtq, the `TDCO` that places
the secondary sample point at 75 percent, and the resulting SSP. Check the
127 mtq and six-bit-time bounds. What happens if the loop delay rises to 400
ns, and what should the driver do about it?

#### Exercise 5

A host test expects `NBTP=0x080F_0D04` for the 160 MHz, 500 kbit/s, 75 percent
configuration, but the calculator returns `0x060F_0D04`. Decode both values,
identify the off-by-one error, and write the corrected expectation. Explain why
the calculator returns `propagation_unreachable` rather than `no_solution` when
the trunk grows to 150 m. Then add a check that fails the test if a ±1.5
percent RC is accepted when the SJW floor is lowered from 4 to 1.

### Connections

Chapter 5's timer derives the clock that feeds the FDCAN kernel; this chapter
turns that clock into a bit time and a sample point. Chapter 4's DMA ownership
rules reappear in Chapter 12, where the message RAM is the buffer the controller
writes without CPU involvement. Chapter 12 consumes the `NBTP`, `DBTP`, and
`TDCR` values derived here and adds the message-RAM and filter map. Chapter 13
takes the bus-off state produced by an uncorrected timing error and builds the
gatekeeper that decides when the node may rejoin. Chapter 8's response-time
analysis gives each frame a deadline; the bit-time budget is the floor beneath
that deadline, because a frame that cannot be sampled cannot meet any task
period. Chapter 10's MISRA and safety discipline is the reason the calculator
returns an error value and the test treats a register-valid but
tolerance-invalid tuple as a defect. Appendix B holds the register offsets and
the message-RAM map; this chapter holds the arithmetic that makes those
registers mean a bit.