## 1-Wire, LIN, SENT

::: {.chaptermeta}
Chapter 22 of 37 · Volume IV · test_ch22
:::

At 14:20 on a September afternoon, the hydraulic press cell in Brno lost its
pressure feedback for the fourth time that shift. The cell controller polled ten
LIN slaves every 100 ms at 19.2 kbit/s. Nine answered every cycle; the tenth, a
safety-rated pressure sensor, answered only when the cabinet had been warm for
an hour. The maintenance log called it an intermittent sensor. The oscilloscope
called it a timing fault: the master's sync break was 13 bit times at the
transceiver's TXD pin, the transceiver shortened it by 4.1 µs on the wire, and
the tenth slave was the only node that checked for the full 13 bits at the bus.
The line was not losing a frame; it was losing the first 13 bits of every tenth
frame.

::: {.designcard title="The single-wire time budget"}
A single-wire protocol is valid only when one time slot survives four layers:
the master's drive, the wire's RC, the transceiver's edge asymmetry, and the
slave's detector. The 1-Wire charge, the LIN break, and the SENT tick are the
same quantity measured at those layers.
:::

### Learning Objectives

By the end of this chapter you will be able to:

1. Derive the 1-Wire charge budget, the average current a parasitic slave can
   draw, and the strong-pull-up current a conversion needs.
2. Trace the binary-tree ROM search through its discrepancy bit, count passes
   and slots for \(N\) devices, and explain why a reset destroys the state.
3. Compute a LIN 2.2A frame time, schedule utilization, and the pin break that
   leaves 13 bit times at the bus after transceiver delays and clock error.
4. Compute a protected identifier and an enhanced checksum with CRC-8/\(0x2F\),
   and reject a frame whose parity or checksum disagrees.
5. Decode SENT from tick counts, verify CRC-4, and explain how the slow channel
   carries a 16-bit message across 16 fast frames.

### The Problem

#### Brno, 14:20

The press cell has one LIN master and ten slaves: a valve driver, two
temperature probes, a position sensor, four pressure sensors, a display, and the
safety-rated pressure sensor on identifier \(0x2A\). The schedule is static: ten
eight-byte frames in 100 ms. At 19.2 kbit/s a frame occupies 124 bit times, or
6.458 ms; ten frames and ten 3 ms gaps occupy 94.58 ms, leaving 5.42 ms of
slack.

The master generated the break by asking its UART for 13 dominant bit times at
TXD. The transceiver data sheet gave a 6.0 µs maximum falling delay and a 1.9 µs
maximum rising delay. Because the bus is dominant-low, the falling edge starts
the break and the rising edge ends it; a larger falling delay shortens the
dominant pulse. The wire break was therefore

$$
t_{break,wire}=t_{break,pin}-(t_{fall}-t_{rise}),
\qquad
N_{slave}=\frac{t_{break,wire}}{t_{bit}(1+\epsilon)}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{break,pin}\) | dominant break width at the transceiver TXD pin | s |
| \(t_{break,wire}\) | dominant break width at the LIN bus | s |
| \(t_{fall}\) | transceiver falling-edge delay, recessive to dominant | s |
| \(t_{rise}\) | transceiver rising-edge delay, dominant to recessive | s |
| \(N_{slave}\) | break width measured in the slave's bit times | bit |
| \(t_{bit}\) | nominal LIN bit time | s |
| \(\epsilon\) | fractional slow-down of the slave's bit clock, positive when slow | 1 |

At 19.2 kbit/s the bit time is 52.0833 µs, so 13 bits are 677.083 µs at the pin.
The transceiver removed 4.1 µs, leaving 672.983 µs, or 12.921 nominal bits. Nine
slaves used the 11-bit minimum detector and accepted the header with 1.921 bits
of margin. The tenth required 13 bits. Its RC clock had \(\pm 0.8\) percent
tolerance: at 35 °C it ran fast, measured 13.025 bits, and answered; at 8 °C it
ran slow, measured 12.819 bits, and ignored the header. The response window
stayed empty and the master logged a response error.

#### The mechanism

The failure is selective because two thresholds are in play. LIN requires at
least 13 bit times at the bus, but a conforming slave may detect a break after
11. The nine ordinary slaves sat above 11; the tenth sat on the 13-bit boundary,
and its oscillator moved the measurement across it with temperature. The
0.079-bit shortfall was smaller than the 0.104-bit effect of a 0.8 percent clock
error, so the same waveform was accepted warm and rejected cold.

The master measured the break at its own pin, where it was exactly 13 bits. The
transceiver, cable, and slave clock were outside the measurement. Two
replacement sensors failed the same way in cold weather; the third was the only
one with the strict detector. The defect was not the sensor but a budget that
stopped at the pin.

::: {.insight title="The last frame is the honest one"}
A schedule 94.58 percent utilized has 5.42 ms of slack, or 104 bit times at
19.2 kbit/s. The repair costs one bit per frame, 52.08 µs, and consumes
0.52 percent of the schedule. The expensive part was not the extra bit; it was
the absence of a measurement at the bus.
:::

### The Solution

The solution is to make the break a budget that ends at the slave's detector,
not at the master's pin. The inequality is

$$
t_{break,pin}\ge 13\,t_{bit}(1+\epsilon_{max})+(t_{fall}-t_{rise}).
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{break,pin}\) | required dominant width at the transceiver TXD pin | s |
| \(13\) | minimum break length in bit times at the bus | bit |
| \(t_{bit}\) | nominal bit time at the master's rate | s |
| \(\epsilon_{max}\) | worst-case fractional slow-down of the slave's bit clock | 1 |
| \(t_{fall}\) | worst-case transceiver falling-edge delay | s |
| \(t_{rise}\) | worst-case transceiver rising-edge delay | s |

For 19.2 kbit/s, a 0.8 percent slow slave, and the measured delays, the
right-hand side is 682.500 µs plus 4.1 µs, or 686.600 µs: 13.183 bits. A 13-bit
pin break cannot satisfy it. The next integer is 14 bits, or 729.167 µs at the
pin; the wire break is 725.067 µs, or 13.921 nominal bits, and the cold slave
measures 13.811 bits. The margin is 0.811 bit, almost ten times the original
shortfall. The cost is 52.083 µs per frame, 520.83 µs of the 5.42 ms slack,
leaving 4.90 ms.

The same discipline applies to the other protocols:

1. **1-Wire.** The budget is \(Q=C(V_{DD}-V_{min})\); the average current over a
   slot is \(Q/t_{slot}\). When the active current exceeds it, the master
   switches a strong pull-up; a weak pull-up sized for read slots cannot finish
   an EEPROM write or a conversion.
2. **LIN.** Break, frame time, and schedule are one chain. The break must
   survive the transceiver, the frame must fit its slot, and frames plus gaps
   must fit the period. A frame that overruns its slot truncates the next break.
3. **SENT.** The tick is the unit and the sync pulse is the ruler. A decoder
   built on microsecond constants fails when the sensor changes tick; one that
   divides by the measured sync follows the sensor.

The host test makes the break budget executable: it rejects a 13-bit pin break
with 6.0 µs and 1.9 µs delays, accepts 14 bits, and repeats the frame arithmetic
at 9.6 kbit/s. It also checks the 1-Wire charge and search, the LIN parity and
checksums, and the SENT decode at two tick times.

### Theoretical Foundations

#### The wired-AND bus and parasitic power

1-Wire uses one signal wire and a ground return. Every node has an open-drain
output: it pulls the wire low or releases it. A single 4.7 kΩ pull-up returns
the wire to \(V_{DD}\) when all nodes release. The result is a wired-AND bus:
high only when every node releases, low when any node pulls. Chapter 21's I2C
and SMBus use the same topology with a clock; 1-Wire removes the clock and
derives timing from the master's edges.

A parasitic device has only two wires, so it cannot draw supply current from a
separate rail. It charges an internal capacitor while the bus is idle at
\(V_{DD}\) and runs from it while the bus is low. The bus is low for much of
every slot and for the whole reset pulse, so the capacitor must hold the device
above its minimum through the longest low period. Network capacitance is cable
plus device input capacitance: 100 m at 50 pF/m gives 5 nF, ten devices at
100 pF give 1 nF, so 6 nF.

Every transaction starts with reset and presence. The master pulls low for at
least 480 µs, releases, and samples after 15 to 60 µs. A present device pulls
low for 60 to 240 µs in that window. The master then sends a ROM command and a
function command, one bit per slot. A write-0 slot holds low for 60 µs; a
write-1 slot holds low for 1 to 15 µs; a read slot pulls low for at least 1 µs
and samples at 15 µs. Every slot is 60 µs with at least 1 µs recovery, so the
bus returns to \(V_{DD}\) and the capacitor recharges. The table is the timing
contract used by the header and the examples.

| Mode | Master action | Slave action | Min | Max | Unit |
|:--|:--|:--|--:|--:|:--|
| Reset | pull low, release, sample | none | 480 | none | µs |
| Presence | release and listen | pull low after 15 µs | 15 | 60 | µs |
| Presence pulse | release | hold low | 60 | 240 | µs |
| Write 0 | pull low for the slot | sample at 15 µs | 60 | 60 | µs |
| Write 1 | pull low briefly | sample at 15 µs | 1 | 15 | µs |
| Read | pull low 1 µs, sample at 15 µs | drive 0 or release | 1 | 15 | µs |
| Slot | one bit | one bit | 60 | 60 | µs |
| Recovery | release | release | 1 | none | µs |

#### The LIN frame and the asymmetric transceiver

LIN is a single-wire, 12 V, dominant-low bus. The master controls the schedule
and may transmit a header; one slave responds with data. The header is a break
of at least 13 dominant bits, a delimiter of at least one recessive bit, the
\(0x55\) sync byte, and the protected identifier. The sync pattern gives five
falling edges in ten bits, so the slave measures the bit time from the wire.
The identifier is six bits plus two parity bits; the response is one to eight
data bytes plus a checksum.

The transceiver is not a wire. Its TXD input is logic; its bus output has
finite rise and fall times, and the slave receiver has its own threshold and
delay. When the master counts a break at TXD, it counts the input to a system
that adds a falling and a rising delay. If the falling delay is larger, the
dominant pulse at the bus is shorter. At 19.2 kbit/s one bit is 52.083 µs, so
4.1 µs is 0.079 bit; a 13-bit pin break is 12.921 bits at the bus. At 9.6 kbit/s
the relative error halves, but the bus still needs 13 bits.

The schedule is a table of slots, not a sequence of calls. Each slot owns an
identifier, a length, and a slot time. The master sends the header at slot
start; the slave fills the response window; the next header may not begin until
the slot time elapses. If the frame is longer than its slot, the next header
truncates the previous response and its own break. Utilization is the sum of
frame times and gaps divided by the period. A 100 percent schedule has no room
for a retry, a longer break, or a clock error.

#### The SENT tick and the slow channel

SENT is a one-way, three-wire sensor interface: supply, ground, and signal. The
signal is a pulse-width train in which the interval between falling edges
encodes one nibble. The tick may be 3 µs to 90 µs. Each frame starts with a
56-tick sync pulse; the receiver divides the measured sync by 56 to obtain the
tick. A nibble period is 12 ticks plus its value, so 12 ticks is 0 and 27 ticks
is 15. The low portion is at least 5 ticks; the high portion carries the rest.
The decoder measures falling-edge to falling-edge, so duty cycle is not the
information.

A fast frame carries a status nibble, six data nibbles, and a CRC nibble. CRC-4
uses \(x^4+x^3+x^2+1\) (\(0x0D\)) with seed \(0x05\) over status and data; the
transmitted nibble is the remainder. Frame time is sync plus eight nibble
periods and scales linearly with the tick. Changing the tick from 3 µs to 6 µs
doubles every period without changing a nibble, which is why the decoder takes
tick counts: the counts are the protocol, the tick is calibration.

The slow channel carries a 16-bit short serial message across 16 fast frames: a
4-bit message identifier, eight data bits, and a 4-bit CRC. The first frame sets
status bit 3; the next 15 clear it. Each frame carries one message bit in status
bit 2. The receiver numbers the frames, detects the start bit, shifts in 16 bits,
and checks the CRC. One missed fast frame shifts every later bit, so the slow
channel is a framing test as much as a data test.

### Mathematical Derivation

#### 1-Wire parasitic charge

The charge stored on the network capacitance is the product of capacitance and
the voltage drop the slave can tolerate:

$$
Q=C(V_{DD}-V_{min}),
\qquad
I_{avg}=\frac{Q}{t_{slot}},
\qquad
I_{strong}=\frac{V_{DD}-V_{min}}{R_{strong}},
\qquad
\frac{dV}{dt}=\frac{I_{slave}-I_{weak}}{C}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(Q\) | charge stored on the network capacitance | C |
| \(C\) | cable plus device capacitance | F |
| \(V_{DD}\) | bus pull-up supply voltage | V |
| \(V_{min}\) | slave's minimum operating voltage | V |
| \(I_{avg}\) | average current available over one slot | A |
| \(t_{slot}\) | duration of one 1-Wire time slot | s |
| \(I_{strong}\) | current delivered by the strong pull-up | A |
| \(R_{strong}\) | strong pull-up resistance | Ω |
| \(I_{slave}\) | slave's active current | A |
| \(I_{weak}\) | current delivered by the weak pull-up | A |
| \(dV/dt\) | rate of change of the bus voltage during the slot | V/s |

For \(C=6\) nF, \(V_{DD}=5\) V, and \(V_{min}=3\) V, \(Q=12\) nC. Over 60 µs
the average is 200 µA. A DS18B20 conversion draws about 1.5 mA, 7.5 times that
budget. A 1 kΩ strong pull-up to 5 V delivers \((5-3)/1\,\text{k}=2\) mA at the
3 V minimum, 0.5 mA above the load. Without it the 1.3 mA deficit droops the
6 nF at 216.7 kV/s, so the 2 V headroom is gone in 9.2 µs. The calculation is
worst-case: full slot low, full 2 V usable.

#### The ROM search as a binary tree

Every device has a 64-bit ROM: an 8-bit family code, a 48-bit serial number, and
an 8-bit CRC. The search reads two bits per position: each device sends its ROM
bit and its complement. The bus is wired-AND, so the master sees the AND of
first bits and the AND of complements. If all devices have 0 the pair is (0, 1);
if all have 1 it is (1, 0); if they disagree some device pulls each line low and
the pair is (0, 0). A (1, 1) pair means no device answered. The master writes 0
or 1 to choose a branch; mismatching devices drop out for that pass.

The state is the path so far and the last discrepancy where the master chose 0.
On the next pass the master follows the same path to that position, chooses 1,
then chooses 0 at new discrepancies. When a pass finds no new discrepancy, the
tree is exhausted. The number of passes and the wire cost are

$$
P=N,
\qquad
S=192P,
\qquad
T=S(t_{slot}+t_{rec}).
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(P\) | number of search passes for \(N\) devices | pass |
| \(N\) | number of devices on the bus | device |
| \(S\) | number of 1-Wire time slots in the search | slot |
| \(192\) | 64 positions times three slots per position | slot/pass |
| \(T\) | search time on the wire | s |
| \(t_{slot}\) | one time slot | s |
| \(t_{rec}\) | recovery time between slots | s |

The factor 192 is 64 positions times three slots: read bit, read complement,
write branch. Eight devices need eight passes, 1536 slots, and 93.7 ms at 60 µs
plus 1 µs recovery. Reset, presence, and the \(0xF0\) command add about 1.5 ms
per pass, so full enumeration is about 105.7 ms. The host model counts only the
64 decisions; reset and command belong to the bus driver. The pass that finds the
last device records no new discrepancy, so exhaustion is known without a further
wire pass; the next `next()` call returns `search_exhausted` in constant time.

The devices \(281CB80100000198\), \(289A2F0400000245\), and
\(012C3D0A00000367\) are sent least-significant bit first. The first and third
differ at bit 0 (\(0x28\) has 0, \(0x01\) has 1); the first two agree through
bit 8 and differ at bit 9 (\(0x1C\) has 0, \(0x9A\) has 1). The search visits:

| Call | Last discrepancy | Path chosen | Device found |
|:--|--:|:--|:--|
| 1 | 10 | 0 at bit 9 | \(281CB80100000198\) |
| 2 | 1 | 1 at bit 9, 0 at bit 0 | \(289A2F0400000245\) |
| 3 | 0 | 1 at bit 9, 1 at bit 0 | \(012C3D0A00000367\) |
| 4 | none | no wire pass | none, `search_exhausted` |

The last discrepancy after pass 1 is bit 10 in one-based counting, position 9
zero-based. Pass 2 follows the same path, takes 1 at position 9, finds the
second \(0x28\) device, and records position 0 as its last discrepancy. Pass 3
takes 1 at both positions and finds the \(0x01\) device. That pass records no
new discrepancy, so call 4 reports exhaustion without a wire pass. The order
depends only on ROM bits, not on the order in which the devices answer.

#### LIN break, frame time, and schedule

The LIN bit time and frame time follow from the rate and the frame length:

$$
t_{bit}=\frac{1}{f_{bit}},
\qquad
t_{frame}=\left[13+1+10(2+L+1)\right]t_{bit},
\qquad
U=\frac{\sum_{i=1}^{n}(t_{frame,i}+t_{gap,i})}{T_{schedule}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{bit}\) | nominal LIN bit time | s |
| \(f_{bit}\) | LIN bit rate | bit/s |
| \(t_{frame}\) | nominal frame time from break to checksum | s |
| \(L\) | number of data bytes, 0 to 8 | byte |
| \(13\) | break length in bit times | bit |
| \(1\) | break delimiter in bit times | bit |
| \(10\) | start, eight data, and stop bits per byte | bit/byte |
| \(2\) | sync byte and protected identifier | byte |
| \(1\) | checksum byte | byte |
| \(U\) | schedule utilization | 1 |
| \(n\) | number of slots in the schedule | slot |
| \(t_{gap,i}\) | inter-frame gap before slot \(i\) | s |
| \(T_{schedule}\) | schedule period | s |

At 19.2 kbit/s, \(t_{bit}=52.083\) µs. An eight-byte frame is
\(13+1+10(2+8+1)=124\) bits, or 6.458 ms. Ten frames and ten 3 ms gaps occupy
94.58 ms, so \(U=0.9458\) and 5.42 ms (104 bits) remain. A 14-bit break adds one
bit per frame: 95.10 ms, \(U=0.9510\), still inside 100 ms; 0.52 percent is the
cost of the repair.

The break budget adds asymmetry and clock error to 13 bits. For Brno the pin
requirement is 686.600 µs, or 13.183 bits; the next integer is 14. At 9.6 kbit/s
the bit time is 104.167 µs, the 13-bit pin break is 1354.167 µs, and 4.1 µs is
0.039 bit. A 13-bit pin break gives a 1350.067 µs wire break, or 12.961 bits,
still failing the strict slave; 14 bits gives 1454.233 µs, or 13.961 bits. The
lower rate halves the relative asymmetry but does not remove it.

At 9.6 kbit/s an eight-byte frame is 12.917 ms at 13 bits and 13.021 ms at 14
bits. Ten frames and ten 3 ms gaps need 159.17 ms at 13 bits and 160.21 ms at
14 bits; neither fits 100 ms. A 100 ms schedule carries six, at 95.50 ms or
96.13 ms. The answer to a slower rate is a longer period or shorter payload,
not a shorter break.

#### LIN protected identifier and checksum

The protected identifier packs six identifier bits and two parity bits:

$$
p_0=b_0\oplus b_1\oplus b_2\oplus b_4,
\qquad
p_1=1\oplus b_1\oplus b_3\oplus b_4\oplus b_5,
\qquad
PID=id+2^6p_0+2^7p_1.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(p_0\) | even parity over identifier bits 0, 1, 2, and 4 | 1 |
| \(p_1\) | odd parity over identifier bits 1, 3, 4, and 5 | 1 |
| \(b_k\) | identifier bit \(k\), 0 or 1 | 1 |
| \(id\) | six-bit identifier, 0 to 63 | 1 |
| \(PID\) | protected identifier, 0 to 255 | 1 |

The even bit makes the XOR of its four data bits and \(p_0\) zero; the odd bit
makes the XOR of its four and \(p_1\) one. For \(0x3D\), \(p_0=1\) and \(p_1=0\),
so \(PID=0x7D\). For \(0x3C\), \(p_0=p_1=0\), so \(PID=0x3C\), the
self-protected identifier reserved for the master request. The first sixteen
identifiers encode as follows:

| Identifier | PID | Identifier | PID | Identifier | PID | Identifier | PID |
|:--|:--|:--|:--|:--|:--|:--|:--|
| \(0x00\) | \(0x80\) | \(0x04\) | \(0xC4\) | \(0x08\) | \(0x08\) | \(0x0C\) | \(0x4C\) |
| \(0x01\) | \(0xC1\) | \(0x05\) | \(0x85\) | \(0x09\) | \(0x49\) | \(0x0D\) | \(0x0D\) |
| \(0x02\) | \(0x42\) | \(0x06\) | \(0x06\) | \(0x0A\) | \(0xCA\) | \(0x0E\) | \(0x8E\) |
| \(0x03\) | \(0x03\) | \(0x07\) | \(0x47\) | \(0x0B\) | \(0x8B\) | \(0x0F\) | \(0xCF\) |

The enhanced checksum is a CRC-8 with the generator
\(x^8+x^5+x^3+x^2+x+1\), written \(0x2F\). The register starts at zero; each
byte is XORed in and shifted eight times:

$$
c\leftarrow c\oplus B,
\qquad
c\leftarrow
\begin{cases}
(2c)\oplus 0x2F, & c\ \&\ 0x80\ne 0,\\
2c, & c\ \&\ 0x80=0,
\end{cases}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(c\) | CRC-8 register state | 1 |
| \(B\) | byte fed to the CRC, PID first and then data | 1 |
| \(0x2F\) | CRC-8 generator, \(x^8+x^5+x^3+x^2+x+1\) | 1 |
| \(0x80\) | most significant bit mask | 1 |

The final value is the checksum, with no final XOR and no reflection. For the
frame \(PID=0x3C\) followed by \(01,02,03,04,05,06,07,08\), the states are:

| Byte | CRC state | Byte | CRC state |
|:--|--:|:--|--:|
| \(0x3C\) | \(0x36\) | \(0x04\) | \(0x54\) |
| \(0x01\) | \(0x10\) | \(0x05\) | \(0x67\) |
| \(0x02\) | \(0xF0\) | \(0x06\) | \(0xBA\) |
| \(0x03\) | \(0xA9\) | \(0x07\) | \(0xFA\) |
| | | \(0x08\) | \(0x86\) |

The checksum is \(0x86\). For data \(11,22,33,44\) after \(PID=0x3C\) the
states are \(0x36,0xBE,0xA6,0xDE\), so the checksum is \(0x44\). The classic
checksum, which omits the PID, gives \(0x11\); a slave expecting enhanced
rejects the frame. Protocol version is part of the frame contract, not the CRC
implementation.

#### SENT tick decode and CRC

The SENT decoder converts a measured period into a nibble with the sync pulse
as the ruler:

$$
t_{tick}=\frac{t_{sync}}{56},
\qquad
N_i=\frac{t_i}{t_{tick}}-12,
\qquad
T_{frame}=t_{tick}\left(56+\sum_{i=1}^{8}(12+N_i)\right).
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{tick}\) | transmitter tick length | s |
| \(t_{sync}\) | measured sync pulse width | s |
| \(56\) | nominal sync pulse length | tick |
| \(t_i\) | measured period of nibble \(i\) | s |
| \(N_i\) | decoded nibble value, 0 to 15 | 1 |
| \(12\) | minimum nibble period | tick |
| \(T_{frame}\) | frame time including the sync pulse | s |
| \(8\) | status, six data, and CRC nibbles | nibble |

The test periods are 56, 17, 13, 14, 15, 16, 17, 18, and 19 ticks. With a
56-tick sync, \(t_{tick}=t_{sync}/56\), and the eight periods decode to
5, 1, 2, 3, 4, 5, 6, and 7. The frame totals 185 ticks: 555 µs at 3 µs and
1.110 ms at 6 µs, exactly double.

The CRC-4 generator is \(x^4+x^3+x^2+1\) (\(0x0D\)) with seed \(0x05\). The
recurrence is

$$
c\leftarrow c\oplus N_i,
\qquad
c\leftarrow
\begin{cases}
(2c)\oplus 0x0D, & c\ \&\ 0x08\ne 0,\\
2c, & c\ \&\ 0x08=0,
\end{cases}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(c\) | CRC-4 register state | 1 |
| \(N_i\) | decoded nibble fed to the CRC | 1 |
| \(0x0D\) | CRC-4 generator, \(x^4+x^3+x^2+1\) | 1 |
| \(0x08\) | most significant bit mask | 1 |

The shift repeats four times per nibble and is masked to four bits. The states
after the seven payload nibbles are \(0x0,0xD,0x5,0x9,0x2,0x4,0x7\). The
transmitted CRC nibble is 7, so the frame is valid; changing it to 6 produces a
checksum error, not a data value.

The slow channel spreads a 16-bit short serial message over 16 fast frames:
4-bit ID, eight data bits, 4-bit CRC. The first frame sets status bit 3 and the
next 15 clear it; each frame carries one bit in status bit 2. The receiver
detects the start, shifts 16 bits, and checks the CRC. One lost frame shifts
every later bit, so the slow channel is a framing test.

### Pattern Recognition

| Cue in the failure | Mechanism | Action |
|:--|:--|:--|
| Only the last frame in a schedule is missed | the break is marginal after the transceiver's asymmetric delay | measure the break at the bus, add \(t_{fall}-t_{rise}\) and the slave's clock error, and use the next integer bit count |
| A 1-Wire device resets during a conversion or an EEPROM write | the parasitic capacitor cannot supply the active current | compute \(Q=C(V_{DD}-V_{min})\), compare \(Q/t_{slot}\) with the load, and switch the strong pull-up |
| The ROM search returns one device twice or loses a branch | the discrepancy bit or the path state was reset between passes | keep the last discrepancy, take the 1 branch there, and do not reset the search between devices |
| SENT values shift when the sensor changes its tick time | the decoder compares periods with microsecond constants | decode in ticks, calibrate from the 56-tick sync pulse, and verify the CRC after scaling |
| A LIN frame passes on one ECU and fails on another | one node uses the classic checksum and the other the enhanced checksum | include the protected identifier in the CRC-8/0x2F and make the protocol version explicit |
| A 1-Wire bus works on the bench and fails on a long cable | cable capacitance and device input capacitance increase the discharge | budget the network capacitance, shorten the cable, reduce the device count, or lower the slot time |

### Structured Diagrams

#### 1-Wire reset, presence, and time slots

```text
Reset and presence (not to scale)

master   high  low for at least 480 us       release, sample at 70 us
         ____  ___________________________  ___________________________
bus   ___|    ||                           ||                           |___
             ||                           ||___________________________|
             <------- 480 us --------------><--- 15 to 60 us ---------->
                                            slave presence pulse, 60 to 240 us
```

```text
Write and read slots (one slot = 60 us, recovery = 1 us)

write 0   ____  ____________________________________________________  ____
bus       ____||                                                    ||____
               <------------------ 60 us -------------------------->

write 1   ____  ______________  _____________________________________  ____
bus       ____||              ||                                     ||____
               <-- 1 to 15 us --><----------- remainder ------------->

read      ____  ____  _______________________________________________  ____
bus       ____||    ||                                               ||____
               <1 us><------ master samples at 15 us --------------->
```

#### LIN frame on the wire

```text
Break          Delimiter   Sync 0x55            PID              Data 1 to 8      Checksum
dominant 13+   recessive   0 1 0 1 0 1 0 1      six bits + 2     8 bits each      8 bits
______________|__________|___________________|________________|________________|__________
<-- 13 bits --><-- 1 bit -><----- 10 bits ----><--- 10 bits ---><-- 10L bits ---><- 10 bits ->
```

#### SENT frame and nibble timing

```text
Sync 56 ticks   Status   Data 0   Data 1   Data 2   Data 3   Data 4   Data 5   CRC
|<-- 56 ------>|<12+N0->|<12+N1->|<12+N2->|<12+N3->|<12+N4->|<12+N5->|<12+N6->|<12+N7->|

One nibble period, measured falling edge to falling edge:

falling edge                                                        falling edge
     |                                                                     |
     |<---------------------- (12 + N) ticks ----------------------------->|
     |<-- low >= 5 ticks -->|<----------- high ----------->|
```

#### Bit-level layouts

| Bits | Field | Reset | Access | Description |
|:--|:--|:--|:--|:--|
| 63:56 | family code | \(0x00\) | R | device family, 1-Wire |
| 55:8 | serial number | 0 | R | 48-bit unique serial |
| 7:0 | CRC-8 | 0 | R | CRC over bits 63:8, polynomial \(0x31\) reflected |

| Bits | Field | Reset | Access | Description |
|:--|:--|:--|:--|:--|
| 5:0 | identifier | 0 | R/W | LIN frame identifier, 0 to 63 |
| 6 | \(p_0\) | 0 | R | even parity over identifier bits 0, 1, 2, 4 |
| 7 | \(p_1\) | 0 | R | odd parity over identifier bits 1, 3, 4, 5 |

| Byte | Field | Length | Description |
|:--|:--|--:|:--|
| break | dominant | 13+ bits | starts every header |
| delimiter | recessive | 1+ bits | separates break from sync |
| sync | \(0x55\) | 1 byte | gives five falling edges for bit-time measurement |
| PID | protected identifier | 1 byte | six identifier bits plus two parity bits |
| data | response | 0 to 8 bytes | little-endian by convention in the payload |
| checksum | enhanced CRC-8 | 1 byte | CRC-8/0x2F over PID and data |

| Period | Field | Ticks | Description |
|:--|:--|--:|:--|
| 0 | sync | 56 | tick calibration pulse |
| 1 | status | 12 to 27 | status or slow-channel bits |
| 2 to 7 | data | 12 to 27 | six data nibbles |
| 8 | CRC | 12 to 27 | CRC-4 over periods 1 to 7 |

### Implementation — Verified C++20

`OneWireRomCode` owns the 64-bit address and reflected CRC-8. `OneWireSearch`
keeps the path, last discrepancy, device table, and exhaustion flag.
`OneWirePower` turns the charge equation into integer nC and µA so a
configuration is rejected before a conversion. `LinSchedule` keeps 16 fixed
slots, computes the protected identifier and enhanced checksum, and refuses a
frame that does not fit. `SentDecoder` decodes nine tick counts, checks the sync
and nibble windows, and returns `SentFrame` only when CRC-4 agrees.

Nothing allocates, throws, uses RTTI or virtual dispatch. Every fallible
operation returns `Expected` with `OneWireError`; the precedence is deliberate.
Search checks capacity, presence, exhaustion, ROM CRC. LIN checks slot index,
identifier, length, frame time, checksum. SENT checks sync, slot, checksum,
because a receiver that cannot find the tick cannot judge a nibble, and a
nibble outside its slot is not data. Ignoring a result is a `[[nodiscard]]`
warning, not a zeroed frame.

**Footprint.** `OneWireRomCode` is 8 bytes; `OneWirePower` is 20 bytes;
`OneWireSearch` is 77 bytes (eight 8-byte ROMs, an 8-byte path, four state
bytes, and padding). `LinFrame` is 11 bytes, `LinSlot` is 20 bytes, and
`LinSchedule` is 324 bytes (16 slots plus the 32-bit baud rate). `SentFrame` is
9 bytes and `SentDecoder` has no state. These are compile-time capacities, so
the RAM cost is visible in the map file before the firmware runs.

**Cost.** `crc8()` performs 56 bit steps. `next()` reads 64 positions and
compares each participating device's prefix; with eight devices the host worst
case is 32,768 bit comparisons per pass, and \(N\) devices take \(N\) passes;
on the wire a pass costs 192 slots. `frame_at()` touches one entry, `configure()`
is bounded by eight bytes, and `decode()` by nine periods. No loop is
unbounded.

**MISRA C++:2023 rationale.** Every narrowing conversion is explicit:
`static_cast<u8>` at bit-field boundaries, `static_cast<u32>` for nanosecond
products, and `static_cast<u64>` before any product that can exceed 32 bits.
There is no pointer arithmetic, no `reinterpret_cast`, no dynamic allocation,
no exception, no RTTI, and no virtual dispatch. Register fields are plain byte
arrays, not C++ bit-fields, so layout is compiler-independent. Magic numbers are
named constants with protocol meaning: `kOneWireRomBits`,
`kOneWireCrcReflected`, `kLinBreakBits`, `kLinCrcPoly`, `kSentSlowFrames`, and
the SENT tick bounds. Each test fails if its gate is removed.

`OneWireSearch::next` walks all 64 ROM positions, resolves each discrepancy bit from the last pass, and returns `search_exhausted` after the last device. A ROM that fails its reflected CRC is refused rather than added to the table.

```cpp
@@EXCERPT:code/include/serial/ch22_onewire_lin_sent.hpp:171:224@@
```

`LinSchedule::configure` computes the protected identifier and the enhanced checksum once, at configuration time. `frame_at` refuses a frame whose nominal time is longer than its slot, because an overrun moves every later frame and truncates the next break.

```cpp
@@EXCERPT:code/include/serial/ch22_onewire_lin_sent.hpp:428:472@@
```

`SentDecoder::decode` checks the sync window, then every nibble slot, then the CRC-4. A corrupted CRC is `checksum`; a nibble outside 12..27 ticks is `slot_violation`, reported before any nibble reaches the payload.

```cpp
@@EXCERPT:code/include/serial/ch22_onewire_lin_sent.hpp:548:580@@
```

The test excerpt pins the SENT framing boundary. A frame with sync 56, status
`0x5`, data `0x1`–`0x6`, and CRC `0x7` decodes; flipping the CRC nibble to 18
is a `checksum` error rather than a data byte.

```cpp
@@EXCERPT:code/tests/test_ch22.cpp:271:293@@
```

### Lab 1 — Guided: Measure the 1-Wire charge and search two devices

Connect a 100 m cable with ten devices, or model 6 nF and a 5 V pull-up.
`OneWirePower{}.charge_nc()` returns 12 nC, `max_slave_current_ua()` 200 µA,
and `strong_pullup_current_ua()` 2 mA. With a 1.5 mA load the weak pull-up
deficit is 1.3 mA, the droop 216.7 kV/s, and the 2 V headroom is gone in 9.2 µs;
the strong pull-up covers the load with 0.5 mA to spare.

Search the ROMs \(281CB80100000198\) and \(289A2F0400000245\). The first call
returns the \(0x28,0x1C\) device, the second the \(0x28,0x9A\) device, and the
third `search_exhausted`. They differ at bit 9, so pass 1 takes 0 and pass 2
takes 1. Confirm both CRCs and `found()==2`. Insert a corrupted CRC and confirm
`rom_crc` with `found()` unchanged. On the scope, confirm the presence delay is
inside 15 to 60 µs.

### Lab 2 — Independent: Build a ten-frame LIN schedule

At 19.2 kbit/s build ten slots of eight data bytes with a 3 ms gap. Use
identifiers \(0x00\) through \(0x09\), the enhanced checksum, and \(0x2A\) in
the tenth slot. The nominal frame is 6.458 ms, the schedule 94.58 ms, and slack
5.42 ms. `break_ok()` with 13 bits, 6.0 µs, and 1.9 µs returns false; with
14 bits it returns true.

Change the transceiver to 9.0 µs falling and 4.0 µs rising. The 14-bit break
still passes, but the margin over the full budget falls from 0.817 to 0.800 bit.
Compute the largest tolerable falling delay at 19.2 kbit/s with a 0.8 percent
slow slave. At 9.6 kbit/s show ten frames need 160.21 ms with the 14-bit
break; six frames fit in 96.13 ms. Explain why shortening the break is not a
valid fix.

### Lab 3 — Challenge: Decode SENT and reassemble the slow channel

Decode \(56, 17, 13, 14, 15, 16, 17, 18, 19\). Confirm status 5, data 1–6,
CRC 7, and `checksum_ok`. Frame time is 555 µs at 3 µs/tick and 1.110 ms at
6 µs/tick, exactly double. Corrupt the CRC to 6 and expect `checksum`. Sync 44
is rejected, 45 and 67 accepted, 68 rejected. A data period of 28 returns
`slot_violation` before any checksum error.

Extend the decoder to the slow channel: collect 16 frames, require status bit 3
on the first, shift status bit 2 into a 16-bit register, check the CRC over the
4-bit ID and eight data bits, and print only on success. Drop one frame and show
the reassembled message is wrong even though each fast frame passed. Finally,
with a 60-tick sync, scale by \(60/56\) and show the same physical periods
decode to the same nibbles.

### Common Pitfalls

::: {.pitfall title="Counting the break at the pin"}
A 13-bit break at TXD is not 13 bits at the bus. The falling edge is delayed by
\(t_{fall}\), the rising by \(t_{rise}\), so the dominant pulse shrinks by
\(t_{fall}-t_{rise}\). At 19.2 kbit/s 4.1 µs is 0.079 bit, enough to cross a
strict 13-bit detector. Measure at the bus, or add asymmetry and clock error
and round up.
:::

::: {.pitfall title="Running a conversion from the weak pull-up"}
A 4.7 kΩ pull-up delivers about 1 mA at 5 V, but the 6 nF capacitor supplies
the transient: 12 nC at 2 V is 200 µA over 60 µs. A 1.5 mA conversion collapses
the rail in microseconds. Switch the strong pull-up before the conversion and
keep it on until it completes.
:::

::: {.pitfall title="Resetting the search between passes"}
The ROM search is a state machine, not a repeated read. The last discrepancy
tells the next pass where to take 1; the path below it must survive. Reset
between passes returns the first device, and ignoring the discrepancy can
revisit a leaf or skip a branch. Keep path and discrepancy, and reset only for
a new enumeration.
:::

::: {.pitfall title="Decoding SENT in microseconds"}
A SENT tick may be 3 µs to 90 µs. A decoder built on a fixed microsecond table
works on the bench and fails on the next variant. The sync pulse is the ruler:
divide by 56, convert periods to ticks, subtract 12. The CRC is computed over
decoded nibbles, so a scale error corrupts both data and checksum.
:::

### Chapter Summary

A single-wire protocol is a budget that starts at the master's pin and ends at
the slave's detector. In 1-Wire the budget is charge: \(Q=C(V_{DD}-V_{min})\),
spent at \(Q/t_{slot}\); a strong pull-up covers any current above the weak
average. In LIN it is the break: 13 bits at the bus, plus \(t_{fall}-t_{rise}\),
plus clock error, rounded up. In SENT it is the tick: the sync measures it,
each nibble is 12 plus its value, and CRC-4 proves the decode.

Brno's 13-bit pin break became 12.921 bits at the bus. Nine 11-bit detectors
accepted it; the tenth, with a 13-bit detector and \(\pm 0.8\) percent clock,
accepted only when warm. One extra bit per frame cost 52.08 µs and 0.52 percent
of the schedule, leaving 4.90 ms. A boundary measured at the wrong layer is not
a boundary. The header makes each one a constant and a test: ROM CRC, search
discrepancy, LIN parity and checksum, break budget, SENT sync and slots.

### Exercises

#### Exercise 1 — Parasitic charge and the strong pull-up

A 1-Wire network has 150 m of cable at 50 pF/m and twelve devices at 120 pF
each. The pull-up is 5 V, the slave minimum 3.0 V, the slot 60 µs, and the
conversion draws 1.8 mA. Compute \(C\), \(Q\), the average current over a slot,
and the droop rate with the weak pull-up. How long to fall from 5 V to 3 V?
Compute a 1 kΩ strong pull-up at 3 V and decide whether it carries the load.
With 2.2 kΩ, what is the maximum load at 3 V, and what minimum load still
requires the strong pull-up?

#### Exercise 2 — Three-device ROM search

Three ROMs are \(281CB80100000198\), \(289A2F0400000245\), and
\(012C3D0A00000367\). Trace the search: report every discrepancy, the branch on
each pass, the device returned, and the exhaustion pass. How many passes and
slots at 60 µs plus 1 µs recovery? What happens if the master resets and issues
Search ROM between passes 1 and 2? What if it always chooses 0 and never records
the discrepancy?

#### Exercise 3 — LIN protected identifier and enhanced checksum

For \(0x0F\), \(0x2A\), and \(0x3C\) compute the parity bits and PID, and
verify each with the parity check. Compute the enhanced checksum for \(PID=0x3C\)
with \(11,22,33,44\), and the classic checksum without the PID. Why do they
differ? Flip bit 2 of the first data byte and show the first CRC state that
changes. Which identifier is self-protected, and why is that useful for a
master request?

#### Exercise 4 — Break and schedule at two rates

A 19.2 kbit/s master runs ten eight-byte frames in 100 ms with 3 ms gaps. The
transceiver has 6.0 µs falling and 1.9 µs rising delay; the strictest slave has
\(\pm 0.8\) percent RC clock. Compute the 13-bit pin break, the wire break, the
slow and fast slave measurements, and the minimum integer pin break. Compute
utilization with 13 and 14 bits. Repeat at 9.6 kbit/s and show whether ten
frames fit.

#### Exercise 5 — SENT decode, CRC, and the slow channel

Decode \(56, 17, 13, 14, 15, 16, 17, 18, 19\): report status, data, CRC, and
frame time at 3 and 6 µs. Compute the CRC-4 state after each payload nibble.
Change the CRC nibble to 6 and report the error. A slow message has ID \(0xA\),
data \(0x5C\), and CRC \(0xF\), with the three nibbles processed in the order
ID, data high, data low over 16 frames with status bit 3 start and bit 2 data.
Show the shift order and what happens if frame 7 is lost. Calibrate a 60-tick
sync: give the scale factor and normalized counts.

### Connections

Chapter 18's UART framing gives the start-bit sampling model that LIN reuses
for its sync byte and byte fields; this chapter adds the break and the
protected identifier above that model. Chapter 19's silent-interval timer is
the same "the boundary is a measurement, not a byte" lesson applied to Modbus
RTU; the LIN schedule is the same lesson applied to a periodic table. Chapter
21's open-drain I2C bus shares the wired-AND topology with 1-Wire, but I2C
keeps a clock line and can stretch it, while 1-Wire derives the slot from the
master's edge. Chapter 20's SPI bus is the opposite trade: a dedicated clock
makes the sample point explicit, but it costs two wires and a chip select.

Forward, Chapter 23's PROFIBUS DP and PA fieldbuses reuse the RS-485 physical
layer and the schedule discipline that LIN compresses into a single wire.
Chapter 33's FlexRay is the time-triggered schedule taken to a fault-tolerant
multi-channel bus. Chapter 35's black-channel safety analysis treats the LIN
checksum, the 1-Wire ROM CRC, and the SENT CRC-4 as the first line of defense
and asks what happens when the checksum itself is the fault. Appendix D's
comparison matrix places the three protocols beside CAN, I2C, and SPI by wire
count, rate, and error detection.