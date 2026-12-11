### Chapter 36 — Industrial Wireless, BLE, LoRa

#### Exercise 1 — Connection Interval From the Deadline

**(a) Register units.** The connection interval is programmed in units of
1.25 ms, and the supervision timeout in units of 10 ms:

$$
N_{\text{ci}}=\frac{T_{\text{ci}}}{1.25\ \text{ms}},
\qquad
N_{\text{sup}}=\frac{T_{\text{sup}}}{10\ \text{ms}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{ci}}\) | connection interval | ms |
| \(N_{\text{ci}}\) | connection-interval register value | 1.25 ms |
| \(T_{\text{sup}}\) | supervision timeout | ms |
| \(N_{\text{sup}}\) | supervision-timeout register value | 10 ms |

A 30 ms interval is \(30/1.25=24\) units, inside the 6-to-3200 range. The
247-byte ATT MTU is the data-length-extension maximum, one notification per
event carries \(247-3=244\) application bytes, and the 1M packet time is

$$
B_{\text{pkt}}=1+4+2+(247+4)+3=261\ \text{bytes},
\qquad
T_{\text{pkt}}=\frac{8(261)}{1{,}000{,}000}=2.088\ \text{ms}.
$$

**(b) Worst-case latency.** The peripheral may skip \(L\) events, so the next
guaranteed opportunity is event \(L+1\):

$$
T_{\text{worst}}=(L+1)T_{\text{ci}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L\) | slave latency, skippable events | event |
| \(T_{\text{ci}}\) | connection interval, 30 ms | ms |
| \(T_{\text{worst}}\) | queue-to-transmit worst case | ms |

| \(L\) | \((L+1)\) | \(T_{\text{worst}}\) | Against 120 ms |
|--:|--:|--:|:--|
| 0 | 1 | 30 ms | meets |
| 1 | 2 | 60 ms | meets |
| 2 | 3 | 90 ms | meets |
| 3 | 4 | 120 ms | meets exactly |
| 4 | 5 | 150 ms | misses by 30 ms |

At latency zero the worst case is \(1\times30=30\) ms; at latency four it is
\(5\times30=150\) ms. The largest legal latency is

$$
L_{\max}=\left\lfloor\frac{D}{T_{\text{ci}}}\right\rfloor-1
=\left\lfloor\frac{120}{30}\right\rfloor-1=3.
$$

Latency three is legal only because the deadline is inclusive in
`meets_deadline()`: \(4\times30=120\) ms is not greater than 120 ms. It leaves
no room for the 2.088 ms packet, so a deployment should use latency two.

**(c) Minimum supervision timeout.** The Core specification requires the
timeout to be strictly greater than twice the worst-case latency, and the value
must land on the 10 ms grid:

$$
T_{\text{sup}}>2(L+1)T_{\text{ci}},
\qquad
T_{\text{sup,min}}=10\ \text{ms}\left\lceil
\frac{2T_{\text{worst}}}{10\ \text{ms}}\right\rceil
\ \text{plus one unit if the quotient is exact}.
$$

At \(L=3\), \(2T_{\text{worst}}=240\) ms, so 240 ms is illegal and the first
legal grid value is 250 ms (25 units). At \(L=2\), the same floor is 180 ms and
190 ms (19 units) is the first legal value.

**(d) Application throughput.** Only the ATT payload counts, and the interval,
not the event duration, is the period:

$$
\text{Throughput}=\frac{8N(M-3)}{T_{\text{ci}}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(N\) | packets per connection event, one | packet |
| \(M\) | ATT MTU, 247 | byte |
| \(M-3\) | notification payload | byte |
| \(T_{\text{ci}}\) | connection interval, 0.030 | s |

$$
\text{Throughput}=\frac{8(1)(244)}{0.030}
=65{,}066.67\ \text{bit/s}.
$$

The header returns 65,066 bit/s because the final division is integer.

**(e) Repeat at 45 ms for a 100 ms deadline.** The interval is 36 units. The
largest latency is

$$
L_{\max}=\left\lfloor\frac{100}{45}\right\rfloor-1=2-1=1,
$$

so \(T_{\text{worst}}=2\times45=90\) ms. Latency two would give
\(3\times45=135\) ms and miss. The supervision floor is \(2\times90=180\) ms,
so the first legal grid value is 190 ms. The original latency three gives
180 ms and misses the deadline, and its 300 ms timeout is below the 360 ms
floor.

The deployable configuration depends on the binding requirement. For the
100 ms deadline at 45 ms, use latency one and a 190 ms or longer timeout; the
application throughput stays at

$$
\frac{8(244)}{0.045}=43{,}377.78\ \text{bit/s}
\approx43.4\ \text{kbit/s}.
$$

For the 120 ms requirement, use 30 ms with latency two, not three: the worst
case is 90 ms, the supervision floor is 180 ms, and the throughput is
65.1 kbit/s. Latency three meets 120 ms on paper but consumes the entire
deadline before the packet is transmitted.

#### Exercise 2 — Time on Air Across Spreading Factors

**(a) Symbol time.** The chirp spans \(2^{SF}\) chips at the configured
bandwidth:

$$
T_{\text{sym}}=\frac{2^{SF}}{BW}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(SF\) | spreading factor, 7 through 12 | bit |
| \(BW\) | bandwidth, 125, 250, or 500 | Hz |
| \(T_{\text{sym}}\) | one symbol period | µs |

At 125 kHz, SF7 is \(128/125{,}000=1.024\) ms, SF9 is
\(512/125{,}000=4.096\) ms, and SF12 is \(4096/125{,}000=32.768\) ms. At
250 kHz, SF9 is \(512/250{,}000=2.048\) ms.

**(b) Payload symbols.** With \(PL=24\), an explicit header, CRC on, and
coding rate \(CR\) (1 through 4 for 4/5 through 4/8), the Semtech count is

$$
n_{\text{payload}}=8+\max\left(\left\lceil
\frac{8PL-4SF+28+16-0}{4(SF-2\,\mathrm{DE})}\right\rceil(CR+4),\,0\right).
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(PL\) | payload length, 24 | byte |
| \(CR\) | coding-rate field, 2 for 4/6 | 1 |
| \(\mathrm{DE}\) | low-data-rate optimization flag | 1 |
| \(n_{\text{payload}}\) | payload symbols including header | symbol |

The numerator is \(8(24)-4SF+28+16=236-4SF\). For SF7 it is 208 over a
denominator of 28, for SF9 it is 200 over 36, and for SF12 with DE it is 188
over 40:

| Configuration | \(T_{\text{sym}}\) | Numerator | Denominator | \(\lceil\cdot\rceil\) | \(CR+4\) | \(n_{\text{payload}}\) |
|:--|--:|--:|--:|--:|--:|--:|
| SF7, 125 kHz | 1.024 ms | 208 | 28 | 8 | 6 | \(8+48=56\) |
| SF9, 125 kHz | 4.096 ms | 200 | 36 | 6 | 6 | \(8+36=44\) |
| SF12, 125 kHz | 32.768 ms | 188 | 40 | 5 | 6 | \(8+30=38\) |
| SF9, 250 kHz | 2.048 ms | 200 | 36 | 6 | 6 | \(8+36=44\) |

SF12 is the only row with \(\mathrm{DE}=1\), because its symbol time exceeds
the 16 ms threshold. SF9 at 250 kHz has a 2.048 ms symbol and therefore no
low-data-rate optimization.

**(c) Time on air.** The frame adds eight preamble symbols and the 4.25-symbol
sync and start-of-frame delimiter:

$$
T_{\text{on}}=(N_{\text{pre}}+4.25+n_{\text{payload}})T_{\text{sym}},
\qquad N_{\text{pre}}=8.
$$

| Configuration | Symbols in frame | \(T_{\text{on}}\) | 1 percent interval |
|:--|--:|--:|--:|
| SF7, 125 kHz | \(8+4.25+56=68.25\) | 69,888 µs | 6,988,800 µs |
| SF9, 125 kHz | \(8+4.25+44=56.25\) | 230,400 µs | 23,040,000 µs |
| SF12, 125 kHz | \(8+4.25+38=50.25\) | 1,646,592 µs | 164,659,200 µs |
| SF9, 250 kHz | \(8+4.25+44=56.25\) | 115,200 µs | 11,520,000 µs |

The arithmetic is \(68.25(1{,}024)=69{,}888\) µs,
\(56.25(4{,}096)=230{,}400\) µs,
\(50.25(32{,}768)=1{,}646{,}592\) µs, and
\(56.25(2{,}048)=115{,}200\) µs. The duty-cycle interval is
\(T_{\text{on}}/0.01\).

**(d) Ratio and 60 s fit.** The SF12-to-SF7 airtime ratio is

$$
\frac{1{,}646{,}592}{69{,}888}=23.56.
$$

A 60 s report is legal only when the 1 percent interval is below 60 s. SF7 at
6.99 s, SF9 at 23.04 s, and SF9 at 250 kHz at 11.52 s all fit. SF12 at
164.66 s does not: it would permit one report every 2.74 minutes, not every
minute.

**(e) Effect of the low-data-rate term.** Without DE, SF12 would use a
denominator of \(4SF=48\), giving \(\lceil188/48\rceil=4\), so
\(n_{\text{payload}}=8+4(6)=32\) and
\(T_{\text{on}}=44.25(32{,}768)=1{,}449{,}984\) µs. The DE term changes the
block count to 5 and the frame to 1,646,592 µs, 13.6 percent longer. The other
three rows are unaffected because their symbol times are below 16 ms. A
calculator that omits DE therefore underpredicts the exact configuration used
at the longest range.

#### Exercise 3 — Duty Cycle and Uplink Budget

**(a) Twenty-byte SF9 frame.** With \(PL=20\), CR 4/5, eight preamble symbols,
explicit header, and CRC on, the payload numerator is
\(160-36+28+16=168\). The denominator is 36, so the ceiling is 5 and

$$
n_{\text{payload}}=8+5(5)=33,
\qquad
T_{\text{on}}=(8+4.25+33)(4{,}096)=185{,}344\ \mu\text{s}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(PL\) | payload length, 20 | byte |
| \(CR\) | coding-rate field, 1 for 4/5 | 1 |
| \(T_{\text{on}}\) | time on air | µs |
| \(\eta\) | duty cycle, 0.01 | 1 |
| \(T_{\text{next}}\) | minimum interval between uplink starts | µs |

**(b) Duty-cycle interval and rate.** The transmitter may be on for at most
one percent of the time:

$$
T_{\text{next}}\ge\frac{T_{\text{on}}}{\eta}
=\frac{185{,}344}{0.01}=18{,}534{,}400\ \mu\text{s}
=18.5344\ \text{s}.
$$

The header applies a ceiling division, so the returned value is exactly
18,534,400 µs. The maximum whole-frame rate is

$$
\frac{3{,}600{,}000{,}000}{18{,}534{,}400}=194.23,
$$

so 194 uplinks per hour. The fractional part cannot be used because a frame
started at the end of the hour would finish in the next one.

**(c) One report every ten minutes.** The report period is 600 s, and the
airtime per report is 0.185344 s:

$$
\eta_{\text{used}}=\frac{0.185344}{600}=0.0003089=0.0309\ \text{percent}.
$$

Over a day there are \(86{,}400/600=144\) reports, consuming
\(144(0.185344)=26.689536\) s. The daily 1 percent budget is
\(0.01(86{,}400)=864\) s, so the reports use 3.09 percent of the budget and
leave 837.31 s for joins, downlinks, and retries.

**(d) Fifty-one-byte frame.** The numerator becomes
\(8(51)-36+28+16=416\), the denominator stays 36, and the ceiling is
\(\lceil11.556\rceil=12\):

$$
n_{\text{payload}}=8+12(5)=68,
\qquad
T_{\text{on}}=(8+4.25+68)(4{,}096)=328{,}704\ \mu\text{s}.
$$

The minimum interval is 32.8704 s. A 60 s report is legal because
\(60>32.8704\), and the duty cycle used is
\(0.328704/60=0.005478=0.548\) percent. It is larger than the 20-byte case but
still inside one percent.

**(e) Daily frame count.** The daily budget in microseconds is 864,000,000.
Dividing by 185,344 gives

$$
\frac{864{,}000{,}000}{185{,}344}=4{,}661.60.
$$

Only 4,661 whole frames fit. Their airtime is
\(4{,}661(0.185344)=863.888384\) s, leaving 111.616 ms. A 4,662nd frame would
raise the total to 864.073728 s, exceeding the budget by 73.728 ms. The
integer rule is floor, not round.

#### Exercise 4 — Link Budget and Maximum Range

**(a) Power budget.** The link closes with fade margin \(M\) when

$$
P_t+G_t+G_r-L_c-L(d)-M\ge S,
$$

so the budget available for path loss is

$$
B=P_t+G_t+G_r-L_c-S-M.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(P_t\) | transmit power, 14 | dBm |
| \(G_t,G_r\) | antenna gains, 2 each | dBi |
| \(L_c\) | cable and connector loss, 1 | dB |
| \(S\) | receiver sensitivity, −129 | dBm |
| \(M\) | fade margin, 10 | dB |
| \(B\) | budget available for path loss | dB |

$$
B=14+2+2-1-(-129)-10=136\ \text{dB}.
$$

The reference loss at one metre is \(L_0=31\) dB, so the budget above the
reference is \(136-31=105\) dB. The header's `budget_db()` returns 136; the
range search subtracts the reference internally.

**(b) Maximum range.** The log-distance model is

$$
L(d)=L_0+10n\log_{10}\left(\frac{d}{d_0}\right),
\qquad d_0=1\ \text{m},
$$

and the largest distance that still closes is

$$
d_{\max}=d_0\,10^{\frac{B-L_0}{10n}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L_0\) | reference loss at one metre, 31 | dB |
| \(n\) | path-loss exponent, 2.75 | 1 |
| \(d_{\max}\) | maximum range | m |

With \(n=2.75\):

$$
d_{\max}=10^{\frac{105}{27.5}}=10^{3.81818}=6{,}579\ \text{m}.
$$

The integer search returns 6,580 m because it evaluates the fixed-point loss
at each metre and accepts the largest loss that does not exceed 136 dB. At
\(n=3.5\) the same budget gives

$$
d_{\max}=10^{\frac{105}{35}}=10^{3}=1{,}000\ \text{m}.
$$

The exponent is the whole difference between a 6.6 km link and a 1 km link.

**(c) BLE range.** For 0 dBm, 0 dBi antennas, no cable loss, −95 dBm
sensitivity, 10 dB fade margin, and a 40 dB reference loss,

$$
B=0+0+0-0-(-95)-10=85\ \text{dB},
\qquad B-L_0=45\ \text{dB}.
$$

With \(n=2.5\):

$$
d_{\max}=10^{\frac{45}{25}}=10^{1.8}=63\ \text{m}.
$$

This is a free-space-aisle figure. A body or a rack in the path raises the
exponent and can halve the range.

**(d) Six dB of wall loss.** A wall subtracts 6 dB from the budget before the
path:

$$
d_{\max}=10^{\frac{105-6}{27.5}}=10^{3.6}=3{,}981\ \text{m}.
$$

The 10 km requirement does not close. At 10 km the path loss is
\(31+27.5\log_{10}(10{,}000)=31+110=141\) dB, while the budget is 136 dB, a
5 dB deficit. Equivalently, the received power is \(17-141=-124\) dBm, but
the required level is \(-129+10=-119\) dBm. The link is 5 dB short before the
wall and 11 dB short after it.

**(e) Raising the spreading factor.** SF12 sensitivity is −137 dBm, 8 dB better
than SF9, so \(B=144\) dB and \(B-L_0=113\) dB:

$$
d_{\max}=10^{\frac{113}{27.5}}=10^{4.10909}=12{,}856\ \text{m}.
$$

The 10 km link now closes with \(144-141=3\) dB of budget remaining beyond the
10 dB fade margin. The cost is airtime: a 20-byte SF12 frame occupies
1.318912 s, so the 1 percent interval is 131.8912 s. A ten-minute report still
fits, using \(1.318912/600=0.2198\) percent of the time. The 8 dB gain in
sensitivity is paid for with a 7.1-fold increase in airtime; the design must
carry both sides of that exchange.

#### Exercise 5 — Debugging a Latency Regression

**(a) The off-by-one error.** The implementation computes

$$
T_{\text{bug}}=L\,T_{\text{ci}}=4(30)=120\ \text{ms},
$$

which is one interval too short. The peripheral may skip four consecutive
events, so its next guaranteed opportunity is event five:

$$
T_{\text{worst}}=(L+1)T_{\text{ci}}=5(30)=150\ \text{ms}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L\) | slave latency, 4 | event |
| \(T_{\text{ci}}\) | connection interval, 30 | ms |
| \(T_{\text{bug}}\) | defective latency calculation | ms |
| \(T_{\text{worst}}\) | correct worst-case latency | ms |

The bug turns a 150 ms worst case into a 120 ms result and lets a 140 ms
deadline pass. The defect is not a rounding error; it omits the event in which
the peripheral must listen.

**(b) Largest legal latency.** For \(D=140\) ms,

$$
L_{\max}=\left\lfloor\frac{140}{30}\right\rfloor-1=4-1=3.
$$

Latency three gives \(4(30)=120\) ms and fits; latency four gives 150 ms and
misses. The configured latency four is therefore illegal for the deadline even
though it passes the field-range check, because the range check only asks
whether \(L\le499\).

**(c) Supervision timeout.** With latency four, the floor is
\(2(150)=300\) ms. The requirement is strict, so the first legal 10 ms grid
value is 310 ms (31 units). The configured 250 ms is illegal: it is below both
the 300 ms floor and even the 240 ms floor that latency three would require.

If the latency is reduced to three, the floor becomes \(2(120)=240\) ms and
the existing 250 ms timeout becomes legal. The timeout must be recomputed
whenever the latency or interval changes; it is not an independent field.

**(d) Throughput.** Throughput does not depend on slave latency:

$$
\text{Throughput}=\frac{8N(M-3)}{T_{\text{ci}}}
=\frac{8(1)(244)}{0.030}=65{,}066\ \text{bit/s}.
$$

Correcting the latency from four to three changes neither the payload nor the
interval, so the rate remains 65,066 bit/s. The correction buys deadline
margin, not bandwidth. A rate change requires a different interval, MTU, or
packet count.

**(e) Validation order and expected errors.** `meets_deadline()` calls
`validate()` first. With the original 250 ms timeout and the correct 150 ms
worst case, the timeout check fails before the deadline check, so the returned
error is `WirelessError::timeout_range`. To observe the deadline failure, the
timeout must first be raised to at least 310 ms; then
`meets_deadline(140000)` returns `WirelessError::deadline_missed`.

| Call | Configuration | Expected result |
|:--|:--|:--|
| `validate()` | 250 ms timeout, latency 4 | `timeout_range` |
| `validate()` | 310 ms timeout, latency 4 | success |
| `meets_deadline(140000)` | 310 ms timeout, latency 4 | `deadline_missed` |
| `max_slave_latency_for(140000)` | 310 ms timeout, latency 4 | 3 |

**(f) Regression check.** The test must assert the value, the error, and the
boundary, so a return to \(L\,T_{\text{ci}}\) fails all three:

```cpp
using namespace embedded;
using namespace embedded::proto::wireless;

BleLinkScheduler scheduler{};
scheduler.connection_interval_units = 24u;   // 30 ms
scheduler.slave_latency = 4u;
scheduler.supervision_timeout_units = 31u;   // 310 ms
scheduler.att_mtu = 247u;
scheduler.packets_per_event = 1u;
scheduler.phy = BlePhy::le_1m;

CHECK(scheduler.worst_case_latency_us() == 150000u);
const auto late = scheduler.meets_deadline(140000u);
CHECK(!late.has_value());
CHECK(late.error() == WirelessError::deadline_missed);
CHECK(scheduler.max_slave_latency_for(140000u).value() == 3u);

scheduler.supervision_timeout_units = 30u;   // 300 ms, equality is illegal
CHECK(!scheduler.validate().has_value());
CHECK(scheduler.validate().error() == WirelessError::timeout_range);
```

The first check pins \((L+1)T_{\text{ci}}\). The next three pin the deadline
decision, the exact error, and the largest latency. The final two pin the
strict supervision inequality: 300 ms equals \(2T_{\text{worst}}\) and must be
rejected, so an implementation that uses `>=` fails. Together they catch the
off-by-one, the wrong error value, and the equality boundary.