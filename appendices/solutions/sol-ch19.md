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