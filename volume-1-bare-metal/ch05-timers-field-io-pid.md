## Timers, Field I/O, PID

::: {.chaptermeta}
Chapter 5 of 37 · Volume I · test_ch05
:::

::: {.designcard title="Core invariant"}
A control loop is a periodic task whose deadline and jitter are set by the
timer that triggers it and by the work done inside the ISR. The loop is
correct only when the derivative is computed against the interval that was
actually measured, the field signal is converted with its unit and saturation
intact, and the integrator is stopped before it can store an output the
actuator never received.
:::

A paper mill has a winder that sings. The tension loop runs at 400 Hz on a
45 kW servo with a PID tuned on a quiet bench. On the line it develops a
70 Hz limit cycle, heard over the dryer section, only above 60 % speed when
the scanner loads the PLC. The crew replaces the encoder, drive, and motor;
the singing remains. The failure is not in the plant but in the arithmetic of
the controller's time base.

This chapter follows the signal from timer to PWM compare. It derives
control-loop jitter, the Qm.n fixed-point representation, 4–20 mA and 0–10 V
scaling, noise filters, and a discrete PID that survives a saturated
actuator. The result is a loop whose period, unit, and output limit are
properties of the code, not the bench.

### Learning Objectives

By the end of this chapter the reader can:

1. Decode the STM32G4 advanced-control timer from `CR1` through `BDTR`, and
   explain how `PSC`, `ARR`, `CCR`, `RCR`, center alignment, dead time, and
   `UG` set period and sample instant.
2. Measure jitter as ISR latency plus preemption, timestamp a sample, and
   compute the phase error and derivative stability limit.
3. Represent a field signal in Qm.n, prove its range and resolution, and
   implement saturating add, multiply, round, and clamp without undefined
   behaviour.
4. Scale a 4–20 mA loop and 0–10 V divider into counts and engineering units,
   including a 100 Ω shunt at 3.3 V, and locate quantization error.
5. Implement an EMA, median-of-five, and slew limiter, and choose the filter
   from the noise spectrum.
6. Implement a discrete PID with derivative-on-measurement, conditional
   anti-windup, output clamping, and bumpless transfer, and verify each
   property in a failing host test.

### The Problem

#### Problem — the singing winder

The winder's 45 kW servo closes its current loop on TIM1 every \(50\,\mu s\),
a 20 kHz rate. The ISR starts an ADC conversion, runs the PID, and writes a
new PWM compare value; the outer tension loop at 400 Hz supplies the setpoint.
The bench shows a clean current step, the line a 70 Hz oscillation that grows
to the current limit, collapses, and grows again.

The timer period is exact; the instant at which the ISR reads and writes is
not. It is delayed by ISR entry and by higher-priority handlers:

$$
t_{\text{jitter}} = t_{\text{ISR latency}} + t_{\text{preemption}}.
$$

| Symbol | Meaning | Unit |
| :-- | :-- | :-- |
| \(t_{\text{jitter}}\) | sampling-instant variation of one period | s |
| \(t_{\text{ISR latency}}\) | entry delay from the timer event to the first PID instruction | s |
| \(t_{\text{preemption}}\) | time consumed by a higher-priority handler | s |

On the drive, entry costs \(12\,\mu s\) and the scanner DMA handler up to
\(43\,\mu s\). The jitter is \(55\,\mu s\), larger than the period. At the
2 kHz crossover the phase error is \(2\pi \cdot 2000 \cdot 55\,\mu s =
0.69\) rad, about 40°, against a 48° margin. The loop has lost most of its
margin before the derivative is considered.

The derivative removes the rest:

$$
d_k = \frac{m_k - m_{k-1}}{T_s},
$$

with \(T_s = 50\,\mu s\). When the actual interval is \(T_s + j_k\), the
effective gain is

$$
K_{d,\text{eff}} = \frac{K_d T_s}{T_s + j_k}.
$$

| Symbol | Meaning | Unit |
| :-- | :-- | :-- |
| \(d_k\) | derivative estimate at sample \(k\) | engineering unit/s |
| \(m_k\) | measurement at sample \(k\) | engineering unit |
| \(T_s\) | nominal derivative step | s |
| \(j_k\) | interval error of sample \(k\) | s |
| \(K_d\) | derivative gain | output/(engineering unit/s) |
| \(K_{d,\text{eff}}\) | derivative gain actually applied | output/(engineering unit/s) |

With \(j_k\) in \([-45, +55]\,\mu s\), the gain runs from \(0.48K_d\) at
\(105\,\mu s\) to \(10K_d\) at \(5\,\mu s\). The 5 µs case is real: the
previous sample was delayed by the DMA handler, the next timer event is
pending, and its ISR enters 5 µs after the previous returns. The derivative
then differentiates one count of ADC noise over 5 µs and injects a current
spike.

The timer is not inaccurate; it is the most accurate element in the chain.
The failure is that the derivative uses a nominal step while the measurement
arrives on a jittered grid. Once \(j/T_s\) approaches one, the derivative is a
random gain on sensor noise.

The second face is the field signal. A 4–20 mA current becomes a voltage
across a shunt, is divided, and is digitized by a 12-bit ADC. A firmware that
stores the raw count in a `u16` and multiplies it by a bench gain has created
an implicit unit system that nobody can audit. When the transmitter or shunt
changes, the count at 4 mA moves, the loop zero moves, and the integrator
winds up against a limit computed for the old sensor. The singing winder and
the drifting tension zero are the same defect: the loop does not carry its
time base and its unit through the computation.

### The Solution

The solution is a loop whose time base is measured and whose unit is typed.

- The timer triggers with preloaded `ARR` and shadowed `CCR`: a new period or
  pulse is adopted at the update event, never in the middle of one.
- A free-running counter or input capture timestamps each sample;
  \(\Delta t_k\) feeds both the integral and the derivative.
- The field signal is Qm.n with explicit range, resolution, and saturation;
  scale and offset come from the fitted shunt, divider, reference, and ADC.
- The derivative acts on the measurement, so a setpoint step does not kick
  the output.
- The integrator is conditional: at a limit it holds when the error pushes
  further in; back-calculation is the smooth equivalent.
- The output is clamped once, and a gain change recomputes the integral state.

The invariant: the derivative uses the interval that elapsed, the field signal
the sensor that is fitted, and the integrator the output the actuator
received. Each is host-testable and fails loudly when its mechanism is
removed.

### Theoretical Foundations & Hardware Architecture

#### The advanced-control timer is a state machine with a shadow layer

The STM32G4 TIM1 is a 16-bit advanced-control timer clocked up to 170 MHz.
`CNT` counts up, down, or up and down. `PSC` divides the input clock; `ARR`
sets the period; `CCR1`–`CCR4` set duty and sample instants; `RCR` extends
the update event over several periods in center-aligned mode.

`ARR` and `CCR` have a preload and an active register. A software write lands
in the preload; the active register adopts it at the update event. `CR1.ARPE`
enables the `ARR` preload; without it a write takes effect immediately and can
stretch the current period. `CCR` shadows the same way, so a compare written
during the active pulse does not disturb that pulse. This is the "no torn
update" rule of Chapter 4 in the PWM domain.

`CR1.CMS` selects the counting mode. `CMS = 00` is edge-aligned: the counter
runs 0..`ARR` and wraps; the output is set on compare and cleared at update.
`CMS = 01`, `10`, and `11` are center-aligned: the counter runs up to `ARR`,
down to zero, up again, and the output is symmetric about the midpoint. A
center-aligned period is \(2\cdot\text{ARR}\) ticks, because the peak is
visited once per up/down cycle. It halves the period of the dominant ripple
harmonic in a three-phase bridge, moving switching energy to twice the PWM
frequency, and doubles the update events, which the PID's \(\Delta t\) must
account for.

`BDTR` is the dead-time and break unit. `CH1` and `CH1N` (and `CH2/CH2N`,
`CH3/CH3N`) are never high together; the generator inserts a gap between the
falling edge of one output and the rising edge of its complement. The gap is
encoded in `BDTR.DTG[7:0]` in units of \(t_{\text{DTS}} = 1/f_{\text{DTS}}\).
Tick ranges 0–127 use 1 tick/count, 128–254 use 2, 256–504 use 8, and
512–1008 use 16; values between groups round up. One byte covers 0–1008 ticks
by spending resolution where the dead time is short. Above 1008 ticks the
encoder saturates to `0xFF`, which `valid()` rejects.

`BDTR.MOE` is the main output enable, `BKE` enables break, and `BKP` selects
its polarity. A break asynchronously clears `MOE` and forces the outputs
inactive. It is the hardware path for an over-current comparator or drive
fault; it does not wait for the PID, the ISR, or the scheduler. A
complementary pair without a break input has left its fastest protection
unconnected.

`EGR.UG` generates an update event under software control. It loads the
preload registers before the first period and lets a test force the shadow
layer without waiting for the counter. It also reloads `CNT`, so it is not for
casual use during a running PWM.

Input capture uses the same channels differently. `CCMR1.CC1S` selects the
pin, `CCER.CC1E` enables capture, and `CCER.CC1P` selects the edge. The
captured value is copied to `CCR1` under the same shadow discipline. A capture
is a timestamp, and a timestamp is the honest measure of the interval between
samples. In encoder mode, `SMCR.SMS = 001`, `010`, or `011` selects quadrature
decoding on `TI1` and `TI2`, and `CNT` counts with the shaft. The peripheral
that generates the PWM can measure the position it controls.

#### The field signal is a current, a voltage, and a count

A 4–20 mA transmitter is a current source: within its compliance range the
loop current is independent of line resistance. The receiver converts it with
shunt \(R_{\text{shunt}}\):

$$
V = I \, R_{\text{shunt}}.
$$

| Symbol | Meaning | Unit |
| :-- | :-- | :-- |
| \(V\) | voltage across the shunt | V |
| \(I\) | loop current | A |
| \(R_{\text{shunt}}\) | shunt resistance | Ω |

The 4 mA live zero is the diagnostic channel: a reading below about 3.6 mA
is an open circuit or fault, not a valid zero. A 0–10 V input is a voltage
source, divided before the ADC:

$$
V_{\text{ADC}} = V_{\text{in}} \frac{R_2}{R_1 + R_2}.
$$

| Symbol | Meaning | Unit |
| :-- | :-- | :-- |
| \(V_{\text{ADC}}\) | voltage at the ADC pin | V |
| \(V_{\text{in}}\) | field voltage, 0–10 V | V |
| \(R_1\) | upper divider resistor | Ω |
| \(R_2\) | lower divider resistor | Ω |

The divider sets the input resistance \(R_i = R_1 + R_2\). The ADC converts
the pin voltage to a count:

$$
c = \frac{V_{\text{ADC}}}{V_{\text{ref}}} \left(2^N - 1\right),
$$

where \(N\) is the resolution and \(V_{\text{ref}}\) the reference. The
inverse, count to engineering unit, is affine:

$$
x = \text{scale} \cdot c + \text{offset}.
$$

| Symbol | Meaning | Unit |
| :-- | :-- | :-- |
| \(c\) | ADC count | count |
| \(N\) | ADC resolution in bits | bit |
| \(V_{\text{ref}}\) | ADC reference voltage | V |
| \(x\) | engineering value | engineering unit |
| \(\text{scale}\) | engineering units per count | unit/count |
| \(\text{offset}\) | engineering value at count zero | unit |

For an AC signal the energy-carrying quantity is RMS:

$$
U_{\text{RMS}} = \sqrt{\frac{1}{T} \int_0^T u^2(t)\,dt}.
$$

| Symbol | Meaning | Unit |
| :-- | :-- | :-- |
| \(U_{\text{RMS}}\) | root-mean-square voltage | V |
| \(u(t)\) | instantaneous voltage | V |
| \(T\) | averaging interval, an integer number of periods | s |

A sine has \(U_{\text{RMS}} = U_{\text{peak}}/\sqrt{2}\). Averaging rectified
samples without squaring computes the mean absolute value, not the RMS.

#### The ADC sequence and the trigger

`ADC1_SQR1.L` sets the sequence length and `SQ1`–`SQ4` select channels.
`ADC1_CFGR.CONT` enables continuous conversion; `DISCEN` enables one step per
trigger. The loop triggers the ADC from the timer update, fixing the sample
instant. `OVRMOD` chooses whether a new result overwrites an unread one;
overwrite is right for control, because the latest measurement is more useful
than a queue of stale ones.

### Mathematical Derivations

#### 1. Jitter, measured interval, and the derivative stability condition

Let the nominal period be \(T_s\) and let sample \(k\) occur at

$$
t_k = t_0 + kT_s + j_k,
$$

where \(j_k\) is that sample's jitter. The interval the controller observes is

$$
\Delta t_k = t_k - t_{k-1} = T_s + j_k - j_{k-1}.
$$

| Symbol | Meaning | Unit |
| :-- | :-- | :-- |
| \(t_k\) | sampling instant of sample \(k\) | s |
| \(t_0\) | time origin | s |
| \(k\) | sample index | index |
| \(T_s\) | nominal control period | s |
| \(j_k\) | jitter of sample \(k\) | s |
| \(\Delta t_k\) | measured interval between samples | s |

The measured-interval derivative is

$$
d_k = \frac{m_k - m_{k-1}}{\Delta t_k}.
$$

Using the nominal interval instead gives

$$
\hat d_k = \frac{m_k - m_{k-1}}{T_s},
$$

so the error of the nominal estimate is

$$
\hat d_k - d_k = \frac{m_k - m_{k-1}}{T_s} \cdot
                 \frac{j_k - j_{k-1}}{T_s + j_k - j_{k-1}}.
$$

| Symbol | Meaning | Unit |
| :-- | :-- | :-- |
| \(d_k\) | derivative estimate with measured interval | unit/s |
| \(\hat d_k\) | derivative estimate with nominal interval | unit/s |
| \(m_k\) | measurement at sample \(k\) | unit |

The relative error is the interval error divided by the interval. Since
\(|j_k - j_{k-1}|\) can approach \(2 t_{\text{jitter}}\),

$$
\frac{|\hat d_k - d_k|}{|d_k|} \le
\frac{2 t_{\text{jitter}}}{T_s - 2 t_{\text{jitter}}}.
$$

The gain actually applied under interval error \(j\) is

$$
\frac{K_{d,\text{eff}}}{K_d} = \frac{T_s}{T_s + j}.
$$

Keeping that gain within a factor \(1/G_m\) of nominal, where \(G_m\) is the
gain margin, gives

$$
\frac{1}{1 + j/T_s} > \frac{1}{G_m}
\quad\Longleftrightarrow\quad
j < T_s (G_m - 1).
$$

| Symbol | Meaning | Unit |
| :-- | :-- | :-- |
| \(T_s\) | nominal control period | s |
| \(G_m\) | loop gain margin | 1 |
| \(j\) | interval error | s |

For the drive, \(T_s = 50\,\mu s\) and \(G_m = 2\), so the limit is
\(j < 50\,\mu s\) while the measured jitter is \(55\,\mu s\). The loop is
outside its stability condition before any ADC noise enters. Measuring the
interval does not change the gain; it makes the gain correct for the interval
that elapsed and removes the phase error of a false time step. The remaining
cure is to keep the interval above the limit: reduce jitter with a priority
ceiling, halve the loop rate to 10 kHz, or reject samples outside a sanity
band.

The integral contribution \(K_i e_k \Delta t_k\) changes by \(\Delta t_k/T_s\),
from 0.1 to 2.1. The integrator's time constant absorbs a slow gain error, but
not an interval that collapses to 5 µs.

#### 2. Fixed point Qm.n: range, resolution, product, and saturation

A Qm.n value stores real \(x\) as integer \(r\):

$$
x = r \, 2^{-n}, \qquad r \in \left[-2^{m+n-1}, 2^{m+n-1} - 1\right].
$$

| Symbol | Meaning | Unit |
| :-- | :-- | :-- |
| \(x\) | represented real value | engineering unit |
| \(r\) | stored integer | count |
| \(m\) | number of integer bits, including sign | bit |
| \(n\) | number of fractional bits | bit |

The representable range is

$$
x \in \left[-2^{m-1}, \; 2^{m-1} - 2^{-n}\right],
$$

and the resolution is \(2^{-n}\). Q10.6 spans
\([-512, 511.984375]\) with resolution \(0.015625\). The storage is a 32-bit
integer, but the Q format, not the storage width, defines the range. A
`FixedQ<10,6>` that saturated at the `i32` limits would behave as Q31.0.

The product of two Qm.n values is

$$
(a\,2^{-n})(b\,2^{-n}) = ab\,2^{-2n},
$$

so the raw product has \(2n\) fractional bits. Dividing by \(2^n\) returns to
Qm.n; integer division truncates toward zero:

$$
r_{ab} = \operatorname{trunc}\left(\frac{r_a r_b}{2^n}\right).
$$

| Symbol | Meaning | Unit |
| :-- | :-- | :-- |
| \(r_a, r_b\) | raw operands | count |
| \(r_{ab}\) | raw product shifted back to Qm.n | count |
| \(n\) | fractional bits | bit |

Round-to-nearest adds half the divisor for a positive product and subtracts it
for a negative one:

$$
r_{ab} = \operatorname{trunc}\left(
\frac{r_a r_b + \operatorname{sgn}(r_a r_b)\,2^{n-1}}{2^n}\right).
$$

Truncation loses at most one count, \(2^{-n}\) in engineering units; rounding
halves that bias.

Saturation clamps an exact sum that exceeds the Qm.n range:

$$
r_{a+b} = \min\left(2^{m+n-1}-1, \max\left(-2^{m+n-1}, r_a + r_b\right)\right).
$$

| Symbol | Meaning | Unit |
| :-- | :-- | :-- |
| \(r_{a+b}\) | saturated raw sum | count |
| \(m\) | integer bits | bit |

Saturation is documented behaviour, not an error path to ignore. The test
must exercise the boundary. A saturating add that wraps instead turns two
large positive values into a large negative one.

#### 3. Field I/O scaling with a numeric example

A 4–20 mA transmitter drives a \(100\,\Omega\) shunt: \(0.4\,\text{V}\) at
4 mA and \(2.0\,\text{V}\) at 20 mA. With a 3.3 V reference and a 12-bit ADC,

$$
c_{4} = \frac{0.4}{3.3}\cdot 4095 = 496.36 \rightarrow 496,
\qquad
c_{20} = \frac{2.0}{3.3}\cdot 4095 = 2481.8 \rightarrow 2482.
$$

For a 0–10 bar range,

$$
\text{scale} = \frac{10 - 0}{2482 - 496} = \frac{10}{1986} = 0.005035\ \text{bar/count},
$$

$$
\text{offset} = 0 - \text{scale}\cdot 496 = -2.4975\ \text{bar}.
$$

| Symbol | Meaning | Unit |
| :-- | :-- | :-- |
| \(c_4, c_{20}\) | ADC counts at 4 mA and 20 mA | count |
| \(\text{scale}\) | engineering units per count | bar/count |
| \(\text{offset}\) | engineering value at count zero | bar |

Count 1489 maps to \(0.005035 \cdot 1489 - 2.4975 = 5.0\) bar, and count 2482
maps to 10.0 bar. The quantization step is 0.005 bar, 0.05 % of full scale:
the resolution the loop can see, and the size of one count of derivative noise.

The 0–10 V divider with \(R_1 = 30\,\text{k}\Omega\) and
\(R_2 = 10\,\text{k}\Omega\) has ratio

$$
\frac{R_2}{R_1 + R_2} = \frac{10}{40} = 0.25,
$$

so 10 V becomes 2.5 V at the ADC pin, or 3102 counts at 3.3 V. The input
resistance is 40 kΩ. The divider changes the scale, not the affine structure.

#### 4. Filters: EMA, median-of-five, and slew limit

The exponential moving average is

$$
y_k = \alpha x_k + (1-\alpha) y_{k-1}, \qquad 0 < \alpha \le 1.
$$

| Symbol | Meaning | Unit |
| :-- | :-- | :-- |
| \(y_k\) | filtered value at sample \(k\) | unit |
| \(x_k\) | raw sample at sample \(k\) | unit |
| \(\alpha\) | filter weight | 1 |

For cutoff \(f_c\) and sample interval \(\Delta t\),

$$
\alpha = \frac{\Delta t}{\Delta t + \frac{1}{2\pi f_c}}.
$$

| Symbol | Meaning | Unit |
| :-- | :-- | :-- |
| \(f_c\) | cutoff frequency | Hz |
| \(\Delta t\) | sample interval | s |
| \(\alpha\) | filter weight | 1 |

The step response is \(y_n = 1 - (1-\alpha)^n\). For \(f_c = 10\,\text{Hz}\)
and \(\Delta t = 1\,\text{ms}\), \(\alpha = 0.0591\) and the 63 % point is
about 16 samples. The EMA is cheap and smooth but does not reject one outlier:
a bad sample moves the state by \(\alpha\) and takes several samples to
recover.

The median-of-five sorts five samples and returns the third. A single spike is
either the largest or the smallest value and never becomes the median; the
cost is a fixed sort with no allocation. It is nonlinear, suits impulsive
noise, and has no usual frequency response.

The slew limit bounds the rate of change:

$$
\left|y_k - y_{k-1}\right| \le \dot y_{\max} \Delta t.
$$

| Symbol | Meaning | Unit |
| :-- | :-- | :-- |
| \(\dot y_{\max}\) | maximum slew rate | unit/s |
| \(\Delta t\) | sample interval | s |

A slew limiter is a rate contract, not a filter. It protects an actuator from
a step command and must be applied after the PID, not inside the derivative,
where it would hide the rate being measured.

#### 5. Discrete PID: positional and incremental forms

The continuous PID is

$$
u(t) = K_p e(t) + K_i \int_0^t e(\tau)\,d\tau + K_d \frac{de(t)}{dt}.
$$

| Symbol | Meaning | Unit |
| :-- | :-- | :-- |
| \(u(t)\) | controller output | output unit |
| \(e(t)\) | error, setpoint minus measurement | engineering unit |
| \(K_p\) | proportional gain | output/unit |
| \(K_i\) | integral gain | output/(unit·s) |
| \(K_d\) | derivative gain | output/(unit/s) |

Sampling at \(t_k\) with interval \(\Delta t_k\) gives the positional form

$$
u_k = K_p e_k + K_i \sum_{j=0}^{k} e_j \Delta t_j
      + K_d \frac{e_k - e_{k-1}}{\Delta t_k}.
$$

Derivative on measurement replaces \(e_k - e_{k-1}\) by
\(-(m_k - m_{k-1})\), because the setpoint is constant over the derivative
horizon:

$$
u_k = K_p e_k + K_i \sum_{j=0}^{k} e_j \Delta t_j
      - K_d \frac{m_k - m_{k-1}}{\Delta t_k}.
$$

| Symbol | Meaning | Unit |
| :-- | :-- | :-- |
| \(u_k\) | output at sample \(k\) | output unit |
| \(e_k\) | error at sample \(k\) | engineering unit |
| \(m_k\) | measurement at sample \(k\) | engineering unit |
| \(\Delta t_k\) | measured interval | s |

The velocity form subtracts \(u_{k-1}\):

$$
\Delta u_k = K_p (e_k - e_{k-1}) + K_i e_k \Delta t_k
             - K_d \left(\frac{m_k - m_{k-1}}{\Delta t_k}
                         - \frac{m_{k-1} - m_{k-2}}{\Delta t_{k-1}}\right).
$$

| Symbol | Meaning | Unit |
| :-- | :-- | :-- |
| \(\Delta u_k\) | output increment | output unit |
| \(e_{k-1}\) | previous error | engineering unit |
| \(\Delta t_{k-1}\) | previous measured interval | s |

The velocity form suits an integrating actuator and makes anti-windup local:
the increment is simply not added at the limit. The positional form suits an
absolute command such as a PWM compare register. This chapter implements the
positional form and uses the velocity identity as a test cross-check.

Conditional integration updates the integrator only when the unconstrained
candidate \(u_k^{*}\) is inside the limits, or when the error pushes back.
The state is also clamped to the range that maps to the output limits:

$$
I_k =
\begin{cases}
\operatorname{clamp}\left(I_{k-1} + e_k \Delta t_k,\
\frac{u_{\min}}{K_i},\ \frac{u_{\max}}{K_i}\right),
  & u_k^{*} \in [u_{\min}, u_{\max}]
   \ \text{or}\ e_k \ \text{drives back},\\
I_{k-1}, & \text{otherwise}.
\end{cases}
$$

| Symbol | Meaning | Unit |
| :-- | :-- | :-- |
| \(I_k\) | integrator state, the sum of \(e_j \Delta t_j\) | unit·s |
| \(u_k^{*}\) | unconstrained candidate output | output unit |
| \(u_{\min}, u_{\max}\) | output limits | output unit |

Back-calculation corrects the integrator by the saturated-output error,

$$
\frac{dI}{dt} = e - \frac{1}{T_t K_i}\left(u - u_{\text{sat}}\right),
$$

where \(T_t\) is the tracking time constant. Its discrete form is
\(I_k = I_{k-1} + e_k \Delta t_k - (u_k - u_k^{\text{sat}})\Delta t_k/(T_t K_i)\).
Both forms stop the integrator storing an output the actuator never received.
The test uses conditional integration because its failure is easy to observe.

Bumpless transfer changes gains without changing the output. For new gains
\(K_p', K_i', K_d'\), the new integrator state must satisfy

$$
u = K_p' e + K_i' I' - K_d' d,
$$

so

$$
I' = \frac{u - K_p' e + K_d' d}{K_i'}.
$$

| Symbol | Meaning | Unit |
| :-- | :-- | :-- |
| \(I'\) | integrator state for the new gains | unit·s |
| \(K_p', K_i', K_d'\) | new gains | mixed |
| \(d\) | derivative estimate | unit/s |

Apply it only when \(K_i' \neq 0\) and after at least one update, then clamp
to the new integral limits. A gain change during a production run is real; a
step in the output is a defect.

### Pattern Recognition

| Cue in the failure report | Mechanism to inspect | Test that proves the fix |
| :-- | :-- | :-- |
| Loop oscillates only under load | ISR latency and preemption; derivative uses nominal \(\Delta t\) | Host test that feeds two different intervals and checks the derivative uses the measured one |
| Period looks correct on a scope but the loop is noisy | `ARR`/`CCR` preload disabled; a write lands mid-period | Test that adopts a new compare only at the update event |
| One motor phase overheats at low duty | Dead time too small, or `BDTR.MOE`/`BKE` not configured | Decode `DTG` and measure the gap between `CH1` and `CH1N` |
| Tension zero drifts after a sensor swap | Scale and offset computed from bench constants, not from shunt/divider | Convert the same counts with two shunt values and check the engineering value |
| Output sticks at the limit and recovers slowly | Integrator windup; clamp applied after integration | Drive the loop into both limits and check the integral state stays bounded |
| Derivative term is quiet on the bench and loud on the line | Derivative on error, or no derivative filter | Step the setpoint and check the output does not kick |
| ADC readings jump by one count | Quantization; derivative amplifies it | Feed a one-count step and measure the output change |

### Structured Diagrams & Register Maps

#### Complementary PWM with dead time and a sample point

This timing diagram shows one center-aligned period of a complementary pair
with `ARR = 8` and `CCR1 = 3`. `CNT` counts up to `ARR`, then down. In PWM
mode 1, `CH1` is high while the counter is below the compare, so the high
pulse is centered on the valley and appears at both ends of this
valley-to-valley view; `CH1N` is its complement with dead time at every
transition. The sample point `▼` is the peak update event, in the low
interval between the two high halves.

```
        up                     peak                     down
 CNT    0  1  2  3  4  5  6  7  8  7  6  5  4  3  2  1  0
        |  |  |  |  |  |  |  |  |  |  |  |  |  |  |  |  |
 CH1    ~~~~~~~~~\___________________________/~~~~~~~~~
 CH1N   ______/~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~\_______
              ^ DT                         DT ^
 ADC    ______________________________▼_______________
                                     update event
                                     sample + PID
```

Two contracts are visible. The high time is \(2\cdot\text{CCR1} = 6\) ticks
of the 16-tick period, so the average voltage is proportional to
`CCR1/ARR`; in a three-phase bridge the dominant ripple component sits at
\(2f_{\text{PWM}}\). The sample point is the peak update event, not an
arbitrary ISR instruction; a software trigger after the PID has run samples
the previous period and adds a period of delay.

#### PID anti-windup state machine

The integrator has three states. `FREE` accepts the new integral candidate.
`HIGH` holds the previous state when the candidate saturates at \(u_{\max}\)
with positive error; `LOW` does the same at \(u_{\min}\) with negative error.
The guards are the header's conditional-integration tests.

```mermaid
stateDiagram-v2
    [*] --> Free
    Free --> High: u* > u_max and e > 0
    Free --> Low: u* < u_min and e < 0
    High --> High: u* > u_max and e > 0
    High --> Low: u* < u_min and e < 0
    High --> Free: otherwise
    Low --> Low: u* < u_min and e < 0
    Low --> High: u* > u_max and e > 0
    Low --> Free: otherwise
```

| Current | Condition | Next | Integral action |
| :-- | :-- | :-- | :-- |
| `FREE` | \(u^* > u_{\max}\) and \(e > 0\) | `HIGH` | hold |
| `FREE` | \(u^* < u_{\min}\) and \(e < 0\) | `LOW` | hold |
| `HIGH` | \(u^* > u_{\max}\) and \(e > 0\) | `HIGH` | hold |
| `HIGH` | \(u^* < u_{\min}\) and \(e < 0\) | `LOW` | hold |
| `HIGH` | otherwise | `FREE` | accept |
| `LOW` | \(u^* < u_{\min}\) and \(e < 0\) | `LOW` | hold |
| `LOW` | \(u^* > u_{\max}\) and \(e > 0\) | `HIGH` | hold |
| `LOW` | otherwise | `FREE` | accept |

The state machine bounds the integral state even under a large, long error.
The test drives both limits and checks that the integral state is still at its
pre-saturation value, not at the value reached by integrating the whole
error.

#### TIM1 register map

Each table names one register. Fields not listed keep their reset value; the
register is 32 bits wide and is accessed as a single word.

**`TIM1_CR1` — control register 1**

| Register | Bits | Field | Reset | Access | Description |
| :-- | :-- | :-- | :-- | :-- | :-- |
| `TIM1_CR1` | `[0]` | `CEN` | 0 | RW | Counter enable |
| `TIM1_CR1` | `[1]` | `UDIS` | 0 | RW | Update disable |
| `TIM1_CR1` | `[2]` | `URS` | 0 | RW | Update request source: overflow/underflow only when 1 |
| `TIM1_CR1` | `[3]` | `OPM` | 0 | RW | One-pulse mode |
| `TIM1_CR1` | `[4]` | `DIR` | 0 | RW | Counting direction, 0 = up |
| `TIM1_CR1` | `[6:5]` | `CMS` | 00 | RW | Center-aligned mode selection |
| `TIM1_CR1` | `[7]` | `ARPE` | 0 | RW | Auto-reload preload enable |
| `TIM1_CR1` | `[9:8]` | `CKD` | 00 | RW | Clock division for the dead-time generator |

**`TIM1_BDTR` — break and dead-time register**

| Register | Bits | Field | Reset | Access | Description |
| :-- | :-- | :-- | :-- | :-- | :-- |
| `TIM1_BDTR` | `[7:0]` | `DTG` | 0x00 | RW | Dead-time generator setup, four encoding groups |
| `TIM1_BDTR` | `[9:8]` | `LOCK` | 00 | RW | Lock configuration until the next reset |
| `TIM1_BDTR` | `[10]` | `OSSI` | 0 | RW | Off-state selection for idle mode |
| `TIM1_BDTR` | `[11]` | `OSSR` | 0 | RW | Off-state selection for run mode |
| `TIM1_BDTR` | `[12]` | `BKE` | 0 | RW | Break enable |
| `TIM1_BDTR` | `[13]` | `BKP` | 0 | RW | Break polarity |
| `TIM1_BDTR` | `[14]` | `AOE` | 0 | RW | Automatic output enable at the next update |
| `TIM1_BDTR` | `[15]` | `MOE` | 0 | RW | Main output enable |
| `TIM1_BDTR` | `[19:16]` | `BKF` | 0x0 | RW | Break input filter length |

**`TIM1_CCER` — capture/compare enable register**

| Register | Bits | Field | Reset | Access | Description |
| :-- | :-- | :-- | :-- | :-- | :-- |
| `TIM1_CCER` | `[0]` | `CC1E` | 0 | RW | Capture/compare 1 output enable |
| `TIM1_CCER` | `[1]` | `CC1P` | 0 | RW | Capture/compare 1 output polarity |
| `TIM1_CCER` | `[2]` | `CC1NE` | 0 | RW | Complementary output 1 enable |
| `TIM1_CCER` | `[3]` | `CC1NP` | 0 | RW | Complementary output 1 polarity |
| `TIM1_CCER` | `[4]` | `CC2E` | 0 | RW | Capture/compare 2 output enable |
| `TIM1_CCER` | `[5]` | `CC2P` | 0 | RW | Capture/compare 2 output polarity |
| `TIM1_CCER` | `[6]` | `CC2NE` | 0 | RW | Complementary output 2 enable |
| `TIM1_CCER` | `[7]` | `CC2NP` | 0 | RW | Complementary output 2 polarity |
| `TIM1_CCER` | `[8]` | `CC3E` | 0 | RW | Capture/compare 3 output enable |
| `TIM1_CCER` | `[12]` | `CC4E` | 0 | RW | Capture/compare 4 output enable |
| `TIM1_CCER` | `[13]` | `CC4P` | 0 | RW | Capture/compare 4 output polarity |

**`ADC1_CFGR` — ADC configuration register**

| Register | Bits | Field | Reset | Access | Description |
| :-- | :-- | :-- | :-- | :-- | :-- |
| `ADC1_CFGR` | `[0]` | `OVRMOD` | 0 | RW | Overrun mode: 0 = preserve, 1 = overwrite |
| `ADC1_CFGR` | `[1]` | `CONT` | 0 | RW | Continuous conversion |
| `ADC1_CFGR` | `[2]` | `DISCEN` | 0 | RW | Discontinuous mode enable |
| `ADC1_CFGR` | `[5:3]` | `DISCNUM` | 000 | RW | Number of conversions per discontinuous trigger |
| `ADC1_CFGR` | `[6]` | `JDISCEN` | 0 | RW | Discontinuous mode for the injected sequence |
| `ADC1_CFGR` | `[7]` | `JQM` | 0 | RW | Injected queue mode |
| `ADC1_CFGR` | `[8]` | `AWD1EN` | 0 | RW | Analog watchdog 1 enable on the regular sequence |
| `ADC1_CFGR` | `[9]` | `JAWD1EN` | 0 | RW | Analog watchdog 1 enable on the injected sequence |
| `ADC1_CFGR` | `[10]` | `JAUTO` | 0 | RW | Automatic injected conversion after the regular sequence |

**`ADC1_SQR1` — regular sequence register 1**

| Register | Bits | Field | Reset | Access | Description |
| :-- | :-- | :-- | :-- | :-- | :-- |
| `ADC1_SQR1` | `[3:0]` | `L` | 0x0 | RW | Regular sequence length, 0–15 |
| `ADC1_SQR1` | `[10:6]` | `SQ1` | 0x00 | RW | Channel selected for sequence step 1 |
| `ADC1_SQR1` | `[15:11]` | `SQ2` | 0x00 | RW | Channel selected for sequence step 2 |
| `ADC1_SQR1` | `[20:16]` | `SQ3` | 0x00 | RW | Channel selected for sequence step 3 |
| `ADC1_SQR1` | `[25:21]` | `SQ4` | 0x00 | RW | Channel selected for sequence step 4 |

### Implementation — Verified C++20

The implementation separates the register map from the arithmetic. `PwmTimer`
owns the timer constants and duty/period arithmetic; `DeadTime` owns the `DTG`
encoding; `FieldInput` owns the sensor scaling; `PidController` owns the loop.
The excerpts show the parts that carry the chapter's invariants.

`encode()` is monotonic and rounds up at every group boundary, so the physical
dead time is never shorter than requested. `decode()` is its inverse.

```cpp
@@EXCERPT:code/include/hal/ch05_pwm_pid.hpp:163:220@@
```

The field-input conversion is an affine map from ADC counts to engineering
units; the current helper applies the shunt equation after the same conversion.

```cpp
@@EXCERPT:code/include/hal/ch05_pwm_pid.hpp:289:324@@
```

The PID update computes the derivative on the measurement, clamps the
integrator to the output limits, and then refuses to integrate further in the
direction that would deepen saturation.

```cpp
@@EXCERPT:code/include/hal/ch05_pwm_pid.hpp:486:538@@
```

The host test drives the integrator into the upper limit with a positive error,
then checks that the integral term has not grown despite the saturated output.

```cpp
@@EXCERPT:code/tests/test_ch05.cpp:176:191@@
```

The verification command is:

```bash
g++ -std=c++20 -Wall -Wextra -Werror -pedantic -Wconversion \
    -Wsign-conversion -Wshadow -Wundef -fno-exceptions -fno-rtti \
    -Icode/include -Icode/tests code/tests/test_ch05.cpp -o /tmp/test_ch05
/tmp/test_ch05
```

The observed result is:

```text
test_ch05: ok
```

The footprint on the Cortex-M4F follows from the data members:

| Object | Size on Cortex-M | Contents |
| :-- | :-- | :-- |
| `FixedQ<10,6>` | 4 B | one `i32` raw word |
| `DeadTime` | 8 B | two `u16`, one `u32` |
| `FieldInput` | 40 B | two `u32`, three doubles, one `u32`, padding |
| `PidController` | 44 B | two gain structures, five floats, one bool, padding |
| `EmaFilter` | 12 B | two floats, one bool, padding |
| `Median5` | 28 B | five floats, one index, one median |
| `SlewLimit` | 12 B | two floats, one bool, padding |

Each timer tick, PID update, EMA sample, and slew-limit sample touches a fixed
number of floating-point operations. The median-of-five is a fixed sort of five
elements, with a comparison count the compiler can see. No operation allocates,
blocks, or throws.

MISRA C++:2023 rationale for the header:

- every narrowing conversion is an explicit `static_cast`;
- the `FixedQ` product is formed in `i64`, so the shift cannot overflow the
  32-bit storage;
- `DeadTime::encode` saturates at code `0xFF` and `valid()` rejects that
  range, so a clamped value cannot be mistaken for a measured one;
- `PwmTimer` holds compile-time addresses and does no integer-to-pointer
  conversion; that belongs to the target adapter;
- `PidController` has no virtual dispatch, exception, or hidden ownership;
- the float variant is FPv4-SP, used only where 24 significand bits exceed
  sensor resolution; `FixedQ` is the bit-exact alternative.

::: {.note title="Float precision in a 20 kHz loop"}
A float has 24 significand bits, so one operation errs by about
\(6 \times 10^{-8}\). Ten operations per update stay below \(10^{-6}\)
relative error, far below the 12-bit ADC's \(2.4 \times 10^{-4}\). The float
loop is adequate for a 12-bit field signal at 50 µs; it is not adequate when
two builds must reproduce a bit-exact trajectory, which is why `FixedQ` is in
the same header.
:::

### Lab 1 — Guided: Measure timer jitter

**Goal.** Measure the interval from timer event to first PID instruction and
compare its jitter with the 50 µs sample interval.

1. Configure TIM1 for a 20 kHz update event with `PSC = 0`, `ARR = 8499`
   at 170 MHz, `ARPE = 1`, and `CMS = 00`. Enable the update interrupt.
2. Configure a free-running 32-bit counter (TIM2 or DWT) at the same clock.
   At the first ISR instruction, capture it into a static array of 1024
   entries.
3. In the background, histogram the difference of consecutive captures
   against the nominal 8500 ticks; record minimum, maximum, mean, and standard
   deviation.
4. Add a higher-priority handler of known duration, such as a DMA completion
   copying 256 bytes, and repeat; the rise in maximum interval is preemption.
5. Compute the phase error at the 2 kHz crossover and the gain variation
   \(j/T_s\), and compare with the loop's gain margin.

**Deliverable.** A table of run, minimum, maximum, mean, standard deviation,
and measured jitter; a second table of \(T_s\), \(j/T_s\), and whether
\(j < T_s(G_m - 1)\) holds. Complete when the histogram has at least 10,000
samples and preemption has been measured, not estimated.

### Lab 2 — Independent: Decode quadrature in hardware

**Goal.** Use TIM1 in encoder mode to decode a quadrature signal without an
ISR per edge, and prove that the count is direction-aware.

1. Configure `SMCR.SMS = 001` (encoder mode 1, counting on `TI1` edges),
   `CCMR1.CC1S = 01`, `CCMR1.CC2S = 01`, and `CCER.CC1E = CC2E = 1`.
   Set `ARR = 65535` and do not reset the counter on index.
2. Drive `TI1`/`TI2` with a 90° square wave. Verify the count increments in
   one phase order and decrements in the other; with `SMS = 011`, verify 4×
   decoding on both edges.
3. Model the decoder as a pure function of the phase bits and previous state.
   The test must fail if direction is ignored: run the edge sequence in
   reverse and check the count returns to its start, not twice the count.
4. Measure the maximum count rate at 170 MHz and compare it with the encoder's
   edge rate at maximum shaft speed. State the margin.

**Deliverable.** A state table of previous phase, current phase, direction,
and count delta; a host test that passes both sequences and fails when
direction is forced to zero.

### Lab 3 — Challenge: Tune a PID loop with real deadlines

**Goal.** Close a first-order plant with a 50 µs deadline, 55 µs jitter, and
saturation; show the 10 kHz loop meets deadline without windup once the
interval is measured.

1. Model a first-order lag with \(K = 1.8\), \(\tau = 800\,\mu s\), a 12-bit
   quantizer, and one count of noise.
2. Choose \(K_p\), \(K_i\), and \(K_d\) for a 2 kHz crossover and at least 45°
   phase margin. Use the measured interval in the derivative and check
   \(j < T_s(G_m - 1)\).
3. Inject Lab 1's jitter. Run 10,000 samples at 10 kHz with setpoint and load
   steps; record overshoot, settling time, and peak output.
4. Drive both limits for 100 samples, then release. Show the integral state
   stopped, the output leaves the limit within one integrator time constant,
   and recovery overshoot stays below 10 %.
5. Change the gains at sample 5,000. Show the output is continuous at the
   transfer (bumpless) and the integral state is recomputed, not reset.

**Deliverable.** A plot or table of step response, saturation recovery, and
gain transfer. Complete when the 10 kHz run meets its 100 µs deadline, the
jitter run has no limit cycle, and anti-windup recovery overshoot is at most
10 %.

### Common Pitfalls

::: {.pitfall title="Pitfall 1 — Derivative on the nominal time step"}
**Root cause.** The derivative divides by the configured period while samples
arrive on a jittered grid. **Symptom.** Quiet on the bench, oscillating under
load; the derivative output changes when the scanner DMA runs. **Fix.**
Timestamp each sample, compute \(\Delta t_k = t_k - t_{k-1}\), and use it in
the integral and derivative. Reject an interval outside a sanity band rather
than dividing by a near-zero one.
:::

::: {.pitfall title="Pitfall 2 — Saturating at the container, not at Qm.n"}
**Root cause.** A fixed-point operation clamps at the `i32` limits instead of
the Q format's range, or shifts a negative product without the rounding bias.
**Symptom.** A Q10.6 value behaves like Q31.0; a small negative product is one
count too negative; a large positive sum wraps negative. **Fix.** Derive the
raw range from `IntBits + FracBits`, clamp with `kRawMin`/`kRawMax`, form the
product in `i64`, and add \(\operatorname{sgn}(r_a r_b)\,2^{n-1}\) before the
shift.
:::

::: {.pitfall title="Pitfall 3 — Treating the 4–20 mA live zero as a valid zero"}
**Root cause.** Firmware maps count 0 to the bottom of the range and cannot
distinguish an open loop from a valid 4 mA signal. **Symptom.** A broken wire
reads as a valid low limit and the controller drives the actuator to maximum.
**Fix.** Define an under-range band below 3.6 mA, reject the sample, and drive
the output to its configured safe state. Keep the diagnostic separate from the
control value.
:::

::: {.pitfall title="Pitfall 4 — Clamping after the integrator has stored the output"}
**Root cause.** The update stores the integral, then clamps the output; the
next update starts from an integral state that includes the unclamped value.
**Symptom.** The output sticks at the limit for seconds after the error
reverses, and a gain change produces a step. **Fix.** Clamp the candidate
before committing the integral state, or use conditional integration, and
test the integral state during saturation. Clamping only the returned value
is not anti-windup.
:::

### Chapter Summary

A control loop is a periodic task, and its period is a hardware contract
before it is a software variable. The STM32G4 advanced-control timer gives
the period through `PSC` and the preloaded `ARR`, the pulse through the
shadowed `CCR`, the complementary pair through `CCER` and `BDTR`, and the
sample instant through the update event or an input capture. The timer is
accurate; the loop is not, because ISR entry and preemption move the sample
instant by more than the sample interval can tolerate.

The fix has three parts. Measure the interval with a free-running counter and
use the measured value in the derivative and the integral. Carry the field
signal in a Qm.n type with an explicit range, resolution, and saturation
policy, so the 4–20 mA shunt and the 0–10 V divider produce a scale and an
offset that can be audited. Stop the integrator when the output is saturated,
and transfer the gains without moving the output.

The host test is the executable invariant. It fails if the fixed-point range
is confused with the container range, a dead-time group is decoded wrongly,
the 4–20 mA scale comes from a bench constant, the derivative uses the nominal
interval, or the integrator moves through a saturated output.

### Exercises

1. **Jitter and phase margin.** A current loop runs at 20 kHz with
   \(T_s = 50\,\mu s\) and gain margin \(G_m = 2.5\). The measured jitter is
   the sum of a \(12\,\mu s\) entry latency and a \(48\,\mu s\) preemption.
   Compute the measured interval range \(\Delta t_k = T_s + j_k - j_{k-1}\),
   the derivative gain spread \(K_{d,\text{eff}}/K_d\) at the worst-case
   interval error, the stability limit for \(j\), and the phase error at the
   2 kHz crossover. State whether the loop meets the condition and what change
   you would make first.

2. **Dead time and center alignment.** TIM1 runs at 170 MHz with
   \(t_{\text{DTS}} = 1/170\,\text{MHz}\). Encode \(1.2\,\mu s\) into
   `BDTR.DTG`, showing the group and arithmetic. Configure `CR1` for
   center-aligned PWM at 20 kHz and compute `ARR`. State the `CCER` value
   enabling `CH1` and `CH1N`, active-high, and what `BDTR.MOE` must be.

3. **Fixed-point boundary.** For `FixedQ<12,4>`, compute `kRawMin`,
   `kRawMax`, the range and resolution. Evaluate the exact and the
   round-to-nearest results of \((-1.25) \times (0.75)\), and the saturated
   result of \(2000.0 + 500.0\). Show the `i64` intermediate for each product
   and explain why the header forms every product in `i64` although a Q12.4
   product fits in `i32`.

4. **4–20 mA with a divider.** A transmitter drives a \(165\,\Omega\) shunt;
   the ADC is 12-bit with a 3.3 V reference. A 0–10 V input uses
   \(R_1 = 100\,\text{k}\Omega\), \(R_2 = 33\,\text{k}\Omega\). Compute the
   counts at 4 mA and 20 mA, scale and offset for 0–16 bar, the value at count
   2048, and the divider output at 10 V. State the input resistance and one
   failure mode of a too-small \(R_2\).

5. **PID, anti-windup, and transfer.** A PID has \(K_p = 0.5\), \(K_i = 4\),
   \(K_d = 0.5\), output limits \([-20, 20]\), and a measured interval of
   10 ms. Starting from zero state, compute three updates for a setpoint of
   10 and a measurement of 0, then a fourth update where the setpoint steps
   to 50 and the output saturates. Show the integral state after each update.
   Then transfer to \(K_p' = 0.25\), \(K_i' = 1\), \(K_d' = 0.125\) and
   compute the integral state that keeps the output bumpless.

### Connections

Chapter 4 supplies the DMA ordering that completes an ADC result before the
PID reads it. Chapter 6 adds the watchdog that supervises the loop deadline:
two missed periods must trip it before the actuator overheats. Chapter 7 turns
the timer event into a fixed-priority task, and Chapter 8 proves the deadline
this chapter measures. Chapter 11 applies the same time-quantum reasoning to
CAN bit timing; Chapter 13 reuses the anti-windup and fault-confinement pattern
for the bus-off gatekeeper. Appendix A maps the registers; Appendix C holds the
worked solutions.