## Black-Channel Safety

::: {.chaptermeta}
Chapter 35 of 37 · Volume VII · test_ch35
:::

At 02:47 one November night, Line 6 at the Kassel stamping plant ran under manual
control while maintenance closed a redundant ring between two switches. The
controller and drive had passed their annual proof test three weeks earlier:
light curtain, contactors, and the black-channel CRC with a known frame. None
covered the failure that followed.

A fitter opened the press gate to clear a slug. The light curtain issued a stop
request; the safety controller sent the stop frame, and the drive received it.
Eighty milliseconds later the drive received an enable frame with a valid CRC,
the right connection identifier, a SIL 3 claim, and a sequence number exactly
one greater than the last accepted frame. The drive re-enabled the press for one
stroke. The fitter was outside the hazard zone; the event was a high-potential
near miss. The drive had not been hacked and the CRC had not collided: the
channel had delivered a frame from the previous epoch, and the receiver could
not tell it from the next good frame.

::: {.designcard title="The black-channel invariant"}
A frame is safe only when its CRC, connection identifier, and SIL claim are
correct, its sequence is one step beyond the last accepted frame, and the
watchdog bounding its age is armed. A sequence fault latches the channel;
adopting the sender's current number never repairs it.
:::

### Learning Objectives

By the end of this chapter you will be able to:

1. Map the seven IEC 61784-3 fault classes to the four endpoint measures and
   explain what each does not cover.
2. Derive the residual dangerous failure rate from the hardware rate, CRC
   width, and sequence and watchdog coverage, and compare it with the SIL 3 PFH
   and PFD ranges.
3. Compute a 24-bit counter's epoch, decide whether a delay can alias it, and
   classify every delta as accept, replay, gap, wrap, or restart.
4. Budget a fail-safe watchdog from the process safety time, reaction time,
   and diagnostic margin, and test the exact expiry boundary.
5. Read and write the `BlackChannelFrame` format, use `Sil3Validator` and
   `FailsafeWatchdog`, and write a test that fails if a stale frame is accepted
   after a wrap.

### The Problem

#### The 64 ms ghost

The Line 6 safety function is a stop request from a light curtain to the press
drive. The F-host, a safety PLC, sends one frame per millisecond; the F-device,
the drive, validates it and drops safe torque-off when the stop bit is set. The prototype packed a six-bit sequence into the status
byte, because six bits were spare and the designer wanted a twelve-byte frame.
The modulus is 64, so at one frame per millisecond the sequence wraps every
64 ms.

The ring maintenance introduced a 64 ms path between the two switches. A frame
that entered the ring at the far switch emerged one epoch later. The frame was not
corrupted: its CRC remained valid over the whole payload. It was not forged:
its identifier matched the drive. It was not late in the watchdog's sense,
because live traffic had already kicked the watchdog and the delayed frame
arrived between two live frames. The one thing
the frame could not survive was arithmetic. Its sequence number was zero, the
last accepted number was sixty-three, and the receiver treated zero as the next
value after sixty-three. That is the correct modular successor, but it is also
the sequence of a frame from the previous epoch.

The drive accepted the enable after a valid stop, and the press cycled: the
stop frame had done its job, and the channel had undone it.

#### The mechanism

Three design decisions combined to create the event. First, the sequence width
was chosen for frame compactness rather than maximum channel delay. A 64 ms
epoch is shorter than any realistic ring recovery, so a delayed frame could
return with a sequence that looked new. Second, the receiver treated the wrap
from 63 to 0 as an ordinary increment: the sequence space repeats, and a
receiver not explicitly restarted cannot know which epoch a zero belongs to.
Third, a sequence failure did not latch the channel, so the next frame could
resynchronise the receiver — exactly the behaviour a safety function must not
have.

The bench test exercised the CRC with known frames, the sequence with a few
increments, and the watchdog with a timeout. It never delayed a frame by a full
epoch or asserted that a wrap without a restart is a fault. It proved the happy
path, not that the unhappy path was closed.

### The Solution

The repair has four parts, each a mechanism, not a coding-style rule.

The sequence becomes 24 bits wide, the PROFIsafe V2 monitoring number. The
modulus is \(2^{24}\), so at 1 ms the epoch is 16,777.216 s, or 4.66 hours.
The receiver accepts only a delta of one. Zero is a replay, two through the
configured window a gap, the backward window a frame from the previous epoch,
and anything outside both a loss of synchronisation. Every outcome latches the
validator. The only exit is a restart from the fail-safe state, which returns
the expected sequence to the configured cold-start value, never the last
received number.

The CRC becomes CRC-32C over the connection identifier, the three sequence
bytes, the status byte, the length byte, and the payload. The CRC field is
excluded because a field cannot contain its own signature. Covering the implicit
fields is the point: a corrupted sequence bit or a swapped identifier must
change the signature before the validator acts. The CRC detects corruption; the
sequence detects freshness.

The connection identifier becomes part of the validation key. A frame from
another drive, cell, or safety function is a masquerade even when every CRC bit
is correct. An error that changes the identifier is caught by the CRC; a
well-formed frame with the wrong identifier is caught as a masquerade.

The watchdog becomes an independent age bound. It is armed at the start, kicked only after a frame passes every other check,
and expires when elapsed time reaches the process safety time. A kick at the
deadline is a missed update, not a refresh. The watchdog bounds loss and delay;
the sequence bounds repetition and order. Neither replaces the other.

The four measures map to the seven fault classes as follows.

| Fault class | What the channel sees | Primary measure | Residual gap |
|:--|:--|:--|:--|
| Corruption | Flipped, stuck, or dropped bits | CRC-32C | Random errors above 32 bits |
| Repetition | The same frame twice | Sequence delta 0 | A duplicate inside the receiver's memory |
| Incorrect sequence | A frame ahead of or behind the window | Sequence delta window | A full-epoch alias |
| Loss | A missing frame | Sequence gap plus watchdog | Loss of the watchdog clock |
| Delay | A frame older than the process safety time | Watchdog deadline | Delay shorter than the deadline |
| Insertion | Extra bytes or an extra frame | Length, CRC, sequence | A syntactically valid inserted frame |
| Masquerade | A valid frame from another function | Connection identifier plus CRC | A shared identifier |

The invariant is a conjunction, and the test breaks each conjunct and requires
the matching error value.

### Theoretical Foundations

#### What a black channel assumes

A black channel is a path not trusted to preserve safety properties. IEC 61784-3
defines the principle for functional-safety fieldbuses: the network may be
Ethernet, a backplane, a radio link, or a reconfigurable ring, and the endpoints
restore the safety function with measures they control. The channel may lose,
repeat, reorder, delay, corrupt, and insert frames; the endpoints must make each
event observable before a dangerous output is energised. IEC 61508 supplies the
integrity target; the channel's contribution is its residual error rate, the
rate at which a dangerous fault produces an undetected wrong output. Measures
reduce that rate, never to zero.

#### The seven fault classes

The fault classes are a checklist for test cases, not documentation. Corruption
is a changed bit, a stuck-at line, or a dropped byte; repetition is a frame
delivered twice by a retry or a ring; incorrect sequence is a frame out of order
or not advancing by one; loss is a frame that never arrives; delay is a frame
that arrives after its useful life; insertion is an extra frame or extra bytes;
masquerade is a frame valid for a different safety function.

A CRC covers corruption and insertion but cannot distinguish a fresh frame from
an old one. A sequence covers repetition and order but not corruption. A
watchdog covers loss and delay but not a duplicate that arrives on time. A
connection identifier covers masquerade but not a bit flip in the payload.

#### Safety integrity and the residual budget

The SIL ranges come from the standard, not from a protocol's marketing name.

| SIL | PFD average, low demand | PFH, high demand or continuous | Typical architecture |
|:--|:--|:--|:--|
| 1 | \(10^{-2}\) to \(<10^{-1}\) | \(10^{-6}\) to \(<10^{-5}\) per hour | Single channel with diagnostics |
| 2 | \(10^{-3}\) to \(<10^{-2}\) | \(10^{-7}\) to \(<10^{-6}\) per hour | Single channel with high diagnostics |
| 3 | \(10^{-4}\) to \(<10^{-3}\) | \(10^{-8}\) to \(<10^{-7}\) per hour | Two channels or one channel with high diagnostics |
| 4 | \(10^{-5}\) to \(<10^{-4}\) | \(10^{-9}\) to \(<10^{-8}\) per hour | Two channels with high diagnostics |

The channel here is high demand, so the measure is PFH. If the whole function
targets \(10^{-7}\) per hour at the SIL 3 boundary, allocating ten percent gives
the channel \(10^{-8}\) per hour; that allocation must precede the CRC choice.

#### CRC as polynomial division

A CRC treats a message as a polynomial over GF(2): bits are coefficients,
addition is exclusive-or, multiplication is carry-less. A width-\(r\) CRC
chooses a degree-\(r\) generator \(G(x)\), appends \(r\) zeros to \(M(x)\),
divides by \(G(x)\), and sends the remainder \(R(x)\) in place of the zeros:

$$
T(x) = x^{r} M(x) + R(x).
$$

The receiver divides the result by \(G(x)\) and checks for a zero remainder. An
error polynomial \(E(x)\) is undetected exactly when \(G(x)\) divides \(E(x)\);
the polynomial is the specification, the software only computes the remainder.

CRC-32C uses the Castagnoli polynomial

$$
G(x) = x^{32} + x^{28} + x^{27} + x^{26} + x^{25} + x^{23} + x^{22}
     + x^{20} + x^{19} + x^{18} + x^{14} + x^{13} + x^{11} + x^{10}
     + x^{9} + x^{8} + x^{6} + 1,
$$

whose normal form is `0x1EDC6F41`. The register starts at all ones and is
exclusive-ored with all ones at the end, separating messages that begin with
zero bytes and making an all-zero message nonzero. The implementation shifts
right with the bit-reversed polynomial `0x82F63B78`, processing each byte
least-significant-bit first, as Ethernet and SATA do; static assertions prove
reversal and width.

#### Sequence, epoch, and aliasing

A sequence number is a counter modulo \(M\). The sender increments it once per
cycle; the receiver stores the last accepted value and computes the forward
delta

$$
\Delta = (s_{\text{new}} - s_{\text{last}}) \bmod M.
$$

A delta of one is the only acceptable new frame. Zero is a duplicate, a small
forward delta is a gap, and a delta just below \(M\) is a frame from the
previous epoch. Modular arithmetic makes that case visible: a signed comparison
sees a negative number, but discarding it as old is not enough if the next frame
is accepted without a restart. A wrap is a discontinuity, and a discontinuity
must latch the channel.

The epoch is \(M\) cycles. If it is shorter than the worst delay, a frame can
return after a whole number of epochs with a sequence indistinguishable from a
fresh one, so the design rule is

$$
T_{\text{epoch}} > T_{\text{pst}} + T_{\text{delay,max}}.
$$

With \(M = 2^{24}\) at 1 ms the epoch is 4.66 h, four orders of magnitude above
a 50 ms process safety time and a 120 ms ring delay. Six bits give 64 ms,
shorter than the ring delay: the Line 6 failure as arithmetic.

#### The watchdog is a separate contract

The watchdog answers a different question: has the function heard from the
channel recently enough to trust the output? The process safety time is the
interval in which a dangerous process can develop after a failure; the watchdog
window must leave time to react, diagnose, and actuate.

It must use a time base that keeps running when the communication peripheral
stops. A watchdog clocked by the same peripheral, or kicked by an interrupt the
channel can starve, is not independent. The implementation takes a 64-bit
microsecond timestamp from the caller, so a 32-bit counter can be extended.

#### PROFIsafe in one page

PROFIsafe is the dominant black-channel profile for PROFIBUS and PROFINET. Its
PDU carries F-Parameters, F-I/O data, a control or status byte, and a CRC. In V2
a toggle bit advances the receiver's 24-bit monitoring number instead of
transmitting it in full, and the CRC covers the implicit number with the
parameters and data. The frame here is a teaching profile, not wire-compatible:
a four-byte identifier, three sequence bytes, and a fixed 32-bit CRC replace the
profile's F-Address, toggle bit, and selectable CRC. A production stack must
follow the profile exactly.

### Mathematical Derivation

#### Residual dangerous failure rate

The residual rate is the product of the hardware dangerous failure rate and the
probability that a dangerous fault escapes every measure:

$$
\lambda_{\text{res}} = \lambda_D \, P_{\text{ud}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\lambda_{\text{res}}\) | residual dangerous failure rate | 1/h |
| \(\lambda_D\) | dangerous failure rate of the channel hardware | 1/h |
| \(P_{\text{ud}}\) | probability a dangerous fault escapes all measures | 1 |

The escape probability is bounded by the sum of the individual escape
probabilities, because the measures are not perfectly independent:

$$
P_{\text{ud}} \le P_{\text{CRC}} + P_{\text{seq}} + P_{\text{wd}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(P_{\text{ud}}\) | probability a dangerous fault escapes all measures | 1 |
| \(P_{\text{CRC}}\) | probability an error escapes the CRC | 1 |
| \(P_{\text{seq}}\) | probability a stale frame escapes the sequence check | 1 |
| \(P_{\text{wd}}\) | probability a late frame escapes the watchdog | 1 |

#### The CRC bound

For a CRC of width \(r\), the random-error escape probability is bounded by

$$
P_{\text{CRC}} \le 2^{-r}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(P_{\text{CRC}}\) | probability an error escapes the CRC | 1 |
| \(r\) | CRC width | bit |
| \(2^{-r}\) | random-error bound | 1 |

At \(r = 32\), \(2^{-32} = 2.3283 \times 10^{-10}\). The burst guarantee is
separate:

$$
P_{\text{burst}}(b) =
\begin{cases}
0, & b \le r, \\
2^{-r}, & b > r.
\end{cases}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(P_{\text{burst}}(b)\) | probability a burst of \(b\) bits escapes | 1 |
| \(b\) | burst length | bit |
| \(r\) | CRC width | bit |

The first case is exact; the second is the worst-case random bound.

#### Low-demand and high-demand mapping

A low-demand function is proof-tested at intervals, and its average
probability of failure on demand is

$$
\text{PFD}_{\text{avg}}
= 1 - \frac{1 - e^{-\lambda_D T_{\text{proof}}}}
             {\lambda_D T_{\text{proof}}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\text{PFD}_{\text{avg}}\) | average probability of failure on demand | 1 |
| \(\lambda_D\) | dangerous failure rate | 1/h |
| \(T_{\text{proof}}\) | proof-test interval | h |

For small \(\lambda_D T_{\text{proof}}\) the exponential expands and the
expression reduces to \(\lambda_D T_{\text{proof}}/2\). At
\(\lambda_D = 2.5 \times 10^{-6}\) per hour and a one-year interval,
\(\lambda_D T_{\text{proof}} = 0.0219\) and the exact PFD is
\(1.087 \times 10^{-2}\), which is SIL 1; a SIL 3 claim at the same interval
needs \(\lambda_D \le 2.28 \times 10^{-8}\) per hour.

A high-demand function uses PFH directly. If the whole SIL 3 function has a
PFH target of \(10^{-7}\) per hour and the channel receives a fraction
\(f_{\text{channel}}\), its budget is

$$
\text{PFH}_{\text{channel}} = f_{\text{channel}} \, \text{PFH}_{\text{SIL3}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\text{PFH}_{\text{channel}}\) | PFH budget allocated to the channel | 1/h |
| \(f_{\text{channel}}\) | fraction of the SIL 3 budget allocated to the channel | 1 |
| \(\text{PFH}_{\text{SIL3}}\) | upper SIL 3 PFH boundary, \(10^{-7}\) per hour | 1/h |

With \(f_{\text{channel}} = 0.1\) the budget is \(10^{-8}\) per hour. The
largest hardware rate that the CRC bound alone supports is

$$
\lambda_{D,\max} = \frac{\text{PFH}_{\text{channel}}}{2^{-r}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\lambda_{D,\max}\) | largest hardware dangerous failure rate allowed by the budget | 1/h |
| \(\text{PFH}_{\text{channel}}\) | PFH budget allocated to the channel | 1/h |
| \(r\) | CRC width | bit |

Substituting \(10^{-8}\) and \(2^{-32}\) gives 42.95 per hour, which is not a
realistic hardware rate: a 32-bit CRC is not the limiting measure. A
transceiver with \(\lambda_D = 2.5 \times 10^{-6}\) per hour contributes
\(5.82 \times 10^{-16}\) per hour, or \(5.82 \times 10^{-9}\) of the SIL 3
budget.

#### Sequence epoch and aliasing

The sequence epoch is the product of the modulus and the cycle time:

$$
T_{\text{epoch}} = M T_c.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{epoch}}\) | duration of one full sequence epoch | s |
| \(M\) | sequence modulus | 1 |
| \(T_c\) | safety cycle time | s |

It must exceed the process safety time plus the maximum channel delay:

$$
T_{\text{epoch}} > T_{\text{pst}} + T_{\text{delay,max}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{epoch}}\) | duration of one full sequence epoch | s |
| \(T_{\text{pst}}\) | process safety time | s |
| \(T_{\text{delay,max}}\) | maximum delay through the black channel | s |

If the inequality fails, a delayed frame can return after a whole number of
epochs with the expected sequence. The alias probability is bounded by the
fraction of the epoch that the delay uncertainty covers:

$$
P_{\text{seq}}
\le \min\left(1, \frac{T_{\text{pst}} + T_{\text{delay,max}}}
                      {T_{\text{epoch}}}\right).
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(P_{\text{seq}}\) | probability a delayed frame aliases the expected sequence | 1 |
| \(T_{\text{pst}}\) | process safety time | s |
| \(T_{\text{delay,max}}\) | maximum delay through the black channel | s |
| \(T_{\text{epoch}}\) | duration of one full sequence epoch | s |

For Line 6, \(T_{\text{pst}} = 50\) ms, \(T_{\text{delay,max}} = 120\) ms, and
\(T_{\text{epoch}} = 64\) ms. The ratio is 2.656, so the bound saturates at one:
the sequence check provides no protection. For the 24-bit design the same ratio
is \(1.013 \times 10^{-5}\). The probability is small but not zero, so the
rule is an inequality, not a probability target.

#### Watchdog budget

The process safety time is partitioned as

$$
T_{\text{pst}} = T_{\text{wd}} + T_{\text{react}} + T_{\text{margin}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{pst}}\) | process safety time | s |
| \(T_{\text{wd}}\) | watchdog window | s |
| \(T_{\text{react}}\) | reaction time after the timeout | s |
| \(T_{\text{margin}}\) | diagnostic and actuation margin | s |

The deadline is \(T_{\text{wd}}\), not \(T_{\text{pst}}\). With
\(T_{\text{pst}} = 50\) ms, \(T_{\text{react}} = 10\) ms, and
\(T_{\text{margin}} = 2\) ms, the window is 38 ms. A frame at 37.999 ms is
inside; a frame at 38.000 ms is not. The comparison is greater-than-or-equal
because the deadline is the first instant at which the output can no longer be
trusted.

The watchdog covers delay only to its own deadline. If the channel can deliver
later without the watchdog noticing, the watchdog is not independent. Line 6's
watchdog was kicked by live traffic, so it never expired; only the sequence
check could have caught the stale frame.

### Pattern Recognition

| Cue in the statement | What it points at |
|:--|:--|
| A frame is repeated by a ring, retry, or mirror | Sequence delta zero; latch a replay and require a restart |
| A frame is delayed by a whole number of cycles | Sequence epoch shorter than the delay; widen the counter |
| The CRC is valid but the data is stale | CRC covers corruption, not freshness; add sequence and watchdog |
| A drive receives a frame from another cell | Connection identifier mismatch; reject as masquerade |
| A SIL 3 receiver gets a SIL 1 claim | SIL mismatch; never downgrade the validator |
| The channel goes silent | Watchdog expiry; drive the output to the safe state |
| A maintenance restart follows a fault | Fail-safe gate plus the configured initial sequence |
| A receiver adopts the sender's current sequence | Silent resynchronisation; forbidden by the invariant |
| The bench test only sends good frames | Test gap; inject every fault class, including a wrap |

### Structured Diagrams

The Line 6 failure is a timing diagram with a one-epoch loop. The sender and
the delayed copy are the same frame; the receiver cannot see the copy's age
because the sequence has already wrapped.

```
time (ms)          0     1    ...   62    63    64    65
sender sequence    0     1    ...   62    63     0     1
ring copy                 (delayed by 64 ms)
arrives            -     -    ...    -     -     0     1
validator last     -     0    ...   61    62    63     0
validator sees     -     1    ...   62    63    ▼0     1
                                                ▲
                                      stale frame is exactly
                                      the modular successor
```

At the marked instant the last accepted value is 63 and the arriving value is
0: delta one, valid CRC, and a watchdog kicked by the preceding live frame. The
frame is accepted although it is an epoch old.

The 24-bit design moves the wrap far beyond the process safety time and turns
the same picture into a rejection:

```
time (h)           0          1    ...   4.660   4.660+1 ms
sender sequence    0          1    ...  0xFFFFFF  0x000000
ring copy                 (delayed by 120 ms)
arrives            -          -    ...  0xFFFFFF  0x000000
validator last     -          0    ...  0xFFFFFE  0xFFFFFF
validator sees     -          1    ...  0xFFFFFF    ▼0
                                                    ▲
                                      delta 1: a legitimate wrap,
                                      accepted once, then a stale
                                      previous-epoch frame is a
                                      backward delta and latches
```

The state machine makes the restart rule explicit: every sequence fault has
the same exit, whatever frame caused it.

```
idle
  │ frame(sequence = initial) / accept
  ▼
synchronized ── frame(sequence = last + 1) / accept ──▶ synchronized
  │
  ├── frame(sequence = last) / fault(sequence_replay) ──▶ faulted
  ├── frame(sequence = last + 2 .. W) / fault(sequence_gap) ──▶ faulted
  ├── frame(sequence in backward window) / fault(sequence_wrap) ──▶ faulted
  └── frame(CRC bad, wrong ID, wrong SIL) / reject ──▶ same state

faulted
  │ any frame / reject(state_invalid)
  ▼
faulted

faulted ── restart(fail_safe) / reset to initial ──▶ idle
```

The wire format is a 13-byte header, a payload of up to 32 bytes, and a
four-byte CRC. The bit positions below are relative to the start of the frame;
the CRC moves with the payload length.

| Bits | Field | Reset | Access | Description |
|:--|:--|:--|:--|:--|
| 31:0 | Connection ID | `0x0000_0000` | R/W | Little-endian safety-function identifier |
| 55:32 | Sequence | `0x00_0000` | R/W | 24-bit monitoring number, little-endian |
| 63:56 | Status | `0x03` | R/W | Bits 1:0 are the SIL level, 7:2 reserved |
| 71:64 | Length | `0x00` | R/W | Payload bytes, 0 to 32 |
| 327:72 | Payload | `0x00` | R/W | Up to 32 bytes; unused bytes are not transmitted |
| 359:328 | CRC-32C | `0x0000_0000` | R/W | At byte offset \(9+L\); shown for \(L=32\) |

The status byte is specified completely.

| Bits | Field | Reset | Access | Description |
|:--|:--|:--|:--|:--|
| 1:0 | SIL | `0b11` | R/W | 0 none, 1 SIL 1, 2 SIL 2, 3 SIL 3; validator requires 3 |
| 7:2 | Reserved | `0b000000` | R/W | Must be zero; a nonzero value is rejected as `sil_mismatch` |

The CRC trace for the example frame shows the table algorithm byte by byte.
The connection identifier is `0x0000A123`, the sequence is zero, the SIL is 3,
the length is four, and the payload is `DE AD BE EF`.

| Step | Byte | Index | Table entry | Register |
|:--|:--|:--|:--|:--|
| Initial | none | none | none | `0xFFFFFFFF` |
| 1 | `0x23` | `0xDC` | `0x9E902E7B` | `0x9E6FD184` |
| 2 | `0xA1` | `0x25` | `0x154C9AC2` | `0x15D2F513` |
| 3 | `0x00` | `0x13` | `0x030E349B` | `0x031BE66E` |
| 4 | `0x00` | `0x6E` | `0xCDBE2C45` | `0xCDBD37A3` |
| 5 | `0x00` | `0xA3` | `0xB11B4652` | `0xB1D6FB65` |
| 6 | `0x00` | `0x65` | `0x5437877E` | `0x54865185` |
| 7 | `0x00` | `0x85` | `0xB7072F64` | `0xB753A935` |
| 8 | `0x03` | `0x36` | `0x1642AE59` | `0x16F5FDF0` |
| 9 | `0x04` | `0xF4` | `0x34F4F86A` | `0x34E20D97` |
| 10 | `0xDE` | `0x49` | `0x39C9C670` | `0x39FD247D` |
| 11 | `0xAD` | `0xD0` | `0xD3D3E1AB` | `0xD3EA1C8F` |
| 12 | `0xBE` | `0x31` | `0xC288CAB2` | `0xC25B20AE` |
| 13 | `0xEF` | `0x41` | `0xB3109EBF` | `0xB3D2C59F` |
| Final xor | none | none | none | `0x4C2D3A60` |

The wire frame is therefore `23 A1 00 00 00 00 00 03 04 DE AD BE EF 60 3A 2D
4C`. The CRC bytes are little-endian, so the register value `0x4C2D3A60`
appears on the wire as `60 3A 2D 4C`.

### Implementation

The header has three layers. `SilCrc` is a stateless CRC engine with a
table-free reference path and a constexpr table. `BlackChannelFrame` packs
identifier, sequence, status, length, and payload into a fixed array and refuses
fields that cannot fit. `Sil3Validator` is the state machine; `FailsafeWatchdog`
the independent age bound. No layer allocates, throws, or reads a global.

The table is generated at compile time from the same reflected polynomial as the
bitwise path. It costs 1,024 bytes of read-only data and removes the inner bit
loop: one lookup, shift, and xor per byte instead of eight shift/xor steps. Both
forms are checked against the Castagnoli value and each other, so a production
image can keep only the table.

The validator checks structure, CRC, identifier, SIL, and sequence in that
order. A short frame is rejected before the CRC reads a payload; a corrupt frame
before its identifier is compared; a foreign frame before it can advance the
sequence. CRC, masquerade, and SIL failures discard the frame but leave the
validator synchronized, so the next good frame is accepted. A sequence failure
means the receiver's view of the stream is no longer trustworthy, so the
validator latches — the safety function's memory of the fault.

`restart` takes a `SafetyState` and rejects anything but `fail_safe`. The
validator cannot know whether the machine is safe, so the caller presents the
evidence; a restart from `fail_operational` or `fail_degraded` is `state_invalid`
and the validator stays faulted. A legal restart returns the expected sequence
to the configured cold-start value, never the last received number.

The frame object is 48 bytes: four identifier, four sequence, one SIL, one
length, 32 payload, four CRC, plus alignment. The encoded buffer is 46 bytes,
the validator 36, the watchdog 32. The CRC table is the only large object,
`inline constexpr`, so it lives in read-only memory with one definition across
translation units.

Encoding and decoding touch \(L \le 32\) bytes with fixed work per byte.
Validation runs the CRC and one payload scan over the fixed capacity, and the
sequence arithmetic is a subtraction, addition, and mask; the watchdog does
fixed arithmetic. No dynamic memory and no unbounded loop, so worst-case time is
a compile-time constant.

The MISRA C++:2023 rationale is visible in the types. Every narrowing conversion
is an explicit `static_cast`, including byte extraction from the 32-bit
identifier and the inverted status mask. There is no pointer arithmetic;
`std::span` carries the wire length and the code checks it before indexing. There
is no `reinterpret_cast`, dynamic allocation, exception, RTTI, or virtual
dispatch. The magic numbers are named: payload capacity, wire overhead, sequence
modulus, status mask, watchdog window. Errors come from `BlackChannelError`, so
a caller can switch on the rejecting stage.

`compute_crc` signs every field that precedes the CRC, including the sequence and
the status byte that carries the SIL level; the CRC field itself is excluded.

```cpp
@@EXCERPT:code/include/safety/ch35_black_channel.hpp:217:248@@
```

`encode` refuses an over-long payload, a sequence beyond 24 bits, and a SIL
value above three before it writes a byte. `decode` checks structure and length
first, then recomputes the CRC over the received fields, so a single flipped
payload bit is `bad_crc`.

```cpp
@@EXCERPT:code/include/safety/ch35_black_channel.hpp:251:285@@
```

```cpp
@@EXCERPT:code/include/safety/ch35_black_channel.hpp:287:334@@
```

`validate` follows the fault classes in order: structure, corruption,
masquerade, SIL, sequence. A CRC failure is a discarded frame; a sequence
failure latches the validator. `restart` is legal only from the fail-safe state
and always returns to the configured cold-start sequence, never to the sender's
current number.

```cpp
@@EXCERPT:code/include/safety/ch35_black_channel.hpp:360:413@@
```

```cpp
@@EXCERPT:code/include/safety/ch35_black_channel.hpp:415:431@@
```

The watchdog expires at the exact process safety time, not one tick later. A
non-monotonic timestamp trips it immediately, and `kick` at the deadline is a
missed update rather than a refresh.

```cpp
@@EXCERPT:code/include/safety/ch35_black_channel.hpp:521:561@@
```

The host test pins the CRC-32C check value `0xE3069283`, the 17-byte example
frame, the 21-byte second frame, one flipped payload bit as `bad_crc`, and a
short frame as `bad_length`.

```cpp
@@EXCERPT:code/tests/test_ch35.cpp:49:133@@
```

A repeated sequence latches the validator, a live restart is refused, and the
only legal first frame after a fail-safe restart carries the configured start
sequence.

```cpp
@@EXCERPT:code/tests/test_ch35.cpp:148:190@@
```

The wrap case starts two steps before the modulus and accepts zero as exactly
+1; the stale frame from the previous epoch has a numerically large delta and is
`sequence_wrap`, not `sequence_gap`.

```cpp
@@EXCERPT:code/tests/test_ch35.cpp:204:238@@
```

One microsecond before the deadline is valid; the deadline itself and one
microsecond past it are both `watchdog_expired`.

```cpp
@@EXCERPT:code/tests/test_ch35.cpp:252:283@@
```

Every one of the 32 single-bit faults in a four-byte header must change the
signature.

```cpp
@@EXCERPT:code/tests/test_ch35.cpp:313:328@@
```

### Lab 1 — Guided: Compute the residual budget and the example CRC

Use a channel with \(\lambda_D = 2.5 \times 10^{-6}\) dangerous failures per
hour, a 32-bit CRC, and a SIL 3 PFH budget of \(10^{-7}\) per hour. Allocate
ten percent of the budget to the channel.

1. Compute \(2^{-32}\) and the residual rate
   \(\lambda_{\text{res}} = \lambda_D 2^{-32}\). Confirm
   \(2.3283 \times 10^{-10}\) and \(5.82 \times 10^{-16}\) per hour.
2. Divide the residual by the channel budget \(10^{-8}\) per hour and by the
   total budget \(10^{-7}\) per hour. The two fractions are
   \(5.82 \times 10^{-8}\) and \(5.82 \times 10^{-9}\).
3. Repeat the calculation with a 16-bit CRC. The residual becomes
   \(3.81 \times 10^{-11}\) per hour, which is still below the budget. Explain
   why this does not make the 16-bit CRC acceptable: the bound is one term, and
   the short-burst guarantee is weaker.
4. Compute the PFD for the same \(\lambda_D\) with a one-year proof interval.
   Confirm \(\lambda_D T_{\text{proof}} = 0.0219\) and
   \(\text{PFD}_{\text{avg}} = 1.087 \times 10^{-2}\), which is SIL 1. State
   the \(\lambda_D\) that would be needed for \(10^{-4}\) and for \(10^{-3}\).
5. Reproduce the CRC trace for the frame in the Structured Diagrams section:
   start at `0xFFFFFFFF`, compute each byte's index, look up the table entry,
   and compare the register. Confirm the final value `0x4C2D3A60` and the wire
   bytes.

The lab is complete when every result matches to three significant figures and
the CRC trace matches byte for byte.

### Lab 2 — Independent: Break the sequence window

Build a validator with connection `0x0000A123`, initial sequence zero, and a
window of eight frames. Feed it sequences 0 and 1, then inject each of the
following and record the exact error: a second 1, a 2, a 9, a frame from
connection `0x0000A124`, and a frame with SIL 1.

Then construct a second validator with initial sequence \(2^{24}-2\). Feed it
\(2^{24}-2\), \(2^{24}-1\), and zero. Confirm that zero is accepted as the
modular successor and that a subsequent \(2^{24}-2\) is rejected as
`sequence_wrap`. Explain why the stale frame's delta is numerically huge
rather than negative. Finally, call `restart` from `fail_operational` and from
`fail_safe`, and show that only the second call clears the fault.

Add a third configuration at a 10 ms cycle with the same 120 ms delay. Compute
the epoch and decide whether the window is adequate; repeat for six bits.

### Lab 3 — Challenge: Inject all seven fault classes

Write a fault injector that takes a valid encoded frame and produces one mutant
per IEC 61784-3 class: a flipped payload bit, a duplicated frame, a frame with
sequence \(last+2\), a dropped frame, one delayed by an epoch, an extra wire
byte, and a wrong connection identifier. For each mutant, state which measure
must reject it and which error value the validator returns.

Run the injector against the host test and require a rejection for all seven
classes. Then add a frame delayed by one epoch to a six-bit validator and show
that the sequence check accepts it. Fix the validator by widening the counter
to 24 bits, and show that the same mutant is now rejected as `sequence_wrap`.
The deliverable is a table with columns for fault class, mutation, rejecting
measure, error value, and whether the test failed before the fix.

Do not stop at the first rejection: a CRC failure and a sequence failure can
both reject a frame, so use the error value, not the boolean, to prove which
measure acted.

### Common Pitfalls

::: {.pitfall title="A sequence width chosen to fit a status byte"}
Six spare bits are not a safety argument. A six-bit counter at 1 ms wraps every
64 ms, shorter than a ring recovery, a retry, or a maintenance loop. Choose the
width from the maximum delay and the process safety time, then find bytes; 24
bits is the PROFIsafe monitoring-number width, not a coincidence.
:::

::: {.pitfall title="A CRC over the payload only"}
If the CRC covers only the application bytes, an error in the sequence,
identifier, or length is invisible, and the receiver acts on a frame whose
signature is valid for different metadata. Cover every field the validator
uses. Here that is the identifier, three sequence bytes, status, length, and
payload.
:::

::: {.pitfall title="Restart by adopting the sender's sequence"}
The tempting recovery is `last_sequence = frame.sequence; faulted = false`.
That silently resynchronises: the receiver accepts whatever number the sender
uses and loses the ability to distinguish stale from fresh. The safe recovery
resets to the configured cold-start value, requires the sender to start there,
and is gated by the fail-safe state.
:::

::: {.pitfall title="A watchdog kicked by any traffic"}
A watchdog that is kicked by any frame, including a frame that failed the CRC
or the sequence check, measures liveness but not freshness. The Line 6 drive's
watchdog was kicked by live traffic while a stale frame arrived between two
good ones. Kick the watchdog only after the frame has passed every check, and
keep the watchdog clock independent of the communication peripheral. Use
greater-than-or-equal at the deadline; a kick at the deadline is late.
:::

### Chapter Summary

Four measures must be present and independent: a CRC covering every field the
receiver trusts, a sequence whose epoch exceeds the worst delay plus the process
safety time, a watchdog bounding the age of the last accepted frame, a
connection identifier preventing masquerade. They map to the seven fault
classes, and no single measure covers all. The residual dangerous failure rate is
the hardware rate times the escape probability; a 32-bit CRC makes corruption
negligible, while sequence and watchdog coverage set the practical floor.

The Line 6 failure was not a CRC collision. It was a six-bit sequence counter
with a 64 ms epoch, a 64 ms ring loop, and a receiver that treated the wrap as an
ordinary increment. The repair is a 24-bit counter, a strict delta of one, a
latch on every sequence fault, and a restart legal only from the fail-safe state
and only to the configured initial sequence. The host test makes the repair
executable: it pins the CRC value, the example frame, the replay and wrap
rejections, the restart gate, and both watchdog boundaries. If the invariant
breaks, a check fails.

### Exercises

#### Exercise 1 — Residual Error Budget

A channel has a dangerous failure rate of \(4.0 \times 10^{-6}\) per hour and
uses a 24-bit CRC. The SIL 3 PFH budget is \(10^{-7}\) per hour, and the
channel is allocated 12 percent of it.

1. Compute the random-error bound and the residual dangerous failure rate.
2. Compare the residual with the channel budget and with the total budget.
3. Find the largest hardware dangerous failure rate that the channel budget
   can tolerate if the CRC bound is the only measure considered.
4. For a low-demand function with a two-year proof interval, compute
   \(\lambda_D T_{\text{proof}}\) and the exact average PFD. Is the result
   SIL 2, SIL 3, or neither?
5. Explain why this arithmetic does not make a 24-bit CRC sufficient for SIL
   3.

#### Exercise 2 — Decode the Wire Frame

The following bytes arrive on the wire:

`23 A1 00 00 00 00 00 03 04 DE AD BE EF 60 3A 2D 4C`

1. Decode the connection identifier, sequence, status, SIL, payload length,
   payload, and CRC. State the byte order of each multi-byte field.
2. List the bytes that the CRC covers and the bytes that it does not.
3. Change the status byte from `03` to `07` and explain which check rejects the
   frame and why it is not reported as a CRC error.
4. Change the first payload byte from `DE` to `DF`; which check rejects the
   frame?
5. Compute the frame length for a 32-byte payload and state the bit range of
   the CRC field in that case.

#### Exercise 3 — Size the Sequence Epoch

A safety function runs at a 2 ms cycle. The process safety time is 40 ms and
the worst channel delay is 180 ms.

1. Compute the epoch of a 24-bit sequence and compare it with the process
   safety time plus the maximum delay.
2. Compute the epoch of an 8-bit sequence and of a 6-bit sequence for the same
   cycle. Which of the three satisfies the design inequality?
3. Find the minimum modulus, rounded up to a whole number of bits, that
   satisfies the inequality for this channel.
4. The channel delay grows to 1.2 s. Repeat the calculation and state whether
   the 8-bit design still passes.
5. Explain why increasing the cycle time can rescue a narrow sequence counter,
   and why that is usually the wrong fix.

#### Exercise 4 — Watchdog Boundary

A process safety time of 40 ms is partitioned into a 26 ms watchdog window, a
12 ms reaction time, and a 2 ms diagnostic margin. The watchdog is armed at
timestamp 1,000,000 µs.

1. Compute the deadline and the remaining time at 1,025,000 µs.
2. State the result of `expire` at 1,025,999 µs and at 1,026,000 µs.
3. State the result of `kick` at 1,026,000 µs and at 1,025,999 µs.
4. A frame arrives at 1,026,001 µs with a valid CRC and the expected sequence.
   Which check rejects it, and what is the error value?
5. Explain why the comparison is greater-than-or-equal and why the kick must
   follow validation.

#### Exercise 5 — Restart and Replay

A validator is configured with connection `0x0000A123`, initial sequence zero,
and a window of eight. It accepts sequence 0 and then sequence 1. A duplicate
of sequence 1 arrives.

1. State the error value and the validator state after the duplicate.
2. Show the result of `validate` for a frame with sequence 2 while the
   validator is faulted.
3. Show the result of `restart(fail_operational)` and
   `restart(fail_safe)`.
4. After the successful restart, validate sequence 5 and then sequence 0.
   Explain why 5 is rejected.
5. The tempting fix is to set the internal last sequence to 1 on restart.
   Explain in one paragraph why that fix reopens the Line 6 failure.

### Connections

Chapter 10 supplies the functional-safety vocabulary — hazard, safe state, SIL,
PFH — that this chapter turns into a frame format and validator. Chapter 30's
PROFINET stack is the network the black channel usually rides, and Chapter 34's
automotive Ethernet and SOME/IP transport supplies the link and length rules the
endpoint assumes.

Forward, Chapter 36 moves the same safety function onto industrial wireless,
where loss and delay are the normal case rather than a fault. Chapter 37 places
the validator behind a protocol gateway and digital twin, where every rejected
frame must remain observable.

Chapter 6 introduces the watchdog as a supervisor of a bare-metal loop;
`FailsafeWatchdog` applies the same idea to a communication deadline, with an
explicit process safety time and a greater-than-or-equal boundary. Chapter 11
derives the bit time and sample point that decide whether a frame arrives;
Chapter 13 adds fault confinement at the CAN controller, and Chapter 17's
secure bootloader shows a restart that does not trust the peer's state. Appendix
A holds the Cortex-M register maps, Appendix B the STM32 FDCAN details, and
Appendix C the solutions.