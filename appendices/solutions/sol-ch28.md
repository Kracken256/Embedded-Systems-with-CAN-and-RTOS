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