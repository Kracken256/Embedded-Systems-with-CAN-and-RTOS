### Chapter 18 — UART, RS-485 Framing

#### Exercise 1 — A 25 MHz clock at 115.2 kbit/s

The prescaler register holds sixteen times the functional divider. With
\(f_{\text{ck}} = 25\ \text{MHz}\), \(f_{\text{baud}} = 115{,}200\ \text{bit/s}\),
and \(N_{\text{OS}} = 16\), the exact value is

$$
P = \frac{16\,f_{\text{ck}}}{f_{\text{baud}}\,N_{\text{OS}}}
  = \frac{16 \times 25{,}000{,}000}{115{,}200 \times 16}
  = \frac{25{,}000{,}000}{115{,}200}
  = 217.0139.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(f_{\text{ck}}\) | kernel clock | Hz |
| \(f_{\text{baud}}\) | requested bit rate | bit/s |
| \(N_{\text{OS}}\) | oversampling ratio | ticks/bit |
| \(P\) | fractional prescaler, sixteen times the divider | 1/16 |

The register cannot hold \(217.0139\), so it holds \(P = 217\), a functional
divider of \(217/16 = 13.5625\). The rate the tuple produces is

$$
f_{\text{actual}} = \frac{16\,f_{\text{ck}}}{P\,N_{\text{OS}}}
= \frac{16 \times 25{,}000{,}000}{217 \times 16}
= \frac{25{,}000{,}000}{217}
= 115{,}207.373\ \text{bit/s},
$$

floored to \(115{,}207\) bit/s. The systematic error is therefore

$$
\varepsilon_{\text{p}}
= \frac{f_{\text{actual}} - f_{\text{baud}}}{f_{\text{baud}}}
= \frac{115{,}207.373 - 115{,}200}{115{,}200}
= 64.0\ \text{ppm}.
$$

The header reports \(63\) ppm because `rate_error_ppm()` floors the scaled
actual rate before it subtracts; the exact remainder is \(64.0\) ppm and the
node runs fast. The sign is part of the composition: a fast sender and a slow
receiver add their deviations, while two errors of the same sign partly cancel.

For an 8N1 frame, \(B = 10\), and the solver chooses tick 8 because the target
is 500 permille. The phase budget is

$$
\delta_{\max} = \frac{\min(8, 8) \times 10^6}{(10 - 1) \times 16 + 8}
= \frac{8{,}000{,}000}{152}
= 52{,}631\ \text{ppm}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(B\) | bit times in the character | bit |
| \(k\) | sample tick | tick |
| \(\delta_{\max}\) | usable relative rate difference | ppm |

Two RC oscillators at opposite two-percent corners produce

$$
\delta_{\text{osc}} = \frac{1.02}{0.98} - 1 = 0.040816 = 40{,}816\ \text{ppm}.
$$

Both nodes use the same 25 MHz clock and the same \(P = 217\), so both
prescaler errors are \(+64\) ppm and cancel in the ratio:

$$
\frac{(1.02)(1 + 64 \times 10^{-6})}
     {(0.98)(1 + 64 \times 10^{-6})}
= \frac{1.02}{0.98}.
$$

The end-to-end difference is 40,816 ppm against a 52,631 ppm budget, so the
8N1 tuple is valid with 11,815 ppm of margin.

At 8E1 the frame has \(B = 11\) and the majority-vote point is tick 9, so

$$
\delta_{\max} = \frac{\min(9, 7) \times 10^6}{(11 - 1) \times 16 + 9}
= \frac{7{,}000{,}000}{169}
= 41{,}420\ \text{ppm}.
$$

The same end-to-end difference of 40,816 ppm now passes by only 604 ppm. Parity
cost 11,211 ppm of budget and left almost nothing. The 604 ppm margin is smaller
than one tick of start-edge quantisation: if the receiver detects the edge one
tick late, the effective point is 10/16, the budget falls to 35,294 ppm, and the
tuple fails. The 8E1 tuple is valid at the nominal tick but not robust. Moving
the vote to tick 8 raises the nominal budget to 47,619 ppm, and a late edge then
moves the effective point to tick 9, whose 41,420 ppm still passes by 604 ppm.
The better repair is one exact clock: the 14.7456 MHz reference removes the
prescaler error and leaves only the oscillators.

#### Exercise 2 — Six phase budgets and the slip at 4.836 percent

The phase budget is the distance from the sample point to the nearer edge,
divided by the number of bit times from the start edge to the last sample:

$$
\delta_{\max}(B, k)
= \frac{\min(k,\,N_{\text{OS}} - k) \times 10^6}
       {(B - 1)N_{\text{OS}} + k},
\qquad N_{\text{OS}} = 16.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(B\) | bit times in the character | bit |
| \(k\) | sample tick, one-based | tick |
| \(N_{\text{OS}}\) | oversampling ratio | ticks/bit |
| \(\delta_{\max}\) | usable relative rate difference | ppm |

Evaluating the six combinations gives:

| Frame | \(B\) | \(k\) | \(s = k/16\) | Numerator | Denominator | \(\delta_{\max}\) (ppm) |
|:--|--:|--:|--:|--:|--:|--:|
| 8N1 | 10 | 8 | 500 permille | 8,000,000 | 152 | 52,631 |
| 8N1 | 10 | 9 | 562 permille | 7,000,000 | 153 | 45,751 |
| 8N1 | 10 | 10 | 625 permille | 6,000,000 | 154 | 38,961 |
| 8E1 | 11 | 8 | 500 permille | 8,000,000 | 168 | 47,619 |
| 8E1 | 11 | 9 | 562 permille | 7,000,000 | 169 | 41,420 |
| 8E1 | 11 | 10 | 625 permille | 6,000,000 | 170 | 35,294 |

The 9/16 point is not the maximum-margin point because the sample sits to the
right of the bit centre. Its distance to the right edge is \(7/16 = 43.75\)
percent, while its distance to the left edge is \(9/16 = 56.25\) percent; the
nearer edge is the right one. Tick 8 is symmetric at 50 percent and has the
larger margin. Tick 9 is the centre of the three-sample majority vote
(ticks 8, 9, 10), chosen so a single noise spike cannot flip the result, and the
vote costs 6,199 ppm at \(B = 11\) and 6,880 ppm at \(B = 10\). The vote is a
noise decision, not a timing decision, and the table makes its timing cost
explicit.

For the 8E1/9/16 case with \(B = 11\), the last sample is at

$$
t_{\text{last}} = (B - 1 + s)T = (10 + 9/16)T = 10.5625\,T.
$$

With \(T = 1/115{,}200 = 8.681\ \mu s\) and \(\delta = 0.04836\), the slip is

$$
\Delta t = 10.5625 \times 0.04836 \times 8.681\ \mu s
= 0.5108 \times 8.681\ \mu s
= 4.434\ \mu s.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T\) | one bit time at 115.2 kbit/s | µs |
| \(t_{\text{last}}\) | time of the last sample after the start edge | bit |
| \(\delta\) | end-to-end relative rate difference | 1 |
| \(\Delta t\) | accumulated slip at the last sample | µs |

The distance from the 9/16 sample to the right edge is

$$
(1 - 9/16)T = (7/16)(8.681\ \mu s) = 3.798\ \mu s.
$$

The slip exceeds the distance to the edge by \(4.434 - 3.798 = 0.636\ \mu s\).
The last sample has crossed into the next bit by more than half a microsecond,
which is why the field link changed D7 and still passed parity. The budget
comparison says the same thing in ppm: 48,358 ppm against 41,420 ppm, an excess
of 6,938 ppm, and \(6{,}938 \times 10^{-6} \times 10.5625 \times 8.681\ \mu s =
0.636\ \mu s\).

#### Exercise 3 — The 14.7456 MHz reference clock at 16x and 8x

At \(f_{\text{ck}} = 14.7456\ \text{MHz}\), \(f_{\text{baud}} = 115{,}200\)
bit/s, \(N_{\text{OS}} = 16\), the exact prescaler is

$$
P = \frac{16 \times 14{,}745{,}600}{115{,}200 \times 16}
= \frac{14{,}745{,}600}{115{,}200}
= 128.
$$

The value is an integer, so the register holds \(P = 128\), the functional
divider is \(128/16 = 8\), and the `BRR` encoding is mantissa 8 and fraction 0:

$$
\text{BRR} = (8 \ll 4) \mid 0 = 0x0080.
$$

The actual rate is

$$
f_{\text{actual}} = \frac{16 \times 14{,}745{,}600}{128 \times 16}
= 115{,}200\ \text{bit/s},
$$

with zero systematic error. The 8E1 budget at tick 9 is still 41,420 ppm,
because the budget depends on \(B\), \(k\), and \(N_{\text{OS}}\), not on the
clock. The clock only removes the prescaler term from the end-to-end
composition.

With `OVER8 = 1` the peripheral oversamples eight times per bit. The prescaler
formula still uses sixteen times the functional divider, but \(N_{\text{OS}}\)
is now 8:

$$
P = \frac{16\,f_{\text{ck}}}{f_{\text{baud}}\,N_{\text{OS}}}
= \frac{16 \times 14{,}745{,}600}{115{,}200 \times 8}
= 256.
$$

The functional divider is \(256/16 = 16\), and the `BRR` field is mantissa 16
and fraction 0, with the fraction now occupying three bits instead of four:

$$
\text{BRR} = (16 \ll 4) \mid 0 = 0x0100.
$$

The actual rate is unchanged:

$$
f_{\text{actual}} = \frac{16 \times 14{,}745{,}600}{256 \times 8}
= 115{,}200\ \text{bit/s}.
$$

The rate does not change because the divider is exact in both modes: halving
the oversampling doubles the functional divider, and the product is the same.
The fraction field is one bit narrower, so the divider resolution halves, but
an integer divider needs no fraction in either mode.

What changes is the sample grid. At 16x the tick spacing is \(1/16 = 62.5\)
permille, so the nearest tick to a target is within 31.25 permille; at 8x the
spacing is \(1/8 = 125\) permille and the nearest tick is within 62.5
permille. With a target of 562 permille, the 16x solver picks tick 9 at 562.5
permille. The 8x solver can choose tick 4 at 500 permille or tick 5 at 625
permille; tick 4 is nearer and gives

$$
\delta_{\max} = \frac{\min(4, 4) \times 10^6}{(11 - 1) \times 8 + 4}
= \frac{4{,}000{,}000}{84}
= 47{,}619\ \text{ppm},
$$

while tick 5 gives

$$
\delta_{\max} = \frac{\min(5, 3) \times 10^6}{84}
= \frac{3{,}000{,}000}{84}
= 35{,}294\ \text{ppm}.
$$

The phase-budget formula is unchanged; the realized budget changes because the
coarser grid changes which sample point is attainable. For this tuple the 8x
mode happens to land at the symmetric 500 permille and gains 6,199 ppm over the
16x tick-9 point. That gain is an accident of the target, not a general rule:
a target of 600 permille has no 8x tick near it, and the same coarseness that
helped here would then force a worse point.

#### Exercise 4 — A strong type for the end-to-end rate difference

The function must compose two factors per node, not add deviations:

$$
\delta_{\text{total}}
= \frac{(1 + \varepsilon_{\text{s}})(1 + \delta_{\text{ps}})}
       {(1 + \varepsilon_{\text{r}})(1 + \delta_{\text{pr}})} - 1,
$$

where the subscripts `s` and `r` name the sender and the receiver. The
precondition is that each input lies in \([-100{,}000, +100{,}000]\) ppm, well
outside any real oscillator or prescaler error but small enough that every
factor stays positive and the \(i64\) intermediate cannot overflow. With that
bound, each node factor lies between \(0.81 \times 10^{12}\) and
\(1.21 \times 10^{12}\), so the difference is at most \(0.4 \times 10^{12}\).
Multiplying by \(10^6\) gives at most \(4 \times 10^{17}\), well below the
\(i64\) maximum of \(9.22 \times 10^{18}\).

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\varepsilon_{\text{s}}, \varepsilon_{\text{r}}\) | oscillator deviations, sender and receiver | 1 |
| \(\delta_{\text{ps}}, \delta_{\text{pr}}\) | prescaler errors, sender and receiver | 1 |
| \(\delta_{\text{total}}\) | end-to-end relative rate difference | 1 |

The formula uses fractions; `NodeRatePpm` carries the same quantities in ppm,
so a \(+20{,}000\) ppm input enters the factor as
\((10^6 + 20{,}000)/10^6 = 1.02\).

A checked free function returns an error for an input outside the precondition.
The result type saturates at \(100{,}000\) ppm, ten percent, because every legal
phase budget in this chapter is below that ceiling; a value at the ceiling is
rejected by every tuple, so the exact magnitude above it cannot change a
decision. The division rounds to nearest rather than truncating, so a composed
number matches the decimal derivation:

```cpp
struct NodeRatePpm {
  i32 oscillator_ppm;
  i32 prescaler_ppm;
};

inline constexpr u32 kUartMaxEndToEndPpm = 100'000u;

class EndToEndRatePpm {
 public:
  constexpr EndToEndRatePpm() noexcept = default;
  [[nodiscard]] constexpr u32 ppm() const noexcept { return ppm_; }
  [[nodiscard]] constexpr bool known() const noexcept { return known_; }

  friend constexpr Expected<EndToEndRatePpm, SerialError>
  two_node_rate_ppm(NodeRatePpm sender, NodeRatePpm receiver) noexcept;

 private:
  explicit constexpr EndToEndRatePpm(u32 ppm) noexcept
      : ppm_{ppm}, known_{true} {}
  u32 ppm_{0};
  bool known_{false};
};

[[nodiscard]] constexpr bool node_rate_valid(NodeRatePpm rate) noexcept {
  constexpr i32 limit = 100'000;
  return rate.oscillator_ppm >= -limit && rate.oscillator_ppm <= limit &&
         rate.prescaler_ppm >= -limit && rate.prescaler_ppm <= limit;
}

[[nodiscard]] constexpr Expected<EndToEndRatePpm, SerialError>
two_node_rate_ppm(NodeRatePpm sender, NodeRatePpm receiver) noexcept {
  if (!node_rate_valid(sender) || !node_rate_valid(receiver)) {
    return unexpected(SerialError::invalid_baud);
  }
  const i64 scale = static_cast<i64>(kUartPpmScale);
  const i64 send = (scale + sender.oscillator_ppm) *
                   (scale + sender.prescaler_ppm);
  const i64 recv = (scale + receiver.oscillator_ppm) *
                   (scale + receiver.prescaler_ppm);
  const i64 difference = send - recv;
  const i64 magnitude = (difference < 0) ? -difference : difference;
  const i64 scaled = (magnitude * scale + recv / 2) / recv;
  const u32 ppm = (scaled > static_cast<i64>(kUartMaxEndToEndPpm))
                      ? kUartMaxEndToEndPpm
                      : static_cast<u32>(scaled);
  return EndToEndRatePpm{ppm};
}
```

The private constructor is the API guard: the only way to obtain a known value
is the friend function that sees both nodes. A default-constructed
`EndToEndRatePpm` is explicitly unknown, not zero. The existing solver can be
wrapped without changing its signature: clear the raw constraint field, let the
solver choose and validate the tuple, then apply the typed end-to-end gate
against the solution's own margin.

```cpp
[[nodiscard]] constexpr Expected<BaudRateSolution, SerialError>
solve_two_node(const UartBaudRateConstraints& inputs,
               EndToEndRatePpm two_node_ppm) noexcept {
  if (!two_node_ppm.known()) {
    return unexpected(SerialError::invalid_baud);
  }
  UartBaudRateConstraints framing = inputs;
  framing.relative_rate_tolerance_ppm = 0u;
  const Expected<BaudRateSolution, SerialError> solved =
      UartBaudRateCalculator::solve(framing);
  if (!solved.has_value()) {
    return solved;
  }
  if (two_node_ppm.ppm() > solved.value().tolerance_ppm) {
    return unexpected(SerialError::clock_drift);
  }
  return solved;
}
```

The in-place change to `UartBaudRateCalculator::solve` is then three edits:
replace the `u32 relative_rate_tolerance_ppm` member of
`UartBaudRateConstraints` with `EndToEndRatePpm end_to_end_rate_ppm`; replace
its `> kUartPpmScale` bound check in `constraints_valid` with
`!constraints.end_to_end_rate_ppm.known()`; and change the gate at the end of
`solve` to compare `constraints.end_to_end_rate_ppm.ppm()` with
`solution.tolerance_ppm`. The rest of the search is untouched, because the
strong type changes who may produce the number, not the arithmetic that
compares it.

A per-node number no longer converts implicitly. A caller who has only the
local datasheet value cannot produce a known `EndToEndRatePpm`; the wrapper
rejects the unknown field as `invalid_baud` instead of silently skipping the
rate gate. A zero difference is still representable, but only as a value that
was composed from two real nodes. A later revision of the header can move the
type into `UartBaudRateConstraints` directly; the wrapper shows the migration
without changing the API this chapter has already verified.

Three tests pin the composition. First, the symmetric case:

```cpp
const auto symmetric =
    two_node_rate_ppm(NodeRatePpm{20'000, 0}, NodeRatePpm{-20'000, 0});
CHECK(symmetric.has_value());
CHECK(symmetric.value().ppm() == 40'816u);
```

A function that squares the deviations instead of composing them returns zero
for \(+2\%\) and \(-2\%\), so this check fails. Second, the multiplicative case:

```cpp
const auto repaired =
    two_node_rate_ppm(NodeRatePpm{20'000, 6'441}, NodeRatePpm{0, 0});
CHECK(repaired.value().ppm() == 26'570u);
```

Adding the two terms gives 26,441 ppm, which is 129 ppm low; the cross term
\((1.02)(1.006441) - 1\) is exactly 26,570 ppm. Third, the saturation and range
case:

```cpp
const auto saturated =
    two_node_rate_ppm(NodeRatePpm{100'000, 0}, NodeRatePpm{-100'000, 0});
CHECK(saturated.value().ppm() == kUartMaxEndToEndPpm);
CHECK(!two_node_rate_ppm(NodeRatePpm{100'001, 0}, NodeRatePpm{0, 0})
           .has_value());
```

The first assertion proves the clamp, and the second proves the precondition is
checked before any multiply.

#### Exercise 5 — A lost COBS code byte and the frame header that catches it

For the payload `[0x00, 0x11]` the encoder emits

```text
[0x01, 0x02, 0x11]
```

The first code byte `0x01` says "zero data bytes before the next zero", so the
decoder appends a zero immediately. The second code byte `0x02` says "one data
byte", which is `0x11`; because that code is below `0xFF` and the input ends
there, the decoder appends no trailing zero and returns length 1.

If the first code byte is lost, the receiver sees `[0x02, 0x11]`. Walking the
same decoder:

| Step | Code | Run | Bytes copied | Output so far |
|:--|--:|--:|:--|:--|
| 1 | `0x02` | 1 | `0x11` | `[0x11]` |
| 2 | end | — | none | `[0x11]` |

The decode succeeds with length 1. It is a valid COBS frame and it is wrong:
the leading zero vanished, so the output is `[0x11]` instead of `[0x00, 0x11]`.
Every field after the lost zero shifts by one byte. If the first byte of the
payload is a register address high byte, the application now writes a different
register; no layer below the application reports an error.

The worst-case encoded length for a payload of \(N = 256\) bytes is

$$
L_{\max} = N + \left\lceil \frac{N}{254} \right\rceil
= 256 + 2 = 258\ \text{bytes}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(N\) | decoded payload length | byte |
| \(254\) | data bytes in a full `0xFF` block | byte |
| \(L_{\max}\) | worst-case encoded length | byte |

The first `0xFF` block carries 254 bytes and the second block carries the
remaining two. A payload ending exactly at 254 bytes produces 255 encoded bytes
and no empty trailing block. The fixed frame buffer is therefore 258 bytes.

The loss is detectable only with a header and a check above the codec. Put both
inside the COBS payload so the codec protects them too:

| Offset | Field | Width | Purpose |
|:--|:--|--:|:--|
| 0 | version and type | 1 byte | dispatch and format revision |
| 1 | decoded length | 1 byte | must equal the decoder's output length |
| 2 | sequence number | 1 byte | detects a duplicated or dropped frame |
| 3 | application payload | 1–251 bytes | the data |
| last 2 | CRC-16/CCITT | 2 bytes | covers header and payload |

With a 256-byte COBS payload, the header and CRC consume five bytes, so the
application payload capacity is 251 bytes. The encoded worst case stays 258
bytes. A receiver that sees `[0x02, 0x11]` decodes one byte, compares it with
the length field, and rejects before the application runs. Even if a corrupted
frame happens to match the length, the CRC over the header and payload fails.
The rule is one sentence: COBS finds the next delimiter, and the CRC proves the
payload.