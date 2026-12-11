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