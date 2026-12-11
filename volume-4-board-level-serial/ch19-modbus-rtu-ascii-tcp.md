## Modbus RTU, ASCII, TCP

::: {.chaptermeta}
Chapter 19 of 37 · Volume IV · test_ch19
:::

At 03:40 on a January morning the district-heating substation in Aalborg went
into a polling loop that nobody could explain. The SCADA master polled twelve
heat meters at 9600 baud through an RS-485 repeater and a protocol gateway. The
meters answered, the gateway forwarded the responses, and every third poll the
master logged a CRC error against a register that had just been read
successfully. The maintenance log called it a sensor fault. The meter manufacturer called it a
gateway fault. The oscilloscope showed two complete, individually well-formed
Modbus responses inside one capture window, separated by a gap that was shorter
than the gap the master used to define a frame.

::: {.designcard title="The silent interval is the frame delimiter"}
A Modbus RTU frame is valid only when the silent-interval timer and the
CRC-16/IBM check both agree on the frame boundary and the payload. The timer
owns the boundary; the CRC only proves the bytes inside it. A gateway that
forwards on a different timer than the master measures has changed the frame
without changing a single byte.
:::

### Learning Objectives

By the end of this chapter you will be able to:

1. Derive \(t_{3.5}\) and \(t_{1.5}\) from the baud rate and the 11-bit
   character, including the fixed 1.75 ms and 750 µs rule above 19.2 kbit/s.
2. Build the RTU receive state machine with states idle, receiving, interval,
   and complete, and list every transition with its event and action.
3. Compute CRC-16/IBM by the reflected polynomial and by a 256-entry table,
   and prove that appending the CRC leaves a zero remainder.
4. Wrap a Modbus PDU in the MBAP header and reject a datagram whose length
   field disagrees with the received byte count.
5. Explain why the master's turnaround timer and the slave's response timeout
   are the same silent interval seen from two sides of the bus.

### The Problem

#### Aalborg, 03:40

The substation has one SCADA master, one gateway, and twelve meters. The
gateway is a small industrial computer with two serial ports and an Ethernet
port. On the Ethernet side it speaks Modbus TCP to the SCADA master. On the
RS-485 side it speaks Modbus RTU to the meters. The master polls at 9600 baud,
8 data bits, even parity, one stop bit, so every character occupies 11 bit
times and every character takes 1.146 ms on the wire. The master's firmware
declares a frame finished when 3.5 character times, or 4.011 ms, have passed
since the last byte it received.

The gateway forwards responses from the meters to the master. Its forwarding
task is simple: a response arrives, it is queued, and the UART driver transmits
it. The UART driver, like most drivers, uses the inter-character timeout
\(t_{1.5}\) to decide when a character has been accepted. It does not know about
\(t_{3.5}\). Between two queued responses the gateway therefore left a gap of
one character time plus interrupt latency, about 1.7 ms, and considered the
bus idle.

#### The mechanism

The meter's response to poll \(N\) arrived at the gateway after the master had
already timed out on poll \(N\) and issued poll \(N+1\). The gateway queued both
responses in order. It transmitted the first response, waited 1.7 ms, and
transmitted the second. The master, which measures silence from the last byte
it received, saw the second response begin 1.7 ms after the first ended. Since
1.7 ms is less than 4.011 ms, the master did not see a frame boundary. It
concatenated the two responses into one frame and ran CRC-16/IBM over the
concatenation. The CRC failed.

The failure repeated every third poll because the gateway's queue reached two
entries on that cadence: one late response plus one current response. On the
other two polls the queue held a single response and the gap between the
response and the next request was long enough. The meters were healthy. The
gateway was healthy. The only broken thing was the agreement about where a
frame ends.

This is not a rare failure mode. Any device that forwards Modbus RTU through a
store-and-forward queue, a TCP bridge, a DMA ring, or an RTOS task must
reproduce the master's silent interval exactly. A byte-stream transport has no
concept of silence, so the boundary must be reconstructed from a timer that
lives in the forwarding device, not borrowed from the UART driver.

### The Solution

The solution is to make the silent interval a first-class state of the receive
engine, not a delay between function calls. The engine stores four states and
one timer:

1. **Idle.** No byte has arrived since reset. The first byte moves the engine
   to receiving and starts the gap timer.
2. **Receiving.** Bytes are arriving. Each byte restarts the gap timer. The
   engine stays here while the gap is shorter than \(t_{1.5}\).
3. **Interval.** The gap has passed \(t_{1.5}\) but not \(t_{3.5}\). The frame
   is still open; a byte may still arrive and extend it. This state exists so
   that a slow transmitter is not cut in half.
4. **Complete.** The gap has passed \(t_{3.5}\). The frame boundary is final.
   Only now may the CRC be checked and the payload handed to the application.
   A byte arriving in this state starts a new frame and invalidates the span
   that the previous frame returned.

The invariant is stated as a conjunction: a frame is accepted only when the
timer says complete and the CRC says zero. Neither condition alone is
sufficient. A timer that fires early truncates a valid frame; a timer that
fires late concatenates two valid frames. A CRC that is checked before the
timer has expired computes over a prefix and rejects a frame that is still
arriving.

The same invariant solves the gateway problem. The gateway must not forward a
queued response until \(t_{3.5}\) has elapsed since the last byte it placed on
the wire. Its queue is then serialized by the same boundary the master uses.
On TCP the timer is replaced by the MBAP length field, because a TCP stream is
delimited by length, not by silence. The two framings share the PDU, the
function codes, and the addressing model, and differ in what marks the end and
what protects the bytes.

### Theoretical Foundations

#### The PDU and the exception response

Every transport in this chapter carries the same protocol data unit: one
function code followed by a function-specific data field. The function code
tells the server which table to touch, and the address and quantity fields are
big-endian 16-bit words, most significant byte first, because the protocol
predates the little-endian microcontroller.

| Code | Function | Data |
|:--|:--|:--|
| 0x01 | read coils | start address, quantity |
| 0x02 | read discrete inputs | start address, quantity |
| 0x03 | read holding registers | start address, quantity |
| 0x04 | read input registers | start address, quantity |
| 0x05 | write single coil | address, value |
| 0x06 | write single register | address, value |
| 0x07 | read exception status | none |
| 0x08 | diagnostics | subfunction, data |
| 0x0B | get comm event counter | none |
| 0x0F | write multiple coils | address, quantity, byte count, values |
| 0x10 | write multiple registers | address, quantity, byte count, values |

A server that cannot execute a request does not return data. It returns the
original function code with bit 7 set, which is the value 0x80 plus the code,
followed by one exception byte:

| Exception byte | Meaning | Typical cause |
|:--|:--|:--|
| 0x01 | illegal function | function not implemented |
| 0x02 | illegal data address | address outside the register map |
| 0x03 | illegal data value | quantity or value out of range |
| 0x04 | server device failure | internal fault while executing |

The exception response is only two bytes, so a master must use the function
code's high bit to tell it from a normal response and must map the second byte
to a typed reason before it reports the poll as failed. The header expresses
that rule with `ModbusException` and `modbus_exception_from_code`. The helper
returns `Expected<ModbusException, ModbusError>`; an unknown exception byte
becomes `exception_code`, never a zero that a caller could mistake for success.
The four codes above are the ones the helper maps; the protocol also defines
acknowledge, busy, and gateway codes, which the helper reports as
`exception_code` rather than guessing.

#### Silence as a delimiter

Modbus RTU was designed for half-duplex RS-485. The bus has no frame delimiter
byte, no start-of-frame sequence, and no escape mechanism. The only signal that
separates one frame from the next is the absence of signal. That makes the
receiver's timer part of the protocol, not an implementation detail. The
transmitter must leave at least 3.5 character times of silence between frames,
and the receiver must not declare a frame complete before that silence has
elapsed. A repeater or gateway inserted into the path inherits the obligation.

The choice of 3.5 characters is a compromise between throughput and tolerance.
A shorter interval raises throughput but risks cutting a frame when the
transmitter pauses between characters. A longer interval tolerates more jitter
but wastes bus time. The Modbus specification fixes 1.5 characters for the
inter-character gap and 3.5 characters for the frame gap, and above 19.2 kbit/s
it fixes the intervals in absolute time because the character time becomes too
short for a UART with a finite interrupt latency to resolve.

#### The 11-bit character and the UART

A Modbus RTU character is 11 bits: one start bit, eight data bits, one parity
bit, and one stop bit. The other legal format, 8N2, uses two stop bits and no
parity, so the character is still 11 bits and the interval arithmetic is
unchanged. The start bit is a falling edge that resynchronizes the
receiver's bit clock. The receiver samples the middle of each bit, checks
parity, and waits for the stop bit. If the stop bit is missing, the character
is malformed and the frame is discarded.

The character time is therefore the time needed to transmit 11 bit times. At
9600 baud one bit time is 104.17 µs and one character time is 1.146 ms. At
19200 baud the character time is 573 µs. At 115200 baud it is 95.5 µs. The
silent interval is a multiple of the character time, but the multiplier is
applied to the character length, not to the data length. Using 10 bits instead
of 11 makes the interval about 9 percent short, which is enough to cut the last
character of a frame that arrives at the edge of the tolerance window.

#### CRC-16/IBM as a polynomial remainder

Modbus uses CRC-16/IBM, also called CRC-16/ARC in some catalogs. The polynomial
is \(x^{16} + x^{15} + x^2 + 1\), written as 0x8005 in normal form and 0xA001
in reflected form. The initial register value is 0xFFFF and there is no final
exclusive-or. The CRC is transmitted low byte first, then high byte.

The CRC is a polynomial remainder over the message interpreted as a bit
stream. The receiver's check is the same computation over the message plus the
two CRC bytes. If the appended CRC was computed correctly, the remainder is
zero. That property is what makes the check cheap: the receiver does not need
to know which bytes are payload and which are CRC, only that the last two bytes
close the polynomial division.

#### TCP is a byte stream, not a wire

Modbus TCP does not have a silent interval. TCP delivers a stream of bytes and
may split or merge writes arbitrarily. The protocol therefore adds the MBAP
header: a two-byte transaction identifier, a two-byte protocol identifier that
is zero for Modbus, a two-byte length field, and a one-byte unit identifier.
The length field counts the unit identifier plus the PDU, so the receiver knows
exactly how many bytes follow. The timer disappears because the length field
delimits the frame. The CRC also disappears, because TCP and the link layer
already protect the payload; Modbus TCP relies on those checks and does not
append a CRC.

#### Modbus ASCII is a printable envelope

Modbus ASCII carries the same PDU, but every byte is written as two hexadecimal
characters between a colon and a carriage-return/line-feed pair. It replaces the
CRC with a longitudinal redundancy check (LRC) and replaces the silent interval
with a fixed one-second inter-character timeout: a gap longer than one second
ends the frame, regardless of baud rate. The advantage is that a technician with
a serial terminal can read the frame as text and spot a wrong address or a
missing register without a protocol analyzer. The cost is that every byte takes
two characters, so ASCII carries roughly half the payload of RTU at the same
baud rate.

| Characters | Field | Example | Description |
|:--|:--|:--|:--|
| 1 | start | `:` | colon opens the frame |
| \(2N\) | payload | `010300000001` | two uppercase hex digits per byte |
| 2 | LRC | `FB` | two's complement of the byte sum |
| 2 | end | CR LF | carriage return, line feed |

The LRC is the two's complement of the unsigned sum of the payload bytes, so
the receiver accepts the frame when the sum of the payload and the LRC is zero
modulo 256. It catches the same class of wire errors as the CRC, but it is much
weaker: a byte swap that preserves the sum passes the LRC. ASCII is therefore a
diagnostic and legacy mode, not the default for new industrial segments.

### Mathematical Derivation

#### Character time and the two intervals

Start from the definition of baud rate. One character contains
\(N_{\text{char}}\) bit times, and each bit time is the reciprocal of the baud
rate:

$$
t_{\text{char}} = \frac{N_{\text{char}}}{f_{\text{baud}}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{\text{char}}\) | time on the wire for one character | s |
| \(N_{\text{char}}\) | character length, 11 bits for Modbus RTU | bit |
| \(f_{\text{baud}}\) | baud rate | bit/s |

The silent interval is 3.5 character times and the inter-character interval
is 1.5 character times:

$$
t_{3.5} = 3.5\,t_{\text{char}} = \frac{3.5\,N_{\text{char}}}{f_{\text{baud}}},
\qquad
t_{1.5} = 1.5\,t_{\text{char}} = \frac{1.5\,N_{\text{char}}}{f_{\text{baud}}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{3.5}\) | silent interval that ends a frame | s |
| \(t_{1.5}\) | inter-character interval | s |
| \(N_{\text{char}}\) | character length | bit |
| \(f_{\text{baud}}\) | baud rate | bit/s |

At 9600 baud and 11 bits the character time is 1.1458 ms, so
\(t_{3.5} = 4.0104\) ms and \(t_{1.5} = 1.7188\) ms. The firmware rounds up to
4011 µs and 1719 µs so that the boundary is never early. At 19200 baud the
values are 2005.2 µs and 859.4 µs, rounded up to 2006 µs and 860 µs.

#### The fixed rule above 19.2 kbit/s

Above 19.2 kbit/s the character time becomes small enough that the
character-based interval is comparable to the worst-case interrupt latency of a
small UART. The specification therefore replaces the character-based rule with
fixed intervals:

$$
t_{3.5} = 1.75\,\text{ms}, \qquad t_{1.5} = 750\,\mu\text{s}
\qquad (f_{\text{baud}} > 19.2\,\text{kbit/s}).
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{3.5}\) | fixed silent interval above 19.2 kbit/s | ms |
| \(t_{1.5}\) | fixed inter-character interval above 19.2 kbit/s | µs |
| \(f_{\text{baud}}\) | baud rate | bit/s |

The crossover is visible in the arithmetic. At 38400 baud the character-based
\(t_{3.5}\) would be about 1003 µs, but the fixed rule keeps it at 1750 µs. The fixed
rule is deliberately conservative: it costs bus time but it lets an interrupt
handler that is late by a few hundred microseconds still see a complete
character. The implementation applies the fixed rule for any baud rate
strictly greater than 19200, and applies the character-based rule at and below
19200.

#### CRC-16/IBM table index recurrence

The table algorithm replaces eight bit-by-bit shifts with one lookup. The table
entry for index \(i\) is the result of running the bitwise recurrence for eight
steps starting from \(i\):

$$
I_{n+1} =
\begin{cases}
(I_n \gg 1) \oplus 0xA001, & I_n \mathbin{\&} 1 = 1,\\
I_n \gg 1, & I_n \mathbin{\&} 1 = 0,
\end{cases}
\qquad T[i] = I_8.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(I_n\) | CRC register after \(n\) shifts | 1 |
| \(T[i]\) | table entry for byte \(i\) | 1 |
| \(0xA001\) | reflected CRC-16/IBM polynomial | 1 |
| \(\gg\) | logical right shift | 1 |

With the table in place, one byte of message costs one exclusive-or, one
lookup, and one shift:

$$
I' = (I \gg 8) \oplus T[(I \oplus B) \mathbin{\&} 0xFF].
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(I\) | CRC register before the byte | 1 |
| \(I'\) | CRC register after the byte | 1 |
| \(B\) | message byte | 1 |
| \(T\) | 256-entry table | 1 |

The zero-remainder property follows from the construction. Appending the low
byte and then the high byte of the CRC is the same as multiplying the message
polynomial by \(x^{16}\) and adding the remainder. The division then has no
remainder, so a check over the extended frame returns zero. The implementation
exposes that property directly as `Crc16Ibm::check`.

#### MBAP length and the disappearance of t3.5

On TCP the frame ends when the length field says it ends. Let \(N_{\text{pdu}}\)
be the PDU length in bytes. The length field counts the unit identifier plus
the PDU:

$$
L = 1 + N_{\text{pdu}}, \qquad F = 6 + L = 7 + N_{\text{pdu}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L\) | MBAP length field | byte |
| \(N_{\text{pdu}}\) | PDU length | byte |
| \(F\) | total frame length | byte |

The six bytes before the unit identifier are the transaction identifier, the
protocol identifier, and the length field itself. The unit identifier sits
inside \(L\). A receiver that reads \(F\) bytes has the whole frame; it never
needs to measure silence. The transaction identifier lets the master match a
response to a request even when several requests are outstanding, which is
something RTU cannot do.

#### The ASCII LRC

The LRC closes the printable frame with one byte. Let \(b_i\) be the payload
bytes, which are the address, function code, and data, but not the colon, the
hex digits, or the CR LF. The sender adds the bytes modulo 256 and transmits
the two's complement of the sum:

$$
S = \left(\sum_{i=1}^{N} b_i\right) \bmod 256,
\qquad
\mathrm{LRC} = (256 - S) \bmod 256 = (-S) \bmod 256.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(S\) | unsigned sum of the payload bytes modulo 256 | 1 |
| \(b_i\) | payload byte \(i\) | 1 |
| \(N\) | number of payload bytes | byte |
| \(\mathrm{LRC}\) | longitudinal redundancy check byte | 1 |

For the read-holding-registers request `01 03 00 00 00 01` the sum is
\(1 + 3 + 1 = 5\), so the LRC is \(256 - 5 = 251 = \mathrm{0xFB}\). A receiver
adds the payload and the LRC and requires the result to be zero modulo 256:
\(5 + 251 = 256 \equiv 0\). The one-second ASCII timeout is about 250 times
longer than \(t_{3.5}\) at 9600 baud, because ASCII accepts human-paced terminal
traffic and slow modems; the price is that a truncated frame takes a full
second to detect.

#### Turnaround

The master must wait \(t_{3.5}\) after the last byte of a response before it
may transmit the next request. The slave must answer before a response timeout
that is derived from the same interval:

$$
t_{\text{turn}} = t_{3.5}, \qquad t_{\text{resp}} = 2\,t_{3.5}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{\text{turn}}\) | master turnaround silence | s |
| \(t_{\text{resp}}\) | slave response timeout | s |
| \(t_{3.5}\) | silent interval | s |

The factor two is a local policy: it leaves room for one character of jitter
plus the slave's processing time. It is not a specification constant, and a
slower slave may need a larger factor. The important part is that both sides
derive their timer from the same \(t_{3.5}\), so a response that arrives inside
the timeout also arrives after the master's turnaround.

### Pattern Recognition

| Cue in the failure report | Mechanism to inspect | Check that separates it |
|:--|:--|:--|
| CRC fails every third poll | Gateway forwards before \(t_{3.5}\) | Compare gateway inter-frame gap with master \(t_{3.5}\) |
| Two responses inside one capture window | Frame boundary missed between them | Count address bytes and compare the gap with \(t_{3.5}\) |
| Last character missing at 38400 | Character-based rule used above the limit | Compare the interval with the 1750 µs fixed rule |
| CRC fails on one frame only | CRC computed over payload without address | Check the span passed to `Crc16Ibm::compute` |
| TCP frame split across reads | Length field ignored, read returns short | Decode returns `mbap_length`, not a partial PDU |
| Master rejects a fast slave | Slave answered before turnaround | Compare response delay with \(t_{\text{turn}}\) |
| Capture shows a colon and printable hex | One device is in ASCII mode, the other in RTU | Decode the LRC and compare the result with the CRC path |
| Works on the bench, fails in the plant | Repeater adds latency to the last character | Measure gap at the master, not at the gateway |

### Structured Diagrams

#### The silent-interval boundary

The diagram shows one frame followed by the minimum silence. The timer is
restarted by the last byte, not by the first byte, and the frame is handed to
the CRC only after the boundary:

```text
                    last character              next frame
                          |                        |
  ______________________/ \______________________/ \______
                          ^          ^            ^
                          |          |            |
                          |<- t1.5 ->|            |
                          |<------ t3.5 -------->|
                          |          |            |
                      receiving   interval     complete
```

The edge marked `interval` is the point where the gap has passed \(t_{1.5}\).
The edge marked `complete` is the point where the gap has passed \(t_{3.5}\).
A byte arriving between the two edges extends the frame and returns the engine
to receiving. A byte arriving after `complete` begins a new frame.

#### The timer state machine

Every transition is listed with its event and action. The state is stored, not
inferred from a byte counter, so an interval violation is observable:

| Current state | Event | Next state | Action |
|:--|:--|:--|:--|
| idle | `push(b)` | receiving | store byte, size = 1, gap = 0 |
| idle | `tick(g)` | idle | none |
| receiving | `push(b)` | receiving | append byte, gap = 0 |
| receiving | `tick(g)`, gap + g < \(t_{1.5}\) | receiving | gap += g |
| receiving | `tick(g)`, \(t_{1.5} \le\) gap + g < \(t_{3.5}\) | interval | gap += g |
| receiving | `tick(g)`, gap + g \(\ge t_{3.5}\) | complete | gap += g, frame boundary final |
| interval | `push(b)` | receiving | append byte, gap = 0 |
| interval | `tick(g)`, gap + g < \(t_{3.5}\) | interval | gap += g |
| interval | `tick(g)`, gap + g \(\ge t_{3.5}\) | complete | gap += g, frame boundary final |
| complete | `push(b)` | receiving | discard old buffer, store byte, gap = 0 |
| complete | `tick(g)` | complete | none |
| any | `reset()` | idle | size = 0, gap = 0 |

A single coarse tick that jumps past both thresholds moves receiving directly
to complete; the interval state is observable when a tick lands between the two
thresholds, and the host test advances in increments that land inside each
interval to guarantee it. A push in the complete state starts a new frame and
invalidates the span that `frame()` returned, so the caller must consume or
copy it before the next byte arrives. A push in the idle state starts the
first frame, and a push in the interval state appends a late byte and returns
to receiving. `reset()` is the only path back to idle; `frame()` is a read and
never changes the state.

#### The RTU character frame

The character is 11 bits. The receiver samples the data bits in the middle of
each bit time and uses the start edge to align its clock:

| Bits | Field | Idle | Access | Description |
|:--|:--|:--|:--|:--|
| 0 | start | 1 | read | falling edge synchronizes the receiver |
| 1:8 | data | x | read | eight data bits, least significant first |
| 9 | parity | x | read | even parity over the eight data bits |
| 10 | stop | 1 | read | high level closes the character |

The frame is a sequence of these characters. The silent interval is measured
between the stop bit of the last character and the start bit of the next
frame, which is why the interval is expressed in character times rather than
in bit times.

#### The MBAP header

The MBAP header is seven bytes. The length field is the only delimiter on TCP:

| Bytes | Field | Reset | Access | Description |
|:--|:--|:--|:--|:--|
| 0:1 | transaction id | 0 | read/write | matches request and response |
| 2:3 | protocol id | 0 | read/write | zero for Modbus |
| 4:5 | length | 0 | read/write | unit id plus PDU byte count |
| 6 | unit id | 0 | read/write | addressed slave on the serial side |
| 7: | PDU | x | read/write | function code and data |

A decoder that treats one read as a whole frame can accept a fragment that is
still arriving. A decoder that trusts the length field without comparing it
with the received byte count can accept a datagram with a trailing fragment, or
reject a valid one. The implementation checks both and returns `mbap_length`
when they disagree.

### Implementation — Verified C++20

The header has three concerns. `Crc16Ibm` holds a compile-time 256-entry table
and exposes `compute`, `compute_table`, `append`, and `check`.
`ModbusRtuEngine` holds a 256-byte array, a timer, and a four-state machine; it
exposes `push`, `tick`, `frame`, `state`, and the turnaround check.
`ModbusTcpFrame` holds a 260-byte array and exposes `encode`, `decode`,
`transaction_id`, `unit_id`, `data`, and `pdu`. The free helpers are
`modbus_exception`, `modbus_exception_from_code`, `modbus_function_supported`,
and `modbus_ascii_lrc`, the only ASCII-specific code because ASCII shares the
address, function code, and PDU with RTU.

Buffer sizes are compile-time constants because the Modbus PDU limit is 253
bytes; a larger buffer wastes SRAM on every engine, a smaller one rejects valid
write-multiple requests. The engine never allocates or throws: an over-long
push or a short frame is `invalid_frame`, a bad CRC is `crc_mismatch`. `frame()`
returns a span aliasing the engine buffer, valid only until the next `push` or
`reset`.

**Footprint.** The CRC table is 512 bytes of read-only data. The RTU engine is
under 300 bytes: a 256-byte buffer, gap and interval timers, size, state, and
configuration. The TCP frame is about 270 bytes. An optimized Cortex-M4 build
is under 2 KiB of `.text`.

**Cost.** The bitwise CRC performs eight bit steps per byte; the table CRC one
lookup per byte. Push and tick touch a fixed number of fields, the frame check
runs the CRC, and MBAP encode and decode copy the PDU once. No loop runs over
frame data and there is no dynamic dispatch.

**MISRA C++:2023 rationale.** Every narrowing conversion is explicit:
`static_cast<u16>` at the length and CRC boundaries, `static_cast<u8>` at the
wire byte, and `static_cast<u64>` before the interval multiplication. There is
no pointer arithmetic beyond array bounds, no `reinterpret_cast`, dynamic
allocation, exception, RTTI, or virtual function. The interval constants 3.5
and 1.5, the character length, and the fixed 19200/1750/750 values each have one
named constant. Fallible functions return `Expected`, so an ignored failure is
a `[[nodiscard]]` warning.

The table CRC replaces eight shifts with one lookup; `check` is the zero-remainder property, not a second comparison of two CRC values.

```cpp
@@EXCERPT:code/include/serial/ch19_modbus.hpp:141:173@@
```

Both intervals are rounded up, and above 19.2 kbit/s the standard substitutes the fixed 1.75 ms and 750 µs values. The ceiling is what keeps a slow receiver from merging two characters.

```cpp
@@EXCERPT:code/include/serial/ch19_modbus.hpp:191:216@@
```

`push` starts a new frame from idle or complete and refuses a byte past the 256-byte capacity. `tick` saturates the gap counter, promotes a gap to `interval` at t1.5, and closes the frame at t3.5. `frame()` checks completeness, minimum length, and the CRC before it returns a span that aliases the engine buffer.

```cpp
@@EXCERPT:code/include/serial/ch19_modbus.hpp:230:280@@
```

On TCP the length field replaces the silent interval. `encode` writes the seven-byte MBAP header and copies the PDU once; `decode` rejects a short frame, a non-zero protocol id, and a length field that disagrees with the received byte count.

```cpp
@@EXCERPT:code/include/serial/ch19_modbus.hpp:336:387@@
```

The test excerpt pins the boundary that separates the two regimes: at 115.2 kbit/s the silent interval is the fixed 1,750 µs, one microsecond short of it leaves the engine in `interval`, and the next microsecond completes the frame. It also proves that a master polling one microsecond before t3.5 is refused.

```cpp
@@EXCERPT:code/tests/test_ch19.cpp:125:143@@
```

### Lab 1 — Guided: Derive and measure the silent interval

Work at 9600 baud with an 11-bit character. Compute \(t_{\text{char}}\),
\(t_{1.5}\), and \(t_{3.5}\) by hand, then confirm the header returns 1719 µs
and 4011 µs. Push one byte into `ModbusRtuEngine`, tick \(t_{1.5} - 1\), and
observe that the state is still receiving. Tick one more microsecond and
observe interval. Tick until \(t_{3.5} - 1\) and observe that the state is
still interval. Tick one more microsecond and observe complete.

Measure the same boundary on the scope. Trigger on the falling edge of the
last stop bit and place a cursor at the start bit of the next frame. The
measured gap should be at least 4.011 ms. Repeat at 19200 baud and confirm
that the fixed rule is not yet active: the computed values are 2006 µs and
860 µs. Then repeat at 38400 baud and confirm that the fixed rule clamps the
interval to 1750 µs even though the character-based arithmetic would give
about 1003 µs.

### Lab 2 — Independent: CRC by table and by bit

Compute the CRC of the read-holding-registers request `01 03 00 00 00 01` by
the bitwise algorithm and by the table algorithm. Both must return 0x0A84.
Append the CRC low byte first and check that the extended frame leaves a zero
remainder. Corrupt one payload byte and confirm that `check` returns false and
`frame` returns `crc_mismatch`.

Then change the payload to `01 04 00 01 00 01 00` and compute the CRC by both
algorithms. The bitwise result and the table result must agree, and the
appended frame must again leave a zero remainder. Finally, write a small host
program that runs the table generation at compile time and asserts the first
entry is 0x0000 and the entry for index 1 is 0xC0C1. If the table is generated
with the polynomial in normal form instead of reflected form, the assertion
fails, which is the point of the exercise.

### Lab 3 — Challenge: Serialize a gateway queue

Reconstruct the Aalborg failure in software. Build a queue that holds two
responses and a forwarding loop that waits \(t_{1.5}\) instead of \(t_{3.5}\)
between them. Feed the resulting byte stream to `ModbusRtuEngine` and show
that the engine returns `crc_mismatch` because the two frames were concatenated.

Then fix the loop: wait \(t_{3.5}\) between responses and feed the same stream
again. Show that the engine returns two complete frames and that each frame
passes the CRC. Add a third response that arrives after the queue has drained
and show that the gap is now long enough for the master to see a boundary. The
deliverable is a table of poll number, queue depth, forwarding gap, and engine
result, with the row that fails highlighted.

### Common Pitfalls

::: {.pitfall title="Using t1.5 as the frame boundary"}
A driver that resets its timer on every byte and declares a frame complete
after 1.5 characters will cut a slow frame in half. The inter-character
interval separates characters; it does not end a frame. The fix is to keep two
timers, or one timer with two thresholds, and to enter the interval state at
\(t_{1.5}\) without declaring complete until \(t_{3.5}\).
:::

::: {.pitfall title="CRC over the payload only"}
The CRC covers the address, the function code, and the data. A helper that
computes the CRC over the PDU only will pass its own test and fail on the wire.
The fix is to compute over the whole frame and to append the CRC low byte
first. A second form of the same defect is appending the high byte first,
which produces a frame that passes a self-check but fails at the receiver.
:::

::: {.pitfall title="MBAP length counting only the PDU"}
The MBAP length field counts the unit identifier plus the PDU. A decoder that
compares the length with the PDU size alone accepts a frame with one extra
byte or rejects a valid frame. The fix is to compare the length with
`frame.size() - 6`, because the transaction identifier, the protocol
identifier, and the length field are the six bytes ahead of the unit
identifier.
:::

::: {.pitfall title="Turnaround too early"}
A master that sends its next request immediately after receiving a response
will collide with a slave that is still driving the bus, or with a repeater
that is still turning around. The silent interval applies to the master as
well. The fix is to start the turnaround timer on the last byte of the
response and to refuse the next request until \(t_{3.5}\) has elapsed.
:::

### Chapter Summary

A Modbus RTU frame is delimited by silence, and the silence is measured from
the last byte, not from the first. The receive engine must therefore store a
timer and a four-state machine: idle, receiving, interval, and complete. The
frame is accepted only when the timer says complete and CRC-16/IBM says zero.
The gateway failure at Aalborg was a forwarding timer that used \(t_{1.5}\)
where the master used \(t_{3.5}\); the bytes were correct and the boundary was
wrong.

The CRC is a reflected polynomial division with initial value 0xFFFF and no
final exclusive-or. The table algorithm is the bitwise algorithm with eight
shifts precomputed, and the index recurrence is the same polynomial applied to
the index itself. Appending the low byte first and then the high byte leaves a
zero remainder, which is the property the receiver checks.

On TCP the silent interval disappears. The MBAP length field delimits the
frame, the transaction identifier matches request and response, and the
protocol identifier is zero. The length field counts the unit identifier plus
the PDU, so the decoder compares it with the received byte count minus six.
The same PDU and the same function codes travel over the serial and TCP
framings; the framing, the addressing, and the check change.

Modbus ASCII carries the same PDU as printable hexadecimal between a colon and
CR LF, checks it with an LRC, and ends a frame after a one-second gap. It is
slower and weaker than RTU, but a technician can read it without a protocol
analyzer.

The code in this chapter makes the invariant executable. The engine rejects a
short frame with `invalid_frame`, a bad CRC with `crc_mismatch`, and an early
turnaround with `interval_violation`. The TCP decoder rejects a length
mismatch with `mbap_length`. The host test proves the known CRC vector, the
zero remainder, both sides of the \(t_{3.5}\) boundary, the MBAP round trip,
and the exception mapping.

### Exercises

#### Exercise 1 — Baud-rate and character-length table

Derive \(t_{3.5}\) and \(t_{1.5}\) for 9600, 19200, 38400, and 115200 baud with
an 11-bit character. Show the computed value, the rounded value, and whether
the fixed rule applies. Repeat with a 10-bit character and explain why the
Modbus specification does not allow 10 bits on an RTU segment.

#### Exercise 2 — CRC-16/IBM by hand

Compute the CRC of `01 03 00 00 00 01` bit by bit, showing the register after
each byte. Then compute the same value with the table and show that the first
table entry is 0x0000 and the entry for index 1 is 0xC0C1. Prove that appending
the low byte first and the high byte second leaves a zero remainder.

#### Exercise 3 — Register-level frame layout

Draw the RTU character frame, the ASCII envelope, and the MBAP header as
layout tables. For the RTU frame, give the bit positions of the start, data,
parity, and stop bits. For the ASCII frame, show where the colon, the hex
digits, the LRC, and the CR LF sit. For the MBAP header, give the byte
positions of the transaction identifier, protocol identifier, length, and unit
identifier. Explain which framing fields change when the same PDU travels over
each of the three transports.

#### Exercise 4 — C++20 engine design

Extend `ModbusRtuEngine` with a checked `tick` overload that returns
`Expected<ModbusRtuState, ModbusError>` rather than `void`. The new overload
must return `interval_violation` when the elapsed time is negative or when the
timer would wrap, and must return the new state otherwise. Write a host test
that demonstrates the old in-place `tick` misinterpreting a negative elapsed
time through unsigned wraparound, and that the checked overload rejects the
same intent without changing the state.

#### Exercise 5 — Debug the every-third-poll failure

A gateway forwards two responses with a 1.7 ms gap at 9600 baud. The master
concatenates them and the CRC fails every third poll. Identify the boundary
that was violated, compute the minimum legal gap, and write a test that feeds
the concatenated stream to `ModbusRtuEngine` and expects `crc_mismatch`. Then
change the gateway to wait \(t_{3.5}\) and show that the same stream produces
two complete frames.

### Connections

This chapter belongs to Volume IV, Board-Level Serial Protocols. Chapter 18
derives the UART baud-rate divisor and the RS-485 transceiver enable timing
that this chapter assumes; the character time computed there is the input to
the silent interval here. Chapter 20 moves the same framing discipline to SPI
and QSPI, where the chip-select gap plays the role of \(t_{3.5}\). Chapter 21
applies the same timer-state pattern to I2C and I3C, and Chapter 22 applies it
to 1-Wire and LIN, where the break field replaces the silent interval.

The CRC table and the reflected polynomial recur in Chapter 28, where the
Ethernet MAC computes a different polynomial over a different frame. The MBAP
length discipline recurs in Chapter 31, where EtherNet/IP encapsulates CIP in
a TCP stream and relies on a length field for the same reason. The exception
mapping is a small instance of the error-value discipline of Chapter 10, and
the fixed-capacity queue is the same pattern as the frame pools of Chapter 9.
Appendix C holds the worked solutions to the five exercises, and Appendix D
compares the industrial protocols on bit rate, payload, determinism, and
topology.