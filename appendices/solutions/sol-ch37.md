### Chapter 37 — Protocol Gateways, Digital Twin

#### Exercise 1 — The selector space

A masked selector matches every key whose significant bits agree with the key field. With an 11-bit CAN identifier, let \(s\) be the number of mask bits set inside those 11 bits. The number of selected identifiers is:

$$
N_{\text{sel}} = 2^{\,11 - s}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(N_{\text{sel}}\) | identifiers selected by the route | 1 |
| \(11\) | identifier width of classical CAN and CAN FD | bit |
| \(s\) | mask bits set within the 11-bit field | bit |

For `0x7FF` the mask is eleven ones, so \(s = 11\) and \(N_{\text{sel}} = 2^{0} = 1\): the route selects only `0x123`. For `0x700` the mask has three ones in bits 10:8, so \(s = 3\) and \(N_{\text{sel}} = 2^{8} = 256\): the route selects `0x100` through `0x1FF`. The same arithmetic explains why a mask of zero is a wildcard: \(s = 0\) and all 2 048 identifiers match.

The matrix footprint is the sum of the port array, the route array, and the counters:

$$
M = 8 \times 12 + 16 \times 24 + 2 \times 8
  = 96 + 384 + 16
  = 496\ \text{B}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(M\) | matrix state | B |
| \(8\) | port capacity | ports |
| \(12\) | bytes per port entry | B |
| \(16\) | route capacity | routes |
| \(24\) | bytes per route entry | B |
| \(8\) | bytes per `usize` counter on the 64-bit host | B |

The table holds at most sixteen routes at a time, but the selector space per ingress port is four protocols times \(2^{32}\) keys times the mask and length window, so the table is a cache of configured routes, not an enumeration of the space. A duplicate `(ingress, selector)` pair is rejected because first-match would make the second entry unreachable. Keeping it would consume a slot and, worse, make the configuration look as if two egress ports were in service when only one is.

#### Exercise 2 — Ring sizing at the peak minute

The offered load is \(\rho = \lambda S = 0.211\). The ring is a finite-capacity single server, so the stationary probability that \(n\) descriptors are present is:

$$
p_n = \frac{(1-\rho)\rho^n}{1-\rho^{N+1}},
\qquad n = 0, \ldots, N
$$

An arrival is lost when all \(N\) places are occupied, so the blocking probability is \(p_N\):

$$
B_N = \frac{(1-\rho)\rho^N}{1-\rho^{N+1}}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(B_N\) | blocking probability of an \(N\)-slot ring | 1 |
| \(N\) | ring capacity in descriptors | 1 |
| \(\rho\) | offered load \(\lambda S\) | 1 |

Evaluating at \(\rho = 0.211\) gives \(B_8 = 3.0998 \times 10^{-6}\), \(B_9 = 6.5406 \times 10^{-7}\), \(B_{12} = 6.1442 \times 10^{-9}\), \(B_{13} = 1.2964 \times 10^{-9}\), and \(B_{14} = 2.7355 \times 10^{-10}\). In the chapter's integer unit, which reports parts per billion and truncates below one, those are 3 099 ppb, 654 ppb, 6 ppb, 1 ppb, and 0 ppb.

The smallest ring below 1 ppm is therefore nine slots, because eight slots give 3.099 ppm. The smallest ring below 1 ppb is fourteen slots, because thirteen slots still give 1.296 ppb and fourteen give 0.274 ppb, which the integer unit reports as zero.

The worst-case wait in each ring is \((N-1)S\) with \(S = 11\) µs:

| Ring | Loss (ppb) | Worst wait (µs) | Total with 384 + 2 + 11 (µs) | Against 500 µs |
|:--|:--|:--|:--|:--|
| 8 | 3 099 | 77 | 474 | fits, 26 µs spare |
| 9 | 654 | 88 | 485 | fits, 15 µs spare |
| 13 | 1 | 132 | 529 | misses by 29 |
| 14 | 0 (below 1) | 143 | 540 | misses by 40 |

The nine-slot ring meets both the 1 ppm loss target and the 500 µs deadline. The fourteen-slot ring meets the 1 ppb target and misses the deadline by 40 µs. As in the chapter, the correct answer is to change a term rather than to round: shortening the routing tick to 64 µs drops the ingress term from \(3 \times 128 = 384\) µs to \(3 \times 64 = 192\) µs, and the fourteen-slot budget becomes 192 + 2 + 143 + 11 = 348 µs, with 152 µs to spare. The lesson is that ring capacity and the routing period are a single design variable; choosing the ring after freezing the tick is how a gateway ends up with a loss target it cannot meet.

The model is conservative. The real ring serves a fixed-length message, and deterministic service queues less than exponential service at the same load, so \(B_N\) upper-bounds the loss of the M/D/1/N ring. A capacity that passes this test is safe for the ring the chapter builds.

#### Exercise 3 — Decode a descriptor word

The descriptor is four little-endian 32-bit words. The fields are extracted by mask and shift:

$$
b = w_2 \wedge \text{0xFFFF}, \qquad
o = \left(w_2 \gg 16\right) \wedge \text{0xFFFF}
$$

$$
l = w_3 \wedge \text{0xFFFF}, \qquad
s = \left(w_3 \gg 16\right) \wedge \text{0xFF}, \qquad
p = w_3 \gg 24
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(b\) | arena slot index | 1 |
| \(o\) | byte offset inside the slot | B |
| \(l\) | payload length | B |
| \(s\) | source port | 1 |
| \(p\) | protocol code | 1 |
| \(w_2, w_3\) | descriptor words 2 and 3 | 1 |

Applying the layout to the given words:

| Word | Value | Field | Decoded |
|:--|:--|:--|:--|
| 0 | `0x00002710` | `timestamp_us` | 10 000 µs |
| 1 | `0x00000123` | `key` | 291, the CAN identifier `0x123` |
| 2 | `0x00800005` | `buffer_index` | 5 |
| 2 | `0x00800005` | `offset` | 128 B |
| 3 | `0x00030040` | `length` | 64 B |
| 3 | `0x00030040` | `source_port` | 3 |
| 3 | `0x00030040` | `protocol` | 0, `can_fd` |

The range check is \(128 + 64 = 192 \le 2048\), so the descriptor stays inside the 2 KiB slot; the arena index 5 is below 32; the length 64 is within the CAN FD profile's maximum. Under the reference port map, port 3 is a Modbus TCP egress, so `ingress()` returns `bad_port`: the range, slot, and length checks all pass, but the direction gate rejects the descriptor first. It would pass only if port 3 were configured as a CAN FD ingress.

A consumer must never modify `timestamp_us` or `source_port`. The timestamp is the evidence of when the payload entered the gateway; rewriting it destroys the age bound and lets a stale frame masquerade as fresh. The source port is the evidence of provenance; rewriting it makes a drop counter attribute loss to the wrong channel. Both fields are written once, at ingress, and are read-only for the rest of the descriptor's life.

#### Exercise 4 — The shadowed route

Route A has key `0x120` and mask `0x7F0`, so it selects every identifier whose bits 10:4 equal `0x12`, which is `0x120` through `0x12F`. Route B has key `0x123` and mask `0x7FF`, so it selects only `0x123`. Because the mask of B covers every bit that the mask of A covers, the match set of B is a subset of the match set of A:

$$
\left\{k : k \wedge m_B = k_B \wedge m_B\right\}
\subseteq
\left\{k : k \wedge m_A = k_A \wedge m_A\right\}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(k\) | candidate identifier | 1 |
| \(m_A, m_B\) | route masks | 1 |
| \(k_A, k_B\) | route keys | 1 |

The truth table for the eleven identifier bits makes the containment visible:

| Identifier bits | A mask `0x7F0` | B mask `0x7FF` |
|:--|:--|:--|
| 10:4 | 1 | 1 |
| 3:0 | 0 | 1 |

A frame with key `0x123` matches both entries, and first-match returns A. Because B selects only that one identifier, no key ever reaches B. The entry is dead configuration.

The host test adds A and then B, routes a descriptor with key `0x123`, and asserts that the returned egress port is A's. B selects only that key, so changing B's egress port changes no route result. With the fix in `add_route()`, the second insertion returns `duplicate_route` instead, and the test asserts that error.

The subset test is: B is contained in A when `(m_B & m_A) == m_A`, `(k_B & m_A) == (k_A & m_A)`, and B's length window lies inside A's. With the values above, `0x7FF & 0x7F0 = 0x7F0`, and `0x123 & 0x7F0 = 0x120 = 0x120 & 0x7F0`, so B is rejected. When both selectors are legitimate and must coexist, the specific selector is inserted first and the broad one second; the broad entry then acts as the fallback for every key the specific entry did not claim. Reversing that order is exactly the bug this exercise removes.

#### Exercise 5 — A stale twin alarm

The age check rejects a sample when its age exceeds the maximum, so the number of cycles that still pass is the floor of the ratio:

$$
n_{\text{fresh}} = \left\lfloor \frac{A_{\max}}{T_{\text{cycle}}} \right\rfloor
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(n_{\text{fresh}}\) | publish cycles before the sample is stale | 1 |
| \(A_{\max}\) | maximum accepted age | µs |
| \(T_{\text{cycle}}\) | publish cycle | µs |

At \(A_{\max} = 50\,000\) µs and \(T_{\text{cycle}} = 1\,000\) µs, \(n_{\text{fresh}} = 50\). The sample taken at \(t = 0\) is accepted at exactly 50 000 µs and rejected at the next publish, 51 000 µs. At a 2 ms cycle the same wall-clock bound gives \(n_{\text{fresh}} = 25\), and the sample is rejected at 52 000 µs.

The divergence crossing time is the limit divided by the drift rate:

$$
t_{\text{cross}} = \frac{D_{\max}}{\dot{D}}
= \frac{200}{72.3}
= 2.77\ \text{s}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{\text{cross}}\) | time from stall to divergence alarm | s |
| \(D_{\max}\) | divergence limit | mN·m |
| \(\dot{D}\) | observed drift rate | mN·m/s |

The freshness alarm fires at 50 ms and the divergence alarm at 2.77 s, so the consumer has two independent detectors and the earlier one wins by a factor of 55. The first raises `timestamp_stale`; the second raises `twin_diverged`. On `timestamp_stale` the consumer publishes the last value with a Bad quality code and the timestamp of the last good sample, raises a diagnostic event, and holds the control output at its last safe value. On `twin_diverged` the twin must be re-seeded from the plant, not blended, because a slow blend carries the fault forward.

The alarm belongs in the consumer for two reasons. The deadline is a property of the consumer's loop, not of the publisher's cycle, so only the consumer can decide what "too old" means for its decision. And the drop that caused the stall may have happened downstream of the publisher, in the egress ring or on the wire, so the publisher can correctly believe it sent a value that the consumer never received. The consumer is the only party that can compare the timestamp it holds with the clock it trusts.