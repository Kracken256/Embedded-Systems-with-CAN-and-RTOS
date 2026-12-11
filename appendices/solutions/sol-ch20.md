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