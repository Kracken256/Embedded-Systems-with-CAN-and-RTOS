### Chapter 17 — ISO-TP, Secure Bootloader

#### Exercise 1 — Frame count and transfer time at two frame sizes

The message is the application plus the header:

$$
L = 3840 + 128 = 3968\ \text{bytes}.
$$

The first frame carries six payload bytes and each consecutive frame carries
seven. The number of consecutive frames is the ceiling of the remaining bytes
divided by seven:

$$
N_{CF} = \left\lceil \frac{3968 - 6}{7} \right\rceil
      = \left\lceil \frac{3962}{7} \right\rceil = 566,
$$

because \(7 \times 566 = 3962\). The total frame count is one first frame plus
566 consecutive frames, or 567 frames.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L\) | message length including header | bytes |
| \(N_{CF}\) | number of consecutive frames | frames |
| \(6\) | payload bytes in the first frame | bytes |
| \(7\) | payload bytes in a consecutive frame | bytes |
| \(567\) | total frame count | frames |

The transfer time sums the per-frame transmission time and the receiver's
minimum separation over the consecutive frames:

$$
t_{transfer} = N_{CF}\left(t_{frame} + \max\left(ST_{\min}, t_{proc}\right)\right)
             + t_{FF}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{transfer}\) | total transfer time | s |
| \(t_{frame}\) | time on the bus for one classical frame | s |
| \(ST_{\min}\) | receiver's minimum separation time | s |
| \(t_{proc}\) | receiver's processing time per frame | s |
| \(t_{FF}\) | first-frame transmission time | s |

With \(t_{frame} = 260\ \mu s\), \(t_{FF} = 260\ \mu s\), and
\(ST_{\min} = 10\ \text{ms}\), the separation dominates:

$$
t_{transfer} = 566 \times (0.260 + 10)\ \text{ms} + 0.260\ \text{ms}
             = 5807.4\ \text{ms} \approx 5.81\ \text{s}.
$$

With \(ST_{\min} = 0\) the transfer collapses to the bus time:

$$
t_{transfer} = 566 \times 0.260\ \text{ms} + 0.260\ \text{ms}
             = 147.4\ \text{ms}.
$$

For the 64-byte CAN FD payload the first frame carries 62 bytes and each
consecutive frame carries 63, so

$$
N_{CF} = \left\lceil \frac{3968 - 62}{63} \right\rceil
       = \left\lceil \frac{3906}{63} \right\rceil = 62,
$$

and the total is 63 frames. The ratio is

$$
\frac{567}{63} = 9,
$$

which is the factor-of-nine reduction: a classical frame carries seven payload
bytes after the PCI byte, while a CAN FD frame carries up to 63 after the PCI
byte, and \(63 / 7 = 9\). With a 130 µs CAN FD frame time and \(ST_{\min} = 10\)
ms the transfer is \(62 \times 10.13\ \text{ms} + 0.13\ \text{ms} \approx 628\)
ms; at \(ST_{\min} = 0\) it is \(62 \times 0.13\ \text{ms} + 0.13\ \text{ms}
\approx 8.2\) ms.

The lesson is that the 12-bit length field is not the limit that matters at
500 kbit/s; the separation time is. The frame count sets the number of
flow-control opportunities, not the number of bytes the receiver can hold.

#### Exercise 2 — Decode a PCI sequence and its wrap point

The first two bytes are one first-frame PCI header:

| Byte | Value | Bits 7:4 | Bits 3:0 |
|:--|:--|:--|:--|
| 0 | 0x1F | 0x1, first frame | high nibble of length |
| 1 | 0x80 | length bits 11:8 | length bits 7:0 |

The 12-bit total length is assembled as

$$
L = (0x1 \ll 8)\ |\ 0x80 = 0x0F80 = 3968\ \text{bytes},
$$

which is the 3840-byte application plus the 128-byte header. The first frame
therefore carries six payload bytes and the remaining frames carry seven.

The consecutive frames decode with the low nibble as the sequence number:

| PCI byte | High nibble | Sequence | Meaning |
|:--|:--|:--|:--|
| 0x2E | 0x2, consecutive | 14 | frame 14 of the wrap |
| 0x2F | 0x2, consecutive | 15 | last sequence before wrap |
| 0x20 | 0x2, consecutive | 0 | wrapped sequence |
| 0x21 | 0x2, consecutive | 1 | one after the wrap |

The sequence number is four bits, so it wraps through

$$
S_i = (S_1 + i - 1) \operatorname{mod} 16,
$$

with frame 15 followed by frame 0, then 1, and so on. After 0x2F the receiver
expects sequence 0; after 0x20 it expects 1.

If the frame with sequence 0 arrives before the frame with sequence 15, the
receiver's expected sequence is still 15 (or whatever it holds), the guard

```cpp
if (sequence != expected_sequence_) {
  return unexpected(IsoTpError::sequence_mismatch);
}
```

fires, and the reassembly aborts to idle. The transport does not buffer the
early frame: a byte copied from the wrong position would corrupt the image
silently, so an out-of-sequence frame is a protocol violation and the message
must be retransmitted from the start. The host test asserts exactly this —
frame 3 arriving where frame 1 is expected yields `sequence_mismatch` and the
engine returns to `IsoTpState::idle`.

The byte offset of the first payload byte of the frame with sequence 0 is
computed from the bytes already placed. The first frame carried six bytes, and
the fifteen consecutive frames with sequences 1 through 15 carry seven bytes
each:

$$
\text{offset} = 6 + 15 \times 7 = 111.
$$

So the frame with sequence 0 copies the message bytes starting at offset 111.
The check at the wrap point is the only one that proves the modulus: a test at
frame 2 only proves equality, while a test at frame 16 proves that 15 is
followed by 0 and not by 16 or by a refusal.

#### Exercise 3 — Header CRC and signature ordering

The header is 128 bytes. From the layout table:

| Offset | Size | Field |
|:--|:--|:--|
| 0x00 | 4 | magic |
| 0x04 | 2 | header_version |
| 0x06 | 2 | image_version |
| 0x08 | 4 | length |
| 0x0C | 4 | load_address |
| 0x10 | 4 | payload_crc32 |
| 0x14 | 4 | header_crc32 |
| 0x18 | 8 | reserved |
| 0x20 | 64 | signature |
| 0x60 | 32 | reserved |

The header CRC occupies bytes 0x14 through 0x17 (four bytes), and the
signature occupies bytes 0x20 through 0x5F (64 bytes). The header CRC is
computed over the whole 128-byte header with two regions zeroed:

1. the `header_crc32` field at 0x14..0x17, because a field cannot contain its
   own checksum; and
2. the `signature` field at 0x20..0x5F, because the signature does not exist
   yet when the header CRC is computed.

The order must be structural, then CRC, then signature:

$$
\mathtt{serialize} \rightarrow \mathtt{compute\_header\_crc}
\rightarrow \mathtt{sign}(\mathtt{signing\_bytes} \,\|\, \text{payload}).
$$

The header CRC first because the signature must cover a *final* header: if the
signature were computed before the header CRC was written, the signed bytes
would contain a stale or zero CRC, and the verifier — which
recomputes the CRC on the received header and then checks the signature over
the canonical bytes — would compare against different bytes. The signature last
because it is the only field that authenticates the header CRC; writing the
signature after signing would leave the signature over a header that no longer
exists.

If the two computations are reversed, two failures appear. First, if the header
CRC is computed over a header whose signature is already nonzero, the receiver
zeros the signature before computing its own CRC and obtains a different value,
so every valid image is refused with a header-CRC mismatch. Second, if the
signature is computed over a header whose CRC field is not final, the signed
bytes and the verified bytes differ in bytes 0x14..0x17, so the signature no
longer matches even though nothing was tampered with. Both failures are
self-inflicted; the layout rule — each computation zeros the field it cannot
know — prevents them.

The signing bytes are therefore the serialized header with the 64-byte
signature field zeroed, followed by the payload:

```
signing_bytes = header[0x00..0x1F] || 0^(64) || header[0x60..0x7F] || payload
```

The header CRC remains inside the signed region, so an attacker who changes the
load address must repair the header CRC and then still cannot repair the
signature. This is the mechanism the host test exercises when it raises the
image version, recomputes the header CRC, leaves the old signature, and expects
`signature_invalid`.

#### Exercise 4 — Torn staging slot and a monotonic rollback counter

Before the power loss the state is:

| Slot | Version | Commit word | State |
|:--|:--|:--|:--|
| A | 3 (staging) | absent | staging: not erased, not committed |
| B | 2 | present | valid, committed |

The version 3 image was being staged in slot A, which is the inactive slot
because slot B holds the committed version 2. Power fails after word 900 of the
1024-word slot. Words 0 through 899 are programmed, the commit record at words
1021, 1022, and 1023 is untouched, and the slot is therefore torn:

$$
\mathtt{torn}(A) = \neg\mathtt{erased}(A) \wedge \neg\mathtt{committed}(A)
                 = \text{true}.
$$

`select_boot_slot()` scans both slots, finds only B valid, and returns B. The
device boots version 2. `rollback()` erases slot A, keeps slot B, and increments
the counter from 0 to 1:

$$
\mathtt{rollback\_count} \leftarrow \mathtt{rollback\_count} + 1 = 1.
$$

After the rollback, slot A is erased (all words 0xFFFFFFFF), slot B is
committed at version 2, and the counter is 1. A second torn cycle increments it
to 2; a `recover()` with nothing torn returns `nothing_to_roll_back` and leaves
the counter unchanged.

The counter must not reset after a successful boot because it records a
*history*, not a state. A successful boot from slot B does not prove that slot A
was never torn, and a replay of the version 1 image is exactly the attack the
counter and the version floor answer together:

$$
\mathtt{minimum\_version} = \mathtt{committed version} + 1 = 3.
$$

A version 1 replay is below the floor of 3 and is refused with
`version_rejected`; erasing the floor at boot would let an attacker replay the
old signed image indefinitely, because the signature over the version 1 image
is still valid. The monotonic counter is the second witness: even if the floor
were lost, a rollback count that only increases makes a successful update
distinguishable from a replay, and it makes the recovery path safe to run
twice. The cost is one word of SRAM that is never cleared; the benefit is that
a replay cannot be mistaken for progress.

#### Exercise 5 — Reject reserved STmin and overflow, and test the wrap point

The change has two refusal paths, both returning `Expected`:

```cpp
[[nodiscard]] Expected<IsoTpEvent, IsoTpError>
accept_flow_control(const std::array<std::uint8_t, 8>& frame,
                    const std::uint32_t now_us) noexcept {
  const std::uint8_t status = static_cast<std::uint8_t>(frame[0] & 0x0Fu);
  std::uint32_t separation_us = 0u;
  if (!st_min_microseconds(frame[2], separation_us)) {
    abort();
    return unexpected(IsoTpError::invalid_stmin);
  }
  if (status == 0x2u) {
    abort();
    return unexpected(IsoTpError::aborted);
  }
  // ... wait / continue handling ...
}
```

`Expected<T, E>` prevents the caller from ignoring either refusal because the
value is only reachable through `has_value()`/`value()`, the function carries
`[[nodiscard]]`, and a caller who writes `sender.accept_flow_control(frame,
now);` as a statement triggers `-Wunused-result` under `-Werror`. A caller who
checks only the value but not the error loses the distinction between
`invalid_stmin` and `aborted`; the test therefore reads `error()` in both
branches.

The host-test check presses the sequence at the wrap point:

```cpp
// First frame declares 100 bytes, then fifteen consecutive frames drive the
// sequence to 15. Frame 0 must be accepted next; frame 0 arriving before the
// frame with sequence 15 must be refused.
std::array<std::uint8_t, 8> frame{};
frame[0] = static_cast<std::uint8_t>(0x10u);
frame[1] = static_cast<std::uint8_t>(0x64u);
CHECK(receiver.accept(frame, 0u).has_value());
for (std::uint8_t sequence = 1u; sequence <= 15u; ++sequence) {
  frame[0] = static_cast<std::uint8_t>(0x20u | sequence);
  CHECK(receiver.accept(frame, sequence * 100u).has_value());
}
frame[0] = static_cast<std::uint8_t>(0x20u);  // sequence 0, after 15
CHECK(receiver.accept(frame, 1'600u).has_value());
```

A check at frame 2 only proves that a wrong number is refused. The wrap point
is where the four-bit modulus is actually exercised: the expected sequence
after 15 is 0, and an implementation that stores the expected sequence as an
`std::uint8_t` and increments it without the mask would expect 16, refuse the
valid frame 0, and accept nothing until the next wrap. The check must also
place frame 0 *before* frame 15 in a second receiver to prove the refusal
direction, which is the `sequence_mismatch` case in the test.

The change must respect the exact conversion and lifetime rules of the
normative build to stay at zero warnings:

| Rule | Application |
|:--|:--|
| Explicit narrowing | `static_cast<std::uint8_t>` for PCI nibbles, sequence, block size, and STmin code |
| No implicit sign conversion | counters and timestamps are `std::uint32_t`; `frame.size()` yields `std::size_t` and is compared against a named constant |
| No pointer arithmetic | indexing only, inside `[0, frame.size())`; the static buffer is a `std::span` |
| Lifetime | `std::span<const std::byte>` and `std::array` are passed by value or const reference; no view outlives the engine |
| Fallibility | `accept_flow_control` returns `Expected<IsoTpEvent, IsoTpError>`; no sentinel and no exception |
| Uniform initialization | `std::array<std::byte, 8> frame{}` zero-initializes every field |

With those rules the engine still compiles under `-std=c++20 -Wall -Wextra
-Werror -pedantic -Wconversion -Wsign-conversion -Wshadow -Wundef
-fno-exceptions -fno-rtti`, and the test prints `test_ch17: ok` with no
warnings.