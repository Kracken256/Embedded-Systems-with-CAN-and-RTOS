# Volume VII — Automotive, Safety & Wireless

::: {.partintro title="About Volume VII"}
Volume VII is the last volume, and it is where the network stops being the subject and becomes the evidence. The first six volumes built a deterministic path from a register write to a plant schedule. This volume asks what happens when that path carries a steering command, a camera frame, a safety claim, or a tyre-pressure reading from a sensor with no cable at all. Chapter 33 begins with FlexRay, the time-triggered chassis bus that gives every node a slot in a 5 ms cycle. Chapter 34 moves to 100BASE-T1 and the service-oriented world of SOME/IP and DoIP, where cameras and a diagnostic tester share a switched Ethernet. Chapter 35 adds the black-channel safety layer that turns a CRC, a sequence counter, and a timeout into a SIL 3 claim independent of the network underneath. Chapter 36 budgets the wireless link, where a BLE connection interval and a LoRaWAN time-on-air replace the cable delay. Chapter 37 closes the loop with a protocol gateway and a digital twin fed by timestamped samples rather than averages. The reference platform is a steer-by-wire demonstrator with a twelve-node FlexRay chassis, a six-node 100BASE-T1 ADAS segment, a SIL 3 controller, four BLE tyre sensors, one LoRaWAN site monitor, and an edge gateway that publishes the twin over OPC UA. Every claim is paired with a host test and a measurement.
:::

### Three frontiers, one loop

A steer-by-wire demonstrator is travelling at 80 km/h when the driver turns the wheel through 30 degrees. The column sensor reports the angle, the safety controller computes a torque command, the rack actuator applies it, and the force-feedback motor resists the driver's hands. The mechanical link between the wheel and the rack is gone. If the command arrives 20 ms late, the driver feels a dead spot; if it arrives with the wrong sign, the car steers against the input; if it does not arrive at all, the failsafe must remove power before the driver has to correct a vehicle that has already changed direction. The interesting quantity is not the bandwidth of the bus. It is the chain of custody of the command: which node produced it, which slot carried it, which safety layer checked it, and which deadline it had to meet.

That chain crosses three frontiers. The first is the time-triggered chassis. FlexRay gives every node a static slot in a repeating cycle; a 10 Mbit/s cluster with a 5 ms cycle and 30 slots of 100 µs is a schedule, not a queue. The frame that misses its slot waits for the next cycle, and the control loop must be designed for that wait. The second is the service-oriented vehicle. 100BASE-T1 carries camera, radar, lidar, and diagnostic traffic over a switched star; SOME/IP turns a method call into a header and a payload, and DoIP turns a diagnostic request into an IP connection. The network is fast and mostly best-effort, so the determinism has to come from priorities, bandwidth reservation, and a safety layer that does not trust the switch. The third is the safe, connected edge. A black-channel safety layer runs over either of the first two; BLE and LoRaWAN replace the cable with a connection interval and a duty cycle; a gateway joins the domains and publishes a digital twin. The edge is where the vehicle stops being a set of buses and becomes a system that can be observed without being disturbed.

| Frontier | Question it asks | Mechanism | Chapter |
|:--|:--|:--|:--|
| Time-triggered chassis | Which slot and which cycle carry the command? | FlexRay TDMA, macrotick, static and dynamic segments | 33 |
| Service-oriented vehicle | Which service and which instance carry the data? | 100BASE-T1, SOME/IP, DoIP, service discovery | 34 |
| Safe connected edge | What claim survives an imperfect link? | black channel, SIL budget, BLE and LoRaWAN link budgets, gateway matrix | 35–37 |

The three frontiers are not three separate books. They meet in one vehicle, and they meet at the same instant. A camera frame that detects a pedestrian is useless if the chassis command that avoids her is late. A SIL 3 steering claim is useless if the gateway that reports it corrupts the timestamp. A tyre-pressure warning is useless if the BLE connection interval is longer than the time it takes the tyre to deflate. The volume's invariant is therefore a condition on every crossing, not on any single protocol.

::: {.designcard title="The volume invariant"}
A function may cross from one network to another only when three things survive the crossing: a safety claim that is independent of the underlying channel, a latency budget stated in the destination's time base, and a timestamp that identifies the instant the sample was taken. A gateway that forwards the value but loses any of the three has moved data, not meaning.
:::

The rest of this opener derives the three parts of that invariant. The safety argument explains why a SIL claim is a property of the safety layer and the application, not of FlexRay or Ethernet. The wireless argument explains why a radio has no cycle, only a budget. The reference section turns both into numbers for one demonstrator, and the gateway section states the contract that keeps the numbers true when the domains are joined.

### The safety claim is not a property of the wire

The demonstrator's first safety failure happened on a test track, not in a simulation. The steering rack was following a sine sweep when the inverter switched, the FlexRay harness picked up a burst, and one frame arrived with a corrupted torque command. The FlexRay frame CRC caught the corruption and the controller discarded the frame, but the network's own check is not the safety argument. The safety argument is that the black channel would have caught the same corruption even if the network had delivered it, and that the watchdog would have removed power if the next valid frame had not arrived within 20 ms. The distinction matters: a network CRC protects the network's payload, while a black-channel CRC protects the safety function's claim about the payload, including the sequence, the source, and the age.

Functional safety starts with a target. IEC 61508 expresses the target for a high-demand or continuous function as the probability of a dangerous failure per hour, PFH, and for a low-demand function as the average probability of failure on demand, PFD. The four levels are logarithmic: each SIL is a factor of ten away from its neighbour. ISO 26262 uses ASIL A through D for road vehicles; the vocabulary and the lifecycle differ, but the arithmetic of integrity is the same. The demonstrator states its claim in SIL because its safety controller is shared with the industrial volumes; an automotive programme would state the same architecture as ASIL D and add the automotive safety lifecycle.

| SIL | PFH, high demand (1/h) | PFDavg, low demand (1) | Typical use |
|:--|:--|:--|:--|
| 4 | \(10^{-9}\) to \(<10^{-8}\) | \(10^{-5}\) to \(<10^{-4}\) | nuclear, rail, SIL 4 process |
| 3 | \(10^{-8}\) to \(<10^{-7}\) | \(10^{-4}\) to \(<10^{-3}\) | x-by-wire, SIL 3 process |
| 2 | \(10^{-7}\) to \(<10^{-6}\) | \(10^{-3}\) to \(<10^{-2}\) | machine safety, SIL 2 process |
| 1 | \(10^{-6}\) to \(<10^{-5}\) | \(10^{-2}\) to \(<10^{-1}\) | simple guarding, SIL 1 process |

The target is necessary but not sufficient. A subsystem also has to satisfy an architectural constraint: the combination of its hardware fault tolerance, HFT, and its safe failure fraction, SFF, caps the SIL that can be claimed, regardless of the calculated failure rate. A microcontroller is a Type B subsystem because its failure modes are not fully characterised; a relay is Type A. For the demonstrator's 1oo2D controller, HFT is 1 and SFF is 95 percent, which places it in the third row of the Type B table and permits SIL 3. A single-channel Type B controller would need an SFF of at least 99 percent for the same claim.

| SFF, Type B | HFT = 0 | HFT = 1 | HFT = 2 |
|:--|:--|:--|:--|
| < 60 % | not allowed | SIL 1 | SIL 2 |
| 60 % to < 90 % | SIL 1 | SIL 2 | SIL 3 |
| 90 % to < 99 % | SIL 2 | SIL 3 | SIL 4 |
| >= 99 % | SIL 3 | SIL 4 | SIL 4 |

The controller's PFH budget is \(8\times10^{-8}\) per hour. The demonstrator allocates 20 percent of that budget to the sensors, 30 percent to the logic, 30 percent to the actuator, and 20 percent to the communication. The black channel therefore has to demonstrate a residual error probability of no more than \(1.6\times10^{-8}\) per hour. The residual is not the network's bit error rate; it is the probability that a dangerous corruption, loss, repetition, delay, insertion, or masquerade survives every check the safety layer performs.

The checks are the same on every network. The safety frame carries a 32-bit sequence number, a 64-bit connection identifier, a 32-bit timestamp, a flag byte, 43 bytes of payload, and a 32-bit CRC-32C, for 64 bytes in total. The CRC covers the first 60 bytes. The sequence number lets the receiver reject a frame whose sequence is outside the window or whose sequence repeats a value it has already seen. The connection identifier lets it reject a frame from another function or another vehicle. The timestamp and the 20 ms watchdog let it reject a frame that is too old to act on. The CRC is the only check that depends on the channel's bit error rate; the sequence, identifier, and deadline are checks on the channel's behaviour, and they are the ones that carry most of the SIL 3 budget.

The CRC term is derived from the probability that a frame is corrupted at all, multiplied by the probability that the corruption passes the CRC. For independent bit errors, the first-order bound is

$$
p_{\text{res}} \le \lambda_{\text{msg}} \, T_{\text{ref}} \, n \, p_b \, 2^{-r}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(p_{\text{res}}\) | residual error probability per reference interval | 1 |
| \(\lambda_{\text{msg}}\) | safety-frame rate | 1/s |
| \(T_{\text{ref}}\) | reference interval, 3600 s | s |
| \(n\) | bits in the protected frame | bit |
| \(p_b\) | channel bit error probability | 1 |
| \(r\) | CRC width | bit |

At 100 frames per second, a 480-bit protected frame, a measured channel error probability of \(10^{-10}\), and a 32-bit CRC, the bound is \(4.0\times10^{-12}\) per hour. The CRC is not the limiting term. At \(10^{-6}\), the same arithmetic gives \(4.0\times10^{-8}\) per hour, which exceeds the communication allocation; the design would have to improve the channel, widen the CRC to 48 bits, or reduce the frame rate by a factor of three. The black channel does not make the channel irrelevant. It makes the channel's error rate an explicit input to the claim.

| Fault class | Safety-layer measure | What the measure bounds |
|:--|:--|:--|
| corruption | CRC-32C over the 60-byte PDU | undetected bit errors |
| loss | 32-bit sequence plus 20 ms watchdog | missing frames per hour |
| repetition | sequence window, four frames deep | stale frame acceptance |
| incorrect sequence | 32-bit sequence and expected next value | reordering |
| delay | timestamp plus 20 ms deadline | late command |
| insertion | 64-bit connection identifier | foreign frame acceptance |
| masquerade | connection identifier plus source identifier | foreign transmitter |

This is the black-channel principle in one sentence: the safety layer assumes that the network can corrupt, lose, repeat, reorder, delay, insert, or masquerade, and it proves that the safety function survives each of those faults. It does not assume that FlexRay is reliable, that Ethernet is priority-correct, or that the radio is polite. It also does not pretend that the network is irrelevant: the residual calculation uses the channel's measured error rate and delay distribution. The independence is architectural, not numerical. The same `Sil3Validator` and `FailsafeWatchdog` run over FlexRay or 100BASE-T1; only the channel's numbers change. The demonstrator does not make a SIL claim on its wireless links; BLE and LoRaWAN are monitoring only.

::: {.insight title="Why the safety code does not include a FlexRay driver"}
A safety function that calls a network driver to retransmit a frame has made the driver part of its proof. The black channel does the opposite: the driver moves bytes, and the safety layer decides whether the bytes are a valid safety frame. The driver can fail, restart, or be replaced by a different driver, and the safety argument still holds because the argument never depended on the driver's delivery guarantee. That is why the same safety code can run over a chassis bus, an Ethernet segment, and a radio link without a second implementation.
:::

The safety claim also has a timing side. A frame that arrives within 20 ms is not necessarily usable: the control loop needs the command before the next 5 ms cycle, and the watchdog needs to see a valid frame before the failsafe deadline. The 20 ms watchdog is four FlexRay cycles, which is long enough to ride out a single lost frame and short enough to stop the rack before the vehicle's lateral deviation becomes dangerous at 80 km/h. The watchdog is not a network timeout; it is an application deadline that the network is allowed to miss once.

### A radio has no cycle, only a budget

The second failure was quieter. A tyre-pressure sensor on the demonstrator reported every 10 seconds, and the packets were arriving. The sensor was healthy and the radio was healthy. The gateway published the last sample at 1 Hz, and the dashboard averaged the last ten samples, but the dashboard subscribed only when the driver opened the diagnostic page. The average was stable; the leak was not. By the time the warning appeared, the tyre had lost 30 percent of its pressure. The radio had no cycle to miss; it had a budget that no one had written down.

A BLE link is built from a connection interval, a slave latency, and a supervision timeout. The connection interval is the time between connection events; it can be as short as 7.5 ms and as long as 4 s, in units of 1.25 ms. The slave latency lets the peripheral skip a number of events without losing the link, which saves power but stretches the effective reporting interval. The supervision timeout is the time after which the central declares the link lost; it must be longer than the effective interval, and the specification requires it to be larger than twice the effective interval. The demonstrator's tyre sensor uses a 1 s interval, a latency of 9, and a 21 s timeout. The effective report interval is 10 s. The conservative detection bound is one effective interval for the first missing report plus one supervision timeout to declare the link lost, or 31 s. The warning deadline for a slow leak is 60 s, so the budget is met with 29 s to spare. A fast leak is handled by the sensor's local threshold, which sends an alarm event on the next connection event rather than waiting for the periodic report.

LoRaWAN replaces the connection interval with a duty cycle. The radio's time-on-air is a function of the spreading factor, the bandwidth, the coding rate, the preamble, and the payload. For a 33-byte PHY payload, which is a 20-byte application payload plus the 13-byte LoRaWAN overhead, the symbol time and the payload symbol count give the numbers in the table. The site monitor uses SF9 at 125 kHz, so its frame occupies 246.8 ms of air. The 1 percent duty cycle allows 36 s of air per hour, which is a minimum interval of 24.7 s between frames; the monitor reports every 60 s, so it uses 0.41 percent of the hour and leaves the rest for retries and join traffic.

$$
T_{\text{sym}} = \frac{2^{\text{SF}}}{B},
\qquad
N_{\text{payload}} = 8 + \max\left(\left\lceil \frac{8N_{\text{pay}} - 4\text{SF} + 28 + 16\text{CRC} - 20\text{IH}}{4(\text{SF} - 2\text{DE})} \right\rceil (\text{CR}+4), 0\right),
$$

$$
T_{\text{on-air}} = (N_{\text{preamble}} + 4.25 + N_{\text{payload}}) \, T_{\text{sym}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{sym}}\) | LoRa symbol duration | s |
| \(\text{SF}\) | spreading factor, 7 to 12 | 1 |
| \(B\) | bandwidth, 125 kHz | Hz |
| \(N_{\text{pay}}\) | PHY payload length, 33 bytes | byte |
| \(\text{CRC}\) | payload CRC present, 1 | 1 |
| \(\text{IH}\) | implicit header, 0 | 1 |
| \(\text{DE}\) | low-data-rate optimisation, 1 for SF11 and SF12 | 1 |
| \(\text{CR}\) | coding rate, 1 for 4/5 | 1 |
| \(N_{\text{payload}}\) | payload symbols | symbol |
| \(N_{\text{preamble}}\) | preamble symbols, 8 | symbol |
| \(T_{\text{on-air}}\) | frame time on air | s |

| SF | \(T_{\text{sym}}\) | Payload symbols | \(T_{\text{on-air}}\) | Minimum interval at 1 % |
|:--|:--|:--|:--|:--|
| 7 | 1.024 ms | 58 | 71.9 ms | 7.19 s |
| 9 | 4.096 ms | 48 | 246.8 ms | 24.7 s |
| 12 | 32.768 ms | 43 | 1.810 s | 181 s |

The link budget is the other half of the wireless argument. The received power is the transmit power plus the antenna gains, minus the transmit and receive losses and the path loss. The margin is the received power minus the receiver sensitivity. The table uses free-space path loss at a stated distance, which is optimistic: a vehicle body, a tyre, and a rack of site equipment all add loss. The margin is the number that has to absorb those extras.

$$
P_{\text{RX}} = P_{\text{TX}} + G_{\text{TX}} - L_{\text{TX}} - L_{\text{path}} + G_{\text{RX}} - L_{\text{RX}},
\qquad
M = P_{\text{RX}} - S_{\text{RX}}.
$$

| Term | BLE, 2.4 GHz, 10 m | LoRaWAN, 868 MHz, 1 km | Unit |
|:--|:--|:--|:--|
| \(P_{\text{TX}}\) | 0 | 14 | dBm |
| \(G_{\text{TX}}\) | 0 | 2 | dBi |
| \(L_{\text{TX}}\) | 1 | 1 | dB |
| \(L_{\text{path}}\) | 60.2 | 91.2 | dB |
| \(G_{\text{RX}}\) | 0 | 2 | dBi |
| \(L_{\text{RX}}\) | 1 | 1 | dB |
| \(P_{\text{RX}}\) | -62.2 | -75.2 | dBm |
| \(S_{\text{RX}}\) | -95 | -137 | dBm |
| \(M\) | 32.8 | 61.8 | dB |

The BLE margin is 32.8 dB at 10 m in free space; a 15 dB body loss leaves 17.8 dB, which is enough for a tyre sensor but not enough to promise a link through a loaded vehicle at 100 m. The LoRaWAN margin is 61.8 dB at 1 km with the SF12 sensitivity; the site monitor runs SF9, where the sensitivity is -129 dBm and the margin is 53.8 dB. That margin absorbs 30 dB of clutter and still leaves 23.8 dB for fading. The numbers are not a guarantee; they are a budget that can be checked against a measured RSSI and a packet error rate.

::: {.pitfall title="A radio is not a wire with a shorter cable"}
The temptation is to treat a wireless link as a cable whose length happens to be zero. The cable has a propagation delay and a bit error rate; the radio has a connection interval, a duty cycle, a retry policy, a supervision timeout, and a path loss that changes when the vehicle turns. A design that budgets only the propagation delay will pass the bench test and fail the first drive. The wireless budget has to include the time the radio is not allowed to transmit, the time it spends retrying, and the time the receiver spends asleep.
:::

Determinism, for a radio, is a budget rather than a property. The radio's timing is stochastic: the connection event can be delayed by a busy channel, the LoRa frame can collide, and the retry can be scheduled after a random backoff. The system becomes deterministic when the application states the interval, the spreading factor, the duty cycle, the retry count, and the deadline, and when the sum of those terms is smaller than the deadline. A radio property is a hope; a budget is a number that a test can fail.

### Five chapters, three frontiers

The five chapters are ordered by scope, and the dependency is not a straight line. Chapters 33 and 34 describe two channels. Chapter 35 describes the safety layer that can run over either. Chapter 36 describes the channels that have no cable. Chapter 37 describes the node that joins them. The comparison below is therefore a table of roles, not a ranking. FlexRay is the most deterministic channel in the volume, but it cannot carry a camera stream; 100BASE-T1 is the fastest, but it cannot promise a cycle without a schedule. The black channel is the only layer that turns a channel into a SIL 3 transport; BLE and LoRaWAN are the only channels that reach a sensor with no harness; the gateway is the only node that sees all of them.

| Ch | Chapter | Determinism class | Topology | Bit rate or air time | Safety role | Verification target |
|:--|:--|:--|:--|:--|:--|:--|
| 33 | FlexRay, TDMA bus | time-triggered, cycle-static | dual-channel bus, passive star or linear | 10 Mbit/s per channel, 5 ms cycle, 100 µs static slot | transport for x-by-wire, black-channel payload | static slot fit, macrotick sync, dynamic minislot bound |
| 34 | Automotive Ethernet, SOME/IP | service-oriented, priority and best-effort | 100BASE-T1 switched star | 100 Mbit/s, 1500-byte frame in 123 µs | camera and ADAS data, diagnostics, black-channel payload | SOME/IP header, DoIP routing activation, PAM3 eye |
| 35 | Black-channel safety | network-agnostic safety layer | any, over 33 or 34 | 64-byte frame, 32-bit CRC, 32-bit sequence, 20 ms watchdog | SIL 3 claim, failsafe watchdog | residual error bound, sequence window, watchdog trip |
| 36 | Industrial wireless, BLE, LoRa | event-driven, connection interval or duty cycle | point-to-point, star of stars | BLE 1 s interval, 10 s effective; LoRa SF9 246.8 ms, 1 % duty cycle | monitoring only, not safety-rated | connection interval, time-on-air, link margin |
| 37 | Protocol gateways, digital twin | store-and-forward, routing matrix | edge node with five ports | aggregate 100 Mbit/s plus wireless | monitor-only path, no control path | routing matrix, zero-copy ring, 55.4 ms latency |

Chapter 33 is the cleanest example of a schedule in the volume. A FlexRay cycle is divided into a static segment, a dynamic segment, a symbol window, and a network idle time. The static segment is a sequence of slots of equal length; every node knows which slot it owns and which slots it must listen to. The macrotick is the cluster-wide time unit, and the fault-tolerant midpoint keeps the nodes' clocks inside a window even when one crystal drifts. The chapter's problem is a node whose crystal is outside the cluster's tolerance window: the startup pattern never completes, and the cluster stays in the startup state. The invariant is that every static slot fits its frame, the macrotick sync keeps the nodes inside the midpoint, and the dynamic minislots do not overrun.

Chapter 34 is the contrast. Ethernet does not have a static slot; it has a switch with queues. SOME/IP adds a 16-byte header for the service, method, client, session, protocol version, interface version, message type, and return code, and service discovery tells a client which instances are available and which events they publish. DoIP adds an 8-byte header and a TCP connection for diagnostics, with a routing activation step that authorizes the tester before it can send a diagnostic message. The chapter's problem is a camera that publishes a 1500-byte frame every 33 ms while a diagnostic tester downloads a firmware image; the camera's frame is delayed behind the tester's bulk traffic, and the ADAS function sees a stale object. The invariant is that the SOME/IP header and length agree, the DoIP routing activation precedes every diagnostic message, and the PAM3 eye at the receiver stays open.

Chapter 35 is the layer that both channels need. It defines the black-channel frame, the CRC profiles, the sequence window, the connection identifier, and the watchdog. Its problem is a corrupted steering command that passes the network's CRC but fails the safety CRC; the validator rejects it, the watchdog sees the gap, and the failsafe relay opens. The invariant is that a frame is accepted only when the CRC matches, the sequence is inside the window, the connection identifier matches, and the timestamp is inside the deadline. The chapter also derives the residual error probability and shows why the same code runs over FlexRay, Ethernet, or a radio.

Chapter 36 is the channel with no schedule. It derives the BLE connection event, the slave latency, the supervision timeout, the LoRa symbol time, the payload symbol count, the time-on-air, and the link budget. Its problem is a tyre sensor whose 10 s periodic report is too slow for a fast leak whose first warning must arrive within 5 s; the fix is not a faster radio but a different budget, with a local threshold and an alarm event. The invariant is that the effective interval plus the timeout is inside the warning deadline, the time-on-air plus the duty-cycle wait is inside the report interval, and the link margin is positive after the body and clutter losses.

Chapter 37 is the join. It defines the routing matrix, the zero-copy ring, the per-path latency budget, and the timestamp contract. Its problem is a gateway that averages ten FlexRay samples before publishing them; the average hides a 5 ms steering peak, and the digital twin cannot reproduce the event that tripped the failsafe. The invariant is that every route is admitted by the matrix, the ring never overwrites an unowned buffer, the worst-case latency is inside the path's deadline, and every published sample carries the timestamp of its acquisition.

### The reference demonstrator

The reference machine is a steer-by-wire demonstrator built on a cut-down passenger car. The chassis backbone is a dual-channel FlexRay cluster at 10 Mbit/s with a 5 ms cycle. The static segment is 3 ms and contains 30 slots of 100 µs; each slot carries a 64-byte payload, which is 72 bytes on the wire and 57.6 µs at 10 Mbit/s. Twelve nodes use twelve slots, so the static occupancy is 691.2 µs, or 23 percent of the segment. The remaining eighteen slots are reserved for future actuators and diagnostic traffic. The dynamic segment is 1.5 ms, the symbol window is 100 µs, and the network idle time is 400 µs. The control loop closes every cycle at 200 Hz; the safety frame is sent every second cycle at 100 Hz; the failsafe deadline is 20 ms, four cycles.

The twelve FlexRay nodes are the steering column unit, the rack actuator, four brake actuators, the inertial measurement unit, the powertrain controller, the safety controller, the body gateway, the edge gateway, and a suspension controller. The edge gateway is also one of the six nodes on the 100BASE-T1 segment, which is why the demonstrator has 22 distinct devices and 23 southbound network attachments. The Ethernet segment runs at 100 Mbit/s over a switched star: two front cameras at 12 Mbit/s each, a front radar at 4 Mbit/s, a lidar at 8 Mbit/s, the ADAS controller at 1 Mbit/s, and the edge gateway, which mirrors selected streams; the five producers total 37 Mbit/s, or 37 percent of the link. A 1500-byte frame occupies 123 µs including the preamble, the FCS, and the interpacket gap. The camera deadline is 33 ms, one frame at 30 Hz; the SOME/IP service deadline is 10 ms; the DoIP diagnostic path is rate-limited to 100 kbit/s and is only enabled when the vehicle is stationary.

| Domain | Nodes | Rate or cycle | Payload | Deadline | Safety role |
|:--|:--|:--|:--|:--|:--|
| FlexRay chassis | 12 | 10 Mbit/s, 5 ms cycle, 30 slots of 100 µs | 64-byte static frames | 5 ms control, 20 ms failsafe | carries SIL 3 black-channel frames |
| 100BASE-T1 ADAS | 6 | 100 Mbit/s, 1500-byte frame in 123 µs | 37 Mbit/s aggregate | 33 ms camera, 10 ms service | monitor and ADAS, non-safety |
| BLE tyres | 4 | 1 s interval, latency 9, 10 s effective | 64-byte report | 31 s bound | monitor only |
| LoRaWAN site | 1 | SF9, 246.8 ms on-air, 60 s report | 20-byte report | 120 s | monitor only |
| OPC UA twin | 1 | 50 ms publish | 1 KiB snapshot | 60 ms sample age | monitor only |

The BLE side has four tyre sensors, one per wheel. Each sensor uses a 1 s connection interval, a slave latency of 9, and a 21 s supervision timeout, so the gateway hears from it every 10 s. It declares a silent sensor lost within 31 s, which leaves 29 s against the 60 s warning deadline. The sensor also has a local pressure threshold; a fast leak raises an alarm at the next connection event, at most 1 s later. The LoRaWAN side has one site monitor at the test track, 1 km from the gateway. It uses SF9 at 125 kHz, a 33-byte PHY payload, and a 60 s report interval; its time-on-air is 246.8 ms, its duty cycle is 0.41 percent, and its link margin is 53.8 dB at 1 km with the SF9 sensitivity. The monitor reports the site's temperature, humidity, and door state; it is not part of the vehicle's safety function.

::: {.budget title="The demonstrator budget"}
The FlexRay static segment uses 691.2 µs of 3 ms, or 23 percent. The Ethernet segment uses 37 Mbit/s of 100 Mbit/s, or 37 percent. The BLE sensors report every 10 s with a 21 s timeout, so a silent sensor is detected within 31 s against a 60 s warning deadline. The LoRaWAN monitor uses 246.8 ms every 60 s, or 0.41 percent duty cycle, with a 53.8 dB link margin at 1 km. The SIL 3 controller has a PFH budget of \(8\times10^{-8}\) per hour, with \(1.6\times10^{-8}\) allocated to the black channel and \(4.0\times10^{-12}\) consumed by the CRC term. The gateway publishes the twin every 50 ms; its worst-case sample age is 55.4 ms against a 60 ms deadline.
:::

The safety controller is a 1oo2D unit: two independent channels compare their outputs, a diagnostic monitor checks memory, clocks, and the power rail, and a failsafe relay removes power from the rack motor when the comparison fails or the watchdog expires. The controller's SFF is 95 percent, its HFT is 1, and its Type B architecture permits SIL 3. The black channel runs between the column unit and the controller, and between the controller and the rack actuator; the FlexRay network is the transport, not the safety mechanism. The controller carries a PFH budget of \(8\times10^{-8}\) per hour; the communication share is \(1.6\times10^{-8}\), the sensor share is \(1.6\times10^{-8}\), the logic share is \(2.4\times10^{-8}\), and the actuator share is \(2.4\times10^{-8}\).

The Ethernet segment is not safety-rated. The cameras, radar, and lidar feed the ADAS function, which issues warnings and a bounded steering assist, but the assist is always mediated by the safety controller and the chassis command. A camera failure degrades the assist; it does not remove the driver's ability to steer. The SOME/IP services are protected by the transport's checksums and the application's plausibility checks, not by a SIL claim. The DoIP tester is a service tool: it can read the safety controller's diagnostic log, but it cannot write a safety parameter while the vehicle is moving.

### The gateway contract and the twin

The edge gateway has five ports: FlexRay, 100BASE-T1, BLE, LoRaWAN, and the site Ethernet that carries OPC UA. It is a member of both the chassis and the ADAS segments, and it is the only node that sees all four southbound channels. Its job is not to control anything. Its job is to move selected data northbound without disturbing the southbound schedules, and to attach enough time to each sample that the digital twin can reconstruct what happened.

The routing matrix is a fixed table compiled into the gateway. Each row states the source, the destination, the payload, the direction, the maximum rate, the maximum latency, and the safety class. A route that is not in the table is not forwarded, and a route whose safety class is "prohibited" is not forwarded even if the payload is well formed. The matrix admits no row from OPC UA, BLE, or LoRaWAN to the FlexRay chassis, and no row from OPC UA to the 100BASE-T1 segment. That absence is the safety contract: the gateway can observe the chassis, but it cannot command it.

| Source | Destination | Payload | Direction | Max rate | Max latency | Safety class |
|:--|:--|:--|:--|:--|:--|:--|
| FlexRay chassis | OPC UA twin | 64-byte safety and status snapshot | monitor | 100 Hz | 60 ms | monitor only |
| FlexRay chassis | 100BASE-T1 tester | diagnostic log | on demand | 100 kbit/s | 20 ms | service only, vehicle stationary |
| 100BASE-T1 ADAS | OPC UA twin | object list and lane model | monitor | 20 Hz | 60 ms | monitor only |
| BLE tyres | OPC UA twin | pressure and temperature | monitor | 0.1 Hz | 10 s | monitor only |
| LoRaWAN site | OPC UA twin | site alarm and environment | monitor | 1/60 Hz | 60 s | monitor only |
| OPC UA twin | FlexRay chassis | any control | denied | 0 | not applicable | prohibited |

The zero-copy ring is the gateway's memory contract. It has 64 descriptors, each pointing to a 1536-byte buffer, for 96 KiB of static storage. The FlexRay receive interrupt writes the frame length, the source port, the sequence number, and the ingress timestamp into the next descriptor, publishes it to the router with a release store, and returns. The router reads the descriptor, looks up the route, encodes the OPC UA payload, and releases the descriptor. The ring never allocates, never copies a payload between ports, and never blocks the interrupt. If the ring is full, it drops the oldest monitor sample and increments a counter; it does not overwrite a descriptor that the router still owns. The control path is not in the ring, because there is no control path.

| Stage | Worst case | Cumulative |
|:--|:--|:--|
| FlexRay cycle wait | 5.0 ms | 5.0 ms |
| Receive interrupt to ring | 0.10 ms | 5.10 ms |
| Route lookup and transform | 0.05 ms | 5.15 ms |
| OPC UA encoding | 0.20 ms | 5.35 ms |
| Publish queue | 50.0 ms | 55.35 ms |
| Ethernet serialization, 1 KiB | 0.082 ms | 55.43 ms |
| **Total** | | **55.4 ms** |

The latency budget is stated from the instant the FlexRay frame is acquired to the instant the OPC UA message is on the wire. The 5 ms cycle wait is the worst case for a frame that arrives just after the gateway's slot; the 50 ms publish queue is the OPC UA publishing interval; the 0.082 ms serialization is 1 KiB at 100 Mbit/s. The total is 55.4 ms, which is inside the twin's 60 ms deadline. The budget is not an average, and it is not a measurement of a quiet bench: each term is the worst case of its stage, and the sum is the number the design has to meet.

The twin is fed by timestamped samples, not by averages. An average over 50 ms hides the 5 ms steering peak that tripped the failsafe; it also mixes samples from different FlexRay cycles, so the twin cannot tell which command preceded which response. The gateway attaches the FlexRay cycle number and the macrotick offset at ingress, and the OPC UA message carries the sample time, the source, the quality, and the value. The twin stores the sample as a tuple, not as a smoothed curve. When the vehicle returns to the workshop, the engineer can replay the exact sequence: cycle 1042, macrotick 317, steering angle 12.4 degrees, rack position 12.1 degrees, safety state operational; cycles 1043 to 1045, no frame; cycle 1046, watchdog trip and failsafe at 20 ms. An average would have shown a smooth line and no event.

::: {.pitfall title="The twin is not a control path"}
A digital twin that can write back to the vehicle is a control path with a new name. The moment the twin's write is enabled, the gateway's failure modes enter the safety claim, the twin's latency enters the control loop, and the network's availability becomes a safety property. The demonstrator forbids that path in the routing matrix. The twin observes, and the observation is bounded; it does not command. A programme that wants a closed-loop twin must treat the return path as a safety function and prove it with the same rigour as the chassis loop, not as a dashboard feature.
:::

The twin also needs a common time base. The gateway's OPC UA timestamp is taken at ingress, and the site's OPC UA subscriber compares it with its own clock. If the two clocks drift, the twin's age calculation is wrong even when the network is fast. The demonstrator disciplines the gateway and the subscriber from the same PTP grandmaster that Chapter 28 defines, and it stores the PTP time, not the local uptime, in the sample. The timestamp is the one field that makes the twin a record of the vehicle rather than a record of the gateway.

### How to read this volume

Read Chapter 33 and Chapter 34 first, in either order. They are the two channels the rest of the volume reasons about: a time-triggered bus with a static slot, and a switched Ethernet with a service header. Chapter 35 is the safety layer that runs over both; it assumes you know what a frame is and what a cycle is, but it does not assume that either channel is reliable. Chapter 36 is the channel with no cable, and Chapter 37 is the node that joins the cabled and wireless domains. A reader who comes from Volume VI should read Chapter 33 as the contrast to TSN: FlexRay has a schedule without a switch, while Ethernet has a switch without a schedule unless TSN adds one. A reader who comes from Volume III should read Chapter 34 as the contrast to CAN: the payload is larger, the addressing is service-oriented, and the determinism is no longer in the arbitration.

```text
  33  FlexRay ---------+
      TDMA, macrotick  |
                       +--> 35  Black channel
  34  Automotive Eth --+        CRC-32C, sequence,
      SOME/IP, DoIP             timeout, SIL 3
                                 |
  36  BLE / LoRaWAN -------------+
      interval, time-on-air      |
                                 +--> 37  Gateway / twin
                                        matrix, zero-copy, timestamp
```

The lab ladder is the one the earlier volumes use. **Lab 1 — Guided** reproduces a trace, a budget, or a frame from the chapter and asks for observed values. **Lab 2 — Independent** removes one scaffold, changes one assumption, and requires a new test that fails when the invariant breaks. **Lab 3 — Challenge** adds a fault at the least convenient point, a second channel, or a deadline that the current budget cannot meet, and requires a budget and evidence. An unmeasured challenge is a story, not an exercise. The fault injection in Chapter 35 is the spine of the volume: corrupt a frame, drop a frame, and replay a frame, and show that the validator and the watchdog catch each one.

### Verification

Every chapter's core invariant is a host test in `code/tests/`. The tests are named `test_ch33` through `test_ch37`. Each includes the chapter header and `test_support.hpp`, uses the `CHECK` macro, and returns `embedded::test::finish("test_chNN")`. The test must fail when the invariant is broken, not merely execute the happy path. A test that passes with the mechanism removed is a manuscript defect, because it proves only that the code ran.

| Chapter | Host test | What it proves | Target measurement |
|:--|:--|:--|:--|
| 33 | `test_ch33` | Every static slot fits its frame, the macrotick sync stays inside the fault-tolerant midpoint, and the dynamic minislots do not overrun. | Analyzer: FlexRay cycle and slot timing; scope: sync signal |
| 34 | `test_ch34` | The SOME/IP header and length agree, the DoIP routing activation precedes the diagnostic message, and the PAM3 eye is open. | Analyzer: SOME/IP and DoIP traffic; scope: PAM3 eye at the receiver |
| 35 | `test_ch35` | The CRC-32C rejects a corrupted frame, the sequence window rejects a replay, and the watchdog trips at 20 ms. | Fault injector: corrupt, drop, replay; timer: failsafe relay |
| 36 | `test_ch36` | The BLE interval and latency arithmetic meet the detection deadline, the LoRa time-on-air fits the duty cycle, and the link margin is positive. | Air sniffer: connection events; spectrum analyzer: RSSI and packet error rate |
| 37 | `test_ch37` | The routing matrix denies the control path, the zero-copy ring never overwrites an unowned buffer, and the latency budget is inside 60 ms. | OPC UA client: sample age; scope: ring producer and consumer indices |

The commands below are normative. A chapter is not finished until the compile and the test pass with the full warning set.

```bash
g++ -std=c++20 -Wall -Wextra -Werror -pedantic -Wconversion \
    -Wsign-conversion -Wshadow -Wundef -fno-exceptions -fno-rtti \
    -Icode/include -Icode/tests code/tests/test_ch33.cpp -o /tmp/test_ch33
/tmp/test_ch33

make verify-code
make check-links
```

Substitute the chapter number for `ch33`. The first command compiles one test with the full warning set; the second runs it. `make verify-code` configures `code/` with CMake, compiles every host test, and runs CTest. `make check-links` scans the Markdown for unresolved relative links. The flags are contract: `-Wconversion` catches the narrowing that turns a 32-bit macrotick difference into a wrapped 16-bit slot offset, and `-Werror` makes that a build failure rather than a warning in a log.

::: {.note title="The host is not the vehicle"}
A host test can prove the slot arithmetic, the SOME/IP length, the CRC, the sequence window, the time-on-air, the link-budget sum, the routing matrix, and the ring ownership. It cannot prove a FlexRay eye at −40 °C, a BLE body loss in a loaded vehicle, a LoRa antenna gain on a wet roof, or a gateway's behaviour when the 12 V rail dips during crank. Those are measured on the bench and on the track. The host test is evidence for the logic; the measurement is evidence for the budget.
:::

::: {.checkpoint title="Before you start"}
You need two FlexRay nodes with transceivers and a cluster harness, a 100BASE-T1 media converter and a managed switch, a BLE development board, a LoRaWAN gateway and node, a scope with at least 200 MHz of bandwidth, a protocol analyzer that decodes FlexRay and Ethernet, a spectrum analyzer for RSSI and packet-error-rate measurements, and a fault injector that can corrupt, drop, and replay a frame. The SIL lab needs a two-channel safety board or a simulated 1oo2D; the host tests need only `g++` and `make`. A GPS-disciplined time source is useful for the PTP and twin measurements, but it is not required for the host tests.
:::

### Connections

Volume VII stands on the six volumes before it, Chapters 1 through 32. Chapter 1's linker script and vector table place the FlexRay interrupt handler, the Ethernet interrupt handler, and the BLE radio interrupt handler in the same table as the reset handler; the table is the first place where the three frontiers meet. Chapter 2's C++20 subset is the implementation style: fixed-capacity rings, no exceptions, no RTTI, no heap in the receive path, and explicit conversions at every register and timestamp boundary. Chapter 3's exception model is the receive path, including the priority grouping that decides whether a FlexRay slot interrupt loses to a higher-priority motor-control interrupt. Chapter 4's DMA ownership rules are the model for the gateway's zero-copy ring: the producer publishes a descriptor, the consumer releases it, and neither side infers ownership from a length. Chapter 5's timer model is the macrotick and the PTP time base; Chapter 6's watchdog and fault log are the recovery policy for a node that stops sending.

Volume II supplies the concurrency. Chapter 7's context switch is the boundary between the FlexRay interrupt and the safety task; the static queue between them is what makes the boundary safe. Chapter 8's response-time analysis gives the 5 ms chassis cycle, the 10 ms safety frame, and the 20 ms failsafe deadline their justification; the same worst-case discipline is why the wireless budget states a detection bound rather than an average. Chapter 9's zero-copy pool is the gateway ring's ancestor: a descriptor, a BLE report, and an OPC UA message all borrow a fixed buffer and return it, and none allocates in the interrupt. Chapter 10's safety supervisor and MISRA discipline supply the vocabulary for the SIL claim, the black-channel argument, and the evidence that a missed cycle is contained rather than merely logged.

Volume III is the bus contrast. Chapter 11's CAN bit timing is the ancestor of FlexRay's timing, but CAN arbitrates while FlexRay schedules; the absence of arbitration is why a FlexRay slot has a fixed length and a CAN frame does not. Chapter 12's M_CAN controller moves frames between message RAM and the bus, which is the same producer and consumer problem as the FlexRay message RAM and the gateway ring. Chapter 13's fault confinement is the policy behind a node that must be removed from the cluster without stopping the cycle. Chapter 14's DBC serialization and code generation are the ancestors of SOME/IP's payload descriptions and the digital twin's information model; Chapter 15's J1939 address claim is the ancestor of the connection identifier that the black channel uses to reject a foreign frame. Chapter 16's CANopen object dictionary is the ancestor of the service registry that SOME/IP's service discovery provides, and Chapter 17's ISO-TP segmentation is the contrast to DoIP's TCP transport and SOME/IP's UDP datagrams.

Volume IV supplies the board-level links below the chassis. Chapter 18's UART and RS-485 framing is the physical-layer contrast to 100BASE-T1's PAM3; the same question, how a receiver recovers a clock, has a different answer. Chapter 19's Modbus transaction is the contrast to a SOME/IP method call: one is a request and a response over a serial line, the other is a service invocation over a switched network. Chapter 20's SPI and QSPI DMA transfers are the local ancestor of the Ethernet DMA engine, and their setup and hold margins are the same eye-margin problem at a shorter distance. Chapter 21's I2C pull-up window is the local bus behind a sensor, and Chapter 22's 1-Wire, LIN, and SENT links are the service and actuator links below the chassis; LIN's schedule is a small-scale FlexRay, and SENT's nibble framing is a small-scale sensor link.

Volume V is the nearest neighbour on the plant side. Chapter 23's PROFIBUS DP token and slot time are the ancestors of FlexRay's cycle and static slot; the migration from DP to PROFINET is the same process image with a new envelope. Chapter 24's DeviceNet and CIP connection model is the ancestor of SOME/IP's service and event model: the same producer and consumer pattern, a different transport. Chapter 25's HART loop is the analog contrast to a digital sensor, and its burst interval is the same publication contract as OPC UA PubSub. Chapter 26's BACnet MS/TP token is the contrast to a scheduled chassis cycle, and Chapter 27's ISOBUS object pool is the ancestor of the twin's information model. The gateway contract of Chapter 37 generalises the seam that Volumes V and VI cross at the plant backbone.

Volume VI is the direct predecessor. Chapter 28's Ethernet MAC, PHY, and PTP pipeline is the same pipeline that 100BASE-T1 uses, with PAM3 over one twisted pair instead of the 4B/5B of 100BASE-TX or the four pairs of 1000BASE-T. Chapter 29's EtherCAT frame-in-flight is the contrast to FlexRay's static slot: EtherCAT processes the frame as it passes, while FlexRay schedules the frame before it is sent. Chapter 30's PROFINET IRT red phase is the industrial cousin of FlexRay's static segment; both reserve a window and protect it with a schedule. Chapter 31's EtherNet/IP connection and RPI are the ancestors of SOME/IP's service instance and eventgroup. Chapter 32's gPTP, gate list, and OPC UA PubSub are the time base and the payload of the digital twin; the twin's 50 ms publication is a PubSub interval, and its timestamp is a PTP timestamp.

Appendix A holds the Cortex-M registers that the FlexRay, Ethernet, and radio paths use. Appendix B holds the STM32 FDCAN message RAM that Volume III builds on; it is the contrast to the FlexRay message RAM and the gateway ring, because all three are fixed-capacity producer and consumer structures, and all three fail when ownership is inferred rather than stored. Appendix C holds the worked solutions to every exercise in this volume, chapter by chapter. Appendix D places FlexRay, automotive Ethernet, BLE, LoRaWAN, CAN, CAN FD, LIN, and the industrial fieldbuses side by side, with columns for protocol, volume, bit rate, maximum payload, determinism class, topology, physical medium, clock-sync precision, safety-certification support, and MCU peripheral requirements. The matrix is the map of the seven volumes; the chapters are the territory.

The seven volumes began with a linker script and a vector table. They end with a vehicle that can steer, see, sense, and report, and with a proof that each of those actions is bounded. The deterministic bus was never the destination. The destination is a system that remains trustworthy when the bus, the radio, and the gateway are all imperfect. That is the loop this volume closes.
