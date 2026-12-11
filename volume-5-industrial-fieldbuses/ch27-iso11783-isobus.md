## ISO 11783, ISOBUS

::: {.chaptermeta}
Chapter 27 of 37 · Volume V · test_ch27
:::

On 16 March 2022 a self-propelled lime spreader stopped at a headland near
Haldensleben, Saxony-Anhalt, boom still running. The operator selected
`SCHLAG-14`, pressed the soft key for section three, and watched section five
close. The task controller, sending a 3.2 t/ha setpoint every 100 ms, regulated
the gate against a border width. By the emergency stop,
2.4 ha had received between 0.8 and 4.1 t/ha. The CAN analyser showed no error
frames, no bus-off, and no dropped messages; every identifier was well formed
and every checksum correct.

A winter rebuild brought a generator that assigned object IDs from source
order. The interface looked the same in the design tool, and the pool version
label was still `LIME-4`. The terminal held a copy of `LIME-4` from the
previous season and reported it available; the working set accepted the cache
without transferring the new image. Old button `0x0007` sat on the third soft
key; the new firmware read it as "close section three". The task controller
had a second mismatch: DDOP element 7 was "application rate", now "left border
width". The process-data message still carried element 7, a valid DDI, and a
plausible value. The bus did not fail. The namespace did.

::: {.designcard title="Three namespaces, one invariant"}
An ISOBUS working set is valid only when three namespaces agree. The 29-bit
identifier must name one claimed source and one correct destination. Every pool
object must have one stable, unique 16-bit ID, and the upload must end with
whole-pool validation. Every Task Controller element must have one DDOP
definition and one owning source. A frame can be electrically perfect and still
command the wrong actuator.
:::

### Learning Objectives

By the end of this chapter you will be able to:

1. Encode and decode the 29-bit ISO 11783 identifier, derive its PGN under the
   PDU1 and PDU2 rules, and explain why a source address is a claim.
2. Derive the 250 kbit/s bit time, worst-case classical frame occupancy, the
   1,785-byte TP ceiling, and the 117,440,505-byte ETP ceiling.
3. Trace a Virtual Terminal upload through `VT_STATUS`, Get Memory, the count
   and address admission checks, object transfer, and End of Pool, including
   version negotiation and the commit point.
4. Build a Task Controller DDOP with DDI, scale, offset, and
   setpoint/actual/default/step roles, and reject an element two sources try
   to own.
5. Size an ETP session by packet count, window, sequence, and length, and
   compute the largest pool a session count can carry.

### The Problem

#### Haldensleben, 08:40

Both devices were conforming. ISO 11783-6 gives a VT non-volatile pool storage
and a version label, so reconnect is fast after a tractor restart. It is also a
cache with no content hash: the label is the whole contract, so an unchanged
label gives the terminal no reason to re-read the implement's flash.

The rebuild changed three things without changing the label: object IDs came
from source order, so one inserted container shifted every later ID; the
default-mask reference still pointed at `0x0001`, now a different mask; and the
DDOP kept element numbers but changed the DDIs. The trace looked normal:
`VT_STATUS`, a valid Get Memory, a sufficient grant for a stored pool, and End
of Pool with no byte transferred. The terminal answered error zero; both sides
believed the upload had succeeded.

The operator saw a screen that was almost right: most IDs had not moved, so most
soft keys worked. The failure was sparse — one section button, one rate
element, one boom switch — and expensive, because everyone looks for a wiring
fault. Both diagnostics pages said the system was healthy; nothing reported
that an ID now meant something else.

#### Why a byte-exact upload can still be wrong

An object pool is a graph rooted at the working set; masks, containers, buttons,
inputs, and variables are reachable through 16-bit IDs. The VT does not know
what a button means, only which mask contains it and which ID to return on a
press, so the same pool bytes can be valid for one firmware image and wrong for
another.

The Task Controller has a parallel graph. A DDOP names each element by number,
DDI, presentation, and role. The wire message carries the element number, DDI,
and a 32-bit value, but neither an object ID nor a pool version. If the two
sides disagree about element 7, the value is still transmitted, acknowledged,
and plausible. The error appears in the physical world: a gate opens too far, a
sprayer applies the wrong rate.

The failure is therefore not a bus failure. CAN catches bit errors, the
transport lost packets, the upload truncation; none covers a renumbered object
or a reassigned DDOP element. The missing check is a namespace check, and it
must live in firmware and the release process.

### The Solution

The solution has three parts, one per namespace, each a type with stored state.

`IsobusIdentifier` carries priority, EDP, DP, PDU format, PDU specific, and
source address as separate fields. `encode` and `decode` are total over the
29-bit domain, and `make` refuses a PDU1 PGN that smuggles a group extension
into the destination byte. Address claiming is separate: a client without a
valid source cannot begin an upload.

`IsobusVtClient` loads an immutable pool, rejects duplicate or null IDs, bounds
the total, and sorts by ID, so two builds with the same objects produce the
same sequence and fingerprint. The upload is a stored state machine:
`begin_upload` records `VT_STATUS`; Get Memory carries the VT version and byte
count, and the response fixes the negotiated version and grant; the client then
admits the object count and the pool-address window; each transfer must name
the next ID in sorted order; End of Pool is accepted only after every object
arrives and a final uniqueness and size check passes. The response is a
fingerprint of the committed pool.

`TaskController` stores each element's DDI, scale, offset, and four values.
Encoding applies \(p = rs + o\); decoding inverts it with truncation and range
checks. Assignment is a separate ownership table: one element has one source,
reassigning the same source is idempotent, a second source is `ddop_conflict`,
and a source above `0xFD` is `address_claim`. The wire would carry process data
from any source; this is stricter.

`EtpSession` stores the declared length, total packets, next absolute packet,
granted window, packets consumed, and reassembly buffer. CTS never grants more
than the remaining packets or 255, and DPO may narrow a grant but not widen or
move it. Data must carry the next sequence number in the current window;
out-of-order data faults the session rather than overwriting a byte. `finish`
returns the declared length only when the absolute packet reaches the total.

### Theoretical Foundations

#### J1939 is the chassis

ISO 11783 uses the ISO 11898-1 classical CAN frame, the 29-bit identifier, and
the J1939 parameter-group vocabulary. The agricultural parts add a dictionary,
Virtual Terminal, Task Controller, and File Server. The physical layer is a
twisted quad with 120 Ω termination, a breakaway connector, and 250 kbit/s.

J1939 uses the identifier for the parameter group and source, and the first
transport byte for control. A message up to 1,785 bytes fits the standard
transport protocol: 255 packets of seven bytes. Object pools are usually
larger, so ISO 11783 adds ETP, widening the packet number to 24 bits and the
length to 32 bits while keeping seven payload bytes per data frame.

The identifier is also the arbitration key: a lower value wins, so priority 0
is most urgent. Its fields are priority, EDP, DP, PF, PS, and SA. PF below 240
is destination specific (PDU1); at or above 240 it is global (PDU2), so the
same PS byte is a destination in one message and part of the PGN in the next.

Address claiming is a separate protocol on PGN `0xEE00`. A control function
broadcasts a 64-bit NAME and its wanted address; on a collision the lower NAME
wins and the loser claims another or goes silent. The ranges are `0x00`–`0x7F`
function-specific, `0x80`–`0xFD` dynamic, `0xFE` null, and `0xFF` global. A
working set without a claimed address cannot upload: the VT would not know
where to send responses.

#### The Virtual Terminal is an object graph

A Virtual Terminal is a display and input device with a pool of typed objects:
working set, masks, containers, keys, buttons, graphics, variables, and
attributes. Each begins with a three-byte header: one type byte and a 16-bit
little-endian ID. References are IDs, not pointers, so the pool can be stored
and transferred as bytes.

The working set is the root; a data mask becomes visible when a command names
its ID. A soft-key mask is a set of key objects, each with an ID and a parent
ID. On a press the VT sends both IDs, and the working set maps the object ID to
an action. If that map changes, the VT can draw the same pixels and send a valid
activation for the wrong action.

The upload is a transaction. `VT_STATUS` (function `0xFE`, PGN `0xE600`)
announces a VT and its working set. Get Memory (function `0xC0`, PGN `0xE700`)
carries the byte count. The VT answers with version and status bytes: zero
means there may be enough memory, one means there is not and the pool must not
be sent. Objects follow (function `0x11`); End of Pool (function `0x12`)
closes the sequence and the VT answers (function `0x13`) with an error code,
where nonzero means the pool was discarded.

Counting objects and checking the pool address are admission decisions, not
PGNs; they catch a grant too small for the count and a window that wraps the
32-bit address space.

Version negotiation is a minimum:
\(V_{\text{neg}} = \min(V_{\text{VT}}, V_{\text{client}})\). Version zero is
the 2001 limited set, one and two the FDIS and first-edition sets, and later
editions increase it. A version-four client meeting a version-six terminal must
speak four; using an advertised newer feature breaks negotiation in the
dangerous direction.

#### The Task Controller is a second namespace

The Task Controller turns a job into process data. A DDOP describes each
element's number, DDI, value presentation, and up to four values. The DDI
identifies the quantity in ISO 11783-11; the presentation gives the scale and
offset between the wire integer and the engineering value. The four roles —
setpoint, actual, default, step — are slots in the element definition, not
message types or command codes. The command decides whether the sender requests
a value, reports one, or sets one and asks for acknowledgement.

An 8-byte process-data message packs a 4-bit command, a 12-bit element number,
a 16-bit DDI, and a 32-bit signed value: the element number spans the low
nibble of byte 0 and all of byte 1, and DDI and value are little-endian. The
commands used here are Request Value (`0x02`), Value (`0x03`), and Set Value and
Acknowledge (`0x0A`). A section controller sends a setpoint with `0x0A`; the
Task Controller answers with `0x03`; a display requesting the actual value
sends `0x02`. The message has no pool version, ownership field, or timestamp;
those come from the DDOP and the assignment table.

#### ETP is a windowed transport

The standard transport protocol has a 7-bit packet counter and 16-bit length,
capping it at 1,785 bytes. ETP replaces them with a 24-bit packet number and
32-bit byte count, and puts one sequence byte before seven data bytes. The
control messages are Request To Send (`0x14`), Clear To Send (`0x15`), Data
Packet Offset (`0x16`), End Of Message Acknowledge (`0x17`), and Abort (`0xFF`)
in PGN `0xC800`; data frames are PGN `0xC700`.

CTS grants a window: the absolute first packet and the count granted. The
sender may answer with a DPO that narrows the window and confirms the offset;
it may not widen it. Data frames carry sequence numbers starting at one for
each window, regardless of the absolute packet number. When the window is
exhausted the receiver grants another, shorter one, since it never grants more
packets than remain. End Of Message Acknowledge closes the transfer.

ETP is destination specific: its PGNs are PDU1, so PS is a destination. A PDU2
PGN has none and cannot use ETP; a receiver that opens such a session has made
a routing error.

### Mathematical Derivation

#### The 29-bit identifier

The identifier is a packed record, each field shifted into place and combined
with bitwise OR:

$$
I = (P \ll 26) \;\vert\; (E \ll 25) \;\vert\; (D \ll 24)
    \;\vert\; (F \ll 16) \;\vert\; (S \ll 8) \;\vert\; A.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(I\) | 29-bit CAN identifier | bit pattern |
| \(P\) | priority, 0 (highest) to 7 (lowest) | 3-bit field |
| \(E\) | extended data page | 1-bit field |
| \(D\) | data page | 1-bit field |
| \(F\) | PDU format | 8-bit field |
| \(S\) | PDU specific: destination or group extension | 8-bit field |
| \(A\) | source address | 8-bit field |

The PGN is the identifier without the priority, the source address, and, for
PDU1, the destination:

$$
\text{PGN} =
\begin{cases}
(E \ll 17) \;\vert\; (D \ll 16) \;\vert\; (F \ll 8), & F < 240,\\
(E \ll 17) \;\vert\; (D \ll 16) \;\vert\; (F \ll 8) \;\vert\; S, & F \ge 240.
\end{cases}
$$

The two cases are the PDU1 and PDU2 rules: for \(F < 240\), \(S\) is a
destination and not part of the PGN; for \(F \ge 240\), \(S\) is the PGN's low
byte and the message is global. A PDU1 PGN with a nonzero low byte is
malformed: it would need both a group extension and a destination.

Take \(I = \mathtt{0x0CEF2680}\): priority 3, both data pages zero,
\(F = \mathtt{0xEF}\), \(S = \mathtt{0x26}\), and
\(A = \mathtt{0x80}\). Since \(F < 240\), the message is PDU1, the
destination is `0x26`, and the PGN is `0xEF00`; rebuilding returns the same
identifier.

The identifier stays well formed when the source is reserved; the address-claim
layer rejects it.

#### The 250 kbit/s frame budget

The bit time is the reciprocal of the bit rate:

$$
t_{\text{bit}} = \frac{1}{f_{\text{bit}}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{\text{bit}}\) | one nominal bit time | s |
| \(f_{\text{bit}}\) | bus bit rate | bit/s |

At 250 kbit/s, \(t_{\text{bit}} = 1 / 250{,}000 = 4\ \mu\text{s}\). A
classical extended data frame with eight data bytes has 131 nominal bits: one
start bit, 39 header and control bits, 64 data bits, 16 CRC and delimiter bits,
two acknowledge bits, seven end-of-frame bits, and three inter-frame bits. The
first 117 bits, through the CRC sequence, are subject to bit stuffing. The worst
case inserts one stuff bit after every four bits, so the stuffed length is

$$
n_{\text{stuff}} = n_{\text{raw}} + \left\lfloor\frac{n_{\text{raw}} - 1}{4}\right\rfloor
= 117 + 29 = 146,
$$

and the complete worst-case frame is \(146 + 14 = 160\) bits, where the 14
unstuffed bits are the CRC delimiter, two acknowledge bits, seven end-of-frame
bits, and three inter-frame bits. The worst-case occupancy is therefore

$$
t_{\text{frame}} = 160\,t_{\text{bit}} = 160 \times 4\ \mu\text{s} = 640\ \mu\text{s}.
$$

The nominal frame is 131 bits, or 524 µs, and payload efficiency is
\(64/160 = 40\%\) worst case. A 1,785-byte standard transport message uses 255
data frames; at 640 µs each its data phase is 163.2 ms. A 256 KiB pool needs
37,450 ETP frames, or 19.62 s nominal and 23.97 s worst case; the difference is
stuffing and inter-frame space.

#### The upload transaction and its memory bound

The pool is a sequence of records, each with a three-byte header and a
type-dependent body. Let \(s_i\) be the encoded size of record \(i\) and
\(N\) the number of records. The pool length is

$$
L_{\text{pool}} = \sum_{i=1}^{N} s_i.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L_{\text{pool}}\) | encoded object-pool length | byte |
| \(N\) | number of object records | object |
| \(s_i\) | encoded size of record \(i\), at least 3 | byte |
| \(M_{\text{grant}}\) | memory bytes granted by the VT | byte |
| \(N_{\text{max}}\) | client object-table capacity, 32 | object |
| \(L_{\text{max}}\) | client pool budget, 1,048,576 | byte |

Admission requires \(M_{\text{grant}} \ge L_{\text{pool}}\),
\(N \le N_{\text{max}}\), and \(L_{\text{pool}} \le L_{\text{max}}\). No
object is smaller than its type-and-ID header, so \(s_i \ge 3\), and ID
`0xFFFF` is rejected. The count check is not redundant: a grant can fit the
bytes but not the table entries the client must retain.

The client stores one of `idle`, `status_sent`, `memory_granted`,
`count_granted`, `address_granted`, `transferring`, `complete`, or `fault`. A
request is accepted only in the state that precedes it:

$$
\begin{aligned}
\text{idle} &\xrightarrow{\text{VT\_STATUS}} \text{status\_sent},\\
\text{status\_sent} &\xrightarrow{\text{Get Memory}} \text{memory\_granted},\\
\text{memory\_granted} &\xrightarrow{\text{count check}} \text{count\_granted},\\
\text{count\_granted} &\xrightarrow{\text{address check}} \text{address\_granted},\\
\text{address\_granted} &\xrightarrow{\text{transfer }1} \text{transferring},\\
\text{transferring} &\xrightarrow{\text{transfer }N} \text{transferring},\\
\text{transferring} &\xrightarrow{\text{End of Pool}} \text{complete}.
\end{aligned}
$$

Any other request returns `upload_state` and leaves state unchanged, so a retry
after a timeout need not guess how far the previous attempt reached.

The VT's version arrives in Get Memory, not `VT_STATUS`. The client computes
\(V_{\text{neg}} = \min(V_{\text{VT}}, 4)\), refuses zero, and stores it only
after the grant is accepted, so a small grant leaves it in `status_sent`.

The commit token is a 32-bit FNV-style fingerprint over the sorted table. What
matters is the property, not the constant: the token depends on the object set,
not source order, so clients loading the same objects in different orders
agree. End of Pool carries an error code, not a checksum, so a production
driver keeps the fingerprint local.

#### DDOP scale and offset

Let \(r\) be the raw integer on the wire, \(s\) the scale in thousandths of a
unit per count, and \(o\) the offset in thousandths at raw zero. The
engineering value in thousandths is

$$
p = r s + o.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(r\) | raw integer transmitted on the wire | count |
| \(s\) | scale | milli-unit per count |
| \(o\) | offset at raw zero | milli-unit |
| \(p\) | engineering value | milli-unit |

The inverse is

$$
r = \frac{p - o}{s},
$$

with integer division truncating toward zero. A codec that rounds must do so
before calling `decode`; otherwise one physical value can produce two raw
values on alternate cycles. The implementation rejects \(s = 0\) and
range-checks \(p\) before casting.

For element 1 in the test, \(s = 10\), \(o = -100\), and \(r = 50\) give
\(p = 400\), or 0.400 engineering units; the inverse is
\((400 + 100)/10 = 50\). The offset belongs to the presentation, not to a
physical bias applied after scaling; both ends apply it in the same integer
domain.

The process-data layout is a packed 8-byte record:

| Byte | Bits | Field |
|:--|:--|:--|
| 0 | 7–4 | element number, low nibble |
| 0 | 3–0 | command |
| 1 | 7–0 | element number, high eight bits |
| 2 | 7–0 | DDI, low byte |
| 3 | 7–0 | DDI, high byte |
| 4–7 | 31–0 | signed value, little-endian |

Packing an element \(e\), command \(c\), DDI \(d\), and value \(v\) gives

$$
b_0 = ((e \land 15) \ll 4) \;\vert\; c,\qquad
b_1 = (e \gg 4) \land 255,
$$

$$
b_2 = d \land 255,\qquad b_3 = (d \gg 8) \land 255,
$$

and \(b_4\) through \(b_7\) are the little-endian two's-complement bytes of
\(v\). The 12-bit field limits a DDOP to 4,096 elements. The command nibble is
not the role: `0x03` means "this is a value", while the role says setpoint,
actual, default, or step. Confusing them produces code that looks right on a
trace and regulates the wrong quantity.

#### ETP packetization

Let \(L\) be the declared byte length and \(B = 7\) the payload bytes per data
frame. The number of packets is

$$
N = \left\lceil \frac{L}{B} \right\rceil
  = \left\lfloor \frac{L + B - 1}{B} \right\rfloor.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L\) | declared ETP message length | byte |
| \(B\) | payload bytes per data frame, 7 | byte |
| \(N\) | total data packets | packet |
| \(p\) | absolute packet number, 1 to \(N\) | packet |
| \(W\) | granted packets in the current window | packet |
| \(s\) | sequence number within the window, 1 to \(W\) | packet |

The last packet carries

$$
L_{\text{last}} = L - B(N - 1)
$$

bytes, a value in \(1\) to \(7\). For \(L = 2{,}000\), \(N = 286\) and
\(L_{\text{last}} = 5\). The absolute byte offset of packet \(p\) is

$$
\text{offset}(p) = B(p - 1).
$$

The window grant is bounded by the request and the remaining packets:

$$
W = \min(W_{\text{req}}, N - p_0 + 1, 255),
$$

where \(p_0\) is the first absolute packet and 255 is the one-byte CTS count
field. The sequence is relative to the window:

$$
s = p - p_0 + 1.
$$

Relative numbering is why a receiver cannot validate a frame from its sequence
byte alone: it must know where the window starts. Sequence 1 is valid at the
start of every window; it is not evidence that the transfer restarted.

The protocol maximum follows from the 24-bit packet number:

$$
L_{\text{max}} = (2^{24} - 1) \times 7
= 16{,}777{,}215 \times 7
= 117{,}440{,}505\ \text{bytes}.
$$

ETP is therefore required above the 1,785-byte TP ceiling; a message that
fits TP should not be sent by ETP.

#### Pool size for a given number of ETP sessions

One ETP session is limited by the 24-bit packet number, not the 32-bit length
field. Splitting a pool across \(S\) sequential sessions gives the protocol
ceiling

$$
L_{\text{pool}}(S) = \min\left(S \times 117{,}440{,}505,\; 2^{32} - 1\right).
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(S\) | number of ETP sessions | session |
| \(L_{\text{pool}}(S)\) | pool ceiling for \(S\) sessions | byte |
| \(117{,}440{,}505\) | one-session ETP ceiling | byte |
| \(2^{32} - 1\) | largest 32-bit declared length, 4,294,967,295 | byte |

For \(S = 36\), \(36 \times 117{,}440{,}505 = 4{,}227{,}858{,}180\) bytes,
below \(2^{32} - 1\). For \(S = 37\), the product \(4{,}345{,}298{,}685\)
exceeds the 32-bit length field. The largest session count that fits is 36,
where the length field binds before the packet number. In practice VT memory,
the 32-object table, and this chapter's 1 MiB budget bind far earlier; the
formula is a protocol ceiling, not a promise of 4 GB of storage.

### Pattern Recognition

| Cue in the symptom | Mechanism to inspect |
|:--|:--|
| The same implement works on one terminal and not another | Stored pool, version label, or object-ID map differs |
| A soft key performs a neighbouring function | Object ID reused or renumbered; parent mask reference stale |
| The pool uploads but End of Pool is rejected | Duplicate ID, null ID, object smaller than its header, or size sum mismatch |
| The upload stops at 1,785 bytes | Standard TP ceiling reached; ETP not selected |
| ETP stalls after a window | CTS not granted, wrong absolute packet, or sequence not restarted at one |
| A process-data value is exactly ten times too large | Scale applied in the wrong direction or omitted |
| Two sources fight over one element | DDOP assignment table absent or not enforced |
| An address claim fails after a software update | Source address outside `0x00`–`0xFD`, or a duplicate NAME |
| The display shows stale graphics after reconnect | Cached pool selected by an unchanged version label |
| The bus is clean but the machine misbehaves | Namespace mismatch, not a physical-layer fault |

### Structured Diagrams

The identifier layout:

| Bits | Width | Field | What it selects |
|:--|:--|:--|:--|
| 28–26 | 3 | priority | arbitration rank, 0 highest |
| 25 | 1 | EDP | extended data page |
| 24 | 1 | DP | data page |
| 23–16 | 8 | PF | PDU format; below 240 is PDU1 |
| 15–8 | 8 | PS | destination (PDU1) or group extension (PDU2) |
| 7–0 | 8 | SA | claimed source address |

The upload state machine:

```text
            begin_upload()                 get_memory(version, M >= L)
  idle ---------------------> status_sent ---------------------------> memory_granted
                                |  ^                                      |
                       bad V,   |  | retry                                | count >= N
                       small M  +--+                                      v
                                                                     count_granted
                                                                          |
                                                                          | address + W >= L
                                                                          v
                                                                     address_granted
                                                                          |
                                                                          | transfer(id_1)
                                                                          v
   complete <---------------- end_of_pool ---------------- transferring --+
      ^                              |                         ^  |
      |                              | validation fail         |  | transfer(id_i)
      |                              v                         +--+
      +---- fingerprint --------- fault
```

The ETP handshake, window by window: the receiver owns the boundary, the sender
the sequence.

```text
sender                                             receiver
  |                                                   |
  |------ RTS: L bytes, N packets ------------------->|
  |<----- CTS: next = 1, W = min(W_req, N, 255) ------|
  |------ DPO: offset = 1, W' <= W ------------------>|   optional
  |------ DT: seq = 1, 7 bytes ---------------------->|
  |------ DT: seq = 2, 7 bytes ---------------------->|
  |------ DT: seq = 3 to W-1, 7 bytes -------------->|
  |------ DT: seq = W, 7 bytes ---------------------->|
  |<----- CTS: next = W + 1, W2 ----------------------|
  |------ DT: seq = 1, 7 bytes ---------------------->|   sequence restarts
  |------ DT: seq = 2 to W2-1, 7 bytes ------------->|
  |------ DT: seq = W2, last bytes ------------------>|
  |<----- EOMA: L bytes, N packets -------------------|
  |                                                   |
```

An object record: header, type, little-endian ID, body.

```text
byte 0        byte 1        byte 2        byte 3
+-------------+-------------+-------------+-------------------+
| object type | ID bits 7-0 | ID bits 15-8| object body       |
+-------------+-------------+-------------+-------------------+
```

Process data: the element number straddles bytes 0–1, and byte 0 shares the
command.

```text
byte 0        byte 1        bytes 2-3       bytes 4-7
+--------+--------+-------------+-----------------------------+
| elem   | elem   | DDI         | signed value                |
| 3-0 |cmd| 11-4  | little-end. | little-endian, two's compl. |
+--------+--------+-------------+-----------------------------+
```

### Implementation — Verified C++20

`IsobusIdentifier` is a `constexpr` value type. `IsobusVtClient` owns the
object table, upload state, negotiated version, grant, and cursor.
`TaskController` owns a fixed DDOP table, an assignment table, and the
scale/offset codec. `EtpSession` owns the reassembly buffer, declared length,
absolute packet cursor, and window counters. `FieldbusError` comes from the
locked `fieldbus/fieldbus_types.hpp`.

A duplicate ID, null ID, or object shorter than three bytes is rejected before
the table is touched, so a failed load cannot leave a half-valid client;
insertion sort over at most 32 entries costs 496 moves worst case. `step`
checks state before payload, and a rejected request leaves state unchanged, so
retries are safe. End-of-pool validation is the commit point — object count,
total size, null ID, minimum size, ascending ID order — and its response
carries the fingerprint; sorting caught duplicates at load, the order check
later modification.

The codec is integer-only: `encode` multiplies by scale and adds offset in 64
bits, then range-checks before casting; `decode` subtracts offset, divides, and
checks the quotient. A zero scale is rejected at load, a duplicate element is
`ddop_conflict`, and an element may lack an owner but not have two.

The ETP receiver stores a 64 KiB buffer, the demonstration node's SRAM budget
rather than the protocol ceiling: it accepts 65,536 of the protocol's
117,440,505 bytes, and `open` returns `bad_length` above that before a frame
arrives. A production VT uses a larger buffer or streaming sink; the window
arithmetic is unchanged. The test transfers 2,000 bytes as 286 packets in
windows of 200 and 86.

The footprint is dominated by the buffer: `VtObject` 8 bytes, `IsobusVtClient`
296, `TcElement` 28, `TaskController` 528, `EtpSession` 65,560. Exercised
entry points compile to about 1.4 kB at `-Os`, with no global constructors or
virtual tables. `load_pool` compares at most \(N(N-1)/2 = 496\) object pairs for
\(N \le 32\); `step` touches fixed state; `checksum`, `index_of`, and
`assigned_source` scan at most \(N\) entries; `accept_packet` copies at most
seven bytes.

The MISRA C++:2023 rationale is uniform: every narrowing conversion a
`static_cast`, no pointer arithmetic outside an array or `std::span`, no
allocation or throw, and `Expected<T, FieldbusError>` on every fallible path.
`[[nodiscard]]` makes an ignored result an error under `-Werror`. There is no
`goto`, bit-field, union, or unnamed magic number; the one documented
simplification is the 64 KiB ETP capacity.

The identifier codec is the vocabulary the rest of the chapter uses. For PDU1 the PS byte is a destination and is excluded from the PGN; for PDU2 it is the group extension and belongs to the PGN. `make` rejects a PDU1 PGN with a nonzero group extension, because that combination has no wire representation.

```cpp
@@EXCERPT:code/include/fieldbus/ch27_isobus.hpp:79:128@@
```

The VT upload is an explicit state machine: every request is checked against the stored phase, and a wrong-phase request returns `upload_state` without moving the state, so a timeout can be retried. Object IDs come from the immutable pool, not from arrival order.

```cpp
@@EXCERPT:code/include/fieldbus/ch27_isobus.hpp:341:421@@
```

ETP is destination-specific, so `open` rejects a PDU2 PGN. `issue_cts` never grants more packets than remain, and `apply_dpo` may narrow a window but never widen it or move the offset.

```cpp
@@EXCERPT:code/include/fieldbus/ch27_isobus.hpp:783:860@@
```

The test excerpt pins the two-state discipline: a version-zero Get Memory is refused before the grant and leaves the client in `status_sent`, and a count smaller than the pool is `pool_overflow` with the phase unchanged.

```cpp
@@EXCERPT:code/tests/test_ch27.cpp:133:155@@
```

The ETP excerpt proves the window rules at the boundary: a DPO that widens the grant, moves the offset, or declares zero packets is refused, a narrowing DPO is accepted, and the next DPO is legal only after the window is exhausted.

```cpp
@@EXCERPT:code/tests/test_ch27.cpp:398:431@@
```

### Lab 1 — Guided: Run a VT object-pool upload

Use the two-object pool from the test: a 12-byte working set and a 34-byte data
mask, so 46 bytes are required. Load it, claim address `0x80`, and call
`begin_upload`. Confirm `status_sent` and a negotiated version of zero. Send
Get Memory with 100 bytes and VT version 6; the response must report 46 bytes
and version 4, and the state `memory_granted`. Send it again and confirm
`upload_state` with no state change.

Continue with the count check (2 objects), the address check (base `0x1000`,
window 64), and the transfers in ID order. Try the second ID first and record
`object_id_collision`. Send End of Pool, record the fingerprint, and reload the
same image in reverse order into a second client; confirm both match. Finally,
duplicate one ID and confirm `load_pool` fails before the table changes. Every
refusal leaves a defined state.

### Lab 2 — Independent: Build a Task Controller DDOP

A three-section spreader has three elements: application rate (DDI `0x0001`,
scale 10, offset -100), working width (DDI `0x0002`, scale 100, offset 0), and
section 3 enable (DDI `0x0003`, scale 1, offset 0). Build the DDOP; assign the
elements to `0x80`, `0x81`, and `0x82`. Set element 1's setpoint to raw 320,
which encodes to 3,100 milli-units, or 3.1 t/ha. Set element 2's actual value
from 2,400 milli-units, which decodes to raw 24. Try assigning element 1 to
`0x81` and confirm the conflict; assign element 3 to `0xFE` and confirm the
address error.

Add a fourth element with a negative offset and setpoint. Verify the codec
round-trips across zero and that the process-data packing places element
number, command, DDI, and value in the documented bytes. Explain why `0x0A` is
not "setpoint" and why a receiver that treats them as synonyms acknowledges
the wrong quantity.

### Lab 3 — Challenge: Trace an Extended Transport Protocol transfer

Transfer a 2,000-byte object pool over ETP. Compute \(N = 286\), the last
payload (5 bytes), and the two windows (200 and 86). Start the session, grant
200 packets, and narrow the first window to 150 with a DPO. Transmit 150
frames with sequence 1 to 150, prove that the receiver moves to
`awaiting_window`, and prove that a frame outside the window is refused. Grant
the remaining 136 packets; the second window's sequence restarts at 1 while the
absolute packet number continues at 151. Finish; confirm `finish` returns
2,000 and the reassembled bytes match at offsets 0 and 1,999.

Then compute the ceiling for 36 sessions and show why 37 exceed the 32-bit
length field. Inject two faults: sequence 2 before sequence 1, and a DPO asking
for more packets than the CTS granted. Record the error for each and state
whether the session can recover without a new RTS. Explain why the sequence
fault is terminal but the window fault is not.

### Common Pitfalls

::: {.pitfall title="Pitfall: renumbering object IDs without changing the version label"}
An ISOBUS regression can be byte-valid but semantically different. A generator
that allocates IDs from source order renumbers every object after an insertion
while the version label stays the same. A terminal with the old label loads the
stale graph and never requests the new one. Fix: allocate IDs from a stable
registry, sort by ID, hash the object set, and change the version label whenever
the hash changes.
:::

::: {.pitfall title="Pitfall: treating ETP as 32-byte packets"}
Classical CAN carries eight bytes, but ETP.DT spends one on the sequence
number, leaving seven payload bytes. A driver that assumes 32-byte packets
computes the wrong packet count, grants the wrong window, and misplaces every
byte after the first. Fix: use \(B = 7\), compute \(N = \lceil L/7 \rceil\),
and validate the last payload as \(L - 7(N-1)\). Test a length that is not a
multiple of seven.
:::

::: {.pitfall title="Pitfall: applying scale and offset in the wrong direction"}
A DDOP value presentation is not a post-hoc unit conversion. The wire carries
the raw integer; the engineering value is \(p = rs + o\). A driver that
multiplies the physical value by the scale instead of dividing, or adds the
offset after scaling in the physical domain, is wrong by a factor and often by
a constant. Fix: keep the raw value in the element, apply the presentation in
one function, and round-trip every element through encode and decode, including
negatives and zero.
:::

::: {.pitfall title="Pitfall: letting two sources own one DDOP element"}
The wire protocol carries no ownership field. If two control functions
believe they own element 7, both send setpoints and the Task Controller
accepts whichever arrives last; the machine can oscillate between two rates
with no error frame. Fix: make assignment a first-class table with one owner
per element, make reassignment to the same owner idempotent, and reject a
second owner with `ddop_conflict`.
:::

### Chapter Summary

ISOBUS is J1939 with an agricultural object model. The 29-bit identifier
selects a parameter group, a destination, and a claimed source; the PDU format
decides whether PS is a destination or part of the PGN. The Virtual Terminal
receives a pool as a graph of typed objects with 16-bit IDs. Its upload is a
transaction: VT status, Get Memory with version and size, object-count and
address checks, transfers in ID order, and End of Pool with validation over the
whole table. The version label is a cache key; if it does not change when IDs
change, a terminal can load a stale graph and still report success. The Task
Controller is a second namespace: each DDOP element has a DDI, scale, offset,
and four roles, and one source owns it. ETP carries pools above 1,785 bytes
with 24-bit packet numbers, 32-bit lengths, seven payload bytes per frame, CTS
windows, DPO narrowing, and a sequence that restarts each window. The maximum
is 117,440,505 bytes per session; 36 sessions reach the 32-bit ceiling. Each
namespace is a type and each refusal an `Expected` error, so a valid frame
cannot be mistaken for a valid command.

### Exercises

1. An identifier is `0x0CF00400`. Decode the priority, EDP, DP, PF, PS, and
   SA. State whether it is PDU1 or PDU2, give the PGN hex value, and give the
   destination. Then construct the identifier for a PDU1 message with priority
   6, PGN `0xEF00`, destination `0x26`, and source `0x80`. Show the field
   arithmetic for both directions.

2. A 250 kbit/s ISOBUS segment sends a 256 KiB object pool over ETP. Compute
   the number of data frames, the nominal and worst-case data-phase time, and
   the time for the same pool over standard TP if it were small enough to fit.
   State why it is not. Then compute the protocol maximum for 36 ETP sessions
   and the first session count that exceeds the 32-bit length field.

3. A VT upload trace shows these requests in order: Get Memory with 4,000
   bytes, Get Memory with 4,000 bytes, object transfer of ID `0x0010`, object
   transfer of ID `0x000F`, End of Pool. The pool has 20 objects and 3,800
   bytes. Identify the first request that the state machine must reject, the
   error it returns, and the state after the rejection. Then explain why the
   second Get Memory is rejected even though its size is valid.

4. A DDOP element has DDI `0x0001`, scale 10, offset -100, setpoint raw 320,
   actual raw 0, default raw 0, and step 1. Compute the setpoint in
   milli-units and in engineering units. Encode a process-data message for
   element 1, command `0x0A`, with the setpoint. Give all eight bytes in hex.
   Then decode a received value of `0x00000BB8` (3,000 milli-units) into a raw
   value and state whether the result is exact.

5. An ETP transfer declares 1,000 bytes. Compute the packet count, the last
   payload, and a two-window schedule using windows of 100 and the remainder.
   Give the absolute packet number and sequence number of the first frame in
   the second window. Then explain why a receiver that validates only the
   sequence byte would accept a duplicated first window after a reconnect,
   and what additional state prevents it.

### Connections

This chapter closes Volume V. Chapter 11 derived the CAN bit time and the
arbitration rule that make the 29-bit identifier a scheduling key; Chapter 15
built the J1939 stack that supplies the PGN, address-claim, and transport
vocabulary. Chapter 17 solved the same large-message problem with ISO-TP: a
point-to-point segmenting transport, where ETP is a windowed,
destination-specific J1939 transport with a 24-bit packet number. Chapter 23's
PROFIBUS token rotation and Chapter 24's DeviceNet producer-consumer model
answer the same question of who may speak next. Chapter 31 carries CIP over
Ethernet and revisits the object-and-service model at a larger scale. Chapter
35 treats the fail-safe behaviour a stale object map violates: the machine
must detect that its command is not the command it intended. Appendix B
collects register-level CAN details; Appendix C holds the worked solutions;
Appendix D compares fieldbus cycle times, topologies, and diagnostics.