## Appendix C — Solutions Manual

The full worked solutions for the end-of-chapter labs. Each row names the
chapter, the guided walkthrough, the independent implementation, and the
challenge.

This book carries the worked solutions for Chapters 18–37; the companion volume carries Chapters 1–17.

| # | Chapter | Guided | Independent | Challenge |
|:--|:----------------------------------------|:----------------------------------------|:----------------------------------------|:----------------------------------------|
| 18 | UART, RS-485 Framing | Derive the baud-rate prescaler for a 16x oversampled UART | Add RS-485 DE/RE turnaround timing | Stress the framing machine with a drifting clock |
| 19 | Modbus RTU, ASCII, TCP | Implement the RTU silent-interval timer | Compute CRC-16/IBM by table and by bit | Frame an MBAP request for Modbus TCP |
| 20 | SPI, QSPI, DMA | Derive the setup/hold margins for a 16 MHz SPI clock | Trace a full-duplex DMA transfer across a descriptor ring | Map a QSPI flash into the memory-mapped XIP window |
| 21 | I2C, SMBus, I3C | Compute Rmin and Rmax for a 400 pF bus at 400 kHz | Trace a multi-master arbitration loss | Add an SMBus timeout and a PEC byte |
| 22 | 1-Wire, LIN, SENT | Implement the 1-Wire binary-tree ROM search | Frame a LIN 2.2A schedule table | Decode a SENT nibble from tick time |
| 23 | PROFIBUS DP, PA | Derive SLOT, SDR, and TR from the baud rate | Trace a token rotation across 32 stations | Build an MBP intrinsically safe segment |
| 24 | DeviceNet, CAN, CIP | Run the duplicate MAC ID check | Build a CIP class/instance/attribute dictionary | Choose explicit, polled, COS, or cyclic I/O |
| 25 | HART, FieldComm | Derive the Bell 202 mark and space frequencies | Implement a Goertzel demodulator | Trace a HART burst-mode transaction |
| 26 | BACnet MS/TP, LonWorks | Implement the MS/TP token state machine | Compute the header CRC-8 and data CRC-16 | Encode an APDU tag context |
| 27 | ISO 11783, ISOBUS | Run a VT object-pool upload | Build a Task Controller DDOP | Trace an Extended Transport Protocol transfer |
| 28 | Ethernet MAC, PHY, PTP | Size a zero-copy DMA descriptor ring | Derive the PTP path delay | Tune the PI clock servo |
| 29 | EtherCAT, Internals | Configure an FMMU entry | Implement the working-counter check | Compensate a distributed clock drift |
| 30 | PROFINET RT, IRT | Derive the dynamic frame packing for a cycle | Run a DCP discovery sequence | Measure the MRP failover budget |
| 31 | EtherNet/IP, CIP Sync | Encode the encapsulation header | Derive the RPI from the jitter budget | Synchronize a CIP Sync node |
| 32 | TSN, OPC UA PubSub | Build a gate control list | Derive the guard band from the frame size | Encode an OPC UA PubSub UADP message |
| 33 | FlexRay, TDMA Bus | Derive the macrotick from the cluster clock | Trace the startup and wakeup state machines | Walk the POC state machine |
| 34 | Automotive Ethernet, SOME/IP | Derive the PAM3 symbol rate | Serialize a SOME/IP RPC header | Route a DoIP diagnostic request |
| 35 | Black-Channel Safety | Derive the residual error probability | Implement the SIL 3 CRC and sequence number | Trace the watchdog timer |
| 36 | Industrial Wireless, BLE, LoRa | Derive a BLE connection interval from the deadline | Compute LoRa time-on-air from SF and bandwidth | Close a link budget |
| 37 | Protocol Gateways, Digital Twin | Build the gateway routing matrix | Derive the end-to-end latency budget | Size the ingress and egress rings |

### How to use the solutions

Read the invariant in the chapter first. The solution below the problem is a
witness, not the definition: reconstruct the mechanism from the invariant, then
compare the result. If the two differ, the invariant was too weak.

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

### Chapter 19 — Modbus RTU, ASCII, TCP

#### Exercise 1 — Baud-rate and character-length table

The character time follows from the baud rate and the number of bit times in
one character. Modbus RTU uses an 11-bit character: one start bit, eight data
bits, one parity bit, and one stop bit. The two intervals are fixed multiples
of that character time:

$$
t_{\text{char}} = \frac{N_{\text{char}}}{f_{\text{baud}}},
\qquad
t_{3.5} = \frac{3.5\,N_{\text{char}}}{f_{\text{baud}}},
\qquad
t_{1.5} = \frac{1.5\,N_{\text{char}}}{f_{\text{baud}}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{\text{char}}\) | time on the wire for one character | s |
| \(N_{\text{char}}\) | character length in bit times | bit |
| \(f_{\text{baud}}\) | baud rate | bit/s |
| \(t_{3.5}\) | silent interval that ends a frame | s |
| \(t_{1.5}\) | inter-character interval | s |

For 9600 baud and 11 bits, the arithmetic is

$$
t_{\text{char}} = \frac{11}{9600}\ \text{s} = 1.145833\ \text{ms},
$$

$$
t_{3.5} = 3.5 \times 1.145833\ \text{ms} = 4.010417\ \text{ms}
       = 4010.42\ \mu\text{s},
$$

$$
t_{1.5} = 1.5 \times 1.145833\ \text{ms} = 1.718750\ \text{ms}
       = 1718.75\ \mu\text{s}.
$$

The firmware rounds upward to 4011 µs and 1719 µs, because a boundary that
rounds down declares the frame complete before the specification allows it.
The same computation for the four requested rates is:

| Baud rate | \(t_{\text{char}}\) (11 bit) | Computed \(t_{3.5}\) | Rounded | Computed \(t_{1.5}\) | Rounded | Fixed rule |
|--:|--:|--:|--:|--:|--:|:--|
| 9600 | 1145.8 µs | 4010.4 µs | 4011 µs | 1718.8 µs | 1719 µs | no |
| 19200 | 572.9 µs | 2005.2 µs | 2006 µs | 859.4 µs | 860 µs | no |
| 38400 | 286.5 µs | 1002.6 µs | 1003 µs | 429.7 µs | 430 µs | yes, 1750 / 750 µs |
| 115200 | 95.5 µs | 334.2 µs | 335 µs | 143.2 µs | 144 µs | yes, 1750 / 750 µs |

Above 19.2 kbit/s the specification ignores the character arithmetic and fixes
the intervals at 1750 µs and 750 µs:

$$
t_{3.5} = 1.75\ \text{ms}, \qquad t_{1.5} = 750\ \mu\text{s}
\qquad (f_{\text{baud}} > 19.2\ \text{kbit/s}).
$$

That is why the 38400 and 115200 rows show a computed value and a different
implemented value. The computed value is useful only to see how short the
interval would have become; the fixed value is what the receiver must use.

With a 10-bit character the arithmetic changes by the ratio \(10/11\), or
9.09 percent:

| Baud rate | \(t_{\text{char}}\) (10 bit) | Computed \(t_{3.5}\) | Rounded | Computed \(t_{1.5}\) | Rounded | Fixed rule |
|--:|--:|--:|--:|--:|--:|:--|
| 9600 | 1041.7 µs | 3645.8 µs | 3646 µs | 1562.5 µs | 1563 µs | no |
| 19200 | 520.8 µs | 1822.9 µs | 1823 µs | 781.3 µs | 782 µs | no |
| 38400 | 260.4 µs | 911.5 µs | 912 µs | 390.6 µs | 391 µs | yes, 1750 / 750 µs |
| 115200 | 86.8 µs | 303.8 µs | 304 µs | 130.2 µs | 131 µs | yes, 1750 / 750 µs |

At 9600 baud the 10-bit silent interval is 3646 µs instead of 4011 µs, a
365 µs shortfall. A frame whose last character arrives late in the tolerance
window is then cut in half: the receiver declares complete, runs the CRC over a
prefix, and returns `crc_mismatch` even though the transmitter sent every byte.
The defect is invisible on a short frame and appears on a long write-multiple
request, which is why it survives a bench test.

Modbus does not allow the 10-bit setting on an RTU segment. The standard
character is 11 bits, and the two legal formats are 8 data bits with even
parity and one stop bit (8E1), or 8 data bits with no parity and two stop bits
(8N2). Dropping the parity bit without adding the second stop bit gives 8N1, a
10-bit character that changes the timer arithmetic and may be rejected by a
conforming receiver. Above 19200 baud the fixed rule hides the arithmetic, but
the character format is still non-compliant; a device that checks the line
format will refuse the frame before it ever reaches the CRC.

#### Exercise 2 — CRC-16/IBM by hand

The reflected polynomial is 0xA001, the initial register is 0xFFFF, and there
is no final exclusive-or. The bitwise recurrence is

$$
I_{n+1} =
\begin{cases}
(I_n \gg 1) \oplus \mathrm{0xA001}, & I_n \mathbin{\&} 1 = 1,\\
I_n \gg 1, & I_n \mathbin{\&} 1 = 0.
\end{cases}
$$

For the first byte, 0x01, the register starts at 0xFFFF. The byte is
exclusive-ored into the low byte before the eight shifts:

| Step | Operation | Register |
|:--|:--|--:|
| 0 | initial value | 0xFFFF |
| 1 | XOR 0x0001 | 0xFFFE |
| 2 | shift, bit 0 was 0 | 0x7FFF |
| 3 | shift, bit 0 was 1, XOR 0xA001 | 0x9FFE |
| 4 | shift, bit 0 was 0 | 0x4FFF |
| 5 | shift, bit 0 was 1, XOR 0xA001 | 0x87FE |
| 6 | shift, bit 0 was 0 | 0x43FF |
| 7 | shift, bit 0 was 1, XOR 0xA001 | 0x81FE |
| 8 | shift, bit 0 was 0 | 0x40FF |
| 9 | shift, bit 0 was 1, XOR 0xA001 | 0x807E |

So the register after 0x01 is 0x807E. For the second byte, 0x03:

| Step | Operation | Register |
|:--|:--|--:|
| 0 | XOR 0x0003 into 0x807E | 0x807D |
| 1 | shift, XOR 0xA001 | 0xE03F |
| 2 | shift, XOR 0xA001 | 0xD01E |
| 3 | shift, bit 0 was 0 | 0x680F |
| 4 | shift, XOR 0xA001 | 0x9406 |
| 5 | shift, bit 0 was 0 | 0x4A03 |
| 6 | shift, XOR 0xA001 | 0x8500 |
| 7 | shift, bit 0 was 0 | 0x4280 |
| 8 | shift, bit 0 was 0 | 0x2140 |

The remaining four bytes are tabulated rather than written out step by step;
each row applies the same eight shifts.

| Byte | Register before | Register after |
|:--|--:|--:|
| 0x00 | 0x2140 | 0xF020 |
| 0x00 | 0xF020 | 0xD8F1 |
| 0x00 | 0xD8F1 | 0x8419 |
| 0x01 | 0x8419 | 0x0A84 |

The final CRC is 0x0A84, transmitted low byte first as 0x84, then 0x0A. The
complete frame is

```text
01 03 00 00 00 01 84 0A
```

The table algorithm reaches the same value in one lookup per byte. The table is
built by running the bitwise recurrence for eight shifts starting from the
index, so \(T[0] = \mathrm{0x0000}\) (all shifts of zero stay zero) and
\(T[1] = \mathrm{0xC0C1}\). For each message byte the register update is

$$
I' = (I \gg 8) \oplus T[(I \oplus B) \mathbin{\&} \mathrm{0xFF}].
$$

| Byte | Index \((I \oplus B) \& 0xFF\) | \(T[\text{index}]\) | Register after |
|:--|--:|--:|--:|
| 0x01 | 0xFE | 0x8081 | 0x807E |
| 0x03 | 0x7D | 0x21C0 | 0x2140 |
| 0x00 | 0x40 | 0xF001 | 0xF020 |
| 0x00 | 0x20 | 0xD801 | 0xD8F1 |
| 0x00 | 0xF1 | 0x84C1 | 0x8419 |
| 0x01 | 0x18 | 0x0A00 | 0x0A84 |

The zero-remainder property is now a two-line calculation. After the payload
the register is \(C = \mathrm{0x0A84}\). Append the low byte first:

$$
I = (C \gg 8) \oplus T[(C \oplus \mathrm{0x0084}) \mathbin{\&} \mathrm{0xFF}]
  = \mathrm{0x000A} \oplus T[\mathrm{0x00}]
  = \mathrm{0x000A}.
$$

The index is zero because the appended low byte cancels the low byte of the
register. Append the high byte second:

$$
I = (\mathrm{0x000A} \gg 8) \oplus T[(\mathrm{0x000A} \oplus \mathrm{0x000A})
    \mathbin{\&} \mathrm{0xFF}]
  = 0 \oplus T[\mathrm{0x00}] = 0.
$$

The same argument holds for every message: the low CRC byte cancels the low
register byte, the shift leaves the high byte, and the high CRC byte cancels
it. That is why `Crc16Ibm::check` computes over the frame including its CRC
and compares the result with zero.

#### Exercise 3 — Register-level frame layout

The RTU character is eleven bit times. The receiver synchronizes on the falling
edge of the start bit and samples each following bit in the middle of its bit
time:

| Bit | Field | Idle level | Description |
|--:|:--|:--|:--|
| 0 | start | 1 | falling edge starts the character |
| 1 | data 0 | x | least significant data bit |
| 2 | data 1 | x | |
| 3 | data 2 | x | |
| 4 | data 3 | x | |
| 5 | data 4 | x | |
| 6 | data 5 | x | |
| 7 | data 6 | x | |
| 8 | data 7 | x | most significant data bit |
| 9 | parity | x | even parity over data bits 1 through 8 |
| 10 | stop | 1 | high level closes the character |

The RTU frame wraps the PDU in one address byte at the front and two CRC bytes
at the back. For the read-holding-registers request, the byte layout is:

| Byte | Field | Value | Description |
|--:|:--|--:|:--|
| 0 | slave address | 0x01 | unit selected by the master |
| 1 | function | 0x03 | read holding registers |
| 2:3 | start address | 0x0000 | big-endian register address |
| 4:5 | quantity | 0x0001 | big-endian register count |
| 6 | CRC low | 0x84 | transmitted first |
| 7 | CRC high | 0x0A | transmitted second |

The frame begins after at least \(t_{3.5}\) of silence and ends with \(t_{3.5}\)
of silence. There is no start byte and no end byte.

Modbus ASCII carries the same six payload bytes, but it writes each byte as two
hexadecimal characters between a colon and CR LF. The payload is the address
and the PDU; the LRC is computed over those six bytes:

| Characters | Field | Value | Description |
|:--|:--|:--|:--|
| 1 | start | `:` | opens the frame |
| 2:13 | payload | `010300000001` | two hex digits per byte |
| 14:15 | LRC | `FB` | two's complement of the byte sum |
| 16:17 | end | CR LF | closes the frame |

The complete ASCII frame is the 17-character string

```text
:010300000001FB\r\n
```

The ASCII character itself is transmitted as 7 data bits with even parity and
one stop bit (7E1), ten bit times on the wire. The one-second inter-character
timeout replaces the RTU silent interval, so the same payload has a completely
different delimiter and check.

Modbus TCP keeps the PDU and drops both the address byte and the CRC from the
serial frame. It prepends the seven-byte MBAP header instead:

| Byte | Field | Value | Description |
|--:|:--|--:|:--|
| 0:1 | transaction id | 0x1234 | matches request and response |
| 2:3 | protocol id | 0x0000 | zero for Modbus |
| 4:5 | length | 0x0006 | unit id plus five PDU bytes |
| 6 | unit id | 0x01 | serial slave address |
| 7:11 | PDU | `03 00 00 00 01` | function code and data |

The complete TCP frame is 12 bytes:

```text
12 34 00 00 00 06 01 03 00 00 00 01
```

The comparison between the three framings is:

| Property | RTU | ASCII | TCP |
|:--|:--|:--|:--|
| Delimiter | \(t_{3.5}\) silence | `:` and CR LF | MBAP length field |
| Check | CRC-16/IBM, 2 bytes | LRC, 1 byte | link layer only |
| Address | first byte | first payload byte | MBAP unit id |
| Transaction matching | none | none | MBAP transaction id |
| Encoding | binary | two hex characters per byte | binary |
| Typical timeout | 3.5 character times | 1 second | TCP retransmission |

Only the framing fields change. The function code, the register address, the
quantity, and the byte order of the data are identical in all three, which is
why a gateway can translate between them without parsing the register
semantics.

#### Exercise 4 — C++20 engine design

The in-place `tick(u32)` cannot represent a negative elapsed time. A call such
as `tick(static_cast<u32>(-1))` is a valid unsigned value, 4294967295 µs, and
the saturation branch turns it into a full silent interval: the engine declares
the frame complete after a single byte. The byte count is still checked by
`frame()`, so the frame is rejected as `invalid_frame`, but the state machine
has already moved and the caller cannot tell a bad time from a good one.

The checked overload takes a signed 32-bit value, rejects a negative duration
and a duration that would overflow the stored gap, and only then delegates to
the unchecked `tick`:

```cpp
[[nodiscard]] constexpr Expected<ModbusRtuState, ModbusError>
tick_checked(i32 elapsed_us) noexcept {
  if (elapsed_us < 0) {
    return unexpected(ModbusError::interval_violation);
  }
  const u32 delta = static_cast<u32>(elapsed_us);
  if (delta > (kModbusMaxTimeUs - gap_us_)) {
    return unexpected(ModbusError::interval_violation);
  }
  tick(delta);
  return state_;
}
```

The order matters. Both checks run before `tick` mutates `gap_us_` or the
state, so a rejected call leaves the engine exactly as it was. The
`static_cast<u32>` is reached only after the sign check, so it cannot wrap a
negative value. The unchecked `tick` keeps its saturating behaviour for the
interrupt path, where the caller has already bounded the elapsed time.

A host test that exercises the new contract, including the old hazard, is:

```cpp
ModbusRtuEngine engine({9'600u, 11u});
CHECK(engine.push(0x01u).has_value());
CHECK(engine.state() == ModbusRtuState::receiving);

// The unchecked API turns -1 into 4294967295 us and completes the frame.
ModbusRtuEngine legacy({9'600u, 11u});
CHECK(legacy.push(0x01u).has_value());
legacy.tick(static_cast<u32>(-1));
CHECK(legacy.state() == ModbusRtuState::complete);

// The checked API rejects the same intent and leaves the state alone.
const auto negative = engine.tick_checked(-1);
CHECK(!negative.has_value());
CHECK(negative.error() == ModbusError::interval_violation);
CHECK(engine.state() == ModbusRtuState::receiving);

// The exact boundary is preserved on both sides.
CHECK(engine.tick_checked(4'010).has_value());
CHECK(engine.state() == ModbusRtuState::interval);
CHECK(engine.tick_checked(1).has_value());
CHECK(engine.state() == ModbusRtuState::complete);

// A delta that would overflow the stored gap is rejected before mutation.
ModbusRtuEngine near_wrap({9'600u, 11u});
CHECK(near_wrap.push(0x01u).has_value());
near_wrap.tick(0xFFFF'FF00u);
const auto wrapped = near_wrap.tick_checked(0x0000'0200);
CHECK(!wrapped.has_value());
CHECK(wrapped.error() == ModbusError::interval_violation);
```

The boundary checks use 4010 and 4011 µs at 9600 baud, which are the two sides
of \(t_{3.5}\). The wrap check fills the gap to within 255 µs of
`kModbusMaxTimeUs` and then asks for 512 µs; an implementation that adds first
and checks afterwards would wrap to a small gap and move the state backwards.
The test passes only when the check runs first.

The overload respects the MISRA rules of the header: the signed-to-unsigned
conversion is explicit and guarded, no implicit narrowing occurs, the error is
returned as a value, and the function is `constexpr`, `noexcept`, and free of
allocation.

#### Exercise 5 — Debug the every-third-poll failure

The master at 9600 baud with an 11-bit character uses \(t_{3.5} = 4011\ \mu s\).
The gateway forwards with a 1.7 ms gap, which is 1700 µs. That is shorter than
\(t_{3.5}\) and even shorter than \(t_{1.5} = 1719\ \mu s\), so the master's
receiver never leaves the receiving state between the two responses. The second
response is appended to the first, and the CRC is computed over the
concatenation:

$$
t_{\text{gap}} = 1700\ \mu\text{s} < t_{3.5} = 4011\ \mu\text{s}.
$$

The minimum legal gap is the ceiling of the character arithmetic:

$$
t_{\text{gap,min}} = \left\lceil \frac{3.5 \times 11}{9600}\ \text{s} \right\rceil
                   = 4011\ \mu\text{s}.
$$

The gateway must therefore wait at least 4011 µs, not 1700 µs, between the last
byte it transmits and the first byte of the next response. A practical
implementation adds a small margin, for example 4.5 ms, to cover oscillator
tolerance and interrupt latency.

The queue cadence explains the every-third-poll pattern. The gateway's queue
holds one response on most polls and two responses on every third poll, when a
late response overlaps the current one:

| Poll | Queue depth | Gap to next response | Master result |
|--:|--:|--:|:--|
| 1 | 1 | long, queue empty | frame accepted |
| 2 | 1 | long, queue empty | frame accepted |
| 3 | 2 | 1700 µs | concatenated, CRC fails |
| 4 | 1 | long, queue empty | frame accepted |

The failure is not random and not a sensor fault. It is a queue-depth-dependent
interval violation.

The concatenated stream has sixteen bytes: two copies of
`01 03 00 00 00 01 84 0A`. Its CRC is 0x0B40, not zero, so the frame check
returns `crc_mismatch`. A host test that reproduces the failure is:

```cpp
const std::array<u8, 8> response{
    0x01u, 0x03u, 0x00u, 0x00u, 0x00u, 0x01u, 0x84u, 0x0Au};

ModbusRtuEngine master({9'600u, 11u});
for (const u8 byte : response) {
  CHECK(master.push(byte).has_value());
}
master.tick(1'700u);
CHECK(master.state() == ModbusRtuState::receiving);
for (const u8 byte : response) {
  CHECK(master.push(byte).has_value());
}
master.tick(4'011u);
CHECK(master.state() == ModbusRtuState::complete);
CHECK(master.size() == 16u);
const auto concatenated = master.frame();
CHECK(!concatenated.has_value());
CHECK(concatenated.error() == ModbusError::crc_mismatch);
```

After the 1700 µs tick the state is still receiving, which is the direct
observation of the violation. The second copy is then appended, the final tick
closes the frame, and the CRC rejects it.

The corrected gateway waits \(t_{3.5}\) between responses. The same sixteen
bytes then produce two complete frames:

```cpp
ModbusRtuEngine gateway({9'600u, 11u});
for (const u8 byte : response) {
  CHECK(gateway.push(byte).has_value());
}
gateway.tick(4'011u);
const auto first = gateway.frame();
CHECK(first.has_value());
CHECK(first.value().size() == 6u);

for (const u8 byte : response) {
  CHECK(gateway.push(byte).has_value());
}
gateway.tick(4'011u);
const auto second = gateway.frame();
CHECK(second.has_value());
CHECK(second.value().size() == 6u);
CHECK(second.value()[0] == 0x01u);
CHECK(second.value()[1] == 0x03u);
```

The first `frame()` call succeeds because the eight bytes include the CRC and
the extended frame leaves a zero remainder. The second `push` starts a new
frame because the engine is in the complete state, and the second `frame()`
succeeds for the same reason. The fix is a change to the gateway's forwarding
timer, not to the meters, the CRC, or the master's parser.

### Chapter 20 — SPI, QSPI, DMA

#### Exercise 1 — Setup and hold at 80 MHz with a 3 ns trace

At 80 MHz the clock period is 12.5 ns, so the launch-to-sample room is half a
period:

$$
\frac{T_{\text{clock}}}{2} = \frac{12.5\ \text{ns}}{2} = 6.25\ \text{ns}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{clock}}\) | SPI clock period at 80 MHz | ns |
| \(T_{\text{clock}}/2\) | launch-to-sample room in steady state | ns |

The setup margin subtracts the master output delay, the trace, the slave setup
requirement, the jitter, and the temperature derating:

$$
T_{\text{setup}} = \frac{T_{\text{clock}}}{2}
                 - t_{\text{master,out}} - t_{\text{trace}}
                 - t_{\text{slave,setup}} - t_{\text{jitter}} - t_{\text{temp}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{setup}}\) | round-trip setup margin | ns |
| \(t_{\text{master,out}}\) | master output delay | ns |
| \(t_{\text{trace}}\) | PCB trace delay, one way | ns |
| \(t_{\text{slave,setup}}\) | flash setup requirement | ns |
| \(t_{\text{jitter}}\) | peak-to-peak clock jitter | ns |
| \(t_{\text{temp}}\) | temperature derating | ns |

On the bench the trace is effectively zero:

$$
T_{\text{setup,bench}} = 6.25 - 2 - 0 - 1 - 1 - 1 = 1.25\ \text{ns}.
$$

On the production board the trace is 3 ns:

$$
T_{\text{setup,prod}} = 6.25 - 2 - 3 - 1 - 1 - 1 = -1.75\ \text{ns}.
$$

The hold margin uses the same half period and the slave hold requirement:

$$
T_{\text{hold}} = \frac{T_{\text{clock}}}{2}
                - t_{\text{master,out}} - t_{\text{trace}}
                - t_{\text{slave,hold}} - t_{\text{jitter}} - t_{\text{temp}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{hold}}\) | round-trip hold margin | ns |
| \(t_{\text{slave,hold}}\) | flash hold requirement | ns |
| other symbols | as in the setup equation | ns |

Bench:

$$
T_{\text{hold,bench}} = 6.25 - 2 - 0 - 2 - 1 - 1 = 0.25\ \text{ns}.
$$

Production:

$$
T_{\text{hold,prod}} = 6.25 - 2 - 3 - 2 - 1 - 1 = -2.75\ \text{ns}.
$$

The maximum clock keeps the binding budget exactly at half a period. The
binding budget is the larger of the setup and hold budgets, 9 ns in production:

$$
f_{\text{max}} = \frac{1}{2\left(\max\left(t_{\text{master,out}} + t_{\text{trace}} + t_{\text{slave,setup}},\
t_{\text{master,out}} + t_{\text{trace}} + t_{\text{slave,hold}}\right)
+ t_{\text{jitter}} + t_{\text{temp}}\right)}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(f_{\text{max}}\) | highest clock with both margins non-negative | Hz |
| \(t_{\text{master,out}}\) | master output delay | ns |
| \(t_{\text{trace}}\) | PCB trace delay | ns |
| \(t_{\text{slave,setup}}\) | slave setup requirement | ns |
| \(t_{\text{slave,hold}}\) | slave hold requirement | ns |
| \(t_{\text{jitter}}\) | clock jitter | ns |
| \(t_{\text{temp}}\) | temperature derating | ns |

$$
f_{\text{max}} = \frac{1}{2 \times 9\ \text{ns}}
               = \frac{1}{18 \times 10^{-9}\ \text{s}}
               = 55{,}555{,}556\ \text{Hz}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(9\) | binding hold budget in production | ns |
| \(18\) | full period at the limit, twice the half-period budget | ns |
| \(f_{\text{max}}\) | maximum clock, rounded down by the integer header | Hz |

The header stores the budget in picoseconds and floors the division:
\(10^{12} / 18{,}000 = 55{,}555{,}555\) Hz. The highest standard rate below
that limit that leaves at least 1 ns of hold margin is 50 MHz. At 50 MHz the
half period is 10 ns, so

$$
T_{\text{setup,50}} = 10 - 8 = 2\ \text{ns}, \qquad
T_{\text{hold,50}} = 10 - 9 = 1\ \text{ns}.
$$

| Rate | Half period | Setup budget | Hold budget | Setup margin | Hold margin |
|:--|--:|--:|--:|--:|--:|
| 80 MHz, bench | 6.25 ns | 5 ns | 6 ns | 1.25 ns | 0.25 ns |
| 80 MHz, production | 6.25 ns | 8 ns | 9 ns | −1.75 ns | −2.75 ns |
| 55.56 MHz, production | 9 ns | 8 ns | 9 ns | 1 ns | 0 ns |
| 50 MHz, production | 10 ns | 8 ns | 9 ns | 2 ns | 1 ns |

**Interpretation.** The bench link has only 0.25 ns of hold margin, so the
"clean" logic-analyser capture was already at the edge of the specification.
The production trace consumes 3 ns of the 6.25 ns half period, and the hold
window fails harder than the setup window because the flash hold requirement
is larger than its setup requirement. At 80 MHz production both margins are
negative, which is exactly the corrupted device ID observed on the line. The
55.56 MHz rate is the mathematical limit and has zero hold margin, which is
legal but not manufacturable; 50 MHz restores 1 ns of hold margin and 2 ns of
setup margin. This is a clock-rate repair, not a protocol rewrite.

#### Exercise 2 — Size a DMA descriptor ring for a 64 KiB transfer

The one-shot term is the number of descriptors the whole transfer needs:

$$
N_{\text{total}} = \left\lceil \frac{L_{\text{transfer}}}{B_{\text{descriptor}}} \right\rceil.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(N_{\text{total}}\) | descriptors for the transfer with no CPU refill | descriptors |
| \(L_{\text{transfer}}\) | transfer length | bytes |
| \(B_{\text{descriptor}}\) | payload bytes per descriptor | bytes |
| \(\lceil\cdot\rceil\) | ceiling to the next integer | 1 |

$$
N_{\text{total}} = \left\lceil \frac{65{,}536}{32} \right\rceil = 2048.
$$

The service term is the number of descriptors the DMA consumes while the CPU
is away, plus one free slot so that the producer always finds room when it
wakes:

$$
N_{\text{service}} = \left\lceil \frac{T_{\text{service}}}{T_{\text{descriptor}}} \right\rceil + 1.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(N_{\text{service}}\) | descriptors needed to cover the worst-case service interval | descriptors |
| \(T_{\text{service}}\) | worst-case interval between CPU refills | ns |
| \(T_{\text{descriptor}}\) | time for the DMA to move one descriptor | ns |
| \(1\) | free slot reserved for the producer | descriptors |

For a 250 µs service interval:

$$
N_{\text{service}} = \left\lceil \frac{250{,}000}{200} \right\rceil + 1
                   = 1250 + 1 = 1251.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(250{,}000\) | 250 µs expressed in ns | ns |
| \(200\) | descriptor time | ns |
| \(1250\) | descriptors consumed during the interval | descriptors |
| \(1251\) | service term including the free slot | descriptors |

The ring capacity is the larger of the two terms:

$$
N = \max\left(N_{\text{total}}, N_{\text{service}}\right) = \max(2048, 1251) = 2048.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(N\) | ring capacity | descriptors |
| \(2048\) | one-shot term | descriptors |
| \(1251\) | service term | descriptors |

For a 1 µs service interval:

$$
N_{\text{service}} = \left\lceil \frac{1000}{200} \right\rceil + 1 = 5 + 1 = 6,
\qquad N = \max(2048, 6) = 2048.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(1000\) | 1 µs expressed in ns | ns |
| \(6\) | service term at the short interval | descriptors |
| \(2048\) | ring capacity in both cases | descriptors |

**Interpretation.** The transfer needs 2,048 descriptors because 64 KiB divided
by 32 bytes is exact. At a 250 µs service interval the DMA could consume 1,251
descriptors while the CPU is away, but that is still smaller than the transfer
itself, so the one-shot term sets the capacity. At a 1 µs interval the service
term collapses to 6 and the one-shot term dominates completely. The service
term would overtake the transfer term only when
\(\lceil T_{\text{service}}/200 \rceil + 1 > 2048\), which first happens above
\(T_{\text{service}} = 2047 \times 200\ \text{ns} = 409.4\ \mu\text{s}\). The
average interval is irrelevant: a single preemption longer than the average
drains the ring, and the one extra slot is what keeps the producer from finding
a full ring at the moment it wakes.

#### Exercise 3 — QSPI command layout and window fit

The command clock count is the instruction phase plus the address phase plus
the dummy phase:

$$
n_{\text{command}} = 8\,n_{\text{instr}} + \frac{8\,n_{\text{addr}}}{lanes} + n_{\text{dummy}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(n_{\text{command}}\) | clocks spent on the command phases | clocks |
| \(n_{\text{instr}}\) | instruction width | bytes |
| \(n_{\text{addr}}\) | address width | bytes |
| \(lanes\) | data lanes used for the address phase | 1 |
| \(n_{\text{dummy}}\) | dummy cycles before the data phase | clocks |

Substituting one instruction byte, three address bytes, four lanes, and eight
dummy cycles:

$$
n_{\text{command}} = 8 \times 1 + \frac{8 \times 3}{4} + 8
                   = 8 + 6 + 8 = 22\ \text{clocks}.
$$

At 80 MHz one clock is 12.5 ns, so the command costs

$$
t_{\text{command}} = 22 \times 12.5\ \text{ns} = 275\ \text{ns}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(22\) | command clocks | clocks |
| \(12.5\) | clock period at 80 MHz | ns |
| \(275\) | command time | ns |

A 64-byte burst needs two data clocks per byte:

$$
t_{\text{burst}} = t_{\text{command}} + 2\,L_{\text{burst}}\,T_{\text{clock}}
                 = 275 + 2 \times 64 \times 12.5
                 = 275 + 1600 = 1875\ \text{ns}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{\text{burst}}\) | total burst time including the command | ns |
| \(L_{\text{burst}}\) | payload bytes in the burst | bytes |
| \(2\) | clocks per byte on four lanes | clocks/byte |

The effective bandwidth is the payload divided by the total time:

$$
B_{\text{eff}} = \frac{L_{\text{burst}}}{t_{\text{burst}}}
               = \frac{64\ \text{bytes}}{1875\ \text{ns}}
               = 0.03413\ \frac{\text{bytes}}{\text{ns}}
               = 34.13\ \text{MB/s}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(B_{\text{eff}}\) | effective payload bandwidth | MB/s |
| \(64\) | payload bytes | bytes |
| \(1875\) | total burst time | ns |
| \(0.03413\) | bytes per nanosecond, equal to \(34.13\) MB/s | bytes/ns |

For a 4 KiB burst:

$$
t_{\text{burst}} = 275 + 2 \times 4096 \times 12.5
                 = 275 + 102{,}400 = 102{,}675\ \text{ns},
$$

$$
B_{\text{eff}} = \frac{4096}{102{,}675}
               = 0.03989\ \frac{\text{bytes}}{\text{ns}}
               = 39.89\ \text{MB/s}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(4096\) | payload bytes in a 4 KiB burst | bytes |
| \(102{,}400\) | data-phase time | ns |
| \(102{,}675\) | total burst time | ns |
| \(39.89\) | effective bandwidth | MB/s |

The fit checks apply the window capacity and the four-byte alignment rule:

| Burst | Multiple of 4 | Within 64 MiB | Fits | Reason |
|:--|:--|:--|:--|:--|
| 64 MiB | yes | yes, equal | yes | capacity and alignment both satisfied |
| 64 MiB + 4 | yes | no | no | four bytes past the aperture |
| 6 bytes | no | yes | no | XIP granularity is 32 bits |

**Interpretation.** The command overhead is 275 ns on every transaction. For a
64-byte burst that is 14.7 percent of the 1,875 ns total, so the link delivers
34.13 MB/s against the 40 MB/s raw data phase. For a 4 KiB burst the same
command is only 0.27 percent of the total, and the link reaches 39.89 MB/s. The
fit rule is not a soft preference: a 64 MiB plus four burst crosses the end of
the aperture and a 6-byte burst violates the 32-bit read granularity even
though the window has room. Both must be rejected before the XIP unit is
programmed, which is why `QspiMap::fits()` returns a plain `bool` composed of
the validity, alignment, and capacity gates.

#### Exercise 4 — Decode the SPI control register

The register value is

$$
\text{CR} = \mathtt{0x00024100}
          = 0000\,0000\,0000\,0010\,0100\,0001\,0000\,0000_2.
$$

| Field | Bits | Value | Decoded meaning |
|:--|:--|:--|:--|
| Reserved | 31:24 | `0x00` | keep at reset value |
| `PRESC` | 23:16 | `0x02` | divider \(2+1=3\) |
| `MODE` | 15:14 | `0b01` | CPOL = 0, CPHA = 1, mode 1 |
| `DMA_TX` | 13 | `0` | TX ring disabled |
| `DMA_RX` | 12 | `0` | RX ring disabled |
| `DATA16` | 11 | `0` | 8-bit data |
| `FIFO_THR` | 10:9 | `0b00` | FIFO threshold 1/4 |
| `SPE` | 8 | `1` | SPI enabled |
| Reserved | 7:0 | `0x00` | keep at reset value |

The field extraction is a mask and a shift, not a bit-field read:

$$
\text{PRESC} = \frac{\text{CR} \mathbin{\&} \mathtt{0x00FF0000}}{2^{16}}
             = \frac{\mathtt{0x00020000}}{\mathtt{0x00010000}} = 2.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\text{CR}\) | control-register value | 1 |
| \(\mathtt{0x00FF0000}\) | `PRESC` field mask | 1 |
| \(2^{16}\) | shift that right-aligns the field | 1 |
| \(\text{PRESC}\) | prescaler field value | 1 |

With a 16 MHz master clock, the divider is `PRESC` + 1 and the SPI clock is

$$
f_{\text{SPI}} = \frac{f_{\text{master}}}{\text{PRESC} + 1}
               = \frac{16{,}000{,}000}{3}
               = 5{,}333{,}333\ \text{Hz}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(f_{\text{SPI}}\) | resulting SPI clock | Hz |
| \(f_{\text{master}}\) | peripheral clock | Hz |
| \(3\) | divider, `PRESC` + 1 | 1 |

The requested configuration selects mode 3, a divider of 4, 16-bit data, both
DMA rings, a half-full FIFO threshold, and the enable bit:

| Field | Bits | Requested value | Binary placement |
|:--|:--|:--|:--|
| `PRESC` | 23:16 | 3 | `0x00030000` |
| `MODE` | 15:14 | 3, mode 3 | `0xC000` |
| `DMA_TX` | 13 | 1 | `0x2000` |
| `DMA_RX` | 12 | 1 | `0x1000` |
| `DATA16` | 11 | 1 | `0x0800` |
| `FIFO_THR` | 10:9 | 1, half full | `0x0200` |
| `SPE` | 8 | 1 | `0x0100` |

Summing the fields gives the new register value:

$$
\text{CR}_{\text{new}} = \mathtt{0x00030000} + \mathtt{0xC000}
                       + \mathtt{0x2000} + \mathtt{0x1000}
                       + \mathtt{0x0800} + \mathtt{0x0200}
                       + \mathtt{0x0100}
                       = \mathtt{0x0003FB00}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\text{CR}_{\text{new}}\) | requested control-register value | 1 |
| `0x00030000` | prescaler field | 1 |
| `0xC000` | mode 3 field | 1 |
| `0xFB00` | DMA, data-size, FIFO, and enable fields | 1 |

The resulting clock is 16 MHz divided by 4:

$$
f_{\text{SPI,new}} = \frac{16{,}000{,}000}{4} = 4{,}000{,}000\ \text{Hz}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(f_{\text{SPI,new}}\) | clock after the rewrite | Hz |
| \(4\) | new divider | 1 |

**Interpretation.** The existing value configures mode 1 at 5.333 MHz with
8-bit polled transfers and both DMA rings off. Mode 1 samples on the falling
edge, which is unusual for a flash; the first bring-up step is to confirm that
the slave really is mode 1 and not a mode-0 part whose mode field was never
written. The requested value `0x0003FB00` selects mode 3 at 4 MHz, enables both
DMA rings, widens the data frame to 16 bits, and sets the FIFO threshold to
half full. The lower clock is deliberate: it is the rate that keeps the
production margins positive, and the DMA rings recover the throughput that the
polled path loses.

#### Exercise 5 — C++20: reject a mode change after the first byte

The guard accepts a mode write only when the mode is legal and no transfer has
started, or when the write repeats the value already latched:

$$
\text{accept}(m) = \left(m \le 3\right) \land
\left(\neg\,\text{started} \lor
\left(\text{committed} \land m = m_{\text{committed}}\right)\right).
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(m\) | mode value being written | 1 |
| \(3\) | highest legal mode number | 1 |
| \(\text{started}\) | true after the first byte has been clocked | 1 |
| \(\text{committed}\) | true after the first successful commit | 1 |
| \(m_{\text{committed}}\) | latched mode value | 1 |
| \(\text{accept}(m)\) | the write is accepted | 1 |

The guard is three members and two methods added to `SpiMasterDma<N>`:

```cpp
 public:
  [[nodiscard]] constexpr Expected<void, SpiError>
  commit_mode(u8 mode) noexcept {
    if (mode > kSpiModeMax) {
      return unexpected(SpiError::mode_invalid);
    }
    const bool changed = mode_committed_ && mode != committed_mode_;
    if (transfer_started_ && (!mode_committed_ || changed)) {
      return unexpected(SpiError::mode_invalid);
    }
    committed_mode_ = mode;
    mode_committed_ = true;
    return Expected<void, SpiError>{};
  }

  constexpr void begin_transfer() noexcept {
    transfer_started_ = true;
  }

  [[nodiscard]] constexpr u8 committed_mode() const noexcept {
    return committed_mode_;
  }

 private:
  u8 committed_mode_{0};
  bool mode_committed_{false};
  bool transfer_started_{false};
```

The first commit evaluates the predicate with `started = false`, so any legal
mode is accepted:

```cpp
SpiMasterDma<4> dma{};
CHECK(dma.commit_mode(0u).has_value());
CHECK(dma.committed_mode() == 0u);
```

After `begin_transfer()` the same call with a different mode evaluates to

$$
\text{accept}(3) = (3 \le 3) \land
\left(\neg\,\text{true} \lor (\text{true} \land 3 = 0)\right)
= \text{true} \land (\text{false} \lor \text{false}) = \text{false},
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(3\) | attempted new mode | 1 |
| \(\text{true}\) | `started` and `committed` are both set | 1 |
| \(0\) | latched mode | 1 |
| \(\text{false}\) | the guard rejects the write | 1 |

so the call returns `unexpected(SpiError::mode_invalid)` and the latched value
stays zero:

```cpp
dma.begin_transfer();
const auto late = dma.commit_mode(3u);
CHECK(!late.has_value());
CHECK(late.error() == SpiError::mode_invalid);
CHECK(dma.committed_mode() == 0u);
```

An out-of-range mode is rejected before the transfer state is consulted:

```cpp
SpiMasterDma<4> fresh{};
const auto bad = fresh.commit_mode(4u);
CHECK(!bad.has_value());
CHECK(bad.error() == SpiError::mode_invalid);
```

**Interpretation.** The mode cannot be derived from the current register value
at check time, because the failure being prevented is a write that changes the
register after the first byte. A derived check would read the new value and
conclude that the new value is the mode. The guard therefore stores the
committed value and the started flag separately from the register. The started
flag is what gives the predicate its temporal meaning: before the first byte a
reconfiguration is still safe, after it the sample edge has already been chosen
and the protocol cannot change without a chip-select cycle. Returning an error
value rather than writing silently is equally important: the caller must be
able to distinguish an accepted reconfiguration from a rejected one and must
not continue with a descriptor ring programmed for the old edge. If the
integration forbids even an idempotent rewrite after the first byte, drop the
equality clause; the rejection remains unchanged and the test still checks the
latched value.

### Chapter 21 — I2C, SMBus, I3C

#### Exercise 1 — Window at 5 V and 250 pF

The DC lower bound is set by the 3 mA sink at the guaranteed 0.4 V low level.
With a 5 V supply the resistor must drop 4.6 V while carrying no more than
3 mA:

$$
R_{\min} = \frac{V_{CC} - V_{OL}}{I_{OL}}
         = \frac{5000\ \text{mV} - 400\ \text{mV}}{3\ \text{mA}}
         = 1533.3\ \Omega,
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(R_{\min}\) | smallest legal pull-up | Ω |
| \(V_{CC}\) | pull-up supply | mV |
| \(V_{OL}\) | guaranteed low-level output | mV |
| \(I_{OL}\) | guaranteed sink current | mA |
| 1533.3 | exact quotient before rounding up | Ω |

The header rounds \(R_{\min}\) upward to 1534 Ω, because a resistor below the
bound would demand more than 3 mA and the low level would no longer be
guaranteed.

The RC upper bound at 400 kHz uses the 300 ns Fast-mode limit:

$$
R_{\max,400} = \frac{t_r}{0.8473\,C_b}
             = \frac{300\ \text{ns}}{0.8473 \times 250\ \text{pF}}
             = 1416.3\ \Omega.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(R_{\max,400}\) | largest legal pull-up at 400 kHz | Ω |
| \(t_r\) | Fast-mode rise-time limit | ns |
| \(0.8473\) | \(\ln(7/3)\), the 0.3-to-0.7 \(V_{CC}\) fraction | 1 |
| \(C_b\) | bus capacitance | pF |
| 1416.3 | exact quotient before rounding down | Ω |

The integer window is \([1534, 1416]\), which is empty. The capacitance
ceiling explains why:

$$
C_{b,\max} = \frac{t_r\,I_{OL}}{0.8473\,(V_{CC} - V_{OL})}
           = \frac{300\ \text{ns} \times 3\ \text{mA}}
                  {0.8473 \times 4600\ \text{mV}}
           = 230.9\ \text{pF}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(C_{b,\max}\) | largest capacitance that admits a resistor | pF |
| \(t_r\) | Fast-mode rise-time limit | ns |
| \(I_{OL}\) | guaranteed sink current | mA |
| \(V_{CC} - V_{OL}\) | voltage across the pull-up at the low level | mV |
| 230.9 | computed ceiling | pF |

The bus is 250 pF, so no 400 kHz resistor exists. At 100 kHz the limit is
1000 ns and the same calculation gives

$$
R_{\max,100} = \frac{1000\ \text{ns}}{0.8473 \times 250\ \text{pF}}
             = 4720.9\ \Omega.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(R_{\max,100}\) | largest legal pull-up at 100 kHz | Ω |
| \(t_r\) | Standard-mode rise-time limit | ns |
| \(0.8473\) | \(\ln(7/3)\) | 1 |
| \(C_b\) | bus capacitance | pF |
| 4720.9 | exact quotient before rounding down | Ω |

The legal window is \([1534, 4720]\) Ω. The largest E24 value inside it is
4700 Ω, whose rise time is

$$
t_r(4700) = 0.8473 \times 4700\ \Omega \times 250\ \text{pF}
          = 995.6\ \text{ns},
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_r(4700)\) | rise time with the 4.7 kΩ resistor | ns |
| 0.8473 | \(\ln(7/3)\) | 1 |
| 4700 | selected E24 resistance | Ω |
| 250 | bus capacitance | pF |
| 995.6 | computed rise time | ns |

which leaves only 4.4 ns of margin against the 1000 ns limit. A 1 percent
tolerance on 4.7 kΩ allows 4747 Ω, which is above \(R_{\max,100} = 4720\) Ω,
so the production choice is the next E24 value down, 4.3 kΩ:

$$
t_r(4300) = 0.8473 \times 4300\ \Omega \times 250\ \text{pF}
          = 910.8\ \text{ns},
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_r(4300)\) | rise time with the 4.3 kΩ resistor | ns |
| 0.8473 | \(\ln(7/3)\) | 1 |
| 4300 | production E24 resistance | Ω |
| 250 | bus capacitance | pF |
| 910.8 | computed rise time | ns |

which leaves 89 ns of margin. The answer is therefore: no 400 kHz resistor at
250 pF and 5 V; at 100 kHz the window is \([1534, 4720]\) Ω, the arithmetic
largest E24 value is 4.7 kΩ with 4.4 ns of margin, and the tolerance-safe
choice is 4.3 kΩ with 89 ns of margin.

#### Exercise 2 — Decode a timing register

The register value 0x7042_1818 is eight nibbles. Reading the fields from the
most significant nibble down:

| Field | Bits | Value | Meaning |
|:--|:--|:--|:--|
| `PRESC` | 31:28 | 0x7 | prescaler 7, so 8 kernel ticks per \(t_{\text{PRESC}}\) |
| reserved | 27:24 | 0x0 | write zero |
| `SCLDEL` | 23:20 | 0x4 | data setup of 5 \(t_{\text{PRESC}}\) |
| `SDADEL` | 19:16 | 0x2 | data hold of 3 \(t_{\text{PRESC}}\) |
| `SCLH` | 15:8 | 0x18 | 24, so 25 ticks high |
| `SCLL` | 7:0 | 0x18 | 24, so 25 ticks low |

The prescaler tick at 160 MHz is

$$
t_{\text{PRESC}} = \frac{\text{PRESC} + 1}{f_{\text{I2CCLK}}}
                 = \frac{8}{160\ \text{MHz}}
                 = 50\ \text{ns}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{\text{PRESC}}\) | one timing-register tick | ns |
| \(\text{PRESC}\) | prescaler field value | 1 |
| \(f_{\text{I2CCLK}}\) | I2C kernel clock | MHz |
| 8 | prescaler divisor, \(\text{PRESC}+1\) | 1 |
| 50 | resulting tick | ns |

The SCL period is the sum of the high and low counts, each one greater than
its field:

$$
T_{\text{SCL}} = \left[(\text{SCLH}+1) + (\text{SCLL}+1)\right] t_{\text{PRESC}}
               = (25 + 25) \times 50\ \text{ns}
               = 2500\ \text{ns}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{SCL}}\) | one SCL period | ns |
| \(\text{SCLH}\) | high-count field | 1 |
| \(\text{SCLL}\) | low-count field | 1 |
| \(t_{\text{PRESC}}\) | timing tick | ns |
| 2500 | period | ns |

The clock is therefore

$$
f_{\text{SCL}} = \frac{1}{T_{\text{SCL}}}
               = \frac{1}{2500\ \text{ns}}
               = 400\ \text{kHz},
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(f_{\text{SCL}}\) | SCL frequency | kHz |
| \(T_{\text{SCL}}\) | SCL period | ns |
| 400 | resulting frequency | kHz |

with a 50 percent duty cycle because both counts are 24. The data setup and
hold times are

$$
\begin{gathered}
t_{\text{SU;DAT}} = (\text{SCLDEL}+1)\,t_{\text{PRESC}}
                  = 5 \times 50\ \text{ns} = 250\ \text{ns},\\
t_{\text{HD;DAT}} = (\text{SDADEL}+1)\,t_{\text{PRESC}}
                  = 3 \times 50\ \text{ns} = 150\ \text{ns}.
\end{gathered}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{\text{SU;DAT}}\) | data setup time | ns |
| \(t_{\text{HD;DAT}}\) | data hold time | ns |
| \(\text{SCLDEL}\) | data-setup field | 1 |
| \(\text{SDADEL}\) | data-hold field | 1 |
| \(t_{\text{PRESC}}\) | timing tick | ns |
| 250, 150 | computed setup and hold | ns |

For a 400 pF bus in Fast mode, the RC upper bound is

$$
R_{\max} = \frac{300\ \text{ns}}{0.8473 \times 400\ \text{pF}}
         = 885\ \Omega.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(R_{\max}\) | largest pull-up at 400 pF and 300 ns | Ω |
| 300 | Fast-mode rise-time limit | ns |
| 0.8473 | \(\ln(7/3)\) | 1 |
| 400 | bus capacitance | pF |
| 885 | rounded-down result | Ω |

That is below the 967 Ω DC lower bound, so the 400 pF bus has no legal
Fast-mode resistor; its capacitance ceiling is 263 pF. The timing register is
correct for 400 kHz, but the wiring is outside the mode's electrical budget.
This is the distinction the chapter draws between a valid register value and a
valid bus.

The SMBus timeout counter runs from the same 170 MHz clock. One tick is

$$
t_{\text{TO}} = \frac{2048}{170\ \text{MHz}}
              = 12.047\ \mu\text{s}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{\text{TO}}\) | one timeout-counter tick | µs |
| 2048 | fixed counter prescaler | 1 |
| 170 | I2C kernel clock | MHz |
| 12.047 | resulting tick | µs |

The largest count that does not exceed 35 ms is

$$
N_{\max} = \left\lfloor \frac{35\ \text{ms}}{12.047\ \mu\text{s}} \right\rfloor
         = 2905,
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(N_{\max}\) | largest timeout count inside the budget | 1 |
| 35 | SMBus transaction limit | ms |
| 12.047 | timeout tick | µs |
| 2905 | floor of the quotient | 1 |

and the register field is one less than the count:

$$
\text{TIMEOUTA} = N_{\max} - 1 = 2904.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\text{TIMEOUTA}\) | register field to program | 1 |
| \(N_{\max}\) | count including the field's +1 | 1 |
| 2904 | programmed value | 1 |

The resulting timeout is \(2905 \times 12.047\ \mu s = 34.997\) ms, just
inside the SMBus limit. Programming 2905 would give 35.009 ms and violate it.

#### Exercise 3 — Design a bounded retry policy

A retry policy needs three pieces of state: the measured duration of one
transaction, the number of retries already spent, and a compile-time cap. The
backoff doubles the measured duration on each retry, so the waiting time is
geometric rather than constant. The class below uses `Expected` so a fourth
request is a value, not an exception or a sentinel:

```cpp
class I2cRetryPolicy {
 public:
  static constexpr u8 kMaxRetries = 3u;

  constexpr explicit I2cRetryPolicy(u32 transaction_us) noexcept
      : transaction_us_{transaction_us} {}

  [[nodiscard]] constexpr Expected<u32, I2cError> next_delay_us() noexcept {
    if (retries_ >= kMaxRetries) {
      return unexpected(I2cError::timeout);
    }
    const u32 delay = transaction_us_ << retries_;
    ++retries_;
    return delay;
  }

  [[nodiscard]] constexpr u8 retries() const noexcept { return retries_; }

 private:
  u32 transaction_us_{0};
  u8 retries_{0};
};
```

For a measured transaction time \(t_{\text{tx}} = 0.5\) ms, the three delays
are 0.5 ms, 1.0 ms, and 2.0 ms. The total includes the four bus attempts: the
original plus three retries.

$$
T_{\text{retry}} = t_{\text{tx}}\left(4 + \sum_{k=0}^{2} 2^k\right)
                 = 0.5\ \text{ms} \times (4 + 7)
                 = 5.5\ \text{ms}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{retry}}\) | total time including bus attempts and waiting | ms |
| \(t_{\text{tx}}\) | measured duration of one transaction | ms |
| \(k\) | retry index, 0 to 2 | 1 |
| 4 | original attempt plus three retries | 1 |
| 7 | \(1+2+4\), the sum of the backoff multipliers | 1 |
| 5.5 | computed total | ms |

The total is 5.5 ms, far below the 35 ms SMBus budget. The proof is a
`constexpr` function, so the bound is checked at compile time:

```cpp
constexpr bool retry_budget_fits() {
  I2cRetryPolicy policy{500u};
  u32 wait_us = 0u;
  for (u8 attempt = 0u; attempt < I2cRetryPolicy::kMaxRetries; ++attempt) {
    const auto delay = policy.next_delay_us();
    if (!delay.has_value()) {
      return false;
    }
    wait_us += delay.value();
  }
  const u32 bus_us = 4u * 500u;
  if ((wait_us + bus_us) > 35'000u) {
    return false;
  }
  return !policy.next_delay_us().has_value();
}

static_assert(retry_budget_fits());
```

The last call returns `Expected` with `I2cError::timeout`, which is the
required refusal of the fourth attempt. A real driver would also check that the
budget remaining in the current transaction is larger than the backoff before
sleeping, so a slow winner cannot consume the whole 35 ms while the loser
waits. The policy bounds the retry count; the transaction budget bounds the
wait.

#### Exercise 4 — Debug a 420 ns rise

The measured rise time and the installed 1.5 kΩ resistor give the actual bus
capacitance:

$$
C_b = \frac{t_r}{0.8473\,R_{\text{pull}}}
    = \frac{420\ \text{ns}}{0.8473 \times 1500\ \Omega}
    = 330.5\ \text{pF}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(C_b\) | actual bus capacitance | pF |
| \(t_r\) | measured 0.3-to-0.7 \(V_{CC}\) rise | ns |
| 0.8473 | \(\ln(7/3)\) | 1 |
| 1500 | installed pull-up | Ω |
| 330.5 | inferred capacitance | pF |

The window at 330 pF and 300 ns is

$$
R_{\max} = \frac{300\ \text{ns}}{0.8473 \times 330\ \text{pF}}
         = 1073\ \Omega,
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(R_{\max}\) | largest legal pull-up at 330 pF | Ω |
| 300 | Fast-mode rise-time limit | ns |
| 0.8473 | \(\ln(7/3)\) | 1 |
| 330 | inferred bus capacitance | pF |
| 1073 | exact quotient rounded down | Ω |

so the window is \([967, 1072]\) Ω after conservative rounding. The installed
1.5 kΩ is above \(R_{\max}\), so `check_pullup()` returns
`I2cError::pullup_high`, not `I2cError::rise_time`. The resistor is too weak,
not the driver too strong. The 420 ns measurement is consistent with the
calculation:

$$
t_r(1500) = 0.8473 \times 1500\ \Omega \times 330\ \text{pF}
          = 419.4\ \text{ns}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_r(1500)\) | predicted rise with the installed resistor | ns |
| 0.8473 | \(\ln(7/3)\) | 1 |
| 1500 | installed resistance | Ω |
| 330 | inferred capacitance | pF |
| 419.4 | predicted rise, rounded to 420 on the scope | ns |

Three repairs, each with numbers:

1. **Resistor change.** Fit 1.0 kΩ. It lies inside \([967, 1072]\), and
   \(t_r = 0.8473 \times 1000 \times 330\ \text{pF} = 279.6\) ns, leaving
   20 ns of margin. This is the cheapest repair, but 330 pF is close to the
   366 pF ceiling, so any further sensor needs a new calculation.
2. **Mode change.** Drop to 100 kHz. The limit becomes 1000 ns and
   \(R_{\max} = 1000/(0.8473 \times 330) = 3576\) Ω, so 3.3 kΩ is legal and
   gives \(t_r = 923.5\) ns, leaving 76 ns of margin. Throughput falls by a
   factor of four.
3. **Topology change.** Split the bus into two segments of about 165 pF each
   behind a multiplexer. With the existing 1.5 kΩ pull-up on each segment,
   \(t_r = 0.8473 \times 1500 \times 165\ \text{pF} = 209.7\) ns, leaving
   90 ns of margin at 400 kHz. The multiplexer adds a few picofarads and a
   channel-selection delay; both must be added to the budget.

The diagnosis is not "the rise time is too long" in the abstract. It is that
the installed resistor is 428 Ω above the upper bound for the capacitance that
was actually built, and the correct repair depends on whether the product can
afford 100 kHz or must pay for a segmented bus.

#### Exercise 5 — SMBus PEC by hand

A read from address 0x48 uses the address byte 0x91: 0x48 shifted left one bit
is 0x90, and the read bit is 1. The data bytes are 0x12 and 0x34. The CRC-8
starts at zero, XORs each byte into the accumulator, and shifts eight times per
byte with the polynomial 0x07:

$$
c \leftarrow c \oplus b, \qquad
c \leftarrow \begin{cases}
(c \ll 1) \oplus 0\text{x}07, & c_7 = 1,\\
c \ll 1, & c_7 = 0,
\end{cases}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(c\) | CRC accumulator | 1 |
| \(b\) | next byte on the wire | 1 |
| \(c_7\) | most significant bit before the shift | 1 |
| \(0\text{x}07\) | SMBus polynomial \(x^8+x^2+x+1\) | 1 |
| \(\oplus\) | exclusive OR | 1 |

The byte 0x91 enters the accumulator, then eight shifts produce 0xFE:

| Step | Operation | Accumulator |
|:--|:--|:--|
| start | \(c = 0\) | 0x00 |
| XOR | \(c \oplus 0\text{x}91\) | 0x91 |
| bit 7 | \(c_7=1\), shift and XOR 0x07 | 0x25 |
| bit 6 | \(c_7=0\), shift | 0x4A |
| bit 5 | \(c_7=0\), shift | 0x94 |
| bit 4 | \(c_7=1\), shift and XOR 0x07 | 0x2F |
| bit 3 | \(c_7=0\), shift | 0x5E |
| bit 2 | \(c_7=0\), shift | 0xBC |
| bit 1 | \(c_7=1\), shift and XOR 0x07 | 0x7F |
| bit 0 | \(c_7=0\), shift | 0xFE |

The second byte enters with an XOR and then follows the same eight shifts:

| Step | Operation | Accumulator |
|:--|:--|:--|
| XOR | \(0\text{xFE} \oplus 0\text{x}12\) | 0xEC |
| bit 7 | \(c_7=1\), shift and XOR 0x07 | 0xDF |
| bit 6 | \(c_7=1\), shift and XOR 0x07 | 0xB9 |
| bit 5 | \(c_7=1\), shift and XOR 0x07 | 0x75 |
| bit 4 | \(c_7=0\), shift | 0xEA |
| bit 3 | \(c_7=1\), shift and XOR 0x07 | 0xD3 |
| bit 2 | \(c_7=1\), shift and XOR 0x07 | 0xA1 |
| bit 1 | \(c_7=1\), shift and XOR 0x07 | 0x45 |
| bit 0 | \(c_7=0\), shift | 0x8A |

The third byte completes the frame:

| Step | Operation | Accumulator |
|:--|:--|:--|
| XOR | \(0\text{x8A} \oplus 0\text{x}34\) | 0xBE |
| bit 7 | \(c_7=1\), shift and XOR 0x07 | 0x7B |
| bit 6 | \(c_7=0\), shift | 0xF6 |
| bit 5 | \(c_7=1\), shift and XOR 0x07 | 0xEB |
| bit 4 | \(c_7=1\), shift and XOR 0x07 | 0xD1 |
| bit 3 | \(c_7=1\), shift and XOR 0x07 | 0xA5 |
| bit 2 | \(c_7=1\), shift and XOR 0x07 | 0x4D |
| bit 1 | \(c_7=0\), shift | 0x9A |
| bit 0 | \(c_7=1\), shift and XOR 0x07 | 0x33 |

The final value is 0x33. The header reproduces it without any hand work:

```cpp
constexpr std::array<u8, 3> frame{0x91u, 0x12u, 0x34u};
static_assert(smbus_pec(frame) == 0x33u);
```

The address byte is included because it selects the target and carries the
read/write bit. If the address is corrupted to another device's address, the
data bytes can still be individually well formed; a PEC over the data alone
would pass and the wrong device's register would be accepted. The address byte
makes the packet's identity part of the checksum.

A receiver recomputes the PEC over the bytes it received, including the address
byte, and compares it with the PEC byte that follows the last data byte. On a
mismatch it does not use the data. SMBus defines the response as a NACK of the
PEC byte and, for a host, a logged packet-error condition followed by a retry;
the transaction is not silently accepted. That is the same discipline as
Chapter 10's error containment: a corrupted packet is a value the caller must
handle, not an exception that unwinds through the driver.

### Chapter 22 — 1-Wire, LIN, SENT

#### Exercise 1 — Parasitic charge and the strong pull-up

The network capacitance is the cable capacitance plus the twelve device
capacitances:

$$
C = 150\ \text{m} \times 50\ \frac{\text{pF}}{\text{m}}
  + 12 \times 120\ \text{pF}
  = 7500\ \text{pF} + 1440\ \text{pF}
  = 8940\ \text{pF}
  = 8.94\ \text{nF}.
$$

The usable charge is the charge released while the bus falls from the 5 V
pull-up to the 3 V slave minimum:

$$
Q = C(V_{DD}-V_{min})
  = 8.94\ \text{nF} \times (5\ \text{V}-3\ \text{V})
  = 17.88\ \text{nC}.
$$

Spread over one 60 µs slot, the average current is

$$
I_{avg} = \frac{Q}{t_{slot}}
        = \frac{17.88\ \text{nC}}{60\ \mu\text{s}}
        = 298\ \mu\text{A}.
$$

The conversion draws 1.8 mA, so the weak pull-up leaves a deficit of

$$
I_{deficit} = I_{slave}-I_{weak}
            = 1.8\ \text{mA}-0.298\ \text{mA}
            = 1.502\ \text{mA}.
$$

That deficit discharges the network capacitance at

$$
\frac{dV}{dt} = \frac{I_{deficit}}{C}
              = \frac{1.502\ \text{mA}}{8.94\ \text{nF}}
              = 1.680\times10^{5}\ \text{V/s}
              = 168.0\ \text{kV/s}.
$$

The time to lose the full 2 V of headroom is therefore

$$
t_{fall} = \frac{V_{DD}-V_{min}}{dV/dt}
         = \frac{2\ \text{V}}{1.680\times10^{5}\ \text{V/s}}
         = 11.90\ \mu\text{s}.
$$

A 1 kΩ strong pull-up connected to 5 V delivers, at the 3 V minimum,

$$
I_{strong} = \frac{V_{DD}-V_{min}}{R_{strong}}
           = \frac{5\ \text{V}-3\ \text{V}}{1\ \text{k}\Omega}
           = 2\ \text{mA}.
$$

The 1 kΩ path carries the 1.8 mA load with 200 µA to spare. The current is
larger at 5 V (5 mA) and falls as the bus rises, so 2 mA at 3 V is the
worst-case guarantee.

With 2.2 kΩ the guarantee becomes

$$
I_{strong} = \frac{2\ \text{V}}{2.2\ \text{k}\Omega}
           = 909\ \mu\text{A}.
$$

Thus 2.2 kΩ supports at most 909 µA at the 3 V minimum, which is below the
1.8 mA conversion load. The weak pull-up sustains only 298 µA over a slot, so
any load above 298 µA needs the strong pull-up; with 2.2 kΩ that means the
range from just above 298 µA through 909 µA. The 1.8 mA load lies outside that
range, so the design must use 1 kΩ or a lower resistance.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(C\) | cable plus device capacitance | nF |
| \(Q\) | charge available above the 3 V minimum | nC |
| \(I_{avg}\) | average current over one 60 µs slot | µA |
| \(I_{slave}\) | conversion current | mA |
| \(I_{deficit}\) | current the weak pull-up cannot supply | mA |
| \(dV/dt\) | bus discharge rate | kV/s |
| \(t_{fall}\) | time to fall through the 2 V headroom | µs |
| \(R_{strong}\) | strong pull-up resistance | kΩ |
| \(I_{strong}\) | strong pull-up current at 3 V | µA or mA |

#### Exercise 2 — Three-device ROM search

Write each ROM in transmission order, least-significant bit of each byte first.
The first two bytes provide the two discrepancies:

| ROM | Byte 0 | Byte 1 | Bit 0 | Bit 9 |
|:--|--:|--:|:--:|:--:|
| \(281CB80100000198\) | \(0x28\) | \(0x1C\) | 0 | 0 |
| \(289A2F0400000245\) | \(0x28\) | \(0x9A\) | 0 | 1 |
| \(012C3D0A00000367\) | \(0x01\) | \(0x2C\) | 1 | 0 |

The first ten bit positions of the three ROMs are:

```text
position   0 1 2 3 4 5 6 7   8 9
28 1C      0 0 0 1 0 1 0 0   0 0
28 9A      0 0 0 1 0 1 0 0   0 1
01 2C      1 0 0 0 0 0 0 0   0 0
```

All three devices disagree at position 0, so the first discrepancy is bit 1 in
one-based counting. The two \(0x28\) devices agree through position 8 and
disagree at position 9, the second byte's bit 1. No other position separates
the three devices, so the tree has only two branch points.

**Call 1.** At position 0 the master chooses 0. That drops the \(0x01\) ROM. At
position 9 the two remaining \(0x28\) devices disagree; the master chooses 0 and
returns \(281CB80100000198\). The last discrepancy where it chose 0 is position
9, recorded as bit 10.

**Call 2.** The master replays the stored path through position 8, keeps the 0
branch at position 0, and at position 9 takes the 1 branch. That drops the
\(0x1C\) device and returns \(289A2F0400000245\). Because position 0 was also a
discrepancy where the master chose 0, the new last discrepancy is bit 1.

**Call 3.** At position 0 the master takes the 1 branch, dropping both \(0x28\)
devices, and returns \(012C3D0A00000367\). No new discrepancy is found, so the
last-discrepancy register becomes zero and the tree is known to be exhausted.

**Call 4.** The next `next()` call sees the exhaustion flag and returns
`search_exhausted` in constant time. It consumes no wire slots and is not a
fourth wire pass.

Each wire pass reads 64 positions with three slots per position: the ROM bit,
its complement, and the branch write. Thus

$$
S = 192N = 192 \times 3 = 576\ \text{slots},
$$

and at 60 µs per slot plus 1 µs recovery,

$$
T = S(t_{slot}+t_{rec})
  = 576 \times 61\ \mu\text{s}
  = 35\,136\ \mu\text{s}
  = 35.14\ \text{ms}.
$$

Adding a reset, presence pulse, and \(0xF0\) command at about 1.5 ms per pass
adds roughly 4.5 ms, for about 39.6 ms of bus activity.

If the master resets the search between calls 1 and 2, `reset()` clears the path
and the last discrepancy. Call 2 then starts from the root, chooses 0 at both
branch points again, and returns \(281CB80100000198\) a second time. A loop that
searches until exhaustion never terminates, and a loop that counts devices
reports the first device twice while losing the other two.

If the master always chooses 0 and never records the discrepancy, the first
pass still returns \(281CB80100000198\), but the next pass has no state telling
it to take the 1 branch at position 9. It repeats the same path and returns the
same device. The \(289A2F0400000245\) and \(012C3D0A00000367\) devices are never
visited. An implementation that treats the first pass as the whole tree stops
after one device; one that continues without recording discrepancies loops
forever.

#### Exercise 3 — LIN protected identifier and enhanced checksum

For identifier bits \(b_0\) through \(b_5\), the two parity bits are

$$
p_0=b_0\oplus b_1\oplus b_2\oplus b_4,
\qquad
p_1=1\oplus b_1\oplus b_3\oplus b_4\oplus b_5,
\qquad
PID=id+2^6p_0+2^7p_1.
$$

| Identifier | \(b_5 b_4 b_3 b_2 b_1 b_0\) | \(p_0\) | \(p_1\) | PID |
|:--|:--|:--:|:--:|--:|
| \(0x0F\) | 0 0 1 1 1 1 | 1 | 1 | \(0xCF\) |
| \(0x2A\) | 1 0 1 0 1 0 | 1 | 0 | \(0x6A\) |
| \(0x3C\) | 1 1 1 1 0 0 | 0 | 0 | \(0x3C\) |

The parity check reverses the construction: take the low six bits of the PID,
recompute \(p_0\) and \(p_1\), and compare them with PID bits 6 and 7. For
\(PID=0xCF\), the identifier is \(0x0F\), the recomputed parity is \((1,1)\),
and the embedded parity is \((1,1)\). The same check passes for \(0x6A\) with
\((1,0)\) and for \(0x3C\) with \((0,0)\).

The enhanced checksum starts at zero and feeds the PID first, then the data
bytes. With generator \(0x2F\), the states for \(PID=0x3C\) and data
\(11,22,33,44\) are:

| Byte | CRC state |
|:--|--:|
| \(0x3C\) | \(0x36\) |
| \(0x11\) | \(0xBE\) |
| \(0x22\) | \(0xA6\) |
| \(0x33\) | \(0xDE\) |
| \(0x44\) | \(0x44\) |

The final state is the checksum, so the enhanced checksum is \(0x44\).

The classic checksum omits the PID and starts from zero over the data only:

| Byte | CRC state |
|:--|--:|
| \(0x11\) | \(0x81\) |
| \(0x22\) | \(0xE1\) |
| \(0x33\) | \(0xF5\) |
| \(0x44\) | \(0x11\) |

The classic checksum is \(0x11\). The two differ because the CRC register is
not reset between the PID and the data in the enhanced form, and the PID byte
changes the register state before the first data byte. A slave that expects the
enhanced form rejects a frame carrying \(0x11\), and a slave that expects the
classic form rejects \(0x44\).

Flipping bit 2 of the first data byte changes \(0x11\) to
\(0x11\oplus0x04=0x15\). The PID state remains \(0x36\). The first state that
changes is the state after the first data byte:

| Byte | Original state | Flipped state |
|:--|--:|--:|
| \(0x3C\) | \(0x36\) | \(0x36\) |
| first data byte | \(0x11\): \(0xBE\) | \(0x15\): \(0x02\) |
| second data byte | \(0x22\): \(0xA6\) | \(0x22\): \(0x73\) |
| third data byte | \(0x33\): \(0xDE\) | \(0x33\): \(0xE6\) |
| fourth data byte | \(0x44\): \(0x44\) | \(0x44\): \(0xCE\) |

The checksum changes from \(0x44\) to \(0xCE\), so the receiver rejects the
corrupted frame.

Identifier \(0x3C\) is self-protected: its six bits produce \(p_0=p_1=0\), so
the protected identifier equals the raw identifier. LIN reserves \(0x3C\) for
the master request header and \(0x3D\) for the slave response. The
self-protected form makes the master request recognizable without a parity
translation, and the two parity bits still protect the other identifiers from
bit errors that would otherwise turn one identifier into another.

#### Exercise 4 — Break and schedule at two rates

At 19.2 kbit/s the nominal bit time is

$$
t_{bit}=\frac{1}{19\,200\ \text{bit/s}}=52.0833\ \mu\text{s}.
$$

A \(B\)-bit pin break becomes, at the bus,

$$
t_{break,wire}=B\,t_{bit}-t_{fall}+t_{rise}.
$$

The falling edge delays the start of the dominant pulse; the rising edge delays
its end. For \(B=13\), \(t_{fall}=6.0\) µs, and \(t_{rise}=1.9\) µs:

$$
t_{break,pin}=13 \times 52.0833\ \mu\text{s}=677.083\ \mu\text{s},
$$

$$
t_{break,wire}=677.083-6.0+1.9=672.983\ \mu\text{s}.
$$

The slow slave's bit time is \(52.0833 \times 1.008=52.5\) µs, and the fast
slave's is \(52.0833 \times 0.992=51.6667\) µs. The measured break lengths are

$$
N_{slow}=\frac{672.983}{52.5}=12.819\ \text{bits},
\qquad
N_{fast}=\frac{672.983}{51.6667}=13.025\ \text{bits}.
$$

The strict slave needs at least 13 of its own bit times. Solving for the pin
break gives

$$
t_{break,pin,min}
=13\,t_{bit}(1+\epsilon_{max})+t_{fall}-t_{rise}
=13 \times 52.5\ \mu\text{s}+4.1\ \mu\text{s}
=686.600\ \mu\text{s},
$$

which is \(13.183\) nominal bits. The 13-bit pin break is short by
\(686.600-677.083=9.517\) µs, so the next integer, 14 bits, is required:

$$
t_{break,pin}=14 \times 52.0833=729.167\ \mu\text{s},
\qquad
t_{break,wire}=729.167-4.1=725.067\ \mu\text{s}.
$$

The 14-bit break measures \(725.067/52.5=13.811\) bits on the slow slave and
\(725.067/51.6667=14.034\) bits on the fast slave. The slow slave therefore has
0.811 bit of margin over its 13-bit threshold.

An eight-byte frame contains the break, delimiter, sync, PID, eight data bytes,
and checksum:

$$
L_{frame}=13+1+10(2+8+1)=124\ \text{bits}.
$$

At 19.2 kbit/s the frame time is \(124 \times 52.0833=6.4583\) ms. Ten frames
with ten 3 ms gaps occupy

$$
T_{13}=10(6.4583+3.0)=94.583\ \text{ms},
\qquad
U_{13}=\frac{94.583}{100}=0.94583.
$$

A 14-bit break adds one bit per frame: \(125 \times 52.0833=6.5104\) ms, so

$$
T_{14}=10(6.5104+3.0)=95.104\ \text{ms},
\qquad
U_{14}=0.95104.
$$

The repair consumes 0.521 ms more and leaves 4.896 ms of slack. Both schedules
fit inside 100 ms.

At 9.6 kbit/s the bit time doubles to \(104.167\) µs. The 13-bit pin break is
\(1354.167\) µs; subtracting the same 4.1 µs gives \(1350.067\) µs. The slow
slave measures \(1350.067/(104.167 \times 1.008)=12.858\) bits and the fast
slave measures \(1350.067/(104.167 \times 0.992)=13.065\) bits. The required
pin break is

$$
13 \times 104.167 \times 1.008+4.1=1369.1\ \mu\text{s},
$$

or 13.143 nominal bits, so 14 bits are again required. The 14-bit pin break is
\(1458.333\) µs, the wire break is \(1454.233\) µs, and the slow slave measures
\(1454.233/105.0=13.850\) bits.

At 9.6 kbit/s an eight-byte frame is \(124 \times 104.167=12.917\) ms at 13
bits and \(125 \times 104.167=13.021\) ms at 14 bits. Ten frames and ten 3 ms
gaps need

$$
10(12.917+3.0)=159.17\ \text{ms}
\quad\text{at 13 bits,}
$$

and

$$
10(13.021+3.0)=160.21\ \text{ms}
\quad\text{at 14 bits,}
$$

so ten frames do not fit either way. Six frames and six gaps need

$$
6(12.917+3.0)=95.50\ \text{ms}
\quad\text{at 13 bits,}
$$

and

$$
6(13.021+3.0)=96.13\ \text{ms}
\quad\text{at 14 bits,}
$$

so six frames fit. Seven need 111.42 ms at 13 bits or 112.15 ms at 14 bits,
which do not fit. At the required 14-bit break the six-frame utilization is
\(96.13/100=0.9613\). For completeness, the ten-frame utilizations at 9.6 kbit/s
are \(159.17/100=1.5917\) at 13 bits and \(160.21/100=1.6021\) at 14 bits; both
exceed one. The six-frame utilizations are \(0.9550\) and \(0.9613\).

| Quantity | 19.2 kbit/s | 9.6 kbit/s |
|:--|--:|--:|
| nominal bit time | 52.0833 µs | 104.167 µs |
| 13-bit pin break | 677.083 µs | 1354.167 µs |
| 13-bit wire break | 672.983 µs | 1350.067 µs |
| slow-slave measurement, 13 bits | 12.819 bits | 12.858 bits |
| fast-slave measurement, 13 bits | 13.025 bits | 13.065 bits |
| required pin break | 686.600 µs | 1369.1 µs |
| minimum integer pin break | 14 bits | 14 bits |
| 14-bit wire break | 725.067 µs | 1454.233 µs |
| slow-slave measurement, 14 bits | 13.811 bits | 13.850 bits |
| ten-frame schedule, 13-bit break | 94.583 ms | 159.17 ms |
| ten-frame schedule, 14-bit break | 95.104 ms | 160.21 ms |

The slower rate halves the relative asymmetry but does not remove it: the
required pin break is still above 13 bit times, so the 14-bit rule survives.
The answer to a slower rate is a longer schedule or a shorter payload, not a
shorter break.

#### Exercise 5 — SENT decode, CRC, and the slow channel

The sync period is 56 ticks. Each following period encodes a nibble as
\(N_i=\text{period}-12\):

| Period | Ticks | Nibble | Field |
|:--|--:|--:|:--|
| sync | 56 | none | tick reference |
| status | 17 | 5 | status |
| data 0 | 13 | 1 | data 1 |
| data 1 | 14 | 2 | data 2 |
| data 2 | 15 | 3 | data 3 |
| data 3 | 16 | 4 | data 4 |
| data 4 | 17 | 5 | data 5 |
| data 5 | 18 | 6 | data 6 |
| CRC | 19 | 7 | CRC |

The status nibble is 5, the six data nibbles are 1 through 6, and the CRC
nibble is 7. The frame totals

$$
56+17+13+14+15+16+17+18+19=185\ \text{ticks}.
$$

At a 3 µs tick the frame lasts \(185 \times 3=555\) µs. At a 6 µs tick it lasts
\(185 \times 6=1110\) µs \(=1.110\) ms, exactly double. The decoder compares
tick counts, so both frames produce the same nibbles.

The CRC-4 recurrence starts from seed \(0x05\), XORs the nibble, and shifts
four times with generator \(0x0D\). The states after the status and six data
nibbles are:

| Nibble | Value | State after nibble |
|:--|--:|--:|
| seed | none | \(0x5\) |
| status | 5 | \(0x0\) |
| data 1 | 1 | \(0xD\) |
| data 2 | 2 | \(0x5\) |
| data 3 | 3 | \(0x9\) |
| data 4 | 4 | \(0x2\) |
| data 5 | 5 | \(0x4\) |
| data 6 | 6 | \(0x7\) |

The computed CRC is 7 and the transmitted CRC nibble is 7, so
`checksum_ok` is true and `decode()` returns the frame. Changing the CRC nibble
to 6 leaves the payload unchanged but makes \(7\ne6\). The decoder returns
`OneWireError::checksum` and no frame; the data nibbles are not reported as
valid.

For the slow channel, the message is ID \(0xA\), data \(0x5C\), and CRC
\(0xF\). The CRC is computed over the three nibbles \(0xA,0x5,0xC\):

| Nibble | Value | State after nibble |
|:--|--:|--:|
| seed | none | \(0x5\) |
| ID | \(0xA\) | \(0x5\) |
| data high | \(0x5\) | \(0x0\) |
| data low | \(0xC\) | \(0xF\) |

The result matches the transmitted CRC nibble \(0xF\), so the message is valid.

Each nibble is sent least-significant bit first. The 16 frames therefore carry

```text
frames 1 to 4    ID 0xA         0 1 0 1
frames 5 to 12   data 0x5C      0 0 1 1 1 0 1 0
frames 13 to 16  CRC 0xF        1 1 1 1
```

Written in transmission order with the first bit at the left, the word is
\(0101001110101111=0x53AF\). A receiver that shifts right and inserts each new
bit at bit 15 holds the bit-reversed word \(0xF5CA\). At the end of the
sixteenth frame its low nibble is the ID \(0xA\), its middle byte is the data
\(0x5C\), and its high nibble is the CRC \(0xF\). The first frame sets status
bit 3 and carries the first message bit in status bit 2; the next fifteen frames
clear status bit 3 and carry one message bit each in status bit 2.

If frame 7 is lost, the data bit in that frame is missing. Frame 7 carries the
third data bit, a 1. Every later bit arrives one frame earlier than its proper
position, so the receiver either ends with only 15 bits or, if it pads the
sixteenth slot with a zero, holds \(0x7ACA\) in the right-shifting register.
That word decodes as ID \(0xA\), data \(0xAC\), and CRC \(0x7\). Recomputing the
CRC over \(0xA,0xA,0xC\) gives \(0xC\), not \(0x7\), and the expected CRC is
\(0xF\) in any case. The CRC check fails, which is the intended behavior: the
slow channel depends on frame position, so one missing frame corrupts every
later bit.

Finally, a 60-tick sync against the nominal 56-tick sync means the measured
tick is \(60/56\) of nominal. The prediction scale is

$$
\frac{60}{56}=\frac{15}{14}=1.07143,
$$

and the normalization back to nominal counts is

$$
\frac{56}{60}=\frac{14}{15}=0.93333.
$$

| Nominal count | Scaled by \(60/56\) | Rounded | Normalized by \(56/60\) | Recovered |
|--:|--:|--:|--:|--:|
| 56 | 60.000 | 60 | 56.000 | 56 |
| 17 | 18.214 | 18 | 16.800 | 17 |
| 13 | 13.929 | 14 | 13.067 | 13 |
| 14 | 15.000 | 15 | 14.000 | 14 |
| 15 | 16.071 | 16 | 14.933 | 15 |
| 16 | 17.143 | 17 | 15.867 | 16 |
| 17 | 18.214 | 18 | 16.800 | 17 |
| 18 | 19.286 | 19 | 17.733 | 18 |
| 19 | 20.357 | 20 | 18.667 | 19 |

The round trip recovers every nominal count in the table. A decoder should
scale its sync and nibble windows by \(60/56\), then normalize each measured
period by \(56/60\) before subtracting the 12-tick nibble offset.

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

### Chapter 24 — DeviceNet, CAN, CIP

#### Exercise 1 — Classify the identifier space

The group is fixed by the high bits of the 11-bit identifier. Within a group,
the identifier is a base plus a message field and, for Groups 1–3, a MAC field:

$$
\begin{aligned}
ID_{1} &= (M \ll 6) \mid A, \\
ID_{2} &= 0x400 \mid (A \ll 3) \mid M, \\
ID_{3} &= 0x600 \mid (M \ll 6) \mid A, \\
ID_{4} &= 0x7C0 \mid M.
\end{aligned}
$$

The inverse extraction is

$$
\begin{aligned}
M_{1} &= (ID \gg 6) \mathbin{\&} 0x0F, &
A_{1} &= ID \mathbin{\&} 0x3F, \\
M_{2} &= ID \mathbin{\&} 0x07, &
A_{2} &= (ID \gg 3) \mathbin{\&} 0x3F, \\
M_{3} &= (ID \gg 6) \mathbin{\&} 0x07, &
A_{3} &= ID \mathbin{\&} 0x3F, \\
M_{4} &= ID \mathbin{\&} 0x3F. &&
\end{aligned}
$$

Applying the extraction to the seven identifiers:

| Identifier | 11-bit binary | Group | Message ID | MAC ID | Valid |
|:--|:--|:--|--:|--:|:--|
| `0x3FF` | `011 1111 1111` | 1 | 15 | 63 | yes |
| `0x400` | `100 0000 0000` | 2 | 0 | 0 | yes |
| `0x52F` | `101 0010 1111` | 2 | 7 | 37 | yes |
| `0x78A` | `111 1000 1010` | 3 | 6 | 10 | yes |
| `0x7BF` | `111 1011 1111` | 3 | 6 | 63 | yes |
| `0x7C0` | `111 1100 0000` | 4 | 0 | none | yes |
| `0x7F5` | `111 1111 0101` | none | 53 | none | no |

The first five decode directly. `0x3FF` is the last Group 1 identifier:
message ID 15, MAC 63. `0x400` is the first Group 2 identifier: the bit-strobe
command at MAC 0. `0x52F` is the duplicate MAC ID check for MAC 37, because
\(0x52F = 0x400 + (37 \ll 3) + 7\). `0x78A` is Group 3 message ID 6, the
unconnected explicit request, at MAC 10. `0x7BF` is the last Group 3
identifier: message ID 6 at MAC 63. The next identifier, `0x7C0`, starts
Group 4.

`0x7C0` is a valid Group 4 identifier with message ID 0 and no MAC field. It
lies in the 48-value Group 4 block, although message ID 0 is not one of the
four named offline/communication-fault messages (`0x2C` through `0x2F`).
`0x7F5` is not valid: it lies in the reserved window `0x7F0`–`0x7FF`, and its
low six bits are 53, above the Group 4 ceiling of 47.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(ID_g\) | encoded identifier of group \(g\) | identifier |
| \(M\) | message ID | identifier |
| \(A\) | MAC ID | identifier |
| \(0x400\) | Group 2 base | identifier |
| \(0x600\) | Group 3 base | identifier |
| \(0x7C0\) | Group 4 base | identifier |

CAN arbitration is bitwise: a dominant zero beats a recessive one, so the
numerically smallest identifier wins. The valid identifiers therefore rank

$$
0x3FF < 0x400 < 0x52F < 0x78A < 0x7BF < 0x7C0.
$$

`0x7F5` does not participate because it is reserved. The ranking is not the
order of the message names. A Group 1 poll *response* at `0x3FF` outranks a
Group 2 poll *command* at `0x405`, because the group base is more significant
than the message name. Within Group 1 the message field sits above the MAC
field, so lower message IDs win; within Group 2 the MAC field sits above the
message bits, so lower MAC IDs win before the message ID matters. DeviceNet
places I/O responses in the lowest identifier block so input data has the
shortest arbitration latency, while explicit messaging in Groups 3 and 4 waits
behind it.

#### Exercise 2 — Claim time and collision probability

For \(n\) nodes choosing independently and uniformly from 64 MAC IDs, the
probability that every choice is distinct is the falling factorial divided by
\(64^n\):

$$
P_{distinct}(n) = \prod_{i=1}^{n-1}\left(1 - \frac{i}{64}\right).
$$

For \(n = 16\), the exact product is

$$
P_{distinct}(16)
= \prod_{i=1}^{15}\left(1 - \frac{i}{64}\right)
= 0.1290115,
$$

so the collision probability is

$$
P_{collision}(16) = 1 - 0.1290115 = 0.8709885,
$$

or 87.1 percent. The exponential approximation is

$$
P_{collision}(n) \approx 1 - e^{-n(n-1)/(2 \cdot 64)}.
$$

With \(n = 16\), the exponent is \(16 \cdot 15 / 128 = 240/128 = 1.875\):

$$
P_{collision}(16) \approx 1 - e^{-1.875}
= 1 - 0.153355 = 0.846645,
$$

or 84.7 percent. The approximation is 2.4 percentage points low because the
exact draws are without replacement once a collision has been avoided.

The duplicate check broadcasts a request, listens for one interval, broadcasts
again, and listens for a second interval. If each interval is \(T_{int}\), the
earliest legal claim is

$$
T_{claim} = 2T_{int}.
$$

For \(T_{int} = 1\ \text{s}\), \(T_{claim} = 2\ \text{s}\). For a firmware that
waits 850 ms after each broadcast, \(T_{claim} = 1.7\ \text{s}\). A response
that arrives 1.9 s after power-up falls inside the second listening window of
the 1-second firmware and before its claim at 2.0 s, so that firmware hears it.
The 850 ms firmware claimed at 1.7 s and stopped listening; the response at
1.9 s is missed.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(n\) | nodes choosing a MAC ID | nodes |
| \(64\) | available MAC IDs | identifiers |
| \(P_{distinct}\) | probability that all choices differ | dimensionless |
| \(P_{collision}\) | probability of at least one duplicate | dimensionless |
| \(T_{int}\) | interval between the two broadcasts | s |
| \(T_{claim}\) | earliest legal claim time | s |

The approximation is adequate for a quick estimate but not for a safety
argument: at sixteen nodes it understates the collision probability by more
than two percentage points. The exact product and the full listening windows
are the conservative choices.

#### Exercise 3 — Trunk length and frame time

With 16 quanta per bit, the time quantum at bit rate \(R\) is

$$
t_q = \frac{1}{16R}.
$$

The propagation segment is TSEG1 minus two stuff-bit quanta, because the
13-bit arbitration field (start bit, 11 identifier bits, and the remote bit)
can lose two quanta to stuffing:

$$
t_{window} = (13 - 2)t_q = 11t_q.
$$

The signal travels to the farthest node and back, plus the transceiver loop at
both ends, so

$$
L_{max} = \frac{t_{window} - t_{loop}}{2t_{prop}}.
$$

With \(t_{loop} = 200\ \text{ns}\) and \(t_{prop} = 5\ \text{ns/m}\):

| Rate | \(t_q\) | \(t_{window}\) | \(L_{max}\) | Published limit |
|--:|--:|--:|--:|--:|
| 125 kbit/s | 500 ns | 5.5 µs | 530 m | 500 m |
| 250 kbit/s | 250 ns | 2.75 µs | 255 m | 250 m |
| 500 kbit/s | 125 ns | 1.375 µs | 117.5 m | 100 m |

For the 125 kbit/s case,

$$
L_{max} = \frac{5.5\ \mu s - 0.2\ \mu s}{2 \cdot 5\ \text{ns/m}}
= \frac{5.3\ \mu s}{10\ \text{ns/m}} = 530\ \text{m}.
$$

The 500 kbit/s result is 117.5 m; the integer-metre API truncates it to 117 m.
The published limits round down to 500 m, 250 m, and 100 m, leaving margin for
stubs, connectors, and transceiver variation.

A classical CAN frame with eight data bytes has 47 overhead bits and 64 data
bits. The stuff-bit bound is

$$
N_{stuff} = \left\lfloor \frac{47 + 8D - 1}{4} \right\rfloor
= \left\lfloor \frac{47 + 64 - 1}{4} \right\rfloor
= \left\lfloor \frac{110}{4} \right\rfloor = 27,
$$

so the upper-bound frame is \(47 + 64 + 27 = 138\) bits:

| Rate | \(t_{frame} = 138/R\) | \(t_{exchange}\) |
|--:|--:|--:|
| 125 kbit/s | 1.104 ms | 2.308 ms |
| 250 kbit/s | 552 µs | 1.204 ms |
| 500 kbit/s | 276 µs | 0.652 ms |

The polled exchange is two frames plus a 100 µs turnaround. Each frame time
already contains its three-bit intermission, so the gaps are not added again:

$$
t_{exchange} = 2t_{frame} + t_{turn}.
$$

At 125 kbit/s,

$$
t_{exchange} = 2(1.104\ \text{ms}) + 0.100\ \text{ms}
= 2.308\ \text{ms}.
$$

At 500 kbit/s, the same sum is \(0.552 + 0.100 = 0.652\ \text{ms}\).
The EPR must satisfy \(EPR \ge t_{exchange}\). A 1 ms EPR fails at 125 kbit/s
(2.308 ms) and at 250 kbit/s (1.204 ms); only 500 kbit/s, at 0.652 ms, can
sustain it.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(R\) | bit rate | bit/s |
| \(t_q\) | time quantum | s |
| \(t_{window}\) | pre-sample propagation window | s |
| \(t_{loop}\) | transceiver loop delay | s |
| \(t_{prop}\) | cable delay per metre | s/m |
| \(L_{max}\) | derived maximum trunk length | m |
| \(D\) | data bytes in the frame | bytes |
| \(N_{stuff}\) | stuff-bit upper bound | bits |
| \(t_{frame}\) | upper-bound frame time | s |
| \(t_{exchange}\) | poll command plus response plus turnaround | s |

The trunk limit and the frame time answer different questions. The trunk limit
is set by propagation before the sample point; the frame time is set by the bit
count and the bit rate. A network can pass the trunk calculation and still fail
the EPR inequality, which is why both appear in the same design review.

#### Exercise 4 — CIP path and fragment sequence

The request uses the 16/16/8 path form: a 16-bit class segment, a 16-bit
instance segment, and an 8-bit attribute segment. GetAttributeSingle is
service `0x0E`; class `0x04` is Assembly; instance `0x0064` is 100; attribute
`0x03` is the third attribute. The path is eight bytes:

| Offset | Byte | Meaning |
|--:|:--|:--|
| 0 | `0E` | GetAttributeSingle |
| 1 | `04` | path size in 16-bit words |
| 2 | `21` | 16-bit class segment |
| 3 | `04` | class low byte |
| 4 | `00` | class high byte |
| 5 | `25` | 16-bit instance segment |
| 6 | `64` | instance low byte |
| 7 | `00` | instance high byte |
| 8 | `30` | 8-bit attribute segment |
| 9 | `03` | attribute value |
| 10–29 | payload | 20 data bytes |

The first ten bytes are

```text
0E 04 21 04 00 25 64 00 30 03
```

and the encoded message is \(2 + 8 + 20 = 30\) bytes. With six payload bytes
per fragment, the count is

$$
N_f = \left\lceil \frac{30}{6} \right\rceil = 5.
$$

The descriptor byte is \((T \ll 6) \mid C\), where \(T\) is first (0), middle
(1), or last (2), and \(C\) is the modulo-64 counter:

| Fragment | Descriptor | Payload | Length |
|--:|:--|:--|--:|
| 1, first | `0x00` | `0E 04 21 04 00 25` | 6 |
| 2, middle | `0x41` | `64 00 30 03 p0 p1` | 6 |
| 3, middle | `0x42` | `p2` through `p7` | 6 |
| 4, middle | `0x43` | `p8` through `p13` | 6 |
| 5, last | `0x84` | `p14` through `p19` | 6 |

The last fragment is full because 30 is an exact multiple of 6. A 20-byte
payload always produces a full final fragment in this path form; the four-byte
remainder appears only when the total is 28 bytes, as in the 6-byte path with
the same payload.

If the middle fragment with descriptor `0x42` is lost, the receiver sees
counters 0, 1, 3, 4. At position 2 it expects counter 2 but receives counter 3,
so it returns `fragment_error` and discards the buffer. It must not decode the
28 bytes it happened to collect, because the missing six bytes would shift the
path and payload.

If the last fragment is duplicated, the receiver sees descriptor `0x84` twice.
Before completion, the second terminal fragment repeats counter 4 where the
sequence permits only one last fragment; after completion, the duplicate is a
new sequence that starts with a last fragment instead of a first. Both cases
return `fragment_error`. The receiver must not append the duplicate payload or
publish the message twice.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(N_f\) | fragment count | fragments |
| \(P\) | path bytes | bytes |
| \(D\) | payload bytes | bytes |
| \(T\) | fragment type, 0, 1, or 2 | dimensionless |
| \(C\) | modulo-64 fragment counter | fragments |

The six-byte payload is the transport unit, not the CIP message unit. The
descriptor and counter consume one byte of every seven-byte CAN data field, so
the 384-byte ceiling is \(64 \times 6\), and the counter wraps at 64 rather than
at 256. A receiver that checks only the payload length cannot detect a lost
fragment whose absence still leaves a plausible byte count.

#### Exercise 5 — The watchdog that refreshes too early

The buggy order is: validate the service, encode the request, assign
`last_rx_us = now_us`, and only then compare `now_us - last_rx_us` with
\(4EPR\). The comparison always sees a zero elapsed time, because the refresh
has just set the reference to the current instant:

$$
t_{now} - t_{last} = t_{now} - t_{now} = 0 \le 4EPR.
$$

The deadline therefore never expires. Suppose the connection opens at
\(t = 0\) with \(EPR = 10\ \text{ms}\) and the producer stops immediately. A
retry or a stale request arrives at \(t = 40{,}001\ \mu s\):

| Step | Value | Result |
|:--|--:|:--|
| open at \(t=0\) | `last_rx_us = 0` | connection open |
| request at 40,001 µs | refresh to 40,001 | elapsed 0 µs |
| deadline check | \(0 \le 40{,}000\) | accepted |
| request at 80,002 µs | refresh to 80,002 | elapsed 0 µs |
| deadline check | \(0 \le 40{,}000\) | accepted |

The producer is dead, but every request the scanner sends keeps the connection
alive. If the refresh also precedes frame validation, a malformed request or a
frame from an unrelated connection can refresh the timer. The failure is not
that the arithmetic is wrong; it is that the refresh is a side effect instead
of a consequence of a valid frame.

The corrected order is a gate followed by a commit:

1. Reject a closed or out-of-range handle with `connection_closed`.
2. Reject a non-monotonic timestamp with `unsupported`.
3. Compute `elapsed = now_us - last_rx_us` in 64 bits and compare it with
   `4 * epr_us`. If `elapsed > limit`, clear the slot and return `epr_timeout`.
4. Validate the connection type, the service code, the path, the encoded
   length, and the fragment capacity.
5. Only after all checks pass, assign `last_rx_us = now_us`.

The header implements exactly that order:

```cpp
  [[nodiscard]] constexpr Expected<void, FieldbusError> service(
      usize handle, const CipMessage& request, u32 now_us) noexcept {
    const auto alive = check_watchdog(handle, now_us);
    if (!alive.has_value()) {
      return unexpected(alive.error());
    }
    auto& connection = connections_[handle];
    if (connection.type != DeviceNetConnectionType::explicit_message) {
      return unexpected(FieldbusError::unsupported);
    }
    if (request.service == 0u || request.service >= kCipResponseBit) {
      return unexpected(FieldbusError::bad_service);
    }
    std::array<u8, kMaxCipEncodedSize> encoded{};
    const auto length = request.encode(encoded);
    if (!length.has_value()) {
      return unexpected(length.error());
    }
    const auto fragments =
        (length.value() + static_cast<usize>(kCipFragmentPayload) - 1u) /
        static_cast<usize>(kCipFragmentPayload);
    if (fragments > static_cast<usize>(connection.fragment_capacity)) {
      return unexpected(FieldbusError::fragment_error);
    }
    connection.last_fragment_count = static_cast<u8>(fragments);
    connection.last_rx_us = now_us;
    return {};
  }
```

The watchdog helper performs the inclusive comparison and tears down the slot
before returning the error:

```cpp
    if (now_us < connections_[handle].last_rx_us) {
      return unexpected(FieldbusError::unsupported);
    }
    const auto elapsed = static_cast<u64>(now_us) -
                         static_cast<u64>(connections_[handle].last_rx_us);
    const auto limit = static_cast<u64>(connections_[handle].epr_us) *
                       static_cast<u64>(kDeviceNetWatchdogMultiplier);
    if (elapsed > limit) {
      connections_[handle] = DeviceNetConnection{};
      return unexpected(FieldbusError::epr_timeout);
    }
    return {};
```

At \(EPR = 10{,}000\ \mu s\), the limit is

$$
T_{wd} = 4 \cdot 10{,}000 = 40{,}000\ \mu s.
$$

A frame at \(t = 40{,}000\ \mu s\) after the last accepted frame satisfies
\(40{,}000 \le 40{,}000\) and is admitted. A frame at
\(t = 40{,}001\ \mu s\) satisfies \(40{,}001 > 40{,}000\), so the slot is
cleared and the call returns `epr_timeout`. The two checks need separate
connections, because the successful 40,000 µs call refreshes the reference.
Using the Identity request from Lab 2 and the test's `CHECK` macro:

```cpp
DeviceNetCip at_limit_scanner{};
const auto at_limit_handle = at_limit_scanner.open_connection(
    DeviceNetConnectionType::explicit_message, 0u, 37u, 10'000u, 0u);
CHECK(at_limit_handle.has_value());
CHECK(at_limit_scanner.service(at_limit_handle.value(), request, 40'000u)
          .has_value());

DeviceNetCip past_limit_scanner{};
const auto past_limit_handle = past_limit_scanner.open_connection(
    DeviceNetConnectionType::explicit_message, 0u, 37u, 10'000u, 0u);
CHECK(past_limit_handle.has_value());
const auto past =
    past_limit_scanner.service(past_limit_handle.value(), request, 40'001u);
CHECK(!past.has_value());
CHECK(past.error() == FieldbusError::epr_timeout);
CHECK(!past_limit_scanner.is_open(past_limit_handle.value()));
```

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(EPR\) | expected packet rate | µs |
| \(T_{wd}\) | watchdog limit, \(4EPR\) | µs |
| \(t_{last}\) | timestamp of the last accepted frame | µs |
| \(t_{now}\) | timestamp of the current call | µs |
| \(elapsed\) | \(t_{now} - t_{last}\) | µs |

The host test applies the same structure at \(EPR = 1{,}000\ \mu s\): a service
at 4,000 µs succeeds, and a fresh connection rejects at 4,001 µs with
`epr_timeout` and reports `is_open` false. Scaling to 10 ms only changes the
constants. The ordering is the invariant: a frame proves the producer alive
only after it has been validated, so the refresh belongs at the end of the
accepted path, never before the deadline comparison. A late valid frame cannot
revive a connection the application already considers dead, because expiry
clears the slot and the next call returns `connection_closed`.

### Chapter 25 — HART, FieldComm

#### Exercise 1 — Loop budget with a barrier and cable

The maximum total loop resistance is the supply voltage minus the transmitter
minimum, divided by the worst-case current:

$$
R_{\text{loop,max}} = \frac{V_{\text{supply}} - V_{\text{tx,min}}}{I_{\max}}
= \frac{24.0 - 12.0}{0.022} = 545.45\ \Omega.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(R_{\text{loop,max}}\) | maximum total loop resistance | Ω |
| \(V_{\text{supply}}\) | loop supply voltage | V |
| \(V_{\text{tx,min}}\) | transmitter minimum terminal voltage | V |
| \(I_{\max}\) | worst-case loop current | A |

The implementation keeps the same calculation in milliohms and microamperes:

$$
R_{\text{loop,max}} =
\frac{(24000 - 12000)\ \text{mV} \times 10^6}{22000\ \mu\text{A}}
= 545454.5\ \text{m}\Omega.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(R_{\text{loop,max}}\) | maximum total loop resistance | mΩ |
| \(24000\) | supply voltage in millivolts | mV |
| \(12000\) | transmitter minimum in millivolts | mV |
| \(22000\) | worst-case current in microamperes | µA |

Integer division truncates toward zero, so the function returns 545,454 mΩ.
That is the largest integer number of milliohms not exceeding the exact value.
Truncation is the conservative direction for a maximum: rounding to 545,455 mΩ
would claim 0.55 mΩ more loop resistance than the loop can actually support.

The actual loop resistance includes both cable conductors:

$$
R_{\text{loop}} = R_{\text{sense}} + R_{\text{barrier}} + 2 r_{\text{m}} L
= 250 + 50 + 2(0.08)(800) = 428\ \Omega.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(R_{\text{loop}}\) | actual loop resistance | Ω |
| \(R_{\text{sense}}\) | sense resistor | Ω |
| \(R_{\text{barrier}}\) | barrier resistance | Ω |
| \(r_{\text{m}}\) | cable resistance per conductor per metre | Ω/m |
| \(L\) | cable length | m |

The drop at 22 mA is \(0.022 \times 428 = 9.416\) V, so the terminal voltage
is \(24.0 - 9.416 = 14.584\) V. The margin above the 12.0 V minimum is

$$
V_{\text{margin}} = V_{\text{supply}} - I_{\max} R_{\text{loop}}
- V_{\text{tx,min}} = 24.0 - 9.416 - 12.0 = 2.584\ \text{V}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(V_{\text{margin}}\) | voltage above the transmitter minimum | V |
| \(R_{\text{loop}}\) | actual loop resistance | Ω |
| \(I_{\max}\) | worst-case loop current | A |

For a 1.0 V margin the allowed total resistance is

$$
R_{\text{allowed}} = \frac{V_{\text{supply}} - V_{\text{tx,min}}
- V_{\text{margin}}}{I_{\max}} = \frac{24.0 - 12.0 - 1.0}{0.022}
= 500\ \Omega.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(R_{\text{allowed}}\) | total resistance that leaves the target margin | Ω |
| \(V_{\text{margin}}\) | target margin | V |

The cable allowance is \(500 - 250 - 50 = 200\ \Omega\). At 0.16 Ω/m for the
loop, the maximum length is

$$
L_{\max} = \frac{R_{\text{allowed}} - R_{\text{sense}} - R_{\text{barrier}}}
{2 r_{\text{m}}} = \frac{200}{0.16} = 1250\ \text{m}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L_{\max}\) | maximum cable length at the target margin | m |
| \(R_{\text{allowed}}\) | total resistance at the target margin | Ω |
| \(r_{\text{m}}\) | cable resistance per conductor per metre | Ω/m |

At 1250 m the cable is 200 Ω, the loop is 500 Ω, the drop is 11.0 V, the
terminal voltage is 13.0 V, and the margin is exactly 1.0 V. A 24 V supply
that passes a bench test with only the 250 Ω sense resistor therefore has
considerably less headroom once the barrier and the return conductor are
included.

#### Exercise 2 — Bell 202 phase arithmetic and integer bins

The phase accumulator counts one cycle in 96 steps. The mark step is the mark
frequency times 96 divided by the sample rate; the space step uses the space
frequency:

$$
\Delta\phi_{\text{mark}} = \frac{96 f_{\text{mark}}}{f_s},\qquad
\Delta\phi_{\text{space}} = \frac{96 f_{\text{space}}}{f_s},\qquad
f_s = 1200 N_{\text{spl}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\Delta\phi_{\text{mark}}\) | mark phase advance per sample | 1/96 cycle |
| \(\Delta\phi_{\text{space}}\) | space phase advance per sample | 1/96 cycle |
| \(f_{\text{mark}}\) | mark frequency, 1200 Hz | Hz |
| \(f_{\text{space}}\) | space frequency, 2200 Hz | Hz |
| \(f_s\) | sample rate | sample/s |
| \(N_{\text{spl}}\) | samples per bit, 8 or 16 | sample/bit |

At eight samples per bit \(f_s = 9600\), so the mark step is
\(96 \times 1200 / 9600 = 12\) and the space step is
\(96 \times 2200 / 9600 = 22\). At sixteen samples per bit \(f_s = 19200\), so
the mark step is 6 and the space step is 11.

The byte `00` is eight space bits, so it occupies 64 samples at eight samples
per bit. Samples 0–63 advance by the space step 22, so the phase at sample
\(n\) in that region is \(22n \bmod 96\). Sample 64 is the first mark sample: it
inherits the accumulated phase \(22 \times 64 \bmod 96 = 64\), and each later
mark sample adds the mark step 12. The sample is +1 when the phase is below 48
and −1 otherwise. Around the boundary:

| Sample \(n\) | Phase (mod 96) | Sample value | Bit |
|--:|--:|--:|:--|
| 60 | 72 | −1 | space |
| 61 | 94 | −1 | space |
| 62 | 20 | +1 | space |
| 63 | 42 | +1 | space |
| 64 | 64 | −1 | first mark |
| 65 | 76 | −1 | mark |
| 66 | 88 | −1 | mark |
| 67 | 4 | +1 | mark |
| 68 | 16 | +1 | mark |
| 69 | 28 | +1 | mark |
| 70 | 40 | +1 | mark |
| 71 | 52 | −1 | mark |

At sample 64 the phase is 64, which is on the negative half of the square
wave. A modulator that reset phase at the byte boundary would start the first
mark sample at phase 0 and produce +1, contradicting the test. At sixteen
samples per bit the boundary is sample 128: the phase after `00` is
\(128 \times 11 \bmod 96 = 64\), the same value, so the first mark sample is
also low.

For the integer-bin argument, let the window span \(B\) bit periods. A mark at
1200 Hz completes exactly \(B\) cycles because the bit rate is also 1200 Hz.
The space completes

$$
N_{\text{space}} = \frac{2200}{1200} B = \frac{11B}{6}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(N_{\text{space}}\) | space cycles in a window of \(B\) bits | cycle |
| \(B\) | window length | bit |

cycles. Since 11 and 6 are coprime, \(11B/6\) is an integer only when \(B\) is
a multiple of 6. The smallest window is therefore six bit periods: 48 samples
at eight samples per bit, or 96 samples at sixteen. The DFT bins are

$$
k_{\text{mark}} = \frac{N f_{\text{mark}}}{f_s} = 6,\qquad
k_{\text{space}} = \frac{N f_{\text{space}}}{f_s} = 11,
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(k_{\text{mark}}\) | mark DFT bin | 1 |
| \(k_{\text{space}}\) | space DFT bin | 1 |
| \(N\) | window length, 48 or 96 | sample |
| \(f_s\) | sample rate | sample/s |

in both configurations, with a bin width of 200 Hz.

The six-bit window cannot make bit decisions. It spans six symbols, so a byte
such as `0F` or `F0` contains both tones inside a single window and the
correlator output is an average rather than a decision. The window is also
5 ms long, six times the 833 µs bit period, so it cannot locate a bit edge or
follow a drifting sample clock. It is useful for carrier detection and for
spectral qualification, not for the per-bit slicer. The chapter uses a
quadrature correlator over exactly one bit window, which has enough bandwidth
to resolve the symbol even though the space tone is off the integer-bin grid.

#### Exercise 3 — Parse a long frame and order the errors

The frame is:

| Field | Bytes | Value | Meaning |
|:--|--:|:--|:--|
| Preamble | 5 | `FF FF FF FF FF` | minimum preamble, five 0xFF characters |
| Delimiter | 1 | `86` | long address, expansion 00, asynchronous, type 110 (slave response) |
| Address | 5 | `81 23 45 67 89` | primary master set, burst clear, 38-bit identifier `0x123456789` |
| Command | 1 | `01` | Read Primary Variable |
| Byte count | 1 | `02` | two data bytes follow |
| Data | 2 | `11 22` | command-specific payload |
| Checksum | 1 | `BF` | XOR of delimiter through data |

The delimiter `0x86` is `1000 0110`: bit 7 is 1, so the address is five bytes;
bits 6:5 are 00, so there are no expansion bytes; bits 4:3 are 00, so the
physical layer is the asynchronous 4–20 mA loop; bits 2:0 are 110, a slave
response. The first address byte `0x81` is `1000 0001`: the primary-master flag
is set, the burst-mode flag is clear, and the six-bit manufacturer ID is
`000001`. The identifier is therefore

$$
\text{ID} = (0x01 \ll 32) \mathbin{|} 0x23456789 = 0x123456789.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\text{ID}\) | 38-bit unique identity | 1 |
| \(0x01\) | top six identity bits from address byte 0 | 1 |
| \(0x23456789\) | low 32 identity bits from address bytes 1–4 | 1 |

The running XOR from the delimiter through the last data byte is:

| Step | Byte | Running XOR |
|--:|--:|--:|
| 0 | `86` | `86` |
| 1 | `81` | `07` |
| 2 | `23` | `24` |
| 3 | `45` | `61` |
| 4 | `67` | `06` |
| 5 | `89` | `8F` |
| 6 | `01` | `8E` |
| 7 | `02` | `8C` |
| 8 | `11` | `9D` |
| 9 | `22` | `BF` |

The result is `BF`, which matches the received checksum. The five preamble
bytes are excluded, so a frame with eight preamble bytes would have the same
checksum.

If the byte count is changed from `02` to `03`, the parser must return
`bad_length`. The frame now claims 5 preamble + 5 address + 4 fixed + 3 data =
17 bytes, but only 16 bytes are on the wire. A parser that skipped the length
check and XORed the bytes it has from the delimiter through the second data
byte would compute `BE`; comparing that with the received `BF` yields
`bad_checksum`. That answer sends the technician to the line noise when the
actual fault is a missing byte or a wrong count.

If the checksum is changed from `BF` to `BE`, every length is consistent, so
the parser reaches the XOR and returns `bad_checksum`. The distinction matters:
`bad_length` points at the UART, the byte count, or a truncated frame;
`bad_checksum` points at bit errors, a collision, or a corrupted character.
Checking in the order preamble, delimiter, address width, length, checksum
ensures that the first failing stage is the one reported.

Command 38 is a universal command: HART 6/7 added it to the mandatory set
alongside commands 0–30 and 48. Command 200 is device-specific, because
commands 128–255 are defined by the device family and are not portable between
manufacturers.

#### Exercise 4 — Correlator threshold and bit decision

The energy of each tone is the sum of the squares of its in-phase and
quadrature correlations:

$$
E_f = I_f^2 + Q_f^2.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(E_f\) | energy of tone \(f\) | 1 |
| \(I_f\) | in-phase correlation | 1 |
| \(Q_f\) | quadrature correlation | 1 |

For the first window:

| Tone | \(I\) | \(Q\) | \(I^2 + Q^2\) |
|:--|--:|--:|--:|
| mark | 5200 | 300 | 27,130,000 |
| space | 1800 | 900 | 4,050,000 |

The silence threshold at eight samples per bit is

$$
E_{\text{threshold}} = (N \cdot 256)^2 = (8 \cdot 256)^2 = 2048^2
= 4,194,304.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(E_{\text{threshold}}\) | minimum winning energy | 1 |
| \(N\) | samples per bit | sample |
| \(256\) | quarter of the 1024 cosine scale | 1 |

The mark energy 27,130,000 exceeds the threshold, and it exceeds the space
energy 4,050,000, so the bit is 1 (mark).

For the second window the mark energy is \(1000^2 + 1000^2 = 2,000,000\) and
the space energy is \(900^2 + 900^2 = 1,620,000\). The mark wins the comparison,
but its energy is below 4,194,304. The decoder must return `tone_invalid`
rather than bit 1: neither tone carries enough energy to be a valid symbol.
Choosing the larger of two noise peaks would manufacture a bit and hand the
frame layer a checksum failure with no physical-layer explanation.

The decibel margin between a matched square wave and the threshold is

$$
20 \log_{10}\left(\frac{0.637}{0.25}\right)
= 20 \log_{10}\left(\frac{8}{\pi}\right) \approx 8.1\ \text{dB}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(0.637\) | matched square-wave correlation, \(2/\pi\) of full scale | 1 |
| \(0.25\) | threshold as a fraction of full scale | 1 |
| \(8.1\) | margin | dB |

A band-pass receiver with automatic gain control behaves differently because
AGC removes the absolute amplitude information. In the second window it would
amplify the 2,000,000-energy signal until it filled the slicer and produce a
confident bit from noise. The correlator's fixed energy gate has no AGC and no
feedback, so it can distinguish a weak but real tone from silence. The first
window is a valid mark with an 8.1 dB margin; the second is not a symbol at all.

#### Exercise 5 — Burst boundary and a C++20 regression test

The publisher is configured with a 1,000,000 µs period, a 100,000 µs frame,
and three repetitions. After `start(0)` the state is `waiting`, the due time is
1,000,000 µs, and the sent count is zero. The trace is:

| Call | State after | Next due | Sent | Note |
|--:|:--|--:|--:|:--|
| `start(0)` | waiting | 1,000,000 | 0 | armed |
| 999,999 | waiting | 1,000,000 | 0 | early |
| 1,000,000 | transmitting | 1,000,000 | 0 | frame 1 starts, ends at 1,100,000 |
| 1,000,001 | transmitting | 1,000,000 | 0 | still inside frame 1 |
| 1,100,000 | waiting | 2,000,000 | 1 | frame 1 complete |
| 2,000,000 | transmitting | 2,000,000 | 1 | frame 2 starts, ends at 2,100,000 |
| 2,100,000 | waiting | 3,000,000 | 2 | frame 2 complete |
| 3,000,000 | transmitting | 3,000,000 | 2 | frame 3 starts, ends at 3,100,000 |
| 3,100,000 | complete | 3,000,000 | 3 | third repetition finished |

A fresh publisher that calls `start(0)` and then `step(1,200,000)` is still in
`waiting` when the call arrives. Since \(1{,}200{,}000 > 1{,}000{,}000 +
100{,}000\), the call misses the first transmit window. `step` returns
`timeout`, leaves the state `waiting`, leaves the sent count at zero, and
advances the due time to 2,000,000 µs. No frame is sent; the missed window is
reported rather than silently collapsed into the next one.

A fresh publisher at exactly 1,100,000 µs is different. The waiting branch
tests `now > due + frame_duration`; equality is not late, so the call enters
`transmitting` for the frame that started at 1,000,000 µs. It is not `complete`
because no frame has been recorded yet: completion happens on a later call at
or after the transmit end. One microsecond later the same call is late and
returns `timeout`. The regression test pins both sides of the boundary:

```cpp
#include "fieldbus/ch25_hart.hpp"
#include "test_support.hpp"

void check_burst_boundary() {
  using embedded::proto::fieldbus::FieldbusError;
  using embedded::proto::fieldbus::HartBurstMode;
  using embedded::proto::fieldbus::HartBurstState;

  HartBurstMode exact{1'000'000u, 100'000u, 3u};
  CHECK(exact.start(0u).has_value());
  const auto on_time = exact.step(1'100'000u);
  CHECK(on_time.has_value());
  CHECK(on_time.value() == HartBurstState::transmitting);
  CHECK(exact.next_due_us() == 1'000'000u);
  CHECK(exact.sent() == 0u);

  HartBurstMode late{1'000'000u, 100'000u, 3u};
  CHECK(late.start(0u).has_value());
  const auto after = late.step(1'100'001u);
  CHECK(!after.has_value());
  CHECK(after.error() == FieldbusError::timeout);
  CHECK(late.state() == HartBurstState::waiting);
  CHECK(late.next_due_us() == 2'000'000u);
  CHECK(late.sent() == 0u);
}
```

The equality case is worth a dedicated check because the difference between
`>` and `>=` is invisible in normal operation and only appears when a step
lands exactly on the frame boundary. A test that samples only 1,099,999 and
1,100,001 would pass with either comparison and would not protect the
specified behavior.

### Chapter 26 — BACnet MS/TP, LonWorks

#### Exercise 1 — Token rotation and the reply-delay floor

The token frame is eight octets and every octet carries ten bits, so its time
is

$$
T_{\text{token}} = \frac{8 \times 10}{R}.
$$

A data frame adds a two-octet preamble, a five-octet header, a one-octet header
CRC, the data field, and a two-octet data CRC. For a data field of \(L\) octets
the frame length is \(10+L\) octets, and

$$
T_{\text{frame}} = \frac{(10+L)\times 10}{R}.
$$

Each master holds the token for one token transfer, one data frame, and one
reply delay, so a full rotation is

$$
T_{\text{rot}} = N_m\left(T_{\text{token}} + T_{\text{frame}}
                 + T_{\text{reply}}\right).
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(R\) | bit rate | bit/s |
| \(N_m\) | number of masters | 1 |
| \(L\) | data-field length | octet |
| \(T_{\text{token}}\) | token-frame time | ms |
| \(T_{\text{frame}}\) | data-frame time | ms |
| \(T_{\text{reply}}\) | reply delay, 250 ms | ms |
| \(T_{\text{rot}}\) | token rotation time | ms |

**(a)** At \(R=38{,}400\) bit/s one octet takes

$$
\frac{10}{38{,}400}\ \text{s} = 0.2604167\ \text{ms}.
$$

The token time and the 130-octet frame are therefore

$$
T_{\text{token}} = 8 \times 0.2604167 = 2.083333\ \text{ms},
$$

$$
T_{\text{frame}} = 130 \times 0.2604167 = 33.854167\ \text{ms}.
$$

Adding the reply delay gives \(285.9375\) ms per master, and over 24 masters

$$
T_{\text{rot}} = 24 \times 285.9375 = 6862.5\ \text{ms} = 6.8625\ \text{s}.
$$

**(b)** The per-master budget for a 5 s rotation is

$$
\frac{5000}{24} = 208.3333\ \text{ms}.
$$

The token and the reply already consume \(2.083333+250=252.0833\) ms, which is
\(43.75\) ms more than the budget. Solving for the largest data field,

$$
L_{\max} = \left(\frac{5000}{N_m} - T_{\text{reply}}
           - T_{\text{token}}\right)\frac{R}{10} - 10,
$$

$$
L_{\max} = (208.3333 - 250 - 2.083333)\times 3.84 - 10
         = (-43.75)\times 3.84 - 10 = -178.
$$

A data field cannot be negative, so no positive field fits. Even \(L=0\) still
costs a ten-octet frame and produces

$$
T_{\text{rot}} = 24(2.083333 + 2.604167 + 250)
               = 6112.5\ \text{ms} = 6.1125\ \text{s}.
$$

The 250 ms reply delay alone is \(24 \times 250 = 6000\) ms, so the 5 s target
is infeasible before any data octet is counted.

**(c)** At \(R=76{,}800\) bit/s one octet takes \(0.1302083\) ms. The token is
\(1.041667\) ms and the frame is \(16.927083\) ms, so

$$
T_{\text{rot}} = 24(1.041667 + 16.927083 + 250)
               = 6431.25\ \text{ms} = 6.43125\ \text{s}.
$$

The improvement is

$$
\eta = \frac{6862.5 - 6431.25}{6862.5}\times 100\%
     = \frac{431.25}{6862.5}\times 100\% = 6.284\%.
$$

Doubling the bit rate halves the two wire terms but leaves the reply delay
untouched, so the rotation falls by far less than half.

**(d)** For 16 masters and a 480-octet data field the frame is 490 octets:

$$
T_{\text{frame}} = \frac{4900}{38{,}400} = 127.604167\ \text{ms},
$$

$$
T_{\text{rot}} = 16(2.083333 + 127.604167 + 250)
               = 16 \times 379.6875 = 6075\ \text{ms} = 6.075\ \text{s}.
$$

The 480-octet worst case does not fit in 5 s. The largest field that does fit
is obtained from the same budget as in part (b):

$$
L_{\max} = \left(\frac{5000}{16} - 250 - 2.083333\right)\times 3.84 - 10
         = 60.416667 \times 3.84 - 10 = 222.
$$

The operator must either reduce the master count, accept a rotation above 5 s,
or cut the largest payload to 222 octets. Raising the bit rate cannot remove the
reply-delay floor.

| Quantity | 38,400 bit/s, 24 masters | 76,800 bit/s, 24 masters | 38,400 bit/s, 16 masters |
|:--|--:|--:|--:|
| token time (ms) | 2.083333 | 1.041667 | 2.083333 |
| frame time (ms) | 33.854167 | 16.927083 | 127.604167 |
| per-master time (ms) | 285.9375 | 267.96875 | 379.6875 |
| rotation (s) | 6.8625 | 6.43125 | 6.075 |

#### Exercise 2 — Header and data CRC by hand

**(a)** The header CRC-8 starts at \(0xFF\). For each octet \(b_i\) the
accumulator is XORed with the octet and then shifted eight times:

$$
c_i = R_8(c_{i-1}\oplus b_i), \qquad
R_8(c) =
\begin{cases}
(c \gg 1)\oplus \mathtt{0x81}, & c \text{ odd},\\
c \gg 1, & c \text{ even},
\end{cases}
$$

and the transmitted CRC is the complement \(\lnot c_5\). For the first octet
the eight bit steps are

| Step | Accumulator |
|:--|--:|
| start \(0xFF \oplus 0x06\) | \(0xF9\) |
| 1 | \(0xFD\) |
| 2 | \(0xFF\) |
| 3 | \(0xFE\) |
| 4 | \(0x7F\) |
| 5 | \(0xBE\) |
| 6 | \(0x5F\) |
| 7 | \(0xAE\) |
| 8 | \(0x57\) |

The remaining octets produce

| Octet | Accumulator after the octet |
|:--|--:|
| initial | \(0xFF\) |
| \(0x06\) | \(0x57\) |
| \(0xFF\) | \(0x99\) |
| \(0x03\) | \(0x76\) |
| \(0x00\) | \(0xD3\) |
| \(0x15\) | \(0x42\) |

The complement of \(0x42\) is \(0xBD\), so the header CRC is `BD`.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(c_i\) | header CRC accumulator after octet \(i\) | 1 |
| \(b_i\) | header octet | 1 |
| \(R_8\) | eight-step reflected recurrence | 1 |
| \(\lnot c_5\) | transmitted header CRC | 1 |

**(b)** The data CRC-16 starts at \(0xFFFF\) and uses the reflected recurrence

$$
d_i = R_{16}(d_{i-1}\oplus b_i), \qquad
R_{16}(d) =
\begin{cases}
(d \gg 1)\oplus \mathtt{0x8408}, & d \text{ odd},\\
d \gg 1, & d \text{ even}.
\end{cases}
$$

Running the 21-octet I-Am payload through the recurrence gives

| \(i\) | Octet | \(d_i\) |
|--:|--:|--:|
| 0 | initial | \(0xFFFF\) |
| 1 | \(0x01\) | \(0x1E0E\) |
| 2 | \(0x20\) | \(0xC862\) |
| 3 | \(0xFF\) | \(0x4FA4\) |
| 4 | \(0xFF\) | \(0xEC19\) |
| 5 | \(0x00\) | \(0x8DAC\) |
| 6 | \(0xFF\) | \(0x6093\) |
| 7 | \(0x10\) | \(0xB6F3\) |
| 8 | \(0x00\) | \(0xC5A2\) |
| 9 | \(0xC4\) | \(0x06F5\) |
| 10 | \(0x02\) | \(0x8336\) |
| 11 | \(0x00\) | \(0x5436\) |
| 12 | \(0x00\) | \(0x54E1\) |
| 13 | \(0x01\) | \(0xE75A\) |
| 14 | \(0x22\) | \(0xFF28\) |
| 15 | \(0x01\) | \(0xBC3C\) |
| 16 | \(0xE0\) | \(0x1C5D\) |
| 17 | \(0x91\) | \(0x0C7C\) |
| 18 | \(0x03\) | \(0x8B7C\) |
| 19 | \(0x22\) | \(0xBB70\) |
| 20 | \(0x02\) | \(0x502E\) |
| 21 | \(0x2B\) | \(0x57FD\) |

The complement of \(0x57FD\) is \(0xA802\). The CRC is transmitted low octet
first, so the two wire octets are `02` then `A8`.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(d_i\) | data CRC accumulator after octet \(i\) | 1 |
| \(R_{16}\) | eight-step reflected recurrence | 1 |
| \(\lnot d_{21}\) | transmitted data CRC | 1 |
| low octet | \(0xA802 \land 0x00FF = 0x02\) | 1 |
| high octet | \(0xA802 \gg 8 = 0xA8\) | 1 |

**(c)** The complete frame is the preamble, the five header octets, the header
CRC, the 21-octet data field, and the two data CRC octets:

```text
55 FF 06 FF 03 00 15 BD
01 20 FF FF 00 FF 10 00 C4 02 00 00 01 22 01 E0 91 03 22 02 2B
02 A8
```

| Region | Octets | Count |
|:--|:--|--:|
| preamble | `55 FF` | 2 |
| header | `06 FF 03 00 15` | 5 |
| header CRC | `BD` | 1 |
| data | `01 20 FF FF 00 FF 10 00 C4 02 00 00 01 22 01 E0 91 03 22 02 2B` | 21 |
| data CRC | `02 A8` | 2 |
| total | | 31 |

**(d)** The header CRC is defined over octets 2 through 6, the five octets
after the preamble. The preamble is the fixed synchronization pattern
`55 FF`, and a receiver validates it by exact comparison, not by the CRC.
Feeding the preamble into the CRC starts the accumulator through two extra
octets and produces a residue that the transmitter never computed. The result
is not a stronger check; it rejects every valid frame. The header CRC field
itself must also stay outside the span, because a field cannot contain its own
checksum.

#### Exercise 3 — Token state machine timeline

The transition deadlines follow directly from the timing constants:

$$
t_{\text{use}} = t + T_{\text{usage}} = t + 20\ \text{ms},
$$

$$
t_{\text{reply}} = t + T_{\text{reply\_timeout}} = t + 255\ \text{ms},
$$

$$
t_{\text{pass}} = t + T_{\text{no\_token}} = t + 500\ \text{ms},
$$

$$
t_{\text{poll}} = t + T_{\text{poll\_for\_master}} = t + 1780\ \text{ms}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t\) | event time | ms |
| \(T_{\text{usage}}\) | maximum token-hold time, 20 ms | ms |
| \(T_{\text{reply\_timeout}}\) | reply wait, 255 ms | ms |
| \(T_{\text{no\_token}}\) | token-loss silence, 500 ms | ms |
| \(T_{\text{poll\_for\_master}}\) | full poll window, 1780 ms | ms |

**(a)** Applying the transitions in order gives the following state and
deadline after each event.

| Time (ms) | Event | Transition | Phase after | Deadline (ms) |
|--:|:--|:--|:--|--:|
| 100 | token from 3 | `receive_token(3, 100)` | `use_token` | 120 |
| 110 | data sent, reply expected | `use_complete(true, 110)` | `wait_for_reply` | 365 |
| 300 | reply received | `reply_received(300)` | `done_with_token` | 300 |
| 310 | token passed to 7 | `pass_token(7, 310)` | `pass_token` | 810 |
| 810 | no token seen | `on_silence(810)` | `pass_token` | 1310 |
| 1310 | no token seen, retry exhausted | `on_silence(1310)` | `no_token` | 3090 |
| 3090 | poll window expires | `poll_for_master(3090)` | `poll_for_master` | 3100 |
| 3095 | poll reply from 6 | `poll_reply(6, 3095)` | `pass_token` | 3595 |

At 1310 the deadline is \(1310 + 1780 = 3090\) ms, and the poll transition at
3090 arms the first poll slot for \(3090+10=3100\) ms. The reply from address 6
is accepted because the successor of address 5 is

$$
(5+1) \bmod 128 = 6.
$$

**(b)** Only the second silence returns an error:

| Event | Return value | Error |
|:--|:--|:--|
| 100, 110, 300, 310 | success | none |
| 810 | success, one retry consumed | none |
| 1310 | unexpected | `FieldbusError::token_lost` |
| 3090 | success, polling begins | none |
| 3095 | success, token target is 6 | none |

At 3095 a Reply to Poll For Master from any address other than the current poll
target would return `FieldbusError::token_lost`; the target matches, so the
transition is
accepted.

**(c)** \(N_{\text{retry}}=1\) means one retransmission, so the station has two
attempts in total. At \(t=810\) it consumes the single retry and has zero
retries remaining. At \(t=1310\) the retry counter is already 1, which is not
less than \(N_{\text{retry}}\), so the machine cannot retry again. It enters
`no_token` and arms the long poll window. If the comparison allowed one more
retry, the station would stretch the silence past the protocol's bound and delay
the ring rebuild; the counter is a retry budget, not an attempt counter.

**(d)** The poll window is

$$
T_{\text{poll\_for\_master}} = T_{\text{no\_token}}
                              + N_{\max}T_{\text{slot}}
                            = 500 + 128 \times 10 = 1780\ \text{ms}.
$$

Entering `no_token` at 1310 ms expires the window at

$$
1310 + 1780 = 3090\ \text{ms}.
$$

The station may begin polling at 3090, and the first poll slot closes at 3100.
The per-station delay \(T_{\text{no\_token}}+aT_{\text{slot}}\) is a separate
stagger used when several masters contend to rebuild the ring; the full
\(1780\) ms window is the worst-case silence that precedes that rebuild.

#### Exercise 4 — APDU tag sequence

**(a)** Each context tag sets the class bit \(0x08\); each application tag
leaves it clear. The tag number occupies bits 7 through 4, and the
length/value/type field occupies bits 2 through 0. The encoded sequence is

| Field | Tag octet | Value octets | Count |
|:--|:--|:--|--:|
| opening, context 3 | `3E` | none | 1 |
| context 0, object identifier, length 4 | `0C` | `00 00 00 01` | 5 |
| context 1, property identifier, length 1 | `19` | `55` | 2 |
| context 2, array index, length 1 | `29` | `01` | 2 |
| closing, context 3 | `3F` | none | 1 |
| application 2, unsigned, length 2 | `22` | `00 64` | 3 |
| total | | | 14 |

The complete sequence is

```text
3E 0C 00 00 00 01 19 55 29 01 3F 22 00 64
```

| Symbol | Meaning | Unit |
|:--|:--|:--|
| tag number | bits 7 through 4 of the tag octet | 1 |
| class bit | bit 3, set for context and clear for application | 1 |
| LVT | bits 2 through 0 | 1 |
| opening code | LVT 6 | 1 |
| closing code | LVT 7 | 1 |
| extended length code | LVT 5, followed by one length octet | 1 |

**(b)** Decoding consumes the front tag and returns its octet count. The caller
advances the span by that count after each call.

| Call | Span begins at | First octet | Consumed | Next offset | Decoded result |
|--:|--:|:--|--:|--:|:--|
| 1 | 0 | `3E` | 1 | 1 | opening, context 3 |
| 2 | 1 | `0C` | 5 | 6 | primitive, context 0, length 4, value `00 00 00 01` |
| 3 | 6 | `19` | 2 | 8 | primitive, context 1, length 1, value `55` |
| 4 | 8 | `29` | 2 | 10 | primitive, context 2, length 1, value `01` |
| 5 | 10 | `3F` | 1 | 11 | closing, context 3 |
| 6 | 11 | `22` | 3 | 14 | primitive, application 2, length 2, value `00 64` |

The counts sum to \(1+5+2+2+1+3=14\), which is the sequence length. The
opening and closing tags carry no value octets, so each consumes exactly the
one tag octet.

**(c)** A malformed span that declares five value octets but supplies three is

```text
3D 05 AA BB CC
```

The first octet `3D` has tag number 3, the context class bit set, and LVT 5, so
the next octet `05` is the extended length. The decoder needs five value octets
after the two-octet tag header:

$$
\text{needed} = 2 + 5 = 7\ \text{octets}, \qquad
\text{available} = 5\ \text{octets}.
$$

Because \(5 < 7\), `ApduTag::decode` returns
`FieldbusError::bad_length`. The span must end
after the three value octets for the test to be meaningful: if the caller passes
a longer span, the decoder will consume the next two octets as values and the
tag will decode successfully, with the following tag shifted by two octets.

**(d)** An opening tag pushes a constructed value whose identity is the pair
(tag number, class). The closing tag must pop the same pair. If the closing tag
carries a different number or class, it does not match the value on top of the
nesting stack: the decoder either leaves the constructed value open and treats
all following tags as its contents, or closes the wrong value and shifts every
subsequent tag boundary. The class matters because context tag 3 and
application tag 3 are different types even though their tag numbers are equal.
The closing tag therefore repeats both fields, with LVT 7 and no length or
value.

#### Exercise 5 — LonTalk p-persistent probability and backoff

**(a)** With \(n=10\) ready nodes and \(p=1/(n+1)\),

$$
p = \frac{1}{11} = 0.090909.
$$

A slot succeeds when exactly one node transmits:

$$
P_s = n p (1-p)^{n-1}
    = 10 \times \frac{1}{11}\left(\frac{10}{11}\right)^9
    = \left(\frac{10}{11}\right)^{10}
    = 0.385543.
$$

A slot is empty when no node transmits:

$$
P_0 = (1-p)^n = \left(\frac{10}{11}\right)^{10} = 0.385543.
$$

For \(p=1/(n+1)\) the two probabilities are equal by construction:

$$
P_s = \frac{n}{n+1}\left(\frac{n}{n+1}\right)^{n-1}
    = \left(\frac{n}{n+1}\right)^n = P_0.
$$

The collision probability is the remainder:

$$
P_c = 1 - P_s - P_0 = 1 - 2(0.385543) = 0.228913.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(n\) | ready nodes | 1 |
| \(p\) | transmission probability per slot | 1 |
| \(P_s\) | probability of exactly one transmission | 1 |
| \(P_0\) | probability of an empty slot | 1 |
| \(P_c\) | probability of a collision | 1 |

**(b)** The theoretical optimum is \(p=1/n=0.1\). Then

$$
P_s = \left(1-\frac{1}{n}\right)^{n-1}
    = \left(\frac{9}{10}\right)^9 = 0.387420,
$$

$$
P_0 = \left(\frac{9}{10}\right)^{10} = 0.348678,
$$

$$
P_c = 1 - 0.387420 - 0.348678 = 0.263901.
$$

| Policy | \(p\) | \(P_s\) | \(P_0\) | \(P_c\) |
|:--|--:|--:|--:|--:|
| \(1/(n+1)\) | 0.090909 | 0.385543 | 0.385543 | 0.228913 |
| \(1/n\) | 0.100000 | 0.387420 | 0.348678 | 0.263901 |

The \(1/(n+1)\) policy is more conservative. It gives up \(0.001877\) of
success probability but raises the empty-slot probability by \(0.036865\) and
lowers the collision probability by \(0.034988\). In a p-persistent MAC that
extra idle time is the price of fewer collisions; \(1/n\) maximizes throughput
but wastes less time on empty slots and more on collisions.

**(c)** A losing draw chooses uniformly from the 64 backoff slots 0 through 63,
so its expected slot number is

$$
E[S] = \frac{0+63}{2} = 31.5.
$$

Three losing draws accumulate an expected \(3 \times 31.5 = 94.5\) slots. With
a 128 µs slot time the expected backoff delay before the winning draw is

$$
E[D] = 94.5 \times 128\ \mu\text{s}
     = 12{,}096\ \mu\text{s} = 12.096\ \text{ms}.
$$

If the successful attempt's own access delay is also counted, add its priority
slot rather than another backoff draw. For the default priority 2 that is
\(2 \times 128 = 0.256\) ms, so the total from the first contention slot to the
start of the winning transmission is \(12.096 + 0.256 = 12.352\) ms. The
12.096 ms figure is the backoff accumulated before the winning draw.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(E[S]\) | expected losing backoff slot | slot |
| \(94.5\) | expected slots from three losing draws | slot |
| \(T_{\text{slot}}\) | slot time, 128 µs | µs |
| \(E[D]\) | expected backoff before the win | ms |

**(d)** `LonTalkCsma` advances a 32-bit state with

$$
s_{k+1} = (1{,}664{,}525\,s_k + 1{,}013{,}904{,}223) \bmod 2^{32},
$$

and draws the octet \(s_{k+1} \gg 24\). The state is one word, the recurrence is
integer-only, and no entropy source is consulted. A host test that fixes the
seed and replays the same collision history therefore obtains exactly the same
draws and the same slots on every run; the test can assert a specific slot
sequence instead of merely checking that a slot lies in range.

A real LonWorks node must not reuse the same seed on every node. If every node
started from seed 1, every node would compute the same first draw, choose the
same priority or backoff slot, and collide again; the predictive adjustment to
\(p\) would lower the transmission probability but could not break the
lockstep. Each node derives its seed from a unique value such as its Neuron ID
or serial number, optionally mixed with a value that changes across reboots.
The deterministic generator is a testability property, not a substitute for
distinct per-node state.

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

### Chapter 28 — Ethernet MAC, PHY, PTP

#### Exercise 1 — RGMII and MII timing margin

The parallel-bus clock follows from the line rate, the data width, and the
number of active clock edges:

$$
f_{\text{clk}} = \frac{R}{w\,e}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(f_{\text{clk}}\) | parallel bus clock | Hz |
| \(R\) | line bit rate | bit/s |
| \(w\) | data lines | bit |
| \(e\) | active edges per clock | 1 |

RGMII at 1 Gbit/s uses four data lines on both edges of the clock, so
\(f_{\text{clk}}=10^9/(4\cdot2)=125\) MHz. RGMII at 100 Mbit/s uses four data
lines on the rising edge only, so \(f_{\text{clk}}=10^8/(4\cdot1)=25\) MHz. MII
at 100 Mbit/s also uses four data lines on one edge and therefore runs at
25 MHz.

The sampling eye is the interval between consecutive capture edges:

$$
T_{\text{eye}} = \frac{1}{e\,f_{\text{clk}}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{eye}}\) | data eye at the receiver | s |
| \(e\) | active edges per clock | 1 |
| \(f_{\text{clk}}\) | parallel bus clock | Hz |

At 1 Gbit/s the eye is \(1/(2\cdot125\,\text{MHz})=4\) ns. At 100 Mbit/s it is
\(1/(1\cdot25\,\text{MHz})=40\) ns in both RGMII and MII.

The timing sum is

$$
T_{\text{req}} = t_{\text{su}} + t_{\text{h}} + t_{\text{pcb}}
+ t_{\text{phy}} + t_{\text{jit}} + t_{\text{duty}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{req}}\) | timing consumed inside the eye | s |
| \(t_{\text{su}}\) | receiver setup time | s |
| \(t_{\text{h}}\) | receiver hold time | s |
| \(t_{\text{pcb}}\) | clock-to-data board skew | s |
| \(t_{\text{phy}}\) | PHY output skew | s |
| \(t_{\text{jit}}\) | clock jitter | s |
| \(t_{\text{duty}}\) | duty-cycle distortion | s |

Substituting the exercise values gives
\(T_{\text{req}}=1.2+0.8+0.35+0.9+0.3+0.4=3.95\) ns.

| Mode | Rate | \(T_{\text{eye}}\) | \(T_{\text{req}}\) | Margin |
|:--|--:|--:|--:|--:|
| RGMII | 1 Gbit/s | 4.00 ns | 3.95 ns | 0.05 ns |
| RGMII | 100 Mbit/s | 40.00 ns | 3.95 ns | 36.05 ns |
| MII | 100 Mbit/s | 40.00 ns | 3.95 ns | 36.05 ns |

No mode violates the raw inequality. The 1 Gbit/s RGMII mode has the least
margin, 0.05 ns, which is only 1.25 percent of its 4 ns eye. Against a
production guard band of 0.1 ns it is short by 0.05 ns, so it should be treated
as a failure even though the strict subtraction is positive. The two
100 Mbit/s modes have 36.05 ns of margin and are not close to the limit.

The largest PHY skew that still closes the 1 Gbit/s link is found by solving
the timing inequality for \(t_{\text{phy}}\):

$$
t_{\text{phy,max}} = T_{\text{eye}}
- \left(t_{\text{su}} + t_{\text{h}} + t_{\text{pcb}}
+ t_{\text{jit}} + t_{\text{duty}}\right).
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{\text{phy,max}}\) | largest tolerable PHY output skew | s |
| \(T_{\text{eye}}\) | data eye | s |
| \(t_{\text{su}},t_{\text{h}}\) | receiver setup and hold | s |
| \(t_{\text{pcb}}\) | board skew | s |
| \(t_{\text{jit}},t_{\text{duty}}\) | jitter and duty distortion | s |

Thus \(t_{\text{phy,max}}=4-(1.2+0.8+0.35+0.3+0.4)=0.95\) ns. The link closes
only for \(t_{\text{phy}}<0.95\) ns, and it has the full 0.1 ns guard band only
for \(t_{\text{phy}}\le0.85\) ns. The 0.9 ns cold-corner skew from Lab 3 is
therefore inside the raw limit by 0.05 ns and outside the guard band.

#### Exercise 2 — Ring sizing and burst overrun

A frame occupies preamble, start frame delimiter, payload including FCS, and
the following inter-frame gap:

$$
T_f(L) = \frac{8\,(L+7+1+12)}{R}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_f\) | frame occupancy on the medium | s |
| \(L\) | frame length including FCS | byte |
| \(R\) | line bit rate | bit/s |
| \(7,1,12\) | preamble, SFD, and IFG bytes | byte |

For \(L=128\) bytes at 100 Mbit/s,
\(T_f=8\,(128+20)/10^8=1184/10^8\ \text{s}=11.84\ \mu\text{s}\).

The ring must hold the worst-case burst, the frames that can complete during
the service interval, and the frame already in flight:

$$
N_{\min} = B + \left\lceil\frac{S}{T_f}\right\rceil + 1.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(N_{\min}\) | minimum descriptor count | descriptor |
| \(B\) | worst-case burst | frame |
| \(S\) | service interval | s |
| \(T_f\) | frame occupancy | s |
| \(1\) | frame currently owned by the DMA | frame |

At 100 Mbit/s, \(S/T_f=30/11.84=2.534\), so the ceiling is 3 and
\(N_{\min}=4+3+1=8\). At 1 Gbit/s the frame time scales down by ten to
1.184 µs; \(S/T_f=25.338\), the ceiling is 26, and
\(N_{\min}=4+26+1=31\), rounded up to the next power of two, 32.

The utilization of a 1 ms cycle by the four-frame burst is

$$
U = \frac{B\,T_f}{T_{\text{cycle}}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(U\) | link utilization | 1 |
| \(B\) | burst size | frame |
| \(T_f\) | frame occupancy | s |
| \(T_{\text{cycle}}\) | application cycle | s |

At 100 Mbit/s, \(U=4\cdot11.84/1000=0.04736\), or 4.736 percent. At 1 Gbit/s,
\(U=4\cdot1.184/1000=0.004736\), or 0.4736 percent.

| Rate | \(T_f\) | \(\lceil S/T_f\rceil\) | \(N_{\min}\) | Chosen \(N\) | \(U\) |
|:--|--:|--:|--:|--:|--:|
| 100 Mbit/s | 11.84 µs | 3 | 8 | 8 | 4.736% |
| 1 Gbit/s | 1.184 µs | 26 | 31 | 32 | 0.4736% |

The 1 Gbit/s ring is much deeper even though the burst is unchanged: faster
frames complete more often during the same 30 µs service interval, so the CPU
must be able to absorb more completions before it next reclaims.

For the overrun question, interpret the five-descriptor ring as a ring of
capacity five with one frame currently owned by the DMA. The number of free
slots at the start of the burst is

$$
F = N - N_{\text{flight}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(F\) | free descriptors at the burst instant | descriptor |
| \(N\) | ring capacity | descriptor |
| \(N_{\text{flight}}\) | frames owned by the DMA | frame |

Thus \(F=5-1=4\). A six-frame burst admits \(\min(6,4)=4\) frames and refuses
\(6-4=2\). `EthMacDma` increments `tx_overruns_` once per refused `produce()`,
so the overrun count is 2 and the state becomes `overrun` on the first refusal.
The state is sticky until `clear_overrun()`; `step()` can reclaim the four
admitted frames, but the two refused frames are lost unless the application
retries them. If the second refused frame is the cyclic watchdog frame, the
controller sees two missing cycles even though the link transmitted four frames.

The payload length does not change this instantaneous admission result. A
descriptor consumes one slot regardless of whether the frame is 64 or 1518
bytes. Length enters only through \(T_f\), which changes how many frames can
complete during \(S\), and therefore changes \(N_{\min}\). Once the ring exists,
admission is a count of descriptors, not a count of bytes.

#### Exercise 3 — Store-and-forward and cut-through latency

The store-and-forward latency is the PHY transmit delay, the MAC decision, the
serialization of preamble, SFD, and frame, and the PHY receive delay:

$$
T_{\text{sf}}(L) = t_{\text{phy,tx}} + t_{\text{mac}}
+ \frac{8\,(L+8)}{R} + t_{\text{phy,rx}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{sf}}\) | store-and-forward latency | s |
| \(t_{\text{phy,tx}}\) | PHY transmit delay | s |
| \(t_{\text{mac}}\) | MAC decision and descriptor fetch | s |
| \(L\) | frame length including FCS | byte |
| \(8\) | preamble and SFD bytes | byte |
| \(R\) | line bit rate | bit/s |
| \(t_{\text{phy,rx}}\) | PHY receive delay | s |

The fixed overhead is \(120+800+150=1070\) ns. At 100 Mbit/s the wire term is
\(80\,(L+8)\) ns; at 1 Gbit/s it is \(8\,(L+8)\) ns. For the four requested
combinations:

| \(L\) | Rate | Wire term | \(T_{\text{sf}}\) | Meets 10 µs? |
|--:|:--|--:|--:|:--|
| 64 B | 100 Mbit/s | 5,760 ns | 6,830 ns | yes |
| 1,518 B | 100 Mbit/s | 122,080 ns | 123,150 ns | no |
| 64 B | 1 Gbit/s | 576 ns | 1,646 ns | yes |
| 1,518 B | 1 Gbit/s | 12,208 ns | 13,278 ns | no |

For example, the 64-byte frame at 100 Mbit/s has
\(8\cdot72/10^8=5.76\) µs of serialization, so
\(T_{\text{sf}}=1070+5760=6830\) ns. The 1518-byte frame at 1 Gbit/s spends
12.208 µs on the wire alone, which already exceeds the 10 µs budget before the
PHY and MAC terms are added.

Cut-through replaces the full frame serialization with the lookahead:

$$
T_{\text{ct}}(A) = t_{\text{phy,tx}} + t_{\text{mac}}
+ \frac{8\,(A+8)}{R} + t_{\text{phy,rx}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{ct}}\) | cut-through latency | s |
| \(A\) | lookahead bytes before forwarding | byte |
| \(t_{\text{phy,tx}}\) | PHY transmit delay | s |
| \(t_{\text{mac}}\) | MAC forwarding decision | s |
| \(R\) | line bit rate | bit/s |
| \(t_{\text{phy,rx}}\) | PHY receive delay | s |

| \(A\) | Rate | Wire head | \(T_{\text{ct}}\) | Meets 10 µs? |
|--:|:--|--:|--:|:--|
| 6 B | 100 Mbit/s | 1,120 ns | 2,190 ns | yes |
| 64 B | 100 Mbit/s | 5,760 ns | 6,830 ns | yes |
| 6 B | 1 Gbit/s | 112 ns | 1,182 ns | yes |
| 64 B | 1 Gbit/s | 576 ns | 1,646 ns | yes |

All four cut-through combinations meet the 10 µs budget. Only the
store-and-forward cases with 1518-byte frames fail it: 123.15 µs at
100 Mbit/s and 13.278 µs at 1 Gbit/s.

Every cut-through case can begin forwarding before the FCS has been checked.
The 6-byte lookahead forwards after the destination and source addresses and
can propagate a runt or a collision fragment. The 64-byte lookahead waits for
the minimum frame size, which eliminates runts but still does not validate the
four-byte FCS; a frame longer than 64 bytes can fail its checksum after the
switch has already forwarded the first 64 bytes. Fragment-free forwarding
therefore changes the runt behavior, not the FCS guarantee. Only
store-and-forward waits for the complete frame and a valid FCS, which is why it
is the safe choice for acyclic traffic and why its latency must be budgeted
explicitly.

#### Exercise 4 — PTP offset, asymmetry, and peer delay

The two measured legs are

$$
d_f = t_2 - t_1, \qquad d_r = t_4 - t_3.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(d_f\) | forward path delay plus offset | s |
| \(d_r\) | reverse path delay minus offset | s |
| \(t_1\) | master transmit timestamp | s |
| \(t_2\) | slave receive timestamp | s |
| \(t_3\) | slave transmit timestamp | s |
| \(t_4\) | master receive timestamp | s |

With the given capture, \(d_f=4{,}000{,}750-4{,}000{,}000=750\) ns and
\(d_r=5{,}001{,}250-5{,}000{,}000=1250\) ns.

For a symmetric path the delay and offset are

$$
d = \frac{d_f+d_r}{2}, \qquad \theta = \frac{d_f-d_r}{2}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(d\) | estimated path delay | s |
| \(\theta\) | slave-minus-master offset | s |
| \(d_f,d_r\) | forward and reverse legs | s |

Thus \(d=(750+1250)/2=1000\) ns and \(\theta=(750-1250)/2=-250\) ns. The
negative sign means the slave clock is 250 ns behind the master. A positive
offset would mean the slave is ahead.

Now let the forward path be shorter than the reverse path by
\(\alpha=d_f-d_r=-60\) ns. The measured offset is biased by half the asymmetry:

$$
\hat{\theta} = \theta + \frac{\alpha}{2},
\qquad
\theta = \hat{\theta} - \frac{\alpha}{2}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\hat{\theta}\) | offset measured from the four timestamps | s |
| \(\theta\) | true offset | s |
| \(\alpha\) | forward-minus-reverse asymmetry | s |

With \(\alpha=-60\) ns, the raw offset is
\(\hat{\theta}=-250+(-60)/2=-280\) ns. Subtracting \(\alpha/2\) gives
\(-280-(-30)=-250\) ns, the true offset. Equivalently, keep the true offset at
\(-250\) ns and set \(d_f=970\) ns and \(d_r=1030\) ns. Then
\(t_2=4{,}000{,}720\) ns and \(t_4=5{,}001{,}280\) ns; the legs are 720 ns and
1280 ns, the path delay is still 1000 ns, and the raw offset is
\((720-1280)/2=-280\) ns. Constant asymmetry biases the offset but not the
average delay.

For the peer-delay exchange, the four timestamps are \(t_1=0\), \(t_2=200\),
\(t_3=300\), and \(t_4=520\) ns. The requester's round trip is \(t_4-t_1=520\)
ns, of which the responder spent \(t_3-t_2=100\) ns turning the message
around. The remaining 420 ns is two one-way link delays:

$$
d_{\text{peer}} = \frac{(t_4-t_1)-(t_3-t_2)}{2}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(d_{\text{peer}}\) | one-way peer link delay | s |
| \(t_1,t_4\) | requester transmit and receive timestamps | s |
| \(t_2,t_3\) | responder receive and transmit timestamps | s |

Therefore \(d_{\text{peer}}=(520-100)/2=210\) ns. The responder's clock offset
cancels because \(t_2\) and \(t_3\) are both in the responder's timescale. In
this capture \(t_2=200\) ns is 10 ns less than the 210 ns link delay, which
means the responder clock is 10 ns behind the requester; the subtraction removes
that offset from the delay estimate.

#### Exercise 5 — PI servo gains and updates

The continuous closed loop has the characteristic polynomial
\(s^2+K_ps+K_i\), so its natural frequency and damping ratio are

$$
\omega_n = \sqrt{K_i},
\qquad
\zeta = \frac{K_p}{2\sqrt{K_i}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\omega_n\) | undamped natural frequency | rad/s |
| \(\zeta\) | damping ratio | 1 |
| \(K_p\) | proportional gain | ppb/ns |
| \(K_i\) | integral gain | ppb/(ns·s) |

With \(K_p=0.5\) ppb/ns and \(K_i=0.125\) ppb/(ns·s),
\(\omega_n=\sqrt{0.125}=0.3536\) rad/s and
\(\zeta=0.5/(2\sqrt{0.125})=0.7071\). The loop is underdamped but close to
critical, with a \(4/(\zeta\omega_n)=16\) s settling estimate.

With proportional control only, the equilibrium phase error is

$$
e_\infty = \frac{\beta}{K_p},
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(e_\infty\) | steady-state phase error | ns |
| \(\beta\) | oscillator frequency error | ppb |
| \(K_p\) | proportional gain | ppb/ns |

so \(e_\infty=1000/0.5=2000\) ns. The proportional term alone needs a 2000 ns
error to produce the 1000 ppb correction. With the integral term the
equilibrium error is zero and the integral holds the whole correction:

$$
I_\infty = \frac{\beta}{K_i} = \frac{1000}{0.125} = 8000\ \text{ns·s}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(I_\infty\) | steady-state integral state | ns·s |
| \(\beta\) | oscillator frequency error | ppb |
| \(K_i\) | integral gain | ppb/(ns·s) |

At \(e=0\), \(u=K_iI_\infty=0.125\cdot8000=1000\) ppb, exactly the oscillator
error.

The discrete update integrates first and then applies the gains:

$$
I_{k+1} = I_k + e_k\,\Delta t,
\qquad
u_k = K_p e_k + K_i I_{k+1},
\qquad
e_{k+1} = e_k + (\beta-u_k)\,\Delta t.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(I_k\) | integral state at step \(k\) | ns·s |
| \(e_k\) | phase error at step \(k\) | ns |
| \(u_k\) | frequency correction at step \(k\) | ppb |
| \(\Delta t\) | update interval | s |
| \(\beta\) | oscillator frequency error | ppb |
| \(K_p,K_i\) | servo gains | ppb/ns, ppb/(ns·s) |

Starting from \(e_0=2000\) ns and \(I_0=0\) with \(\Delta t=1\) s:

| Step \(k\) | \(e_k\) | \(I_{k+1}\) | \(u_k\) | \(e_{k+1}\) |
|--:|--:|--:|--:|--:|
| 0 | 2000.000 ns | 2000.000 ns·s | 1250.000 ppb | 1750.000 ns |
| 1 | 1750.000 ns | 3750.000 ns·s | 1343.750 ppb | 1406.250 ns |
| 2 | 1406.250 ns | 5156.250 ns·s | 1347.656 ppb | 1058.594 ns |

The first update is \(I_1=0+2000=2000\) ns·s and
\(u_0=0.5\cdot2000+0.125\cdot2000=1250\) ppb. The correction exceeds the 1000
ppb oscillator error, so the phase error starts to fall. The second update
accumulates \(I_2=2000+1750=3750\) ns·s and produces
\(u_1=0.5\cdot1750+0.125\cdot3750=1343.75\) ppb; the third produces
\(u_2=1347.656\) ppb. In the Q16.16 implementation the fractional products
truncate toward zero, so the same three outputs are 1250, 1343, and 1347 ppb.

Continuing the exact iteration drives the error toward zero. At 60 one-second
updates the exact state is approximately \(e=2.1\times10^{-6}\) ns,
\(I=8000\) ns·s, and \(u=1000\) ppb. The Q16.16 implementation reaches \(e=0\)
with \(I=8005\) ns·s; the 5 ns·s excess is the truncation deadband, and the
output remains 1000 ppb because \(0.125\cdot8005\) truncates to 1000. In both
cases the integral has taken over the steady-state correction and the phase
error is below the 5 ns target.

The anti-windup rule matters when the error is large. Suppose \(e=10^6\) ns.
The proportional term alone would demand \(0.5\cdot10^6=500{,}000\) ppb, so the
output clamps at 200,000 ppb. The accumulator update has \(\Delta>0\), the
output is saturated high, and the implementation freezes the integral instead
of adding the positive error. When the phase error reverses, the loop responds
immediately with the proportional term and does not have to unwind seconds of
accumulated error. In this exercise the largest output is 1347.656 ppb, far
below the clamp, so the integrator never freezes; the rule is exercised only by
the cold-start or cable-swap transient.

### Chapter 29 — EtherCAT, Internals

#### Exercise 1 — Frame and traversal budget

The Ethernet frame is the Ethernet header, the EtherCAT frame header, the
datagram, and the FCS:

$$
L_{\text{eth}} = 14 + 2 + (10 + 64 + 2) + 4 = 96\ \text{bytes}.
$$

The wire also carries the preamble and inter-frame gap, so the length used for
serialization is

$$
L = L_{\text{eth}} + 20 = 116\ \text{bytes}.
$$

The byte time and the wire time at \(R = 100\ \text{Mbit/s}\) are

$$
t_{\text{byte}} = \frac{8}{100 \times 10^6} = 80\ \text{ns},
\qquad
t_{\text{wire}} = 116 \times 80\ \text{ns} = 9280\ \text{ns} = 9.28\ \mu s.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L_{\text{eth}}\) | Ethernet frame length without preamble and gap | byte |
| \(L\) | wire length including preamble and gap | byte |
| \(R\) | link rate | bit/s |
| \(t_{\text{byte}}\) | time to serialize one byte | ns |
| \(t_{\text{wire}}\) | time to serialize the whole frame | µs |

The on-the-fly traversal adds one forwarding delay per slave and the master
budget:

$$
T_{\text{fly}} = 9.28 + 4(1.0) + 3.0 = 16.28\ \mu s.
$$

The margin in a \(250\ \mu s\) cycle with \(20\ \mu s\) of jitter is

$$
M = 250 - 20 - 16.28 = 213.72\ \mu s.
$$

For store-and-forward, each slave first receives the 96-byte Ethernet frame:

$$
t_{\text{frame}} = 96 \times 80\ \text{ns} = 7680\ \text{ns} = 7.68\ \mu s,
$$

$$
T_{\text{store}} = 9.28 + 4(7.68) + 3.0 = 43.0\ \mu s.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{fly}}\) | on-the-fly traversal time | µs |
| \(T_{\text{store}}\) | store-and-forward traversal time | µs |
| \(t_{\text{frame}}\) | serialization time of the 96-byte frame | µs |
| \(M\) | cycle margin after jitter | µs |

A broadcast read is served by all four slaves with weight one, so the expected
working counter is \(4 \times 1 = 4\). A logical read-write served by two slaves
has weight three, so the expected counter is \(2 \times 3 = 6\).

The term \(N_{\text{slave}}t_f\) grows with the number of slaves; the term
\(t_{\text{wire}}\) grows with frame size. The store-and-forward form replaces
\(t_f\) with \(t_{\text{frame}}\), which is why its penalty scales with both the
line length and the frame length.

#### Exercise 2 — FMMU intersection and overlap repair

Entry 0 covers \([0x1000, 0x1010)\) and entry 1 covers
\([0x1008, 0x1018)\). Their intersection is nonempty:

$$
\max(0x1000, 0x1008) = 0x1008
< \min(0x1010, 0x1018) = 0x1010,
$$

so the two entries overlap for \(0x1010 - 0x1008 = 8\) bytes. The configuration
is rejected with `fmmu_overlap`; one logical address cannot map to two physical
addresses.

Moving entry 1 to logical \(0x1010\) gives \([0x1010, 0x1020)\). The windows now
touch at the half-open boundary:

$$
\max(0x1000, 0x1010) = 0x1010 = \min(0x1010, 0x1020),
$$

so there is no overlap. A boundary touch is legal because the end address is
exclusive.

The datagram covers \([0x0FFC, 0x0FFC + 0x18) = [0x0FFC, 0x1014)\). For entry
0:

$$
b_0 = \max(0x0FFC, 0x1000) = 0x1000,
\qquad
e_0 = \min(0x1014, 0x1010) = 0x1010,
$$

$$
n_0 = 0x1010 - 0x1000 = 16,\quad
o_0 = 0x1000 - 0x0FFC = 4,\quad
p_0 = 0x0100 + (0x1000 - 0x1000) = 0x0100.
$$

For entry 1:

$$
b_1 = \max(0x0FFC, 0x1010) = 0x1010,
\qquad
e_1 = \min(0x1014, 0x1020) = 0x1014,
$$

$$
n_1 = 0x1014 - 0x1010 = 4,\quad
o_1 = 0x1010 - 0x0FFC = 20,\quad
p_1 = 0x0200 + (0x1010 - 0x1010) = 0x0200.
$$

| Symbol | Meaning | Byte address or byte |
|:--|:--|:--|
| \(A\) | datagram logical start | byte address |
| \(D\) | datagram length | byte |
| \(b, e\) | intersection begin and end | byte address |
| \(n\) | intersecting byte count | byte |
| \(o\) | offset in the datagram payload | byte |
| \(p\) | offset in the physical window | byte |

Entry 0 is read direction and serves the read with 16 bytes. Entry 1 is write
direction, so it refuses the read and does not contribute. If the entries are on
two different slaves, only entry 0's slave serves, and the expected working
counter is \(1 \times 1 = 1\). If both entries were on one slave, the counter
would still be one, because a slave contributes once per datagram.

The general overlap test is

$$
\max(L_i, L_j) < \min(L_i + N_i, L_j + N_j).
$$

The check is on logical windows because logical addresses are what the master
routes. Two entries may alias the same physical bytes without ambiguity: both
would read the same process value. Two overlapping logical windows, by contrast,
give one logical address two physical destinations, and the slave has no defined
priority. Physical overlap is therefore permitted; logical overlap is not.

#### Exercise 3 — Working-counter forensics

The write is served by slaves 1 and 2 with weight two:

$$
W_{\text{write}} = 2 \times 2 = 4.
$$

The read is served by slaves 3, 4, 5, and 6 with weight one:

$$
W_{\text{read}} = 4 \times 1 = 4.
$$

The observed write counter is 2, so only one of the two expected slaves served
it. The observed read counter is 4, so all four expected slaves served the read.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(S_{\text{write}}\) | slaves expected to serve the write | dimensionless |
| \(S_{\text{read}}\) | slaves expected to serve the read | dimensionless |
| \(w_{\text{write}}\) | write weight, 2 | dimensionless |
| \(w_{\text{read}}\) | read weight, 1 | dimensionless |
| \(W_{\text{write}}\) | expected write counter | count |
| \(W_{\text{read}}\) | expected read counter | count |

For the silent slave, check in this order: the FMMU entry exists and is enabled;
its logical window intersects the datagram; its direction permits a write; the
associated sync manager is active; the sync manager covers the physical window
and points in the output direction; the slave state allows outputs. The first
refusal explains the missing weight of two. A disabled entry and a direction
mismatch are the most common causes because both leave every other diagnostic
green.

After the write counter is repaired to 4, the actuator can still move at the
wrong station if the physical start is shifted. The counter proves that both
slaves served; it does not prove where the bytes landed. The check that catches
this is a read-back of the FMMU entry and a field-by-field comparison with the
engineering description, returning `fmmu_mismatch`.

A read-only input slave increments the counter by one because it served the read
by placing its input bytes into the frame. The counter measures participation,
not authorship: whether the slave wrote, read, or did both is encoded in the
weight, and a read is weight one regardless of how many bytes the slave supplied.

#### Exercise 4 — Distributed-clock correction

The residual subtracts the propagation delay from the raw timestamp difference:

$$
\Delta = (10{,}001{,}200 - 10{,}000{,}000) - 400
       = 1200 - 400 = 800\ \text{ns}.
$$

The fractional frequency error over a \(1\ \text{ms}\) cycle is

$$
\varepsilon = \frac{\Delta \times 10^6}{T_{\text{cycle}}}
            = \frac{800 \times 10^6}{1{,}000{,}000}
            = 800\ \text{ppm},
$$

so the correction is \(c = -\varepsilon = -800\ \text{ppm}\). The local
oscillator runs fast and must be slowed.

Without correction, the phase error after one second is

$$
\Delta_{1s} = 800 \times 10^{-6} \times 1\ \text{s}
            = 800\ \mu s.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{\text{ref}}\) | reference time | ns |
| \(t_{\text{local}}\) | local timestamp | ns |
| \(t_{\text{prop}}\) | propagation delay | ns |
| \(\Delta\) | residual phase error | ns |
| \(T_{\text{cycle}}\) | cycle duration | ns |
| \(\varepsilon\) | fractional frequency error | ppm |
| \(c\) | frequency correction | ppm |
| \(\Delta_{1s}\) | phase error accumulated in one second | µs |

At a local timestamp of \(10{,}001{,}600\ \text{ns}\), the residual is
\(1600 - 400 = 1200\ \text{ns}\), the error is \(1200\ \text{ppm}\), and the
magnitude exceeds the \(1000\ \text{ppm}\) bound. The implementation returns
`dc_drift` and applies no correction.

SYNC0 marks the start of the process-data cycle and SYNC1 a configured phase
inside it. Both are generated from the corrected local clock, so the interval
between them stays fixed while the raw oscillator drifts. Propagation is
subtracted because the local timestamp already includes the time the frame spent
travelling from the reference. Adding it would overcorrect, and a stable sign
error drives the loop to twice the true delay.

#### Exercise 5 — CoE access plan

The object sizes determine the access mode. `0x1000` is 4 bytes, `0x6060` is 1
byte, and `0x607A` is 4 bytes, so each fits the expedited limit of four bytes.
`0x1C12` has one byte at subindex 0 and four 2-byte subindices:

$$
D_{1C12} = 1 + 4 \times 2 = 9\ \text{bytes}.
$$

Nine bytes exceed the expedited limit, so the object requires complete access.

| Object | Size | Access | Mode |
|:--|--:|:--|:--|
| `0x1000` sub 0 | 4 | read-only | expedited |
| `0x6060` sub 0 | 1 | read-write | expedited |
| `0x607A` sub 0 | 4 | read-write | expedited |
| `0x1C12` sub 0–4 | 9 | read-write | complete |

With a 64-byte mailbox and a 12-byte header, the complete read needs

$$
m = \left\lceil \frac{12 + 9}{64} \right\rceil
  = \left\lceil \frac{21}{64} \right\rceil = 1
$$

transaction. A 128-byte firmware object needs

$$
m = \left\lceil \frac{12 + 128}{64} \right\rceil
  = \left\lceil \frac{140}{64} \right\rceil = 3
$$

transactions.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(D\) | object data size | byte |
| \(H\) | mailbox and SDO header size | byte |
| \(B\) | mailbox size | byte |
| \(m\) | number of mailbox transactions | dimensionless |

A read of `0x1000` succeeds and returns 4 bytes. A write to `0x1000` returns
`coe_access`, because the object is read-only. A read of `0x1C13` returns
`coe_index`, because no object with that index exists.

A complete write of `0x1C12` sends subindex 0 first, then subindex 1 through 4,
each value little-endian, for \(1 + 2 + 2 + 2 + 2 = 9\) bytes in that order.

The CoE read of `0x6060` travels through the mailbox and the object dictionary.
The cyclic output mapping is a separate path: the master writes a logical
address, and the FMMU translates it to a physical address. A successful mailbox
read therefore says nothing about the FMMU entry, its direction, or its physical
start. The map must be read back and compared with the engineering description.

### Chapter 30 — PROFINET RT, IRT

#### Exercise 1 — Twelve-drive green-phase budget

The packer is sequential: it fills the open frame until the next device would
violate a capacity, then closes that frame permanently. Each device carries
\(L_{\mathrm{io}} = 24\) bytes and \(S = 2\) submodules. The IO capacity binds
first: ten devices need \(10 \times 24 = 240\) bytes, while eleven would need
\(11 \times 24 = 264 > 256\). The first frame therefore holds ten devices and
the second holds two.

| Frame | Devices | \(L_{\mathrm{io}}\) | \(S\) | \(L_{\mathrm{pdu}}\) | \(L_{\mathrm{l2}}\) | \(L_{\mathrm{slot}}\) |
|:--|--:|--:|--:|--:|--:|--:|
| 1 | 10 | 240 | 20 | 288 | 308 | 328 |
| 2 | 2 | 48 | 4 | 64 | 84 | 104 |

The lengths follow the chapter's equations:

$$
L_{\mathrm{pdu}} = 8 + L_{\mathrm{io}} + 2S,
\qquad
L_{\mathrm{l2}} = \max(64,\;20 + L_{\mathrm{pdu}}),
$$

$$
L_{\mathrm{slot}} = 8 + L_{\mathrm{l2}} + 12.
$$

For frame 1, \(L_{\mathrm{pdu}} = 8 + 240 + 40 = 288\),
\(L_{\mathrm{l2}} = 20 + 288 = 308\), and
\(L_{\mathrm{slot}} = 8 + 308 + 12 = 328\). For frame 2,
\(L_{\mathrm{pdu}} = 8 + 48 + 8 = 64\), \(L_{\mathrm{l2}} = 84\), and
\(L_{\mathrm{slot}} = 104\).

At 100 Mbit/s the octet time is

$$
t_{\mathrm{oct}} = \frac{8000}{100} = 80\ \mathrm{ns}.
$$

The slot times are \(328 \times 80 = 26{,}240\) ns and
\(104 \times 80 = 8{,}320\) ns. The required red phase is their sum:

$$
R_{\mathrm{red}} = 26{,}240 + 8{,}320 = 34{,}560\ \mathrm{ns}.
$$

With \(C = 1{,}000{,}000\) ns and \(Y = 20{,}000\) ns, the green window is

$$
G = C - R_{\mathrm{red}} - Y
  = 1{,}000{,}000 - 34{,}560 - 20{,}000
  = 945{,}440\ \mathrm{ns}.
$$

The number of 6,720 ns frames admitted by that window is

$$
N_g = \left\lfloor \frac{945{,}440}{6{,}720} \right\rfloor
    = \lfloor 140.69\ldots \rfloor = 140.
$$

The 140 frames occupy \(140 \times 6{,}720 = 940{,}800\) ns, leaving 4,640 ns
unused. A 141st frame would need 947,520 ns and would not fit.

The minimum cycle with a nonempty red phase and the guard is
\(34{,}560 + 20{,}000 = 54{,}560\) ns. At 1 Gbit/s the octet time is
\(8000/1000 = 8\) ns, so the same 432 slot octets cost
\(432 \times 8 = 3{,}456\) ns. The guard remains 20,000 ns, so the minimum
cycle becomes \(3{,}456 + 20{,}000 = 23{,}456\) ns. The red phase shrinks by
a factor of ten, but the guard does not.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L_{\mathrm{io}}\) | IO bytes in a frame | byte |
| \(S\) | submodules in a frame | dimensionless |
| \(L_{\mathrm{pdu}}\) | PROFINET PDU length | byte |
| \(L_{\mathrm{l2}}\) | L2 length after padding | byte |
| \(L_{\mathrm{slot}}\) | slot length including preamble and IFG | byte |
| \(t_{\mathrm{oct}}\) | time to serialize one octet | ns |
| \(R_{\mathrm{red}}\) | red-phase duration | ns |
| \(C\) | cycle time | ns |
| \(Y\) | yellow guard | ns |
| \(G\) | green window | ns |
| \(N_g\) | green frames admitted | frame |

#### Exercise 2 — Decode a captured RT PDU

The capture is 44 bytes: four bytes of EtherType and Frame ID, 32 IO bytes,
two IOPS bytes, two IOCS bytes, two counter bytes, and two status bytes. The
EtherType is `0x8892`, so the frame is PROFINET. The Frame ID is `0x8001`,
which lies in `0x8000`–`0xBFFF`; the frame is RT_CLASS_1, not IRT.

| Field | Bytes | Value | Meaning |
|:--|--:|:--|:--|
| EtherType | 2 | `0x8892` | PROFINET IO |
| Frame ID | 2 | `0x8001` | RT_CLASS_1 cyclic frame |
| IO data | 32 | `00`–`1F` | process image |
| IOPS | 2 | `80 80` | both providers good |
| IOCS | 2 | `80 80` | both consumers good |
| cycle counter | 2 | `0x1234` | 4,660 decimal |
| DataStatus | 1 | `0xC0` | valid, provider RUN |
| TransferStatus | 1 | `0x00` | no transfer problem |

The PDU, L2, and slot lengths are

$$
L_{\mathrm{pdu}} = 8 + 32 + 2 \times 2 = 44,
$$

$$
L_{\mathrm{l2}} = \max(64,\;20 + 44) = 64,
\qquad
L_{\mathrm{slot}} = 8 + 64 + 12 = 84.
$$

At 100 Mbit/s, \(t_{\mathrm{oct}} = 80\) ns, so the wire time including the
preamble and SFD but excluding the inter-frame gap is
\((8 + 64) \times 80 = 5{,}760\) ns. The slot time including the 12-byte gap is
\(84 \times 80 = 6{,}720\) ns.

DataStatus `0xC0` is `1100 0000` in binary. Bit 7 is DataValid, bit 6 is
ProviderState, and both are one; bit 5, the StationProblemIndicator, is zero;
bits 4–2 are zero; bit 1, Redundancy, is zero, so this is not a redundant
copy; bit 0, State, is also zero. Because Redundancy is clear, the State bit
has no paired primary and the frame is a simplex frame; it does not mean the
process data is a stale backup. IOPS `0x80` has bit 7 set, so the provider
status is good for both submodules. IOCS `0x80` has bit 7 set, so the consumer
status is good for both. Because the declared submodule count is two, both
submodules are usable in both directions.

The Application Relation declares 28 IO bytes and two submodules, so its PDU
length is

$$
L_{\mathrm{AR}} = 8 + 28 + 2 \times 2 = 40\ \mathrm{bytes}.
$$

The captured PDU is 44 bytes, and `decode` compares the input size with the
layout's exact size. It returns `bad_length`. This is the correct answer, not a
failure to be patched by guessing: the wire carries no IO length and no
submodule count, so a frame that is four bytes longer belongs to a different
layout. Accepting it and interpreting the last four bytes as status would mix
two configurations and silently corrupt the process image.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L_{\mathrm{capture}}\) | captured PDU length | byte |
| \(L_{\mathrm{AR}}\) | PDU length declared by the AR | byte |
| \(L_{\mathrm{pdu}}\) | decoded PDU length | byte |
| \(L_{\mathrm{l2}}\) | padded L2 length | byte |
| \(L_{\mathrm{slot}}\) | slot length | byte |
| \(t_{\mathrm{oct}}\) | octet time at 100 Mbit/s | ns |

#### Exercise 3 — Packing order and the AR contract

The sequential packer never reopens a closed frame. It processes the devices in
the order 200, 150, 106, 56. The first device opens frame 0. The second does
not fit beside it, \(200 + 150 = 350 > 256\), so frame 0 closes with 200 bytes
and frame 1 opens with 150. The third fits exactly, \(150 + 106 = 256\), so it
joins frame 1. The fourth does not fit in the full frame 1, so frame 2 opens
with 56 bytes. The result is three frames:

| Frame | Devices (IO bytes) | \(L_{\mathrm{io}}\) | \(S\) | \(L_{\mathrm{pdu}}\) | \(L_{\mathrm{l2}}\) | \(L_{\mathrm{slot}}\) | \(t_{\mathrm{slot}}\) |
|:--|:--|--:|--:|--:|--:|--:|--:|
| 0 | 200 | 200 | 1 | 210 | 230 | 250 | 20,000 ns |
| 1 | 150, 106 | 256 | 2 | 268 | 288 | 308 | 24,640 ns |
| 2 | 56 | 56 | 1 | 66 | 86 | 106 | 8,480 ns |

The arithmetic is the same as in Exercise 1. For frame 1,
\(L_{\mathrm{pdu}} = 8 + 256 + 4 = 268\),
\(L_{\mathrm{l2}} = 20 + 268 = 288\),
\(L_{\mathrm{slot}} = 8 + 288 + 12 = 308\), and
\(308 \times 80 = 24{,}640\) ns. The total is
\(20{,}000 + 24{,}640 + 8{,}480 = 53{,}120\) ns.

Reordering to 200, 56, 150, 106 packs two frames:

| Frame | Devices (IO bytes) | \(L_{\mathrm{io}}\) | \(S\) | \(L_{\mathrm{pdu}}\) | \(L_{\mathrm{l2}}\) | \(L_{\mathrm{slot}}\) | \(t_{\mathrm{slot}}\) |
|:--|:--|--:|--:|--:|--:|--:|--:|
| 0 | 200, 56 | 256 | 2 | 268 | 288 | 308 | 24,640 ns |
| 1 | 150, 106 | 256 | 2 | 268 | 288 | 308 | 24,640 ns |

The total falls to \(2 \times 24{,}640 = 49{,}280\) ns, a saving of
\(53{,}120 - 49{,}280 = 3{,}840\) ns, or 7.2% of the original schedule.

The controller may not apply that reordering silently after the AR is
established. The AR fixes each device's frame and its byte offset inside that
frame. Device 1 expects its 150 bytes at the offset assigned when the
connection was created; moving it into another frame changes that offset, so it
would read the 200-byte device's data as its own. The packing order is part of
the connection contract. A reordering requires renegotiating the AR and
reconfiguring the offsets, which stops the application; it is not a local
optimization.

A `frame_of` accessor can recompute the frame index by replaying the same
sequential walk. It stores no second table:

```cpp
[[nodiscard]] constexpr Expected<u16, ProfinetError> frame_of(
    usize index) const noexcept {
  if (index >= count_) {
    return unexpected(ProfinetError::bad_length);
  }
  u32 frame = 0u;
  u32 io = 0u;
  u32 submodules = 0u;
  u32 devices_in_frame = 0u;
  for (usize i = 0u; i <= index; ++i) {
    const u32 next_io = io + static_cast<u32>(devices_[i].io_length);
    const u32 next_submodules =
        submodules + static_cast<u32>(devices_[i].submodule_count);
    if (devices_in_frame > 0u &&
        (next_io > kProfinetMaxIoBytes ||
         next_submodules > kProfinetMaxSubmodules)) {
      ++frame;
      io = static_cast<u32>(devices_[i].io_length);
      submodules = static_cast<u32>(devices_[i].submodule_count);
      devices_in_frame = 1u;
    } else {
      io = next_io;
      submodules = next_submodules;
      ++devices_in_frame;
    }
  }
  return static_cast<u16>(frame);
}
```

The first device is in frame 0 and the last device is in frame 2:

```cpp
CHECK(packing.frame_of(0u).has_value());
CHECK(packing.frame_of(0u).value() == 0u);
CHECK(packing.frame_of(3u).has_value());
CHECK(packing.frame_of(3u).value() == 2u);
CHECK(!packing.frame_of(4u).has_value());
```

The lower bound on the frame count is set by both capacities:

$$
F_{\min} = \max\left(
  \left\lceil \frac{\sum_i L_{\mathrm{io},i}}{256} \right\rceil,
  \left\lceil \frac{\sum_i S_i}{32} \right\rceil
\right)
= \max\left(\left\lceil \frac{512}{256} \right\rceil,
           \left\lceil \frac{4}{32} \right\rceil\right)
= 2.
$$

Sequential packing is not guaranteed to reach that bound. It commits to a frame
when the frame closes and never reconsiders it. Here the 56-byte device would
fit in frame 0's remaining 56 bytes, but frame 0 was closed when the 150-byte
device arrived; the packer cannot move the 56-byte device back. The lower bound
is a property of the capacities, while the sequential result is a property of
the order and the no-reopen rule. A true first-fit bin-packing algorithm, which
checks earlier frames before opening a new one, would place the 56-byte device
in frame 0 and reach two frames in the original order, but it would also change
the offsets that the AR has already published.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L_{\mathrm{io},i}\) | IO bytes of device \(i\) | byte |
| \(S_i\) | submodules of device \(i\) | dimensionless |
| \(F_{\min}\) | capacity lower bound on frame count | frame |
| \(f(i)\) | frame index of device \(i\) | frame |
| \(t_{\mathrm{slot}}\) | slot time of a frame | ns |

#### Exercise 4 — The MRP/IRT mismatch

The failover time is the test interval plus the ring traversal plus the
reconfiguration:

$$
T_{\mathrm{fail}} = T_{\mathrm{test}} + N t_{\mathrm{node}}
+ T_{\mathrm{recfg}}.
$$

Substituting \(T_{\mathrm{test}} = 100{,}000\) µs, \(N = 40\),
\(t_{\mathrm{node}} = 5\) µs, and \(T_{\mathrm{recfg}} = 10{,}000\) µs:

$$
T_{\mathrm{fail}} = 100{,}000 + 40 \times 5 + 10{,}000
= 100{,}000 + 200 + 10{,}000
= 110{,}200\ \mu\mathrm{s}.
$$

The margin against the 200,000 µs MRP budget is

$$
M = 200{,}000 - 110{,}200 = 89{,}800\ \mu\mathrm{s}.
$$

In IRT cycles of \(C_{\mathrm{irt}} = 1{,}000\) µs, the failover is

$$
\frac{T_{\mathrm{fail}}}{C_{\mathrm{irt}}}
= \frac{110{,}200}{1{,}000} = 110.2\ \text{cycles}.
$$

At the minimum legal test interval of \(T_{\mathrm{test}} = 10{,}000\) µs,

$$
T_{\mathrm{fail,min}} = 10{,}000 + 200 + 10{,}000 = 20{,}200\ \mu\mathrm{s}
= 20.2\ \text{cycles}.
$$

No legal MRP configuration can protect a 1 ms IRT cycle. The floor is the test
interval plus the reconfiguration, \(10{,}000 + 10{,}000 = 20{,}000\) µs, or
twenty cycles, before any node delay is counted. Tightening the test interval
below its legal minimum does not change the mechanism; it only violates the
protocol.

The sequence after the cable fault is:

1. The cable breaks; test frames stop returning to the manager.
2. The manager waits for the test interval, up to 100,000 µs, before declaring
   the ring open.
3. The manager unblocks the blocked port and the switches reconfigure for
   10,000 µs. Traffic now reaches the far side by the surviving direction.
4. During the whole 110,200 µs, the controller's PTCP sync updates do not
   arrive. The drives free-run on their local clocks, and their IRT watchdog
   expires after a few missed cycles.
5. The controller aborts the RT_CLASS_3 Application Relation. It re-establishes
   the connection as RT, which has no red phase and no isochronous guarantee.
   The MRP manager reports a successful recovery at 110,200 µs, inside its
   200 ms budget, while the motion application has already lost the cycle.

The configuration gate must compare the recovery mechanism's actual data-path
recovery with the deadline of the traffic class. For MRP that is
`failover_us()`; for MRPD it is zero, because the duplicate frame is already in
flight. It must not compare either number with the generic 200,000 µs MRP
budget.

```cpp
[[nodiscard]] constexpr Expected<void, ProfinetError> admit_redundancy(
    const MrpClient& ring, u32 cycle_us, bool planned_duplication) noexcept {
  if (cycle_us == 0u || !ring.config_valid()) {
    return unexpected(ProfinetError::bad_cycle);
  }
  const u32 recovery_us = planned_duplication ? 0u : ring.failover_us();
  if (recovery_us > cycle_us) {
    return unexpected(ProfinetError::mrp_timeout);
  }
  return {};
}
```

A zero cycle or an invalid ring is a configuration error before the recovery
comparison. For the ring in this exercise, `ring.failover_us()` is 110,200 and
`admit_redundancy(ring, 1'000u, false)` returns `mrp_timeout`. The same call
with `planned_duplication = true` returns success, because MRPD removes the
reconfiguration from the data path even though MRP supervision continues in the
background. The gate belongs to AR admission, before the first cyclic frame is
scheduled.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\mathrm{test}}\) | MRP test interval | µs |
| \(N\) | ring nodes | dimensionless |
| \(t_{\mathrm{node}}\) | per-node traversal delay | µs |
| \(T_{\mathrm{recfg}}\) | switch reconfiguration time | µs |
| \(T_{\mathrm{fail}}\) | worst-case MRP failover | µs |
| \(M\) | margin against the MRP budget | µs |
| \(C_{\mathrm{irt}}\) | IRT cycle | µs |

#### Exercise 5 — DCP Identify-All burst

A 30-byte DCP frame is the ten-byte DCP header, a sixteen-byte name block for
the 12-byte name, and the four-byte End block:
\(10 + 16 + 4 = 30\). The L2 length is

$$
L_{\mathrm{l2}} = \max(64,\;20 + 30) = 64\ \mathrm{bytes},
$$

so the 30-byte frame is padded to the Ethernet minimum. The slot length is
\(8 + 64 + 12 = 84\) octets, and the slot time at 100 Mbit/s is

$$
t_{\mathrm{slot}} = 84 \times 80 = 6{,}720\ \mathrm{ns}.
$$

The burst of forty responses takes

$$
T_{\mathrm{burst}} = 40 \times 6{,}720 = 268{,}800\ \mathrm{ns}.
$$

The green window is \(G = 1{,}000{,}000 - 500{,}000 - 20{,}000 = 480{,}000\)
ns. The burst fits with margin

$$
M = 480{,}000 - 268{,}800 = 211{,}200\ \mathrm{ns}.
$$

The burst uses \(268{,}800 / 480{,}000 = 56\%\) of the green window and
26.9% of the whole cycle.

With a 240-byte name, the name block is \(4 + 240 = 244\) bytes and the DCP
frame is

$$
L_{\mathrm{frame}} = 10 + 244 + 4 = 258\ \mathrm{bytes}.
$$

The L2 length becomes \(20 + 258 = 278\) bytes, above the 64-byte floor. The
slot length is \(8 + 278 + 12 = 298\) octets, and the slot time is

$$
t_{\mathrm{slot,long}} = 298 \times 80 = 23{,}840\ \mathrm{ns}.
$$

The forty-response burst is

$$
T_{\mathrm{burst,long}} = 40 \times 23{,}840 = 953{,}600\ \mathrm{ns}.
$$

It does not fit the 480,000 ns green window. The deficit is
\(480{,}000 - 953{,}600 = -473{,}600\) ns, so the burst exceeds the window by
473.6 µs, or 98.7%. It would need at least
\(\lceil 953{,}600 / 480{,}000 \rceil = 2\) green windows, spread over two
cycles, even before any other green traffic is considered.

The design rule is that DCP is best-effort discovery traffic and must stay in
the green or open phase, never in the red phase. The red phase is provisioned
for RT_CLASS_3 frames and has no spare capacity; a DCP frame injected there
either displaces an IRT frame or misses its own slot. Discovery must be
rate-limited and staggered so that an Identify-All burst cannot exhaust the
green window in one cycle. If the worst-case response burst, including the
maximum 240-byte name, does not fit the green window, the tool must spread the
responses over several cycles or use a directed Identify for a single name
instead of Identify-All. A commissioning tool that assumes 30-byte responses
will work on short names and fail exactly when a station uses the full name
budget.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L_{\mathrm{frame}}\) | DCP frame length | byte |
| \(L_{\mathrm{name}}\) | station-name payload | byte |
| \(L_{\mathrm{block}}\) | name block length including its header | byte |
| \(L_{\mathrm{l2}}\) | padded L2 length | byte |
| \(L_{\mathrm{slot}}\) | slot length | byte |
| \(t_{\mathrm{slot}}\) | slot time at 100 Mbit/s | ns |
| \(N\) | responding devices | dimensionless |
| \(T_{\mathrm{burst}}\) | burst duration | ns |
| \(G\) | green window | ns |
| \(M\) | green-window margin | ns |

### Chapter 31 — EtherNet/IP, CIP Sync

#### Exercise 1 — Encapsulation header with a body

The encapsulation datagram is the 24-byte header followed by the body, so the
length identity is

$$
L_{\text{wire}} = H + L_{\text{body}}, \qquad H = 24.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L_{\text{wire}}\) | complete datagram length | byte |
| \(H\) | encapsulation header length, 24 | byte |
| \(L_{\text{body}}\) | body length stored in the header | byte |

For the SendRRData request, \(L_{\text{body}} = 8\), so
\(L_{\text{wire}} = 24 + 8 = 32\) bytes. The command is 0x006F, the session
handle is 0x0000_00A5, the status is zero, the sender context is
`01 02 03 04 05 06 07 08`, and the options word is zero. Every multi-byte field
is little-endian. The 32 bytes are:

| Offset | Bytes | Field | Value |
|--:|:--|:--|:--|
| 0–1 | `6F 00` | Command | 0x006F SendRRData |
| 2–3 | `08 00` | Length | 8 body bytes |
| 4–7 | `A5 00 00 00` | Session handle | 0x0000_00A5 |
| 8–11 | `00 00 00 00` | Status | success |
| 12–19 | `01 02 03 04 05 06 07 08` | Sender context | opaque, echoed |
| 20–23 | `00 00 00 00` | Options | zero |
| 24–31 | `0E 03 20 04 24 64 30 03` | CIP body | GetAttributeSingle, path size 3 words, class 0x04, instance 0x64, attribute 0x03 |

The body is a valid CIP request: service 0x0E, path size 0x03 (three 16-bit
words), and the six path bytes `20 04 24 64 30 03`. A decoder that receives a
30-byte span with a length field of 8 computes \(24 + 8 = 32\) and returns
`bad_length`, because the span is two bytes short. A decoder that compares the
length field with the whole span would instead demand a 24-byte datagram and
reject the valid one.

For RegisterSession, the body is four bytes: protocol version 1 (`01 00`) and
options zero (`00 00`). The command is 0x0065, the length is 4, the handle and
status are zero, and the sender context is the same eight bytes. The datagram is
28 bytes:

| Offset | Bytes | Field | Value |
|--:|:--|:--|:--|
| 0–1 | `65 00` | Command | 0x0065 RegisterSession |
| 2–3 | `04 00` | Length | 4 body bytes |
| 4–7 | `00 00 00 00` | Session handle | zero before registration |
| 8–11 | `00 00 00 00` | Status | success |
| 12–19 | `01 02 03 04 05 06 07 08` | Sender context | opaque, echoed |
| 20–23 | `00 00 00 00` | Options | zero |
| 24–27 | `01 00 00 00` | Body | version 1, options 0 |

The two examples differ in command, body, and total length, but the header
contract is identical. The handle is zero because the session does not exist
yet; the reply to this request supplies the nonzero handle.

#### Exercise 2 — Session handle lifecycle

Let the first handle be \(H_1\). The trace is:

| Call | State before | State after | Result | Handle |
|:--|:--|:--|:--|--:|
| `open()` | closed | registering | \(H_1\), nonzero | \(H_1\) |
| `open()` | registering | registering | `bad_session` | \(H_1\) |
| `confirm_open()` | registering | open | success | \(H_1\) |
| `close()` | open | closing | success | \(H_1\) |
| `confirm_close()` | closing | closed | success | 0 |
| `open()` | closed | registering | \(H_2 = H_1 + 1\), nonzero | \(H_2\) |

The first `open()` allocates the handle before the server has confirmed the
session. The handle is therefore visible to the caller for building the request,
but the session is not usable until `confirm_open()` moves it to open. A second
`open()` while registering, open, or closing is a protocol error, not a request
to refresh the handle. `close()` queues the UnRegisterSession request and leaves
the handle live so a reply that arrives during the close can still be matched.
`confirm_close()` is the only transition that clears the handle and returns the
machine to closed.

The handle comes from a monotonic counter that is incremented on every
allocation and wrapped away from zero. \(H_2 \ne H_1\) unless the counter has
wrapped through the entire 32-bit space, which is not a practical concern in a
session lifetime. The handle is an identity, not a capability: an attacker who
guesses it gains nothing without the TCP connection and the protocol state. It
must not be used as an authentication token or as a secret.

A host test can pin the behavior with these checks:

```cpp
CipSession session;
const auto h1 = session.open();
CHECK(h1.has_value());
CHECK(h1.value() != 0u);
CHECK(session.state() == EipSessionState::registering);
CHECK(!session.open().has_value());
CHECK(session.confirm_open().has_value());
CHECK(session.close().has_value());
CHECK(session.state() == EipSessionState::closing);
CHECK(session.confirm_close().has_value());
CHECK(session.handle() == 0u);
const auto h2 = session.open();
CHECK(h2.has_value());
CHECK(h2.value() != h1.value());
```

The exact handle values are implementation-defined, but the nonzero property,
the state order, and the inequality between successive handles are part of the
contract. If any of those checks is removed, a session machine that reuses a
stale handle or clears it too early can pass the remaining test.

#### Exercise 3 — RPI from a deadline budget

The deadline budget is

$$
T_{\text{RPI}} \le D - D_{\text{net}} - J_{\max}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{RPI}}\) | requested packet interval | µs |
| \(D\) | consumer deadline from the sample instant | µs |
| \(D_{\text{net}}\) | nominal transport and stack delay | µs |
| \(J_{\max}\) | admissible jitter | µs |

For the first case, \(D = 6{,}000\) µs, \(D_{\text{net}} = 400\) µs, and
\(J_{\max} = 100\) µs:

$$
T_{\text{RPI}} \le 6{,}000 - 400 - 100 = 5{,}500\ \text{µs}.
$$

The largest period in the allowed set \(\{1, 2, 4, 5, 10\}\) ms that does not
exceed 5,500 µs is 5 ms. The leftover margin is
\(5{,}500 - 5{,}000 = 500\) µs. That margin is not free time for the application;
it is the room left for scheduling variation inside the stated transport and
jitter allowances.

For the second case, \(D = 12{,}000\) µs, \(D_{\text{net}} = 1{,}000\) µs, and
\(J_{\max} = 500\) µs:

$$
T_{\text{RPI}} \le 12{,}000 - 1{,}000 - 500 = 10{,}500\ \text{µs}.
$$

The 10 ms period is admissible with 500 µs of margin. If an arrival lands at
14,000 µs instead of the expected 10,000 µs, the jitter is

$$
J = \left|14{,}000 - 10{,}000\right| = 4{,}000\ \text{µs}.
$$

That is eight times the 500 µs tolerance and twice the 2 ms tolerance used in
the named failure. The interval grew to 14 ms, but the error against the
schedule was 4 ms; both numbers describe the same event, and the schedule error
is the one the connection table stores.

#### Exercise 4 — Jitter boundary and connection fault

The connection is armed at \(t_0 = 0\). The expected instant starts at
\(t_1 = 10{,}000\) µs and advances by 10,000 µs for each accepted frame. The
jitter is \(J_k = |a_k - t_k|\).

| Arrival \(a_k\) (µs) | Expected \(t_k\) (µs) | Jitter \(J_k\) (µs) | Decision | State after |
|--:|--:|--:|:--|:--|
| 10,000 | 10,000 | 0 | accept | open, expected 20,000 |
| 20,500 | 20,000 | 500 | accept | open, expected 30,000 |
| 31,000 | 30,000 | 1,000 | accept | open, expected 40,000 |
| 42,001 | 40,000 | 2,001 | reject | closed |

The 20,500 µs arrival is 500 µs late but inside the 2,000 µs tolerance. The
31,000 µs arrival is 1,000 µs late and still inside. The final arrival is
2,001 µs late, exactly one microsecond beyond the tolerance, so the engine
records the sample, returns `jitter_exceeded`, and closes the slot. The elapsed
time since the last accepted frame is \(42{,}001 - 31{,}000 = 11{,}001\) µs,
which is below the 30,000 µs watchdog, so the error is not `rpi_violation`. The
watchdog would have fired only after 30,000 µs without a frame.

The engine records the jitter before it rejects, so `max_jitter_us` becomes
2,001 µs and `jitter_violations()` increments once. The slot is marked closed
before the caller receives the error, so a caller that ignores the error cannot
read the rejected sample. If the next call is made on the same index, it returns
`connection_closed`, not another jitter error. That ordering is the safe-state
contract: detect, record, close, then report.

#### Exercise 5 — CIP Sync offset and accuracy

The offset and path delay are

$$
\theta = \frac{(t_2 - t_1) - (t_4 - t_3)}{2},
\qquad
d = \frac{(t_2 - t_1) + (t_4 - t_3)}{2}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_1\) | master transmit timestamp of Sync | µs |
| \(t_2\) | slave receive timestamp of Sync | µs |
| \(t_3\) | slave transmit timestamp of Delay_Req | µs |
| \(t_4\) | master receive timestamp of Delay_Req | µs |
| \(\theta\) | slave clock offset relative to master | µs |
| \(d\) | one-way path delay, assumed symmetric | µs |

With \(t_1 = 1{,}000{,}000\) µs, \(t_2 = 1{,}000{,}350\) µs,
\(t_3 = 2{,}000{,}000\) µs, and \(t_4 = 2{,}000{,}300\) µs:

$$
\theta = \frac{(1{,}000{,}350 - 1{,}000{,}000) - (2{,}000{,}300 - 2{,}000{,}000)}{2}
= \frac{350 - 300}{2}
= 25\ \text{µs},
$$

$$
d = \frac{350 + 300}{2} = 325\ \text{µs}.
$$

The positive sign means the slave clock is 25 µs ahead of the master. If 2 ms
of queue delay is added to the Sync direction only, \(t_2\) becomes
1,002,350 µs while \(t_4\) is unchanged. Then

$$
\theta' = \frac{(1{,}002{,}350 - 1{,}000{,}000) - 300}{2}
= \frac{2{,}350 - 300}{2}
= 1{,}025\ \text{µs}.
$$

The apparent offset moved by \(1{,}025 - 25 = 1{,}000\) µs, exactly half of the
2 ms asymmetry. The path delay calculation also changes:
\(d' = (2{,}350 + 300)/2 = 1{,}325\) µs. The asymmetry is not visible from the
four timestamps alone; it is attributed to the clock.

The accuracy budget is

$$
\varepsilon_{\text{total}} =
\varepsilon_{\text{ts}} +
\varepsilon_{\text{osc}} +
\varepsilon_{\text{asym}} +
\varepsilon_{\text{queue}} +
\varepsilon_{\text{servo}}.
$$

| Symbol | Meaning | Value | Unit |
|:--|:--|--:|:--|
| \(\varepsilon_{\text{ts}}\) | timestamp quantization, half of \(1/125\,\text{MHz}\) | 0.004 | µs |
| \(\varepsilon_{\text{osc}}\) | 25 ppm over 125 ms | 3.125 | µs |
| \(\varepsilon_{\text{asym}}\) | half of 120 ns | 0.060 | µs |
| \(\varepsilon_{\text{queue}}\) | half of 2 µs residual asymmetry | 1.000 | µs |
| \(\varepsilon_{\text{servo}}\) | servo phase and frequency residual | 1.500 | µs |
| \(\varepsilon_{\text{total}}\) | sum | 5.689 | µs |

The oscillator term is \(25 \times 10^{-6} \times 0.125 = 3.125\) µs. The
timestamp term is half of the 8 ns period, or 4 ns. The total is 5.689 µs,
which is 0.057 percent of a 10 ms RPI and leaves 4.311 µs of margin against a
10 µs target. The budget passes, but it passes because every term was counted.
Removing the queue term would understate the error by 1 µs; ignoring the
asymmetry would hide the only term that responds to switch configuration.

### Chapter 32 — TSN, OPC UA PubSub

#### Exercise 1 — Gate control list for three classes

The wire time of a frame of \(L\) bytes at link rate \(R\) is

$$
T_{\text{wire}}(L) = \frac{(L + 20)\,8 \times 10^9}{R},
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{wire}}\) | frame time including preamble and inter-frame gap | ns |
| \(L\) | MAC frame length including the FCS | byte |
| \(R\) | link rate, \(10^9\) for this exercise | bit/s |

and a class is admissible only when its shortest open window satisfies

$$
W \ge F + G, \qquad F = T_{\text{wire}}(L_{\text{frame}}),
\qquad G = T_{\text{wire}}(1522).
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(W\) | shortest open window for the class | ns |
| \(F\) | wire time of the protected frame | ns |
| \(G\) | guard band from the maximum 1,522-byte frame | ns |
| \(L_{\text{frame}}\) | protected frame length | byte |

At 1 Gbit/s the guard is \(G = (1522 + 20)8 \times 10^9/10^9 = 12{,}336\) ns.
The three frame times are

$$
F_4 = \frac{(1000 + 20)\,8 \times 10^9}{10^9} = 8{,}160\ \text{ns},
$$

$$
F_5 = \frac{(400 + 20)\,8 \times 10^9}{10^9} = 3{,}360\ \text{ns},
\qquad
F_6 = \frac{(64 + 20)\,8 \times 10^9}{10^9} = 672\ \text{ns}.
$$

A valid list uses one guard before each window and leaves the remainder closed.
One choice is:

| Entry | Duration (ns) | Mask | Interval |
|--:|--:|:--|:--|
| 0 | 12,336 | `0x00` | guard before class 4 |
| 1 | 25,000 | `0x10` | class 4 open |
| 2 | 12,336 | `0x00` | guard before class 5 |
| 3 | 20,000 | `0x20` | class 5 open |
| 4 | 12,336 | `0x00` | guard before class 6 |
| 5 | 15,000 | `0x40` | class 6 open |
| 6 | 152,992 | `0x00` | closed remainder |

The sum is

$$
12{,}336 + 25{,}000 + 12{,}336 + 20{,}000 + 12{,}336 + 15{,}000 + 152{,}992
= 250{,}000\ \text{ns}.
$$

The admission check is:

| Class | \(F\) (ns) | \(G\) (ns) | \(F + G\) (ns) | \(W\) (ns) | Margin (ns) |
|--:|--:|--:|--:|--:|--:|
| 4 | 8,160 | 12,336 | 20,496 | 25,000 | 4,504 |
| 5 | 3,360 | 12,336 | 15,696 | 20,000 | 4,304 |
| 6 | 672 | 12,336 | 13,008 | 15,000 | 1,992 |

All three classes are admissible, so the cycle does not need to grow. The
closed interval is large because the exercise reserves one window per class and
the traffic is light; a production list would shorten the cycle or add streams
before accepting 153 µs of idle time. The structural test and the admission
test are independent: a list can sum to 250,000 ns and still fail a class whose
window is shorter than \(F + G\).

**Host test.** Install the seven entries and assert
`CHECK(shaper.open_window(4).value() == 25'000ull)`. The call
`CHECK(shaper.admit_frame(4, 1000, 1000).has_value())` must pass. Change the
last duration to 152,991 and assert
`shaper.open_window(4).error() == TsError::bad_gcl`; change the class 4 window
to 20,000 and the closed remainder to 157,992, then assert
`shaper.admit_frame(4, 1000, 1000).error() == TsError::window_too_small`. The
first failure catches a list that no longer sums to the cycle, the second
catches a structurally valid list that cannot carry the frame.

#### Exercise 2 — Guard band at two link rates

Use the same wire-time formula. The link rates are \(R = 10^9\) bit/s and
\(R = 10^8\) bit/s, so every nanosecond value at 100 Mbit/s is ten times the
1 Gbit/s value.

| Frame bytes | Wire bytes | Bits | Guard at 1 Gbit/s (ns) | Guard at 100 Mbit/s (ns) |
|--:|--:|--:|--:|--:|
| 64 | 84 | 672 | 672 | 6,720 |
| 122 | 142 | 1,136 | 1,136 | 11,360 |
| 1,300 | 1,320 | 10,560 | 10,560 | 105,600 |
| 1,522 | 1,542 | 12,336 | 12,336 | 123,360 |

The preemptive residual guard is

$$
G_{\text{pre}} = \frac{(64 + 6 + 20)\,8 \times 10^9}{R},
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(G_{\text{pre}}\) | residual guard with preemption | ns |
| 64 | minimum non-final fragment | byte |
| 6 | preemption header | byte |
| 20 | preamble and inter-frame gap | byte |

At 1 Gbit/s, \(G_{\text{pre}} = 90 \times 8 \times 10^9/10^9 = 720\) ns. At
100 Mbit/s it is 7,200 ns. The smallest window for a 1,300-byte frame is:

| Link rate | Preemption | \(F\) (ns) | Guard (ns) | \(W_{\min}\) (ns) |
|:--|:--|--:|--:|--:|
| 1 Gbit/s | off | 10,560 | 12,336 | 22,896 |
| 1 Gbit/s | on | 10,560 | 720 | 11,280 |
| 100 Mbit/s | off | 105,600 | 123,360 | 228,960 |
| 100 Mbit/s | on | 105,600 | 7,200 | 112,800 |

Preemption halves the required window at 1 Gbit/s and roughly halves it at
100 Mbit/s. It does not make the link faster: \(F\) is unchanged, and the
saving is entirely the reduction of the worst-case interference from 1,522
bytes to 70 bytes. At 100 Mbit/s the non-preemptive window is 228.96 µs, so a
250 µs cycle can hold it only if almost nothing else is scheduled.

#### Exercise 3 — Corrected time and rate ratio

The corrected time is

$$
t_{\text{master}}(t) = t_1 + d + (t - t_2)\,r,
\qquad r = \frac{R_{16.16}}{2^{16}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_1\) | origin timestamp from Follow_Up | ns |
| \(t_2\) | local receive timestamp of Sync | ns |
| \(d\) | measured peer delay | ns |
| \(t\) | local query instant | ns |
| \(r\) | master ticks per slave tick | 1 |
| \(R_{16.16}\) | Q16.16 rate ratio | 1 |

The base is \(t_1 + d = 2{,}000{,}000 + 300 = 2{,}000{,}300\) ns. With
\(r = 1.0002\):

| \(t\) (ns) | \(t - t_2\) (ns) | Correction (ns) | Corrected (ns) |
|--:|--:|--:|--:|
| 2,000,000 | 300 | 300.06 | 2,000,600.06 |
| 2,002,000 | 2,300 | 2,300.46 | 2,002,600.46 |
| 3,000,000 | 1,000,300 | 1,000,500.06 | 3,000,800.06 |

With \(r = 0.9999\):

| \(t\) (ns) | \(t - t_2\) (ns) | Correction (ns) | Corrected (ns) |
|--:|--:|--:|--:|
| 2,000,000 | 300 | 299.97 | 2,000,599.97 |
| 2,002,000 | 2,300 | 2,299.77 | 2,002,599.77 |

The Q16.16 form truncates the ratio and the product. \(1.0002 \times 65536 =
65549.1072\), so the field holds 65,549; \(0.9999 \times 65536 = 65529.4464\),
so it holds 65,529. The integer clock returns 2,000,600, 2,002,600, and
3,000,798 ns for the first three queries, and 2,000,599 and 2,002,599 ns for
the last two. The long-span result is 2 ns low because the fractional part of
the rate is truncated on every conversion; a real servo bounds the span
between Sync messages so the error stays inside the window.

At \(t = t_2\) the elapsed term is zero, so the result is \(t_1 + d\). That is
the master's time at the instant the Sync arrived, not the origin alone: the
frame spent \(d\) on the link. After `on_sync_loss` the clock no longer knows
either \(t_1\) or the rate. Returning a number would let the scheduler place a
window on an unanchored axis; refusing with `sync_lost` forces the caller to
stop or fall back to a local safe schedule.

#### Exercise 4 — UADP message by hand

The profile header is 23 bytes: version and flags, extended flags, UInt32
publisher ID, 64-bit timestamp, writer-group header, payload header, and data
set writer ID. With publisher ID `0x0000005A`, writer group 9, writer 4,
sequence 17, timestamp `0x00000000000003E8`, and payload `DE AD BE EF`, the
message is 27 bytes:

| Offset | Bytes | Field | Value |
|--:|:--|:--|:--|
| 0 | `F1` | version and flags | version 1, all four flags |
| 1 | `22` | ExtendedFlags1 | UInt32 publisher, timestamp |
| 2–5 | `5A 00 00 00` | PublisherId | 90 |
| 6–13 | `E8 03 00 00 00 00 00 00` | Timestamp | 1,000 ticks of 100 ns |
| 14–15 | `09 00` | WriterGroupId | 9 |
| 16–17 | `00 00` | NetworkMessageNumber | 0 |
| 18–19 | `11 00` | SequenceNumber | 17 |
| 20 | `01` | DataSetFlags1 | valid, Variant |
| 21–22 | `04 00` | DataSetWriterId | 4 |
| 23–26 | `DE AD BE EF` | payload | four bytes |

The complete message is

```text
F1 22 5A 00 00 00 E8 03 00 00 00 00 00 00
09 00 00 00 11 00 01 04 00 DE AD BE EF
```

Decoding returns publisher 0x5A, writer group 9, network message 0, sequence
17, writer 4, timestamp 0x3E8, and payload `DE AD BE EF`. The next expected
sequence is \((17 + 1) \bmod 2^{16} = 18\).

The three faults change different layers:

| Fault | Byte change | Result |
|:--|:--|:--|
| Wrong version | byte 0 `F1` to `F2` | `uadp_version` |
| Missing feature flag | byte 0 `F1` to `E1` | `uadp_version` |
| Short message | send only the first 22 bytes | `uadp_length` |
| Missing sequence | accept 16, then receive 18 | `sequence_gap` |
| Duplicate | accept 17, then receive 17 | `sequence_gap` |

A one-byte truncation is not a length fault in this profile. UADP over
Ethernet has no payload-length field: the decoder derives the payload length
from the span, so removing the last payload byte yields a valid 26-byte message
with a three-byte payload. `uadp_length` appears only when the span is shorter
than the 23-byte header, when the encoder's output span cannot hold the
header plus payload, or when the payload exceeds the 256-byte fixed capacity.
That is why the Ethernet frame length and the application's expected payload
size must both be checked outside the UADP decoder.

#### Exercise 5 — End-to-end stream budget

The stream bandwidth is

$$
B = 8\,f\,\left(L_{\text{UADP}} + L_{\text{net}}\right),
\qquad L_{\text{UADP}} = 23 + L_{\text{payload}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(B\) | bandwidth including headers | bit/s |
| \(f\) | messages per second | 1/s |
| \(L_{\text{UADP}}\) | UADP message length | byte |
| \(L_{\text{payload}}\) | encoded payload | byte |
| \(L_{\text{net}}\) | tagged Ethernet MAC header and FCS | byte |

For \(L_{\text{payload}} = 1300\), \(L_{\text{UADP}} = 1323\), and
\(L_{\text{net}} = 22\):

$$
B = 8 \times 1000 \times (1323 + 22)
= 10{,}760{,}000\ \text{bit/s} = 10.76\ \text{Mbit/s}.
$$

The chapter's Kestrel example runs at 500 Hz over UDP/IP, so its 50-byte
network overhead gives 5.49 Mbit/s; this exercise doubles the rate and removes
the 28 IP/UDP bytes, so the same payload costs 10.76 Mbit/s. The frame is
1,345 bytes, so
\(F = (1345 + 20)8 \times 10^9/10^9 = 10{,}920\) ns. The non-preemptive guard
is 12,336 ns and the preemptive guard is 720 ns:

| Case | \(F\) (ns) | Guard (ns) | \(W_{\min}\) (ns) | Window (ns) | Margin (ns) |
|:--|--:|--:|--:|--:|--:|
| Non-preemptive | 10,920 | 12,336 | 23,256 | 20,000 | −3,256 |
| Preemptive | 10,920 | 720 | 11,640 | 20,000 | 8,360 |

Without preemption the stream does not fit: it overruns the 20 µs window by
3.256 µs. Preemption on every link makes it fit with 8.36 µs to spare. The
bandwidth is only 1.08 percent of the link, which is why an average-rate check
would have passed the design; the failure is instantaneous, not statistical.

For the sequence policy, let the gap be

$$
g = (s_{\text{received}} - s_{\text{previous}}) \bmod 2^{16}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(g\) | sequence advance since the last accepted message | 1 |
| \(s_{\text{previous}}\) | last accepted sequence number | 1 |
| \(s_{\text{received}}\) | sequence number just received | 1 |

\(g = 1\) is the normal case. \(g = 2\) means exactly one message is missing;
the subscriber reports a degraded `sequence_gap` and may continue for one
publish interval only if the value's age is within the process deadline.
\(g = 0\) is a duplicate, and \(g \ge 3\) means at least two consecutive
messages are missing, which the stated policy does not tolerate. The 100 µs
gate cycle is ten publish intervals per message, so one lost message costs ten
cycles and two cost twenty. With a 1 ms publish interval, one missing message makes the last
sample 2 ms old and two make it 3 ms old; if the control loop's freshness limit
is 2.5 ms, the first is admissible and the second is not. The application
chooses hold, safe ramp, or stop for the rejected cases. A policy that silently
accepts every advance treats a lost message as a new baseline and can act on
data older than its deadline.

### Chapter 33 — FlexRay, TDMA Bus

#### Exercise 1 — Microtick and macrotick at the ppm boundary

The microtick is one oscillator period and the macrotick is a fixed count of
microticks:

$$
t_\mu = \frac{1}{f_{\text{osc}}}, \qquad T_{MT} = n_\mu t_\mu.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_\mu\) | microtick | s |
| \(T_{MT}\) | macrotick | s |
| \(f_{\text{osc}}\) | oscillator frequency | Hz |
| \(n_\mu\) | microticks per macrotick | 1 |

At the nominal 80 MHz and \(n_\mu=80\),

$$
t_\mu = \frac{1}{80\,000\,000} = 12.5\ \text{ns} = 12\,500\ \text{ps},
$$

$$
T_{MT} = 80 \times 12.5\ \text{ns} = 1000\ \text{ns}.
$$

The signed deviation is

$$
\delta = \frac{f_{\text{osc}} - f_0}{f_0}\times 10^6.
$$

For 80.08 MHz,

$$
\delta = \frac{80\,080\,000 - 80\,000\,000}{80\,000\,000}\times 10^6
       = +1000\ \text{ppm}.
$$

The integer microtick is the floor of \(10^{12}/f_{\text{osc}}\), because the
picosecond result is truncated toward zero:

$$
t_\mu = \left\lfloor\frac{10^{12}}{80\,080\,000}\right\rfloor
      = 12\,487\ \text{ps}.
$$

The macrotick uses the untruncated microtick in the numerator:

$$
T_{MT} = \left\lfloor\frac{80 \times 10^9}{80\,080\,000}\right\rfloor
       = 999\ \text{ns}.
$$

The deviation is 1000 ppm, so `validate()` accepts the node.

For 79.88 MHz the same arithmetic gives

$$
\delta = \frac{-120\,000}{80\,000\,000}\times 10^6 = -1500\ \text{ppm},
$$

$$
t_\mu = 12\,518\ \text{ps}, \qquad T_{MT} = 1001\ \text{ns}.
$$

The deviation is exactly minus 1500 ppm. `validate()` tests
`deviation_ppm_abs() > 1500`, so equality passes. This is the inclusive edge,
not a near miss.

| Nominal \(f_0\) | Actual \(f_{\text{osc}}\) | \(\delta\) | \(t_\mu\) | \(T_{MT}\) | `validate()` |
|--:|--:|--:|--:|--:|:--|
| 80.00 MHz | 80.00 MHz | 0 ppm | 12,500 ps | 1,000 ns | pass |
| 80.00 MHz | 80.08 MHz | +1,000 ppm | 12,487 ps | 999 ns | pass |
| 80.00 MHz | 79.88 MHz | -1,500 ppm | 12,518 ps | 1,001 ns | pass |
| 80.00 MHz | 80.12008 MHz | +1,501 ppm | 12,481 ps | 998 ns | `oscillator_range` |

Two nodes at opposite edges differ by 3000 ppm. Over a double cycle of
\(2L=10\) ms the phase difference is

$$
\Delta t_{2L} = 2L\,\Delta\delta
             = 10\times10^{-3}\times3000\times10^{-6}
             = 30\ \mu\text{s}.
$$

At 12.5 ns per microtick,

$$
\frac{30\,000\ \text{ns}}{12.5\ \text{ns}} = 2400\ \text{microticks}.
$$

The 2400-microtick window is exactly the worst-case pair, which is why it is
the measurement limit. One node at plus 1500 ppm drifts only 15 microseconds,
or 1200 microticks, so it consumes half the window. A single node at the edge is
measurable; two nodes at opposite edges are the case the window must still
contain.

#### Exercise 2 — Frame bits, slot budget, and utilization

A frame has a five-byte header, \(p\) payload bytes, and a three-byte trailer.
Each byte is ten coded bits: a two-bit byte start sequence plus eight data bits.
The transmission start sequence is eight bits, the frame start sequence is one,
and the frame end sequence is two, so

$$
B(p) = 8 + 1 + 2 + 10(5 + p + 3)
     = 91 + 10p.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(B(p)\) | coded frame bits | bit |
| \(p\) | payload length | byte |
| 5 | header bytes | byte |
| 3 | trailer bytes | byte |
| 10 | coded bits per byte | bit |

At 10 Mbit/s one bit is 100 ns. The static slot must also hold the 11-bit
channel idle delimiter, so

$$
S(p) = \left\lceil
\frac{(B(p)+11)\times100\ \text{ns}}{T_{MT}}
\right\rceil.
$$

With \(T_{MT}=1000\) ns,

| \(p\) | \(B(p)\) | Frame time | \(S(p)\) |
|--:|--:|--:|--:|
| 32 B | 411 bit | 41.1 µs | 43 MT |
| 128 B | 1,371 bit | 137.1 µs | 139 MT |
| 254 B | 2,631 bit | 263.1 µs | 265 MT |

The 128-byte case is \(1\,371+11=1\,382\) bit times, or 138.2 microseconds,
which rounds up to 139 macroticks. It does not round down to 138: the ceiling
is the difference between a frame that fits and a frame that overruns by a
fraction of a macrotick.

The static segment is sixty slots of fifty macroticks, or 3000 macroticks. A
32-byte frame uses 43, so sixty of them use 2580 macroticks:

$$
\frac{2580}{3000}=0.860, \qquad \frac{2580}{5000}=0.516.
$$

The slots are 86.0 percent occupied, and the useful slot time is 51.6 percent of
the 5000-macrotick cycle. The raw payload is \(60\times32\times8=15{,}360\) bits
against \(3000\times10=30{,}000\) bit times, or 51.2 percent of the static
segment. The difference between 86 and 51.6 percent is the header, trailer,
byte coding, and channel idle delimiter that every frame pays.

A static slot carries one frame per channel per cycle. A 32-byte frame leaves
seven macroticks of its fifty-slot budget, so exactly one fits. A 254-byte frame
needs 265 macroticks and exceeds the slot by 215; the next slot's header would
collide with its trailer. `validate_cycle()` returns `slot_overrun`, not
`bad_cycle`, because the cycle layout itself is legal — 60 static slots of 50,
80 minislots of 5, a 10-macrotick symbol window, and 1590 of NIT sum to 5000,
inside the 10 to 16,000 limit. `bad_cycle` describes a malformed schedule;
`slot_overrun` describes a well-formed schedule whose frame does not fit.

#### Exercise 3 — Startup budget and a 3200 ppm crystal

Each coldstart attempt spans \(R=6\) cycles: four collision-avoidance cycles and
two consistency cycles. With \(A=3\) attempts and \(L=5\) ms per cycle,

$$
T_{\text{startup}} = A\,R\,L = 3\times6\times5\ \text{ms} = 90\ \text{ms},
$$

or 18 cycles. That is the time from the first `startup_request` until the third
`startup_failed`, after which the attempt budget is zero.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{startup}}\) | worst-case startup time | s |
| \(A\) | coldstart attempts | 1 |
| \(R\) | cycles per attempt, 6 | cycle |
| \(L\) | cycle length | s |

The POC path begins with `configure_startup(3, 3)` while the controller is in
`default_config`. Configuration supplies a valid slot table; without one,
`config_complete` returns the cycle or oscillator error instead of entering
`ready`.

| Step | Event | State | Attempts left |
|--:|:--|:--|--:|
| 0 | `configure_startup(3, 3)` | `default_config` | 3 |
| 1 | `config_request` | `config` | 3 |
| 2 | `config_complete` | `ready` | 3 |
| 3 | `startup_request` | `startup` | 3 |
| 4 | six `startup_round` | `startup` | 3 |
| 5 | `startup_failed` | `ready` | 2 |
| 6 | `startup_request` | `startup` | 2 |
| 7 | six `startup_round` | `startup` | 2 |
| 8 | `startup_failed` | `ready` | 1 |
| 9 | `startup_request` | `startup` | 1 |
| 10 | six `startup_round` | `startup` | 1 |
| 11 | `startup_failed` | `ready` | 0 |
| 12 | `halt_request` | `halt` | 0 |
| 13 | `reset` | `default_config` | 3 |

A fourth `startup_request` at step 11 would return `startup_failed` and stay in
`ready`, because `required_startup_rounds()` refuses a zero budget. `halt` is
terminal: a sync recovery, wakeup, or startup request does not leave it. Only
`reset` does, and reset restores the cycle counter to zero, the startup rounds
to zero, and the attempt budget to its configured value of three.

A crystal at plus 3200 ppm drifts, over a 10 ms double cycle,

$$
\Delta t = 10\times10^{-3}\times3200\times10^{-6}
         = 32\ \mu\text{s}
         = 2560\ \text{microticks}.
$$

`update_sync()` compares the magnitude against 2400 microticks. Since
\(2560>2400\), it returns `sync_lost` and leaves the sync table unchanged; the
measurement is not clipped into a very large correction. `MacroTick::validate()`
also rejects the oscillator, because \(3200>1500\), with `oscillator_range`. In
a real startup the oscillator is rejected at `config_complete`, before any sync
frame is received, so the `update_sync` path is a second line of defence rather
than the first.

At exactly plus 1500 ppm the drift is

$$
\Delta t = 10\times10^{-3}\times1500\times10^{-6}
         = 15\ \mu\text{s}
         = 1200\ \text{microticks},
$$

which is inside the 2400-microtick window. `validate()` accepts it because the
comparison is strict: only a deviation greater than 1500 ppm fails. The same
inclusive boundary appears at 79.88 MHz, which is exactly minus 1500 ppm and is
accepted, while 80.12008 MHz at plus 1501 ppm is refused.

#### Exercise 4 — Fault-tolerant midpoint with seven and nine nodes

The FTM order is fixed by the node count, not by the measured spread:

| Sync nodes \(n\) | Order \(k\) |
|--:|--:|
| 1 to 2 | 0 |
| 3 to 7 | 1 |
| 8 to 15 | 2 |

Seven nodes therefore use \(k=1\). Sort the reported deviations:

$$
-100,\ 0,\ 0,\ 1,\ 1,\ 2,\ 100.
$$

Discard the \(k=1\) smallest and the \(k=1\) largest, leaving

$$
0,\ 0,\ 1,\ 1,\ 2.
$$

The correction is the midpoint of the retained extremes,

$$
c = \frac{d_{(k)} + d_{(n-1-k)}}{2}
  = \frac{0+2}{2} = 1\ \text{microtick},
$$

and the precision is their spread,

$$
s = d_{(n-1-k)} - d_{(k)} = 2 - 0 = 2\ \text{microticks}.
$$

The precision bound is four microticks. Since \(2\le4\), `sync_status()` accepts
the result.

For nine nodes at \(-4,-3,-2,-1,0,1,2,3,4\), `fr_ftm_order(9)` returns \(k=2\).
Discarding two per side leaves

$$
-2,\ -1,\ 0,\ 1,\ 2.
$$

The correction is \((-2+2)/2=0\) microticks and the spread is \(2-(-2)=4\)
microticks. The bound is inclusive, so the result is accepted exactly at the
limit. One more microtick of spread would return `sync_lost`.

The rate correction converts a phase offset over a double cycle into a relative
frequency error:

$$
\hat{\delta} = \frac{o_\mu\,t_\mu}{2L}\times10^6.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\hat{\delta}\) | estimated frequency error | ppm |
| \(o_\mu\) | measured offset | microtick |
| \(t_\mu\) | microtick | s |
| \(2L\) | double cycle | s |

For \(o_\mu=100\), \(t_\mu=12.5\) ns, and \(2L=10\) ms,

$$
\hat{\delta}
= \frac{100\times12.5\times10^{-9}}{10\times10^{-3}}\times10^6
= 125\ \text{ppm}.
$$

The header performs the same arithmetic in integers: offset times microtick in
picoseconds times \(10^6\), divided by the double cycle in nanoseconds times
1000, returns 125.

The FTM discards extremes instead of averaging all nodes because a sync node can
fail with a large bias. If six nodes report zero and one reports 100, the mean is
14.3 microticks and the correction is pulled far from the healthy cluster. With
\(k=1\) the 100 is discarded and the retained interval is unchanged. The same
argument holds for a node that fails low. Discarding \(k\) per side contains up
to \(k\) faulty nodes on either side, provided the protocol guarantees at least
\(2k+1\) sync nodes; with seven nodes and \(k=1\) five remain, and with nine and
\(k=2\) five remain. The midpoint of the retained extremes is deterministic,
needs no division history, and its spread is a direct uncertainty estimate. The
price is that legitimate information in the extremes is ignored, which is the
correct trade for a fault-tolerant clock.

#### Exercise 5 — Checks for wrap, CRC, overrun, and terminal halt

The four checks are one host translation unit. The helper drives a controller
from `default_config` to `normal_active`, which is the state in which the cycle
counter may advance. The controller uses the reference schedule and one 32-byte
sync slot.

```cpp
#include "auto_net/ch33_flexray.hpp"

#include <array>

#include "test_support.hpp"

namespace {

using embedded::u32;
using embedded::u8;

using embedded::proto::auto_net::AutoNetError;
using embedded::proto::auto_net::FlexRayController;
using embedded::proto::auto_net::FlexRaySlot;
using embedded::proto::auto_net::FrChannel;
using embedded::proto::auto_net::FrCycleConfig;
using embedded::proto::auto_net::FrEvent;
using embedded::proto::auto_net::FrFrame;
using embedded::proto::auto_net::FrSegment;
using embedded::proto::auto_net::MacroTick;
using embedded::proto::auto_net::PocState;

constexpr MacroTick kTick{80'000'000u, 80'000'000u, 80u};
constexpr FrCycleConfig kCycle{60u, 50u, 80u, 5u, 10u, 1590u};
constexpr FlexRaySlot kSync1{1u, 32u, FrSegment::static_segment,
                             FrChannel::a, true, false};

void reach_normal_active(FlexRayController& poc) {
  CHECK(poc.configure_startup(2u, 3u).has_value());
  CHECK(poc.add_slot(kSync1).has_value());
  CHECK(poc.step(FrEvent::config_request).has_value());
  CHECK(poc.step(FrEvent::config_complete).has_value());
  CHECK(poc.step(FrEvent::startup_request).has_value());
  for (u8 i = 0u; i < 6u; ++i) {
    CHECK(poc.step(FrEvent::startup_round).has_value());
  }
  CHECK(poc.step(FrEvent::startup_complete).has_value());
  CHECK(poc.state() == PocState::normal_active);
}

void check_cycle_counter() {
  FlexRayController poc{kTick, FrChannel::a, kCycle};
  reach_normal_active(poc);
  for (u32 i = 0u; i < 63u; ++i) {
    CHECK(poc.advance_cycle().has_value());
  }
  CHECK(poc.cycle_count() == 63u);
  CHECK(poc.advance_cycle().has_value());
  CHECK(poc.cycle_count() == 0u);

  FlexRayController ready{kTick, FrChannel::a, kCycle};
  CHECK(ready.configure_startup(2u, 3u).has_value());
  CHECK(ready.add_slot(kSync1).has_value());
  CHECK(ready.step(FrEvent::config_request).has_value());
  CHECK(ready.step(FrEvent::config_complete).has_value());
  CHECK(ready.state() == PocState::ready);
  const auto refused = ready.advance_cycle();
  CHECK(!refused.has_value());
  if (!refused.has_value()) {
    CHECK(refused.error() == AutoNetError::poc_transition);
  }
  CHECK(ready.cycle_count() == 0u);
}

void check_header_crc_flip() {
  FlexRayController poc{kTick, FrChannel::a, kCycle};
  FrFrame frame{};
  frame.frame_id = 1u;
  frame.payload_words = 16u;
  std::array<u8, 64> wire{};
  CHECK(poc.encode_frame(frame, wire).has_value());
  wire[1] = static_cast<u8>(wire[1] ^ 0x01u);
  const auto rejected = poc.decode_frame(wire);
  CHECK(!rejected.has_value());
  if (!rejected.has_value()) {
    CHECK(rejected.error() == AutoNetError::bad_crc);
  }
}

void check_slot_overrun() {
  FlexRayController poc{MacroTick{}, FrChannel::a, kCycle};
  constexpr FlexRaySlot big_slot{7u, 254u, FrSegment::static_segment,
                                 FrChannel::both, false, false};
  CHECK(poc.add_slot(big_slot).has_value());
  const auto result = poc.validate_cycle();
  CHECK(!result.has_value());
  if (!result.has_value()) {
    CHECK(result.error() == AutoNetError::slot_overrun);
  }
}

void check_halt_terminal() {
  FlexRayController poc{kTick, FrChannel::a, kCycle};
  CHECK(poc.step(FrEvent::halt_request).has_value());
  CHECK(poc.state() == PocState::halt);
  const auto recovery = poc.step(FrEvent::sync_recovered);
  CHECK(!recovery.has_value());
  if (!recovery.has_value()) {
    CHECK(recovery.error() == AutoNetError::poc_transition);
  }
  const auto second_halt = poc.step(FrEvent::halt_request);
  CHECK(!second_halt.has_value());
  if (!second_halt.has_value()) {
    CHECK(second_halt.error() == AutoNetError::poc_transition);
  }
  const auto frozen = poc.advance_cycle();
  CHECK(!frozen.has_value());
  if (!frozen.has_value()) {
    CHECK(frozen.error() == AutoNetError::poc_transition);
  }
  CHECK(poc.step(FrEvent::reset).has_value());
  CHECK(poc.state() == PocState::default_config);
}

}  // namespace

int main() {
  check_cycle_counter();
  check_header_crc_flip();
  check_slot_overrun();
  check_halt_terminal();
  return embedded::test::finish("exercise-5-snippets");
}
```

The wrap check advances 63 times, observes 63, advances once more, and observes
0. A counter that wraps at 255 would fail the last check; one that wraps at 64
but stores the result in a signed type could fail when the value is compared.
The `ready` controller proves the second half of the contract: the counter is
not a free-running software variable, and `advance_cycle()` in `ready` returns
`poc_transition` with the count unchanged.

The CRC check flips bit 0 of byte 1, which is the low byte of the frame ID. The
header CRC covers the frame ID, so `decode_frame()` returns `bad_crc`, not
`bad_frame`. The distinction matters: `bad_frame` would mean the identifier is
semantically invalid, while `bad_crc` means the received bits do not match the
protected header. The decoder checks the header CRC before it trusts the
payload length because a corrupted length would move the trailer offset past the
end of the received buffer. The header CRC protects the length, so a bad length
is rejected at the header and the length is used only after the protected bits
agree.

The second half of the question is about fault naming, not safety. `receive()`
checks the slot's channel against the received channel before it decodes,
because `decode_frame()` seeds the trailer CRC from the controller's own
channel. A frame received on B and decoded by an A controller is therefore
likely to fail as `bad_crc`; the channel check turns that into
`channel_mismatch`, which names the wiring or slot assignment instead of the
bytes, and skips a decode that cannot succeed. The host test's `wrong_channel`
check drives exactly this: slot 61 is assigned to channel A, the receiver
reports channel B, and `receive()` returns `channel_mismatch` before
`decode_frame()` runs.

The overrun check adds a well-formed 254-byte slot to a legal schedule.
`validate_cycle()` passes the oscillator, segment, and cycle-length checks and
then compares the 265-macrotick requirement against the 50-macrotick slot. The
error is `slot_overrun`, which tells the integrator to resize the slot or shrink
the frame; `bad_cycle` would send them to the segment arithmetic instead.

The halt check enters `halt` with a global `halt_request`, then tries sync
recovery, a second halt request, and a cycle advance. All three return
`poc_transition`; the second halt is refused because `halt` is already terminal,
not because the request is illegal from every state. Only `reset` leaves, and it
returns to `default_config`. The check also proves that `advance_cycle()` cannot
move the six-bit counter while the POC is halted, so a frame cannot be stamped
with a cycle that the cluster is not running.

### Chapter 34 — Automotive Ethernet, SOME/IP

#### Exercise 1 — PAM3 rate, reach, and echo span

**(a) Symbol rate and period.** The payload rate and the symbol rate are
related by the number of payload bits per coded group and the number of symbols
that carry the group:

$$
R_s = \frac{m}{n} R_b, \qquad T_s = \frac{1}{R_s}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(R_b\) | payload bit rate | bit/s |
| \(R_s\) | PAM3 symbol rate | symbol/s |
| \(m\) | symbols per coded group | symbol |
| \(n\) | payload bits per coded group | bit |
| \(T_s\) | symbol period | s |

For 100BASE-T1, \(m = 2\), \(n = 3\), and \(R_b = 100 \times 10^6\) bit/s:

$$
R_s = \frac{2}{3}\left(100 \times 10^6\right)
    = 66.67 \times 10^6\ \text{symbol/s},
\qquad
T_s = \frac{1}{66.67 \times 10^6} = 15\ \text{ns}.
$$

The Nyquist frequency is \(R_s/2 = 33.33\) MHz. The coding chain is 4B/3B
rate adaptation, 3B/2T mapping, and scrambling.

For 1000BASE-T1 the effective payload group is four bits per three symbols,
\(m = 3\) and \(n = 4\):

$$
R_s = \frac{3}{4}\left(1000 \times 10^6\right)
    = 750 \times 10^6\ \text{symbol/s},
\qquad
T_s = \frac{1}{750 \times 10^6} = 1.333\ \text{ns}.
$$

The Nyquist frequency is 375 MHz. The 4/3 ratio is the payload-to-symbol ratio
after the 80B/81B block code and the Reed-Solomon (450,406) FEC layer; the line
code itself remains 3B/2T.

**(b) Reach from the insertion-loss budget.** The maximum length is the
insertion-loss limit minus the connector allowance, divided by the cable
attenuation:

$$
L_{\max} = \frac{A_{\text{IL}} - A_{\text{conn}}}{\alpha}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L_{\max}\) | maximum channel length | m |
| \(A_{\text{IL}}\) | insertion-loss limit | dB |
| \(A_{\text{conn}}\) | connector and joint allowance | dB |
| \(\alpha\) | cable attenuation at the same frequency | dB/m |

At 33.33 MHz, \(A_{\text{IL}} = 4.9\) dB, \(A_{\text{conn}} = 0.25\) dB, and
\(\alpha = 0.31\) dB/m:

$$
L_{\max} = \frac{4.9 - 0.25}{0.31}
         = \frac{4.65}{0.31} = 15.0\ \text{m}.
$$

At 66.67 MHz, \(A_{\text{IL}} = 7.2\) dB and \(\alpha = 0.45\) dB/m:

$$
L_{\max} = \frac{7.2 - 0.25}{0.45}
         = \frac{6.95}{0.45} = 15.4\ \text{m}.
$$

The two specification points give nearly the same length; the 33 MHz result is
the shorter one and therefore the binding constraint. The standard rounds the
reach down to 15 m to leave margin for temperature, aging, and connector
variation.

**(c) Echo span.** The echo delay is the round trip divided by the propagation
velocity, and the span in symbols is that delay divided by the symbol period:

$$
t_e = \frac{2L}{v}, \qquad N = \left\lceil \frac{t_e}{T_s} \right\rceil.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L\) | harness length | m |
| \(v\) | propagation velocity | m/s |
| \(t_e\) | echo round-trip delay | s |
| \(T_s\) | symbol period | s |
| \(N\) | echo span in symbols | symbol |

With \(L = 15\) m and \(v = 1.8 \times 10^8\) m/s:

$$
t_e = \frac{2(15)}{1.8 \times 10^8}
    = 1.667 \times 10^{-7}\ \text{s} = 166.7\ \text{ns}.
$$

At 100BASE-T1, \(T_s = 15\) ns:

$$
N = \left\lceil \frac{166.7}{15} \right\rceil = \lceil 11.11 \rceil = 12.
$$

A 25 percent margin uses \(1.25 \times 11.11 = 13.89\), so 14 taps are
sufficient by the continuous-span rule; rounding the span first and then adding
a quarter gives 15. The chapter's 16-tap design covers either interpretation.

At 1000BASE-T1, \(T_s = 1.333\) ns:

$$
N = \left\lceil \frac{166.7}{1.333} \right\rceil = 125,
\qquad
1.25N = 156.25,
$$

so 157 taps are needed with the same margin. The header reserves 160 taps.

**(d) Why the filter cannot be reused.** The same 15 m harness spans 12 symbol
periods at 66.67 MBd and 125 at 750 MBd. A filter sized for 100BASE-T1 has
coefficients for only the first few nanoseconds of the echo; at 1000BASE-T1 the
echo tail lies far beyond its window. The higher Nyquist frequency also changes
the channel loss and the reflection shape, so both the length and the
coefficients must be recomputed for the gigabit PHY.

#### Exercise 2 — Decode a SOME/IP header from bytes

The header is 16 bytes, and the length field counts everything after itself.
The datagram size is therefore

$$
N_{\text{datagram}} = L_{\text{wire}} + 8.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(N_{\text{datagram}}\) | complete SOME/IP message length | byte |
| \(L_{\text{wire}}\) | value of the length field | byte |
| \(8\) | bytes from the length field to the end of the fixed header | byte |

**(a) Field decode.** Numbering the bytes from zero:

| Bytes | Field | Value |
|:--|:--|:--|
| 0..1 | Service ID | 0x1234 |
| 2..3 | Method ID | 0x0001 |
| 4..7 | Length | 0x00000026 = 38 |
| 8..9 | Client ID | 0x0100 |
| 10..11 | Session ID | 0x0001 |
| 12 | Protocol version | 0x01 |
| 13 | Interface version | 0x01 |
| 14 | Message type | 0x00, request |
| 15 | Return code | 0x00, success |

**(b) Length check.** The length field is 38:

$$
N_{\text{datagram}} = 38 + 8 = 46\ \text{bytes}.
$$

The payload is \(38 - 8 = 30\) bytes, which matches the 30 bytes that follow the
header. The header is internally consistent.

**(c) Corrupted bytes.** Byte 7 is the least-significant byte of the length
field. Changing 0x26 to 0x27 makes the length 39, so the decoder expects
\(39 + 8 = 47\) bytes and receives 46. The length check fails first and returns
`AutoNetError::bad_length`.

Byte 12 is the protocol version. Changing 0x01 to 0x02 leaves the length
consistent, so the length check passes; the version check then fails and returns
`AutoNetError::bad_version`. The order matters: a frame with both faults reports
`bad_length`, because the decoder refuses to trust any field until the framing
is correct.

**(d) Re-encode and compare.** Encoding the decoded header must reproduce all
16 bytes:

```text
12 34 00 01 00 00 00 26 01 00 00 01 01 01 00 00
```

A service-ID-only check passes even if the method, length, client, session,
versions, message type, or return code is written at the wrong offset or in the
wrong byte order. The byte-for-byte comparison exercises every field and the
padding-free layout, so it is the stronger test.

#### Exercise 3 — Extend the service table with a bounded find-all

The match set for a FindService query is defined by the wildcard predicate:

$$
M(q) = \left\{\, e \in T \;\middle|\;
\begin{array}{l}
(q_s = \text{0xFFFF} \lor q_s = e_s) \\
\land (q_i = \text{0xFFFF} \lor q_i = e_i)
\end{array}
\right\},
\qquad N = |M(q)|.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(M(q)\) | set of offers matching query \(q\) | entry |
| \(T\) | table contents | entry |
| \(q_s\) | query service ID | 1 |
| \(q_i\) | query instance ID | 1 |
| \(e_s\) | offer service ID | 1 |
| \(e_i\) | offer instance ID | 1 |
| \(N\) | number of matches | entry |

**(a) Bounded `find_all`.** The member validates the query, counts matches,
checks the output capacity, and only then copies. The two-pass form leaves the
caller's buffer untouched on failure:

```cpp
template <usize Capacity>
[[nodiscard]] constexpr Expected<usize, AutoNetError>
find_all(const SomeIpSdEntry& query,
         const std::span<SomeIpSdEntry> out) const noexcept {
  if (query.type != SomeIpSdEntryType::find_service ||
      query.service_id == 0u) {
    return unexpected(AutoNetError::sd_entry);
  }
  usize matches = 0u;
  for (usize i = 0u; i < size_; ++i) {
    const bool service_matches =
        query.service_id == 0xFFFFu ||
        query.service_id == entries_[i].service_id;
    const bool instance_matches =
        query.instance_id == 0xFFFFu ||
        query.instance_id == entries_[i].instance_id;
    if (service_matches && instance_matches) {
      ++matches;
    }
  }
  if (matches > out.size()) {
    return unexpected(AutoNetError::sd_entry);
  }
  usize written = 0u;
  for (usize i = 0u; i < size_; ++i) {
    const bool service_matches =
        query.service_id == 0xFFFFu ||
        query.service_id == entries_[i].service_id;
    const bool instance_matches =
        query.instance_id == 0xFFFFu ||
        query.instance_id == entries_[i].instance_id;
    if (service_matches && instance_matches) {
      out[written] = entries_[i];
      ++written;
    }
  }
  return written;
}
```

The table stays `const`, the span is caller-owned, and no allocation occurs.

**(b) Wildcard rules.** 0xFFFF is the all-ones sentinel reserved by
SOME/IP-SD for "any service" and "any instance". 0x0000 is not a wildcard; it
is a reserved, invalid service ID, so the table rejects it with `sd_entry`
instead of silently matching everything. Treating zero as a wildcard would let
a malformed query enumerate the whole table.

**(c) Output capacity.** A table of capacity \(C\) can hold at most \(C\)
offers, and a query with both fields set to 0xFFFF matches all of them. The
caller therefore allocates \(C\) entries:

```cpp
std::array<SomeIpSdEntry, 8> matches{};
const auto count = table.find_all(query, matches);
```

Passing a span of \(C - 1\) entries is the boundary failure: the count is
\(C\), the span is too small, and the call returns `sd_entry` without writing.

**(d) Test cases.**

| Case | Table | Query | Output span | Expected |
|:--|:--|:--|:--|:--|
| Two matches | (0x1234, 1), (0x1234, 2), (0x5678, 1) | (0x1234, 0xFFFF) | 2 | returns 2; first two offers in insertion order |
| No match | same | (0x9999, 0xFFFF) | 2 | `sd_entry` |
| Span too small | same | (0x1234, 0xFFFF) | 1 | `sd_entry`; output buffer unchanged |

The two-match case also proves that the wildcard applies to the instance field
without collapsing the service filter. The no-match case distinguishes an empty
result from a malformed query: both return `sd_entry`, which is why the caller
must know the query was valid before interpreting the error.

#### Exercise 4 — Budget the discovery time and choose a TTL

The worst-case discovery time from server start is the maximum initial wait,
the sum of the repetition delays, and the processing and network terms:

$$
T_{\text{disc}} = T_{\text{init,max}}
                + T_{\text{rep}} \sum_{i=0}^{R-1} 2^i
                + T_{\text{proc}} + T_{\text{net}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{disc}}\) | worst-case discovery time | ms |
| \(T_{\text{init,max}}\) | maximum initial wait | ms |
| \(T_{\text{rep}}\) | repetition base delay | ms |
| \(R\) | number of repetitions | count |
| \(T_{\text{proc}}\) | receiver processing time | ms |
| \(T_{\text{net}}\) | network transit time | ms |

**(a) Repetition phase.** With \(T_{\text{init,max}} = 100\) ms,
\(T_{\text{rep}} = 30\) ms, \(R = 3\), \(T_{\text{proc}} = 1\) ms, and
\(T_{\text{net}} = 0.2\) ms:

$$
\sum_{i=0}^{2} 2^i = 1 + 2 + 4 = 7,
$$

$$
T_{\text{disc}} = 100 + 30(7) + 1 + 0.2
                = 100 + 210 + 1.2 = 311.2\ \text{ms}.
$$

The repetition phase ends 310 ms after start; the extra 1.2 ms is processing
and transit.

**(b) Client starting after a main-phase offer.** The next cyclic offer is one
interval away, so the client waits

$$
T_{\text{disc,main}} = T_{\text{cyclic}} + T_{\text{proc}} + T_{\text{net}}
                     = 1000 + 1 + 0.2 = 1001.2\ \text{ms}.
$$

**(c) TTL.** The TTL must cover the number of offers the client may miss:

$$
TTL \ge k T_{\text{cyclic}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(TTL\) | offer time to live | ms |
| \(k\) | tolerated missed offers | count |
| \(T_{\text{cyclic}}\) | cyclic offer interval | ms |

Tolerating two lost offers means \(k = 3\), because the client must survive the
original offer plus two missed replacements:

$$
TTL \ge 3(1000) = 3000\ \text{ms} = 3\ \text{s}.
$$

With a 1000 ms TTL and one lost offer, the TTL expires exactly when the missed
offer was due. The client removes the service at 1000 ms and does not restore
it until the next successful offer at 2000 ms, a one-second outage from a single
lost frame.

**(d) Longer initial wait and four repetitions.** The new parameters are
\(T_{\text{init,max}} = 200\) ms, \(T_{\text{rep}} = 50\) ms, and \(R = 4\);
the 2400 ms cap is not reached because the largest delay is 400 ms:

$$
\sum_{i=0}^{3} 2^i = 1 + 2 + 4 + 8 = 15,
$$

$$
T_{\text{disc}} = 200 + 50(15) + 1 + 0.2
                = 200 + 750 + 1.2 = 951.2\ \text{ms}.
$$

The main phase starts at 950 ms instead of 310 ms, so it starts 640 ms later.
The longer initial wait and the extra repetition buy robustness against a busy
subnet at the cost of slower first discovery; the cyclic TTL is unaffected
because it depends on the main-phase interval, not on the repetition schedule.

#### Exercise 5 — Trace and harden a DoIP activation

The wire time of one DoIP message is the header plus payload, times eight bits
per byte, divided by the link rate:

$$
t_{\text{frame}} = \frac{8(N_h + N_p)}{R_b}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{\text{frame}}\) | time on the wire for one message | µs |
| \(N_h\) | DoIP header length, 8 | byte |
| \(N_p\) | payload length | byte |
| \(R_b\) | link bit rate | bit/s |

**(a) 100 Mbit/s.** For the 11-byte activation request:

$$
t_{\text{frame,req}} = \frac{8(8 + 11)}{100 \times 10^6}
                     = \frac{152}{100 \times 10^6}
                     = 1.52\ \mu\text{s}.
$$

For the 13-byte response:

$$
t_{\text{frame,res}} = \frac{8(8 + 13)}{100 \times 10^6}
                     = \frac{168}{100 \times 10^6}
                     = 1.68\ \mu\text{s}.
$$

Activation adds two routing-processing terms of 500 µs each:

$$
t_{\text{act}} = 1.52 + 1.68 + 2(500)
               = 1003.20\ \mu\text{s} \approx 1.003\ \text{ms}.
$$

Routing processing dominates: 1000 of 1003.2 µs.

For a 64-byte diagnostic payload:

$$
t_{\text{frame,diag}} = \frac{8(8 + 64)}{100 \times 10^6}
                      = \frac{576}{100 \times 10^6}
                      = 5.76\ \mu\text{s}.
$$

The diagnostic round trip is two frames plus the 50 ms ECU term:

$$
t_{\text{diag}} = 2(5.76) + 50{,}000
                = 50{,}011.52\ \mu\text{s}
                \approx 50.012\ \text{ms}.
$$

The ECU's UDS processing dominates; the wire contributes 0.023 percent.

**(b) 1 Gbit/s.** Dividing the frame times by ten gives 0.152 µs and 0.168 µs
for activation, so

$$
t_{\text{act}} = 0.152 + 0.168 + 1000 = 1000.32\ \mu\text{s}.
$$

The diagnostic frame is 0.576 µs, so

$$
t_{\text{diag}} = 2(0.576) + 50{,}000
                = 50{,}001.152\ \mu\text{s}.
$$

The improvement is \(50{,}011.52 - 50{,}001.152 = 10.368\) µs, a factor of
about 1.0002, not ten. The 50 ms ECU term is unchanged by the link rate, so a
tenfold faster link cannot give a tenfold faster diagnostic exchange. At
1 Gbit/s the routing term is 99.97 percent of activation, and the ECU term is
99.998 percent of the diagnostic round trip.

**(c) Rejection paths.** The engine checks the request in this order: state,
activation type, tester address range, route lookup.

| Path | Request | Error | State after |
|:--|:--|:--|:--|
| Unknown activation type | source 0x0E00, type 0x42 | `doip_activation` | `fault` |
| Source outside tester range | source 0x1001, type 0x00 | `doip_route` | `closed` |
| No route for a valid tester | source 0x0E01, type 0x00 | `doip_activation` | `closed` |

The first path is the protocol violation: an unknown activation type parks the
engine in `fault`, and only `reset()` returns it to `closed`. The second is a
routing-table error, not an activation failure; the tester address range is
checked before the table is consulted. The third is a valid request from a
tester that the ECU has not been configured to serve. In all three cases the
caller receives a named error rather than a silent timeout.

**(d) Test for routing before activation.** The test asserts both the error and
the unchanged state:

```cpp
using namespace embedded;
using namespace embedded::proto::auto_net;

DoIpEngine<4> engine{};
CHECK(engine.add_route(0x0E00u, 0x1001u).has_value());

std::array<u8, 4> payload{0x0Eu, 0x00u, 0x10u, 0x01u};
DoIpHeader header{};
header.payload_type =
    static_cast<u16>(DoIpPayloadType::diagnostic_message);
header.payload_length = static_cast<u32>(payload.size());

const auto rejected = engine.route(header, payload);
CHECK(!rejected.has_value());
CHECK(rejected.error() == AutoNetError::doip_activation);
CHECK(engine.state() == DoIpState::closed);
CHECK(engine.route_count() == 1u);

DoIpActivationRequest request{};
request.source_address = 0x0E00u;
request.activation_type = kDoIpActivationDefault;
CHECK(engine.activate(request).has_value());

const auto routed = engine.route(header, payload);
CHECK(routed.has_value());
CHECK(routed.value().source_address == 0x0E00u);
CHECK(routed.value().target_address == 0x1001u);
```

The first four checks fail if `route()` skips the state machine or mutates the
engine on rejection. The final four prove that the same message succeeds once
activation has stored the tester and target, so the test distinguishes
authorization from message validity.

### Chapter 35 — Black-Channel Safety

#### Exercise 1 — Residual Error Budget

The random-error bound for a 24-bit CRC is

$$
P_{\text{CRC}} = 2^{-24} = 5.9605 \times 10^{-8}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(P_{\text{CRC}}\) | probability an error escapes the CRC | 1 |
| \(24\) | CRC width | bit |

The residual dangerous failure rate is the product of the hardware rate and
that bound:

$$
\lambda_{\text{res}}
= 4.0 \times 10^{-6} \times 5.9605 \times 10^{-8}
= 2.3842 \times 10^{-13}\ \text{per hour}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\lambda_{\text{res}}\) | residual dangerous failure rate | 1/h |
| \(4.0 \times 10^{-6}\) | hardware dangerous failure rate | 1/h |
| \(5.9605 \times 10^{-8}\) | 24-bit CRC escape bound | 1 |

The channel budget is 12 percent of \(10^{-7}\) per hour, or
\(1.2 \times 10^{-8}\) per hour. The residual is therefore

$$
\frac{2.3842 \times 10^{-13}}{1.2 \times 10^{-8}}
= 1.9868 \times 10^{-5}
$$

of the channel budget, and

$$
\frac{2.3842 \times 10^{-13}}{10^{-7}}
= 2.3842 \times 10^{-6}
$$

of the total SIL 3 budget. Both fractions are far below one, so the CRC term
is not what limits the claim.

If the CRC bound were the only measure, the largest tolerable hardware rate
would be

$$
\lambda_{D,\max}
= \frac{1.2 \times 10^{-8}}{5.9605 \times 10^{-8}}
= 0.2013\ \text{per hour}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\lambda_{D,\max}\) | largest hardware rate allowed by the channel budget | 1/h |
| \(1.2 \times 10^{-8}\) | channel PFH budget | 1/h |
| \(5.9605 \times 10^{-8}\) | 24-bit CRC escape bound | 1 |

A rate of 0.2 dangerous failures per hour is not a credible hardware figure.
The result says that a 24-bit CRC is not the limiting measure; the hardware
architecture, the sequence coverage, the watchdog, and the diagnostic coverage
are.

For the low-demand calculation the proof interval is two years:

$$
T_{\text{proof}} = 2 \times 8760 = 17{,}520\ \text{h},
\qquad
\lambda_D T_{\text{proof}} = 4.0 \times 10^{-6} \times 17{,}520 = 0.07008.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{proof}}\) | proof-test interval | h |
| \(\lambda_D\) | dangerous failure rate | 1/h |
| \(\lambda_D T_{\text{proof}}\) | expected dangerous failures per interval | 1 |

The exact average probability of failure on demand is

$$
\text{PFD}_{\text{avg}}
= 1 - \frac{1 - e^{-0.07008}}{0.07008}
= 3.4236 \times 10^{-2}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\text{PFD}_{\text{avg}}\) | average probability of failure on demand | 1 |
| \(0.07008\) | expected dangerous failures per proof interval | 1 |

The linear approximation gives \(0.07008/2 = 3.504 \times 10^{-2}\), close to
the exact value. The result lies between \(10^{-2}\) and \(10^{-1}\), which is
SIL 1, not SIL 2 or SIL 3. The arithmetic passing for the CRC does not make the
channel SIL 3: the CRC bound assumes independent random bit errors, while a
real channel also has systematic errors, stuck-at faults, repeated frames,
implementation defects, and common-cause failures between the two endpoints.
The SIL claim needs the hardware architecture, the diagnostic coverage, the
proof test, and the sequence and watchdog measures to support it as well.

#### Exercise 2 — Decode the Wire Frame

The frame splits into the fixed header, the payload, and the CRC:

| Offset | Bytes | Field | Decoded value |
|:--|:--|:--|:--|
| 0–3 | `23 A1 00 00` | Connection ID | `0x0000A123`, little-endian |
| 4–6 | `00 00 00` | Sequence | 0, 24-bit little-endian |
| 7 | `03` | Status | SIL 3, reserved bits zero |
| 8 | `04` | Length | 4 payload bytes |
| 9–12 | `DE AD BE EF` | Payload | four application bytes |
| 13–16 | `60 3A 2D 4C` | CRC-32C | `0x4C2D3A60`, little-endian |

The connection identifier is assembled as
\(0x23 + 0xA1 \cdot 2^8 = 0x0000A123\). The sequence is zero. The status byte
has the SIL level in bits 1:0, so `0x03` is SIL 3 with bits 7:2 zero. The four
payload bytes are `DE AD BE EF`. The CRC field is the little-endian encoding of
`0x4C2D3A60`, which is why the wire order is `60 3A 2D 4C`.

The CRC covers the 13 bytes at offsets 0 through 12: the four connection-ID
bytes, the three sequence bytes, the status byte, the length byte, and the four
payload bytes. It does not cover the four CRC bytes at offsets 13 through 16;
a signature cannot include itself. The receiver recomputes the CRC over the
covered bytes and compares the result with the decoded CRC field.

Changing the status byte from `03` to `07` sets bit 2, which is a reserved bit.
`BlackChannelFrame::decode` checks the reserved bits before it computes the CRC
and returns `BlackChannelError::sil_mismatch`. The frame is not reported as
`bad_crc` because the codec rejects the structural fault first; the CRC field
still matches the original frame, and the reserved-bit rule is the more specific
diagnosis. This ordering is deliberate: structure, then corruption, then
masquerade, then SIL, then sequence.

Changing the first payload byte from `DE` to `DF` changes one bit inside the
CRC-covered region while leaving the CRC field unchanged. The recomputed CRC no
longer equals `0x4C2D3A60`, so `decode` returns `BlackChannelError::bad_crc`.
The payload never reaches the validator.

With a 32-byte payload the wire length is

$$
L_{\text{wire}} = 9 + 32 + 4 = 45\ \text{bytes}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L_{\text{wire}}\) | encoded frame length | bytes |
| \(9\) | connection ID, sequence, status, and length | bytes |
| \(32\) | maximum payload | bytes |
| \(4\) | CRC-32C field | bytes |

The payload occupies bits 72 through 327, and the CRC occupies bits 328 through
359, written `359:328`. The CRC therefore starts at byte offset 41 in this
maximum-length frame, not at the fixed offset it has in the four-byte example.

#### Exercise 3 — Size the Sequence Epoch

At a 2 ms cycle the 24-bit epoch is

$$
T_{\text{epoch}} = 2^{24} \times 0.002 = 33{,}554.432\ \text{s}
= 9.3207\ \text{h}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{epoch}}\) | duration of one sequence epoch | s |
| \(2^{24}\) | sequence modulus | 1 |
| \(0.002\) | safety cycle time | s |

The design requirement compares the epoch with the process safety time plus the
maximum channel delay:

$$
T_{\text{pst}} + T_{\text{delay,max}} = 0.040 + 0.180 = 0.220\ \text{s}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{pst}}\) | process safety time | s |
| \(T_{\text{delay,max}}\) | maximum channel delay | s |

The 24-bit epoch is four orders of magnitude larger than 0.220 s, so the
inequality passes with a wide margin.

The 8-bit epoch is \(256 \times 0.002 = 0.512\) s, which is greater than
0.220 s and passes. The 6-bit epoch is \(64 \times 0.002 = 0.128\) s, which is
less than 0.220 s and fails. Only the 8-bit and 24-bit designs satisfy the
inequality; the 6-bit design is the Line 6 configuration with a slower cycle.

The minimum modulus follows from the strict inequality:

$$
M > \frac{T_{\text{pst}} + T_{\text{delay,max}}}{T_c}
  = \frac{0.220}{0.002} = 110.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(M\) | sequence modulus | 1 |
| \(T_{\text{pst}} + T_{\text{delay,max}}\) | required epoch | s |
| \(T_c\) | safety cycle time | s |

The smallest integer modulus is 111, which is not a power of two. Rounding up
to a whole number of bits gives \(2^7 = 128\), so seven bits are sufficient for
this channel.

With a 1.2 s maximum delay the requirement becomes \(0.040 + 1.2 = 1.24\) s.
The 8-bit epoch of 0.512 s now fails. The minimum modulus is
\(1.24/0.002 = 620\), which rounds up to \(2^{10} = 1024\), or ten bits. The
24-bit design still passes easily.

Increasing the cycle time rescues a narrow counter because the epoch is
\(M T_c\): doubling \(T_c\) doubles the time before the sequence repeats.
It is usually the wrong fix because it slows the safety function, lengthens
the reaction time, reduces diagnostic coverage, and may itself violate the
process safety time. It also weakens the watchdog's ability to detect a lost
frame promptly. The counter width should be chosen from the delay and the
process safety time, not the cycle time chosen to fit the counter.

#### Exercise 4 — Watchdog Boundary

The watchdog is armed at 1,000,000 µs with a 26 ms window, so the deadline is

$$
t_{\text{deadline}} = 1{,}000{,}000 + 26{,}000 = 1{,}026{,}000\ \mu s.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{\text{deadline}}\) | watchdog deadline | µs |
| \(1{,}000{,}000\) | arming timestamp | µs |
| \(26{,}000\) | watchdog window | µs |

At 1,025,000 µs the remaining time is \(1{,}026{,}000 - 1{,}025{,}000 = 1{,}000\)
µs, so the output is still trusted.

`expire(1,025,999)` returns success: the elapsed time is 25,999 µs, which is
less than 26,000 µs, and the watchdog remains armed. `expire(1,026,000)`
returns `BlackChannelError::watchdog_expired`: the elapsed time is exactly the
window, and the comparison is greater-than-or-equal. The deadline is the first
instant at which the output can no longer be trusted.

`kick(1,026,000)` also returns `watchdog_expired`, because a kick at the
deadline is a missed update, not a successful refresh. `kick(1,025,999)`
succeeds and moves the deadline to \(1{,}025{,}999 + 26{,}000 = 1{,}051{,}999\)
µs.

A frame arriving at 1,026,001 µs with a valid CRC and the expected sequence
passes every check inside `Sil3Validator`, because the validator and the
watchdog are separate objects. The application must gate the frame on the
watchdog: the watchdog has expired, so the safety function rejects the frame
with `BlackChannelError::watchdog_expired`. If the application instead calls
`kick(1,026,001)`, that call returns `watchdog_expired` and leaves the output
in the safe state.

The comparison is greater-than-or-equal because the deadline is exact. A
strict greater-than would grant one extra microsecond of trust after the
process safety time has already elapsed. The kick must follow validation so
that a frame with a bad CRC, a wrong identifier, or a stale sequence cannot
refresh the age bound. A watchdog kicked by any traffic measures liveness, not
freshness, which is exactly how the Line 6 drive stayed enabled while a stale
frame arrived between two live ones.

#### Exercise 5 — Restart and Replay

The validator accepts sequence 0, then sequence 1, so its last accepted value
is 1 and it is synchronized. The duplicate of sequence 1 has a forward delta of

$$
\Delta = (1 - 1) \bmod 2^{24} = 0.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\Delta\) | forward sequence delta | 1 |
| \(1\) | last accepted sequence | 1 |
| \(2^{24}\) | sequence modulus | 1 |

A delta of zero is a replay, so `validate` returns
`BlackChannelError::sequence_replay`, sets the state to `faulted`, and records
the error. The duplicate is not ignored: ignoring it would let a retry storm
look like healthy traffic.

While the validator is faulted, a frame with sequence 2 is rejected with
`BlackChannelError::state_invalid` before any field is examined. The faulted
state is the safety function's memory of the fault; it does not resynchronise
on the next plausible frame.

`restart(SafetyState::fail_operational)` returns
`BlackChannelError::state_invalid` and leaves the validator faulted, because
the caller has not presented evidence that the machine is safe.
`restart(SafetyState::fail_safe)` succeeds: the state returns to `idle`, the
last sequence is cleared, and the expected sequence is the configured
cold-start value, zero.

After that restart, a frame with sequence 5 is not the cold-start frame. The
validator has no accepted sequence yet, so it requires exactly the configured
initial value and returns `BlackChannelError::sequence_gap` for 5, latching
again. A following frame with sequence 0 then returns
`BlackChannelError::state_invalid`, because the validator is faulted. The
sender must restart its own sequence at zero, or both ends must follow a
defined cold-start procedure that agrees on the starting value; the receiver
must not adopt 5 merely because it arrived.

The tempting fix is to set the internal last sequence to 1 on restart, so that
sequence 2 is accepted as the successor. That reopens the Line 6 failure. The
receiver would be adopting a number from the old epoch as its trust anchor; a
delayed frame with sequence 2 from before the fault would look exactly like the
next fresh frame, which is the same aliasing that let sequence 0 follow 63. The
cold-start value is the only anchor that separates the epochs, and both
endpoints must return to it together.

### Chapter 36 — Industrial Wireless, BLE, LoRa

#### Exercise 1 — Connection Interval From the Deadline

**(a) Register units.** The connection interval is programmed in units of
1.25 ms, and the supervision timeout in units of 10 ms:

$$
N_{\text{ci}}=\frac{T_{\text{ci}}}{1.25\ \text{ms}},
\qquad
N_{\text{sup}}=\frac{T_{\text{sup}}}{10\ \text{ms}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{ci}}\) | connection interval | ms |
| \(N_{\text{ci}}\) | connection-interval register value | 1.25 ms |
| \(T_{\text{sup}}\) | supervision timeout | ms |
| \(N_{\text{sup}}\) | supervision-timeout register value | 10 ms |

A 30 ms interval is \(30/1.25=24\) units, inside the 6-to-3200 range. The
247-byte ATT MTU is the data-length-extension maximum, one notification per
event carries \(247-3=244\) application bytes, and the 1M packet time is

$$
B_{\text{pkt}}=1+4+2+(247+4)+3=261\ \text{bytes},
\qquad
T_{\text{pkt}}=\frac{8(261)}{1{,}000{,}000}=2.088\ \text{ms}.
$$

**(b) Worst-case latency.** The peripheral may skip \(L\) events, so the next
guaranteed opportunity is event \(L+1\):

$$
T_{\text{worst}}=(L+1)T_{\text{ci}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L\) | slave latency, skippable events | event |
| \(T_{\text{ci}}\) | connection interval, 30 ms | ms |
| \(T_{\text{worst}}\) | queue-to-transmit worst case | ms |

| \(L\) | \((L+1)\) | \(T_{\text{worst}}\) | Against 120 ms |
|--:|--:|--:|:--|
| 0 | 1 | 30 ms | meets |
| 1 | 2 | 60 ms | meets |
| 2 | 3 | 90 ms | meets |
| 3 | 4 | 120 ms | meets exactly |
| 4 | 5 | 150 ms | misses by 30 ms |

At latency zero the worst case is \(1\times30=30\) ms; at latency four it is
\(5\times30=150\) ms. The largest legal latency is

$$
L_{\max}=\left\lfloor\frac{D}{T_{\text{ci}}}\right\rfloor-1
=\left\lfloor\frac{120}{30}\right\rfloor-1=3.
$$

Latency three is legal only because the deadline is inclusive in
`meets_deadline()`: \(4\times30=120\) ms is not greater than 120 ms. It leaves
no room for the 2.088 ms packet, so a deployment should use latency two.

**(c) Minimum supervision timeout.** The Core specification requires the
timeout to be strictly greater than twice the worst-case latency, and the value
must land on the 10 ms grid:

$$
T_{\text{sup}}>2(L+1)T_{\text{ci}},
\qquad
T_{\text{sup,min}}=10\ \text{ms}\left\lceil
\frac{2T_{\text{worst}}}{10\ \text{ms}}\right\rceil
\ \text{plus one unit if the quotient is exact}.
$$

At \(L=3\), \(2T_{\text{worst}}=240\) ms, so 240 ms is illegal and the first
legal grid value is 250 ms (25 units). At \(L=2\), the same floor is 180 ms and
190 ms (19 units) is the first legal value.

**(d) Application throughput.** Only the ATT payload counts, and the interval,
not the event duration, is the period:

$$
\text{Throughput}=\frac{8N(M-3)}{T_{\text{ci}}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(N\) | packets per connection event, one | packet |
| \(M\) | ATT MTU, 247 | byte |
| \(M-3\) | notification payload | byte |
| \(T_{\text{ci}}\) | connection interval, 0.030 | s |

$$
\text{Throughput}=\frac{8(1)(244)}{0.030}
=65{,}066.67\ \text{bit/s}.
$$

The header returns 65,066 bit/s because the final division is integer.

**(e) Repeat at 45 ms for a 100 ms deadline.** The interval is 36 units. The
largest latency is

$$
L_{\max}=\left\lfloor\frac{100}{45}\right\rfloor-1=2-1=1,
$$

so \(T_{\text{worst}}=2\times45=90\) ms. Latency two would give
\(3\times45=135\) ms and miss. The supervision floor is \(2\times90=180\) ms,
so the first legal grid value is 190 ms. The original latency three gives
180 ms and misses the deadline, and its 300 ms timeout is below the 360 ms
floor.

The deployable configuration depends on the binding requirement. For the
100 ms deadline at 45 ms, use latency one and a 190 ms or longer timeout; the
application throughput stays at

$$
\frac{8(244)}{0.045}=43{,}377.78\ \text{bit/s}
\approx43.4\ \text{kbit/s}.
$$

For the 120 ms requirement, use 30 ms with latency two, not three: the worst
case is 90 ms, the supervision floor is 180 ms, and the throughput is
65.1 kbit/s. Latency three meets 120 ms on paper but consumes the entire
deadline before the packet is transmitted.

#### Exercise 2 — Time on Air Across Spreading Factors

**(a) Symbol time.** The chirp spans \(2^{SF}\) chips at the configured
bandwidth:

$$
T_{\text{sym}}=\frac{2^{SF}}{BW}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(SF\) | spreading factor, 7 through 12 | bit |
| \(BW\) | bandwidth, 125, 250, or 500 | Hz |
| \(T_{\text{sym}}\) | one symbol period | µs |

At 125 kHz, SF7 is \(128/125{,}000=1.024\) ms, SF9 is
\(512/125{,}000=4.096\) ms, and SF12 is \(4096/125{,}000=32.768\) ms. At
250 kHz, SF9 is \(512/250{,}000=2.048\) ms.

**(b) Payload symbols.** With \(PL=24\), an explicit header, CRC on, and
coding rate \(CR\) (1 through 4 for 4/5 through 4/8), the Semtech count is

$$
n_{\text{payload}}=8+\max\left(\left\lceil
\frac{8PL-4SF+28+16-0}{4(SF-2\,\mathrm{DE})}\right\rceil(CR+4),\,0\right).
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(PL\) | payload length, 24 | byte |
| \(CR\) | coding-rate field, 2 for 4/6 | 1 |
| \(\mathrm{DE}\) | low-data-rate optimization flag | 1 |
| \(n_{\text{payload}}\) | payload symbols including header | symbol |

The numerator is \(8(24)-4SF+28+16=236-4SF\). For SF7 it is 208 over a
denominator of 28, for SF9 it is 200 over 36, and for SF12 with DE it is 188
over 40:

| Configuration | \(T_{\text{sym}}\) | Numerator | Denominator | \(\lceil\cdot\rceil\) | \(CR+4\) | \(n_{\text{payload}}\) |
|:--|--:|--:|--:|--:|--:|--:|
| SF7, 125 kHz | 1.024 ms | 208 | 28 | 8 | 6 | \(8+48=56\) |
| SF9, 125 kHz | 4.096 ms | 200 | 36 | 6 | 6 | \(8+36=44\) |
| SF12, 125 kHz | 32.768 ms | 188 | 40 | 5 | 6 | \(8+30=38\) |
| SF9, 250 kHz | 2.048 ms | 200 | 36 | 6 | 6 | \(8+36=44\) |

SF12 is the only row with \(\mathrm{DE}=1\), because its symbol time exceeds
the 16 ms threshold. SF9 at 250 kHz has a 2.048 ms symbol and therefore no
low-data-rate optimization.

**(c) Time on air.** The frame adds eight preamble symbols and the 4.25-symbol
sync and start-of-frame delimiter:

$$
T_{\text{on}}=(N_{\text{pre}}+4.25+n_{\text{payload}})T_{\text{sym}},
\qquad N_{\text{pre}}=8.
$$

| Configuration | Symbols in frame | \(T_{\text{on}}\) | 1 percent interval |
|:--|--:|--:|--:|
| SF7, 125 kHz | \(8+4.25+56=68.25\) | 69,888 µs | 6,988,800 µs |
| SF9, 125 kHz | \(8+4.25+44=56.25\) | 230,400 µs | 23,040,000 µs |
| SF12, 125 kHz | \(8+4.25+38=50.25\) | 1,646,592 µs | 164,659,200 µs |
| SF9, 250 kHz | \(8+4.25+44=56.25\) | 115,200 µs | 11,520,000 µs |

The arithmetic is \(68.25(1{,}024)=69{,}888\) µs,
\(56.25(4{,}096)=230{,}400\) µs,
\(50.25(32{,}768)=1{,}646{,}592\) µs, and
\(56.25(2{,}048)=115{,}200\) µs. The duty-cycle interval is
\(T_{\text{on}}/0.01\).

**(d) Ratio and 60 s fit.** The SF12-to-SF7 airtime ratio is

$$
\frac{1{,}646{,}592}{69{,}888}=23.56.
$$

A 60 s report is legal only when the 1 percent interval is below 60 s. SF7 at
6.99 s, SF9 at 23.04 s, and SF9 at 250 kHz at 11.52 s all fit. SF12 at
164.66 s does not: it would permit one report every 2.74 minutes, not every
minute.

**(e) Effect of the low-data-rate term.** Without DE, SF12 would use a
denominator of \(4SF=48\), giving \(\lceil188/48\rceil=4\), so
\(n_{\text{payload}}=8+4(6)=32\) and
\(T_{\text{on}}=44.25(32{,}768)=1{,}449{,}984\) µs. The DE term changes the
block count to 5 and the frame to 1,646,592 µs, 13.6 percent longer. The other
three rows are unaffected because their symbol times are below 16 ms. A
calculator that omits DE therefore underpredicts the exact configuration used
at the longest range.

#### Exercise 3 — Duty Cycle and Uplink Budget

**(a) Twenty-byte SF9 frame.** With \(PL=20\), CR 4/5, eight preamble symbols,
explicit header, and CRC on, the payload numerator is
\(160-36+28+16=168\). The denominator is 36, so the ceiling is 5 and

$$
n_{\text{payload}}=8+5(5)=33,
\qquad
T_{\text{on}}=(8+4.25+33)(4{,}096)=185{,}344\ \mu\text{s}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(PL\) | payload length, 20 | byte |
| \(CR\) | coding-rate field, 1 for 4/5 | 1 |
| \(T_{\text{on}}\) | time on air | µs |
| \(\eta\) | duty cycle, 0.01 | 1 |
| \(T_{\text{next}}\) | minimum interval between uplink starts | µs |

**(b) Duty-cycle interval and rate.** The transmitter may be on for at most
one percent of the time:

$$
T_{\text{next}}\ge\frac{T_{\text{on}}}{\eta}
=\frac{185{,}344}{0.01}=18{,}534{,}400\ \mu\text{s}
=18.5344\ \text{s}.
$$

The header applies a ceiling division, so the returned value is exactly
18,534,400 µs. The maximum whole-frame rate is

$$
\frac{3{,}600{,}000{,}000}{18{,}534{,}400}=194.23,
$$

so 194 uplinks per hour. The fractional part cannot be used because a frame
started at the end of the hour would finish in the next one.

**(c) One report every ten minutes.** The report period is 600 s, and the
airtime per report is 0.185344 s:

$$
\eta_{\text{used}}=\frac{0.185344}{600}=0.0003089=0.0309\ \text{percent}.
$$

Over a day there are \(86{,}400/600=144\) reports, consuming
\(144(0.185344)=26.689536\) s. The daily 1 percent budget is
\(0.01(86{,}400)=864\) s, so the reports use 3.09 percent of the budget and
leave 837.31 s for joins, downlinks, and retries.

**(d) Fifty-one-byte frame.** The numerator becomes
\(8(51)-36+28+16=416\), the denominator stays 36, and the ceiling is
\(\lceil11.556\rceil=12\):

$$
n_{\text{payload}}=8+12(5)=68,
\qquad
T_{\text{on}}=(8+4.25+68)(4{,}096)=328{,}704\ \mu\text{s}.
$$

The minimum interval is 32.8704 s. A 60 s report is legal because
\(60>32.8704\), and the duty cycle used is
\(0.328704/60=0.005478=0.548\) percent. It is larger than the 20-byte case but
still inside one percent.

**(e) Daily frame count.** The daily budget in microseconds is 864,000,000.
Dividing by 185,344 gives

$$
\frac{864{,}000{,}000}{185{,}344}=4{,}661.60.
$$

Only 4,661 whole frames fit. Their airtime is
\(4{,}661(0.185344)=863.888384\) s, leaving 111.616 ms. A 4,662nd frame would
raise the total to 864.073728 s, exceeding the budget by 73.728 ms. The
integer rule is floor, not round.

#### Exercise 4 — Link Budget and Maximum Range

**(a) Power budget.** The link closes with fade margin \(M\) when

$$
P_t+G_t+G_r-L_c-L(d)-M\ge S,
$$

so the budget available for path loss is

$$
B=P_t+G_t+G_r-L_c-S-M.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(P_t\) | transmit power, 14 | dBm |
| \(G_t,G_r\) | antenna gains, 2 each | dBi |
| \(L_c\) | cable and connector loss, 1 | dB |
| \(S\) | receiver sensitivity, −129 | dBm |
| \(M\) | fade margin, 10 | dB |
| \(B\) | budget available for path loss | dB |

$$
B=14+2+2-1-(-129)-10=136\ \text{dB}.
$$

The reference loss at one metre is \(L_0=31\) dB, so the budget above the
reference is \(136-31=105\) dB. The header's `budget_db()` returns 136; the
range search subtracts the reference internally.

**(b) Maximum range.** The log-distance model is

$$
L(d)=L_0+10n\log_{10}\left(\frac{d}{d_0}\right),
\qquad d_0=1\ \text{m},
$$

and the largest distance that still closes is

$$
d_{\max}=d_0\,10^{\frac{B-L_0}{10n}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L_0\) | reference loss at one metre, 31 | dB |
| \(n\) | path-loss exponent, 2.75 | 1 |
| \(d_{\max}\) | maximum range | m |

With \(n=2.75\):

$$
d_{\max}=10^{\frac{105}{27.5}}=10^{3.81818}=6{,}579\ \text{m}.
$$

The integer search returns 6,580 m because it evaluates the fixed-point loss
at each metre and accepts the largest loss that does not exceed 136 dB. At
\(n=3.5\) the same budget gives

$$
d_{\max}=10^{\frac{105}{35}}=10^{3}=1{,}000\ \text{m}.
$$

The exponent is the whole difference between a 6.6 km link and a 1 km link.

**(c) BLE range.** For 0 dBm, 0 dBi antennas, no cable loss, −95 dBm
sensitivity, 10 dB fade margin, and a 40 dB reference loss,

$$
B=0+0+0-0-(-95)-10=85\ \text{dB},
\qquad B-L_0=45\ \text{dB}.
$$

With \(n=2.5\):

$$
d_{\max}=10^{\frac{45}{25}}=10^{1.8}=63\ \text{m}.
$$

This is a free-space-aisle figure. A body or a rack in the path raises the
exponent and can halve the range.

**(d) Six dB of wall loss.** A wall subtracts 6 dB from the budget before the
path:

$$
d_{\max}=10^{\frac{105-6}{27.5}}=10^{3.6}=3{,}981\ \text{m}.
$$

The 10 km requirement does not close. At 10 km the path loss is
\(31+27.5\log_{10}(10{,}000)=31+110=141\) dB, while the budget is 136 dB, a
5 dB deficit. Equivalently, the received power is \(17-141=-124\) dBm, but
the required level is \(-129+10=-119\) dBm. The link is 5 dB short before the
wall and 11 dB short after it.

**(e) Raising the spreading factor.** SF12 sensitivity is −137 dBm, 8 dB better
than SF9, so \(B=144\) dB and \(B-L_0=113\) dB:

$$
d_{\max}=10^{\frac{113}{27.5}}=10^{4.10909}=12{,}856\ \text{m}.
$$

The 10 km link now closes with \(144-141=3\) dB of budget remaining beyond the
10 dB fade margin. The cost is airtime: a 20-byte SF12 frame occupies
1.318912 s, so the 1 percent interval is 131.8912 s. A ten-minute report still
fits, using \(1.318912/600=0.2198\) percent of the time. The 8 dB gain in
sensitivity is paid for with a 7.1-fold increase in airtime; the design must
carry both sides of that exchange.

#### Exercise 5 — Debugging a Latency Regression

**(a) The off-by-one error.** The implementation computes

$$
T_{\text{bug}}=L\,T_{\text{ci}}=4(30)=120\ \text{ms},
$$

which is one interval too short. The peripheral may skip four consecutive
events, so its next guaranteed opportunity is event five:

$$
T_{\text{worst}}=(L+1)T_{\text{ci}}=5(30)=150\ \text{ms}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L\) | slave latency, 4 | event |
| \(T_{\text{ci}}\) | connection interval, 30 | ms |
| \(T_{\text{bug}}\) | defective latency calculation | ms |
| \(T_{\text{worst}}\) | correct worst-case latency | ms |

The bug turns a 150 ms worst case into a 120 ms result and lets a 140 ms
deadline pass. The defect is not a rounding error; it omits the event in which
the peripheral must listen.

**(b) Largest legal latency.** For \(D=140\) ms,

$$
L_{\max}=\left\lfloor\frac{140}{30}\right\rfloor-1=4-1=3.
$$

Latency three gives \(4(30)=120\) ms and fits; latency four gives 150 ms and
misses. The configured latency four is therefore illegal for the deadline even
though it passes the field-range check, because the range check only asks
whether \(L\le499\).

**(c) Supervision timeout.** With latency four, the floor is
\(2(150)=300\) ms. The requirement is strict, so the first legal 10 ms grid
value is 310 ms (31 units). The configured 250 ms is illegal: it is below both
the 300 ms floor and even the 240 ms floor that latency three would require.

If the latency is reduced to three, the floor becomes \(2(120)=240\) ms and
the existing 250 ms timeout becomes legal. The timeout must be recomputed
whenever the latency or interval changes; it is not an independent field.

**(d) Throughput.** Throughput does not depend on slave latency:

$$
\text{Throughput}=\frac{8N(M-3)}{T_{\text{ci}}}
=\frac{8(1)(244)}{0.030}=65{,}066\ \text{bit/s}.
$$

Correcting the latency from four to three changes neither the payload nor the
interval, so the rate remains 65,066 bit/s. The correction buys deadline
margin, not bandwidth. A rate change requires a different interval, MTU, or
packet count.

**(e) Validation order and expected errors.** `meets_deadline()` calls
`validate()` first. With the original 250 ms timeout and the correct 150 ms
worst case, the timeout check fails before the deadline check, so the returned
error is `WirelessError::timeout_range`. To observe the deadline failure, the
timeout must first be raised to at least 310 ms; then
`meets_deadline(140000)` returns `WirelessError::deadline_missed`.

| Call | Configuration | Expected result |
|:--|:--|:--|
| `validate()` | 250 ms timeout, latency 4 | `timeout_range` |
| `validate()` | 310 ms timeout, latency 4 | success |
| `meets_deadline(140000)` | 310 ms timeout, latency 4 | `deadline_missed` |
| `max_slave_latency_for(140000)` | 310 ms timeout, latency 4 | 3 |

**(f) Regression check.** The test must assert the value, the error, and the
boundary, so a return to \(L\,T_{\text{ci}}\) fails all three:

```cpp
using namespace embedded;
using namespace embedded::proto::wireless;

BleLinkScheduler scheduler{};
scheduler.connection_interval_units = 24u;   // 30 ms
scheduler.slave_latency = 4u;
scheduler.supervision_timeout_units = 31u;   // 310 ms
scheduler.att_mtu = 247u;
scheduler.packets_per_event = 1u;
scheduler.phy = BlePhy::le_1m;

CHECK(scheduler.worst_case_latency_us() == 150000u);
const auto late = scheduler.meets_deadline(140000u);
CHECK(!late.has_value());
CHECK(late.error() == WirelessError::deadline_missed);
CHECK(scheduler.max_slave_latency_for(140000u).value() == 3u);

scheduler.supervision_timeout_units = 30u;   // 300 ms, equality is illegal
CHECK(!scheduler.validate().has_value());
CHECK(scheduler.validate().error() == WirelessError::timeout_range);
```

The first check pins \((L+1)T_{\text{ci}}\). The next three pin the deadline
decision, the exact error, and the largest latency. The final two pin the
strict supervision inequality: 300 ms equals \(2T_{\text{worst}}\) and must be
rejected, so an implementation that uses `>=` fails. Together they catch the
off-by-one, the wrong error value, and the equality boundary.

### Chapter 37 — Protocol Gateways, Digital Twin

#### Exercise 1 — The selector space

A masked selector matches every key whose significant bits agree with the key field. With an 11-bit CAN identifier, let \(s\) be the number of mask bits set inside those 11 bits. The number of selected identifiers is:

$$
N_{\text{sel}} = 2^{\,11 - s}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(N_{\text{sel}}\) | identifiers selected by the route | 1 |
| \(11\) | identifier width of classical CAN and CAN FD | bit |
| \(s\) | mask bits set within the 11-bit field | bit |

For `0x7FF` the mask is eleven ones, so \(s = 11\) and \(N_{\text{sel}} = 2^{0} = 1\): the route selects only `0x123`. For `0x700` the mask has three ones in bits 10:8, so \(s = 3\) and \(N_{\text{sel}} = 2^{8} = 256\): the route selects `0x100` through `0x1FF`. The same arithmetic explains why a mask of zero is a wildcard: \(s = 0\) and all 2 048 identifiers match.

The matrix footprint is the sum of the port array, the route array, and the counters:

$$
M = 8 \times 12 + 16 \times 24 + 2 \times 8
  = 96 + 384 + 16
  = 496\ \text{B}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(M\) | matrix state | B |
| \(8\) | port capacity | ports |
| \(12\) | bytes per port entry | B |
| \(16\) | route capacity | routes |
| \(24\) | bytes per route entry | B |
| \(8\) | bytes per `usize` counter on the 64-bit host | B |

The table holds at most sixteen routes at a time, but the selector space per ingress port is four protocols times \(2^{32}\) keys times the mask and length window, so the table is a cache of configured routes, not an enumeration of the space. A duplicate `(ingress, selector)` pair is rejected because first-match would make the second entry unreachable. Keeping it would consume a slot and, worse, make the configuration look as if two egress ports were in service when only one is.

#### Exercise 2 — Ring sizing at the peak minute

The offered load is \(\rho = \lambda S = 0.211\). The ring is a finite-capacity single server, so the stationary probability that \(n\) descriptors are present is:

$$
p_n = \frac{(1-\rho)\rho^n}{1-\rho^{N+1}},
\qquad n = 0, \ldots, N
$$

An arrival is lost when all \(N\) places are occupied, so the blocking probability is \(p_N\):

$$
B_N = \frac{(1-\rho)\rho^N}{1-\rho^{N+1}}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(B_N\) | blocking probability of an \(N\)-slot ring | 1 |
| \(N\) | ring capacity in descriptors | 1 |
| \(\rho\) | offered load \(\lambda S\) | 1 |

Evaluating at \(\rho = 0.211\) gives \(B_8 = 3.0998 \times 10^{-6}\), \(B_9 = 6.5406 \times 10^{-7}\), \(B_{12} = 6.1442 \times 10^{-9}\), \(B_{13} = 1.2964 \times 10^{-9}\), and \(B_{14} = 2.7355 \times 10^{-10}\). In the chapter's integer unit, which reports parts per billion and truncates below one, those are 3 099 ppb, 654 ppb, 6 ppb, 1 ppb, and 0 ppb.

The smallest ring below 1 ppm is therefore nine slots, because eight slots give 3.099 ppm. The smallest ring below 1 ppb is fourteen slots, because thirteen slots still give 1.296 ppb and fourteen give 0.274 ppb, which the integer unit reports as zero.

The worst-case wait in each ring is \((N-1)S\) with \(S = 11\) µs:

| Ring | Loss (ppb) | Worst wait (µs) | Total with 384 + 2 + 11 (µs) | Against 500 µs |
|:--|:--|:--|:--|:--|
| 8 | 3 099 | 77 | 474 | fits, 26 µs spare |
| 9 | 654 | 88 | 485 | fits, 15 µs spare |
| 13 | 1 | 132 | 529 | misses by 29 |
| 14 | 0 (below 1) | 143 | 540 | misses by 40 |

The nine-slot ring meets both the 1 ppm loss target and the 500 µs deadline. The fourteen-slot ring meets the 1 ppb target and misses the deadline by 40 µs. As in the chapter, the correct answer is to change a term rather than to round: shortening the routing tick to 64 µs drops the ingress term from \(3 \times 128 = 384\) µs to \(3 \times 64 = 192\) µs, and the fourteen-slot budget becomes 192 + 2 + 143 + 11 = 348 µs, with 152 µs to spare. The lesson is that ring capacity and the routing period are a single design variable; choosing the ring after freezing the tick is how a gateway ends up with a loss target it cannot meet.

The model is conservative. The real ring serves a fixed-length message, and deterministic service queues less than exponential service at the same load, so \(B_N\) upper-bounds the loss of the M/D/1/N ring. A capacity that passes this test is safe for the ring the chapter builds.

#### Exercise 3 — Decode a descriptor word

The descriptor is four little-endian 32-bit words. The fields are extracted by mask and shift:

$$
b = w_2 \wedge \text{0xFFFF}, \qquad
o = \left(w_2 \gg 16\right) \wedge \text{0xFFFF}
$$

$$
l = w_3 \wedge \text{0xFFFF}, \qquad
s = \left(w_3 \gg 16\right) \wedge \text{0xFF}, \qquad
p = w_3 \gg 24
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(b\) | arena slot index | 1 |
| \(o\) | byte offset inside the slot | B |
| \(l\) | payload length | B |
| \(s\) | source port | 1 |
| \(p\) | protocol code | 1 |
| \(w_2, w_3\) | descriptor words 2 and 3 | 1 |

Applying the layout to the given words:

| Word | Value | Field | Decoded |
|:--|:--|:--|:--|
| 0 | `0x00002710` | `timestamp_us` | 10 000 µs |
| 1 | `0x00000123` | `key` | 291, the CAN identifier `0x123` |
| 2 | `0x00800005` | `buffer_index` | 5 |
| 2 | `0x00800005` | `offset` | 128 B |
| 3 | `0x00030040` | `length` | 64 B |
| 3 | `0x00030040` | `source_port` | 3 |
| 3 | `0x00030040` | `protocol` | 0, `can_fd` |

The range check is \(128 + 64 = 192 \le 2048\), so the descriptor stays inside the 2 KiB slot; the arena index 5 is below 32; the length 64 is within the CAN FD profile's maximum. Under the reference port map, port 3 is a Modbus TCP egress, so `ingress()` returns `bad_port`: the range, slot, and length checks all pass, but the direction gate rejects the descriptor first. It would pass only if port 3 were configured as a CAN FD ingress.

A consumer must never modify `timestamp_us` or `source_port`. The timestamp is the evidence of when the payload entered the gateway; rewriting it destroys the age bound and lets a stale frame masquerade as fresh. The source port is the evidence of provenance; rewriting it makes a drop counter attribute loss to the wrong channel. Both fields are written once, at ingress, and are read-only for the rest of the descriptor's life.

#### Exercise 4 — The shadowed route

Route A has key `0x120` and mask `0x7F0`, so it selects every identifier whose bits 10:4 equal `0x12`, which is `0x120` through `0x12F`. Route B has key `0x123` and mask `0x7FF`, so it selects only `0x123`. Because the mask of B covers every bit that the mask of A covers, the match set of B is a subset of the match set of A:

$$
\left\{k : k \wedge m_B = k_B \wedge m_B\right\}
\subseteq
\left\{k : k \wedge m_A = k_A \wedge m_A\right\}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(k\) | candidate identifier | 1 |
| \(m_A, m_B\) | route masks | 1 |
| \(k_A, k_B\) | route keys | 1 |

The truth table for the eleven identifier bits makes the containment visible:

| Identifier bits | A mask `0x7F0` | B mask `0x7FF` |
|:--|:--|:--|
| 10:4 | 1 | 1 |
| 3:0 | 0 | 1 |

A frame with key `0x123` matches both entries, and first-match returns A. Because B selects only that one identifier, no key ever reaches B. The entry is dead configuration.

The host test adds A and then B, routes a descriptor with key `0x123`, and asserts that the returned egress port is A's. B selects only that key, so changing B's egress port changes no route result. With the fix in `add_route()`, the second insertion returns `duplicate_route` instead, and the test asserts that error.

The subset test is: B is contained in A when `(m_B & m_A) == m_A`, `(k_B & m_A) == (k_A & m_A)`, and B's length window lies inside A's. With the values above, `0x7FF & 0x7F0 = 0x7F0`, and `0x123 & 0x7F0 = 0x120 = 0x120 & 0x7F0`, so B is rejected. When both selectors are legitimate and must coexist, the specific selector is inserted first and the broad one second; the broad entry then acts as the fallback for every key the specific entry did not claim. Reversing that order is exactly the bug this exercise removes.

#### Exercise 5 — A stale twin alarm

The age check rejects a sample when its age exceeds the maximum, so the number of cycles that still pass is the floor of the ratio:

$$
n_{\text{fresh}} = \left\lfloor \frac{A_{\max}}{T_{\text{cycle}}} \right\rfloor
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(n_{\text{fresh}}\) | publish cycles before the sample is stale | 1 |
| \(A_{\max}\) | maximum accepted age | µs |
| \(T_{\text{cycle}}\) | publish cycle | µs |

At \(A_{\max} = 50\,000\) µs and \(T_{\text{cycle}} = 1\,000\) µs, \(n_{\text{fresh}} = 50\). The sample taken at \(t = 0\) is accepted at exactly 50 000 µs and rejected at the next publish, 51 000 µs. At a 2 ms cycle the same wall-clock bound gives \(n_{\text{fresh}} = 25\), and the sample is rejected at 52 000 µs.

The divergence crossing time is the limit divided by the drift rate:

$$
t_{\text{cross}} = \frac{D_{\max}}{\dot{D}}
= \frac{200}{72.3}
= 2.77\ \text{s}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{\text{cross}}\) | time from stall to divergence alarm | s |
| \(D_{\max}\) | divergence limit | mN·m |
| \(\dot{D}\) | observed drift rate | mN·m/s |

The freshness alarm fires at 50 ms and the divergence alarm at 2.77 s, so the consumer has two independent detectors and the earlier one wins by a factor of 55. The first raises `timestamp_stale`; the second raises `twin_diverged`. On `timestamp_stale` the consumer publishes the last value with a Bad quality code and the timestamp of the last good sample, raises a diagnostic event, and holds the control output at its last safe value. On `twin_diverged` the twin must be re-seeded from the plant, not blended, because a slow blend carries the fault forward.

The alarm belongs in the consumer for two reasons. The deadline is a property of the consumer's loop, not of the publisher's cycle, so only the consumer can decide what "too old" means for its decision. And the drop that caused the stall may have happened downstream of the publisher, in the egress ring or on the wire, so the publisher can correctly believe it sent a value that the consumer never received. The consumer is the only party that can compare the timestamp it holds with the clock it trusts.
