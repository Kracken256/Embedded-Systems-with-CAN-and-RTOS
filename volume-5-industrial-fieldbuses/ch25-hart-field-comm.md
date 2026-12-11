## HART, FieldComm

::: {.chaptermeta}
Chapter 25 of 37 · Volume V · test_ch25
:::

At 03:40 on 14 January, the B-14 custody-transfer skid reported a checksum
failure on every second HART poll. The transmitter was healthy: its 4–20 mA
output tracked the flow computer within 0.02 percent, and a bench loop test
passed. The failure appeared only when the ambient fell to −20 °C, and it
disappeared when the cabinet heater switched on. Maintenance replaced the
transmitter, the wiring, and the modem card. The fault stayed. The oscilloscope
showed a clean 1200/2200 Hz burst, but the demodulator was sampling the tail of
each bit: a ceramic resonator had pulled the sample clock 1.5 percent low, and
the 2200 Hz band-pass corner had moved so the space tone arrived late and
attenuated. The XOR checksum did its job, which was exactly the problem: it
rejected corrupted frames after the physical layer had lost the bit boundary.

::: {.designcard title="Three budgets, one frame"}
A HART frame is trustworthy only when three budgets close together.
The DC loop must leave the transmitter above its minimum terminal voltage at
the worst-case current. The modulator must advance phase continuously across
every bit and byte, because a phase step at a boundary is a broadband impulse
that the other tone receives as noise. The demodulator must resolve both tones
inside one bit window with enough energy to separate signal from silence.
:::

### Learning Objectives

By the end of this chapter you will be able to:

1. Compute the maximum loop resistance and terminal margin for a 24 V, 22 mA
   HART loop with a sense resistor, barrier, and cable.
2. Derive the Bell 202 bit period, the mark and space cycles per bit, and the
   minimum sample rate that keeps the phase accumulator exact.
3. Parse a HART frame field by field, distinguish a short address from a
   five-byte unique address, and verify the XOR checksum by hand.
4. Explain the Goertzel recurrence, the quadrature correlator that replaces it,
   and the threshold that separates a valid tone from silence.
5. Model burst mode as a stored state machine and decide whether a poll is on
   time, late, or outside its transmit window.
6. Diagnose a cold-temperature HART failure in which the transmitter, wiring,
   and checksum are correct and the bit clock is not.

### The Problem

The B-14 skid is a custody-transfer measurement: the flow computer integrates
differential and static pressure from a HART transmitter, and the same pair of
wires carries the 4–20 mA signal and the digital configuration. The master polls
every second for the secondary variable and device status. At −20 °C polls
failed often enough that the watchdog froze the last good value and raised a
"communication lost" alarm, even though the analog output stayed in range.

The mechanism was a cascade, not a single defect. The receiver's ceramic
resonator had a temperature coefficient of about −0.3 percent per 10 °C near
the cold corner, so its 9600 sample/s clock fell to roughly 9456 sample/s. The
transmitter still sent 1200 bit/s, eight samples per bit at the nominal clock.
At the drifted clock the bit window held only 7.88 samples, and the error
accumulated without bound because the receiver had no per-bit
resynchronisation. The 2200 Hz band-pass had a finite Q; its centre moved with
temperature and its group delay rose at the lower edge. The slicer threshold
was fixed, so the attenuated space tone looked like a shorter mark. By the
sixth byte the sample point walked into the next bit, and the checksum rejected
the frame. The checksum was a detector, not a clock.

A second, quieter problem sat in the transmitter. Its modulator generated each
byte from a phase accumulator reset at every byte boundary. The waveform jumped
from the phase left by the last bit to zero. That step is a discontinuity, with
energy at every frequency, including the tone the receiver rejects. On the
bench the band-pass smoothed it; in the cold cabinet the group delay changed,
the smoothing no longer matched the bit window, and the false energy pushed the
slicer across its threshold. A phase-continuous modulator would have kept the
same symbol energy inside the window and left the filter with nothing to smear.

The maintenance response was sensible but incomplete. Replacing the
transmitter and modem card fixed nothing: both used the same resonator and
fixed threshold. The repair was to stop treating HART as an analog signal with
a digital afterthought: physical layer, frame parser, and burst scheduler are
one budget, computed before the first poll.

### The Solution

The chapter's answer makes the three budgets explicit. `HartLoopBudget` turns
supply voltage, transmitter minimum, and worst-case current into maximum loop
resistance and terminal margin. `Bell202Fsk` is a phase-continuous modulator
and a two-tone correlator whose phase step is an integer number of
ninety-sixths of a cycle at both sample rates. `HartModem` stores a
fixed-capacity frame, parses it in wire order, and returns an `Expected` naming
the rejecting stage. `HartBurstMode` keeps publisher state in an enum and
compares the current time with a stored due time, so a late poll is a timeout,
not a shifted schedule.

The invariant is not "the checksum matches". A frame can have a valid checksum
yet be useless if the loop is outside its compliance range or the bit clock
sampled the wrong bit. The invariant is the conjunction: the loop leaves the
transmitter above its minimum terminal voltage at maximum current; the
modulator's phase is continuous across every boundary; the correlator's winning
tone exceeds the silence threshold inside the one-bit window; and the XOR over
delimiter through data equals the received checksum. Each failed conjunct
returns a different error, so the engineer knows which budget to reopen.

The mechanism that enforces phase continuity is an accumulator carried across
bits and bytes, never reset. It counts a cycle in 96 steps because 96 is
divisible by both 8 and 16 samples per bit, and both 2200 × 96 / 9600 and
2200 × 96 / 19200 are integers. The receiver evaluates both tones with a
quadrature reference at the exact frequency; squaring the components makes the
result independent of the starting phase.

Frame validity comes from a parser with a deliberate error order. It counts
preamble bytes first, because a short preamble means the receiver never had
carrier. It validates the delimiter next, which selects the address width and
frame type. It fixes the address width and checks wire length before reading
data, so a truncated frame is a length error, not a checksum error. Only then
does it compute the XOR. The order is the diagnostic ladder: preamble,
delimiter, length, checksum.

Schedule validity comes from a four-state machine. `idle` precedes a master
arming burst mode; `waiting` holds the next due time; `transmitting` holds the
frame end time; `complete` is terminal until a new command re-arms the
publisher. A step that finds the publisher `waiting` after the window closes
skips to the next period and returns `timeout`; a step in `transmitting` at
frame end records the frame and either advances the due time or, after the last
repetition, moves to `complete`. Neither path sends a stale frame or silently
shifts the schedule by a period.

### Theoretical Foundations

HART is a hybrid physical layer. The 4–20 mA current loop is a DC measurement
channel: the transmitter is a current sink, the supply pushes current through
the sense resistor and cable, and the receiver measures the voltage across it.
The HART signal is a small AC current superimposed on that DC level, typically
1 mA peak-to-peak, which a 250 Ω sense resistor turns into about 250 mV. The
receiver AC-couples that voltage so the DC level does not move the slicer. The
transmitter's minimum terminal voltage keeps its electronics alive; below it
the current sink loses regulation and the signal disappears.

The loop arithmetic is a voltage budget, not a current budget. The supply must
cover the sense resistor, barrier, cable, and transmitter minimum at the
largest current the transmitter can draw. HART uses 4 mA for zero and 20 mA for
full scale but is designed for 22 mA, because it may signal over-range. The
250 Ω sense resistor is standard because 20 mA × 250 Ω = 5 V.

Bell 202 is an audio-frequency FSK standard that predates HART: 1200 bit/s, a
1200 Hz mark for logic 1, and a 2200 Hz space for logic 0. The mark is exactly
one cycle per bit; the space is 1.8333 cycles, deliberately not an integer, so
the tones are not harmonically related. A one-bit window therefore holds a
fractional number of space cycles, and a simple band-pass cannot settle in one
bit. A correlator that integrates the whole window from a known phase can still
measure space energy.

The HART character is eleven bits: one start bit, eight data bits
least-significant first, one odd-parity bit, one stop bit. The start edge aligns
the receiver's bit clock; odd parity catches a single-bit error before the
frame checksum. The frame is a preamble of 0xFF bytes, a delimiter, an address,
a command, a byte count, data, and a checksum. The preamble lets carrier detect
settle; HART requires five to twenty bytes, and the receiver here sends eight.

The delimiter is a bit field: bit 7 selects the address width, bits 6:5 count
expansion bytes, bits 4:3 select the physical layer, and bits 2:0 select the
frame type. Any other expansion count, physical layer, or frame type is
rejected at the delimiter.

The short address is one byte with two flags and a six-bit polling address.
HART 5 used four address bits and zero in bits 5:4, so a six-bit parser reads it
correctly; HART 6 and 7 allow 0 through 63. The long address is five bytes: the
same flags plus a 38-bit identifier split into manufacturer, device type, and
device ID. The parser treats the identifier as opaque and compares the whole
value.

Commands are grouped by conformance class. Universal commands (0–30, plus 38
and 48) are mandatory and carry measurement, tag, and identification.
Common-practice commands (32–126) cover calibration, alarms, and extra
variables. Device-specific commands (128–255) are defined by the family; 31 and
127 are reserved. Command 0 returns the device descriptor, telling a master
which classes and revision the device supports.

Burst mode is a publisher, not a new frame format. A master arms the device
with a command; the device then sends the same response every update period
until interrupted. The wire format is unchanged; only schedule ownership moves
to the field device, and the master must listen. The two-character
gap after a response is the turnaround time: 18.33 ms at 1200 bit/s. A master
that starts inside it collides with the next burst.

### Mathematical Derivation

The maximum total loop resistance is the voltage left for the loop divided by
the current:

$$
R_{\text{loop,max}} = \frac{V_{\text{supply}} - V_{\text{tx,min}}}{I_{\max}}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(R_{\text{loop,max}}\) | maximum total loop resistance | Ω |
| \(V_{\text{supply}}\) | loop supply voltage | V |
| \(V_{\text{tx,min}}\) | transmitter minimum terminal voltage | V |
| \(I_{\max}\) | worst-case loop current | A |

With 24 V, 12 V, and 22 mA the maximum is 545.45 Ω; the code works in
milliohms and microamperes, giving 545,454 mΩ. The terminal margin is the
supply minus the resistive drop minus the transmitter minimum:

$$
V_{\text{margin}} = V_{\text{supply}} - I_{\max} R_{\text{loop}} - V_{\text{tx,min}}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(V_{\text{margin}}\) | voltage above the transmitter minimum | V |
| \(R_{\text{loop}}\) | actual loop resistance | Ω |
| \(I_{\max}\) | worst-case loop current | A |

At 250 Ω and 22 mA the drop is 5.5 V, the terminal voltage is 18.5 V, and the
margin is 6.5 V. Adding a 50 Ω barrier and 800 m of 0.16 Ω/m cable (both
conductors) gives 428 Ω and a 2.58 V margin, so a loop that passes on the bench
can fail once barrier and cable are included.

The bit period follows:

$$
T_b = \frac{1}{f_{\text{baud}}} = \frac{1}{1200} = 833.333\ \mu s
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_b\) | bit period | s |
| \(f_{\text{baud}}\) | HART bit rate | bit/s |

The tone cycles in one bit are:

$$
N_{\text{mark}} = f_{\text{mark}} T_b = 1,\qquad
N_{\text{space}} = f_{\text{space}} T_b = \frac{2200}{1200} = 1.8333
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(N_{\text{mark}}\) | mark cycles per bit | cycle |
| \(N_{\text{space}}\) | space cycles per bit | cycle |
| \(f_{\text{mark}}\) | mark frequency, 1200 Hz | Hz |
| \(f_{\text{space}}\) | space frequency, 2200 Hz | Hz |

The sample rate and phase steps are:

$$
f_s = N_{\text{spl}} f_{\text{baud}},\qquad
\Delta\phi_{\text{mark}} = \frac{96 f_{\text{mark}}}{f_s},\qquad
\Delta\phi_{\text{space}} = \frac{96 f_{\text{space}}}{f_s}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(f_s\) | sample rate | sample/s |
| \(N_{\text{spl}}\) | samples per bit, 8 or 16 | sample/bit |
| \(\Delta\phi_{\text{mark}}\) | mark phase advance per sample | step (1/96 cycle) |
| \(\Delta\phi_{\text{space}}\) | space phase advance per sample | step (1/96 cycle) |

At eight samples per bit the mark advances 12 steps per sample and the space
22; at sixteen the mark advances 6 and the space 11. The accumulator update is:

$$
\phi[n+1] = \left(\phi[n] + \Delta\phi_{\text{bit}}\right) \bmod 96
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\phi[n]\) | phase at sample \(n\) | step (1/96 cycle) |
| \(\Delta\phi_{\text{bit}}\) | mark or space phase advance | step/sample |
| \(n\) | sample index within the frame | sample |

The modulo is exact because the accumulator is an integer from 0 to 95. A
byte-boundary reset would start the next sample from zero; the host test pins
the opposite by encoding `00` then `FF` and checking that the first mark sample
is low at phase 64/96, not high at phase 0.

A character is eleven bits:

$$
t_{\text{char}} = \frac{11}{f_{\text{baud}}} = 9.167\ \text{ms}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{\text{char}}\) | time for one 11-bit character | s |
| \(f_{\text{baud}}\) | HART bit rate | bit/s |

A frame with \(P\) preamble bytes, \(A\) address bytes, and \(D\) data bytes
contains \(P + A + D + 4\) characters: delimiter, command, byte count, and
checksum are fixed. Its wire time is:

$$
t_{\text{frame}} = (P + A + D + 4)\, t_{\text{char}}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{\text{frame}}\) | frame time on the wire | s |
| \(P\) | preamble byte count, 5 to 20 | byte |
| \(A\) | address bytes, 1 or 5 | byte |
| \(D\) | data byte count, 0 to 32 in this receiver | byte |
| \(t_{\text{char}}\) | character time | s |

The short frame in the test has \(P=8\), \(A=1\), and \(D=0\), so it is 13
characters and 119.17 ms. The long response has \(P=8\), \(A=5\), and \(D=2\),
so it is 19 characters and 174.17 ms.

The frame checksum is the XOR of every byte from the delimiter through the last
data byte, compared with the received checksum byte:

$$
\sigma = \bigoplus_{i=0}^{N-1} b_i,\qquad b_N = \sigma
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\sigma\) | XOR checksum | 1 |
| \(b_i\) | byte \(i\), delimiter through data | 1 |
| \(N\) | number of bytes from delimiter through data | byte |
| \(b_N\) | transmitted checksum byte | 1 |

For the short request `02 03 00 00`, the running XOR is `02`, `01`, `01`,
`01`, so the checksum is `01`. For the long response
`86 81 23 45 67 89 01 02 11 22`, it is `86`, `07`, `24`, `61`, `06`, `8F`,
`8E`, `8C`, `9D`, `BF`. The preamble is excluded, so its length does not affect
the checksum. The XOR catches every single-byte error and odd number of bit
errors, but not cancelling byte pairs or transposition; odd parity and short
frames cover the gap.

The Goertzel algorithm evaluates one DFT bin with a second-order recurrence
over a real input:

$$
S_n = x_n + 2\cos(\omega_k) S_{n-1} - S_{n-2}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(S_n\) | Goertzel state after sample \(n\) | 1 |
| \(x_n\) | input sample | 1 |
| \(\omega_k\) | angular frequency of bin \(k\), \(2\pi k/N\) | rad |
| \(N\) | window length | sample |

The squared magnitude after \(N\) samples is:

$$
|X(k)|^2 = S_N^2 + S_{N-1}^2 - 2\cos(\omega_k) S_N S_{N-1}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(|X(k)|^2\) | energy in bin \(k\) | 1 |
| \(S_N\) | final Goertzel state | 1 |
| \(S_{N-1}\) | previous Goertzel state | 1 |
| \(\omega_k\) | bin angular frequency | rad |

The bin width and index are:

$$
\Delta f = \frac{f_s}{N},\qquad k = \frac{N f}{f_s}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\Delta f\) | DFT bin width | Hz |
| \(f_s\) | sample rate | sample/s |
| \(N\) | window length | sample |
| \(k\) | bin index | 1 |
| \(f\) | tone frequency | Hz |

At \(f_s = 9600\) and \(N = 8\), the bin width is 1200 Hz; the 1200 Hz mark is
exactly bin 1. The 2200 Hz space is bin 1.8333, so a plain Goertzel at bin 2
measures leakage. Choosing \(N = 48\) moves the space to bin 11 and the mark to
bin 6, but 48 samples is six bit periods and averages across bits with
different values. Because 2200/1200 = 11/6 is in lowest terms, six bits is the
smallest common integer window. The chapter uses a quadrature correlator at the
exact tone frequencies: it integrates one bit while evaluating both tones at
their true frequencies.

The quadrature correlator forms in-phase and quadrature sums:

$$
I_f = \sum_{n=0}^{N-1} x_n \cos(\omega_f n),\qquad
Q_f = \sum_{n=0}^{N-1} x_n \sin(\omega_f n)
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(I_f\) | in-phase correlation for tone \(f\) | 1 |
| \(Q_f\) | quadrature correlation for tone \(f\) | 1 |
| \(x_n\) | sample, +1 or −1 | 1 |
| \(\omega_f\) | tone angular frequency | rad |
| \(N\) | samples in one bit | sample |

The energy of each tone is \(E_f = I_f^2 + Q_f^2\). The bit decision compares
the energies, and the silence gate requires the winner to exceed a fixed
threshold:

$$
E_{\text{mark}} = I_{\text{mark}}^2 + Q_{\text{mark}}^2,\qquad
E_{\text{space}} = I_{\text{space}}^2 + Q_{\text{space}}^2,\qquad
\hat{b} = [E_{\text{mark}} \ge E_{\text{space}}]
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(E_{\text{mark}}\) | mark tone energy | 1 |
| \(E_{\text{space}}\) | space tone energy | 1 |
| \(\hat{b}\) | decoded bit, 1 for mark | 1 |

The threshold is a quarter of full-scale correlation amplitude. A matched
square wave correlates to about \(2/\pi\), or 0.637 of full scale, so the
threshold sits about 8.1 dB below a valid symbol:

$$
E_{\text{threshold}} = (N \cdot 256)^2
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(E_{\text{threshold}}\) | silence gate on the winning energy | 1 |
| \(N\) | samples per bit | sample |
| \(256\) | quarter of the 1024 cosine scale | 1 |

A band-pass receiver with AGC amplifies noise until it fills the slicer. The correlator has no AGC and no feedback; if neither
tone reaches the gate, it returns `tone_invalid` instead of inventing a bit.
That is the difference between reporting a lost carrier and silently
manufacturing a checksum failure.

The burst schedule is a periodic deadline. The \(k\)-th transmission starts at
\(t_k\), occupies \(T_f\), and the next is due at \(t_k + T_u\):

$$
t_{k+1} = t_k + T_u,\qquad \text{late if } t > t_k + T_f
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_k\) | start of the \(k\)-th burst frame | s |
| \(T_u\) | burst update period | s |
| \(T_f\) | frame duration on the wire | s |
| \(t\) | current time | s |

The schedule requires \(T_f \le T_u\); a longer frame would overlap the next
one. A poll before \(t_k\) returns `waiting`; a poll from \(t_k\) through
\(t_k + T_f\) enters `transmitting`; a poll in `waiting` after the window
returns `timeout` and advances the due time instead of sending a stale frame. A
poll at exactly \(t_k + T_f\) is still accepted, hence the strict greater-than
in the late test.

A complete transaction adds request, gap, and response:

$$
t_{\text{cycle}} = t_{\text{req}} + t_{\text{gap}} + t_{\text{resp}}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{\text{cycle}}\) | master polling cycle | s |
| \(t_{\text{req}}\) | request frame time | s |
| \(t_{\text{gap}}\) | two-character turnaround gap | s |
| \(t_{\text{resp}}\) | response frame time | s |

With a 13-character request, an 18.33 ms gap, and a 19-character response, the
cycle is 311.7 ms. At a one-second burst period the pair occupies about 31
percent of the loop, leaving room for the analog measurement and a second
master on a multidrop loop. The carrier-detect timeout is a firmware constant,
not a wire constant: the example budget is 25 ms from the end of the request,
giving the slave the 18.33 ms gap plus 6.7 ms of preamble. A slave that misses
it is a `timeout`, and the master should retry rather than lengthen the gap.

### Pattern Recognition

| Cue in the problem | Mechanism it points at |
|:--|:--|
| A 4–20 mA loop carries a digital signal | AC current superposition and a DC voltage budget; compute the loop resistance before decoding |
| 1200 Hz mark and 2200 Hz space | Bell 202 FSK; one and 1.833 cycles per bit; use a one-bit correlator, not a narrow band-pass |
| A checksum failure that appears only when cold | Physical layer drift; the XOR is the detector, not the cause |
| A burst that repeats the same response | Publisher state machine; store due and end times, do not infer them from the last poll |
| A frame with a valid checksum but the wrong address | Parse order; delimiter fixes address width, length is checked before checksum |
| A received byte that alternates between two values | Bit-clock slip or phase discontinuity, not a data error |
| Goertzel mentioned in a HART receiver | Two-tone energy measurement; choose a window that resolves the bit, even if one tone is off-bin |
| A 38-bit unique identifier in five bytes | Long address; two flag bits plus an opaque FieldComm identity |

### Structured Diagrams

The frame timing below is for the short request used in the host test. The
sample point sits inside every bit window; the arrow shows the direction of
propagation from the master to the field device. The preamble is eight bytes,
the minimum is five, and the two-character gap after the checksum belongs to
the next transaction.

```text
master -> field device
        frame start
        |                                                        frame end
        v                                                        v
| FF | FF | FF | FF | FF | FF | FF | FF | 02 | 03 | 00 | 00 | 01 |
  preamble, 8 bytes                     delim addr cmd  cnt  cksum
  73.3 ms                               9.17 ms per character
  sample point inside each bit:  ▼        ▼    ▼    ▼    ▼    ▼
| start | b0 | b1 | b2 | b3 | b4 | b5 | b6 | b7 | parity | stop |
         ▼    ▼    ▼    ▼    ▼    ▼    ▼    ▼    ▼        ▼
```

The burst transaction timing uses the same characters but changes the owner of
the schedule. The field device sends the response; the master must leave the
two-character gap before it transmits again, and its carrier-detect timeout is
measured from the end of its request.

```text
master   | preamble | delimiter | address | command | count | data | checksum |
         |<------------------- 119.2 ms request --------------------------->|
                                                                     | 18.3 ms gap |
field                                                                    | preamble |
device                                                                   |<-- response 174.2 ms -->|
         t = 0                                                          t = 137.5 ms
```

The state machine stores every transition. The event is written before the
slash and the action after it; a step that is early returns the current state
without changing the schedule.

```text
idle
  | start() / state = waiting, due = now + T_u
  v
waiting
  | step(now >= due) and now <= due + T_f / state = transmitting,
  |                                            tx_end = due + T_f
  | step(now > due + T_f) / skip to next due, error = timeout
  v
transmitting
  | step(now >= tx_end) and sent < repetitions / state = waiting,
  |                                              due = due + T_u
  | step(now >= tx_end) and sent == repetitions / state = complete
  v
complete
```

The delimiter is the byte that selects the parser's address width and frame
type. The reset column is the value of a zero-initialised `HartFrame`, not a
hardware register reset; access is read/write because the same field is
transmitted and received.

| Bits | Field | Reset | Access | Description |
|:--|:--|:--|:--|:--|
| 7 | LA | 0 | R/W | 0 selects the one-byte polling address, 1 selects the five-byte unique address |
| 6:5 | EXP | 00 | R/W | expansion byte count; 00 for the asynchronous 4–20 mA physical layer |
| 4:3 | PHY | 00 | R/W | physical layer; 00 asynchronous, 01 synchronous |
| 2:0 | TYPE | 010 | R/W | 001 burst, 010 master request, 110 slave response |

The short address carries the two flags and the polling address. Bits 5:0 are
the six-bit HART 6/7 address; a HART 5 device leaves bits 5:4 at zero, so the
same parser reads both generations.

| Bits | Field | Reset | Access | Description |
|:--|:--|:--|:--|:--|
| 7 | PM | 0 | R/W | primary master flag |
| 6 | BM | 0 | R/W | burst mode flag |
| 5:0 | ADDR | 0 | R/W | polling address, 0 to 63 |

The five-byte unique address packs the 38-bit identifier under the same two
flags. Byte 0 carries the six-bit manufacturer ID, byte 1 the device type, and
bytes 2 through 4 the 24-bit device ID.

| Bits | Field | Reset | Access | Description |
|:--|:--|:--|:--|:--|
| Byte 0, bits 7:6 | PM, BM | 00 | R/W | primary master and burst flags |
| Byte 0, bits 5:0 | MFG | 0 | R/W | six-bit manufacturer ID |
| Byte 1 | DEV_TYPE | 0 | R/W | eight-bit device type |
| Bytes 2–4 | DEV_ID | 0 | R/W | 24-bit device ID |

### Implementation

`HartLoopBudget` holds the three voltages and currents as 32-bit integers and
returns `Expected` for the maximum resistance and the terminal margin. It
refuses a supply at or below the transmitter minimum, a zero current, and a
loop drop that exceeds the supply, because each makes the division or the
subtraction meaningless. `HartFrame` is a fixed-capacity
aggregate: preamble count, delimiter, address, command, byte count, checksum,
two flags, and a 32-byte data array. `HartModem` is stateless; `parse`,
`encode`, and `checksum` are static helpers.

The header is the source of truth for the chapter. `HartModem::parse` strips
the preamble, selects the one- or five-byte address from the delimiter, and
checks the XOR checksum over the bytes from the delimiter onward. A short
preamble, a reserved delimiter, a byte count beyond 32, and a length that does
not match the wire are distinct rejections.

```cpp
@@EXCERPT:code/include/fieldbus/ch25_hart.hpp:222:299@@
```

`Bell202Fsk` is a template on samples per bit. The phase accumulator is a `u32`
from 0 to 95. `encode` walks the bytes, emits the least significant bit first,
and selects the mark or space step for each bit; it never resets the
accumulator at a byte boundary. The sample is +1 while the phase is below 48
and −1 otherwise, a square wave with the same zero crossings as the sine
reference. `decode` walks the same bit windows, correlates each sample against
the quarter-wave cosine table and a quadrature sine derived from it, and
compares the energies; a bit whose two energies are both below the floor is
`tone_invalid` rather than a coin flip. The caller owns bit timing; the decoder
does not search for the start edge.

```cpp
@@EXCERPT:code/include/fieldbus/ch25_hart.hpp:415:484@@
```

`HartBurstMode` stores the update period, frame duration, repetition count,
next due time, transmit end time, last observed time, sent count, and state.
`step` is the only function with a switch. A backward time step is a `timeout`,
not a negative delay; a poll before the due time returns `waiting`; a poll
inside the transmit window returns `transmitting`; a poll in `waiting` after
the window returns `timeout` and skips to the next period. A poll in
`transmitting` at or after the frame end records the completed frame and either
advances the schedule or enters `complete` after the last repetition.

```cpp
@@EXCERPT:code/include/fieldbus/ch25_hart.hpp:551:595@@
```

The test excerpt pins the burst boundary at exactly one period and one
microsecond later, then the missed-window case: a poll at 1.2 s is `timeout`,
the state stays `waiting`, and the next due time has already advanced to 2.0 s
so the frame is skipped rather than squeezed in late.

```cpp
@@EXCERPT:code/tests/test_ch25.cpp:353:398@@
```

**Footprint.** `HartFrame` is 56 bytes: a 32-byte data array, an eight-byte
address, five one-byte fields, two flag bytes, and nine bytes of padding
inserted to align the address and the structure.
`Expected<HartFrame, FieldbusError>` is 64 bytes, so a parse result fits in a
Cortex-M4 stack frame. `HartLoopBudget` is 12 bytes and `HartBurstMode` is 40
bytes. The cosine table is 25 16-bit constants, 50 bytes of read-only data.
There is no static mutable storage, no heap, and no global object; the only
state is in the caller's frame or burst object.

**Cost.** `checksum`, `encode`, and `parse` touch each frame byte once.
`decode` touches each sample once and runs a fixed \(2 \times 8\) or
\(2 \times 16\) multiply-accumulate loop per bit. `HartBurstMode::step`
performs a fixed sequence for an on-time poll; a poll that has missed periods
walks the skipped periods in the timeout branch, so the work grows with the
number of missed periods. That walk is deliberately not clamped, because
collapsing a long outage into one period would hide the loss.

**MISRA C++:2023 rationale.** Every narrowing conversion is an explicit
`static_cast`: address bytes are masked before shifting, correlator sums are
widened to `i64` before squaring, and the phase step is computed in `u32`.
There is no pointer arithmetic beyond `std::span` indexing, no
`reinterpret_cast`, no dynamic allocation, no exception, no RTTI, and no
virtual dispatch. The constants 96, 1024, 25, 256, and 48 are named by the
phase and cosine comments; a production driver should lift the board-specific
sample rate into its own configuration header. The functions return `Expected`
and are `[[nodiscard]]`, so a caller that ignores a rejected frame gets a
warning instead of a zeroed structure.

### Lab 1 — Guided: Close the loop and bit-time budgets

Use a 24 V supply, a 12 V transmitter minimum, a 22 mA worst-case current, a
250 Ω sense resistor, a 50 Ω barrier, and 800 m of cable with 0.08 Ω per
conductor. Compute the maximum loop resistance, the actual loop resistance, the
terminal voltage, and the margin. Confirm that the loop passes with 2.58 V to
spare. Then compute the bit period, the mark and space cycles per bit, the
sample rate at eight samples per bit, and the phase steps in ninety-sixths.
Encode the two bytes `00 FF` with `Bell202Fsk<8>::encode` and check that sample
64 is low, sample 65 is low, and sample 67 is high. Explain why a modulator
that reset phase at the byte boundary would make sample 64 high and would fail
the test.

### Lab 2 — Independent: Qualify the cold corner

Model the receiver clock as 1.5 percent low: 9600 sample/s becomes 9456
sample/s, so a nominal eight-sample bit contains 7.88 samples. Compute the
timing error accumulated over a 13-character frame and over a 19-character
frame. At what character does the error exceed one sample, and at what character
does it exceed one bit? Then compute the phase-step error when the transmitter
still uses 9600 and the receiver uses 9456: the mark step should be 12 but the
receiver's integer accumulator can only use 11.82, so it truncates to 11.
Quantify the phase error after one byte and after eight bytes. Write a host
test that resamples a known waveform at the drifted rate and shows that
`HartModem::parse` rejects the resulting bytes with `bad_checksum`. Propose a
fix that uses the start bit of every character to reset the bit clock, and
explain why that fix is better than a wider band-pass filter.

### Lab 3 — Challenge: Replay a late burst poll

Instantiate `HartBurstMode` with a 1,000,000 µs update period, a 100,000 µs
frame duration, and three repetitions. Start at time zero and step at 999,999,
1,000,000, 1,000,001, 1,100,000, 2,000,000, 2,100,000, 3,000,000, and
3,100,000 µs. Record the state, the due time, and the sent count after every
call. Then start a fresh publisher and call `step(1,200,000)` before the first
frame has ever started: show that the result is `timeout`, that the due time
moves to 2,000,000, and that no frame is sent. Finally, call a fresh publisher
at exactly `1,100,000` without an intermediate step at `1,000,000`: explain why
the state is `transmitting`, not `complete`, and add a host check that pins the
one-microsecond difference between the valid boundary and the late timeout.

### Common Pitfalls

::: {.pitfall title="The loop is treated as a free communication channel"}
A transmitter that draws 22 mA through a 250 Ω sense resistor, a 50 Ω barrier,
and 800 m of cable needs 9.42 V of drop, leaving 14.58 V at the terminals. Add
a 12 V minimum and the margin is only 2.58 V. A 24 V supply that looks healthy
on the bench can fall below the transmitter's compliance limit in the field.
Fix: compute \(R_{\text{loop,max}}\) and the terminal margin before the modem,
and include the barrier and both cable conductors.
:::

::: {.pitfall title="The phase accumulator is reset at a byte boundary"}
Resetting phase at every byte makes the first sample of the next byte start at
zero regardless of the phase left by the previous bit. The step is a broadband
impulse that leaks into the other tone, and a band-pass receiver hears it as a
false symbol. Fix: carry the integer phase across bits and bytes, and pin the
transition in a host test with `00 FF` and the expected low samples at the
boundary.
:::

::: {.pitfall title="The checksum is checked before the address and length"}
A frame with a bad byte count can also have a bad checksum. If the parser
computes the XOR first, it reports `bad_checksum` and hides the length error,
so the engineer spends the afternoon on the modem instead of the frame. Fix:
parse in the order preamble, delimiter, address width, length, checksum, and
return the first failing stage. The test pins `bad_length` for a truncated
frame and `bad_checksum` for a flipped checksum byte.
:::

::: {.pitfall title="A band-pass filter is assumed to be temperature-independent"}
A high-Q band-pass has a group delay that changes with temperature and with
component tolerance. A fixed slicer threshold then samples a delayed,
attenuated tone, and the bit clock walks into the next bit. Fix: use a
phase-continuous correlator with a silence gate, recover the bit clock from the
start edge of every character, and qualify the receiver at the cold corner
rather than at room temperature.
:::

### Chapter Summary

HART shares a 4–20 mA loop with a Bell 202 FSK signal. The loop must satisfy a
DC voltage budget at the worst-case current; the modulator must carry phase
continuously so the two tones stay separable; the receiver must measure both
tones inside one bit window; and the frame parser must validate preamble,
delimiter, address width, length, and checksum in that order. The chapter makes
each budget a type: `HartLoopBudget` for the loop, `Bell202Fsk` for the phase
and the correlator, `HartModem` for the frame, and `HartBurstMode` for the
publisher.
The cold-start failure at B-14 was not a transmitter fault and not a checksum
fault. It was a bit-clock and filter-drift fault that the checksum could only
report after the physical layer had already lost the frame. The fix is to
compute the budgets, keep the phase continuous, gate the correlator on energy,
and resynchronise the bit clock at every character.

### Exercises

#### Exercise 1 — Loop budget with a barrier and cable

A HART loop has a 24.0 V supply, a transmitter that needs at least 12.0 V at
its terminals, and a worst-case current of 22.0 mA. The sense resistor is
250 Ω, the barrier is 50 Ω, and the cable is 800 m of 0.08 Ω per conductor.
Compute the maximum total loop resistance, the actual loop resistance, the
terminal voltage, and the margin. Then find the maximum cable length that
still leaves 1.0 V of margin. State the rounding rule for the milliohm result.

#### Exercise 2 — Bell 202 phase arithmetic and integer bins

Derive the mark and space phase steps in ninety-sixths of a cycle for eight
and sixteen samples per bit. For the byte `00` followed by `FF`, compute the
phase at every sample around the boundary and show why the first mark sample is
low. Then prove that the smallest window that puts both 1200 Hz and 2200 Hz on
integer DFT bins is six bit periods, and explain why that window cannot be used
for bit decisions.

#### Exercise 3 — Parse a long frame and order the errors

The wire bytes are `FF FF FF FF FF 86 81 23 45 67 89 01 02 11 22 BF`. Identify
the preamble count, delimiter, address width, flags, command, byte count, data,
and checksum. Recompute the XOR by hand. Then consider two corruptions: the
byte count is changed from `02` to `03`, and the checksum is changed from `BF`
to `BE`. For each, state which error the parser must return and why the order
of the checks matters. Finally, classify command 38 and command 200.

#### Exercise 4 — Correlator threshold and bit decision

At eight samples per bit the correlator produces
\(I_{\text{mark}} = 5200\), \(Q_{\text{mark}} = 300\),
\(I_{\text{space}} = 1800\), and \(Q_{\text{space}} = 900\). Compute both
energies, compare the winner with \((8 \cdot 256)^2\), and decide the bit.
Repeat for \(I_{\text{mark}} = 1000\), \(Q_{\text{mark}} = 1000\),
\(I_{\text{space}} = 900\), and \(Q_{\text{space}} = 900\). Compute the decibel
margin between a matched square wave at \(0.637 N \cdot 1024\) and the
threshold at \(0.25 N \cdot 1024\), and explain why a band-pass receiver with
AGC would behave differently on the second case.

#### Exercise 5 — Burst boundary and a C++20 regression test

A publisher is configured with a 1,000,000 µs update period, a 100,000 µs
frame duration, and three repetitions. Trace the state, due time, and sent
count for calls at 999,999, 1,000,000, 1,000,001, 1,100,000, 2,000,000,
2,100,000, 3,000,000, and 3,100,000 µs. Then start a fresh publisher and call
`step(1,200,000)` directly. Explain the result and the new due time. Finally,
write the additional `CHECK` lines that pin the difference between a call at
exactly 1,100,000 µs and a call at 1,100,001 µs when the publisher was still in
`waiting`.

### Connections

Chapter 22's UART framing supplies the start, data, parity, and stop bits that
this chapter's HART character assumes; the odd-parity check is the first line
of defense before the frame XOR. Chapter 5's timer produces the sample clock
and the microsecond timebase that `Bell202Fsk` and `HartBurstMode` consume.
Chapter 23's PROFIBUS PA shares the process-industry ambition of a digital
signal on a field loop, but uses a different physical layer and a token bus;
the contrast is useful when a plant is choosing between a 4–20 mA overlay and
a dedicated fieldbus. Chapter 24's DeviceNet shows the other extreme: a
controller-area-network frame with a CAN identifier and a MAC ID claim, where
the arbitration is in the silicon rather than in a master's poll. Chapter 26's
BACnet MS/TP returns to a token-passing RS-485 bus; Chapter 27's ISOBUS carries
the same ideas into agricultural machinery. Chapter 37's protocol gateway is
where a HART loop most often meets an Ethernet historian, and the gateway must
preserve the physical-layer error distinctions that this chapter returns.
Appendix C holds the worked solutions; Appendix A's Cortex-M register map is
what the timer and UART configuration in a real HART receiver is built on.