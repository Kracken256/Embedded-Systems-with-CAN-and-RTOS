### Chapter 31 — EtherNet/IP, CIP Sync

#### Exercise 1 — Encapsulation header with a body

The encapsulation datagram is the 24-byte header followed by the body, so the
length identity is

$$
L_{\text{wire}} = H + L_{\text{body}}, \qquad H = 24.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L_{\text{wire}}\) | complete datagram length | byte |
| \(H\) | encapsulation header length, 24 | byte |
| \(L_{\text{body}}\) | body length stored in the header | byte |

For the SendRRData request, \(L_{\text{body}} = 8\), so
\(L_{\text{wire}} = 24 + 8 = 32\) bytes. The command is 0x006F, the session
handle is 0x0000_00A5, the status is zero, the sender context is
`01 02 03 04 05 06 07 08`, and the options word is zero. Every multi-byte field
is little-endian. The 32 bytes are:

| Offset | Bytes | Field | Value |
|--:|:--|:--|:--|
| 0–1 | `6F 00` | Command | 0x006F SendRRData |
| 2–3 | `08 00` | Length | 8 body bytes |
| 4–7 | `A5 00 00 00` | Session handle | 0x0000_00A5 |
| 8–11 | `00 00 00 00` | Status | success |
| 12–19 | `01 02 03 04 05 06 07 08` | Sender context | opaque, echoed |
| 20–23 | `00 00 00 00` | Options | zero |
| 24–31 | `0E 03 20 04 24 64 30 03` | CIP body | GetAttributeSingle, path size 3 words, class 0x04, instance 0x64, attribute 0x03 |

The body is a valid CIP request: service 0x0E, path size 0x03 (three 16-bit
words), and the six path bytes `20 04 24 64 30 03`. A decoder that receives a
30-byte span with a length field of 8 computes \(24 + 8 = 32\) and returns
`bad_length`, because the span is two bytes short. A decoder that compares the
length field with the whole span would instead demand a 24-byte datagram and
reject the valid one.

For RegisterSession, the body is four bytes: protocol version 1 (`01 00`) and
options zero (`00 00`). The command is 0x0065, the length is 4, the handle and
status are zero, and the sender context is the same eight bytes. The datagram is
28 bytes:

| Offset | Bytes | Field | Value |
|--:|:--|:--|:--|
| 0–1 | `65 00` | Command | 0x0065 RegisterSession |
| 2–3 | `04 00` | Length | 4 body bytes |
| 4–7 | `00 00 00 00` | Session handle | zero before registration |
| 8–11 | `00 00 00 00` | Status | success |
| 12–19 | `01 02 03 04 05 06 07 08` | Sender context | opaque, echoed |
| 20–23 | `00 00 00 00` | Options | zero |
| 24–27 | `01 00 00 00` | Body | version 1, options 0 |

The two examples differ in command, body, and total length, but the header
contract is identical. The handle is zero because the session does not exist
yet; the reply to this request supplies the nonzero handle.

#### Exercise 2 — Session handle lifecycle

Let the first handle be \(H_1\). The trace is:

| Call | State before | State after | Result | Handle |
|:--|:--|:--|:--|--:|
| `open()` | closed | registering | \(H_1\), nonzero | \(H_1\) |
| `open()` | registering | registering | `bad_session` | \(H_1\) |
| `confirm_open()` | registering | open | success | \(H_1\) |
| `close()` | open | closing | success | \(H_1\) |
| `confirm_close()` | closing | closed | success | 0 |
| `open()` | closed | registering | \(H_2 = H_1 + 1\), nonzero | \(H_2\) |

The first `open()` allocates the handle before the server has confirmed the
session. The handle is therefore visible to the caller for building the request,
but the session is not usable until `confirm_open()` moves it to open. A second
`open()` while registering, open, or closing is a protocol error, not a request
to refresh the handle. `close()` queues the UnRegisterSession request and leaves
the handle live so a reply that arrives during the close can still be matched.
`confirm_close()` is the only transition that clears the handle and returns the
machine to closed.

The handle comes from a monotonic counter that is incremented on every
allocation and wrapped away from zero. \(H_2 \ne H_1\) unless the counter has
wrapped through the entire 32-bit space, which is not a practical concern in a
session lifetime. The handle is an identity, not a capability: an attacker who
guesses it gains nothing without the TCP connection and the protocol state. It
must not be used as an authentication token or as a secret.

A host test can pin the behavior with these checks:

```cpp
CipSession session;
const auto h1 = session.open();
CHECK(h1.has_value());
CHECK(h1.value() != 0u);
CHECK(session.state() == EipSessionState::registering);
CHECK(!session.open().has_value());
CHECK(session.confirm_open().has_value());
CHECK(session.close().has_value());
CHECK(session.state() == EipSessionState::closing);
CHECK(session.confirm_close().has_value());
CHECK(session.handle() == 0u);
const auto h2 = session.open();
CHECK(h2.has_value());
CHECK(h2.value() != h1.value());
```

The exact handle values are implementation-defined, but the nonzero property,
the state order, and the inequality between successive handles are part of the
contract. If any of those checks is removed, a session machine that reuses a
stale handle or clears it too early can pass the remaining test.

#### Exercise 3 — RPI from a deadline budget

The deadline budget is

$$
T_{\text{RPI}} \le D - D_{\text{net}} - J_{\max}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{RPI}}\) | requested packet interval | µs |
| \(D\) | consumer deadline from the sample instant | µs |
| \(D_{\text{net}}\) | nominal transport and stack delay | µs |
| \(J_{\max}\) | admissible jitter | µs |

For the first case, \(D = 6{,}000\) µs, \(D_{\text{net}} = 400\) µs, and
\(J_{\max} = 100\) µs:

$$
T_{\text{RPI}} \le 6{,}000 - 400 - 100 = 5{,}500\ \text{µs}.
$$

The largest period in the allowed set \(\{1, 2, 4, 5, 10\}\) ms that does not
exceed 5,500 µs is 5 ms. The leftover margin is
\(5{,}500 - 5{,}000 = 500\) µs. That margin is not free time for the application;
it is the room left for scheduling variation inside the stated transport and
jitter allowances.

For the second case, \(D = 12{,}000\) µs, \(D_{\text{net}} = 1{,}000\) µs, and
\(J_{\max} = 500\) µs:

$$
T_{\text{RPI}} \le 12{,}000 - 1{,}000 - 500 = 10{,}500\ \text{µs}.
$$

The 10 ms period is admissible with 500 µs of margin. If an arrival lands at
14,000 µs instead of the expected 10,000 µs, the jitter is

$$
J = \left|14{,}000 - 10{,}000\right| = 4{,}000\ \text{µs}.
$$

That is eight times the 500 µs tolerance and twice the 2 ms tolerance used in
the named failure. The interval grew to 14 ms, but the error against the
schedule was 4 ms; both numbers describe the same event, and the schedule error
is the one the connection table stores.

#### Exercise 4 — Jitter boundary and connection fault

The connection is armed at \(t_0 = 0\). The expected instant starts at
\(t_1 = 10{,}000\) µs and advances by 10,000 µs for each accepted frame. The
jitter is \(J_k = |a_k - t_k|\).

| Arrival \(a_k\) (µs) | Expected \(t_k\) (µs) | Jitter \(J_k\) (µs) | Decision | State after |
|--:|--:|--:|:--|:--|
| 10,000 | 10,000 | 0 | accept | open, expected 20,000 |
| 20,500 | 20,000 | 500 | accept | open, expected 30,000 |
| 31,000 | 30,000 | 1,000 | accept | open, expected 40,000 |
| 42,001 | 40,000 | 2,001 | reject | closed |

The 20,500 µs arrival is 500 µs late but inside the 2,000 µs tolerance. The
31,000 µs arrival is 1,000 µs late and still inside. The final arrival is
2,001 µs late, exactly one microsecond beyond the tolerance, so the engine
records the sample, returns `jitter_exceeded`, and closes the slot. The elapsed
time since the last accepted frame is \(42{,}001 - 31{,}000 = 11{,}001\) µs,
which is below the 30,000 µs watchdog, so the error is not `rpi_violation`. The
watchdog would have fired only after 30,000 µs without a frame.

The engine records the jitter before it rejects, so `max_jitter_us` becomes
2,001 µs and `jitter_violations()` increments once. The slot is marked closed
before the caller receives the error, so a caller that ignores the error cannot
read the rejected sample. If the next call is made on the same index, it returns
`connection_closed`, not another jitter error. That ordering is the safe-state
contract: detect, record, close, then report.

#### Exercise 5 — CIP Sync offset and accuracy

The offset and path delay are

$$
\theta = \frac{(t_2 - t_1) - (t_4 - t_3)}{2},
\qquad
d = \frac{(t_2 - t_1) + (t_4 - t_3)}{2}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_1\) | master transmit timestamp of Sync | µs |
| \(t_2\) | slave receive timestamp of Sync | µs |
| \(t_3\) | slave transmit timestamp of Delay_Req | µs |
| \(t_4\) | master receive timestamp of Delay_Req | µs |
| \(\theta\) | slave clock offset relative to master | µs |
| \(d\) | one-way path delay, assumed symmetric | µs |

With \(t_1 = 1{,}000{,}000\) µs, \(t_2 = 1{,}000{,}350\) µs,
\(t_3 = 2{,}000{,}000\) µs, and \(t_4 = 2{,}000{,}300\) µs:

$$
\theta = \frac{(1{,}000{,}350 - 1{,}000{,}000) - (2{,}000{,}300 - 2{,}000{,}000)}{2}
= \frac{350 - 300}{2}
= 25\ \text{µs},
$$

$$
d = \frac{350 + 300}{2} = 325\ \text{µs}.
$$

The positive sign means the slave clock is 25 µs ahead of the master. If 2 ms
of queue delay is added to the Sync direction only, \(t_2\) becomes
1,002,350 µs while \(t_4\) is unchanged. Then

$$
\theta' = \frac{(1{,}002{,}350 - 1{,}000{,}000) - 300}{2}
= \frac{2{,}350 - 300}{2}
= 1{,}025\ \text{µs}.
$$

The apparent offset moved by \(1{,}025 - 25 = 1{,}000\) µs, exactly half of the
2 ms asymmetry. The path delay calculation also changes:
\(d' = (2{,}350 + 300)/2 = 1{,}325\) µs. The asymmetry is not visible from the
four timestamps alone; it is attributed to the clock.

The accuracy budget is

$$
\varepsilon_{\text{total}} =
\varepsilon_{\text{ts}} +
\varepsilon_{\text{osc}} +
\varepsilon_{\text{asym}} +
\varepsilon_{\text{queue}} +
\varepsilon_{\text{servo}}.
$$

| Symbol | Meaning | Value | Unit |
|:--|:--|--:|:--|
| \(\varepsilon_{\text{ts}}\) | timestamp quantization, half of \(1/125\,\text{MHz}\) | 0.004 | µs |
| \(\varepsilon_{\text{osc}}\) | 25 ppm over 125 ms | 3.125 | µs |
| \(\varepsilon_{\text{asym}}\) | half of 120 ns | 0.060 | µs |
| \(\varepsilon_{\text{queue}}\) | half of 2 µs residual asymmetry | 1.000 | µs |
| \(\varepsilon_{\text{servo}}\) | servo phase and frequency residual | 1.500 | µs |
| \(\varepsilon_{\text{total}}\) | sum | 5.689 | µs |

The oscillator term is \(25 \times 10^{-6} \times 0.125 = 3.125\) µs. The
timestamp term is half of the 8 ns period, or 4 ns. The total is 5.689 µs,
which is 0.057 percent of a 10 ms RPI and leaves 4.311 µs of margin against a
10 µs target. The budget passes, but it passes because every term was counted.
Removing the queue term would understate the error by 1 µs; ignoring the
asymmetry would hide the only term that responds to switch configuration.