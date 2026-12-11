## Ethernet MAC, PHY, PTP

::: {.chaptermeta}
Chapter 28 of 37 · Volume VI · test_ch28
:::

At 04:47 on a January morning, the press cell on Line 6 dropped out of
PROFINET for the third time in a week. The controller log named station 4, an
ET 200SP block with sixteen digital outputs. The block was healthy, the cable
was healthy, and the same cyclic frame had crossed the cell all winter. The
watchdog expired exactly three cycles after the station stopped answering.
Maintenance replaced the cable and then the PHY; the fourth failure arrived at
05:12 with the new hardware. The oscilloscope showed a clean RMII link. The
problem was not on the wire. It was in the three-entry transmit descriptor ring
inside the station, where a three-frame burst at the cycle boundary found only
two free slots and the frame carrying the watchdog counter was the one refused.

::: {.designcard title="The deterministic port inequality"}
A deterministic Ethernet port is valid only when three inequalities hold at
the same time. The descriptor ring must have a free slot for the worst-case
burst before the next reclaim pass; the PHY parallel bus must leave a positive
data eye after setup, hold, skew, and jitter; and the PTP servo must keep the
slave clock inside the cycle budget after path asymmetry. A port that satisfies
two of the three still loses frames.
:::

### Learning Objectives

By the end of this chapter you will be able to:

1. Derive the MII, RMII, and RGMII clock frequencies from the bit rate, data
   width, and edge count, and decide whether a parallel-bus timing budget has
   positive margin.
2. Size a descriptor ring from the worst-case burst, the frame occupancy, and
   the service interval, and prove that the ring refuses exactly at capacity.
3. Compute the 64-byte minimum frame occupancy and the store-and-forward or
   cut-through latency at 100 Mbit/s and 1 Gbit/s.
4. Recover path delay, clock offset, and asymmetry from the four PTP
   timestamps, and explain how 802.1AS gPTP differs from default PTP.
5. Implement and tune an integer PI clock servo with a bounded correction and
   an anti-windup rule, and write a host test that fails when the ring or the
   servo invariant is broken.

### The Problem

#### Line 6, 04:47

The station runs PROFINET RT with a 1 ms application cycle and a watchdog of
three cycles. Its transmit path is zero-copy: the application writes a frame
into a pre-allocated buffer, hands the buffer address to the MAC driver, and
the DMA engine reads the buffer directly. The driver owns three transmit
descriptors. Each descriptor is a buffer address, a length, and an ownership
bit. The CPU sets the ownership bit to hand the descriptor to the DMA; the DMA
clears it when the frame has left the MAC. The CPU may reuse the buffer only
after the bit is clear.

At the cycle boundary the application produces three frames in one burst: a
process alarm, a diagnostic record, and the cyclic output frame that carries
the watchdog counter. The previous cyclic frame is still owned by the DMA, so
only two of the three descriptors are free. The first two frames of the burst
are accepted. The third call returns `ring_full`; the driver increments an
error counter that no one reads and drops the frame. The application has
already advanced its sequence number. The watchdog counter in the dropped frame
is never sent, and three cycles later the controller declares the station
unreachable.

The arithmetic shows why the ring was never large enough. A 64-byte frame
occupies 84 byte times on the medium, including the seven-byte preamble, the
one-byte start frame delimiter, and the twelve-byte inter-frame gap. At
100 Mbit/s that is 6.72 µs. Three frames occupy 20.16 µs of the 1 ms cycle, a
link load of 2.0 percent. Bandwidth was never the issue; the ring was sized for
average load, not the burst instant.

The station also ran its PTP servo with proportional gain only. The crystal
was within its datasheet at 25 °C but drifted by 2.4 ppm at the cold corner of
the cabinet. A proportional servo with unit gain leaves a steady-state phase
error equal to the frequency error, so the slave sat 2.4 µs behind the master.
That offset moved the produce instant toward the end of the reclaim window,
reducing time to service completed descriptors. The ring and the clock were
separate defects with the same symptom: a frame that arrived at the wrong
moment and found no room.

The maintenance history matters. Replacing the cable changed the analog margin
but not the occupancy; replacing the PHY changed the RMII eye but not the three
descriptors. Nothing displayed ring occupancy, overrun count, or PTP offset, so
the network reported a missing station rather than a refused frame. The failure
was a bookkeeping error in SRAM, not a physical-layer fault.

### The Solution

The solution is to make all three budgets explicit and to make every refusal
visible.

For the ring, capacity is derived rather than guessed. If the worst-case burst
is \(B\) frames, the frame occupies \(T_f\) seconds on the medium, and the CPU
needs \(S\) seconds to service completed descriptors, the ring must hold the
burst plus every frame that can complete during the service interval plus the
one frame currently in flight. The driver exposes `produce()` and `consume()`
as fallible operations. `produce()` returns `ring_full` at exactly \(N\)
outstanding descriptors, never one early and never one late. `consume()` returns
`descriptor_not_complete` when the ownership bit still belongs to the DMA.
An overrun sets a sticky state and increments a counter, so the application can
retry the frame or fail the cycle instead of silently advancing its sequence.

For the PHY, the clock is derived from the rate, the data width, and the number
of active edges. The timing budget compares the resulting data eye with the
sum of setup, hold, board skew, PHY skew, jitter, and duty distortion. A mode
that cannot close the budget is rejected at configuration time; it is not
discovered on a cold morning.

For PTP, the port records four timestamps: the master's transmit instant
\(t_1\), the slave's receive instant \(t_2\), the slave's transmit instant
\(t_3\), and the master's receive instant \(t_4\). The path delay is the average
of the forward and reverse legs, the offset is the difference between them,
and a measured asymmetry corrects the offset. The PI servo drives the local
oscillator with a frequency correction in parts per billion. The integral term
removes the steady-state error that proportional control leaves behind, and a
clamp stops the integrator from winding up while the oscillator is saturated.

Line 6's repair follows the arithmetic. The ring grows from three descriptors
to eight, the driver returns the overrun to the application, and the
application retries the cyclic frame at the next service point. The PTP servo
gains an integral term and a 200 ppm output clamp. The station then holds the
watchdog across the cold corner, and the overrun counter stays at zero because
the burst admits all three frames even when one descriptor is still in flight.

### Theoretical Foundations

#### The parallel bus is a clock budget

An Ethernet PHY hands the MAC a source-synchronous parallel word at the clock
edge. MII transfers four bits per clock, RMII two, and RGMII four bits on each
edge of a double-data-rate clock. The clock is therefore derived from the bit
rate, not chosen independently. At 100 Mbit/s MII uses 25 MHz, RMII uses
50 MHz, and RGMII uses 25 MHz on the rising edge only. RGMII at 1 Gbit/s uses
both edges of a 125 MHz clock. A driver that assumes RGMII is always DDR
configures the 100 Mbit/s port at the wrong rate.

The clock period is not the sampling window. A DDR interface captures four
bits on each edge, so the data eye is half a period: 4 ns at 125 MHz. Setup,
hold, board skew, PHY output skew, jitter, and duty distortion all consume that
eye. The leftover margin is what keeps a cold cabinet from sampling the
previous nibble.

#### Descriptors are ownership, not memory

A descriptor tells the MAC where a frame lives. The CPU writes the buffer
address and length, sets the ownership bit to `dma`, and rings the doorbell.
The MAC reads the frame, writes the completion status, and clears the bit to
`cpu`; only then may the CPU reuse the buffer. The bit is a memory-ordering
contract as well as a flag. A Cortex-M7 driver cleans the frame and descriptor
from the data cache before the doorbell and invalidates the descriptor after
the completion interrupt; a Cortex-M4 driver uses a `DMB`. Chapter 4 derives
the barrier placement.

A count-based ring makes full and empty unambiguous. The producer advances
`head`, the consumer advances `tail`, and `count` is the number of descriptors
owned by the DMA. `full()` is `count == N` and `empty()` is `count == 0`. A
hardware ring that compares `head + 1 == tail` sacrifices one slot; the host
model keeps the count so the test can assert the exact boundary.

#### Store-and-forward and cut-through

A store-and-forward MAC waits for the last FCS bit and checks the frame before
forwarding it. A cut-through MAC begins after a fixed lookahead, often the
first 64 bytes, and can therefore propagate a frame whose FCS later turns out
to be bad. A fragment-free switch waits for 64 bytes so a runt frame is never
forwarded. At 100 Mbit/s a 64-byte frame occupies 6.72 µs on the wire including
the inter-frame gap, but only 5.76 µs from the first preamble bit to the last
FCS bit. The gap belongs in ring sizing, not in the forwarding latency: the
current frame has already been forwarded before the gap begins.

#### PTP is four timestamps

IEEE 1588 exchanges four timestamps. The master sends a Sync and, in the
two-step form, a Follow_Up carrying its precise transmit instant \(t_1\). The
slave records its receive instant \(t_2\). Later the slave sends a Delay_Req at
\(t_3\) and the master answers with a Delay_Resp carrying \(t_4\), its receive
instant. The forward leg is \(t_2-t_1=d_f+\theta\) and the reverse leg is
\(t_4-t_3=d_r-\theta\), where \(\theta\) is the slave-minus-master offset. The
sum cancels the offset and gives the path delay; the difference gives the
offset. If the legs differ, the average delay is still correct but the offset
is biased by half the asymmetry. The bias cannot be recovered from the four
timestamps alone; it must be measured or bounded.

A one-step clock embeds \(t_1\) in the Sync frame with hardware assistance. A
two-step clock sends it in a Follow_Up, which is easier to implement and is the
form the host model represents. The cost is an extra frame, not different
arithmetic.

#### gPTP and default PTP

Default PTP measures the whole path with Delay_Req and Delay_Resp and assumes
forward and reverse symmetry. 802.1AS gPTP measures each link with
Pdelay_Req, Pdelay_Resp, and Pdelay_Resp_Follow_Up, accumulates bridge
residence time in the correction field, and compensates the two sides of a link
with the neighbor rate ratio. A grandmaster is elected by the best master clock
algorithm. Default PTP is simpler for an end-to-end installation; gPTP is what
keeps sub-microsecond accuracy across switches whose forwarding delays differ,
and it is the profile a PROFINET or TSN device uses.

#### The servo is a second-order loop

The oscillator is a phase integrator: a constant frequency error produces a
phase ramp. Proportional control reacts to the phase error but settles at the
error that produces the needed correction, so a 2400 ppb crystal error with
unit gain leaves 2.4 µs. An integral term accumulates the error until the
correction is exactly right and the error is zero. Proportional gain sets the
damping and speed; integral gain sets the stiffness and steady-state accuracy.
The loop becomes second order, so the gains must be chosen together, the
output must be clamped to the oscillator's pull-in range, and the integrator
must be frozen when the output saturates and the error pushes further into the
limit.

### Mathematical Derivation

#### PHY clock and data eye

The parallel bus clock follows from the bit rate, the data width, and the
number of active edges:

$$
f_{\text{clk}} = \frac{R}{w\,e}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(f_{\text{clk}}\) | parallel bus clock | Hz |
| \(R\) | line bit rate | bit/s |
| \(w\) | data lines, 2 for RMII and 4 for MII/RGMII | bit |
| \(e\) | active edges per clock, 1 for SDR and 2 for DDR | 1 |

For MII at 100 Mbit/s this is 25 MHz, for RMII 50 MHz, for RGMII at 1 Gbit/s
125 MHz, and for RGMII at 100 Mbit/s 25 MHz.

The sampling window is the time between two consecutive capture edges:

$$
T_{\text{eye}} = \frac{1}{e\,f_{\text{clk}}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{eye}}\) | data eye available to the receiver | s |
| \(e\) | active edges per clock | 1 |
| \(f_{\text{clk}}\) | parallel bus clock | Hz |

The eye must contain every timing term:

$$
T_{\text{eye}} \ge t_{\text{su}} + t_{\text{h}} + t_{\text{pcb}}
+ t_{\text{phy}} + t_{\text{jit}} + t_{\text{duty}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{\text{su}}\) | receiver setup time | s |
| \(t_{\text{h}}\) | receiver hold time | s |
| \(t_{\text{pcb}}\) | clock-to-data board skew | s |
| \(t_{\text{phy}}\) | PHY output skew | s |
| \(t_{\text{jit}}\) | clock jitter | s |
| \(t_{\text{duty}}\) | duty-cycle distortion | s |

With 1.2, 0.8, 0.35, 0.5, 0.3, and 0.4 ns, the sum is 3.55 ns. RGMII at
1 Gbit/s leaves 0.45 ns of its 4 ns eye; MII at 100 Mbit/s leaves 36.45 ns of
40 ns; RMII at 100 Mbit/s leaves 16.45 ns of 20 ns.

#### Frame occupancy and ring capacity

A frame's occupancy on the medium includes the preamble, the start frame
delimiter, the frame itself, and the inter-frame gap:

$$
T_f(L) = \frac{8\,(L + 7 + 1 + 12)}{R}
= \frac{8\,(L + 20)}{R}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_f\) | frame occupancy including preamble, SFD, and IFG | s |
| \(L\) | frame length including FCS | byte |
| \(R\) | line bit rate | bit/s |
| 7, 1, 12 | preamble, SFD, and IFG lengths | byte |

At 100 Mbit/s a 64-byte frame occupies \(8\cdot84/10^8 = 6.72\) µs. At
1 Gbit/s it occupies 672 ns. A 1518-byte frame occupies 123.04 µs at
100 Mbit/s and 12.304 µs at 1 Gbit/s.

The ring must cover the worst-case burst plus the frames that can complete
while the CPU is not reclaiming them:

$$
N_{\min} = B + \left\lceil \frac{S}{T_f} \right\rceil + 1.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(N_{\min}\) | minimum descriptor count | descriptor |
| \(B\) | worst-case burst of new frames | frame |
| \(S\) | service interval between reclaim passes | s |
| \(T_f\) | frame occupancy | s |
| 1 | the frame currently owned by the DMA | frame |

For Line 6, \(B=3\), \(S=20\) µs, and \(T_f=6.72\) µs, so
\(\lceil 20/6.72\rceil = 3\) and \(N_{\min}=7\). The next power of two is 8,
the ring the repair installs. A three-descriptor ring can hold the burst only
if no frame is in flight, which is exactly the case that does not occur at the
cycle boundary.

Three 64-byte frames per 1 ms cycle load the link by
\(3\cdot6.72/1000 = 0.02016\), or 2.0 percent. The ring is a burst buffer, not
a bandwidth buffer; sizing it from average load produced the failure.

#### Store-and-forward and cut-through latency

A store-and-forward port waits for the last FCS bit before it forwards. Its
latency is the sum of the PHY transmit delay, the MAC decision, the frame
transfer time excluding the inter-frame gap, and the PHY receive delay:

$$
T_{\text{sf}}(L) = t_{\text{phy,tx}} + t_{\text{mac}}
+ \frac{8\,(L + 8)}{R} + t_{\text{phy,rx}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{sf}}\) | store-and-forward latency | s |
| \(t_{\text{phy,tx}}\) | PHY transmit delay | s |
| \(t_{\text{mac}}\) | MAC forwarding decision and descriptor fetch | s |
| \(L\) | frame length including FCS | byte |
| 8 | preamble and SFD bytes | byte |
| \(R\) | line bit rate | bit/s |
| \(t_{\text{phy,rx}}\) | PHY receive delay | s |

With \(t_{\text{phy,tx}}=120\) ns, \(t_{\text{mac}}=800\) ns, and
\(t_{\text{phy,rx}}=150\) ns, a 64-byte frame at 100 Mbit/s has
\(120+800+5760+150 = 6830\) ns of latency. A 1518-byte frame at 1 Gbit/s has
\(120+800+12208+150 = 13{,}278\) ns.

A cut-through port begins after \(A\) lookahead bytes:

$$
T_{\text{ct}}(A) = t_{\text{phy,tx}} + t_{\text{mac}}
+ \frac{8\,(A + 8)}{R} + t_{\text{phy,rx}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{ct}}\) | cut-through latency | s |
| \(A\) | lookahead bytes before forwarding | byte |
| \(t_{\text{phy,tx}}\) | PHY transmit delay | s |
| \(t_{\text{mac}}\) | MAC forwarding decision | s |
| \(R\) | line bit rate | bit/s |
| \(t_{\text{phy,rx}}\) | PHY receive delay | s |

A 6-byte lookahead at 100 Mbit/s gives \(1120+1070 = 2190\) ns; a 64-byte
lookahead at 1 Gbit/s gives \(576+1070 = 1646\) ns, exactly the
store-and-forward latency. Waiting for the minimum frame is store-and-forward;
cut-through wins only with a shorter lookahead.

#### PTP path delay and offset

Let \(\theta\) be the slave-minus-master clock offset, and let \(d_f\) and
\(d_r\) be the forward and reverse path delays. The four timestamps satisfy

$$
t_2 - t_1 = d_f + \theta,
\qquad
t_4 - t_3 = d_r - \theta.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_1\) | master transmit timestamp | s |
| \(t_2\) | slave receive timestamp | s |
| \(t_3\) | slave transmit timestamp | s |
| \(t_4\) | master receive timestamp | s |
| \(d_f\) | forward path delay | s |
| \(d_r\) | reverse path delay | s |
| \(\theta\) | slave-minus-master offset | s |

If the path is symmetric, \(d_f=d_r=d\), and the solution is

$$
d = \frac{(t_2-t_1)+(t_4-t_3)}{2},
\qquad
\theta = \frac{(t_2-t_1)-(t_4-t_3)}{2}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(d\) | symmetric path delay | s |
| \(\theta\) | clock offset | s |
| \(t_1,t_2,t_3,t_4\) | the four timestamps | s |

For \(t_1=1{,}000{,}000\) ns, \(t_2=1{,}000{,}600\) ns,
\(t_3=2{,}000{,}000\) ns, and \(t_4=1{,}999{,}600\) ns, the forward leg is
600 ns and the reverse leg is \(-400\) ns. The path delay is
\((600+(-400))/2=100\) ns and the offset is \((600-(-400))/2=500\) ns: the
slave clock is 500 ns ahead of the master.

Real paths are not symmetric. Define the asymmetry \(\alpha=d_f-d_r\). The
measured offset becomes

$$
\hat{\theta} = \theta + \frac{\alpha}{2},
\qquad
\theta = \hat{\theta} - \frac{\alpha}{2}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\hat{\theta}\) | offset measured from the four timestamps | s |
| \(\theta\) | true offset | s |
| \(\alpha\) | forward-minus-reverse path asymmetry | s |

With the same exchange but \(t_2=1{,}000{,}620\) ns and
\(t_4=1{,}999{,}580\) ns, the measured offset is 520 ns; subtracting half the
40 ns asymmetry restores 500 ns. Constant asymmetry biases the offset but not
the average delay.

#### PI servo update and stability

The plant is a phase integrator driven by the residual frequency error:

$$
\frac{de}{dt} = \beta - u,
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(e\) | slave-minus-master phase error | ns |
| \(\beta\) | local oscillator frequency error | ppb |
| \(u\) | frequency correction applied to the oscillator | ppb |

where 1 ppb is 1 ns of phase per second. The PI controller is

$$
u = K_p e + K_i I,
\qquad
\frac{dI}{dt} = e.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(K_p\) | proportional gain | ppb/ns |
| \(K_i\) | integral gain | ppb/(ns·s) |
| \(I\) | accumulated phase error | ns·s |
| \(e\) | phase error | ns |
| \(u\) | frequency correction | ppb |

Substituting the controller into the plant and differentiating once gives the
closed-loop equation:

$$
\frac{d^2e}{dt^2} + K_p\frac{de}{dt} + K_i e = 0.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(e\) | phase error | ns |
| \(K_p\) | proportional gain | 1/s |
| \(K_i\) | integral gain | 1/s² |

The characteristic polynomial is \(s^2+K_ps+K_i\). Its natural frequency and
damping ratio are

$$
\omega_n = \sqrt{K_i},
\qquad
\zeta = \frac{K_p}{2\sqrt{K_i}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\omega_n\) | undamped natural frequency | rad/s |
| \(\zeta\) | damping ratio | 1 |
| \(K_p\) | proportional gain | 1/s |
| \(K_i\) | integral gain | 1/s² |

The loop is stable for \(K_p>0\) and \(K_i>0\). With \(K_p=1\) ppb/ns and
\(K_i=0.25\) ppb/(ns·s), \(\omega_n=0.5\) rad/s and \(\zeta=1\): it is
critically damped and settles in about \(4/(\zeta\omega_n)=8\) s. The test
drives 1000 ns below 5 ns in 60 one-second updates.

The discrete update is

$$
I_{k+1} = I_k + e_k\,\Delta t,
\qquad
u_k = K_p e_k + K_i I_{k+1}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(I_k\) | integral state at step \(k\) | ns·s |
| \(e_k\) | phase error at step \(k\) | ns |
| \(\Delta t\) | update interval | s |
| \(u_k\) | frequency correction at step \(k\) | ppb |
| \(K_p\) | proportional gain | ppb/ns |
| \(K_i\) | integral gain | ppb/(ns·s) |

The implementation integrates first and applies the gains to the new
accumulator, which is the backward-Euler form of the same loop.

The update is stable when the eigenvalues of the two-state matrix lie inside
the unit circle. For the default gains and a 1 s interval they are \(0.75\)
and \(0\); the stability limit is about \(1.66\) s, where an eigenvalue
reaches \(-1\). A 4 s interval is unstable. Run the servo at the Sync
interval, not the application cycle.

With proportional control only, \(e_\infty=\beta/K_p\): a 2400 ppb crystal
error with unit gain leaves 2.4 µs, the Line 6 offset. With the integral,
\(e=0\) and \(u=\beta\). The output is clamped to \(\pm200{,}000\) ppb, the
integral to \(\pm4\times10^9\) ns·s, and integration freezes when the output
saturates and the error pushes further into the limit.

### Pattern Recognition

| Cue in the failure report | Mechanism to inspect | Check that separates it |
|:--|:--|:--|
| Frames drop only at the cycle boundary | Ring occupancy at the burst instant | \(N\) versus \(B+\lceil S/T_f\rceil+1\) |
| Works with one frame per cycle, fails with three | Burst admission, not bandwidth | Ring size and overrun counter |
| Driver returns no error but the watchdog expires | Refusal swallowed by the application | `Expected` propagation and sticky overrun state |
| Fails cold, recovers warm | PTP offset or PHY eye at the temperature corner | Servo integral state and eye margin |
| Offset is constant, not oscillating | Proportional-only servo | \(e_\infty=\beta/K_p\) |
| Offset oscillates after a gain change | Integral windup or discrete instability | Clamp, update interval, eigenvalues |
| 100 Mbit/s works, 1 Gbit/s fails | RGMII eye is half the clock period | Setup, hold, skew, and jitter sum at 125 MHz |
| Cut-through forwards a corrupted frame | No FCS check before forwarding | Lookahead length versus store-and-forward policy |

### Structured Diagrams

The PTP exchange is a pair of one-way measurements in two timescales. The
master's line carries \(t_1\) and \(t_4\); the slave's line carries \(t_2\) and
\(t_3\):

```text
master time  t1 ----------------------------> t4
              |                               ^
              | Sync + Follow_Up (t1)         | Delay_Resp (t4)
              v                               |
slave time   t2 ----------------------------> t3
              |                               ^
              | Delay_Req                     |
              +-------------------------------+
```

The forward leg is \(t_2-t_1\), the reverse leg is \(t_4-t_3\), and the two
legs are averaged for delay and subtracted for offset. The asymmetry is the
part that the four timestamps cannot see without a calibration.

The descriptor ring is a window between two indices. The shaded slots are
owned by the DMA; the clear slots are owned by the CPU:

```text
        tail                     head
         |                        |
         v                        v
       +----+----+----+----+----+----+----+----+
       |DMA |DMA |DMA |CPU |CPU |CPU |CPU |CPU |
       +----+----+----+----+----+----+----+----+
         \________________________/
              count = 3, full = false

       after three produce() calls:
       |DMA |DMA |DMA |DMA |DMA |DMA |CPU |CPU |
         \________________________________/
              count = 6, free = 2
```

`produce()` advances `head` and increments `count`; `consume()` advances
`tail` and decrements it. The ring is full exactly when `count == N`, and the
next `produce()` returns `ring_full` without modifying a descriptor.

The normalized transmit descriptor is two 32-bit words. Word 0 is the buffer
address; word 1 carries ownership, status, and length:

| Word | Bits | Field | Meaning |
|:--|:--|:--|:--|
| 0 | 31:0 | `BUF_ADDR` | Frame buffer address in SRAM |
| 1 | 31 | `OWN` | 1 = DMA owns, 0 = CPU owns |
| 1 | 30:19 | Reserved | Keep at zero |
| 1 | 18 | `ERR` | DMA reported a transmit error |
| 1 | 17 | `LS` | Last descriptor of the frame |
| 1 | 16 | `FS` | First descriptor of the frame |
| 1 | 15:0 | `LENGTH` | Frame length including FCS, in bytes |

A common STM32-style mapping places `OWN` at bit 31, `IC` at 30, `LS` at 29,
`FS` at 28, and the buffer size in bits 19:0 of the second word. The book's
normalized mapping keeps the same ownership position and moves the status bits
so that the host test can decode them without a device header. The hardware
mapping is a compile-time adapter, not a different ring.

The PTP message header is 34 bytes. The first byte packs the message type and
the transport-specific field; the second packs the version:

| Bytes | Bits | Field | Meaning |
|:--|:--|:--|:--|
| 0 | 7:4 | `transportSpecific` | 1 for 802.1AS gPTP, 0 for default PTP |
| 0 | 3:0 | `messageType` | 0 Sync, 1 Delay_Req, 2 Pdelay_Req, 3 Pdelay_Resp, 8 Follow_Up, 9 Delay_Resp, 10 Pdelay_Resp_Follow_Up |
| 1 | 7:4 | Reserved | Keep at zero |
| 1 | 3:0 | `versionPTP` | 2 for IEEE 1588-2008 |
| 2:3 | 15:0 | `messageLength` | Total message length in bytes |
| 4 | 7:0 | `domainNumber` | 0 for the default and gPTP domains |
| 5 | 7:0 | Reserved | Keep at zero |
| 6:7 | 15:0 | `flags` | Two-step, unicast, and profile flags |
| 8:15 | 63:0 | `correctionField` | Residence-time correction, signed nanoseconds scaled by \(2^{16}\) |
| 16:19 | 31:0 | Reserved | Keep at zero |
| 20:27 | 63:0 | `sourcePortIdentity.clockIdentity` | Grandmaster or sender clock identity |
| 28:29 | 15:0 | `sourcePortIdentity.portNumber` | Sender port number |
| 30:31 | 15:0 | `sequenceId` | Per-message sequence counter |
| 32 | 7:0 | `controlField` | Legacy control field |
| 33 | 7:0 | `logMessageInterval` | Sync interval as a power of two, signed |

The correction field is the reason gPTP can cross a switch. Each transparent
clock adds its residence time to the field, in units of \(2^{-16}\) ns, so the
slave subtracts the accumulated forwarding delay before it runs the servo.

The PHY modes and their canonical clocks are:

| Mode | Rate | Data lines | Edges | Clock | Eye |
|:--|--:|--:|--:|--:|--:|
| MII | 100 Mbit/s | 4 | 1 | 25 MHz | 40 ns |
| MII | 10 Mbit/s | 4 | 1 | 2.5 MHz | 400 ns |
| RMII | 100 Mbit/s | 2 | 1 | 50 MHz | 20 ns |
| RMII | 10 Mbit/s | 2 | 1 | 5 MHz | 200 ns |
| RGMII | 1 Gbit/s | 4 | 2 | 125 MHz | 4 ns |
| RGMII | 100 Mbit/s | 4 | 1 | 25 MHz | 40 ns |
| RGMII | 10 Mbit/s | 4 | 1 | 2.5 MHz | 400 ns |

The table lists raw eyes; the timing budget subtracts setup, hold, skew,
jitter, and duty distortion from them. The 10 Mbit/s eyes are hundreds of
nanoseconds, so only the 4 ns RGMII eye needs a board-level analysis.

### Implementation

The header has four parts: `phy_mode_timing()` derives and validates the bus
clock; `DescriptorRing<N>` is the ownership ring; `EthMacDma` stores the two
rings, the frame pools, and the driver state and exposes `transmit()`,
`deliver()`, `receive()`, and `step()`; `PtpClock` and `PtpPiServo` do the
timestamp arithmetic and the bounded PI correction.

Error precedence is deliberate: null address, invalid length, full ring,
descriptor not complete, empty ring. One generic error would hide which budget
failed.

The MAC state is stored, not inferred: `reset`, `ready`, `tx_busy`, `overrun`.
An overrun is sticky until `clear_overrun()`, so a late pass cannot erase the
evidence. The RX path re-arms the descriptor before returning the frame;
forgetting that loses one descriptor per frame.

`DescriptorRing` owns the ownership bit. `produce` refuses a null address or an
out-of-range length before the full check, so a misconfiguration is not reported
as a full ring. `complete` and `consume` are separate stages: a descriptor owned
by the DMA is not yet reclaimable.

```cpp
@@EXCERPT:code/include/eth/ch28_mac_ptp.hpp:262:316@@
```

`EthMacDma::transmit` copies the frame once, marks a full ring as a sticky overrun, and does not let a later success erase the evidence. `receive` re-arms the descriptor before returning the frame; forgetting that line loses one descriptor per frame.

```cpp
@@EXCERPT:code/include/eth/ch28_mac_ptp.hpp:393:479@@
```

The four PTP timestamps yield one path delay and one offset. The asymmetry term is halved with floor division, so the correction is deterministic on the nanosecond grid.

```cpp
@@EXCERPT:code/include/eth/ch28_mac_ptp.hpp:576:601@@
```

The PI servo accumulates in ns·s, clamps the phase to one second, and freezes the integrator when the actuator is already saturated in the direction the error is pushing it.

```cpp
@@EXCERPT:code/include/eth/ch28_mac_ptp.hpp:630:661@@
```

The test excerpt pins the RX boundary: four deliveries fill a four-deep ring
and the fifth is `ring_full`, with the overrun counter incremented.

```cpp
@@EXCERPT:code/tests/test_ch28.cpp:308:317@@
```

The PTP excerpt fixes the signs: a slave 500 ns ahead yields a positive offset,
a 40 ns forward/reverse asymmetry biases the raw offset by 20 ns but the
correction restores it, and a slave behind yields a negative offset.

```cpp
@@EXCERPT:code/tests/test_ch28.cpp:322:346@@
```

Saturation and a zero interval are the two servo edges: a one-second offset
saturates at 200,000 ppb, and a zero `dt` holds the last output and the
integrator.

```cpp
@@EXCERPT:code/tests/test_ch28.cpp:384:389@@
```

**Footprint.** `EthFrame` is 1520 bytes; `DescriptorRing<8>` is 108 bytes on a
32-bit target; `EthMacDma<8,8>` holds about 24 KiB of frame pools plus rings
and counters. A production driver places buffers in DMA-capable SRAM and stores
only addresses, making the path zero-copy; the host model keeps arrays so tests
can inspect bytes.

**Cost.** `produce`, `complete`, `consume`, `full`, and `empty` touch a fixed
number of descriptor fields. `transmit` copies the frame once; `step` processes
at most \(k\) completions; `PtpClock` and `PtpPiServo::update` perform fixed
arithmetic. `reset()` clears each descriptor once, and the RX arming loop in
`start()` touches each descriptor once.

**MISRA C++:2023 rationale.** Every narrowing conversion is explicit:
`static_cast<u32>` at the address boundary, `static_cast<u64>` before the
picosecond products, and `static_cast<i64>` before the signed PTP subtraction.
There is no pointer arithmetic, `reinterpret_cast`, bit-field, dynamic
allocation, exception, RTTI, or virtual dispatch. The explicit count makes
`full` and `empty` total functions, and `Expected` makes every refusal visible.

### Lab 1 — Guided: Size the ring for a three-frame burst

Start with the Line 6 numbers: 100 Mbit/s, 64-byte frames, a 1 ms cycle, a
three-frame burst, and a 20 µs service interval. Compute \(T_f=6.72\) µs and
\(N_{\min}=3+\lceil20/6.72\rceil+1=7\). Round to 8 and explain why a
three-descriptor ring is four short, not one short: the burst needs three slots,
the service interval can complete three more, and one frame is in flight.

Instantiate `DescriptorRing<3>` and reproduce the failure: produce one frame,
then a three-frame burst, and observe that the third burst frame returns
`ring_full`. Change the template argument to 8 and show that all three frames
are admitted with one frame still in flight. Then call `EthMacDma<3,4>` and
`step()` to see the sticky overrun state and the counter. The deliverable is a
table with columns for burst size, service interval, \(T_f\), \(N_{\min}\), the
chosen \(N\), and the overrun count at \(N-1\) and \(N\).

### Lab 2 — Independent: Derive the PTP offset from a capture

Capture a two-step exchange on the bench. The master sends Sync at
\(t_1=1{,}000{,}000\) ns and the slave receives at \(t_2=1{,}000{,}600\) ns.
The slave sends Delay_Req at \(t_3=2{,}000{,}000\) ns and the master receives
at \(t_4=1{,}999{,}600\) ns. Compute the path delay and offset with `PtpClock`
and confirm the sign: positive means the slave is ahead of the master.

Repeat the capture with a 40 ns forward bias, so \(t_2=1{,}000{,}620\) ns and
\(t_4=1{,}999{,}580\) ns. Show that the path delay is unchanged at 100 ns but
the raw offset moves from 500 ns to 520 ns, and that subtracting half the
asymmetry restores 500 ns. Then feed the offset into `PtpPiServo` once per
second for 60 s and plot the error. The deliverable is the timestamp table, the
two offset values, and the settling curve.

### Lab 3 — Challenge: Close the cold-corner budget

Take the station to the cold corner: the crystal error rises to 2400 ppb and
the RGMII PHY skew rises from 0.5 ns to 0.9 ns. Keep the 1 Gbit/s link and the
1 ms cycle. Recompute the RGMII eye budget; show that the margin falls from
0.45 ns to 0.05 ns, and decide whether the link still closes. Then enable the
PI servo with \(K_p=1\) and \(K_i=0.25\), start with a 1000 ns offset, and show
that the error reaches less than 5 ns within 60 updates.

Finally, inject a three-frame burst while one descriptor is in flight and
confirm that the 8-slot ring admits it. Reduce the ring to 3 and show that the
watchdog frame is the one refused. The deliverable is a one-page budget with
columns for PHY eye, PTP offset, ring occupancy, and margin, plus a test that
fails if the ring returns to 3 or the servo loses its integral term.

### Common Pitfalls

::: {.pitfall title="Sizing the ring for average load"}
A 2 percent average link load says nothing about burst admission. The ring must
hold the worst-case burst plus the frames that complete during the service
interval plus the frame in flight. Line 6's three-descriptor ring held one
frame per cycle but was four short for a three-frame burst. Compute
\(N_{\min}\) from \(B\), \(S\), and \(T_f\), then round up and keep the
overrun counter visible.
:::

::: {.pitfall title="Setting OWN without a memory barrier"}
The ownership bit is a contract between the CPU and the DMA, and the contract
includes ordering. If the frame write or the descriptor write is still in a
write buffer when the doorbell rings, the DMA can read stale bytes or a stale
length. Clean the frame and descriptor from the data cache, execute the barrier,
then ring the doorbell. On completion, invalidate the descriptor before reading
the status.
:::

::: {.pitfall title="Budgeting RGMII at the full clock period"}
At 125 MHz the clock period is 8 ns, but a DDR interface captures on both
edges, so the data eye is 4 ns. Setup, hold, board skew, PHY skew, jitter, and
duty distortion must fit inside 4 ns, not 8 ns. A board that passes a 25 MHz MII
check can fail RGMII: the same 0.5 ns skew is an eighth of the eye, not a
hundredth. Run the timing budget at the fastest mode the port will use.
:::

::: {.pitfall title="Proportional-only PTP and unclamped integral"}
A proportional servo leaves a steady-state offset equal to the frequency error
divided by the gain. A 2400 ppb crystal error with unit gain leaves 2.4 µs. Add
the integral term, but clamp the output to the oscillator's pull-in range and
freeze the integrator when the output is saturated in the direction the error
is pushing.
:::

### Chapter Summary

Ethernet determinism is a set of three budgets expressed in different units.
The PHY budget is nanoseconds in a data eye; the ring budget is descriptors
during a service interval; the PTP budget is nanoseconds of phase error after
the path asymmetry is removed. A port that closes two budgets and ignores the
third still loses frames, and the failure usually appears as a protocol symptom
one layer above the cause.

The 64-byte minimum frame occupies 84 byte times: 6.72 µs at 100 Mbit/s and
672 ns at 1 Gbit/s. Store-and-forward latency includes that transfer time
without the inter-frame gap; cut-through includes only the lookahead. The ring
must hold the burst, the completions during the service interval, and the
in-flight frame. The PTP exchange yields path delay from the sum of the legs and
offset from the difference; asymmetry biases the offset by half its value. The
PI servo removes the steady-state offset proportional control leaves, and the
clamp stops the integrator demanding more correction than the oscillator can
deliver.

Line 6 failed because a three-descriptor ring met a three-frame burst with one
frame already in flight, and the refusal was not propagated to the application.
The repair was arithmetic: eight descriptors, an overrun counter, a PI servo
with an integral term, and a test that fails at the exact boundary.

### Exercises

#### Exercise 1

An RGMII port runs at 1 Gbit/s with a 125 MHz clock. The receiver needs 1.2 ns
of setup and 0.8 ns of hold; the board skew is 0.35 ns, the PHY output skew is
0.9 ns, the clock jitter is 0.3 ns, and the duty distortion is 0.4 ns. Compute
the data eye, the timing sum, and the margin. Repeat for 100 Mbit/s RGMII and
for MII at 100 Mbit/s. Which mode has the least margin, and how much? What is
the largest PHY skew that still closes the 1 Gbit/s link?

#### Exercise 2

A port runs 128-byte frames at 100 Mbit/s with a 30 µs service interval and a
worst-case burst of four frames. Compute \(T_f\), \(N_{\min}\), and the
utilization of a 1 ms cycle. Repeat at 1 Gbit/s. Then compute the overrun count
after a burst of six frames when the ring holds five descriptors and one frame
is in flight. Explain why the answer does not depend on the frame payload
beyond its length.

#### Exercise 3

Compute the store-and-forward latency for a 64-byte and a 1518-byte frame at
100 Mbit/s and 1 Gbit/s, using \(t_{\text{phy,tx}}=120\) ns,
\(t_{\text{mac}}=800\) ns, and \(t_{\text{phy,rx}}=150\) ns. Compute the
cut-through latency for lookaheads of 6 and 64 bytes at both rates. Which
combinations meet a 10 µs forwarding budget? Which combination forwards a frame
whose FCS is later found to be bad, and what does fragment-free forwarding
change?

#### Exercise 4

A PTP exchange reports \(t_1=4{,}000{,}000\) ns, \(t_2=4{,}000{,}750\) ns,
\(t_3=5{,}000{,}000\) ns, and \(t_4=5{,}001{,}250\) ns. Compute the two legs,
the path delay, and the offset. State whether the slave is ahead of or behind
the master. Then apply a forward-minus-reverse asymmetry of \(-60\) ns and
recompute the raw and corrected offset. Finally, derive the peer-delay formula
for a link with \(t_1=0\), \(t_2=200\), \(t_3=300\), and \(t_4=520\) ns.

#### Exercise 5

A PI servo uses \(K_p=0.5\) ppb/ns and \(K_i=0.125\) ppb/(ns·s), with a 1 s
update interval and a constant oscillator error of 1000 ppb. Compute
\(\omega_n\), \(\zeta\), and the proportional-only steady-state offset. Then
compute the first three updates starting from \(e_0=2000\) ns and \(I_0=0\).
Show that the integral state converges to \(8000\) ns·s, and explain what the
anti-windup rule does when the output reaches the 200,000 ppb clamp.

### Connections

Chapter 4's DMA ownership rules are the memory-ordering half of this chapter's
descriptor ring; the ring arithmetic is unsafe without the cache clean and the
barrier. Chapter 9's zero-copy pools supply the fixed-capacity buffers that the
descriptors point at, and Chapter 8's response-time analysis supplies the
deadline that the forwarding latency must fit. Chapter 29 builds EtherCAT on
the same MAC and uses a distributed clock whose arithmetic is a close cousin of
the PTP servo. Chapter 30 uses this port for PROFINET RT and IRT, where the
frame schedule and the watchdog make the ring budget visible at the application
layer. Chapter 31 carries the same timestamps into CIP Sync, Chapter 32 extends
gPTP into TSN and the time-aware shaper, and Chapter 34 applies RGMII and
automotive PHY timing to 100BASE-T1 and 1000BASE-T1. Appendix D compares the
industrial Ethernet profiles; this chapter supplies the port-level arithmetic
they all assume.