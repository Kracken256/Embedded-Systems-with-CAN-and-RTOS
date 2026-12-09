### Chapter 12 — CAN FD, M_CAN Controller

#### Exercise 1 — Two phases, one clock

The functional fields are `NTSEG1 = 14`, `NTSEG2 = 5`, `DTSEG1 = 14`,
`DTSEG2 = 5`, `SJW = 4`, and both phases use 20 quanta per bit.

For the nominal phase the quantum is

$$
t_q = \frac{1}{500{,}000 \times 20} = 100\ \text{ns},
\qquad
P = t_q f_{\text{ker}} = 100\ \text{ns} \times 160\ \text{MHz} = 16.
$$

The sample point is

$$
\frac{1 + \text{tseg1}}{N} = \frac{15}{20} = 75\ \text{percent},
$$

so the register fields are `NBRP = 15`, `NTSEG1 = 13`, `NTSEG2 = 4`, and
`NSJW = 3`. The encoded value is

$$
\text{NBTP} = 3 \times 2^{25} + 15 \times 2^{16} + 13 \times 2^8 + 4
= \mathtt{0x060F0D04}.
$$

For the data phase the quantum is

$$
t_q = \frac{1}{2{,}000{,}000 \times 20} = 25\ \text{ns},
\qquad
P = 25\ \text{ns} \times 160\ \text{MHz} = 4.
$$

The register fields are `DBRP = 3`, `DTSEG1 = 13`, `DTSEG2 = 4`, and
`DSJW = 3`. With `TDC = 1` the encoded value is

$$
\text{DBTP} = 2^{23} + 3 \times 2^{16} + 13 \times 2^8 + 4 \times 2^4 + 3
= \mathtt{0x00830D43}.
$$

For a 12-byte frame the CRC is 17 bits, so the complete CRC field is
\(4 + 17 + 1 + 6 = 28\) bits. With BRS the frame has 17 arbitration bits,
\(5 + 96 + 28 = 129\) data bits, and 9 footer bits:

$$
T = \frac{17}{500{,}000} + \frac{129}{2{,}000{,}000} + \frac{9}{500{,}000}
= 34 + 64.5 + 18 = 116.5\ \mu\text{s}.
$$

Without BRS the same frame has \(31 + 96 + 28 = 155\) nominal bits, so
\(T = 155/500{,}000 = 310\ \mu\text{s}\).

For a 32-byte frame the CRC is 21 bits and the CRC field is
\(4 + 21 + 1 + 7 = 33\) bits. With BRS the data phase is
\(5 + 256 + 33 = 294\) bits:

$$
T = \frac{17}{500{,}000} + \frac{294}{2{,}000{,}000} + \frac{9}{500{,}000}
= 34 + 147 + 18 = 199\ \mu\text{s}.
$$

Without BRS the frame has \(31 + 256 + 33 = 320\) nominal bits, so
\(T = 320/500{,}000 = 640\ \mu\text{s}\). The 12-byte frame selects the
17-bit CRC sequence; the 32-byte frame selects the 21-bit sequence.

#### Exercise 2 — Decode the register set

`CCCR = 0x0000_0301` decodes to `INIT = 1`, `CCE = 0`, `FDOE = 1`, and
`BRSE = 1`. Because `INIT = 1` and `CCE = 0`, writes to `CCCR` itself are
accepted, but writes to `NBTP`, `DBTP`, and `TDCR` are ignored. The FD enable
reads as one because the `CCCR` write took effect; the subsequent timing write
is ignored because the configuration-change enable is zero. To change the
timing, set `CCE = 1`, write the timing registers, then clear `CCE`.

`DBTP = 0x0083_0D43` decodes to `TDC = 1`, `DBRP = 3`,
`DTSEG1 = 13`, `DTSEG2 = 4`, and `DSJW = 3`. The functional data tuple is
therefore a prescaler of 4, 14 quanta before the sample, 5 quanta after it,
and a 4-quantum jump. Since

$$
N = 1 + 14 + 5 = 20,
\qquad
t_q = \frac{4}{160\ \text{MHz}} = 25\ \text{ns},
$$

the bit time is \(20 \times 25 = 500\) ns and the data rate is 2 Mbit/s.

`TDCR = 0x050A` decodes to `TDCO = 5` and `TDCF = 10`. `TDCO` is the delay
compensation offset in mtq; `TDCF` is the 10-mtq filter window. The encoder is
`TDCO << 8 | TDCF`, which gives `0x050A`.

`RXGFC = 0x081C_022C` decodes to `RRFE = 0`, `RRFS = 0`, `ANFE = 3`,
`ANFS = 2`, `F0OM = 1`, `LSS = 28`, and `LSE = 8`. The controller therefore
accepts remote standard and remote extended frames, routes non-matching
standard frames to FIFO 1, rejects non-matching extended frames, and enables
overwrite mode for FIFO 0. The filter lists hold 28 standard elements and
8 extended elements.

#### Exercise 3 — Partition arithmetic

The element sizes are 4 bytes for a standard filter, 8 bytes for an extended
filter, 72 bytes for an Rx or Tx element, and 8 bytes for a Tx event. With
20 standard filters, 4 extended filters, four Rx FIFO 0 elements, two Rx
FIFO 1 elements, two Tx events, and two Tx buffers, the offsets are

$$
\begin{aligned}
o_0 &= 0, \\
o_1 &= 0 + 20 \times 4 = 80, \\
o_2 &= 80 + 4 \times 8 = 112, \\
o_3 &= 112 + 4 \times 72 = 400, \\
o_4 &= 400 + 2 \times 72 = 544, \\
o_5 &= 544 + 2 \times 8 = 560, \\
o_6 &= 560 + 2 \times 72 = 704.
\end{aligned}
$$

The word addresses are the offsets divided by four: `0x00`, `0x14`, `0x1C`,
`0x64`, `0x88`, `0x8C`, and the end is `0xB0`. All starts are word aligned,
the sections do not overlap, and the last section ends at 704 bytes, below
the 848-byte limit.

The smallest change that makes the layout overlap is to move the Rx FIFO 1
start down by four bytes, from 400 to 396; it then overlaps the last four
bytes of Rx FIFO 0. The smallest change that exceeds 848 bytes is to raise
the Tx buffer count from two to five: \(704 + 3 \times 72 = 920\) bytes.
Four buffers still fit exactly (\(704 + 2 \times 72 = 848\)), so the largest
Tx buffer count that fits the remaining space is four.

#### Exercise 4 — Error precedence

The data tuple was built by copying the nominal prescaler into the data
phase while the data clock is 80 MHz. Its `valid()` check fails because the
copied prescaler does not close on that clock, so the first error is
`invalid_data_timing`. Removing that fault exposes `clock_mismatch`: the data
tuple names 80 MHz and the nominal tuple names 160 MHz. Making the clocks
agree exposes `data_rate_below_nominal` if the resulting data rate is below
500 kbit/s. Raising the data rate to the nominal rate exposes
`brs_data_rate_not_faster`, because BRS requires the data phase to be
strictly faster than the nominal phase. The complete order is therefore

```
invalid_data_timing
clock_mismatch
data_rate_below_nominal
brs_data_rate_not_faster
```

The function returns `Expected<void, FdcanConfigError>` instead of a bool
because the caller needs to distinguish which constraint failed. A bool
would collapse four different repairs into one rejection and invite the
caller to proceed on a default. The precedence is pinned by

```cpp
CHECK(!bad.validate().has_value());
CHECK(bad.validate().error() == FdcanConfigError::invalid_data_timing);
CHECK(clock_bad.validate().error() == FdcanConfigError::clock_mismatch);
```

The first assertion proves rejection, the second proves the first failing
constraint, and the third proves the next constraint in the fixed order.

#### Exercise 5 — Repair the data-phase timing

The arbitration bit is 2 µs, which is 500 kbit/s. The bit after BRS is also
2 µs, so the data phase is still running at the nominal rate: the data
prescaler was copied from the nominal phase instead of being derived from
the 2 Mbit/s target. The receiver expects 500 ns data bits, so it samples
the slow waveform at the wrong points and reports `DLEC = 6`.

The correct data prescaler is

$$
\text{DBRP} = \frac{160\ \text{MHz}}{2\ \text{Mbit/s} \times 20} - 1 = 3,
$$

so `DBTP` must carry `DBRP = 3`, `DTSEG1 = 13`, `DTSEG2 = 4`, `DSJW = 3`,
and `TDC = 1`. At 2 Mbit/s the quantum is 25 ns. A 150 ns loop delay is

$$
\frac{150}{25} = 6\ \text{mtq}.
$$

The secondary sample point is placed at half a bit, 250 ns, so

$$
\text{TDCO} = \left\lfloor \frac{250 - 150}{25} \right\rfloor = 4.
$$

Keeping the 10-mtq filter window gives `TDCF = 10`, hence
`TDCR = 0x040A`. The two repaired register values are `DBTP = 0x0083_0D43`
and `TDCR = 0x040A`.

The regression assertions are

```cpp
CHECK(config.dbtp() == 0x00830D43u);
CHECK(config.tdcr() == 0x040Au);
```

If either repair is reverted, one of these checks fails before a frame is
queued. `PSR.TDCV` is the field that proves the compensation is active: a
nonzero `TDCV` means the transmitter has measured the loop delay and is
using the programmed offset, whereas the reset value zero means the
secondary sample point sits at the raw loop delay.