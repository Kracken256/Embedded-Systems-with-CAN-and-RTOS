### Chapter 34 — Automotive Ethernet, SOME/IP

#### Exercise 1 — PAM3 rate, reach, and echo span

**(a) Symbol rate and period.** The payload rate and the symbol rate are
related by the number of payload bits per coded group and the number of symbols
that carry the group:

$$
R_s = \frac{m}{n} R_b, \qquad T_s = \frac{1}{R_s}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(R_b\) | payload bit rate | bit/s |
| \(R_s\) | PAM3 symbol rate | symbol/s |
| \(m\) | symbols per coded group | symbol |
| \(n\) | payload bits per coded group | bit |
| \(T_s\) | symbol period | s |

For 100BASE-T1, \(m = 2\), \(n = 3\), and \(R_b = 100 \times 10^6\) bit/s:

$$
R_s = \frac{2}{3}\left(100 \times 10^6\right)
    = 66.67 \times 10^6\ \text{symbol/s},
\qquad
T_s = \frac{1}{66.67 \times 10^6} = 15\ \text{ns}.
$$

The Nyquist frequency is \(R_s/2 = 33.33\) MHz. The coding chain is 4B/3B
rate adaptation, 3B/2T mapping, and scrambling.

For 1000BASE-T1 the effective payload group is four bits per three symbols,
\(m = 3\) and \(n = 4\):

$$
R_s = \frac{3}{4}\left(1000 \times 10^6\right)
    = 750 \times 10^6\ \text{symbol/s},
\qquad
T_s = \frac{1}{750 \times 10^6} = 1.333\ \text{ns}.
$$

The Nyquist frequency is 375 MHz. The 4/3 ratio is the payload-to-symbol ratio
after the 80B/81B block code and the Reed-Solomon (450,406) FEC layer; the line
code itself remains 3B/2T.

**(b) Reach from the insertion-loss budget.** The maximum length is the
insertion-loss limit minus the connector allowance, divided by the cable
attenuation:

$$
L_{\max} = \frac{A_{\text{IL}} - A_{\text{conn}}}{\alpha}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L_{\max}\) | maximum channel length | m |
| \(A_{\text{IL}}\) | insertion-loss limit | dB |
| \(A_{\text{conn}}\) | connector and joint allowance | dB |
| \(\alpha\) | cable attenuation at the same frequency | dB/m |

At 33.33 MHz, \(A_{\text{IL}} = 4.9\) dB, \(A_{\text{conn}} = 0.25\) dB, and
\(\alpha = 0.31\) dB/m:

$$
L_{\max} = \frac{4.9 - 0.25}{0.31}
         = \frac{4.65}{0.31} = 15.0\ \text{m}.
$$

At 66.67 MHz, \(A_{\text{IL}} = 7.2\) dB and \(\alpha = 0.45\) dB/m:

$$
L_{\max} = \frac{7.2 - 0.25}{0.45}
         = \frac{6.95}{0.45} = 15.4\ \text{m}.
$$

The two specification points give nearly the same length; the 33 MHz result is
the shorter one and therefore the binding constraint. The standard rounds the
reach down to 15 m to leave margin for temperature, aging, and connector
variation.

**(c) Echo span.** The echo delay is the round trip divided by the propagation
velocity, and the span in symbols is that delay divided by the symbol period:

$$
t_e = \frac{2L}{v}, \qquad N = \left\lceil \frac{t_e}{T_s} \right\rceil.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L\) | harness length | m |
| \(v\) | propagation velocity | m/s |
| \(t_e\) | echo round-trip delay | s |
| \(T_s\) | symbol period | s |
| \(N\) | echo span in symbols | symbol |

With \(L = 15\) m and \(v = 1.8 \times 10^8\) m/s:

$$
t_e = \frac{2(15)}{1.8 \times 10^8}
    = 1.667 \times 10^{-7}\ \text{s} = 166.7\ \text{ns}.
$$

At 100BASE-T1, \(T_s = 15\) ns:

$$
N = \left\lceil \frac{166.7}{15} \right\rceil = \lceil 11.11 \rceil = 12.
$$

A 25 percent margin uses \(1.25 \times 11.11 = 13.89\), so 14 taps are
sufficient by the continuous-span rule; rounding the span first and then adding
a quarter gives 15. The chapter's 16-tap design covers either interpretation.

At 1000BASE-T1, \(T_s = 1.333\) ns:

$$
N = \left\lceil \frac{166.7}{1.333} \right\rceil = 125,
\qquad
1.25N = 156.25,
$$

so 157 taps are needed with the same margin. The header reserves 160 taps.

**(d) Why the filter cannot be reused.** The same 15 m harness spans 12 symbol
periods at 66.67 MBd and 125 at 750 MBd. A filter sized for 100BASE-T1 has
coefficients for only the first few nanoseconds of the echo; at 1000BASE-T1 the
echo tail lies far beyond its window. The higher Nyquist frequency also changes
the channel loss and the reflection shape, so both the length and the
coefficients must be recomputed for the gigabit PHY.

#### Exercise 2 — Decode a SOME/IP header from bytes

The header is 16 bytes, and the length field counts everything after itself.
The datagram size is therefore

$$
N_{\text{datagram}} = L_{\text{wire}} + 8.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(N_{\text{datagram}}\) | complete SOME/IP message length | byte |
| \(L_{\text{wire}}\) | value of the length field | byte |
| \(8\) | bytes from the length field to the end of the fixed header | byte |

**(a) Field decode.** Numbering the bytes from zero:

| Bytes | Field | Value |
|:--|:--|:--|
| 0..1 | Service ID | 0x1234 |
| 2..3 | Method ID | 0x0001 |
| 4..7 | Length | 0x00000026 = 38 |
| 8..9 | Client ID | 0x0100 |
| 10..11 | Session ID | 0x0001 |
| 12 | Protocol version | 0x01 |
| 13 | Interface version | 0x01 |
| 14 | Message type | 0x00, request |
| 15 | Return code | 0x00, success |

**(b) Length check.** The length field is 38:

$$
N_{\text{datagram}} = 38 + 8 = 46\ \text{bytes}.
$$

The payload is \(38 - 8 = 30\) bytes, which matches the 30 bytes that follow the
header. The header is internally consistent.

**(c) Corrupted bytes.** Byte 7 is the least-significant byte of the length
field. Changing 0x26 to 0x27 makes the length 39, so the decoder expects
\(39 + 8 = 47\) bytes and receives 46. The length check fails first and returns
`AutoNetError::bad_length`.

Byte 12 is the protocol version. Changing 0x01 to 0x02 leaves the length
consistent, so the length check passes; the version check then fails and returns
`AutoNetError::bad_version`. The order matters: a frame with both faults reports
`bad_length`, because the decoder refuses to trust any field until the framing
is correct.

**(d) Re-encode and compare.** Encoding the decoded header must reproduce all
16 bytes:

```text
12 34 00 01 00 00 00 26 01 00 00 01 01 01 00 00
```

A service-ID-only check passes even if the method, length, client, session,
versions, message type, or return code is written at the wrong offset or in the
wrong byte order. The byte-for-byte comparison exercises every field and the
padding-free layout, so it is the stronger test.

#### Exercise 3 — Extend the service table with a bounded find-all

The match set for a FindService query is defined by the wildcard predicate:

$$
M(q) = \left\{\, e \in T \;\middle|\;
\begin{array}{l}
(q_s = \text{0xFFFF} \lor q_s = e_s) \\
\land (q_i = \text{0xFFFF} \lor q_i = e_i)
\end{array}
\right\},
\qquad N = |M(q)|.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(M(q)\) | set of offers matching query \(q\) | entry |
| \(T\) | table contents | entry |
| \(q_s\) | query service ID | 1 |
| \(q_i\) | query instance ID | 1 |
| \(e_s\) | offer service ID | 1 |
| \(e_i\) | offer instance ID | 1 |
| \(N\) | number of matches | entry |

**(a) Bounded `find_all`.** The member validates the query, counts matches,
checks the output capacity, and only then copies. The two-pass form leaves the
caller's buffer untouched on failure:

```cpp
template <usize Capacity>
[[nodiscard]] constexpr Expected<usize, AutoNetError>
find_all(const SomeIpSdEntry& query,
         const std::span<SomeIpSdEntry> out) const noexcept {
  if (query.type != SomeIpSdEntryType::find_service ||
      query.service_id == 0u) {
    return unexpected(AutoNetError::sd_entry);
  }
  usize matches = 0u;
  for (usize i = 0u; i < size_; ++i) {
    const bool service_matches =
        query.service_id == 0xFFFFu ||
        query.service_id == entries_[i].service_id;
    const bool instance_matches =
        query.instance_id == 0xFFFFu ||
        query.instance_id == entries_[i].instance_id;
    if (service_matches && instance_matches) {
      ++matches;
    }
  }
  if (matches > out.size()) {
    return unexpected(AutoNetError::sd_entry);
  }
  usize written = 0u;
  for (usize i = 0u; i < size_; ++i) {
    const bool service_matches =
        query.service_id == 0xFFFFu ||
        query.service_id == entries_[i].service_id;
    const bool instance_matches =
        query.instance_id == 0xFFFFu ||
        query.instance_id == entries_[i].instance_id;
    if (service_matches && instance_matches) {
      out[written] = entries_[i];
      ++written;
    }
  }
  return written;
}
```

The table stays `const`, the span is caller-owned, and no allocation occurs.

**(b) Wildcard rules.** 0xFFFF is the all-ones sentinel reserved by
SOME/IP-SD for "any service" and "any instance". 0x0000 is not a wildcard; it
is a reserved, invalid service ID, so the table rejects it with `sd_entry`
instead of silently matching everything. Treating zero as a wildcard would let
a malformed query enumerate the whole table.

**(c) Output capacity.** A table of capacity \(C\) can hold at most \(C\)
offers, and a query with both fields set to 0xFFFF matches all of them. The
caller therefore allocates \(C\) entries:

```cpp
std::array<SomeIpSdEntry, 8> matches{};
const auto count = table.find_all(query, matches);
```

Passing a span of \(C - 1\) entries is the boundary failure: the count is
\(C\), the span is too small, and the call returns `sd_entry` without writing.

**(d) Test cases.**

| Case | Table | Query | Output span | Expected |
|:--|:--|:--|:--|:--|
| Two matches | (0x1234, 1), (0x1234, 2), (0x5678, 1) | (0x1234, 0xFFFF) | 2 | returns 2; first two offers in insertion order |
| No match | same | (0x9999, 0xFFFF) | 2 | `sd_entry` |
| Span too small | same | (0x1234, 0xFFFF) | 1 | `sd_entry`; output buffer unchanged |

The two-match case also proves that the wildcard applies to the instance field
without collapsing the service filter. The no-match case distinguishes an empty
result from a malformed query: both return `sd_entry`, which is why the caller
must know the query was valid before interpreting the error.

#### Exercise 4 — Budget the discovery time and choose a TTL

The worst-case discovery time from server start is the maximum initial wait,
the sum of the repetition delays, and the processing and network terms:

$$
T_{\text{disc}} = T_{\text{init,max}}
                + T_{\text{rep}} \sum_{i=0}^{R-1} 2^i
                + T_{\text{proc}} + T_{\text{net}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{disc}}\) | worst-case discovery time | ms |
| \(T_{\text{init,max}}\) | maximum initial wait | ms |
| \(T_{\text{rep}}\) | repetition base delay | ms |
| \(R\) | number of repetitions | count |
| \(T_{\text{proc}}\) | receiver processing time | ms |
| \(T_{\text{net}}\) | network transit time | ms |

**(a) Repetition phase.** With \(T_{\text{init,max}} = 100\) ms,
\(T_{\text{rep}} = 30\) ms, \(R = 3\), \(T_{\text{proc}} = 1\) ms, and
\(T_{\text{net}} = 0.2\) ms:

$$
\sum_{i=0}^{2} 2^i = 1 + 2 + 4 = 7,
$$

$$
T_{\text{disc}} = 100 + 30(7) + 1 + 0.2
                = 100 + 210 + 1.2 = 311.2\ \text{ms}.
$$

The repetition phase ends 310 ms after start; the extra 1.2 ms is processing
and transit.

**(b) Client starting after a main-phase offer.** The next cyclic offer is one
interval away, so the client waits

$$
T_{\text{disc,main}} = T_{\text{cyclic}} + T_{\text{proc}} + T_{\text{net}}
                     = 1000 + 1 + 0.2 = 1001.2\ \text{ms}.
$$

**(c) TTL.** The TTL must cover the number of offers the client may miss:

$$
TTL \ge k T_{\text{cyclic}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(TTL\) | offer time to live | ms |
| \(k\) | tolerated missed offers | count |
| \(T_{\text{cyclic}}\) | cyclic offer interval | ms |

Tolerating two lost offers means \(k = 3\), because the client must survive the
original offer plus two missed replacements:

$$
TTL \ge 3(1000) = 3000\ \text{ms} = 3\ \text{s}.
$$

With a 1000 ms TTL and one lost offer, the TTL expires exactly when the missed
offer was due. The client removes the service at 1000 ms and does not restore
it until the next successful offer at 2000 ms, a one-second outage from a single
lost frame.

**(d) Longer initial wait and four repetitions.** The new parameters are
\(T_{\text{init,max}} = 200\) ms, \(T_{\text{rep}} = 50\) ms, and \(R = 4\);
the 2400 ms cap is not reached because the largest delay is 400 ms:

$$
\sum_{i=0}^{3} 2^i = 1 + 2 + 4 + 8 = 15,
$$

$$
T_{\text{disc}} = 200 + 50(15) + 1 + 0.2
                = 200 + 750 + 1.2 = 951.2\ \text{ms}.
$$

The main phase starts at 950 ms instead of 310 ms, so it starts 640 ms later.
The longer initial wait and the extra repetition buy robustness against a busy
subnet at the cost of slower first discovery; the cyclic TTL is unaffected
because it depends on the main-phase interval, not on the repetition schedule.

#### Exercise 5 — Trace and harden a DoIP activation

The wire time of one DoIP message is the header plus payload, times eight bits
per byte, divided by the link rate:

$$
t_{\text{frame}} = \frac{8(N_h + N_p)}{R_b}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{\text{frame}}\) | time on the wire for one message | µs |
| \(N_h\) | DoIP header length, 8 | byte |
| \(N_p\) | payload length | byte |
| \(R_b\) | link bit rate | bit/s |

**(a) 100 Mbit/s.** For the 11-byte activation request:

$$
t_{\text{frame,req}} = \frac{8(8 + 11)}{100 \times 10^6}
                     = \frac{152}{100 \times 10^6}
                     = 1.52\ \mu\text{s}.
$$

For the 13-byte response:

$$
t_{\text{frame,res}} = \frac{8(8 + 13)}{100 \times 10^6}
                     = \frac{168}{100 \times 10^6}
                     = 1.68\ \mu\text{s}.
$$

Activation adds two routing-processing terms of 500 µs each:

$$
t_{\text{act}} = 1.52 + 1.68 + 2(500)
               = 1003.20\ \mu\text{s} \approx 1.003\ \text{ms}.
$$

Routing processing dominates: 1000 of 1003.2 µs.

For a 64-byte diagnostic payload:

$$
t_{\text{frame,diag}} = \frac{8(8 + 64)}{100 \times 10^6}
                      = \frac{576}{100 \times 10^6}
                      = 5.76\ \mu\text{s}.
$$

The diagnostic round trip is two frames plus the 50 ms ECU term:

$$
t_{\text{diag}} = 2(5.76) + 50{,}000
                = 50{,}011.52\ \mu\text{s}
                \approx 50.012\ \text{ms}.
$$

The ECU's UDS processing dominates; the wire contributes 0.023 percent.

**(b) 1 Gbit/s.** Dividing the frame times by ten gives 0.152 µs and 0.168 µs
for activation, so

$$
t_{\text{act}} = 0.152 + 0.168 + 1000 = 1000.32\ \mu\text{s}.
$$

The diagnostic frame is 0.576 µs, so

$$
t_{\text{diag}} = 2(0.576) + 50{,}000
                = 50{,}001.152\ \mu\text{s}.
$$

The improvement is \(50{,}011.52 - 50{,}001.152 = 10.368\) µs, a factor of
about 1.0002, not ten. The 50 ms ECU term is unchanged by the link rate, so a
tenfold faster link cannot give a tenfold faster diagnostic exchange. At
1 Gbit/s the routing term is 99.97 percent of activation, and the ECU term is
99.998 percent of the diagnostic round trip.

**(c) Rejection paths.** The engine checks the request in this order: state,
activation type, tester address range, route lookup.

| Path | Request | Error | State after |
|:--|:--|:--|:--|
| Unknown activation type | source 0x0E00, type 0x42 | `doip_activation` | `fault` |
| Source outside tester range | source 0x1001, type 0x00 | `doip_route` | `closed` |
| No route for a valid tester | source 0x0E01, type 0x00 | `doip_activation` | `closed` |

The first path is the protocol violation: an unknown activation type parks the
engine in `fault`, and only `reset()` returns it to `closed`. The second is a
routing-table error, not an activation failure; the tester address range is
checked before the table is consulted. The third is a valid request from a
tester that the ECU has not been configured to serve. In all three cases the
caller receives a named error rather than a silent timeout.

**(d) Test for routing before activation.** The test asserts both the error and
the unchanged state:

```cpp
using namespace embedded;
using namespace embedded::proto::auto_net;

DoIpEngine<4> engine{};
CHECK(engine.add_route(0x0E00u, 0x1001u).has_value());

std::array<u8, 4> payload{0x0Eu, 0x00u, 0x10u, 0x01u};
DoIpHeader header{};
header.payload_type =
    static_cast<u16>(DoIpPayloadType::diagnostic_message);
header.payload_length = static_cast<u32>(payload.size());

const auto rejected = engine.route(header, payload);
CHECK(!rejected.has_value());
CHECK(rejected.error() == AutoNetError::doip_activation);
CHECK(engine.state() == DoIpState::closed);
CHECK(engine.route_count() == 1u);

DoIpActivationRequest request{};
request.source_address = 0x0E00u;
request.activation_type = kDoIpActivationDefault;
CHECK(engine.activate(request).has_value());

const auto routed = engine.route(header, payload);
CHECK(routed.has_value());
CHECK(routed.value().source_address == 0x0E00u);
CHECK(routed.value().target_address == 0x1001u);
```

The first four checks fail if `route()` skips the state machine or mutates the
engine on rejection. The final four prove that the same message succeeds once
activation has stored the tester and target, so the test distinguishes
authorization from message validity.