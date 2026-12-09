### Chapter 15 — SAE J1939 Stack

The five exercises are worked in the order they appear in the chapter. Each
solution states the computation, the result, and the engineering consequence.
The notation follows the chapter: \(id\) is the 29-bit identifier,
\(\mathrm{PGN}\) the parameter group number, \(S\) the announced payload size,
\(N\) the number of TP.DT packets, and \(W = 250\) ms the claim window.

#### Exercise 1 — Decompose the identifiers and apply the PDU rules

The fields are extracted with shifts and masks. Priority is bits 28–26, EDP is
bit 25, DP is bit 24, PF is byte 2, PS is byte 1, and the source address is
byte 0:

$$
\mathrm{Priority} = \left\lfloor \frac{id}{2^{26}} \right\rfloor, \qquad
\mathrm{PF} = (id \gg 16) \mathbin{\&} \mathtt{0xFF}, \qquad
\mathrm{PS} = (id \gg 8) \mathbin{\&} \mathtt{0xFF}, \qquad
\mathrm{SA} = id \mathbin{\&} \mathtt{0xFF}.
$$

The PGN is the page bits and the format byte, plus the specific byte only when
the format selects PDU2:

$$
\mathrm{PGN} = 256\,\mathrm{PF} + 65536\,\mathrm{DP}
+ 131072\,\mathrm{EDP} + 256\,\mathrm{PS} \cdot [\mathrm{PF} \ge 240].
$$

The six identifiers decode as follows. Destination is meaningful only in PDU1;
a PDU2 frame is a broadcast and PS belongs to the PGN.

| Identifier | Priority | EDP | DP | PF | PS | SA | Format | PGN | Destination |
|:--|--:|--:|--:|--:|--:|--:|:--|:--|:--|
| `0x18EEFF03` | 6 | 0 | 0 | 0xEE | 0xFF | 0x03 | PDU1 | `0x00EE00` | global `0xFF` |
| `0x18EC6103` | 6 | 0 | 0 | 0xEC | 0x61 | 0x03 | PDU1 | `0x00EC00` | `0x61` |
| `0x18EBFF03` | 6 | 0 | 0 | 0xEB | 0xFF | 0x03 | PDU1 | `0x00EB00` | global `0xFF` |
| `0x18F00403` | 6 | 0 | 0 | 0xF0 | 0x04 | 0x03 | PDU2 | `0x00F004` | global |
| `0x0CF00403` | 3 | 0 | 0 | 0xF0 | 0x04 | 0x03 | PDU2 | `0x00F004` | global |
| `0x18FECA03` | 6 | 0 | 0 | 0xFE | 0xCA | 0x03 | PDU2 | `0x00FECA` | global |

The arithmetic for the first row is \(256 \cdot 0xEE = 60\,928 = 0xEE00\) with
no PS term, because PF 0xEE is below 240. The EEC1 rows give
\(256 \cdot 0xF0 + 0x04 = 0xF004\), and the DM1 row gives
\(256 \cdot 0xFE + 0xCA = 0xFECA\). The last two rows show that priority and
PS are independent of the PGN field: 0x18F00403 and 0x0CF00403 are the same
group at different arbitration ranks.

The comparison pair is `0x18EEFF03` and `0x18F0EE03`. The first has PF 0xEE,
below 240, so PS 0xFF is a destination and the PGN is `0x00EE00`. The second
has PF 0xF0, at or above 240, so PS 0xEE is a group extension and the PGN is
`0x00F0EE`. Exchanging the PF and PS bytes is not a cosmetic difference; the
format test decides whether those eight bits belong to the destination or to
the parameter group, and the two results match different signal definitions.

#### Exercise 2 — Packet count and the supervision bound

A transfer of \(S\) payload bytes is split into seven-byte packets, because the
sequence number consumes the first byte of every TP.DT frame:

$$
N = \left\lceil \frac{S}{7} \right\rceil.
$$

For \(S = 400\), \(57 \cdot 7 = 399\), so \(N = 58\) and the final packet
carries

$$
400 - 57 \cdot 7 = 1
$$

byte. Under T1 supervision with a 750 ms maximum gap and a 524 µs frame time
at 250 kbit/s, the worst case is

$$
T_{\text{complete}} \le 57 \cdot 750 + 58 \cdot 0.524
= 42\,750 + 30.392 = 42\,780.392\ \text{ms},
$$

or 42.78 s. The dominant term is the supervision, not the wire: 57 gaps of
750 ms cost 42.75 s while the 58 frames cost 30 ms.

For \(S = 16\), \(N = 3\) and the final packet carries \(16 - 14 = 2\) bytes.
The bound is

$$
T_{\text{complete}} \le 2 \cdot 750 + 3 \cdot 0.524
= 1\,501.572\ \text{ms},
$$

or 1.502 s. The group still needs the transport protocol even though it
occupies only three short packets. The transport rule is not "a group that
needs more than two frames"; it is "a group longer than the eight-byte
single-frame limit". J1939-21 applies at \(S > 8\), and a 16-byte group that
bypassed TP.DT would be delivered as two unrelated frames with no way to
detect the truncation.

For the 30 s budget with every inter-packet gap exactly 500 ms, the bound is

$$
T_{\text{complete}} \le (N - 1) \cdot 500 + N \cdot 0.524.
$$

At \(N = 60\) the value is \(59 \cdot 500 + 31.44 = 29\,531.44\) ms, inside
30 s. At \(N = 61\) it is \(60 \cdot 500 + 31.964 = 30\,031.964\) ms, outside.
The largest payload is therefore \(60 \cdot 7 = 420\) bytes, whose last packet
is full.

| \(S\) | \(N\) | Final packet | Gap rule | \(T_{\text{complete}}\) |
|--:|--:|--:|:--|--:|
| 400 | 58 | 1 byte | T1, 750 ms | 42.78 s |
| 16 | 3 | 2 bytes | T1, 750 ms | 1.502 s |
| 420 | 60 | 7 bytes | 500 ms | 29.531 s |
| 421 | 61 | 1 byte | 500 ms | 30.032 s |

#### Exercise 3 — Claim loss 120 ms into the window

The timeline is measured from power-up. The node waits one window before its
first transmission, so the claim leaves at \(t = 250\) ms. The loss is observed
120 ms into the observation window, at

$$
t_{\text{loss}} = W + 120 = 250 + 120 = 370\ \text{ms}.
$$

A fixed NAME has bit 63 clear. It has no arbitrary-address capability and no
legal next address, so the only transition is

$$
\mathtt{send\_cannot\_claim}, \qquad
\mathtt{state} = \mathtt{cannot\_claim}, \qquad
\mathtt{address} = 254.
$$

Cannot Claim is transmitted at \(t = 370\) ms, the instant the loss is
observed, and the machine then stays silent. Address 254 is the null address;
nothing may transmit application data from it, and there is no edge from
`cannot_claim` back to `claiming`.

Claiming 0x91 is not among the legal next states for this node. The
next-address branch is guarded by the arbitrary-capable bit, and a fixed NAME
does not have it. J1939-81 gives the right to choose another address only to a
NAME that declares itself capable of arbitrary addresses; a fixed-function
NAME that could not keep its preferred address must go to the null address and
stay there. Legal is not the same as unused: 0x91 is a usable address in the
0–253 range, but this NAME may not claim it.

An arbitrary-capable NAME losing at the same instant re-claims immediately.
It computes the next candidate, wraps 254 and 255 to zero, and at \(t = 370\)
ms performs

$$
\mathtt{state} = \mathtt{claiming}, \qquad
\mathtt{address} = 0x90 + 1 = 0x91, \qquad
\mathtt{action} = \mathtt{send\_claim},
$$

with a fresh 250 ms window. If 0x91 is uncontested, the transition to
`claimed` happens at \(t = 370 + 250 = 620\) ms. If 0x91 is contested and lost,
the same branch runs again; the attempt counter stops at 253, so even a
pathological bus converges inside \(2W + 253W = 63.75\) s.

| Event | Fixed NAME | Arbitrary-capable NAME |
|:--|:--|:--|
| Claim 0x90 transmitted | \(t = 250\) ms | \(t = 250\) ms |
| Lower NAME observed | \(t = 370\) ms | \(t = 370\) ms |
| Immediate action | Cannot Claim, address 254 | Claim 0x91, fresh window |
| Terminal state | `cannot_claim` at 370 ms | `claimed` at 620 ms if uncontested |
| Further transmissions | none | claim 0x91 only |

#### Exercise 4 — Decode the two DM1 payloads

A DM1 payload starts with two lamp bytes, then one or more four-byte trouble
codes. Each code is a 19-bit SPN, a 5-bit FMI, a conversion-method bit, and a
7-bit occurrence count, least significant byte first. For the first payload
`0x30, 0x00, 0xBE, 0x00, 0x04, 0x03, 0xFF, 0xFF` the fields are

$$
\mathrm{SPN} = 0xBE + 256 \cdot 0x00
+ 65536 \cdot \left\lfloor \frac{0x04}{32} \right\rfloor = 190,
$$

$$
\mathrm{FMI} = 0x04 \mathbin{\&} \mathtt{0x1F} = 4, \qquad
\mathrm{OC} = 0x03 \mathbin{\&} \mathtt{0x7F} = 3, \qquad
\mathrm{CM} = 0x03 \gg 7 = 0.
$$

The lamp byte 0x30 is `0b0011_0000`: the red stop lamp pair is set and the
other three lamp pairs are off. The flash byte is zero, so none of the lamps
flashes. The two trailing bytes 0xFF, 0xFF are pad; the decoder computes
\((8 - 2) / 4 = 1\) code and does not parse them.

The second payload `0x00, 0x00, 0x10, 0x00, 0x8C, 0x85, 0xFF, 0xFF` widens the
SPN into the top three bits:

$$
\mathrm{SPN} = 0x10 + 256 \cdot 0x00
+ 65536 \cdot \left\lfloor \frac{0x8C}{32} \right\rfloor
= 0x10 + 4 \cdot 65536 = 262\,160,
$$

$$
\mathrm{FMI} = 0x8C \mathbin{\&} \mathtt{0x1F} = 12, \qquad
\mathrm{OC} = 0x85 \mathbin{\&} \mathtt{0x7F} = 5, \qquad
\mathrm{CM} = 0x85 \gg 7 = 1.
$$

The lamp bytes are now zero, so all lamps are off. The changes are: SPN 190 to
262 160, which no longer fits 16 bits; FMI 4 to 12; conversion method 0 to 1,
and occurrence count 3 to 5. A decoder that kept only 16 SPN bits would report
16 and select a different signal definition, which is why the extraction
takes the top three bits from byte 3 of the code.

Both payloads are decoded against PGN `0x00FECB`, the DM2 PGN. The message
carries PGN `0x00FECA`, so `DmMessage::decode` returns

$$
\mathtt{DmError::wrong\_pgn}
$$

for both, before reading a lamp byte or a fault field. DM1 and DM2 share one
payload layout; without the PGN check each would parse the other's bytes into
a plausible but different fault code. The check is one comparison of the
expected and the carried PGN, and it must precede every field extraction.

| Field | Payload A | Payload B |
|:--|--:|--:|
| Lamp status | 0x30, red stop lamp on | 0x00, all lamps off |
| Flash status | 0x00 | 0x00 |
| SPN | 190 | 262 160 |
| FMI | 4 | 12 |
| Conversion method | 0 | 1 |
| Occurrence count | 3 | 5 |
| Decode against DM2 | `wrong_pgn` | `wrong_pgn` |

#### Exercise 5 — The one-byte shift and the corrected check

The two values differ by 5 750 milli-rpm, and that difference is an exact
number of counts at the SPN 190 resolution:

$$
1\,477\,750 - 1\,472\,000 = 5\,750 = 46 \cdot 125.
$$

The correct raw value is assembled from payload bytes 3 and 4,

$$
\text{raw} = P[3] + 256\,P[4] = 0x2E + 256 \cdot 0x2E = 11\,822,
$$

and the broken value from payload bytes 2 and 3,

$$
\text{raw}' = P[2] + 256\,P[3] = 0x00 + 256 \cdot 0x2E = 11\,776.
$$

The broken path reads frame byte 3, which is payload byte 2, where the correct
path reads frame byte 4, which is payload byte 3. It has shifted every field
one byte toward the start of the frame because it treated the TP.DT sequence
number as payload. In the reassembled message the same bytes sit at payload
index 3 and 4, so the corrected check is

```cpp
const u32 correct_raw =
    static_cast<u32>(std::to_integer<u8>(done.value().message.data[3])) |
    (static_cast<u32>(std::to_integer<u8>(done.value().message.data[4]))
     << 8u);
CHECK(correct_raw == 0x2E2Eu);
CHECK(scale_spn(correct_raw, kEngineSpeedScale) == 1'477'750);
CHECK(scale_spn(naive_raw, kEngineSpeedScale) == 1'472'000);
```

The second and third checks are the mutation detector: if the payload offset
moves back to 2, the first check fails because the raw value becomes 0x2E00,
and the scaled value becomes 1 472 000. A test that asserted only
`scale_spn(naive_raw, kEngineSpeedScale) != 0` would pass on both paths.

At payload bytes 6 and 7 the shift becomes wild instead of small, because the
pair crosses a packet boundary. Payload byte 6 is the last payload byte of the
frame; in a reader that concatenates frames without stripping index 0, the
next frame's sequence number sits between payload bytes 6 and 7. The reader
therefore assembles

$$
\text{raw}' = P[6] + 256\,\text{seq}, \qquad
\text{raw} = P[6] + 256\,P[7],
$$

so the error is

$$
\text{raw}' - \text{raw} = 256(\text{seq} - P[7])
$$

counts. Each sequence step moves the value by 256 counts, which is
\(256 \cdot 125 = 32\,000\) milli-rpm, and the sequence number runs from 1 to
255, so the apparent speed can move by thousands of rpm between packets. With
\(P[6] = P[7] = 0x2E\), the reassembled value is 1 477 750 milli-rpm; a reader
that takes sequence 1 gets raw 0x012E = 302 counts = 37 750 milli-rpm, and one
that takes sequence 9 gets raw 0x092E = 2 350 counts = 293 750 milli-rpm. The
deltas 1 440 000 and 1 184 000 are both multiples of 32 000, which is the
signature of a sequence byte entering the value.

The check that detects it feeds the same payload bytes with two different
sequence numbers and asserts that the pre-reassembly decode changes while the
reassembled decode does not:

```cpp
CHECK(scale_spn(concatenated(1u), kEngineSpeedScale) == 37'750);
CHECK(scale_spn(concatenated(9u), kEngineSpeedScale) == 293'750);
CHECK(scale_spn(reassembled, kEngineSpeedScale) == 1'477'750);
CHECK(scale_spn(reassembled, kEngineSpeedScale)
      - scale_spn(concatenated(1u), kEngineSpeedScale) == 1'440'000);
```

A reader that strips the sequence number returns 1 477 750 for both sequence
values, so the first two checks fail on the broken path and the third passes
on both. This is the difference between a small constant shift and a wild
value: the small shift misreads one payload byte, and the wild one reads a
protocol counter as if it were signal data.