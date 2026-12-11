### Chapter 27 — ISO 11783, ISOBUS

#### Exercise 1 — Decode and rebuild a 29-bit identifier

Write the identifier in binary and slice it at the field boundaries. Each
field is extracted with a mask and a shift:

$$
P = (I \gg 26) \land 7,\quad
E = (I \gg 25) \land 1,\quad
D = (I \gg 24) \land 1,
$$

$$
F = (I \gg 16) \land 255,\quad
S = (I \gg 8) \land 255,\quad
A = I \land 255.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(I\) | 29-bit identifier | bit pattern |
| \(P\) | priority | 3-bit field |
| \(E\) | extended data page | 1-bit field |
| \(D\) | data page | 1-bit field |
| \(F\) | PDU format | 8-bit field |
| \(S\) | PDU specific | 8-bit field |
| \(A\) | source address | 8-bit field |

For \(I = \mathtt{0x0CF00400}\):

| Field | Extraction | Value |
|:--|:--|:--|
| \(P\) | \((\mathtt{0x0CF00400} \gg 26) \land 7\) | 3 |
| \(E\) | \((\mathtt{0x0CF00400} \gg 25) \land 1\) | 0 |
| \(D\) | \((\mathtt{0x0CF00400} \gg 24) \land 1\) | 0 |
| \(F\) | \((\mathtt{0x0CF00400} \gg 16) \land 255\) | `0xF0` = 240 |
| \(S\) | \((\mathtt{0x0CF00400} \gg 8) \land 255\) | `0x04` |
| \(A\) | \(\mathtt{0x0CF00400} \land 255\) | `0x00` |

Because \(F = 240 \ge 240\), the message is PDU2. The PS byte is part of the
PGN and the destination is global. The PGN is

$$
\text{PGN}
= (E \ll 17) \lor (D \ll 16) \lor (F \ll 8) \lor S
= \mathtt{0x00F004},
$$

so the message is PGN `0xF004` from source `0x00`, with no destination-specific
address. Source `0x00` is a function-specific address, which is legal for an
engine controller; it is not the null address.

For the reverse construction, the requested PGN `0xEF00` has
\(F = \mathtt{0xEF} = 239 < 240\), so it is PDU1 and its low byte must be zero.
The destination is supplied separately as `0x26`. The fields are

$$
P = 6,\quad E = 0,\quad D = 0,\quad F = \mathtt{0xEF},\quad
S = \mathtt{0x26},\quad A = \mathtt{0x80},
$$

and the identifier is

$$
\begin{aligned}
I &= (6 \ll 26) \lor (\mathtt{0xEF} \ll 16)
     \lor (\mathtt{0x26} \ll 8) \lor \mathtt{0x80}\\
  &= \mathtt{0x18000000} \lor \mathtt{0x00EF0000}
     \lor \mathtt{0x00002600} \lor \mathtt{0x00000080}\\
  &= \mathtt{0x18EF2680}.
\end{aligned}
$$

The two directions agree with the header's `make` and `decode`:

```cpp
const Expected<IsobusIdentifier, FieldbusError> decoded =
    IsobusIdentifier::decode(0x0CF00400U);
CHECK(decoded.has_value());
CHECK(decoded.value().priority == 3U);
CHECK(decoded.value().edp == 0U);
CHECK(decoded.value().dp == 0U);
CHECK(decoded.value().pf == 0xF0U);
CHECK(decoded.value().ps == 0x04U);
CHECK(decoded.value().sa == 0x00U);
CHECK(!decoded.value().pdu1());
CHECK(decoded.value().pgn() == 0x00F004U);
CHECK(decoded.value().destination() == 0xFFU);

const Expected<IsobusIdentifier, FieldbusError> made =
    IsobusIdentifier::make(6U, 0xEF00U, 0x26U, 0x80U);
CHECK(made.has_value());
CHECK(made.value().encode() == 0x18EF2680U);
CHECK(made.value().pdu1());
CHECK(made.value().pgn() == 0xEF00U);
CHECK(made.value().destination() == 0x26U);
```

A PDU1 PGN with a nonzero group extension is not constructible: `make`
returns `bad_pgn` before it builds the identifier. That check is what prevents
a destination address from being silently folded into the PGN.

#### Exercise 2 — 256 KiB over ETP and the TP ceiling

Let \(L = 256 \times 1024 = 262{,}144\) bytes and \(B = 7\) bytes per ETP data
frame. The packet count is

$$
N = \left\lceil \frac{L}{B} \right\rceil
  = \left\lceil \frac{262{,}144}{7} \right\rceil
  = 37{,}450,
$$

because \(7 \times 37{,}449 = 262{,}143\) and one byte remains. The final
packet carries

$$
L_{\text{last}} = L - B(N - 1)
= 262{,}144 - 7 \times 37{,}449 = 1\ \text{byte}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L\) | declared ETP length, 256 KiB | byte |
| \(B\) | payload bytes per ETP data frame | byte |
| \(N\) | number of ETP data frames | frame |
| \(L_{\text{last}}\) | payload in the final frame | byte |

The classical extended frame has 131 nominal bits and 160 worst-case bits
after stuffing. At 250 kbit/s, \(t_{\text{bit}} = 4\ \mu s\), so the two frame
times are

$$
t_{\text{nom}} = 131 \times 4\ \mu s = 524\ \mu s,
\qquad
t_{\text{worst}} = 160 \times 4\ \mu s = 640\ \mu s.
$$

The data phase is therefore

$$
t_{\text{ETP,nom}} = 37{,}450 \times 524\ \mu s
= 19{,}623{,}800\ \mu s \approx 19.62\ \text{s},
$$

$$
t_{\text{ETP,worst}} = 37{,}450 \times 640\ \mu s
= 23{,}968{,}000\ \mu s \approx 23.97\ \text{s}.
$$

The standard transport protocol cannot carry this pool at all. Its packet
counter is one byte, so it tops out at 255 packets, and its length field is 16
bits:

$$
L_{\text{TP,max}} = 255 \times 7 = 1{,}785\ \text{bytes}.
$$

Since \(262{,}144 > 1{,}785\), a conforming TP sender cannot name packet
37,450 and cannot encode the length. If the same frame count were somehow
available, the data-phase time would be identical, because TP and ETP both
carry seven payload bytes per classical frame; TP's limit is address space,
not throughput. For the largest legal TP message the data phase is only

$$
t_{\text{TP}} = 255 \times 640\ \mu s = 163.2\ \text{ms}.
$$

At 524 µs nominal it is \(255 \times 524 = 133.6\) ms; the difference is again
stuffing and inter-frame space.

For a pool split across \(S\) ETP sessions, the protocol ceiling is

$$
L_{\text{pool}}(S)
= \min\left(S \times 117{,}440{,}505,\; 2^{32} - 1\right).
$$

With \(S = 36\),

$$
L_{\text{pool}}(36) = 36 \times 117{,}440{,}505
= 4{,}227{,}858{,}180\ \text{bytes},
$$

which is below \(2^{32} - 1 = 4{,}294{,}967{,}295\). With \(S = 37\),

$$
L_{\text{pool}}(37) = 37 \times 117{,}440{,}505
= 4{,}345{,}298{,}685\ \text{bytes},
$$

which exceeds the 32-bit length field by 50,331,390 bytes. The largest
integer session count is therefore 36, and 37 is the first count that the
declared length cannot express.

#### Exercise 3 — Replay in the upload state machine

Assume `begin_upload` has already observed `VT_STATUS`, so the client is in
`status_sent` when the trace begins. The pool is 3,800 bytes and the grant is
4,000 bytes, so the byte admission check passes. The trace develops as follows:

| Request | State before | Decision | State after |
|:--|:--|:--|:--|
| Get Memory, 4,000 bytes | `status_sent` | accept; version 6 negotiates to 4 | `memory_granted` |
| Get Memory, 4,000 bytes | `memory_granted` | reject, `upload_state` | `memory_granted` |
| Object `0x0010` | `memory_granted` | reject, `upload_state` | `memory_granted` |
| Object `0x000F` | `memory_granted` | reject, `upload_state` | `memory_granted` |
| End of Pool | `memory_granted` | reject, `upload_state` | `memory_granted` |

The first request the state machine must reject is the **second Get Memory**,
and the error is `upload_state`. The state after the rejection is unchanged:
`memory_granted`. This is the central property of the stored-state design. A
rejected request is not a partial transition, so the caller can inspect the
state and retry the correct phase.

The second Get Memory is rejected even though 4,000 bytes is a valid grant for
a 3,800-byte pool because Get Memory is admitted only in `status_sent`. Once
the first grant has been accepted, the transaction has advanced: the version
has been negotiated and the memory window is fixed. Accepting a second Get
Memory would let a late or duplicated response overwrite the grant after the
client has already committed to it, and it would make a lost response
indistinguishable from a replay. Retry semantics are defined by the state, not
by the request. If the *response* to the first Get Memory was lost, the client
is still in `status_sent` and may send Get Memory again; if the response was
received, the client is in `memory_granted` and the next legal request is the
object-count admission. The same rule explains the later rows: the client
requires the count and address admissions before any object transfer, so the
object requests are premature. If those admissions had been completed, the
first object transfer would still fail, because the sorted table expects
`0x000F` before `0x0010`; the ID comparison would return
`object_id_collision`. A state machine that only counted bytes would accept
`0x0010` and send the pool in the wrong order.

#### Exercise 4 — DDOP presentation and process-data bytes

The DDOP stores the raw value and the presentation. For element 1, the
setpoint is \(r = 320\), the scale is \(s = 10\) milli-units per count, and
the offset is \(o = -100\) milli-units. The engineering value in milli-units
is

$$
p = rs + o = 320 \times 10 - 100 = 3{,}100\ \text{milli-units}.
$$

Dividing by 1,000 gives \(3.1\) engineering units, for example 3.1 t/ha.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(r\) | raw setpoint in the process-data value field | count |
| \(s\) | scale | milli-unit per count |
| \(o\) | offset at raw zero | milli-unit |
| \(p\) | engineering value | milli-unit |

The process-data message carries the **raw** value, not the milli-unit value.
The value field is therefore \(320 = \mathtt{0x00000140}\). The eight bytes
are packed as follows:

| Byte | Bits | Field | Value |
|:--|:--|:--|:--|
| 0 | 7–4 | element number, low nibble | `0x1` |
| 0 | 3–0 | command | `0xA` |
| 1 | 7–0 | element number, high bits | `0x00` |
| 2 | 7–0 | DDI low byte | `0x01` |
| 3 | 7–0 | DDI high byte | `0x00` |
| 4 | 7–0 | value bits 7–0 | `0x40` |
| 5 | 7–0 | value bits 15–8 | `0x01` |
| 6 | 7–0 | value bits 23–16 | `0x00` |
| 7 | 7–0 | value bits 31–24 | `0x00` |

The arithmetic is

$$
b_0 = ((1 \land 15) \ll 4) \lor \mathtt{0x0A} = \mathtt{0x1A},
\qquad
b_1 = (1 \gg 4) \land 255 = \mathtt{0x00},
$$

$$
b_2 = \mathtt{0x01} \land 255 = \mathtt{0x01},
\qquad
b_3 = (\mathtt{0x01} \gg 8) \land 255 = \mathtt{0x00},
$$

and the value \(320 = \mathtt{0x00000140}\) is little-endian in bytes 4–7:
`0x40`, `0x01`, `0x00`, `0x00`. The complete frame is

```text
1A 00 01 00 40 01 00 00
```

Command `0x0A` is Set Value and Acknowledge. It says what the sender wants to
do; it does not say that the value is a setpoint. The setpoint role lives in
the DDOP and in the sender's element definition. A receiver that treats
`0x0A` as a synonym for "setpoint" will apply the value to whatever role it
has stored, which may be the actual value or the default.

For the received value \(\mathtt{0x00000BB8} = 3{,}000\) milli-units, the
inverse is

$$
r = \frac{p - o}{s}
= \frac{3{,}000 - (-100)}{10}
= \frac{3{,}100}{10}
= 310.
$$

The result is exact: \(310 \times 10 - 100 = 3{,}000\), with no remainder and
no truncation. A decoder that wrote 3,000 directly into the value field would
be wrong by a factor of ten, because the wire domain is raw counts and the
DDOP presentation is applied at the boundary.

#### Exercise 5 — 1,000-byte ETP transfer and a duplicated window

Let \(L = 1{,}000\) bytes and \(B = 7\). The packet count is

$$
N = \left\lceil \frac{1{,}000}{7} \right\rceil
  = \left\lceil 142.857\ldots \right\rceil = 143,
$$

because \(7 \times 142 = 994\). The final packet carries

$$
L_{\text{last}} = 1{,}000 - 7 \times 142 = 1{,}000 - 994 = 6\ \text{bytes}.
$$

A two-window schedule with a first window of 100 packets is:

| Window | Absolute packets | Packets | Sequence numbers | Bytes carried |
|:--|:--|--:|:--|--:|
| 1 | 1–100 | 100 | 1–100 | 700 |
| 2 | 101–143 | 43 | 1–43 | 300 |

The first frame of the second window has absolute packet number 101 and
sequence number 1. Its byte offset is

$$
\text{offset}(101) = B(101 - 1) = 7 \times 100 = 700.
$$

The second window carries 300 bytes: 42 full packets of seven bytes plus the
final six-byte packet, \(42 \times 7 + 6 = 294 + 6 = 300\). The total is
\(700 + 300 = 1{,}000\).

A receiver that validates only the sequence byte is vulnerable to a duplicated
first window. The duplicate starts at sequence 1, which is exactly the
sequence the receiver expects at the start of the second window, so the
receiver accepts it and overwrites bytes 0–699 with the old data. Every later
frame in the duplicate has the expected sequence 2, 3, and so on, so the
corruption is accepted silently. The sequence byte alone cannot distinguish
the first window from the second because it is relative to the window.

The missing state is the absolute packet number and the window base. The
receiver must store the next expected absolute packet \(p_{\text{next}}\), the
first packet of the current window \(p_0\), and the declared total \(N\). A
data frame carries only its sequence \(s\); the receiver computes the
candidate absolute packet

$$
p = p_0 + s - 1
$$

and requires \(p = p_{\text{next}}\). For the duplicate, \(s = 1\) and
\(p_0 = 101\), so the candidate is 101, but the receiver's next expected
packet is already 101 only if the duplicate has not been seen; a duplicate of
the *first* window arrives with \(p_0 = 1\), so the candidate is 1 and the
comparison against 101 fails. The session must return `etp_sequence` (or the
window error, depending on which check runs first) and must not copy the
payload.

Two further pieces of state close the reconnect case. The session stores a
generation or RTS token so that frames from a previous session cannot be
mistaken for the current one, and a new RTS resets the reassembly buffer and
the window counters. Without the generation, a late frame from the old
session and a valid frame from the new session can carry the same sequence
number. With the absolute packet number, the window base, and the session
identity, the duplicate window is rejected on three independent grounds.

#### Verification

The header and test for this chapter are compiled with the normative flags:

```bash
g++ -std=c++20 -Wall -Wextra -Werror -pedantic -Wconversion \
    -Wsign-conversion -Wshadow -Wundef -fno-exceptions -fno-rtti \
    -Icode/include -Icode/tests code/tests/test_ch27.cpp \
    -o /tmp/opencode/test_ch27
/tmp/opencode/test_ch27
```

The program prints `test_ch27: ok`. The checks cover the identifier round
trip, the VT upload phases and commit fingerprint, a second pool size, the
DDOP codec and ownership rules, ETP sequencing, and the DPO window boundary.