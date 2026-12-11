## Protocol Gateways, Digital Twin

::: {.chaptermeta}
Chapter 37 of 37 · Volume VII · test_ch37
:::

At 02:41:07 on 14 March 2024, the torque channel on Line 4 of a steering-gear plant in Querétaro went flat. Not to zero: to 41.2 N·m, a plausible number, the last good sample the gateway had accepted. Eight CAN FD cells, the EtherCAT press branch, and the OPC UA server all kept producing that same number. The press was actually at 48.0 N·m. The line ran in that state for ninety-four seconds, and the statistical process control chart did not complain until the batch closed twenty-one minutes later.

Nobody had lied. Each protocol stack did exactly what its specification required. The gateway forwarded the frames it could, dropped the ones it could not, and counted the drops in a register that no one read. The twin published its most recent accepted sample and said nothing about its age. Three correct components composed an incorrect system: a translator that copied, a ring that was too shallow, and a consumer that could not tell fresh data from stale data.

::: {.designcard title="Core invariant"}
A gateway is correct only when every accepted ingress descriptor has a zero-copy route to an egress ring, every ring has a compile-time capacity that bounds its worst-case wait, and the end-to-end latency bound fits the consumer's deadline at the peak offered load. A twin is correct only when every value it publishes carries a timestamp whose age is checked against a stated maximum.
:::

### Learning Objectives

By the end of this chapter you will be able to:

1. Design a multi-protocol gateway as a routing matrix over fixed ports rather than a stack of pairwise translators, and justify the memory and latency consequences of that choice.
2. Size ingress and egress descriptor rings from an offered load, a service time, and a stated loss bound, using the M/D/1 mean wait, the M/M/1/N loss bound, and the finite-ring worst case as three separate numbers.
3. Compute an end-to-end latency budget in microseconds and decide whether it fits a deadline at the exact boundary.
4. Encode and decode the 16-byte descriptor that carries buffer ownership across the gateway without copying the payload.
5. Apply an age bound and a divergence bound to a digital-twin value, and explain why a stale value is more dangerous than a missing one.

### The Problem

#### The scene

Line 4 bridges four protocol worlds. Eight CAN FD cells at 5 Mbit/s carry torque, angle, and temperature from the fastening stations. An EtherCAT branch at 100 Mbit/s drives the press with a 1 ms cycle and a fixed 480-byte process image. A Modbus TCP energy meter is polled once a second. Northbound, an OPC UA PubSub publisher emits a 64-byte UADP message every millisecond to the plant historian and to a digital twin.

The gateway was written as a translator stack. A CAN FD receive interrupt copied the 64-byte frame into a shared 256-byte staging buffer under a spinlock, because the Modbus path needed contiguous bytes. The routing step then copied the staged bytes into the egress encoder's buffer, because the OPC UA encoder needed its own lifetime. Two copies, one lock, one egress slot: the design that fits on a whiteboard and fails on a shift change.

#### The mechanism

At 02:41 the press ramped for the model change. Torque traffic rose to 19 200 frames per second across the eight cells, about 2 400 per cell, which is 367 µs of wire time per millisecond on each 5 Mbit/s channel. The bus was not the problem. The egress port was: the translator path measured 40 µs per frame from dequeue to wire completion — 11 µs of OPC UA serialisation and 29 µs of copies, encoding, and lock hand-off. At 19 200 frames per second the egress port was 76.8 percent utilised.

The first defect was the copy. Each frame crossed the shared staging buffer twice, 128 bytes of `memcpy`, and the spinlock serialised the eight receive interrupts against each other. A frame behind seven others waited up to eight lock tenures, so the gateway charged its own queueing time to the network and every downstream age measurement was wrong.

The second defect was the ring. It held one descriptor, on the reasoning that only one frame can be on the wire — wire occupancy confused with queue occupancy. The egress ring is a single-server loss system: one place, and an arrival that finds it occupied is discarded, with blocking probability \(\rho/(1+\rho)\). At the peak the legacy path ran at \(\rho = 0.768\), so \(0.768/1.768 = 0.434\): 43.4 percent of frames, about 8 300 per second, were refused and counted in a register no task read. Removing the copies cut the service time to 11 µs and the utilisation to 0.211, but a one-slot ring would still refuse 17.4 percent. The copy and the ring were separate defects; fixing only the copy would not have saved the line.

#### The evidence that arrived late

The third defect was in the consumer. The twin stored the last accepted sample and published it with its own timestamp, but nothing compared that timestamp with the current time. When the egress ring overflowed, the twin kept publishing 41.2 N·m with a timestamp that grew older by one millisecond per millisecond, and the historian plotted a perfectly flat line. A missing value would have raised a quality flag in the OPC UA status code; a stale value raised nothing, because the publisher could not know it was stale.

The divergence was not subtle: the press measured 48.0 N·m against a twin holding 41.2 N·m, 6 800 mN·m against a 200 mN·m limit. The plant had a check for this condition; it ran in the twin, on data the twin no longer had.

### The Solution

#### A routing matrix, not a translator stack

The replacement is a table. `GatewayMatrix` holds eight ports and sixteen route entries. A port is a protocol, a direction, and a bit rate; a route is an ingress port, an egress port, and a selector of protocol, key, key mask, and an inclusive length window. `route()` scans in insertion order and returns the first match with the egress protocol's wire time for that payload length.

The matrix does not translate; translation belongs to the egress adapter, which reads the head descriptor and formats the payload once, during the transfer. The matrix decides only where a frame goes and what it costs on the wire. That separation makes the lookup bounded: sixteen entries, one comparison each.

Configuration is validated at the edges. A port identifier outside 0 to 7 is `bad_port`. A protocol that is not one of the four wire protocols is `unsupported_protocol`; the wildcard `any` is a filter value, never a port. A route with an ingress port pointing the wrong way, or an egress port not configured for egress, is `bad_port`. Two routes with the same ingress port and selector are `duplicate_route`, because first-match would silently shadow the second. A filter whose minimum length exceeds its maximum is `descriptor_invalid`, and so is a payload larger than the egress profile's maximum.

#### Descriptor ownership

The unit that crosses a ring is sixteen bytes:

| Field | Type | Meaning |
|:---|:---|:---|
| `timestamp_us` | `u32` | ingress time, taken when the DMA completed |
| `key` | `u32` | protocol selector: CAN identifier, EtherCAT address, Modbus unit, OPC UA writer group |
| `buffer_index` | `u16` | arena slot, 0 to 31 |
| `offset` | `u16` | byte offset inside the 2 KiB slot |
| `length` | `u16` | payload length, 1 to 2048 |
| `source_port` | `u8` | ingress port, 0 to 7 |
| `protocol` | `u8` | wire protocol of the payload |

The payload stays where the DMA put it. Thirty-two 2 KiB slots give 64 KiB of caller-owned SRAM; frames are packed at 64-byte boundaries, so one slot holds up to thirty-two small CAN FD frames. A descriptor names a slot and a range inside it: the producer writes the payload once and publishes the descriptor, the gateway moves only the descriptor, and the egress adapter reads the payload in place.

Ownership is a single-writer handoff. From `ingress()` to the matching `egress()` the gateway owns the descriptor and the producer must not reuse that arena range; from `egress()` onward the consumer owns it. A reference count would add an atomic per hop and a leak mode; a ring position is cheaper and stronger, because exactly one party can pop a given slot.

#### A bounded queue with a counted drop

`ProtocolGateway` owns a four-slot ingress ring and a nine-slot egress ring. `ingress()` validates the descriptor — port exists, direction is ingress, protocol agrees with the port, length is nonzero and within 2048 bytes, `offset + length` stays inside the 2 KiB slot, arena index below 32 — and pushes it, or returns `ring_full` after incrementing `ingress_drops()`. It never blocks and never overwrites.

`service()` pops one descriptor, routes it, and pushes it to the egress ring. If routing fails, the descriptor is consumed and `unrouted()` advances: keeping an unroutable frame would stall the port forever. If the egress ring is full, the descriptor is consumed and counted in `egress_drops()`. A slow egress port therefore never back-pressures the ingress: the ingress ring keeps its own bounded occupancy. The egress adapter reads the head with `peek_egress()` and releases it with `egress()` when the wire completes, so the descriptor in service keeps its slot and the queue bound is \((N-1)S\).

That policy is deliberate: blocking the producer would move the loss to the CAN controller's receive FIFO, an overrun with no protocol attribution. Dropping at the egress keeps the evidence: which port, which protocol, how many. For a diagnostic gateway the accounting is worth more than the frame.

#### The freshness gate

`GwTwinFreshness` holds two limits. `check_age(now_us, sample_us)` rejects a sample from the future and a sample older than `max_age_us`, both as `timestamp_stale`. `check_divergence(twin_milli, plant_milli)` computes the absolute difference in milli-units and rejects anything above `divergence_limit_milli` as `twin_diverged`. The reference values are 50 ms and 200 mN·m.

The gate belongs at the consumer, which knows the deadline. Fifty milliseconds is fifty publish cycles at 1 ms and twenty-five at 2 ms; the same wall-clock bound adapts to the cycle time without a code change. The divergence limit is a property of the process, not of the network.

### Theoretical Foundations

#### Where the copy lives

A protocol gateway is often described as a stack of converters, a description that hides the only cost that matters. Conversion between CAN FD and OPC UA cannot be zero-copy in the strict sense: the payload must be re-framed and the egress header written. What can be zero-copy is the *transfer*: the payload is written once by the producer and read once by the consumer, and the gateway never owns a second copy.

The distinction is not about bandwidth: the double copy cost 2.34 MiB/s, nothing for the Cortex-M7. It is about the critical section. A shared copy forces a lock, and eight ports at 470 ns per copy tenure give a 3.8 µs tail on an interrupt path the application believed had a 10 µs deadline. The copy exhausted the jitter budget, not the bus.

A descriptor removes the critical section: the producer's DMA writes into a slot that only that port owns, and the descriptor push is a single 16-byte store into a ring with one producer tail and one consumer head.

#### The serialisation point

Every egress port is a server. Frames arrive, wait, and are served one at a time for a service time \(S\). The service time is deterministic when the egress message has a fixed length: the OPC UA publisher emits a 64-byte UADP payload and the EtherCAT branch carries a fixed 480-byte process image. Fixed length turns the queue into an M/D/1 one with a closed-form mean wait.

The important word is *mean*. A mean wait of 2 µs says nothing about the worst case a control loop is designed against. The finite ring supplies the other number: with \(N\) slots and deterministic service, a descriptor can have at most \(N-1\) descriptors ahead of it, so its worst wait is \((N-1)S\), independent of the arrival distribution.

Too few slots overflow at the peak; too many grow the worst-case wait by \(S\) per slot and can violate the deadline. The ring is a latency reservoir, not free memory.

#### Time in the twin

A digital twin is a time-indexed estimate, not a mirror. The estimate is valid only while its input is fresh, and freshness is a property of the pair (sample time, current time). That is why a timestamp is part of the descriptor, not a field the consumer adds on receipt: the age that matters includes queueing inside the gateway.

Two clocks are involved. The ingress timestamp shares the CAN FD and EtherCAT time base, disciplined by PTP; the consumer's `now_us` comes from the northbound host. Comparing them requires a shared epoch — two free-running counters give an age that is wrong by the offset. The gateway stores its clock and advances it explicitly through `advance()`, which rejects a backwards step, so a negative age cannot be constructed by accident.

### Mathematical Derivation

The egress port is modelled as a single server with deterministic service. Let \(\lambda\) be the aggregate arrival rate at the port and \(S\) the service time. Utilisation is the fraction of time the server is busy:

$$
\rho = \lambda S
$$

| Symbol | Meaning | Unit |
|:---|:---|:---|
| \(\rho\) | egress utilisation | 1 |
| \(\lambda\) | aggregate arrival rate at the egress port | frames/s |
| \(S\) | deterministic service time per frame | µs |

In the replacement the service time is the wire time: the encoder writes the UADP header in place and the DMA feeds the MAC from the arena, so the descriptor is released when the 64-byte message is serialised. Substituting \(\lambda = 19\,200\) frames/s and \(S = 11\) µs gives \(\rho = 19\,200 \times 11 \times 10^{-6} = 0.211\): the port is busy 21.1 percent of the time. The legacy translator, with two copies and a 40 µs measured service, ran at 0.768; that number explains the failure, not the replacement.

For a general arrival process with service-time coefficient of variation \(C_s\), the Pollaczek–Khinchine formula gives the mean wait:

$$
W_q = \frac{\rho S \left(1 + C_s^2\right)}{2\left(1 - \rho\right)}
$$

| Symbol | Meaning | Unit |
|:---|:---|:---|
| \(W_q\) | mean wait in the egress queue | µs |
| \(\rho\) | egress utilisation | 1 |
| \(S\) | deterministic service time per frame | µs |
| \(C_s^2\) | squared coefficient of variation of service time | 1 |

A fixed-length egress message has \(C_s^2 = 0\), which collapses the formula to the M/D/1 case:

$$
W_q = \frac{\rho S}{2\left(1 - \rho\right)}
= \frac{0.211 \times 11}{2 \times 0.789}
= \frac{2.321}{1.578}
= 1.47\ \text{µs}
$$

| Symbol | Meaning | Unit |
|:---|:---|:---|
| \(W_q\) | mean wait in the egress queue | µs |
| \(\rho\) | egress utilisation | 1 |
| \(S\) | deterministic service time per frame | µs |

Rounded up to the next integer microsecond, the mean wait is 2 µs, pinned by `LatencyBudget::md1_queue_us(211u, 11u) == 2u` in the host test. The same expression returns the saturated sentinel at \(\rho \ge 1\): with no stationary mean, the only honest answer is that the budget cannot be met.

The finite ring replaces the distribution with a count. With capacity \(N = 9\), at most \(N-1 = 8\) descriptors can precede a given descriptor, and each occupies the server for \(S\):

$$
W_{\max} = \left(N - 1\right) S
= 8 \times 11
= 88\ \text{µs}
$$

| Symbol | Meaning | Unit |
|:---|:---|:---|
| \(W_{\max}\) | worst-case wait in an \(N\)-slot ring | µs |
| \(N\) | ring capacity in descriptors | 1 |
| \(S\) | deterministic service time per frame | µs |

The same arithmetic sizes the ingress ring from the routing tick. If the routing task drains the ingress ring every \(T\) and the ring has \(N_{\text{in}}\) slots, the worst ingress wait is:

$$
W_{\text{in}} = \left(N_{\text{in}} - 1\right) T
= 3 \times 128
= 384\ \text{µs}
$$

| Symbol | Meaning | Unit |
|:---|:---|:---|
| \(W_{\text{in}}\) | worst-case wait in the ingress ring | µs |
| \(N_{\text{in}}\) | ingress ring capacity in descriptors | 1 |
| \(T\) | routing task period | µs |

The wire time of an egress frame is the serialisation of payload plus framing, rounded up to the microsecond, plus the fixed cost that does not scale with length:

$$
t_{\text{wire}} = \left\lceil \frac{8\left(m + o\right) \times 10^6}{R} \right\rceil + t_{\text{fixed}}
$$

| Symbol | Meaning | Unit |
|:---|:---|:---|
| \(t_{\text{wire}}\) | serialisation time on the egress wire | µs |
| \(m\) | payload length | B |
| \(o\) | egress framing overhead | B |
| \(R\) | egress bit rate | bit/s |
| \(t_{\text{fixed}}\) | length-independent arbitration and inter-frame cost | µs |

For a 64-byte CAN FD payload, \(m = 64\), \(o = 16\), \(R = 5 \times 10^6\) bit/s and \(t_{\text{fixed}} = 25\) µs, so \(t_{\text{wire}} = \lceil 640 \times 10^6 / (5 \times 10^6) \rceil + 25 = 128 + 25 = 153\) µs. For the 64-byte OPC UA egress, \(o = 65\) and \(R = 10^8\) bit/s, so \(\lceil 1032 \times 10^6 / 10^8 \rceil = 11\) µs with no fixed term. They differ by a factor of fourteen, which is why the matrix prices the egress protocol, not the ingress.

The end-to-end bound is the sum of the four stages, each taken at its worst:

$$
L = W_{\text{in}} + t_{\text{route}} + W_{\text{out}} + t_{\text{wire}}
= 384 + 2 + 88 + 11
= 485\ \text{µs}
$$

| Symbol | Meaning | Unit |
|:---|:---|:---|
| \(L\) | end-to-end latency bound | µs |
| \(W_{\text{in}}\) | worst-case ingress ring wait | µs |
| \(t_{\text{route}}\) | worst-case matrix scan | µs |
| \(W_{\text{out}}\) | worst-case egress ring wait | µs |
| \(t_{\text{wire}}\) | egress serialisation time | µs |

`LatencyBudget::fits()` accepts a deadline of exactly 485 µs and rejects 484 µs, because the comparison is \(L \le D\). The reference deadline is 500 µs, half the 1 ms cycle; the other half belongs to the OPC UA publish and the application. The bound leaves 15 µs of margin. Replacing \(W_{\text{out}}\) with the mean 2 µs would report 399 µs and 101 µs of margin: both fit today, but only the bound tells the truth about the queue.

Freshness is an age comparison. The age of a sample at the consumer is:

$$
A = t_{\text{now}} - t_{\text{sample}}
$$

| Symbol | Meaning | Unit |
|:---|:---|:---|
| \(A\) | sample age at the consumer | µs |
| \(t_{\text{now}}\) | consumer clock at the decision point | µs |
| \(t_{\text{sample}}\) | ingress timestamp carried in the descriptor | µs |

With \(t_{\text{now}} = 50\,000\) µs and \(t_{\text{sample}} = 0\) µs, \(A = 50\,000\) µs = 50 ms, which is accepted at the boundary. At 50 001 µs it is rejected. A negative difference means the sample claims to come from the future — a clock-domain error, not a fresh sample — and is rejected with the same error.

Divergence is an absolute difference in milli-units:

$$
D = \left| x_{\text{twin}} - x_{\text{plant}} \right|
$$

| Symbol | Meaning | Unit |
|:---|:---|:---|
| \(D\) | twin divergence | mN·m |
| \(x_{\text{twin}}\) | twin estimate | mN·m |
| \(x_{\text{plant}}\) | measured plant value | mN·m |

With \(x_{\text{twin}} = 41\,200\) mN·m and \(x_{\text{plant}} = 48\,000\) mN·m, \(D = 6\,800\) mN·m, thirty-four times the 200 mN·m limit. The limit would have tripped 2.8 s after the stall, because the divergence grew at \(6\,800 / 94 = 72.3\) mN·m/s, not 21 minutes later.

With \(\rho = \lambda S < 1\), the stationary probability of \(n\) descriptors is \(p_n = (1-\rho)\rho^n/(1-\rho^{N+1})\); an arrival is lost exactly when all \(N\) places are occupied, so the blocking probability is \(p_N\):

$$
B_N = \frac{(1-\rho)\rho^N}{1-\rho^{N+1}}
$$

| Symbol | Meaning | Unit |
|:---|:---|:---|
| \(B_N\) | blocking probability of an \(N\)-slot ring | 1 |
| \(N\) | ring capacity in descriptors | 1 |
| \(\rho\) | offered load \(\lambda S\) | 1 |

The model assumes exponential service; a deterministic server queues less at the same load, so \(B_N\) is conservative. At \(N=1\) it collapses to \(\rho/(1+\rho)\), the 43.4 percent of the failure scene. For \(\rho = 0.211\), \(N=8\) gives \(B_8 = 3.0998 \times 10^{-6}\) (3 099 ppb), \(N=9\) gives \(6.5406 \times 10^{-7}\) (654 ppb), and \(N=14\) gives \(2.7355 \times 10^{-10}\), below the 1 ppb resolution of the integer function. The reference ring is nine slots because that is the smallest capacity below 1 ppm. `gw_mm1n_loss_ppb()` returns parts per billion to keep the interesting values visible without floating point.

### Pattern Recognition

| Cue in the statement | What it points at |
|:---|:---|
| "the gateway copies each frame twice" | shared staging buffer and a lock; replace with a descriptor and per-port arenas |
| "it drops frames only at the shift change" | peak offered load, not a logic bug; compute \(\rho\) at the peak, not the average |
| "the ring is one frame deep" | confusion of wire occupancy with queue occupancy; size with \((N-1)S\) and a loss bound |
| "the twin shows the last good value" | missing age check; a timestamp without a deadline is decoration |
| "both values look plausible" | divergence, not freshness; compare twin against plant, not twin against itself |
| "the mean latency is 2 µs" | a mean is not a bound; the budget needs the ring's worst case |
| "the CAN bus is only at 37 percent load" | the bottleneck is the shared egress port, not the ingress bus |

### Structured Diagrams

The descriptor path has four stages, each bounded. The timeline uses the reference configuration: a four-slot ingress ring drained every 128 µs, a sixteen-entry scan, a nine-slot egress ring, and an 11 µs OPC UA serialisation that is also the egress service time.

```
 ingress          routing tick                  egress drain        wire
   |                   |                            |                |
   ▼                   ▼                            ▼                ▼
   0        128       256       384  386             474              485  t/µs
   |---------|---------|---------|---|--------------|----------------|
   accept    tick 1    tick 2    tick 3  route      last slot        frame
             drained   drained   drained done       leaves           complete
   |<------ W_in = 384 ------>| 2 µs |<-- W_out = 88 -->| 11 µs |
   |<------------------- L = 485 µs ------------------------------>|
```

The lower annotations are the budget terms; the upper ticks are the only points the gateway touches. Between ticks the descriptor sits in a ring, the time the budget must account for.

The descriptor is four 32-bit words with no padding, which is why its size is 16 bytes on both 32-bit and 64-bit hosts:

| Bits | Field | Reset | Access | Description |
|:---|:---|:---|:---|:---|
| 31:0 (word 0) | `timestamp_us` | 0 | read/write once | ingress time from the DMA completion, never rewritten |
| 31:0 (word 1) | `key` | 0 | read/write once | protocol selector carried from the frame header |
| 31:16 (word 2) | `offset` | 0 | read/write once | byte offset inside the 2 KiB slot |
| 15:0 (word 2) | `buffer_index` | 0 | read/write once | arena slot 0 to 31 |
| 31:24 (word 3) | `protocol` | 0 | read/write once | `GatewayProtocol` code 0 to 3 |
| 23:16 (word 3) | `source_port` | 0 | read-only after ingress | ingress port 0 to 7 |
| 15:0 (word 3) | `length` | 0 | read/write once | payload length 1 to 2048 |

The state machine is stored, not inferred. Only `running` accepts new descriptors, `draining` finishes the ones it already holds, and `draining` becomes `idle` when the last descriptor has been served:

```
            start()                stop()
   idle ──────────────► running ──────────────► draining
     ▲                    │  ▲                     │
     │                    │  └────── start() ──────┘ (not reachable)
     │      service()     │
     └────────────────────┘  when ingress ring empties

   running ──halt()──► halted ──start()──► running
   idle    ──halt()──► not_started
```

The protocol matrix is a table, not a parser. Each row supplies the three constants that the wire-time formula needs:

| Protocol | Max payload (B) | Bit rate (bit/s) | Framing (B) | Fixed (µs) |
|:---|:---|:---|:---|:---|
| CAN FD | 64 | 5 000 000 | 16 | 25 |
| EtherCAT | 1 500 | 100 000 000 | 20 | 2 |
| Modbus TCP | 260 | 100 000 000 | 61 | 0 |
| OPC UA PubSub | 1 400 | 100 000 000 | 65 | 0 |

The CAN FD row surprises people. At 5 Mbit/s a 64-byte frame occupies 153 µs of wire, so one channel carries at most six such frames per millisecond. The eight-channel aggregate reaches 19 200 frames per second with room to spare; 64 bytes is the worst case, not the average.

### Implementation

On the host, the header is 792 bytes: 496 for the matrix and 296 for the runtime. The matrix is eight ports at 12 bytes, sixteen routes at 24 bytes, and two counters. The runtime is two rings (88 and 168 bytes), the stored clock, the state, and six 32-bit fields. The 64 KiB arena is caller-owned and DMA-visible.

Routing is a bounded scan: at most sixteen entries, twenty cycles per entry on the 170 MHz Cortex-M7, so 320 cycles or 1.9 µs. `ingress()` is constant time apart from five range checks, and `service()` is constant time apart from the same scan. No operation allocates or has a loop bound that depends on frame length.

The MISRA C++:2023 rationale is visible in the types: every narrowing is an explicit `static_cast`, no register field is a C++ bit-field, there is no `reinterpret_cast` because the header never touches a register, and the descriptor is an aggregate of fixed-width integers, so its layout is the table above on every target the book uses. The one deliberate deviation is `GwRing::pop()`, called through `static_cast<void>` after an `empty()` check; a separate `drop()` would duplicate the head arithmetic and the wrap risk.

`Expected` carries every fallible result. `ProtocolGateway` stores a reference to its matrix, so the matrix must outlive the gateway: a construction-order constraint, not a runtime check, and the test builds the matrix first. The clock is advanced explicitly so the same code runs on the host with a synthetic clock and on the target with the PTP one.

`gw_wire_time_us` prices the egress wire, not the ingress: payload plus named
framing overhead, rounded up to the next microsecond, plus the fixed arbitration
and inter-frame term.

```cpp
@@EXCERPT:code/include/eth/ch37_protocol_gateway.hpp:187:202@@
```

The end-to-end budget is four worst-case terms: the wait behind descriptors
already in the ingress ring, the routing look-up, the wait in the egress ring,
and the serialisation time. `fits` compares the sum, not an average.

```cpp
@@EXCERPT:code/include/eth/ch37_protocol_gateway.hpp:280:315@@
```

`GwRing` is a fixed-capacity circular buffer of descriptors. The payload never
enters it; a push or pop moves sixteen bytes of metadata, and the caller keeps
the frame in the arena.

```cpp
@@EXCERPT:code/include/eth/ch37_protocol_gateway.hpp:355:412@@
```

`add_route` rejects a port that is absent, a direction that cannot carry the
route, a filter whose protocol disagrees with the ingress port, an inverted
length window, a duplicate selector, and a full table, in that order. `route`
scans insertion order, first match wins, and prices the egress wire only after
the whole filter matches.

```cpp
@@EXCERPT:code/include/eth/ch37_protocol_gateway.hpp:465:545@@
```

`ingress` validates the descriptor against the port, the frame arena, and the
ring before accepting it. `service` moves one descriptor; every rejection
consumes the ingress entry, because keeping an unroutable frame is a
head-of-line block.

```cpp
@@EXCERPT:code/include/eth/ch37_protocol_gateway.hpp:672:716@@
```

Freshness is age at the consumer, not age at the producer, and divergence is the
absolute difference between the twin estimate and the plant measurement. Both
checks run before a published value may drive a control or safety decision.

```cpp
@@EXCERPT:code/include/eth/ch37_protocol_gateway.hpp:321:352@@
```

The test is the executable form of the invariant. It adds a route, rejects the
duplicate and the shadow, and proves that a key outside the mask falls through
to `route_not_found`.

```cpp
@@EXCERPT:code/tests/test_ch37.cpp:98:145@@
```

The CAN FD frame matches the CAN-to-OPC UA route and pays 11 µs on the egress
wire, not the 153 µs it occupied on the ingress wire. An 8-byte EtherCAT frame
is 6 µs, 1,400 bytes is 118 µs, and 1,401 bytes is rejected because the egress
profile caps the payload rather than truncating it.

```cpp
@@EXCERPT:code/tests/test_ch37.cpp:147:204@@
```

The zero-copy path proves that every descriptor field and the arena byte survive
both rings unchanged; only the timestamp-derived latency and the egress wire
term are added.

```cpp
@@EXCERPT:code/tests/test_ch37.cpp:230:273@@
```

It fills a four-slot ingress ring and shows the fifth descriptor is refused and
counted, then fills the nine-slot egress ring and shows the tenth is dropped
while the ingress still accepts.

```cpp
@@EXCERPT:code/tests/test_ch37.cpp:275:318@@
```

It checks a budget of 485 µs that fits exactly and fails at 484, the M/D/1 value
of 2 µs, the finite-ring bound of 88 µs, and the age and divergence boundaries
at 50 ms and 200 mN·m. A final block re-runs the budget at 2 ms with a 128-byte
EtherCAT frame.

```cpp
@@EXCERPT:code/tests/test_ch37.cpp:342:406@@
```

### Lab 1 — Guided: Build the gateway routing matrix

Configure the four reference ports: port 0 CAN FD ingress at 5 Mbit/s, port 1 EtherCAT ingress at 100 Mbit/s, port 2 OPC UA egress at 100 Mbit/s, port 3 Modbus TCP egress at 100 Mbit/s. Add a CAN FD route to OPC UA with key `0x123` and mask `0x7FF`, and an EtherCAT route to OPC UA with an 8-byte minimum. Then:

1. Print `sizeof(GatewayMatrix)` and confirm 496 bytes on the host.
2. Add the same CAN route twice and print the second result; confirm `duplicate_route`.
3. Add a route from port 0 to port 1 and confirm `bad_port`, because port 1 is ingress-only.
4. Route a 64-byte descriptor from port 0 and print the returned wire time; confirm 11 µs, the OPC UA egress cost, not the 153 µs ingress cost.
5. Change the key to `0x124` and confirm `route_not_found`.

### Lab 2 — Independent: Derive the end-to-end latency budget

Move the reference design to a 2 ms cycle and a 128-byte EtherCAT process image. With the chapter's formulas and no code changes, compute:

1. The EtherCAT wire time: \(8(128+20) \times 10^6 / 10^8 = 11.84\) µs, rounded up to 12, plus the 2 µs fixed term, so 14 µs.
2. The egress utilisation if the aggregate rate falls to 9 600 frames per second at 14 µs service: 0.134.
3. The M/D/1 mean wait at that utilisation: 1.09 µs, rounded to 2.
4. The nine-slot ring bound: \(8 \times 14 = 112\) µs.
5. The end-to-end bound: 384 + 2 + 112 + 14 = 512 µs, against a 2 000 µs deadline.

Then answer the design question: which term dominates, and what would you change first if the deadline were 450 µs?

### Lab 3 — Challenge: Size the ingress and egress rings

The shift-change burst delivers twelve 64-byte CAN FD frames to one egress port simultaneously, inside a single 128 µs tick. Start from a one-slot egress ring: the first frame enters service, the other eleven find the slot occupied and are refused, 91.7 percent loss for that burst.

1. Compute the work in the burst: \(12 \times 11 = 132\) µs, which is more than the 128 µs tick, so the burst cannot be sustained. It is a transient, and the ring exists to absorb it.
2. Spread the same work over the 1 ms cycle: 132 µs in 1 000 µs gives \(\rho = 0.132\), and the nine-slot M/M/1/N loss at that load is 10 ppb.
3. Size the ring so that the whole burst is absorbed with no loss: one frame in service plus eleven waiting needs twelve slots, and the worst wait for the last frame is \(11 \times 11 = 121\) µs. The burst requirement dominates the steady-state loss requirement; the reference nine-slot ring accepts nine of the twelve and drops three.
4. Add a priority rule: when the egress ring is full, drop the Modbus mirror before the torque sample, and count the two classes separately. Justify the rule by the divergence limit, not arrival order.

### Common Pitfalls

::: {.pitfall title="Pitfall 1 — Designing to the mean"}
The budget uses the mean egress wait, 2 µs, and reports 399 µs and 101 µs of margin. The first shift change produces an 88 µs queue, the bound is 485 µs, and the margin is 15 µs. The mean overstated the margin by 86 µs — exactly what a slower egress message or a longer ingress tick consumes next. Root cause: the mean of a queue is not an upper bound. Fix: budget the finite-ring worst case \((N-1)S\), and use the mean only to choose the ring size.
:::

::: {.pitfall title="Pitfall 2 — The defensive copy"}
A reviewer asks for a copy "so the producer cannot overwrite the frame". The copy goes into a shared buffer, which needs a lock, and the lock adds a tail to every ingress interrupt. Root cause: ownership was expressed as a copy rather than a handoff. Fix: make the ring position the ownership token, document the contract at `ingress()` and `egress()`, and let the arena slot be reused only after the consumer pops it.
:::

::: {.pitfall title="Pitfall 3 — One slot in flight"}
The egress ring is sized to the number of frames on the wire, which is one. At the peak load of 0.768 erlang a one-slot ring refuses 43.4 percent of frames; at 0.211 erlang it still refuses 17.4 percent. Root cause: wire occupancy confused with queue occupancy. Fix: size from the arrival rate, the service time, and a stated loss bound, and expose the drop counters on the diagnostic interface.
:::

::: {.pitfall title="Pitfall 4 — Timestamping after the copy"}
The timestamp is taken when the frame reaches the routing task, after the staging copy and the lock wait. The age measured downstream excludes the gateway's own queueing, so the twin looks fresher than it is. Root cause: the timestamp was taken at the wrong point in the ownership chain. Fix: timestamp at DMA completion, carry the value in the descriptor, and never rewrite it.
:::

### Chapter Summary

A protocol gateway is a routing matrix over fixed ports and fixed-capacity descriptor rings, not a stack of translators. The descriptor is the unit of ownership: sixteen bytes that name an arena slot, a range, a timestamp, a source port, and a protocol. The payload is written once and read once; the gateway holds no second copy. Every fallible step returns `Expected`, every ring has a compile-time capacity, and every overflow is counted by port.

The latency bound is the sum of four worst cases: ingress ring wait, matrix scan, egress ring wait, and wire time. The mean queue wait is a sizing tool, not a proof; the number that decides the deadline is \((N-1)S\). The digital twin adds a second obligation: a value is usable only while its age is below the stated maximum and its divergence from the plant below the stated limit. A stale value that looks plausible is worse than a missing one, because nothing in the consumer is obliged to notice it.

### Exercises

#### Exercise 1 — The selector space

A CAN FD route uses an 11-bit identifier with a key of `0x123` and a mask of `0x7FF`. Compute how many of the 2 048 identifiers the route selects. Repeat for a mask of `0x700`. Compute the matrix footprint: eight ports at 12 bytes and sixteen route entries at 24 bytes, plus two 8-byte counters, and state how many distinct (ingress port, selector) pairs the table can hold. Explain why the table rejects a duplicate selector instead of keeping both entries.

#### Exercise 2 — Ring sizing at the peak minute

The egress port serves 11 µs per frame at an offered load of 0.211 erlang. Using the M/M/1/N blocking formula, find the smallest ring that keeps the loss below 1 part per million, and the smallest ring that keeps it below 1 part per billion. State each ring's worst-case wait, and decide which fits a 500 µs end-to-end deadline that already spends 384 µs in ingress and 11 µs on the wire.

#### Exercise 3 — Decode a descriptor word

A descriptor read from the egress ring has word 0 = `0x00002710`, word 1 = `0x00000123`, word 2 = `0x00800005`, and word 3 = `0x00030040`. Decode the timestamp, key, arena slot, offset, length, source port, and protocol. State whether the descriptor passes the `ingress()` validation, and whether `offset + length` stays inside the 2 KiB slot. Identify the two fields that a consumer must never modify.

#### Exercise 4 — The shadowed route

A matrix contains route A with key `0x120` and mask `0x7F0`, then route B with key `0x123` and mask `0x7FF`. Every key that matches B also matches A, so B is never reached. Write a host test that demonstrates the shadowing, then change `add_route()` to reject an entry whose selector is a subset of an existing selector for the same ingress port, as `duplicate_route`. Show the truth table for the two masks and explain which entry must be inserted first when both are legitimate.

#### Exercise 5 — A stale twin alarm

A publisher stalls at \(t = 0\) with `max_age_us = 50 000` and a 1 ms cycle. Compute how many cycles pass before the sample is rejected. Repeat for a 2 ms cycle. Then compute when the divergence limit of 200 mN·m is crossed if the twin drifts at 72.3 mN·m/s, and design the alarm: which error value is raised, what the consumer displays, and why the alarm must be raised by the consumer rather than by the publisher.

### Connections

This chapter closes Volume VII and the book. It depends on the CAN FD frame formats and timing of Chapter 11, the EtherCAT process image and 100 Mbit/s wire of Chapter 29, the MBAP framing of Chapter 19, and the UADP publisher and PTP time base of Chapters 32 and 28. Its argument that a stale value is a fault rather than a slow value extends the black-channel reasoning of Chapter 35 to the diagnostic path.

The appendices carry what this chapter referenced but did not repeat: Appendix A for the Cortex-M register model behind the DMA completion timestamp, Appendix B for the STM32 FDCAN message RAM layout behind the arena offsets, Appendix C for the worked solutions to the five exercises, and Appendix D for the protocol comparison matrix that places CAN FD, EtherCAT, Modbus TCP, and OPC UA side by side. The Volume VII opener restates the shared vocabulary.