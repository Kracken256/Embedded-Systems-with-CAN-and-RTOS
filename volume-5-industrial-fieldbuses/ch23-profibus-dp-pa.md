## PROFIBUS DP, PA

::: {.chaptermeta}
Chapter 23 of 37 · Volume V · test_ch23
:::

At 09:12 on 14 March 2023 the clean-in-place skid at a dairy in Heerenveen
stopped with six filler heads over open bottles. The line controller was a
Siemens S7-300 with an integrated DP master. Thirty-two stations shared a
1.5 Mbit/s segment: the PLC, an HMI, and thirty slaves on remote I/O racks,
valve islands, and two servo drives. The diagnostic buffer held two entries
the team read as separate faults. One read `TTR overrun: 30144 > 20000 bit
times`; the other, `Station 12: watchdog expired`. The team replaced the
repeater at station 17,
then the master, then the 24 V supply. The line ran for one batch and stopped
again. Nothing in the copper was broken. The per-station exchange had grown by
thirty bytes.

A recipe change had added batch-traceability data to the process image. The
programmer extended the configured module for all thirty slaves, not only
the two that needed the new fields. A request-and-response exchange that had
occupied 36 bytes on the wire now occupied 66. At 1.5 Mbit/s each byte is an 11-bit UART
character: start, eight data, parity, stop. The worst-case rotation grew from 19,584 to 30,144 bit times, or 13.056
to 20.096 ms, against a configured target of 20,000 bit times, or 13.333 ms,
and a 20 ms slave watchdog. The rotation missed the watchdog by 96 µs, about
thirteen characters. The failure was deterministic: it held for every exchange of the new recipe
and none of the old.

::: {.designcard title="Three budgets, one bus"}
A PROFIBUS DP segment is trustworthy only when three independent budgets are
checked before the first cyclic byte is exchanged: the telegram boundary must
be recoverable from its delimiters, length, and FCS; the worst-case token
rotation must fit both the configured target rotation time and the smallest
slave watchdog; and the MBP segment must deliver its devices inside the FISCO
voltage, current, power, spur, and energy limits.
:::

### Learning Objectives

By the end of this chapter you will be able to:

1. Decode SD1, SD2, SD3, and SD4 telegrams, compute the frame check sequence
   from the correct span, and explain why the four start delimiters have a
   Hamming distance of four.
2. Derive \(T_{\text{SLOT}}\), \(T_{\text{SDR}}\), \(T_{\text{IDT}}\),
   \(T_{\text{TR}}\), and \(T_{\text{TRR}}\) from the baud rate, station
   count, and per-station exchange length, and decide whether a configuration
   is admissible.
3. Trace a master through `W_START`, `W_TOKEN`, `W_USER`, and `W_CTRL`,
   including the GAP update, the frame-count bit, and the retry limit.
4. Compute the worst-case differential noise margin and the fail-safe bias of
   a PROFIBUS RS-485 segment, and explain why a PA terminator is not the same
   circuit.
5. Size an MBP segment by device current, source power, far-end voltage, and
   cable spark energy, and state which limit binds for a hydrogen area.

### The Problem

#### Heerenveen, 09:12

The skid's master exchanged one request and one response with each of thirty
slaves per token rotation. Between tokens the ring also spent time on the token
frame, the repeater turnaround gap, and the synchronisation pause before the
next telegram. The team sized the segment with a simple rule: multiply the
exchange bytes by eleven, multiply by the station count, and set the watchdog
to 20 ms. The rule omits the 216 bit times of token, idle gap, and
synchronisation pause that every station contributes. At 36 bytes it predicted
8.45 ms against 13.056 ms worst case, both inside 20 ms; at 66 bytes, 15.5 ms
against 20.096 ms.

A DP slave knows only the watchdog time loaded during parameterisation, not
when the master will next address it. If no valid request telegram arrives
before that timer expires, the slave fails its outputs safe and reports a
watchdog error. The master compares the measured token
rotation \(T_{\text{TR}}\) with the configured target \(T_{\text{TRR}}\).
When \(T_{\text{TR}}\) exceeds \(T_{\text{TRR}}\), the master defers
low-priority work — acyclic parameter reads, diagnostic uploads, and GAP
polling — so the cyclic exchange can complete. That protects the cyclic data only if the
rotation fits the watchdog; it cannot create time the exchange has already
spent.

The second entry, `TTR overrun`, was not a separate fault: it was the master
admitting the configuration had crossed the target, and the watchdog entry was
the slave's response to the same arithmetic. The tool treats the watchdog as a
slave parameter and the rotation as a master parameter, so it accepts the pair
until the master measures the overrun. Replacing hardware could not change
either number. The only repairs were a shorter exchange, fewer stations, a
higher baud rate, or a higher watchdog — each with a consequence to record.

### The Solution

The solution is three explicit budgets, checked in the order they can
invalidate the data.

The first budget is the frame. A byte stream is not a telegram until a start
delimiter, a valid length, a matching end delimiter, and a matching FCS agree.
The decoder therefore checks the delimiter, the length, the available bytes,
the end delimiter, and finally the FCS: a bad delimiter means no length can be
trusted, and a bad length means the FCS span is unknown. Only then does the FCS have a defined input. It is a plain arithmetic sum, not
a CRC, costing one add per byte; its limits follow.

The second budget is the token rotation. For \(N\) charged stations, the worst case assumes each receives the token,
completes one maximum exchange, and passes it on. The rotation is the sum of
token frame, token-pass idle, exchange, and synchronisation pause, multiplied
by \(N\), and it must not exceed the target rotation. The target must sit below
the smallest watchdog with retry margin: keep the watchdog at least twice the
target and the target at least 1.2 times the rotation, so one retry and one GAP
poll fit.

The third budget is the MBP segment. A PA segment is a current loop: one source
feeds every device, and the last device sees the source voltage minus the cable
drop. It is admissible only if device count, current, source power, far-end
voltage, spur lengths, and cable spark energy all fit. Current and power bound the source, voltage the cable, and energy the
inductance that could ignite the atmosphere. In hydrogen energy usually binds,
not power.

The header keeps the three budgets as self-contained types: a stateless codec,
a token ring that owns its state and fixed station table, and a `constexpr` MBP
check. There is no global state: the codec is lock-free from interrupt or
task, and the ring has one owner.

### Theoretical Foundations

#### RS-485 is a switched differential pair

PROFIBUS DP uses a shielded twisted pair driven differentially: the driver
asserts a voltage between A and B, and the receiver compares the difference
with a threshold. The difference carries the data; the common-mode voltage is
what the cable, shield, and isolation must tolerate. An RS-485 driver produces
at least 1.5 V into 54 Ω, and a receiver resolves 200 mV, the margin available
before cable and connector loss.

The cable is a transmission line. At 1.5 Mbit/s the bit time is 667 ns and the
edge contains frequencies well above the bit rate. Both
ends must be terminated close to the characteristic impedance, or the edge
reflects and the crossing point moves with temperature and stub length.
PROFIBUS DP fits a 220 Ω resistor across A and B at each end, with a 390 Ω
pull-up to 5 V and a 390 Ω pull-down to ground, so the two ends present about
110 Ω. That divider holds the idle differential at about 1.1 V when every
driver is tri-stated.

Standard segment lengths: 1200 m at 9.6–93.75 kbit/s, 1000 m at
187.5 kbit/s, 400 m at 500 kbit/s, 200 m at 1.5 Mbit/s, and 100 m above
3 Mbit/s. A repeater adds a segment but also delay, which the slot time must
cover. The 32-node limit is a driver-load limit, not a protocol limit: the
address space allows 126 stations, and repeaters extend reach within each
segment's electrical limit.

#### The FDL telegram is delimited by a small alphabet

PROFIBUS FDL uses four start delimiters, one end delimiter, and one short
confirmation:

| Name | Value | Length | Use |
|:--|:--|:--|:--|
| SD1 | `0x10` | 6 bytes | no data field |
| SD2 | `0x68` | variable | 1 to 246 data bytes |
| SD3 | `0xA2` | 14 bytes | exactly 8 data bytes |
| SD4 | `0xDC` | 3 bytes | token |
| ED | `0x16` | 1 byte | end delimiter |
| SC | `0xE5` | 1 byte | short acknowledgement |

SD1–SD4 and SC differ in at least four bit positions, so a single bit error
cannot turn one into another and a burst is likely to produce a non-delimiter:
a Hamming distance applied to the framing alphabet rather than to a data word.

An SD2 frame carries its own length twice: LE counts DA, SA, FC, and the PDU,
and LEr is its bitwise complement. A receiver that trusts LE alone can be fooled
by one bit flip into reading a short frame as long, or a long frame as short;
the complement turns that into a length error before the buffer is overrun. The
total is LE plus six bytes, so the maximum LE of 249 gives 246 data bytes and a
255-byte frame.

The FCS is the low byte of the arithmetic sum of DA, SA, FC, and the PDU. It is
not a CRC, is not complemented, and does not cover the delimiters or length
bytes, which have their own Hamming and complement checks. It detects every single-bit error and every pattern with a nonzero byte sum; a
compensating pattern that wraps to zero escapes. Hence each character carries a
parity bit and the physical layer is specified for a low error rate.

#### The token ring is a timed contract

Active stations may hold the token and initiate telegrams; passive stations
only answer. The active stations form a logical ring ordered by address. A
token-holding master runs high-priority cycles first and low-priority cycles
only while rotation is below target. It then sends an SD4 token to the next
active station.

The ring is not fixed: each master keeps a list of active stations (LAS) and a
gap list (GAPL). It learns the ring from token telegrams and discovers stations
by polling the address gap to its successor. When time remains in a token pass, the master sends
exactly one Request FDL Status into the gap before passing the token. Once it
has polled the entire gap, it pauses for \(G\) target rotations,
\(G \times T_{\text{TRR}}\), where \(G\) is the GAP update factor, and starts
the scan again. A station answering "ready to enter ring" joins the LAS and receives the
token.

Four timers and two rotation budgets make the ring safe. \(T_{\text{SLOT}}\)
bounds the wait for a response; \(T_{\text{SDR}}\) is the responder's station
delay, bounded below to avoid collision and above to avoid a slot timeout.
\(T_{\text{IDT}}\) is the pause between telegrams and \(T_{\text{IDT2}}\) the
longer gap at token handover; \(T_{\text{TRR}}\) and \(T_{\text{TR}}\) are the
target and measured rotations whose difference gates low-priority work.

The frame-count bit, FCB, makes a retry idempotent: the initiator toggles it
for each new request, and a responder that sees the same FCB repeats its stored
response instead of executing the write again.

#### MBP is a current loop with an ignition budget

PROFIBUS PA uses the MBP physical layer, a 31.25 kbit/s Manchester-encoded
current loop that carries power and data on the same pair. The source supplies a
nominally 17.5 V trunk; each device draws a current; the data appear as
±9 mA current modulation. The two 100 Ω terminators, each in series
with 1 µF, present about 50 Ω at the Manchester rate while blocking DC: about
5 Ω at 31.25 kHz and open at DC.

The intrinsic-safety budget is separate. A hazardous-area segment must not
store ignition energy if a fault opens the loop: cable
inductance stores \(\tfrac{1}{2} L I^2\) and capacitance stores
\(\tfrac{1}{2} C V^2\). FISCO bounds source voltage, current, power, and
capacitance, plus cable inductance and capacitance per kilometre. The gas group
sets the minimum ignition energy: IIC (hydrogen) is the demanding case at about
17 µJ, IIB (ethylene) about 70 µJ. This is screening, not certification; the
installation needs an entity assessment with actual source, cable, and device
parameters.

### Mathematical Derivation

#### Differential noise margin

The receiver decision is correct while the differential voltage at its pins
exceeds its threshold. The worst case subtracts the threshold and the cable
loss from the minimum driver output:

$$
V_{\text{margin}} = V_{\text{driver,min}} - V_{\text{threshold,max}} - V_{\text{loss}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(V_{\text{margin}}\) | worst-case differential noise margin | V |
| \(V_{\text{driver,min}}\) | minimum differential driver output | V |
| \(V_{\text{threshold,max}}\) | maximum receiver decision threshold | V |
| \(V_{\text{loss}}\) | cable, connector, and stub attenuation | V |

With \(V_{\text{driver,min}} = 1.5\) V, \(V_{\text{threshold,max}} = 0.2\) V,
and \(V_{\text{loss}} = 0.3\) V, the margin is 1.0 V. That is comfortable for a
shielded segment, but no license to remove termination: an unmatched line
converts margin into ringing that can cross the threshold twice at one bit
boundary.

#### Fail-safe bias

When all drivers are tri-stated, the bias network must hold the pair above the
receiver threshold. The two end networks are in parallel, so the differential
termination is half of the end resistance:

$$
R_{\text{term}} = \frac{R_{\text{end}}}{2}, \qquad
V_{\text{idle}} = I_{\text{bias}} R_{\text{term}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(R_{\text{term}}\) | differential termination with both ends fitted | Ω |
| \(R_{\text{end}}\) | resistance across A and B at one end | Ω |
| \(V_{\text{idle}}\) | idle differential voltage | V |
| \(I_{\text{bias}}\) | current through the bias divider | A |

For the PROFIBUS DP end network, \(R_{\text{end}} = 220\ \Omega\), so
\(R_{\text{term}} = 110\ \Omega\). The 390 Ω pull-up and pull-down form a divider
with the 220 Ω resistor; the open-circuit voltage at one end is
\(5 \times 220 / (390 + 220 + 390) = 1.1\) V, and two ends in parallel hold the
same voltage. The idle differential is therefore about 1.1 V, well above the
200 mV threshold, and the bias current is about 10 mA. An unpowered termination
loses that bias, so the idle level floats and the first telegram after a quiet
period is framed unpredictably.

#### Frame check sequence

The FCS covers the address, function, and payload bytes:

$$
\text{FCS} = \left(\sum_{i=\text{DA}}^{\text{last PDU byte}} b_i\right) \bmod 256.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\text{FCS}\) | frame check sequence byte | 1 |
| \(b_i\) | byte at offset \(i\) in the covered span | 1 |
| \(\text{DA}\) | first covered byte, the destination address | 1 |
| \(\text{last PDU byte}\) | final payload byte before the FCS | 1 |
| \(256\) | arithmetic modulus for an 8-bit sum | 1 |

For the worked frame with DA = 3, SA = 2, FC = `0x5D`, and PDU = `01 02 03`,
the sum is \(3 + 2 + 93 + 1 + 2 + 3 = 104 = 0x68\). The FCS is `0x68` and the
frame is:

```text
68 06 F9 68 03 02 5D 01 02 03 68 16
```

The frame is twelve bytes, 132 bit times, or 88 µs at 1.5 Mbit/s.

#### SD2 length and frame size

The length byte counts the three header bytes and the payload, and its
complement closes the check:

$$
L_E = 3 + L_{\text{PDU}}, \qquad
L_{Er} = 255 - L_E, \qquad
L_{\text{frame}} = L_E + 6.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L_E\) | SD2 length byte | bytes |
| \(L_{\text{PDU}}\) | payload length | bytes |
| \(L_{Er}\) | complemented length byte | bytes |
| \(L_{\text{frame}}\) | total frame length on the wire | bytes |
| \(3\) | DA, SA, and FC | bytes |
| \(6\) | SD2, LE, LEr, SD2, FCS, and ED | bytes |

The bounds are \(1 \le L_{\text{PDU}} \le 246\), hence
\(4 \le L_E \le 249\) and \(10 \le L_{\text{frame}} \le 255\). A decoder that
accepts \(L_E = 3\) or \(250\) has accepted a frame that cannot exist.

#### Token rotation

The rotation is the sum of four per-station terms:

$$
T_{\text{TR}} = N \left(T_{\text{token}} + T_{\text{IDT2}} + T_{\text{telegram}} + T_{\text{IDT}}\right).
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{TR}}\) | worst-case token rotation time | bit times |
| \(N\) | stations charged in the rotation budget | stations |
| \(T_{\text{token}}\) | SD4 token frame, three 11-bit characters | bit times |
| \(T_{\text{IDT2}}\) | token-pass idle gap | bit times |
| \(T_{\text{telegram}}\) | complete request-and-response exchange | bit times |
| \(T_{\text{IDT}}\) | synchronisation pause before the next telegram | bit times |

The model deliberately charges every station a token pass and one complete
exchange, although only active masters pass the token. \(N\) is therefore the
number of stations charged, and \(T_{\text{TR}}\) is a conservative admission
test rather than the exact physical rotation.

At 1.5 Mbit/s the defaults used here are \(T_{\text{token}} = 33\),
\(T_{\text{IDT2}} = 150\), \(T_{\text{IDT}} = 33\). The 33-bit token is three
11-bit characters, not three 8-bit bytes. For the 66-byte failure exchange,
\(T_{\text{telegram}} = 66 \times 11 = 726\), so each station contributes
\(33 + 150 + 726 + 33 = 942\) bit times and the ring of 32 contributes
\(30{,}144\), or 20.096 ms at 667 ns per bit. For the original 36-byte exchange,
\(T_{\text{telegram}} = 396\), each station contributes 612, and the ring
contributes 19,584 bit times, or 13.056 ms.

#### Slot time

The slot time must cover the slowest responder plus the propagation and repeater
delay:

$$
T_{\text{SLOT}} \ge T_{\text{SDR,max}} + T_{\text{prop}} + T_{\text{repeater}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{SLOT}}\) | initiator response window | bit times |
| \(T_{\text{SDR,max}}\) | maximum responder station delay | bit times |
| \(T_{\text{prop}}\) | one-way cable propagation, doubled for the round trip | bit times |
| \(T_{\text{repeater}}\) | repeater and coupler turnaround | bit times |

At 1.5 Mbit/s the standard defaults are \(T_{\text{SLOT}} = 300\) and
\(T_{\text{SDR,max}} = 150\), leaving 150 bit times, or 100 µs, for the round
trip and repeater; the minimum responder delay is 11 bit times, so a fast slave
cannot collide with the tail of the request. A repeater that adds more than the
budgeted delay turns a valid response into a slot timeout, and the initiator
retries a telegram the responder already executed. FCB makes that retry safe
but does not enlarge the slot.

#### MBP current, power, and voltage

The segment current is the sum of the device currents:

$$
I_{\text{seg}} = \sum_{i=1}^{N_d} I_i \le I_{\max}(G).
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(I_{\text{seg}}\) | total segment current | mA |
| \(N_d\) | number of devices on the segment | devices |
| \(I_i\) | current drawn by device \(i\) | mA |
| \(I_{\max}(G)\) | FISCO current limit for gas group \(G\) | mA |

The source power is the product of the source voltage and the segment current:

$$
P_S = V_S I_{\text{seg}} \le P_{\max}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(P_S\) | power delivered by the source | mW |
| \(V_S\) | nominal source voltage | V |
| \(I_{\text{seg}}\) | total segment current | mA |
| \(P_{\max}\) | FISCO power limit | mW |

The far-end voltage subtracts the loop drop:

$$
V_{\text{far}} = V_S - I_{\text{seg}} \frac{R_{\text{loop}} L}{1000} \ge V_{\min}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(V_{\text{far}}\) | voltage at the last device | mV |
| \(V_S\) | nominal source voltage | mV |
| \(I_{\text{seg}}\) | total segment current | mA |
| \(R_{\text{loop}}\) | go-and-return cable resistance | Ω/km |
| \(L\) | trunk plus total spur length | m |
| \(V_{\min}\) | minimum device voltage | mV |
| \(1000\) | metres per kilometre | m/km |

For the accepted host-test segment, ten devices at 15 mA give 150 mA and
2625 mW; the drop over 840 m at 44 Ω/km is \(150 \times 44 \times 0.840 =
5544\) mV, so the far end sees \(17{,}500 - 5544 = 11{,}956\) mV, above the
9 V floor.

#### Cable spark energy

The cable inductance stores energy in the loop current:

$$
E_L = \frac{1}{2} L I^2
    = \frac{L_{\mu H/km} \, L_m \, I_{mA}^2}{2 \times 10^9}\ \mu J.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(E_L\) | stored inductive energy | µJ |
| \(L_{\mu H/km}\) | cable inductance per kilometre | µH/km |
| \(L_m\) | cable length | m |
| \(I_{mA}\) | loop current | mA |
| \(2 \times 10^9\) | unit conversion from µH·mA² to µJ | 1 |

With \(L_{\mu H/km} = 1100\), \(L_m = 840\), and \(I_{mA} = 150\), the
inductance is 924 µH and the energy is
\(0.5 \times 924 \times 0.0225 = 10.4\) µJ, below the 17 µJ group IIC limit.
The same segment at 300 mA would store 41.6 µJ and fail group IIC even though
its power, \(17.5 \times 300 = 5250\) mW, is just under the 5.32 W limit.
Energy is therefore checked separately: current and power can both pass while
stored energy fails.

#### PA termination corner

The series capacitor in the PA terminator turns the termination into a
high-pass network:

$$
f_c = \frac{1}{2 \pi R C}, \qquad |Z_C| = \frac{1}{2 \pi f C}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(f_c\) | corner frequency of the terminator | Hz |
| \(R\) | terminator resistance | Ω |
| \(C\) | series capacitance | F |
| \(f\) | Manchester frequency of interest | Hz |
| \(Z_C\) | capacitor impedance magnitude | Ω |

For \(R = 100\ \Omega\) and \(C = 1\ \mu F\), \(f_c = 1592\) Hz. At the
31.25 kHz Manchester rate the capacitor impedance is \(5.1\ \Omega\), so the
terminator is about \(100\ \Omega\) in series with a small reactance; at DC it
is open and does not load the power loop. Two in parallel present about
\(50\ \Omega\), across which the ±9 mA modulation develops roughly 0.9 V peak
to peak.

### Pattern Recognition

| Cue in the symptom | Mechanism to check |
|:--|:--|
| A slave drops to fail-safe at a regular recipe or batch boundary | telegram length grew; recompute \(T_{\text{TR}}\) against the watchdog |
| `TTR overrun` in the master diagnostic buffer | rotation exceeds target; count token, idle, sync, and 11-bit character framing |
| One station times out while its neighbours answer | slot time or repeater delay, not the whole ring; check \(T_{\text{SDR,max}}\) and the segment length |
| FCS errors on frames that look valid in a byte trace | FCS span starts at DA; check LE, LEr, and the end delimiter before the sum |
| A new master never enters the ring | GAP polling is starved by TTR overrun, or the station answers "master not ready" |
| PA devices reset when a second device is added | segment current or far-end voltage; check the 9 V floor and the 380 mA/460 mA group limit |
| A hydrogen segment passes the power budget but fails certification | cable inductance energy; shorten the trunk or split the segment |
| The bus is quiet but the differential pair sits at an undefined level | missing or unpowered fail-safe bias; check the 390 Ω/220 Ω termination networks |

### Structured Diagrams

The rotation is a sequence of ownership intervals, not one telegram. The
diagram shows three masters and one slave exchange; the vertical axis is time.

```text
time
 |  M3 owns token            M5 owns token             M9 owns token
 |  W_USER                   W_USER                    W_USER
 |
 |  [SD2 request to slave]   [SD2 request to slave]    [SD2 request to slave]
 |  [wait T_SDR]             [wait T_SDR]              [wait T_SDR]
 |  [SD2 response]           [SD2 response]            [SD2 response]
 |  [SD4 token to M5]        [SD4 token to M9]         [SD4 token to M3]
 |  [T_IDT2 = 150 bits]      [T_IDT2 = 150 bits]       [T_IDT2 = 150 bits]
 |  M3 -> W_TOKEN            M5 -> W_TOKEN             M9 -> W_TOKEN
 |
 |<--------------------- T_TR, one full rotation --------------------->|
 |<--------------------- T_TRR, the contract ------------------------->|
```

The master state machine has four states. `W_START` is reset and self-test;
no user telegram is sent. `W_TOKEN` listens for an SD4 token carrying this
master's address. `W_USER` owns the token and runs the high-priority cycle
first. `W_CTRL` passes the token, waits for confirmation, and updates the GAP if
time remains. A failed pass increments the retry counter; after the limit the
master returns to `W_START` and leaves the ring.

The SD2 frame layout is the map a decoder follows. Every offset is in bytes
from the first start delimiter.

| Offset | Field | Size | Meaning |
|:--|:--|:--|:--|
| 0 | SD2 | 1 | start delimiter `0x68` |
| 1 | LE | 1 | DA + SA + FC + PDU length |
| 2 | LEr | 1 | bitwise complement of LE |
| 3 | SD2 | 1 | repeated start delimiter |
| 4 | DA | 1 | destination address, bit 7 is the SAP flag |
| 5 | SA | 1 | source address, bit 7 is the SAP flag |
| 6 | FC | 1 | function code |
| 7 to \(L_E+3\) | PDU | \(L_E-3\) | payload |
| \(L_E+4\) | FCS | 1 | sum of bytes 4 through \(L_E+3\), low byte |
| \(L_E+5\) | ED | 1 | end delimiter `0x16` |

The function code tells the receiver what exchange is requested. Its bit
layout is the same in both directions, but the middle bits change meaning.

| Bit | Request meaning | Response meaning |
|:--|:--|:--|
| 7 | 0, reserved | 0, reserved |
| 6 | 1, request telegram | 0, response telegram |
| 5 | FCB, frame count bit | station status bit 1 |
| 4 | FCV, frame count valid | station status bit 0 |
| 3 to 0 | function code | response code |

The request function codes used here are `0x3` SDA low, `0x4` SDN low, `0x5`
SDA high, `0x6` SDN high, `0x7` MSRD, `0x9` Request FDL Status, `0xC` SRD low,
`0xD` SRD high, `0xE` Request Ident, and `0xF` Request LSAP Status. A request
has bit 6 set: SRD high with FCB = 0, FCV = 1 is `0x5D`. The
response codes are `0x0` OK, `0x1` user error, `0x2` no resources, `0x3` SAP not
enabled, `0x8` data low, `0x9` no data ready, `0xA` data high, `0xC` data not
received and low, and `0xD` data not received and high. A Request FDL Status
reply keeps OK and puts the answer in station status: `0x00`
is a slave, `0x10` a master not ready, `0x20` a master ready without the token,
and `0x30` a master ready in the ring.

An MBP segment is a powered trunk with spurs. The coupler is the only source;
terminators sit at the two electrical ends, not at every spur.

```text
 DP/PA coupler
 17.5 V source
     |
     +---- 100 ohm + 1 uF ---- trunk end A
     |
     +---- device 1 ---- device 2 ---- device 3 ----+---- trunk end B
     |                                             |
     +---- spur 1 (max 30 m)                       +---- 100 ohm + 1 uF
     |
     +---- spur 2 (max 30 m)
     |
     total spur length <= 60 m
```

### Implementation — Verified C++20

The header separates the budgets into three classes. `ProfibusFdl` is a
stateless codec: `fcs`, `length_code`, `encode`, and `decode` are pure
functions. `ProfibusTokenRing` owns the master state, a
fixed 126-entry station table, the admitted timing, the measured rotation, and
the retry counter. `MbpSafety` is a set of `constexpr` checks over `MbpSegment`.
`FieldbusError` is ordered by the validation stage, so a caller can tell
whether a frame was rejected before or after the boundary was known.

The decoder validates in the order the budgets require: delimiter, length,
complement, available bytes, end delimiter, FCS. The encoder refuses a payload
length it cannot represent, so an invalid frame cannot be created and then
discovered on the wire. `admit` moves from `W_START` to `W_TOKEN` only when the
slot covers the responder delay and the rotation fits the target; a rejected
timing leaves state and stored timing untouched. `use_token` grants only the
remaining budget, and `token_failed` returns `retry_exhausted` after the limit,
when the master returns to `W_START`.

```cpp
@@EXCERPT:code/include/fieldbus/ch23_profibus.hpp:89:103@@
```

A frame is compared against its exact total length before the FCS is read, so
truncation and an overlong frame stay distinguishable.

```cpp
@@EXCERPT:code/include/fieldbus/ch23_profibus.hpp:190:252@@
```

`derive_timings` counts four dominant terms per station and refuses a ring
that cannot fit 126 stations in 32 bits. The timing is accepted only if the
computed rotation fits the target; `admit` moves to `W_TOKEN` at that point,
and no user telegram is sent from `W_START`.

```cpp
@@EXCERPT:code/include/fieldbus/ch23_profibus.hpp:384:422@@
```

```cpp
@@EXCERPT:code/include/fieldbus/ch23_profibus.hpp:450:470@@
```

`use_token` grants only the remaining rotation budget, so a high-priority
cycle that has consumed the target cannot spend another station's time.

```cpp
@@EXCERPT:code/include/fieldbus/ch23_profibus.hpp:487:503@@
```

The MBP check is an ordered screening: termination, spur, trunk, current,
power, cable spark energy, then far-end voltage. Each limit is a named
constant, and the gas group selects the current and energy floor.

```cpp
@@EXCERPT:code/include/fieldbus/ch23_profibus.hpp:739:782@@
```

The test excerpt pins the rotation boundary. A 1000-bit hold after a 19,500-bit
rotation exceeds the 20,000-bit target by 500 bits, and the refusal leaves the
stored rotation unchanged. The ring then exhausts its retry counter and returns
to `W_START`.

```cpp
@@EXCERPT:code/tests/test_ch23.cpp:198:237@@
```

The MBP excerpt is the safety case that a current-only check would pass: a
segment inside the current budget but over the cable spark-energy floor for
hydrogen is refused with `energy_over_limit`.

```cpp
@@EXCERPT:code/tests/test_ch23.cpp:248:270@@
```

SRAM cost is visible in the types: `ProfibusFrame` is 251 bytes,
`ProfibusWire` 256, `ProfibusTiming` 44, `ProfibusStation` 3, and
`ProfibusTokenRing` 436. A receive-only device needs the two buffers; a
master-only device needs the ring. At `-Os` the FDL codec is about 1.1 kB and
`decode` alone 557 bytes, with no global constructors or virtual tables to
defeat pruning. `decode` touches at most 255 bytes, `next_active` scans at most
126 addresses, and each MBP check is arithmetic on a 14-byte structure.

The MISRA C++:2023 rationale is uniform: all widths are explicit, every
narrowing conversion is a `static_cast`, no pointer arithmetic escapes an array
or a `std::span`, no function allocates or throws, and every fallible operation
returns `Expected<T, FieldbusError>`. `[[nodiscard]]` makes an ignored result a
compile error under `-Werror`. The code uses no `goto`, bit-field, union, or
unnamed semantic limit. The one simplification is the timing model: four
dominant terms, with \(T_{\text{SET}}\), \(T_{\text{QUI}}\), and the low-priority
margin left to the configuration tool; it is conservative because every station
is charged a maximum exchange and a full token pass.

### Lab 1 — Guided: Derive the rotation and admit the ring

Work at 1.5 Mbit/s with a 400-bit telegram term and 32 stations. Compute the
per-station term by hand: \(33 + 150 + 400 + 33 = 616\) bit times. Multiply by
32 to obtain 19,712 bit times. Multiply by the exact 666.7 ns bit time to
obtain about 13.14 ms, which is below the 20,000-bit target of 13.333 ms. Call
`ProfibusTokenRing::derive_timings(1500000U, 32U, 400U)` and confirm the fields
`t_slot_bits = 300`, `t_sdr_bits = 150`, `t_bit_ns = 666`, and
`t_tr_bits = 19712`. Construct a ring with address 1, add stations 1, 5, and 9
as active, admit the timing, and confirm the state is `W_TOKEN`. Then derive a
33-station timing and call `admit` on a fresh ring; it returns `ttr_exceeded`
and leaves that ring in `W_START`. Finally, measure a real
segment with a scope: trigger on the SD4 token and mark the next SD4 token with
the same destination. Compare the measured rotation with the computed one. A
difference larger than one telegram means the model is missing a repeater
delay or a retry, not that the arithmetic is wrong.

### Lab 2 — Independent: Walk the GAP

Four masters sit at addresses 3, 5, 9, and 17. The highest station address is
20, and master 9 owns the gap from 10 to 16. It polls one gap address per token
pass when the rotation leaves enough budget. Starting at 10, list the addresses
it polls on the first complete scan. At 1.5 Mbit/s with a 400-bit exchange
budget and four masters, compute one ring rotation. A new master at address 12
powers up only after that scan. With \(G = 1\) and a target rotation
\(T_{\text{TRR}} = 20{,}000\) bit times, compute the elapsed time until the new
master is polled; repeat with \(G = 3\) and explain why discovery time grows
while the per-rotation work stays the same. Extend the host test with a local
gap cursor and a `ProfibusFdl` SD1 Request FDL Status frame; the frame is
`10 0C 09 49 5E 16`, where the FCS is the sum of DA, SA, and FC modulo 256.
Verify that the frame decodes and that the cursor advances by exactly one
address per token. State what happens when the new master answers "master
ready, without token" and when it answers "master ready, in token ring".

### Lab 3 — Challenge: Design a hydrogen MBP segment

A hydrogen area needs 24 devices, each drawing 12 mA, on a 900 m trunk with
25 m of total spur and a loop resistance of 44 Ω/km. The source is 17.5 V and
the gas group is IIC. Compute the segment current, the source power, the
far-end voltage, and the cable energy. Show which limit the header rejects
first. Then find two admissible designs: one that keeps a single segment and
shortens the trunk, and one that splits the devices across two segments fed by
two couplers. For each design, state the maximum trunk length that satisfies
both the voltage floor and the 17 µJ energy limit. Explain why power is not the
binding limit in either design, why energy binds on the single segment, and why
voltage binds after the split. Confirm the final design with
`MbpSafety::check` and record the exact fields that changed.

### Common Pitfalls

::: {.pitfall title="Pitfall: TTR without the per-station overhead"}
The most common sizing error is to multiply the data bytes by eleven and call
the result the rotation. That omits the 33-bit token, the 150-bit token-pass
idle gap, and the 33-bit synchronisation pause: 216 bit times per station, or
4.6 ms across 32 stations. A configuration with 5 ms of apparent margin may
already be over the watchdog. Fix: compute \(T_{\text{TR}}\) from the four-term
sum, then require \(T_{\text{TR}} \le T_{\text{TRR}}\) and
\(T_{\text{TRR}}\) comfortably below the smallest watchdog.
:::

::: {.pitfall title="Pitfall: the FCS span starts at the wrong byte"}
A decoder that starts the FCS span at SD2 and keeps the same length shifts the
window by four bytes: it adds `68 LE LEr 68` and drops the last four covered
bytes. For the worked frame the sum becomes `0xD4` instead of `0x68`, so the
decoder rejects it with `fcs_mismatch`. Starting at LE rather than DA
has the same problem. The FCS covers DA, SA, FC, and the PDU only. Fix: pass
the span from offset 4 with length LE, and add a test that mutates a PDU byte
while leaving the FCS untouched; the expected error is `fcs_mismatch`, not
`bad_length`.
:::

::: {.pitfall title="Pitfall: using the DP termination on a PA segment"}
The DP end network is 390 Ω to +5 V, 220 Ω across A and B, and 390 Ω to
ground. The PA end network is 100 Ω in series with 1 µF. They are not
interchangeable. Fitting DP to a PA trunk loads the 17.5 V loop with a DC path,
shifts the bias, and can push the far end below 9 V. Fitting PA to a DP trunk
terminates it at about 50 Ω instead of 110 Ω and removes the DC fail-safe bias.
Fix: match the termination to the physical layer; the PA capacitor is a DC
block, not a decoupling afterthought.
:::

::: {.pitfall title="Pitfall: passing the power check and failing the segment"}
A PA segment can satisfy \(P_S \le 5.32\) W and \(I_{\text{seg}} \le 380\) mA
and still be invalid because the last device sees less than 9 V or the cable
stores more than 17 µJ. The power check is a source check, the voltage check a
cable check, the energy check an ignition check. Fix: run all three and treat
energy as the binding constraint in hydrogen areas. A certified FISCO
assessment is still required; this arithmetic is a screening tool.
:::

### Chapter Summary

PROFIBUS DP is a token-passing ring over RS-485; PROFIBUS PA is a powered MBP
current loop. They share a protocol lineage but not a physical layer. A DP
telegram is delimited by SD1, SD2, SD3, or SD4, protected by a complemented
length and an arithmetic FCS, and scheduled by a token rotating among active
masters. The rotation is a budget: token frame, idle gap, per-station exchange,
and synchronisation pause, multiplied by the number of stations charged in the
budget. The target rotation
is a contract with the slaves' watchdogs; exceeding it drops outputs even
though every byte on the wire is valid. The MBP segment adds a second budget:
current, power, voltage, and stored energy must fit the FISCO limits, and energy
usually binds first in hydrogen. The header makes each budget a type and each
refusal an `Expected` error, so the failures cannot be confused.

### Exercises

1. A segment runs at 1.5 Mbit/s with 32 stations, a target rotation of 20,000
   bit times, and 11-bit characters. For this exercise, model the per-station
   telegram term as one SD2 frame. The token is 33 bit times, the
   token-pass idle gap is 150, and the synchronisation pause is 33. Find the
   largest SD2 frame, in bytes, that still fits the target, and the largest PDU
   that frame can carry. Show the first frame size that fails.

2. Decode the function code `0x7D`. State whether it is a request or a
   response, the FCB and FCV values, and the function. Then give the response
   byte for a slave that returns data low with no station-status bits, and the
   response byte for a master that answers a Request FDL Status as ready in the
   token ring.

3. The bytes `68 07 F8 68 05 01 5D 11 22 33 44 0D 16` arrive. Verify LE, LEr,
   the PDU length, the total frame length, and the FCS. State whether the frame
   is valid and which byte would change if the PDU were `11 22 33 45`.

4. A ring has 16 stations at 500 kbit/s, a 400-bit telegram term, and a
   target rotation of 20,000 bit times. Compute \(T_{\text{TR}}\) in bit times
   and milliseconds, the margin in bit times and milliseconds, and the maximum
   number of stations that can be admitted. Explain why the station limit does
   not change when the baud rate changes.

5. A colleague implements `decode` with
   `fcs(bytes.subspan(0U, static_cast<usize>(le)))` instead of
   `fcs(bytes.subspan(4U, static_cast<usize>(le)))`. Explain which frame types
   still decode correctly, which fail, and why. Then write a host-test check
   that distinguishes the two implementations using a frame produced by the
   correct encoder, and state the exact error the buggy decoder returns.

### Connections

This chapter is the first entry in Volume V. Chapter 11 introduced the
differential physical layer and the idea that a bus is a transmission line;
this chapter applies it to RS-485 and adds the termination and bias networks
that a DP segment needs. Chapter 19 built a serial frame engine around a silent
interval and a CRC; the FDL codec here is the contrasting design, where the
frame boundary is carried by delimiters and a length complement rather than by
silence. Chapter 24 moves to DeviceNet and CIP, which keep the producer-consumer
model but replace the token ring with CAN arbitration. Chapter 25 keeps the
same two-wire powered loop idea in HART, where the digital signal rides on a
4–20 mA current. Chapter 35 revisits the watchdog and fail-safe behaviour from
the safety layer's perspective. Appendix D compares the cycle time, topology,
and diagnostics of the fieldbuses in this volume.