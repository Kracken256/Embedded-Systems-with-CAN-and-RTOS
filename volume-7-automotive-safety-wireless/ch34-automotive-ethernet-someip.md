## Automotive Ethernet, SOME/IP

::: {.chaptermeta}
Chapter 34 of 37 · Volume VII · test_ch34
:::

An automotive Ethernet link is a negotiation between a transmitter that cannot
hear itself and a receiver that must hear nothing else. The transmitter drives a
ternary symbol onto a single twisted pair; a fraction comes back as an echo a
few tens of nanoseconds later. The receiver subtracts it with a filter whose
coefficients were learned from the cable in front of it. Change the cable and
the learned filter becomes a lie. The layers above inherit the consequences: a
service offer that expires before discovery, a SOME/IP length field that
disagrees with its payload, a DoIP request routed to an ECU that never
authorized the tester. On a vehicle they arrive together, so this chapter treats
them as one problem.

::: {.patterncard title="Core invariant"}
An automotive Ethernet link is valid only when four conditions hold at once:
the PAM3 echo canceller has converged on the installed harness, every SOME/IP
header length equals the payload length plus eight, every service-discovery
offer has a TTL that covers the offers that may be lost, and a DoIP diagnostic
message is routed only after routing activation has succeeded for that tester.
:::

### Learning Objectives

After this chapter you can:

1. Compute the PAM3 symbol rate, symbol period, and Nyquist frequency of
   100BASE-T1 and 1000BASE-T1 from their payload rates and coding layers.
2. Size an echo canceller from the harness round-trip delay, and predict the
   training symbols required to reach a stated residual attenuation.
3. Encode and decode the 16-byte SOME/IP header, enforce its length field, and
   serialize a big-endian payload with the alignment rules the protocol
   requires.
4. Explain the SOME/IP-SD entry format, TTL semantics, and the initial-wait,
   repetition, and main phases, and compute a discovery budget.
5. Implement a DoIP routing-activation state machine, route a diagnostic
   message by logical address, and check the result against the UDS latency
   budget.

### The Problem

#### The scene: Regensburg, 14 March 2025

At 03:47 on 14 March 2025, end-of-line cell 7 at Nordring Fahrzeugtechnik in
Regensburg started a pre-production K2 vehicle. Its rear-view camera, CAM-R1,
connected to the ADAS domain controller over 100BASE-T1. The camera had passed a
bench test with a 5.0 m cable; the vehicle harness was 11.2 m and ran beside the
traction inverter.

At 03:47:12 the camera reported link up, then no frames for 1.8 s; the domain
controller marked the service unavailable and the cycle repeated. The DoIP
tester at 0x0E00 could open TCP to the camera ECU at 0x1A03, but every routing
activation timed out. The line stopped with three vehicles showing the same
signature: the bench profile stored echo-canceller coefficients learned on the
5.0 m cable, and the vehicle build reused them unchanged.

#### The mechanism: a filter that learned the wrong cable

The 5.0 m bench cable has a 50 ns round trip at 2.0 × 10^8 m/s. At the 15 ns
symbol period of 100BASE-T1 the echo arrives four symbols after transmission,
and an eight-tap filter, taps zero through seven, covers it with room to spare.
The 11.2 m harness has a 112 ns round trip, 7.5 symbol periods, and its
connectors add later reflections. The same eight-tap filter has no coefficient
at tap eight. The residual measured 17 least-significant bits against a
convergence threshold of 4.

The PHY behaved correctly: it declared the canceller unconverged, dropped the
link, and retrained. The failure was training policy. Because the
vehicle build loaded the bench profile, every retrain began from a filter too
short and biased toward the wrong channel, so the link flapped at 1.8 s
intervals. The camera's 1 s SD TTL expired during each gap; the domain
controller removed the service, and the next FindService missed the returning
offer. The DoIP activation request waited behind the same flapping link and
timed out after 2 s.

Three settings turned one analog mismatch into an outage: an eight-tap filter
trained on a five-metre cable, a one-second TTL, and a diagnostic path that
assumed a stable link. The repair was layered: 16 taps retrained at every
link-up, a 3 s TTL, and a DoIP state that reports failure instead of retrying
forever.

### The Solution

Four mechanisms, each at a different layer, enforce the invariant; none
substitutes for another.

The PHY mechanism is a filter long enough for the worst harness and a training
policy that never trusts stored coefficients across a harness change. Filter
length is round-trip delay divided by symbol period plus a connector margin.
Training runs at every link-up, and the residual is checked before the link is
usable. A stored profile may seed training only with the harness variant
identifier and a checksum.

The SOME/IP mechanism is arithmetic that cannot drift: the length field counts
the eight bytes after it plus the payload, so a 46-byte datagram carries 38. The
decoder checks length before any other field, and the encoder refuses a length
below eight; a failure is `AutoNetError::bad_length`, not a truncation or a
forward.

The service-discovery mechanism ties TTL to the offer schedule. Offers are
refreshed in place in a fixed-capacity table that errors rather than evicting
another ECU's entry, and TTL zero is a StopOffer. TTL covers at least three
cyclic intervals, so one or two lost frames do not remove a healthy service.

The DoIP mechanism is a stored state machine. A tester starts `closed`, moves to
`routing_requested` on its request, and reaches `activated` only when the ECU
accepts its logical address. Routing elsewhere returns
`AutoNetError::doip_activation`; an invalid activation type or unknown tester
address is a named fault, not a silent drop.

### Theoretical Foundations

#### One pair, two directions

100BASE-T1 and 1000BASE-T1 use one balanced twisted pair for full duplex.
Transmitter and receiver share the same two wires, so the receiver sees the
far-end signal, the near-end echo of its own transmitter, and reflections from
every connector and harness discontinuity. A hybrid separates the paths with
finite directivity; the echo canceller models the residual leak as a finite
impulse response filter and subtracts it sample by sample.

A two-pair PHY such as 100BASE-TX dedicates one pair per direction; a single-pair
PHY must cancel its own echo while recovering the far-end signal at a rate low
enough for automotive EMC. PAM3 carries more per symbol than NRZ and lowers the
radiated spectrum.

#### PAM3 and the coding layers

PAM3 uses three levels, -1, 0, +1. Two ternary symbols give nine pairs, enough
for three bits; eight are used. This is 3B/2T: three bits become two symbols,
1.5 bits per symbol.

100BASE-T1 adds a 4B/3B rate adaptation in front of the 3B/2T mapper. The MII
delivers four bits per 25 MHz clock; 4B/3B converts that to three bits per
33.33 MHz clock; 3B/2T converts each three-bit group to two PAM3 symbols at
66.67 MBd. A scrambler keeps data-dependent tones from concentrating the
spectrum: 66.67 MBd × 1.5 bit/symbol = 100 Mbit/s.

1000BASE-T1 keeps the PAM3 alphabet and 3B/2T mapper at 750 MBd, adding an
80B/81B block code, a Reed-Solomon (450,406) FEC code, and a scrambler. Those
layers consume overhead, so the payload ratio is four bits per three symbols:
750 MBd × 4/3 = 1000 Mbit/s. Calling the line code "4B/3T" is shorthand; it
remains 3B/2T, and 4/3 is the payload-to-symbol ratio after block and FEC. The
distinction matters when debugging, because a 3B/2T demapper error and an
RS-FEC uncorrectable block are different failures.

The Nyquist frequency is half the symbol rate: 33.33 MHz for 100BASE-T1 and
375 MHz for 1000BASE-T1. The higher figure tightens the channel specification and
forces the canceller to span more symbols for the same cable.

#### The echo path

The echo is not one reflection. The hybrid leaks a fraction of the transmitted
symbol into the receiver; the far end reflects it after a round trip; connectors
and branches add reflections in between. The impulse response is longer than the
round-trip delay, and its coefficients depend on cable, connectors, temperature,
and termination.

An adaptive filter with N taps and step size µ updates each coefficient from the
residual error and the delayed transmitted symbol. Large µ converges quickly but
leaves a larger steady-state residual; small µ converges slowly to a smaller
one. The residual is compared with a threshold after a training window; if it is
not met the link must not be usable, because an unconverged canceller produces
bit errors the upper layers see as random frame loss.

The coefficients are a property of the installed channel, not the PHY part
number. A bench cable and a vehicle harness are different channels even when
both are compliant, so shipping bench coefficients is the embedded equivalent of
calibrating for the wrong sensor.

#### SOME/IP on the wire

SOME/IP is an automotive remote procedure call protocol. A message is a fixed
16-byte header followed by a payload whose layout the service interface defines;
all multi-byte fields are big-endian. The header carries service and method,
message length, client and session identifiers, protocol and interface versions,
message type, and return code.

The length field most often breaks interoperability. It counts the bytes after
itself: the request ID (four bytes), protocol version, interface version,
message type, return code (four more), and the payload. Its minimum is eight;
the datagram is length plus eight. A receiver that treats it as the datagram
length rejects valid messages or merges two; the decoder checks the total length
before the service or method identifiers.

SOME/IP serialization is not C structure layout. A `uint16` is two bytes
big-endian; a `uint32` is four; a string is a 32-bit length including the
terminating zero, followed by the UTF-8 bytes and the zero; an array is a 32-bit
element count followed by the elements. Multi-byte fields are aligned to their
own size within the payload. The writer makes alignment explicit because
compiler padding would not match the wire.

#### SOME/IP-SD

Service discovery runs over UDP port 30490. A discovery message is a SOME/IP
message with service ID 0xFFFF and method ID 0x8100. Its payload starts with a
flags byte and three reserved bytes, then an array of 16-byte entries and an
array of options. Entry types are FindService, OfferService, and the two
SubscribeEventgroup forms.

An OfferService entry names the service, instance, major and minor versions, and
a TTL in seconds. TTL is 24 bits, maximum 16,777,215 seconds. Zero is not an
offer with no lifetime; it is a StopOffer that tells clients to remove the
service immediately.

The offer schedule has three phases. After link-up the server waits a random time
between an initial minimum and maximum, so the subnet does not answer in one
burst. It then sends a few repetitions with a delay that doubles each time, up
to a repetition maximum, and settles into the cyclic main phase. A client that
starts during the repetition phase discovers quickly; one that starts during the
main phase waits at most one cyclic interval. TTL must cover the worst case in
which a client misses messages.

#### DoIP

DoIP, ISO 13400-2, carries diagnostic communication over IP. The transport is TCP
or UDP port 13400, and every message starts with an 8-byte header: protocol
version, its bitwise inverse, payload type, and payload length. The inverse byte
is a cheap framing check: the version bytes must be complements, so a coincidental
TCP stream is unlikely to parse as DoIP.

Routing activation is the authorization step. The tester sends a request with
its source logical address and an activation type. The ECU checks that the
tester is in the tester range, that the activation type is known, and that the
tester may reach the target entity, then answers with tester address, entity
address, and a response code. Only then may the tester send diagnostics. A
diagnostic message carries source address, target address, and a UDS payload;
the DoIP entity routes by logical address, not TCP connection identity.

Address ranges are fixed. Testers occupy 0x0E00–0x0EFF, ECUs 0x1000–0xDFFF, and
functional addresses 0xE000–0xE3FF. An ECU that accepts a diagnostic message
from a source that never activated a route has confused authorization with
connectivity.

### Mathematical Derivation

#### PAM3 symbol rate and symbol period

Payload rate and symbol rate are related by bits per group and symbols per
group:

$$
R_s = \frac{m}{n} R_b, \qquad T_s = \frac{1}{R_s}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(R_b\) | payload bit rate | bit/s |
| \(R_s\) | PAM3 symbol rate | symbol/s |
| \(m\) | symbols per coded group | symbol |
| \(n\) | payload bits per coded group | bit |
| \(T_s\) | symbol period | s |

For 100BASE-T1, \(m = 2\), \(n = 3\), and \(R_b = 100 \times 10^6\) bit/s:
\(R_s = (2/3)(100 \times 10^6) = 66.67 \times 10^6\) symbol/s and
\(T_s = 15\) ns. For 1000BASE-T1, the effective payload group is four bits per
three symbols, so \(R_s = (3/4)(1000 \times 10^6) = 750 \times 10^6\) symbol/s
and \(T_s = 1.333\) ns. The Nyquist frequency is \(R_s/2\): 33.33 MHz and
375 MHz respectively.

#### Reach from the insertion-loss budget

The 15 m reach of 100BASE-T1 is an allocation of channel loss at the Nyquist
frequency, not a round number. The whole-channel insertion loss limit at 33 MHz
is 4.9 dB; the cable contributes 0.31 dB/m; connectors and joints consume a fixed
allowance:

$$
L_{\max} = \frac{A_{\text{IL}} - A_{\text{conn}}}{\alpha_{33}}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L_{\max}\) | maximum channel length | m |
| \(A_{\text{IL}}\) | insertion-loss limit at 33 MHz | dB |
| \(A_{\text{conn}}\) | connector and joint allowance | dB |
| \(\alpha_{33}\) | cable attenuation at 33 MHz | dB/m |

Substituting \(A_{\text{IL}} = 4.9\) dB, \(A_{\text{conn}} = 0.25\) dB, and
\(\alpha_{33} = 0.31\) dB/m gives
\(L_{\max} = 4.65/0.31 = 15.0\) m. At 66 MHz the limit is 7.2 dB and the loss
0.45 dB/m, giving 15.4 m, but the 33 MHz figure binds because it is nearest the
Nyquist frequency. Temperature, aging, and connector variation consume the rest
of the margin, so 15 m is a limit, not a target.

#### Echo span and filter length

The echo returns after a round trip. Its span in symbols is the round-trip delay
divided by the symbol period, rounded up, plus a connector-reflection margin:

$$
t_e = \frac{2L}{v}, \qquad N \ge \left\lceil \frac{t_e}{T_s} \right\rceil + N_m
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L\) | harness length | m |
| \(v\) | propagation velocity | m/s |
| \(t_e\) | echo round-trip delay | s |
| \(T_s\) | symbol period | s |
| \(N\) | filter length | tap |
| \(N_m\) | reflection margin | tap |

At \(L = 15\) m and \(v = 1.8 \times 10^8\) m/s, \(t_e = 166.7\) ns. At
\(T_s = 15\) ns this is 11.1 symbol periods, so a 16-tap filter covers the echo
with a four-tap margin. At \(T_s = 1.333\) ns the same harness spans 125 symbol
periods, so a 160-tap filter provides the same margin. The channel model uses
\(v = 2.0 \times 10^8\) m/s for round numbers; the measured channel is nearer
\(1.8 \times 10^8\) m/s, which only raises the tap count and is the safe
direction.

#### LMS training budget

Each coefficient updates from the residual and the delayed reference symbol. A
conservative sizing rule treats each of the N taps as an
independent first-order loop updated once per symbol, so the coefficient error
falls by a factor of approximately \(1 - \mu\) every N symbols. Setting the
residual ratio to \(10^{-A/20}\) gives:

$$
n \ge \frac{N A \ln 10}{20 \mu}, \qquad \mu = \frac{\text{step}_{Q10}}{1024}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(n\) | training symbols | symbol |
| \(N\) | filter length | tap |
| \(A\) | residual attenuation | dB |
| \(\mu\) | LMS step size | 1 |
| \(\text{step}_{Q10}\) | Q10 step register value | 1 |

For \(N = 32\), \(A = 40\) dB, and \(\mu = 64/1024 = 1/16\):
\(n = 32 \times 40 \times 2.3026 / (20 \times 0.0625) = 2357.8\), rounded up
to 2358 symbols. The implementation's \(\ln 10 / 20 \approx 0.115\) reports 2356, inside the
model's error. At 66.67 MBd, 2356 symbols take 35.3 µs; at 750 MBd, 3.14 µs, so
training is short against a 1 s discovery interval and a correctly sized filter
can retrain during link-up without a service outage.

#### SOME/IP length arithmetic

The length field and the datagram size differ by the eight bytes that precede
the length field's count:

$$
L_{\text{wire}} = 8 + P, \qquad N_{\text{datagram}} = 16 + P = L_{\text{wire}} + 8
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L_{\text{wire}}\) | SOME/IP length field | byte |
| \(P\) | payload length | byte |
| \(N_{\text{datagram}}\) | complete SOME/IP message length | byte |

For a 30-byte payload, \(L_{\text{wire}} = 38\) and
\(N_{\text{datagram}} = 46\). The minimum legal length is 8: an empty payload
and a 16-byte datagram. A receiver that sees 38 in a 47-byte datagram must
reject it with `bad_length`; the extra byte would otherwise start the next
message.

#### SOME/IP-SD discovery and TTL

The worst-case discovery time from server start is the initial wait plus the
sum of the repetition delays plus processing and network delay:

$$
T_{\text{disc}} = T_{\text{init,max}} + T_{\text{rep}} \sum_{i=0}^{R-1} 2^i + T_{\text{proc}} + T_{\text{net}}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{disc}}\) | worst-case discovery time | ms |
| \(T_{\text{init,max}}\) | maximum initial wait | ms |
| \(T_{\text{rep}}\) | repetition base delay | ms |
| \(R\) | number of repetitions | count |
| \(T_{\text{proc}}\) | receiver processing time | ms |
| \(T_{\text{net}}\) | network transit time | ms |

With \(T_{\text{init,max}} = 100\) ms, \(T_{\text{rep}} = 30\) ms, \(R = 3\),
\(T_{\text{proc}} = 1\) ms, and \(T_{\text{net}} = 0.2\) ms:
\(T_{\text{disc}} = 100 + 30(1 + 2 + 4) + 1 + 0.2 = 311.2\) ms. The TTL policy
follows from the cyclic interval:

$$
TTL \ge k T_{\text{cyclic}}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(TTL\) | offer time to live | s |
| \(k\) | number of tolerated missed offers | count |
| \(T_{\text{cyclic}}\) | cyclic offer interval | s |

For \(k = 3\) and \(T_{\text{cyclic}} = 1\) s, the TTL must be at least 3 s. A
1 s TTL expires exactly when the next offer is due, so one lost offer removes
the service; 3 s survives two. The 24-bit field represents this comfortably,
but the policy must be explicit because many stacks default to one interval.

#### DoIP frame and activation latency

Wire time is header plus payload, times eight bits per byte, divided by link
rate. Activation adds two routing-processing times; a diagnostic exchange adds
the ECU's UDS processing time:

$$
t_{\text{frame}} = \frac{8(N_h + N_p)}{R_b}, \qquad
t_{\text{act}} = t_{\text{frame,req}} + t_{\text{frame,res}} + 2 t_{\text{route}}, \qquad
t_{\text{diag}} = 2 t_{\text{frame}} + t_{\text{ECU}}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{\text{frame}}\) | time on the wire for one DoIP message | s |
| \(N_h\) | DoIP header length, 8 | byte |
| \(N_p\) | payload length | byte |
| \(R_b\) | link bit rate | bit/s |
| \(t_{\text{act}}\) | routing activation round trip | s |
| \(t_{\text{route}}\) | routing processing time per direction | s |
| \(t_{\text{diag}}\) | diagnostic round trip | s |
| \(t_{\text{ECU}}\) | ECU UDS processing time | s |

At 100 Mbit/s a 64-byte diagnostic payload has
\(t_{\text{frame}} = 8(8 + 64)/100 \times 10^6 = 5.76\) µs. A routing activation
with an 11-byte request and a 13-byte response takes
\(1.52 + 1.68 + 2(500) = 1003.2\) µs, and a diagnostic round trip with 64-byte
request and response takes \(5.76 + 5.76 + 50{,}000 = 50{,}011.52\) µs. The
UDS P2 timer is 50 ms, so wire time is negligible and ECU processing dominates;
even a slow exchange fits many times inside the 2 s tester-present period. At
1 Gbit/s the frame time falls to 0.576 µs, but the 50 ms ECU term is unchanged,
so the budget does not improve tenfold.

### Pattern Recognition

| Cue in the statement | What it points at |
|:--|:--|
| A link passes on a short bench cable and fails on the vehicle harness | Echo span exceeds the filter length; resize the filter and retrain at link-up |
| A SOME/IP receiver reports two messages glued together | The length field is payload plus eight, not the total datagram length |
| A service disappears for about one second and then returns | The SD TTL is too short for the offer interval; use at least three cyclic intervals |
| The tester can open TCP but UDS requests time out | DoIP routing activation has not been accepted; check the state machine |
| A 1000BASE-T1 link needs a different training profile from 100BASE-T1 | The symbol rate and echo span differ by more than a decade; size each PHY separately |
| A diagnostic request reaches the wrong ECU | The route table or target-address check is missing; reject unknown targets |
| Echo residual spikes after a harness repair | Stored coefficients describe the old channel; discard them and retrain |

### Structured Diagrams

#### SOME/IP-SD offer schedule

The server starts at t = 0. The initial wait is drawn from the inclusive
interval [10, 100] ms. Three repetitions follow at 30, 60, and 120 ms, and the
main phase then offers every 1000 ms. The sample points mark the offer
transmissions.

```text
server start
  |<---- initial wait: 10 to 100 ms ---->|
  |                                       | offer 1
  |<---- 30 ms ---->| offer 2
  |<---- 60 ms ---->| offer 3
  |<---- 120 ms ---->| offer 4
  |<---- main phase: 1000 ms ---->| offer 5
  ▼                 ▼       ▼      ▼              ▼
 t=0              t=100   t=130  t=190          t=310
```

The worst-case time to reach the main phase is 310 ms with these values. The
diagram is not to scale; the vertical marks are the sample points, not clock
edges.

#### DoIP activation and diagnostic routing

The tester must complete the activation handshake before the first diagnostic
message. The ECU stores the tester address from the accepted activation; a
diagnostic message from a different source is rejected even if its TCP
connection is valid.

```text
tester 0x0E00                              ECU 0x1001
     |                                          |
     | TCP connect ---------------------------> |
     | routing activation request -------------> |  src=0x0E00, type=0x00
     | <------------- routing activation resp.  |  code=0x10, entity=0x1001
     | diagnostic message 0x8001 --------------> |  src=0x0E00, target=0x1001
     | <------------- diagnostic ack 0x8002     |
     ▼                                          ▼
   activated                                  routed
```

The state machine is deliberately small. `routing_requested` is the state in
which the request has been sent but no accepted response has arrived; a
rejection returns the machine to `closed`, and an invalid activation type parks
it in `fault`.

```text
             activation request
  closed ---------------------------> routing_requested
    ^                                      |
    |                                      | accepted
    |        rejected                      v
    +---------------------------------- activated
    |
    | reset
    +---------------------------------- fault
                                           ^
                                           | invalid type or unknown route
```

#### SOME/IP header layout

Bit offsets are counted from the first byte of the header. All multi-byte
fields are big-endian.

| Bits | Field | Reset | Access | Description |
|:--|:--|:--|:--|:--|
| 0..15 | Service ID | 0x0000 | R/W | Service being called |
| 16..31 | Method ID | 0x0000 | R/W | Method or event within the service |
| 32..63 | Length | 0x00000008 | R/W | Bytes after this field, including the eight header bytes and the payload |
| 64..79 | Client ID | 0x0000 | R/W | Client instance identifier |
| 80..95 | Session ID | 0x0000 | R/W | Request/response correlation |
| 96..103 | Protocol version | 0x01 | R/W | SOME/IP protocol version |
| 104..111 | Interface version | 0x01 | R/W | Service interface version |
| 112..119 | Message type | 0x00 | R/W | Request, response, notification, or error |
| 120..127 | Return code | 0x00 | R/W | 0x00 for success |

#### SOME/IP-SD entry layout

| Bits | Field | Reset | Access | Description |
|:--|:--|:--|:--|:--|
| 0..7 | Entry type | 0x01 | R/W | FindService, OfferService, subscribe, or subscribe ack |
| 8..15 | First option run | 0x00 | R/W | Index of the first options run |
| 16..23 | Second option run | 0x00 | R/W | Index of the second options run |
| 24..27 | Options count | 0x0 | R/W | Number of options in the entry |
| 28..31 | Reserved | 0x0 | RO | Transmitted as zero |
| 32..47 | Service ID | 0x0000 | R/W | Offered or requested service |
| 48..63 | Instance ID | 0x0000 | R/W | Service instance, 0xFFFF for wildcard |
| 64..71 | Major version | 0x01 | R/W | Major interface version |
| 72..95 | TTL | 0x000000 | R/W | Lifetime in seconds; zero means StopOffer |
| 96..127 | Minor version | 0x00000000 | R/W | Minor interface version |

#### DoIP header layout

| Bits | Field | Reset | Access | Description |
|:--|:--|:--|:--|:--|
| 0..7 | Protocol version | 0x03 | R/W | 0x02 for ISO 13400-2:2012, 0x03 for 2019 |
| 8..15 | Inverse version | 0xFC | R/W | Protocol version XOR 0xFF |
| 16..31 | Payload type | 0x0000 | R/W | 0x8001 diagnostic message, 0x0005 activation request |
| 32..63 | Payload length | 0x00000000 | R/W | Bytes following the header |

### Implementation

The header in `code/include/auto_net/ch34_someip_doip.hpp` is the executable
form of the invariants. `SomeIpHeader` is exactly 16 bytes: two 16-bit
identifiers, a 32-bit length, two more 16-bit identifiers, and four bytes.
`encode` validates length and protocol version before writing; `decode` checks
the datagram length against the length field before reading the service or
method. `SomeIpWriter` writes big-endian fields and explicit padding, never a C
structure, so compiler padding cannot leak onto the wire. `SomeIpSdTable`
refreshes an existing service/instance pair in place and returns `sd_entry` when
a new pair would exceed capacity. `DoIpEngine` stores an explicit `DoIpState` and
a fixed route table; `route` rejects any message before `activated` or from a
source other than the activated tester. `Pam3Echo` is a 160-tap integer LMS
filter; `converged` requires a full training window and a residual at or below
the threshold.

Footprint: `SomeIpHeader` 16 bytes, `SomeIpSdEntry` 20 with ABI padding but 16
encoded, `DoIpEngine<8>` under 64, and `Pam3Echo` about 1.3 KiB for two 160-entry
`i32` arrays. Header encode/decode and DoIP routing touch fixed fields; SD
lookup and DoIP activation scan at most C entries; the echo filter performs one
multiply-accumulate per tap per symbol. That is why the canceller belongs in the
PHY's DSP, not the application core: 160 taps at 66.67 MBd is 10.7 billion
multiply-accumulate operations per second, and 120 billion at 750 MBd. The C++
class is a bit-exact reference for the training supervisor, not a PHY
replacement.

MISRA C++:2023 intent shows in the explicit conversions, fixed-capacity arrays,
no heap allocation, `enum class` state, and `Expected` returns. The wire encoding
never uses `reinterpret_cast` or a union; it writes named fields at named
offsets. The one deviation is integer division in the LMS update and rate
helpers, which truncates toward zero; the truncation is documented and pinned by
the test. The ring index uses modulo on `usize`, safe for the small fixed tap
counts.

`SomeIpHeader::check` reports the first failing field in wire order, and `decode`
validates the length against the datagram before trusting anything else: `N`
bytes must carry `length == N - 8`, so two glued messages are not accepted as
one.

```cpp
@@EXCERPT:code/include/auto_net/ch34_someip_doip.hpp:164:231@@
```

`SomeIpSdTable::offer` replaces an existing pair, refuses a StopOffer as an
offer, refuses TTL zero, and refuses a new pair when the fixed table is full. It
returns the index so the caller can withdraw by identity rather than by a copied
entry.

```cpp
@@EXCERPT:code/include/auto_net/ch34_someip_doip.hpp:459:483@@
```

The SD timing is a doubling sequence clamped to the maximum: 30, 60, 120 ms,
a 210 ms repetition phase, and a 310 ms time to the main phase. The initial
wait takes a caller-supplied draw so a test vector and a hardware RNG follow
the same path.

```cpp
@@EXCERPT:code/include/auto_net/ch34_someip_doip.hpp:566:600@@
```

A DoIP header carries its own complement, so a byte-order mistake is detected
without a checksum. The payload length must account for the entire datagram,
and an unknown payload type is `bad_message_type`, not a version error.

```cpp
@@EXCERPT:code/include/auto_net/ch34_someip_doip.hpp:975:1033@@
```

The echo canceller is integer LMS with a Q10 step. It scores convergence only
after one full tap window and only when the last residual is at or below the
threshold; a harness change raises the residual and clears the flag, so a stale
coefficient set cannot pass `validate`.

```cpp
@@EXCERPT:code/include/auto_net/ch34_someip_doip.hpp:767:797@@
```

A 46-byte RPC datagram (16-byte header, 30-byte payload) round-trips its
service, method, client, session, and return code; a second service ID proves
nothing is hard-coded. A one-byte length change, a version of 2, and an unknown
message type must each produce their own error.

```cpp
@@EXCERPT:code/tests/test_ch34.cpp:58:88@@
```

```cpp
@@EXCERPT:code/tests/test_ch34.cpp:110:135@@
```

DoIP activation is a one-way door: a valid tester on a configured route is
accepted with the ECU address, and a second activation on the same engine is
`doip_activation` rather than a re-route.

```cpp
@@EXCERPT:code/tests/test_ch34.cpp:373:402@@
```

The echo test trains 8 taps on a 4,096-symbol LCG sequence, requires a residual
of at most 4 and at least one full window, then changes the harness gain and
requires the residual to jump and `converged()` to fall.

```cpp
@@EXCERPT:code/tests/test_ch34.cpp:560:588@@
```

### Lab 1 — Guided

**Size the PAM3 link and the echo canceller.** Work the arithmetic, then confirm
it with the header's helpers.

1. Compute \(R_s\) and \(T_s\) for 100BASE-T1 using \(m = 2\), \(n = 3\), and
   \(R_b = 100\) Mbit/s. Record the Nyquist frequency.
2. Repeat for 1000BASE-T1 using the effective payload ratio \(m = 3\),
   \(n = 4\), and \(R_b = 1000\) Mbit/s.
3. Use \(A_{\text{IL}} = 4.9\) dB, \(A_{\text{conn}} = 0.25\) dB, and
   \(\alpha_{33} = 0.31\) dB/m to compute the 15 m reach. Explain why 66 MHz
   gives a longer result but does not control the design.
4. For \(L = 5\), 11.2, and 15 m with \(v = 2.0 \times 10^8\) m/s, compute the
   echo delay in nanoseconds and the number of 15 ns symbol periods. Compare
   the 11.2 m result with the eight-tap filter in the Regensburg failure.
5. Run the test's `Pam3Channel` checks: 5 m gives four symbol periods, 11 m gives
   eight. Compute the 1000BASE-T1 tap count at 15 m and explain why the header
   reserves 160 taps.

### Lab 2 — Independent

**Serialize and decode a SOME/IP RPC.** Build the test's 30-byte payload and
prove every offset by hand.

1. Construct a request with service ID 0x1234, method ID 0x0001, client ID
   0x0100, and session ID 0x0001. Set the length to 38 and the message type to
   request.
2. Write a `uint16` speed of 250, align to four bytes, write a `uint32`
   odometer of 0x00012345, and write the 17-character VIN
   `1HGCM82633A004352` as a SOME/IP string.
3. Verify the payload is 30 bytes and the datagram is 46 bytes. Check the
   offsets: speed at 0, padding at 2, odometer at 4, string length at 8, VIN at
   12, and the terminating zero at 29.
4. Decode the header and confirm service, method, length, client, session, and
   message type. Corrupt byte 7 and byte 12 separately and record the exact
   `AutoNetError` values.
5. Repeat with service ID 0x5678 and method ID 0x0042; explain why this proves
   the parser is not hard-coded.

### Lab 3 — Challenge

**Route a DoIP diagnostic session and survive a stale activation.** The goal is
a state trace that fails when authorization is skipped, not a happy-path
printout.

1. Add a route for tester 0x0E00 to ECU 0x1001. Attempt to add a route whose
   tester address is in the ECU range and record the error.
2. Activate the tester with the default activation type. Confirm the response
   code 0x10, the entity address 0x1001, and the engine state `activated`.
3. Send a diagnostic message with source 0x0E00 and target 0x1001. Confirm the
   routed payload length and the source/target addresses.
4. Inject three faults in turn: a diagnostic message before activation, a
   message from source 0x0E01, and a message to target 0x1002. Record the exact
   error for each and explain which check rejected it.
5. Reset the engine, reactivate, and send an unknown activation type. Confirm
   that the state is `fault` and that only `reset()` returns it to `closed`.
6. Compute the activation and diagnostic latency at 100 Mbit/s and 1 Gbit/s
   using the budget in the header. State which term dominates and whether the
   2 s tester-present period leaves enough margin.

### Common Pitfalls

::: {.pitfall title="The bench cable is not the harness"}
Root cause: coefficients learned on a short bench cable are stored and reloaded
in the vehicle, where the echo arrives later and the filter is too short. Fix:
train at every link-up, size the filter for the worst harness, and store a
profile only with the harness variant identifier and a checksum.
:::

::: {.pitfall title="The length field is not the datagram length"}
Root cause: the SOME/IP length counts the bytes after itself, so it is the
payload plus eight, not the header plus payload. An off-by-eight decoder either
rejects valid messages or merges two messages. Fix: encode
\(L_{\text{wire}} = 8 + P\), decode \(N_{\text{datagram}} = L_{\text{wire}} + 8\),
and test both boundaries.
:::

::: {.pitfall title="The TTL is shorter than the offer period"}
Root cause: a TTL equal to the cyclic interval expires exactly when the next
offer is due, so one lost offer removes the service. Fix: use at least three
cyclic intervals, keep the TTL in the offer entry rather than in a global
constant, and send a TTL of zero only as an explicit StopOffer.
:::

::: {.pitfall title="Routing before activation"}
Root cause: a gateway forwards diagnostic messages by target address without
checking that the source tester completed routing activation. Fix: make the
state machine explicit, reject `route()` outside `activated`, check the source
against the activated tester, and the target against the route table or
functional range.
:::

### Chapter Summary

The invariant is layered because the failure is layered. A PAM3 link is valid
only when the echo canceller spans the installed harness and has converged on
it; a SOME/IP message only when its length field equals payload plus eight; a
service only when its TTL covers the offers that can be lost; a diagnostic
request only after DoIP routing activation. Regensburg needed all four: an
eight-tap filter on the wrong cable, a one-second TTL, and a diagnostic path
that treated TCP connectivity as authorization.

The takeaway: size the analog layer from the worst installed channel, then give
every upper layer an explicit, testable invariant. The header encodes the length
arithmetic, fixed-capacity service table, stored DoIP state, and integer LMS
rule that the chapter derives.

### Exercises

#### Exercise 1 — PAM3 rate, reach, and echo span

(a) Compute symbol rate, symbol period, and Nyquist frequency for both PHYs;
name the coding layers behind each.
(b) Derive the 15 m reach from 4.9 dB, 0.25 dB, and 0.31 dB/m; repeat at 66 MHz
with 7.2 dB and 0.45 dB/m and explain the difference.
(c) For 15 m at \(v = 1.8 \times 10^8\) m/s, compute echo delay and symbol
periods at both rates; how many taps with a 25 percent margin?
(d) Why can a filter sized for 100BASE-T1 not be reused for 1000BASE-T1 on the
same harness?

#### Exercise 2 — Decode a SOME/IP header from bytes

The first 16 bytes of a SOME/IP datagram are:

```text
12 34 00 01 00 00 00 26 01 00 00 01 01 01 00 00
```

The datagram is followed by 30 payload bytes.

(a) Identify the service ID, method ID, length, client ID, session ID, protocol
version, interface version, message type, and return code.
(b) Compute the total datagram length and verify that the length field is
consistent with the payload.
(c) What exact error does the decoder return if byte 7 is changed from 0x26 to
0x27? What if byte 12 is changed to 0x02?
(d) Re-encode the header and compare all 16 bytes with the input. Why is that
stronger than checking the service ID alone?

#### Exercise 3 — Extend the service table with a bounded find-all

`SomeIpSdTable::handle_find` returns the first matching offer; a diagnostic tool
sometimes needs every match.

(a) Design a `find_all` member that writes matching offers into a caller-owned
`std::span<SomeIpSdEntry>` and returns the number written, or
`AutoNetError::sd_entry` when the output span is too small. Keep the table
const and allocation-free.
(b) Define the wildcard rules for service ID and instance ID. Explain why
0xFFFF is a wildcard and 0x0000 is not a valid service ID.
(c) Show how the call site chooses the output capacity. What is the worst-case
number of matches for a table of capacity C?
(d) Give three tests: two matches, no match, and an output span one entry too
small; state each result.

#### Exercise 4 — Budget the discovery time and choose a TTL

A server uses an initial wait of 10 to 100 ms, a repetition base of 30 ms, three
repetitions, a cyclic offer interval of 1000 ms, 1 ms of receiver processing,
and 0.2 ms of network transit.

(a) Compute the worst-case discovery time from server start to the end of the
repetition phase.
(b) Compute the worst-case discovery time for a client that starts just after a
main-phase offer.
(c) Choose a TTL that tolerates two lost offers. What happens with a TTL of
1000 ms and one lost offer?
(d) Repeat (a) with an initial wait of 10 to 200 ms, four repetitions, and a
50 ms repetition base capped at 2400 ms. Does the main phase start sooner or
later than in the original schedule?

#### Exercise 5 — Trace and harden a DoIP activation

A tester at 0x0E00 activates a route to an ECU at 0x1001. The activation request
payload is 11 bytes and the response payload is 13 bytes. The link is
100 Mbit/s, each routing direction costs 500 µs, and the ECU's UDS processing
time is 50 ms. A diagnostic request and response each carry a 64-byte payload.

(a) Compute the activation round-trip time and the diagnostic round-trip time.
Which term dominates each budget?
(b) Repeat at 1 Gbit/s. Does the diagnostic budget improve by a factor of ten?
Explain.
(c) List three rejection paths for `activate()` and the exact `AutoNetError`
each returns. Include one path that moves the engine to `fault`.
(d) Design a test that fails if `route()` is called before `activate()`. State
the expected error and the state you assert after the rejected call.

### Connections

This chapter builds on Chapter 28, where the Ethernet MAC, PHY, and PTP layers
establish the link SOME/IP and DoIP use. Chapter 32 supplies the TSN scheduling a
mixed-criticality backbone needs when camera and diagnostic traffic share ports.
Chapter 33's FlexRay TDMA is the contrast: FlexRay schedules the bus, while
automotive Ethernet schedules queues and relies on the PHY's echo cancellation.

Forward, Chapter 35 carries the black-channel safety frame over the same
Ethernet infrastructure, so the invariants here become its transport
assumptions. Chapter 37 places SOME/IP and DoIP behind a protocol gateway and
digital twin, where fixed-capacity tables and explicit state machines make the
gateway testable. Appendix B maps the STM32 FDCAN registers; Appendix C contains
the worked solutions.