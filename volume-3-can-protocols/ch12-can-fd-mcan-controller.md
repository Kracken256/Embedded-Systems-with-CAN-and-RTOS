## CAN FD, M_CAN Controller

::: {.chaptermeta}
Chapter 12 of 37 · Volume III · test_ch12
:::

At 03:40 on a February night, the winder drive at the Hallsta mill stopped for
the fourth time in a week. The line had been converted from classic CAN to CAN
FD: eight 64-byte frames per 2 ms cycle. The 8-byte
qualification frames ran perfectly. Every 64-byte frame was rejected with a
CRC error, and the drive counted retransmissions until the cycle overran. The
oscilloscope showed a clean 2 µs bit in the arbitration phase and, after the
BRS edge, a bit that was still 2 µs wide. The receiver was configured for
500 ns. Nobody had changed the cable, the transceiver, or the terminator. The
controller had been told, in a register write that raised no error, that its
fast data phase was four times slower than the receiver expected.

::: {.patterncard title="The frame contract"}
An FD frame is one contract expressed in four places: the format bits (FDF,
BRS, DLC), the payload length, the CRC sequence and its fixed stuff bits, and
the bit timing of the phase that carries them. The frame is valid only when all
four are derived from the same payload and the same kernel clock. A controller
that derives any one of them from a second source will fail CRC before it fails
the bus.
:::

### Learning Objectives

By the end of this chapter you will be able to:

1. Configure both phases from one kernel clock, and show why a data
   prescaler copied from the nominal phase cannot close.
2. Encode and decode `NBTP`, `DBTP`, and `TDCR`, including the separate
   `DBRP` field and the TDC offset.
3. Partition the 848-byte RAM and convert byte offsets to word addresses.
4. Derive the CRC field length from the payload length, including the 17/21
   selection, fixed stuff bits, and Gray-coded stuff count.
5. Implement standard and extended filtering with XIDAM and first-match
   semantics, and explain why element order is policy.
6. Validate a transmit frame, arbitrate a queue by identifier, and predict
   an FD frame duration with and without BRS.

### The Problem

The Hallsta winder failed because every FD bring-up treated `DBTP` as a copy of
`NBTP`. The integration
helper had one function, `set_bit_timing(rate, prescaler, tseg1, tseg2)`, and
it wrote the same prescaler field into both registers. For the nominal phase, a 160 MHz clock, prescaler 16, and 20 quanta per bit
produce 500 kbit/s. For the data phase, the same clock, prescaler 4, and 20
quanta produce 2 Mbit/s. The helper wrote 16 into `DBRP` as well, so the data
phase ran at 500 kbit/s. The write was accepted because 16 is a legal
five-bit field.

The receiver had been configured correctly for 2 Mbit/s. A CAN FD
receiver does not discover the transmitter's timing from the frame; it samples
the data phase with its own `DBTP`. When the tuples disagree, the bits after
the BRS edge arrive four times slower than the receiver expects. The receiver samples each bit four times and walks across a boundary. Destuffing produces a different bit sequence, the CRC calculator consumes it,
and the check fails. The controller reports `LEC = 6` and `DLEC = 6` even though the signal is
clean. The CRC error is a symptom; the fault is the phase timing.

The arithmetic separates the symptom from the cause. A 64-byte FD frame with a 21-bit CRC has a data phase
of 550 bits: five control bits, 512 payload bits, and a 33-bit CRC field. At 500 ns per data bit the phase takes 275 µs; at 2 µs it takes 1,100 µs. Add the 52 µs arbitration phase at 500 kbit/s and the frame grows from 327 µs
to 1,152 µs. The cycle had budgeted
327 µs for the frame and 2 ms for the loop; the defect consumed 3.5 times the
budget. The bus was not electrically broken. One phase of one frame was timed by a
number copied from another phase.

A second defect surfaced in the postmortem. `TDCR` was zero while
`DBTP.TDC` was set, so the secondary sample point sat at the measured loop
delay rather than near mid-bit. At 2 Mbit/s a 120 ns loop is 4.8 mtq; the
useful point is around 10 mtq. The transmitter compared its data too early, so a data-phase bit error could
be missed. Both defects treated the data phase as an afterthought.

### The Solution

The solution is a configuration type that cannot hold the inconsistent state.
`FdcanConfig` carries both timings, the FD and BRS enables, and the TDC fields
in one aggregate. Its `validate()` function applies
the constraints in a fixed order: the nominal tuple must close on its clock;
BRS requires FD; the TDC fields must fit their seven-bit encodings; the data
tuple must close on its own clock; the two tuples must name the same clock; the
data rate must not be below the nominal rate; and when BRS is enabled the data
rate must be strictly faster. The order is deliberate: it reports the first constraint to change, not the
last one that failed.

The running example is 160 MHz, 500 kbit/s nominal, 2 Mbit/s data. The
nominal tuple is 16 quanta of 100 ns at a 75 percent sample point, encoded as
`NBTP = 0x060F_0D04`. The data tuple is 20 quanta of 25 ns at the same sample
point, encoded as `DBTP = 0x0083_0D43`. The fields do not overlap: `NSJW` is
bits 31:25 of `NBTP`, `DSJW` bits 3:0 of `DBTP`; `NBRP` is bits 24:16,
`DBRP` bits 20:16. A helper that writes one register from the other erases
the distinction the hardware exists to express.

Three further layers make the contract executable. `MessageRam::validate()` refuses a partition whose sections overlap, whose
starts are misaligned, or whose last element exceeds 848 bytes. `AcceptanceFilter` keeps the standard and extended lists separate, applies
XIDAM only to range filters, and stops at the first match. `FdcanDriver::transmit()`
refuses a classic-format frame that claims an FD length, an FD frame that
claims to be remote, an FD frame on an instance without `FDOE`, and a BRS
frame on an instance without `BRSE`. Each refusal is an `Expected` value with
a named error.

The CRC helpers close the last gap. `crc_bits_for_payload()` selects 17 bits
for up to 16 bytes and 21 bits above that; `fixed_stuff_bits_for_payload()`
returns six or seven; `crc_field_bits_for_payload()` adds the 4-bit stuff
count and the delimiter. `frame_duration_ns()` combines those numbers with the
two bit rates to predict the frame time before it is transmitted. The test
asserts the prediction for 8, 16, and 64 bytes, with and without BRS. A timing error that appeared as a CRC counter is now a rejected configuration.

### Theoretical Foundations & Hardware Architecture

#### The instance and its memory

The STM32G4 FDCAN1 register block begins at `0x4000_6400` and its message RAM
at `0x4000_A400`. The register block is 236 bytes; the RAM is 848 bytes, or
212 words, followed by a four-byte gap before FDCAN2's RAM. They are separate
hardware: the registers are the control surface; the RAM is the buffer array
the controller reads and writes without CPU involvement. A driver that
writes a C++ object into the RAM produces elements the peripheral cannot read.

Initialisation is a mode transition, not a list of writes. Set `CCCR.INIT`,
wait until it reads back as one, set `CCCR.CCE`, then write `NBTP`, `DBTP`,
and `TDCR`; partition the RAM and write the start addresses; write the filters
and set `LSS`/`LSE`; configure `RXGFC`; clear `CCE`, clear `INIT`, and wait for
normal mode. Writes outside `INIT` + `CCE` are ignored without error, so a
bring-up that skips the transition can pass a readback and still use the reset
timing.

#### Two phases, one frame

An FD frame begins with the arbitration phase at the nominal rate: SOF,
identifier, RTR, IDE, FDF, reserved bit, and BRS, which is 17 bits for an
11-bit identifier and 36 for a 29-bit identifier. BRS is transmitted at the
nominal rate; the switch happens after it, so ESI, the four DLC bits, the
payload, and the CRC field run fast. The switch back happens at the CRC
delimiter, transmitted at the nominal rate with ACK and EOF. A receiver that
samples the delimiter at the data rate places it one bit early and rejects the
frame at the form check.

Without BRS the whole frame runs at nominal; it is still FD, with FDF set,
the FD CRC, and a DLC that may exceed eight. With BRS but `BRSE = 0` the
controller transmits the BRS bit without switching; the frame is legal and
slow. FD format and bit-rate switching are two enable bits.

#### The CRC field is not a constant

Classic CAN protects up to eight bytes with a 15-bit CRC and one delimiter.
FD uses 17 bits up to 16 bytes and 21 above, and inserts a 4-bit stuff count,
one delimiter, and fixed stuff bits before the sequence. The stuff count is
the number of dynamic stuff bits modulo eight, Gray coded with even parity.
The fixed bits guarantee edges even when the sequence is run-length friendly.
The field is 28 bits with a 17-bit CRC and 33 with a 21-bit CRC.

The CRC is computed over SOF through the data field, excluding the delimiter
and removing stuff bits. The receiver repeats the calculation on the
destuffed bits. A timing error therefore surfaces as a CRC error: the
destuffer sees a different stream. The error code names the last check that
failed, not the first cause.

#### DLC is a code, not a length

The four DLC bits encode 0 through 8 directly; codes 9 through 15 encode 12,
16, 20, 24, 32, 48, and 64. A 64-byte frame carries `DLC = 15`, a 12-byte
frame `DLC = 9`. Writing a byte count works only to eight; above that it
truncates the payload or claims a length never loaded. The controller pads a
short transmit payload with `0xCC` up to the encoded length.

#### Message RAM is a partitioned array

The RAM holds six sections in order: standard filters, extended filters,
Rx FIFO 0, Rx FIFO 1, the Tx event FIFO, and the Tx buffers. A standard filter
is one 32-bit word; an extended filter two; an Rx or Tx element eighteen; a
Tx event two. The STM32G4 reset partition is 28 standard, 8 extended, 3 per Rx
FIFO, 3 Tx events, and 3 Tx buffers. The starts are `0x000`, `0x070`, `0x0B0`,
`0x188`, `0x260`, and `0x278`; the end is `0x350`.

The start registers hold word addresses, not byte offsets. A section at byte
`0x0B0` is programmed as `0x2C`. The conversion is exact because every element
is a multiple of four and every start is aligned. Writing the byte offset
places the section four times too far, inside the next section; the controller
then reads filter elements from Rx data.

#### Acceptance is a scan with a policy

The lists are scanned from element zero and stop at the first enabled match. A standard element is a range, two identifiers, or an
identifier-and-mask comparison; an extended element adds range without XIDAM.
`XIDAM` masks the received extended identifier before a range comparison; it
is not applied to dual-ID or classic extended elements, nor to standard
identifiers. An extended element is disabled by `EFEC = 000` or `111`, not by
`EFT`: `EFT = 11` is range without XIDAM, and treating it as disabled drops an
active filter.

If nothing matches, `RXGFC.ANFS` and `ANFE` route the frame to FIFO 0, FIFO 1,
or reject. Element order is policy: overlapping elements do not combine; the
lower index wins.

#### The transmit path and the secondary sample point

A Tx element carries the identifier, format bits, DLC code, and marker in two
32-bit words. `TXBC.TFQM` selects FIFO or queue mode; in queue mode the lowest
identifier wins and ties keep request order. The Tx event FIFO records the
identifier, DLC, FD and BRS flags, and a 16-bit timestamp for each transmitted
frame; it proves the frame left the controller.

At useful FD rates the transceiver loop delay is a significant fraction of a
bit. The controller compares delayed transmit data with received data at a
secondary sample point positioned by `TDCR.TDCO` after the measured delay.
Measurement starts at the falling edge from FDF to the reserved bit and stops
when it arrives at the receive pin. Compensation is disabled during
arbitration; in the data phase it detects bit errors in a transmitter whose
own signal has not returned. The data phase ends at the CRC delimiter sample
point.

### Mathematical Derivation

#### Payload length from the DLC code

Let \(c\) be the four-bit DLC code and \(n\) the number of payload bytes. The
lower eight codes are the length; the upper seven are the non-linear FD
extension:

$$
n(c) =
\begin{cases}
c, & 0 \le c \le 8, \\
12,\,16,\,20,\,24,\,32,\,48,\,64, & 9 \le c \le 15.
\end{cases}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(c\) | DLC code, `DLC[3:0]` | 1 |
| \(n\) | payload bytes carried by the frame | byte |

The mapping is non-linear because the four-bit field has 16 states and the
standard reserves those that would describe 9, 10, 11, 13, 14, 15, and
beyond 64. A 12-byte frame carries code 9, not 12. The driver derives both
\(n\) and the code from the same `Dlc` enumerator.

#### CRC field length

The CRC sequence length is selected by the payload length:

$$
r(n) =
\begin{cases}
17, & n \le 16, \\
21, & n > 16.
\end{cases}
$$

The fixed stuff bits are inserted at the start of the CRC field and after
every fourth bit of the stuff count plus sequence. The count is therefore

$$
s(n) = 1 + \left\lfloor \frac{4 + r(n)}{4} \right\rfloor,
$$

and the complete CRC field, including the 4-bit stuff count and the one-bit
delimiter, is

$$
b_{\mathrm{CRC}}(n) = 4 + r(n) + 1 + s(n).
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(r\) | CRC sequence length, 17 or 21 | bit |
| \(s\) | fixed stuff bits in the CRC field | bit |
| \(b_{\mathrm{CRC}}\) | complete CRC field | bit |

For \(n \le 16\): \(r = 17\), \(s = 1 + \lfloor 21/4 \rfloor = 6\), and
\(b_{\mathrm{CRC}} = 4 + 17 + 1 + 6 = 28\). For \(n > 16\): \(r = 21\),
\(s = 1 + \lfloor 25/4 \rfloor = 7\), and
\(b_{\mathrm{CRC}} = 4 + 21 + 1 + 7 = 33\). The 5-bit difference is the
reason a 64-byte frame's data phase is 550 bits rather than 545. The driver's
`crc_bits_for_payload()`, `fixed_stuff_bits_for_payload()`, and
`crc_field_bits_for_payload()` are these three equations, and the test pins
both branches.

#### FD frame duration

Split the frame at the BRS bit and at the CRC delimiter. In the BRS case the
arbitration phase and the footer run at the nominal rate, and the data phase
runs at the data rate:

$$
T_{\mathrm{frame}} =
\frac{N_{\mathrm{arb}}}{f_{\mathrm{nom}}}
+ \frac{N_{\mathrm{data}}}{f_{\mathrm{data}}}
+ \frac{N_{\mathrm{ftr}}}{f_{\mathrm{nom}}},
$$

where

$$
N_{\mathrm{arb}} =
\begin{cases}
17, & \text{11-bit identifier}, \\
36, & \text{29-bit identifier},
\end{cases}
\qquad
N_{\mathrm{data}} = 5 + 8n + b_{\mathrm{CRC}}(n),
\qquad
N_{\mathrm{ftr}} = 9.
$$

The five data-phase control bits are ESI, the four DLC bits, and the CRC
delimiter is inside \(b_{\mathrm{CRC}}\); the footer is the two ACK bits and
the seven EOF bits. Without BRS the whole frame runs at the nominal rate and
the header counts the same five control bits plus the footer:

$$
T_{\mathrm{frame}} =
\frac{N_{\mathrm{hdr}} + 8n + b_{\mathrm{CRC}}(n)}{f_{\mathrm{nom}}},
\qquad
N_{\mathrm{hdr}} =
\begin{cases}
31, & \text{11-bit identifier}, \\
50, & \text{29-bit identifier}.
\end{cases}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\mathrm{frame}}\) | frame duration, dynamic stuffing excluded | s |
| \(N_{\mathrm{arb}}\) | nominal-rate bits before the data phase | bit |
| \(N_{\mathrm{data}}\) | data-rate bits from ESI through the CRC field | bit |
| \(N_{\mathrm{ftr}}\) | nominal-rate bits after the CRC field | bit |
| \(N_{\mathrm{hdr}}\) | all nominal-rate bits when BRS is off | bit |
| \(f_{\mathrm{nom}}\) | nominal bit rate | bit/s |
| \(f_{\mathrm{data}}\) | data bit rate | bit/s |

For the running example, \(f_{\mathrm{nom}} = 500\) kbit/s and
\(f_{\mathrm{data}} = 2\) Mbit/s. A standard 64-byte frame with BRS has
\(N_{\mathrm{arb}} = 17\), \(N_{\mathrm{data}} = 5 + 512 + 33 = 550\), and
\(N_{\mathrm{ftr}} = 9\):

$$
T = \frac{17}{500\,000} + \frac{550}{2\,000\,000} + \frac{9}{500\,000}
= 34\,\mu s + 275\,\mu s + 18\,\mu s = 327\,\mu s.
$$

Without BRS the same frame has \(31 + 512 + 33 = 576\) nominal bits, so
\(T = 576/500\,000 = 1{,}152\,\mu s\). The two numbers are the intended and
observed frame times of the Hallsta failure, before retransmission. With a
29-bit identifier the arbitration phase adds 19 nominal bits, and the same
64-byte frame takes \(365\,\mu s\) with BRS and \(1{,}190\,\mu s\) without.

#### Message-RAM partition arithmetic

Let \(o_k\) be the byte offset of section \(k\), \(c_k\) its element count, and
\(s_k\) its element size. The six sections are ordered, so the next start is
the previous start plus the previous section's footprint:

$$
o_{k+1} = o_k + c_k s_k, \qquad k = 0,\ldots,5.
$$

A layout is valid when every start is word aligned, no section starts before
the previous section ends, and the last section fits the instance:

$$
o_k \operatorname{mod} 4 = 0,
\qquad
o_k \ge o_{k-1} + c_{k-1} s_{k-1},
\qquad
o_k + c_k s_k \le 848.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(o_k\) | byte offset of section \(k\) | byte |
| \(c_k\) | element count of section \(k\) | element |
| \(s_k\) | element size of section \(k\) | byte |
| \(848\) | message RAM bytes in one STM32G4 instance | byte |

With \(c = (28, 8, 3, 3, 3, 3)\) and \(s = (4, 8, 72, 72, 8, 72)\), the
starts are \(0, 112, 176, 392, 608, 632\), and the end is \(848\). In
hexadecimal: \(0x000, 0x070, 0x0B0, 0x188, 0x260, 0x278, 0x350\). The start
register values are these offsets divided by four: \(0x00, 0x1C, 0x2C, 0x62,
0x98, 0x9E\). The default partition in the header and the test is exactly this
sequence. A partition that moves Rx FIFO 1 to \(0x0B0\) overlaps Rx FIFO 0 and
fails the second inequality; a start at \(0x0B2\) fails the alignment
condition; a Tx buffer start at \(0x2F0\) leaves only 96 bytes for three
72-byte elements and fails the capacity condition.

#### The BRS timing boundary

The data-phase quantum is set by the data prescaler, not the nominal one:

$$
t_{q,\mathrm{data}} = \frac{\mathrm{DBRP}+1}{f_{\mathrm{ker}}},
\qquad
t_{\mathrm{bit,data}} = N_{\mathrm{data}} \, t_{q,\mathrm{data}}.
$$

The integer that produces a requested data rate at a chosen quantum count is

$$
\mathrm{DBRP} =
\frac{f_{\mathrm{ker}}}{f_{\mathrm{data}} N_{\mathrm{data}}} - 1.
$$

For \(f_{\mathrm{ker}} = 160\) MHz, \(f_{\mathrm{data}} = 2\) Mbit/s, and
\(N_{\mathrm{data}} = 20\), \(\mathrm{DBRP} = 3\). The copied nominal field is
15, which produces \(160/(16 \times 20) = 500\) kbit/s. The division must be exact; otherwise the search moves to another quantum
count. This is Chapter 11's integer-closure condition applied to the second
phase.

The secondary sample point is the sum of the measured loop delay and the
programmed offset, rounded down to the next mtq:

$$
t_{\mathrm{SSP}} = t_{\mathrm{loop}} + \mathrm{TDCO}\, t_{q,\mathrm{data}},
$$

and it must satisfy

$$
t_{\mathrm{SSP}} < 6\, t_{\mathrm{bit,data}},
\qquad
t_{\mathrm{SSP}} \le 127\, t_{q,\mathrm{data}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{q,\mathrm{data}}\) | data-phase time quantum | s |
| \(t_{\mathrm{bit,data}}\) | data-phase bit time | s |
| \(f_{\mathrm{ker}}\) | kernel clock | Hz |
| \(\mathrm{DBRP}\) | data prescaler field | 1 |
| \(t_{\mathrm{loop}}\) | measured TX-to-RX loop delay | s |
| \(\mathrm{TDCO}\) | delay compensation offset, in mtq | mtq |
| \(t_{\mathrm{SSP}}\) | secondary sample point | s |

At 2 Mbit/s, \(t_{\mathrm{bit,data}} = 500\) ns, so the six-bit limit is
3,000 ns, or 120 mtq. The 127-mtq cap is 3,175 ns and is therefore not the
binding constraint at this rate. If the loop delay is 120 ns, the offset that
places the secondary sample point at half a bit is
\(\mathrm{TDCO} = \lfloor(250 - 120)/25\rfloor = 5\). The reset value zero
places it at 120 ns, only 4.8 mtq into the bit. The Hallsta transmitter was
therefore checking its own data before the receiver could have sampled it.

### Pattern Recognition

| Cue in the failure report | Mechanism to inspect |
|:--|:--|
| CRC errors only on frames longer than eight bytes | `DBTP` data timing or the FD CRC field length; the classic CRC path is still selected |
| The bit width on the scope does not change at BRS | `DBRP` copied from `NBRP`, `CCCR.BRSE` clear, or a write outside `INIT` + `CCE` |
| One node rejects a frame all other nodes accept | that node's kernel clock, `DBTP`, or `TDCR` differs; FD timing is not negotiated on the bus |
| Form error at the CRC delimiter | switch-back boundary wrong; the receiver samples the delimiter at the data rate |
| 12 bytes sent but the receiver expects 32 | DLC code written as a byte count; code 9 means 12, code 12 means 32 |
| Filters change behaviour after a RAM repartition | byte offset written where a word address belongs, or `LSS`/`LSE` larger than the region |
| An extended range filter never matches | `XIDAM` masks the bit the range depends on, or `EFT = 11` was mistaken for disabled |
| A queued frame never appears on the bus | buffer armed before its header was written, or `TXBC.TFQM` selects the wrong queue mode |
| No Tx event for a frame that did leave | Tx event FIFO not enabled or its start address outside the partition |
| Data-phase bit errors at high rate but a clean arbitration phase | `TDCR.TDCO` at zero, `TDC` off, or the transceiver loop delay outside the six-bit budget |

### Structured Diagrams & Register Maps

The frame timeline separates the two rates at the BRS bit and at the CRC
delimiter. The numbers are the running example: 500 kbit/s nominal,
2 Mbit/s data, standard identifier, 64-byte payload.

```text
 SOF  identifier  RTR IDE FDF res BRS | ESI DLC  payload (64 B)      CRC field            | ACK ACKdel EOF
  1      11       1   1   1   1   1   |  1   4    512 bits            4+21+1+7 = 33 bits  |  1    1     7
 <----------- 17 nominal bits ------->|<---------------- 550 data bits ------------------->|<-- 9 nominal bits -->
 500 kbit/s                            | 2 Mbit/s                                            | 500 kbit/s
                                      ^                                                    ^
                                  switch to data rate                              switch back to nominal
```

The CRC field itself has a fixed structure. The stuff count is Gray coded
with even parity; the fixed stuff bits are inserted at the start and after
every fourth bit of the count plus sequence.

```text
 CRC field, 21-bit sequence (payload > 16 bytes)
+-------------+---------------------+-----------+-----------------------------+
| stuff count | CRC sequence        | delimiter | fixed stuff bits            |
| 4 bits      | 21 bits             | 1 bit     | 1 + floor((4+21)/4) = 7     |
+-------------+---------------------+-----------+-----------------------------+
 total = 4 + 21 + 1 + 7 = 33 bits
```

The message RAM is one contiguous 848-byte array. The six sections are
separated by gaps that belong to no section; the start registers point at the
first word of each section.

```text
 byte offset   0x000   0x070   0x0B0      0x188      0x260  0x278      0x350
               |       |       |          |          |      |          |
               v       v       v          v          v      v          v
+--------------+-------+-------+----------+----------+------+----------+
| std filters  | ext   | RxFIFO0| RxFIFO1  | Tx event | Tx buffers        |
| 28 x 4 B     | 8 x 8 | 3 x 72 | 3 x 72   | 3 x 8    | 3 x 72            |
+--------------+-------+-------+----------+----------+------+----------+
 112 B          64 B    216 B    216 B      24 B     216 B      total 848 B
 word address  0x00    0x1C    0x2C       0x62       0x98   0x9E
```

The control registers that govern the contract are small enough to read as
bit maps. `CCCR` decides whether FD and BRS exist at all; `DBTP` and `TDCR`
decide how fast the data phase runs and where it is sampled.

| Register | Bits | Field | Meaning |
|:--|:--|:--|:--|
| `CCCR` | 0 | `INIT` | Initialisation mode; configuration writes accepted |
| `CCCR` | 1 | `CCE` | Configuration change enable; required with `INIT` |
| `CCCR` | 8 | `FDOE` | CAN FD operation enable |
| `CCCR` | 9 | `BRSE` | Bit-rate switching enable; requires `FDOE` |
| `CCCR` | 14 | `TXP` | Transmit pause |
| `CCCR` | 15 | `NISO` | Non-ISO operation |
| `DBTP` | 3:0 | `DSJW` | Data jump width, minus one |
| `DBTP` | 7:4 | `DTSEG2` | Data phase segment 2, minus one |
| `DBTP` | 12:8 | `DTSEG1` | Data phase segment 1, minus one |
| `DBTP` | 20:16 | `DBRP` | Data prescaler, minus one; separate from `NBRP` |
| `DBTP` | 23 | `TDC` | Transmitter delay compensation enable |
| `TDCR` | 6:0 | `TDCF` | Minimum secondary sample point, in mtq |
| `TDCR` | 14:8 | `TDCO` | Delay compensation offset, in mtq |

`RXGFC` decides what happens to a frame that matches no filter, and `TXBC`
and `TXFQS` expose the transmit queue. The status register is read-only; the
queue position fields are the ones a driver polls before it writes a buffer.

| Register | Bits | Field | Meaning |
|:--|:--|:--|:--|
| `RXGFC` | 0 | `RRFE` | Reject remote standard frames |
| `RXGFC` | 1 | `RRFS` | Reject remote extended frames |
| `RXGFC` | 3:2 | `ANFE` | Non-matching extended: filter, FIFO0, FIFO1, reject |
| `RXGFC` | 5:4 | `ANFS` | Non-matching standard: same encoding |
| `RXGFC` | 8 | `F1OM` | FIFO 1 overwrite mode |
| `RXGFC` | 9 | `F0OM` | FIFO 0 overwrite mode |
| `RXGFC` | 20:16 | `LSS` | Standard filter list size |
| `RXGFC` | 27:24 | `LSE` | Extended filter list size |
| `TXBC` | 24 | `TFQM` | 0 FIFO order, 1 queue order by identifier |
| `TXFQS` | 2:0 | `TFFL` | Free Tx buffers |
| `TXFQS` | 9:8 | `TFGI` | Tx FIFO/queue put index |
| `TXFQS` | 17:16 | `TFQPI` | Tx FIFO/queue get index |
| `TXFQS` | 21 | `TFQF` | Tx FIFO/queue full |

A filter element and a Tx element are the RAM's view of the same decision.
The filter element chooses the FIFO; the Tx element carries the format bits
that the CRC contract depends on.

| Element | Bits | Field | Meaning |
|:--|:--|:--|:--|
| standard filter | 31:30 | `SFT` | 00 range, 01 dual ID, 10 classic, 11 disabled |
| standard filter | 29:27 | `SFEC` | 001 FIFO0, 010 FIFO1, 011 reject, 100-110 priority |
| standard filter | 26:16 | `SFID1` | first identifier |
| standard filter | 10:0 | `SFID2` | second identifier, upper bound, or mask |
| extended filter | 31:29 | `EFEC` | action; 000 or 111 disables the element |
| extended filter | 28:0 | `EFID1` | first identifier |
| extended filter | 31:30 | `EFT` | 00 range+XIDAM, 01 dual, 10 classic, 11 range |
| extended filter | 28:0 | `EFID2` | second identifier, bound, or mask |
| Tx element | 31 | `ESI` | error state indicator |
| Tx element | 30 | `XTD` | extended identifier |
| Tx element | 29 | `RTR` | remote transmission request |
| Tx element | 28:0 | `ID` | identifier, standard ID left-aligned at 28:18 |
| Tx element | 31:24 | `MM` | message marker |
| Tx element | 21 | `FDF` | FD format |
| Tx element | 20 | `BRS` | bit-rate switch |
| Tx element | 19:16 | `DLC` | DLC code, not a byte count |

### Implementation — Verified C++20

The header defines four public types. `FdcanConfig` is an aggregate of two
`BitTiming` tuples, three mode flags, and two TDC fields; `validate()` rejects
it. `MessageRam` is constants plus `element_bytes()` and `validate()`.
`AcceptanceFilter` owns two fixed arrays and returns `Match` by value.
`FdcanDriver` owns the configuration, layout, filter, three Tx slots, three
events, and two three-element Rx FIFOs.

Every capacity is fixed: 28 standard filters, 8 extended, 3 Tx buffers, 3 Tx
events, and 3 elements per Rx FIFO. The filter scan examines at most 28 or 8
elements, arbitration 3, and RAM validation 6. Storage is 1,176 bytes for
`FdcanDriver`, 272 for `AcceptanceFilter`, 80 for a `Frame`, and 12 for a
`TxEvent`. At `-Os` the harness produces 2,189 bytes of `.text`, zero `.data`,
and zero `.bss`.

Every narrowing conversion is a named `static_cast`, the enumerations have
fixed underlying types, ring arithmetic stays inside the array, and DLC and
filter indices are checked before use. Every fallible operation returns
`Expected`; the CRC helpers use `u32` intermediates so the stuff-count sum
cannot overflow. Remaining magic numbers are named constants: 848,
`kMaxPayload`, the section counts, and the RM0440 bit positions.

`FdcanConfig::validate()` refuses a data phase that does not close on the
nominal clock, a data rate below nominal, BRS without FD, and a TDC offset
outside the seven-bit field; the `NBTP`, `DBTP`, and `TDCR` encoders are pure
functions of that aggregate.

```cpp
@@EXCERPT:code/include/can/ch12_fdcan_driver.hpp:129:179@@
```

`frame_duration_ns()` prices the two phases separately. With BRS, the nominal
phase covers SOF through BRS and the footer, while the data phase covers ESI,
DLC, payload, and the whole CRC field. Without BRS the whole frame stays
nominal.

```cpp
@@EXCERPT:code/include/can/ch12_fdcan_driver.hpp:181:218@@
```

`MessageRam::validate()` walks the six sections in address order, rejects a
misaligned or overlapping start, and rejects a section that leaves the 848-byte
instance; 64-bit comparisons keep a forged end address from wrapping.

```cpp
@@EXCERPT:code/include/can/ch12_fdcan_driver.hpp:330:356@@
```

`AcceptanceFilter::match()` scans the extended and standard lists separately,
in ascending index order, and stops at the first enabled match, so list order
is decisive when two elements overlap.

```cpp
@@EXCERPT:code/include/can/ch12_fdcan_driver.hpp:598:646@@
```

The test rejects a data prescaler copied from the nominal phase, an overlapping
RAM partition, a classic frame that claims an FD length, and a standard filter
list that matches an extended identifier; each mutation makes the corresponding
check fail.

```cpp
@@EXCERPT:code/tests/test_ch12.cpp:464:523@@
```

### Lab 1 — Guided: Encode the two phases

Work the running example by hand before touching the header. With a 160 MHz
kernel clock and 500 kbit/s nominal, choose 20 quanta per bit: the prescaler
is \(160/(0.5 \times 20) = 16\), the quantum is 100 ns, and a 75 percent
sample point needs 15 quanta before the sample, so `NTSEG1 = 13` and
`NTSEG2 = 4` as register fields. Encode `NBTP` with `NSJW = 3`, `NBRP = 15`,
`NTSEG1 = 13`, and `NTSEG2 = 4`; the result is `0x060F_0D04`.

Repeat for 2 Mbit/s with 20 quanta: the prescaler is 4, the quantum is 25 ns,
and the same 75 percent split gives `DBRP = 3`, `DTSEG1 = 13`, `DTSEG2 = 4`,
and `DSJW = 3`. With `TDC = 1` the encoding is `0x0083_0D43`. For a 120 ns
loop delay, set `TDCO = 5` to put the secondary sample point at 245 ns, and
set `TDCF = 10` as the minimum. Encode `TDCR = 0x050A`.

Now validate the aggregate and predict the frame time. A 16-byte frame with
BRS should take \(52 + 80.5 = 132.5\,\mu s\); a 64-byte frame should take
\(52 + 275 = 327\,\mu s\). Change `DBRP` to 15 and confirm that validation
returns `invalid_data_timing` before any frame is queued. The lab is complete when the hand calculation, header encoding, and test
assertion agree.

### Lab 2 — Independent: Partition the message RAM

Start from the default counts 28, 8, 3, 3, 3, 3 and compute the six byte
offsets and their word addresses without looking at the header. Then install
the partition, add a standard range filter for `0x100`–`0x1FF` to FIFO 0, and
a standard classic filter for `0x400` with mask `0x7F0` to FIFO 1. Push
identifiers `0x150`, `0x400`, `0x500`, and `0x001` through `push_rx()` and
record where each one lands.

Change one field at a time and explain the error: move `rx1_start` to `0x0B0`
for an overlap, to `0x0B2` for misalignment, and move `tx_buffer_start` to
`0x2F0` for over-capacity. Then rebuild the partition for 20 standard
filters, 4 extended filters, 4 + 2 Rx elements, 2 Tx events, and 2 Tx
buffers. Compute the new offsets, verify the total, and program the starts. The deliverable is a table of offsets, word addresses, and the
three rejection results.

### Lab 3 — Challenge: Inject a BRS timing error

Reproduce the Hallsta failure without the mill. Copy the correct
configuration, then overwrite the data-phase prescaler with the nominal value
while leaving `f_data` at 2 Mbit/s. Run the test and record the error. Now
bypass the configuration layer deliberately: build a receiver model whose
data tuple is correct, feed it a bit stream generated with the slow tuple, and
show at which bit the sampling crosses a boundary and why the CRC check
fails. Do not merely assert that the two tuples differ; demonstrate the
mechanism.

Then add the cold corner. Set the transceiver loop delay to 350 ns, compute
the largest legal `TDCO` at 2 Mbit/s, and show that the six-bit limit, not the
127-mtq field, is reached first. Derive the data rate at which the same loop
delay becomes legal again. Finish with the detection plan: which `PSR` fields
(`TDCV`, `LEC`, `DLEC`) and counters the driver reads, and what the node does
before it retransmits. The safe response is to reduce the data
rate or repair the loop, not to clear the error counter and retry.

### Common Pitfalls

::: {.pitfall title="The copied prescaler"}
`NBRP` and `DBRP` are different fields. Copying the
nominal prescaler into `DBTP` produces a data phase that is slower by the
ratio of the two prescalers, and every frame longer than eight bytes fails
CRC at a correctly configured receiver. The fix is to derive `DBRP` from the kernel clock, data rate, and quantum
count, and let `validate()` reject the tuple. The Hallsta postmortem found the defect
in a helper without a unit test; the chapter's test now covers it.
:::

::: {.pitfall title="Configuration written outside INIT and CCE"}
A write to `NBTP`, `DBTP`, `TDCR`, or a filter start register in normal mode
does not fault. The write is ignored and the controller keeps the old value.
A bring-up that writes timing after reset, without setting `INIT` and waiting
for it to read back, can pass inspection and still run at the reset timing. Set `INIT`, poll it, set `CCE`,
write, clear `CCE`, clear `INIT`, and verify the timing registers by readback
before the first frame.
:::

::: {.pitfall title="EFT = 11 is not a disabled filter"}
`EFT` is the extended filter type, not the enable. `00` is range with XIDAM,
`01` is dual ID, `10` is classic, and `11` is range without XIDAM. All four
are usable. An extended element is disabled by `EFEC = 000` or `111`.
Treating `EFT = 11` as disabled removes a range filter the application
believes is active, and the frames it should accept fall through to the
non-matching policy. Standard elements are different: `SFT = 11` really does
disable the element.
:::

::: {.pitfall title="Byte offset in a word-address register"}
The start registers hold word addresses. A section at byte `0x0B0` is
programmed as `0x2C`, not `0x0B0`. Writing the byte offset places the section
at byte `0x2C0`, inside the Tx buffer region, and the controller reads filter
elements from transmit data. The failure looks like random acceptance, not
like an addressing error. Keep byte offsets in the layout type, convert at
the register boundary, and reject any start that is not a multiple of four.
:::

### Chapter Summary

An FD frame is a contract among four representations: the format bits, the
DLC code, the CRC field, and the timing of the phase that carries them. The
Hallsta winder failed because the fourth representation was copied from the
first phase: `DBRP` received the nominal prescaler, the data phase ran at
500 kbit/s while the receiver expected 2 Mbit/s, and the receiver reported a
CRC error that named the last check rather than the first cause. The repair
was not a better cable. It was a configuration type whose `validate()`
recomputes both bit rates from one kernel clock and refuses the tuple before
a frame is queued.

The same discipline extends through the rest of the controller. The message
RAM is a partitioned array with fixed element sizes; the start registers hold
word addresses; the filter scan stops at the first match; the Tx element
carries the DLC code, not a byte count; and the CRC field is 28 or 33 bits
depending on the payload. The header makes each of those statements
executable. `frame_duration_ns()` predicts 327 µs for a 64-byte frame with
BRS and 1,152 µs without it, and the test pins both numbers. `transmit()`
refuses a classic frame with an FD length, because only the FD CRC covers
more than eight bytes. At the cold corner, `TDCR` positions the secondary
sample point inside the six-bit budget; at the reset value, the transmitter
checks its own data too early to be meaningful.

The chapter's code is 2,189 bytes of `.text` and no static data for the
complete host harness, with a 1,176-byte driver object. Those numbers are
small because every capacity is compile-time and every scan has a fixed
bound.
The next chapter takes the error state that remains when a timing fault is
not caught here, and builds the gatekeeper that decides whether the node may
rejoin the bus.

### Exercises

#### Exercise 1

A node runs at 160 MHz with a 500 kbit/s nominal phase and a 2 Mbit/s data
phase, 20 quanta per bit in both phases, `NTSEG1 = 14`, `NTSEG2 = 5`,
`DTSEG1 = 14`, `DTSEG2 = 5`, and `SJW = 4`. Compute the two prescalers and
quantum times, encode `NBTP` and `DBTP` with `TDC` enabled, and derive the
frame duration for 12-byte and 32-byte standard-identifier frames with BRS
and without it. State which CRC sequence each payload selects.

#### Exercise 2

Decode these register values: `CCCR = 0x0000_0301`, `DBTP = 0x0083_0D43`,
`TDCR = 0x050A`, and `RXGFC = 0x081C_022C`. For each, name the fields, the
functional values, and the behaviour the controller will exhibit. Then state
which configuration writes are accepted in the decoded `CCCR` state and why
the FD enable may read as one while a subsequent timing write is ignored.

#### Exercise 3

A partition uses 20 standard filters, 4 extended filters, 4 elements in Rx
FIFO 0, 2 in Rx FIFO 1, 2 Tx events, and 2 Tx buffers. Compute the six
packed byte offsets, the six word addresses, and the total size. Verify the
layout with the three validation inequalities. Then find the smallest change
that makes it overlap, the smallest change that makes it exceed 848 bytes,
and the largest Tx buffer count that still fits the remaining space.

#### Exercise 4

A configuration has `fd_enabled = true`, `brs_enabled = true`, a valid
nominal tuple, a data tuple whose prescaler was copied from the nominal phase,
and a data-phase clock field of 80 MHz. `validate()` returns one error.
Identify it, then list the errors that would be returned if the faults were
removed one at a time in the order the function checks them. Explain why the
function returns an error value rather than a bool, and write the three
`CHECK` assertions that would pin this precedence in `test_ch12.cpp`.

#### Exercise 5

A trace shows a 2 µs bit in arbitration and a 2 µs bit after BRS. The
receiver is configured for 500 ns data bits and reports `DLEC = 6`; `TDCR`
reads zero and the measured loop delay is 150 ns. Diagnose the two defects,
compute the correct `DBRP`, `TDCO`, and `TDCF`, and give the two register
values that repair the link. Then write the regression assertion that fails
if either repair is reverted, and state which `PSR` field proves the
compensation is now active.

### Connections

Chapter 11 derives the nominal timing and sample-point inequalities reused
here for the data phase. Chapter 10 supplies the `Expected`
error discipline and the MISRA conversions that keep the register helpers
auditable. Chapter 9's fixed-capacity pools are the model for the Tx and Rx
queues; Chapter 4's DMA ownership rules explain why the message RAM is shared
with the controller rather than copied. Chapter 8's response-time analysis
gives the frame a deadline that the 327 µs calculation must fit.

Chapter 13 takes the bus-off and error-passive states that remain when a
timing defect escapes this validation, and builds fault confinement. Chapter 14 generates the signal layouts the payload carries. Chapter 15 layers J1939 identifiers on the same controller; Chapter 17 uses
ISO-TP to move diagnostic payloads larger than one frame. Appendix B holds the register offsets and the fixed
message-RAM partition; Appendix C holds the worked solutions to the five
exercises.
