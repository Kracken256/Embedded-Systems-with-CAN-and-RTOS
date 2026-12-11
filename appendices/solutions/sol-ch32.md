### Chapter 32 — TSN, OPC UA PubSub

#### Exercise 1 — Gate control list for three classes

The wire time of a frame of \(L\) bytes at link rate \(R\) is

$$
T_{\text{wire}}(L) = \frac{(L + 20)\,8 \times 10^9}{R},
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{wire}}\) | frame time including preamble and inter-frame gap | ns |
| \(L\) | MAC frame length including the FCS | byte |
| \(R\) | link rate, \(10^9\) for this exercise | bit/s |

and a class is admissible only when its shortest open window satisfies

$$
W \ge F + G, \qquad F = T_{\text{wire}}(L_{\text{frame}}),
\qquad G = T_{\text{wire}}(1522).
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(W\) | shortest open window for the class | ns |
| \(F\) | wire time of the protected frame | ns |
| \(G\) | guard band from the maximum 1,522-byte frame | ns |
| \(L_{\text{frame}}\) | protected frame length | byte |

At 1 Gbit/s the guard is \(G = (1522 + 20)8 \times 10^9/10^9 = 12{,}336\) ns.
The three frame times are

$$
F_4 = \frac{(1000 + 20)\,8 \times 10^9}{10^9} = 8{,}160\ \text{ns},
$$

$$
F_5 = \frac{(400 + 20)\,8 \times 10^9}{10^9} = 3{,}360\ \text{ns},
\qquad
F_6 = \frac{(64 + 20)\,8 \times 10^9}{10^9} = 672\ \text{ns}.
$$

A valid list uses one guard before each window and leaves the remainder closed.
One choice is:

| Entry | Duration (ns) | Mask | Interval |
|--:|--:|:--|:--|
| 0 | 12,336 | `0x00` | guard before class 4 |
| 1 | 25,000 | `0x10` | class 4 open |
| 2 | 12,336 | `0x00` | guard before class 5 |
| 3 | 20,000 | `0x20` | class 5 open |
| 4 | 12,336 | `0x00` | guard before class 6 |
| 5 | 15,000 | `0x40` | class 6 open |
| 6 | 152,992 | `0x00` | closed remainder |

The sum is

$$
12{,}336 + 25{,}000 + 12{,}336 + 20{,}000 + 12{,}336 + 15{,}000 + 152{,}992
= 250{,}000\ \text{ns}.
$$

The admission check is:

| Class | \(F\) (ns) | \(G\) (ns) | \(F + G\) (ns) | \(W\) (ns) | Margin (ns) |
|--:|--:|--:|--:|--:|--:|
| 4 | 8,160 | 12,336 | 20,496 | 25,000 | 4,504 |
| 5 | 3,360 | 12,336 | 15,696 | 20,000 | 4,304 |
| 6 | 672 | 12,336 | 13,008 | 15,000 | 1,992 |

All three classes are admissible, so the cycle does not need to grow. The
closed interval is large because the exercise reserves one window per class and
the traffic is light; a production list would shorten the cycle or add streams
before accepting 153 µs of idle time. The structural test and the admission
test are independent: a list can sum to 250,000 ns and still fail a class whose
window is shorter than \(F + G\).

**Host test.** Install the seven entries and assert
`CHECK(shaper.open_window(4).value() == 25'000ull)`. The call
`CHECK(shaper.admit_frame(4, 1000, 1000).has_value())` must pass. Change the
last duration to 152,991 and assert
`shaper.open_window(4).error() == TsError::bad_gcl`; change the class 4 window
to 20,000 and the closed remainder to 157,992, then assert
`shaper.admit_frame(4, 1000, 1000).error() == TsError::window_too_small`. The
first failure catches a list that no longer sums to the cycle, the second
catches a structurally valid list that cannot carry the frame.

#### Exercise 2 — Guard band at two link rates

Use the same wire-time formula. The link rates are \(R = 10^9\) bit/s and
\(R = 10^8\) bit/s, so every nanosecond value at 100 Mbit/s is ten times the
1 Gbit/s value.

| Frame bytes | Wire bytes | Bits | Guard at 1 Gbit/s (ns) | Guard at 100 Mbit/s (ns) |
|--:|--:|--:|--:|--:|
| 64 | 84 | 672 | 672 | 6,720 |
| 122 | 142 | 1,136 | 1,136 | 11,360 |
| 1,300 | 1,320 | 10,560 | 10,560 | 105,600 |
| 1,522 | 1,542 | 12,336 | 12,336 | 123,360 |

The preemptive residual guard is

$$
G_{\text{pre}} = \frac{(64 + 6 + 20)\,8 \times 10^9}{R},
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(G_{\text{pre}}\) | residual guard with preemption | ns |
| 64 | minimum non-final fragment | byte |
| 6 | preemption header | byte |
| 20 | preamble and inter-frame gap | byte |

At 1 Gbit/s, \(G_{\text{pre}} = 90 \times 8 \times 10^9/10^9 = 720\) ns. At
100 Mbit/s it is 7,200 ns. The smallest window for a 1,300-byte frame is:

| Link rate | Preemption | \(F\) (ns) | Guard (ns) | \(W_{\min}\) (ns) |
|:--|:--|--:|--:|--:|
| 1 Gbit/s | off | 10,560 | 12,336 | 22,896 |
| 1 Gbit/s | on | 10,560 | 720 | 11,280 |
| 100 Mbit/s | off | 105,600 | 123,360 | 228,960 |
| 100 Mbit/s | on | 105,600 | 7,200 | 112,800 |

Preemption halves the required window at 1 Gbit/s and roughly halves it at
100 Mbit/s. It does not make the link faster: \(F\) is unchanged, and the
saving is entirely the reduction of the worst-case interference from 1,522
bytes to 70 bytes. At 100 Mbit/s the non-preemptive window is 228.96 µs, so a
250 µs cycle can hold it only if almost nothing else is scheduled.

#### Exercise 3 — Corrected time and rate ratio

The corrected time is

$$
t_{\text{master}}(t) = t_1 + d + (t - t_2)\,r,
\qquad r = \frac{R_{16.16}}{2^{16}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_1\) | origin timestamp from Follow_Up | ns |
| \(t_2\) | local receive timestamp of Sync | ns |
| \(d\) | measured peer delay | ns |
| \(t\) | local query instant | ns |
| \(r\) | master ticks per slave tick | 1 |
| \(R_{16.16}\) | Q16.16 rate ratio | 1 |

The base is \(t_1 + d = 2{,}000{,}000 + 300 = 2{,}000{,}300\) ns. With
\(r = 1.0002\):

| \(t\) (ns) | \(t - t_2\) (ns) | Correction (ns) | Corrected (ns) |
|--:|--:|--:|--:|
| 2,000,000 | 300 | 300.06 | 2,000,600.06 |
| 2,002,000 | 2,300 | 2,300.46 | 2,002,600.46 |
| 3,000,000 | 1,000,300 | 1,000,500.06 | 3,000,800.06 |

With \(r = 0.9999\):

| \(t\) (ns) | \(t - t_2\) (ns) | Correction (ns) | Corrected (ns) |
|--:|--:|--:|--:|
| 2,000,000 | 300 | 299.97 | 2,000,599.97 |
| 2,002,000 | 2,300 | 2,299.77 | 2,002,599.77 |

The Q16.16 form truncates the ratio and the product. \(1.0002 \times 65536 =
65549.1072\), so the field holds 65,549; \(0.9999 \times 65536 = 65529.4464\),
so it holds 65,529. The integer clock returns 2,000,600, 2,002,600, and
3,000,798 ns for the first three queries, and 2,000,599 and 2,002,599 ns for
the last two. The long-span result is 2 ns low because the fractional part of
the rate is truncated on every conversion; a real servo bounds the span
between Sync messages so the error stays inside the window.

At \(t = t_2\) the elapsed term is zero, so the result is \(t_1 + d\). That is
the master's time at the instant the Sync arrived, not the origin alone: the
frame spent \(d\) on the link. After `on_sync_loss` the clock no longer knows
either \(t_1\) or the rate. Returning a number would let the scheduler place a
window on an unanchored axis; refusing with `sync_lost` forces the caller to
stop or fall back to a local safe schedule.

#### Exercise 4 — UADP message by hand

The profile header is 23 bytes: version and flags, extended flags, UInt32
publisher ID, 64-bit timestamp, writer-group header, payload header, and data
set writer ID. With publisher ID `0x0000005A`, writer group 9, writer 4,
sequence 17, timestamp `0x00000000000003E8`, and payload `DE AD BE EF`, the
message is 27 bytes:

| Offset | Bytes | Field | Value |
|--:|:--|:--|:--|
| 0 | `F1` | version and flags | version 1, all four flags |
| 1 | `22` | ExtendedFlags1 | UInt32 publisher, timestamp |
| 2–5 | `5A 00 00 00` | PublisherId | 90 |
| 6–13 | `E8 03 00 00 00 00 00 00` | Timestamp | 1,000 ticks of 100 ns |
| 14–15 | `09 00` | WriterGroupId | 9 |
| 16–17 | `00 00` | NetworkMessageNumber | 0 |
| 18–19 | `11 00` | SequenceNumber | 17 |
| 20 | `01` | DataSetFlags1 | valid, Variant |
| 21–22 | `04 00` | DataSetWriterId | 4 |
| 23–26 | `DE AD BE EF` | payload | four bytes |

The complete message is

```text
F1 22 5A 00 00 00 E8 03 00 00 00 00 00 00
09 00 00 00 11 00 01 04 00 DE AD BE EF
```

Decoding returns publisher 0x5A, writer group 9, network message 0, sequence
17, writer 4, timestamp 0x3E8, and payload `DE AD BE EF`. The next expected
sequence is \((17 + 1) \bmod 2^{16} = 18\).

The three faults change different layers:

| Fault | Byte change | Result |
|:--|:--|:--|
| Wrong version | byte 0 `F1` to `F2` | `uadp_version` |
| Missing feature flag | byte 0 `F1` to `E1` | `uadp_version` |
| Short message | send only the first 22 bytes | `uadp_length` |
| Missing sequence | accept 16, then receive 18 | `sequence_gap` |
| Duplicate | accept 17, then receive 17 | `sequence_gap` |

A one-byte truncation is not a length fault in this profile. UADP over
Ethernet has no payload-length field: the decoder derives the payload length
from the span, so removing the last payload byte yields a valid 26-byte message
with a three-byte payload. `uadp_length` appears only when the span is shorter
than the 23-byte header, when the encoder's output span cannot hold the
header plus payload, or when the payload exceeds the 256-byte fixed capacity.
That is why the Ethernet frame length and the application's expected payload
size must both be checked outside the UADP decoder.

#### Exercise 5 — End-to-end stream budget

The stream bandwidth is

$$
B = 8\,f\,\left(L_{\text{UADP}} + L_{\text{net}}\right),
\qquad L_{\text{UADP}} = 23 + L_{\text{payload}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(B\) | bandwidth including headers | bit/s |
| \(f\) | messages per second | 1/s |
| \(L_{\text{UADP}}\) | UADP message length | byte |
| \(L_{\text{payload}}\) | encoded payload | byte |
| \(L_{\text{net}}\) | tagged Ethernet MAC header and FCS | byte |

For \(L_{\text{payload}} = 1300\), \(L_{\text{UADP}} = 1323\), and
\(L_{\text{net}} = 22\):

$$
B = 8 \times 1000 \times (1323 + 22)
= 10{,}760{,}000\ \text{bit/s} = 10.76\ \text{Mbit/s}.
$$

The chapter's Kestrel example runs at 500 Hz over UDP/IP, so its 50-byte
network overhead gives 5.49 Mbit/s; this exercise doubles the rate and removes
the 28 IP/UDP bytes, so the same payload costs 10.76 Mbit/s. The frame is
1,345 bytes, so
\(F = (1345 + 20)8 \times 10^9/10^9 = 10{,}920\) ns. The non-preemptive guard
is 12,336 ns and the preemptive guard is 720 ns:

| Case | \(F\) (ns) | Guard (ns) | \(W_{\min}\) (ns) | Window (ns) | Margin (ns) |
|:--|--:|--:|--:|--:|--:|
| Non-preemptive | 10,920 | 12,336 | 23,256 | 20,000 | −3,256 |
| Preemptive | 10,920 | 720 | 11,640 | 20,000 | 8,360 |

Without preemption the stream does not fit: it overruns the 20 µs window by
3.256 µs. Preemption on every link makes it fit with 8.36 µs to spare. The
bandwidth is only 1.08 percent of the link, which is why an average-rate check
would have passed the design; the failure is instantaneous, not statistical.

For the sequence policy, let the gap be

$$
g = (s_{\text{received}} - s_{\text{previous}}) \bmod 2^{16}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(g\) | sequence advance since the last accepted message | 1 |
| \(s_{\text{previous}}\) | last accepted sequence number | 1 |
| \(s_{\text{received}}\) | sequence number just received | 1 |

\(g = 1\) is the normal case. \(g = 2\) means exactly one message is missing;
the subscriber reports a degraded `sequence_gap` and may continue for one
publish interval only if the value's age is within the process deadline.
\(g = 0\) is a duplicate, and \(g \ge 3\) means at least two consecutive
messages are missing, which the stated policy does not tolerate. The 100 µs
gate cycle is ten publish intervals per message, so one lost message costs ten
cycles and two cost twenty. With a 1 ms publish interval, one missing message makes the last
sample 2 ms old and two make it 3 ms old; if the control loop's freshness limit
is 2.5 ms, the first is admissible and the second is not. The application
chooses hold, safe ramp, or stop for the rejected cases. A policy that silently
accepts every advance treats a lost message as a new baseline and can act on
data older than its deadline.