## Industrial Wireless, BLE, LoRa

::: {.chaptermeta}
Chapter 36 of 37 · Volume VII · test_ch36
:::

At 03:40 the case packer on Line 7 stopped for the fourth night in a row. The
bearing-temperature sensor had a clean radio link: −61 dBm at the gateway, no
CRC errors, a fresh battery. The PLC told a different story. Its stale-data
watchdog declared the sensor dead for 180 ms, the jam clutch tripped, and
forty-eight cases went into the reject bin. The sensor was alive. It used a
45 ms connection interval and a slave latency of three, and the maintenance
note called those three skipped events "three retransmissions." Four intervals
is 180 ms against a 100 ms trip deadline. The radio was healthy; the arithmetic
was not.

Fifty metres away, a tank-level transmitter used LoRaWAN to report every ten
minutes. It worked for months, then missed reports after the server enabled ADR
and moved it to SF12. The payload, antenna, and battery were unchanged. Time on
air had grown from 185 ms at SF9 to 1.32 s at SF12, and the 1 percent EU868
budget turned that into a 132 s minimum interval. The device was obeying a
different clock than the commissioning sheet assumed.

::: {.designcard title="The wireless deadline invariant"}
A wireless link is valid only when its worst-case delivery latency fits the
application deadline and its airtime fits the regulatory duty cycle. For BLE
the latency is \((L+1)T_{\text{ci}}\), never \(L\,T_{\text{ci}}\); for LoRa it
is the time on air plus the access and retransmission allowance. A link that
meets the average case and misses the worst case fails on the night shift.
:::

### Learning Objectives

By the end of this chapter you will be able to:

1. Convert BLE connection intervals from 1.25 ms units, compute worst-case
   latency for a slave latency, and derive the largest latency that meets a
   deadline.
2. Validate a supervision timeout against the Core specification's factor of
   two and explain why equality is unsafe.
3. Derive BLE packet time and application throughput from ATT MTU, data length
   extension, and the 1M or 2M PHY, including inter-frame spacing and event
   fit.
4. Compute LoRa symbol time and time on air from spreading factor, bandwidth,
   coding rate, preamble, header mode, CRC, and low-data-rate optimization,
   then convert airtime into a duty-cycle interval and uplink rate.
5. Close a link budget with Friis in decibels, log-distance path loss,
   sensitivity, and a fade margin, and reject an unsafe configuration with
   `BleLinkScheduler`, `LoRaWanMac`, and `LinkBudget`.

### The Problem

#### Line 7, 03:40

The sensor samples a bearing at 1 kHz, computes a crest factor and a
temperature once per 45 ms, and sends one ATT notification when the value
changes. The PLC uses the temperature to detect a failing bearing and trip the
jam clutch. The safety case allows 100 ms from the physical event to a valid
notification.

Commissioning specified a 45 ms interval (36 register units), slave latency
three, and a 300 ms supervision timeout (30 units of 10 ms). Every field passed
its range check: the interval sits inside 6 through 3200 units, the latency
inside 0 through 499, the timeout inside 100 ms through 32 s. The device
connected on the first try, which is why the failure survived four maintenance
visits.

If the application queues a notification just after the current event, the
peripheral may ignore the next three events, so its next opportunity is the
fourth:

$$
T_{\text{worst}}=(3+1)\times45\,\text{ms}=180\,\text{ms}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{ci}}\) | connection interval, 36 units of 1.25 ms | ms |
| \(L\) | slave latency, three skippable events | events |
| \(T_{\text{worst}}\) | queue-to-transmit worst case | ms |

The 247-byte MTU adds a 2.088 ms packet and a 150 µs inter-frame space, so the
true worst case is over 182 ms, more than 80 ms past the deadline before any
retransmission. The average case looked excellent because the sensor usually
queues just before an event.

Two defects hid behind the latency. The 300 ms supervision timeout is below the
360 ms floor the Core specification requires for this interval and latency. A
burst of retries could tear the link down. The throughput estimate was also
wrong: it multiplied 1 Mbit/s by the radio duty cycle and predicted hundreds of
notifications per second. The application payload is 244 bytes, so at 45 ms the
ceiling is 43.4 kbit/s, adequate here but never the number in the report.

The LoRa transmitter failed the same way in different units. A 20-byte uplink
at SF9 and 125 kHz occupies 185.344 ms. At 1 percent duty cycle the next start
waits 18.5344 s, which fits a ten-minute report. After ADR moved the device to
SF12, airtime became 1.318912 s and the minimum interval 131.8912 s. Reports
still fit, but join requests, confirmed downlinks, and retries now shared a
budget the commissioning sheet had never calculated.

### The Solution

Make the deadline and the airtime first-class configuration values and reject
every configuration that misses either. The check has four parts, in order:

1. **Latency.** Compute \(T_{\text{worst}}=(L+1)T_{\text{ci}}\) and compare it
   with the deadline. If it does not fit, reduce the interval, reduce the
   latency, or move the function to a wired bus.
2. **Liveness.** Require \(T_{\text{sup}}>2(L+1)T_{\text{ci}}\), so the link
   gets at least one full worst-case opportunity to recover.
3. **Airtime.** For LoRa, compute time on air for the real payload and convert
   it into the duty-cycle interval. For BLE, confirm that the packets in one
   event fit inside the connection interval with their inter-frame spaces.
4. **Margin.** Close the link with a fade margin and a path-loss model that
   matches the installation, not the bench.

For Line 7, keep the 45 ms interval and reduce latency to one: the worst case
becomes 90 ms, the supervision floor 180 ms, and throughput stays at
43.4 kbit/s because it depends on interval and payload, not latency. A 200 ms
timeout is legal but thin; 500 ms leaves room for retries. A second choice is
30 ms with latency two: 90 ms worst case, 180 ms supervision floor, 65.1 kbit/s,
at the cost of more wake-ups.

For LoRa, compute the time on air for the largest payload the device can send,
multiply by the inverse duty cycle, and compare with the operational
requirement. If the interval is too long, lower the spreading factor, widen the
bandwidth, shrink the payload, or change band, in that order. Lowering the fade
margin to make the arithmetic work moves the failure into the customer's
building.

The code turns the four checks into values and errors. A caller cannot obtain a
latency without a scheduler, an airtime without a valid PHY, or a range without
a valid path-loss model. Every fallible operation returns
`Expected<T, WirelessError>`, so the default path is a rejection with a reason,
not a zeroed structure that looks plausible.

### Theoretical Foundations

#### BLE is a scheduled meeting

BLE divides 2.4 GHz into 40 channels at 2 MHz spacing. Channels 37–39 are
advertising; 0–36 carry data. A connection is not a broadcast: after
CONNECT_IND both sides agree on a channel map and meet at anchor points spaced
by the connection interval.

The connection event is the unit of opportunity. The central transmits first,
the peripheral listens, and either side may answer 150 µs later. The event
continues while both sides have data and the event timer permits. Slave latency
lets the peripheral skip up to \(L\) consecutive events without being declared
lost, but it must listen at least once every \(L+1\) events.

The link layer uses a one-bit sequence number and a one-bit next-expected
sequence number. An unacknowledged packet is retransmitted in a later event,
not within the same event, so latency and retry are distinct budgets. The
supervision timeout is the third timer: if no valid packet arrives for
\(T_{\text{sup}}\), both sides declare the link lost.

L2CAP adds a four-byte header to the ATT payload. The ATT MTU is the largest
attribute message, 23 bytes by default; a notification leaves 20 application
bytes. Data length extension raises the link-layer payload to 251 bytes,
allowing a 247-byte MTU and 244 application bytes. The 1M PHY sends one bit per
microsecond; the 2M PHY sends two with a two-byte preamble, halving packet time
but not doubling interval-limited throughput.

#### LoRa is a chirp budget

LoRa uses chirp spread spectrum. Each symbol is a linear frequency sweep across
the configured bandwidth, and the spreading factor is the number of bits per
symbol. A symbol contains \(2^{SF}\) chips and lasts \(2^{SF}/BW\) seconds: at
125 kHz, 1.024 ms at SF7, 4.096 ms at SF9, and 32.768 ms at SF12. Doubling the
bandwidth halves the symbol time and costs sensitivity, because the receiver
integrates over a wider noise floor.

The coding rate is \(4/(4+CR)\), with 1 through 4 meaning 4/5 through 4/8. One
to four parity bits follow every four data bits, letting the receiver recover
marginal symbols. The preamble is a programmable number of unmodulated symbols,
typically eight, followed by a 4.25-symbol sync and start-of-frame delimiter. The explicit header is eight symbols and carries
payload length, coding rate, CRC flag, and a four-bit header checksum. An
implicit header omits those symbols and fixes length and rate in the receiver.
The optional 16-bit payload CRC is separate from the header checksum and is
strongly recommended on uplinks.

Low-data-rate optimization doubles the effective payload symbol duration when
the symbol time is at least 16 ms: SF11 and SF12 at 125 kHz, and SF12 at
250 kHz. Without it the receiver fails at sensitivity. With it the payload
denominator becomes \(4(SF-2)\) instead of \(4SF\), and ignoring it
underpredicts airtime at long range.

LoRaWAN wraps the PHY in a MAC. Class A opens two receive windows after each
uplink, one and two seconds later by default; Class B adds beacon-locked ping
slots, and Class C keeps the receiver open except while transmitting. OTAA
derives session keys from a join exchange; ABP pre-provisions them. ADR lets the
server lower data rate or power when margin is excessive, but it can also raise
the spreading factor after a bad night, which is how the tank transmitter
acquired a 1.32 s airtime without a payload change.

EU868 permits 1 percent duty cycle on the default 125 kHz channels, so the
transmitter may be on for at most 36 s in any hour; the limit is per sub-band in
general. The header models that envelope; the full data-rate table belongs in
the MAC layer above it.

#### The link closes on the weakest margin

A radio link is a power budget. The transmitter delivers \(P_t\) dBm, the
antennas add \(G_t\) and \(G_r\), cable and connectors subtract \(L_c\), and
the path subtracts \(L(d)\). The receiver needs its sensitivity \(S\). A link
that closes with zero margin fails when a hand detunes the antenna, a forklift
parks in the aisle, or the enclosure is wet. The fade margin \(M\) is a
deliberate reserve, typically 10 dB indoors, that path loss may not consume.

The Friis equation in free space is a product of gains and a squared
wavelength-to-distance ratio; in decibels it becomes a sum. The log-distance
model replaces free-space loss beyond the reference distance with an empirical
exponent \(n\): 2 in free space, 2.5 to 3.5 in a factory aisle, more through
concrete or metal. The exponent is a property of the installation, not the
radio, and must come from a survey.

### Mathematical Derivation

#### BLE latency and the largest slave latency

The peripheral may skip \(L\) consecutive events, so the longest gap between
events in which it must listen is \(L+1\) intervals. If the application queues
just after the last opportunity, the next opportunity is event \(L+1\):

$$
T_{\text{worst}}=(L+1)T_{\text{ci}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{ci}}\) | connection interval | s |
| \(L\) | slave latency, skippable events | events |
| \(T_{\text{worst}}\) | worst-case queue-to-transmit latency | s |

For deadline \(D\), the largest latency whose worst case fits is

$$
L_{\max}=\left\lfloor\frac{D}{T_{\text{ci}}}\right\rfloor-1,
\qquad 0\le L_{\max}\le 499.
$$

At \(D=100\) ms and \(T_{\text{ci}}=45\) ms the ratio is 2.22, the floor is 2,
and \(L_{\max}=1\). At 30 ms the same deadline allows \(L_{\max}=2\), because
\(\lfloor100/30\rfloor=3\).

The supervision timeout is a second inequality:

$$
T_{\text{sup}}>2(L+1)T_{\text{ci}},
$$

with \(T_{\text{sup}}\) in 10 ms units. At 45 ms and latency three the floor is
360 ms; 300 ms is illegal even though it exceeds the 180 ms worst case. At
latency one the floor is 180 ms, so 190 ms is the first legal grid value. The
factor of two separates "the packet is late" from "the connection is lost."

#### BLE packet time and application throughput

Let \(M\) be the ATT MTU, \(N\) the packets per event, and \(R\) the PHY rate in
Mbit/s. L2CAP adds four bytes, so the link-layer payload is \(M+4\). The
on-air packet is preamble, access address, link-layer header, payload, and CRC:

$$
B_{\text{pkt}}=B_{\text{pre}}+4+2+(M+4)+3.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(M\) | ATT MTU | byte |
| \(B_{\text{pre}}\) | preamble, 1 byte at 1M and 2 bytes at 2M | byte |
| \(B_{\text{pkt}}\) | total on-air packet size | byte |
| \(R\) | PHY bit rate, 1 or 2 | Mbit/s |
| \(N\) | packets per event | packets |

At \(M=247\) the link-layer payload is 251 bytes, the data-length-extension
maximum. The 1M packet is \(1+4+2+251+3=261\) bytes, or 2,088 bits, taking
2,088 µs. The 2M packet grows to 262 bytes because of the preamble, and 2,096
bits at 2 Mbit/s take 1,048 µs. The event duration is

$$
T_{\text{event}}=N\,T_{\text{pkt}}+(N-1)\,T_{\text{IFS}},
\qquad T_{\text{IFS}}=150\,\mu\text{s},
$$

and must satisfy \(T_{\text{event}}<T_{\text{ci}}\). At 7.5 ms and 1M, four
packets plus three gaps take 8,802 µs and do not fit; at 2M they fit in
4,642 µs.

Application throughput counts only ATT payload. A notification spends three
bytes on opcode and handle, leaving \(M-3\) bytes. With one packet per event,

$$
\text{Throughput}=\frac{8N(M-3)}{T_{\text{ci}}}.
$$

At \(M=247\), \(N=1\), and \(T_{\text{ci}}=45\) ms this is
\(8\times244/0.045=43{,}377.8\) bit/s. At 7.5 ms it is 260,266.7 bit/s. The 2M
PHY changes neither number when the link is interval-limited, which is why the
commissioning report's "1 Mbit/s" was off by a factor of 23.

#### LoRa symbol time and time on air

The symbol time follows from the chirp definition:

$$
T_{\text{sym}}=\frac{2^{SF}}{BW}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(SF\) | spreading factor, 7 through 12 | bit |
| \(BW\) | bandwidth, 125, 250, or 500 | Hz |
| \(T_{\text{sym}}\) | one LoRa symbol | s |

At SF9 and 125 kHz, \(T_{\text{sym}}=512/125{,}000=4.096\) ms. The Semtech
payload symbol count is

$$
n_{\text{payload}}=8+\max\left(\left\lceil
\frac{8PL-4SF+28+16\,\mathrm{CRC}-20\,\mathrm{IH}}
{4(SF-2\,\mathrm{DE})}\right\rceil(CR+4),\,0\right),
$$

where \(PL\) is payload bytes, \(\mathrm{CRC}\) is one when the payload CRC is
enabled, \(\mathrm{IH}\) is one for implicit header, \(\mathrm{DE}\) is one
when low-data-rate optimization is active, and \(CR\) is 1 through 4 for 4/5
through 4/8. The leading 8 is the explicit header. Time on air adds the
preamble and the 4.25-symbol sync and delimiter:

$$
T_{\text{on}}=(N_{\text{pre}}+4.25+n_{\text{payload}})T_{\text{sym}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(PL\) | payload length | byte |
| \(N_{\text{pre}}\) | programmed preamble symbols, typically 8 | symbol |
| \(n_{\text{payload}}\) | payload symbols, including explicit header | symbol |
| \(T_{\text{on}}\) | time on air | s |

For SF9, 125 kHz, 20 bytes, CR 4/5, eight preamble symbols, explicit header,
and CRC on, the numerator is \(160-36+28+16=168\), the denominator 36, the
ceiling 5, and the payload count \(8+5\times5=33\). Time on air is
\((8+4.25+33)\times4.096=185.344\) ms. SF7 gives 56.576 ms and SF12 gives
1.318912 s for the same payload. The low-data-rate term changes the denominator
at SF12, but 20 bytes still land on the same block count.

#### Duty cycle and uplink rate

Let \(\eta\) be the permitted duty cycle. The transmitter may be on for at
most \(\eta\) of an observation period, so the interval between frame starts
must satisfy

$$
T_{\text{next}}\ge\frac{T_{\text{on}}}{\eta}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{on}}\) | airtime of one uplink | s |
| \(\eta\) | duty cycle, 0.01 for 1 percent | 1 |
| \(T_{\text{next}}\) | minimum interval between uplink starts | s |

At \(\eta=0.01\) the multiplier is 100. The 185.344 ms SF9 frame needs
18.5344 s and the SF12 frame needs 131.8912 s. The maximum rate is
\(3600/T_{\text{next}}\): 194.2 frames per hour at SF9, 27.3 at SF12. The daily
1 percent budget is 864 s, or 4,661 SF9 frames of 20 bytes. A report every ten
minutes uses 144 frames and 26.7 s, leaving room for joins, downlinks, and
retries.

#### Link budget and maximum range

The Friis equation in decibels is

$$
P_r=P_t+G_t+G_r-L_c-L(d),
$$

and the log-distance path loss is

$$
L(d)=L_0+10n\log_{10}\left(\frac{d}{d_0}\right),
$$

with \(L_0\) the loss at reference distance \(d_0\), one metre here. The link
closes with fade margin \(M\) when

$$
P_t+G_t+G_r-L_c-L(d)-M\ge S.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(P_t\) | transmit power | dBm |
| \(G_t,G_r\) | antenna gains | dBi |
| \(L_c\) | cable and connector loss | dB |
| \(L(d)\) | path loss at distance \(d\) | dB |
| \(L_0\) | path loss at the one-metre reference | dB |
| \(n\) | path-loss exponent, 2 in free space | 1 |
| \(M\) | fade margin | dB |
| \(S\) | receiver sensitivity | dBm |

Solving for distance gives

$$
d_{\max}=d_0\,10^{\frac{P_t+G_t+G_r-L_c-L_0-S-M}{10n}}.
$$

For LoRa, \(P_t=14\) dBm, \(G_t=G_r=2\) dBi, \(L_c=1\) dB, \(S=-129\) dBm,
\(M=10\) dB, \(L_0=31\) dB at 868 MHz, and \(n=2.75\). The budget above the
reference is

$$
14+2+2-1-31-(-129)-10=105\,\text{dB},
$$

so \(\log_{10}d=105/27.5=3.818\) and \(d=6{,}579\) m; the integer search
returns 6,580 m. At \(n=3.5\) the same 105 dB gives 1,000 m. A 6 dB wall loss
reduces the 2.75-exponent range to 3,981 m, because each 6 dB costs a factor
\(10^{6/27.5}=1.65\). For BLE, 0 dBm, 0 dBi, \(S=-95\) dBm, \(M=10\) dB,
\(L_0=40\) dB, and \(n=2.5\) leave 45 dB above reference, so \(d=63\) m.

### Pattern Recognition

| Cue in the requirement | Mechanism to check | Typical failure |
|:--|:--|:--|
| Periodic notification with a deadline | \((L+1)T_{\text{ci}}\le D\), then supervision \(>2(L+1)T_{\text{ci}}\) | Latency multiplied by \(L\), not \(L+1\) |
| Throughput target in kbit/s | \(8N(M-3)/T_{\text{ci}}\), plus event fit | Using PHY rate as application rate |
| Battery-powered BLE sensor | Longer interval and latency checked against deadline | Spending the safety margin for power |
| Long-range uplink | \(T_{\text{sym}}=2^{SF}/BW\), then Semtech payload count | Airtime as payload divided by bit rate |
| 1 percent duty-cycle band | \(T_{\text{next}}=T_{\text{on}}/\eta\), then uplink rate | Sizing interval from payload, not airtime |
| Link that works on the bench | Friis, log-distance, fade margin | Closing with zero margin |
| Server enables ADR | Recompute airtime after every data-rate change | Assuming the commissioning rate is permanent |

Start with the row that matches the constraint; the same radio can pass one row
and fail another.

### Structured Diagrams

The BLE connection event is easiest to read as a timeline. The central owns the
anchor points; the peripheral may skip events, but its next guaranteed
opportunity is the event after the last skipped one. With latency three and a
45 ms interval, a notification queued just after event \(k\) waits through
three events and transmits at \(k+4\):

```
anchor k        k+1           k+2           k+3           k+4
   |             |             |             |             |
   C->P  [pkt]   .             .             .             C->P  [pkt]
   P->C  [ack]   .  skip       .  skip       .  skip       P->C  [notify]
   |             |             |             |             |
   |<--------------------- (3+1) * 45 ms = 180 ms ------->|
   |                                                       |
   |<-------------- 100 ms deadline (missed) ------------->|
```

The event is a burst: the central sends, waits 150 µs, and the peripheral
answers. Either side continues while the more-data bit is set, and the event
must close before the next anchor:

```
anchor                         anchor + T_ci
  |                                 |
  v                                 v
  [preamble][AA][LL hdr][payload][CRC]      central packet
       150 us
             [preamble][AA][LL hdr][payload][CRC]   peripheral packet
  |<----------- T_event ----------->|
  |<----------------- T_ci ---------------------->|
```

The data-channel link-layer header is two octets. The first carries LLID, the
sequence numbers, and the more-data flag; the second carries payload length:

| Octet | Bits | Field | Meaning |
|:--|:--|:--|:--|
| 0 | 0–1 | LLID | 01 continuation, 10 start or complete L2CAP, 11 LMP |
| 0 | 2 | NESN | next expected sequence number |
| 0 | 3 | SN | sequence number of this PDU |
| 0 | 4 | MD | more data follows in this event |
| 0 | 5–7 | RFU | reserved for future use |
| 1 | 0–7 | Length | payload length, 0 through 251 with DLE |
| 2–5 | 0–31 | MIC | present only on an encrypted link |
| end | 0–23 | CRC | three-byte link-layer checksum |

The advertiser sends the same event on channels 37, 38, and 39 in sequence; a
scanner listening on one channel catches one transmission per event:

| Channel | Centre frequency | Role | Typical use |
|:--|--:|:--|:--|
| 37 | 2402 MHz | advertising | primary discovery |
| 38 | 2426 MHz | advertising | secondary discovery |
| 39 | 2480 MHz | advertising | tertiary discovery |
| 0–36 | 2404–2478 MHz | data | connection traffic |

LoRa's explicit header is eight symbols and carries sixteen bits before the
fixed 4/8 header coding. The field order below is the order in which the bits
are assembled; the PHY interleaves and whitens them before transmission:

| Field | Width | Position | Meaning |
|:--|--:|:--|:--|
| Payload length | 8 bits | 0–7 | number of payload bytes |
| Coding rate | 3 bits | 8–10 | 1 through 4 for 4/5 through 4/8 |
| CRC present | 1 bit | 11 | 1 when the 16-bit payload CRC follows |
| Header checksum | 4 bits | 12–15 | protects the header fields |

The numeric table ties the dimensions together. It uses 20 payload bytes,
CR 4/5, eight preamble symbols, explicit header, and CRC on:

| Configuration | \(T_{\text{sym}}\) | Payload symbols | \(T_{\text{on}}\) | 1 percent interval |
|:--|--:|--:|--:|--:|
| SF7, 125 kHz | 1.024 ms | 43 | 56.576 ms | 5.6576 s |
| SF9, 125 kHz | 4.096 ms | 33 | 185.344 ms | 18.5344 s |
| SF12, 125 kHz | 32.768 ms | 28 | 1.318912 s | 131.8912 s |
| SF9, 250 kHz | 2.048 ms | 33 | 92.672 ms | 9.2672 s |

SF12 surprises teams: its payload symbol count is smaller than SF9's because
the low-data-rate term changes the denominator, but each symbol is eight times
longer, so the frame is seven times longer on air.

### Implementation

The header exposes three aggregates and one error type. `BleLinkScheduler`
holds the interval, latency, supervision timeout, MTU, packets per event, and
PHY in their wire units. `worst_case_latency_us()` is the invariant in code:
`(slave_latency + 1) * connection_interval_us()`.
`meets_deadline()` validates first, so an illegal interval or timeout cannot
hide behind a deadline check. `max_slave_latency_for()` returns the largest
legal latency for a deadline, capped at 499, or `deadline_missed` when none
fits.

`LoRaWanMac` holds spreading factor, bandwidth, coding rate, preamble, duty
cycle, region, device class, join mode, header mode, and CRC flag.
`symbol_time_us()` and `time_on_air_us()` reject an invalid SF, a bandwidth the
region does not define, an invalid coding rate, and an over-long payload.
`next_uplink_us()` applies the duty-cycle multiplier with a ceiling division, so
truncation can never violate the budget. `check_duty_cycle()` compares a proposed
interval with that floor and returns `duty_cycle` when it is too short.

`LinkBudget` holds the terms of the power budget, including the surveyed
path-loss exponent. `budget_db()` is the power above the reference loss.
`loss_milli_db()` evaluates \(10n\log_{10}d\) in fixed point, and `max_range_m()`
binary-searches the largest integer metre whose loss fits. A budget that cannot
close at one metre returns zero, and `range_m()` converts that into
`link_budget` rather than a plausible small number.

Validation order is deliberate: range errors, then cross-field consistency,
then the application constraint, so `timeout_range` points at the supervision
field and `deadline_missed` at the deadline. Every producer is `[[nodiscard]]`,
`constexpr`, and `noexcept`; there is no heap, global mutable state, exception,
RTTI, or virtual dispatch. The host test pins the exact deadline, supervision
floor, packet time, airtime, duty-cycle floor, and both ranges; each check fails
if its gate is removed.

**Footprint.** `BleLinkScheduler` is 10 bytes, `LoRaWanMac` 20 bytes, and
`LinkBudget` 32 bytes on a 32-bit target. The largest stack frame is the range
search with four integers and a loop counter.

**Cost.** BLE methods perform fixed arithmetic; throughput performs one 64-bit
division. LoRa methods perform fixed 64-bit arithmetic and one division for the
symbol count. `max_range_m()` runs at most 20 binary-search iterations, each
calling a 16-step log routine, so the bound is a few hundred integer
operations.

**MISRA C++:2023 rationale.** Every narrowing conversion is explicit:
`static_cast<u16>` at the register boundary, `static_cast<u32>` for computed
fields, and `static_cast<u64>` before products that can exceed 32 bits. There
is no pointer arithmetic, `reinterpret_cast`, dynamic allocation, exception,
RTTI, or virtual dispatch. The semantic constants are named at namespace scope
rather than written inline. The functions return `Expected`, so ignoring a
result produces a warning rather than a zeroed configuration.

The chapter invariant is one line: a slave may skip `L` events, so the next
guaranteed opportunity is `(L + 1)` intervals away, never `L` intervals.

```cpp
@@EXCERPT:code/include/wireless/ch36_ble_lora.hpp:132:137@@
```

`validate` orders the checks so the first failure names the field that is
wrong: interval grid, latency ceiling, supervision timeout, MTU, then the
event-fit test. The timeout must be strictly greater than twice the worst-case
latency, because equality supervises the link to death.

```cpp
@@EXCERPT:code/include/wireless/ch36_ble_lora.hpp:197:224@@
```

Throughput is payload-limited and divided by the connection interval, not by
the event duration: the event is the burst, the interval is the period the
application experiences.

```cpp
@@EXCERPT:code/include/wireless/ch36_ble_lora.hpp:182:195@@
```

The LoRa payload symbol count is the Semtech formula with the low-data-rate
optimization and the explicit-header and CRC terms folded in. The numerator can
be negative for a tiny payload, so the block count is clamped to zero.

```cpp
@@EXCERPT:code/include/wireless/ch36_ble_lora.hpp:416:440@@
```

`time_on_air_us` evaluates the preamble as `(4 N_pre + 17) T_sym / 4`, which is
the same as `(N_pre + 4.25) T_sym` without floating point, then adds the payload
symbols.

```cpp
@@EXCERPT:code/include/wireless/ch36_ble_lora.hpp:442:461@@
```

The duty-cycle interval is the airtime scaled by `1000 / permille`, rounded up,
so a 1 percent channel waits one hundred airtimes between uplink starts.

```cpp
@@EXCERPT:code/include/wireless/ch36_ble_lora.hpp:463:483@@
```

The host test pins the deadline boundary: exactly 45 ms passes, 44,999 µs is
`deadline_missed`, and the largest latency that still fits is one.

```cpp
@@EXCERPT:code/tests/test_ch36.cpp:58:83@@
```

A 247-byte MTU carries 244 application bytes; one 1M packet is 261 octets and
2,088 µs, two packets add one 150 µs gap, and the 2M PHY halves the packet time
without changing the payload-limited throughput.

```cpp
@@EXCERPT:code/tests/test_ch36.cpp:94:112@@
```

A supervision timeout at exactly twice the worst-case latency is refused; the
next 10 ms step is the first legal value, and four packets in a 7.5 ms interval
is `bad_interval`.

```cpp
@@EXCERPT:code/tests/test_ch36.cpp:144:187@@
```

SF9 at 125 kHz is 4,096 µs per symbol and 185,344 µs on air for 20 bytes; the
duty cycle then requires 18,534,400 µs, with the exact boundary passing and one
microsecond earlier failing.

```cpp
@@EXCERPT:code/tests/test_ch36.cpp:229:280@@
```

### Lab 1 — Guided: Reconstruct the 100 ms budget

Start with the Line 7 configuration: 45 ms interval, latency three, 247-byte
MTU, one packet per event, 1M PHY, 300 ms supervision timeout. Compute the
worst-case latency, supervision floor, packet time, and application throughput.
Record functional value, register value, and unit.

The expected arithmetic is interval 36 units, worst case 180,000 µs,
supervision floor 360 ms so 300 ms is illegal, packet 2,088 µs, throughput
43,377 bit/s. Set latency to one and recompute: 90,000 µs, 180 ms floor,
throughput unchanged. Run the host test and confirm `meets_deadline(100000)`
passes at latency one and fails at three. Then compute the largest latency for
a 120 ms deadline at the same interval and explain why it is two, not three.
The lab is complete when table, test output, and explanation agree.

### Lab 2 — Independent: Time on air and duty cycle for a tank sensor

Use a 24-byte payload, CR 4/6, eight preamble symbols, explicit header, CRC on,
and 125 kHz. Compute time on air for SF7, SF9, and SF12, then SF9 at 250 kHz.
Tabulate symbol time, payload symbols, airtime, and 1 percent interval. Decide
which configuration can report every 60 s and which cannot.

The expected values are 69,888 µs at SF7, 230,400 µs at SF9, 1,646,592 µs at
SF12, and 115,200 µs for SF9 at 250 kHz. SF9 needs 23.04 s between starts and
fits 60 s; SF12 needs 164.6592 s and does not. Add host-test checks for the SF9
24-byte value and for duty-cycle rejection at 20 s. Explain why SF12's airtime
exceeds SF9's despite its smaller payload symbol count.

### Lab 3 — Challenge: Close a 10 km link and defend it

The tank sensor must reach a gateway 10 km away. The radio delivers 14 dBm, the
antennas are 2 dBi each, cable loss is 1 dB, sensitivity is −129 dBm at SF9,
fade margin is 10 dB, reference loss at one metre is 31 dB, and the survey
suggests \(n=2.75\). Show that the link closes at about 6.58 km, not 10 km.
Find the smallest change that closes 10 km: SF12 raises sensitivity to
−137 dBm, adding 8 dB and extending range to about 12.85 km. Check the
duty-cycle cost at 20 bytes and decide whether a ten-minute report still fits.
Repeat with a 6 dB wall loss and explain why lowering the fade margin is not an
acceptable repair. The lab is complete when range, airtime, duty-cycle
interval, and residual margin are recorded and the test passes.

### Common Pitfalls

::: {.pitfall title="Multiplying latency by the interval instead of latency plus one"}
A team computes \(3\times45=135\) ms for latency three and concludes that a
140 ms deadline is safe. The peripheral may skip events one, two, and three, so
the next opportunity is event four and the true worst case is 180 ms. The root
cause is treating latency as a delay in intervals rather than a count of
skippable events. Encode \((L+1)T_{\text{ci}}\) in one function and test the
exact deadline boundary.
:::

::: {.pitfall title="Using the PHY bit rate as the application throughput"}
A 1M PHY does not deliver 1 Mbit/s to the application. A 247-byte MTU carries
244 application bytes, the packet takes 2,088 µs, and a 45 ms interval caps the
rate at 43.4 kbit/s. The root cause is omitting ATT, L2CAP, link-layer
overhead, and the interval. Compute the payload-limited rate from the interval
and check event duration separately.
:::

::: {.pitfall title="Treating LoRa airtime as payload divided by bit rate"}
A 20-byte payload at SF9 does not take \(160/125{,}000=1.28\) ms. It takes
185.344 ms because spreading factor, coding rate, preamble, header, and CRC all
multiply the symbol time. The root cause is applying a narrowband bit-rate
formula to a chirp modem. Evaluate the Semtech symbol count, including the
low-data-rate term, and use it for both link budget and duty cycle.
:::

::: {.pitfall title="Closing the link with no fade margin"}
A bench test at 100 m shows −80 dBm, so the team sets sensitivity to −80 dBm
and declares 100 m with zero margin. A hand on the antenna, a wet enclosure, or
a forklift adds 10 dB or more, and the link disappears when the process needs
it. The root cause is confusing a measurement with a budget. Use a site-
appropriate fade margin, a surveyed path-loss exponent, and a test that rejects
zero margin.
:::

### Chapter Summary

A wireless link is a schedule and a power budget. BLE schedules connection
events at a fixed interval, lets the peripheral skip a bounded number, and
supervises the link with a timeout above twice the worst-case latency. The
worst case is \((L+1)T_{\text{ci}}\); application throughput is ATT payload
divided by the interval; packet time is on-air size divided by PHY rate. The
three numbers are independent, and fixing one without checking the others is
only half engineered.

LoRa spends airtime in proportion to \(2^{SF}/BW\) and the payload symbol
count. Airtime, not payload size, determines the duty-cycle interval and the
maximum uplink rate. ADR can change the spreading factor without changing the
payload, so the budget must be recomputed after every data-rate change. The
link budget adds transmit power, antenna gains, cable loss, path loss,
sensitivity, and fade margin; maximum range is where the sum still closes. The
code makes those budgets executable: `BleLinkScheduler` rejects a deadline miss
and an illegal timeout, `LoRaWanMac` rejects an invalid PHY and a duty-cycle
violation, and `LinkBudget` rejects a link that cannot close. The host test
pins the boundaries, including the 45 ms failure that started the chapter.

### Exercises

#### Exercise 1 — Connection Interval From the Deadline

A BLE vibration sensor must deliver a notification within 120 ms. It uses a
30 ms connection interval, 247-byte ATT MTU, one packet per event, and the 1M
PHY. Compute worst-case latency at latency zero and four, the largest legal
latency, the minimum supervision timeout on the 10 ms grid, and application
throughput. Repeat the latency and supervision calculation for a 100 ms
deadline at the original 45 ms interval and state which configuration you would
deploy.

#### Exercise 2 — Time on Air Across Spreading Factors

A 24-byte uplink uses CR 4/6, eight preamble symbols, explicit header, CRC on,
and 125 kHz. Compute symbol time, payload symbol count, and time on air for
SF7, SF9, and SF12. Repeat for SF9 at 250 kHz. Compute the ratio between SF12
and SF7 airtime and decide which configurations fit a 60 s report under a
1 percent duty cycle. State the effect of low-data-rate optimization on each
row.

#### Exercise 3 — Duty Cycle and Uplink Budget

An EU868 tank transmitter sends a 20-byte uplink at SF9 and 125 kHz with CR
4/5, eight preamble symbols, explicit header, and CRC on. Compute time on air,
the minimum interval at 1 percent duty cycle, maximum uplinks per hour, and
airtime used by one report every ten minutes. Repeat for a 51-byte payload and
decide whether a 60 s interval is legal. How many 20-byte frames fit in the
daily 1 percent budget?

#### Exercise 4 — Link Budget and Maximum Range

A LoRa gateway receives a 14 dBm transmitter through 2 dBi antennas, 1 dB cable
loss, and −129 dBm sensitivity at SF9. Fade margin is 10 dB, reference loss at
one metre is 31 dB, and the path-loss exponent is 2.75. Compute the power
budget above reference, maximum range, and range at a 3.5 exponent. Repeat for
BLE with 0 dBm, 0 dBi antennas, −95 dBm sensitivity, 10 dB fade margin, 40 dB
reference loss, and \(n=2.5\). Finally compute the LoRa range after a 6 dB wall
loss and state whether the 10 km requirement closes.

#### Exercise 5 — Debugging a Latency Regression

A host test uses a 30 ms interval, slave latency four, and a 140 ms deadline.
The implementation computes `worst_case_latency_us()` as
`slave_latency * connection_interval_us()`, so the test sees 120 ms and passes.
The supervision timeout is 250 ms. Identify the off-by-one error, compute the
correct worst-case latency and largest legal latency, find the minimum
supervision timeout on the 10 ms grid, and state what happens to throughput
when the latency is corrected. Describe the regression check that would have
caught the defect and the error value the validator should return.

### Connections

Chapter 5's timer supplies the tick that anchors a connection event; this
chapter turns that tick into a deadline budget. Chapter 8's response-time
analysis gives the sensor task its 100 ms deadline; wireless latency is one
term in that analysis. Chapter 10's MISRA discipline is why the scheduler and
MAC return `Expected` instead of a sentinel. Chapter 11's bit-time budget is
the wired analogue of the airtime budget: both allocate a fixed resource to a
chain of consumers and fail at the worst corner.

Chapter 17's secure bootloader supplies the key-storage and image-
authentication patterns a LoRaWAN OTAA implementation needs; the join exchange
is also an airtime cost in this chapter's budget. Chapter 18's UART framing
reappears in the gateway, and Chapter 22's low-speed fieldbuses are the wired
alternative when a wireless deadline cannot be met. Chapter 28's PTP discipline
is the reference for timestamping a wireless arrival, and Chapter 35's
black-channel safety analysis decides whether a missed wireless deadline is a
safe failure or a hazardous one.
Chapter 37 aggregates both radios into a gateway and digital twin, where these
latency and duty-cycle numbers become the published contract. Appendix D
compares the wireless options with the wired buses on the same axes.