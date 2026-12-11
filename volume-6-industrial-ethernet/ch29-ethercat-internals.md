## EtherCAT, Internals

::: {.chaptermeta}
Chapter 29 of 37 · Volume VI · test_ch29
:::

At 02:14 the tube-filling line stopped sealing cartons: the capping solenoid
fired at the wrong station and the fill head retracted early, yet the master
showed no alarm. Every diagnostic page was green, and the line had run correctly
for eighteen months. The only change was a firmware update to the second servo
drive.

The update rewrote the drive's FMMU table and moved the fill-valve entry's
physical start by four bytes. The master's logical write still covered the same
window, the slave still copied and echoed the intersecting bytes, and the
counter still rose by the expected amount. The bytes landed four bytes late, on
the capping solenoid's coil. The failure was not a lost frame but a map that no
longer agreed with the engineering description, and the counter cannot see a
map.

::: {.designcard title="The EtherCAT frame invariant"}
A cyclic datagram is served correctly only when five conditions hold: the
0x88A4 frame is well formed and its 11-bit length matches the datagrams it
carries; the command direction intersects an enabled FMMU entry; the FMMU
lengths are equal and its logical window does not overlap another entry; the
mapped sync manager is active and points in the command direction; and the
working counter equals the sum the expected slaves should have produced. The
first four make the transfer possible; the fifth proves only that the expected
slaves participated. None proves that the window still maps to the device the
description names, so a production master reads the map back.
:::

### Learning Objectives

By the end of this chapter you will be able to:

1. Decode and encode an EtherCAT datagram, including the 11-bit length, the
   circulating and more flags, the interrupt field, and the trailing working
   counter.
2. Derive the traversal time of a frame through a line of slaves for on-the-fly
   and store-and-forward forwarding, and decide whether a cycle budget has
   margin.
3. Compute an FMMU intersection, prove that two entries overlap, and repair the
   map without changing the process image.
4. Predict the working counter for broadcast, configured, and logical commands,
   and use a mismatch to localize the stage that refused service.
5. Separate a working-counter failure from a mapping failure, reproduce the
   firmware-update failure in a host test, and design the read-back check that
   catches it before the line runs.
6. Explain the distributed-clock drift and propagation terms, and describe how
   SYNC0 and SYNC1 turn a corrected clock into a deterministic data instant.

### The Problem

The cyclic frame carried a logical read-write for the valve commands, a logical
read for the load cell, and a mailbox datagram. Two slaves mapped the valve
read-write, so the expected counter was six; the observed counter was six, and
the master declared the cycle healthy.

The drive's entry originally mapped logical `0x1800`, length eight, to physical
`0x0200` with read-write direction and sync manager 2. After the update the same
window mapped to `0x0204`, still inside process RAM and still covered by SM2.
Every validation passed: the write intersected, the direction matched, the sync
manager was active, and the copy succeeded. The drive echoed the eight bytes from
the shifted address, so the read-back looked plausible. The counter counted
service, not address.

This is the central distinction of EtherCAT internals: a frame can be
delivered, served, counted, and still be wrong. The protocol puts the mapping in
the slave, the schedule in the master, and the proof of participation in a
two-byte counter. The engineering-unit meaning of a byte lives in the ESI file,
the master's configuration, and the FMMU registers, not in the wire. When those
three disagree, the wire remains healthy.

The same distinction appears in smaller failures: a parser that reads the
16-bit length swallows the flags; unequal FMMU lengths copy only part of the
image; a wrong sync-manager direction refuses every write; a propagation sign
error converges to twice the delay. Each produces a plausible counter and needs
a different check.

The requirement is therefore not "make the counter match" but "make the map,
the direction, the clock, and the counter agree with the engineering
description, and prove it".

### The Solution

The solution has two halves. The slave's data path parses the frame, finds the
FMMU entries that intersect the datagram, translates each intersection to a
physical address, checks the sync manager, moves only the intersecting bytes,
and adds the operation's weight to the working counter. The master's verification
path computes the expected counter from the topology, reads the FMMU and
sync-manager configuration back after the transition to SAFEOP, compares it with
the ESI-derived description, and refuses to enter OP if the map is wrong.

The data path is intentionally simple. An EtherCAT slave does not reassemble a
frame. It reads the command and length, decides whether the datagram intersects
one of its eight FMMU entries, and copies the intersecting bytes between the
frame and process RAM while forwarding continues. The copy is a bounded byte
loop, not a queue operation. The frame is never stored, so delay is a property
of the ESC and PHY, not the frame length. A read contributes one to the counter,
a write two, and a read-write three; a slave that only supplies inputs still
contributes one because it served the read.

The verification path catches the firmware-update failure. After writing the
FMMU entries and activating the sync managers, the master reads each entry back
with a configured-address datagram and compares both starts, both lengths,
direction, and sync manager with the ESI-derived values. A mismatch is a
configuration error, not a process-data error, and the slave stays in SAFEOP.
The transition check is the one that matters: it runs before the first output
moves.


### Theoretical Foundations

#### One EtherType, many datagrams

An EtherCAT frame is Ethernet II with EtherType `0x88A4`. Its two-byte header
carries an 11-bit datagram-area length, one reserved bit, and a four-bit type,
normally `0x1`. The length counts from the first datagram header to the last
working counter, not the payload of one datagram.

A frame carries up to sixteen datagrams, each with a ten-byte header, up to
1486 data bytes, and a two-byte counter. The 11-bit length could express 2047
bytes, but the Ethernet MTU limits the area to 1498, because the payload also
holds the two-byte EtherCAT header. A parser that uses the full 16-bit
word, or forgets the counter, walks off the frame.

The datagram header is little-endian. The command byte selects the addressing
mode and operation; the index byte matches replies; the address is
auto-increment position and offset, configured station and offset, a 32-bit
logical address, or nothing for a broadcast. The length word carries the 11-bit
length in bits 0–10, reserved bits in 11–13, the circulating flag in bit 14, and
the more flag in bit 15. The interrupt field follows, then the data, then the
counter.

Auto-increment, configured, broadcast, and logical commands select the four
addressing families; the read, write, or read-write suffix is both operation
and counter weight.

#### On-the-fly processing

A store-and-forward switch receives, checks, queues, then retransmits the whole
frame, so latency includes serialization at both ports. An EtherCAT slave
inspects the datagram header as bytes arrive and forwards before the last byte
is in; the copy engine moves the intersecting bytes in parallel. The frame is
delayed by the forwarding pipeline, not its own length.

A store-and-forward slave adds the whole serialization time per hop; an
on-the-fly slave adds roughly 1 µs. On a ten-slave line that difference is most
of a 100 µs budget, which is why EtherCAT holds a 250 µs cycle with dozens of
slaves.

#### The FMMU is a translation

A fieldbus memory management unit maps a logical window to a physical window.
The logical window is the address the cyclic frame uses; the physical window is
inside process RAM. If the logical window starts at \(L_0\) with length \(N\),
and the physical window starts at \(P_0\), a logical address \(x\) maps to
\(P(x) = P_0 + (x - L_0)\). Addresses outside the window are not served.

Equal lengths make the offset arithmetic valid; a larger logical length would
force the slave to wrap or invent bytes, a larger physical length leaves bytes
unreachable, and both are rejected with `fmmu_mismatch`.

The direction says whether the entry serves reads, writes, or both, and the
sync-manager association says which area owns the bytes. A read that intersects
a write-only entry is not served; a write that intersects a read-only entry is
refused. Two entries must not overlap in logical space, because one address would map
to two physical addresses. The check is on logical windows, and the result is
`fmmu_overlap`.

#### Sync managers and states

A sync manager is a bounded buffer with a direction, address, length, control,
and status. SM0 is mailbox-out, slave to master; SM1 is mailbox-in, master to
slave; SM2 is process-data output, where the master writes commands; SM3 is
process-data input, where the slave writes feedback. The control direction bit
must agree, and the status operational bit marks the channel active.

Activation is separate from configuration. The master writes the address and
length, sets the direction bit, then the activate bit. The slave checks that the
buffer lies inside process RAM, that the length is nonzero, and that the
direction is consistent; a failure leaves the channel inactive in PREOP. INIT
has no mailbox or process data, PREOP has the mailbox, SAFEOP has inputs with
outputs safe, and OP has both. A read in PREOP and a write in SAFEOP return
`sm_inactive`.

#### The working counter counts service

The counter is a 16-bit field at the end of each datagram. Each serving slave
adds one for a read, two for a write, or three for a read-write. The master
computes the expected value from its topology. A broadcast read served by four
slaves ends at four, a logical write served by two at four, a logical
read-write served by two at six; a configured read to one slave ends at one, and
to an absent station at zero.

The counter is a liveness check: it proves the expected slaves recognized the
command and completed the copy, not that the copy landed at the named address. A
shifted FMMU entry still serves and still counts. The counter is necessary
because a silent slave is a failure, and insufficient because a misconfigured
one is also a failure. A read-only input slave counts one because it served the
read; that echo makes the firmware-update failure quiet.

#### Distributed clocks

A distributed clock gives every slave a local copy of network time. One slave
or the master is the reference, which distributes time in frames. Each slave
measures the difference, subtracts the propagation delay to its port, and
adjusts: the phase part moves local time to the reference instant, and the
frequency part changes the rate.

The phase measurement is only as good as the propagation estimate. Subtract
too little and the slave thinks it is ahead and slows down; subtract too much
and it thinks it is behind and speeds up. The sign error is stable, so the loop
converges to twice the delay. Frequency correction is in parts per million: a
100 ppm fast oscillator gains 100 µs per second, or 0.1 µs per 1 ms cycle. A
correction outside the bound is a fault.

SYNC0 marks the start of the process-data cycle; SYNC1 is a second pulse at a
configured phase, used to latch inputs or trigger outputs away from the
boundary. Both come from the corrected clock.

#### CoE and the object dictionary

The CoE mailbox carries service data objects between the master and the slave's
object dictionary: a table of objects with a 16-bit index, an 8-bit subindex, a
size, an access attribute, and a value. Communication objects start at `0x1000`,
manufacturer objects at `0x2000`, and profile objects at `0x6000`; a drive's
mode is `0x6060`, its target position `0x607A`, its receive mapping `0x1C12`.

Expedited access carries up to four bytes inside the SDO header. Complete
access reads or writes all subindices of one object in subindex order; larger
objects are segmented. PDOs do not use the mailbox: they are the bytes the FMMU
maps into the cyclic frame. A CoE read can therefore succeed while the cyclic
map is wrong.

### Mathematical Derivation

#### Derivation 1: serialization and traversal

Let \(R\) be the link rate and \(L\) the Ethernet frame length in bytes,
including preamble, start-frame delimiter, and inter-frame gap. The byte time is

$$
t_{\text{byte}} = \frac{8}{R},
$$

and the frame serialization time is
\(t_{\text{frame}} = L\,t_{\text{byte}} = 8L/R\). A store-and-forward slave
must receive the whole frame before forwarding, so each hop adds one
serialization time:

$$
T_{\text{store}} = t_{\text{frame}} + N_{\text{slave}}\,t_{\text{frame}}
+ T_{\text{master}}.
$$

An on-the-fly slave forwards while the frame arrives, so each hop adds only the
forwarding delay \(t_f\):

$$
T_{\text{fly}} = t_{\text{frame}} + N_{\text{slave}}\,t_f
+ T_{\text{master}}.
$$

The difference decides whether a line fits a cycle:
\(\Delta T = N_{\text{slave}}\,(t_{\text{frame}} - t_f)\).

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(R\) | link rate | bit/s |
| \(L\) | Ethernet frame length including preamble and inter-frame gap | byte |
| \(t_{\text{byte}}\) | time to serialize one byte | s |
| \(t_{\text{frame}}\) | time to serialize the whole frame | s |
| \(N_{\text{slave}}\) | number of slaves in the line | dimensionless |
| \(t_f\) | on-the-fly forwarding delay per slave | s |
| \(T_{\text{master}}\) | master transmit, receive, and scheduling time | s |
| \(T_{\text{store}}\) | traversal with store-and-forward slaves | s |
| \(T_{\text{fly}}\) | traversal with on-the-fly slaves | s |

For a 64-byte datagram at 100 Mbit/s, the Ethernet frame is 96 bytes and the
wire length is \(L = 116\), so \(t_{\text{byte}} = 80\) ns and
\(t_{\text{frame}} = 9.28\) µs. With four slaves at \(t_f = 1.0\) µs and a
3.0 µs master budget, the on-the-fly traversal is 16.28 µs; store-and-forward
is 43.0 µs, because each slave waits 7.68 µs. In a 250 µs cycle with 20 µs of
jitter, the margins are 213.7 µs and 187.0 µs.

#### Derivation 2: FMMU intersection

Let the datagram window be \([A, A + D)\) and an entry map
\([L_0, L_0 + N)\) to \([P_0, P_0 + N)\). The intersection is

$$
b = \max(A, L_0), \qquad e = \min(A + D, L_0 + N).
$$

If \(b \ge e\), the entry does not serve the datagram. Otherwise the copy
count is \(n = e - b\), the payload offset is \(o = b - A\), and the physical
offset is \(p = P_0 + (b - L_0)\). The mapping equation is

$$
P(x) = P_0 + (x - L_0), \qquad L_0 \le x < L_0 + N.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(A\) | datagram logical start address | byte address |
| \(D\) | datagram data length | byte |
| \(L_0\) | FMMU logical start address | byte address |
| \(N\) | FMMU logical and physical length | byte |
| \(P_0\) | FMMU physical start address | byte address |
| \(b, e\) | intersection begin and end | byte address |
| \(n\) | number of intersecting bytes | byte |
| \(o\) | offset of the intersection in the payload | byte |
| \(p\) | offset of the intersection in the physical window | byte |
| \(P(x)\) | physical address of logical address \(x\) | byte address |

With \(A = 0x17FC\), \(D = 8\), \(L_0 = 0x1800\), \(N = 8\), and
\(P_0 = 0x0200\), the intersection is \(b = 0x1800\), \(e = 0x1804\),
\(n = 4\), \(o = 4\), \(p = 0x0200\). Bytes 4 through 7 land at `0x0200`
through `0x0203`; the counter rises by the weight, not by four.

Overlap is the same test on two entries:

$$
\max(L_i, L_j) < \min(L_i + N_i, L_j + N_j).
$$

The implementation rejects the new entry when this is true: there is no
defined priority when two windows own one address.

#### Derivation 3: expected working counter

Let \(S\) be the set of slaves that should serve a datagram and \(w\) the
weight: one for a read, two for a write, three for a read-write. The expected
counter is \(W_{\text{expected}} = w\,|S|\).

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(S\) | set of slaves expected to serve | dimensionless |
| \(|S|\) | number of slaves in that set | dimensionless |
| \(w\) | operation weight: 1 read, 2 write, 3 read-write | dimensionless |
| \(W_{\text{expected}}\) | expected working counter | count |

A broadcast puts every slave in \(S\): a read ends at the slave count, a
write at twice that, a read-write at three times. A configured command puts the
addressed station in \(S\) if present and allowed; a logical command puts in
\(S\) the slaves whose enabled entries intersect and whose sync managers
accept the direction. The sum is over slaves, not windows. A low counter means a
missing intersection, disabled entry, direction mismatch, inactive sync manager,
or forbidden state; an equal counter means the set served, but the map can still
be wrong.

#### Derivation 4: distributed-clock drift

Let \(t_{\text{ref}}\) be the reference time, \(t_{\text{local}}\) the
local timestamp at the same nominal instant, and \(t_{\text{prop}}\) the
propagation delay to the local port. The residual is

$$
\Delta = (t_{\text{local}} - t_{\text{ref}}) - t_{\text{prop}}.
$$

Over one cycle \(T_{\text{cycle}}\), the fractional frequency error in parts
per million is \(\varepsilon = \Delta \times 10^6 / T_{\text{cycle}}\),
and the correction is \(c = -\varepsilon\). Without correction, the phase
error after \(k\) cycles is
\(\Delta_k = \varepsilon \times 10^{-6} \times k\,T_{\text{cycle}}\).

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{\text{ref}}\) | reference time at the nominal instant | ns |
| \(t_{\text{local}}\) | local timestamp at the nominal instant | ns |
| \(t_{\text{prop}}\) | propagation delay from reference to local port | ns |
| \(\Delta\) | residual phase error after propagation | ns |
| \(T_{\text{cycle}}\) | cycle duration | ns |
| \(\varepsilon\) | fractional frequency error | ppm |
| \(c\) | frequency correction | ppm |
| \(k\) | number of cycles | dimensionless |
| \(\Delta_k\) | accumulated phase error after \(k\) cycles | ns |

For a 1 ms cycle, 400 ns of propagation, and a local timestamp 1.2 µs ahead, the
residual is 800 ns and the error is 800 ppm; the correction is −800 ppm. Without
it, one second accumulates 800 µs. At 1.6 µs ahead the error is 1200 ppm and the
implementation returns `dc_drift`. Propagation is
\(t_{\text{prop}} = N_{\text{slave}} t_f + t_{\text{cable}}\), about 5 ns
per metre of copper; a 100 m cable adds 0.5 µs, comparable to one forwarding
delay. If SYNC1 sits at phase \(\phi\), the SYNC0-to-SYNC1 interval is
\(\phi\) and the next SYNC0 follows one cycle later.

#### Derivation 5: mailbox transfer time

Let \(B\) be the mailbox size, \(H\) the mailbox and SDO header bytes, and
\(D\) the object data bytes. The transaction count and earliest completion time
are

$$
m = \left\lceil \frac{H + D}{B} \right\rceil,
\qquad T_{\text{mailbox}} = m\,T_{\text{cycle}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(B\) | mailbox size | byte |
| \(H\) | mailbox and SDO header size | byte |
| \(D\) | object data size | byte |
| \(m\) | number of mailbox transactions | dimensionless |
| \(T_{\text{cycle}}\) | cycle duration | ns |
| \(T_{\text{mailbox}}\) | earliest mailbox completion time | ns |

An expedited object has \(D \le 4\) and normally needs one transaction. A
complete PDO mapping with one count byte and four 16-bit entries has \(D = 9\).
With a 64-byte mailbox and 12-byte header, \(H + D = 21\), so \(m = 1\); a
128-byte firmware block needs \(m = 3\). The handshake, not the frame counter,
marks completion.

### Pattern Recognition

| Cue in the symptom | Mechanism to inspect |
|:--|:--|
| Counter matches, but the wrong actuator moves | FMMU physical start or length is shifted; the counter proves service, not the map |
| Counter is lower than expected on one datagram | One slave skipped: disabled FMMU, direction mismatch, inactive sync manager, wrong state, or no intersection |
| Counter is zero for a configured read | Station address absent, or offset outside the sync manager |
| A read-only input slave still increments the counter | Read weight is one; the slave served the read by supplying data |
| A write datagram counts twice per slave | Write weight is two; a read-write counts three |
| The length field looks like a huge number | The 11-bit length is read without masking the C and M flags |
| A process-data write is refused in SAFEOP | Outputs are valid only in OP; the state machine is correct |
| The clock offset grows linearly, then jumps | Propagation sign or ppm correction is wrong |
| A CoE read works but the cyclic value is stale | Mailbox and FMMU are independent paths; read back the map |

### Structured Diagrams

The traversal diagram shows a broadcast read through four slaves. Each slave
serves the read, adds one, and forwards the frame. The second line shows a
logical read-write served by slaves 1 and 3 only; each mapped slave adds three,
so the expected counter is six.

```
master  BRD, WC=0
  |
  v
[ESC 1] --+1--> [ESC 2] --+1--> [ESC 3] --+1--> [ESC 4] --+1--> master
          WC=1           WC=2           WC=3           WC=4

master  LRW, WC=0
  |
  v
[ESC 1] --+3--> [ESC 2] --+0--> [ESC 3] --+3--> [ESC 4] --+0--> master
          WC=3           WC=3           WC=6           WC=6
```

The datagram length field is shared with flags, so the table is bit-oriented.
The frame header uses the low eleven bits for the datagram-area length and the
high nibble for the type.

| Bits | Field | Width | Meaning |
|:--|:--|:--|:--|
| 0–10 | Frame length | 11 bit | datagram area in bytes |
| 11 | Reserved | 1 bit | transmitted as zero |
| 12–15 | Type | 4 bit | `0x1` for an EtherCAT command frame |

| Byte offset | Field | Width | Meaning |
|:--|:--|:--|:--|
| 0 | Command | 8 bit | addressing family and operation |
| 1 | Index | 8 bit | request/reply matching |
| 2–5 | Address | 32 bit | auto-increment, station plus offset, logical, or broadcast |
| 6–7 | Length and flags | 16 bit | bits 0–10 length, 11–13 reserved, 14 circulating, 15 more |
| 8–9 | Interrupt | 16 bit | AL event request, zero when unused |
| 10 to 10 + D − 1 | Data | D byte | datagram payload |
| 10 + D to 11 + D | Working counter | 16 bit | sum of serving weights |

The model's FMMU record carries the translation and the door it belongs to. The
logical and physical lengths are equal by construction.

| Field | Width | Meaning |
|:--|:--|:--|
| Logical start | 32 bit | first logical address served |
| Logical length | 16 bit | bytes in the logical window |
| Physical start | 32 bit | first process-RAM address |
| Physical length | 16 bit | bytes in the physical window, equal to logical length |
| Direction | 2 bit | read, write, or read-write |
| Sync manager | 2 bit | slot 0 through 3 |
| Enabled | 1 bit | entry participates in the lookup |

The four sync managers are the doors between the mailbox, the process image, and
the master.

| Sync manager | Direction | Purpose | Typical contents |
|:--|:--|:--|:--|
| SM0 | master reads | mailbox out | SDO responses, diagnostics |
| SM1 | master writes | mailbox in | SDO requests, firmware chunks |
| SM2 | master writes | process outputs | valve commands, target positions |
| SM3 | master reads | process inputs | load cells, encoder feedback |

The state machine makes the doors available in order.

```
INIT --configure--> PREOP --start_inputs--> SAFEOP --start_outputs--> OP
  ^                    |                       |                      |
  |                    | stop                  | stop                 | stop
  |                    v                       v                      v
  +------ reset -------+---------------- PREOP <---------------------+
                                             |
                                           fault
                                             |
                                             v
                                           FAULT
```

### Implementation — Verified C++20

The header is organized around the wire: constants name the EtherType, 11-bit
length mask, C and M flags, frame type, datagram overhead, 4 KiB process RAM,
eight FMMU slots, and four sync managers. Little-endian helpers are the only
place where bytes become integers.

`EcatDatagram` owns the ten-byte header fields, a payload array, and the
counter. `validate` rejects an unknown command and a length beyond the Ethernet
limit. `encode` writes every field and returns the byte count. Static `decode`
performs the inverse checks, including reserved length bits, and rejects
truncation with `bad_length`. The frame-length helper checks EtherType, frame
type, 11-bit length, zero length, and available bytes.

`FmmuConfig` owns the logical and physical windows. `map` builds a candidate;
`validate` checks nonzero and equal lengths, the 32-bit logical end, the 4 KiB
physical end, the sync-manager slot, and the direction, then installs it.
`contains`, `contains_range`, `overlaps_range`, `overlaps`, and `physical_of`
are the lookup primitives. `SyncManager` owns address, length, control and
status bytes, direction, and activation; `activate` checks length, process-RAM
bounds, direction, and control bit before setting status.

`EcatSlaveController` owns the fixed tables, process RAM, dictionary, and state
machine. `process` dispatches broadcast, configured, and logical commands.
Broadcast copies at offset zero and adds the weight. Configured checks station
address, state, covering sync manager, and direction before copying. Logical
intersects each enabled entry, translates it, checks its sync manager, copies
the intersecting bytes, and adds one weight if any entry served. Read-write
copies outputs first, then echoes process RAM. `verify_mapping` compares a
read-back entry with the engineering description.

`CoeObjectDict` owns a sorted, fixed-capacity table of sixteen objects; `add`
keeps it ordered and rejects duplicates and overflow. `read` and `write` support
expedited access up to four bytes and complete access for all subindices, with
explicit `coe_index`, `coe_access`, and `bad_length` errors.
`EcatDistributedClock` computes the residual after propagation, the ppm error,
and the negative correction, and rejects zero cycle time or drift beyond
±1000 ppm.

Footprint: `EcatDatagram` is about 1.5 KiB, and `EcatSlaveController` about
5 KiB, including 4 KiB of process RAM. The codec and lookup are bounded loops:
logical at most 8 + \(D\) entries, configured at most 4 + \(D\), CoE at most 16.
There is no heap, exception, RTTI, global state, or virtual dispatch.

The codec writes C and M into the two reserved length bits, copies only the
declared payload, and appends the working counter at the computed offset.
`decode` rejects reserved bits, an unknown command, and a short span.

```cpp
@@EXCERPT:code/include/eth/ch29_ethercat.hpp:260:318@@
```

`process` dispatches on command class and returns this slave's working-counter
increment; the caller sums increments across the ring, so one frame models four
slaves.

```cpp
@@EXCERPT:code/include/eth/ch29_ethercat.hpp:919:942@@
```

`process_logical` intersects the datagram window with every enabled FMMU entry,
refuses disallowed directions, and writes before reading so a read-write returns
the value just committed.

```cpp
@@EXCERPT:code/include/eth/ch29_ethercat.hpp:1122:1180@@
```

The clock residual subtracts propagation before scaling to ppm, and
`correction_ppm` returns negated drift. Zero cycle time or drift beyond
±1000 ppm is refused, not clamped.

```cpp
@@EXCERPT:code/include/eth/ch29_ethercat.hpp:565:601@@
```

The FMMU excerpt is the boundary proof: `0x200F` lies inside a 16-byte window
at `0x2000`, `0x2010` does not, and an overlapping entry is `fmmu_overlap`;
unequal logical and physical lengths are `fmmu_mismatch`.

```cpp
@@EXCERPT:code/tests/test_ch29.cpp:219:252@@
```

A frame starting four bytes before the mapped window moves only the four
intersecting bytes, landing at the start of process RAM. The counter counts
direction, not bytes: a write contributes 2 even when four of eight payload
bytes were copied.

```cpp
@@EXCERPT:code/tests/test_ch29.cpp:254:278@@
```

The clock excerpt fixes the arithmetic: 1,000 ns local advance with 400 ns
propagation is 600 ppm and −600 ppm correction; 3,000 ns is runaway; zero cycle
time is `dc_drift`.

```cpp
@@EXCERPT:code/tests/test_ch29.cpp:423:447@@
```

### Lab 1 — Guided: Encode and count a broadcast read

This lab builds the smallest frame that exercises the header, counter, and
flags.

1. Set `BRD`, index 0, address 0, length 4, and payload `11 22 33 44`, with
   interrupt zero and flags clear. Encode into 32 bytes: `07 00`, four zero
   address bytes, `04 00`, `00 00`, `11 22 33 44`, `00 00`.
2. Set the more flag and encode again. The length word becomes `04 80`, because
   bit 15 is the high bit of the little-endian word. Decode both frames and
   confirm length four and the surviving flag.
3. Build four `EcatSlaveController` objects and call `process` four times on the
   datagram. The contributions and counter must be 1, 2, 3, 4.
4. Check with `ecat_check_working_counter`: expected 4 succeeds, expected 3
   returns `wc_mismatch`.
5. Repeat with `BWR`. Each slave contributes two, so the counter is eight. Read
   physical offset zero from each and confirm `11 22 33 44`.

The checkpoint is the length word. Writing `0x0004` instead of `0x8004` drops
the more flag, and using the full 16-bit value makes the flags part of the
length.

### Lab 2 — Independent: Map a PDO and predict the counter

A three-slave segment has one output and one input PDO. Slave 1 maps the output
at logical `0x1800`, length 8, physical `0x0200`, SM2. Slave 2 maps the input at
logical `0x1C00`, length 8, physical `0x0280`, SM3. Slave 3 maps both. The
master sends a logical write to `0x1800` and a logical read from `0x1C00`.

1. Predict the counters. The write is served by slaves 1 and 3, so
   \(2 \times 2 = 4\); the read by slaves 2 and 3, so \(2 \times 1 = 2\).
2. Configure and activate the sync managers, advance each slave to OP, and
   configure the FMMU entries with the correct directions.
3. Process both datagrams and compare. Disable slave 3's output entry and repeat
   the write; the counter must fall from four to two.
4. Change the write to a read-write without changing the FMMU direction. The
   counter must fall to zero, because a write-only entry refuses a read-write.
   Change the entry to read-write and repeat; the counter becomes six.
5. Write a host test that fails if the overlap check accepts a second window
   starting inside the first. Use `fmmu_overlap`.

The deliverable is a table of command, mapped slaves, weight, expected counter,
and observed counter. When the counter is low, name the FMMU, sync manager, or
state that refused before changing code.

### Lab 3 — Challenge: Reproduce the shifted-map failure

This lab reproduces the opening failure and makes the test catch it. Four slaves
run on the line. Slave 2 owns the fill-valve output at logical `0x1800`, length
8, physical `0x0200`, direction read-write, SM2. The cyclic datagram is a
logical read-write to `0x1800`.

1. Configure the correct map and run the datagram. The counter must be three for
   that slave, or twelve if all four map the window.
2. Change the physical start to `0x0204`, keeping length and sync manager. The
   counter must be unchanged. Read `0x0200` and `0x0204` and show that the
   command now lands four bytes late.
3. Add a `verify_mapping` call comparing the read-back entry with the
   description. It must return `fmmu_mismatch` after the shift and succeed
   before it.
4. Assert that the counter is still correct and the map check is not. The first
   proves the frame was served; the second proves it was served at the wrong
   address.
5. Keep the slave in SAFEOP, leave outputs safe, and report the slot, expected
   and observed physical start, and direction. Retry only after the read-back
   matches.

The challenge is to avoid "fixing" the failure by raising the counter. The
counter is already correct; write the entry, read it back, compare every field,
and only then allow OP.

### Common Pitfalls

::: {.pitfall title="Treating the working counter as a map check"}
A master sees the expected counter and concludes the process image is correct.
The counter only proves the expected slaves served; a shifted FMMU entry,
swapped windows, or wrong physical start still counts. Fix: read the FMMU and
sync-manager registers back, compare them with the ESI description, and keep the
counter separate.
:::

::: {.pitfall title="Reading the length field as a plain integer"}
A parser loads the two-byte length word and uses the whole value as data length.
C and M turn a length of four into `0xC004`, larger than the frame. Fix: mask
with `0x07FF`, reject reserved bits, and keep C and M as separate booleans.
:::

::: {.pitfall title="Letting the logical and physical lengths differ"}
A commissioning tool writes logical length sixteen and physical length eight
because the process image has eight bytes. The slave copies eight and leaves the
upper frame untouched, mixing new and stale data. Fix: reject unequal lengths
with `fmmu_mismatch` and a physical window outside process RAM.
:::

::: {.pitfall title="Subtracting propagation with the wrong sign"}
The slave computes local minus reference plus propagation, so the loop
converges to twice the delay and looks like a constant calibration offset. The
timestamp point is after the delay, so subtract it. Fix: compute local minus
reference minus propagation, bound the ppm, and verify the sign with a known
delay.
:::

### Chapter Summary

EtherCAT moves the mapping into the slave and keeps the frame lean. The frame
is Ethernet II with EtherType `0x88A4`, a two-byte header with an 11-bit length,
and datagrams with a ten-byte header, data, and a two-byte counter. The length
word is shared with the C and M flags, so a parser must mask before counting;
the command selects an addressing family and a read, write, or read-write
operation.

The slave's data path is a bounded translation. An enabled FMMU entry maps a
logical window to an equal-length physical window; the intersection determines
the bytes that move; the associated sync manager must be active and point in the
command direction; the state must allow the operation. The counter sums the
weights of the slaves that served—one for a read, two for a write, three for a
read-write—and is a liveness check, not a correctness check.

The opening failure is the proof: a four-byte shift kept the counter correct
and fired the wrong solenoid. The repair is read-back comparison before OP. The
clock subtracts propagation, computes ppm, applies the negative correction, and
keeps SYNC0 and SYNC1 stable; CoE adds the mailbox, with expedited access for
small objects and complete access for subindices.

### Exercises

#### Exercise 1 — Frame and traversal budget

A four-slave segment runs at 100 Mbit/s with one cyclic 64-byte datagram. The
datagram header is 10 bytes, the counter 2, the Ethernet header 14, the
EtherCAT header 2, the FCS 4, and preamble plus inter-frame gap 20. Each slave
adds 1.0 µs of on-the-fly forwarding delay, and the master adds 3.0 µs.

1. Compute the Ethernet frame length, the byte time, and the wire time.
2. Compute the on-the-fly traversal time and the margin in a 250 µs cycle with
   20 µs of master jitter.
3. Compute the store-and-forward traversal time if each slave waits for the
   whole 96-byte Ethernet frame before forwarding.
4. Compute the expected working counter for a broadcast read and for a logical
   read-write served by two of the four slaves.
5. Explain which term grows with the number of slaves and which with frame size.

#### Exercise 2 — FMMU intersection and overlap repair

FMMU entry 0 maps logical `0x1000`, length 16, to physical `0x0100`, read
direction, SM3. FMMU entry 1 maps logical `0x1008`, length 16, to physical
`0x0200`, write direction, SM2.

1. Show that the logical windows overlap and name the error returned.
2. Move entry 1 to logical `0x1010`, keeping its physical window, and show the
   overlap is gone.
3. A logical read datagram starts at `0x0FFC` with length `0x18` (24 bytes).
   Compute the intersection with each repaired entry: begin, end, byte count,
   frame offset, and physical offset.
4. The command is a read. Does entry 1 serve it? Compute the expected working
   counter if the entries are on different slaves.
5. State the general overlap inequality and explain why the check is on logical
   windows rather than physical windows.

#### Exercise 3 — Working-counter forensics

A six-slave line carries two datagrams in one frame. The first is a logical
write to the output window; slaves 1 and 2 map it with write direction and SM2.
The second is a logical read from the input window; slaves 3, 4, 5, and 6 map it
with read direction and SM3. The master observes counters of 2 and 4.

1. Compute the expected counter for each datagram.
2. Identify the datagram that failed and the number of slaves that did not
   serve it.
3. List the possible causes in the slave that did not serve, in the order you
   would check them.
4. The write counter is now repaired to 4, but the actuator still moves at the
   wrong station. Explain why the counter cannot detect this and what check
   catches it.
5. A read-only slave supplies four bytes of input and increments the counter by
   one. Explain why this is correct.

#### Exercise 4 — Distributed-clock correction

A slave runs a 1 ms cycle. The reference time is 10,000,000 ns, the local
timestamp is 10,001,200 ns, and the propagation delay from the reference to the
slave's port is 400 ns. The implementation accepts a drift within ±1000 ppm.

1. Compute the residual after propagation.
2. Compute the fractional frequency error in ppm and the correction to apply.
3. Compute the accumulated phase error over one second without correction.
4. Repeat for a local timestamp of 10,001,600 ns. Does the implementation accept
   or reject the reading?
5. Explain how SYNC0 and SYNC1 use the corrected clock and why propagation is
   subtracted rather than added.

#### Exercise 5 — CoE access plan

A drive exposes four objects: `0x1000` sub 0, read-only, 4 bytes; `0x6060`
sub 0, read-write, 1 byte; `0x607A` sub 0, read-write, 4 bytes; and `0x1C12`
with sub 0 read-write, 1 byte, and sub 1 through sub 4 read-write, 2 bytes each.
The mailbox is 64 bytes and the mailbox plus SDO header is 12 bytes.

1. Classify each object, and compute the data size of a complete read of
   `0x1C12`.
2. Compute the number of mailbox transactions for the complete read and for a
   128-byte firmware object with the same header.
3. State the result of a read of `0x1000`, the error from a write to `0x1000`,
   and the error from a read of `0x1C13`.
4. Write the subindex order and byte count for a complete write of `0x1C12`.
5. Explain why a successful CoE read of `0x6060` does not prove that the cyclic
   output mapping is correct.

### Connections

This chapter is the middle of Volume VI. Chapter 28 built the Ethernet MAC, PHY,
and PTP pipeline that carries the frame and gives the network a common instant;
this chapter uses it to explain how a slave serves a datagram without
store-and-forward. Chapter 30 turns to PROFINET RT and IRT, where a schedule
reserves a slice of the cycle instead of putting the mapping in every slave.
Chapter 31 binds producers and consumers with CIP connections and CIP Sync, and
Chapter 32 adds the TSN toolkit that generalises scheduled, time-aware
behaviour.

The backward links matter too. Chapter 11 derived CAN bit timing and error
detection; the working counter answers the same question by counting service
rather than checking a CRC. Chapter 17 introduced the CANopen object dictionary;
the CoE dictionary is its industrial-Ethernet descendant. Appendix A holds the
Cortex-M register view, and Appendix C holds the worked solutions. Read
Chapter 28 first if the PHY and timestamp pipeline is new, and Chapter 30 next
to see how another industrial Ethernet protocol spends its determinism
budget.