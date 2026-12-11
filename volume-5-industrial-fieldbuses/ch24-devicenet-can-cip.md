## DeviceNet, CAN, CIP

::: {.chaptermeta}
Chapter 24 of 37 · Volume V · test_ch24
:::

At 02:47, Riverside Packaging's filler 3 stopped accepting recipe changes. The
line still ran — bottles filled, caps torqued, cases palletised — but the fill
volume stayed at 330 mL. A CAN capture found the cause. The spare scanner
installed after the previous week's failure came from a backup made before the
line was split. Its MAC ID was 0, not 1. Scanner A was also MAC 0. Both
transmitted Group 2 message ID 4 with the same identifier. Adapters
acknowledged the newcomer's Forward Open as a retransmission. Scanner B had a
connection table entry and a healthy HMI; it never had a producer-consumer pair.
Its outputs went nowhere.

The maintenance log called it a recipe download fault. The network did exactly
what its identifiers told it to do.

::: {.designcard title="The core invariant"}
A DeviceNet segment is valid only when every MAC ID is claimed by exactly one
node before that node produces a Group 1, 2, or 3 identifier; every connection
binds one scanner MAC, one adapter MAC, one connection type, and one expected
packet rate; and every CIP request is admitted only inside the four-EPR
watchdog with a service code, path, and fragment count the connection can
carry.
:::

### Learning Objectives

By the end of this chapter you will be able to:

1. Partition the 11-bit identifier space into Groups 1–4 and derive the
   message-ID and MAC-ID fields, ranges, and arbitration priority.
2. Implement the duplicate MAC ID claim as a state machine with two broadcasts
   one second apart, and reject MAC 64.
3. Encode and decode a CIP explicit request with a class/instance/attribute
   path, service codes, and reply bit.
4. Fragment a CIP message into six-byte pieces with a modulo-64 counter,
   reassemble in order, and reject lost, duplicated, or reordered fragments.
5. Compute the four-EPR watchdog deadline in integer microseconds, decide the
   boundary exactly, and choose a sustainable EPR.
6. Derive the maximum trunk length at 125, 250, and 500 kbit/s from sample
   point, stuff allowance, transceiver loop, and cable delay.

### The Problem

#### Riverside Packaging, filler 3, 02:47

Scanner A at MAC 0 controlled filling; scanner B at MAC 1 controlled capping.
When B failed, maintenance restored a spare from a backup made before the
split. B came up at MAC 0.

A DeviceNet node should prevent this. After power-up it broadcasts a Duplicate
MAC ID Check, Group 2 message ID 7, waits one second, repeats it, and only then
uses the identifier. Any node already using that MAC answers. B's firmware had
been customized for a fast restart: it used 900 ms for both listening intervals,
listened only during the last 100 ms, and declared the ID free. A's response to
the second request arrived 40 ms after B had claimed.

Both scanners then produced Group 2 message ID 4 at MAC 0: identifier `0x404`.
The destination adapter appears only in the first data byte. At the CAN layer
the frames were indistinguishable, and each adapter already held an explicit
connection for MAC 0. When B sent Forward Open, the adapter saw the same source
MAC, instance, and adapter MAC, and replied as to a retransmission, creating no
second producer-consumer pair.

B's poll commands, Group 2 message ID 5 at MAC 0, selected each adapter in turn.
Their Group 1 message ID 15 responses reached both scanners, and A consumed
them. The adapters' consumed connections still belonged to A, so B's outputs were
discarded at the connection layer. B's explicit connection stayed open because
the adapter kept answering Group 2 message ID 3. Its I/O diagnostics showed "no
consumed data", the only clue the HMI offered.

The mechanism is not a CAN collision. Arbitration resolves priority, not
identity: two transmitters with the same identifier both win the field and
collide only if their data differs. CAN protects the bits, not the uniqueness of
the address that selects them.

Three design facts make the failure silent:

- The identifier carries the producer's address, not the destination's. Two
  scanners at MAC 0 emit identical commands.
- CIP has no source address; the adapter cannot disambiguate two producers with
  one MAC ID.
- The connection manager grants an instance to the first requester; a later
  request is a retransmission.

Only the duplicate MAC ID claim prevents this state.

### The Solution

The chapter enforces three predicates, each in a type that can fail:

1. **Address uniqueness.** `MacIdClaim` stores `idle`, `checking`, `claimed`, or
   `duplicate` for the local node plus a fixed station table. `claim()` starts
   the check; `confirm()` commits only after the caller has held the bus silent
   for the required interval; a second claim of the same MAC ID returns
   `duplicate_mac` and moves the state to `duplicate`.
2. **Identifier correctness.** `DeviceNetCanId` encodes and decodes the four
   groups with explicit field widths. A message ID outside its group, a MAC ID
   above 63, or a reserved identifier is an `Expected` error, not a truncated
   field that aliases another connection.
3. **Connection liveness.** `DeviceNetCip` holds a fixed connection table. Each
   entry stores the scanner and adapter MACs, the command and response
   identifiers, the EPR in microseconds, and the last accepted frame time.
   `service()` checks the watchdog before admitting a request, validates the CIP
   service and path, and refuses a message that needs more fragments than
   negotiated. `receive()` applies the same watchdog to I/O connections, which
   carry no CIP request.

The claim is the first gate: a node that cannot prove its MAC ID unique must not
produce an identifier, because every later check operates on ambiguous frames.
The encoder is the second: a Group 2 message ID of 8 is rejected instead of
silently becoming Group 3. The watchdog is the third: silence becomes a state
transition, so the consumer cannot hold the last good value forever.

The gates are independent, and each failure has its own enumerator, so the log
distinguishes an address conflict from a wiring fault from a dead producer.

### Theoretical Foundations

#### The identifier is the address

DeviceNet uses classical CAN 2.0A frames. The 11-bit identifier is the
arbitration key, not a name: a dominant zero beats a recessive one, so the
lowest identifier wins, and a node that loses stops transmitting and retries.
DeviceNet places the highest-priority I/O responses in the lowest range.

The 11-bit field carries the producer's MAC ID, not the destination's. A Group 2
explicit request from scanner 0 to adapter 37 has identifier `0x404`: the
scanner's MAC occupies bits 8 through 3, and the adapter's MAC appears in the
first data byte. The reply has identifier `0x52B`: Group 2, message ID 3, adapter
MAC 37. A Group 1 poll response from adapter 5 is `0x3C5`: message ID 15, MAC 5.
A duplicate MAC ID makes one identifier select two producers.

DeviceNet has 64 MAC IDs, 0 through 63; 64 is a configuration error, not a
node.

#### Four groups close the identifier space

The 2048 identifiers of the 11-bit space are partitioned without gaps:

| Group | Range | Message field | MAC field | Count | Use |
|:--|:--|:--|:--|--:|:--|
| 1 | `0x000`–`0x3FF` | bits 9–6, 4 bits | bits 5–0, 6 bits | 1024 | Slave-produced I/O |
| 2 | `0x400`–`0x5FF` | bits 2–0, 3 bits | bits 8–3, 6 bits | 512 | Master commands and explicit responses |
| 3 | `0x600`–`0x7BF` | bits 8–6, 3 bits | bits 5–0, 6 bits | 448 | Connected and unconnected explicit |
| 4 | `0x7C0`–`0x7EF` | bits 5–0, 6 bits | none | 48 | Offline and communication fault |
| Reserved | `0x7F0`–`0x7FF` | none | none | 16 | Invalid |

Group 1 is highest priority because its identifiers are lowest. Its predefined
responses are message ID 12 for multicast poll, 13 for change-of-state or cyclic
data, 14 for bit-strobe, and 15 for poll. Message IDs 0 through 11 serve
additional I/O instances. Group 2 carries the master's commands: 0 bit-strobe,
1 multicast poll, 2 change-of-state or cyclic acknowledge, 3 slave explicit
response, 4 master explicit request, 5 poll or change-of-state or cyclic
command, 6 Group 2 Only unconnected explicit request, and 7 duplicate MAC ID
check.

Group 3 is explicit messaging. Message IDs 0 through 4 select connected
instances 1 through 5; 5 is the unconnected response; 6 is the unconnected
request; 7 is invalid. A Group 3
request carries the destination MAC in its first data byte; bit 7 marks a
fragment and bit 6 is the transaction identifier. Group 4 has no MAC field. Its
48 identifiers span `0x7C0`–`0x7EF`; `0x2C` through `0x2F` are the
communication-fault and offline-ownership messages, and the other 44 values are
unassigned. The 16 identifiers `0x7F0`–`0x7FF` are reserved, so a decoder
seeing `0x7F5` must error.

#### The frame on the wire

A classical CAN frame with eight data bytes has 47 bits of overhead: start,
arbitration, control, CRC, acknowledgement, end-of-frame, and intermission. The
data adds 64 bits, for 111 before stuffing. The stuff rule inserts one opposite bit after five
consecutive equal bits between the start bit and the CRC sequence. For 111 bits
the loose upper bound is 27 stuff bits, so the budget is 138 bit times:
1.104 ms at 125 kbit/s, 552 µs at 250 kbit/s, and 276 µs at 500 kbit/s.

DeviceNet fixes bit timing at 16 quanta per bit, with a 13-quanta TSEG1 and a
two-quanta TSEG2. The sample point is \((1 + 13)/16 = 87.5\) percent. The
prescaler gives quanta of 500 ns at 125 kbit/s, 250 ns at 250 kbit/s, and
125 ns at 500 kbit/s.

The cable is a differential pair with velocity near 5 ns per metre. The
transceiver adds a loop delay through driver, comparator, and return path.
DeviceNet's published trunk limits, 500 m at 125 kbit/s, 250 m at 250 kbit/s,
and 100 m at 500 kbit/s, are the rounded result of subtracting that loop delay
from the pre-sample window and dividing by the round-trip cable delay.

#### The CIP object model

CIP describes a device as objects with a class, instance, and attributes. A
request names the service, the path, and the data. DeviceNet adapts CIP by
putting the service code and a compact path into the CAN data field and defining
explicit and I/O connection classes.

| Class | ID | Role in a DeviceNet adapter |
|:--|:--|:--|
| Identity | `0x01` | Vendor, device type, product code, revision, status, serial number, product name |
| Message Router | `0x02` | Dispatches explicit requests to the other objects |
| DeviceNet | `0x03` | MAC ID, baud rate, bus state, and the duplicate-check behaviour |
| Assembly | `0x04` | Bundles the input and output bytes of an I/O connection |
| Connection | `0x05` | One instance per open connection |
| Connection Manager | `0x06` | Forward Open, Forward Close, and connection allocation |
| Parameter | `0x0F` | Device configuration parameters |
| Parameter Group | `0x10` | Grouping and descriptions of parameters |
| Device profile | `0x28`–`0x2A` for the AC drive profile | Motor data, control supervisor, and drive objects |

The Identity object's instance 1 is mandatory. A scanner reads one attribute
with GetAttributeSingle, `0x0E`, or the whole instance with GetAttributesAll,
`0x01`. The reply sets bit 7: `0x8E` for a successful GetAttributeSingle, `0xD4`
for a Forward Open response. The reply bit is not a request code; the encoder
rejects any request service at or above `0x80`.

Explicit messaging has two forms. Unconnected explicit uses Group 3 message ID
6 for a request and 5 for a response; a Group 2 Only device uses message ID 6 and
answers on 3. Connected explicit uses Group 3 message IDs 0 through 4 for
instances 1 through 5, or the predefined Group 2 pair: request 4, response 3.
This is class 3: acknowledged, one request outstanding, with an instance on each
end. Forward Open, service `0x54`, negotiates the EPR, timeout multiplier,
produced and consumed connection IDs, and connection instance.

I/O messaging is class 1 and has four flavours. Polled I/O is a scanner command
(Group 2 message ID 5) and a response (Group 1 message ID 15). Cyclic I/O is
timer-driven: scanner command on Group 2 message ID 5, adapter production on
Group 1 message ID 13. Change-of-state I/O sends on change with a heartbeat at
the EPR; it also responds on 13, and the scanner acknowledges on Group 2 message
ID 2. Bit-strobe is a multicast command (Group 2 message ID 0) with a bit per
MAC ID and a response at Group 1 message ID 14. The predefined set allows one
connection of each I/O type per adapter, because message IDs identify the
connection by type and MAC, not instance; more instances need Forward Open.

The EPR is the contract that makes silence detectable. The producer sends at
least once per EPR; the consumer's watchdog is four EPRs. The multiplier is
negotiated, but four is the DeviceNet default. A dead producer is detected after
four missed periods, not the first missing frame.

#### Fragmentation

An eight-byte CAN data field cannot hold a CIP explicit message larger than seven
bytes once the destination MAC byte is included. DeviceNet fragments the
explicit message into six-byte pieces. A fragmented Group 3 frame has three
parts:

- the destination MAC byte, with bit 7 set to mark a fragment and bit 6 carrying
  the transaction identifier;
- one fragment descriptor byte, whose top two bits are the fragment type and
  whose low six bits are the rolling counter `0x00`–`0x3F`;
- six bytes of the CIP message.

The types are first (0), middle (1), last (2), and acknowledge (3). The counter
starts at zero and increments modulo 64. A receiver reassembles only if the first
fragment is type first, the last is last, the counters are in sequence, and the
payload lengths fit. A lost fragment leaves an unfillable gap; a duplicate
repeats a counter; a reorder breaks the sequence. All three are `fragment_error`,
never a silently corrupted request.

The transport ceiling is 64 fragments times six bytes, or 384 bytes. This
implementation's encoded buffer is 74 bytes (64 payload, 8 path, 2 header), so it
exercises at most 13 fragments; `kMaxCipFragments` remains 64 to validate the
descriptor range and negotiated capacity.

### Mathematical Derivation

#### The identifier partition

The four group sizes follow from the field widths. Group 1 has four message bits
and six MAC bits:

$$
N_1 = 2^4 \cdot 2^6 = 16 \cdot 64 = 1024.
$$

Group 2 has three message bits and six MAC bits:

$$
N_2 = 2^3 \cdot 2^6 = 8 \cdot 64 = 512.
$$

Group 3 has three message bits, six MAC bits, but only seven of the eight
message values are valid:

$$
N_3 = 7 \cdot 2^6 = 7 \cdot 64 = 448.
$$

Group 4 has six message bits and no MAC field, but the top sixteen values are
reserved, leaving 48:

$$
N_4 = 48.
$$

The reserved window is the remaining sixteen identifiers:

$$
N_{reserved} = 2^{11} - (1024 + 512 + 448 + 48) = 2048 - 2032 = 16.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(N_1\) | Group 1 identifier count | identifiers |
| \(N_2\) | Group 2 identifier count | identifiers |
| \(N_3\) | Group 3 identifier count | identifiers |
| \(N_4\) | Group 4 identifier count | identifiers |
| \(N_{reserved}\) | Reserved identifier count | identifiers |
| \(2^{11}\) | size of the 11-bit identifier space | identifiers |

The field extraction is the inverse: for base \(B_g\), message-field width
\(w_m\) at bit \(s_m\), and MAC-field width \(w_a\) at bit \(s_a\):

$$
m = \left\lfloor \frac{ID - B_g}{2^{s_m}} \right\rfloor \bmod 2^{w_m},
\qquad
a = \left\lfloor \frac{ID - B_g}{2^{s_a}} \right\rfloor \bmod 2^{w_a}.
$$

| Group | \(B_g\) | \(s_m\) | \(w_m\) | \(s_a\) | \(w_a\) |
|:--|--:|--:|--:|--:|--:|
| 1 | `0x000` | 6 | 4 | 0 | 6 |
| 2 | `0x400` | 0 | 3 | 3 | 6 |
| 3 | `0x600` | 6 | 3 | 0 | 6 |
| 4 | `0x7C0` | 0 | 6 | none | 0 |

For example, `0x52F` is in Group 2 because `0x400 \le 0x52F \le 0x5FF`. The
message field is \((0x52F - 0x400) \bmod 8 = 0x12F \bmod 8 = 7\). The MAC field
is \(\lfloor 0x12F / 8 \rfloor = 37\). The identifier is the duplicate MAC ID
check for MAC 37.

#### Claim time and the birthday collision

The duplicate check is two broadcasts, each followed by a listening interval.
If both intervals are \(T_{int}\), the earliest legal claim is

$$
T_{claim} = 2T_{int}.
$$

With \(T_{int} = 1\ \text{s}\), the claim cannot complete before 2 s. A firmware
that shortens the interval to \(0.9\ \text{s}\) claims at 1.8 s, and a response
at 1.84 s is lost.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{claim}\) | earliest legal claim time | s |
| \(T_{int}\) | interval between the two check broadcasts | s |

The check is necessary because manual switches collide. If \(n\) nodes choose
among 64 MAC IDs independently and uniformly, the probability that at least two
choose the same value is

$$
P_{collision}(n) = 1 - \prod_{i=0}^{n-1}\left(1 - \frac{i}{64}\right).
$$

For twelve nodes:

$$
P_{collision}(12)
= 1 - \prod_{i=0}^{11}\left(1 - \frac{i}{64}\right)
= 1 - 0.3331
= 0.6669,
$$

or 66.7 percent. The usual exponential approximation,

$$
P_{collision}(n) \approx 1 - e^{-n(n-1)/(2 \cdot 64)},
$$

gives \(1 - e^{-132/128} = 0.643\) for twelve nodes. At sixteen nodes the exact
probability is 87.1 percent.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(n\) | number of nodes choosing a MAC ID | nodes |
| \(64\) | number of available MAC IDs | identifiers |
| \(P_{collision}\) | probability of at least one duplicate | dimensionless |

#### Trunk length and frame time

The bit time is \(1/R\). With 16 quanta per bit, the quantum is

$$
t_q = \frac{1}{16R}.
$$

TSEG1 is 13 quanta; the timing model removes two stuff-bit quanta from that
interval for the 13-bit arbitration field (start bit, 11 identifier bits, and
the remote bit). Those two bit times are not available for propagation:

$$
t_{window} = (13 - 2)t_q = 11t_q.
$$

The signal travels to the farthest node and back through the transceiver loop
at both ends. With cable delay \(t_{prop}\) per metre and loop delay
\(t_{loop}\):

$$
L_{max} = \frac{t_{window} - t_{loop}}{2t_{prop}}.
$$

At 125 kbit/s, \(t_q = 500\ \text{ns}\), so \(t_{window} = 5.5\ \mu s\). With
\(t_{loop} = 200\ \text{ns}\) and \(t_{prop} = 5\ \text{ns/m}\):

$$
L_{max} = \frac{5.5\ \mu s - 0.2\ \mu s}{2 \cdot 5\ \text{ns/m}}
= \frac{5.3\ \mu s}{10\ \text{ns/m}} = 530\ \text{m}.
$$

The same arithmetic at 250 kbit/s gives 255 m, and at 500 kbit/s gives 117.5 m.
The published limits round down to 500 m, 250 m, and 100 m, leaving margin for
stub reflections, connector loss, and transceiver variation.

| Rate | \(t_q\) | \(t_{window}\) | \(L_{max}\) | Published |
|--:|--:|--:|--:|--:|
| 125 kbit/s | 500 ns | 5.5 µs | 530 m | 500 m |
| 250 kbit/s | 250 ns | 2.75 µs | 255 m | 250 m |
| 500 kbit/s | 125 ns | 1.375 µs | 117.5 m | 100 m |

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(R\) | bit rate | bit/s |
| \(t_q\) | time quantum | s |
| \(t_{window}\) | pre-sample propagation window | s |
| \(t_{loop}\) | transceiver loop delay | s |
| \(t_{prop}\) | cable delay per metre | s/m |
| \(L_{max}\) | derived maximum trunk length | m |

The frame time follows the same bit budget. The overhead is 47 bits, the data
is \(8D\) bits for \(D\) bytes, and the stuff bound is
\(\lfloor (47 + 8D - 1)/4 \rfloor\). For \(D = 8\):

$$
t_{frame} = \frac{47 + 64 + 27}{R}
= \frac{138}{R}.
$$

At 125 kbit/s this is 1.104 ms. A polled exchange is the command frame, the
response frame, and the adapter's turnaround; each frame time already contains
its three-bit intermission:

$$
t_{exchange} = 2t_{frame} + t_{turn}.
$$

With \(t_{turn} = 100\ \mu s\), the exchange is 2.31 ms at 125 kbit/s and
0.652 ms at 500 kbit/s.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(D\) | data bytes in the frame | bytes |
| \(t_{frame}\) | upper-bound frame time | s |
| \(t_{exchange}\) | poll command plus response plus turnaround | s |
| \(t_{turn}\) | adapter turnaround | s |

#### The EPR watchdog

The watchdog limit is four expected packet rates:

$$
T_{wd} = 4 \cdot EPR.
$$

A frame is alive when its arrival time \(t_{now}\) satisfies

$$
t_{now} - t_{last} \le T_{wd}.
$$

The inequality is inclusive. At \(EPR = 10\ \text{ms}\), a frame at 40,000 µs
after the last accepted frame is still alive; a frame at 40,001 µs is not. The
implementation uses integer microseconds and a strict greater-than test, so the
boundary is exact and does not depend on floating-point rounding.

The EPR must also be long enough for the producer to complete an exchange. If
the exchange takes \(t_{exchange}\), a producer that sends every EPR can sustain
the rate only when

$$
EPR \ge t_{exchange}.
$$

At 125 kbit/s, \(t_{exchange} = 2.31\ \text{ms}\), so a 1 ms EPR cannot be met;
the watchdog would still tolerate the 2.31 ms spacing, but the advertised rate
would be false. A 5 ms EPR gives a 2.2-times margin; a 10 ms EPR gives 4.3
times. The detection latency of a dead producer is bounded by

$$
T_{detect} \le T_{wd} + EPR = 5EPR,
$$

or 50 ms at a 10 ms EPR. That bound belongs in the safety response calculation,
not in the communication timeout alone.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(EPR\) | expected packet rate | s |
| \(T_{wd}\) | watchdog limit, four EPRs | s |
| \(t_{now}\) | arrival time of the candidate frame | s |
| \(t_{last}\) | arrival time of the last accepted frame | s |
| \(T_{detect}\) | worst-case detection latency | s |

#### Fragment count

A CIP message of \(P\) path bytes and \(D\) payload bytes occupies
\(2 + P + D\) bytes: one service byte, one path-size byte, the path, and the
payload. With six bytes per fragment, the fragment count is

$$
N_f = \left\lceil \frac{2 + P + D}{6} \right\rceil.
$$

For a 16/16 path with an attribute, \(P = 8\). A 64-byte payload gives
\((2 + 8 + 64)/6 = 74/6 = 12.33\), so \(N_f = 13\). Twelve fragments carry
72 bytes and the last carries two. A 20-byte payload with a 6-byte path gives
\(28/6 = 4.67\), so \(N_f = 5\), and the last fragment carries four bytes.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(P\) | path bytes, 6 without attribute and 8 with attribute | bytes |
| \(D\) | payload bytes | bytes |
| \(N_f\) | fragment count | fragments |
| \(6\) | payload bytes per fragment | bytes |

The maximum transport size is \(64 \cdot 6 = 384\) bytes. The overhead is
severe: a two-byte payload in the 16/16 form needs 12 bytes and two fragments,
a six-times expansion. That is why DeviceNet devices often use the compact 8/8
or 8/16 body formats for short explicit requests, and why the full-path model is
conservative.

### Pattern Recognition

| Cue in the symptom | Mechanism to check |
|:--|:--|
| Two adapters answer one poll, or input data alternates between two values | Duplicate MAC ID; inspect Group 2 message ID 7 and the claim state, not the sensor |
| A scanner reports an open connection but its outputs have no effect | Two scanners with the same source MAC; compare the Group 2 identifier and the Forward Open key |
| An I/O connection opens and closes on a fixed period | EPR watchdog expiry; compare \(4 \cdot EPR\) with the poll exchange time |
| Explicit requests work but a long response fails | Fragmentation not negotiated, or a counter gap; check fragment capacity and the low six bits |
| An identifier at `0x7C0` or above appears in an I/O trace | Group 4 offline or communication-fault message, not an I/O frame |
| A Group 3 frame uses message ID 7 | Invalid identifier; the valid connected instances stop at 6 |
| Every node on the segment drops together | Bus length, termination, or bit timing; not a CIP or MAC problem |

### Structured Diagrams

The duplicate MAC ID claim is a two-round protocol with a listening window after
each request. The state machine is deliberately small: a node cannot move from
`idle` to `claimed` without passing through `checking`, and a response moves it
to the terminal `duplicate` state.

```
scanner B                       bus                       scanner A (MAC 0)
    |                            |                              |
    |-- Group 2, msg 7, MAC 0 -->|                              |
    |                            |--- duplicate check --------->|
    |<-- response, MAC 0 --------|                              |
    |    (if A is online)        |                              |
    |                            |                              |
    |   wait T_int = 1 s         |                              |
    |                            |                              |
    |-- Group 2, msg 7, MAC 0 -->|                              |
    |                            |--- duplicate check --------->|
    |<-- response, MAC 0 --------|                              |
    |    (if A is online)        |                              |
    |                            |                              |
    |   wait T_int = 1 s         |                              |
    |                            |                              |
    |   no response: claim MAC 0 |                              |
    |   response: state duplicate|                              |
```

A polled I/O connection has a command deadline and a response deadline inside
each EPR. The watchdog is four EPRs, so three consecutive misses are tolerated
before the connection closes.

```
scanner (MAC 0)                                      adapter (MAC 5)
    |                                                       |
    |-- Group 2, msg 5, MAC 0, dest 5 -------------------->|
    |   t = 0                                               |
    |                                       turnaround      |
    |<-- Group 1, msg 15, MAC 5 ----------------------------|
    |   t = t_exchange                                      |
    |                                                       |
    |   EPR period                                          |
    |<--------------------- 1 EPR ------------------------->|
    |                                                       |
    |   last accepted frame at t_last                       |
    |   alive:  t_now - t_last <= 4 EPR                     |
    |   closed: t_now - t_last >  4 EPR                     |
```

The identifier maps bit by bit:

| Group | b10 | b9 | b8 | b7 | b6 | b5 | b4 | b3 | b2 | b1 | b0 |
|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|
| 1 | 0 | msg3 | msg2 | msg1 | msg0 | mac5 | mac4 | mac3 | mac2 | mac1 | mac0 |
| 2 | 1 | 0 | mac5 | mac4 | mac3 | mac2 | mac1 | mac0 | msg2 | msg1 | msg0 |
| 3 | 1 | 1 | msg2 | msg1 | msg0 | mac5 | mac4 | mac3 | mac2 | mac1 | mac0 |
| 4 | 1 | 1 | 1 | 1 | 1 | msg5 | msg4 | msg3 | msg2 | msg1 | msg0 |

A CIP SetAttributeSingle request in the 16/16 form has a two-byte header and an
eight-byte path. The byte order of every
multi-byte field is little-endian, which is the CIP convention.

| Byte | Field | Example for Parameter attribute 1 | Encoding |
|--:|:--|:--|:--|
| 0 | Service | `0x10` | SetAttributeSingle |
| 1 | Path size in 16-bit words | `0x04` | eight path bytes |
| 2 | Class segment | `0x21` | 16-bit logical class |
| 3–4 | Class ID | `0x0F 0x00` | Parameter |
| 5 | Instance segment | `0x25` | 16-bit logical instance |
| 6–7 | Instance ID | `0x01 0x00` | instance 1 |
| 8 | Attribute segment | `0x30` | 8-bit logical attribute |
| 9 | Attribute ID | `0x01` | parameter value |
| 10–11 | Data | `0x2A 0x00` | value 42 |

The connection table is a flat array. Eight entries of 20 bytes fit in 160
bytes; a handle is the array index, so a lookup is one bounds check and one
array access.

| Offset | Field | Bytes | Meaning |
|--:|:--|--:|:--|
| 0 | `open` | 1 | slot occupied |
| 1 | `type` | 1 | explicit, polled, cyclic, or COS |
| 2 | `scanner_mac` | 1 | producer of Group 2 commands |
| 3 | `adapter_mac` | 1 | producer of Group 1 responses |
| 4–5 | `command_id` | 2 | encoded command identifier |
| 6–7 | `response_id` | 2 | encoded response identifier |
| 8–11 | `epr_us` | 4 | expected packet rate |
| 12–15 | `last_rx_us` | 4 | watchdog timestamp |
| 16 | `fragment_capacity` | 1 | negotiated fragment count |
| 17 | `last_fragment_count` | 1 | fragments in the last admitted request |
| 18–19 | padding | 2 | keeps the next slot aligned |

### Implementation

`FieldbusError` names each rejection stage. `MacIdClaim` stores the state
machine and a 64-entry station table. `CipMessage` stores a fixed 64-byte
payload and an eight-byte maximum path. `CipFragment` stores the two-bit type,
the six-bit counter, and six payload bytes. `DeviceNetCip` stores the eight-slot
connection table and the watchdog arithmetic.

Four implementation decisions carry the invariant:

- The connection identifier function takes two MAC IDs, because the scanner
  produces the command and the adapter the response. A single-MAC API encodes
  the wrong producer half the time.
- The watchdog is checked before the CIP service and path. A late request is
  rejected with `epr_timeout` and the slot cleared, even if the request is well
  formed; a late valid request cannot revive a connection the application
  considers dead.
- Fragment capacity is an admission limit, not a hint. A zero-capacity
  connection refuses any message that needs a fragment, and the default 64
  carries the full descriptor range.
- Reassembly checks the first and last types and the counter sequence. It does
  not trust the payload length; a wrong counter is a protocol error even if the
  bytes fit.

`service()` returns `Expected<void, FieldbusError>` with fixed error precedence:
closed handle, non-monotonic time, expired watchdog, non-explicit type, invalid
service, encoding failure, fragment capacity. The caller can distinguish a dead
producer from a malformed request without a global error code.

`DeviceNetCanId` is a three-byte struct, not a C++ bit-field: the group,
message ID, and MAC ID are stored whole and `encode()` applies the masks. The
group selects both the base and the field order, so a caller cannot pack a
Group 2 identifier with the Group 1 layout.

```cpp
@@EXCERPT:code/include/fieldbus/ch24_devicenet.hpp:108:148@@
```

`MacIdClaim` admits a candidate only after the duplicate check, and the
64-entry table is filled once; `confirm()` is the only transition to
`claimed`.

```cpp
@@EXCERPT:code/include/fieldbus/ch24_devicenet.hpp:253:288@@
```

`service()` checks the watchdog before the CIP service and path, so a late but
well-formed request cannot revive a connection the application considers dead.
The limit is four EPRs and is inclusive.

```cpp
@@EXCERPT:code/include/fieldbus/ch24_devicenet.hpp:848:879@@
```

```cpp
@@EXCERPT:code/include/fieldbus/ch24_devicenet.hpp:904:924@@
```

The test excerpt pins the watchdog boundary from both sides: a request at one
microsecond past four EPRs is `epr_timeout` and tears the slot down, and the
retry on the same handle is `connection_closed`.

```cpp
@@EXCERPT:code/tests/test_ch24.cpp:383:399@@
```

Fragment capacity is admission, not advice: the same message is refused on a
zero-capacity connection and accepted on one with two slots.

```cpp
@@EXCERPT:code/tests/test_ch24.cpp:427:452@@
```

**Footprint.** On a 32-bit Cortex-M target, `DeviceNetCanId` is 3 bytes,
`DeviceNetBusBudget` is 20 bytes, `CipFragmentFrame` is 8 bytes, `CipFragment`
is 9 bytes, `CipMessage` is 74 bytes, `DeviceNetConnection` is 20 bytes,
`DeviceNetCip` is 160 bytes, and `MacIdClaim` is 72 bytes in the target
layout. The largest stack frame is in `CipMessage::fragment()`: a 74-byte
encoded buffer, a `CipFragment` temporary, and counters, under 128 bytes.
Nothing allocates.

**Cost.** `encode()` and `decode()` use a fixed handful of shifts and masks.
`claim()` scans at most 64 stations; `confirm()` scans once.
`CipMessage::encode()` copies at most 8 path and 64 payload bytes;
`fragment()` copies 74 bytes into at most 13 fragments. `service()` performs
one bounds check, one 64-bit multiply, one compare, and one encode.

**MISRA C++:2023 rationale.** Every narrowing is an explicit `static_cast`.
There is no `reinterpret_cast`, no pointer arithmetic beyond indexing a
`std::array`, no dynamic allocation, exception, RTTI, virtual function, or
mutable global state. Constants are named at namespace scope. `std::span`
carries its length, so decode cannot run past the buffer. `Expected` makes every
failure visible, and `[[nodiscard]]` warns on an ignored result.

### Lab 1 — Guided: Claim a MAC ID and encode its identifiers

Start with a `MacIdClaim` and MAC 37. Call `claim(37)`, observe `checking`, and
call `confirm()` to move to `claimed`. Then attempt `claim(37)` again: the
result must be `duplicate_mac` and the state must be `duplicate`. Repeat with
MAC 63, which is the last valid value, and MAC 64, which must return
`invalid_mac` before touching the table.

Encode the duplicate check for MAC 37 as Group 2 message ID 7. The expected
identifier is `0x52F`. Decode it and confirm that the group is `group2`, the
message ID is 7, and the MAC is 37. Then encode the explicit request from
scanner 0 to adapter 37: the command identifier is `0x404` and the response
identifier is `0x52B`. Using the adapter MAC for the command would return
`0x52C`, the classic producer/destination swap.

Compile and run the host test with the normative flags:

```bash
g++ -std=c++20 -Wall -Wextra -Werror -pedantic -Wconversion \
    -Wsign-conversion -Wshadow -Wundef -fno-exceptions -fno-rtti \
    -Icode/include -Icode/tests code/tests/test_ch24.cpp -o /tmp/test_ch24
/tmp/test_ch24
```

The last line must be `test_ch24: ok`. If the duplicate claim check passes but
the boundary check fails, inspect the comparison: `mac_id > 63` rejects 64,
while `mac_id >= 63` would reject the valid last node.

### Lab 2 — Independent: Read an Identity object over explicit messaging

Build a `CipMessage` for GetAttributeSingle, class `Identity`, instance 1,
attribute 2, with no payload. Encode it into a 74-byte buffer. The expected
bytes are `0E 04 21 01 00 25 01 00 30 02`, and the encoded length is 10. Split
it with `fragment()`: the message needs two fragments, the first with counter 0
and type first, the second with counter 1 and type last. Encode both frames and
confirm that the first descriptor is `0x00` and the second is `0x81`.

Reassemble the two fragments and compare the service, class, instance, and
attribute with the request. Then remove the second fragment and confirm that
reassembly returns `fragment_error`. Swap the two fragments and confirm the
same error. Finally, add an 18-byte payload and confirm that the fragment count
becomes five; the last fragment carries four bytes.

Open an explicit connection from scanner 0 to adapter 37 with an EPR of 10 ms,
serve the two-fragment request at \(t = 0\), and serve it again at
\(t = 40{,}000\ \mu s\). Both succeed, and the second call moves the deadline to
80,000 µs, so a call at \(t = 80{,}001\ \mu s\) returns `epr_timeout` and
closes the handle. On a fresh connection, a first call at
\(t = 40{,}001\ \mu s\) returns `epr_timeout` with no refresh. Explain why the
successful call moves the deadline and why the fresh connection exposes the
one-microsecond boundary.

### Lab 3 — Challenge: Choose the I/O type and the EPR

A conveyor cell has one scanner at MAC 0 and four adapters at MAC 4 through 7.
The input assembly is 16 bytes and the output assembly is 4 bytes. The cell
must detect a stopped adapter within 60 ms, and the scan cycle is 10 ms.
Choose polled, cyclic, or change-of-state I/O and justify the choice with the
exchange time. At 125 kbit/s, the upper-bound polled exchange is 2.31 ms; at
500 kbit/s it is 0.652 ms.

Compute the fragment count for a 16-byte input assembly in the full 16/16 path
form. Is fragmentation required? How does the answer change if the adapter uses
the compact 8/8 body format? Then set an EPR that satisfies the 60 ms detection
bound and the exchange time at both bit rates. Show the inequality
\(5EPR \le 60\ \text{ms}\) and the inequality \(EPR \ge t_{exchange}\).

Finally, inject a lost middle fragment into an explicit read and a duplicate
fragment into a second read. Both must return `fragment_error`. Describe the
safe response: the scanner must close the connection, mark the adapter's inputs
invalid, and retry the explicit read with a new fragment sequence. It must not
publish the partially reassembled bytes.

### Common Pitfalls

::: {.pitfall title="The duplicate check that ends early"}
A bootloader or a vendor tool shortens the one-second listening interval to
make the node appear faster. A response that arrives after the shortened
window is missed, and the node claims an ID that is already in use. The root
cause is that the check is treated as a delay, not as a protocol. Fix: keep the
two broadcasts at least one second apart, keep listening for the full interval
after the second broadcast, and make the claim state visible in diagnostics.
:::

::: {.pitfall title="The COS command on the wrong message ID"}
Group 2 message ID 2 is the master's change-of-state or cyclic acknowledge, not
the command. The command is message ID 5, shared with poll. A driver that uses
ID 2 for COS commands produces frames that the adapter interprets as
acknowledgements, so the input data never updates. Fix: encode the command and
response identifiers as a pair, and test both against the predefined set.
:::

::: {.pitfall title="The watchdog that never expires"}
A receive path refreshes the watchdog before it validates the frame, or uses
`>=` instead of `>`, or treats every CAN frame on the segment as a heartbeat.
A dead producer then keeps the connection open with unrelated traffic, and the
consumer holds the last value indefinitely. Fix: check the deadline first,
accept only frames that match the connection's identifier, and close the slot
on expiry. Test exactly at \(4EPR\) and one microsecond later.
:::

::: {.pitfall title="The fragment counter that is not checked"}
Reassembly concatenates fragments in arrival order and never compares the
rolling counter. A lost fragment shifts every later byte, and a duplicated
fragment repeats a byte; the CIP path still parses, so the request reaches the
wrong attribute with plausible data. Fix: require the first type, the last
type, and a strictly increasing counter sequence, and reject a payload that is
not exactly the sum of the received fragments.
:::

### Chapter Summary

DeviceNet is CAN with an address plan. The 11-bit identifier carries the
producer's MAC ID, group, and message ID; the destination is in the data field.
Groups 1 through 4 divide the 2048 identifiers into 1024, 512, 448, and 48,
leaving 16 reserved. Two nodes with one MAC ID emit bit-identical frames, which
CAN cannot distinguish.

The duplicate MAC ID claim is the only mechanism that establishes uniqueness:
two broadcasts one second apart, each with a listening window and an
idle/checking/claimed/duplicate state machine. With 64 IDs and twelve nodes,
random assignment collides 66.7 percent of the time.

CIP adds the object model, explicit and I/O classes, the EPR, and fragmentation.
The connection table binds scanner MAC, adapter MAC, type, and EPR. The four-EPR
watchdog is inclusive at the limit and closes one microsecond later.
Fragmentation carries six bytes per frame with a modulo-64 counter and a 384-byte
ceiling. The code does all of this with fixed storage and integer arithmetic;
the host test fails if a boundary moves.

### Exercises

#### Exercise 1 — Classify the identifier space

The identifiers `0x3FF`, `0x400`, `0x52F`, `0x78A`, `0x7BF`, `0x7C0`, and
`0x7F5` arrive on a bus. For each, state the group, the message ID, the MAC ID
if the group has one, and whether the identifier is valid. Then rank the valid
ones by arbitration priority and explain why the ranking is not the same as the
order of the message names.

#### Exercise 2 — Claim time and collision probability

A segment has 16 nodes and 64 MAC IDs. Compute the exact probability that at
least two nodes choose the same ID, and compare it with the exponential
approximation. Then compute the earliest legal claim time for a one-second
interval and for a firmware that waits 850 ms after each broadcast. If a
response arrives 1.9 s after power-up, which of the two firmwares is still
listening?

#### Exercise 3 — Trunk length and frame time

Derive the maximum trunk length at 125, 250, and 500 kbit/s for a 16-quanta
bit, a 13-quanta TSEG1, two stuff bits, a 200 ns transceiver loop, and a
5 ns/m cable. Then compute the upper-bound time for one eight-byte frame at each
rate and the time for a polled command-response exchange with a 100 µs
turnaround. Which rate can sustain a 1 ms EPR?

#### Exercise 4 — CIP path and fragment sequence

Encode GetAttributeSingle for class `0x04`, instance `0x0064`, attribute
`0x03`, with a 20-byte payload. Give the path size, the encoded byte sequence,
and the fragment count. Show the descriptor byte and the payload length of the
first, a middle, and the last fragment. Then describe what happens at the
receiver if the middle fragment is lost and if the last fragment is duplicated.

#### Exercise 5 — The watchdog that refreshes too early

A `service()` implementation checks the CIP service, encodes the request, and
then refreshes `last_rx_us` before checking the four-EPR deadline. Explain the
failure mode on a connection whose producer has stopped, give the exact
sequence of calls that hides the timeout, and rewrite the ordering with
`Expected`. Add the two boundary checks that prove the fix: exactly \(4EPR\)
must succeed, and \(4EPR + 1\ \mu s\) must return `epr_timeout` and close the
handle.

### Connections

Chapter 11 derived the CAN bit timing and propagation window used for the
500/250/100 m limits. Chapter 12 explains why DeviceNet stays on classical CAN
rather than CAN FD. Chapter 16 covers CANopen, whose PDO/SDO split maps onto this
chapter's I/O and explicit connections, and Chapter 17 contrasts ISO-TP
segmentation with the six-byte fragments here.

Chapter 23's PROFIBUS DP/PA cycle and watchdog are the fieldbus sibling of the
EPR mechanism. Chapter 25 moves from DeviceNet assemblies to HART variables, and
Chapter 27 applies the same identifier discipline to ISOBUS. Appendix B holds
the STM32 FDCAN register view; Appendix C holds the solutions.