## ISO-TP, Secure Bootloader

::: {.chaptermeta}
Chapter 17 of 37 · Volume III · test_ch17
:::

At 03:40 on a January morning, the line controller on Line 3 stopped for the
third time that week. The overnight tool had segmented a 3840-byte firmware
image over ISO-TP, the bootloader wrote each page as it arrived, and the
signature check ran after the final page. At eighty percent of the transfer the
power rail dipped for twelve milliseconds. The write stopped between the last
program word and the commit record. On reboot the bootloader found a torn
staging slot, but there was no previous slot to fall back to, because the
update had erased the only copy first. The controller came up blank in a locked
cabinet, and the maintenance log recorded a connectivity fault that had
nothing to do with connectivity.

The same firmware generation carried a second defect that no power dip
explains. The image header held the load address and the payload CRC, and the
signature covered the payload only. A modified header with a valid payload
signature was therefore a valid update: the bootloader would verify the
payload, accept the tampered header, and program the image to a different
address. Two failures, one contract: the thing that was signed was not the
thing that was programmed, and the slot that was erased was the slot that was
still needed.

::: {.designcard title="Core invariant — the chain of trust"}
A secure bootloader is a chain of trust from ROM to application. Each stage
verifies the next before transferring control, the signature covers the
serialized header together with the payload, and the active slot is never
erased until the inactive slot holds a verified image whose commit word was
written last. A power loss at any point leaves either the old image or the new
image bootable, never a partial image in the only slot.
:::

### Learning Objectives

By the end of this chapter you will be able to:

1. Classify ISO-TP frames — single, first, consecutive, flow control — from the
   PCI byte and compute the 12-bit first-frame length and the 4-bit sequence
   wrap from raw bytes.
2. Configure STmin and the flow-control block size, and derive the transfer
   time \(N_{CF}(t_{frame} + \max(ST_{\min}, t_{proc}))\) for an image of known
   size.
3. Lay out the 128-byte image header and compute the header CRC over the
   serialized header with the CRC field and the signature field zeroed, and the
   payload signature over header and payload together.
4. Implement a dual-bank manager whose erase, program, and commit sequence
   writes the commit word last and whose rollback counter is monotonic.
5. Explain why verifying the signature after writing the image is wrong, and
   why a payload-only signature admits a header mutation that redirects the
   update.
6. Use the host test to prove rejection of payload-only signatures,
   out-of-sequence frames, oversized images, and torn updates, with zero
   warnings from the normative build.

### The Problem

#### The overnight update that bricked the line controller

The tool transfers a 3840-byte application image. With the 128-byte header the
message is 3968 bytes, which is 0x0F80 — inside the 12-bit length field of the
first frame with 127 bytes to spare. The transport is ISO-TP at 500 kbit/s,
classical CAN, eight data bytes per frame. The bootloader on the receiving side
is supposed to write the inactive bank, verify the image, commit it, and only
then redirect the reset vector.

The failure mechanism has three parts.

First, the write order. The bootloader erased the inactive bank, then
programmed each page as the transfer delivered it. The commit record — three
words holding the payload CRC, the image version, and the commit word — was
written as the last step. That part is correct. But the bootloader had already
erased the *previous* image before the first page arrived, so when the power
dip landed at eighty percent of the transfer the bank held a partial
application with no commit record, and the other bank held nothing at all.

Second, the signature scope. `ImageHeader` carried the load address at offset
0x0C and the payload CRC at 0x10, while the signature at offset 0x20 covered
the payload only. An attacker who could modify the header in transit — or a
corrupted flash page that changed the load address — kept a valid payload
signature. The bootloader computed the payload CRC, found it correct,
compared the signature over the payload, found it correct, and programmed a
perfectly signed image to the wrong address.

Third, the recovery policy. The transport itself was flawless: every frame
arrived, every transfer length matched, the flow control never stalled. The
chain of trust failed while the pipe worked. A bootloader is not a transport
problem; it is a policy problem about which bytes are believed, in which
order, and what remains after a power loss.

The quantifiable version of the failure: with 566 consecutive frames and a
10 ms STmin, the transfer takes about 5.8 seconds. A twelve-millisecond power
dip at any frame boundary inside that window is enough to leave the staging
slot uncommitted. If the erase-before-verify order is used, the probability
that the device boots after the dip is the probability that the *staging* slot
happens to be complete, not the probability that the *committed* slot survived.

### The Solution

Sign the serialized header and the payload together, verify the signature
before any erase or program operation, and keep the committed slot untouched
until the new image has passed verification and its commit word is written.

The invariant has four clauses, and each one maps to a mechanism in the code.

**Clause 1 — the signature covers what is programmed.** `ImageHeader` lays the
header out so that the magic, versions, length, load address, payload CRC, and
header CRC all sit inside the bytes that `signing_bytes()` produces. The
verifier signs `signing_bytes() || payload`. A header mutation changes the
signing bytes, so the old signature no longer matches, even when the payload
CRC is still correct. A payload mutation changes the payload, so the same
check catches it. There is no separate "header signature" that could drift
out of sync.

**Clause 2 — the structural checks run before the expensive check, in a fixed
order.** `ImageHeader::verify` rejects a bad magic, an unsupported header
version, a length that does not match the received payload, an unaligned or
zero load address, a header CRC mismatch, a payload CRC mismatch, and finally
an image version below the floor. Only then does `SecureBootloader::install`
ask the verifier. The order matters because each stage produces a different
error code, and the caller can act on the reason instead of a generic
refusal.

**Clause 3 — the destination is the inactive slot.** `DualBankManager` keeps
two slots. `select_boot_slot` returns the valid slot with the highest version,
and `install` targets `other(selected)`. If neither slot is committed, the
destination is slot A. If both are committed, the newer one boots and the older
one is the staging target. The active slot is never the target of an erase
until the new slot is committed.

**Clause 4 — the commit word is written last, and rollback is monotonic.**
`program_word` writes header and payload words into the staging slot. `commit`
writes the payload CRC at `kCommitCrcIndex`, the version at
`kCommitVersionIndex`, and the commit word at `kCommitWordIndex`, in that
order, with the commit word the last write. `torn(slot)` is true exactly when
the slot is neither erased nor committed. `rollback()` erases the torn slot,
keeps the committed slot, and increments `rollback_count_`. Because the
counter only ever increases, a rollback cannot be mistaken for a successful
update and a replay of an older image cannot pass the version floor.

The gate order in `install` is the executable form of the invariant: structural
verify, load-address check, signature verify, erase, program, commit, and only
then bump `minimum_version_`. A refusal at any earlier step leaves flash
untouched. That is why the test can assert that a bad signature leaves the
staging slot erased and the committed slot unchanged.

### Theoretical Foundations & Hardware Architecture

#### Classical CAN, ISO-TP, and the PCI byte

A classical CAN frame carries at most eight data bytes after an 11-bit
identifier. ISO 15765-2 (ISO-TP) uses the first byte of the payload as a
protocol control information byte, which leaves seven bytes for user data in a
single frame, six in a first frame, and seven in a consecutive frame. The high
nibble of the PCI byte selects the frame type, and the low nibble carries the
type-specific field:

| PCI high nibble | Frame type | Low nibble meaning |
|:--|:--|:--|
| 0x0 | Single frame | payload length, 0 means length in byte 1 |
| 0x1 | First frame | high 4 bits of the 12-bit total length |
| 0x2 | Consecutive frame | 4-bit sequence number, wraps 15 to 0 |
| 0x3 | Flow control | flow status: 0 continue, 1 wait, 2 overflow |

The 12-bit length field is why the chapter's arithmetic tops out at 4095
bytes. A bootloader image has 3968 bytes, so it fits with room to spare, but
the first frame still must state the full length or the receiver cannot
distinguish a complete image from a truncated one. The flow-control block size
is the receiver's lever: the sender may transmit at most that many consecutive
frames before it must wait for another flow-control frame. STmin is the
receiver's minimum separation time between consecutive frames, encoded as
milliseconds for 0x00 through 0x7F and as hundreds of microseconds for 0xF1
through 0xF9. Every other value is reserved, and the engine returns
`invalid_stmin` rather than guessing.

#### Flash physics: erase granularity, program granularity, commit words

The STM32 flash is erased in pages and programmed in words. Erasing a page
sets every bit to one. Programming a word can only clear bits, so a word that
was already programmed cannot be reprogrammed without an erase, and a page that
contains one programmed word cannot be erased without losing the rest of the
page. A bootloader that writes a new image over an old one therefore needs a
spare page or a spare bank; it cannot update in place safely.

The commit record is three words because three words are enough to make the
transition atomic from the bootloader's point of view. The CRC and version
words are written first, and the commit word last. If power is lost before the
commit word is written, the slot reads as staging: not erased, not committed,
and therefore torn. If power is lost after the commit word, the slot is valid
and the old slot can be erased on the next boot. The commit word itself is a
single word write, which the flash controller either completes or does not; no
partial state is possible inside one word.

#### Why a checksum is not a signature, and why the header is in the signature

A CRC-32 is a linear map over GF(2). An attacker who knows the polynomial can
change any byte and adjust another byte so that the CRC is unchanged. That is
not a weakness of the polynomial; it is the definition of a checksum. It
detects accidental errors, and it does so very well: for a 32-bit CRC, a random
error is undetected with probability at most \(2^{-32}\), an error burst of at
most 32 bits is always detected, and any odd number of bit errors is always
detected because the standard polynomial has the factor \(x + 1\).

Deliberate tampering is a different threat. The attacker can recompute the
payload CRC and the header CRC after changing the header, so the checksums
prove nothing about intent. A signature does, because the private key is not on
the device and the hash is not invertible. The bootloader therefore needs both:
CRCs for accidental corruption and a signature for deliberate modification.
Covering only the payload in the signature leaves the header — the load
address, the version, the vector table location — outside the authenticated
region. The fix is not a second signature; it is to put the header into the
bytes that the one signature covers.

#### Memory-mapped flash and the host model

On the target, the two banks are memory-mapped regions. `DualBankManager` in
this chapter is a host-side model of the controller: it keeps the same word
arithmetic, the same erase-before-program rule, and the same commit ordering,
but it represents a slot as an array of 32-bit words so the test can run on the
host with no board. The production driver would call the flash controller
through the same three operations — erase page, program word, read word — and
would keep only the commit record in RAM.

### Mathematical Derivation

#### Segmentation count and overhead

For a message of \(L\) bytes, the first frame carries six payload bytes and
each consecutive frame carries seven. The number of consecutive frames is
therefore the ceiling of the remaining bytes divided by seven:

$$
N_{CF} = \left\lceil \frac{L - 6}{7} \right\rceil \quad \text{for } L > 7 .
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L\) | message length including header | bytes |
| \(N_{CF}\) | number of consecutive frames | frames |
| \(6\) | payload bytes in the first frame | bytes |
| \(7\) | payload bytes in a consecutive frame | bytes |

For the 3968-byte image the result is \(N_{CF} = \lceil 3962/7 \rceil = 566\),
so the transfer needs 567 frames: one first frame and 566 consecutive frames.

#### Transfer time

Each frame occupies the bus for its transmission time, and each consecutive
frame must additionally respect the receiver's minimum separation time. The
total transfer time is the sum over consecutive frames:

$$
t_{transfer} = N_{CF} \left( t_{frame} + \max\left(ST_{\min}, t_{proc}\right) \right) + t_{FF} .
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{transfer}\) | total transfer time | s |
| \(t_{frame}\) | time on the bus for one eight-byte frame | s |
| \(ST_{\min}\) | receiver's minimum separation time | s |
| \(t_{proc}\) | receiver's processing time per frame | s |
| \(t_{FF}\) | first-frame transmission time | s |
| \(N_{CF}\) | number of consecutive frames | frames |

At 500 kbit/s an eight-byte classical frame occupies about 260 µs including
stuffing and the inter-frame space. With \(ST_{\min} = 10\) ms the separation
dominates: \(t_{transfer} \approx 566 \times 10.26\text{ ms} \approx 5.8\text{ s}\).
A 12 ms power dip is 0.2 percent of that window, which is why the failure was
intermittent rather than guaranteed.

#### Sequence wrap

The consecutive-frame sequence is four bits and wraps from 15 to 0. With the
first consecutive frame numbered 1, the sequence of frame \(i\) is:

$$
S_i = (S_1 + i - 1) \operatorname{mod} 16 .
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(S_i\) | sequence number of the \(i\)-th consecutive frame | 1 |
| \(S_1\) | sequence number of the first consecutive frame | 1 |
| \(i\) | consecutive-frame index, starting at 1 | 1 |
| \(16\) | sequence modulus | 1 |

The receiver stores the expected sequence and compares it before copying
bytes. Frame 15 is followed by frame 0, then 1, and so on; a frame that arrives
out of order aborts the reassembly rather than overwriting a byte from another
position.

#### CRC-32 detection strength

The standard CRC-32 polynomial is

$$
G(x) = x^{32} + x^{26} + x^{23} + x^{22} + x^{16} + x^{12} + x^{11} + x^{10}
+ x^{8} + x^{7} + x^{5} + x^{4} + x^{2} + x + 1 .
$$

For a random error pattern of arbitrary length, the probability that the
remainder is zero is bounded by

$$
P_{undet} \le 2^{-32} .
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(G(x)\) | CRC-32 generator polynomial | 1 |
| \(P_{undet}\) | probability of an undetected random error | 1 |
| \(32\) | degree of the polynomial and width of the remainder | bits |

For a burst of length \(b \le 32\) bits the probability is zero, and for any
odd number of bit errors the probability is zero because \(x + 1\) divides
\(G(x)\). These bounds describe accidental corruption only. A deliberate
attacker recomputes the CRC after modifying the header, so the checksum cannot
distinguish a valid image from a crafted one. That is the gap the signature
closes.

#### Undetected bit-error probability and the signature

The signature is a hash over the signing bytes followed by a public-key
operation. With a 256-bit hash and a 256-bit curve, a forgery succeeds with
probability at most \(2^{-128}\) under the standard assumptions. The relevant
arithmetic for the bootloader is the cost of checking versus the cost of
programming:

$$
t_{verify} = t_{hash} + t_{curve} \ll t_{erase} + \frac{L}{4} t_{word} .
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{verify}\) | time to hash and verify one signature | s |
| \(t_{hash}\) | time to hash header and payload | s |
| \(t_{curve}\) | time for one signature verification | s |
| \(t_{erase}\) | time to erase one flash page | s |
| \(t_{word}\) | time to program one flash word | s |
| \(L\) | image length | bytes |

The inequality is the entire justification for verify-before-write: the check is
cheap relative to the write, so there is no performance argument for doing it
afterwards.

#### Worst-case update time and rollback reachability

The staging write costs one erase plus one program per word plus one commit:

$$
t_{update} = t_{erase} + \left(32 + \frac{L}{4} + 3\right) t_{word} .
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{update}\) | worst-case staging write time | s |
| \(t_{erase}\) | page erase time | s |
| \(t_{word}\) | word program time | s |
| \(32\) | header words | words |
| \(L/4\) | payload words | words |
| \(3\) | commit record words | words |

Rollback is reachable exactly when the committed slot is intact after the torn
slot is erased. If the two slots are independent, the probability that at
least one valid image survives a power loss at a random point is

$$
P_{rollback} = 1 - P_{torn}(S_a)\,P_{torn}(S_b) .
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(P_{rollback}\) | probability that a valid slot survives | 1 |
| \(P_{torn}(S_a)\) | probability that slot A is torn at the loss point | 1 |
| \(P_{torn}(S_b)\) | probability that slot B is torn at the loss point | 1 |

Because the bootloader only writes the inactive slot, the committed slot is
never torn by the update itself; the product term is nonzero only when a
previous update already left the active slot torn. That is why rollback must
be idempotent and why the counter must be monotonic: the recovery path has to
be safe to run twice.

### Pattern Recognition

| Cue in the failure report | Mechanism to inspect | Check that separates the cases |
|:--|:--|:--|
| Works on the bench, fails after a power cut | Single-bank erase before verify | `DualBankManager::torn()` and the commit word order |
| Signature valid but the device boots garbage | Signature covers the payload only | `ImageHeader::signing_bytes()` includes the header |
| Transfer stalls at four or eight frames | Block size and flow control | `flow_control_due()` against the negotiated block size |
| Sequence error at frame 16 | Four-bit sequence wrap | `S_i = (S_1 + i - 1) \operatorname{mod} 16` |
| CRC correct but flash holds half an image | Program without commit | `committed(slot)` versus `torn(slot)` |
| Replay of an old image accepted | No version floor | `minimum_version_` compared against `image_version` |
| First frame accepted but the message never completes | Length field truncated | 12-bit length versus received byte count |
| Bootloader refuses a valid image | Header CRC computed over the signature | `compute_header_crc()` zeros the signature field |

The table is a diagnostic order. Start with the physical cause — power, erase,
commit — then move to the transport, then to the policy. A bootloader that
fails after a power cut is almost never a CRC problem; a bootloader that boots
the wrong image is almost never a flash problem.

### Structured Diagrams & Register Maps

#### ISO-TP frame sequence

The transfer of a 3968-byte image looks like this on the wire:

```text
Sender   FF [0x1F 0x80] [6 bytes]
         |--------------------------------------------------------------|
         |                                                              |
Receiver     FC [0x30 BS STmin]                                       |
         |<-------------------------------------------------------------|
         |                                                              |
Sender   CF1 [0x21] [7 bytes]  CF2 [0x22] [7 bytes] ... CF15 [0x2F]
         |--------------------------------------------------------------|
         |                                                              |
Receiver     FC [0x30 BS STmin]   (after each block)                  |
         |<-------------------------------------------------------------|
         |                                                              |
Sender   CF16 [0x20] [7 bytes]  ...  CF566 [0x22] [last 3 bytes]
         |--------------------------------------------------------------|
```

The first byte of the first frame is 0x1F: frame type 1 and the high nibble of
the 12-bit length. The second byte is 0x80, the low eight bits. Together they
read 0x0F80, which is 3968. The consecutive frames wrap through sequence 15,
0, 1, and so on; the receiver checks the sequence before it copies any byte.

#### PCI bit layout

| Byte | Bits 7:4 | Bits 3:0 | Frame type | Meaning |
|:--|:--|:--|:--|:--|
| 0 | 0x0 | length | Single | payload length, 0 means byte 1 holds it |
| 0 | 0x1 | length high | First | high nibble of the 12-bit total length |
| 1 | length low | length low | First | low eight bits of the total length |
| 0 | 0x2 | sequence | Consecutive | sequence number, wraps 15 to 0 |
| 0 | 0x3 | status | Flow control | 0 continue, 1 wait, 2 overflow |
| 1 | block size | block size | Flow control | frames per block, 0 means no limit |
| 2 | STmin | STmin | Flow control | separation time encoding |

#### Bank and slot layout

`DualBankManager<SlotBytes>` splits the flash into two word-addressed slots.
For a 4096-byte slot the word count is 1024 and the program area is 1021 words
after the three-word commit record:

```text
Slot A                                                    Slot B
+-----------------------------+                +-----------------------------+
| word 0..31    image header   |                | word 0..31    image header   |
| word 32..     payload        |                | word 32..     payload        |
| word 1021     commit CRC     |                | word 1021     commit CRC     |
| word 1022     commit version |                | word 1022     commit version |
| word 1023     commit word    |                | word 1023     commit word    |
+-----------------------------+                +-----------------------------+
        ^                                                       ^
        |  select_boot_slot() returns the valid slot with the highest version
        |  install() targets other(selected)
```

The commit word is 0x494C4156, the bytes V, A, L, I in little-endian order.
A slot whose commit word is present is valid; a slot that is programmed but has
no commit word is staging; a slot whose words are all 0xFFFFFFFF is erased.

#### Image header layout

| Offset | Size | Field | Meaning |
|:--|:--|:--|:--|
| 0x00 | 4 | magic | 0x31474D49, the bytes I, M, G, 1 |
| 0x04 | 2 | header_version | layout revision, 1 in this chapter |
| 0x06 | 2 | image_version | anti-rollback version |
| 0x08 | 4 | length | payload length in bytes |
| 0x0C | 4 | load_address | destination base, word aligned |
| 0x10 | 4 | payload_crc32 | CRC-32 of the payload |
| 0x14 | 4 | header_crc32 | CRC-32 over this header, CRC and signature zeroed |
| 0x18 | 8 | reserved | zero |
| 0x20 | 64 | signature | signature over signing bytes and payload |
| 0x60 | 32 | reserved | zero |

### Implementation — Verified C++20

The implementation has four types. `IsoTpEngine<Capacity>` is both sender and
receiver: it classifies a frame with `proto::isotp::classify`, enforces the
4-bit sequence, tracks the N_Bs and N_Cr deadlines, and holds a static buffer
of `Capacity` bytes. `ImageHeader` is a 128-byte plain aggregate with
`deserialize`, `serialize`, `compute_header_crc`, `signing_bytes`, and
`verify`. `DualBankManager<SlotBytes>` is the two-slot flash model with
`erase`, `program_word`, `commit`, `select_boot_slot`, `rollback`, and `torn`.
`SecureBootloader<Verifier, SlotBytes, MaxImageBytes>` is the policy object
that chains them together.

The signature check is a policy seam, not a virtual call. The bootloader is
templated on a verifier type constrained as follows:

| Constraint term | Requirement |
| :-- | :-- |
| template parameter | `typename Verifier` |
| callable member | `verifier.verify(signing_header, payload, signature)` |
| signing header | `std::span<const std::byte>` |
| payload | `std::span<const std::byte>` |
| signature | `std::array<std::byte, kImageSignatureSize>` |
| result | convertible to `bool` |

so the production build supplies the platform's ECDSA or Ed25519 verifier and
the host test supplies a deterministic function with the same call shape. The
choice is resolved at compile time; there is no vtable and no indirect call in
the boot path.

The install sequence in `SecureBootloader::install` is the invariant in code
order: structural verification through `ImageHeader::verify`, destination
selection through `select_boot_slot`, the load-address comparison against the
destination base, the signature check, and only then `erase`, `program_word`,
and `commit`. A failure at any gate sets `state_ = refused` and returns a
`BootRefusal` value. `recover()` is the rollback path, and `reset()` re-arms
the engine for the next transfer without lowering the anti-rollback floor.

`IsoTpEngine::accept` is the receive state machine. It classifies the frame, enforces the 4-bit consecutive sequence, and aborts on a wrong frame type or an expired N_Cr deadline. Capacity is a compile-time bound: a first frame that announces more is refused before a byte is stored.

```cpp
@@EXCERPT:code/include/boot/ch17_isotp_bootloader.hpp:214:315@@
```

`ImageHeader::verify` orders the structural gates before the signature: magic, header version, length, aligned non-zero load address, header CRC, payload CRC, and anti-rollback version. The verifier is a separate policy call, so a header that passes structure can still be refused as forged.

```cpp
@@EXCERPT:code/include/boot/ch17_isotp_bootloader.hpp:632:656@@
```

`install` follows the invariant in code order: structural verification, destination selection, load-address comparison, signature check, and only then erase, program, commit. A failure at any gate sets `refused` and returns a `BootRefusal` value; no flash is touched before the signature passes.

```cpp
@@EXCERPT:code/include/boot/ch17_isotp_bootloader.hpp:1034:1111@@
```

The test excerpt is the two-attack sequence: a flipped payload byte is caught by the payload CRC without the verifier, and a raised image version with a repaired header CRC is caught only by the signature. In both cases slot B stays erased and the anti-rollback floor stays at 2.

```cpp
@@EXCERPT:code/tests/test_ch17.cpp:536:572@@
```

**Flash and SRAM footprint.** The host `DualBankManager<4096>` holds two slots
of 1024 words each, which is 8192 bytes in the test object; on the target those
bytes are the memory-mapped banks and the manager keeps only the three-word
commit record plus the rollback counter in SRAM. The `SecureBootloader`
instantiation adds the 3968-byte engine buffer, the 128-byte header, and the
config. The host test object is therefore about 12.4 KiB, while the target
footprint is the 4-byte word program buffer, the 8-byte commit record, and the
stack of `accept_frame`.

**Cost.** `accept` copies at most seven bytes and updates four counters per
frame. A transfer of \(N\) frames performs \(N\) such steps. `install`
programs every word once, so its loop count is the image length divided by four;
the signature hashes each byte once. `rollback` touches a fixed number of slots
but may erase one page, bounded by the flash page size. The per-word program loop
is the only iteration over a run-time range, and it advances by four bytes per
step.

**MISRA C++:2023 rationale.** Every narrowing conversion is explicit:
`static_cast<u8>` for sequence and block-size fields, `static_cast<u16>` for
version and length witnesses, and `static_cast<u32>` for word assembly. There
is no pointer arithmetic beyond indexing the static buffer and the word array,
no `reinterpret_cast`, no dynamic allocation, no exception, no RTTI, and no
virtual dispatch. Fallible operations return `Expected<T, E>`, and every
producing function carries `[[nodiscard]]` so a caller cannot ignore a refusal.
The magic numbers 8, 15, 128, 3, 0x31474D49, and 0x494C4156 are named by
context in the comments; a production driver would lift them into named
constants in its configuration header.

### Lab 1 — Guided: Classify frames and compute the transfer budget

Work at 500 kbit/s with a 3968-byte image and STmin = 10 ms. Fill in the frame
table: first frame, 566 consecutive frames, one flow-control frame per block.
Compute \(N_{CF} = 566\) and \(t_{transfer} \approx 5.8\) s. Then run the
single-frame and multi-frame sections of the host test and confirm that a
130-byte message reassembles across the sequence wrap at frame 15. The expected
result is a complete payload whose bytes match the source byte for byte, and a
`test_ch17: ok` line with no warnings.

Measure the same transfer with a block size of 4 and a block size of 0. In the
first case the receiver asks for a flow-control frame every four consecutive
frames; in the second it asks for none. Both must reassemble the same payload.
The difference is in the number of flow-control frames on the wire, not in the
result.

### Lab 2 — Independent: Verify a signed image and mutate the header

Build a version 1 image for slot A with the header, payload, payload CRC, and
signature all populated. Transfer it to the bootloader and install it. Confirm
that `committed(SlotId::a)` is true, that the commit word is present, and that
`minimum_version()` advanced to 2.

Then build a version 2 image for slot B, raise the header's image version to 3,
recompute the header CRC, and leave the old signature in place. Transfer it and
attempt to install. The expected refusal is `signature_invalid`: the header CRC
is correct, the payload CRC is correct, and the version is above the floor, so
the signature is the only gate that can catch the mutation. A payload-only
signature would have accepted this image. Record which byte changed and why the
signing bytes changed with it.

### Lab 3 — Challenge: Design a rollback-safe update with a torn slot

Remove the safety net. Erase slot A while slot B holds a committed version 2
image, program two words of a version 3 image into slot A, and stop. Call
`recover()`. The expected result is slot B, a rollback count of 1, and slot A
erased. Repeat the cycle once more and confirm that the rollback count reaches
2 and never decreases. Then call `recover()` with nothing torn and confirm the
`nothing_to_roll_back` error and an unchanged counter.

Now change the order: program the commit word before the payload. Explain why
the test that presses the reset pin at each word boundary fails, and what the
commit word's position has to do with the failure. The challenge is to keep the
old image bootable through every possible loss point, not merely to make the
happy path install.

### Common Pitfalls

::: {.pitfall title="Pitfall: verify after write"}
Verifying the signature after the image has been programmed means a tampered
image has already reached flash. The write may have erased the only valid slot,
and the verification result arrives too late to undo it. Root cause: the gate
order is wrong. Fix: verify the header, the length, the address, both CRCs, the
version, and the signature before the first erase. `install` in this chapter
does exactly that, and the test asserts that a refused image leaves the
committed slot untouched.
:::

::: {.pitfall title="Pitfall: sign the payload only"}
A payload-only signature leaves the load address and the version outside the
authenticated region. An attacker can flip the load address, keep the payload
and its CRC, and the bootloader will program a valid payload to the wrong
address. Root cause: the signed bytes are narrower than the programmed bytes.
Fix: hash the serialized header with the signature field zeroed, followed by
the payload. The host test forges exactly this attack and expects
`signature_invalid`.
:::

::: {.pitfall title="Pitfall: erase the only copy first"}
Erasing the active slot before the inactive slot is verified turns a power dip
into a brick. The transport can be perfect and the image can be valid, but if
the old copy is gone and the new copy is incomplete, the device has nothing to
boot. Root cause: the update order treats the inactive slot as the only slot.
Fix: keep the committed slot until the staging slot's commit word is written,
and make rollback erase the torn slot rather than the valid one.
:::

::: {.pitfall title="Pitfall: treat CRC-32 as a security check"}
A CRC-32 detects accidental corruption with high probability, but it is linear
and recomputable. Anyone who can modify the image can also recompute the
checksum. Root cause: confusing an error-detecting code with an authenticator.
Fix: keep the CRC for corruption and add a signature over header and payload;
the two mechanisms answer different questions. The test tampers with a payload
byte and shows that the CRC catches it without the signature, then tampers with
the header and shows that only the signature catches that.
:::

### Chapter Summary

An ISO-TP bootloader is a chain of trust that happens to use a segmented
transport. The transport guarantees that bytes arrive in order and that the
receiver can pace the sender; it guarantees nothing about whether the bytes
should be believed. The image header is 128 bytes of magic, versions, length,
load address, payload CRC, header CRC, and a 64-byte signature. The signature
covers the serialized header with its signature field zeroed, followed by the
payload, so a header mutation invalidates the signature even when the payload
CRC is still correct.

The dual-bank manager keeps two word-addressed slots and writes the commit
record last: payload CRC, version, commit word. A slot is valid only when the
commit word is present. A slot that is programmed without a commit word is
staging, and `rollback()` erases it, keeps the committed slot, and increments a
monotonic counter. The active slot is never the target of an erase until the
staging slot is verified and committed. That is what turns a power dip at
eighty percent of the transfer from a brick into a recoverable event.

The arithmetic is simple and worth memorising: 566 consecutive frames for a
3968-byte image, about 5.8 seconds at 500 kbit/s with a 10 ms STmin, a 12-bit
length field that fits the image with 127 bytes to spare, and a 32-bit CRC that
misses a random error with probability at most \(2^{-32}\). The signature is
what the CRC cannot be: a check that survives an attacker who knows the
algorithm.

### Exercises

#### Exercise 1

A 3840-byte application image is sent with a 128-byte header over classical
CAN at 500 kbit/s. Compute the number of consecutive frames \(N_{CF}\), the
total frame count, and the transfer time for STmin = 10 ms and for STmin = 0.
Assume a frame time of 260 µs including stuffing. Then repeat for a 64-byte
CAN FD payload where the first frame carries 62 bytes and each consecutive
frame carries 63, and explain why the frame count falls by roughly a factor of
nine.

#### Exercise 2

The receiver sees the following PCI bytes on consecutive frames: 0x1F, 0x80,
then 0x2E, 0x2F, 0x20, 0x21. Decode the 12-bit total length, the sequence
numbers, and the wrap point. State the sequence the receiver expects after
0x2F, and what happens if the frame with sequence 0 arrives before the frame
with sequence 15. Then compute the byte offset of the first byte of the frame
with sequence 0, given that the first frame carried six payload bytes.

#### Exercise 3

An image header has `length = 3840`, `load_address = 0x08020000`,
`payload_crc32 = 0xDEADBEEF`, and `header_crc32` computed over the header with
the CRC and signature fields zeroed. Explain why the header CRC must be
computed with the signature field zeroed, why the signature must be computed
after the header CRC is final, and what happens if the two computations are
performed in the opposite order. Derive the byte range of the signature and the
byte range of the header CRC from the layout table.

#### Exercise 4

A dual-bank manager has two slots of 4096 bytes, a three-word commit record at
words 1021, 1022, and 1023, and a rollback counter. Slot A is committed at
version 1 and slot B is committed at version 2. A version 3 image is being
staged in slot A when power fails after word 900. Describe the state of both
slots, the result of `select_boot_slot()`, the result of `rollback()`, and the
value of the rollback counter. Then explain why the counter must not reset to
zero after a successful boot, and what a replay of the version 1 image would do
against a floor of 3.

#### Exercise 5

Design a C++20 change to `IsoTpEngine` that rejects a flow-control frame with a
reserved STmin value of 0x80 and a flow-control frame with status overflow, and
show where `Expected<T, E>` prevents the caller from ignoring either refusal.
Then add a host-test check that fails if the engine accepts an out-of-sequence
consecutive frame, and explain why the check has to press the sequence at the
wrap point rather than at frame 2. List the exact conversion and lifetime rules
the change must respect to keep the normative build at zero warnings.

### Connections

Chapter 16's CANopen object discipline supplies the request-response pattern
that the bootloader reuses for its flow-control handshake; this chapter
replaces the object dictionary with an image header and a commit record.
Chapter 15's SAE J1939 segmentation vocabulary explains why the first frame
carries the total length and why consecutive frames carry sequence numbers,
while this chapter adds the signature and the bank policy. Chapter 12's CAN FD
controller turns the eight-byte frame into a 64-byte frame, which changes the
frame count but not the state machine. Chapter 11's bit timing sets the 260 µs
frame time used in the transfer budget. Chapter 10's MISRA discipline is the
reason the implementation returns `Expected` from every fallible operation and
the reason the normative build treats every warning as an error.

Appendix B holds the STM32 FDCAN register map and the message-RAM layout that
the transport uses; Appendix A holds the Cortex-M reset and vector-table
registers that the bootloader rewrites after a successful install. Chapter 1's
linker script is the other half of the same contract: the bootloader is the
reset path again, with the dual-bank header and the vector table in one chain
of trust.