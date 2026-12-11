### Chapter 23 — PROFIBUS DP, PA

#### Exercise 1 — Largest SD2 frame inside the token rotation

Under this exercise's single-frame-per-station model, every station contributes
its token frame, the token-pass gap, one maximum SD2 frame, and the
synchronisation pause:

$$
T_{\text{TR}} = N\left(T_{\text{token}} + T_{\text{IDT2}}
                 + T_{\text{telegram}} + T_{\text{IDT}}\right).
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{TR}}\) | worst-case token rotation time | bit times |
| \(N\) | stations charged in the budget | stations |
| \(T_{\text{token}}\) | SD4 token frame | bit times |
| \(T_{\text{IDT2}}\) | token-pass idle gap | bit times |
| \(T_{\text{telegram}}\) | per-station telegram term (one SD2 frame) | bit times |
| \(T_{\text{IDT}}\) | synchronisation pause | bit times |

At 1.5 Mbit/s the token and pause are 33 bit times each and the token-pass gap
is 150, so the fixed cost per station is

$$
T_{\text{fixed}} = 33 + 150 + 33 = 216\ \text{bit times}.
$$

The target is \(T_{\text{TR}} \le 20{,}000\) with \(N = 32\), hence

$$
32\left(216 + T_{\text{telegram}}\right) \le 20{,}000,
\qquad
216 + T_{\text{telegram}} \le 625,
\qquad
T_{\text{telegram}} \le 409\ \text{bit times}.
$$

Each character is 11 bits on the wire, so the largest whole number of bytes is

$$
L_{\text{frame}} = \left\lfloor \frac{409}{11} \right\rfloor = 37\ \text{bytes},
$$

because \(37 \times 11 = 407\) and \(38 \times 11 = 418\). An SD2 frame carries
three address/function bytes and six framing bytes, so

$$
L_{\text{PDU}} = L_{\text{frame}} - 9 = 37 - 9 = 28\ \text{bytes}.
$$

The length byte for that frame is \(L_E = 28 + 3 = 31 = 0x1F\), and the frame
has \(L_E + 6 = 37\) bytes. The boundary is sharp:

| Frame bytes | PDU bytes | \(L_E\) | Telegram bits | \(T_{\text{TR}}\) bits | Result |
|--:|--:|--:|--:|--:|:--|
| 37 | 28 | 31 | 407 | \(32 \times 623 = 19{,}936\) | fits |
| 38 | 29 | 32 | 418 | \(32 \times 634 = 20{,}288\) | exceeds by 288 |

The largest admissible SD2 frame is therefore **37 bytes**, carrying a
**28-byte PDU**. The first failing size is **38 bytes**, which would need
20,288 bit times and overruns the 20,000-bit contract.

#### Exercise 2 — Decode \(0x7D\) and encode the replies

Write the byte in binary and assign the fields from the request layout:

| Bit | 7 | 6 | 5 | 4 | 3 | 2 | 1 | 0 |
|:--|:--:|:--:|:--:|:--:|:--:|:--:|:--:|:--:|
| \(0x7D\) | 0 | 1 | 1 | 1 | 1 | 1 | 0 | 1 |

| Bits | Field | Value | Meaning |
|:--|:--|:--|:--|
| 7 | reserved | 0 | zero in both directions |
| 6 | direction | 1 | request telegram |
| 5 | FCB | 1 | frame count bit set |
| 4 | FCV | 1 | frame count valid |
| 3 to 0 | function | \(0xD\) | SRD high |

Bit 7 is the reserved zero, and bit 6 is 1, which marks a request rather than
a response. Bit 5 is the frame-count bit and bit 4 is the frame-count-valid
bit, so both are set. The low nibble \(0xD\) is SRD high: send and request data
at high priority. Thus \(0x7D\) is a **request**, with **FCB = 1**,
**FCV = 1**, and function **SRD high**.

A response also keeps bit 7 at 0 and clears bit 6. Bits 5 and 4 then carry the
station status, and bits 3 to 0 carry the response code. For a slave (status
00) that returns data low (code \(0x8\)):

$$
\text{FC}_{\text{DL}} = 0000\,1000_2 = 0x08.
$$

The complete byte is \(0x08\): response, slave, data low.

A Request FDL Status reply uses the same response layout but keeps the OK
response code \(0x0\) and places the answer in the station-status field:

| Station status | Meaning | Response byte |
|:--|:--|:--|
| 00 | slave | \(0x00\) |
| 01 | master not ready | \(0x10\) |
| 10 | master ready without token | \(0x20\) |
| 11 | master ready in token ring | \(0x30\) |

A master that is ready in the ring therefore answers with **\(0x30\)**. The
station status sits in bits 5 and 4, not in the response code, so the reply
must not be confused with a data response such as \(0x08\).

#### Exercise 3 — Validate an SD2 frame and change one PDU byte

Lay the received bytes out by offset:

| Offset | Field | Value | Check |
|--:|:--|:--|:--|
| 0 | SD2 | \(0x68\) | start delimiter |
| 1 | LE | \(0x07\) | DA + SA + FC + PDU |
| 2 | LEr | \(0xF8\) | complement of LE |
| 3 | SD2 | \(0x68\) | repeated start delimiter |
| 4 | DA | \(0x05\) | destination 5 |
| 5 | SA | \(0x01\) | source 1 |
| 6 | FC | \(0x5D\) | SRD high, FCB = 0, FCV = 1 |
| 7 | PDU 0 | \(0x11\) | payload |
| 8 | PDU 1 | \(0x22\) | payload |
| 9 | PDU 2 | \(0x33\) | payload |
| 10 | PDU 3 | \(0x44\) | payload |
| 11 | FCS | \(0x0D\) | arithmetic sum |
| 12 | ED | \(0x16\) | end delimiter |

The length byte counts DA, SA, FC, and the four payload bytes:

$$
L_E = 1 + 1 + 1 + 4 = 7 = 0x07.
$$

Its complement is

$$
L_{Er} = 0xFF \oplus 0x07 = 0xF8,
$$

which matches byte 2. The PDU length is \(L_E - 3 = 4\), and the total frame
length is

$$
L_{\text{frame}} = L_E + 6 = 7 + 6 = 13\ \text{bytes},
$$

which matches the thirteen bytes received. The final byte is \(0x16\), so the
end delimiter is correct. The FCS covers DA through the last PDU byte:

$$
\text{FCS} = \left(0x05 + 0x01 + 0x5D + 0x11 + 0x22 + 0x33 + 0x44\right)
             \bmod 256.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\text{FCS}\) | frame check sequence | byte |
| \(0x05\) | DA | byte |
| \(0x01\) | SA | byte |
| \(0x5D\) | FC | byte |
| \(0x11, 0x22, 0x33, 0x44\) | PDU bytes | byte |
| \(256\) | arithmetic modulus | 1 |

The sum is

$$
5 + 1 + 93 + 17 + 34 + 51 + 68 = 269 = 0x10D,
$$

whose low byte is \(0x0D\), exactly the received FCS. The frame is **valid**.

If the last PDU byte changes from \(0x44\) to \(0x45\), the sum increases by
one:

$$
269 + 1 = 270 = 0x10E,
\qquad
\text{FCS}_{\text{new}} = 0x0E.
$$

The length bytes, addresses, function code, and end delimiter are unchanged.
Only the FCS at offset 11 changes, from \(0x0D\) to \(0x0E\).

#### Exercise 4 — Rotation at 500 kbit/s and the station limit

Insert \(N = 16\), \(T_{\text{telegram}} = 400\), and the fixed 33/150/33 gaps
into the rotation formula:

$$
T_{\text{TR}} = 16\left(33 + 150 + 400 + 33\right)
             = 16 \times 616
             = 9{,}856\ \text{bit times}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{TR}}\) | measured worst-case rotation | bit times |
| \(16\) | stations charged in the budget | stations |
| \(33\) | token frame and synchronisation pause, each | bit times |
| \(150\) | token-pass idle gap | bit times |
| \(400\) | per-station telegram term | bit times |
| \(616\) | per-station cost | bit times |

At 500 kbit/s one bit lasts

$$
t_{\text{bit}} = \frac{1}{500{,}000}\ \text{s} = 2\ \mu\text{s}.
$$

Thus

$$
T_{\text{TR}} = 9{,}856 \times 2\ \mu\text{s}
             = 19{,}712\ \mu\text{s}
             = 19.712\ \text{ms}.
$$

The target rotation is 20,000 bit times, or 40.000 ms. The margin is

$$
T_{\text{margin}} = 20{,}000 - 9{,}856 = 10{,}144\ \text{bit times},
$$

which is

$$
10{,}144 \times 2\ \mu\text{s} = 20{,}288\ \mu\text{s}
= 20.288\ \text{ms}.
$$

The maximum station count is the largest integer \(N\) with
\(616N \le 20{,}000\):

$$
N_{\max} = \left\lfloor \frac{20{,}000}{616} \right\rfloor = 32,
$$

because

$$
32 \times 616 = 19{,}712 \le 20{,}000,
\qquad
33 \times 616 = 20{,}328 > 20{,}000.
$$

The limit is **32 stations**. It does not change when the baud rate changes
because the target \(T_{\text{TRR}}\) and every term in \(T_{\text{TR}}\) are
specified in bit times. Changing the baud rate scales the bit duration and
therefore scales both the achieved rotation and the target by the same factor;
the ratio \(T_{\text{TR}}/T_{\text{TRR}}\), and hence the station count, is
unchanged. A target specified in milliseconds instead would not have this
property: at a higher baud rate the same millisecond budget would contain more
bit times and admit more stations.

#### Exercise 5 — A wrong FCS span in the SD2 decoder

The correct SD2 decoder starts the FCS at offset 4, the DA byte, and covers
exactly \(L_E\) bytes:

```cpp
if (fcs(bytes.subspan(4U, static_cast<usize>(le))) !=
    bytes[total - 2U]) {
  return unexpected(FieldbusError::fcs_mismatch);
}
```

The proposed decoder changes only the start offset:

```cpp
if (fcs(bytes.subspan(0U, static_cast<usize>(le))) !=
    bytes[total - 2U]) {
  return unexpected(FieldbusError::fcs_mismatch);
}
```

For the worked 12-byte frame

```text
68 06 F9 68 03 02 5D 01 02 03 68 16
```

the two spans are:

| Span | Indices | Bytes | Sum | Low byte |
|:--|:--|:--|--:|--:|
| correct | 4 through 9 | `03 02 5D 01 02 03` | 104 | \(0x68\) |
| buggy | 0 through 5 | `68 06 F9 68 03 02` | 468 | \(0xD4\) |

The stored FCS is \(0x68\), so the buggy decoder compares \(0xD4\) with
\(0x68\) and returns **`FieldbusError::fcs_mismatch`**.

Only the SD2 branch uses the offset 4. SD1 computes its FCS over
`subspan(1U, 3U)`, SD3 over `subspan(1U, 11U)`, and SD4 carries no FCS at all.
Changing the SD2 literal therefore leaves SD1, SD3, and SD4 decoding correctly.
Every SD2 frame produced by the correct encoder will normally fail the wrong
span, although a particular byte pattern can make the two sums collide modulo
256; the test must pin a concrete frame rather than rely on the error alone.

A host-test check that distinguishes the implementations encodes the canonical
frame and requires the decoder to accept it:

```cpp
ProfibusFrame frame{};
frame.kind = ProfibusFrameKind::sd2;
frame.da = 0x03U;
frame.sa = 0x02U;
frame.fc = 0x5DU;
frame.length = 3U;
frame.data[0] = 0x01U;
frame.data[1] = 0x02U;
frame.data[2] = 0x03U;

const Expected<ProfibusWire, FieldbusError> encoded =
    ProfibusFdl::encode(frame);
CHECK(encoded.has_value());

const Expected<ProfibusFrame, FieldbusError> decoded =
    ProfibusFdl::decode(encoded.value().view());
CHECK(decoded.has_value());

const std::span<const u8> bytes = encoded.value().view();
CHECK(ProfibusFdl::fcs(bytes.subspan(4U, bytes[1U])) ==
      bytes[bytes.size() - 2U]);
```

The correct decoder passes all three checks. The `subspan(0U, le)` decoder
passes the encoder check but fails `CHECK(decoded.has_value())`, because
`decode` returns `fcs_mismatch`; the explicit FCS check also names the correct
span. A test written the other way round, expecting rejection, would pass the
broken decoder and fail the correct one, so it would not guard the invariant.