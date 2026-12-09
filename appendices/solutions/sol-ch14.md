# Chapter 14 — DBC, Serialization, Codegen

The five exercises are worked in the order they appear in the chapter. Each
solution states the computation, the result, and the engineering consequence.
The symbol table below is shared by all five.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(y\) | physical value (torque, speed) | N·m, km/h |
| \(r\) | raw count carried in the field | count |
| \(s\) | declared start bit | bit position |
| \(L\) | field length | bit |
| \(b_0, b_1\) | payload byte 0 and byte 1 | byte |
| \(f\) | DBC factor | unit per count |

#### Exercise 1 — Torque counts and the transposition

The torque signal is Motorola 7|16, \(f = 0.1\) N·m/count, offset
\(-1000\) N·m. The raw count of a physical value is

$$
r = \frac{y - \text{offset}}{f} = \frac{y + 1000}{0.1} = (y + 1000) \cdot 10 .
$$

For the three values:

$$
r(-500) = 500 \cdot 10 = 5000 = \mathtt{0x1388},
$$

$$
r(+100) = 1100 \cdot 10 = 11000 = \mathtt{0x2AF8},
$$

$$
r(4500) = 5500 \cdot 10 = 55000 = \mathtt{0xD6D8}.
$$

Under the Motorola walk the most significant byte comes first, so
\(b_0 = \lfloor r/256 \rfloor\) and \(b_1 = r \operatorname{mod} 256\):

| \(y\) | \(r\) | \(b_0\) | \(b_1\) | Intel \(b_0, b_1\) |
|:--|--:|:--|:--|:--|
| −500 | 5000 | 0x13 | 0x88 | 0x88, 0x13 |
| +100 | 11000 | 0x2A | 0xF8 | 0xF8, 0x2A |
| 4500 | 55000 | 0xD6 | 0xD8 | 0xD8, 0xD6 |

The Intel column is the same count with the bytes exchanged: the little-endian
walk puts the LSB in byte 0.

For the frame \(\{0x10, 0x27\}\) the two decodes are

$$
r_{\text{Intel}} = 0x10 + 0x27 \cdot 256 = 16 + 9984 = 10000,
\qquad y = 10000 \cdot 0.1 - 1000 = 0\ \text{N·m},
$$

$$
r_{\text{Motorola}} = 0x10 \cdot 256 + 0x27 = 4135,
\qquad y = 4135 \cdot 0.1 - 1000 = -586.5\ \text{N·m}.
$$

So the Intel walk decodes the frame to 0 N·m and the Motorola walk to
−586.5 N·m. The consequence is the opening lesson in one line: the same two
bytes are two different measurements, and nothing in the payload says which
one is intended — only the descriptor does. On the wire grid both values are
exact decimals; a host test compares them with a tolerance because
\(0.1\) is not a binary fraction.

#### Exercise 2 — Occupancy masks and the first collision

All three signals live in the first 16 positions, so word 0 carries every
mask and words 1–7 are zero. Motorola 7|8 walks \(7,6,\ldots,0\), which is the
whole of byte 0:

$$
\operatorname{mask}(A) = \mathtt{0x00FF}.
$$

Intel 0|4 occupies positions 0–3, and Intel 4|8 occupies positions 4–11:

$$
\operatorname{mask}(B) = \mathtt{0x000F},
\qquad
\operatorname{mask}(C) = \mathtt{0x0FF0}.
$$

\(C\) cannot be handled by a single-byte rule because \(s + L = 4 + 8 = 12 > 8\):
its low nibble sits in byte 0 bits 4–7 and its high nibble in byte 1 bits 0–3.
\(B\) fits because \(0 + 4 = 4 \le 8\).

The intersections are

$$
A \cap B = \mathtt{0x000F} \neq 0,
\qquad
A \cap C = \mathtt{0x00F0} \neq 0,
\qquad
B \cap C = \mathtt{0x0000}.
$$

With declaration order \(A, B, C\), the second signal \(B\) collides with
\(A\) at positions 0–3; the first colliding position is 0, and
`DbcDatabase::parse` returns `DbcError::overlap`. If the order were
\(A, C, B\), \(C\) would collide with \(A\) at positions 4–7 and the first
colliding position would be 4. The parse is atomic: the error propagates and
no partial database escapes, so a file with one bad signal cannot half-load.

#### Exercise 3 — A window the field cannot reach

For a field of width \(L\) the representable raw span is

$$
r_{\min} = \begin{cases} -2^{L-1} & \text{signed} \\ 0 & \text{unsigned} \end{cases},
\qquad
r_{\max} = \begin{cases} 2^{L-1} - 1 & \text{signed} \\ 2^{L} - 1 & \text{unsigned} \end{cases}.
$$

Because the factor is positive, \(y = f r + \text{offset}\) is monotone
increasing in \(r\), so the reachable physical interval is

$$
\left[\,\text{offset} + f r_{\min},\ \text{offset} + f r_{\max}\,\right].
$$

The predicate is therefore

$$
\text{window within field}
\iff
\min \ge \text{offset} + f r_{\min}
\ \wedge\
\max \le \text{offset} + f r_{\max}.
$$

It belongs in `DbcSignal::scale_ok()` (or a sibling checked by
`SignalCodec::validate`), so both the codec and the parser reject the same
wrong descriptor. For a signed 8-bit field with \(f = 1\), offset 0, the
reachable interval is \([-128, 127]\): the window \([-128\,|\,127]\) passes,
and \([-200\,|\,200]\) fails on both endpoints, so parse must return
`DbcError::bad_scale`.

The existing `bad_scale` pins are the `bad_factor` vector in
`check_error_paths()` and its text twin `negative_factor` in
`check_database_error_paths()`: both pin \(f > 0\). The new rule needs a third
vector, a window outside the field, and it changes the meaning of the check
from "the scale is well-formed" to "the scale and the field agree". The
engineering consequence: a window that the field cannot reach guarantees
silent saturation at both rails for every value near the boundary, so the
file is self-contradictory and must fail at load, where the supplier can fix
it, not at encode, where the firmware can only clamp.

#### Exercise 4 — Two walks, two values

With \(f = -0.1\) and offset 799, the bytes \(\{0x12, 0x34\}\) decode as

$$
r_{\text{Intel}} = 0x12 + 0x34 \cdot 256 = 13330,
\qquad
y_{\text{Intel}} = 13330 \cdot (-0.1) + 799 = -534.0,
$$

$$
r_{\text{Motorola}} = 0x12 \cdot 256 + 0x34 = 4660,
\qquad
y_{\text{Motorola}} = 4660 \cdot (-0.1) + 799 = 333.0.
$$

The difference is \(333.0 - (-534.0) = 867.0\). In general, for a two-byte
frame,

$$
r_{\text{Intel}} - r_{\text{Motorola}}
= (b_0 + 256 b_1) - (256 b_0 + b_1)
= 255 (b_1 - b_0),
$$

so

$$
\Delta y = f \cdot 255 (b_1 - b_0)
= (-0.1) \cdot 255 \cdot (0x34 - 0x12)
= (-0.1) \cdot 255 \cdot 34
= -867.0.
$$

The sign of \(\Delta y\) carries the sign of \(f\) as well as the byte order:
had the factor been \(+0.1\), the same frame would differ by \(+867.0\). A
bench test that checks one value cannot separate the two errors — a wrong
factor sign and a wrong walk can conspire to agree on that one value while
disagreeing on every other, because the two mistakes multiply rather than
add. Pin the bytes and the factor independently, as `test_ch14.cpp` does with
`check_convention_is_not_interchangeable()` and the `signed16` vector.

#### Exercise 5 — The inverse proof and the conversion rule

Let \(x \in [0, 2^L)\) with bits \(x_j = (x \gg j) \& 1\), \(j = 0,\ldots,L-1\).
Define the position map \(\varphi\) by

$$
\varphi(j) =
\begin{cases}
s + j & \text{Intel} \\
s & j = L - 1 \\
\text{next}(\varphi(j+1)) & j < L - 1 \end{cases}
\quad\text{with}\quad
\text{next}(p) =
\begin{cases}
p + 15 & p \equiv 0 \pmod 8 \\
p - 1 & \text{otherwise.}
\end{cases}
$$

`pack_raw` writes \(x_j\) at \(\varphi(j)\); `unpack_raw` reads position
\(\varphi(j)\) into bit \(j\). Both loops visit the field bits in the same
order — \(j = 0, 1, \ldots, L-1\) for Intel, \(j = L-1, L-2, \ldots, 0\) for
Motorola — so the \(i\)-th iteration of the encoder writes exactly the bit
that the \(i\)-th iteration of the decoder reads. Induct on the iteration
index with the hypothesis that after \(i\) iterations every bit already
visited satisfies \(\text{unpacked}_j = x_j\): the base case is the empty
assignment; the step reads position \(\varphi(j_i)\), which by injectivity of
\(\varphi\) was written by this iteration and by no other, so the new bit
joins the hypothesis. After \(L\) iterations every \(j\) is covered, hence
\(\text{unpack}(\text{pack}(x)) = x\) for every \(x < 2^L\);
`pack_raw` masks with \(\text{mask\_raw}\), so a caller who passes wider
values gets the low \(L\) bits and the identity holds on the masked value.

Injectivity of \(\varphi\): for Intel it is immediate. For Motorola, reduce
positions modulo 8. Each step either subtracts 1 or, at residue 0, adds 15,
which is \(-1\) modulo 8; so the residue decreases by 1 modulo 8 and cycles
through all eight residues in eight steps. In any block of eight consecutive
steps exactly one position is a multiple of 8, and that step adds 16 relative
to eight subtractions, so

$$
\varphi(j - 8) = \varphi(j) + 8 .
$$

Different blocks differ in absolute position by multiples of 8, and within a
block the residues are distinct, so no position repeats. Since the walk
visits exactly \(L\) distinct positions,
\(\operatorname{popcount}(\operatorname{occupancy}) = L\) — the mask has one
bit per field bit, which is the property `DbcDatabase::parse` relies on when
it tests two signals' masks for intersection.

The conversion rule is: raw bit \(j\) is carried at exactly the position the
descriptor's walk assigns to \(j\). It is a bijection on the visited set, so
the inverse statement is also true, but only relative to the same descriptor.
No convention-independent translation exists: position 7 carries raw bit 7
under Intel 0|16 (where \(\varphi(j) = j\)) and raw bit 15 under Motorola
7|16 (where \(\varphi(15) = 7\)). A decoder that maps positions to bits
without \(s\), \(L\), and the order is guessing; the two conventions agree
only on frames whose involved bytes happen to be equal.