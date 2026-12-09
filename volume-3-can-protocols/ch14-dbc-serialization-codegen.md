## DBC, Serialization, Codegen

::: {.chaptermeta}
Chapter 14 of 17 · Volume III · Time O(1) pack/unpack · Space O(1) frame
:::

A DBC file is an encoding contract. Every signal it declares fixes a start bit, a length, a byte order, a sign, a scale, an offset, and a value window, and every producer and consumer of that signal must agree on all of them. The frame itself carries no vocabulary. The CAN arbitration identifier says which message is on the wire; the cyclic redundancy check says the bits arrived intact; nothing on the bus says what a pair of bytes means. That meaning lives entirely in the contract, and a code generator is the machine that turns the contract into pack and unpack functions. When the generator and the contract disagree about one attribute, the firmware still runs, the bus still sees frames, and the value is still wrong.

::: {.patterncard title="Core invariant"}
A CAN signal is an encoding contract: bit position, length, endianness, scale, and offset must agree across every producer and consumer.
:::

### Learning Objectives

After this chapter you can:

1. Read a `BO_`/`SG_` record and state which attributes fix the wire layout and which fix the physical meaning.
2. Derive the absolute bit position of any raw bit for both the Intel and the Motorola convention, and state the conversion rule that is valid inside one byte.
3. Quantise a physical value to a raw count with round-half-away-from-zero, decode it back with \(y = mx + b\), and bound the quantisation error.
4. Pack and unpack signals across byte boundaries in O(1) time and O(1) space, with no pointer arithmetic beyond the frame array.
5. Prove with host tests that pack and unpack are inverses on boundary-crossing vectors, and that the two byte-order conventions are not interchangeable.
6. Parse a DBC subset into a fixed-capacity database that rejects out-of-frame and overlapping signals at parse time, returning `embedded::Expected` instead of a sentinel value.

### The Problem

#### Line 4 — the torque that would not move

The second failure at Line 4 was quiet. The torque request displayed 1.2 N·m at zero command and 1.2 N·m at full command. Drivers felt the axis respond, the bus showed no errors, and every bench frame decoded correctly. The DBC declared a 16-bit Motorola signal; the generated packer treated the start bit as if it were the least significant bit of an Intel field, and the hand-written decoder in the receiver implemented the DBC sawtooth order. Each end was wrong in a way that partially undid the other's error, and the two agreed on every test vector the bench used — vectors whose command values were small enough that the disagreement stayed inside the low bytes. The plant disagreed the first time a real load arrived.

The mechanism is worth stating precisely, because it is not a bus fault. A DBC start bit is not a byte order and it is not a bit index in the usual sense: it is an anchor into the DBC numbering, and the convention attached to the signal decides how the remaining bits walk away from the anchor. Intel declares the start bit as the least significant bit and walks upward. Motorola declares the start bit as the most significant bit and walks the sawtooth — descending inside a byte, then dropping fifteen positions at each byte boundary to continue at bit 7 of the next byte. A generated packer that applies the Intel walk to a Motorola declaration writes a bit-scrambled payload; a decoder that applies the sawtooth to those bytes is not its inverse. The pair is broken, but it is broken symmetrically, so a test suite that exercises only one end with one convention proves nothing.

Why is the failure invisible? Three reasons, and each one is a design lesson. First, the arithmetic is associative in the wrong way: for raw values that fit in one byte, the two conventions coincide, so every hand-written bench vector passed. Second, the scale is forgiving: a byte swap moves the raw count by a factor of 256, which multiplies the displayed error by 0.1 N·m per count, so half the scrambled readings still looked plausible for a torque axis. Third, the CAN frame's own protections — stuff bits, CRC, acknowledgement — protect the bits on the wire, not the meaning of the bits. A protocol defect that both ends implement consistently is not visible to any physical-layer check.

### The Solution

The invariant is one descriptor per signal and one codec per descriptor. A `DbcSignal` record holds the name, the start bit, the length, the byte order, the signedness, the factor, the offset, the declared minimum and maximum, and the unit. A `SignalCodec` provides `pack_raw` and `unpack_raw` as exact inverses on the raw bit pattern, `quantise` and `decode` as the physical-value bridge, and `window_ok` as the plausibility check. A `DbcDatabase` parses the `BO_`/`SG_` subset of a DBC file into fixed-capacity storage, rejecting any signal that leaves its message payload and any signal whose occupied bit positions collide with an earlier signal in the same message. Every fallible operation returns `embedded::Expected<T, DbcError>`; there is no sentinel that overlaps the domain, no global error flag, and no throw.

Three properties turn the descriptor from documentation into enforcement.

First, the bit walk is explicit. Intel positions are `start + i` for raw bit `i`; Motorola positions follow the DBC sawtooth recursion. The two walks produce different payloads for the same raw value, and the codec has no default that silently selects one: the convention is a field of the descriptor, and it is exercised by tests.

Second, the quantisation contract is fixed in both directions. Forward, `raw = round((physical − offset) / factor)` with round-half-away-from-zero and saturation to the range the field width can represent. Backward, `physical = factor × raw + offset` with sign extension for signed fields. The two are inverses on the wiring grid, and the error is bounded by half a count in the forward direction.

Third, the tests are generated from the signal table. The same vector that the code generator emits into the producer's test is compiled into the receiver's test, so both ends are checked against one artifact. The vectors include patterns whose bits alternate across every byte boundary — the pattern that separates Intel from Motorola — and a deliberate cross-check that decodes a Motorola frame with the Intel walk and asserts the result differs.

### Theoretical Foundations & Hardware Architecture

#### What a DBC signal declares

A DBC file is a text database. A message record begins with `BO_` and carries the arbitration identifier and the payload length; a signal record begins with `SG_` and carries the layout and the scaling. The subset that matters for a codec is small and worth naming attribute by attribute.

| Attribute | Example | Fixes | Units |
|:--|:--|:--|:--|
| name | `Torque` | identity across tools | — |
| start bit | `7` | the anchor position | bit |
| length | `16` | the field width | bit |
| byte order | `@0` Motorola, `@1` Intel | the walk from the anchor | — |
| sign | `+` unsigned, `-` signed | two's-complement on the wire | — |
| factor | `0.1` | physical units per count | N·m/count |
| offset | `-1000` | physical value at raw zero | N·m |
| minimum | `-1000` | plausibility window | N·m |
| maximum | `5500` | plausibility window | N·m |
| unit | `"N.m"` | display only | — |

The first four attributes fix the wire layout; the remaining six fix what the bits mean. A codec that gets the layout right and the scale wrong produces a precise, repeatable, wrong value — the most expensive kind, because it survives and passes through every downstream filter.

#### Byte order is a walk, not an endpoint

The payload is a byte array, and the DBC numbers its bits as absolute positions. Position \(p\) lives in byte \(p \operatorname{div} 8\) at bit \(p \operatorname{mod} 8\), where bit 0 is the least significant bit of that byte. This is the same convention the controller uses when it shifts bytes onto the bus: byte 0 leaves first, least significant bit first. What differs between Intel and Motorola is the mapping from a raw bit index (0 is the least significant bit of the value) to an absolute position.

Intel numbers consecutively: raw bit \(i\) lands at position `start + i`. The start bit is the least significant bit of the field, and the field grows upward. Motorola anchors at the most significant bit: the start bit is the first bit transmitted of the field, and each subsequent raw bit is one less significant. Inside a byte the walk descends; at a byte boundary it jumps. The DBC sawtooth is not an accident: the standard numbers Motorola start bits so that a left-to-right reading of the DBC agrees with the order in which bits appear on the bus.

#### Why the two conventions are not interchangeable

For a field that fits inside one byte, the two conventions describe the same bits: the Motorola start bit is the Intel start bit plus `length − 1`, and both walks visit the same positions in opposite directions. Across bytes they diverge permanently, because the byte order itself differs. Take the raw value `0x1234` in a 16-bit field. Intel at start 0 writes `{0x34, 0x12}` — the low byte first, little-endian. Motorola at start 7 writes `{0x12, 0x34}` — the high byte first, big-endian. Same raw value, same length, different payload. Neither is wrong; the contract chooses one and both ends must implement the choice.

This is why the failure at Line 4 could not be caught by a type system and why a codec needs runtime tests rather than assertions about intent. The descriptor is a value; the walk is a function; the test is the proof that the function matches the contract. A generated packer is only as good as the vectors that exercise it, and the vectors must include the pattern that crosses a byte boundary with alternating bits — the one pattern on which every wrong walk disagrees with the right one.

### Mathematical Derivation

#### Absolute position and byte decomposition

Every position in the derivation is an absolute bit position \(p\) counted from the first payload byte, least significant bit first.

$$
p = 8B + r, \qquad 0 \le r \le 7.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(p\) | absolute bit position in the payload | bit |
| \(B\) | byte index, \(B = \lfloor p/8 \rfloor\) | byte |
| \(r\) | bit index inside the byte, \(r = p \operatorname{mod} 8\) | bit |
| \(s\) | DBC start bit | bit |
| \(L\) | signal length | bit |

#### The Intel walk

For an Intel field, raw bit \(i\), counted from the least significant bit, lands at

$$
p_{\text{Intel}}(i) = s + i, \qquad i = 0, \ldots, L - 1 .
$$

The occupied set is the contiguous interval \([s, s + L - 1]\). The field fits the payload when \(s + L \le 8N\), where \(N\) is the payload size in bytes. The last byte touched is \(B_{\max} = \lfloor (s + L - 1)/8 \rfloor\), so the number of payload bytes the field spans is

$$
B_{\text{span}} = \left\lceil \frac{r_s + L}{8} \right\rceil, \qquad r_s = s \operatorname{mod} 8 .
$$

For a classic frame with \(N = 8\) and \(L \le 64\), \(B_{\text{span}} \le 9\) in general and exactly 8 for a whole-frame field, which is why the codec can always work directly on the frame array with no temporary buffer and no prologue.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(i\) | raw bit index from the least significant bit | bit |
| \(r_s\) | start-bit offset inside its byte | bit |
| \(B_{\text{span}}\) | payload bytes spanned by the field | byte |
| \(N\) | payload size | byte |

#### The Motorola walk

For a Motorola field the start bit is the most significant bit, and the walk is the sawtooth recursion

$$
p(0) = s, \qquad p(i+1) =
\begin{cases}
p(i) + 15, & p(i) \operatorname{mod} 8 = 0, \\
p(i) - 1, & \text{otherwise}.
\end{cases}
$$

The recursion encodes both rules at once: inside a byte the position descends by one, and at the byte's least significant bit it jumps up fifteen places — one byte up, and from bit 0 to bit 7 of that byte. Raw bit \(i\) counted from the most significant bit is written at \(p(i)\); equivalently, the raw bit at position \(p(i)\) has significance \(L - 1 - i\).

For the common case of a byte-aligned start, \(s = 8q + 7\), the recursion has the closed form

$$
p(i) = 8\left(q + \left\lfloor \frac{i}{8} \right\rfloor\right) + \left(7 - (i \operatorname{mod} 8)\right), \qquad i = 0, \ldots, L - 1 .
$$

The closed form shows the intent directly: the high-order byte occupies the start byte, the next eight bits occupy the next byte, and so on — the field is big-endian, byte by byte.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(q\) | start byte index for a byte-aligned start | byte |
| \(i\) | raw bit index from the most significant bit | bit |

#### The conversion rule and its boundary

Suppose a field is declared Intel with start \(s\) and length \(L\). Under what condition does an equivalent Motorola declaration exist? The Motorola start must be the position of the most significant bit, \(s + L - 1\), and the walks must produce the same position for every raw bit. Comparing the two walks position by position, this holds exactly when no byte-boundary jump occurs inside the field, that is, when

$$
s + L \le 8\left\lfloor \frac{s}{8} \right\rfloor + 8
\qquad\Longleftrightarrow\qquad
r_s + L \le 8 .
$$

So the conversion rule is:

$$
s_{\text{Motorola}} = s_{\text{Intel}} + L - 1
\quad\text{valid if and only if the field lies inside one byte.}
$$

Outside that condition no renumbering exists, because the conventions order whole bytes differently: Intel is little-endian across bytes and Motorola is big-endian. A multi-byte field cannot be converted; it can only be declared under one convention and implemented by both ends, which is exactly what the generated vector table enforces.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(s_{\text{Motorola}}\) | equivalent Motorola start bit | bit |
| \(s_{\text{Intel}}\) | original Intel start bit | bit |

#### Quantisation, rounding, and error

The wire carries a raw count; the application wants a physical value in newton-metres. The contract is affine in both directions:

$$
y = m x + b, \qquad x = \frac{y - b}{m},
$$

with \(m\) the factor and \(b\) the offset. The inverse direction is not exact when \(x\) is not an integer count, so the codec defines rounding. Raw counts form the uniform grid \(y_k = m k + b\); quantisation maps a physical value to the nearest grid point, with ties resolved away from zero:

$$
k = \operatorname{sgn}(z)\left\lfloor |z| + \tfrac{1}{2} \right\rfloor,
\qquad z = \frac{y - b}{m}.
$$

The worst-case error of one quantisation is half a count:

$$
|y - y_k| \le \frac{m}{2} .
$$

For the torque signal, \(m = 0.1\) N·m per count, so the grid step is 0.1 N·m and the guaranteed rounding error is at most 0.05 N·m. The declared window \([b_{\min}, b_{\max}] = [-1000, 5500]\) N·m maps to raw counts \([0, 65000]\), which fits the 16-bit unsigned field with 535 counts to spare.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(m\) | factor, physical units per count | N·m/count |
| \(b\) | offset, physical value at raw zero | N·m |
| \(y_k\) | physical value of raw count \(k\) | N·m |
| \(z\) | unrounded count before rounding | count |
| \(k\) | rounded raw count | count |

#### Two's complement and saturation

A signed field carries its value in two's complement across \(L\) bits. The raw pattern \(u\) of a signed count \(x\) is

$$
u = \begin{cases} x, & x \ge 0, \\ x + 2^{L}, & x < 0, \end{cases}
\qquad\text{and conversely}\qquad
x = \begin{cases} u, & u < 2^{L-1}, \\ u - 2^{L}, & u \ge 2^{L-1}. \end{cases}
$$

The test \(u \ge 2^{L-1}\) is the sign-bit extraction: the top bit of the field is set exactly for negative values. Sign extension to a wider machine word copies that bit into every higher position, which is what the codec does when it decodes.

Quantisation saturates to the representable range before packing, because a count outside the field width has no representation on the wire and silently truncating its low bits would alias a full-scale command to a small one:

$$
x_{\min} = \begin{cases} 0, & \text{unsigned}, \\ -2^{L-1}, & \text{signed}, \end{cases}
\qquad
x_{\max} = \begin{cases} 2^{L} - 1, & \text{unsigned}, \\ 2^{L-1} - 1, & \text{signed}. \end{cases}
$$

Saturation is not a silent clamp: the caller can compare the decoded value against the declared window with `window_ok`, and a saturated command is visible as the rail value rather than as a wrapped one. For the torque signal at full command, the physical value 5500 N·m quantises to count 65000 and the payload carries `0xFDE8`.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(u\) | raw two's-complement pattern in \(L\) bits | count |
| \(x_{\min}\) | saturated lower count bound | count |
| \(x_{\max}\) | saturated upper count bound | count |

#### Cost and the number of byte orders

Each pack or unpack visits exactly \(L\) bit positions, reads or writes one byte each time, and performs constant work per bit, so both operations are \(O(L)\) with \(L \le 64\) fixed by the contract: memory \(O(1)\), time bounded by 64 iterations. The database parse scans the text once and stores at most `kMaxMessages` messages and `kMaxSignals` signals, so its memory is \(O(1)\) independent of the file and its time is \(O(\text{file length})\).

Finally, count the possible byte orders for a field that spans \(k\) bytes. The \(k\) bytes can be permuted in \(k!\) ways, but DBC canonically names exactly two: Intel places the least significant byte first, Motorola places the most significant byte at the start bit. All other permutations are describable but non-canonical, which is why a codec has two paths and not a permutation parameter. Testing both canonical paths against golden vectors therefore covers the entire space of DBC-conformant payloads.

### Pattern Recognition

A DBC defect rarely looks like a bus problem. The frame arrives, the CRC passes, the error counters are clean, and the value is wrong — sometimes by a little, sometimes by a factor of 256. The table maps the observable symptom to the mechanism behind it and to the first diagnostic move.

| Cue | Mechanism | First move |
|:--|:--|:--|
| A reading is plausible but off by a factor near 256 | The two conventions order whole bytes differently; a byte swap multiplies the raw count by 256 | Compare the raw wire bytes against a golden vector that crosses a byte boundary |
| Bench frames decode, loaded frames do not | Every bench value fit in one byte, where both walks coincide | Generate vectors from the signal table at both extremes of each field |
| A negative reading decodes as a large positive | The field was zero-extended instead of sign-extended | Test the top bit of the field; sign-extend before scaling |
| A full-scale command wraps to a small value | The encoder truncated the count instead of saturating it | Quantise against the field-width limits; keep the DBC window as plausibility metadata |
| The generator and a hand-written decoder disagree | Two implementations of one contract, one of them wrong | Make one header the source of truth and compile the same vectors into both ends |
| A malformed DBC parses without complaint | The parser indexed blindly instead of validating as it scanned | Return `Expected` at the first bad token; reject spill and overlap at parse time |
| Zero command reads a small nonzero value | The start bit was interpreted as an LSB anchor for a Motorola signal | Walk the declared convention; verify the sawtooth across a byte boundary |

The last row is the Line 4 symptom. Its mechanism is the reason this chapter insists on golden vectors that cross a byte boundary: inside a single byte, the Intel walk and the Motorola walk visit the same positions, so a defect in the anchor convention is invisible to any test whose values are small.

### Structured Diagrams & Register Maps

The two walks over the same 16-bit value tell the whole story. Both diagrams carry the raw value `0x1234`; the wire bytes differ.

```text
Intel, start = 0, length = 16, raw = 0x1234

byte:       0                                1
bit:        7  6  5  4  3  2  1  0           7  6  5  4  3  2  1  0
raw bit:    7  6  5  4  3  2  1  0          15 14 13 12 11 10  9  8
value:      0  0  1  1  0  1  0  0           0  0  0  1  0  0  1  0
            \_____ 0x34 = low byte ____/     \_____ 0x12 = high byte ____/
wire:       { 0x34, 0x12 }

Motorola, start = 7, length = 16, raw = 0x1234

byte:       0                                1
bit:        7  6  5  4  3  2  1  0           7  6  5  4  3  2  1  0
raw bit:   15 14 13 12 11 10  9  8           7  6  5  4  3  2  1  0
value:      0  0  0  1  0  0  1  0           0  0  1  1  0  1  0  0
            \_____ 0x12 = high byte ___/     \_____ 0x34 = low byte _____/
wire:       { 0x12, 0x34 }
```

The sawtooth at the heart of the Motorola walk, drawn for a 24-bit field that spans three bytes:

```text
Motorola sawtooth, start = 7, length = 24

position:   7  6  5  4  3  2  1  0 | 15 14 13 12 11 10  9  8 | 23 22 21 20 19 18 17 16
raw bit:   23 22 21 20 19 18 17 16 | 15 14 13 12 11 10  9  8 |  7  6  5  4  3  2  1  0
            \_______ byte 0 ________|________ byte 1 _______|________ byte 2 _______/

            raw bit 0 sits at absolute position 8, raw bit 15 at position 7,
            and the jump 0 -> 15 is the byte-boundary rule: up one byte, then to bit 7.
```

The bit-level layout table for both signals, absolute position by absolute position:

| Position | Byte | Bit in byte | Signal role, Intel start 0, length 16 | Signal role, Motorola start 7, length 16 |
|:--|:--|:--|:--|:--|
| 0 | 0 | 0 | raw bit 0 (LSB) | raw bit 8 |
| 4 | 0 | 4 | raw bit 4 | raw bit 12 |
| 7 | 0 | 7 | raw bit 7 | raw bit 15 (MSB) |
| 8 | 1 | 0 | raw bit 8 | raw bit 0 (LSB) |
| 15 | 1 | 7 | raw bit 15 (MSB) | raw bit 7 |
| 16 | 2 | 0 | not occupied | not occupied |

A single byte of this table — positions 7 and 8 — contains the entire failure mode. Position 7 is an interior bit for Intel and the most significant bit for Motorola; position 8 is an interior bit for Intel and the least significant bit for Motorola. A decoder that applies the wrong walk to positions 7 and 8 still reproduces the correct value for every raw count below 256, which is exactly the bench-frame illusion that hid the Line 4 defect.

### Implementation — Verified C++20

Three types separate the contract, the codec, and the parse. `DbcSignal` is a value: a bounded name, a bounded unit, the start bit, the length, the byte order, the sign, and the four scale fields. `SignalCodec` is stateless — every operation is a `static constexpr` function — because a codec has no state that is not in the descriptor. `DbcDatabase` is a fixed-capacity parse result: at most four messages and sixteen signals, with each message recording the slice of the signal array that belongs to it.

Three decisions make the implementation hard to misuse. First, names and units are bounded `std::array` fields rather than pointers, so a parsed signal is a value that can be copied out of the database and outlived it — there is no view into the source text and no lifetime that can dangle. Second, the byte-order walk is a function of the descriptor, and the codec has no default path that guesses: `ByteOrder::intel` and `ByteOrder::motorola` select explicit loops, and the test pins both. Third, validation happens where the raw bits are still a run of positions rather than a decoded number: `DbcDatabase::parse` rejects a signal that leaves its payload and a signal whose occupancy mask collides with an earlier signal's, and every codec entry point calls `check` against the frame size before it touches a payload byte.

`quantise` is the only floating-point-heavy path, and its contract is stated in the code: round half away from zero, saturate to the range the field width can represent, and treat a non-finite input as an error rather than a silent rail. The two's-complement pattern of a signed field is produced as the low `length` bits, exactly as the wire carries it, so `pack_raw` and `quantise` can be composed without a second masking rule.

```cpp
@@INCLUDE:code/include/can/ch14_dbc_codec.hpp@@
```

```cpp
@@INCLUDE:code/tests/test_ch14.cpp@@
```

**Footprint.** `DbcSignal` is 72 bytes: a 24-byte name, a 2-byte start bit, a 1-byte length, a 1-byte byte-order enumeration, a 1-byte sign flag, three bytes of padding, four doubles (factor, offset, minimum, maximum) totalling 32 bytes, an 8-byte unit, and tail padding. `SignalCodec` is stateless; an object is one byte and every operation is a `static constexpr` function, so the compiler is free to inline the codec into its callers. `DbcDatabase` is 1200 bytes: four 8-byte messages, sixteen 72-byte signals, and two 8-byte counters. That is less than fifteen CAN FD frames of RAM for a complete parse result, with no heap, no static storage beyond the objects themselves, and no lookup table. A host `-Os` build of a translation unit that calls every public operation measures 2,660 bytes of `.text` in total, with the largest single routine — `quantise` — at 313 bytes and the two walks between 209 and 218 bytes each. The Cortex-M4 build is expected to land in the same range, because the wide arithmetic is confined to the 64-bit position accumulator and the four double scale fields.

**Time complexity.** `pack_raw` and `unpack_raw` visit exactly `length` bit positions, at most 64, read or write one byte per visit, and use no temporary buffer: O(1) memory, and a worst-case bound of 64 iterations that is known at compile time. `quantise` and `decode` are O(1): one division or multiplication, one comparison bracket, one sign extension. `occupancy` walks the same field once. `DbcDatabase::parse` scans the text once and stores a fixed number of records, so its time is O(file length) with O(1) memory; `find` is O(kMaxMessages × kMaxSignals), bounded at 64 name comparisons. No operation iterates over the payload size, the number of nodes, or the file length in a loop that nests.

**MISRA C++:2023 rationale.** Every narrowing conversion is explicit: `static_cast<u16>` in the position arithmetic, `static_cast<u8>` at the byte read and write, and `static_cast<u64>` or `static_cast<i64>` at the value-format boundaries. The scoped enumerations have fixed underlying types, every object has a member initializer, and no parameter is unused. There is no `reinterpret_cast`, no dynamic allocation, no exception, no RTTI, and no virtual dispatch. Pointer arithmetic is limited to the monotone cursor over the NUL-terminated DBC text, which never dereferences past the terminator and never subtracts. The constants with semantic meaning — `kMaxBit`, `kNameCapacity`, `kUnitCapacity`, the capacities — are named class members rather than literals in the logic. The one floating-point-to-integer conversion in `quantise` is guarded by ordered comparisons so no out-of-range cast is possible, and rounding is written explicitly rather than left to the ambient rounding mode; the negated comparisons are the deliberate NaN-total form, and a non-finite input returns `DbcError::not_finite` rather than a value. Every fallible operation returns `Expected` and is marked `[[nodiscard]]`, so an ignored result is a warning, not a silent state change. The deviation from a strict reading of the rule against bit operations is confined to `write_bit`, `read_bit`, and the occupancy masks; each is documented at the point of use and each operates on `u64` and `u8` values, never on a C++ bit-field, which the chapter's register rule forbids.

### Lab 1 — Guided: Rebuild the Line 4 frame

Build the chapter test with the command from the front of the book:

```bash
g++ -std=c++20 -Wall -Wextra -Werror -pedantic -Wconversion \
    -Wsign-conversion -Wshadow -Wundef -fno-exceptions -fno-rtti \
    -Icode/include -Icode/tests code/tests/test_ch14.cpp -o /tmp/test_ch14
/tmp/test_ch14
```

The expected last line is `test_ch14: ok`. The torque signal from the opening failure is:

```text
 SG_ Torque : 7|16@0+ (0.1,-1000) [-1000|5500] "N.m" SteeringECU
```

Compute the raw counts as `raw = (y - offset) / factor`, fill in the byte column by walking positions 7→0 then 15→8, and only then write a host program that parses the line, packs each value with `pack_physical`, and prints the payload bytes:

| Physical value | Raw count | Raw hex | Motorola bytes |
|:--|--:|:--|:--|
| −1000.0 N·m | 0 | 0x0000 | 0x00, 0x00 |
| 0.0 N·m | 10000 | 0x2710 | 0x27, 0x10 |
| 5500.0 N·m | 65000 | 0xFDE8 | 0xFD, 0xE8 |

Run the program and confirm each row. Decode the middle frame with `unpack_physical` and check `window_ok` on the result. Now predict the Intel encodings of the same raw counts before running: the LSB moves to byte 0 bit 0, so the pairs become {0x00, 0x00}, {0x10, 0x27}, and {0xE8, 0xFD}. Pack the same counts with an Intel 0|16 signal and confirm. The conventions agree only when the two payload bytes are equal; count 10000 is transposed, a difference a bench check on small counts never sees.

The mutation check: copy the header to a scratch directory, swap the two walk loops so Intel uses `next_motorola_bit` and Motorola uses `start_bit + i`, rebuild, and re-run. The round-trip sweep still passes, because pack and unpack still agree with each other; `check_convention_is_not_interchangeable()` fails on the pinned Motorola bytes. A round trip proves self-consistency; only pinned wire bytes prove the convention.

### Lab 2 — Independent: The saturation rails

The speed signal is declared

```text
 SG_ Speed : 23|16@0- (0.01,0) [0|250] "km/h" Gateway
```

It is signed, so the field represents raw in [−32768, 32767]. Compute the raw pattern, the decoded value, and `window_ok` for each of five inputs before running: −40, 300, 250, 400, and −400 km/h. Expected:

| Input | Scaled | Raw pattern | Decoded | window_ok |
|:--|--:|:--|--:|:--|
| −40 | −4000 | 0xF060 | −40.0 | false |
| 300 | 30000 | 0x7530 | 300.0 | false |
| 250 | 25000 | 0x61A8 | 250.0 | true |
| 400 | 40000 | 0x7FFF | 327.67 | false |
| −400 | −40000 | 0x8000 | −327.68 | false |

Write a host test that pins both the raw pattern and the decoded value, then explain the rows. 250 is the declared boundary and the only row the window accepts. −40 and 300 are outside the window but inside the field, so the codec transmits them exactly: the window is a plausibility contract, and a violation is a diagnostic event, not a clamping instruction. 400 and −400 are outside the field, so the codec rails at 327.67 and −327.68; the loss on the high row is 72.33 km/h, and the receiver cannot distinguish "the value was 327.67" from "the value saturated" without the window check. State the policy in one sentence: quantise clamps at the field rails, the sender flags window violations instead of clamping them away, and the pair (value, window_ok) preserves what a single number cannot.

### Lab 3 — Challenge: Generate the vectors

Hand-pinned bytes do not scale to a fleet of DBC files. Write a generator that reads `BO_`/`SG_` lines and emits `dbc_vectors.hpp`: a constexpr table of `{message_id, signal_name, raw, expected_bytes[8]}` plus a `rejects` table of malformed lines with their expected error. The generator is a lab artifact; keep it outside `code/include/` and `book/`. Four requirements:

1. Deterministic: two runs on the same DBC produce byte-identical output.
2. Derived, not copied: the expected bytes come from the generator's own walk, not from the chapter test.
3. Cross-checked: for every Motorola vector, recompute the absolute positions with the independent sawtooth in `code/include/proto/dbc.hpp` — `embedded::proto::dbc::Signal::big_bit(start, index)`, where `index` is counted from the field's most significant bit — and assert the two agree.
4. Self-testing: emit a test that packs each vector through `SignalCodec`, compares bytes, unpacks and compares raw, and feeds each `rejects` row through `DbcDatabase::parse`, checking the named error.

If the generator and the codec disagree on one bit, one of them is wrong; do not adjust the generator until the header's walk is what you believe it is. Acceptance: the generated header compiles under the normative flags and its test prints ok, at least one vector uses a Motorola start other than 7, and at least one Motorola length is not a multiple of 8, so the sawtooth is exercised away from its friendly special case.

### Common Pitfalls

::: {.pitfall title="The start bit is the least significant bit"}
In the Motorola convention the start bit is the most significant bit of the field, and the walk counts down inside the byte before dropping 15 positions at the boundary. An implementation that assumes "start = LSB, count up" — or that special-cases 7|16 as a plain big-endian byte swap — passes every bench frame with one signal and misplaces bits the moment another signal has a different start or length. The fix is structural: derive every position from `next_motorola_bit`, and pin vectors at non-7 starts such as 12|12 and 23|16 so the special case cannot pass.
:::

::: {.pitfall title="The declared window is the encoder's clamp"}
The DBC window is a contract with the vehicle, not a representation limit. `quantise` clamps at the field rails, where information is genuinely lost; clamping at the window instead fabricates values inside it and erases the evidence of a fault. A sender that has already clamped cannot tell the receiver that 300 was impossible; a receiver that reports only the decoded number cannot tell 327.67 from a saturated 400. Keep the pair (value, window_ok) and flag the violation.
:::

::: {.pitfall title="An implicit cast is not rounding"}
`static_cast<i64>` truncates toward zero, so 0.9 becomes 0 and −0.9 becomes 0 — not the half-away-from-zero contract the codec states. Implicit conversions hide inside mixed arithmetic, and `-Wconversion` is the only alarm; every boundary in the header converts explicitly. Non-finite inputs are the second half: NaN fails every ordered comparison, so a clamp ladder written as `if (x > high)` / `else if (x < low)` routes NaN to an unrelated branch or an out-of-range cast. The negated comparisons in `quantise` are the NaN-total form; a non-finite input returns `DbcError::not_finite`.
:::

::: {.pitfall title="A parser that trusts its input"}
A DBC file is external data: it arrives from a supplier, a tool version, or a production line, and every line is guilty until proven valid. Overlapping signals make two writers fight over one bit; a signal that spills past the payload writes into the next byte's territory; `@2` byte order, a DLC of 65, an orphan `SG_`, and a negative factor are all one-line files away from a silent corruption. Validate at parse time with named errors — `overlap`, `frame_too_small`, `start_out_of_range`, `bad_syntax`, `bad_scale`, `capacity_full` — and leave nothing half-written when a parse fails.
:::

### Chapter Summary

A DBC signal is one contract with six fields: start, length, byte order, sign, scale, and window. The byte order is a walk over absolute bit positions — Intel counts up from the start, Motorola counts down and drops 15 at every byte boundary — and the walk, not the value, is what the two conventions disagree about: the same raw count produces transposed bytes, and the same bytes produce different raw counts. `SignalCodec` implements the contract as stateless constexpr functions: `pack_raw` and `unpack_raw` are exact inverses; `quantise` scales, rounds half away from zero, saturates at the field rails, and returns the wire bit pattern; `decode` sign-extends and scales back; `window_ok` reports plausibility separately, because the declared window is a contract with the vehicle, not a representation limit. `DbcDatabase` parses the text once into fixed-capacity storage and rejects overlaps, spills, and malformed lines with named errors, so a bad file cannot silently produce a wrong frame. The test pins both conventions byte-for-byte and fails when either walk is swapped; the footprint is under 1.5 KB, and no operation allocates, throws, or reads an unvalidated position.

### Exercises

#### Exercise 1

The reference torque signal is Motorola 7|16 with factor 0.1 and offset −1000. Compute the raw counts and payload bytes for −500 N·m, +100 N·m, and 4500 N·m. Then give the bytes an Intel 0|16 signal produces for the same raw counts. Finally, a frame arrives with bytes {0x10, 0x27}: which walk decodes it to 0 N·m, and what does the other walk decode it to?

#### Exercise 2

A message carries three signals. Signal A is Motorola 7|8, signal B is Intel 0|4, and signal C is Intel 4|8. Give the occupancy word 0 for each; explain why C cannot be read with a single-byte rule, in terms of `start + length` against the byte width; and state which pairs collide when `DbcDatabase::parse` builds the mask and which error the first collision returns.

#### Exercise 3

`DbcSignal::scale_ok()` requires a positive factor and an ordered window. Extend the validation rule so the declared window must be reachable by the field width: every physical value in [minimum, maximum] must lie inside the range the raw field can represent. Give the predicate in terms of raw limits, and apply it to a signed 8-bit field with factor 1 and offset 0: window [−128|127] passes, window [−200|200] must return `DbcError::bad_scale`. Which existing test vector pins the current `bad_scale` rule?

#### Exercise 4

A two-byte frame {0x12, 0x34} arrives for a 16-bit signal with factor −0.1 and offset 799. Decode it under Intel 0|16 and under Motorola 7|16, and compute the difference of the two values. Then generalise: for a factor \(f\) and the same bytes, express the difference in terms of \(f\) and the two raw counts, and explain why a sign error in the factor compounds rather than cancels the walk mismatch.

#### Exercise 5

Prove, by induction on the iteration index, that `pack_raw` and `unpack_raw` are exact inverses for every raw value whose set bits fit in `length` bits, under both walks. Show that each iteration visits the same absolute position in both functions, and that the map from field-bit index to position is injective, so no position is visited twice and the occupancy mask has exactly `length` bits set. Then state the conversion rule ("raw bit \(i\) is carried at the position the walk assigns to \(i\)") and show that no convention-independent rule exists: position 7 carries raw bit 7 under Intel 0|16 but raw bit 15 under Motorola 7|16.

### Connections

Chapter 11 derived the bit time and the sampling point; a DBC file is where the resulting signal layout is recorded. Chapter 12's FDCAN message RAM is the frame store that `Frame` models, and the DLC rule the codec enforces is the length the controller transmits. Chapter 13's error counters are ordinary signals to this codec — diagnostics and torque live in the same serialization contract. Chapter 15's J1939 stack reuses the parameter-group idea in a standardized, self-describing form; Chapter 16's CANopen maps process data through hand-written PDO descriptors, the same start/length/order contract without a DBC file; Chapter 17's ISO-TP reassembles payloads above this layer, and the two must not be confused — ISO-TP moves bytes, DBC gives them meaning. Appendix C works every exercise.

