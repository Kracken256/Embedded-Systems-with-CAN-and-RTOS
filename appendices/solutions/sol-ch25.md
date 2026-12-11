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