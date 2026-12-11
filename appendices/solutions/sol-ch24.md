### Chapter 24 — DeviceNet, CAN, CIP

#### Exercise 1 — Classify the identifier space

The group is fixed by the high bits of the 11-bit identifier. Within a group,
the identifier is a base plus a message field and, for Groups 1–3, a MAC field:

$$
\begin{aligned}
ID_{1} &= (M \ll 6) \mid A, \\
ID_{2} &= 0x400 \mid (A \ll 3) \mid M, \\
ID_{3} &= 0x600 \mid (M \ll 6) \mid A, \\
ID_{4} &= 0x7C0 \mid M.
\end{aligned}
$$

The inverse extraction is

$$
\begin{aligned}
M_{1} &= (ID \gg 6) \mathbin{\&} 0x0F, &
A_{1} &= ID \mathbin{\&} 0x3F, \\
M_{2} &= ID \mathbin{\&} 0x07, &
A_{2} &= (ID \gg 3) \mathbin{\&} 0x3F, \\
M_{3} &= (ID \gg 6) \mathbin{\&} 0x07, &
A_{3} &= ID \mathbin{\&} 0x3F, \\
M_{4} &= ID \mathbin{\&} 0x3F. &&
\end{aligned}
$$

Applying the extraction to the seven identifiers:

| Identifier | 11-bit binary | Group | Message ID | MAC ID | Valid |
|:--|:--|:--|--:|--:|:--|
| `0x3FF` | `011 1111 1111` | 1 | 15 | 63 | yes |
| `0x400` | `100 0000 0000` | 2 | 0 | 0 | yes |
| `0x52F` | `101 0010 1111` | 2 | 7 | 37 | yes |
| `0x78A` | `111 1000 1010` | 3 | 6 | 10 | yes |
| `0x7BF` | `111 1011 1111` | 3 | 6 | 63 | yes |
| `0x7C0` | `111 1100 0000` | 4 | 0 | none | yes |
| `0x7F5` | `111 1111 0101` | none | 53 | none | no |

The first five decode directly. `0x3FF` is the last Group 1 identifier:
message ID 15, MAC 63. `0x400` is the first Group 2 identifier: the bit-strobe
command at MAC 0. `0x52F` is the duplicate MAC ID check for MAC 37, because
\(0x52F = 0x400 + (37 \ll 3) + 7\). `0x78A` is Group 3 message ID 6, the
unconnected explicit request, at MAC 10. `0x7BF` is the last Group 3
identifier: message ID 6 at MAC 63. The next identifier, `0x7C0`, starts
Group 4.

`0x7C0` is a valid Group 4 identifier with message ID 0 and no MAC field. It
lies in the 48-value Group 4 block, although message ID 0 is not one of the
four named offline/communication-fault messages (`0x2C` through `0x2F`).
`0x7F5` is not valid: it lies in the reserved window `0x7F0`–`0x7FF`, and its
low six bits are 53, above the Group 4 ceiling of 47.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(ID_g\) | encoded identifier of group \(g\) | identifier |
| \(M\) | message ID | identifier |
| \(A\) | MAC ID | identifier |
| \(0x400\) | Group 2 base | identifier |
| \(0x600\) | Group 3 base | identifier |
| \(0x7C0\) | Group 4 base | identifier |

CAN arbitration is bitwise: a dominant zero beats a recessive one, so the
numerically smallest identifier wins. The valid identifiers therefore rank

$$
0x3FF < 0x400 < 0x52F < 0x78A < 0x7BF < 0x7C0.
$$

`0x7F5` does not participate because it is reserved. The ranking is not the
order of the message names. A Group 1 poll *response* at `0x3FF` outranks a
Group 2 poll *command* at `0x405`, because the group base is more significant
than the message name. Within Group 1 the message field sits above the MAC
field, so lower message IDs win; within Group 2 the MAC field sits above the
message bits, so lower MAC IDs win before the message ID matters. DeviceNet
places I/O responses in the lowest identifier block so input data has the
shortest arbitration latency, while explicit messaging in Groups 3 and 4 waits
behind it.

#### Exercise 2 — Claim time and collision probability

For \(n\) nodes choosing independently and uniformly from 64 MAC IDs, the
probability that every choice is distinct is the falling factorial divided by
\(64^n\):

$$
P_{distinct}(n) = \prod_{i=1}^{n-1}\left(1 - \frac{i}{64}\right).
$$

For \(n = 16\), the exact product is

$$
P_{distinct}(16)
= \prod_{i=1}^{15}\left(1 - \frac{i}{64}\right)
= 0.1290115,
$$

so the collision probability is

$$
P_{collision}(16) = 1 - 0.1290115 = 0.8709885,
$$

or 87.1 percent. The exponential approximation is

$$
P_{collision}(n) \approx 1 - e^{-n(n-1)/(2 \cdot 64)}.
$$

With \(n = 16\), the exponent is \(16 \cdot 15 / 128 = 240/128 = 1.875\):

$$
P_{collision}(16) \approx 1 - e^{-1.875}
= 1 - 0.153355 = 0.846645,
$$

or 84.7 percent. The approximation is 2.4 percentage points low because the
exact draws are without replacement once a collision has been avoided.

The duplicate check broadcasts a request, listens for one interval, broadcasts
again, and listens for a second interval. If each interval is \(T_{int}\), the
earliest legal claim is

$$
T_{claim} = 2T_{int}.
$$

For \(T_{int} = 1\ \text{s}\), \(T_{claim} = 2\ \text{s}\). For a firmware that
waits 850 ms after each broadcast, \(T_{claim} = 1.7\ \text{s}\). A response
that arrives 1.9 s after power-up falls inside the second listening window of
the 1-second firmware and before its claim at 2.0 s, so that firmware hears it.
The 850 ms firmware claimed at 1.7 s and stopped listening; the response at
1.9 s is missed.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(n\) | nodes choosing a MAC ID | nodes |
| \(64\) | available MAC IDs | identifiers |
| \(P_{distinct}\) | probability that all choices differ | dimensionless |
| \(P_{collision}\) | probability of at least one duplicate | dimensionless |
| \(T_{int}\) | interval between the two broadcasts | s |
| \(T_{claim}\) | earliest legal claim time | s |

The approximation is adequate for a quick estimate but not for a safety
argument: at sixteen nodes it understates the collision probability by more
than two percentage points. The exact product and the full listening windows
are the conservative choices.

#### Exercise 3 — Trunk length and frame time

With 16 quanta per bit, the time quantum at bit rate \(R\) is

$$
t_q = \frac{1}{16R}.
$$

The propagation segment is TSEG1 minus two stuff-bit quanta, because the
13-bit arbitration field (start bit, 11 identifier bits, and the remote bit)
can lose two quanta to stuffing:

$$
t_{window} = (13 - 2)t_q = 11t_q.
$$

The signal travels to the farthest node and back, plus the transceiver loop at
both ends, so

$$
L_{max} = \frac{t_{window} - t_{loop}}{2t_{prop}}.
$$

With \(t_{loop} = 200\ \text{ns}\) and \(t_{prop} = 5\ \text{ns/m}\):

| Rate | \(t_q\) | \(t_{window}\) | \(L_{max}\) | Published limit |
|--:|--:|--:|--:|--:|
| 125 kbit/s | 500 ns | 5.5 µs | 530 m | 500 m |
| 250 kbit/s | 250 ns | 2.75 µs | 255 m | 250 m |
| 500 kbit/s | 125 ns | 1.375 µs | 117.5 m | 100 m |

For the 125 kbit/s case,

$$
L_{max} = \frac{5.5\ \mu s - 0.2\ \mu s}{2 \cdot 5\ \text{ns/m}}
= \frac{5.3\ \mu s}{10\ \text{ns/m}} = 530\ \text{m}.
$$

The 500 kbit/s result is 117.5 m; the integer-metre API truncates it to 117 m.
The published limits round down to 500 m, 250 m, and 100 m, leaving margin for
stubs, connectors, and transceiver variation.

A classical CAN frame with eight data bytes has 47 overhead bits and 64 data
bits. The stuff-bit bound is

$$
N_{stuff} = \left\lfloor \frac{47 + 8D - 1}{4} \right\rfloor
= \left\lfloor \frac{47 + 64 - 1}{4} \right\rfloor
= \left\lfloor \frac{110}{4} \right\rfloor = 27,
$$

so the upper-bound frame is \(47 + 64 + 27 = 138\) bits:

| Rate | \(t_{frame} = 138/R\) | \(t_{exchange}\) |
|--:|--:|--:|
| 125 kbit/s | 1.104 ms | 2.308 ms |
| 250 kbit/s | 552 µs | 1.204 ms |
| 500 kbit/s | 276 µs | 0.652 ms |

The polled exchange is two frames plus a 100 µs turnaround. Each frame time
already contains its three-bit intermission, so the gaps are not added again:

$$
t_{exchange} = 2t_{frame} + t_{turn}.
$$

At 125 kbit/s,

$$
t_{exchange} = 2(1.104\ \text{ms}) + 0.100\ \text{ms}
= 2.308\ \text{ms}.
$$

At 500 kbit/s, the same sum is \(0.552 + 0.100 = 0.652\ \text{ms}\).
The EPR must satisfy \(EPR \ge t_{exchange}\). A 1 ms EPR fails at 125 kbit/s
(2.308 ms) and at 250 kbit/s (1.204 ms); only 500 kbit/s, at 0.652 ms, can
sustain it.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(R\) | bit rate | bit/s |
| \(t_q\) | time quantum | s |
| \(t_{window}\) | pre-sample propagation window | s |
| \(t_{loop}\) | transceiver loop delay | s |
| \(t_{prop}\) | cable delay per metre | s/m |
| \(L_{max}\) | derived maximum trunk length | m |
| \(D\) | data bytes in the frame | bytes |
| \(N_{stuff}\) | stuff-bit upper bound | bits |
| \(t_{frame}\) | upper-bound frame time | s |
| \(t_{exchange}\) | poll command plus response plus turnaround | s |

The trunk limit and the frame time answer different questions. The trunk limit
is set by propagation before the sample point; the frame time is set by the bit
count and the bit rate. A network can pass the trunk calculation and still fail
the EPR inequality, which is why both appear in the same design review.

#### Exercise 4 — CIP path and fragment sequence

The request uses the 16/16/8 path form: a 16-bit class segment, a 16-bit
instance segment, and an 8-bit attribute segment. GetAttributeSingle is
service `0x0E`; class `0x04` is Assembly; instance `0x0064` is 100; attribute
`0x03` is the third attribute. The path is eight bytes:

| Offset | Byte | Meaning |
|--:|:--|:--|
| 0 | `0E` | GetAttributeSingle |
| 1 | `04` | path size in 16-bit words |
| 2 | `21` | 16-bit class segment |
| 3 | `04` | class low byte |
| 4 | `00` | class high byte |
| 5 | `25` | 16-bit instance segment |
| 6 | `64` | instance low byte |
| 7 | `00` | instance high byte |
| 8 | `30` | 8-bit attribute segment |
| 9 | `03` | attribute value |
| 10–29 | payload | 20 data bytes |

The first ten bytes are

```text
0E 04 21 04 00 25 64 00 30 03
```

and the encoded message is \(2 + 8 + 20 = 30\) bytes. With six payload bytes
per fragment, the count is

$$
N_f = \left\lceil \frac{30}{6} \right\rceil = 5.
$$

The descriptor byte is \((T \ll 6) \mid C\), where \(T\) is first (0), middle
(1), or last (2), and \(C\) is the modulo-64 counter:

| Fragment | Descriptor | Payload | Length |
|--:|:--|:--|--:|
| 1, first | `0x00` | `0E 04 21 04 00 25` | 6 |
| 2, middle | `0x41` | `64 00 30 03 p0 p1` | 6 |
| 3, middle | `0x42` | `p2` through `p7` | 6 |
| 4, middle | `0x43` | `p8` through `p13` | 6 |
| 5, last | `0x84` | `p14` through `p19` | 6 |

The last fragment is full because 30 is an exact multiple of 6. A 20-byte
payload always produces a full final fragment in this path form; the four-byte
remainder appears only when the total is 28 bytes, as in the 6-byte path with
the same payload.

If the middle fragment with descriptor `0x42` is lost, the receiver sees
counters 0, 1, 3, 4. At position 2 it expects counter 2 but receives counter 3,
so it returns `fragment_error` and discards the buffer. It must not decode the
28 bytes it happened to collect, because the missing six bytes would shift the
path and payload.

If the last fragment is duplicated, the receiver sees descriptor `0x84` twice.
Before completion, the second terminal fragment repeats counter 4 where the
sequence permits only one last fragment; after completion, the duplicate is a
new sequence that starts with a last fragment instead of a first. Both cases
return `fragment_error`. The receiver must not append the duplicate payload or
publish the message twice.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(N_f\) | fragment count | fragments |
| \(P\) | path bytes | bytes |
| \(D\) | payload bytes | bytes |
| \(T\) | fragment type, 0, 1, or 2 | dimensionless |
| \(C\) | modulo-64 fragment counter | fragments |

The six-byte payload is the transport unit, not the CIP message unit. The
descriptor and counter consume one byte of every seven-byte CAN data field, so
the 384-byte ceiling is \(64 \times 6\), and the counter wraps at 64 rather than
at 256. A receiver that checks only the payload length cannot detect a lost
fragment whose absence still leaves a plausible byte count.

#### Exercise 5 — The watchdog that refreshes too early

The buggy order is: validate the service, encode the request, assign
`last_rx_us = now_us`, and only then compare `now_us - last_rx_us` with
\(4EPR\). The comparison always sees a zero elapsed time, because the refresh
has just set the reference to the current instant:

$$
t_{now} - t_{last} = t_{now} - t_{now} = 0 \le 4EPR.
$$

The deadline therefore never expires. Suppose the connection opens at
\(t = 0\) with \(EPR = 10\ \text{ms}\) and the producer stops immediately. A
retry or a stale request arrives at \(t = 40{,}001\ \mu s\):

| Step | Value | Result |
|:--|--:|:--|
| open at \(t=0\) | `last_rx_us = 0` | connection open |
| request at 40,001 µs | refresh to 40,001 | elapsed 0 µs |
| deadline check | \(0 \le 40{,}000\) | accepted |
| request at 80,002 µs | refresh to 80,002 | elapsed 0 µs |
| deadline check | \(0 \le 40{,}000\) | accepted |

The producer is dead, but every request the scanner sends keeps the connection
alive. If the refresh also precedes frame validation, a malformed request or a
frame from an unrelated connection can refresh the timer. The failure is not
that the arithmetic is wrong; it is that the refresh is a side effect instead
of a consequence of a valid frame.

The corrected order is a gate followed by a commit:

1. Reject a closed or out-of-range handle with `connection_closed`.
2. Reject a non-monotonic timestamp with `unsupported`.
3. Compute `elapsed = now_us - last_rx_us` in 64 bits and compare it with
   `4 * epr_us`. If `elapsed > limit`, clear the slot and return `epr_timeout`.
4. Validate the connection type, the service code, the path, the encoded
   length, and the fragment capacity.
5. Only after all checks pass, assign `last_rx_us = now_us`.

The header implements exactly that order:

```cpp
  [[nodiscard]] constexpr Expected<void, FieldbusError> service(
      usize handle, const CipMessage& request, u32 now_us) noexcept {
    const auto alive = check_watchdog(handle, now_us);
    if (!alive.has_value()) {
      return unexpected(alive.error());
    }
    auto& connection = connections_[handle];
    if (connection.type != DeviceNetConnectionType::explicit_message) {
      return unexpected(FieldbusError::unsupported);
    }
    if (request.service == 0u || request.service >= kCipResponseBit) {
      return unexpected(FieldbusError::bad_service);
    }
    std::array<u8, kMaxCipEncodedSize> encoded{};
    const auto length = request.encode(encoded);
    if (!length.has_value()) {
      return unexpected(length.error());
    }
    const auto fragments =
        (length.value() + static_cast<usize>(kCipFragmentPayload) - 1u) /
        static_cast<usize>(kCipFragmentPayload);
    if (fragments > static_cast<usize>(connection.fragment_capacity)) {
      return unexpected(FieldbusError::fragment_error);
    }
    connection.last_fragment_count = static_cast<u8>(fragments);
    connection.last_rx_us = now_us;
    return {};
  }
```

The watchdog helper performs the inclusive comparison and tears down the slot
before returning the error:

```cpp
    if (now_us < connections_[handle].last_rx_us) {
      return unexpected(FieldbusError::unsupported);
    }
    const auto elapsed = static_cast<u64>(now_us) -
                         static_cast<u64>(connections_[handle].last_rx_us);
    const auto limit = static_cast<u64>(connections_[handle].epr_us) *
                       static_cast<u64>(kDeviceNetWatchdogMultiplier);
    if (elapsed > limit) {
      connections_[handle] = DeviceNetConnection{};
      return unexpected(FieldbusError::epr_timeout);
    }
    return {};
```

At \(EPR = 10{,}000\ \mu s\), the limit is

$$
T_{wd} = 4 \cdot 10{,}000 = 40{,}000\ \mu s.
$$

A frame at \(t = 40{,}000\ \mu s\) after the last accepted frame satisfies
\(40{,}000 \le 40{,}000\) and is admitted. A frame at
\(t = 40{,}001\ \mu s\) satisfies \(40{,}001 > 40{,}000\), so the slot is
cleared and the call returns `epr_timeout`. The two checks need separate
connections, because the successful 40,000 µs call refreshes the reference.
Using the Identity request from Lab 2 and the test's `CHECK` macro:

```cpp
DeviceNetCip at_limit_scanner{};
const auto at_limit_handle = at_limit_scanner.open_connection(
    DeviceNetConnectionType::explicit_message, 0u, 37u, 10'000u, 0u);
CHECK(at_limit_handle.has_value());
CHECK(at_limit_scanner.service(at_limit_handle.value(), request, 40'000u)
          .has_value());

DeviceNetCip past_limit_scanner{};
const auto past_limit_handle = past_limit_scanner.open_connection(
    DeviceNetConnectionType::explicit_message, 0u, 37u, 10'000u, 0u);
CHECK(past_limit_handle.has_value());
const auto past =
    past_limit_scanner.service(past_limit_handle.value(), request, 40'001u);
CHECK(!past.has_value());
CHECK(past.error() == FieldbusError::epr_timeout);
CHECK(!past_limit_scanner.is_open(past_limit_handle.value()));
```

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(EPR\) | expected packet rate | µs |
| \(T_{wd}\) | watchdog limit, \(4EPR\) | µs |
| \(t_{last}\) | timestamp of the last accepted frame | µs |
| \(t_{now}\) | timestamp of the current call | µs |
| \(elapsed\) | \(t_{now} - t_{last}\) | µs |

The host test applies the same structure at \(EPR = 1{,}000\ \mu s\): a service
at 4,000 µs succeeds, and a fresh connection rejects at 4,001 µs with
`epr_timeout` and reports `is_open` false. Scaling to 10 ms only changes the
constants. The ordering is the invariant: a frame proves the producer alive
only after it has been validated, so the refresh belongs at the end of the
accepted path, never before the deadline comparison. A late valid frame cannot
revive a connection the application already considers dead, because expiry
clears the slot and the next call returns `connection_closed`.