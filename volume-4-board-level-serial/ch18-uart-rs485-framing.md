## UART, RS-485 Framing

::: {.chaptermeta}
Chapter 18 of 37 · Volume IV · test_ch18
:::

At 14:20 on 12 August, the filler on Line 3 stopped indexing. The gateway had
polled slave 4 for its batch count, rejected the response, retried three times,
and raised a communication timeout. The maintenance log recorded a Modbus CRC
error; a replacement cable failed the same way. The oscilloscope told a
different story: the slave's stop bit arrived early, the master sampled it late,
and the third byte of every response was read as `0x25` where the slave had sent
`0xA5`. The UART reported no parity or framing error: it had sampled the wire at
an instant the configuration called legal.

::: {.designcard title="The sampling budget"}
A baud-rate tuple is valid only when the worst-case relative rate difference
between the two nodes -- both oscillators and both prescalers, at opposite
corners -- is smaller than the phase margin from the sample point to the nearer
bit edge, spread over the bits from the start edge to the last sample. The
turnaround budget, stop-bit check, and COBS frame rule are separate gates;
passing one does not excuse another.
:::

### Learning Objectives

- Derive the fractional prescaler and the sample tick from the kernel clock,
  the baud rate, and the oversampling ratio, and read a `BRR` value as
  sixteenths of a prescaler.
- Compute the phase budget of a frame from its bit count, its sample point, and
  the relative rate difference between the two nodes.
- Compose two oscillators and two prescaler errors into one end-to-end number,
  and reject the tuple with the error code that names the failing gate.
- Budget the RS-485 driver-enable and receiver-enable times, and explain why a
  late enable truncates the first character rather than merely delaying it.
- Implement and verify a receive framing machine and a COBS codec with fixed
  capacity, no allocation, and no silent acceptance of a malformed frame.
- Diagnose a warm-cabinet byte corruption from the numbers on the wire instead
  of replacing the cable that carries them.

### The Problem

#### A warm afternoon on the filler line

The link ran Modbus RTU at 115.2 kbit/s over 24 m of shielded twisted pair. Both
ends used an internal RC rated at plus or minus two percent, but the gateway sat
in a cool enclosure and the slave beside a 180 W drive. On a cold morning both
were near nominal; by mid-afternoon the slave had moved to the warm corner and
the gateway had stayed cool. The temperature difference was the largest error
term.

The failure was data-dependent, which is why it looked random. The slave sent
`0xA5` as the third byte of the response. The master received `0x25`. The byte
lost its most significant bit, the parity check passed, and the stop bit was
high. The CRC-16 rejected the frame, so the master retried; the slave re-sent
the same byte; the master misread it again; after three retries the poll
expired. No register in either UART recorded a fault, because from the
peripheral's point of view no fault had occurred. The line was not losing bits.
It was sampling them in the wrong place, and the wrong place happened to produce
a valid parity bit. The cable replacement changed the rise time and common-mode
noise, but not the relative rate of the two clocks. The defect was a number
nobody had written down: the end-to-end rate difference at the two temperature
corners, and the phase margin the sample point could afford.

#### The mechanism: a sample point that walks

An asynchronous receiver has no clock wire. It detects the start edge, waits a
fixed number of ticks, and samples each bit at the same offset. If the sender's
bit time is shorter, each sample lands later inside its bit. After ten or eleven
bits the last sample crosses into the next bit: if that is parity, it is stored
as data; if it is stop, the stop level is stored as parity. The byte changes and
parity can still pass.

The arithmetic is unforgiving. A frame with a start bit, eight data bits, parity,
and a stop bit has eleven bit times. A sample at 9/16 of the bit has 7/16 of a
bit to the right edge; divide that by the 10.562 bit times to the last sample
and the budget is 41,420 ppm. The two RC oscillators alone consume 40,000 ppm at
opposite corners. The slave's 8 MHz clock cannot divide 115.2 kbit/s exactly:
the nearest prescaler is 69, which produces 115,942 bit/s, another 6,441 ppm
fast. The gateway's 16 MHz rounds to 139, producing 115,107 bit/s, 799 ppm slow.
The compounded difference is 48,358 ppm, over the budget by 6,938 ppm.

The first byte survived because its pattern placed no transition at the critical
sample; the third did. The rule is not "the third byte is always bad" but "the
first byte whose D7 and parity differ changes." Data dependence is the signature
of a sampling-margin failure, and it is why a scope trigger on the byte value
never catches it.

#### Why the bench did not show it

The bench ran at room temperature with a short cable and a 16 MHz crystal at
both ends. At 16 MHz and 8N1 the prescaler is 139, the local error 799 ppm, and
two 30 ppm crystals add 60 ppm: about 1,660 ppm against a 52,631 ppm budget. The
bench proved the logic, not the clock.

A second bench habit hid the failure: the test sent `0x55` and `0xAA`, whose
alternating bits raise a parity error as soon as the sample slips, so the
receiver flagged the fault instead of silently changing the byte. The production
response contained `0xA5`, whose D7 and parity pair turns a one-bit slip into a
valid-looking byte. The pattern exercised the wire, not the arithmetic.

### The Solution

The solution is to make the sampling budget explicit and to reject any tuple
that does not fit it, before the UART is enabled. The budget has three gates,
checked in this order:

1. **Arithmetic.** The prescaler must be an integer in the register's range,
   and the rate it produces must be the requested rate to within the
   prescaler's resolution. A truncated prescaler is a different rate, and the
   error is systematic, not random.
2. **Phase.** At least one oversampling tick must fall inside the allowed
   sample-point window, and the chosen tick must leave enough distance to the
   nearer bit edge for the whole frame.
3. **Rate.** The end-to-end relative difference between the two nodes, at their
   opposite corners, must be smaller than the phase budget. This is the gate
   that the field link failed, and it is the gate that a per-node "two percent"
   datasheet number does not answer.

The gates return `invalid_baud`, `invalid_frame`, and `clock_drift`: a rate that
cannot be produced, a window with no legal tick, and a tuple that is exact but
temporally outside budget. `clock_drift` says the clock or frame format must
change, not the prescaler.

For the field link the repair is a clock, not a cable. A 14.7456 MHz gateway
clock gives a prescaler of 128 exactly and leaves the slave's 2.66 percent as the
whole error: 26,570 ppm, inside 41,420 with 14,850 to spare. A 7.3728 MHz slave
clock gives a prescaler of 64 exactly and 21,226 ppm; either single crystal fixes
the link, and both reduce it to 60 ppm.

The wire-level half is separate: enable the driver before the first start edge,
release it after the last stop bit clears the shifter, enable the receiver before
the response, sample the stop bit high, and frame binary payloads so a lost
delimiter cannot merge two messages. Each gate has a test that fails when it is
removed.

### Theoretical Foundations

#### An asynchronous link has no clock wire

A UART frame is a start bit, five to nine data bits, an optional parity bit, and
one or two stop bits; the line idles high. The start bit pulls it low for one
bit time, and the receiver aligns its tick counter on that falling edge. There
is no shared clock, so the two bit times are independent. The start edge
re-aligns the receiver at every character, which bounds the accumulated error to
one character: a long Modbus response survives a slow clock because every
character restarts the phase.

The start edge is also quantised. A 16x receiver detects it at the first low
tick, up to one tick (62.5 permille) late, and that offset adds to every sample
in the character. A receiver at tick 9 is really sampling between tick 9 and
tick 10.

#### The oversampler and the vote

A 16x oversampler produces sixteen ticks per bit. The classic receiver votes
ticks 8, 9, and 10 and takes a majority, which rejects a single noise spike
without moving the effective point at tick 9, or 56.25 percent. The right edge
is 43.75 percent away and the left edge 56.25 percent, so the usable margin is
43.75 percent, not 50. Tick 8 is symmetric and better when the oscillator
dominates; tick 10 leaves only 37.5 percent.

The oversampling ratio sets the phase resolution. At 16x the nearest tick to a
target is within 1/32 of a bit, or 31.25 permille; at 8x it is 62.5 permille and
at 4x it is 125. A coarse grid can leave a target window with no legal tick,
which is why the solver checks the window before the rate.

#### The fractional prescaler is a rate error

The prescaler stores the divider in sixteenths: high bits integer, low four
fraction. The peripheral divides the kernel clock by that value and by the
oversampling ratio. Rounding leaves a systematic rate error with a sign: at
16 MHz the exact divider is 138.888, the register holds 139, and the node runs
799 ppm slow; at 8 MHz the exact 69.444 rounds to 69 and the node runs 6,441 ppm
fast. The smaller the clock relative to the rate, the larger the rounding error.

#### The differential pair and the fail-safe bias

RS-485 replaces the single-ended signal with a differential pair, A and B. The
receiver compares them and ignores common-mode voltage within its range, and the
pair is terminated with 120 ohms at both physical ends to absorb reflections. A
half-duplex segment shares one pair: DE enables the driver, RE the receiver.

When no driver is active, the pair is undriven, and a receiver without bias
amplifies noise into random start bits. A pull-up on A and a pull-down on B hold
the idle differential above the 200 mV threshold -- strong enough to overcome
the termination and every node's leakage, weak enough for an active driver to
override. The reference cell's 390 ohm pair against 120 ohm termination produces
236 mV. Bias belongs at one point; two networks load the driver.

#### The half-duplex turnaround

The enable is not a software flag the transceiver observes instantly. The output
stage must charge and settle before the first start bit leaves the connector. If
DE is asserted at the same instant as the first write, the start bit is short,
the far receiver may reject it as noise, and the character is lost. If RE is
asserted after the start edge, the receiver misses the edge and cannot align.

The budget is measured in bit times. A 1.5 µs enable at 115.2 kbit/s (an 8.68 µs
bit) needs one whole bit of preamble, and a 150 ns enable still needs one bit
unless a timer can place the edge with sub-bit resolution. Round each enable up
to a whole bit and add a guard for the disable time, the line settling, and the
cable delay; 24 m at 5 ns/m is 120 ns.

Release DE after the stop bit has cleared the shift register, not after the last
byte is written. The transmit-complete flag rises when the stop bit leaves the
shifter; releasing on transmit-empty truncates the stop bit and the far receiver
reports a framing error.

#### Length-delimited framing

A UART delivers bytes, not frames, so a binary protocol needs a rule for where a
frame starts and ends. SLIP uses an END byte (`0xC0`) with an escape; COBS
removes every zero and replaces it with a code byte carrying the distance to the
next zero. The encoded frame contains no zero, so a zero can be the delimiter
and the receiver can resynchronise without knowing where the previous frame
started.

A block of up to 254 non-zero bytes needs one code byte, so a 256-byte payload
grows to 258. A payload ending exactly on a 254-byte boundary grows no empty
trailing block: `0xFF` means 254 data bytes and no implicit zero, and the next
byte is the next code. A decoder that appends a zero after every `0xFF` block
desynchronises on the next frame.

Neither codec detects a lost byte by itself. A missing data byte makes the
following run too long and is rejected, but a missing code byte can yield a
shorter valid frame. The frame therefore needs a length field or a CRC above the
codec: the codec finds the delimiter, the CRC proves the payload.

### Mathematical Derivation

#### The prescaler and the rate it really produces

The prescaler register holds the divider in sixteenths. Let \(P\) be that
integer, \(N_{\text{OS}}\) the oversampling ratio, and \(f_{\text{ck}}\) the
kernel clock. The bit rate is the kernel clock divided by the fractional
prescaler and by the oversampling ratio:

$$
f_{\text{baud}} = \frac{16\,f_{\text{ck}}}{P\,N_{\text{OS}}},
\qquad
P = \operatorname{round}\!\left(\frac{16\,f_{\text{ck}}}{f_{\text{baud}}\,N_{\text{OS}}}\right).
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(P\) | fractional prescaler, sixteen times the functional divider | 1/16 |
| \(f_{\text{ck}}\) | kernel clock | Hz |
| \(f_{\text{baud}}\) | requested bit rate | bit/s |
| \(N_{\text{OS}}\) | oversampling ratio | ticks/bit |
| 16 | fractional scale of the register | 1 |

At 16 MHz, 115.2 kbit/s, and 16x, the exact value is 138.888 and the register
holds 139. The rate the tuple really produces is:

$$
f_{\text{actual}} = \left\lfloor \frac{16\,f_{\text{ck}}}{P\,N_{\text{OS}}} \right\rfloor
= \left\lfloor \frac{16 \cdot 16{,}000{,}000}{139 \cdot 16} \right\rfloor
= 115{,}107\ \text{bit/s}.
$$

The systematic error is the absolute difference from the requested rate,
divided by the requested rate:

$$
\varepsilon_{\text{p}} = \frac{|f_{\text{actual}} - f_{\text{baud}}|}{f_{\text{baud}}}
= \frac{115{,}200 - 115{,}107}{115{,}200}
= 799\ \text{ppm}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(f_{\text{actual}}\) | bit rate produced by the rounded divider | bit/s |
| \(\varepsilon_{\text{p}}\) | systematic prescaler error | ppm |
| 139 | register value for 16 MHz, 115.2 kbit/s, 16x | 1/16 |
| 115,107 | actual rate, floored to bit/s | bit/s |

The sign matters: the 16 MHz node is 799 ppm slow and the 8 MHz node is
6,441 ppm fast. The composition must use signed errors, or it understates the
worst case when the fast and slow nodes sit at opposite ends of the link.

#### The sample point and the tick grid

The receiver chooses a tick \(k\) inside the bit and samples the data there.
The sample point as a fraction of the bit is \(s = k/N_{\text{OS}}\). The tick
is chosen to be as close as possible to a target \(s_{\text{target}}\), subject
to the allowed window:

$$
s = \frac{k}{N_{\text{OS}}},
\qquad
k = \operatorname*{arg\,min}_{1 \le j < N_{\text{OS}}}
\left| \frac{j}{N_{\text{OS}}} - s_{\text{target}} \right|.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(k\) | sample tick inside the bit | tick |
| \(N_{\text{OS}}\) | ticks per bit | tick |
| \(s\) | sample point as a fraction of the bit | 1 |
| \(s_{\text{target}}\) | requested sample point | 1 |

#### The phase budget of a frame

Let the sender's bit time be \(T\) and the receiver's bit time be
\(T(1+\delta)\), where \(\delta\) is the receiver's rate relative to the
sender's. The receiver's sample for bit \(j\) occurs at \((j+s)T(1+\delta)\)
after the start edge. The sender's bit occupies \([jT,(j+1)T]\). The sample
crosses the right edge when:

$$
(j+s)(1+\delta) = j+1.
$$

Solving for the last data-bearing sample, \(j = B-1\), gives the positive
limit:

$$
\delta_{+} = \frac{1-s}{B-1+s}.
$$

The left edge gives the negative limit \(\delta_{-} = -s/(B-1+s)\). The usable
magnitude is the smaller of the two distances to an edge, divided by the number
of bit times from the start edge to the last sample:

$$
\delta_{\max} = \frac{\min(s,\,1-s)}{(B-1)+s}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\delta\) | relative rate difference, receiver minus sender | 1 |
| \(s\) | sample point as a fraction of the bit | 1 |
| \(B\) | bit times in one character, including start, parity, and stop | bit |
| \(B-1+s\) | bit times from the start edge to the last sample | bit |

For a Modbus 8E1 character, \(B = 11\). At \(s = 9/16\), the margin is:

$$
\delta_{\max} = \frac{7/16}{10 + 9/16}
= \frac{7}{169}
= 41{,}420\ \text{ppm}.
$$

At \(s = 8/16\) the margin is \(8/168 = 47{,}619\) ppm, and at \(s = 10/16\) it
is \(6/170 = 35{,}294\) ppm. The 9/16 vote point costs 6,199 ppm against the
symmetric point, and the later point costs 6,126 ppm more.

| Frame | \(B\) | \(s\) | \(\delta_{\max}\) | Comment |
|:--|--:|--:|--:|:--|
| 8N1 | 10 | 8/16 | 52,631 ppm | symmetric, best case |
| 8N1 | 10 | 9/16 | 45,751 ppm | 3-sample vote |
| 8E1 | 11 | 8/16 | 47,619 ppm | parity costs 5,012 ppm |
| 8E1 | 11 | 9/16 | 41,420 ppm | field receiver |
| 8E1 | 11 | 10/16 | 35,294 ppm | late vote |

The table shows the cost of parity: the bit adds one bit time and moves the
last sample farther from the start edge, so 8E1 at a given sample point is
9.5 percent tighter than 8N1. The protection bit consumes the margin it was
meant to protect.

#### Composing two nodes

Each node's actual rate differs from the nominal by its oscillator deviation
\(\varepsilon\) and its prescaler error \(\delta_{\text{p}}\). The relative
difference between the sender and the receiver is the ratio of their actual
rates:

$$
\delta_{\text{total}} =
\frac{(1+\varepsilon_{\text{s}})(1+\delta_{\text{ps}})}
     {(1+\varepsilon_{\text{r}})(1+\delta_{\text{pr}})} - 1.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\varepsilon_{\text{s}},\ \varepsilon_{\text{r}}\) | sender and receiver oscillator deviations | 1 |
| \(\delta_{\text{ps}},\ \delta_{\text{pr}}\) | sender and receiver prescaler errors | 1 |
| \(\delta_{\text{total}}\) | end-to-end relative rate difference | 1 |

The worst case puts the sender at its fast corner and the receiver at its slow
corner. For the field link, the sender is the 8 MHz slave:

$$
(1+\varepsilon_{\text{s}})(1+\delta_{\text{ps}})
= 1.02 \cdot 1.006441 = 1.026570,
$$

and the receiver is the 16 MHz gateway:

$$
(1+\varepsilon_{\text{r}})(1+\delta_{\text{pr}})
= 0.98 \cdot 0.999200 = 0.979216.
$$

The ratio is:

$$
\delta_{\text{total}} = \frac{1.026570}{0.979216} - 1
= 0.048358 = 48{,}358\ \text{ppm}.
$$

| Quantity | 8 MHz slave | 16 MHz gateway |
|:--|--:|--:|
| Oscillator deviation | +2.000 percent | −2.000 percent |
| Prescaler value | 69 | 139 |
| Prescaler error | +6,441 ppm | −799 ppm |
| Combined factor | 1.026570 | 0.979216 |
| End-to-end difference | — | 48,358 ppm |
| Phase budget at 9/16, \(B=11\) | — | 41,420 ppm |
| Verdict | — | reject, `clock_drift` |

#### The warm-cabinet tuple

The failure is one comparison: 48,358 ppm against 41,420 ppm, an excess of
6,938 ppm. One bit is 8.681 µs, so the excess is 60 ns per bit, or 0.64 µs over
the 10.562 bit times to the last sample. The right half of the bit is 3.80 µs
wide at 9/16, so the last sample has crossed into the next bit and reads the
wrong level whenever that bit differs. Parity passes when the stop bit agrees
with the recomputed parity.

Start-edge quantisation adds up to 0.54 µs, enough to move the crossing from the
parity sample to D7. With the edge one tick late, the effective point is 10/16,
the budget is 35,294 ppm, and 48,358 ppm exceeds it by 13,064 ppm. The first
corrupted byte is the first whose D7 and parity differ, so the field log's third
byte reflects the data pattern, not a byte counter.

#### The turnaround budget

The turnaround is the time from the end of one transmission to the start of the
next, and it must cover the driver enable, the receiver enable, and a guard.
Rounding each enable up to a whole bit gives:

$$
t_{\text{bit}} = \left\lceil \frac{10^9}{f_{\text{baud}}} \right\rceil,
\qquad
t_{\text{turn}} =
\left\lceil \frac{t_{\text{DE}}}{t_{\text{bit}}} \right\rceil t_{\text{bit}}
+
\left\lceil \frac{t_{\text{RE}}}{t_{\text{bit}}} \right\rceil t_{\text{bit}}
+
t_{\text{guard}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{\text{bit}}\) | bit time, rounded up to a whole nanosecond | ns |
| \(t_{\text{DE}}\) | driver-enable time from the datasheet | ns |
| \(t_{\text{RE}}\) | receiver-enable time from the datasheet | ns |
| \(t_{\text{guard}}\) | firmware guard for disable and line settling | ns |

At 115.2 kbit/s, \(t_{\text{bit}} = \lceil 10^9/115{,}200 \rceil = 8{,}681\) ns.
With \(t_{\text{DE}} = 1{,}500\) ns and \(t_{\text{RE}} = 1{,}250\) ns, each
enable rounds to one bit. With a 3,000 ns guard, the budget is:

$$
t_{\text{turn}} = 8{,}681 + 8{,}681 + 3{,}000 = 20{,}362\ \text{ns}.
$$

The analog sum is 5,750 ns; the rounded budget is 2.35 bit times. The
difference is the price of scheduling the enables on bit boundaries.

#### COBS expansion

A COBS block carries at most 254 non-zero data bytes, because the code byte's
maximum value `0xFF` means 255 minus one. A payload of \(N\) bytes therefore
needs at most \(\lceil N/254 \rceil\) code bytes, and the encoded length is
bounded by:

$$
L_{\text{enc}} \le N + \left\lceil \frac{N}{254} \right\rceil.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(N\) | payload length | byte |
| \(L_{\text{enc}}\) | encoded length, excluding any delimiter | byte |
| 254 | maximum data bytes per code byte | byte |

For \(N = 256\), the bound is \(256 + 2 = 258\) bytes. The first `0xFF` covers
254 bytes and the second covers the remaining two. A payload that ends exactly
at 254 bytes produces 255 bytes total, with no empty trailing block. The fixed
frame buffer is 258 bytes, the worst case for the 256-byte payload.

### Pattern Recognition

| Cue in the field | Mechanism | First check |
|:--|:--|:--|
| Fails when the cabinet is warm, passes cold | oscillators at opposite temperature corners | end-to-end ppm vs phase budget |
| One byte changes, no parity or framing flag | sample slipped into the next bit; parity re-check passed | sample point and start-edge quantisation |
| Byte changes only for some payload values | D7 and parity pair differ; data-dependent slip | compare the sent and received bit patterns |
| First character after turnaround is missing | DE asserted at the same time as the first write | DE enable time vs bit time |
| Receiver hears its own transmission | RE left enabled while DE is active | DE/RE complementarity |
| Idle line produces random start bits | no fail-safe bias, or bias too weak | idle differential vs 200 mV |
| Frame passes at 9600, fails at 115.2k | fixed enable time consumes more bit times at the higher rate | turnaround in bit times |
| CRC fails only on long responses | per-character drift plus a late sample; length changes the byte pattern | phase budget at the actual \(B\) |
| COBS frame decodes short but valid | a code byte was lost, not a data byte | frame length or CRC above COBS |
| Prescaler reads one less than the exact value | integer truncation instead of round-to-nearest | signed prescaler error |

### Structured Diagrams & Register Maps

#### A character at 16x

The frame below is the `0xA5` even-parity character that the field link sent.
Each cell is one bit time; the sample mark sits at tick 9 of 16 inside the cell.

```text
bit       start  D0   D1   D2   D3   D4   D5   D6   D7   P    stop
level       0     1    0    1    0    0    1    0    1    0     1
          ┌─────┬─────┬─────┬─────┬─────┬─────┬─────┬─────┬─────┬─────┬─────┐
line      │  0  │  1  │  0  │  1  │  0  │  0  │  1  │  0  │  1  │  0  │  1  │
          └─────┴─────┴─────┴─────┴─────┴─────┴─────┴─────┴─────┴─────┴─────┘
sample      ▼     ▼     ▼     ▼     ▼     ▼     ▼     ▼     ▼     ▼     ▼
```

The data bits are least significant first: D0 is the first bit after the start
edge, and D7 is the last. Even parity over the four ones of `0xA5` is zero, so
the parity cell is low. The stop cell is high.

#### One bit on the tick grid

```text
tick       1  2  3  4  5  6  7  8  9 10 11 12 13 14 15 16
         ┌──┬──┬──┬──┬──┬──┬──┬──┬──┬──┬──┬──┬──┬──┬──┬──┐
bit k    │  │  │  │  │  │  │  │  │  │  │  │  │  │  │  │  │
         └──┴──┴──┴──┴──┴──┴──┴──┴──┴──┴──┴──┴──┴──┴──┴──┘
                              ▼
                         sample, 9/16
```

Ticks 8, 9, and 10 are voted; the effective point is tick 9. The distance to
the right edge is seven ticks, not eight. A start edge detected one tick late
moves the effective point to tick 10 and leaves six ticks to the edge.

#### The receive state machine

```text
                 low sample
        ┌──────────────────────┐
        │                      ▼
      idle                  start
        ▲                      │ first data tick
        │                      ▼
        │                   data ◄──┐
        │                      │     │ eight ticks
        │                      └─────┘
        │                      │
        │                      ▼
        │                   parity ── bad ──┐
        │                      │             │
        │                      ▼             │
        │                    stop ── bad ────┤
        │                      │             │
        └─── line high ───── fault ◄─────────┘
```

With `Parity::none`, the data state goes directly to stop. A bad parity or a low
stop bit enters `fault`; the machine returns to idle only after the line has
been high for a full sample, so a stuck-low line cannot produce a stream of
zero bytes.

#### The control fields

The frame is selected by a handful of register bits. The table uses the
STM32F4 `USART` layout, which is the reference cell's peripheral; the field
names are the same on the G4 family, and Appendix B gives the base addresses.

| Register | Field | Bits | 115.2k, 8E1 | Meaning |
|:--|:--|:--|:--|:--|
| `CR1` | `UE` | 13 | 1 | USART enable |
| `CR1` | `M` | 12 | 0 | 8 data bits |
| `CR1` | `PCE` | 10 | 1 | parity enable |
| `CR1` | `PS` | 9 | 0 | even parity |
| `CR1` | `TE` | 3 | 1 | transmitter enable |
| `CR1` | `RE` | 2 | 1 | receiver enable |
| `CR1` | `OVER8` | 15 | 0 | 16x oversampling |
| `CR2` | `STOP` | 13:12 | 00 | one stop bit |
| `BRR` | `DIV_Mantissa` | 15:4 | 8 | integer part of the divider |
| `BRR` | `DIV_Fraction` | 3:0 | 11 | sixteenths of the divider |
| `SR` | `RXNE` | 5 | 1 | read data register not empty |
| `SR` | `TC` | 6 | 1 | transmission complete |
| `SR` | `FE` | 1 | 0 | framing error, stop sampled low |
| `SR` | `PE` | 0 | 0 | parity error |
| `SR` | `ORE` | 3 | 0 | overrun |

The `BRR` value is 139 decimal, or `0x008B`: mantissa 8, fraction 11, which is
8 + 11/16 = 8.6875, or \(P = 139\) in sixteenths. The exact divider is 8.6806;
the register cannot hold it. The `OVER8` bit halves the oversampling and the
fraction width, which changes the encoding but not the fundamental budget: the
tick grid becomes coarser, and the sample-point quantisation doubles.

### Implementation — Verified C++20

The header is not a driver for one peripheral; it is the arithmetic and small
machines behind one. `UartBaudRateCalculator::solve` takes
`UartBaudRateConstraints` and returns `Expected<BaudRateSolution, SerialError>`:
either a solution whose `valid()` predicate re-derives its tolerance, or an
error naming the gate -- `invalid_baud` for an unproducible rate, `invalid_frame`
for a window with no tick, and `clock_drift` for a tuple outside its phase
margin.

`BaudRateSolution` stores the tick as well as the permille display value, so
display rounding cannot shift the budget; `valid()` re-computes the margin and
rejects a hand-built solution that does not match.

`UartBaudRateCalculator::solve` is a bounded search, not a formula: it rounds
the fractional prescaler once, then walks at most 31 sample ticks and keeps the
one closest to the target. A zero tolerance, unreachable tick, or oversized
drift budget is a named error, not a best-effort tuple.

```cpp
@@EXCERPT:code/include/serial/ch18_uart_rs485.hpp:171:236@@
```

`Rs485Transceiver` rounds each enable up to a whole bit and adds the guard, so
an enable inside the start bit cannot truncate the first character.
`turnaround_ok` is the acceptance test; the guard is a field, so a segment can
widen it without touching the transceiver constants.

```cpp
@@EXCERPT:code/include/serial/ch18_uart_rs485.hpp:288:318@@
```

`UartDriver` consumes one sample per call and stores the state, byte, bit count,
and running parity. `SerialError::none` means no character ready yet -- the
healthy idle outcome. The `[[fallthrough]]` from `start` to `data` is
deliberate: the verified start bit makes this call data bit 0. Overrun and
framing faults are observable, not inferred.

```cpp
@@EXCERPT:code/include/serial/ch18_uart_rs485.hpp:356:402@@
```

The COBS codec uses a 256-byte payload and a 258-byte frame. The encoder flushes
a full block before the next byte, so a payload ending on a 254-byte boundary
grows no empty trailing block. The decoder rejects a zero code and a run longer
than the remaining input, and appends a zero only when the code is below `0xFF`
and bytes remain; a `0xFF` block is followed directly by the next code.

```cpp
@@EXCERPT:code/include/serial/ch18_uart_rs485.hpp:433:500@@
```

| Object | SRAM | Notes |
|:--|--:|:--|
| `BaudRateSolution` | 24 bytes | value returned by the solver |
| `UartBaudRateConstraints` | 24 bytes | value passed to the solver |
| `UartDriver` | 16 bytes | configuration plus framing state |
| `Rs485Transceiver` | 8 bytes | rate plus guard |
| COBS payload | 256 bytes | fixed capacity |
| COBS frame | 258 bytes | worst-case expansion |

The solver runs at most 31 ticks, independent of clock and rate. The codec
touches each frame byte once, with no allocation or recursion; the framing
machine performs fixed work per sample. Flash is function bodies only, with no
per-baud table.

MISRA C++:2023 intent: explicit narrowing, named register constants, no C++
bit-fields, no `reinterpret_cast`, no dynamic storage, no exception, no RTTI. The
multiple returns are error-first exits of the same `Expected` type; the switch is
exhaustive, and the one `[[fallthrough]]` is deliberate.

The test excerpt is the chapter's silent failure: the D7 sample slips into the
parity cell, so 0xA5 becomes 0x25, and the parity sample lands in the high stop
bit and agrees with the recomputed parity. No error is reported. The wider
timing checks make that slip impossible rather than merely visible.

```cpp
@@EXCERPT:code/tests/test_ch18.cpp:255:266@@
```

### Lab 1 — Guided: Solve the 16 MHz tuple by hand

Work the reference cell's serial clock first. With \(f_{\text{ck}} = 16\) MHz,
\(f_{\text{baud}} = 115{,}200\), and \(N_{\text{OS}} = 16\), compute
\(P = 16 f_{\text{ck}}/(f_{\text{baud}} N_{\text{OS}})\). You should get
138.888; the register holds 139. Decode 139 as mantissa 8 and fraction 11, and
confirm that `BRR = 0x008B`. Compute the actual rate as 16,000,000/139 =
115,107 bit/s, the error as 799 ppm, and the margin at tick 8 with \(B = 10\) as
52,631 ppm.

Then change the frame to 8E1, keep the same clock, and recompute at tick 9:
\(B = 11\), margin 41,420 ppm. Compile the test with the command in the
authoring contract and confirm that `test_ch18: ok` prints. Explain in one
paragraph why the 8E1 margin is smaller than the 8N1 margin at the same clock.

### Lab 2 — Independent: Compose the two nodes and reproduce the silent byte

Add a `two_node_rate_ppm` helper to a scratch copy of the header. It takes the
sender's oscillator deviation and prescaler error and the receiver's, and
returns the signed end-to-end difference from the ratio in the derivation.
Evaluate the field tuple: 8 MHz at +2 percent with \(P = 69\), and 16 MHz at
-2 percent with \(P = 139\). You should get 48,358 ppm; feed that number to the
solver with a 562 permille target and confirm `clock_drift`.

Then feed the slipped frame in the test -- start, D0 through D6, parity as D7,
stop as parity -- to `UartDriver` configured for even parity. Confirm that it
returns `0x25` with no error. Explain why the parity check passes and why the
CRC above the UART is the only layer that catches the corruption. Finally,
rank three repairs by cost: a 14.7456 MHz crystal at the gateway, a 7.3728 MHz
crystal at the slave, and a lower baud rate. The first two work; the third does
not, because the prescaler error is relative and the phase budget is independent
of the absolute rate. Show the numbers.

### Lab 3 — Challenge: Break COBS with a lost byte

Encode a 256-byte payload of `0xAA` and confirm the 258-byte frame: code `0xFF`
at index 0, code `0x03` at index 255. Drop the first code byte and decode the
remaining 257 bytes with the length unchanged. The decoder will read the first
data byte as a code and either reject the frame or produce a shorter payload;
record which. Then take `[0x00, 0x11]`, whose encoded form is `[0x01, 0x02, 0x11]`;
drop the first code byte and show that the decoder returns a valid but wrong
payload. Add a length field or a CRC above the codec and show that the damaged
frame is rejected. State the rule in one sentence: COBS finds the next delimiter,
and the CRC proves the payload.

### Common Pitfalls

::: {.pitfall title="The datasheet tolerance is not the budget"}
Two parts rated at plus or minus two percent can differ by four percent at
opposite corners, and the prescaler rounding adds another 0.75 percent when the
clock is small. Comparing each oscillator against its own datasheet number
checks the wrong quantity; the budget is the ratio of the two actual rates.
:::

::: {.pitfall title="The prescaler remainder is a rate error"}
Writing `clock / (baud * oversampling)` in integer arithmetic truncates instead
of rounding. At 16 MHz the truncation gives 138 and a 6,441 ppm error, eight
times the rounded error, and the sign is wrong for the worst case. Round with
half the denominator added before the division, then carry the signed error into
the two-node budget.
:::

::: {.pitfall title="The first character is the one you lose"}
Asserting DE at the same time as the first write truncates the start bit; the
far receiver sees a short low pulse and rejects the character. The enable must
complete before the start edge, and the release must wait for the
transmit-complete flag, not the transmit-empty flag. Round the enable to a whole
bit unless a timer can place the edge with sub-bit resolution.
:::

::: {.pitfall title="A parity bit costs timing margin"}
The parity bit adds one bit time to the frame, moves the last sample farther
from the start edge, and reduces the phase budget. A link that passes 8N1 at
16 MHz can fail 8E1 at the same clock. Add parity for detection, but re-run the
rate budget; the protection is not free.
:::

### Chapter Summary

A UART link is a timing contract before it is a protocol. The prescaler is a
fractional divider whose remainder is a systematic rate error, composed with the
other node's error at the opposite corner. The sample point is a tick on an
oversampled grid; its distance to the nearer edge over the bits to the last
sample is the phase budget. For 8E1 at 9/16 that is 41,420 ppm, and the field
link's two RCs plus two rounded prescalers produce 48,358 ppm, so the tuple is
rejected as `clock_drift`.

The framing machine refuses a byte whose stop bit was low. The RS-485 turnaround
rounds each enable to a whole bit and adds a guard. COBS bounds the worst case at
258 bytes for 256, but it finds the delimiter, not the proof: the CRC proves the
payload. The repair is a clock, not a cable; one exact end at 14.7456 MHz or
7.3728 MHz brings the link inside budget.

### Exercises

#### Exercise 1

A link uses a 25 MHz kernel clock, 115.2 kbit/s, 16x oversampling, and an 8N1
frame. Compute the exact prescaler, the register value, the actual rate, and the
systematic error. Compute the phase budget at tick 8. Then compose the budget
with two internal RC oscillators at opposite 2 percent corners and decide
whether the tuple is valid. Repeat at 8E1 with tick 9 and state the difference.

#### Exercise 2

Derive the phase budget for \(B = 10\) and \(B = 11\) at \(s = 8/16\),
\(9/16\), and \(10/16\), and tabulate the six values. Explain why the 9/16 vote
point is not the maximum-margin point. For the 8E1/9/16 case, compute the slip
in nanoseconds at 115.2 kbit/s when the end-to-end difference is 4.836 percent,
and compare it with the distance to the right edge.

#### Exercise 3

The reference cell's UART is clocked at 14.7456 MHz. Compute the exact divider,
the `BRR` mantissa and fraction, and the actual rate at 115.2 kbit/s with 16x
oversampling. Then set `OVER8 = 1`, recompute the divider and the `BRR` encoding,
and explain what changes in the sample-point grid. Does the actual rate change?
Does the phase budget change?

#### Exercise 4

Design a `two_node_rate_ppm` function that takes two signed oscillator
deviations and two signed prescaler errors and returns the end-to-end difference
in ppm, saturating at the type's limits instead of overflowing. Specify its
preconditions, its error type, and a test that fails when the function squares
the deviations instead of composing them. Then modify the solver so a caller
cannot pass a per-node tolerance where the function expects an end-to-end
number.

#### Exercise 5

A COBS frame is transmitted as `[0x01, 0x02, 0x11]` for the payload
`[0x00, 0x11]`. The first code byte is lost, leaving `[0x02, 0x11]`. Walk the
decoder, show the output, and explain why it is valid but wrong. Then compute
the worst-case encoded length for a 256-byte payload and design a frame header
that detects the loss before the application sees it.

### Connections

Chapter 17 ended with a bootloader that uses a UART for its transport; this
chapter supplies the baud-rate and framing budget that the bootloader assumes.
Chapter 19 builds Modbus RTU on top of the character boundary proved here: the
3.5-character silent interval is only meaningful if a character is exactly
\(B\) bit times and the receiver samples it correctly. Chapter 20 moves to the
clocked bus, where the phase budget is spent at one edge instead of accumulated
over a frame. Chapter 22 applies the same slot-and-drift reasoning to 1-Wire and
LIN. The oscillator arithmetic echoes Chapter 11's CAN bit timing, where the
resynchronisation jump width plays the role of the sample-point margin.

Appendix A holds the Cortex-M register map; Appendix B holds the STM32 FDCAN
map and the USART base addresses used by the control-field table. The worked
solutions to the five exercises are in Appendix C.