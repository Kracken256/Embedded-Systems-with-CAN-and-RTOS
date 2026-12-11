## CANopen, CiA 301

::: {.chaptermeta}
Chapter 16 of 37 · Volume III · test_ch16
:::

At 07:12 on a February morning, the hydraulic power unit on the Line 4 plant
segment stopped tracking its pressure setpoint. TPDO1 arrived on 0x1C1 with
DLC 4, every 20 ms and on time, and the heartbeat on 0x741 reported
operational. A service laptop's SDO read of the same object tracked the bench gauge under
load. The node was alive, the bus was healthy, and the four bytes the control
loop consumed were the wrong four bytes. The commissioning script had started the node first and written the
PDO mapping afterwards. By CiA 301 a mapping may change only while the node is
pre-operational; the transition to operational is the commit point at which
the node validates the mapping and installs it. The writes after that commit
were not the mapping the producer used. The line was not losing data; it was
reading a device that had never been configured.

::: {.patterncard title="Core invariant"}
CANopen models a device as an object dictionary; PDOs and SDOs are just communication views onto that dictionary.
:::

### Learning Objectives

By the end of this chapter you will be able to:

1. Reconstruct a device from its object dictionary — index, sub-index, bit
   length, access, default — and implement 0x1000, 0x1001, 0x1017, and 0x1018.
2. Derive the pre-defined connection set from a node ID and show why the
   default COB-IDs of NMT, SYNC, EMCY, four TPDOs, four RPDOs, both SDO
   directions, and heartbeat collide with nothing.
3. Validate a PDO mapping in pre-operational state: existence, declared
   length, transfer-direction access, duplicates, entry count, and the 64-bit
   classic-CAN budget.
4. Implement the NMT state machine as a total function of four states and five
   commands, including boot-up, reset, and 20 pairs.
5. Compute the heartbeat window from 0x1017 and the consumer factor, and decide
   timeout with wrap-safe 32-bit arithmetic.
6. Trace an SDO exchange through command specifiers, segment toggles, and CiA
   301 abort codes, and compute its frame count and time.

### The Problem

The commissioning script did what looked natural: power up, observe boot-up,
start the node, then write the application mapping to 0x1A00 with SDO
downloads — entry count, then one entry per object. Every write was
acknowledged, and the application updated the pressure object every
millisecond. TPDO1 carried the error register and a status word; the PLC
scaled the status word as pressure and reported zero.

The mechanism is a rule about *when* configuration is legal. CiA 301 divides
a node's runtime into four states. In pre-operational the node may be
configured: SDO works, PDOs are silent, and 0x1600 and 0x1A00 are writable.
The transition to operational is the commit point: the node checks that every
mapped object exists, that the declared length equals the object's length,
that it is readable for a TPDO or writable for an RPDO, and that the payload
fits the frame. It then freezes the mapping. From that instant a mapping write
is outside the contract, and a conformant node may ignore it until the next
pre-operational entry. The unit on Line 4 accepted the writes into its
dictionary, kept producing with its reset mapping, and never told anyone. The
frame was present, timely, and wrong — the one failure mode no link-level
check can see.

The failure is invisible at every other layer. COB-ID, DLC, and period were
correct; heartbeat was operational; SDO reads returned live data. Only the
committed mapping disagreed with the script, and the mapping is not carried in
the frame. A worse variant applies the late write immediately: it works during
commissioning and reverts on the next power cycle, because the mapping has a
reset default.

The root cause is a missing transaction, not a feature. The script treated
"write the mapping" and "start the node" as independent operations ordered in
time. The standard makes them one operation with a commit point, and a correct
stack exposes it so a mis-ordered tool cannot produce a silently wrong frame.

### The Solution

The invariant is one sentence: a CANopen device is an object dictionary, and
PDOs and SDOs are communication views onto it. Every value lives at an (index,
sub-index) with a declared bit length and access right.
A PDO is the process-data view: the producer packs mapped objects into a frame
with no protocol overhead, and the consumer unpacks them. An SDO is the
configuration view: a client/server exchange that reads or writes any object,
expedited up to four bytes and segmented beyond. NMT decides which views are
active and when the mapping may change.

The chapter makes the transaction executable in four classes, each with one
testable invariant:

- `ObjectDictionary` is a sorted, fixed-capacity table. `build()` rejects too
  many objects, invalid descriptors, and out-of-order entries; every access is
  one binary search; a write that does not fit the declared bit length returns
  `value_out_of_range` instead of truncating.
- `NmtController` makes the transition function pure and total. `decode()`
  turns NMT bytes into a command; `apply()` refuses commands in initialising
  state; resets re-enter pre-operational and owe a boot-up message. Producer
  and consumer own the heartbeat period and a bounded, wrap-safe watch table.
- `PdoServer::configure()` accepts a mapping only in pre-operational state,
  after every entry exists, matches its object's length, is accessible in the
  transfer direction, is not duplicated, and fits 64 bits. Afterwards
  `transmit()` and `receive()` fail only for state, enable, inhibit time, or
  frame length.
- `SdoServer` serves expedited and segmented transfers, tracks the segment
  toggle, and answers every protocol failure with the CiA 301 abort code that
  names it.

The script becomes four steps: build the dictionary, configure the PDOs while
pre-operational, treat the `configure()` results as the validation record, then
start the node. A script that stops at the first `wrong_state` has prevented
the silent frame. The rest of the chapter derives the arithmetic, draws the
layouts, and pins each with a host test.

### Theoretical Foundations — The Device Model

#### The object dictionary is the model

An object dictionary entry is a bounded, typed view of one value: a 16-bit
index, an 8-bit sub-index, a bit length from 1 to 64, an access right, and the
value. CiA 301 organizes the index space: 0x1000 to 0x1FFF is the
communication profile area, 0x2000 to 0x5FFF is manufacturer-specific, and
0x6000 to 0x9FFF is reserved for standard device profiles. The chapter's
dictionary carries the four mandatory objects — 0x1000 device type, a
read-only 32-bit 0x00020192 whose low half names the profile; 0x1001 error
register, 8 bits; 0x1017 heartbeat time, 16 bits of milliseconds; 0x1018
identity — plus application objects 0x2100–0x2104. Two are deliberately
narrow, 4 and 12 bits, so the packer cannot copy bytes; one is 64 bits,
reachable only by segmented SDO.

Access is read-only, write-only, read-write, or constant; constant is readable
and never writable, which is how identity data is published. The dictionary
enforces both directions: reading a write-only object returns
`read_not_allowed`, and writing a constant returns `write_not_allowed`.
Defaults come from the descriptor's initial-data bytes; `build()` copies them,
so nothing points into application memory.

#### The pre-defined connection set

COB-IDs are computed, not discovered. Node IDs run from 1 to 127; 0 is the
broadcast address of NMT. The identifiers are assigned by function and node
ID:

| Function | COB-ID | Function | COB-ID |
|:--|:--|:--|:--|
| NMT | 0x000 | SDO server to client | 0x580 + node |
| SYNC | 0x080 | SDO client to server | 0x600 + node |
| EMCY | 0x080 + node | Heartbeat | 0x700 + node |
| TPDO 1 to 4 | 0x180 + 0x100·(n−1) + node | RPDO 1 to 4 | 0x200 + 0x100·(n−1) + node |

Each function starts at a distinct multiple of 0x100, so the ranges are
disjoint by construction. The set is a default, not a law: a node may remap a
PDO's COB-ID through its communication parameter object, and this chapter
honors a nonzero COB-ID. It guarantees that a node with a dictionary and a
node ID can join a network without discovery.

#### PDOs carry process data

A process data object is the shortest possible frame for a value: no command
byte, no index, no length field. That economy is bought with configuration.
Each PDO has a communication parameter object — 0x1800 for TPDO1, 0x1400 for
RPDO1 — holding COB-ID, transmission type, and inhibit time, and a mapping
object — 0x1A00 for TPDO1, 0x1600 for RPDO1 — listing the mapped objects in
order. Transmission types 1 through 240 are synchronous cyclic, due every n-th
SYNC; type 0 is synchronous acyclic, decided per SYNC; 254 and 255 are
event-driven on change or timer; 241 through 253 are reserved and refused.
Inhibit time is the minimum spacing between transmissions; CiA 301 encodes it
in 100 µs units, this chapter in milliseconds.

Because the mapping is configuration, it must not change while the producer
runs: re-reading it every frame would revalidate eight entries and let the
layout change mid-stream. Committing it at the transition precomputes offsets
once.

#### SDOs carry configuration

A service data object is a client/server protocol built for reliability, not
throughput. The client writes to 0x600 + node; the server answers on
0x580 + node. Both are eight-byte classic frames starting with a command byte
whose top three bits are the client command specifier and, in a response, the
server command specifier. Values up to four bytes travel expedited in the
initiate frame. Longer values travel segmented: the initiate announces the
length, then each segment carries seven bytes with a toggle bit that
alternates every frame. A lost frame therefore desynchronises the transfer
immediately instead of shifting every later byte by seven; the server aborts
with 0x05030000 and forgets it.

Failures the server detects become abort frames carrying a CiA 301 code:
0x05040001 unknown command specifier, 0x06010001 read of a write-only object,
0x06010002 write of a read-only object, 0x06020000 missing object, 0x06070012
and 0x06070013 declared length above or below the object's length, and
0x06090030 value outside range. A node runs at most one segmented upload and
one segmented download at a time, so the server state is which transfer is in
progress, bytes expected and received, and the toggle. An abort from either
side resets it; otherwise the next initiate is answered from a transfer the
client already forgot.

#### NMT, heartbeat, and EMCY

Network management is four states and five commands. A node powers up in
initialising, finishes its checks, and enters pre-operational owing a boot-up
message. The commands are start (0x01), stop (0x02), enter pre-operational
(0x80), reset node (0x81), and reset communication (0x82), broadcast on
COB-ID 0x000 with a node byte where 0 addresses every node. Only
pre-operational accepts configuration: operational runs the process image,
stopped runs only NMT and heartbeat, and initialising refuses everything until
the application says it is ready.

Two liveness mechanisms ride on 0x700 + node. Heartbeat, object 0x1017, is a
one-byte message sent every period; the consumer knows the period and factor
and times the node out when none arrives within period times factor. Node
guarding is older: a remote frame requests an RTR response with a state byte
and toggle bit, and the consumer treats the toggle as evidence that the
firmware, not just the transceiver, runs. Both carry the same
state byte: 0x00 boot-up, 0x04 stopped, 0x05 operational, 0x7F
pre-operational. EMCY, on 0x080 + node, is an eight-byte emergency frame with
an error code, the error register, and manufacturer bytes, sent once on entry
to an error and cleared by an error code of zero.

### Mathematical Derivation

#### The mapping-length inequality

Let the mapping contain \(m\) entries, entry \(i\) naming an object with
declared bit length \(b_i\). The producer packs values in mapping order,
bit-contiguously, low bits first:

$$
B = \sum_{i=1}^{m} b_i \le 64,
\qquad
\text{DLC} = \left\lceil \frac{B}{8} \right\rceil.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(B\) | total mapped payload length | bit |
| \(m\) | number of mapping entries, \(m \le 8\) | count |
| \(b_i\) | declared bit length of entry \(i\) | bit |
| \(\text{DLC}\) | classic CAN data length code, 0 to 8 | byte |

The boundary is 64 bits because a classic frame carries at most eight data
bytes; the 8-entry cap on \(m\) bounds the validation loop. The telemetry
mapping \(0x2103{:}01\) (4 bits), \(0x2103{:}02\) (12 bits), and
\(0x2100{:}01\) (16 bits) gives \(B = 32\) and \(\text{DLC} = 4\). Adding
both 32-bit objects from \(0x2102\) gives \(B = 96 > 64\): configuration is
refused with `payload_exceeds_8_bytes`, not truncated.

The bit offset of entry \(i\) is the sum of the lengths before it:

$$
s_i = \sum_{j=1}^{i-1} b_j,
\qquad
V = \sum_{i=1}^{m} \left( v_i \operatorname{mod} 2^{b_i} \right) 2^{s_i}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(s_i\) | bit offset of entry \(i\) | bit |
| \(v_i\) | value of object \(i\) | bit |
| \(V\) | packed payload as an integer | bit |
| \(b_i\) | declared bit length of entry \(i\) | bit |

The frame's byte \(k\) is bits \(8k\) through \(8k+7\) of \(V\), least
significant byte first. For the telemetry mapping with \(v_1 = 0xA\), \(v_2 =
0xBCD\), \(v_3 = 0x1234\), the offsets are 0, 4, and 16, and
\(V = 0x1234BCD\!A\) travels as 0xDA, 0xBC, 0x34, 0x12. A packer that treats
the 4-bit and 12-bit objects as bytes produces five bytes where four were
promised, every field after the first misaligned. The declared length, not
the storage size, is the packing unit.

#### The pre-defined connection set as arithmetic

For node \(n\) and PDO number \(k \in \{1,2,3,4\}\), the default identifiers
are affine:

$$
\text{TPDO}_k(n) = 0x180 + 0x100\,(k-1) + n,
\qquad
\text{RPDO}_k(n) = 0x200 + 0x100\,(k-1) + n.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(n\) | node ID, 1 to 127 | 1 |
| \(k\) | PDO number, 1 to 4 | count |
| \(\text{TPDO}_k\) | transmit PDO identifier | 1 |
| \(\text{RPDO}_k\) | receive PDO identifier | 1 |

The remaining functions are \(\text{SDO}_{\text{tx}} = 0x580 + n\),
\(\text{SDO}_{\text{rx}} = 0x600 + n\), heartbeat \(= 0x700 + n\), and EMCY
\(= 0x080 + n\). For node 0x41 the set is TPDO1 = 0x1C1, TPDO2 = 0x2C1,
RPDO1 = 0x241, SDO transmit = 0x5C1, SDO receive = 0x641, heartbeat = 0x741,
and EMCY = 0x0C1. All identifiers are distinct for a fixed node, and the
ranges stay disjoint when any two nodes differ because the low seven bits
identify the node. Zero is not a node; it is the broadcast address of NMT.

#### The heartbeat window

The producer transmits every \(T_p\) milliseconds, where \(T_p\) is object
0x1017. The consumer was configured with a factor \(f \ge 1\). The monitoring
window is

$$
W = T_p\,f,
\qquad
\text{timed out} \iff \Delta > W,
\qquad
\Delta = (t_{\text{now}} - t_{\text{last}}) \operatorname{mod} 2^{32}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_p\) | producer heartbeat time, 0x1017 | ms |
| \(f\) | consumer timeout factor | 1 |
| \(W\) | monitoring window | ms |
| \(\Delta\) | elapsed time since the last heartbeat | ms |
| \(t\) | free-running millisecond counter | ms |

The factor is headroom for one lost frame: with \(f = 3\) a single heartbeat
may be missed without a timeout, a loss being cheaper than a spurious bus-off
of the logical connection. The comparison is strict: at exactly
\(\Delta = W\) the node is alive, and only \(\Delta > W\) is a timeout. The
subtraction is modular so the counter may wrap; a signed difference breaks
once every 49.7 days at millisecond resolution. The test drives that case: a
heartbeat observed at 0xFFFFFFF0 and polled at 0x00000020 is 48 ms old,
inside a 60 ms window, while at 0x0000002D it is timed out.

#### SDO transfer size and time

A segmented transfer has one initiate request and response, then one request
and response per seven-byte segment. For a payload of \(L\) bytes the frame
count is

$$
N_f(L) =
\begin{cases}
2, & L \le 4, \\
2 + 2\left\lceil \dfrac{L}{7} \right\rceil, & L > 4.
\end{cases}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L\) | payload length in bytes | byte |
| \(N_f\) | number of CAN frames end to end | count |
| 7 | segment data capacity | byte |
| 4 | expedited capacity | byte |

The chapter's 64-bit calibration object has \(L = 8\) and \(N_f =
2 + 2\lceil 8/7 \rceil = 6\); a 512-bit object, beyond this dictionary's
64-bit cap but legal for the profile, has \(L = 64\) and \(N_f = 22\). The
time follows from the frame count and the bus:

$$
t_{\text{transfer}} = N_f(L)\,t_{\text{frame}},
\qquad
t_{\text{frame}} \approx \frac{47 + 8L}{f_{\text{bit}}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{\text{transfer}}\) | end-to-end SDO time | s |
| \(t_{\text{frame}}\) | one frame on the wire | s |
| \(f_{\text{bit}}\) | bit rate | bit/s |
| \(L\) | payload length | byte |

A classic frame with eight data bytes is 111 bits of fixed overhead and data,
about 0.44 ms at 250 kbit/s, with stuffing adding at most about 19 bits. An
eight-byte segmented transfer is therefore about 2.7 ms and a 64-byte
transfer about 9.8 ms. The throughput is the point: eight bytes in 2.7 ms is
about 3 kB/s, 64 bytes in 9.8 ms about 6.5 kB/s. SDO is a configuration
channel. A node that needs a value every millisecond maps it into a PDO, pays
the mapping cost once pre-operational, and sends four bytes with no protocol
overhead.

#### The object lookup bound

A sorted table of \(N\) entries supports lookup in

$$
T(N) = \left\lceil \log_2 (N+1) \right\rceil
$$

probes. Each probe halves the candidate interval, which after \(k\) probes
holds at most \(\lceil N/2^{k} \rceil\) entries. The dictionary caps \(N\) at
64, so no lookup costs more than \(\lceil \log_2 65 \rceil = 7\) probes:

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(N\) | number of dictionary entries, \(N \le 64\) | count |
| \(T(N)\) | worst-case probes | count |
| 7 | probes for the full 64-entry table | count |

The bound is why the dictionary is sorted: a linear scan costs up to 64
comparisons for the last entry, amplified by every PDO validation, which
probes once per mapping entry.

#### Completeness of the NMT transition function

Let \(S\) be the four states and \(C\) the five commands. A transition
function \(\delta : S \times C \to S\) is total when defined for every pair.
The implementation is total by construction; the number of pairs is

$$
|S| \times |C| = 4 \times 5 = 20.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(S\) | NMT states: initialising, pre-operational, operational, stopped | count |
| \(C\) | NMT commands: start, stop, pre-operational, reset node, reset communication | count |
| \(\delta\) | transition function | 1 |

The closed form the implementation realizes is

$$
\delta(s, c) =
\begin{cases}
s, & s = \text{initialising}, \\
\text{pre-operational}, & c \in \{\text{reset node}, \text{reset communication}\}, \\
\text{operational}, & c = \text{start}, \\
\text{stopped}, & c = \text{stop}, \\
\text{pre-operational}, & c = \text{pre-operational}.
\end{cases}
$$

Two remarks. First, both reset commands re-enter pre-operational and owe a
boot-up message; reset communication additionally restores 0x1017 and
disables heartbeat production until reconfigured. Second, start, stop, and
pre-operational from initialising are the identity: a node that has not
finished its self-test cannot be commanded into a running state, which the
API surfaces as `not_ready`. The function is pure, depending on nothing but
the pair, which lets a host test enumerate all 20 outcomes without a bus.

### Pattern Recognition

| Cue in the failure report | Mechanism to inspect | Check that separates it |
|:--|:--|:--|
| PDO arrives on time, payload wrong | Committed mapping differs from the written mapping | Read 0x1A00 entries and compare them with the frame bytes; re-enter pre-operational and rewrite |
| PDO never arrives, heartbeat operational | PDO disabled or not configured for this state | `configured()` and `PdoConfig::enabled`, then the transmission type |
| PDO rate is wrong but content is right | Transmission type versus SYNC counter, or inhibit time | `sync_due(type, counter)` and the elapsed time against `inhibit_ms` |
| Heartbeat declared timed out, node visibly alive | Window is period times factor; boundary and wrap arithmetic | Compare elapsed against \(T_p f\), then poll across a counter wrap |
| SDO write aborts 0x06010002 | Object is read-only or constant | `describe()` access flags |
| SDO write aborts 0x06070012 or 0x06070013 | Declared length differs from the object | Object byte length versus the \(n\) field |
| Segmented transfer aborts 0x05030000 | Toggle desynchronised by a lost frame | Toggle sequence across the segment requests |
| Values scramble across object boundaries | Mapping declared length differs from the object, or byte order | Repack from declared lengths and compare little-endian bytes |
| NMT command has no effect | Node byte mismatch or wrong COB-ID | Byte 1 of the 0x000 frame and the node ID |

### Structured Diagrams & Frame Layouts

The state machine is the commit point; every arrow into operational freezes a
mapping, and every arrow into pre-operational reopens configuration:

```text
   initialising
        |  finish_initialisation(); boot-up message owed
        v
   pre-operational <--------- 0x80 enter_pre_operational ----------+
        |                                                          |
        | 0x01 start_remote_node                                   |
        v                                                          |
   operational ------------ 0x02 stop_remote_node -----------> stopped
        |                                                        |
        +-- 0x81 reset_node / 0x82 reset_communication -----------+
             (return to pre-operational; boot-up message owed)
```

Transitions not drawn are self-transitions the total function still defines:
stop on a stopped node leaves it stopped; pre-operational on a pre-operational
node leaves it as it was. While initialising, every command is refused with
`not_ready` and the state is unchanged.

The NMT frame is two bytes and the heartbeat frame is one:

| Frame | COB-ID | DLC | Byte 0 | Byte 1 |
|:--|:--|:--|:--|:--|
| NMT command | 0x000 | 2 | command: 0x01 start, 0x02 stop, 0x80 pre-op, 0x81 reset node, 0x82 reset comm | node ID, 0 = all |
| Heartbeat | 0x700 + node | 1 | 0x00 boot-up, 0x04 stopped, 0x05 operational, 0x7F pre-operational | — |

The dictionary is the source of truth, and the two views read and write it
under the state gate:

```text
                    +-------------------------------------------+
                    |            object dictionary              |
                    |  0x1000:00  device type        RO  32 bit |
                    |  0x1001:00  error register     RO   8 bit |
                    |  0x1017:00  heartbeat time     RW  16 bit |
                    |  0x2100:01  cylinder pressure  RW  16 bit |
                    |  0x2103:01  valve nibble       RW   4 bit |
                    |  0x2104:00  calibration block  RW  64 bit |
                    +-------------------------------------------+
                         ^            ^                  ^
      RPDO writes -------+            |                  +----- SDO reads and writes
      TPDO reads  -------------------+                        (expedited and segmented)
                                     |
                              NMT state gate:
                              configuration in pre-operational,
                              process data in operational
```

A TPDO payload is a little-endian bit stream assembled from declared lengths.
The worked telemetry frame, mapped as 4 + 12 + 16 bits, is:

```text
  TPDO1, COB-ID 0x180 + 0x41 = 0x1C1, DLC 4

  bits 31 ... 16        bits 15 ... 4        bits 3 ... 0
  +----------------+---------------------+---------------+
  |  0x2100:01     |      0x2103:02      |   0x2103:01   |
  |  0x1234        |      0xBCD          |   0xA         |
  +----------------+---------------------+---------------+
        byte 3 byte 2      byte 1 byte 0
          0x12 0x34         0xBC 0xDA
```

The packed integer is 0x1234BCDA read from bit 31 down to bit 0, or 0xDA
0xBC 0x34 0x12 on the wire, least significant byte first.

Each mapping entry is a 32-bit value with the profile's fixed fields:

| Bits | Field | Width | Meaning |
|:--|:--|--:|:--|
| 31:16 | Index | 16 | object dictionary index |
| 15:8 | Sub-index | 8 | object sub-index |
| 7:0 | Length | 8 | mapped length in bits, 1 to 64 |

The entry is itself an SDO value, so it travels little-endian as length,
sub-index, index low, index high. Writing the fields in another order is the
classic way to reference a plausible but nonexistent object. The 4 + 12 + 16
example encodes as 0x00000004 followed by 0x00100003, 0x00100000, and
0x00000210; every field of every entry is validated before the mapping is
accepted.

An SDO frame is eight bytes with a command byte whose fields decide the
protocol state. The layouts the chapter's server produces and consumes are:

| Command byte | Bits | Field | Meaning |
|:--|:--|:--|:--|
| Expedited upload response | 7:5 | scs = 2 | initiate upload response |
| 0x43 / 0x4B / 0x4F | 4 | reserved | 0 |
| | 3:2 | n | unused bytes in bytes 4 to 7 |
| | 1 | e = 1 | expedited |
| | 0 | s = 1 | size indicated |
| Expedited download request | 7:5 | ccs = 1 | initiate download request |
| 0x23 / 0x2B / 0x2F | 3:2 | n | unused bytes in bytes 4 to 7 |
| | 1 | e = 1 | expedited |
| | 0 | s = 1 | size indicated |
| Segmented upload response | 7:5 | scs = 0 | upload segment response |
| 0x00 / 0x1D | 4 | t | toggle, alternates each segment |
| | 3:1 | n | unused bytes in the last segment |
| | 0 | c = 1 | last segment |
| Segmented download request | 7:5 | ccs = 0 | download segment request |
| 0x00 / 0x1D | 4 | t | toggle, alternates each segment |
| | 3:1 | n | unused bytes in the last segment |
| | 0 | c = 1 | last segment |
| Abort | 7:5 | scs = 4 | transfer aborted |
| 0x80 | 4:0 | — | zero |

An expedited transfer of a 16-bit object is requested with 0x2B and answered
with 0x4B; a 32-bit object uses 0x23 and 0x43; a download acknowledgement is
0x60; and a segmented upload of an eight-byte object is initiated with 0x41
and answered by 0x00 then 0x1D as the toggle alternates. The abort frame
carries index and sub-index in bytes 1 to 3 and the abort code in bytes 4 to
7, so a trace names both failure and cause.

### Implementation — Verified C++20

The stack is four classes with no dynamic storage, no exceptions, no RTTI,
and no virtual dispatch. `ObjectDictionary::build` takes a span of `OdEntry`
descriptors, validates strict (index, sub-index) order, copies each initial
value into a `std::array<u64, 64>`, and returns
`Expected<ObjectDictionary, OdError>`. `read` and `write` are binary searches;
`write` compares against `fitted_mask(bit_length)`, so a 4-bit object rejects
0x10 with `value_out_of_range` while a 64-bit object accepts any `u64`.
`Descriptor` reports readability and writability, so the PDO and SDO layers
never re-derive access rules.

`NmtController` holds a node ID, a state, a boot-up flag, a heartbeat period,
and a four-slot watch table. `transition` is a `static constexpr` function of
`(NmtState, NmtCommand)` alone — the total function above — and `apply` adds
the address check, the initialising refusal, and the reset side-effects.
`take_heartbeat` builds the one-byte frame and clears both the boot-up flag
and the elapsed counter. `watch`, `observe`, `observe_frame`, and `poll` form
the consumer; `poll` subtracts unsigned, so the millisecond counter may wrap,
and compares with period times factor only after the node has been seen.

`PdoServer` owns four TPDO and four RPDO slots. `configure` is the only entry
point that changes a mapping; it enforces pre-operational state, then walks
the entries once, checking existence, length equality, direction-compatible
access, and duplication.
`transmit` packs values by declared lengths, least significant byte first,
and gates on state, enable, and inhibit time; `receive` selects an RPDO by
COB-ID, requires the DLC to match the mapped payload, and writes unpacked
fields through the dictionary. `sync_due` turns type and SYNC counter into a
pure verdict.

`SdoServer` is a small machine over `(phase, expected, received, toggle)`.
`serve` checks COB-ID and length, dispatches on the command specifier, and
answers every failure with the abort frame for that cause. Expedited payloads
up to four bytes travel in the initiate frame; longer payloads are buffered
and moved seven bytes at a time. A client abort clears the phase and produces
`send = false`, so the server neither answers an abort with an abort nor
leaves a transfer behind.

The host test is the executable form of the invariants. It builds the
16-object dictionary and proves that unknown objects, wrong sub-indices, reads
of write-only objects, writes of constants, and over-wide values fail with
their named errors, while a 65-entry table and an unsorted table are refused
at build time. It drives NMT through the 20 state/command pairs, the boot-up
message, the heartbeat boundary at one window, and a poll across the 32-bit
wrap. It configures the telemetry TPDO while pre-operational, proves that the
same call in operational returns `wrong_state`, packs 0xA, 0xBCD, and 0x1234
into 0xDA 0xBC 0x34 0x12 on 0x1C1, and shows inhibit time gating two
transmissions. It runs SDO expedited reads
and writes, a segmented upload of the 64-bit object, a segmented download with
toggles, and every abort path, including `frames_for(8) = 6` and
`frames_for(64) = 22`. Each check fails if its gate is removed.

The dictionary build validates strict order and a 64-entry ceiling before an
object exists.

```cpp
@@EXCERPT:code/include/proto/ch16_canopen_stack.hpp:85:105@@
```

`read` and `write` share one binary search; `write` checks
`fitted_mask(bit_length)`.

```cpp
@@EXCERPT:code/include/proto/ch16_canopen_stack.hpp:123:149@@
```

`find_slot` returns the insertion point; `hit` turns it into a match.

```cpp
@@EXCERPT:code/include/proto/ch16_canopen_stack.hpp:170:195@@
```

`configure` enforces pre-operational state and checks the payload budget before
the entry walk.

```cpp
@@EXCERPT:code/include/proto/ch16_canopen_stack.hpp:543:597@@
```

`serve` dispatches on the command specifier; expedited payloads travel in the
initiate frame.

```cpp
@@EXCERPT:code/include/proto/ch16_canopen_stack.hpp:820:852@@
```

The test excerpt pins the telemetry TPDO packing and the inhibit gate.

```cpp
@@EXCERPT:code/tests/test_ch16.cpp:484:520@@
```

**Footprint.** The dictionary dominates: 64 descriptors of 6 bytes (384),
64 values of 8 bytes (512), and a count — about 900 bytes of SRAM with no
per-access allocation. The PDO server holds eight slots of about 54 bytes each,
roughly 430 bytes. The NMT controller is under 100 bytes with four watch
entries, and the SDO state plus its eight-byte buffer is under 64 bytes. An
optimized Cortex-M4 build is well under 4 KiB of `.text`.

**Cost.** Dictionary access performs at most
\(\lceil \log_2(N+1) \rceil \le 7\) probes, each one comparison. PDO
configuration compares at most \(m(m-1)/2 = 28\) pairs for \(m \le 8\); packing
and unpacking touch \(m\) entries. SDO `serve` copies at most seven bytes per
segment. NMT commands touch fixed state, and `poll` is bounded by four watched
nodes. No operation depends on the number of objects on the bus.

**MISRA C++:2023 rationale.** Every narrowing conversion is an explicit
`static_cast`; every shift masks its operand or is proven in range by the
declared length. There is no pointer arithmetic beyond span indexing, no
`reinterpret_cast` or `const_cast`, no dynamic allocation, exception, RTTI, or
virtual dispatch. Semantic constants — 64 objects, 8 entries, 4 PDOs, 7 segment
bytes, the COB-ID bases, and abort codes — are named at their boundary. All
fallible operations return `Expected`, so an ignored configuration result is a
`[[nodiscard]]` warning rather than an unconfigured node.

### Lab 1 — Guided: Build an object dictionary

Start from the descriptor table in the test and rebuild it by hand: 16 entries
sorted by index and sub-index, with bit length, access, and initial value —
device type 0x00020192, heartbeat period 1000 ms, identity count 3, and the
application objects. Call `ObjectDictionary::build` and walk the failure
modes: `bit_length` zero gives `invalid_descriptor`; a swapped pair gives
`unordered_entries`; a 65th entry gives `too_many_objects`; reading 0x1000:1
gives `unknown_object`.

Finish by proving the length rule: write 0x0A into the 4-bit 0x2103:01 and
read it back; write 0x10 and confirm `value_out_of_range`; write 0xFF into
0x2100:01 and read 0xFF. Record each rejected write's error and why the bit
length, not the storage type, raises it.

### Lab 2 — Independent: Configure a PDO mapping

Configure TPDO1 with the telemetry mapping — 0x2103:01 at 4 bits, 0x2103:02 at
12 bits, 0x2100:01 at 16 bits — while pre-operational. Assert the stored
COB-ID is 0x1C1, write 0xA, 0xBCD, and 0x1234, and confirm the frame 0xDA 0xBC
0x34 0x12 with DLC 4.

Then break the mapping on purpose, one entry at a time, and record the
`configure` error: a missing object, an 8-bit declared length for the 16-bit
pressure object, the write-only object in a TPDO, the read-only device type in
an RPDO, a duplicate, and a fifth entry past 64 bits. Reconfigure TPDO2 with a
50 ms inhibit time and show that the second transmission inside the window is
refused with `inhibit_active` while `tick(50)` releases it. Finally, prove the
commit rule: `configure` with state `operational` returns `wrong_state`, and
with `stopped` it returns it again. For each error, name the inequality or
lookup it enforces.

### Lab 3 — Challenge: Run NMT state transitions

Build a two-node scene: the power unit (0x41) as producer and a monitor as
consumer. Script `finish_initialisation`, start, stop, pre-operational, reset
node, and reset communication, recording after each step the state, whether
boot-up is owed, the heartbeat byte, and whether configuration is accepted.
Confirm reset communication disables heartbeat production and that boot-up
0x00 precedes the next state byte on 0x741.

Then attack the timing. Configure the producer for \(T_p = 20\) ms and the
consumer for \(f = 3\), and sweep polls at 19, 59, 60, 61, and 100 ms after a
heartbeat; exactly 60 ms must read alive. Drive the producer across a 32-bit
counter wrap and confirm correct elapsed time. Finally, start a segmented
download of the 64-bit object, inject a wrong toggle on the second segment,
and capture the abort frame: the code must be 0x05030000 and the next initiate
must succeed, proving the abort cleared the transfer state. The deliverable is
a commissioning table: one row per step, expected state, expected frame, and
the test that pins it.

### Common Pitfalls

::: {.pitfall title="Mapping written after the commit point"}
This is the Line 4 failure. Mapping changes are legal only in pre-operational
state; a write in operational is outside the contract, and a conformant node
may ignore it until the next transition or power cycle. The producer transmits
its reset mapping, the frame looks healthy, and the process data is silently
wrong. Configure in pre-operational, treat `wrong_state` as a commissioning
failure, and re-enter pre-operational before any mapping change.
:::

::: {.pitfall title="Declared length that differs from the object"}
A mapping entry carries its own bit length, and the packer shifts by it while
the validator compares it with the object. Declaring 16 bits for an 8-bit
object shifts every later field by eight bits; declaring 8 bits for a 16-bit
object truncates the high byte. A device that accepts the mismatch produces a
frame internally consistent and externally wrong. Validate length equality, as
`PdoServer::configure` does, and read lengths from the dictionary, not the
datasheet.
:::

::: {.pitfall title="The heartbeat window is not the period"}
A consumer that times out at \(T_p\) milliseconds declares a healthy node dead
on the first lost frame; one that forgets the factor is late by the fraction
of a period the standard anticipates. Compute \(W = T_p f\), compare strictly
greater than \(W\), and measure elapsed with unsigned modular subtraction so
the counter can wrap. A signed difference or raw timestamp comparison passes
the bench test and fails after 49.7 days.
:::

::: {.pitfall title="An abort that leaves the transfer behind"}
A segmented transfer is a conversation with a toggle, and both sides must
forget it together. If a client abort does not reset the server's phase, the
next initiate is answered from stale state; if a toggle error does not, every
later segment aborts. One missed reset produces a chain of 0x05030000 aborts
that survives the retry. Reset the phase on every exit from the transfer and
test the initiate that follows an abort.
:::

### Chapter Summary

CANopen turns a device into an object dictionary and lets two views read and
write it. PDOs move process data with no protocol overhead by committing a
mapping once; SDOs move any object reliably. The commit point is the
pre-operational to operational transition, and the Line 4 failure is what
happens when a commissioning script writes the mapping after it: the frame is
timely, the heartbeat operational, the SDO reads live, and the payload
silently wrong. A correct stack makes the transaction explicit — configuration
accepted in one state, validated totally, later access unable to fail for
mapping reasons.

The arithmetic is small and testable. A mapping is valid when declared lengths
sum to at most 64 bits and every entry exists, matches its object, and points
the right way; packing is a little-endian bit stream. The connection set is
affine in node ID and PDO number. The heartbeat window is period times factor,
compared strictly and computed modulo \(2^{32}\). An SDO transfer costs two
frames expedited and \(2 + 2\lceil L/7 \rceil\) segmented — about 3 kB/s at
250 kbit/s — which is why configuration and process data use different
channels. The NMT state machine is a total function over 20 pairs.

The code makes all of it executable. `ObjectDictionary` enforces lengths and
access; `NmtController` proves the transition function and heartbeat
arithmetic; `PdoServer` validates a mapping once and never again; `SdoServer`
turns every failure into a named abort. Together they implement the invariant:
the dictionary is the device, the frames are views.

### Exercises

#### Exercise 1

A TPDO maps, in order, 0x2100:01 (16 bits), 0x2103:01 (4 bits), 0x2103:02
(12 bits), and 0x2102:01 (32 bits). Compute each bit offset, the total length,
and the DLC. Pack 0x1234, 0xA, 0xBCD, and 0xDEADBEEF and write the frame
bytes. Add 0x2102:02 (32 bits) as a fifth entry: which validation fails first,
and with which `PdoError`?

#### Exercise 2

For each of the four NMT states, list the outcome of all five commands —
0x01, 0x02, 0x80, 0x81, 0x82 — as (next state, boot-up owed, configuration
accepted). Trace node 0x41 through `finish_initialisation`, 0x80, 0x02, 0x01,
and 0x82, recording state and heartbeat byte at each step. A consumer watches
with 0x1017 = 1000 ms and factor 3: compute the window, then decide the status
when the last heartbeat was seen at 0xFFFFFF00 and the poll reads 0x00000100,
and when it reads 0x00000D00.

#### Exercise 3

For node 0x2A, compute every pre-defined COB-ID: both SDO directions, all four
TPDOs and RPDOs, EMCY, heartbeat, NMT, and SYNC. Then judge three mappings
against this chapter's dictionary, naming the exact error: (a) 0x2101:01 into
TPDO1, (b) 0x1000:00 with declared length 16 into TPDO1, (c) 0x2104:00 with
declared length 64 into TPDO1. For each acceptable mapping, state the DLC and
the state in which configuration must be called.

#### Exercise 4

An SDO client uploads the 64-bit 0x2104:00, then downloads the same length.
Write command byte, index, sub-index, and data bytes of the initiate request
and the first two response or request frames of each transfer. Compute
`frames_for(8)` and `frames_for(64)` and each wall-clock time at 250 kbit/s,
0.44 ms per frame. State the abort code a wrong toggle on the second segment
produces, and the code when the download declares one byte too few.

#### Exercise 5

A test configures TPDO1 with the telemetry mapping while pre-operational,
starts the node, then reconfigures the same PDO with a new COB-ID. It expects
the new COB-ID in the next frame but observes the old one, and a later power
cycle reverts it to 0x1C1. Using the chapter stack, explain both
observations, name the `PdoError` the reconfiguration should produce, and
write the corrected sequence. Add the two checks that would have caught the
reversion: one asserting `configure` fails in operational state, and one
asserting the stored configuration survives a reset node command while the
pre-operational mapping is what the producer transmits.

### Connections

Chapter 11 derived the 250 kbit/s timing that carries every frame here.
Chapter 12's message-RAM layout is where the PDO frames come from on an
FDCAN-class controller, and the filter map makes the pre-defined connection
set reachable without host intervention. Chapter 13's gatekeeper reappears as
the reason heartbeat and node guarding exist: the logical connection must be
declared dead, because the controller may recover the bus on its own. Chapter 15's J1939 stack solves the same process-data
problem with a different address claim and parameter-group model, the
comparison to keep in mind when a multi-vendor network mixes the two. Chapter
17 builds an ISO-TP bootloader whose segmented transfer resembles this
chapter's SDO from a distance and differs in every detail that matters: flow
control, sequence numbering, and the absence of an object dictionary.

Appendix B holds the FDCAN register map that executes these frames; this
chapter holds the dictionary, the state machine, and the two views that make a
device a node.