## SAE J1939 Stack

::: {.chaptermeta}
Chapter 15 of 37 · Volume III · test_ch15
:::

The service laptop on Genset 12 reported 1472.0 rpm while the control panel held 1477.8 rpm. Both readings were in range and neither tripped a fault. The difference was the arithmetic fingerprint of a one-byte shift: the laptop decoded engine speed from transport frames before the transport protocol had reassembled them. Two weeks later the same site showed a second symptom: address 0x80 answered with two identities, because a node that lost an address claim kept transmitting it. Neither fault was electrical. Both were missing layers, software that treated every frame as a complete message and a claim that never accepted that it had lost.

::: {.designcard title="The completeness invariant"}
An application parameter group is handled only when its complete payload is present. A single-frame group is validated by its identifier; a multi-frame group is released only after its transport session delivers the final sequence with no gap. A transport frame is never application data, and an address claim is a state that ends in an address or in silence, never in repetition.
:::

### Learning Objectives

By the end of this chapter you will be able to:

1. Decompose a 29-bit J1939 identifier into priority, EDP, DP, PF, PS, and source address, and compute the PGN under the PDU1 and PDU2 rules.
2. Trace a J1939-21 transfer through BAM or RTS/CTS, TP.DT sequencing, EOMA, and Connection Abort, and compute its packet count and worst-case completion time from its size.
3. Bound reassembly storage in a fixed-capacity stack and explain how the T1 timer recovers a slot from a stalled sender.
4. Run the address-claim machine through contention: compare two 64-bit NAMEs, decide the winner, and drive the loser to the next address or to Cannot Claim.
5. Scale an SPN after reassembly and reproduce the plausible but wrong value a pre-reassembly decode produces from the sequence-byte shift.
6. Decode DM1/DM2 with the PGN checked first, and use `AddressClaimer`, `TransportProtocol`, `J1939Stack`, and `DmMessage` in a host test that fails when the invariants break.

### The Problem

#### Genset 12: the five-rpm fingerprint

The telematics gateway on Genset 12 subscribes to engine speed and to a 12-byte proprietary status block that the engine ECU transmits once per second. The block exceeds a CAN frame, so the ECU broadcasts it with J1939-21: a TP.CM BAM announcement, then two TP.DT frames of seven payload bytes each. The receive path treated every frame as a completed message. It read engine speed from bytes 3 and 4 of whatever arrived, but the payload of a TP.DT frame does not start at index 0. Index 0 is the sequence number; the payload starts at index 1. Every field the gateway decoded from a transport frame was shifted one byte toward the start of the payload.

The shift is invisible where adjacent bytes correlate; on engine speed it produced a precise, plausible lie. The true payload held 0x2E2E at bytes 3 and 4: 11 822 counts, and at the SPN 190 resolution of 0.125 rpm per count, 1477.750 rpm. The gateway read the frame's bytes 3 and 4, which are payload bytes 2 and 3, and got 0x2E00: 11 776 counts, or 1472.000 rpm. The error is 46 counts, 5.75 rpm, under four tenths of a percent. A value that wrong passes every range check, and it corrupts derived decisions from fuel-rate integration to de-rate thresholds by a small constant factor.

It is worse when a signal crosses a packet boundary. A reader that concatenates TP.DT frames without stripping index 0 reads the next frame's sequence number, a counter that changes every seven bytes, in place of a payload byte. The value then jumps by hundreds of counts at one packet and by a different amount at the next. The symptom becomes intermittent, load-dependent, and unreproducible on a desk. The gateway had no decoding bug in one signal; it had a missing layer. It dispatched a parameter group whose payload had not arrived.

The failure has a second half: the gateway also decoded the transport control frames. A TP.CM announcement begins with a control byte of 0x20 (BAM), 0x10 (RTS), 0x11 (CTS), 0x13 (EOMA), or 0xFF (ABORT). Those bytes are not lamp status, torque, or speed, but a decoder that does not check the PGN first reinterprets them, and the values are plausible until someone notices that the fake PGN appears once per transfer and never otherwise. Both halves share one fix: check the PGN first, and dispatch a multi-frame PGN only when its session is complete.

#### Address 0x80: the claim that never ended

A month after the speed repair, the same gateway logged an address conflict. Two controllers prefer source address 0x80: the gateway and a dash display. Both power up inside the same 250 ms window and both transmit Address Claimed for 0x80. J1939-81 resolves the contention with a total order on the 64-bit NAME: the lower value keeps the address, the higher must withdraw. The gateway's NAME is lower, so the display lost. Its firmware re-armed the 250 ms timer on every received frame instead of only on its own transmissions, so it never saw its loss window expire and kept claiming 0x80 every quarter second.

Arbitration decides a collision, not a state. Between gateway frames the display's claim transmits successfully, so a tool sampling the bus sees 0x80 claimed by two NAMEs at different instants. The display also kept sending application data from 0x80. The disagreement was intermittent, and the diagnostic log recorded both identities as one source. Every safety argument that assumed one talker per address was quietly false.

Both incidents are one defect class. The network layer carried fragments and content that the application layer treated as complete, and a state machine that should have ended in silence kept talking. The fix is not a decoder patch but a stack that owns the completeness invariant in one place.

### The Solution

The invariant is stated once and enforced three times: **an application parameter group is handled only when its complete payload is present**.

`TransportProtocol` owns multi-frame payloads. A TP.CM announcement opens a session in a fixed connection table; each TP.DT frame carries a sequence number in byte 0 and seven payload bytes in bytes 1 through 7. The reassembler copies a frame's bytes only after the sequence number matches the session's next expected value, so a lost or reordered packet destroys the session instead of leaving a hole that later decodes as data. Only the frame that completes the announced size produces a `complete` event. The table is fixed at two entries: the J1939-21 requirement for one BAM and one RTS/CTS receiver at once.

`J1939Stack` is the dispatch gate. It routes the two transport PGNs to the reassembler and refuses any other PGN from a source that has an open session for that same PGN, because a fragment between the announcement and the final packet is not a message. It also refuses, as single frames, groups that J1939 defines as longer than eight bytes: Software Identification (0x00FEDA) and Vehicle Identification (0x00FEEC) are 17 bytes by definition. The gate's error is `premature_dispatch`, and it is the defect this chapter diagnoses: a caller that receives it asked for data that had not arrived.

`AddressClaimer` turns claiming from a transmission into a state machine with a bounded end. It waits 250 ms after power-up, transmits Address Claimed, and observes for one more 250 ms window. Inside that window, a claim for the same address with a lower NAME means the address is lost. A NAME with bit 63 set is arbitrary-address capable and moves to the next address and claims again; any other NAME transmits Cannot Claim and adopts the null address 254. There is no path from `cannot_claim` back to transmission, and traffic for other addresses cannot re-arm the window.

`DmMessage` applies the same discipline to diagnostics. DM1 (0x00FECA) and DM2 (0x00FECB) share a payload format, so a decoder that ignores the PGN will read one as the other. The decode checks the PGN first and returns `wrong_pgn` otherwise, then parses two lamp bytes and up to four four-byte trouble codes with the 19-bit SPN, 5-bit FMI, conversion-method bit, and 7-bit occurrence count, least significant byte first.

One rule completes the picture: scaling happens after reassembly. An SPN's engineering value is raw times resolution plus offset, and the raw integer exists only once the payload is complete. `scale_spn` applies the affine map in integer milli-units, so no floating point appears in the interrupt path and the result keeps its thousandths.

### Theoretical Foundations & Hardware Architecture

#### The identifier is the frame contract

A J1939 frame is a CAN 2.0B extended frame whose 29-bit identifier is layered, not opaque. The top three bits are priority; lower wins arbitration. The next two are the extended data page and the data page; J1939-21 uses EDP zero, and the code preserves both. The next byte is the PDU format, and it divides the world. Below 240 the frame is PDU1: PS is a destination, the frame is point-to-point, and the PGN is page bits plus PF alone. At 240 or above the frame is PDU2: PS is a group extension that belongs to the PGN, making the frame a broadcast. The low byte is the source address.

This explains most J1939 confusion. Address Claimed, PGN 0x00EE00 with PF 0xEE, is PDU1, so a claim to the global address is 0x18EEFF03. Transport CM, PGN 0x00EC00, is PDU1, so 0x18EC6103 is a CM from source 0x03 to destination 0x61 and the PGN is independent of the destination. EEC1, PGN 0x00F004 with PF 0xF0, is PDU2, so 0x18F00403 and 0x0CF00403 are the same group at different priorities and PS 0x04 is part of the PGN. Either mistake matches no signal database.

The consequence lives in the acceptance filters. A filter programmed for the full identifiers seen in a trace discards TP.CM and TP.DT, whose PGNs are 0x00EC00 and 0x00EB00; the session never opens and the application waits forever. Filters must pass the transport PGNs for every listened source and match PGN bits, because PS changes legitimately.

#### The transport protocol is a session machine

The transport protocol exists because a parameter group can be up to 1785 bytes while a frame carries eight. J1939-21 defines two transfers. BAM, control 0x20, is a single TP.CM frame naming the transported PGN, its size, and its packet count, followed by TP.DT frames sent to the global address. RTS, 0x10, is a point-to-point handshake: the sender offers size, packet count, and packets per window; the receiver answers with CTS, 0x11, naming the count it can accept and the next sequence it expects; after the final packet the receiver acknowledges with EOMA, 0x13. A Connection Abort, 0xFF, carries a reason.

Every TP.DT frame carries one sequence byte, numbered 1 to 255, followed by seven payload bytes. The last frame may carry fewer; the announced size, not the length, decides how many. The sequence numbers make the transfer self-checking: a receiver that expects n and sees any other value has proof of a hole, and the only correct response is to destroy the session. Patching the hole produces a message that parses perfectly and lies.

J1939-21 supervises the handshake with T1, 750 ms, the maximum gap between consecutive TP.DT frames; T2, 1250 ms, the RTS sender's wait for the first CTS; T3, 1250 ms, the sender's wait for the next CTS or EOMA; T4, 1050 ms, the receiver's hold on a CTS it cannot yet issue; Tr, 200 ms, the minimum response time; and Th, 500 ms, the hold before re-requesting a window. The receiver implements T1, because T1 recovers the table slot a stalled sender would hold forever: a session quiet past T1 is destroyed and reported as an abort.

The table is fixed. J1939 requires one BAM reception and one RTS/CTS reception simultaneously, so the chapter's table holds two sessions, one per source address; a third is refused with `table_full`. The refusal is an error value, not a silent drop. The payload buffer is a fixed 1785-byte array, so a malformed announcement cannot write out of bounds.

#### Address claim is contention, not configuration

Every J1939 controller application has a 64-bit NAME that is unique on the vehicle. The top bit is the arbitrary-address-capable flag; the remaining 63 bits encode industry group, function, instance, manufacturer, and identity. The NAME identifies a function and breaks ties when two nodes want one address. The comparison is the unsigned 64-bit value; lower wins.

After power-up a node waits 250 ms before transmitting Address Claimed for its preferred address, giving the bus time to produce a competing claim first. After transmitting, it observes for a second 250 ms window. A claim for the same address with a lower NAME inside that window loses the address. An arbitrary-capable NAME computes the next candidate, arms another window, and claims again; a NAME without the capability transmits Cannot Claim and adopts the null address 254. The null address means unclaimed, 255 means everyone, and usable addresses run 0 to 253.

Two details keep the mechanism honest. Only a claim for the address currently being claimed can end a claim; unrelated traffic must not re-arm the timer. And an identical NAME for the same address is not arbitration but a configuration fault, reported as `duplicate_name`.

#### Diagnostics arrive as a code stream

DM1 and DM2 carry two lamp bytes followed by four-byte diagnostic trouble codes. The first byte holds two bits per lamp; the second holds the flash states. Each code packs a 19-bit suspect parameter number, a 5-bit failure mode identifier, a conversion-method bit, and a 7-bit occurrence count into four bytes, least significant first, with the SPN's top three bits sharing a byte with the FMI. A single-frame DM1 holds one code and two pad bytes, so the length need not be a multiple of four. A multi-packet DM1 holds several codes, which is why reassembly precedes the parser; because DM1 and DM2 share the layout, the PGN is checked first.

### Mathematical Derivation

#### Identifier decomposition and the PGN rules

Let the 29-bit identifier be the bit fields of the layout table in the diagrams section. The PGN is the page bits and the format byte, plus the specific byte only when the format selects PDU2:

$$
\text{PGN} = \left(\text{EDP} \cdot 2^{17}\right) + \left(\text{DP} \cdot 2^{16}\right) + \left(\text{PF} \cdot 2^{8}\right) + \begin{cases} \text{PS}, & \text{PF} \ge 240 \\ 0, & \text{PF} < 240 \end{cases}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\text{PGN}\) | parameter group number | 1 |
| \(\text{EDP}\) | extended data page, bit 25 of the identifier | 1 |
| \(\text{DP}\) | data page, bit 24 of the identifier | 1 |
| \(\text{PF}\) | PDU format, bits 23–16 of the identifier | 1 |
| \(\text{PS}\) | PDU specific, bits 15–8 of the identifier | 1 |

In raw terms: shift right by eight, mask with 0x0003FFFF, and clear the low byte when PF is below 240; the source address is the low byte.

Worked example: 0x18EC6103 has PF 0xEC, below 0xF0, so it is PDU1, the PGN is 0x00EC00, and the destination is 0x61. With PF 0xF0 the same PS byte would be an extension: 0x18F00403 has PGN 0x00F004. The truth table lists six.

#### Transport capacity and the supervision bound

A transfer of \(S\) payload bytes is split into seven-byte packets because the sequence byte consumes the first byte of each frame:

$$
N = \left\lceil \frac{S}{7} \right\rceil, \qquad 9 \le S \le 1785, \qquad 1 \le N \le 255 .
$$

The lower bound keeps single-frame messages out of the protocol; the upper bound is \(255 \cdot 7\). The packet count must equal \(N\) exactly, and a mismatch is rejected as `bad_size`. A 400-byte group therefore has 58 packets, the last carrying one byte.

Under T1 supervision the completion time is bounded even when the sender stalls between packets. If every gap is at most \(T_1\), then

$$
T_{\text{complete}} \le (N - 1)\,T_1 + N\,t_{\text{frame}},
$$

where \(t_{\text{frame}}\) is the duration of one TP.DT frame.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(S\) | announced payload size | byte |
| \(N\) | number of TP.DT packets | 1 |
| \(T_1\) | maximum gap between consecutive TP.DT frames | ms |
| \(t_{\text{frame}}\) | duration of one TP.DT frame | ms |
| \(T_{\text{complete}}\) | worst-case completion time under T1 supervision | ms |

A fully loaded extended frame at 250 kbit/s occupies 131 bit times, about 524 µs, so 1785 bytes complete inside \(254 \cdot 750\,\text{ms} + 255 \cdot 0.524\,\text{ms} \approx 190.6\,\text{s}\), and a 17-byte identification group inside \(2 \cdot 750\,\text{ms} + 3 \cdot 0.524\,\text{ms} \approx 1.502\,\text{s}\). The buffer cost follows: each session needs 1785 payload bytes plus metadata, and the table holds two.

#### Contention timing

Let \(W = 250\,\text{ms}\) be the claim window, used once before the first transmission and once after each transmission. A node that loses \(k\) rounds and is arbitrary-capable reaches its claimed state after

$$
T_{\text{claim}}(k) = 2W + kW, \qquad 0 \le k \le 253 .
$$

The first attempt costs 500 ms: one window to observe, one to be observed. Each subsequent address costs one more window. The attempt counter stops at 253, so even a pathological bus converges inside \(2W + 253W = 63.75\,\text{s}\), which is why the machine runs in constant time per frame and needs no history.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(W\) | claim observation window | ms |
| \(k\) | number of lost contention rounds | 1 |
| \(T_{\text{claim}}\) | time from power-up to claimed or cannot-claim | ms |

The window is long relative to the wire. An eight-byte claim frame is about 524 µs at 250 kbit/s, so 250 ms holds roughly 477 claim frames; a contender cannot hide inside the window, and the power-up delay cannot be mistaken for an idle bus. The window is three orders of magnitude above the frame, so correctness does not depend on clock alignment between nodes.

#### SPN scaling and the shift error

An SPN's engineering value is an affine function of the raw integer, carried in integer milli-units:

$$
v_{\text{milli}} = r_{\text{milli}} \cdot \text{raw} + o_{\text{milli}} .
$$

For SPN 190 the resolution is 0.125 rpm per count and the offset is zero, so \(r_{\text{milli}} = 125\) and 11 822 counts scale to \(125 \cdot 11\,822 = 1\,477\,750\) milli-rpm, or 1477.750 rpm.

Now let the signal begin at payload byte \(b\) and be two bytes wide, little-endian: \(\text{raw} = P[b] + 256\,P[b+1]\). A reader that decodes frame offset \(b\) of a TP.DT frame instead reads frame bytes \(b\) and \(b+1\), which are payload bytes \(b-1\) and \(b\), because index 0 is the sequence number. Its value is \(\text{raw}' = P[b-1] + 256\,P[b]\), and the error is

$$
\text{raw}' - \text{raw} = P[b-1] - P[b] + 256\left(P[b] - P[b+1]\right) .
$$

For Genset 12, \(b = 3\) with \(P = \{0x00, 0x2E, 0x2E\}\) around it, so the error is \(0x00 - 0x2E = -46\) counts: 11 776 counts, 1472.000 rpm against a true 1477.750, a shift of 5.75 rpm or 0.389 percent. When the signal crosses a packet boundary the second term stops vanishing: a reader that concatenates frames reads the next frame's sequence number in the high half, so the error becomes \(256(\text{seq} - P[b+1])\) and changes at every packet.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(v_{\text{milli}}\) | engineering value in milli-units | milli-rpm |
| \(r_{\text{milli}}\) | resolution in milli-units per count | milli-rpm/count |
| \(o_{\text{milli}}\) | offset in milli-units | milli-rpm |
| \(\text{raw}\) | raw value assembled from payload bytes \(b\) and \(b+1\) | count |
| \(\text{raw}'\) | value a pre-reassembly reader assembles from frame bytes \(b\) and \(b+1\) | count |

### Pattern Recognition

| Cue in the symptom | Mechanism to inspect |
|:--|:--|
| A signal is wrong by a small constant, only for PGNs longer than eight bytes | Pre-reassembly decode; recompute the payload offsets from the TP.DT frame including the sequence byte |
| A signal wanders for some frames and is stable for others | Signal crosses a packet boundary before reassembly; the sequence byte has entered the value |
| Engineering units are correct but the magnitude is off by a constant factor | SPN resolution applied before reassembly, or a PDU1/PDU2 PGN mismatch selecting the wrong signal definition |
| A 17-byte PGN never arrives, and no error is logged | Acceptance filters dropped PGN 0x00EC00/0x00EB00; the session never opened, so no gate ever fired |
| Two identities transmit from one source address | Claim FSM never terminates; check the 250 ms windows, the re-arm condition, and the arbitrary-capable bit |
| A node transmits from address 254 | It lost contention with a fixed NAME; that is legal only as Cannot Claim, and nothing else may transmit from the null address |
| A transport transfer dies mid-message with no bus fault | A sequence gap or a T1 expiry destroyed the session; the sender must re-announce, and the receiver must not patch |
| A DM1 fault code has a plausible SPN but an impossible FMI | Fields read from the wrong base; check lamp bytes and the four-byte code alignment, and check that DM1 was not decoded against DM2 |

### Structured Diagrams & Register Maps

The address-claim state machine labels every edge with `event / action`:

```
  idle
   │ begin(preferred) / state = waiting, timer = 250 ms
   ▼
  waiting
   │ tick() and timer expires / send Address Claimed, timer = 250 ms
   ▼
  claiming
   │
   ├── on_claim(same address, lower NAME) / lose()
   │      ├── arbitrary-capable and attempts < 253
   │      │      → address + 1, state = claiming, timer = 250 ms,
   │      │        action = send_claim
   │      └── otherwise
   │             → address = 254, state = cannot_claim,
   │               action = send_cannot_claim  (terminal)
   │
   └── tick() and timer expires / state = claimed, action = use_address
```

The two transport transfers, with the handshake direction marked:

```
BAM (broadcast)                        RTS/CTS (point-to-point)
sender ──▶ bus ──▶ receiver           sender ──▶ bus ──▶ receiver
  │ TP.CM 0x20 ───────────▶ open        │ TP.CM 0x10 ───────────▶ open
  │ TP.DT 1 ───────────────▶ bytes 0-6  │ ◀───────────── TP.CM 0x11 CTS(count, next)
  │ TP.DT 2 ───────────────▶ bytes 7-13 │ TP.DT n to n+c-1 ─────▶ c × 7 bytes
  │ TP.DT 3 ───────────────▶ bytes 14-N │ ◀───────────── TP.CM 0x11 CTS(next window)
  │ receiver assembles;                 │ TP.DT last ───────────▶ complete
  │ no acknowledgement                  │ ◀───────────── TP.CM 0x13 EOMA
```

The 29-bit identifier layout, with addresses shown in hexadecimal:

| Bits | Field | Width | Meaning |
|:--|:--|:--|:--|
| 28–26 | Priority | 3 | Arbitration rank; lower value wins the bus |
| 25 | EDP | 1 | Extended data page; 0 in J1939-21 |
| 24 | DP | 1 | Data page; PGN bit 16 |
| 23–16 | PF | 8 | PDU format; `PF < 0xF0` selects PDU1 |
| 15–8 | PS | 8 | Destination (PDU1) or group extension (PDU2) |
| 7–0 | SA | 8 | Source address; 0xFE null, 0xFF global, 0x00–0xFD usable |

PGN extraction truth table:

| Identifier | EDP | DP | PF | PS | Format | PGN | Destination |
|:--|:--|:--|:--|:--|:--|:--|:--|
| `0x18EEFF03` | 0 | 0 | 0xEE | 0xFF | PDU1 | `0x00EE00` | global |
| `0x18EC6103` | 0 | 0 | 0xEC | 0x61 | PDU1 | `0x00EC00` | 0x61 |
| `0x18EBFF03` | 0 | 0 | 0xEB | 0xFF | PDU1 | `0x00EB00` | global |
| `0x18F00403` | 0 | 0 | 0xF0 | 0x04 | PDU2 | `0x00F004` | global |
| `0x0CF00403` | 0 | 0 | 0xF0 | 0x04 | PDU2 | `0x00F004` | global |
| `0x18FECA03` | 0 | 0 | 0xFE | 0xCA | PDU2 | `0x00FECA` | global |

TP.CM payload layout; every row is byte 1 through byte 8 of the eight-byte frame:

| Byte | BAM `0x20` | RTS `0x10` | CTS `0x11` | EOMA `0x13` | ABORT `0xFF` |
|:--|:--|:--|:--|:--|:--|
| 1 | control | control | control | control | control |
| 2 | size LSB | size LSB | count | size LSB | reason |
| 3 | size MSB | size MSB | next seq | size MSB | 0xFF |
| 4 | packets | packets | 0xFF | packets | 0xFF |
| 5 | 0xFF | max per CTS | 0xFF | 0xFF | 0xFF |
| 6 | PGN LSB | PGN LSB | PGN LSB | PGN LSB | PGN LSB |
| 7 | PGN mid | PGN mid | PGN mid | PGN mid | PGN mid |
| 8 | PGN MSB | PGN MSB | PGN MSB | PGN MSB | PGN MSB |

The four-byte diagnostic trouble code, least significant byte first:

| Byte | Bits | Field |
|:--|:--|:--|
| 1 | 7–0 | SPN[7:0] |
| 2 | 7–0 | SPN[15:8] |
| 3 | 7–5 | SPN[18:16] |
| 3 | 4–0 | FMI |
| 4 | 7 | CM |
| 4 | 6–0 | OC |

### Implementation — Verified C++20

The header defines four types and one rule. `TransportProtocol` is the session machine: a fixed two-entry table keyed by source address; `open_session` validates the size and packet count before touching the table; `on_data` copies seven bytes from frame index 1 only after the sequence byte matches. Incomplete frames return `TpEventKind::none`; the packet that reaches the announced size closes the session and reports `complete`. `on_tick` adds elapsed time to every session and destroys any session quiet past T1, which is how a stalled sender frees its slot without a garbage collector. `J1939Stack` routes the transport PGNs into the reassembler, returns `premature_dispatch` for an application PGN from a source with an open session for that PGN, and refuses Software ID and Vehicle ID as single frames. `AddressClaimer` is the contention machine with the 250 ms windows, the unsigned NAME comparison, and the arbitrary-capable branch. `DmMessage` checks the PGN first, then decodes the lamp bytes and the fixed fault table.

Two design choices deserve attention. The span from `Delivery` points into the stack's own storage: a single frame is copied into `single_frame_`, and a reassembled message points into the session buffer, so it survives the producing expression. Every fallible operation returns `Expected` and is `[[nodiscard]]`, so a caller that ignores `premature_dispatch` or `bad_sequence` gets a warning instead of a silently shifted signal.

`open_session()` validates the announced size against the 7-byte packet rule before it allocates a slot. It reuses a slot only for the same source and PGN; a second PGN from the same source is `duplicate_session`, not a silent overwrite.

```cpp
@@EXCERPT:code/include/proto/ch15_j1939_stack.hpp:452:491@@
```

`on_data()` is the sequence gate. A frame whose sequence byte is not the next expected packet destroys the session instead of patching the gap.

```cpp
@@EXCERPT:code/include/proto/ch15_j1939_stack.hpp:545:567@@
```

`J1939Stack::on_frame` routes the two transport PGNs into the reassembler and refuses any application PGN from a source with an open session for that PGN. A completed transfer is the only path that produces a delivered message, and a single frame is copied before its span escapes.

```cpp
@@EXCERPT:code/include/proto/ch15_j1939_stack.hpp:623:662@@
```

`DmMessage::decode` checks the PGN before it reads a byte. The 19-bit SPN straddles bytes 0, 1, and the top three bits of byte 2; the FMI is the low five bits of byte 2, and the conversion method is the top bit of byte 3.

```cpp
@@EXCERPT:code/include/proto/ch15_j1939_stack.hpp:746:780@@
```

The test excerpt is the dispatch gate in action: a 12-byte status block is announced by BAM, the first data frame leaves the transfer incomplete, and a single-frame copy of the same PGN is refused with `premature_dispatch` while an unrelated EEC1 frame is still delivered. Completion then produces the 12-byte payload, and the naive decode of the raw TP.DT frame is shown wrong by 0x2E00 against 0x2E2E.

```cpp
@@EXCERPT:code/tests/test_ch15.cpp:406:445@@
```

**Footprint.** `AddressClaimer` is 16 bytes: the NAME, address, state, 16-bit timer, and attempt counter. `TransportProtocol` is 3608 bytes, dominated by two sessions of 1785 payload bytes plus metadata; the two-session bound is the J1939-21 concurrency requirement, not a tuning knob. `J1939Stack` adds eight bytes of single-frame storage, for 3616 bytes, and the test asserts it stays within 4 KiB. `DmMessage` is 40 bytes with its four-code table, and a trouble code is eight bytes. No type allocates, so SRAM cost is fixed at compile time.

**Cost.** Per frame, `J1939Stack::on_frame` performs one PGN extraction, a two-entry scan, and one dispatch or a seven-byte copy. A complete transfer of \(N\) packets copies at most seven bytes per packet, \(N\) times; there is no sorting, search, or allocation. `AddressClaimer` handles each event with a fixed sequence of comparisons, and `DmMessage::decode` scans at most four fault entries.

**MISRA C++:2023 rationale.** Every narrowing conversion is explicit: `static_cast<u8>` at the sequence boundary, `static_cast<u16>` for offset arithmetic, and `static_cast<u32>` before the shifts that build identifiers and extract fields. There is no pointer arithmetic beyond indexing fixed arrays, no `reinterpret_cast`, no bit-field, no exception, no RTTI, and no virtual dispatch. Constants are named (`kGlobalAddress`, `kTpBam`) rather than written as literals, and response frames are produced by `make_cts`, `make_eoma`, and `make_abort`, so the wire layout has one definition. The sizes 8, 7, 9, 240, 250, and 1785 are named. Fallible operations return `Expected` and are `[[nodiscard]]`, so an unchecked failure is a compile-time warning.

### Lab 1 — Guided: Decode a PGN and its SPNs

Work with the six identifiers in the truth table. For each, extract priority, PF, PS, source, and destination by hand, decide PDU1 or PDU2 from PF, and compute the PGN with the formula. Check your answers against `pgn_from_id`, `source_address`, and `destination_address` by compiling a five-line program against the header, and confirm that 0x18F00403 and 0x0CF00403 both produce 0x00F004. Then locate SPN 190 in EEC1 at payload bytes 3 and 4, set the raw value to 12 000 counts, and confirm `scale_spn` returns 1 500 000 milli-rpm. Run the chapter test:

```bash
g++ -std=c++20 -Wall -Wextra -Werror -pedantic -Wconversion \
    -Wsign-conversion -Wshadow -Wundef -fno-exceptions -fno-rtti \
    -Icode/include -Icode/tests code/tests/test_ch15.cpp -o /tmp/test_ch15
/tmp/test_ch15
```

The expected output is `test_ch15: ok`. Then break the invariant deliberately: change the PDU2 branch of the shared decoder, or the payload index in the test from 3 to 2, and confirm the test fails. A test that still passes is not testing the rule.

### Lab 2 — Independent: Build the TP.CM reassembly

Write a small transmitter on top of the header: given a 12-byte payload and a transported PGN, emit a BAM announcement and two TP.DT frames. Feed the frames into `TransportProtocol` and record each event. The first opens the session, the second returns `TpEventKind::none`, and only the last returns `complete` with the announced length. Compare the reassembled bytes with the source payload byte for byte.

Then inject three faults, one at a time. Reorder the data frames and show `bad_sequence`, plus `no_session` for a third frame. Fill the table with two sources and show `table_full`. Let a session idle for 751 ms and show that `on_tick` reports an abort and frees the slot. The deliverable is a test that fails if any protection is removed, plus a paragraph on why patching a sequence gap produces the Genset 12 error.

### Lab 3 — Challenge: Stress the address-claim state machine

Build two `AddressClaimer` instances with different NAMEs, both preferring 0x80, and run their ticks against each other's claims in a deterministic order. Sweep the order and confirm the lower NAME always ends claimed at 0x80, whether it transmits first or second, and that the higher NAME ends at the next address if arbitrary-capable or at `cannot_claim` with address 254 otherwise. Give both the same NAME and show `duplicate_name` instead of an invented winner.

Extend the harness to prove the terminal-state property: after a fixed NAME loses, send it a thousand ticks over ten simulated seconds and a hundred competing claims, and assert it never produces `send_claim` again. The check must fail if the re-arm condition fires on any received frame, the exact defect from the incident. The deliverable is a timestamped state-transition trace and assertions covering every edge of the diagram.

### Common Pitfalls

::: {.pitfall title="Decoding transport frames as application data"}
A TP.DT frame has a PGN, a source, and eight bytes, so it looks like an application frame. It is not one: index 0 is the sequence number and the payload starts at index 1, so a decoder that reads the frame shifts every field by one. The symptom is a small, constant, plausible error, as on Genset 12, or a wandering value across a packet boundary. The fix is structural: route 0x00EC00 and 0x00EB00 to the reassembler and let the gate refuse the transported PGN until complete.
:::

::: {.pitfall title="Assuming a PGN fits in one frame"}
Most groups are short. Software ID, Vehicle ID, and any proprietary block beyond eight bytes arrive through the transport protocol; a receive path that treats the first frame as the message stores a truncated record with no error. The mirror image is a PGN defined as multi-frame refused as a single frame. One gate covers both: it refuses the transported PGN while a session is open and refuses the fixed multi-frame PGNs even with no session.
:::

::: {.pitfall title="Re-arming the claim window on unrelated traffic"}
The observation window ends a claim only when a competing claim for the same address arrives. A machine that re-arms on every received frame never sees its window expire, never accepts the loss, and keeps transmitting. The terminal states are structural: `cannot_claim` has no outgoing edge, and an arbitrary-capable NAME advances explicitly. If a node retransmits after losing, the defect is the transition condition, not the timer value.
:::

::: {.pitfall title="Folding PS into a PDU1 PGN"}
PS is a destination in PDU1 and a group extension in PDU2. A decoder that always includes it turns a global claim into PGN 0x00EEFF instead of 0x00EE00; one that never includes it turns DM1 into 0x00FE00 instead of 0x00FECA. Both mistakes select signal definitions that do not exist, and both pass a range check. The format test is one comparison, `PF < 240`, and it must happen before the PGN indexes anything.
:::

### Chapter Summary

J1939 is a layered contract, and the layers fail differently. The identifier layer decides the parameter group and whether its last byte is a destination or extension. The transport layer assembles groups that do not fit, checks sequence numbers, and supervises the gap with T1 so a stalled transfer cannot hold a slot. The network management layer decides which node owns which address, compares NAMEs, and terminates at an address or at Cannot Claim. The application layer decodes only after the lower layers establish completeness.

`TransportProtocol` opens, validates, and destroys sessions in a fixed two-entry table; `J1939Stack` refuses premature dispatch and fixed multi-frame groups; `AddressClaimer` runs contention to a terminal state; `DmMessage` checks the PGN before any field. The test proves both directions: a naive 1472.000 against a true 1477.750, a gap that destroys a session rather than patching it, and a losing claim that stays silent. An application parameter group is handled only when its complete payload is present; everything here makes that sentence true at run time.

### Exercises

#### Exercise 1

Decompose 0x18EEFF03, 0x18EC6103, 0x18EBFF03, 0x18F00403, 0x0CF00403, and 0x18FECA03 into priority, EDP, DP, PF, PS, source, format, PGN, and destination. State whether PS belongs to each PGN and compute it with the formula. Then explain why 0x18EEFF03 and 0x18F0EE03 differ although their PF and PS bytes are exchanged.

#### Exercise 2

A proprietary group is 400 bytes. Compute its packet count, worst-case completion under T1 at 250 kbit/s (a TP.DT frame is 131 bit times), and the bytes in its final packet. Repeat for 16 bytes and explain why it still needs the transport protocol. What is the largest payload that completes in under 30 s if every inter-packet gap is exactly 500 ms?

#### Exercise 3

A fixed NAME claims 0x90 and, during the window, observes a claim for 0x90 with a lower NAME. List the legal next states and actions, explain why claiming 0x91 is not among them, and compute when Cannot Claim is transmitted if the loss occurs 120 ms into the window. Repeat for an arbitrary-capable NAME losing at the same instant.

#### Exercise 4

Decode the single-frame DM1 payload 0x30, 0x00, 0xBE, 0x00, 0x04, 0x03, 0xFF, 0xFF: report both lamp bytes and the full DTC, showing the 19-bit SPN extraction. Then decode 0x00, 0x00, 0x10, 0x00, 0x8C, 0x85, 0xFF, 0xFF and state what changes. Finally, explain what `DmMessage::decode` returns for each against PGN 0x00FECB and why.

#### Exercise 5

A host test asserts 1 477 750 milli-rpm for a 12-byte status block, but a build without the dispatch gate reports 1 472 000. Find the relationship between the numbers, identify the byte the broken path misreads, and write the corrected `CHECK`. Then explain why the same defect produces wild values, not small ones, when the signal moves to payload bytes 6 and 7, and add the check that detects it.

### Connections

Chapter 12's FDCAN controller delivers eight-byte frames from its RX FIFO; this chapter turns fragments into parameter groups, and its filter rule requires PGNs 0x00EC00 and 0x00EB00 to reach software even when the application only consumes EEC1 and DM1. Chapter 11's bit timing sets the frame time in the supervision bound: a TP.DT frame is about 524 µs, so the 750 ms T1 window is three orders of magnitude above it and the machine compares windows, not bit clocks. Chapter 13's gatekeeper decides when a node may return after bus-off; a session that expires during recovery must be re-announced, and the fixed table bounds that recovery. Chapter 14's signal database defines the resolution and offset that `scale_spn` applies; its endianness and start-bit rules feed the payload offsets here, and the 0.125 rpm per count for SPN 190 is applied after reassembly.

Chapter 16 builds the same shape for CANopen, where the object dictionary replaces PGN/SPN and SDO segmentation replaces the transport protocol; the completeness invariant is protocol-independent. Chapter 17's ISO-TP engine segments a payload with its own flow-control handshake; its block-size and separation-time rules are the ISO 15765 answer to the problem solved here with BAM and RTS/CTS.