## PROFINET RT, IRT

::: {.chaptermeta}
Chapter 30 of 37 · Volume VI · test_ch30
:::

At 03:40 the carton erector stopped ejecting. A forklift had crushed the trunk
cable between cabinet 2 and cabinet 3, and the ring manager did exactly what the
manual promised: it detected the break, opened the blocked port, and reported
"ring open, recovered in 110 ms". The message was green, because 110 ms is
inside the 200 ms MRP budget. The line was not green. Its twelve servo drives
run PROFINET IRT on a 1 ms cycle, and the drives had already dropped to RT. The
cam plate that should have arrived at 180° arrived a few milliseconds late, the
glue head fired on the wrong carton, and thirty-eight cartons were rejected
before the operator pressed stop. Every redundancy counter was healthy. The
number that mattered was one millisecond.

::: {.designcard title="The PROFINET frame invariant"}
A PROFINET IO frame is usable only when three independent gates hold. First,
the frame carries EtherType `0x8892` and a Frame ID from the class the
Application Relation expects, and its IO length and submodule count match the
layout agreed at connection setup; the wire does not carry that layout, so a
decoder must be given it. Second, the packed frame schedule fits the cycle:
the sum of the frame slot times, including the 64-byte Ethernet floor, is no
larger than the red or green window the cycle reserves. Third, the redundancy
mechanism recovers inside the deadline the application actually uses. MRP's
200 ms budget is an RT budget; it is not an IRT deadline. A single gate that
compares any recovery time against the MRP budget will pass a ring that cannot
carry an isochronous cycle.
:::

### Learning Objectives

By the end of this chapter you will be able to:

1. Encode and decode a PROFINET RT frame, including the Frame ID, IO data,
   IOPS, IOCS, cycle counter, DataStatus, and TransferStatus.
2. Compute the PDU size, the padded L2 size, the wire time, and the slot time
   for a frame at 10, 100, or 1000 Mbit/s, and explain why a 44-byte PDU still
   occupies 64 bytes on the wire.
3. Pack a device table into a reproducible frame schedule, compute the
   packing factor and the bandwidth saved, and reject a schedule that does not
   fit the cycle.
4. Derive the green window of an IRT cycle from the cycle, red, and yellow
   durations, and find the exact boundary at which one more frame is admitted.
5. Encode and decode DCP name and Identify-All records, validate a station name
   against the label rules, and reject a malformed block before it corrupts the
   frame.
6. Compute the MRP failover time, compare it with an RT budget and an IRT
   cycle, and decide when the correct mechanism is MRPD rather than MRP.

### The Problem

The erector's network is a forty-node ring with two managed switches and twelve
drives. The controller is the MRP manager; one of its ports is blocked in the
healthy ring, so the topology is a line for data and a ring for supervision. The
cyclic traffic is RT_CLASS_3, the isochronous class. The controller reserves
300 µs of each 1 ms cycle as the red phase for the twelve IRT frames, leaves
20 µs of yellow guard before the next sync edge, and exposes the remaining
680 µs to RT, DCP, and ordinary TCP/IP traffic. The twelve drives carry 32 bytes
and two submodules; eight fit in the first frame and four in the second, so the
schedule needs 42.24 µs, or 4.2% of the cycle. Bandwidth was never the problem.

The problem was the meaning of "recovered". MRP is a ring supervision protocol:
the manager sends test frames around the ring, and when they stop arriving it
opens the blocked port so that traffic can reach the far side by the other
direction. The detection time is bounded by the test interval; the
reconfiguration adds the switch's own recovery time; the ring traversal adds a
small delay per node. With a 100 ms test interval, 10 ms of reconfiguration, and
forty nodes at 5 µs, the worst case is 110.2 ms. That is comfortably below the
200 ms MRP budget, and the manager's diagnostic is correct: the ring recovered.

The IRT application has a different deadline. Its cycle is 1 ms, its
synchronization is distributed by PTCP, and its schedule assumes that every
frame arrives inside the red phase of the cycle in which it was sent. A
recovery that takes 110 cycles cannot preserve that assumption. The first lost
PTCP update makes the drive's local clock drift; the controller's IRT watchdog
expires after a few cycles; the Application Relation is aborted and re-
established as RT. The line keeps running, which is why nobody noticed at first,
but RT has no red phase and no isochronous guarantee. The cam synchronization
that depends on a 1 ms data instant now depends on a priority queue.

This is the failure mode the chapter is built around: two budgets, one check.
The MRP gate asks "is 110 ms below 200 ms?" and answers yes. The IRT gate should
ask "is 110 ms below 1 ms?" and answer no. The controller had no such gate. The
same mistake appears in smaller forms: a frame budget that forgets the 64-byte
floor underprices short frames, a packing table reordered after the AR moves
every offset, and a DCP parser that treats the block length as payload length
walks two bytes into the next block.

### The Solution

The solution is to make the three gates explicit and independent. The frame
gate validates identity and layout. The schedule gate validates time. The
redundancy gate validates the recovery mechanism against the deadline of the
traffic class, not against a generic protocol budget.

The frame gate starts with the EtherType: `0x8892`, or the frame is not ours
even on the right port. The next two bytes are the Frame ID, and the Frame ID
alone selects the consumer. There is no port number, slot number, or length
field in the cyclic frame. The IO length and the submodule count come from the
Application Relation, so the decoder takes a `ProfinetRtLayout` and rejects a
frame whose size does not match it. A decoder that guessed the layout from the
length would accept another device's frame.

The schedule gate packs devices in configuration order. A frame holds at most
256 IO bytes and 32 submodules. The packer keeps a device in the current frame
while both capacities allow it, closes the frame when the next device does not
fit, and records the result. Configuration order is part of the contract: the
AR assigns each device an offset, and reordering changes it. The packer reports
frame count, largest frame population, total IO bytes, required time, and
saving; that time is compared with the reserved window, not the whole cycle.

The redundancy gate compares the recovery time with the application's deadline.
For RT, a 200 ms recovery is acceptable when the watchdog is one second. For
IRT, MRP is the wrong mechanism at every legal setting. The minimum MRP test
interval is 10 ms, the reconfiguration adds about 10 ms, and the ring adds its
node delay, so the floor is above 20 ms. A 1 ms IRT cycle cannot wait 20 ms.
IRT uses MRPD, Media Redundancy for Planned Duplication: the source sends every
frame in both directions around the ring, the receiver accepts the first copy,
and a single cable fault removes one copy without any reconfiguration. The
data-path recovery is zero; supervision still runs, but it no longer gates the
cycle.

DCP sits before all three gates. Discovery and Configuration Protocol assigns a
station name and an IP address before an AR exists. A DCP frame is EtherType
`0x8892`, Frame ID `0xFEFE`, a service, a service type, a transaction ID,
blocks, and an End block. The name block is the identity the controller binds
the AR to. A name is lowercase dot-separated labels; a label is 1 to 63
characters, cannot start or end with a hyphen, and the whole name is at most 240
octets. The block length includes its own two bytes, so a parser that forgets
them loses two bytes per block.

The verified model implements the frame, the packer, the cycle arithmetic, the
DCP record, and the MRP client in one header. `ProfinetRtFrame` owns the wire
fields and the IO arrays. `FramePacking` owns the fixed device table and the
sequential walk. `ProfinetCycle` owns the red, green, and yellow arithmetic.
`DcpRecord` and `DcpFrame` own the block and frame codecs. `MrpClient` owns the
ring state machine and the failover formula. Every capacity is fixed; there is
no heap or exception.

### Theoretical Foundations

#### One EtherType, two kinds of determinism

PROFINET IO is not carried over IP. The cyclic frame is an Ethernet II frame
with EtherType `0x8892`, a VLAN tag, and a 16-bit Frame ID. The tag uses the
802.1Q TPID `0x8100`, priority 6, and VID 0, so ordinary switches can prioritize
the frame without belonging to a VLAN. The destination MAC is a multicast
address derived from the Frame ID; the source MAC is the device port. The FCS is
the ordinary Ethernet CRC. After the Frame ID comes the IO data, the provider
status bytes, the consumer status bytes, the cycle counter, the data status, and
the transfer status.

The absence of IP is the point. An RT frame needs no IP stack, UDP checksum, or
socket—only a Frame ID the receiver can demultiplex before parsing anything
else. The Frame ID ranges are assigned by the
standard: RT_CLASS_1 uses `0x8000`–`0xBFFF`, RT_CLASS_2 uses
`0xC000`–`0xFBFF`, and RT_CLASS_3 uses `0x0100`–`0x0FFF`. DCP uses `0xFEFE`;
alarms use `0xFC01` and `0xFE01`; PTCP uses `0xFF00`–`0xFF03`. A frame whose ID
falls outside these ranges is not a cyclic PROFINET frame, and a receiver must
not guess.

#### RT is prioritized; IRT is scheduled

RT_CLASS_1 relies on the 802.1Q priority and on switch forwarding. There is no
global schedule and no reserved band. A 1 ms cycle is common, but jitter is tens
or hundreds of microseconds because a high-priority frame waits for an
in-progress lower-priority frame and for the switch queue. RT suits conveyors
and pumps; it is not enough for coordinated motion, where several drives must
sample and actuate at the same instant.

IRT adds the schedule. A sync master distributes a common time with PTCP; every
device divides time into cycles measured from the same edge. Each cycle has a
red phase reserved for RT_CLASS_3 frames, an orange phase for RT, a green phase
for open traffic, and a yellow guard before the next edge. The standard's orange
and green phases share the same arithmetic—both are "not red"—so this chapter
calls their union the green window. The red phase is provisioned, not
arbitrated. An IRT frame that misses its red slot is not queued for the next
cycle; it is late, and the application knows it.

The distinction matters for redundancy: RT tolerates a recovery in the hundreds
of milliseconds because its watchdog is much longer; IRT cannot tolerate any
reconfiguration inside the cycle. MRP changes port state and interrupts the
scheduled path. MRPD duplicates frames in both directions, so one fault removes
a copy rather than the path; the cost is bandwidth and a planned topology.

#### DCP is identity, not process data

DCP runs before the Application Relation. The controller broadcasts Identify,
for all stations or one name, and each device replies with its name, IP address,
device ID, and role. A Set request writes the name or the IP address. The
service codes are Get `0x03`, Set `0x04`, Identify `0x05`, and Hello `0x06`;
the service type is Request `0x00`, Response Success `0x01`, or Response
Unsupported `0x02`. The transaction ID matches a response to its request.

A block is option, suboption, a 16-bit length, and data. The length counts
itself, so a 12-byte name has length 14 and occupies 16 bytes. Blocks are padded
to an even boundary; End is `00 00 00 00`; Identify-All is `FF FF 00 00`. A
frame is the ten-byte header, the blocks, and the End block. The model's
256-byte block area gives a 270-byte maximum frame.

#### MRP and MRPD are different contracts

MRP is defined by IEC 62439-2. One device is the ring manager; the others are
clients. In a healthy ring the manager blocks one port, so the ring is a tree
for data and a loop for test frames. The manager sends a test frame out of one
port; if it does not return on the other, the ring is open, and the manager
unblocks the port. The recovery time is the test interval plus the switch's
reconfiguration time plus the traversal delay of the ring. The standard budgets
200 ms for up to 50 nodes; that is a property of MRP, not of the application.

MRPD is the PROFINET mechanism for IRT redundancy. The sender duplicates each
frame, the copies travel in opposite directions, and the receiver consumes the
first and discards the second. A single fault removes one copy; the other
arrives with no port-state change. MRPD requires a planned ring. The design rule
is therefore: MRP for RT, MRPD for IRT, and a configuration check that refuses
to start an IRT AR on an MRP-only ring.

### Mathematical Derivation

#### Octet, frame, and slot time

At link rate \(R\) Mbit/s, one bit takes \(1/R\) microseconds and one octet
takes eight times that:

$$
t_{\mathrm{oct}} = \frac{8}{R}\ \mu\mathrm{s}
= \frac{8000}{R}\ \mathrm{ns}.
$$

The PDU length is the fixed eight bytes plus the IO bytes plus two status bytes
per submodule. The L2 length adds twenty bytes of Ethernet overhead and is
floored at the 64-byte minimum. The slot length adds the eight-byte preamble and
SFD and the twelve-byte inter-frame gap:

$$
L_{\mathrm{pdu}} = 8 + L_{\mathrm{io}} + 2S,
$$

$$
L_{\mathrm{l2}} = \max\left(64,\;20 + L_{\mathrm{pdu}}\right),
$$

$$
L_{\mathrm{slot}} = 8 + L_{\mathrm{l2}} + 12,
\qquad
t_{\mathrm{slot}} = L_{\mathrm{slot}}\,t_{\mathrm{oct}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(R\) | link rate | Mbit/s |
| \(t_{\mathrm{oct}}\) | time to serialize one octet | ns |
| \(L_{\mathrm{io}}\) | IO data bytes in the frame | byte |
| \(S\) | submodules in the frame | dimensionless |
| \(L_{\mathrm{pdu}}\) | PROFINET PDU length | byte |
| \(L_{\mathrm{l2}}\) | L2 length from destination MAC through FCS | byte |
| \(L_{\mathrm{slot}}\) | wire slot including preamble and IFG | byte |
| \(t_{\mathrm{slot}}\) | slot time | ns |

For \(R = 100\), \(t_{\mathrm{oct}} = 80\) ns. A frame with 32 IO bytes and two
submodules has \(L_{\mathrm{pdu}} = 8 + 32 + 4 = 44\) bytes. The raw L2 length is
\(20 + 44 = 64\), exactly the minimum, so \(L_{\mathrm{l2}} = 64\) and
\(L_{\mathrm{slot}} = 8 + 64 + 12 = 84\) octets. The wire time without the gap is
\(72 \times 80 = 5{,}760\) ns; the slot time is \(84 \times 80 = 6{,}720\) ns.
A shorter PDU does not shrink below the floor: four IO bytes and one submodule
give \(L_{\mathrm{pdu}} = 14\), raw L2 \(34\), padded L2 \(64\), and the same
6,720 ns slot.

#### Packing and the green window

Let frame \(f\) contain IO bytes \(L_{\mathrm{io},f}\) and \(S_f\) submodules.
The required time is the sum of its slot times, and the saving is measured
against one frame per device:

$$
R_{\mathrm{req}} = \sum_{f=1}^{F} t_{\mathrm{slot}}(L_{\mathrm{io},f}, S_f),
\qquad
s = \left\lfloor \frac{1000\,(U - R_{\mathrm{req}})}{U} \right\rfloor,
$$

where \(U\) is the unpacked time and \(s\) is in permille. The green window is
what remains after the red and yellow reservations, and the number of equal
green frames is the floor of the division:

$$
G = C - R_{\mathrm{red}} - Y,
\qquad
N_g = \left\lfloor \frac{G}{t_{\mathrm{slot}}} \right\rfloor.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(F\) | packed frame count | frame |
| \(R_{\mathrm{req}}\) | packed schedule time | ns |
| \(U\) | unpacked schedule time, one frame per device | ns |
| \(s\) | bandwidth saving | permille |
| \(C\) | cycle time | ns |
| \(R_{\mathrm{red}}\) | red-phase duration | ns |
| \(Y\) | yellow guard duration | ns |
| \(G\) | green window | ns |
| \(N_g\) | green frames admitted | frame |

Ten devices of 32 IO bytes and two submodules pack eight into the first frame
and two into the second. The first frame has \(L_{\mathrm{pdu}} = 296\),
\(L_{\mathrm{l2}} = 316\), and \(L_{\mathrm{slot}} = 336\), so it costs
26,880 ns. The second has \(L_{\mathrm{pdu}} = 80\), \(L_{\mathrm{l2}} = 100\),
and \(L_{\mathrm{slot}} = 120\), so it costs 9,600 ns. The total is 36,480 ns,
the unpacked total is \(10 \times 6{,}720 = 67{,}200\) ns, and the saving is
\(\lfloor 1000 \times 30{,}720 / 67{,}200 \rfloor = 457\) permille. With a
31,250 ns cycle, a 10,000 ns red phase, and a 1,250 ns guard, the green window
is 20,000 ns and admits two 6,720 ns frames.

#### Failover against the application deadline

The MRP failover time is the test interval, the ring traversal, and the
reconfiguration:

$$
T_{\mathrm{fail}} = T_{\mathrm{test}} + N\,t_{\mathrm{node}}
+ T_{\mathrm{recfg}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\mathrm{test}}\) | MRP test interval | µs |
| \(N\) | ring nodes | dimensionless |
| \(t_{\mathrm{node}}\) | per-node traversal delay | µs |
| \(T_{\mathrm{recfg}}\) | switch reconfiguration time | µs |
| \(T_{\mathrm{fail}}\) | worst-case failover | µs |

With \(T_{\mathrm{test}} = 180{,}000\) µs, \(N = 50\), \(t_{\mathrm{node}} = 200\)
µs, and \(T_{\mathrm{recfg}} = 10{,}000\) µs, the failover is exactly 200,000 µs,
which meets the MRP budget. Raising the test interval to 181,000 µs gives
201,000 µs and fails the budget by 1,000 µs. The same arithmetic against a 1 ms
IRT cycle fails at every legal setting: the 10,000 µs minimum test interval plus
the 10,000 µs reconfiguration already exceeds the cycle by a factor of twenty,
before any node delay is counted.

### Pattern Recognition

| Cue in the statement | Mechanism it points at |
|:--|:--|
| Frame ID `0x8001`, EtherType `0x8892` | RT_CLASS_1 cyclic frame; 44-byte PDU for 32 IO bytes and two submodules |
| Frame ID `0x0100`–`0x0FFF` | RT_CLASS_3, the IRT class with a reserved red phase |
| Frame ID `0xFEFE` | DCP discovery or configuration, not process data |
| Every short frame costs 6,720 ns | The 64-byte Ethernet floor, not a larger payload |
| Cycle overrun only after a ring fault | MRP recovery compared with the IRT cycle, not with the 200 ms MRP budget |
| Packed frame count changes after a table reorder | Sequential packing; the AR offsets changed |
| DCP block parser loses two bytes per block | BlockLength includes its own two bytes |
| Station name rejected with a hyphen at the end | A label may not start or end with `-` |
| Negative green window | Red plus yellow already exceeds the cycle |

### Structured Diagrams

The IRT cycle has reserved and shared windows. Red is scheduled; orange and
green are shared; yellow absorbs clock drift before the next sync edge.

```text
 sync edge                                                    sync edge
 |                                                              |
 v                                                              v
 +----------+------------------+---------------------+---------+
 |   red    |     orange       |        green        | yellow  |
 | IRT only |   RT traffic     |  DCP, TCP/IP, RT    | guard   |
 +----------+------------------+---------------------+---------+
 |<---------------------- cycle C ----------------------------->|
 |<-- R_red -->|<------------ G = C - R_red - Y --------->|<--Y-->|
```

An MRP ring is a line plus a blocked port; when test frames fail to return, the
manager opens the port. MRPD avoids the state change by duplicating at the
source.

```text
        +-----------+       +-----------+       +-----------+
        |  switch 1 |-------|  switch 2 |-------|  drive 1  |
        +-----------+       +-----------+       +-----------+
          |     |                                   |
          |     +----------- ring ------------------+
          |                                         |
        +-----------+       +-----------+       +-----------+
        |  manager  |-------|  drive 2  |-------|  drive 3  |
        |  (blocked)|       +-----------+       +-----------+
        +-----------+
             ^
             |  test frame leaves one port and must return on the other
```

The RT PDU for the chapter's 32-byte, two-submodule frame is 44 bytes. The
offsets are byte offsets from the EtherType, not from the destination MAC.

| Offset | Bytes | Field | Value in the example |
|:--|:--|:--|:--|
| 0–1 | 2 | EtherType | `0x8892` |
| 2–3 | 2 | Frame ID | `0x8001` |
| 4–35 | 32 | IO data | application process image |
| 36–37 | 2 | IOPS, one per submodule | `0x80`, `0x80` |
| 38–39 | 2 | IOCS, one per submodule | `0x80`, `0x80` |
| 40–41 | 2 | cycle counter | `0x1234` |
| 42 | 1 | DataStatus | `0xC0` |
| 43 | 1 | TransferStatus | `0x00` |

DataStatus carries frame-level health. The model uses four bits; the rest are
reserved or carry redundancy state.

| Bit | Name | Meaning |
|:--|:--|:--|
| 7 | DataValid | the IO data in this frame is valid |
| 6 | ProviderState | 1 = RUN, 0 = STOP |
| 5 | StationProblemIndicator | the station has a problem |
| 4–2 | reserved | transmit as zero |
| 1 | Redundancy | the frame is a redundant copy |
| 0 | State | 1 = primary, 0 = backup |

A DCP block is four bytes of header followed by data and optional padding. The
BlockLength field counts itself, so the data length is BlockLength minus two.

| Offset | Bytes | Field | Name block | Identify-All | End |
|:--|:--|:--|:--|:--|:--|
| 0 | 1 | Option | `0x02` | `0xFF` | `0x00` |
| 1 | 1 | Suboption | `0x02` | `0xFF` | `0x00` |
| 2–3 | 2 | BlockLength | name length + 2 | `0x0000` | `0x0000` |
| 4.. | N | data | name | none | none |
| — | 0–1 | padding | to even boundary | none | none |

A DCP frame wraps the blocks in a ten-byte header and appends the End block.

| Offset | Bytes | Field |
|:--|:--|:--|
| 0–1 | 2 | EtherType `0x8892` |
| 2–3 | 2 | Frame ID `0xFEFE` |
| 4 | 1 | service |
| 5 | 1 | service type |
| 6–9 | 4 | transaction ID |
| 10.. | N | block sequence |
| 10+N | 4 | End block |

The MRP client has four states. The state machine is deliberately small: the
caller supplies time, so the class stays constexpr and testable on the host.

| State | Meaning | Exit |
|:--|:--|:--|
| closed | ring closed, blocked port does not forward | link loss → open |
| open | ring open, both ports forward, redundancy lost | test frame → test |
| test | ring re-closed, waiting for a test frame | test frame → closed; timeout → fault |
| fault | recovery cannot meet the budget | reset only |

### Implementation — Verified C++20

The header's constants name the EtherType, Frame ID ranges, VLAN tag, PDU
overhead, 64-byte floor, capacities, DCP limits, and MRP budget. Accessors
shift explicitly: the host is little-endian, the wire big-endian.

`ProfinetRtFrame` owns Frame ID, cycle counter, DataStatus, TransferStatus, IO
array, and two status arrays. `encode` writes the fields and returns the PDU
length; `decode` takes a `ProfinetRtLayout`, checks EtherType, Frame ID, and
exact PDU size, then copies. `iops_good` and `iocs_good` are separate because
the directions are independent. `l2_size`, `wire_time_ns`, and `slot_time_ns`
share the packer's helpers, keeping the 64-byte floor in one place.

`FramePacking` owns a fixed device table walked in configuration order. `add`
rejects overflow and a device above the per-frame limit. `pack` keeps a device
while both capacities allow it, closes the frame at the first overflow, and
accumulates slot time. It returns frame count, packing factor, IO bytes,
required time, and permille saving. `unpack` recovers a frame's device slice
from the same walk. `bandwidth_check` returns required nanoseconds.
`ProfinetCycle` derives green from cycle, red, and yellow, so a cycle cannot
silently over-commit.

`DcpRecord` owns one block. `encode` writes option, suboption, and the
self-inclusive length, copies data, and pads to an even boundary. `decode`
rejects a short header, a length below two, a payload above 240 bytes, and a
selector or End block with a nonzero length. `name_record` and `station_name`
validate the station name in both directions. `DcpFrame` owns the header and
block sequence; `add` appends a block, and `decode` walks to End and rejects
trailing bytes.

`MrpClient` owns the configuration and four-state machine. `failover_us` sums
without overflow; `verify_ring` checks configuration, closed state, and MRP
budget. `on_link_loss` and `close_ring` move between open and test; `on_test_frame`
closes the ring; `on_test_timeout` faults when the test frame misses its
interval. The class does not know the application cycle; `admit_redundancy`
compares recovery with that deadline.

`ProfinetRtFrame` is 330 bytes, dominated by the 256-byte IO array and two
32-byte status arrays. `FramePacking<10>` is 48 bytes. `DcpRecord` is 244,
`DcpFrame` 268, `ProfinetName` 242, `MrpClient` 28, and `ProfinetCycle` 12. The
frame codec touches at most 256 + 2\(S\) bytes; the packer copies \(N\) bytes;
the DCP codec touches each block byte once; MRP operations touch fixed state.
There is no heap, exception, RTTI, or virtual dispatch.

The slot arithmetic is one expression: preamble, padded L2 frame, and
inter-frame gap. A faster-than-1-Gbit/s link returns 0 rather than a truncated
octet time, so a zero budget cannot look valid.

```cpp
@@EXCERPT:code/include/eth/ch30_profinet.hpp:184:216@@
```

`encode` lays out IO data first, then one IOPS and one IOCS per submodule, then
the cycle counter and the two status bytes. `decode` takes the layout because
the PDU carries no submodule count; a size differing from the layout is a length
error, not a resynchronization.

```cpp
@@EXCERPT:code/include/eth/ch30_profinet.hpp:288:327@@
```

`pack` flushes when the next device would cross the 256-byte IO or 32-submodule
cap, so the packing factor is discovered, not configured. It returns
`bandwidth_exceeded` before a partial result.

```cpp
@@EXCERPT:code/include/eth/ch30_profinet.hpp:467:536@@
```

Redundancy is admitted only when the ring's recovery time fits the application
cycle; planned duplication is the one case with zero recovery, and a zero cycle
is refused, not treated as infinite slack.

```cpp
@@EXCERPT:code/include/eth/ch30_profinet.hpp:1236:1246@@
```

The timing excerpt pins the exact boundary: a 32-byte, two-submodule frame is
84 slot octets and 6,720 ns at 100 Mbit/s, and a single-device pack fits 6,720
ns but not 6,719 ns.

```cpp
@@EXCERPT:code/tests/test_ch30.cpp:116:138@@
```

Ten devices pack into eight plus two: two frames, 36,480 ns, and a 457 permille
saving. The slice indexes are part of the result, so the caller can address each
packed frame without re-deriving the grouping.

```cpp
@@EXCERPT:code/tests/test_ch30.cpp:140:162@@
```

The MRP gate turns on the last microsecond: 200,000 µs of recovery fits a
200,000 µs cycle and 199,999 µs does not; an IRT ring with 110,200 µs of
failover is refused for a 1,000 µs cycle unless duplication is planned; a zero
cycle is `bad_cycle`.

```cpp
@@EXCERPT:code/tests/test_ch30.cpp:381:393@@
```

### Lab 1 — Guided: Pack a ten-device cycle

This lab builds the smallest schedule that exercises the packing arithmetic.
Use ten devices, each with 32 IO bytes and two submodules, and a 100 Mbit/s
link.

1. Add the ten devices to `FramePacking<10>`. Call `pack(100'000, 100)` and
   confirm `frame_count` is two, `packing_factor` is eight, and
   `total_io_bytes` is 320.
2. Confirm the first frame carries eight devices (336 slot octets, 26,880 ns)
   and the second carries two (120 slot octets, 9,600 ns); the total is
   36,480 ns.
3. Confirm the saving is 457 permille. Recompute it by hand from
   \(1000 \times (67{,}200 - 36{,}480) / 67{,}200\).
4. Call `pack(36'480, 100)`. It must succeed. Call `pack(36'479, 100)` and
   confirm `bandwidth_exceeded`.
5. Change one device to 300 IO bytes and confirm `packing_overflow`. Add an
   eleventh device to a `FramePacking<10>` and confirm the same error.

The checkpoint is two different failures: a device that fits no frame is a
packing overflow; a schedule that fits the frames but not the cycle is a
bandwidth error.

### Lab 2 — Independent: Run a DCP identify and set sequence

A commissioning tool must name a new device `io-device-17` and then read the
name back. Build the exchange with `DcpRecord` and `DcpFrame`.

1. Build the name record with `DcpRecord::name_record("io-device-17", 12)`.
   Confirm the option is `0x02`, the suboption is `0x02`, the payload length is
   12, and the encoded block is 16 bytes.
2. Put the record in an Identify request with transaction ID `0x0000A001`.
   Encode it into a buffer and confirm the frame is 30 bytes: ten header bytes,
   sixteen block bytes, and four End bytes. Check the service byte is `0x05`.
3. Decode the frame, read `station_name()`, and confirm the twelve bytes and the
   first and last characters.
4. Change the service to Set (`0x04`) and repeat. Confirm the decoded service
   and the name survive.
5. Corrupt the block length to one and confirm `dcp_block`. Try the name
   `IO-Device` and confirm `dcp_name`. Try a 240-byte name made of four labels
   and confirm the frame is 258 bytes, below the 270-byte ceiling.

The deliverable is a table of request, service code, transaction ID, block
length, frame length, and result. The two failures must be distinguishable: a
block error is malformed framing, while a name error is a legal block with an
illegal identity.

### Lab 3 — Challenge: Break the MRP/IRT assumption

This lab reproduces the opening failure and adds the gate that catches it. The
ring has 40 nodes, a 5 µs node delay, a 10 ms reconfiguration time, and a
100 ms test interval. The application is an IRT cycle of 1 ms.

1. Compute `failover_us()`. It is 110,200 µs. Confirm `verify_ring()` succeeds,
   because 110,200 is below 200,000.
2. Compute the same number in IRT cycles: 110.2. Explain why a healthy MRP
   report and a broken IRT schedule can both be true.
3. Add a gate that rejects any redundancy mechanism whose `failover_us()` is
   greater than the application cycle in microseconds. It must reject the MRP
   configuration for the IRT AR.
4. Replace the mechanism with MRPD in the model: the data path has no
   reconfiguration, so the recovery term is zero. Show that the IRT gate passes
   even though the supervision test interval is unchanged.
5. Write the test that fails if the gate is removed. The test must assert both
   that the MRP budget passes and that the IRT gate rejects; only the second
   assertion explains the line stop.

The challenge is to resist lowering the MRP test interval: at the 10 ms
minimum, failover is still 20.2 ms, twenty times the IRT cycle. The fix is a
different mechanism, not a tighter timer.

### Common Pitfalls

::: {.pitfall title="Using the MRP budget as the IRT deadline"}
The configuration checks `failover_us() <= 200'000` and passes a ring whose
recovery is 110 ms. The IRT cycle is 1 ms, so the check answers a different
question. The line falls to RT because the AR watchdog expires long before the
ring recovers. Fix: compare recovery with the deadline of the traffic class, and
require MRPD for RT_CLASS_3.
:::

::: {.pitfall title="Forgetting the 64-byte Ethernet floor"}
A 14-byte PDU plus 20 bytes of L2 overhead is 34 bytes; a budget that uses 34
undercounts the slot by 30 bytes, or 2,400 ns at 100 Mbit/s. Short frames are
common in small I/O devices, so the error lands where the schedule has the least
margin. Fix: floor the L2 length at 64 before adding preamble and inter-frame
gap.
:::

::: {.pitfall title="Reordering the packing table after the AR"}
The controller sorts devices by IO size to improve packing after the Application
Relation is established. The frame count falls, but every device's offset moves,
so each drive reads another drive's bytes. Fix: treat the packing table as part
of the AR, compute it before connection, and never reorder it without
renegotiating offsets.
:::

::: {.pitfall title="Reading BlockLength as the payload length"}
A DCP parser subtracts nothing from the block length and copies two bytes too
many, or advances two bytes too far and misreads the next option. The frame
still decodes often enough to look intermittent. Fix: BlockLength includes its
own two bytes, so payload length is BlockLength minus two; reject a length below
two.
:::

### Chapter Summary

PROFINET RT and IRT share Ethernet but not a schedule. RT is an ordinary
Ethernet frame with EtherType `0x8892`, a VLAN priority, and a demultiplexing
Frame ID. IRT adds a red phase for RT_CLASS_3, a PTCP sync edge, and a yellow
guard. The frame layout is not on the wire: the Application Relation supplies IO
length and submodule count, and a decoder that guesses accepts the wrong frame.

The octet time is \(8000/R\) nanoseconds; the PDU is eight fixed bytes plus IO
plus two status bytes per submodule; the L2 length is floored at 64 bytes; the
slot adds 8 preamble and 12 inter-frame-gap bytes. Packing is a sequential walk in configuration order. The green window is
the cycle minus red and yellow; the frame count is the floor of the division.

Redundancy is the gate the opening failure missed. MRP detects an open ring,
unblocks a port, and recovers in up to 200 ms: valid for RT, impossible for IRT.
MRPD duplicates the frame in both directions and removes recovery from the data
path. The rule is simple: MRP for RT, MRPD for IRT, and a check that compares
recovery with the deadline of the traffic class, not a generic protocol budget.

### Exercises

#### Exercise 1 — Twelve-drive green-phase budget

A line has twelve devices, each with 24 IO bytes and two submodules. The link
is 100 Mbit/s, the cycle is 1,000,000 ns, and the yellow guard is 20,000 ns.
The frame capacity is 256 IO bytes and 32 submodules.

1. Pack the devices in configuration order. How many frames, and how many
   devices in each?
2. Compute the PDU, L2, slot length, and slot time for each frame, and the
   total required time.
3. If the red phase equals the required time, compute the green window.
4. How many 6,720 ns green frames fit in that window?
5. Compute the minimum cycle with the red phase and the guard, then repeat the
   red-phase time at 1 Gbit/s.

#### Exercise 2 — Decode a captured RT PDU

A capture begins `88 92 80 01`, followed by 32 IO bytes `00` through `1F`, then
`80 80 80 80 12 34 C0 00`.

1. Which frame class is this, and why?
2. Compute the PDU size, the raw L2 size, the padded L2 size, and the slot
   length.
3. Compute the wire time and the slot time at 100 Mbit/s.
4. Decode DataStatus, IOPS, and IOCS. Which submodules are usable?
5. The Application Relation declares 28 IO bytes and two submodules. What does
   `decode` return, and why is that the correct answer rather than a guess?

#### Exercise 3 — Packing order and the AR contract

Four devices are configured in this order: 200, 150, 106, and 56 IO bytes, each
with one submodule. The frame capacity is 256 IO bytes and 32 submodules.

1. Run the sequential packer. Show each frame, its IO bytes, and its slot time.
2. Show a reordering that uses fewer frames, and compute its total slot time.
3. Explain why the controller may not apply that reordering silently after the
   AR is established.
4. Design a `frame_of(index)` accessor for `FramePacking` that returns the frame
   index without storing a second table, and write the `CHECK` that proves the
   first device is in frame zero and the last is in frame two.
5. State the lower bound on the frame count and explain why sequential
   packing is not guaranteed to reach it.

#### Exercise 4 — The MRP/IRT mismatch

A ring has 40 nodes, a 5 µs node delay, a 10 ms reconfiguration time, and a
100 ms test interval. The MRP budget is 200 ms; the IRT cycle is 1 ms.

1. Compute the failover time and the margin against the MRP budget.
2. Express the failover in IRT cycles.
3. Repeat with the minimum legal test interval of 10 ms. Can any legal MRP
   configuration protect a 1 ms IRT cycle?
4. Explain the sequence that makes the drives drop to RT after the cable fault.
5. Design the configuration gate that would have refused the IRT AR on this
   ring, and state what it must compare.

#### Exercise 5 — DCP Identify-All burst

Forty devices answer an Identify-All request. Each response is a 30-byte DCP
frame with a 12-byte station name. The link is 100 Mbit/s.

1. Compute the L2 length, slot length, and slot time of one response.
2. Compute the burst time for all forty responses.
3. The cycle is 1 ms, the red phase is 500,000 ns, and the guard is 20,000 ns.
   Does the burst fit the green window? What is the margin?
4. Repeat with a 240-byte name in every response. Compute the frame length, the
   slot time, and the burst time, and decide whether it fits.
5. State the design rule for discovery traffic and explain why DCP must stay out
   of the red phase.

### Connections

This chapter is the third station of Volume VI. Chapter 28 built the Ethernet
MAC, PHY, and PTP pipeline that carries the frame and gives the network a common
instant; Chapter 29 put the mapping in every EtherCAT slave and counted service
with a working counter. PROFINET takes the other route: the Frame ID selects the
consumer, the Application Relation owns the layout, and the schedule reserves a
red phase instead of relying on a priority queue. Chapter 31 binds producers and
consumers with CIP connections and CIP Sync, and Chapter 32 generalises the
scheduled network with TSN and OPC UA PubSub.

The backward links matter. Chapter 11 derived CAN bit timing and error
detection; the octet-time arithmetic here is the same serialization argument at
a different rate. Chapter 7 explained the scheduler and watchdog; the MRP
failure is a watchdog mismatch between layers. Appendix A holds the Cortex-M
register view, Appendix B the STM32 FDCAN map, and Appendix C the worked
solutions. Read Chapter 28 if the PHY and timestamp pipeline is new, and
Chapter 31 next to see how a second protocol separates the connection from the
wire.