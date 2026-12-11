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