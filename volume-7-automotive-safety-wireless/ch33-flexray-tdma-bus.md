## FlexRay, TDMA Bus

::: {.chaptermeta}
Chapter 33 of 37 · Volume VII · test_ch33
:::

At 06:12 on 14 January, the brake-by-wire gateway on the Graz test vehicle
refused to leave the ready state. The cold chamber held minus thirty degrees.
Both channels showed a clean differential eye at 10 Mbit/s, the bus guardians
reported no violation, and every connector had been reseated the night before.
The gateway log held one line: `startup_failed`; the cluster waited for a
coldstart pair that never became consistent.

The oscilloscope and the log were both telling the truth. The physical layer was
healthy; the time base was not. The coldstart node carried a 16.384 MHz crystal
from a reel marked 16.000 MHz. The clock tree multiplied it by five, so its
cluster clock ran at 81.92 MHz instead of 80 MHz: 24,000 parts per million fast,
with a 97.66 ns bit time instead of 100 ns. Its frames were 2.4 percent short, and
every frame it received was sampled at the wrong phase; the eye looked perfect
because it belonged to the wrong clock.

The same gateway had a second, quieter defect. A diagnostic frame had grown from
32 to 254 bytes, but its static slot had stayed at 50 macroticks. A 254-byte
frame needs 265, so it overran by 215 macroticks and collided with the next
header. The long frame's CRC was valid, so the receiver accepted it and blamed
the following node. One time base and one slot budget, one symptom: a cluster
that would not keep its schedule.

::: {.designcard title="The TDMA validity invariant"}
A FlexRay cycle is valid only when three conditions hold at once. The oscillator
must sit inside the plus or minus 1500 ppm window so the macrotick is
measurable; every static slot must hold its coded frame plus the 11-bit channel
idle delimiter, and every dynamic frame must claim enough minislots for its
coded length; and the fault-tolerant midpoint of the sync measurements must stay
inside the precision bound after rate and offset correction. A cluster that
satisfies two of the three still loses the schedule.
:::

### Learning Objectives

By the end of this chapter you will be able to:

1. Derive the microtick and macrotick from the oscillator frequency, convert a
   frequency error to parts per million, and decide whether a node is inside the
   plus or minus 1500 ppm window.
2. Compute the coded bit count of a FlexRay frame, convert it to a static-slot
   requirement in macroticks, and prove that a 254-byte frame cannot fit a
   50-macrotick slot.
3. Read and write the 40-bit header, the 0-to-254-byte payload, and the 24-bit
   trailer, and explain why the header CRC must be checked before the payload
   length is trusted.
4. Walk all eight POC states and every transition, including the four
   coldstart-collision cycles, the two consistency cycles, and the startup
   attempt budget.
5. Implement and test an integer fault-tolerant midpoint that discards the
   configured number of extremes, publishes a rate correction in ppm, and fails
   when the precision bound is exceeded.

### The Problem

#### The 16.384 MHz reel

The gateway is a coldstart node on channel A and a following coldstart node on
channel B. Its clock tree multiplies a 16 MHz crystal by five and divides the
result into an 80-microtick macrotick. The BOM specifies 16.000 MHz at plus or
minus 30 ppm; the substituted part is a 16.384 MHz telecom crystal, and the PLL
locks because its reference divider is wide-range. Nothing in the boot path
compares the measured frequency with the expected value.

The arithmetic is short. A 24,000 ppm error makes the 5 ms cycle 4.88 ms long,
so over a 10 ms double cycle the phase walks 240 µs, or 19,200 microticks of
12.5 ns. The FTM window is 2400 microticks. The first sync measurement is
clipped, `update_sync` returns `sync_lost`, the attempt ends with
`startup_failed`, and the POC drops to ready. Each attempt costs six cycles;
three cost eighteen cycles, or 90 ms, after which the budget is zero. The other
coldstart node sees no consistent partner and stays in ready.

The scope explains why the bench missed it: triggered on its own clock, the
failing node's eye is clean. Triggered on the cluster reference, the frame
drifts one bit every 41 bits. The cluster samples the header at the wrong
phase, the 11-bit header CRC fails, and the frame is discarded before the
payload is read. The receiver cannot report a bad oscillator because it never
sees a valid frame.

#### The 254-byte diagnostic frame

The second defect is a capacity error. The static segment has sixty slots of
fifty macroticks. A 32-byte frame is 411 coded bits plus the 11-bit delimiter,
422 bits or 42.2 µs; it rounds up to 43 macroticks and leaves seven of margin. A
254-byte frame is 2631 bits plus the delimiter, 2642 bits or 264.2 µs, which
rounds up to 265 macroticks. The slot is short by 215.

The frame still transmits. The controller does not compare length with slot
capacity, and the trailer CRC covers the bytes sent, so the long frame is
internally consistent. Its last byte leaves 215 macroticks after the slot
boundary. The next node begins its header on time, finds the medium driven, and
the collision corrupts that header; its CRC fails and the log names the wrong
station. The root cause is visible only in the schedule table: a 254-byte
assignment in a 50-macrotick slot.

The repair has two halves. The crystal is replaced with a 16.000 MHz part, and
the boot path validates the clock before the POC leaves configuration. The
diagnostic frame is split into two 127-byte frames or given a 265-macrotick
slot; the static segment grows by 215 macroticks and the network idle time
shrinks to keep the 5 ms cycle. Tests enforce both.

### The Solution

The solution is to make the three budgets explicit and to make every refusal
visible before the schedule runs.

For the time base, `MacroTick` stores the nominal and actual oscillator
frequencies and the integer microticks per macrotick. It derives the microtick
in picoseconds and the macrotick in nanoseconds with integer arithmetic;
`validate()` returns `oscillator_range` when the signed deviation exceeds
1500 ppm. The boundary is inclusive: plus or minus 1500 ppm is admissible,
1501 is not. The POC validates during `config_complete`, so a node with the
wrong crystal cannot enter startup; the failure is a configuration error with a
measured ppm value, not a startup timeout.

For the slot budget, `fr_frame_bits()` computes the coded length and
`fr_required_slot_mt()` adds the channel idle delimiter and rounds up to the
macrotick grid. `FlexRayController::validate_cycle()` compares every static slot
with its frame and every dynamic slot with the minislots its frame needs. An
undersized slot returns `slot_overrun`; a malformed schedule returns `bad_cycle`.
The errors are separate because the fixes are: resize the slot, or fix the
arithmetic.

For synchronization, the controller stores a fixed sync table. `update_sync()`
accepts only a sync static slot, rejects a measurement outside 2400 microticks
as `sync_lost`, and replaces a node's previous value. `sync_status()` sorts the
table, chooses the FTM order from the node count, discards that many extremes
per side, and publishes the midpoint of the retained extremes. Their spread is
the precision; above four microticks is `sync_lost`. `fr_rate_correction_ppm()`
converts the offset over a double cycle into the correction for the next two
cycles.

The POC is stored, not inferred. `step()` alone changes the state; `reset` is
global and `halt` terminal except for `reset`. The cycle counter advances only
while a cycle runs and wraps at 63, because the header carries six bits. A node
that cannot wrap its counter cannot produce a valid frame.

### Theoretical Foundations

#### Two channels, one schedule

FlexRay is a dual-channel TDMA bus. Each channel runs at 10 Mbit/s and carries an
independent frame sequence. The static segment is normally identical on both
channels, so a receiver can use B when A is damaged; the dynamic segment may
differ. Redundancy and bandwidth are configuration choices, not different
protocols. The schedule is the same on every node: slot \(i\) belongs to frame
\(i\), and the frame ID is the slot number.

A bus guardian is an independent transmitter enable with its own schedule and,
in a star, its own clock. It closes the channel when a node transmits outside
its slot, blocking a babbling node. A guardian clocked from the node's crystal
is weaker: both run fast and believe the short slot is correct. An active star
enforces a per-channel schedule without the node's guardian; a cascaded star
extends that across zones. The two channels cascade through independent stars:

```text
channel A:  ECU1 --+
                   +-- star A1 --- star A2 --+-- ECU3
            ECU2 --+                         +-- ECU4

channel B:  ECU1 --+
                   +-- star B1 --- star B2 --+-- ECU3
            ECU2 --+                         +-- ECU4
```

#### The bit is 100 ns; the frame is \(91+10p\) bits

The line rate is 10 Mbit/s, so one bit is 100 ns. A frame is bracketed by
transmission start, frame start, and frame end; each byte carries a byte start
sequence and eight data bits, ten bit times. The model fixes TSS at eight bits,
FSS at one, BSS at two per byte, and FES at two. With a five-byte header and
three-byte trailer, the coded length is

$$
B(p) = 8 + 1 + 2 + 10\,(5 + p + 3) = 91 + 10p
$$

for a payload of \(p\) bytes. A 32-byte frame is 411 bits; a 254-byte frame is
2631 bits. The 11-bit channel idle delimiter follows the last frame in a static
slot and belongs to the slot budget, not to the frame CRC. A slot that fits the
frame but not the delimiter still overruns.

#### The cycle is four segments

A cycle is the static segment, dynamic segment, symbol window, and network idle
time. The static segment is a fixed number of equal slots; every configured frame
is transmitted every cycle, changed or not. The dynamic segment is a sequence of
minislots; a frame is sent only when its slot has data and consumes as many
minislots as its length requires. The symbol window carries the coldstart
avoidance and media access test symbols; the NIT carries clock correction and
application work. The cycle length is

$$
L = N_s T_s + N_d T_{ms} + T_{sw} + T_{NIT}.
$$

The reference schedule uses sixty static slots of fifty macroticks, eighty
dynamic minislots of five, a ten-macrotick symbol window, and 1590 macroticks of
NIT: 5000 macroticks, or 5 ms at one microsecond per macrotick. The six-bit
counter wraps at 63, repeating every sixty-four cycles.

#### The clock hierarchy

The oscillator produces the microtick. The macrotick is an integer number of
microticks and the cluster-wide unit for slots, the cycle, and correction. At
80 MHz and 80 microticks per macrotick, the microtick is 12.5 ns and the
macrotick 1 µs. The FTM stretches or shrinks the macrotick within the correction
range; without cluster correction, even an accurate crystal drifts.

The protocol allows each oscillator to deviate by up to 1500 ppm. A crystal is
far better, but the window covers temperature, aging, supply, and the PLL, and
bounds where the FTM can measure. Two nodes at opposite ends differ by
3000 ppm; over a 10 ms double cycle that is 30 µs, or 2400 microticks. A node
outside the window is not a large correction but an unmeasurable member.

#### Startup, integration, and the POC

Only coldstart nodes may initiate startup. The leader transmits a collision
avoidance symbol and then startup frames alone for four cycles, giving other
coldstart nodes time to join without colliding. In the fifth and sixth cycles
the joined nodes exchange startup frames and check that each sees the other's
schedule; these are the two consistency cycles. An attempt spans six cycles and
may repeat until the coldstart-attempt budget is exhausted; the protocol maximum
is 31.

A non-coldstart node integrates by listening. It does not transmit during
startup; it collects sync frames, computes rate and offset correction, and joins
only when its view is consistent with the cluster. The model folds integration
into startup: the same six rounds are counted, but the node does not drive the
bus until normal active. The round counter is the evidence that consistency
completed.

The POC has eight states. `default_config` is reset; `config` accepts the
schedule and coldstart parameters; `ready` can start or wake the cluster;
`wakeup` transmits a wakeup pattern and returns to ready on detection or timeout;
`startup` runs the six rounds; `normal_active` transmits and receives;
`normal_passive` receives but does not transmit because synchronization is lost;
`halt` stops communication and is left only by reset. An event with no edge
returns `poc_transition` and leaves the state unchanged.

#### The fault-tolerant midpoint

The FTM measures each sync frame's arrival deviation in microticks, sorts the
measurements, and discards \(k\) extremes on each side, where \(k\) is zero for
one or two sync nodes, one for three to seven, and two for eight to fifteen. The
correction is the midpoint of the two remaining extremes, and the precision is
their spread. Discarding the extremes keeps one babbling node from dragging the
cluster; the midpoint bounds the error of every retained node. The rate
correction comes from the phase offset over a double cycle; the offset correction
applies over the next cycle.

### Mathematical Derivation

#### Microtick, macrotick, and ppm

The microtick is the oscillator period, and the macrotick is an integer number
of microticks:

$$
t_\mu = \frac{1}{f_{\text{osc}}},
\qquad
T_{MT} = n_\mu\,t_\mu.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_\mu\) | microtick | s |
| \(f_{\text{osc}}\) | oscillator frequency | Hz |
| \(n_\mu\) | microticks per macrotick | 1 |
| \(T_{MT}\) | macrotick | s |

At \(f_{\text{osc}}=80\) MHz and \(n_\mu=80\), \(t_\mu=12.5\) ns and
\(T_{MT}=1\) microsecond. The frequency deviation in parts per million is

$$
\delta = \frac{f_{\text{osc}} - f_0}{f_0}\times10^6,
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\delta\) | signed frequency deviation | ppm |
| \(f_{\text{osc}}\) | actual oscillator frequency | Hz |
| \(f_0\) | nominal cluster frequency | Hz |

and the macrotick at that deviation is \(T_{MT}=T_{MT,0}/(1+\delta\times10^{-6})\).
At plus 1500 ppm the 80 MHz oscillator becomes 80.12 MHz, the microtick becomes
12.481 ns (12,481 ps after integer truncation), and the macrotick becomes
998.5 ns (998 ns after truncation). At 1501 ppm the same arithmetic gives
80.12008 MHz and a deviation that `validate()` refuses.

#### Frame bits and slot occupancy

The coded frame length is \(B(p)=91+10p\). The static slot must also carry the
11-bit channel idle delimiter, and the result is rounded up to the macrotick
grid:

$$
S(p) = \left\lceil
\frac{(B(p)+11)\,t_{\text{bit}}}{T_{MT}}
\right\rceil.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(S(p)\) | static-slot requirement | MT |
| \(B(p)\) | coded frame bits | bit |
| \(p\) | payload length | byte |
| \(t_{\text{bit}}\) | bit time, 100 ns | s |
| \(T_{MT}\) | macrotick | s |
| 11 | channel idle delimiter | bit |

For \(p=32\), \(B=411\), the slot needs \(\lceil422\cdot100\text{ ns}/1\text{ }\mu s\rceil=43\)
macroticks. For \(p=254\), \(B=2631\), the slot needs
\(\lceil2642\cdot100\text{ ns}/1\text{ }\mu s\rceil=265\) macroticks. For
\(p=128\), \(B=1371\), the slot needs 139 macroticks. A 50-macrotick slot holds
one 32-byte frame with seven to spare, but not a 254-byte frame, which is 215
macroticks too long.

#### Cycle length and static utilization

The cycle length is the sum of the four segments. With \(N_s=60\), \(T_s=50\),
\(N_d=80\), \(T_{ms}=5\), \(T_{sw}=10\), and \(T_{NIT}=1590\), the length is
5000 macroticks: 5 ms at 1 µs per macrotick, 10 ms at two. The static segment
occupies 3000 macroticks, 60 percent of the cycle. If every static frame is
32 bytes and needs 43 macroticks, the useful occupancy is 2580, or 51.6 percent;
the remaining 420 macroticks are the seven-macrotick margin in each slot.

#### Oscillator window and the double-cycle drift

Two nodes at opposite ends of the window have a relative frequency difference of
\(2\delta_{\max}\). Over a double cycle of length \(2L\), their phase difference
is

$$
\Delta t_{2L} = 2L \cdot 2\delta_{\max} = 4L\delta_{\max}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\Delta t_{2L}\) | phase drift over a double cycle | s |
| \(L\) | cycle length | s |
| \(\delta_{\max}\) | per-node frequency deviation | ppm |

With \(L=5\) ms and \(\delta_{\max}=1500\) ppm, \(\Delta t_{2L}=30\) microseconds.
At 12.5 ns per microtick that is 2400 microticks, the measurement window. One
node at plus 1500 ppm drifts 15 microseconds, or 1200 microticks; only a second
node at the opposite edge consumes the full window.

The rate correction follows from the same measurement. If the measured phase
offset is \(o_\mu\) microticks over a double cycle, the relative frequency error
is

$$
\hat{\delta} = \frac{o_\mu\,t_\mu}{2L}\times10^6.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\hat{\delta}\) | estimated relative frequency error | ppm |
| \(o_\mu\) | measured phase offset | µt |
| \(t_\mu\) | microtick | s |
| \(L\) | cycle length | s |

For \(o_\mu=100\), \(t_\mu=12.5\) ns, and \(2L=10\) ms, the correction is
\(100\cdot12.5\times10^{-9}/0.01\times10^6=125\) ppm. The rate loop distributes
that correction over the next two cycles; the offset loop removes the residual
phase error over the next. Applying it in one cycle would step the macrotick and
break the boundaries it preserves.

#### FTM midpoint and precision

Let the sorted deviations be \(d_{(1)}\le\cdots\le d_{(n)}\), and let \(k\) be
the FTM order. The retained extremes are \(d_{(k+1)}\) and \(d_{(n-k)}\), and

$$
c = \frac{d_{(k+1)}+d_{(n-k)}}{2},
\qquad
s = d_{(n-k)}-d_{(k+1)}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(c\) | offset correction | µt |
| \(s\) | precision, the spread of the retained extremes | µt |
| \(d_{(i)}\) | sorted sync deviations | µt |
| \(k\) | discarded extremes per side | 1 |
| \(n\) | number of sync nodes | 1 |

With five nodes at \(-2,0,1,2,3\) microticks, \(k=1\), the retained extremes are
0 and 2, so \(c=1\) microtick and \(s=2\) microticks. The precision bound is four
microticks, or 50 ns at 12.5 ns per microtick; a spread above four is
`sync_lost`. The bound is a design choice, tight enough to catch an uncorrected
node and loose enough for healthy jitter.

### Pattern Recognition

| Cue in the failure report | Mechanism to inspect | Check that separates it |
|:--|:--|:--|
| Cluster never leaves startup, all nodes silent | Oscillator outside the ppm window | `deviation_ppm_abs()` versus 1500 |
| Startup begins, then returns to ready after six cycles | FTM measurement clipped at 2400 µt | `update_sync` result and the measured offset |
| One slot corrupts the next header | Static slot shorter than the frame plus delimiter | `fr_required_slot_mt()` versus `static_slot_mt` |
| Frame decodes on channel A, fails on B | Channel-dependent CRC seed or slot channel | `fr_channel_crc_init()` and `receive` channel check |
| Header CRC fails but the payload is intact | Bit phase or frame ID corruption | Header CRC over the 20 protected bits |
| Cycle counter jumps or repeats | Six-bit wrap or host advance in a non-running state | `advance_cycle()` guard and modulo 64 |
| Dynamic traffic starves while static traffic is fine | Frame spans more minislots than the dynamic segment has | `ceil(frame_mt / minislot_mt)` versus `dynamic_slots` |
| POC stays in halt after the fault clears | `halt` is terminal except reset | `step(reset)` and the attempt budget |

### Structured Diagrams

The communication cycle is a sequence of four segments. Static slots are equal
and always present; dynamic minislots are consumed only by frames that have data;
the symbol window and the network idle time close the cycle:

```text
cycle n                                        cycle n+1
|<------------------------- 5000 MT ------------------------->|
+-----------+----------------+--------+----------------------+
|  static   |    dynamic     | symbol |        NIT           |
| 60 x 50   |  80 x 5 MT     | 10 MT  |      1590 MT         |
+-----------+----------------+--------+----------------------+
|slot 1|  ..  |slot 60|ms1|  ..  |ms80| CAS/MTS|  correction + app  |
 0    50       3000  3005    3400   3410                 5000
```

The static segment ends at 3000, the dynamic segment at 3400, the symbol window
at 3410, and the NIT at 5000. A 32-byte frame uses 43 of its 50 macroticks and
leaves seven for the action point and delimiter; a 254-byte frame needs 265 and
crosses the boundary at 3000.

The POC transition table lists every edge in the implementation. The two global
events are `reset`, which returns any state to `default_config`, and
`halt_request`, which moves any state except `halt` to `halt`:

| From | Event | Guard | To |
|:--|:--|:--|:--|
| any | `reset` | none | `default_config` |
| any except `halt` | `halt_request` | none | `halt` |
| `default_config` | `config_request` | none | `config` |
| `config` | `config_complete` | `validate_cycle()` succeeds | `ready` |
| `ready` | `wakeup_request` | none | `wakeup` |
| `wakeup` | `wakeup_detected` | none | `ready` |
| `wakeup` | `wakeup_timeout` | none | `ready` |
| `ready` | `startup_request` | coldstart nodes and attempts configured | `startup` |
| `startup` | `startup_round` | none | `startup` |
| `startup` | `startup_complete` | at least 6 rounds | `normal_active` |
| `startup` | `startup_failed` | none, decrements attempts | `ready` |
| `normal_active` | `sync_lost` | none | `normal_passive` |
| `normal_passive` | `sync_recovered` | none | `normal_active` |
| `normal_passive` | `sync_lost` | none | `halt` |

The frame header is five bytes. The four bits after the reserved bit are the
indicator bits, then the 11-bit frame ID, the 7-bit payload length, the 11-bit
header CRC, and the 6-bit cycle count:

| Byte | Bits | Field | Width | Meaning |
|:--|:--|:--|--:|:--|
| 0 | 7 | Reserved | 1 | Transmit as zero |
| 0 | 6 | Payload preamble | 1 | Network management payload present |
| 0 | 5 | Null frame | 1 | Frame carries no payload |
| 0 | 4 | Sync | 1 | Frame may be used by the FTM |
| 0 | 3 | Startup | 1 | Frame is part of coldstart |
| 0 | 2:0 | Frame ID[10:8] | 3 | High bits of the 11-bit slot ID |
| 1 | 7:0 | Frame ID[7:0] | 8 | Low bits of the slot ID |
| 2 | 7:1 | Payload length | 7 | Length in 16-bit words, 0 to 127 |
| 2 | 0 | Header CRC[10] | 1 | MSB of the 11-bit header CRC |
| 3 | 7:0 | Header CRC[9:2] | 8 | Middle bits |
| 4 | 7:6 | Header CRC[1:0] | 2 | Low bits |
| 4 | 5:0 | Cycle count | 6 | Cycle number, 0 to 63 |

The header CRC covers the 20 protected bits: sync, startup, frame ID, and payload
length. The indicator bits that are not protected, the reserved bit, and the
cycle count are excluded. The trailer CRC is a 24-bit CRC over the header and
payload, seeded differently on channel A and channel B. A frame that is valid on
one channel therefore fails on the other, which turns a channel swap into a
detectable error instead of a silently accepted schedule.

### Implementation

The header has four parts. `MacroTick` is the time-base arithmetic.
`fr_frame_bits()`, `fr_frame_time_ps()`, `fr_required_slot_mt()`, and the two CRC
functions are the codec and slot budget. `FlexRaySlot`, `FrCycleConfig`,
`FrSyncNode`, and `FrSyncStatus` are fixed-capacity tables.
`FlexRayController` stores tick, channel, schedule, POC state, cycle counter,
slots, and sync table.

Error precedence is deliberate. `bad_frame` means the identifier or structure
is wrong; `bad_length` a short buffer; `bad_crc` corrupted bytes; `bad_cycle` a
wrong schedule or counter; `slot_overrun` a well-formed frame that does not fit;
`sync_lost` a cluster outside the measurable window; `oscillator_range` an
invalid time base; `poc_transition` an event with no edge; `startup_failed` a
coldstart configuration that cannot complete; and `channel_mismatch` a slot on
the other channel. One generic error would hide which budget failed.

`decode_frame()` checks the header CRC before trusting the payload length. A
corrupted length can claim 127 words and move the trailer past the received
buffer. The header CRC covers the length, so a bad length is rejected with
`bad_crc`; the length is used only after the protected bits agree. The trailer
CRC then covers header and payload, and the frame is copied into the fixed
254-byte array only after both checks.

`receive()` adds the schedule checks in order: the slot must exist, its channel
must match, the frame must decode, the frame ID must equal the slot ID, and the
cycle count must equal the running cycle. A wrong slot is `bad_frame`, a stale
frame `bad_cycle`, and a channel-B frame in a channel-A slot `channel_mismatch`,
even with a valid CRC.

`update_sync()` is accepted only in `startup`, `normal_active`, and
`normal_passive`, and only from a sync static slot. A measurement beyond
2400 microticks returns `sync_lost` without changing the table, so one wild
sample cannot poison the midpoint. `sync_status()` insertion-sorts the table,
chooses the order from the node count, requires at least \(2k+1\) nodes, and
rejects a spread above four microticks. The correction is the integer midpoint
of the retained extremes; the fifteen-entry table keeps the sort bounded and
allocation-free.

`step()` stores the state and changes it only on a legal edge. `reset` is global
and restores the cycle counter, startup rounds, sync count, and attempt budget;
`halt_request` is global except in `halt`. Startup requires a configured
coldstart pair and a non-zero budget, and `config_complete` runs
`validate_cycle()` before ready, so a bad schedule cannot reach the bus.
`advance_cycle()` is refused outside startup and the normal states and wraps
modulo 64. The host test drives every state and asserts the exact error at each
refusal.

`MacroTick::validate` refuses a zero clock, a zero microtick ratio, and an
oscillator outside the protocol's $\pm 1500$ ppm window before any schedule is
built from it.

```cpp
@@EXCERPT:code/include/auto_net/ch33_flexray.hpp:188:202@@
```

The header CRC is a 20-bit polynomial over four fields: sync, startup, frame ID,
and payload length. The cycle counter and other indicator bits are not protected,
which is why the trailer CRC covers the whole frame.

```cpp
@@EXCERPT:code/include/auto_net/ch33_flexray.hpp:300:323@@
```

`encode_frame` packs the protected fields into five header bytes, zeroes a null
frame's payload, and appends the 24-bit trailer CRC seeded by the channel. A
channel-B frame fails at a channel-A controller with `bad_crc`.

```cpp
@@EXCERPT:code/include/auto_net/ch33_flexray.hpp:746:798@@
```

`step` is the POC machine: global reset or halt, a legal predecessor for every
transition, refusal of everything else. `config_complete` validates the cycle
before ready, and `startup_complete` requires the full coldstart round count.

```cpp
@@EXCERPT:code/include/auto_net/ch33_flexray.hpp:621:719@@
```

`sync_status` insertion-sorts at most fifteen measurements, discards $k$
extremes on each side, averages the two retained extremes, and rejects a spread
above four microticks before publishing a correction.

```cpp
@@EXCERPT:code/include/auto_net/ch33_flexray.hpp:927:964@@
```

The POC excerpt proves the refusals: a `startup_round` event in `ready` is
`poc_transition`, declaring startup complete before six rounds is
`startup_failed`, and a failed attempt returns to `ready` with one fewer
coldstart attempt but a reset round counter.

```cpp
@@EXCERPT:code/tests/test_ch33.cpp:131:168@@
```

A 32-byte frame is 40 bytes on the wire; the round-trip preserves frame ID,
payload length, cycle count, both flags, and every payload byte. A null frame is
eight bytes with no payload.

```cpp
@@EXCERPT:code/tests/test_ch33.cpp:176:203@@
```

Flipping one frame-ID bit or one payload byte must produce `bad_crc`; the two
CRC scopes are tested separately.

```cpp
@@EXCERPT:code/tests/test_ch33.cpp:227:242@@
```

Five sync measurements $-2, 0, 1, 2, 3$ yield correction $+1$ and spread 2
microticks. A non-sync slot is `bad_frame`, and a 2,401-microtick sample is
`sync_lost`.

```cpp
@@EXCERPT:code/tests/test_ch33.cpp:272:287@@
```

**Footprint.** `FrFrame` is 262 bytes on a 32-bit target: the 254-byte payload
plus identifier, length, cycle, and indicators. A `FlexRaySlot` is eight bytes
and the controller reserves sixty-four, so the slot table is 512 bytes; the
fifteen-entry sync table is 120. The controller is about 660 bytes, static and
allocation-free. A production node would keep frame buffers in message RAM and only descriptors
here; the host model keeps the arrays for inspection.

**Cost.** `fr_frame_bits`, `fr_frame_time_ps`, `fr_required_slot_mt`, both CRC
functions, `fr_rate_correction_ppm`, and `step` perform fixed arithmetic.
`encode_frame` and `decode_frame` touch \(p\) payload bytes with \(p \le 254\).
`add_slot`, `slot`, and `validate_cycle` scan at most 64 slots. `sync_status`
compares at most \(15 \times 15\) slot pairs. `advance_cycle` touches fixed
state.

**MISRA C++:2023 rationale.** Every narrowing conversion is explicit:
`static_cast<u32>` before the frame-bit products, `static_cast<u64>` before the
picosecond division, and `static_cast<i64>` before the signed ppm subtraction.
There is no pointer arithmetic, `reinterpret_cast`, bit-field, dynamic
allocation, exception, RTTI, or virtual dispatch. The frame length is a 7-bit
word count, never a byte pointer; the payload is a `std::span` with an explicit
size. The stage-ordered error enum and `Expected` make every refusal visible; the
fixed tables make the footprint independent of traffic.

### Lab 1 — Guided: Derive the macrotick at the ppm boundary

Start with an 80 MHz nominal cluster and 80 microticks per macrotick. Compute the
nominal microtick and macrotick, then instantiate `MacroTick` at 80.12, 80.12008,
and 79.88 MHz. Record `microtick_ps()`, `macrotick_ns()`, `deviation_ppm()`, and
`validate()`. The first and third pass; the second returns `oscillator_range`.
Explain why the integer microtick is 12,481 ps at 80.12 MHz though the exact
value is 12,481.28 ps, and why the macrotick is 998 ns rather than 998.5 ns.

Repeat at 40 MHz with the same 80 microticks per macrotick. The microtick doubles
to 25,000 ps, the macrotick to 2000 ns, and the same schedule becomes a 10 ms
cycle. Deliver a table of nominal frequency, actual frequency, ppm, microtick,
macrotick, and validation result, showing that the boundary is inclusive and
truncation toward zero.

### Lab 2 — Independent: Budget a frame into a static slot

Take the reference schedule and a 32-byte sync frame. Compute \(B(32)=411\) and
the 43-macrotick requirement. Encode the frame, dump the five header bytes in
binary, and identify frame ID, payload length, header CRC, and cycle count. Flip
one bit of byte 1 and confirm `decode_frame()` returns `bad_crc`, not `bad_frame`;
flip one payload byte and confirm the trailer CRC catches it. Then compute
\(B(254)=2631\) and the 265-macrotick requirement, add a 254-byte slot to the
50-macrotick schedule, and confirm `validate_cycle()` returns `slot_overrun`.
Deliver the hex dump, the bit-field decode, and the two error values.

### Lab 3 — Challenge: Start a five-node cluster and break its sync

Configure five sync slots, two startup slots, and a plain slot on the reference
schedule; two coldstart nodes and three attempts. Walk the POC from
`default_config` to `normal_active`, recording the cycle count, startup rounds,
and remaining attempts. Feed five deviations \(-2,0,1,2,3\) and confirm the FTM
order is one, the correction one microtick, the precision two. Widen them to
\(-2000,-1000,1,1000,2000\) and confirm `sync_lost`; force the POC through
`normal_passive` and `halt`, and prove only `reset` leaves `halt`.

Finally, rebuild the controller at 40 MHz with two microseconds per macrotick.
The same 5000-macrotick schedule must produce a 10 ms cycle, and the 32-byte
frames must still fit their slots. Deliver the state trace, the FTM table, and a
one-page argument that the 40 MHz and 80 MHz nodes share slot numbers but not
absolute slot times.

### Common Pitfalls

::: {.pitfall title="Sizing the static slot in microticks"}
A 50-microtick slot at 80 MHz is 625 ns, not 50 µs. Static slots, minislots, the
symbol window, and the network idle time are all in macroticks; only the
oscillator and the FTM use microticks. Convert the frame to bits, add the 11-bit
delimiter, multiply by 100 ns, and divide by the macrotick. A slot sized in the
wrong unit is short by eighty and fails on the first frame, or passes a bench
check at a different cluster frequency.
:::

::: {.pitfall title="Treating the macrotick as the crystal period"}
The macrotick is an integer number of microticks, and the FTM stretches or
shrinks it to follow the cluster. Firmware that reloads a timer with the nominal
1 µs period and ignores correction drifts even with a perfect crystal, because
the cluster's macrotick is not the local one. Derive it from the configured
frequency, apply rate correction over two cycles, and keep the nominal value for
slot sizing so a trim does not resize the schedule.
:::

::: {.pitfall title="Trusting the payload length before the header CRC"}
The 7-bit length tells the decoder where the trailer is. A corrupted length can
place the trailer beyond the buffer and read memory outside the frame. The
header CRC covers the length, so check it first and reject with `bad_crc`; the
trailer CRC is a second check, not a substitute.
:::

::: {.pitfall title="Expecting halt to clear itself"}
`halt` is terminal. A sync recovery, wakeup, or startup request does not leave
it; only `reset` does. An application waiting for `sync_recovered` after a
double loss waits forever. Reset must also restore the cycle counter, startup
rounds, and attempt budget; resetting only the enum leaves a node that can never
start. Test the reset path, including the count.
:::

### Chapter Summary

FlexRay determinism is three budgets in one unit: the macrotick. The time-base
budget is the plus or minus 1500 ppm window, which becomes 2400 microticks of
relative drift over a double cycle. The slot budget is the coded frame plus the
11-bit delimiter, rounded up to the macrotick grid; a 32-byte frame needs
43 macroticks and a 254-byte frame 265. The synchronization budget is the FTM
precision, four microticks here, after the configured extremes are discarded.

The Graz failure crossed the first two budgets. The 16.384 MHz crystal made the
node 24,000 ppm fast: its frames were sampled at the wrong phase and its sync
measurement was 19,200 microticks out, far outside the 2400 window. The 254-byte
frame put 265 macroticks into a 50-macrotick slot, the next header collided, and
the log blamed the wrong node. The physical layer was clean; the schedule was
not.

The repair is the arithmetic the header implements: validate the oscillator
before `config_complete`, size slots with `fr_required_slot_mt`, check the FTM
spread before publishing a correction, and make `halt` terminal. The test drives
the boundary, the overrun, the six-round startup, the round trip, the header-CRC
refusal, the illegal transition, and a second frequency. When those pass, time
base, slot table, and sync loop agree.

### Exercises

#### Exercise 1

An 80 MHz nominal cluster uses 80 microticks per macrotick.

1. Compute the nominal microtick in picoseconds and the nominal macrotick in
   nanoseconds.
2. A node oscillates at 80.08 MHz. Compute the signed ppm deviation, the
   integer microtick in picoseconds, and the integer macrotick in nanoseconds.
   Is the node admissible?
3. Repeat for 79.88 MHz.
4. Two nodes sit at plus 1500 ppm and minus 1500 ppm. Compute their phase
   difference after a 10 ms double cycle in microseconds and in microticks.
   Why is 2400 microticks the window, and why does one node at plus 1500 ppm
   not consume it?

#### Exercise 2

A FlexRay cluster runs at 10 Mbit/s with a 1 microsecond macrotick. A static
segment has sixty slots of fifty macroticks each.

1. Compute the coded bits, the frame time, and the static-slot requirement for a
   128-byte payload.
2. Repeat for a 254-byte payload and for a 32-byte payload.
3. Compute the static-segment utilization when every slot carries a 32-byte
   frame.
4. How many 32-byte frames fit in one 50-macrotick slot? What happens if a
   254-byte diagnostic frame is assigned there, and which error should the
   configuration check return?

#### Exercise 3

A cluster has three coldstart nodes and three configured coldstart attempts. The
cycle is 5 ms and each attempt spans six cycles.

1. How many cycles and how many milliseconds pass before startup is declared
   failed?
2. List the POC path from `default_config` through three failed attempts, then
   a host `halt_request`, then a `reset`.
3. A node's crystal is plus 3200 ppm. Compute its drift over a 10 ms double
   cycle in microseconds and microticks. Does `update_sync` accept the
   measurement? Does `MacroTick::validate` accept the oscillator?
4. Repeat the drift calculation for exactly plus 1500 ppm and explain why the
   validation boundary is inclusive.

#### Exercise 4

Seven sync nodes report deviations of \(-100, 0, 0, 1, 1, 2, 100\) microticks.

1. What is the FTM order \(k\) for seven nodes?
2. Sort the values, discard the extremes, and compute the correction and the
   precision.
3. Is the precision accepted by the four-microtick bound?
4. Repeat for nine nodes at \(-4,-3,-2,-1,0,1,2,3,4\) with \(k=2\).
5. A measured offset of 100 microticks over a 10 ms double cycle uses a 12.5 ns
   microtick. Compute the rate correction in ppm.
6. Explain why the FTM discards extremes instead of averaging all nodes.

#### Exercise 5

1. Write the checks that prove `advance_cycle()` wraps from 63 to 0 in
   `normal_active` and is refused in `ready` with `poc_transition`.
2. Write the check that flips one bit of the header and proves `decode_frame()`
   returns `bad_crc`, not `bad_frame`.
3. Write the check that assigns a 254-byte frame to a 50-macrotick slot and
   proves `validate_cycle()` returns `slot_overrun`, not `bad_cycle`.
4. Write the check that proves `halt` is terminal except for `reset`.
5. Explain why `decode_frame()` must check the header CRC before it trusts the
   payload length, and why `receive()` checks the channel before it decodes the
   frame.

### Connections

Chapter 11 derived the CAN bit time from oscillator, propagation delay, and
sample point; this chapter replaces the arbitration bit with a schedule slot and
makes the oscillator window a protocol parameter. Chapter 8's response-time
analysis supplies the deadline the startup and slot budget must fit. Chapter 28's
PTP servo is the FTM's cousin: both correct a clock and bound the residual error
after rate correction.

Chapter 34 moves from the deterministic FlexRay backbone to automotive Ethernet
and SOME/IP, where priorities and service discovery replace the schedule; the
clock and length checks remain. Chapter 35 takes the CRC and sequence-number
ideas into the black-channel safety layer, and Chapter 37 places FlexRay beside
CAN FD, EtherCAT, and OPC UA in a gateway routing matrix. Appendix B holds the
STM32 FDCAN register map; Appendix D compares the fieldbus and automotive
profiles.