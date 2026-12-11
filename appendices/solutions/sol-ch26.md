### Chapter 26 — BACnet MS/TP, LonWorks

#### Exercise 1 — Token rotation and the reply-delay floor

The token frame is eight octets and every octet carries ten bits, so its time
is

$$
T_{\text{token}} = \frac{8 \times 10}{R}.
$$

A data frame adds a two-octet preamble, a five-octet header, a one-octet header
CRC, the data field, and a two-octet data CRC. For a data field of \(L\) octets
the frame length is \(10+L\) octets, and

$$
T_{\text{frame}} = \frac{(10+L)\times 10}{R}.
$$

Each master holds the token for one token transfer, one data frame, and one
reply delay, so a full rotation is

$$
T_{\text{rot}} = N_m\left(T_{\text{token}} + T_{\text{frame}}
                 + T_{\text{reply}}\right).
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(R\) | bit rate | bit/s |
| \(N_m\) | number of masters | 1 |
| \(L\) | data-field length | octet |
| \(T_{\text{token}}\) | token-frame time | ms |
| \(T_{\text{frame}}\) | data-frame time | ms |
| \(T_{\text{reply}}\) | reply delay, 250 ms | ms |
| \(T_{\text{rot}}\) | token rotation time | ms |

**(a)** At \(R=38{,}400\) bit/s one octet takes

$$
\frac{10}{38{,}400}\ \text{s} = 0.2604167\ \text{ms}.
$$

The token time and the 130-octet frame are therefore

$$
T_{\text{token}} = 8 \times 0.2604167 = 2.083333\ \text{ms},
$$

$$
T_{\text{frame}} = 130 \times 0.2604167 = 33.854167\ \text{ms}.
$$

Adding the reply delay gives \(285.9375\) ms per master, and over 24 masters

$$
T_{\text{rot}} = 24 \times 285.9375 = 6862.5\ \text{ms} = 6.8625\ \text{s}.
$$

**(b)** The per-master budget for a 5 s rotation is

$$
\frac{5000}{24} = 208.3333\ \text{ms}.
$$

The token and the reply already consume \(2.083333+250=252.0833\) ms, which is
\(43.75\) ms more than the budget. Solving for the largest data field,

$$
L_{\max} = \left(\frac{5000}{N_m} - T_{\text{reply}}
           - T_{\text{token}}\right)\frac{R}{10} - 10,
$$

$$
L_{\max} = (208.3333 - 250 - 2.083333)\times 3.84 - 10
         = (-43.75)\times 3.84 - 10 = -178.
$$

A data field cannot be negative, so no positive field fits. Even \(L=0\) still
costs a ten-octet frame and produces

$$
T_{\text{rot}} = 24(2.083333 + 2.604167 + 250)
               = 6112.5\ \text{ms} = 6.1125\ \text{s}.
$$

The 250 ms reply delay alone is \(24 \times 250 = 6000\) ms, so the 5 s target
is infeasible before any data octet is counted.

**(c)** At \(R=76{,}800\) bit/s one octet takes \(0.1302083\) ms. The token is
\(1.041667\) ms and the frame is \(16.927083\) ms, so

$$
T_{\text{rot}} = 24(1.041667 + 16.927083 + 250)
               = 6431.25\ \text{ms} = 6.43125\ \text{s}.
$$

The improvement is

$$
\eta = \frac{6862.5 - 6431.25}{6862.5}\times 100\%
     = \frac{431.25}{6862.5}\times 100\% = 6.284\%.
$$

Doubling the bit rate halves the two wire terms but leaves the reply delay
untouched, so the rotation falls by far less than half.

**(d)** For 16 masters and a 480-octet data field the frame is 490 octets:

$$
T_{\text{frame}} = \frac{4900}{38{,}400} = 127.604167\ \text{ms},
$$

$$
T_{\text{rot}} = 16(2.083333 + 127.604167 + 250)
               = 16 \times 379.6875 = 6075\ \text{ms} = 6.075\ \text{s}.
$$

The 480-octet worst case does not fit in 5 s. The largest field that does fit
is obtained from the same budget as in part (b):

$$
L_{\max} = \left(\frac{5000}{16} - 250 - 2.083333\right)\times 3.84 - 10
         = 60.416667 \times 3.84 - 10 = 222.
$$

The operator must either reduce the master count, accept a rotation above 5 s,
or cut the largest payload to 222 octets. Raising the bit rate cannot remove the
reply-delay floor.

| Quantity | 38,400 bit/s, 24 masters | 76,800 bit/s, 24 masters | 38,400 bit/s, 16 masters |
|:--|--:|--:|--:|
| token time (ms) | 2.083333 | 1.041667 | 2.083333 |
| frame time (ms) | 33.854167 | 16.927083 | 127.604167 |
| per-master time (ms) | 285.9375 | 267.96875 | 379.6875 |
| rotation (s) | 6.8625 | 6.43125 | 6.075 |

#### Exercise 2 — Header and data CRC by hand

**(a)** The header CRC-8 starts at \(0xFF\). For each octet \(b_i\) the
accumulator is XORed with the octet and then shifted eight times:

$$
c_i = R_8(c_{i-1}\oplus b_i), \qquad
R_8(c) =
\begin{cases}
(c \gg 1)\oplus \mathtt{0x81}, & c \text{ odd},\\
c \gg 1, & c \text{ even},
\end{cases}
$$

and the transmitted CRC is the complement \(\lnot c_5\). For the first octet
the eight bit steps are

| Step | Accumulator |
|:--|--:|
| start \(0xFF \oplus 0x06\) | \(0xF9\) |
| 1 | \(0xFD\) |
| 2 | \(0xFF\) |
| 3 | \(0xFE\) |
| 4 | \(0x7F\) |
| 5 | \(0xBE\) |
| 6 | \(0x5F\) |
| 7 | \(0xAE\) |
| 8 | \(0x57\) |

The remaining octets produce

| Octet | Accumulator after the octet |
|:--|--:|
| initial | \(0xFF\) |
| \(0x06\) | \(0x57\) |
| \(0xFF\) | \(0x99\) |
| \(0x03\) | \(0x76\) |
| \(0x00\) | \(0xD3\) |
| \(0x15\) | \(0x42\) |

The complement of \(0x42\) is \(0xBD\), so the header CRC is `BD`.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(c_i\) | header CRC accumulator after octet \(i\) | 1 |
| \(b_i\) | header octet | 1 |
| \(R_8\) | eight-step reflected recurrence | 1 |
| \(\lnot c_5\) | transmitted header CRC | 1 |

**(b)** The data CRC-16 starts at \(0xFFFF\) and uses the reflected recurrence

$$
d_i = R_{16}(d_{i-1}\oplus b_i), \qquad
R_{16}(d) =
\begin{cases}
(d \gg 1)\oplus \mathtt{0x8408}, & d \text{ odd},\\
d \gg 1, & d \text{ even}.
\end{cases}
$$

Running the 21-octet I-Am payload through the recurrence gives

| \(i\) | Octet | \(d_i\) |
|--:|--:|--:|
| 0 | initial | \(0xFFFF\) |
| 1 | \(0x01\) | \(0x1E0E\) |
| 2 | \(0x20\) | \(0xC862\) |
| 3 | \(0xFF\) | \(0x4FA4\) |
| 4 | \(0xFF\) | \(0xEC19\) |
| 5 | \(0x00\) | \(0x8DAC\) |
| 6 | \(0xFF\) | \(0x6093\) |
| 7 | \(0x10\) | \(0xB6F3\) |
| 8 | \(0x00\) | \(0xC5A2\) |
| 9 | \(0xC4\) | \(0x06F5\) |
| 10 | \(0x02\) | \(0x8336\) |
| 11 | \(0x00\) | \(0x5436\) |
| 12 | \(0x00\) | \(0x54E1\) |
| 13 | \(0x01\) | \(0xE75A\) |
| 14 | \(0x22\) | \(0xFF28\) |
| 15 | \(0x01\) | \(0xBC3C\) |
| 16 | \(0xE0\) | \(0x1C5D\) |
| 17 | \(0x91\) | \(0x0C7C\) |
| 18 | \(0x03\) | \(0x8B7C\) |
| 19 | \(0x22\) | \(0xBB70\) |
| 20 | \(0x02\) | \(0x502E\) |
| 21 | \(0x2B\) | \(0x57FD\) |

The complement of \(0x57FD\) is \(0xA802\). The CRC is transmitted low octet
first, so the two wire octets are `02` then `A8`.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(d_i\) | data CRC accumulator after octet \(i\) | 1 |
| \(R_{16}\) | eight-step reflected recurrence | 1 |
| \(\lnot d_{21}\) | transmitted data CRC | 1 |
| low octet | \(0xA802 \land 0x00FF = 0x02\) | 1 |
| high octet | \(0xA802 \gg 8 = 0xA8\) | 1 |

**(c)** The complete frame is the preamble, the five header octets, the header
CRC, the 21-octet data field, and the two data CRC octets:

```text
55 FF 06 FF 03 00 15 BD
01 20 FF FF 00 FF 10 00 C4 02 00 00 01 22 01 E0 91 03 22 02 2B
02 A8
```

| Region | Octets | Count |
|:--|:--|--:|
| preamble | `55 FF` | 2 |
| header | `06 FF 03 00 15` | 5 |
| header CRC | `BD` | 1 |
| data | `01 20 FF FF 00 FF 10 00 C4 02 00 00 01 22 01 E0 91 03 22 02 2B` | 21 |
| data CRC | `02 A8` | 2 |
| total | | 31 |

**(d)** The header CRC is defined over octets 2 through 6, the five octets
after the preamble. The preamble is the fixed synchronization pattern
`55 FF`, and a receiver validates it by exact comparison, not by the CRC.
Feeding the preamble into the CRC starts the accumulator through two extra
octets and produces a residue that the transmitter never computed. The result
is not a stronger check; it rejects every valid frame. The header CRC field
itself must also stay outside the span, because a field cannot contain its own
checksum.

#### Exercise 3 — Token state machine timeline

The transition deadlines follow directly from the timing constants:

$$
t_{\text{use}} = t + T_{\text{usage}} = t + 20\ \text{ms},
$$

$$
t_{\text{reply}} = t + T_{\text{reply\_timeout}} = t + 255\ \text{ms},
$$

$$
t_{\text{pass}} = t + T_{\text{no\_token}} = t + 500\ \text{ms},
$$

$$
t_{\text{poll}} = t + T_{\text{poll\_for\_master}} = t + 1780\ \text{ms}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t\) | event time | ms |
| \(T_{\text{usage}}\) | maximum token-hold time, 20 ms | ms |
| \(T_{\text{reply\_timeout}}\) | reply wait, 255 ms | ms |
| \(T_{\text{no\_token}}\) | token-loss silence, 500 ms | ms |
| \(T_{\text{poll\_for\_master}}\) | full poll window, 1780 ms | ms |

**(a)** Applying the transitions in order gives the following state and
deadline after each event.

| Time (ms) | Event | Transition | Phase after | Deadline (ms) |
|--:|:--|:--|:--|--:|
| 100 | token from 3 | `receive_token(3, 100)` | `use_token` | 120 |
| 110 | data sent, reply expected | `use_complete(true, 110)` | `wait_for_reply` | 365 |
| 300 | reply received | `reply_received(300)` | `done_with_token` | 300 |
| 310 | token passed to 7 | `pass_token(7, 310)` | `pass_token` | 810 |
| 810 | no token seen | `on_silence(810)` | `pass_token` | 1310 |
| 1310 | no token seen, retry exhausted | `on_silence(1310)` | `no_token` | 3090 |
| 3090 | poll window expires | `poll_for_master(3090)` | `poll_for_master` | 3100 |
| 3095 | poll reply from 6 | `poll_reply(6, 3095)` | `pass_token` | 3595 |

At 1310 the deadline is \(1310 + 1780 = 3090\) ms, and the poll transition at
3090 arms the first poll slot for \(3090+10=3100\) ms. The reply from address 6
is accepted because the successor of address 5 is

$$
(5+1) \bmod 128 = 6.
$$

**(b)** Only the second silence returns an error:

| Event | Return value | Error |
|:--|:--|:--|
| 100, 110, 300, 310 | success | none |
| 810 | success, one retry consumed | none |
| 1310 | unexpected | `FieldbusError::token_lost` |
| 3090 | success, polling begins | none |
| 3095 | success, token target is 6 | none |

At 3095 a Reply to Poll For Master from any address other than the current poll
target would return `FieldbusError::token_lost`; the target matches, so the
transition is
accepted.

**(c)** \(N_{\text{retry}}=1\) means one retransmission, so the station has two
attempts in total. At \(t=810\) it consumes the single retry and has zero
retries remaining. At \(t=1310\) the retry counter is already 1, which is not
less than \(N_{\text{retry}}\), so the machine cannot retry again. It enters
`no_token` and arms the long poll window. If the comparison allowed one more
retry, the station would stretch the silence past the protocol's bound and delay
the ring rebuild; the counter is a retry budget, not an attempt counter.

**(d)** The poll window is

$$
T_{\text{poll\_for\_master}} = T_{\text{no\_token}}
                              + N_{\max}T_{\text{slot}}
                            = 500 + 128 \times 10 = 1780\ \text{ms}.
$$

Entering `no_token` at 1310 ms expires the window at

$$
1310 + 1780 = 3090\ \text{ms}.
$$

The station may begin polling at 3090, and the first poll slot closes at 3100.
The per-station delay \(T_{\text{no\_token}}+aT_{\text{slot}}\) is a separate
stagger used when several masters contend to rebuild the ring; the full
\(1780\) ms window is the worst-case silence that precedes that rebuild.

#### Exercise 4 — APDU tag sequence

**(a)** Each context tag sets the class bit \(0x08\); each application tag
leaves it clear. The tag number occupies bits 7 through 4, and the
length/value/type field occupies bits 2 through 0. The encoded sequence is

| Field | Tag octet | Value octets | Count |
|:--|:--|:--|--:|
| opening, context 3 | `3E` | none | 1 |
| context 0, object identifier, length 4 | `0C` | `00 00 00 01` | 5 |
| context 1, property identifier, length 1 | `19` | `55` | 2 |
| context 2, array index, length 1 | `29` | `01` | 2 |
| closing, context 3 | `3F` | none | 1 |
| application 2, unsigned, length 2 | `22` | `00 64` | 3 |
| total | | | 14 |

The complete sequence is

```text
3E 0C 00 00 00 01 19 55 29 01 3F 22 00 64
```

| Symbol | Meaning | Unit |
|:--|:--|:--|
| tag number | bits 7 through 4 of the tag octet | 1 |
| class bit | bit 3, set for context and clear for application | 1 |
| LVT | bits 2 through 0 | 1 |
| opening code | LVT 6 | 1 |
| closing code | LVT 7 | 1 |
| extended length code | LVT 5, followed by one length octet | 1 |

**(b)** Decoding consumes the front tag and returns its octet count. The caller
advances the span by that count after each call.

| Call | Span begins at | First octet | Consumed | Next offset | Decoded result |
|--:|--:|:--|--:|--:|:--|
| 1 | 0 | `3E` | 1 | 1 | opening, context 3 |
| 2 | 1 | `0C` | 5 | 6 | primitive, context 0, length 4, value `00 00 00 01` |
| 3 | 6 | `19` | 2 | 8 | primitive, context 1, length 1, value `55` |
| 4 | 8 | `29` | 2 | 10 | primitive, context 2, length 1, value `01` |
| 5 | 10 | `3F` | 1 | 11 | closing, context 3 |
| 6 | 11 | `22` | 3 | 14 | primitive, application 2, length 2, value `00 64` |

The counts sum to \(1+5+2+2+1+3=14\), which is the sequence length. The
opening and closing tags carry no value octets, so each consumes exactly the
one tag octet.

**(c)** A malformed span that declares five value octets but supplies three is

```text
3D 05 AA BB CC
```

The first octet `3D` has tag number 3, the context class bit set, and LVT 5, so
the next octet `05` is the extended length. The decoder needs five value octets
after the two-octet tag header:

$$
\text{needed} = 2 + 5 = 7\ \text{octets}, \qquad
\text{available} = 5\ \text{octets}.
$$

Because \(5 < 7\), `ApduTag::decode` returns
`FieldbusError::bad_length`. The span must end
after the three value octets for the test to be meaningful: if the caller passes
a longer span, the decoder will consume the next two octets as values and the
tag will decode successfully, with the following tag shifted by two octets.

**(d)** An opening tag pushes a constructed value whose identity is the pair
(tag number, class). The closing tag must pop the same pair. If the closing tag
carries a different number or class, it does not match the value on top of the
nesting stack: the decoder either leaves the constructed value open and treats
all following tags as its contents, or closes the wrong value and shifts every
subsequent tag boundary. The class matters because context tag 3 and
application tag 3 are different types even though their tag numbers are equal.
The closing tag therefore repeats both fields, with LVT 7 and no length or
value.

#### Exercise 5 — LonTalk p-persistent probability and backoff

**(a)** With \(n=10\) ready nodes and \(p=1/(n+1)\),

$$
p = \frac{1}{11} = 0.090909.
$$

A slot succeeds when exactly one node transmits:

$$
P_s = n p (1-p)^{n-1}
    = 10 \times \frac{1}{11}\left(\frac{10}{11}\right)^9
    = \left(\frac{10}{11}\right)^{10}
    = 0.385543.
$$

A slot is empty when no node transmits:

$$
P_0 = (1-p)^n = \left(\frac{10}{11}\right)^{10} = 0.385543.
$$

For \(p=1/(n+1)\) the two probabilities are equal by construction:

$$
P_s = \frac{n}{n+1}\left(\frac{n}{n+1}\right)^{n-1}
    = \left(\frac{n}{n+1}\right)^n = P_0.
$$

The collision probability is the remainder:

$$
P_c = 1 - P_s - P_0 = 1 - 2(0.385543) = 0.228913.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(n\) | ready nodes | 1 |
| \(p\) | transmission probability per slot | 1 |
| \(P_s\) | probability of exactly one transmission | 1 |
| \(P_0\) | probability of an empty slot | 1 |
| \(P_c\) | probability of a collision | 1 |

**(b)** The theoretical optimum is \(p=1/n=0.1\). Then

$$
P_s = \left(1-\frac{1}{n}\right)^{n-1}
    = \left(\frac{9}{10}\right)^9 = 0.387420,
$$

$$
P_0 = \left(\frac{9}{10}\right)^{10} = 0.348678,
$$

$$
P_c = 1 - 0.387420 - 0.348678 = 0.263901.
$$

| Policy | \(p\) | \(P_s\) | \(P_0\) | \(P_c\) |
|:--|--:|--:|--:|--:|
| \(1/(n+1)\) | 0.090909 | 0.385543 | 0.385543 | 0.228913 |
| \(1/n\) | 0.100000 | 0.387420 | 0.348678 | 0.263901 |

The \(1/(n+1)\) policy is more conservative. It gives up \(0.001877\) of
success probability but raises the empty-slot probability by \(0.036865\) and
lowers the collision probability by \(0.034988\). In a p-persistent MAC that
extra idle time is the price of fewer collisions; \(1/n\) maximizes throughput
but wastes less time on empty slots and more on collisions.

**(c)** A losing draw chooses uniformly from the 64 backoff slots 0 through 63,
so its expected slot number is

$$
E[S] = \frac{0+63}{2} = 31.5.
$$

Three losing draws accumulate an expected \(3 \times 31.5 = 94.5\) slots. With
a 128 µs slot time the expected backoff delay before the winning draw is

$$
E[D] = 94.5 \times 128\ \mu\text{s}
     = 12{,}096\ \mu\text{s} = 12.096\ \text{ms}.
$$

If the successful attempt's own access delay is also counted, add its priority
slot rather than another backoff draw. For the default priority 2 that is
\(2 \times 128 = 0.256\) ms, so the total from the first contention slot to the
start of the winning transmission is \(12.096 + 0.256 = 12.352\) ms. The
12.096 ms figure is the backoff accumulated before the winning draw.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(E[S]\) | expected losing backoff slot | slot |
| \(94.5\) | expected slots from three losing draws | slot |
| \(T_{\text{slot}}\) | slot time, 128 µs | µs |
| \(E[D]\) | expected backoff before the win | ms |

**(d)** `LonTalkCsma` advances a 32-bit state with

$$
s_{k+1} = (1{,}664{,}525\,s_k + 1{,}013{,}904{,}223) \bmod 2^{32},
$$

and draws the octet \(s_{k+1} \gg 24\). The state is one word, the recurrence is
integer-only, and no entropy source is consulted. A host test that fixes the
seed and replays the same collision history therefore obtains exactly the same
draws and the same slots on every run; the test can assert a specific slot
sequence instead of merely checking that a slot lies in range.

A real LonWorks node must not reuse the same seed on every node. If every node
started from seed 1, every node would compute the same first draw, choose the
same priority or backoff slot, and collide again; the predictive adjustment to
\(p\) would lower the transmission probability but could not break the
lockstep. Each node derives its seed from a unique value such as its Neuron ID
or serial number, optionally mixed with a value that changes across reboots.
The deterministic generator is a testability property, not a substitute for
distinct per-node state.