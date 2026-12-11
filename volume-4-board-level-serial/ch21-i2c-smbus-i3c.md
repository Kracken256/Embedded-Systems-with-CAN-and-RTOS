## I2C, SMBus, I3C

::: {.chaptermeta}
Chapter 21 of 37 · Volume IV · test_ch21
:::

At 04:47 on 12 January 2026, Kessler Fill Line 7 in Ravensburg rejected its
first tray of the morning shift. The checkweigher had caught a 1.8 ml overfill
on three vials in a row, then passed forty, then rejected two more. The
supervisor blamed the filler valve. The valve was two weeks old. The line
controller blamed the pressure transmitter, and the transmitter answered every
request with a number that looked entirely reasonable. Nothing on the bus
reported an error, a NACK, or a retry. The fault appeared only when the cabinet
was cold, disappeared after the line had run for an hour, and had survived one
transmitter replacement and one cable replacement.

The bus was a 400 kHz I2C link between an STM32G474RE and two PD-40
differential-pressure transmitters, one at address 0x48 and one at 0x50. Each
transmitter hung from the board on a 0.5 m flex with a 12 cm stub. The pull-ups
were 1.0 kΩ to 3.3 V. With one transmitter installed, the link had run for a
year without a single logged fault. The second transmitter was added during a
capacity upgrade, and with it came 80 pF.

::: {.designcard title="The pull-up window"}
An open-drain bus is valid only when the installed pull-up lies inside the
window between the DC lower bound \(R_{\min}\) and the RC upper bound
\(R_{\max}\) computed for the actual bus capacitance and the actual rise-time
limit. When the two bounds cross, no resistor exists: the bus must be slowed,
buffered, or split. The receiver's decode of START, repeated START, and STOP is
part of the same invariant, because all three are decided by where SDA crosses
\(V_{IH}\) relative to SCL.
:::

### Learning Objectives

By the end of this chapter you will be able to:

1. Derive the open-drain rise time \(t_r = 0.8473\,R_{\text{pull}}C_b\) from the
   RC step response and the 0.3/0.7 \(V_{CC}\) thresholds, and derive both
   resistor bounds from the sink current and the rise-time limit.
2. Compute the bus capacitance from pin, trace, and connector contributions,
   and predict the exact capacitance at which a working 400 kHz link stops
   working when a second sensor is attached.
3. Explain wired-AND arbitration bit by bit, including the losing master's
   obligation to release SDA and SCL without disturbing the winner, and model
   that obligation as a stored fault state.
4. Size and verify an SMBus transaction against the 35 ms budget, compute the
   CRC-8 packet error code with polynomial 0x07, and state the differences
   between SMBus and I2C that a driver must implement.
5. Describe MIPI I3C dynamic address assignment, in-band interrupts, and the
   common-command-code space, and choose between I2C, SMBus, and I3C for a new
   board using quantitative criteria.

### The Problem

#### Line 7, 04:47

The master was an STM32G474RE running the I2C peripheral from a 170 MHz kernel
clock, configured for 400 kHz Fast mode. The timing register had been computed
for a 50 ns prescaler tick: `PRESC = 7`, `SCLH = 24`, `SCLL = 24`, which gives a
2.5 µs period and a 50 percent duty cycle. The data setup field `SCLDEL = 4`
gave 250 ns between the release of SDA and the rising edge of SCL, comfortably
above the 100 ns minimum of Fast mode. The pull-ups were 1.0 kΩ. The bill of
materials had carried that value since the first build, and the first build had
worked.

The capacitance told a different story. The four-layer board, the two
connectors, and the 12 cm stubs contributed 240 pF. Transmitter A added 80 pF,
so the single-sensor bus was 320 pF. The RC rise through 1.0 kΩ was

$$
t_r = 0.8473 \times 1000 \times 320 \times 10^{-12}
    = 271.1\ \text{ns},
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_r\) | 0.3 to 0.7 \(V_{CC}\) rise time | s |
| 0.8473 | \(\ln(0.7/0.3)\), the RC fraction between the thresholds | 1 |
| 1000 | installed pull-up resistance \(R_{\text{pull}}\) | Ω |
| 320 | bus capacitance \(C_b\) in picofarads | pF |

which the header reports as 272 ns after rounding up. The Fast-mode limit is
300 ns, so the link had 28 ns of margin. On a warm cabinet that margin was
enough. On a cold one, the transmitter's pin capacitance rose by a few
picofarads and the margin shrank, but the link still passed. The design was
inside its budget, and the year of clean logs was not an accident.

Transmitter B added another 80 pF: 240 pF of board and harness, plus 80 pF for
each of two identical sensor assemblies, is 400 pF. The same 1.0 kΩ resistor
now produced

$$
t_r = 0.8473 \times 1000 \times 400 \times 10^{-12}
    = 338.9\ \text{ns},
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_r\) | 0.3 to 0.7 \(V_{CC}\) rise time | s |
| 0.8473 | \(\ln(0.7/0.3)\), the RC fraction between the thresholds | 1 |
| 1000 | installed pull-up resistance \(R_{\text{pull}}\) | Ω |
| 400 | bus capacitance \(C_b\) in picofarads | pF |

which is 39 ns past the limit. The oscilloscope confirmed 340 ns on the rising
edge of SDA at the far connector, and 341 ns on a cold morning. The eye diagram
was not marginal in the usual sense: the levels were clean, the fall times were
20 ns, and every byte was acknowledged. The failure was not a level failure. It
was a timing failure in the decode of the START and STOP conditions, and that
is why no error counter ever moved.

#### The mechanism: an edge that arrives after the clock

An I2C receiver does not decode a byte from voltage levels alone. It decodes two
special sequences from the order of the edges: SDA falling while SCL is high is
a START, and SDA rising while SCL is high is a STOP. Every other SDA transition
must happen while SCL is low. The repeated START that separates a write of the
register pointer from the read of the result is a START preceded by a release
of SDA while SCL is low.

At the end of the address byte, the transmitter releases SDA so that the
receiver can pull it low for the ACK. That release is an RC rise. The master
raised SCL 250 ns later, because `SCLDEL = 4` at a 50 ns tick promises exactly
250 ns of setup. At 320 pF the rise took 272 ns, so SDA had crossed \(V_{IH}\)
22 ns before SCL rose; the receiver saw a clean ACK window and then a clean
repeated START. At 400 pF the rise took 339 ns. SCL was already high when SDA
crossed \(V_{IH}\), and a rising SDA with SCL high is, to the receiver, a STOP.
The transmitter reset its command pointer to 0x00, the following START was
treated as a fresh transaction, and the master's read returned the temperature
register instead of the pressure register.

The temperature register is a 16-bit two's-complement value in the same
numerical range as the pressure register. The master scaled it with the
pressure transfer function and got a number that was plausible, stable, and
wrong by about 2 percent. The filler compensated in the wrong direction, the
checkweigher rejected the overfill, and the line logged a process deviation
rather than a communication fault. No layer above the wire saw the defect: the
wire had not failed, its decode had.

The repair history is the diagnostic clue. Replacing the transmitter changed
the pin capacitance by a few picofarads and moved the failure threshold; it did
not remove it. Replacing the cable changed the trace capacitance by a similar
amount. The one variable that mattered, the total \(C_b\), was never written
down, and the one component that could have absorbed the change, the pull-up,
was never recomputed. A 400 kHz bus with 400 pF of capacitance and 3 mA
open-drain drivers has no legal pull-up at all, which is the result derived
below. The second transmitter did not break the bus. It revealed that the bus
had been designed against a capacitance that was no longer true.

### The Solution

The solution is to treat the pull-up as a computed component, not a copied
value, and to make the computation a gate that a build cannot pass with an
illegal bus. The gate has three parts:

1. **Capacitance.** Sum every pin, stub, connector, and flex contribution into
   one \(C_b\), including the sensors that will be added in the next revision.
   The standard's 400 pF limit is a limit on the bus, not a guarantee that a
   3 mA driver can charge 400 pF inside 300 ns.
2. **Window.** Compute \(R_{\min}\) from the sink rating and \(R_{\max}\) from
   the rise-time limit. If \(R_{\max} < R_{\min}\), stop: the mode is
   unreachable at that capacitance. Otherwise choose the largest E24 value
   inside the window, which minimises the sink current.
3. **Decode.** Keep the master's state explicit, including the two fault states
   (`lost` and `timed_out`), so that a defeated master cannot drive another
   bit, and so that a target that stretches the clock past the SMBus budget
   aborts the transaction instead of wedging the bus.

For Line 7 the window computation answers the question that the oscilloscope
posed. At 3.3 V, 3 mA, 0.4 V, and a 300 ns limit, the largest capacitance that
still admits a resistor is 366 pF. The bus is 400 pF, so \(R_{\max}\) is 885 Ω
and \(R_{\min}\) is 967 Ω: the bounds have crossed and the 400 kHz mode is not
achievable with any resistor. Dropping the installed 1.0 kΩ to 820 Ω would
restore the rise time but would ask the driver for 3.5 mA at 0.4 V, outside its
rating; the low level would rise and the margin would move from the rise time
to \(V_{OL}\). The two failure modes are the two bounds, and the window is the
statement that both must hold at once.

The production repair was to drop that segment to 100 kHz and fit 2.7 kΩ. At
100 kHz the rise-time limit is 1000 ns, \(R_{\max}\) is 2950 Ω, and 2.7 kΩ gives
916 ns with 84 ns of margin. A six-byte transaction grows from 135 µs to
540 µs, which is still inside the 4 ms sensor loop. The alternative, kept in
the design record, was to split the two transmitters onto separate segments
with a bus multiplexer: each segment then sees 240 pF, the 400 kHz mode
reappears with a 1.0 kΩ pull-up, and the transaction time does not change. The
multiplexer costs a board spin and a new address map; the 100 kHz change costs
throughput the loop does not need. The chapter's header implements the gate
that would have caught the original design in review:
`pullup_window()` returns an `I2cPullupWindow` whose `valid()` is false and
whose `reason` is `I2cError::rise_time`, and the test's static assertion
refuses to ship.

### Theoretical Foundations

#### Open drain is wired-AND

An I2C pin has an NMOS pull-down and no pull-up. A logical 1 is the absence of
a driver, and the high level is produced by the external resistor. This is not
a cost-saving trick; it is the mechanism that makes multi-master operation
possible. If any driver pulls low, the line is low, and the boolean function of
the wire is the AND of every driver's contribution, with 0 dominant. A master
can therefore compare its own transmitted bit with the bit it reads: if it
released the line for a 1 and reads 0, another master is transmitting a 0 and
has won that bit. If it drives a 0, it reads 0 regardless of every other
driver, so it cannot lose while driving a 0.

The same wired-AND property produces the START and STOP conditions. SCL high
with SDA falling is a START because only a master initiates it; SCL high with
SDA rising is a STOP. A receiver that misses the distinction between a repeated
START and a STOP loses the transaction boundary, and every byte after the
boundary is decoded against the wrong register pointer.

#### The two bounds are different physics

\(R_{\min}\) is a DC constraint. The driver guarantees \(V_{OL} \le 0.4\) V only
while it sinks at most \(I_{OL} = 3\) mA. The pull-up and the driver form a
divider, so the current through the resistor at the low level is
\((V_{CC} - V_{OL})/R_{\text{pull}}\), and that current must not exceed the
rating. A resistor below the bound is stronger than the driver can defeat: the
low level rises, a receiver may read the bit as high, and the bus becomes
unreliable in the opposite direction from a slow rise.

\(R_{\max}\) is an RC constraint. The high level has no active driver, so it
approaches \(V_{CC}\) exponentially through the pull-up and the bus
capacitance. The receiver samples the high level after the rise has had time to
cross \(V_{IH}\), and the standard fixes the maximum time between the
\(0.3\,V_{CC}\) and \(0.7\,V_{CC}\) crossings. A resistor above the bound
charges too slowly, the high level is still below \(V_{IH}\) at the sample
point, and the receiver reads a 1 as a 0.

The two constraints pull in opposite directions. A smaller resistor fixes the
rise time and violates the sink rating; a larger resistor protects the low
level and slows the rise. The window is the intersection, and its width is the
design margin: 28 ns and no capacitance reserve is one sensor away from
failure.

#### Clock stretching and the 35 ms defence

A target that is not ready may hold SCL low after the master releases it. The
master must sample the actual line rather than assume that its own release took
effect; a driver that toggles SCL on a timer will talk over the stretch and
lose data. Clock stretching is legal in I2C and is the target's only flow
control mechanism. It is also unbounded, which is why a master needs a timeout:
a target that is wedged, unpowered, or holding a stuck-low line will hold SCL
forever, and a master without a budget waits forever.

SMBus turns that informal expectation into a contract. A transaction must
complete within 35 ms, and the same bound covers a single stretched clock. The
master starts the counter at START, aborts at the limit, and issues STOP to
release the bus. The timeout is not a performance target; it is the defence
that converts a wedged bus into a recoverable error. The chapter's controller
stores the budget in an `SMBusTimeout` and returns `I2cError::timeout` from the
first sample that crosses it.

#### Arbitration is an analogue address comparison

Two masters that start at the same instant both transmit their address bytes.
At each bit, each master drives what it wants and reads the wired-AND result. A
master that wants 1 and reads 0 has lost, because another master is driving a
0; it must release SDA immediately and must not drive SCL for the rest of the
transfer, or it will corrupt the winner's clock. The winner continues
unaware, because from its point of view the line did exactly what it drove.
This is why arbitration is described as non-destructive: the winner's data is
never corrupted, provided the loser withdraws within the bit time.

The losing master's obligation is a state, not a comment. Once it has lost, it
cannot continue the transaction, cannot issue a repeated START, and cannot
pretend the byte was acknowledged. It can only wait for the winner's STOP and
then retry. The `lost` state in `I2cController` encodes exactly that rule: every
step except `stop()` returns `arbitration_lost`.

#### SMBus adds a contract; I3C removes the RC limit

SMBus is a strict subset of I2C with a system-management purpose. It fixes the
logic levels at 2.1 V and 0.8 V rather than ratiometric thresholds, mandates
the 35 ms timeout, adds the packet error code, defines the ALERT line, and
reserves address ranges for system devices. A controller that implements only
I2C will talk to an SMBus device on a quiet bus and fail on a busy one, because
it has no timeout and no PEC.

I3C keeps the two-wire topology but changes the electrical mode. SCL and SDA
are push-pull during the data phase, at up to 12.5 MHz SDR, so the high level is
driven and the RC rise time stops being the data-rate limit. Open-drain
operation survives only where multiple drivers must arbitrate: the address
header, hot-join, and in-band interrupts. The pull-up still matters for those
phases, but it no longer sets the payload bandwidth. On top of the electrical
change, I3C adds dynamic address assignment, a parity bit in place of the ACK
for the address header, in-band interrupts, and a common-command-code
vocabulary. A 400 pF I2C bus that cannot reach 400 kHz is, in I3C terms, a bus
whose open-drain phases need a rise-time check and whose data phase does not.

### Mathematical Derivation

The rise time follows from the RC step response of the bus. With the pull-up
resistor \(R_{\text{pull}}\), the total capacitance \(C_b\), and the supply
\(V_{CC}\), the voltage at the bus is

$$
V_{\text{bus}}(t) = V_{CC}\left(1 - e^{-t/(R_{\text{pull}}C_b)}\right).
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(V_{\text{bus}}(t)\) | bus voltage during the rise | V |
| \(V_{CC}\) | pull-up supply voltage | V |
| \(R_{\text{pull}}\) | pull-up resistance | Ω |
| \(C_b\) | total bus capacitance | F |
| \(t\) | time since the driver released the line | s |

The specification measures the rise between \(0.3\,V_{CC}\) and
\(0.7\,V_{CC}\). Solving the step response at each threshold and subtracting
gives the rise time:

$$
t_r = t_{0.7} - t_{0.3}
    = R_{\text{pull}}C_b\ln\frac{0.7}{0.3}
    = 0.8473\,R_{\text{pull}}C_b.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_r\) | rise time between the two thresholds | s |
| \(t_{0.7}\) | time at which the bus reaches \(0.7\,V_{CC}\) | s |
| \(t_{0.3}\) | time at which the bus reaches \(0.3\,V_{CC}\) | s |
| \(0.8473\) | \(\ln(7/3)\), dimensionless | 1 |
| \(R_{\text{pull}}\) | pull-up resistance | Ω |
| \(C_b\) | total bus capacitance | F |

Inverting the rise-time equation gives the upper bound on the resistor for a
mode whose limit is \(t_r\):

$$
R_{\max} = \frac{t_r}{0.8473\,C_b}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(R_{\max}\) | largest legal pull-up | Ω |
| \(t_r\) | mode rise-time limit (1000, 300, or 120) | ns |
| \(0.8473\) | \(\ln(7/3)\), dimensionless | 1 |
| \(C_b\) | total bus capacitance | F |

The lower bound comes from the DC sink rating. At the guaranteed low level
\(V_{OL}\), the driver can sink at most \(I_{OL}\), so the current the pull-up
would deliver at that level must not exceed the rating:

$$
R_{\min} = \frac{V_{CC} - V_{OL}}{I_{OL}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(R_{\min}\) | smallest legal pull-up | Ω |
| \(V_{CC}\) | pull-up supply voltage | V |
| \(V_{OL}\) | guaranteed low-level output voltage | V |
| \(I_{OL}\) | guaranteed low-level sink current | A |

A resistor exists exactly when the interval is not empty. Substituting the two
bounds and solving for the capacitance gives the mode's capacitance ceiling:

$$
R_{\min} \le R_{\max}
\iff C_b \le \frac{t_r\,I_{OL}}{0.8473\,(V_{CC} - V_{OL})}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(R_{\min}\) | smallest legal pull-up | Ω |
| \(R_{\max}\) | largest legal pull-up | Ω |
| \(C_b\) | total bus capacitance | F |
| \(t_r\) | mode rise-time limit | s |
| \(I_{OL}\) | guaranteed low-level sink current | A |
| \(V_{CC}\) | pull-up supply voltage | V |
| \(V_{OL}\) | guaranteed low-level output voltage | V |
| \(0.8473\) | \(\ln(7/3)\), the 0.3-to-0.7 \(V_{CC}\) fraction | 1 |

With 3.3 V, 3 mA, 0.4 V, and 300 ns the ceiling is 366 pF. At 400 pF the
inequality is false, which is the formal statement of the Line 7 failure. At
100 kHz the 1000 ns limit raises the ceiling to 1221 pF, which is why the
production repair works without moving the sensors.

The bus capacitance itself is a sum over every element attached to the two
wires:

$$
C_b = \sum_{i=1}^{N} C_{\text{pin},i} + C_{\text{trace}} + C_{\text{conn}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(C_b\) | total bus capacitance | F |
| \(C_{\text{pin},i}\) | pin capacitance of device \(i\) | F |
| \(N\) | number of devices on the bus | 1 |
| \(C_{\text{trace}}\) | printed-circuit and harness trace capacitance | F |
| \(C_{\text{conn}}\) | connector and stub capacitance | F |

For Line 7 the sum is 240 pF of board and harness plus 80 pF per transmitter.
The installed resistor fixes the rise time, so the two configurations give

$$
t_r(320\ \text{pF}) = 272\ \text{ns},
\qquad
t_r(400\ \text{pF}) = 339\ \text{ns},
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_r(C_b)\) | rise time at the stated bus capacitance | ns |
| 320 | single-transmitter bus capacitance | pF |
| 400 | two-transmitter bus capacitance | pF |
| 272 | rounded-up rise time at 320 pF and 1.0 kΩ | ns |
| 339 | rounded-up rise time at 400 pF and 1.0 kΩ | ns |

and the 300 ns limit separates the two cases. The same arithmetic at 2.7 kΩ
gives 916 ns at 400 pF, inside the 1000 ns limit of Standard mode.

SMBus bounds the whole transaction, not just one edge. The budget is

$$
T_{\text{trans}} = t_{\text{START}}
  + \sum_{k=1}^{M}\left(9\,t_{\text{bit}} + t_{\text{stretch},k}\right)
  \le 35\ \text{ms},
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{trans}}\) | transaction time from START to STOP | s |
| \(t_{\text{START}}\) | START and address overhead | s |
| \(M\) | number of bytes in the transaction | 1 |
| \(t_{\text{bit}}\) | one SCL period | s |
| \(t_{\text{stretch},k}\) | clock stretch added to byte \(k\) | s |
| 9 | eight data bits plus the acknowledge bit | 1 |
| 35 | SMBus transaction limit | ms |

At 400 kHz a byte is 22.5 µs, so the 35 ms budget holds 1555 bytes. The limit
is therefore not a throughput constraint on a normal transfer; it is a bound on
waiting. A single target that stretches for 35 ms consumes the entire budget.

The packet error code is a CRC-8 over the address byte and every data byte, in
wire order. Its polynomial and bit recurrence are

$$
G(x) = x^8 + x^2 + x + 1 = 0\text{x}07,
\qquad
c_{i+1} = (c_i \ll 1) \oplus \left(0\text{x}07 \cdot [c_7 = 1]\right),
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(G(x)\) | SMBus CRC generator polynomial | 1 |
| \(c_i\) | CRC accumulator before bit \(i\) | 1 |
| \(c_7\) | most significant bit of \(c_i\) | 1 |
| \(0\text{x}07\) | polynomial mask applied when \(c_7 = 1\) | 1 |
| \([\cdot]\) | indicator: 1 when the condition holds | 1 |

The check vector "123456789" produces 0xF4, and the three-byte frame
0x90, 0x01, 0x80 produces 0x35. The address byte is included because the
receiver must detect an address that was decoded correctly while the data was
not; a PEC over data alone would miss an aliased address.

I3C's in-band interrupt timing follows from its push-pull bit rate. The
address header is eight bits plus one parity bit, and the interrupt payload is
optional:

$$
t_{\text{IBI}} = \frac{9 + 8\,N_{\text{data}}}{f_{\text{I3C}}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{\text{IBI}}\) | in-band interrupt transfer time | s |
| \(N_{\text{data}}\) | optional IBI data bytes | 1 |
| \(f_{\text{I3C}}\) | push-pull SDR clock frequency | bit/s |
| 9 | eight address bits plus one parity bit | 1 |
| 8 | bits per data byte | 1 |

At 12.5 MHz with four mandatory data bytes, the interrupt takes 3.28 µs, which
is three orders of magnitude below the polling interval of an I2C sensor and
two orders below a 1 ms control loop.

### Pattern Recognition

| Cue in the statement | What it points at |
|:--|:--|
| A bus works with one device and fails after a second is added | Capacitance sum crossed the mode ceiling; recompute \(C_b\) and the window |
| A repeated START is interpreted as a STOP | SDA rise extends past the SCL rising edge; the RC bound is violated |
| A read returns a plausible value from the wrong register | A false STOP reset the target's command pointer; decode, not levels |
| The failure appears when the cabinet is cold | Pin and cable capacitance rise with temperature; margin was already thin |
| A target holds SCL low after the master releases it | Clock stretching; the master must sample the line and run a timeout |
| Two masters start at once and one stops mid-byte | Wired-AND arbitration loss; the loser must release both lines |
| The low level is high but the rise time is fine | Pull-up below \(R_{\min}\); the driver is being over-driven |
| A bus hangs with SDA low and no clock | A wedged target or a lost master; issue STOP and a bounded bus clear |
| An SMBus device rejects a frame with a PEC error | CRC-8 mismatch; check byte order and whether the address byte was included |
| A new board needs 1 Mbit/s and 10 sensors | I3C push-pull SDR and dynamic addressing; I2C cannot reach it at 400 pF |
| A sensor must interrupt a 1 kHz loop immediately | I3C in-band interrupt; polling at 400 kHz costs a full transaction per sample |

### Structured Diagrams

The transfer below is drawn at the level of conditions rather than
nanoseconds. The `▼` marks are sample points; the master samples SDA on the
rising edge of SCL, and every SDA transition except START and STOP happens
while SCL is low.

```
        START            address 0x48 + W                   ACK        repeated START      STOP
         ▼                     ▼                            ▼               ▼               ▼
SCL  ────┐   ┌───┐   ┌───┐   ┌───┐   ┌───┐   ┌───┐   ┌───┐  ┌───┐   ┌───┐  ┌───┐   ┌───┐  ┌───
         └───┘   └───┘   └───┘   └───┘   └───┘   └───┘   └───┘  └───┘   └───┘  └───┘   └──┘
SDA  ────────┐       ┌───────┐       ┌───────┐       ┌───────┐      ┌───────────┐      ┌──────
             └───────┘       └───────┘       └───────┘       └──────┘           └──────┘
             ▲                                               ▲
             │                                               │
          SDA falls                                      ACK: target holds
          while SCL high                                  SDA low for one clock
```

One bit, expanded, with the windows that the resistor controls:

```
            t_r                 t_f                  t_SU;DAT     t_HD;DAT
          <----->             <----->                <------>     <------>
SDA   ─────────────┐                        ┌────────────────────────────
                   └────────────────────────┘
SCL   ─────────────────────┐          ┌──────────────────────────────────
                           └──────────┘
                           ▲          ▲
                        sample      SCL rising edge
                        point       (data must already be stable)
```

The state machine stores every fault rather than inferring it. Each edge is
labelled `event / action`; a state with no exit would be a defect, so `lost`
and `timed_out` both exit through STOP.

```
                  start / reset PEC, start budget
        ┌──────────────────────────────────────────────┐
        │                                              ▼
     ┌──────┐   start / keep PEC   ┌─────────┐  address(ack) / load   ┌──────┐
     │ idle │─────────────────────▶│ address │───────────────────────▶│ data │
     └──────┘                      └─────────┘                        └──────┘
        ▲                               │                                │
        │                               │ address(nack) / stay          │ stop / release
        │                               ▼                                ▼
        │                          ┌─────────┐                      ┌──────┐
        │                          │ address │                      │ stop │
        │                          └─────────┘                      └──────┘
        │
        │      released SDA reads 0 / set lost        budget expires / set timed_out
        │   ┌──────────────────────────────────┐   ┌──────────────────────────────┐
        └───│ lost                             │   │ timed_out                    │
            └──────────────────────────────────┘   └──────────────────────────────┘
                     │ stop / release                       │ stop / release
                     └──────────────► stop ◄─────────────────┘
```

The STM32G4 timing register is the shape this chapter uses for the worked
example. `PRESC` divides the 170 MHz kernel clock; the two period fields count
one less than the number of ticks; `SCLDEL` and `SDADEL` set the data setup and
hold windows that the rise time must fit inside.

| Bits | Field | Reset | Access | Description |
|:--|:--|:--|:--|:--|
| 31:28 | `PRESC` | 0x0 | RW | Prescaler; \(t_{\text{PRESC}} = (\text{PRESC}+1)/f_{\text{I2CCLK}}\) |
| 27:24 | reserved | 0x0 | — | Reserved, write zero |
| 23:20 | `SCLDEL` | 0x0 | RW | Data setup; \(t_{\text{SU;DAT}} = (\text{SCLDEL}+1)\,t_{\text{PRESC}}\) |
| 19:16 | `SDADEL` | 0x0 | RW | Data hold; \(t_{\text{HD;DAT}} = (\text{SDADEL}+1)\,t_{\text{PRESC}}\) |
| 15:8 | `SCLH` | 0x0 | RW | SCL high; \(t_{\text{HIGH}} = (\text{SCLH}+1)\,t_{\text{PRESC}}\) |
| 7:0 | `SCLL` | 0x0 | RW | SCL low; \(t_{\text{LOW}} = (\text{SCLL}+1)\,t_{\text{PRESC}}\) |

The timeout register is the SMBus defence in hardware. Both counters share a
tick of 2048 kernel clock periods; at 170 MHz that is 12.047 µs, so the largest
value that stays inside 35 ms is 2904, which gives 34.996 ms.

| Bits | Field | Reset | Access | Description |
|:--|:--|:--|:--|:--|
| 31 | `TEXTEN` | 0 | RW | Enable the extended clock timeout |
| 30:28 | reserved | 0x0 | — | Reserved, write zero |
| 27:16 | `TIMEOUTB` | 0x000 | RW | Extended timeout; \(({\text{TIMEOUTB}}+1)\times 2048\,t_{\text{I2CCLK}}\) |
| 15 | `TIMOUTEN` | 0 | RW | Enable the bus-idle timeout |
| 14:12 | reserved | 0x0 | — | Reserved, write zero |
| 11:0 | `TIMEOUTA` | 0x000 | RW | Idle timeout; \(({\text{TIMEOUTA}}+1)\times 2048\,t_{\text{I2CCLK}}\) |

The digital filter is not in the timing register; it is in the control register
and it removes spikes shorter than its setting. A filter longer than the
shortest legal pulse eats the pulse, so it must be chosen against the mode's
minimum high and low times, not against the noise seen on a bench.

| Bits | Field | Reset | Access | Description |
|:--|:--|:--|:--|:--|
| 11:8 | `DNF` | 0x0 | RW | Digital noise filter, 0 to 15 kernel clock periods |
| 3:3 | `ANFOFF` | 0 | RW | Disable the analogue filter when set |
| 0:0 | `PE` | 0 | RW | Peripheral enable |

The I3C command space divides into broadcast codes, which every target
executes, and direct codes, which carry a target address. The table lists the
codes used by the chapter's assignment and discovery flow.

| Code | Name | Type | Purpose |
|:--|:--|:--|:--|
| 0x00 | ENEC | broadcast | Enable events for the target |
| 0x01 | DISEC | broadcast | Disable events |
| 0x06 | RSTDAA | broadcast | Reset all dynamic addresses |
| 0x07 | ENTDAA | broadcast | Enter dynamic address assignment |
| 0x08 | SETMWL | broadcast | Set the maximum write length |
| 0x09 | SETMRL | broadcast | Set the maximum read length |
| 0x29 | SETDASA | direct | Assign a dynamic address from the static one |
| 0x2A | SETNEWDA | direct | Replace a dynamic address |
| 0x8D | GETPID | direct | Read the provisional ID |
| 0x8E | GETBCR | direct | Read the bus characteristic register |
| 0x8F | GETDCR | direct | Read the device characteristic register |
| 0x90 | GETSTATUS | direct | Read the target status |

The comparison that decides a new board is not a slogan. It is a table of the
constraints the application actually has.

| Property | I2C | SMBus | I3C |
|:--|:--|:--|:--|
| High level | pull-up RC | pull-up RC | push-pull in SDR |
| Maximum clock | 100 kHz, 400 kHz, 1 MHz | 100 kHz, 400 kHz, 1 MHz | 12.5 MHz SDR |
| Addressing | 7 or 10 bits, static | 7 bits, reserved ranges | dynamic, assigned at run time |
| Acknowledge | ACK bit per byte | ACK bit per byte | parity in the header |
| Flow control | clock stretching | clock stretching, 35 ms cap | no stretching; IBI or flow control |
| Error detection | none | PEC (CRC-8) | parity and CRC-5 on some commands |
| Interrupt | none, polled | ALERT line | in-band interrupt |
| Multi-master | arbitration | arbitration | arbitration in open-drain phases |
| Typical use | sensors, EEPROM | managed system bus | high-rate sensors, hubs |

The memory cost of the model is small and fixed. The controller is 16 bytes,
the I3C table is 43 bytes, and neither grows with the number of transactions.

| Object | Field | Bytes | Notes |
|:--|:--|:--|:--|
| `I2cController` | state | 1 | enumerated state, not a bit mask |
| | address, PEC | 2 | seven-bit address and CRC accumulator |
| | byte count | 2 | transaction length |
| | read flag | 1 | direction of the current transfer |
| | timeout | 8 | 35 ms countdown and flags |
| | padding | 2 | alignment to 4 bytes |
| `I3cBus` | devices | 40 | eight entries of five bytes |
| | count, IBI source, pending | 3 | table occupancy and interrupt state |

### Implementation

The header has three layers. The window functions are pure arithmetic:
`rise_time_ns()` multiplies in 64 bits to avoid overflow, and `pullup_window()`
rounds \(R_{\min}\) up and \(R_{\max}\) down. `e24_choice()` scans 24 mantissas
over eight decades and returns the largest value inside the window. The
controller stores its state, PEC accumulator, and transaction budget; every
step returns `Expected`, and fault states are entered only by the steps that
detect them. The I3C table is a fixed array with a linear search; eight entries
make an index structure pointless and an allocation path impossible.

Footprint: `I2cPullupWindow` 32 bytes, `I2cController` 16, `I3cBus` 43.
`e24_choice()` performs at most 192 comparisons, the CRC eight bit steps per
byte, and each I3C lookup scans at most eight entries. No function allocates,
throws, or touches a register: the register block belongs to the HAL, and this
header models only the values a driver writes into it.

MISRA C++:2023 rationale: every narrowing conversion is an explicit
`static_cast`; the CRC masks are cast to `u8` before assignment so promotion
cannot change the stored value. There is no bit-field, pointer arithmetic,
`reinterpret_cast`, virtual dispatch, or global mutable state. The one
deliberate deviation is the `u64` product in `rise_time_ns()`, wider than the
public vocabulary but needed to keep the intermediate exact; it is documented
and never escapes.

The window rounds \(R_{\min}\) up and \(R_{\max}\) down, so an integer resistor
that passes also passes the real-valued inequality; a crossed window names the
constraint to relax.

```cpp
@@EXCERPT:code/include/serial/ch21_i2c_i3c.hpp:118:183@@
```

The PEC is CRC-8 over the address byte, command, and data in wire order, eight
bit steps per byte with the polynomial named once.

```cpp
@@EXCERPT:code/include/serial/ch21_i2c_i3c.hpp:218:239@@
```

`write` and `read` share the PEC accumulator and refuse the wrong direction. `arbitrate_bit` is the wired-AND rule: a master that released SDA but reads it low has lost and must stop. `sample_clock` drains the 35 ms SMBus budget on every sample, so a stretched clock is bounded rather than trusted.

```cpp
@@EXCERPT:code/include/serial/ch21_i2c_i3c.hpp:359:430@@
```

`I3cBus::assign_dynamic_address` rejects a reserved or duplicate address before it scans for a free slot. The table holds eight devices, and a ninth is refused rather than overwriting an entry.

```cpp
@@EXCERPT:code/include/serial/ch21_i2c_i3c.hpp:517:538@@
```

The test excerpt fills the I3C table to eight entries and proves that the ninth is refused, then exercises the single pending in-band interrupt: a second request before the first is serviced is `arbitration_lost`, the serviced request returns its source, and an unknown source is `nack`.

```cpp
@@EXCERPT:code/tests/test_ch21.cpp:320:356@@
```

### Lab 1 — Guided: compute the window for the Line 7 bus

1. Write down the five inputs: \(C_b = 400\) pF, \(t_r = 300\) ns,
   \(V_{CC} = 3300\) mV, \(V_{OL} = 400\) mV, \(I_{OL} = 3\) mA.
2. Compute \(R_{\min}\) by hand, then call `pullup_window(400, 300, 3300)` and
   compare. Confirm that `valid()` is false and that `reason` is
   `I2cError::rise_time`.
3. Repeat with \(C_b = 320\) pF and confirm the window \([967, 1106]\) Ω; the
   largest E24 value is 1.1 kΩ, not the installed 1.0 kΩ.
4. Repeat with 400 pF at the Standard-mode limit of 1000 ns, confirm that the
   window reopens, and check that 2.7 kΩ gives a rise time of 916 ns.
5. On a scope, measure the 0.3-to-0.7 \(V_{CC}\) rise at the far connector and
   compare it with `rise_time_ns(1000, 400)`. Explain any difference by the
   probe capacitance and the actual harness length.

### Lab 2 — Independent: trace an arbitration loss

1. Construct two `I2cController` instances and drive them from one shared
   line model: the line is low when either master drives low.
2. Give master A the address 0x48 and master B the address 0x50. At bit 5 of
   the address byte, A drives 0 and B releases; call `arbitrate_bit()` on both
   and record which one returns `arbitration_lost`.
3. Prove that the loser cannot write another byte and cannot issue a repeated
   START, and that its `stop()` succeeds without disturbing the winner.
4. Extend the model with a third master and show that the lowest address always
   wins, because the first differing bit is a 0 for the lowest address.
5. Add a retry policy in the test: after the winner's STOP, the loser starts a
   new transaction with a fresh PEC and a fresh 35 ms budget.

### Lab 3 — Challenge: SMBus PEC and an I3C interrupt

1. Build the frame 0x90, 0x01, 0x80 by stepping `I2cController` through
   `start()`, `address(0x48, false)`, `write(0x01)`, and `write(0x80)`.
2. Compare `pec()` with `smbus_pec()` and with the hand-computed 0x35. Then
   corrupt one data byte and show that the PEC changes.
3. Add the 35 ms budget to the same transaction and drive
   `sample_clock()` to 34 999 µs and 35 000 µs; show that the second call
   returns `I2cError::timeout` and moves the controller to `timed_out`.
4. On an `I3cBus`, assign two dynamic addresses, raise an IBI from the second
   target, and show that a second IBI while one is pending returns
   `arbitration_lost`.
5. Compute the IBI time at 12.5 MHz with four data bytes and compare it with
   the 2.5 µs bit period of the 400 kHz I2C bus in this chapter.

### Common Pitfalls

::: {.pitfall title="Sizing the pull-up for DC current only"}
Root cause: only \(R_{\min}\) is computed from the sink rating, a 1 kΩ resistor
is chosen because it is familiar, and the rise time is never evaluated. A
400 pF bus with a 3 mA driver then has \(R_{\max} < R_{\min}\), unnoticed until
a second sensor is fitted. Fix: compute both bounds from measured capacitance,
reject the mode when the window is empty, and keep the capacitance budget beside
the resistor value.
:::

::: {.pitfall title="Treating a repeated START as a fresh START"}
Root cause: firmware resets the PEC accumulator and transaction timer on every
START, so a repeated START loses the address byte and restarts the 35 ms budget;
the receiver then rejects a correct frame. Fix: distinguish fresh from repeated
START in the controller state, keep the accumulator and budget across a repeated
START, and reset only after idle or STOP.
:::

::: {.pitfall title="No timeout on a stretched clock"}
Root cause: the master toggles SCL on a timer and never samples the released
line, so a stretching target is talked over or a target holding SCL low hangs
the driver. Fix: sample SCL after release, count the transaction against the
35 ms budget, and abort with STOP plus a bounded bus clear when it expires.
:::

::: {.pitfall title="Computing the PEC over data bytes only"}
Root cause: the CRC starts after the address byte, so a correct payload with a
corrupted address passes. The address is part of the SMBus packet and selects
the device; an aliased address is exactly what the PEC must catch. Fix: seed the
accumulator with the address byte in wire order, including the read/write bit,
then append command and data.
:::

### Chapter Summary

The invariant of this chapter is an interval, not a value. An open-drain bus is
valid only when the installed pull-up lies between the DC lower bound set by
the sink rating and the RC upper bound set by the mode's rise-time limit, and
the interval must be computed for the bus capacitance that will actually be
installed, including the sensors added in the next revision. When the bounds
cross, the correct answer is a different mode, a buffered segment, or a
multiplexed bus, not a resistor outside the interval.

The second half of the invariant is temporal. A master must sample the released
SCL line, bound the transaction at 35 ms for SMBus, and store the two fault
states that a shared bus can produce: arbitration loss and timeout. A losing
master withdraws; a timed-out master releases the bus with STOP. The decode of
START, repeated START, and STOP is part of the same physical budget, because
all three depend on where SDA crosses \(V_{IH}\) relative to SCL. Line 7 failed
because a 39 ns rise-time excess turned a repeated START into a STOP and the
resulting wrong register was numerically plausible.

### Exercises

#### Exercise 1 — Window at 5 V and 250 pF

A 5 V system has 250 pF of bus capacitance, a 3 mA sink rated at 0.4 V, and
needs to choose between 400 kHz and 100 kHz. Compute \(R_{\min}\), \(R_{\max}\)
for both modes, decide whether a resistor exists in each case, and select the
largest E24 value where one does. State the rise-time margin of the selection.

#### Exercise 2 — Decode a timing register

An I2C peripheral runs from a 160 MHz kernel clock with
`TIMINGR = 0x7042_1818`. Decode `PRESC`, `SCLDEL`, `SDADEL`, `SCLH`, and
`SCLL`, compute the SCL frequency, the data setup and hold times, and the
rise-time ceiling for a 400 pF bus. Then compute the largest `TIMEOUTA` value
that keeps the SMBus idle timeout at or below 35 ms when the same block runs
from a 170 MHz kernel clock.

#### Exercise 3 — Design a bounded retry policy

After an arbitration loss the master must wait for the winner's STOP and then
retry. Design an `I2cRetryPolicy` type with a fixed-capacity attempt counter,
a backoff that doubles from the measured transaction time, and a hard cap of
three retries. Prove with a constexpr test that the total retry time cannot
exceed 35 ms for a transaction whose measured duration is 0.5 ms, and that a
fourth attempt is refused with `I2cError::timeout`.

#### Exercise 4 — Debug a 420 ns rise

A 3.3 V, 400 kHz bus has 1.5 kΩ pull-ups and a measured rise time of 420 ns at
the far connector. Compute the actual bus capacitance, the window at that
capacitance, and the exact error that `check_pullup()` returns for the
installed resistor. Then specify three repairs with numbers: one resistor
change, one mode change, and one topology change.

#### Exercise 5 — SMBus PEC by hand

Compute the PEC for a read transaction to address 0x48: the address byte
0x91, then data bytes 0x12 and 0x34. Work the CRC bit by bit, state the final
value, and verify it with `smbus_pec()`. Explain why the address byte is
included and what a receiver does when the PEC does not match.

### Connections

This chapter closes the synchronous-serial pair that began with Chapter 20. The
SPI master of Chapter 20 pushes data with a driven clock and has no arbitration,
no acknowledge, and no shared bus; the I2C controller here shares two wires, so
every mechanism in this chapter exists because more than one device can drive
them. Chapter 18's UART framing reappears in the SMBus byte timing, and Chapter
19's Modbus engine shows the same retry-and-timeout discipline at the
application layer.

The next chapter, Chapter 22, takes the same open-drain physics to 1-Wire, LIN,
and SENT, where the bus is either single-wire or single-master and the timing
budget changes shape again. Appendix C contains the worked solutions to the five
exercises; Appendix D's comparison matrix places I2C, SMBus, and I3C beside the
fieldbuses of Volume V so that a gateway design can choose a transport by its
constraints rather than by habit.