## TSN, OPC UA PubSub

::: {.chaptermeta}
Chapter 32 of 37 · Volume VI · test_ch32
:::

At 06:12 on 9 September 2025, the formation inspection station on Line 4 at
Kestrel Battery Systems began rejecting cells that had passed the previous
shift. The camera was healthy and the switch counted no CRC errors. The reject
gate was firing on a 28 ms old measurement: fourteen OPC UA PubSub messages had
never reached the controller, which held the last good offset.

The camera published a 1,300-byte UADP message every 2 ms on a class 5 TSN
stream, into a 20 µs window of a 100 µs cycle. Its guard came from the 100-byte
frame the line used before the upgrade: 0.96 µs. An HMI backup job put a
1,522-byte best-effort frame on the same port 0.5 µs before the window opened;
it needed 12.336 µs and was still transmitting 11.836 µs into the window. The
camera message started late, needed 10.56 µs more, and ended 2.396 µs into class
6. The first bridge preempted the tail; the next discarded the fragment, and
fourteen messages were lost.

::: {.designcard title="The schedule invariant"}
A TSN stream is valid only when every gate control list sums to its cycle, every
admitted frame satisfies \(W \ge F + G\) in the shortest window that carries it,
and every UADP message has the expected version, length, and next sequence
number. The first two clauses reserve wire time; the third proves the payload is
the one the publisher sent. A schedule that misses one clause is a different
stream, not a slower one.
:::

### Learning Objectives

By the end of this chapter you will be able to:

1. Trace the 802.1AS Sync, Follow_Up, and peer-delay exchange and compute
   corrected time from the origin, receive, peer delay, and Q16.16 rate ratio.
2. Build an 802.1Qbv gate control list and reject a list whose durations do not
   sum to its cycle.
3. Derive the guard band from maximum frame size and link rate, and prove that
   a frame fits only when \(W \ge F + G\).
4. Explain 802.3br and 802.1Qbu preemption: the 64-byte minimum fragment, the
   six-byte header, and the residual guard.
5. Encode and decode the UADP subset used by PubSub over TSN, distinguishing a
   version fault, a length fault, and a sequence gap.
6. Compare a credit-based shaper with a time-aware shaper for a cyclic control
   deadline rather than an average bit rate.

### The Problem

#### The scene

Kestrel inspects lithium-ion cells on Line 4. The formation inspection station
uses a 5-megapixel camera to measure electrode offset at 500 cells per second.
The camera publishes one PubSub message per cell: publisher ID, writer group,
data set writer, timestamp, and a 1,300-byte payload. The controller compares
the offset with a limit and fires the reject gate within 500 µs. Missing one
message is tolerable; acting on a stale one is not.

The line runs a 100 µs TSN cycle. Class 5 carries the camera, class 6 the drive
synchronization pulse, and class 0 best-effort HMI and backup traffic. Class 5
gets 20 µs, class 6 gets 30 µs and follows class 5 immediately, and the
remaining 50 µs is closed. The design assumed a 100-byte frame at 100 cells per
second; the upgrade to 1,300 bytes at 500 cells per second left the guard at
0.96 µs.

At 06:11:47 the nightly HMI backup began. Its 1,522-byte frames share the
camera's egress port; a backup frame began 0.5 µs before the class 5 gate, the
camera message crossed the closure into class 6, and the first bridge's
preemption left a fragment the next bridge discarded. Fourteen cells were
coated before the sequence gap stopped the line.

#### The mechanism

The failure is arithmetic with a queueing consequence. A frame is not
transmitted when the gate opens: the MAC finishes the frame in flight, then
selects the next frame whose gate is open. The guard band makes that frame
finish before the protected window. Its length is the serialization time of the
largest frame the port can carry, plus preamble, start-of-frame delimiter, and
inter-frame gap. At 1 Gbit/s a maximum tagged frame occupies 12.336 µs, so a
0.96 µs guard covers 120 bytes: the camera's old frame and nothing else.

The camera's frame needs 10.56 µs. Twenty microseconds holds the frame alone,
but not the frame plus a 12.336 µs guard; the minimum window is 22.896 µs, so
the configured 20 µs fails before the HMI frame is considered. When it arrives,
the camera frame starts 11.836 µs late and its last 2.396 µs crosses into class
6. The bridge preempts it to protect the drive pulse; a downstream bridge
without reassembly discards the fragment.

The payload contract adds the third failure mode. UADP carries a sequence
number so a subscriber can tell a lost message from a duplicate. The camera
increments it once per message; the controller accepts only the next. Fourteen
discarded fragments leave a gap of fourteen. The controller held the last
offset and coated fourteen cells before it stopped: a schedule fault becomes a
data-integrity fault.

### The Solution

The schedule is explicit in three places, each refusing a violation.

The first is time. Every device must agree on "now" before a window is placed.
IEEE 802.1AS elects a grandmaster, distributes time with Sync and Follow_Up,
measures the path with peer-delay messages, and corrects frequency with a rate
ratio. Corrected time maps local time through the measured rate, not a constant
offset. A 100 ppm error over 2 ms is 200 ns.

The second is the gate list: mask intervals whose durations sum to the cycle.
The base time sets the phase at which entry zero starts. A class is admissible
only if every window that carries it holds the frame plus the guard band. The
guard comes from the maximum frame, not the current payload, because the port
cannot know what is in flight.

The third is the payload. PubSub over TSN uses UADP: version, publisher ID,
writer-group header, sequence number, timestamp, and data set writer. The
decoder checks version and length before reading a field, and the subscriber
requires the predecessor plus one. A gap is reported, not repaired; the
consumer decides whether the last value is safe. Here it is not.

The mechanisms are independent: a correct clock does not fix a short window, a
correct window does not fix a decoder that accepts version 2, and a correct
decoder does not fix a sequence check that treats a gap as a baseline.

### Theoretical Foundations

#### gPTP and the shared time base

IEEE 802.1AS is a profile of IEEE 1588 for Ethernet. Its Best Master Clock
Algorithm compares candidates by priority, clock class, accuracy, variance, and
a tie-breaking sequence number. The winner becomes grandmaster; every other
bridge runs a slave port toward it. Two grandmasters give two definitions of
"now", and a schedule built on one is wrong half the time.

The exchange is four timestamps and two corrections. The grandmaster sends Sync
and, in two-step form, Follow_Up carrying origin \(t_1\); the slave latches
arrival at \(t_2\). Pdelay_Req, Pdelay_Resp, and Pdelay_Resp_Follow_Up give
\(t_3\) and \(t_4\); peer delay is half the round trip after subtracting the
peer's response time. The servo adjusts the local clock and computes a rate
ratio.

The rate ratio is part of the conversion, not a diagnostic. If the master runs
100 ppm fast, one second of slave time is 1.0001 seconds of master time.
Ignoring the ratio drifts 100 µs per second, five times a 20 µs window.
Fixed-point keeps conversion to a multiply and a shift, with no FPU.

Sync loss is a state, not a measurement. After three missed Sync messages or an
offset outside the servo window, the clock is unsynchronized. A corrected time
from a stale origin looks plausible and is worse than none; the clock must
refuse to answer, and the application must stop scheduling or fall back to a
safe local schedule.

#### The time-aware shaper

IEEE 802.1Qbv adds a gate before each of the eight traffic-class queues. Each
gate list entry has a duration and an eight-bit mask; the durations sum to the
cycle. The base time sets the phase: entry zero begins there, the list repeats.
A frame whose gate is closed waits; among open classes, strict priority selects
the next frame.

The list is a time reservation, not a bandwidth reservation. A class can have
a window shorter than its average rate suggests, provided every frame fits. The
question is not "how many bits per second" but "what is the longest frame, and
when must it finish". The answer differs per port because maximum frame size
and link rate are port properties.

The cycle has a lower bound. Without preemption a frame cannot be split, so a
window must hold the whole frame, and the cycle must hold every window, guard,
and closed interval. If the sum exceeds the cycle, the list is invalid; a
device that accepts it truncates the last entry or wraps with a phase error,
silent until late frames appear.

A list can extend in time: if the last frame is still transmitting at the wrap,
the port extends the cycle and starts the next one late, shifting every later
window. This model instead refuses a window that cannot hold the frame.

#### Guard bands and frame preemption

The guard band is the price of a non-preemptive MAC. Before a protected window
opens, the port must finish any frame in flight; the worst case is a maximum
frame that started just before the guard. Its wire time is frame length plus
twenty bytes of preamble and inter-frame gap, divided by link rate. At
1 Gbit/s a 1,522-byte tagged frame takes 12.336 µs; at 100 Mbit/s, 123.36 µs. A
guard that ignores maximum frame size is a different schedule, not a
conservative one.

IEEE 802.3br defines a MAC merge sublayer that can interrupt a frame; 802.1Qbu
applies it to TSN. The MAC inserts a fragment header, appends an mCRC, and lets
the express frame go. The remainder follows as a final fragment and is
reassembled at the peer. A non-final fragment is at least 64 bytes including
its mCRC, and a frame shorter than 127 bytes is not preempted because it cannot
produce two legal fragments. The six-byte header is two bytes of SMD and
fragment count plus the four-byte mCRC.

Preemption shrinks the guard but does not remove it: the port still finishes
the minimum fragment plus header. At 1 Gbit/s, 64 + 6 + 20 bytes are 90 bytes,
or 720 ns, seventeen times smaller than the non-preemptive guard. That makes a
20 µs window usable for a 1,300-byte frame. Every link must participate and
every receiver must reassemble; a talker that does not preempt needs the full
guard behind any bridge.

#### Credit-based shaping and the time-aware shaper

A credit-based shaper (802.1Qav) associates credit with a class. Credit
accumulates at the idle slope when the class is idle and is consumed at the
send slope when it transmits; the class may transmit only while credit is
non-negative. It bounds average rate and absorbs bursts, but gives no latency
bound independent of other traffic: a higher-class burst can still delay the
class while credit is positive.

The time-aware shaper gives a stronger guarantee at a higher configuration
cost. A class transmits only inside its window, so worst-case delay is visible
in the list. Windows must hold the largest frame plus guard, and the schedule
must be coordinated across every bridge. A 500 µs deadline with 20 µs jitter
usually means TAS for cyclic control and CBS for video or logging; TAS
everywhere wastes bandwidth in guards, and CBS for control leaves the tail
unbounded.

| Property | Credit-based shaper (802.1Qav) | Time-aware shaper (802.1Qbv) |
|:--|:--|:--|
| Arbitration rule | Credit must be non-negative | Gate must be open |
| Burst behaviour | Absorbs bursts up to the credit | No burst beyond the window |
| Latency bound | Depends on competing traffic | Derived from the GCL and guard band |
| Configuration | Idle slope, send slope, queue | Cycle, base time, gate list, guard |
| Typical failure | Credit starvation or a runaway burst | Window too small or a list that does not sum to the cycle |
| Best fit | Video, logging, best-effort | Cyclic control and synchronized I/O |

#### OPC UA PubSub and UADP

OPC UA PubSub separates the information model from the transport. A publisher
owns a PublishedDataSet, DataSetWriter, and WriterGroup; the group carries the
publisher ID and transport address, the writer the data set writer ID and
encoding. A subscriber owns a ReaderGroup and DataSetReaders that filter on
publisher, group, and writer. The payload can use UDP, raw Ethernet, MQTT, or
AMQP; the TSN profile narrows that to scheduled Ethernet or UDP.

UADP is the binary encoding. A network message begins with a byte packing the
four-bit version and four flags: publisher ID, group header, payload header,
and ExtendedFlags1. ExtendedFlags1 selects the publisher ID width and enables
the timestamp. The group header carries writer group ID, message number, and
sequence number; the payload header carries data set flags and writer ID, then
the fields. The timestamp is a 64-bit OPC UA DateTime in 100 ns ticks since
1601-01-01 UTC.

The sequence number is the subscriber's only defense against loss,
duplication, or reordering. The 16-bit counter wraps from 65,535 to 0. A
subscriber expecting \(s+1\) that receives \(s+2\) knows one message is
missing, but not whether its value was safe. A duplicate is also a gap because
the expected number moved; resending the last value hides the failure, while
reporting a fault forces a decision.

The timestamp is the publisher's sample time, not the arrival time, and it is
useful only when both clocks share a grandmaster. That is why PubSub over TSN
pairs UADP with gPTP. The sequence number says whether the stream is complete;
the timestamp says whether the sample is fresh. A message can be complete and
stale, or fresh and out of sequence.

#### PubSub over TSN

The TSN profile is three standards, not one protocol: 802.1AS supplies the time
base, 802.1Qbv the schedule, and 802.1Qbu/802.3br preemption when the guard is
too large. OPC UA PubSub supplies the payload and identities. The profile
selects UADP over raw Ethernet (`opc.eth://`) or UDP/IP (`opc.udp://`), with a
VLAN tag whose priority code point maps to the class that owns the window.

Raw Ethernet avoids the IP stack and its queue: the frame carries the multicast
destination MAC, a VLAN tag, and the UADP message after the EtherType. UDP adds
28 bytes of IP and UDP headers and another queue, but crosses routers and is
easier to capture. The choice changes frame size and therefore the guard:
tagged raw Ethernet adds 22 bytes of MAC header and FCS, UDP/IP another 28. At
500 Hz the difference is 112 kbit/s beside a 5.5 Mbit/s stream, but those bytes
still occupy the window.

The profile also fixes the relation between publish interval and gate cycle. A
2 ms publisher and a 100 µs gate have a 20-to-1 ratio; the message can use any
window large enough, provided release aligns with the base time. If the
interval is not an integer multiple of the cycle, the message walks across
windows and eventually lands in one too short, so intervals must be
commensurate or every window must have the same capacity.

### Mathematical Derivation

#### Wire time and the guard band

A frame of \(L\) bytes occupies the wire for its own bytes plus preamble,
start-of-frame delimiter, and inter-frame gap. At link rate \(R\),

$$
T_{\text{wire}}(L) = \frac{(L + L_{\text{ovh}})\,8 \times 10^9}{R},
\qquad L_{\text{ovh}} = 20\ \text{bytes}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{wire}}\) | time from the first preamble bit to the end of the inter-frame gap | ns |
| \(L\) | MAC frame length including the four-byte FCS | byte |
| \(L_{\text{ovh}}\) | preamble, start-of-frame delimiter, and inter-frame gap, 20 | byte |
| \(R\) | link rate | bit/s |

For a maximum tagged frame, \(L = 1522\) bytes and \(R = 10^9\) bit/s:

$$
T_{\text{wire}}(1522) = \frac{(1522 + 20)\,8 \times 10^9}{10^9}
= 12{,}336\ \text{ns} = 12.336\ \text{µs}.
$$

The guard band is this worst-case wire time:

$$
G = T_{\text{wire}}(L_{\max}).
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(G\) | guard band before a protected window | ns |
| \(L_{\max}\) | maximum MAC frame length the port can carry, 1522 | byte |

At 100 Mbit/s the same frame takes 123.36 µs, more than the cycle. At
1 Gbit/s the guard leaves only 7.664 µs of a 20 µs window for the frame.

#### Window admission

The frame in the window needs wire time, and the window must hold it plus the
guard that protects it from the frame in flight:

$$
W \ge F + G, \qquad F = T_{\text{wire}}(L_{\text{frame}}).
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(W\) | duration of the shortest open window for the class | ns |
| \(F\) | wire time of the protected frame | ns |
| \(G\) | guard band sized for \(L_{\max}\) | ns |
| \(L_{\text{frame}}\) | protected frame length | byte |

For the camera, \(L_{\text{frame}} = 1300\) bytes, so

$$
F = \frac{(1300 + 20)\,8 \times 10^9}{10^9}
= 10{,}560\ \text{ns} = 10.56\ \text{µs},
$$

and

$$
W_{\min} = 10.56 + 12.336 = 22.896\ \text{µs}.
$$

The configured 20 µs window is 2.896 µs short before traffic arrives; with a
0.96 µs guard, a maximum frame starting 0.5 µs before the window delays the
camera frame by 11.836 µs.

#### Gate control list phase

A gate control list is a sequence of \(n\) entries with durations \(d_i\) and
masks \(m_i\). The list is valid only when

$$
C = \sum_{i=0}^{n-1} d_i,
\qquad
\phi(t) = (t - T_{\text{base}}) \bmod C.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(C\) | cycle time | ns |
| \(n\) | number of GCL entries | 1 |
| \(d_i\) | duration of entry \(i\) | ns |
| \(m_i\) | gate mask of entry \(i\), bit \(k\) for class \(k\) | 1 |
| \(T_{\text{base}}\) | base time at which entry zero starts | ns |
| \(\phi(t)\) | phase within the cycle at time \(t\) | ns |

The gate for class \(k\) is open when the entry containing \(\phi(t)\) has bit
\(k\) set; the shortest open window is the smallest \(d_i\) among entries with
that bit. A list that sums to less than \(C\) leaves an undefined gate state;
one that sums to more truncates or shifts the phase. Both are `bad_gcl`.

The camera's list could be 12.336 µs of guard, 20 µs class 5, 17.664 µs closed,
30 µs class 6, and 20 µs closed. It sums to 100 µs and is structurally valid,
yet fails admission, which is why the checks are separate.

#### Corrected time and the rate ratio

With Sync origin \(t_1\), local receive \(t_2\), peer delay \(d\), and local
time \(t\), the master's time is

$$
t_{\text{master}}(t) = t_1 + d + (t - t_2)\,r,
\qquad r = \frac{R_{16.16}}{2^{16}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_1\) | precise origin timestamp from the Follow_Up | ns |
| \(t_2\) | local receive timestamp of the Sync | ns |
| \(d\) | measured peer delay | ns |
| \(t\) | local time at which corrected time is requested | ns |
| \(r\) | rate ratio, master ticks per slave tick | 1 |
| \(R_{16.16}\) | Q16.16 representation of \(r\), 65,536 for 1.0 | 1 |

For \(t_1 = 1{,}000{,}000\) ns, \(t_2 = 500{,}000\) ns, \(d = 250\) ns, and
\(r = 1.0\), a query at \(t = 600{,}000\) ns returns

$$
t_{\text{master}} = 1{,}000{,}000 + 250 + 100{,}000 = 1{,}100{,}250\ \text{ns}.
$$

If the master runs 100 ppm fast, \(r = 1.0001\) and truncation gives
\(R_{16.16} = 65{,}542\). Over a 2 ms interval the ideal correction is 200 ns;
the quantized ratio under-corrects by 17 ns, far below the camera's 20 µs
window. Over a 1 s sync interval the ideal correction is 100 µs, five times
that window; the ratio keeps the phase aligned between Sync messages.

#### Preemption guard

With preemption, the worst frame in flight is a minimum fragment plus the
header; the residual guard is

$$
G_{\text{pre}} = T_{\text{wire}}(L_{\text{frag}} + L_{\text{hdr}}),
\qquad L_{\text{frag}} = 64,\ L_{\text{hdr}} = 6.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(G_{\text{pre}}\) | residual guard with preemption enabled | ns |
| \(L_{\text{frag}}\) | minimum non-final fragment, 64 | byte |
| \(L_{\text{hdr}}\) | preemption header, 6 | byte |

At 1 Gbit/s,

$$
G_{\text{pre}} = \frac{(64 + 6 + 20)\,8 \times 10^9}{10^9} = 720\ \text{ns}.
$$

The camera's window then needs \(10.56 + 0.72 = 11.28\) µs and has 8.72 µs of
margin. Preemption does not make the link faster; it moves the interference
from a maximum frame to a minimum fragment, and every link must participate.

#### Stream bandwidth

The bandwidth of a periodic stream is the frame size times the message rate:

$$
B = 8\,f\,\left(L_{\text{UADP}} + L_{\text{net}}\right),
\qquad L_{\text{UADP}} = 23 + L_{\text{payload}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(B\) | stream bandwidth including headers | bit/s |
| \(f\) | messages per second | 1/s |
| \(L_{\text{UADP}}\) | UADP network message length | byte |
| \(L_{\text{payload}}\) | encoded data set payload | byte |
| \(L_{\text{net}}\) | Ethernet, VLAN, IP, and UDP overhead | byte |

For the camera, \(L_{\text{payload}} = 1300\), \(L_{\text{UADP}} = 1323\),
\(L_{\text{net}} = 50\) for UDP/IP over a tagged Ethernet frame, and
\(f = 500\):

$$
B = 8 \times 500 \times (1323 + 50)
= 5{,}492{,}000\ \text{bit/s} \approx 5.49\ \text{Mbit/s}.
$$

The stream uses 0.55 percent of a 1 Gbit/s link. The failure was never
bandwidth; it was the 12.336 µs guard the calculation does not contain.

### Pattern Recognition

| Cue in the failure report | Mechanism to inspect | Check that separates it |
|:--|:--|:--|
| A class window is late only when a backup or HMI job runs | Guard band sized for the wrong maximum frame | Compare the configured guard with \(T_{\text{wire}}(L_{\max})\) at the port rate |
| The frame is complete but the controller acts on an old value | UADP sequence gap or a subscriber that keeps the last value | Inspect the sequence number and the consumer's stale-value policy |
| Sync offset grows slowly over minutes | Rate ratio or sync interval | Multiply the ppm error by the time since the last Sync |
| The last fragment of a frame arrives in the next cycle | Preemption at the downstream bridge | Check the fragment headers and the residual guard |
| The GCL works at one bridge and fails at the next | Different maximum frame size or link rate | Recompute \(G\) for every port, not for the talker only |
| A window is 2 µs too short at 1 Gbit/s | Frame time plus guard, not frame time alone | Evaluate \(W \ge F + G\) |
| The decoder rejects a message that looks correct in the payload | UADP version or feature-bit profile | Read byte 0 bits 3:0 and byte 1 bits 2:0 before the payload |
| The controller receives every message but rejects every fourteenth | Sequence wrap or a duplicate | Check \(s_{\text{next}} = (s_{\text{prev}} + 1) \bmod 2^{16}\) |

### Structured Diagrams

The gate cycle is a phase, not a queue. The class 5 window opens after its
guard and closes before class 6; the second closed interval returns the list to
its base phase:

```text
cycle C = 100 us, base time T0
0        12.336           32.336     50          80        100 us
|  guard  |  class 5 open  |  closed  | class 6   |  closed |
|<------->|<------------->|          |<--------->|         |
   G=12.336   W5=20 us                 W6=30 us
             F=10.56 us
             |<-------->|
             frame must finish before 32.336 us

with preemption on every link:
0   0.720            20.720
|Gpre|  class 5 open  |
```

The UADP network message in this chapter has a fixed 23-byte header. The first
byte carries the version and the four feature flags; the second carries the
publisher ID type and the timestamp flag:

| Bits | Field | Value in this profile | Description |
|:--|:--|:--|:--|
| 3:0 | UADPVersion | 0001 | Version 1 |
| 4 | Publisher ID enabled | 1 | A UInt32 publisher ID follows |
| 5 | Group header enabled | 1 | Writer group, message number, sequence |
| 6 | Payload header enabled | 1 | Data set flags and writer ID |
| 7 | ExtendedFlags1 enabled | 1 | The second byte is present |

| Bits | Field | Value in this profile | Description |
|:--|:--|:--|:--|
| 2:0 | Publisher ID type | 010 | UInt32; 011 would be UInt64 |
| 3 | DataSetClassId enabled | 0 | No class ID in this profile |
| 4 | Security enabled | 0 | Security is out of scope here |
| 5 | Timestamp enabled | 1 | 64-bit DateTime follows the publisher ID |
| 6 | PicoSeconds enabled | 0 | No picosecond field |
| 7 | ExtendedFlags2 enabled | 0 | No second extension byte |

| Offset | Length | Field | Example |
|--:|--:|:--|:--|
| 0 | 1 | UADPVersion and UADPFlags | `F1` |
| 1 | 1 | ExtendedFlags1 | `22` |
| 2 | 4 | PublisherId, little-endian | `A5 00 00 00` |
| 6 | 8 | Timestamp, little-endian | `08 07 06 05 04 03 02 01` |
| 14 | 2 | WriterGroupId | `07 00` |
| 16 | 2 | NetworkMessageNumber | `00 00` |
| 18 | 2 | SequenceNumber | `00 00` |
| 20 | 1 | DataSetFlags1 | `01` |
| 21 | 2 | DataSetWriterId | `03 00` |
| 23 | \(L\) | Data set payload | `A0` through `A7` |

The gPTP exchange has four timestamps and one rate estimate. The Sync and
Follow_Up carry the master's origin; the peer-delay exchange measures the link;
the servo produces the ratio that maps local ticks to master ticks:

```text
Grandmaster                              Slave
    |                                      |
    | t1  Sync ---------------------------> |
    |                                  t2  |
    |     Follow_Up (t1) ----------------> |
    |                                      |
    | <------------------ Pdelay_Req ------| t3
    | t4                                   |
    | ------------------ Pdelay_Resp ----->|
    |     Pdelay_Resp_Follow_Up (t4) ----->|
    |                                      |
    |     corrected = t1 + d + (t - t2) r  |
```

A preempted frame is not lost when reassembled: the first fragment carries an
mCRC and a fragment header, and the final fragment is sent after the express
frame. The peer reassembles the frame, but the subscriber sees the delay.

### Implementation

`TimeAwareShaper` stores sixteen `TsGateEntry` values, the cycle, base time,
and count. `set_entry` refuses an out-of-order index or zero duration, so a
hole cannot look closed. `open_window` sums the durations and returns the
shortest window that opens the class, or `bad_gcl` when the sum differs from
the cycle or nothing opens it.

`guard_band` rejects a frame below 64 bytes, above 1,522, or a zero rate with
`guard_violation`; it adds twenty bytes, converts to bits, and rounds up so no
fractional nanosecond shortens the guard. `admit_frame` returns
`window_too_small` when the window cannot hold the frame plus the
maximum-frame guard.

`ShaperPreemption` holds the 64-byte minimum fragment, 127-byte threshold, and
six-byte header. `is_preemptable` answers the configuration question;
`minimum_fragment` returns 64 or `preemption_fragment`. A real merge sublayer
would add the header and mCRC; this type keeps the residual-guard arithmetic.

`GptpClock` stores origin, receive, and peer-delay timestamps, a Q16.16 rate
ratio, and two flags. `on_sync` validates the ratio before installing a field,
so a bad update cannot partly move the time base. `corrected_time` refuses an
unsynchronized clock, a local time before the receive point, a gap over one
hour, and overflow. `start_grandmaster` makes the clock its own reference;
`on_sync_loss` clears the flag and returns `sync_lost`.

`OpcUaUadpPublisher` owns the publisher ID, writer group ID, data set writer
ID, and next sequence. `publish` builds a `UadpNetworkMessage`, calls `encode`,
and advances the sequence only after the encoder accepts. A short buffer or a
payload above 256 bytes returns `uadp_length` and leaves the sequence
unchanged. `encode` writes the 23-byte header byte by byte in little-endian
order, so padding cannot leak onto the wire. `decode` checks length, version
nibble, flags, UInt32 publisher type, and timestamp before reading a field.
`check_sequence` accepts exactly \((s_{\text{prev}} + 1) \bmod 2^{16}\) and
returns `sequence_gap` for a duplicate, reordering, or missing message.

**Footprint.** `TsGateEntry` is 16 bytes, so `TimeAwareShaper` is 280;
`GptpClock` 32, `UadpNetworkMessage` 288 including a 256-byte payload,
`OpcUaUadpPublisher` 12. Tables are SRAM; code is Flash.

**Cost.** `set_entry` and `entry` touch one table slot. `open_window` scans at
most sixteen entries. `guard_band` and `admit_frame` perform one integer
division; `corrected_time` one multiply and one shift; `encode` and `decode`
copy at most 256 bytes.

**MISRA C++:2023 rationale.** Every narrowing conversion is explicit; there is
no pointer arithmetic, `reinterpret_cast`, dynamic allocation, exception, RTTI,
or virtual dispatch. Capacities are named constants and every loop is bounded.
Fallible operations are `[[nodiscard]]` and return `Expected`, so a refused
configuration is a warning, not a zeroed window. The deliberate Q16.16 multiply
keeps conversion integer and the host test exact.

`open_window` returns the shortest open interval only after the whole list sums
to the cycle; a hole is not a closed gate. `admit_frame` requires the window to
hold the frame plus a full maximum-frame guard, so a lower-priority frame that
began just before the gate cannot overrun it.

```cpp
@@EXCERPT:code/include/eth/ch32_tsn_opcua.hpp:144:212@@
```

A slave clock is usable only while synchronized. `corrected_time` scales
elapsed local time by the Q16.16 ratio, adds the peer delay, and refuses an
instant before the sync receive point or more than one hour after it.

```cpp
@@EXCERPT:code/include/eth/ch32_tsn_opcua.hpp:274:323@@
```

`publish` fills the message, encodes it, and only then advances the sequence, so
a refused encode does not consume a number. `decode` checks the version nibble,
publisher type, and payload length before trusting any field.

```cpp
@@EXCERPT:code/include/eth/ch32_tsn_opcua.hpp:392:483@@
```

A UADP stream is consecutive modulo $2^{16}$; anything else is
`sequence_gap`, because the consumer cannot distinguish a gap from a producer
that will never send again.

```cpp
@@EXCERPT:code/include/eth/ch32_tsn_opcua.hpp:488:494@@
```

The gate excerpt pins two independent refusals: a class no entry opens and a
list that does not sum to its cycle are both `bad_gcl`; `set_entry` refuses an
index past the installed prefix.

```cpp
@@EXCERPT:code/tests/test_ch32.cpp:55:78@@
```

A 1,522-byte frame at 1 Gbit/s is 12,336 ns including preamble and inter-frame
gap; at 100 Mbit/s, 123,360 ns. A 63-byte frame, a 1,523-byte frame, and a zero
rate are `guard_violation`.

```cpp
@@EXCERPT:code/tests/test_ch32.cpp:80:98@@
```

The clock excerpt fixes the mapping: local 600,000 ns with a 500,000 ns receive
point and 250 ns peer delay maps to 1,100,250 ns; a 1.25 ratio stretches
100,000 ns to 125,000 ns; sync loss makes every query `sync_lost`.

```cpp
@@EXCERPT:code/tests/test_ch32.cpp:148:180@@
```

The UADP round-trip is 31 bytes: `0xF1` for version and flags, `0x22` for the
UInt32 publisher and timestamp, publisher ID `0xA5`, payload at offset 23. The
second message carries sequence 1, and only the next value, including the
`0xFFFF` to `0x0000` wrap, passes `check_sequence`.

```cpp
@@EXCERPT:code/tests/test_ch32.cpp:215:235@@
```

```cpp
@@EXCERPT:code/tests/test_ch32.cpp:253:278@@
```

### Lab 1 — Guided: Build a gate control list

Build the camera's list by hand. The cycle is 100 µs: entry 0 is a 12.336 µs
guard with mask zero, entry 1 a 20 µs class 5 window, entry 2 17.664 µs closed,
entry 3 a 30 µs class 6 window, and entry 4 20 µs closed. Install, read back,
and confirm the five durations sum to 100,000 ns. Call `open_window(5)` and
`open_window(6)`, then `admit_frame(5, 1300, 1000)` and explain
`window_too_small` with \(F = 10.56\) µs and \(G = 12.336\) µs.

Change the cycle to 90 µs; `open_window` must return `bad_gcl`. Change entry 1
to 26 µs and the closed entry to 11.664 µs, then repeat the check. The frame
fits with 3.104 µs of margin. A GCL must pass both checks.

### Lab 2 — Independent: Derive the guard band from the frame size

Measure the maximum frame size on the camera's port and the link rate. Compute
the guard for 64, 122, 1,300, and 1,522 bytes at 1 Gbit/s and 100 Mbit/s,
tabulate the eight results, and compare with 0.96 µs. A 20 µs window at
1 Gbit/s with a 12.336 µs guard leaves 7.664 µs of frame time, or 938 bytes; a
1,300-byte payload cannot fit.

Repeat with preemption: the 720 ns residual guard leaves 19.28 µs of frame
time, or 2,390 bytes, so the 1,323-byte UADP message fits with 8.54 µs to
spare. Write a host test that fails if the guard is off by one nanosecond at
either rate, and one that fails if a 1,522-byte frame is admitted to a
12,335 ns window.

### Lab 3 — Challenge: Encode an OPC UA PubSub UADP message

Build a publisher with ID `0x000000A5`, writer group 7, and writer 3. Publish
an eight-byte payload at timestamp `0x0102030405060708`; the message is 31
bytes. Decode it and confirm every field. Inject three faults: version nibble
2, a span shorter than the 23-byte header, and sequence 2 after sequence 0;
classify each `TsError`.

Connect the publisher to the schedule: every 2 ms, cycle 100 µs, class 5 window
20 µs. Compute bandwidth over UDP/IP and raw Ethernet, compare with the link
rate, and explain why utilization did not predict the failure. Call
`on_sync_loss` on a `GptpClock`, confirm that `corrected_time` refuses, and
describe the safe response: stop publishing, hold only if safe, and raise a
diagnostic naming the stream and missed sequence. Deliver a one-page schedule
table plus a host test that fails when the guard uses payload size instead of
maximum frame size.

### Common Pitfalls

::: {.pitfall title="The guard band is sized for the payload"}
The guard protects the window from the largest frame that can be in flight, not
the frame the stream usually sends. A 1,300-byte frame needs 10.56 µs; a
1,522-byte backup frame needs 12.336 µs. A guard taken from the 100-byte frame
leaves 11.376 µs of overrun when the backup wins. Size it from the port's
maximum frame, per port.
:::

::: {.pitfall title="The gate list sums to the cycle but not to the schedule"}
A list whose durations sum to the cycle passes the structural check and can
still fail every deadline. The sum proves only that the phase is defined, not
that a window holds its frame plus guard. A 20 µs class 5 window in a 100 µs
cycle is structurally perfect and 2.896 µs short for a 1,300-byte frame at
1 Gbit/s. Keep the two conditions as separate errors.
:::

::: {.pitfall title="Preemption is assumed on every link"}
Preemption shrinks the guard from 12.336 µs to 720 ns only when the talker and
every bridge implement the MAC merge sublayer. A talker that does not preempt
needs the full guard behind any bridge that cuts frames. A mixed path has the
worst of both: overrun at the talker, late fragments at the bridge. Check every
hop.
:::

::: {.pitfall title="A sequence gap is treated as a new baseline"}
A subscriber that accepts the next sequence after a gap hides a lost message.
The sequence number is the only evidence that the stream is complete, and a gap
means the last value may be older than its deadline. Report `sequence_gap`,
stop using the value, and hold, ramp to safe, or stop. A duplicate is also a
gap: the expected number moved, and accepting it replays stale data.
:::

### Chapter Summary

A TSN stream is a schedule, a time base, and a payload contract. The schedule
is an 802.1Qbv gate list whose durations sum to its cycle and whose windows
satisfy \(W \ge F + G\). The time base is 802.1AS gPTP with Sync, Follow_Up,
peer delay, and a rate ratio. The payload is OPC UA PubSub over UADP with a
version, publisher ID, writer-group header, sequence number, and timestamp.

The Kestrel failure was not a broken camera. A 1,300-byte message entered a
20 µs window with a guard sized for 100 bytes. When an HMI frame occupied the
port, the camera frame crossed the closure by 2.396 µs and was preempted; the
fragment arrived a cycle late, and the controller acted on a stale offset. The
repair: a guard from the maximum frame, a window that holds frame plus guard,
preemption on every hop or none, a clock that refuses stale time, and a
subscriber that faults on a gap.

### Exercises

#### Exercise 1 — Gate control list for three classes

A port runs a 250 µs cycle with three classes. Class 4 carries 1,000 bytes,
class 5 400 bytes, and class 6 64 bytes. The link is 1 Gbit/s and the maximum
frame 1,522 bytes. Design a gate list with one window per class, a guard before
each window, and a closed interval at the end. Give every duration in
nanoseconds, prove the sum, and compute each shortest window. Decide whether
class 4 is admissible; if not, lengthen its window or explain why the cycle
must grow. Encode the sum and admission checks as `CHECK` assertions in a host
test.

#### Exercise 2 — Guard band at two link rates

Compute the guard band for 64, 122, 1,300, and 1,522 bytes at 1 Gbit/s and
100 Mbit/s. Tabulate wire bytes, bit count, and nanoseconds. Compute the
preemptive residual guard from a 64-byte fragment, 6-byte header, and 20-byte
overhead. Compare both guards at both rates and state the smallest window that
can carry a 1,300-byte frame in each combination.

#### Exercise 3 — Corrected time and rate ratio

A gPTP slave has \(t_1 = 2{,}000{,}000\) ns, \(t_2 = 1{,}999{,}700\) ns, and a
peer delay of 300 ns. The rate ratio is 1.0002. Compute corrected time at local
instants 2,000,000, 2,002,000, and 3,000,000 ns. Repeat the first two queries
with ratio 0.9999. Explain why corrected time at \(t_2\) is \(t_1 + d\), and why
a clock that answers after `on_sync_loss` is more dangerous than one that
returns an error.

#### Exercise 4 — UADP message by hand

A publisher has ID `0x0000005A`, writer group 9, writer 4, sequence 17,
timestamp `0x00000000000003E8`, and payload `DE AD BE EF`. Write the complete
UADP message in hexadecimal, including version and flags, group header, payload
header, and payload. State the length, decode it, and give the next expected
sequence. Describe the byte changes that produce `uadp_version`, `uadp_length`,
and `sequence_gap`.

#### Exercise 5 — End-to-end stream budget

A camera publishes a 1,300-byte UADP payload every 1 ms over tagged raw
Ethernet. The link is 1 Gbit/s, the cycle 100 µs, and the class 5 window 20 µs.
Compute stream bandwidth, frame time, and non-preemptive guard, and show
whether the stream fits. Enable preemption on every link, compute the residual
guard, and show the margin. Choose a sequence-check policy for a subscriber
that tolerates one missing sample but not two, and justify it with the schedule
numbers.

### Connections

Chapter 28 supplies the MAC, PHY, and timestamp latch gPTP and the shaper depend
on. Chapter 31 shows the same problem in EtherNet/IP, where the RPI lives in the
connection table; both CIP Sync and gPTP distribute time, but only TSN reserves
the wire. Chapter 30 shows PROFINET IRT and Chapter 29 EtherCAT, where the
master's frame carries the schedule. Chapter 33 continues into automotive TSN
with the same arithmetic; Appendix C has the worked solutions.