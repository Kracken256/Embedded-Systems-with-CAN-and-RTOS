### Chapter 5 — Timers, Field I/O, PID

#### Exercise 1 — Jitter and phase margin

The nominal period is \(T_s = 1/20\,\text{kHz} = 50\,\mu s\). The measured
jitter is the sum of the entry latency and the preemption:

$$
t_{\text{jitter}} = t_{\text{ISR latency}} + t_{\text{preemption}}
= 12\,\mu s + 48\,\mu s = 60\,\mu s.
$$

Let sample \(k\) occur at \(t_k = t_0 + kT_s + j_k\), with \(j_k\) the delay
of that sample. The controller observes

$$
\Delta t_k = t_k - t_{k-1} = T_s + j_k - j_{k-1}.
$$

Because \(j_k \in [0,\,60]\,\mu s\), the interval error
\(\delta_k = j_k - j_{k-1}\) lies in \([-60,\,+60]\,\mu s\), and

$$
\Delta t_k \in [50 - 60,\; 50 + 60]\,\mu s
= [-10,\; +110]\,\mu s.
$$

A negative interval is not a measurement. It means the timer update was missed
or two samples were merged because the ISR did not finish before the next
event. The firmware must reject such a sample and flag the overrun; with
ordered samples the valid interval is \(0 < \Delta t \le 110\,\mu s\).

The derivative gain actually applied is

$$
\frac{K_{d,\text{eff}}}{K_d}
= \frac{T_s}{T_s + \delta_k}
= \frac{T_s}{\Delta t_k}.
$$

At the long end, \(\delta_k = +60\,\mu s\) and \(\Delta t_k = 110\,\mu s\):

$$
\frac{K_{d,\text{eff}}}{K_d} = \frac{50}{110} = 0.4545.
$$

At the short end, \(\delta_k = -60\,\mu s\) and \(\Delta t_k = -10\,\mu s\):

$$
\frac{K_{d,\text{eff}}}{K_d} = \frac{50}{-10} = -5.0.
$$

The negative ratio is the mathematical signature of an invalid interval: the
derivative term flips sign and the loop is no longer differentiating. As
\(\Delta t \to 0^+\), the ratio tends to \(+\infty\), so the gain spread is
unbounded on the short side.

The gain-margin condition keeps the ratio inside
\([1/G_m,\,G_m] = [0.4,\,2.5]\). The long-side bound is

$$
\frac{T_s}{T_s + \delta} \ge \frac{1}{G_m}
\quad\Longleftrightarrow\quad
\delta \le T_s (G_m - 1)
= 50\,\mu s \cdot 1.5 = 75\,\mu s.
$$

The short-side bound is

$$
\frac{T_s}{T_s + \delta} \le G_m
\quad\Longleftrightarrow\quad
\delta \ge T_s \left(\frac{1}{G_m} - 1\right)
= 50\,\mu s \cdot (0.4 - 1) = -30\,\mu s.
$$

Positivity of the interval requires \(\delta > -T_s = -50\,\mu s\), which is
inside the short-side gain bound. The combined admissible band is therefore

$$
-30\,\mu s \le \delta_k \le +75\,\mu s.
$$

| Bound | Condition | Value |
| :-- | :-- | :-- |
| Long-interval gain | \(\delta \le T_s(G_m - 1)\) | \(+75\,\mu s\) |
| Short-interval gain | \(\delta \ge T_s(1/G_m - 1)\) | \(-30\,\mu s\) |
| Positive interval | \(\delta > -T_s\) | \(-50\,\mu s\) |
| Admissible band | \(-30 \le \delta \le 75\) | \(105\,\mu s\) wide |

The measured jitter \(60\,\mu s\) is inside the long-side bound (\(60 < 75\)),
but the admissible band ends at \(-30\,\mu s\). The worst-case interval is
also negative because the jitter is larger than the period itself
(\(60 > 50\)), so the loop does **not** meet the full condition. It passes the
long-interval test quoted in the chapter while failing the interval-domain
test that actually protects the derivative.

The phase error at the \(2\,\text{kHz}\) crossover is

$$
\phi = 2\pi f_c t_{\text{jitter}}
= 2\pi \cdot 2000 \cdot 60 \times 10^{-6}
= 0.754\ \text{rad} = 43.2^\circ.
$$

The exercise does not restate the design phase margin. Against the \(48^\circ\)
margin of the chapter's running example, only \(4.8^\circ\) would remain; with
the derivative gain error on top of that, the loop is at the edge. The jitter
dominates the phase budget.

**First change.** Remove the \(48\,\mu s\) preemption from the current-loop ISR.
Run the control ISR at the highest priority, or mask the DMA completion handler
during the critical section, so the jitter falls to the \(12\,\mu s\) entry
latency. Then

$$
\delta_k \in [-12,\,+12]\,\mu s,
\qquad
\Delta t_k \in [38,\,62]\,\mu s,
$$

and the gain ratio runs from \(50/62 = 0.806\) to \(50/38 = 1.316\), well
inside \([0.4,\,2.5]\). The phase error becomes
\(2\pi \cdot 2000 \cdot 12 \times 10^{-6} = 0.151\,\text{rad} = 8.6^\circ\).
This change preserves the 20 kHz rate and the control law.

If preemption cannot be removed, lowering the loop to 10 kHz gives
\(T_s = 100\,\mu s\), \(\Delta t \in [40,\,160]\,\mu s\), and a gain ratio of
\(100/40 = 2.5\) at the short end: the gain band is met with zero margin, and
the \(43.2^\circ\) phase error is unchanged. That is a fallback, not a cure.
Rejecting intervals outside a sanity band is a detector; it does not restore
the lost phase margin.

#### Exercise 2 — Dead time and center alignment

The dead-time clock period is

$$
t_{\text{DTS}} = \frac{1}{170\,\text{MHz}} = 5.882\ \text{ns}.
$$

The requested dead time is \(1.2\,\mu s\), which is

$$
N = t_{\text{DTS}}^{-1} \cdot 1.2\,\mu s
= 170 \times 10^6 \cdot 1.2 \times 10^{-6}
= 204\ \text{ticks}.
$$

The four encoding groups are selected by the tick range:

| Tick range | Step | Code range | Encode |
| :-- | :-- | :-- | :-- |
| 0–127 | 1 tick/count | `0x00`–`0x7F` | \(N\) |
| 128–254 | 2 ticks/count | `0x80`–`0xBF` | `0x80` \| \((N/2 - 64)\) |
| 256–504 | 8 ticks/count | `0xC0`–`0xDF` | `0xC0` \| \((N/8 - 32)\) |
| 512–1008 | 16 ticks/count | `0xE0`–`0xFF` | `0xE0` \| \((N/16 - 32)\) |

The value 204 lies in the second group, where each count is two ticks. The
arithmetic is

$$
204 = 2 \cdot (64 + n)
\quad\Longrightarrow\quad
n = \frac{204}{2} - 64 = 102 - 64 = 38 = \mathtt{0x26}.
$$

The encoded byte is

$$
\text{DTG} = \mathtt{0x80} \mid \mathtt{0x26} = \mathtt{0xA6}.
$$

Decoding checks the result:

$$
(64 + 38) \cdot 2 = 204\ \text{ticks}
= 204 \cdot 5.882\ \text{ns} = 1.2\,\mu s.
$$

The encoding is exact, so the physical dead time equals the requested value.
This is the important property: the encoder rounds up when the requested value
is not representable, so the physical dead time is never shorter than asked
for. A dead time that is too short lets both transistors of a complementary
pair conduct.

The center-aligned PWM period at 20 kHz is

$$
T_p = \frac{1}{20\,\text{kHz}} = 50\,\mu s
= 50 \times 10^{-6} \cdot 170 \times 10^6 = 8500\ \text{ticks}.
$$

The chapter's center-aligned convention is \(T_p = 2 \cdot \text{ARR}\),
because the counter visits the peak once per up/down cycle. Hence

$$
\text{ARR} = \frac{8500}{2} = 4250.
$$

`CR1` selects center-aligned mode 1, enables the `ARR` preload, and starts the
counter:

$$
\text{CR1} = \mathtt{CMS}=01,\ \mathtt{ARPE}=1,\ \mathtt{CEN}=1
= \mathtt{0x000000A1}.
$$

`CCER` enables the main and complementary outputs of channel 1, both
active-high:

$$
\text{CCER} = \mathtt{CC1E}=1,\ \mathtt{CC1P}=0,\
\mathtt{CC1NE}=1,\ \mathtt{CC1NP}=0
= \mathtt{0x00000005}.
$$

`BDTR` carries the dead-time byte and the main output enable:

$$
\text{BDTR} = \mathtt{DTG}=\mathtt{0xA6},\ \mathtt{MOE}=1
= \mathtt{0x000080A6}.
$$

| Register | Value | Meaning |
| :-- | :-- | :-- |
| `TIM1_CR1` | `0x000000A1` | `CMS=01`, `ARPE=1`, `CEN=1`, `PSC=0` |
| `TIM1_ARR` | `4250` | \(2 \cdot 4250 = 8500\) ticks \(= 50\,\mu s\) |
| `TIM1_CCER` | `0x00000005` | `CC1E=1`, `CC1P=0`, `CC1NE=1`, `CC1NP=0` |
| `TIM1_BDTR` | `0x000080A6` | `DTG=0xA6` (204 ticks \(= 1.2\,\mu s\)), `MOE=1` |

`MOE` must be set after `ARR`, `CCR`, `CCER`, and `DTG` are configured. It is
the final switch that connects the outputs; with `MOE=0`, `CH1` and `CH1N`
stay inactive even though the `CCER` bits are set. A break event clears `MOE`
in hardware, so the fault handler must re-enable it only after the fault is
cleared. If break is used, `BKE=1` and `BKP` select the polarity; the break
path forces the outputs off without waiting for the PID or the ISR.

One timing detail: in center-aligned mode the update event can occur at both
the peak and the valley. With `RCR=0` the PID would be interrupted at twice
the PWM rate; set `RCR=1` when the loop must run once per 20 kHz period, and
use the measured interval in the PID so the doubled event does not corrupt
\(\Delta t\).

#### Exercise 3 — Fixed-point boundary

For `FixedQ<12,4>`, the raw storage uses

$$
\text{IntBits} + \text{FracBits} = 12 + 4 = 16\ \text{bits}.
$$

The raw range is therefore

$$
k_{\text{RawMin}} = -2^{15} = -32768,
\qquad
k_{\text{RawMax}} = 2^{15} - 1 = 32767.
$$

The represented range and resolution are

$$
x \in \left[\frac{-32768}{16},\ \frac{32767}{16}\right]
= [-2048,\ 2047.9375],
\qquad
\Delta x = 2^{-4} = 0.0625.
$$

The range is a property of the Q format, not of the 32-bit container. A
`FixedQ<12,4>` that saturated at the `i32` limits would behave like Q31.0 and
would lose the fractional resolution.

| Quantity | Raw | Real |
| :-- | :-- | :-- |
| `kRawMin` | \(-32768\) | \(-2048.0\) |
| `kRawMax` | \(32767\) | \(2047.9375\) |
| Resolution | \(1\) | \(0.0625\) |

For the product \((-1.25) \times (0.75)\), the operands are

$$
r_a = -1.25 \cdot 16 = -20,
\qquad
r_b = 0.75 \cdot 16 = 12.
$$

The `i64` intermediate is

$$
r_a r_b = (-20)(12) = -240.
$$

The exact conversion back to Q12.4 truncates toward zero:

$$
r_{ab} = \operatorname{trunc}\left(\frac{-240}{16}\right)
= -15,
\qquad
x = \frac{-15}{16} = -0.9375.
$$

The round-to-nearest conversion subtracts half the divisor for a negative
product before the truncation:

$$
r_{ab} = \operatorname{trunc}\left(\frac{-240 - 8}{16}\right)
= \operatorname{trunc}(-15.5) = -15,
\qquad
x = -0.9375.
$$

Both methods agree because \(-0.9375 = -15/16\) is exactly representable. The
chosen operands do not exercise the rounding difference.

A companion case does. For \((-1.25) \times (0.6875)\), the second raw value
is \(0.6875 \cdot 16 = 11\), and the product is

$$
(-20)(11) = -220.
$$

Truncation gives

$$
\operatorname{trunc}\left(\frac{-220}{16}\right)
= \operatorname{trunc}(-13.75) = -13
\quad\Longrightarrow\quad
x = -0.8125.
$$

Round-to-nearest gives

$$
\operatorname{trunc}\left(\frac{-220 - 8}{16}\right)
= \operatorname{trunc}(-14.25) = -14
\quad\Longrightarrow\quad
x = -0.875.
$$

The exact real product is \(-0.859375\), which is closer to \(-0.875\) than to
\(-0.8125\). The truncating product loses up to one count, \(2^{-4} = 0.0625\);
the rounding product halves that bias. This is why the header carries both
`saturating_mul` and `saturating_mul_rn`.

For the sum \(2000.0 + 500.0\), the raw values are

$$
r_a = 2000 \cdot 16 = 32000,
\qquad
r_b = 500 \cdot 16 = 8000,
\qquad
r_a + r_b = 40000.
$$

Since \(40000 > 32767\), the exact sum exceeds the Q12.4 range, and the
saturating add clamps to

$$
k_{\text{RawMax}} = 32767
\quad\Longrightarrow\quad
x = \frac{32767}{16} = 2047.9375.
$$

A \(500.0 + 500.0\) sum would give \(16000 < 32767\) and would not saturate:
the real sum \(1000.0\) lies inside the Q12.4 range \([-2048,\,2047.9375]\).
Saturation happens when the raw sum crosses \(\pm32768\), the represented
boundary, not at the 32-bit container boundary.
The same \(2500.0\) sum in `FixedQ<10,6>` saturates at \(511.984375\), because
that format's range is only \(\pm 512\). The format, not the arithmetic, sets
the limit.

The `i64` intermediate matters for the wider instantiations the template
permits. For Q12.4 the largest product is

$$
(-32768)^2 = 2^{30} \approx 1.07 \times 10^9,
$$

which fits in `i32` (maximum \(2^{31} - 1\)). A 32-bit product is therefore
safe for Q12.4 itself. The header still forms every product in `i64` because
`FixedQ` accepts `IntBits + FracBits` up to 31. For a `FixedQ<31,0>`, a raw
value is up to \(2^{30}\), and the product is up to \(2^{60}\), which overflows
`i32` before the shift. Uniform `i64` arithmetic makes the shift correct for
every instantiation and removes a format-dependent overflow class.

#### Exercise 4 — 4–20 mA with a divider

The shunt is \(R_{\text{shunt}} = 165\,\Omega\). The loop current produces

$$
V_{4} = 4\,\text{mA} \cdot 165\,\Omega = 0.66\,\text{V},
\qquad
V_{20} = 20\,\text{mA} \cdot 165\,\Omega = 3.30\,\text{V}.
$$

With a 12-bit ADC and a 3.3 V reference, the full-scale code is
\(2^{12} - 1 = 4095\), and

$$
c = \frac{V}{3.3} \cdot 4095.
$$

The two endpoints are

$$
c_4 = \frac{0.66}{3.3} \cdot 4095 = 0.2 \cdot 4095 = 819,
\qquad
c_{20} = \frac{3.30}{3.3} \cdot 4095 = 4095.
$$

The 20 mA point is exactly at full scale. There is no headroom: a 20.5 mA
over-range current, or a shunt tolerance that raises the voltage above
3.3 V, clips at 4095 and is reported as 16.0 bar. The firmware cannot
distinguish a valid full-scale signal from an over-range fault. A 150 \(\Omega\)
shunt would give 3.0 V at 20 mA and leave about 10 % headroom.

For the 0–16 bar range, the scale and offset are

$$
\text{scale} = \frac{16 - 0}{4095 - 819}
= \frac{16}{3276} = \frac{4}{819}
= 0.004884\ \text{bar/count},
$$

$$
\text{offset} = 0 - \text{scale} \cdot 819 = -4.0\ \text{bar}.
$$

The affine conversion is

$$
x(c) = \frac{4}{819} c - 4.
$$

At count 2048,

$$
x(2048) = \frac{4 \cdot 2048}{819} - 4
= \frac{8192}{819} - 4
= 10.002442 - 4
= 6.002442\ \text{bar}.
$$

The result is not 8 bar: count 2048 is not the midpoint of the 4–20 mA span.
The midpoint count is

$$
\frac{819 + 4095}{2} = 2457,
$$

and

$$
x(2457) = \frac{4 \cdot 2457}{819} - 4 = 12 - 4 = 8.0\ \text{bar}.
$$

The quantization step is 0.004884 bar per count, which is
\(0.0305\,\%\) of the 16 bar span. One count of ADC noise is therefore a
0.0049 bar step at the controller input.

The 0–10 V auxiliary input uses \(R_1 = 100\,\text{k}\Omega\) and
\(R_2 = 33\,\text{k}\Omega\). The divider ratio is

$$
\frac{R_2}{R_1 + R_2} = \frac{33}{133} = 0.2481203.
$$

At 10 V the ADC pin sees

$$
V_{\text{ADC}} = 10 \cdot 0.2481203 = 2.481203\ \text{V},
$$

which is

$$
c = \frac{2.481203}{3.3} \cdot 4095 = 3078.947 \rightarrow 3079\ \text{counts}.
$$

The input resistance is

$$
R_i = R_1 + R_2 = 133\,\text{k}\Omega.
$$

A source with a significant output impedance loads the divider. If the source
has \(1\,\text{k}\Omega\) output impedance, the actual voltage at the divider
is \(10 \cdot 133/134 = 9.925\,\text{V}\), a \(0.75\,\%\) error before the
ADC. The firmware's scale assumes the unloaded ratio, so the reading is low
by roughly 0.1 bar over the 16 bar span.

The failure mode of a too-small \(R_2\) is the loss of signal and resolution.
With \(R_2 = 1\,\text{k}\Omega\), the ratio is \(1/101 = 0.009901\), so 10 V
becomes 0.099 V, or 123 counts. The resolution is then
\(16/123 = 0.13\,\text{bar/count}\), about 27 times coarser than the 3079-count
design. The ADC offset and noise dominate the measurement, and the divider
also loads the source more as \(R_i\) falls toward \(R_1\). A too-small \(R_2\)
does not merely scale the reading; it destroys the resolution the control loop
needs.

| Quantity | Value |
| :-- | :-- |
| \(V\) at 4 mA | 0.66 V |
| \(V\) at 20 mA | 3.30 V |
| Counts at 4 mA | 819 |
| Counts at 20 mA | 4095 |
| Scale | \(4/819 = 0.004884\) bar/count |
| Offset | \(-4.0\) bar |
| Value at count 2048 | 6.0024 bar |
| Divider ratio | \(33/133 = 0.24812\) |
| Divider output at 10 V | 2.4812 V |
| Counts at 10 V | 3079 |
| Input resistance | 133 k\(\Omega\) |

#### Exercise 5 — PID, anti-windup, and transfer

The controller uses \(K_p = 0.5\), \(K_i = 4\), \(K_d = 0.5\), output limits
\([-20,\,20]\), and a measured interval \(\Delta t = 10\,\text{ms} = 0.01\,\text{s}\).
The state equations are

$$
e_k = SP_k - m_k,
\qquad
d_k = \frac{m_k - m_{k-1}}{\Delta t},
$$

$$
I_k = \operatorname{clamp}\left(I_{k-1} + e_k \Delta t,\
\frac{u_{\min}}{K_i},\ \frac{u_{\max}}{K_i}\right),
$$

$$
u_k^{*} = K_p e_k + K_i I_k - K_d d_k,
$$

followed by the conditional hold and the output clamp. If the candidate
exceeds \(u_{\max}\) with positive error, or falls below \(u_{\min}\) with
negative error, the integrator keeps its previous value and the candidate is
recomputed from that value.

The measurement is constant at 0, so \(d_k = 0\) on every update. The
derivative term is therefore inactive in this hand calculation; it is
exercised by the chapter's host test.

**Update 1.** The error is \(10\), the proportional term is \(0.5 \cdot 10 = 5\),
and the integral candidate is

$$
I_1 = 0 + 10 \cdot 0.01 = 0.1.
$$

The candidate is inside the integral limits \(\pm 20/4 = \pm 5\), and the
output candidate is

$$
u_1 = 5 + 4 \cdot 0.1 = 5.4,
$$

which is inside \(\pm 20\). The state is \(I_1 = 0.1\), \(u_1 = 5.4\).

**Update 2.** The error is again \(10\):

$$
I_2 = 0.1 + 0.1 = 0.2,
\qquad
u_2 = 5 + 4 \cdot 0.2 = 5.8.
$$

**Update 3.**

$$
I_3 = 0.2 + 0.1 = 0.3,
\qquad
u_3 = 5 + 4 \cdot 0.3 = 6.2.
$$

The exact value is 6.2; the float implementation prints 6.199999 because the
gains and the interval are not exactly representable in binary. The difference
is far below one count of the 12-bit field signal.

**Update 4.** The setpoint steps to 50, so the error is 50 and the
proportional term is 25. The integral candidate is

$$
I_4^{\text{raw}} = 0.3 + 50 \cdot 0.01 = 0.3 + 0.5 = 0.8,
$$

still inside the \(\pm 5\) integral clamp. The unconstrained output is

$$
u_4^{*} = 25 + 4 \cdot 0.8 = 28.2 > 20.
$$

The error is positive and the candidate is above the upper limit, so the
conditional anti-windup path holds the integrator at its previous value:

$$
I_4 = I_3 = 0.3,
\qquad
u_4 = 25 + 4 \cdot 0.3 = 26.2 \rightarrow 20.0.
$$

The output clamps at 20, and the integrator stores 0.3, not 0.8. Without the
conditional hold, the next update would start from 0.8 and stay saturated
longer. The difference is visible when the setpoint returns to 10: with
\(I = 0.3\) the next output is \(5 + 4 \cdot 0.4 = 6.6\), while with
\(I = 0.8\) it is \(5 + 4 \cdot 0.9 = 8.6\), closer to the limit.

| Update | \(SP\) | \(m\) | \(e\) | \(P\) | \(I\) before | \(e \Delta t\) | \(I\) candidate | \(u^{*}\) | Saturated | \(I\) after | \(u\) |
| :-- | :-- | :-- | :-- | :-- | :-- | :-- | :-- | :-- | :-- | :-- | :-- |
| 1 | 10 | 0 | 10 | 5 | 0 | 0.1 | 0.1 | 5.4 | no | 0.1 | 5.4 |
| 2 | 10 | 0 | 10 | 5 | 0.1 | 0.1 | 0.2 | 5.8 | no | 0.2 | 5.8 |
| 3 | 10 | 0 | 10 | 5 | 0.2 | 0.1 | 0.3 | 6.2 | no | 0.3 | 6.2 |
| 4 | 50 | 0 | 50 | 25 | 0.3 | 0.5 | 0.8 | 28.2 | yes, hold | 0.3 | 20.0 |

**Bumpless transfer.** The gains change to \(K_p' = 0.25\), \(K_i' = 1\),
\(K_d' = 0.125\). The integral state for the new gains is chosen so the
output is continuous:

$$
u = K_p' e + K_i' I' - K_d' d,
$$

so

$$
I' = \frac{u - K_p' e + K_d' d}{K_i'}.
$$

Substituting \(u = 20\), \(e = 50\), \(d = 0\):

$$
I' = \frac{20 - 0.25 \cdot 50 + 0}{1}
= \frac{20 - 12.5}{1} = 7.5.
$$

The new integral limits are \(\pm 20/1 = \pm 20\), and 7.5 is inside them.
Check the output:

$$
u = 0.25 \cdot 50 + 1 \cdot 7.5 - 0 = 12.5 + 7.5 = 20.0.
$$

The output does not move at the transfer, but the integral state does: it
moves from 0.3 to 7.5 because the new \(K_i\) is smaller. The same physical
integral term \(K_i I\) requires a larger \(I\) when \(K_i\) falls, and the
transfer chooses the state that reproduces the present output under the new
gains. The state is therefore recomputed, not carried unchanged; the next
update integrates from the new value, and the clamp keeps it inside the new
limits.

If \(K_i'\) were zero, the transfer would be undefined and the integral term
vanishes; the header skips the recomputation and leaves the stored state
unchanged. The transfer is applied only after at least one update, because the
formula uses the last error and derivative.