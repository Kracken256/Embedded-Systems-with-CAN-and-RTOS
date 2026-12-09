### Chapter 13 — Fault Confinement, Gatekeeper

The five exercises are worked in the order they appear in the chapter. Each
solution states the computation, the result, and the engineering consequence.
The notation follows the chapter: \(t_{\text{bit}}\) is the nominal bit time,
\(t_{\text{rec}}\) the recovery sequence, \(t_k\) the back-off delay, and
\(t_{\text{quiet}}\) the fresh quiet window.

#### Exercise 1 — Counter trajectory and the 1/9 threshold

With a failure probability \(e\) per transmit attempt, a failure adds 8 and a
success subtracts 1. The expected change is

$$
\Delta \mathrm{TEC} = 8e - (1 - e) = 9e - 1.
$$

At \(e = 0.125\),

$$
\Delta \mathrm{TEC} = 9 \cdot 0.125 - 1 = 1.125 - 1 = +0.125
$$

counts per attempt. The counter drifts upward. The equilibrium is

$$
9e - 1 = 0 \quad\Longrightarrow\quad e = \frac{1}{9} = 0.1111,
$$

so 11.11 percent is the boundary between a counter that decays and a counter
that climbs. At \(e = 0.10\),

$$
\Delta \mathrm{TEC} = 0.9 - 1 = -0.1
$$

counts per attempt. The counter drifts toward zero, so the node is not confined;
it is merely losing one frame in ten. Fault confinement protects the bus, not
the application's message stream, and a 10 percent loss rate is still a
functional defect even though it never reaches bus-off.

With a persistent fault, every attempt fails, and after \(n\) attempts

$$
\mathrm{TEC}_n = \min(8n, 256).
$$

The passive threshold is crossed when \(8n > 127\), so \(n = 16\). The bus-off
threshold is crossed when \(8n > 255\), so \(n = 32\). At a 2 ms frame period
the time is \(32 \cdot 2 = 64\) ms, and the counter reaches 128 after 32 ms.
The 8:1 gain is what makes this fast: a 1:1 counter would need 256 failures for
bus-off, and a 1:1 decrement would let a single success undo a failure.

The probabilistic case is different from the persistent case. At \(e = 0.125\),
the probability of 32 consecutive failures is

$$
0.125^{32} = 2^{-96} \approx 1.26 \times 10^{-29},
$$

so a run of 32 failures is not the mechanism. The mechanism is the positive
drift. A rough first-passage estimate is \(256 / 0.125 = 2048\) attempts, or
4.1 s at 2 ms per attempt; the variance is large because the steps are +8 and
-1, but the order of magnitude shows why a 12.5 percent error rate is a
confinement problem on a seconds scale, not a 64 ms scale. The exact time
depends on the error correlation; a bursty fault reaches bus-off much faster
than an independent one.

The receive counter follows the same 8:1 rule but saturates at 128, so it can
make the node error-passive and cannot make it bus-off. The first-success rule
takes a receiver from 128 to 127 in one step, then subtracts 1 per success.
Starting at 128, the number of successful receptions to reach zero is

$$
1 + 127 = 128
$$

successes: the first sets 127, and the remaining 127 decrement one at a time.
At one reception per 2 ms that is 256 ms, but the count is in receptions, not
time, because a busy receiver may see several frames per period.

| Quantity | Value | Unit |
|:--|--:|:--|
| \(\Delta \mathrm{TEC}\) at \(e = 0.125\) | +0.125 | count per attempt |
| \(\Delta \mathrm{TEC}\) at \(e = 0.10\) | -0.1 | count per attempt |
| equilibrium error rate | 0.1111 | 1 |
| failures to error-passive | 16 | attempt |
| failures to bus-off | 32 | attempt |
| time to bus-off, 2 ms period | 64 | ms |
| consecutive-failure probability at \(e = 0.125\) | \(1.26 \times 10^{-29}\) | 1 |
| successes from `REC` 128 to 0 | 128 | reception |

#### Exercise 2 — Decoding `ECR` and `PSR`

`ECR = 0x0000_817F` has bit 15 set, so `RP = 1`. Bits 14:8 are
`0x7F = 127`, and bits 7:0 are `0x7F = 127`. Bits 23:16 are zero, so
`CEL = 0`. The receive counter has reached 128, which is why `RP` is set; the
7-bit `REC` field saturates at 127 and cannot show the 128. The transmit
counter is 127, which is exactly at the passive boundary and not above it. The
node is therefore error-passive because of the receiver, not the transmitter:

$$
\mathrm{REC} = 128 > 127, \qquad \mathrm{TEC} = 127 \not> 127.
$$

`PSR = 0x0000_0071` is `0b0111_0001`. The fields are:

| Field | Bits | Value | Meaning |
|:--|:--|--:|:--|
| `LEC[2:0]` | 2:0 | 1 | stuff error, the last bus event |
| `ACT[1:0]` | 4:3 | 2 | receiver |
| `EP` | 5 | 1 | error-passive |
| `EW` | 6 | 1 | error warning, at least one counter ≥ 96 |
| `BO` | 7 | 0 | not bus-off |
| `DLEC[2:0]` | 10:8 | 0 | no data-phase error since the last read |
| `TDCV[6:0]` | 22:16 | 0 | no secondary sample point measured |

The two registers agree: `EP = 1` and `BO = 0`. The `EW` bit is set because
`REC = 128` is above the warning level of 96, which is a separate threshold from
the passive level and is often the first indication in a log. The last error is
a stuff error, not a bit error; that is a clue about the physical layer, but it
is not the counter state.

After one successful reception, the first-success rule sets `REC` from 128 to
127 in one step. `TEC` stays at 127. Both counters are now at 127, so the node
returns to error-active:

$$
\mathrm{ECR} = 0x0000\_7F7F, \qquad RP = 0.
$$

The change is dramatic and fragile: one good frame moves the node from passive
to active, and one subsequent transmit error moves it back:

$$
\mathrm{TEC} = 127 + 8 = 135,
\qquad
\mathrm{ECR} = 0x0000\_7F87,
\qquad
\text{error-passive again}.
$$

A driver that reads only the `REC` field sees 127 in both the first and the
second register and concludes "active" in the first case. The correct decode is
the pair `(RP, REC)`: `RP = 1` means the internal counter has reached 128, and
the field is a saturated view, not the whole value. This is why the chapter's
test checks `RP`-equivalent state through `rec()` and `state()`, not through a
single 7-bit comparison.

The reset value `0x0000_0707` is often misread as "error code 7". It is
`LEC = 7` and `DLEC = 7`, and code 7 in both fields means "no event since the
last read". The `LEC` field is set-on-read: a read of `PSR` reinitializes it to
7, so 7 is the absence of a recorded event, not an error type. A diagnostic
that logs the reset value as a fault will report an error on every healthy
boot. The correct interpretation is the pair `(BO, EP, EW, LEC)` together with
`ECR`; a single field is never the state.

#### Exercise 3 — Ladder and rejoin latency at 250 kbit/s

At 250 kbit/s, \(t_{\text{bit}} = 4\,\mu\text{s}\). The ladder is

$$
t_k = \min(1408 \cdot 2^k,\ 45056)\, t_{\text{bit}}.
$$

| \(k\) | Bits | Milliseconds at 250 kbit/s | Note |
|--:|--:|--:|:--|
| 0 | 1408 | 5.632 | one recovery window |
| 1 | 2816 | 11.264 | first repeat |
| 2 | 5632 | 22.528 | |
| 3 | 11264 | 45.056 | |
| 4 | 22528 | 90.112 | |
| 5 | 45056 | 180.224 | ceiling |
| 6 | 45056 | 180.224 | clamped; unclamped would be 360.448 |

The concurrent model gives

$$
t_{\text{rejoin}}(5)
= \max(1408,\ 45056) + 11
= 45067\, t_{\text{bit}}
= 180.268\ \text{ms}.
$$

The serialized model, which holds `INIT` for the back-off and then runs the
recovery, gives

$$
t_{\text{rejoin}}(5)
= 1408 + 45056 + 11
= 46475\, t_{\text{bit}}
= 185.9\ \text{ms}.
$$

Both fit a 250 ms axis watchdog at 250 kbit/s. At 125 kbit/s,
\(t_{\text{bit}} = 8\,\mu\text{s}\), so the same 45067 bits become 360.536 ms,
and the serialized form becomes 371.8 ms. The watchdog now trips before the
node can rejoin, which means the axis is declared missing even though the
protocol is still recovering. Two changes restore the margin:

1. Cap the exponent at four. The ceiling becomes 22528 bits, the concurrent
   rejoin is 22539 bits = 180.312 ms at 125 kbit/s, and the serialized rejoin
   is 23947 bits = 191.576 ms.
2. Raise the watchdog to 500 ms, or raise the bit rate to 250 kbit/s, where the
   concurrent worst case is 180.268 ms.

The first change costs a shorter rest for a repeatedly failing node; the second
costs a slower detection of a dead axis. The choice belongs in the timing
budget, not in a constant chosen at the bench.

A minimum delay shorter than the recovery window is ineffective in the
concurrent model. If \(t_{\min} < 1408\) bits, the deadline expires before the
recovery sequence completes, so

$$
\max(t_{\text{rec}},\ t_k) = t_{\text{rec}},
$$

and the back-off adds nothing to the rejoin time. In the serialized model a
short delay still delays the start of recovery, but the total is dominated by
\(t_{\text{rec}}\), and the node gets no meaningful rest. The design rule is
\(t_{\min} = t_{\text{rec}}\): the first delay is exactly one recovery window,
and every later delay is a multiple of it.

#### Exercise 4 — Serializing the back-off and recovery

The current `CanGatekeeper` computes the deadline at bus-off entry:

$$
t_{\text{retry}} = t_{\text{bus-off}} + t_k,
$$

and `advance_bits()` feeds the recovery counter at the same time. The two
intervals are concurrent, so the deadline is a lower bound: if recovery takes
longer than \(t_k\), the recovery dominates; if \(t_k\) is longer, the deadline
dominates.

The serialized policy holds `INIT` for \(t_k\), then starts the recovery, then
proves the quiet window. The rejoin time becomes

$$
t_{\text{rejoin}} = t_k + t_{\text{rec}} + t_{\text{quiet}}.
$$

The gatekeeper needs three pieces of state: the bus-off instant
`bus_off_at_bits_`, the deadline `recovery_start_at_bits_ = bus_off_at_bits_ +
t_k`, and a flag `recovery_started_`. A new operation, `begin_recovery()`, is
legal only when `now_bits() >= recovery_start_at_bits_`; it sets
`recovery_started_` and the recovery deadline `now_bits() + kRecoveryBits`.
`advance_bits()` forwards recessive bits to the manager only when
`recovery_started_` is true, so a dominant bit before `INIT` is cleared does not
count toward the 128 sequences. `try_rejoin()` then checks recovery complete,
deadline, quiet window, and permit, in that order.

The three test assertions that distinguish the policies are:

1. After the second bus-off (delay 2816 bits), advance 2816 bits and assert
   that `try_rejoin()` returns `GateError::recovery_incomplete`. The concurrent
   policy would return success here, because the recovery has been counting
   since entry.
2. Advance `kRecoveryBits - 1` more bits and assert `recovery_incomplete`; one
   more bit completes the 128th sequence, and the quiet window is proven by the
   same recessive run, so `try_rejoin()` succeeds at 4224 bits.
3. Inject a dominant bit at 4224 bits, advance 9 bits, and assert
   `GateError::quiet_window_unproven`; advance 2 more and assert success.

The existing `check_backoff_gate_blocks_early_rejoin()` pins the concurrent
policy. At the second bus-off it advances 1408 bits, asserts that recovery is
complete, and expects `GateError::backoff_active`; under the serialized policy
the recovery has not started at 1408 bits, so the same call would return
`GateError::recovery_incomplete`, and the test's error assertion would fail.
The patch is therefore a policy change with a test change, not a refactor that
keeps the old assertions.

The trade-off is latency versus confidence. The concurrent form is the
protocol minimum and keeps the axis visible sooner. The serialized form gives a
faulty node a longer rest and makes the state machine easier to audit, at the
cost of a rejoin that is 1408 bits later. On a 500 kbit/s line the difference at
the ceiling is 2.816 ms, which is small against a 250 ms watchdog; on a 125
kbit/s line it is 11.264 ms, which is still inside a 500 ms budget but worth
stating in the network timing table.

#### Exercise 5 — Debugging the rejoin test

The first failure is a policy error in the test, not the gatekeeper. The first
bus-off has delay \(t_0 = 1408\) bits and recovery \(t_{\text{rec}} = 1408\)
bits, so at 1408 bits both conditions are satisfied and the rejoin succeeds.
The second bus-off has delay \(t_1 = 2816\) bits. At 1408 bits the recovery is
complete but the deadline is not, so `try_rejoin()` returns

$$
\mathtt{GateError::backoff\_active}.
$$

The corrected sequence advances 2816 bits in total, either as one call or as
two calls of 1408. The assertion should check the error value before checking
success; a test that ignores the error and only checks `has_value()` gives a
less useful failure message.

The second bug is a recovery-count error. After 1407 recessive bits the manager
has completed \(1407 / 11 = 127\) sequences with a 10-bit partial run. A
dominant bit at bit 1407 resets the run to zero but preserves the 127 completed
sequences. Advancing one more bit to 1408 leaves 127 sequences and a 1-bit run,
so the result is

$$
\mathtt{GateError::recovery\_incomplete},
$$

not success. Eleven recessive bits after the dominant complete the 128th
sequence; at 1419 bits the recovery is complete, the quiet window is 11 bits,
and the first bus-off deadline of 1408 has passed, so the rejoin succeeds. The
corrected test must either expect `recovery_incomplete` at 1408 and success at
1419, or inject the dominant after a complete recovery if the intent is to test
the quiet window rather than the sequence count. The two cases are different
and should be separate checks.

The quiet-window check is the mutation detector. After a complete recovery and
an elapsed deadline, inject a dominant bit and advance 9 bits:

$$
\mathtt{quiet\_proven} = (9 \ge 11) = \text{false},
\qquad
\mathtt{try\_rejoin()} \rightarrow
\mathtt{GateError::quiet\_window\_unproven}.
$$

Advance 2 more bits and the window is 11, so the call succeeds. If the
`quiet_run_ < kQuietWindowBits` comparison is deleted from `try_rejoin()`, the
9-bit call succeeds, and the assertion

$$
\mathtt{CHECK(!refused.has\_value())}
$$

fails. That is the required property: the test must fail when the gate is
removed, not merely exercise a different path.

| Scenario | Bits since dominant | Expected result |
|:--|--:|:--|
| second bus-off, 1408 bits after entry | recovery complete, deadline not | `backoff_active` |
| second bus-off, 2816 bits after entry | both complete | success |
| dominant at 1407, then 1 bit | 127 sequences, 1-bit run | `recovery_incomplete` |
| dominant at 1407, then 11 bits | 128 sequences, 11-bit run | success at 1419 |
| dominant after recovery, 9 bits | window 9 | `quiet_window_unproven` |
| dominant after recovery, 11 bits | window 11 | success |

The general rule is that `advance_bits()` feeds two state machines with
different memories. The recovery counter remembers completed 11-bit sequences
across a dominant bit; the quiet run remembers only the current recessive run.
A test that treats the two as one counter will pass on the first bus-off and
fail on the second, which is exactly the pattern the chapter's opening story
produces in the field.