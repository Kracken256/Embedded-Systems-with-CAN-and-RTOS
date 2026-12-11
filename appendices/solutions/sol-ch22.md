### Chapter 22 — 1-Wire, LIN, SENT

#### Exercise 1 — Parasitic charge and the strong pull-up

The network capacitance is the cable capacitance plus the twelve device
capacitances:

$$
C = 150\ \text{m} \times 50\ \frac{\text{pF}}{\text{m}}
  + 12 \times 120\ \text{pF}
  = 7500\ \text{pF} + 1440\ \text{pF}
  = 8940\ \text{pF}
  = 8.94\ \text{nF}.
$$

The usable charge is the charge released while the bus falls from the 5 V
pull-up to the 3 V slave minimum:

$$
Q = C(V_{DD}-V_{min})
  = 8.94\ \text{nF} \times (5\ \text{V}-3\ \text{V})
  = 17.88\ \text{nC}.
$$

Spread over one 60 µs slot, the average current is

$$
I_{avg} = \frac{Q}{t_{slot}}
        = \frac{17.88\ \text{nC}}{60\ \mu\text{s}}
        = 298\ \mu\text{A}.
$$

The conversion draws 1.8 mA, so the weak pull-up leaves a deficit of

$$
I_{deficit} = I_{slave}-I_{weak}
            = 1.8\ \text{mA}-0.298\ \text{mA}
            = 1.502\ \text{mA}.
$$

That deficit discharges the network capacitance at

$$
\frac{dV}{dt} = \frac{I_{deficit}}{C}
              = \frac{1.502\ \text{mA}}{8.94\ \text{nF}}
              = 1.680\times10^{5}\ \text{V/s}
              = 168.0\ \text{kV/s}.
$$

The time to lose the full 2 V of headroom is therefore

$$
t_{fall} = \frac{V_{DD}-V_{min}}{dV/dt}
         = \frac{2\ \text{V}}{1.680\times10^{5}\ \text{V/s}}
         = 11.90\ \mu\text{s}.
$$

A 1 kΩ strong pull-up connected to 5 V delivers, at the 3 V minimum,

$$
I_{strong} = \frac{V_{DD}-V_{min}}{R_{strong}}
           = \frac{5\ \text{V}-3\ \text{V}}{1\ \text{k}\Omega}
           = 2\ \text{mA}.
$$

The 1 kΩ path carries the 1.8 mA load with 200 µA to spare. The current is
larger at 5 V (5 mA) and falls as the bus rises, so 2 mA at 3 V is the
worst-case guarantee.

With 2.2 kΩ the guarantee becomes

$$
I_{strong} = \frac{2\ \text{V}}{2.2\ \text{k}\Omega}
           = 909\ \mu\text{A}.
$$

Thus 2.2 kΩ supports at most 909 µA at the 3 V minimum, which is below the
1.8 mA conversion load. The weak pull-up sustains only 298 µA over a slot, so
any load above 298 µA needs the strong pull-up; with 2.2 kΩ that means the
range from just above 298 µA through 909 µA. The 1.8 mA load lies outside that
range, so the design must use 1 kΩ or a lower resistance.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(C\) | cable plus device capacitance | nF |
| \(Q\) | charge available above the 3 V minimum | nC |
| \(I_{avg}\) | average current over one 60 µs slot | µA |
| \(I_{slave}\) | conversion current | mA |
| \(I_{deficit}\) | current the weak pull-up cannot supply | mA |
| \(dV/dt\) | bus discharge rate | kV/s |
| \(t_{fall}\) | time to fall through the 2 V headroom | µs |
| \(R_{strong}\) | strong pull-up resistance | kΩ |
| \(I_{strong}\) | strong pull-up current at 3 V | µA or mA |

#### Exercise 2 — Three-device ROM search

Write each ROM in transmission order, least-significant bit of each byte first.
The first two bytes provide the two discrepancies:

| ROM | Byte 0 | Byte 1 | Bit 0 | Bit 9 |
|:--|--:|--:|:--:|:--:|
| \(281CB80100000198\) | \(0x28\) | \(0x1C\) | 0 | 0 |
| \(289A2F0400000245\) | \(0x28\) | \(0x9A\) | 0 | 1 |
| \(012C3D0A00000367\) | \(0x01\) | \(0x2C\) | 1 | 0 |

The first ten bit positions of the three ROMs are:

```text
position   0 1 2 3 4 5 6 7   8 9
28 1C      0 0 0 1 0 1 0 0   0 0
28 9A      0 0 0 1 0 1 0 0   0 1
01 2C      1 0 0 0 0 0 0 0   0 0
```

All three devices disagree at position 0, so the first discrepancy is bit 1 in
one-based counting. The two \(0x28\) devices agree through position 8 and
disagree at position 9, the second byte's bit 1. No other position separates
the three devices, so the tree has only two branch points.

**Call 1.** At position 0 the master chooses 0. That drops the \(0x01\) ROM. At
position 9 the two remaining \(0x28\) devices disagree; the master chooses 0 and
returns \(281CB80100000198\). The last discrepancy where it chose 0 is position
9, recorded as bit 10.

**Call 2.** The master replays the stored path through position 8, keeps the 0
branch at position 0, and at position 9 takes the 1 branch. That drops the
\(0x1C\) device and returns \(289A2F0400000245\). Because position 0 was also a
discrepancy where the master chose 0, the new last discrepancy is bit 1.

**Call 3.** At position 0 the master takes the 1 branch, dropping both \(0x28\)
devices, and returns \(012C3D0A00000367\). No new discrepancy is found, so the
last-discrepancy register becomes zero and the tree is known to be exhausted.

**Call 4.** The next `next()` call sees the exhaustion flag and returns
`search_exhausted` in constant time. It consumes no wire slots and is not a
fourth wire pass.

Each wire pass reads 64 positions with three slots per position: the ROM bit,
its complement, and the branch write. Thus

$$
S = 192N = 192 \times 3 = 576\ \text{slots},
$$

and at 60 µs per slot plus 1 µs recovery,

$$
T = S(t_{slot}+t_{rec})
  = 576 \times 61\ \mu\text{s}
  = 35\,136\ \mu\text{s}
  = 35.14\ \text{ms}.
$$

Adding a reset, presence pulse, and \(0xF0\) command at about 1.5 ms per pass
adds roughly 4.5 ms, for about 39.6 ms of bus activity.

If the master resets the search between calls 1 and 2, `reset()` clears the path
and the last discrepancy. Call 2 then starts from the root, chooses 0 at both
branch points again, and returns \(281CB80100000198\) a second time. A loop that
searches until exhaustion never terminates, and a loop that counts devices
reports the first device twice while losing the other two.

If the master always chooses 0 and never records the discrepancy, the first
pass still returns \(281CB80100000198\), but the next pass has no state telling
it to take the 1 branch at position 9. It repeats the same path and returns the
same device. The \(289A2F0400000245\) and \(012C3D0A00000367\) devices are never
visited. An implementation that treats the first pass as the whole tree stops
after one device; one that continues without recording discrepancies loops
forever.

#### Exercise 3 — LIN protected identifier and enhanced checksum

For identifier bits \(b_0\) through \(b_5\), the two parity bits are

$$
p_0=b_0\oplus b_1\oplus b_2\oplus b_4,
\qquad
p_1=1\oplus b_1\oplus b_3\oplus b_4\oplus b_5,
\qquad
PID=id+2^6p_0+2^7p_1.
$$

| Identifier | \(b_5 b_4 b_3 b_2 b_1 b_0\) | \(p_0\) | \(p_1\) | PID |
|:--|:--|:--:|:--:|--:|
| \(0x0F\) | 0 0 1 1 1 1 | 1 | 1 | \(0xCF\) |
| \(0x2A\) | 1 0 1 0 1 0 | 1 | 0 | \(0x6A\) |
| \(0x3C\) | 1 1 1 1 0 0 | 0 | 0 | \(0x3C\) |

The parity check reverses the construction: take the low six bits of the PID,
recompute \(p_0\) and \(p_1\), and compare them with PID bits 6 and 7. For
\(PID=0xCF\), the identifier is \(0x0F\), the recomputed parity is \((1,1)\),
and the embedded parity is \((1,1)\). The same check passes for \(0x6A\) with
\((1,0)\) and for \(0x3C\) with \((0,0)\).

The enhanced checksum starts at zero and feeds the PID first, then the data
bytes. With generator \(0x2F\), the states for \(PID=0x3C\) and data
\(11,22,33,44\) are:

| Byte | CRC state |
|:--|--:|
| \(0x3C\) | \(0x36\) |
| \(0x11\) | \(0xBE\) |
| \(0x22\) | \(0xA6\) |
| \(0x33\) | \(0xDE\) |
| \(0x44\) | \(0x44\) |

The final state is the checksum, so the enhanced checksum is \(0x44\).

The classic checksum omits the PID and starts from zero over the data only:

| Byte | CRC state |
|:--|--:|
| \(0x11\) | \(0x81\) |
| \(0x22\) | \(0xE1\) |
| \(0x33\) | \(0xF5\) |
| \(0x44\) | \(0x11\) |

The classic checksum is \(0x11\). The two differ because the CRC register is
not reset between the PID and the data in the enhanced form, and the PID byte
changes the register state before the first data byte. A slave that expects the
enhanced form rejects a frame carrying \(0x11\), and a slave that expects the
classic form rejects \(0x44\).

Flipping bit 2 of the first data byte changes \(0x11\) to
\(0x11\oplus0x04=0x15\). The PID state remains \(0x36\). The first state that
changes is the state after the first data byte:

| Byte | Original state | Flipped state |
|:--|--:|--:|
| \(0x3C\) | \(0x36\) | \(0x36\) |
| first data byte | \(0x11\): \(0xBE\) | \(0x15\): \(0x02\) |
| second data byte | \(0x22\): \(0xA6\) | \(0x22\): \(0x73\) |
| third data byte | \(0x33\): \(0xDE\) | \(0x33\): \(0xE6\) |
| fourth data byte | \(0x44\): \(0x44\) | \(0x44\): \(0xCE\) |

The checksum changes from \(0x44\) to \(0xCE\), so the receiver rejects the
corrupted frame.

Identifier \(0x3C\) is self-protected: its six bits produce \(p_0=p_1=0\), so
the protected identifier equals the raw identifier. LIN reserves \(0x3C\) for
the master request header and \(0x3D\) for the slave response. The
self-protected form makes the master request recognizable without a parity
translation, and the two parity bits still protect the other identifiers from
bit errors that would otherwise turn one identifier into another.

#### Exercise 4 — Break and schedule at two rates

At 19.2 kbit/s the nominal bit time is

$$
t_{bit}=\frac{1}{19\,200\ \text{bit/s}}=52.0833\ \mu\text{s}.
$$

A \(B\)-bit pin break becomes, at the bus,

$$
t_{break,wire}=B\,t_{bit}-t_{fall}+t_{rise}.
$$

The falling edge delays the start of the dominant pulse; the rising edge delays
its end. For \(B=13\), \(t_{fall}=6.0\) µs, and \(t_{rise}=1.9\) µs:

$$
t_{break,pin}=13 \times 52.0833\ \mu\text{s}=677.083\ \mu\text{s},
$$

$$
t_{break,wire}=677.083-6.0+1.9=672.983\ \mu\text{s}.
$$

The slow slave's bit time is \(52.0833 \times 1.008=52.5\) µs, and the fast
slave's is \(52.0833 \times 0.992=51.6667\) µs. The measured break lengths are

$$
N_{slow}=\frac{672.983}{52.5}=12.819\ \text{bits},
\qquad
N_{fast}=\frac{672.983}{51.6667}=13.025\ \text{bits}.
$$

The strict slave needs at least 13 of its own bit times. Solving for the pin
break gives

$$
t_{break,pin,min}
=13\,t_{bit}(1+\epsilon_{max})+t_{fall}-t_{rise}
=13 \times 52.5\ \mu\text{s}+4.1\ \mu\text{s}
=686.600\ \mu\text{s},
$$

which is \(13.183\) nominal bits. The 13-bit pin break is short by
\(686.600-677.083=9.517\) µs, so the next integer, 14 bits, is required:

$$
t_{break,pin}=14 \times 52.0833=729.167\ \mu\text{s},
\qquad
t_{break,wire}=729.167-4.1=725.067\ \mu\text{s}.
$$

The 14-bit break measures \(725.067/52.5=13.811\) bits on the slow slave and
\(725.067/51.6667=14.034\) bits on the fast slave. The slow slave therefore has
0.811 bit of margin over its 13-bit threshold.

An eight-byte frame contains the break, delimiter, sync, PID, eight data bytes,
and checksum:

$$
L_{frame}=13+1+10(2+8+1)=124\ \text{bits}.
$$

At 19.2 kbit/s the frame time is \(124 \times 52.0833=6.4583\) ms. Ten frames
with ten 3 ms gaps occupy

$$
T_{13}=10(6.4583+3.0)=94.583\ \text{ms},
\qquad
U_{13}=\frac{94.583}{100}=0.94583.
$$

A 14-bit break adds one bit per frame: \(125 \times 52.0833=6.5104\) ms, so

$$
T_{14}=10(6.5104+3.0)=95.104\ \text{ms},
\qquad
U_{14}=0.95104.
$$

The repair consumes 0.521 ms more and leaves 4.896 ms of slack. Both schedules
fit inside 100 ms.

At 9.6 kbit/s the bit time doubles to \(104.167\) µs. The 13-bit pin break is
\(1354.167\) µs; subtracting the same 4.1 µs gives \(1350.067\) µs. The slow
slave measures \(1350.067/(104.167 \times 1.008)=12.858\) bits and the fast
slave measures \(1350.067/(104.167 \times 0.992)=13.065\) bits. The required
pin break is

$$
13 \times 104.167 \times 1.008+4.1=1369.1\ \mu\text{s},
$$

or 13.143 nominal bits, so 14 bits are again required. The 14-bit pin break is
\(1458.333\) µs, the wire break is \(1454.233\) µs, and the slow slave measures
\(1454.233/105.0=13.850\) bits.

At 9.6 kbit/s an eight-byte frame is \(124 \times 104.167=12.917\) ms at 13
bits and \(125 \times 104.167=13.021\) ms at 14 bits. Ten frames and ten 3 ms
gaps need

$$
10(12.917+3.0)=159.17\ \text{ms}
\quad\text{at 13 bits,}
$$

and

$$
10(13.021+3.0)=160.21\ \text{ms}
\quad\text{at 14 bits,}
$$

so ten frames do not fit either way. Six frames and six gaps need

$$
6(12.917+3.0)=95.50\ \text{ms}
\quad\text{at 13 bits,}
$$

and

$$
6(13.021+3.0)=96.13\ \text{ms}
\quad\text{at 14 bits,}
$$

so six frames fit. Seven need 111.42 ms at 13 bits or 112.15 ms at 14 bits,
which do not fit. At the required 14-bit break the six-frame utilization is
\(96.13/100=0.9613\). For completeness, the ten-frame utilizations at 9.6 kbit/s
are \(159.17/100=1.5917\) at 13 bits and \(160.21/100=1.6021\) at 14 bits; both
exceed one. The six-frame utilizations are \(0.9550\) and \(0.9613\).

| Quantity | 19.2 kbit/s | 9.6 kbit/s |
|:--|--:|--:|
| nominal bit time | 52.0833 µs | 104.167 µs |
| 13-bit pin break | 677.083 µs | 1354.167 µs |
| 13-bit wire break | 672.983 µs | 1350.067 µs |
| slow-slave measurement, 13 bits | 12.819 bits | 12.858 bits |
| fast-slave measurement, 13 bits | 13.025 bits | 13.065 bits |
| required pin break | 686.600 µs | 1369.1 µs |
| minimum integer pin break | 14 bits | 14 bits |
| 14-bit wire break | 725.067 µs | 1454.233 µs |
| slow-slave measurement, 14 bits | 13.811 bits | 13.850 bits |
| ten-frame schedule, 13-bit break | 94.583 ms | 159.17 ms |
| ten-frame schedule, 14-bit break | 95.104 ms | 160.21 ms |

The slower rate halves the relative asymmetry but does not remove it: the
required pin break is still above 13 bit times, so the 14-bit rule survives.
The answer to a slower rate is a longer schedule or a shorter payload, not a
shorter break.

#### Exercise 5 — SENT decode, CRC, and the slow channel

The sync period is 56 ticks. Each following period encodes a nibble as
\(N_i=\text{period}-12\):

| Period | Ticks | Nibble | Field |
|:--|--:|--:|:--|
| sync | 56 | none | tick reference |
| status | 17 | 5 | status |
| data 0 | 13 | 1 | data 1 |
| data 1 | 14 | 2 | data 2 |
| data 2 | 15 | 3 | data 3 |
| data 3 | 16 | 4 | data 4 |
| data 4 | 17 | 5 | data 5 |
| data 5 | 18 | 6 | data 6 |
| CRC | 19 | 7 | CRC |

The status nibble is 5, the six data nibbles are 1 through 6, and the CRC
nibble is 7. The frame totals

$$
56+17+13+14+15+16+17+18+19=185\ \text{ticks}.
$$

At a 3 µs tick the frame lasts \(185 \times 3=555\) µs. At a 6 µs tick it lasts
\(185 \times 6=1110\) µs \(=1.110\) ms, exactly double. The decoder compares
tick counts, so both frames produce the same nibbles.

The CRC-4 recurrence starts from seed \(0x05\), XORs the nibble, and shifts
four times with generator \(0x0D\). The states after the status and six data
nibbles are:

| Nibble | Value | State after nibble |
|:--|--:|--:|
| seed | none | \(0x5\) |
| status | 5 | \(0x0\) |
| data 1 | 1 | \(0xD\) |
| data 2 | 2 | \(0x5\) |
| data 3 | 3 | \(0x9\) |
| data 4 | 4 | \(0x2\) |
| data 5 | 5 | \(0x4\) |
| data 6 | 6 | \(0x7\) |

The computed CRC is 7 and the transmitted CRC nibble is 7, so
`checksum_ok` is true and `decode()` returns the frame. Changing the CRC nibble
to 6 leaves the payload unchanged but makes \(7\ne6\). The decoder returns
`OneWireError::checksum` and no frame; the data nibbles are not reported as
valid.

For the slow channel, the message is ID \(0xA\), data \(0x5C\), and CRC
\(0xF\). The CRC is computed over the three nibbles \(0xA,0x5,0xC\):

| Nibble | Value | State after nibble |
|:--|--:|--:|
| seed | none | \(0x5\) |
| ID | \(0xA\) | \(0x5\) |
| data high | \(0x5\) | \(0x0\) |
| data low | \(0xC\) | \(0xF\) |

The result matches the transmitted CRC nibble \(0xF\), so the message is valid.

Each nibble is sent least-significant bit first. The 16 frames therefore carry

```text
frames 1 to 4    ID 0xA         0 1 0 1
frames 5 to 12   data 0x5C      0 0 1 1 1 0 1 0
frames 13 to 16  CRC 0xF        1 1 1 1
```

Written in transmission order with the first bit at the left, the word is
\(0101001110101111=0x53AF\). A receiver that shifts right and inserts each new
bit at bit 15 holds the bit-reversed word \(0xF5CA\). At the end of the
sixteenth frame its low nibble is the ID \(0xA\), its middle byte is the data
\(0x5C\), and its high nibble is the CRC \(0xF\). The first frame sets status
bit 3 and carries the first message bit in status bit 2; the next fifteen frames
clear status bit 3 and carry one message bit each in status bit 2.

If frame 7 is lost, the data bit in that frame is missing. Frame 7 carries the
third data bit, a 1. Every later bit arrives one frame earlier than its proper
position, so the receiver either ends with only 15 bits or, if it pads the
sixteenth slot with a zero, holds \(0x7ACA\) in the right-shifting register.
That word decodes as ID \(0xA\), data \(0xAC\), and CRC \(0x7\). Recomputing the
CRC over \(0xA,0xA,0xC\) gives \(0xC\), not \(0x7\), and the expected CRC is
\(0xF\) in any case. The CRC check fails, which is the intended behavior: the
slow channel depends on frame position, so one missing frame corrupts every
later bit.

Finally, a 60-tick sync against the nominal 56-tick sync means the measured
tick is \(60/56\) of nominal. The prediction scale is

$$
\frac{60}{56}=\frac{15}{14}=1.07143,
$$

and the normalization back to nominal counts is

$$
\frac{56}{60}=\frac{14}{15}=0.93333.
$$

| Nominal count | Scaled by \(60/56\) | Rounded | Normalized by \(56/60\) | Recovered |
|--:|--:|--:|--:|--:|
| 56 | 60.000 | 60 | 56.000 | 56 |
| 17 | 18.214 | 18 | 16.800 | 17 |
| 13 | 13.929 | 14 | 13.067 | 13 |
| 14 | 15.000 | 15 | 14.000 | 14 |
| 15 | 16.071 | 16 | 14.933 | 15 |
| 16 | 17.143 | 17 | 15.867 | 16 |
| 17 | 18.214 | 18 | 16.800 | 17 |
| 18 | 19.286 | 19 | 17.733 | 18 |
| 19 | 20.357 | 20 | 18.667 | 19 |

The round trip recovers every nominal count in the table. A decoder should
scale its sync and nibble windows by \(60/56\), then normalize each measured
period by \(56/60\) before subtracting the 12-tick nibble offset.