### Chapter 11 — CAN Physical Bit Timing

#### Exercise 1 — Decode a tolerance-invalid tuple

The fields decode with the minus-one rule. `NBRP=19` is a functional prescaler
of 20, `NTSEG1=11` is 12 quanta before the sample point, `NTSEG2=3` is four
quanta after it, and `NSJW=0` is a one-quantum jump:

$$
\begin{gathered}
P = \text{NBRP}+1 = 20,
\qquad
\text{tseg1} = \text{NTSEG1}+1 = 12,
\qquad
\text{tseg2} = \text{NTSEG2}+1 = 4,\\
\text{SJW} = \text{NSJW}+1 = 1.
\end{gathered}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(P\) | functional prescaler | 1 |
| \(\text{tseg1}\) | functional segment 1 | tq |
| \(\text{tseg2}\) | functional segment 2 | tq |
| \(\text{SJW}\) | functional jump width | tq |

The total is

$$
N_{\text{bit}} = 1 + \text{tseg1} + \text{tseg2} = 1 + 12 + 4 = 17\ \text{tq}.
$$

The quantum, bit time, and sample point follow from the kernel clock:

$$
t_q = \frac{P}{f_{\text{ker}}}
= \frac{20}{170\,\text{MHz}} = 117.647\ \text{ns},
\qquad
t_{\text{bit}} = 17\,t_q = 2.000\,\mu s,
$$

$$
s = \frac{1+\text{tseg1}}{N_{\text{bit}}}
= \frac{13}{17} = 0.7647 = 76.5\ \text{percent}.
$$

The programmed jump width supports

$$
d_{\max} = \frac{\text{SJW}}{20\,N_{\text{bit}}}
= \frac{1}{20 \cdot 17}
= 0.002941 = 0.294\ \text{percent} = 2{,}941\ \text{ppm}.
$$

For ±1.5 percent the requirement is

$$
\text{SJW}_{\text{req}}
= \left\lceil 20 \cdot 0.015 \cdot 17 \right\rceil
= \left\lceil 5.1 \right\rceil = 6\ \text{quanta}.
$$

The tuple cannot hold it: \( \text{SJW} \le \text{tseg2} \), and
\( \text{tseg2}=4 \). The shortfall is two quanta, so the RC clock cannot join
this bit even if the 87.5 percent target is abandoned. The same holds at 20
quanta: a 75 percent split has \( \text{tseg2}=5 \), still one quantum short of
six.

The latest sample point that a 17-quantum bit could use with a six-quantum
jump is

$$
\text{tseg2} \ge 6
\quad\Longrightarrow\quad
\text{tseg1} \le 17 - 1 - 6 = 10,
$$

$$
s_{\max} = \frac{1+\text{tseg1}}{17} = \frac{11}{17} = 0.647
= 64.7\ \text{percent}.
$$

That is far below the 75–80 percent arbitration window, so the 17-quantum bit
cannot serve both the window and the RC oscillator. The physical mechanism is
the drift between resynchronisation edges: two nodes at ±1.5 percent separate
by

$$
\Delta t = 2 \cdot 0.015 \cdot 10 \cdot 17\,t_q
= 5.1\,t_q = 5.1 \cdot 117.647\ \text{ns} = 600\ \text{ns},
$$

while the receiver can move its sample point by one quantum, 117.6 ns, per
edge. The error persists, the controller reports bit errors, TEC rises by
eight per error, and after 16 errors the node is error-passive and after 32 it
is bus-off.

#### Exercise 2 — Propagation budget at two bit rates

The round-trip budget is the cable twice, the transceiver loop delay, and one
nanosecond per drop tap:

$$
t_{\text{prop}}
= 2L\,t_{\text{cable}} + t_{\text{trx,loop}} + n_{\text{node}}\,t_{\text{tap}}
= 2 \cdot 42 \cdot 5 + 180 + 12 \cdot 1
= 420 + 180 + 12 = 612\ \text{ns}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L\) | trunk length, 42 | m |
| \(t_{\text{cable}}\) | cable delay, 5 | ns/m |
| \(t_{\text{trx,loop}}\) | cold transceiver loop delay, 180 | ns |
| \(n_{\text{node}}\) | drop taps, 12 | count |
| \(t_{\text{tap}}\) | tap allowance, 1 | ns |

At 250 kbit/s and 170 MHz, a 20-quantum bit has

$$
P = \frac{f_{\text{ker}}}{f_{\text{CAN}}\,N_{\text{bit}}}
= \frac{170\,\text{MHz}}{250\,\text{kbit/s} \cdot 20} = 34,
\qquad
t_q = \frac{34}{170\,\text{MHz}} = 200\ \text{ns}.
$$

The required segment 1 is

$$
\text{tseg1} \ge \left\lceil \frac{t_{\text{prop}}}{t_q} \right\rceil
= \left\lceil \frac{612}{200} \right\rceil = \lceil 3.06 \rceil = 4\ \text{quanta}.
$$

With \( \text{tseg1}=14 \) the pre-sample window is \( 14 \cdot 200 = 2{,}800\ \text{ns} \),
and the margin is

$$
2{,}800 - 612 = 2{,}188\ \text{ns}.
$$

At 1 Mbit/s and 170 MHz, a 17-quantum bit has

$$
P = \frac{170\,\text{MHz}}{1\,\text{Mbit/s} \cdot 17} = 10,
\qquad
t_q = \frac{10}{170\,\text{MHz}} = 58.824\ \text{ns},
$$

and the requirement is

$$
\text{tseg1} \ge \left\lceil \frac{612}{58.824} \right\rceil
= \lceil 10.40 \rceil = 11\ \text{quanta}.
$$

The stated \( \text{tseg1}=10 \) provides \( 10 \cdot 58.824 = 588.24\ \text{ns} \),
so the 1 Mbit/s case fails by

$$
612 - 588.24 = 23.76\ \text{ns}.
$$

Adding the eleventh quantum moves the sample point to
\( 12/17 = 70.6 \) percent, below the 75 percent arbitration floor, so the
17-quantum split is unusable at this rate and length: the window and the
topology cannot both be satisfied. The arithmetic also shows why the warm
measurement is a trap. With the 25 °C loop delay of 120 ns the budget is 552 ns
and \( \text{tseg1}=10 \) passes with 36 ns to spare; the extra 60 ns of cold
delay is what turns a passing design into a failing one.

Two repairs are available. The first is a shorter bit with a larger quantum:
at 1 Mbit/s and 10 quanta per bit, \( P=17 \), \( t_q=100\ \text{ns} \), and
\( \text{tseg1}=7 \) is exactly the 80 percent split, giving
\( 700 - 612 = 88\ \text{ns} \) of margin. The second is to keep 17 quanta and
reduce the rate or the trunk until the requirement falls to 12 quanta or fewer,
which is the only split the arbitration window allows.

#### Exercise 3 — Decode and encode the nominal and data registers

`NBTP=0x0610_0D04` splits into four fields, each read as the functional value:

| Bits | Field | Raw | Functional value |
|:--|:--|--:|:--|
| 31:25 | `NSJW` | 3 | `SJW = 4` |
| 24:16 | `NBRP` | 16 | `P = 17` |
| 15:8 | `NTSEG1` | 13 | `tseg1 = 14` |
| 7:0 | `NTSEG2` | 4 | `tseg2 = 5` |

The total is \( N_{\text{bit}} = 1 + 14 + 5 = 20 \) and the sample point is
\( s = 15/20 = 75 \) percent. The bit rate depends on the clock:

$$
\text{160 MHz:}\quad
t_q = \frac{17}{160\,\text{MHz}} = 106.25\ \text{ns},
\quad
t_{\text{bit}} = 20\,t_q = 2{,}125\ \text{ns},
\quad
f_{\text{CAN}} = 470.6\ \text{kbit/s},
$$

$$
\text{170 MHz:}\quad
t_q = \frac{17}{170\,\text{MHz}} = 100\ \text{ns},
\quad
t_{\text{bit}} = 2.000\,\mu s,
\quad
f_{\text{CAN}} = 500\ \text{kbit/s}.
$$

The register is exact only for the clock it was computed for. A value copied
from a 170 MHz integration produces 470.6 kbit/s on a 160 MHz part, a
5.9 percent rate error that no node can resynchronise.

`DBTP=0x0083_0D43` at 160 MHz decodes as follows. The data register has
narrower fields than `NBTP`:

| Bits | Field | Raw | Functional value |
|:--|:--|--:|:--|
| 23 | `TDC` | 1 | compensation enabled |
| 20:16 | `DBRP` | 3 | `P = 4` |
| 12:8 | `DTSEG1` | 13 | `tseg1 = 14` |
| 7:4 | `DTSEG2` | 4 | `tseg2 = 5` |
| 3:0 | `DSJW` | 3 | `SJW = 4` |

The data quantum is \( t_{q,d} = 4/160\,\text{MHz} = 25\ \text{ns} \), the data
bit is \( 20 \cdot 25 = 500\ \text{ns} \), and the data rate is 2 Mbit/s at a 75
percent sample point. Bit 23 is the `TDC` enable; the other fields are the same
minus-one encoding as `NBTP`.

Encoding the 500 kbit/s nominal timing with \( P=16 \), \( \text{tseg1}=14 \),
\( \text{tseg2}=5 \), and \( \text{SJW}=4 \) subtracts one from every field:

$$
\text{NBRP} = 16-1 = 15,
\quad
\text{NTSEG1} = 14-1 = 13,
\quad
\text{NTSEG2} = 5-1 = 4,
\quad
\text{NSJW} = 4-1 = 3.
$$

Packing the fields at their bit positions gives

$$
\begin{aligned}
\text{NBTP} &= (3 \ll 25) \,|\, (15 \ll 16) \,|\, (13 \ll 8) \,|\, 4 \\
&= 0x0600\_0000 \,|\, 0x000F\_0000 \,|\, 0x0000\_0D00 \,|\, 0x04
= 0x060F\_0D04.
\end{aligned}
$$

Every field stores one less because the hardware adds one back: a zero
prescaler field means a prescaler of one, and a zero segment field means one
quantum. Writing the functional value instead of the field value lengthens the
quantum by one kernel period and moves the sample point one quantum late. The
readback looks plausible, which is why the mistake survives a visual check.

#### Exercise 4 — Transmitter delay compensation at 2 Mbit/s

The kernel period is the minimum time quantum; at 160 MHz

$$
t_{\text{mtq}} = \frac{1}{f_{\text{ker}}} = \frac{1}{160\,\text{MHz}}
= 6.25\ \text{ns},
$$

while the data-phase quantum is \( t_{q,d} = 4/160\,\text{MHz} = 25\ \text{ns} \)
and the data bit is \( 20 \cdot 25 = 500\ \text{ns} \). The measured loop delay
in minimum quanta is

$$
\frac{t_{\text{loop}}}{t_{\text{mtq}}}
= \frac{160}{6.25} = 25.6\ \text{mtq}.
$$

To place the secondary sample point at 75 percent of the data bit,

$$
\text{TDCO} = \left\lfloor
\frac{s_d\,N_d\,t_{q,d} - t_{\text{loop}}}{t_{\text{mtq}}}
\right\rfloor
= \left\lfloor \frac{0.75 \cdot 500 - 160}{6.25} \right\rfloor
= \left\lfloor \frac{375-160}{6.25} \right\rfloor
= \lfloor 34.4 \rfloor = 34.
$$

| Symbol | Meaning | Value |
|:--|:--|--:|
| \(s_d\) | desired SSP fraction | 0.75 |
| \(N_d\) | data quanta per bit | 20 tq |
| \(t_{q,d}\) | data quantum | 25 ns |
| \(t_{\text{loop}}\) | measured loop delay | 160 ns |
| \(t_{\text{mtq}}\) | kernel period | 6.25 ns |
| \(\text{TDCO}\) | programmed offset | 34 mtq |

The resulting secondary sample point is

$$
t_{\text{SSP}} = t_{\text{loop}} + \text{TDCO}\,t_{\text{mtq}}
= 160 + 34 \cdot 6.25 = 372.5\ \text{ns} = 74.5\ \text{percent of the bit}.
$$

Both bounds hold. The field maximum is \( 34 \le 127 \), and the six-bit-time
bound is

$$
t_{\text{SSP}} = 372.5\ \text{ns} < 6\,t_{\text{bit},d} = 3{,}000\ \text{ns},
\qquad
25.6 + 34 = 59.6\ \text{mtq} \ll 127.
$$

If the loop delay rises to 400 ns, the subtraction is negative:

$$
\frac{0.75 \cdot 500 - 400}{6.25} = -4,
$$

and the offset cannot be negative, so it clamps to zero and the SSP collapses
to the loop delay itself, 400 ns, or 80 percent of the data bit. The controller
can only delay its comparison, never advance it. The driver should first
shorten the loop (lower-delay transceiver, shorter stubs) and, if that is not
enough, reduce the data rate so the loop delay becomes a smaller fraction of
the data bit. The six-bit-time ceiling is not what fails here; the sign of the
offset is.

#### Exercise 5 — Readback off-by-one and error precedence

`0x080F_0D04` decodes to \( \text{NSJW}=4 \), \( \text{NBRP}=15 \),
\( \text{NTSEG1}=13 \), and \( \text{NTSEG2}=4 \), that is, a 5-quantum jump, a
prescaler of 16, 14 quanta before the sample, and five after. The correct
register `0x060F_0D04` has the same prescaler and segments but \( \text{NSJW}=3 \),
a 4-quantum jump. The single differing bit is bit 25, the top bit of `NSJW`.

The error is that `NSJW` was written with the functional jump width, 4, instead
of the field value, \( \text{SJW}-1=3 \). The write programs a jump one quantum
wider than the calculator's solution. The arithmetic still produces the
requested bit rate because the prescaler and segments are correct, so the
readback check passes unless the reader decodes the field; the corrected
expectation is

```cpp
CHECK(timing.nbtp() == 0x060F0D04u);
```

At 150 m the round-trip budget is

$$
t_{\text{prop}} = 2 \cdot 150 \cdot 5 + 120 + 11 \cdot 1
= 1{,}500 + 131 = 1{,}631\ \text{ns},
$$

and with a 100 ns quantum the topology needs

$$
\text{tseg1} \ge \left\lceil \frac{1{,}631}{100} \right\rceil
= \lceil 16.31 \rceil = 17\ \text{quanta}.
$$

At 160 MHz and 500 kbit/s the exact-rate quantum counts are 8, 10, 16, and 20,
and the split that survives the 75–80 percent window at 20 quanta has at most
\( \text{tseg1}=15 \). Every window split fails the topology gate. The
calculator returns `propagation_unreachable` because the earlier gates recorded
passes: an exact prescaler exists, in-window splits exist, and the 30 ppm
crystal passes the SJW gate with the production floor. The failure is
attributed to the gate that actually rejected the candidates. `no_solution` is
the terminal fall-through for the case where candidates passed every stage yet
none survived; with this gate order that cannot occur, and it is kept only as a
defensive value.

The rejection of the ±1.5 percent RC does not depend on the production floor.
Re-running the 160 MHz, 500 kbit/s case with \( \text{SJW}_{\min}=1 \) and
15,000 ppm gives

$$
\text{SJW}_{\text{req}}
= \left\lceil 20 \cdot 0.015 \cdot 20 \right\rceil = 6\ \text{quanta},
$$

while the 20-quantum bit offers \( \text{tseg2}=5 \) at 75 percent and
\( \text{tseg2}=4 \) at 80 percent. No candidate reaches the tolerance gate, so
the result is still `oscillator_tolerance_unreachable`. A check that fails the
test if the RC is accepted is

```cpp
constexpr TimingConstraints kRcNoFloor{
    160'000'000u, 500'000u, 750u, 800u, 750u, 15'000u,
    static_cast<u16>(1u), static_cast<u16>(25u)};
constexpr auto rc = BitTimingCalculator::solve(kRcNoFloor, kLine4Bus);
CHECK(!rc.has_value());
if (!rc.has_value()) {
  CHECK(rc.error() == BitTimingError::oscillator_tolerance_unreachable);
}
```

If the calculator ever returned a timing for this request, the first `CHECK`
would fail the test. Lowering the floor only hides the size of the shortfall;
it does not create room in phase segment 2.
