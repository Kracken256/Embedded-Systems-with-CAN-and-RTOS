## EtherNet/IP, CIP Sync

::: {.chaptermeta}
Chapter 31 of 37 · Volume VI · test_ch31
:::

At 09:41 on 14 March 2025, the rewinder on Line 2 at Northline Converting
stopped mid-roll. The drive was healthy, the motor was cold, and the switch had
counted no discarded frames. The maintenance log said "network jitter", which is
what engineers write before reading the capture. The capture told a simpler
story. A 10 ms class 1 connection was delivering 32-byte position references
from drive to controller. At 09:40:58 the HMI started a tag upload over the same
port, and its 1,460-byte TCP segments drained through the controller's single
receive queue ahead of the small UDP I/O frame. One I/O frame arrived 4 ms late,
stretching the interval between samples to 14 ms. The dancer arm reached its
limit before the controller consumed the new position. The watchdog was 30 ms,
every frame arrived, and the protocol reported a healthy connection. The network
was alive; the control loop was late.

::: {.designcard title="The connection invariant"}
An EtherNet/IP connection is valid only when the 24-byte encapsulation header's
body length and session handle match the payload, the CIP path resolves to the
declared class, instance, and attribute, and every implicit I/O arrival stays
inside the consumer's jitter tolerance around its expected production instant.
The RPI is the producer's promise; the deadline belongs to the consumer. A
connection that satisfies the first two conditions and violates the third is
not a working connection, even when every frame is delivered.
:::

### Learning Objectives

By the end of this chapter you will be able to:

1. Encode and decode the 24-byte EtherNet/IP encapsulation header, name every
   command used in this chapter, and explain why the length field excludes the
   header itself.
2. Trace the RegisterSession and UnRegisterSession handshake, and map each
   failure to `bad_command`, `bad_length`, or `bad_session`.
3. Encode and decode CIP logical segments for class, instance, and attribute,
   including the 8-bit and 16-bit forms and the word padding of an odd-length
   path.
4. Derive an RPI from a consumer deadline and a jitter budget, choose a
   watchdog multiplier, and reject an arrival one microsecond beyond the
   tolerance.
5. Explain the IEEE 1588 offset and path-delay equations behind CIP Sync, build
   an accuracy budget from timestamp, oscillator, asymmetry, queueing, and servo
   terms, and justify why class 1 I/O must not run over TCP.

### The Problem

#### The scene

Northline Converting runs a two-ply rewinder on Line 2. The line controller
owns the motion profile, the drive closes the torque loop, and a dancer arm
absorbs the tension change when the parent roll turns over. They exchange a
10 ms class 1 connection: 32 bytes each way, speed reference one way and
position and tension the other. The consumer deadline is 12 ms from the sample
instant. The ForwardOpen configured a watchdog multiplier of three, so the
connection closes only after 30 ms without a frame.

The explicit path is shared. An HMI on the cell network uploads tag history and
recipe files through the controller's embedded server on TCP port 44818. At
09:40:58 the upload began. One receive FIFO and interrupt serve both TCP and
UDP; the poll routine drained in arrival order, the TCP stack reassembled
1,460-byte segments, and the class 1 frame sat behind them. It was 4 ms late, so
the interval between samples stretched from 10 ms to 14 ms. The controller
accepted it because the watchdog had not expired, applied a position reference
whose update slot had closed 4 ms earlier, and the dancer arm crossed its limit
at 09:41. The drive was replaced, then the cable; both failed identically, the
signature of a defect in time, not metal.

#### The mechanism

The wire was not the bottleneck. At 100 Mbit/s a 1,460-byte frame occupies the
line for 116.8 µs, so ten such frames account for 1.17 ms of the 4 ms delay. The
remaining 2.8 ms lived above the PHY: the receive interrupt was coalesced, the
TCP bottom half ran above the I/O task, and the socket buffer copied each
segment before the UDP datagram was examined. The I/O frame waited behind a
queue TCP had filled: head-of-line blocking in software, not in the Ethernet
frame.

TCP makes it worse. A lost segment is retransmitted after a timeout commonly
200 ms or more, and every later byte waits behind it even when those bytes carry
fresher data. Delayed acknowledgements, Nagle, and congestion control add delay
that depends on network history, not the control deadline. Reliable ordered
delivery is the wrong transport for a sample that expires after 12 ms.

The watchdog did not help because the watchdog asks a different question: is the
connection alive, not is the data timely. A frame that arrives 4 ms late is
alive. The 30 ms timeout was satisfied by every frame in the capture. The only
quantity that described the failure was the difference between arrival and the
instant the producer was supposed to send.

### The Solution

The solution is to make the three-part invariant explicit and enforce each part
where it can be observed. The encapsulation header owns the body length and
session handle. The CIP path owns the object identity. The connection table owns
the RPI, watchdog, and jitter tolerance. No check substitutes for another.

Separation is the first mechanism. Class 1 implicit traffic gets its own UDP
socket, receive descriptor ring, and strict-priority queue. It does not share a
socket buffer with the explicit TCP server or wait for reassembly. The switch
trusts the DSCP marking, and the controller marks implicit I/O and CIP Sync as
expedited forwarding while file transfer stays in a lower class. Separation
does not make the wire faster; it removes a queue the wire never owned.

Arithmetic is the second. The consumer knows its deadline \(D\), transport
allowance \(D_{\text{net}}\), and absorbable jitter \(J_{\max}\). The RPI must
satisfy \(T_{\text{RPI}} \le D - D_{\text{net}} - J_{\max}\). At Northline
\(D = 12\) ms, \(D_{\text{net}} = 1\) ms, and \(J_{\max} = 0.5\) ms, so the
largest admissible RPI was 10.5 ms. The configured 10 ms was correct; the 4 ms
jitter was not. The engine advances the expected instant by one RPI per accepted
frame and compares each arrival with that schedule, so one late frame does not
shift the phase permanently.

The third mechanism is a safe response. A jitter violation closes the connection
instead of accepting stale data. The drive drops to its configured safe state,
and the controller raises a diagnostic that names the connection and the measured
jitter. The watchdog remains a liveness check for a dead producer or broken
link, not the only timing check.

The fourth is a shared time base. CIP Sync distributes IEEE 1588 time to both
devices, timestamps the sample where it is latched, and lets the consumer compare
the sample time with its own schedule. On a 10 ms RPI, a few microseconds of
synchronization error is small, but it separates a timestamp that describes the
sample from one that describes the interrupt that copied it.

### Theoretical Foundations

#### The encapsulation contract

EtherNet/IP is CIP inside a 24-byte encapsulation header, little-endian and
fixed, so every field has a known offset. The command and body length are
16 bits, session handle and status 32 bits, sender context eight opaque bytes,
options 32 bits. The length counts bytes after the header: a SendRRData
datagram with an 8-byte body is 32 bytes on the wire, not 8.

The command set has three groups. ListServices is 0x0004, ListIdentity 0x0063,
ListInterfaces 0x0064, RegisterSession 0x0065, UnRegisterSession 0x0066,
SendRRData 0x006F, and SendUnitData 0x0070. Discovery uses a zero handle;
RegisterSession creates it; SendRRData carries unconnected explicit messages;
SendUnitData carries a connected message whose CPF item names the connection ID.
Discovery uses UDP port 44818, explicit messaging TCP 44818, and implicit I/O
UDP 2222.

The status word tells which layer refused: 0 success, 0x01 unsupported command,
0x02 insufficient memory, 0x03 malformed request, 0x64 invalid handle, 0x65
invalid length. The sender context is opaque and echoed so a client can match
reply to request; preserve both rather than collapsing failures into a transport
error.

#### Sessions and the explicit path

Explicit messaging runs over TCP port 44818. The client opens a connection,
sends RegisterSession with protocol version 1 and options zero, and receives a
nonzero handle. Every later request on that connection carries the handle.
UnRegisterSession has no body and ends the session; closing TCP also invalidates
it. The handle is an identity, not a capability: it proves the handshake
completed and must not be used for authentication.

The state machine starts closed, moves to registering when the request is sent,
to open when the reply is accepted, to closing when UnRegisterSession is queued,
and back to closed when the local close completes. A duplicate open or a close
in the wrong state returns `bad_session`. The handle comes from a monotonic
counter that wraps away from zero, so a reconnect cannot match an old reply. It
clears only after the close completes, leaving a late reply matchable.

#### The CIP message router and the path

A CIP request begins with a service code, a one-byte path size in 16-bit words,
the path bytes, and the service data. A reply begins with the reply service (the
request service with bit 7 set), a reserved byte, a general status, an
additional-status size, and the additional status. The path finds object,
instance, and attribute. GetAttributeSingle is 0x0E, ForwardOpen 0x54,
ForwardClose 0x4E, Read Tag 0x4C, and Write Tag 0x4D.

A logical segment encodes one component. Bits 7:5 of the format byte are 0b001
for a logical segment, bits 4:2 select the logical type, and bits 1:0 select the
value width. Type 0 is class, type 1 is instance, and type 4 is attribute. Width
code 0 is one byte, 1 is two bytes, and 2 is four bytes; code 3 is reserved. The
class 0x04, instance 0x64, attribute 0x03 path is `20 04 24 64 30 03`. The same
path with 16-bit values is `21 04 00 25 64 00 31 03 00`, nine bytes, padded to
ten and counted as five words. A value that does not fit its declared width is a
malformed path, not a value to be silently widened.

#### The connection manager and implicit I/O

A class 1 connection is created by a ForwardOpen request to the Connection
Manager class 0x06, instance 1. The request carries the originator-chosen O→T
ID, zero for the target-chosen T→O ID, the RPI for each direction, a timeout
multiplier, the connection parameters, and the path. The target returns its T→O
ID and produces on it; ForwardClose releases the connection. The IDs are not
interchangeable and not global; a connection is identified by the pair and by
the path that created it.

Class 0 and class 1 connections are implicit: they carry I/O data on UDP port
2222 without a per-frame request or reply. Class 3 is explicit messaging on
TCP. Implicit data is cyclic and stateful; the consumer wants the newest sample,
not every sample. Explicit data is transactional; the client wants the answer to
a specific question. Sending class 1 over TCP confuses those contracts.

The fixed table makes admission visible. Each slot stores both IDs, the RPI,
the watchdog, the jitter tolerance, the frame sizes, and the service state. A
duplicate ID is refused before a slot is consumed. A zero ID, a class 3 implicit
connection, a zero RPI, a jitter tolerance at least as large as the RPI, or a
watchdog shorter than the RPI is refused with the error that names the stage.
The table never grows, so the worst case is a clean refusal rather than heap
exhaustion.

#### Why class 1 cannot run over TCP

TCP is a reliable ordered byte stream. Reliability helps a file and harms a
cyclic sample. If a class 1 frame is lost, the correct response is to discard it
and use the next; TCP retransmits the lost segment and holds every later byte
behind it, so fresher samples cannot pass. This is transport head-of-line
blocking: one lost segment can turn a 10 ms connection into a 200 ms outage.

TCP also slows down after loss, delays acknowledgements, and coalesces small
writes with Nagle. TCP has no multicast, so a producer feeding twenty consumers
needs twenty unicast connections. The kernel socket buffer is a queue unrelated
to the RPI, and the real-time task cannot bound its occupancy. UDP delivers or
loses a datagram, the consumer sees the newest one, and queue depth becomes a
design decision.

#### CIP Sync and the IEEE 1588 clock

CIP Sync is the CIP profile of IEEE 1588. A grandmaster distributes time with
Sync and Follow_Up messages; slaves measure their offset with Delay_Req and
Delay_Resp; the servo adjusts phase and frequency. CIP exposes the clock through
the Time Sync object, class 0x43; class 0x44 is the Modbus object, not a second
sync object. The four timestamped messages are IEEE 1588 frames, not CIP
services. The attribute layout belongs to the object definition; the mechanism
that matters is the timestamp.

A timestamp is useful only if it is latched where the frame crosses the wire.
If software reads the clock after the receive interrupt, the timestamp includes
interrupt latency, scheduling delay, and queue residence, the terms a
deterministic loop removes. A MAC or PHY latch at the start-of-frame delimiter
describes the wire and lets the software path be as jittery as it needs without
corrupting the sample time. The same rule applies on transmit.

CIP Sync does not make the loop faster; it makes "now" agree across devices. A
drive sampling at its own 10 ms tick and a controller consuming at a different
10 ms tick can align schedules or detect drift. Without a shared time base, the
only time available is arrival time, which the queue already corrupted.

#### Priority, DSCP, and the egress queue

DiffServ marks a packet with a six-bit DSCP value in the IPv4 type-of-service
byte. Expedited Forwarding, DSCP 46, is the usual marking for CIP Sync and class
1 I/O; a lower class carries file transfer and best-effort HMI traffic. An
802.1Q priority code point gives the switch a similar hint. The marking is only
a request: the switch needs a strict-priority queue and must trust the marking,
otherwise every packet returns to one FIFO.

Strict priority can starve lower classes, so the high-priority flow needs a rate
limit or shaped budget, and explicit traffic needs guaranteed bandwidth to
finish. Queue depth is a trade: deep queues absorb bursts but add residence
time, shallow queues bound latency but may drop. For a 10 ms RPI, a few
maximum-sized frames is a better target than a second of traffic.

### Mathematical Derivation

#### Datagram length

The encapsulation datagram is the header plus the body. The length field
describes only the second term, so the identity that a parser must enforce is

$$
L_{\text{wire}} = H + L_{\text{body}}, \qquad H = 24.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L_{\text{wire}}\) | complete encapsulation datagram, header and body | byte |
| \(H\) | fixed encapsulation header size, 24 | byte |
| \(L_{\text{body}}\) | body length carried in the header's length field | byte |

For a SendRRData request with an 8-byte CIP body, \(L_{\text{wire}} = 24 + 8 =
32\) bytes while the length field contains 8. A decoder that compares the field
with the whole datagram rejects a valid frame; one that ignores the field
accepts a truncated frame. The complete datagram is limited to 65,535 bytes, so
the maximum body is \(65{,}535 - 24 = 65{,}511\) bytes.

#### Jitter against a free-running schedule

The producer's schedule is a sequence of expected instants separated by the
requested packet interval. The consumer does not compare an arrival with the
previous arrival; it compares the arrival with the instant at which the producer
was supposed to send it. For sample \(k\),

$$
t_k = t_0 + k\,T_{\text{RPI}}, \qquad
J_k = \left| a_k - t_k \right|.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_k\) | expected production instant of sample \(k\) | µs |
| \(t_0\) | first expected production instant, established when the connection is armed | µs |
| \(k\) | sample index, a non-negative integer | 1 |
| \(T_{\text{RPI}}\) | requested packet interval | µs |
| \(a_k\) | arrival instant of sample \(k\) at the consumer | µs |
| \(J_k\) | absolute jitter of sample \(k\) | µs |

At Northline the first arrival armed the connection at \(t_0 = 0\), the RPI was
\(10{,}000\) µs, and the next arrival was \(a_1 = 14{,}000\) µs, so
\(J_1 = |14{,}000 - 10{,}000| = 4{,}000\) µs. The interval was 14 ms, but the
error against the schedule was 4 ms. A consumer that measures only intervals
treats each new arrival as a new zero and forgets that the phase moved.

#### RPI from the consumer deadline

The consumer must act on a sample before its deadline. The worst-case age of
the data when the consumer acts is one RPI plus the admissible jitter plus the
nominal transport delay:

$$
T_{\text{RPI}} + J_{\max} + D_{\text{net}} \le D,
\qquad
T_{\text{RPI}} \le D - D_{\text{net}} - J_{\max}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{RPI}}\) | requested packet interval | µs |
| \(J_{\max}\) | largest jitter the consumer accepts | µs |
| \(D_{\text{net}}\) | nominal network and stack delay from producer to consumer | µs |
| \(D\) | consumer deadline from the sample instant, including the wait for its next scan | µs |

For Northline, \(D = 12{,}000\) µs, \(D_{\text{net}} = 1{,}000\) µs, and
\(J_{\max} = 500\) µs, so \(T_{\text{RPI}} \le 10{,}500\) µs; the chosen 10 ms
leaves 500 µs of margin. For the second connection in the host test,
\(D = 6{,}000\) µs, \(D_{\text{net}} = 400\) µs, and \(J_{\max} = 100\) µs, so
\(T_{\text{RPI}} \le 5{,}500\) µs; 5 ms is admissible. The engine also requires
\(J_{\max} < T_{\text{RPI}}\), because a tolerance equal to a full period lets a
frame from sample \(k\) be mistaken for sample \(k+1\). That bound is an engine
admission rule, not an ODVA wire requirement.

#### Watchdog is a liveness bound

The watchdog is a multiple of the RPI:

$$
T_{\text{WD}} = N\,T_{\text{RPI}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{WD}}\) | connection watchdog timeout | µs |
| \(N\) | watchdog multiplier, an integer greater than or equal to 1 | 1 |
| \(T_{\text{RPI}}\) | requested packet interval | µs |

At Northline, \(N = 3\) and \(T_{\text{RPI}} = 10{,}000\) µs, so
\(T_{\text{WD}} = 30{,}000\) µs. The 14 ms interval was well below 30 ms, so the
watchdog accepted it; only the jitter check rejected it. A watchdog answers "is
the producer alive", not "is this sample still useful".

#### IEEE 1588 offset and path delay

Let the master send a Sync message at master time \(t_1\), let the slave latch
its arrival at slave time \(t_2\), let the slave send Delay_Req at slave time
\(t_3\), and let the master latch its arrival at master time \(t_4\). With a
constant clock offset \(\theta\) and a symmetric path delay \(d\),

$$
t_2 - t_1 = d + \theta, \qquad
t_4 - t_3 = d - \theta,
$$

so

$$
\theta = \frac{(t_2 - t_1) - (t_4 - t_3)}{2},
\qquad
d = \frac{(t_2 - t_1) + (t_4 - t_3)}{2}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_1\) | master transmit timestamp of Sync | µs |
| \(t_2\) | slave receive timestamp of Sync | µs |
| \(t_3\) | slave transmit timestamp of Delay_Req | µs |
| \(t_4\) | master receive timestamp of Delay_Req | µs |
| \(\theta\) | slave clock offset relative to the master | µs |
| \(d\) | one-way path delay, assumed symmetric | µs |

A capture gives \(t_1 = 1{,}000{,}000\) µs, \(t_2 = 1{,}000{,}350\) µs,
\(t_3 = 2{,}000{,}000\) µs, and \(t_4 = 2{,}000{,}300\) µs. Then
\(\theta = (350 - 300)/2 = 25\) µs and \(d = (350 + 300)/2 = 325\) µs. The
slave clock is 25 µs ahead of the master. An asymmetric path appears directly in
the offset: a 120 ns asymmetry becomes a 60 ns error.

#### CIP Sync accuracy budget

The total synchronization error is the sum of the independent terms:

$$
\varepsilon_{\text{total}} =
\varepsilon_{\text{ts}} +
\varepsilon_{\text{osc}} +
\varepsilon_{\text{asym}} +
\varepsilon_{\text{queue}} +
\varepsilon_{\text{servo}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\varepsilon_{\text{total}}\) | worst-case synchronization error | µs |
| \(\varepsilon_{\text{ts}}\) | timestamp quantization and latch uncertainty | µs |
| \(\varepsilon_{\text{osc}}\) | oscillator drift accumulated between sync messages | µs |
| \(\varepsilon_{\text{asym}}\) | path-asymmetry error, half the asymmetry | µs |
| \(\varepsilon_{\text{queue}}\) | residual queue-residence asymmetry | µs |
| \(\varepsilon_{\text{servo}}\) | servo phase and frequency residual | µs |

A 125 MHz timestamp clock quantizes to 8 ns, so latch uncertainty is about 4 ns
or 0.004 µs. A 25 ppm oscillator over a 125 ms sync interval accumulates
\(25 \times 10^{-6} \times 0.125 = 3.125\) µs. A 120 ns asymmetry contributes
0.06 µs, a 2 µs queue asymmetry 1 µs, and a 1.5 µs servo residual completes the
budget. The sum is 5.689 µs, or 0.057 percent of a 10 ms RPI: small enough for
coordinated sampling and large enough that it must be stated, not assumed.

### Pattern Recognition

| Cue in the failure report | Mechanism to inspect | Check that separates it |
|:--|:--|:--|
| Explicit file transfer makes I/O late | Shared receive queue and TCP head-of-line blocking | Compare the I/O arrival with its expected instant while the transfer runs |
| Connection closes after roughly three periods of silence | Watchdog expiry, not jitter | Count elapsed microseconds against the timeout multiplier |
| Every frame arrives, but the process value is stale | Consumer jitter beyond the deadline | Compute \(J_k\) against the free-running schedule |
| ForwardOpen is refused as a duplicate | Reused originator-to-target or target-to-originator ID | Scan the connection table for both IDs |
| Sync offset grows slowly over minutes | Oscillator ppm and sync interval | Multiply the ppm deviation by the interval |
| A 1,460-byte frame adds more delay than its serialization time | Queue depth and software copy, not wire time | Compare frame time with measured residence time |
| Class 1 works on the bench and stalls after one lost frame | TCP retransmission timeout and ordered delivery | Look for a retransmission before the stall |
| GetAttributeSingle returns a path error | Wrong logical segment type or width | Decode the path bytes and compare the segment format byte |

### Structured Diagrams

The implicit schedule is a set of expected instants, not a set of intervals.
The producer emits samples at the vertical marks; the consumer compares each
arrival with the mark, not with the previous arrival:

```text
expected production instants, producer clock
t0                 t1                 t2                 t3
▼                  ▼                  ▼                  ▼
|------ RPI -------|------ RPI -------|------ RPI -------|
S0                 S1                 S2                 S3

arrivals at the consumer
A0                 A1                      A2
▼                  ▼                       ▼
|                  |                       |
|<---- 0 --------->|<----- 10.5 ms ------->|
                   |                       |
                   |<-- jitter +500 µs --->|
                   |                       |
             accepted at limit        one microsecond later
                                      would be rejected
```

The encapsulation header is a 24-byte little-endian record. Bit 0 is the least
significant bit of byte 0; the command and length fields are 16 bits, and the
handle, status, and options fields are 32 bits:

| Bits | Field | Reset | Access | Description |
|:--|:--|:--|:--|:--|
| 7:0 | Command low byte | 0x00 | RW | Low byte of ListServices, ListIdentity, ListInterfaces, RegisterSession, UnRegisterSession, SendRRData, or SendUnitData |
| 15:8 | Command high byte | 0x00 | RW | High byte; zero for every command in this chapter |
| 23:16 | Length low byte | 0x00 | RW | Low byte of the body length |
| 31:24 | Length high byte | 0x00 | RW | High byte of the body length; the header is excluded |
| 63:32 | Session handle | 0x00000000 | RW | Nonzero after RegisterSession; zero for discovery |
| 95:64 | Status | 0x00000000 | RO | 0 success; 0x01 invalid command; 0x64 invalid session; 0x65 invalid length |
| 159:96 | Sender context | 0 | RW | Eight opaque bytes, echoed in the reply |
| 191:160 | Options | 0 | RW | Zero in encapsulation version 1 |

The CIP path segment has its own three-field format. The width code is part of
the path, so a decoder can reject a value that does not fit instead of guessing
how many bytes follow:

| Bits | Field | Reset | Access | Description |
|:--|:--|:--|:--|:--|
| 7:5 | Segment type | 001 | RO | Logical segment, base 0x20 |
| 4:2 | Logical type | 000 | RO | 000 class, 001 instance, 100 attribute |
| 1:0 | Value width | 00 | RO | 00 one byte, 01 two bytes, 10 four bytes, 11 reserved |

The three common paths in this chapter are:

| Path | Bytes | Length | Word count |
|:--|:--|--:|--:|
| Class 0x04, instance 0x64, attribute 0x03, 8-bit | `20 04 24 64 30 03` | 6 | 3 |
| Same path, 16-bit values | `21 04 00 25 64 00 31 03 00` | 9 | 5 with one pad byte |
| Connection Manager class 0x06, instance 1 | `20 06 24 01` | 4 | 2 |

The PTP exchange has four timestamps and two unknowns. The Sync message
measures the master-to-slave direction; the Delay_Req message measures the
slave-to-master direction. The offset is half the difference, and the path
delay is half the sum:

```text
Master clock                              Slave clock
    |                                          |
    | t1  Sync  -----------------------------> |
    |                                     t2   |
    |                                          |
    | <----------------------------- t3 Delay_Req
    | t4                                       |
    |                                          |

theta = ((t2 - t1) - (t4 - t3)) / 2
d     = ((t2 - t1) + (t4 - t3)) / 2
```

The same exchange on a congested path is asymmetric. A Sync message that waits
in a switch egress queue behind a file transfer arrives later than the
Delay_Req that returns on an idle queue. The offset calculation attributes the
difference to the clock, so queue residency becomes a clock error. CIP Sync
therefore needs the same priority treatment as class 1 I/O.

### Implementation

`EncapsulationHeader` stores command, body length, handle, status, sender context,
and options in host order and encodes them byte by byte, little-endian. The wire
form comes from `encode()`, so padding cannot leak into a frame. `decode()` takes
a complete datagram as a `std::span`, checks the 24-byte minimum, rejects an
unknown command and a body length above 65,511, and requires the span to equal
24 plus the length. It returns `Expected<EncapsulationHeader, EthernetIpError>`.

`CipPath` separates semantic values from declared widths. `width_for` picks the
smallest legal width, `make` fills a path, and `encode` refuses a value that does
not fit. The encoder writes class, instance, attribute, and the decoder enforces
that order without duplicates or trailing bytes. The format byte is
`0x20 | (logical_type << 2) | width_code`, with type 0 class, 1 instance, 4
attribute. A 16-bit path is nine bytes; the transport pads it to ten and counts
five words.

`CipSession` is a four-state machine. `open()` moves closed to registering and
returns a nonzero handle from a monotonic counter; `confirm_open()` moves to
open; `close()` moves open to closing; `confirm_close()` clears the handle and
returns to closed. Every other transition returns `bad_session`. The handle
survives until the close completes, so a late reply can be matched.

`EthernetIpEngine<Capacity>` is a value type with a fixed table. Registration
checks both IDs nonzero and distinct, class 0 or 1 for implicit, class 3 for
explicit, nonzero RPI, jitter below RPI, watchdog at least the RPI, and nonzero
frame sizes. It scans live slots for either ID and returns
`duplicate_connection` before consuming a slot. The table never allocates.

`service()` is the timing core. The first implicit call arms the connection and
sets the expected instant. Later calls reject a backward clock, reject an arrival
beyond the watchdog, compute the absolute distance from the expected instant,
record the sample, reject it above tolerance, and otherwise advance the expected
instant by one RPI. A fault closes the slot, so stale data cannot be used.
Explicit connections refresh an activity timestamp and require an open session.
`send_explicit()` validates the handle, accepts SendRRData or SendUnitData,
checks body length, encodes the header, and copies the payload into a fixed
280-byte datagram.

**Footprint.** `EncapsulationHeader` is 24 bytes; `CipPath` 16, `CipPathBytes`
17, and `EipConnection` 64. `EthernetIpEngine<16>` is 1,056 bytes: sixteen rows,
one session, three counters. `EipDatagram` is 282 bytes, returned by value for
one outstanding request. A production driver would encode in place; this model
keeps value semantics for testability.

**Cost.** Header encode and decode touch 24 bytes and at most three 32-bit reads.
Path encode and decode touch at most three segments and 16 bytes. Registration
scans at most `Capacity` rows; service touches fixed state; explicit send copies
at most 256 payload bytes. No operation depends on node count or connection
lifetime.

**MISRA C++:2023 rationale.** Every narrowing conversion is an explicit
`static_cast`; there is no pointer arithmetic, `reinterpret_cast`, dynamic
allocation, exception, RTTI, or virtual dispatch. Capacity is a template
parameter with a positive static assertion; wire offsets and limits are named
constants. Fallible functions are `[[nodiscard]]` and return `Expected`, so
ignoring a refusal is a warning rather than a zeroed handle. Every loop is
bounded by `Capacity`, the header, the sender context, or the path buffer.

The encapsulation header is a fixed little-endian record. `encode` refuses an
unknown command and a body length above 65,511 before writing; `decode` requires
the span to equal header plus declared body, so a concatenated or truncated
datagram is a length error, not a silently accepted prefix.

```cpp
@@EXCERPT:code/include/eth/ch31_ethernet_ip.hpp:124:178@@
```

A CIP path is built only in class, instance, attribute order. The segment byte
carries the type in bits 7–5, a reserved zero bit, and the width code in bits
1–0, so the decoder reads the width from the wire.

```cpp
@@EXCERPT:code/include/eth/ch31_ethernet_ip.hpp:275:299@@
```

`validation_error` orders the refusals: a zero ID or a class 3 implicit
connection is a CIP-service refusal; a zero RPI, tolerance at least the RPI, or a
watchdog shorter than the RPI is `rpi_violation`; a zero frame size is
`bad_length`. The watchdog multiplication saturates rather than wrapping.

```cpp
@@EXCERPT:code/include/eth/ch31_ethernet_ip.hpp:463:519@@
```

`service` arms the schedule on the first call, then compares each arrival with
the free-running expected instant. A watchdog miss closes the connection before
the jitter test, and the expected instant advances by one RPI per accepted frame,
so one late frame does not shift phase permanently.

```cpp
@@EXCERPT:code/include/eth/ch31_ethernet_ip.hpp:728:782@@
```

The header excerpt is a byte-level contract: ListServices has no body, the
command is `0x0004`, and the eight-byte sender context returns unchanged.

```cpp
@@EXCERPT:code/tests/test_ch31.cpp:51:70@@
```

A three-segment path is six bytes: `0x20 0x04`, `0x24 0x64`, and `0x30 0x03`.
The round-trip recovers all three IDs and each width.

```cpp
@@EXCERPT:code/tests/test_ch31.cpp:143:166@@
```

The RPI excerpt shows both thresholds: 500 µs of jitter is accepted, 501 µs is
`jitter_exceeded`, and a watchdog miss on a slower connection is `rpi_violation`
because the connection closes before the jitter comparison.

```cpp
@@EXCERPT:code/tests/test_ch31.cpp:251:269@@
```

```cpp
@@EXCERPT:code/tests/test_ch31.cpp:299:313@@
```

### Lab 1 — Guided: Encode a RegisterSession header

Build a RegisterSession request by hand. The body is four bytes: protocol
version 1 (`01 00`) and options zero (`00 00`). The command is 0x0065, the
handle and status are zero, the sender context is `11 12 13 14 15 16 17 18`, and
the options word is zero. The body length is 4, so the datagram is 28 bytes.
Write the expected bytes in a table before running the code, then call
`EncapsulationHeader::encode()` and compare every byte. Decode the result and
confirm that command, length, context, and options survive. Change the length
field to 3 and confirm `bad_length`; change the command to 0x1234 and confirm
`bad_command`. The header is a fixed contract, not a struct copy.

### Lab 2 — Independent: Add a 5 ms class 0 connection

Keep the 10 ms class 1 connection and add a 5 ms class 0 connection. Use a 6 ms
deadline, 400 µs transport allowance, and 100 µs jitter tolerance. Show that the
largest admissible RPI is 5.5 ms and that 5 ms is right. Register it with
distinct IDs, arm it at an arbitrary timestamp, and feed arrivals at the
expected instant, at the exact positive boundary, and one microsecond beyond.
Record the expected instant, jitter, decision, and `jitter_violations()` after
each call. Close the connection and prove that a further service call returns
`connection_closed`.

### Lab 3 — Challenge: Close the CIP Sync budget

Capture a PTP exchange and extract four timestamps. Compute the offset and path
delay with the chapter equations. Add a 2 ms queue asymmetry to the Sync
direction only and show how much offset error the calculation attributes to the
clock. Build a budget with a 125 MHz timestamp clock, 25 ppm oscillator, 125 ms
sync interval, 120 ns path asymmetry, 2 µs residual queue asymmetry, and 1.5 µs
servo residual. Compare the total with a 10 µs target and a 10 ms RPI. Mark sync
and I/O as DSCP 46, put file transfer in a lower class, and describe the queue
configuration that keeps Sync and Delay_Req symmetric. Deliver a one-page budget
table and a test that fails when the jitter boundary moves by one microsecond.

### Common Pitfalls

::: {.pitfall title="The RPI is not the deadline"}
The RPI is the producer's period. The consumer's deadline runs from sample
instant to actuator update and also contains jitter and transport delay. A
10 ms RPI can miss a 12 ms deadline once 4 ms of jitter is added. Derive the RPI
from the budget and test the worst-case sum.
:::

::: {.pitfall title="The watchdog is not a jitter detector"}
A watchdog expires only after several missing periods. A frame four milliseconds
late is still live, so a three-period watchdog accepts it and the process value
is stale. Add a separate jitter check against the expected instant, closing the
connection on violation; keep the watchdog for link loss and dead producers.
:::

::: {.pitfall title="One receive queue for two transports"}
An explicit TCP upload and a class 1 UDP frame share the controller's receive
FIFO, interrupt, and polling routine. The TCP segment arrived first, so the I/O
frame waited behind it even though the wire was idle. Fix: a separate UDP
descriptor ring and strict-priority queue for implicit traffic, plus DSCP
marking the switch trusts. More bandwidth does not repair queueing order.
:::

::: {.pitfall title="Software timestamps describe the interrupt"}
Reading the clock after the receive interrupt adds interrupt latency, scheduler
delay, and queue residence to the sample time. The timestamp describes the
software path, not the wire, and moves whenever the CPU is busy. Fix: a hardware
latch at the MAC or PHY start-of-frame delimiter, read later by software.
Calibrate the latch point and include its uncertainty in the budget.
:::

### Chapter Summary

An EtherNet/IP connection is a contract with three independent clauses. The
encapsulation header must describe the body it carries and name the session that
owns the request. The CIP path must resolve to the declared object, instance, and
attribute with the declared widths. The implicit schedule must keep every arrival
inside the consumer's jitter tolerance around its expected instant. The first two
are structural and checked byte by byte; the third is temporal and checked on
every sample.

Northline was not a broken frame. It was a correct frame that arrived 4 ms late
because explicit TCP traffic owned the receive queue. The watchdog, switch
counters, and protocol all reported a healthy connection. The repair is a
separate UDP path, a deadline-derived RPI, a free-running expected instant, a
jitter fault that closes the connection, and a CIP Sync time base describing when
the sample was taken, not when the interrupt ran.

### Exercises

#### Exercise 1 — Encapsulation header with a body

A SendRRData request carries an 8-byte CIP body. The command is 0x006F, the
session handle is 0x0000_00A5, the status is zero, the sender context is
`01 02 03 04 05 06 07 08`, and the options word is zero. Write the 32-byte
datagram, give every multi-byte field in little-endian order, and explain what a
decoder compares to reject a 30-byte span whose length field says 8. Repeat for
a RegisterSession request with a 4-byte body (version 1, options 0) and a zero
handle.

#### Exercise 2 — Session handle lifecycle

Trace `CipSession` through `open()`, a duplicate `open()`, `confirm_open()`,
`close()`, `confirm_close()`, and a second `open()`. For each call, give the
state before and after, the result, and whether the handle is nonzero. Explain
why `confirm_close()` is the only transition that clears the handle and why the
handle is not an authentication capability. Write the sequence as a host test
with at least eight `CHECK` assertions.

#### Exercise 3 — RPI from a deadline budget

A consumer has a 6 ms deadline from the sample instant, a 400 µs transport
allowance, and a 100 µs jitter tolerance. Derive the largest admissible RPI,
choose the largest standard period from 1, 2, 4, 5, and 10 ms, and compute the
leftover margin. Repeat for a 12 ms deadline, 1 ms transport allowance, and
500 µs tolerance. Show that 10 ms is admissible in the second case and that a
14 ms interval produces 4 ms of jitter.

#### Exercise 4 — Jitter boundary and connection fault

An implicit connection has a 10 ms RPI, 2 ms jitter tolerance, and 30 ms
watchdog. It is armed at \(t_0 = 0\). Arrivals follow at 10,000 µs, 20,500 µs,
31,000 µs, and 42,001 µs. For each, compute the expected instant, absolute
jitter, decision, and connection state. Explain why the final call returns
`jitter_exceeded` rather than `rpi_violation`, and why the connection closes
before the caller can use the sample.

#### Exercise 5 — CIP Sync offset and accuracy

A capture gives \(t_1 = 1{,}000{,}000\) µs, \(t_2 = 1{,}000{,}350\) µs,
\(t_3 = 2{,}000{,}000\) µs, and \(t_4 = 2{,}000{,}300\) µs. Compute the slave
offset and one-way path delay, state the sign convention, and recompute the
offset after adding 2 ms of queue delay to the Sync direction only. Build the
total accuracy budget for a 125 MHz timestamp clock, 25 ppm oscillator, 125 ms
sync interval, 120 ns path asymmetry, 2 µs residual queue asymmetry, and 1.5 µs
servo residual. Compare with a 10 µs target and a 10 ms RPI.

### Connections

Chapter 28 supplies the MAC, PHY, and PTP timestamp latch; this chapter assumes
the latch at the start-of-frame delimiter and concentrates on the CIP profile
and connection schedule. Chapter 30 contrasts PROFINET RT/IRT, where the
schedule is carried by the protocol rather than the application. Chapter 32
extends the queueing and time-base questions to TSN and OPC UA PubSub, where the
network reserves time slots. Appendix C has the worked solutions.