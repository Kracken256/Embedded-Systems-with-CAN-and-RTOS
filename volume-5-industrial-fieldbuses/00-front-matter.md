# Volume V — Industrial Fieldbuses

::: {.partintro title="About Volume V"}
Volume V is about the buses a plant already owns. PROFIBUS DP and PA, DeviceNet and CIP, HART on the 4–20 mA loop, BACnet MS/TP, and ISO 11783 ISOBUS were selected years before the current control system, and they will outlive it. The volume treats each as a time-and-topology contract: a medium, a termination, a node count, a token or arbitration rule, a cycle time, and an approval profile that the installation inherited. Five chapters derive the mechanism that makes each contract enforceable and prove it with a host test. The reference plant is a water-treatment line with a 1.5 Mbit/s PROFIBUS backbone, a hazardous-area PA segment, a DeviceNet conveyor cell, a HART pressure loop, a BACnet MS/TP HVAC segment, and an ISOBUS implement on the service tractor. The volume ends at the seam where a new Ethernet backbone meets the legacy bus, and asks who owns the latency there.
:::

### The plant chooses the bus

The water-treatment line was commissioned in 1998, and it has had three control systems since. The first was a rack of proprietary loop controllers, the second a PLC with a serial supervisory link, and the third the current controller with an Ethernet backplane and a PROFIBUS edge. The marshalling cabinets, the 4–20 mA loops, the shielded RS-485 trunk, the CAN drop to the sludge conveyor, and the terminations in the field have not been replaced. Each new controller was selected because it could speak to what was already buried in the ground. The protocol changed at the cabinet; the cable stayed.

That pattern is the thesis of this volume. An industrial fieldbus is a time-and-topology contract inherited from the plant, not a protocol chosen on a datasheet. The datasheet lists a bit rate, a node count, and a frame size. The plant adds the length of the trunk, the number of spurs, the termination that is actually fitted, the supply voltage at the far end, the hazardous-area certificate, the scan list, the watchdog, and the process deadline that the loop must meet. Those are not configuration details appended to the protocol. They are the contract the protocol must satisfy, and they were fixed long before the firmware team arrived.

The contract has three inheritances. The first is **topology**: where the cable runs, how many segments a repeater divides it into, which end is terminated, where the screen is bonded, and how much power the segment can deliver. The second is **time**: the cycle time the process needs, the token rotation the masters can afford, the watchdog the slaves will enforce, and the burst interval a transmitter will accept. The third is **approval**: the Ex certificate for a hazardous area, the SIL claim for a safety function, the conformance listing for a BACnet device, and the agricultural safety level for an implement. A design that satisfies the protocol text and misses one inheritance is not a working fieldbus. It is a bench that has not yet met the plant.

Legacy coexistence follows from the same fact. The 4–20 mA loop is not an obsolete predecessor to the digital bus; it is the control path, and HART is the diagnostic signal riding on top of it. RS-485 multi-drop is not one protocol either: PROFIBUS DP, BACnet MS/TP, and Modbus RTU share the same differential pair and differ in framing, token policy, and application model. CAN is the other installed medium, carrying DeviceNet at the cell and ISOBUS on the implement bus. Ethernet is the new backbone, and it does not replace the edge. It meets the edge at a gateway, and the gateway is where two independent time bases become one system. Migration is therefore a re-layering, not a replacement: the process image stays, the engineering units stay, and the wire at the last metre usually stays.

::: {.designcard title="The volume invariant"}
An industrial fieldbus is correct only when five contracts hold at once: the medium and termination, the topology and address plan, the token or arbitration budget, the process cycle and watchdog, and the safety or approval envelope. A gap in one appears as a symptom in another, so each is proved where it is defined rather than inferred from a bus that happens to run.
:::

The cost of ignoring the contract is rarely a dead bus. It is a bus that works in the cabinet and fails on a cold morning, a slave that drops only when a recipe grows by thirty bytes, a conveyor that stops because a replacement drive arrived with the same MAC ID, or an HVAC segment that freezes because two controllers answer to address 7. In each case the protocol behaved as written. The installation had crossed a boundary that no one had written down. The chapters in this volume make those boundaries explicit, derive them from the medium and the schedule, and attach a host test that fails when the boundary moves.

### Five buses, one question

The useful comparison is not "which bus is fastest". It is "which mechanism bounds the worst case, and what does that mechanism cost in the plant". A 31.25 kbit/s PA segment can be more predictable than a 100 Mbit/s Ethernet backbone if its cycle is scheduled and the backbone is not. A 500 kbit/s DeviceNet cell can carry a tighter I/O deadline than a 10 Mbit/s PROFIBUS segment if the CIP connection is periodic and the DP scan list is long. Speed is a medium property; determinism is a schedule property.

This volume uses four determinism classes, each named for the mechanism that supplies the bound:

- **Class S, schedule.** A master owns a cyclic scan list, and the worst case is the list plus the telegram time. PROFIBUS DP cyclic exchange is the reference.
- **Class T, token.** A token passes among masters, and the rotation time bounds access. PROFIBUS masters and BACnet MS/TP are the reference.
- **Class P, priority.** A CAN identifier arbitrates the bus, and the worst case for a given priority is bounded by the higher-priority load. DeviceNet and ISOBUS are the reference.
- **Class Q, query.** A master requests, a device answers, and the bound is the transaction timeout plus the retry policy. HART is the reference.

No bus is purely one class. PROFIBUS combines S and T; DeviceNet combines P for I/O with Q for explicit messaging; BACnet combines T with a query for each object; ISOBUS combines P with a transport session. The table names the dominant mechanism, because that is the one a designer must budget first.

| Bus and chapter | Medium | Topology | Bit rate | Maximum nodes | Determinism class | Frame size | Safety and approval |
|:--|:--|:--|:--|:--|:--|:--|:--|
| PROFIBUS DP, PA (Chapter 23) | DP: shielded twisted pair, RS-485; PA: MBP, power and data on one pair | Linear trunk with stubs; token ring among masters, master-slave polling; PA trunk and spurs | DP 9.6 kbit/s to 12 Mbit/s; PA 31.25 kbit/s | DP 126 addresses, 32 per segment; PA 32 per segment | S and T | DP 244 bytes of user data; PA uses the same FDL | PROFIsafe SIL 3 over DP; PA Ex ia IIC with FISCO or Entity assessment |
| DeviceNet, CIP (Chapter 24) | Shielded twisted pair, two signal wires plus 24 V power | Trunkline and dropline, powered | 125, 250, 500 kbit/s | 64 MAC IDs | P for I/O, Q for explicit | 8-byte classical CAN frame; CIP fragments at 6 bytes | CIP Safety SIL 3; ODVA conformance; NEC Class 2 power |
| HART (Chapter 25) | 4–20 mA current loop with Bell 202 FSK superimposed | Point-to-point, or multidrop in digital-only mode | 1200 bit/s | 15 devices in multidrop | Q | 11-bit character; up to 253 data bytes in a long frame | Ex ia loop; SIL 2 or SIL 3 instruments; the FSK signal is not the safety function |
| BACnet MS/TP (Chapter 26) | Shielded twisted pair, RS-485 | Daisy-chain segment; token ring among masters, polled slaves | 9.6 to 115.2 kbit/s | 127 addresses | T | APDU up to 480 bytes; 8-byte header plus CRCs | BTL listing; UL 864 for smoke control; not a SIL bus |
| ISO 11783 ISOBUS (Chapter 27) | Shielded twisted quad, classical CAN | Linear implement bus with a breakaway connector | 250 kbit/s | 253 addresses | P | 8-byte CAN frame; ETP reassembles the object pool | ISO 25119 agricultural safety level; AEF conformance |

The mediums divide the volume as much as the protocols do. RS-485 is the workhorse of the process and building industries: it is cheap, differential, tolerant of common-mode noise, and limited by cable length against bit rate. PROFIBUS DP uses it with a 9-pin D-sub and an active termination of 390 Ω to 5 V, 220 Ω across the pair, and 390 Ω to ground; BACnet MS/TP uses the same pair with a 120 Ω termination and a bias network. CAN is the workhorse of the cell and the implement: it arbitrates nondestructively, carries eight bytes per frame, and pushes the address plan into the identifier. DeviceNet adds 24 V power and a MAC-ID claim; ISOBUS adds a 29-bit J1939 identifier and a virtual terminal. HART is the analog outlier: the 4–20 mA current is the process signal, and the FSK tones are a low-speed diagnostic channel that shares the same copper. MBP is the powered, intrinsically safe variant of PROFIBUS, and its power budget is as important as its data rate.

Safety and approval are not a single axis. PROFIsafe is functional safety over a black channel; Ex ia is explosion protection at the physical layer; BTL is interoperability conformance; ISO 25119 is agricultural machinery safety. A certificate constrains the circuit, the software, and the documentation, but it does not prove that a cycle closes. The two questions must be asked separately: does the installation satisfy its approval, and does the schedule satisfy its deadline? A bus can pass the first and miss the second.

### The five chapters

The five chapters are arranged as a pair of contrasts. Chapters 23 and 26 both use a token; Chapters 24 and 27 both use CAN arbitration; Chapter 25 is the analog query channel that sits underneath both. The order is not a dependency chain in the strict sense, but it is a reading order: the token budget and the powered segment of Chapter 23 establish the vocabulary that Chapter 26 reuses, and the CAN identifier and connection discipline of Chapter 24 establish the vocabulary that Chapter 27 extends to an object pool.

| Ch | Chapter | Question it answers | Invariant it proves | Host test |
|:--|:--|:--|:--|:--|
| 23 | PROFIBUS DP, PA | How does a token ring share a segment among masters, and how does a powered MBP segment deliver every device inside its hazardous-area budget? | A DP segment is valid only when the worst-case token rotation fits the target rotation and the smallest slave watchdog, and a PA segment is valid only when current, power, far-end voltage, spur length, and cable energy all fit the FISCO envelope. | `test_ch23` |
| 24 | DeviceNet, CAN, CIP | How does a CAN identifier carry a producer address, and how does a CIP connection bind two nodes to a packet rate? | A DeviceNet segment is valid only when every MAC ID is claimed by exactly one node before it produces an identifier, and every connection is admitted only inside its four-EPR watchdog with a service, path, and fragment count it can carry. | `test_ch24` |
| 25 | HART, FieldComm | How do two FSK tones ride on a 4–20 mA loop without disturbing the process signal, and when may a transmitter burst? | A HART loop is valid only when the DC voltage budget leaves the transmitter above its minimum terminal voltage, the modulator advances phase continuously, the demodulator resolves both tones inside one bit, and a burst interval exceeds the slowest command plus turnaround. | `test_ch25` |
| 26 | BACnet MS/TP, LonWorks | How does a token bus keep exactly one master speaking, and how does an APDU tag describe its own length? | A BACnet MS/TP segment is valid only when exactly one master holds the token, both CRCs pass, and every APDU tag is decoded to its length before the next tag is read. | `test_ch26` |
| 27 | ISO 11783, ISOBUS | How does a virtual terminal receive an object pool, and how does an extended transport session carry it across a classical CAN bus? | An ISOBUS client is valid only when every object in the pool is reachable from the working set, the upload fits the VT's declared memory, and every ETP packet is acknowledged inside its window with a reassembled length equal to the declared length. | `test_ch27` |

Chapter 23 derives the token rotation from four terms per station: the token frame, the token-pass idle gap, the telegram, and the synchronisation pause. It then adds the station delay responder and the slot time, because a rotation that fits the target but not the responder window produces retries that consume the margin twice. The second half is MBP: a 31.25 kbit/s Manchester current loop that carries power and data on the same pair. The chapter checks segment current, source power, far-end voltage, and stored cable energy. In a hydrogen area the energy limit often binds before the power limit, which is why a segment can pass a wattage calculation and fail its ignition assessment.

Chapter 24 starts from the CAN identifier. DeviceNet partitions the 11-bit space into four groups, puts the producer's MAC ID in the identifier, and leaves the destination in the first data byte. That choice is why a duplicate MAC ID is invisible at the CAN layer: two scanners with the same address emit bit-identical frames. The chapter makes the duplicate claim a state machine with two broadcasts and a listening interval, then builds the CIP connection table, the explicit-message path, the six-byte fragment, and the four-EPR watchdog. The watchdog is the liveness contract; the fragment counter is the integrity contract; the claim is the identity contract.

Chapter 25 is the analog exception. A HART transmitter modulates a current of about ±0.5 mA onto the 4–20 mA loop at 1200 and 2200 Hz, one bit at a time, with a start bit, eight data bits, odd parity, and a stop bit. The loop must still have enough voltage at 22 mA for the transmitter, and the receiver must separate the two tones inside a single 833 µs bit. The chapter derives the phase-continuous modulator, the quadrature correlator, the frame checksum, and the burst state machine. Burst mode is not a free-running stream: it is a scheduled publication whose interval must exceed the slowest command response plus the turnaround, or the primary master and the burst transmitter will talk over each other.

Chapter 26 returns to the token, this time on a building automation segment. BACnet MS/TP has a seven-phase master state machine, five named timers, a header CRC-8, a data CRC-16, and an APDU tag encoding that carries its own type and length. The token guarantees that one master speaks; the CRCs prove the frame survived the wire; the tags prove the bytes mean the property the sender intended. The chapter contrasts the deterministic token ring with LonTalk's predictive p-persistent CSMA/CD, which reduces collisions but cannot make the same worst-case promise. That contrast is the reason MS/TP remains the choice for large, slow HVAC trunks.

Chapter 27 extends CAN to an implement. ISO 11783 uses the J1939 identifier and adds a Virtual Terminal, a Task Controller, and an object pool. The pool is a graph of objects with stable IDs; the working set selects what the operator sees; the upload state machine negotiates a version and a memory budget. When the pool exceeds what a single CAN frame or a short transport session can carry, the Extended Transport Protocol reassembles it in packets with a sequence and a window. The invariant is a reachability property, not a byte count: an object that is not reachable from the working set is not displayed, and an object whose ID changes across a power cycle is a different object to the VT.

### The reference plant

The reference plant is a municipal surface-water treatment line rated at 40,000 m³ per day. It draws from a river, coagulates and flocculates, settles, filters, disinfects, and stores in a clearwell. The process is slow in human terms and demanding in control terms: a filter backwash is a sequence of valve and pump states that must complete in order, a chlorine dose must track flow within seconds, and a clearwell level must never cross its low limit. The plant is also a museum of fieldbus generations, which is why it is the right reference.

The controller is an STM32G474-class PLC rack with a PROFINET backplane. The field network is a PROFIBUS DP backbone at 1.5 Mbit/s, split into two segments by a repeater at the filter gallery. Segment A runs 180 m from the motor control centre to the gallery and carries the PLC master, two remote I/O racks, six valve islands, two motor starters, and the DP/PA coupler. Segment B runs 160 m from the gallery to the clearwell and carries the engineering master, four remote I/O racks, two chlorination controllers, and the clearwell level transmitter. Both segments are terminated at their physical ends with the PROFIBUS active network: 390 Ω to the 5 V supply, 220 Ω across A and B, and 390 Ω to ground, which presents about 110 Ω differentially and holds the idle level near 1.1 V. The repeater is a station, not a wire; its turnaround is part of the slot budget.

The PA segment hangs from a DP/PA coupler on Segment A. It has six devices: a pressure transmitter on the filter header, a level transmitter in the clearwell, a flow transmitter on the influent, a pH analyser, a chlorine analyser, and a turbidity analyser. The trunk is 520 m of MBP cable, with four spurs of 15 m each. The coupler supplies a nominal 17.5 V and includes a 60 Ω FISCO barrier. Each end of the trunk is terminated with 100 Ω in series with 1 µF, which presents about 50 Ω at the 31.25 kHz Manchester rate and blocks DC. The six devices draw 15 mA each, so the segment current is 90 mA. The loop resistance is 44 Ω/km, which gives 25.5 Ω over 580 m; with the barrier, the total is 85.5 Ω, and the drop at 90 mA is 7.7 V. The far end sees 9.8 V at a 17.5 V source, which is 0.8 V above the 9 V floor. That margin is the contract, and it is why the seventh device was refused.

The DeviceNet cell is the sludge dewatering conveyor. A scanner at MAC 0 controls six variable-frequency drives at MAC 1 through 6, four photoeyes at MAC 7 through 10, and two CIP Safety I/O blocks at MAC 11 and 12. The trunk is 90 m of thick cable with 24 m of cumulative drops, terminated with 121 Ω at both ends and powered at 24 V. The drives use a 10 ms polled connection; the photoeyes use change-of-state with a 2 s heartbeat; the safety blocks use a 20 ms connection with a 40 ms watchdog. The cell stops if a drive's connection closes, if a photoeye's heartbeat misses four periods, or if the safety pair disagrees.

The HART loop is the filter backwash pressure transmitter. It is a 24 V loop with a 250 Ω sense resistor in the PLC analog input and a 200 Ω barrier, for 450 Ω of loop resistance. The cable is 280 m of shielded twisted pair. The transmitter's 4–20 mA output is the control signal; the HART digital signal carries the secondary variable, the device status, and the configuration. The PLC is the primary master and polls once per second. The maintenance laptop is the secondary master and connects only during a calibration window. The transmitter is configured for burst mode at a 2 s interval, which is longer than the slowest command response plus the turnaround, so the burst and the poll can share the loop without colliding.

The BACnet MS/TP segment serves the chemical building's HVAC. It is 600 m of shielded twisted pair at 38.4 kbit/s, with 120 Ω termination at both ends and a bias network at the router end. Six masters share the token: the supervisory controller, three air-handling unit controllers, the chiller controller, and the boiler controller. Fourteen VAV controllers are slave-only nodes, polled by their AHU master. The design token rotation is 1.8 s in the worst case, and the normal rotation is about 600 ms. The supervisory controller subscribes to change-of-value for the space temperatures and writes a 15-minute schedule. The segment is not safety-rated; the smoke-control dampers are on a separate listed network, because a BTL listing is not a SIL claim.

The ISOBUS bus is on the service tractor that spreads lime sludge on the plant's land-application fields. The tractor ECU, the virtual terminal, the task controller, the implement ECU, the rate controller, and a sensor node share an 18 m implement bus at 250 kbit/s, terminated with 120 Ω at both ends and joined by the ISO 11783 breakaway connector. The implement's object pool is 256 KiB. The VT updates its screen every 200 ms, the task controller sends section commands every 100 ms, and the object pool upload uses ETP and takes about 19 s at 250 kbit/s. The upload happens once per implement change, not once per field.

| Segment | Protocol | Medium and rate | Nodes | Cable length | Termination | Cycle |
|:--|:--|:--|:--|:--|:--|:--|
| DP backbone, segment A | PROFIBUS DP | RS-485, 1.5 Mbit/s | 1 master plus 11 slaves and coupler | 180 m | 390/220/390 Ω at each end; repeater at gallery | 10 ms |
| DP backbone, segment B | PROFIBUS DP | RS-485, 1.5 Mbit/s | 1 master plus 8 slaves | 160 m | 390/220/390 Ω at each end | 10 ms |
| PA segment | PROFIBUS PA | MBP, 31.25 kbit/s, 17.5 V, 60 Ω barrier | 6 devices | 520 m trunk plus 4 × 15 m spurs | 100 Ω plus 1 µF at each end | 800 ms |
| DeviceNet cell | DeviceNet, CIP | Shielded twisted pair, 500 kbit/s, 24 V | 1 scanner plus 12 devices | 90 m trunk plus 24 m drops | 121 Ω at each end | 10 ms polled; 20 ms safety |
| HART loop | HART | 4–20 mA with Bell 202 FSK, 1200 bit/s | 1 transmitter plus 2 masters | 280 m | No bus termination; 450 Ω loop resistance | 1 s poll; 2 s burst |
| BACnet segment | BACnet MS/TP | RS-485, 38.4 kbit/s | 6 masters plus 14 slaves | 600 m | 120 Ω at each end; bias at router | 1.8 s worst-case token rotation |
| ISOBUS implement | ISO 11783 | Twisted quad, 250 kbit/s | 6 ECUs | 18 m | 120 Ω at both ends | 200 ms VT; 100 ms TC |

The traffic budget is what makes those cycle times credible. On the DP backbone, an 18-slave scan with a 12-byte request and a 24-byte response is 396 bits per exchange, or 264 µs at 1.5 Mbit/s, and the station delay responder adds 150 bit times, or 100 µs. Eighteen exchanges therefore occupy about 6.55 ms. The two masters add 216 bit times each for token, idle gap, and synchronisation, or 0.29 ms, which leaves 3.16 ms of the 10 ms cycle for diagnostics and retries. On the PA segment, a 24-byte exchange is 264 bits, or 8.45 ms at 31.25 kbit/s; six devices occupy 51 ms of an 800 ms cycle, so PA is a power and distance medium, not a bandwidth medium. On DeviceNet, the 500 kbit/s polled exchange is 0.664 ms, and six drives occupy 3.98 ms of the 10 ms period. The HART poll is one 20-byte frame per second, or 183 ms at 1200 bit/s, and the burst fills the alternate second. The BACnet segment's 1.8 s rotation is dominated by the 250 ms reply delay charged to each of the six masters; the 14 polled slaves add about 218 ms of frame time. The ISOBUS VT update is a 200 ms screen refresh, and the ETP upload is a one-time 19 s cost at 250 kbit/s.

::: {.budget title="The line budget"}
The five segments do not share a clock, and they should not. The DP backbone has 3.16 ms of margin in a 10 ms cycle; the PA segment uses 51 ms of an 800 ms cycle; the DeviceNet cell uses 3.98 ms of a 10 ms poll; the HART loop uses 183 ms of a 1 s poll; the BACnet segment uses a 1.8 s worst-case rotation; the ISOBUS VT uses 200 ms of a 200 ms refresh. Each margin is stated against the mechanism that consumes it, not against an average.
:::

The first failure after commissioning was on the PA segment, and it was not a device fault. A seventh transmitter was added during a maintenance upgrade, and the segment was checked at the nominal 17.5 V source. At 105 mA, the 85.5 Ω loop dropped 8.98 V, leaving 8.52 V at the far end, below the 9 V floor. The transmitter dropped out at the coldest morning of the month, the coupler's current limit tripped, and the DP master reported the entire PA segment as unreachable. The maintenance team replaced the transmitter and then the coupler. The repair that held was a second coupler and a shorter trunk. The power budget had been computed at the wrong source voltage and without the barrier resistance; the protocol had never been at fault.

::: {.pitfall title="Pitfall: the PA segment that passes at nominal voltage"}
A PA power calculation that uses 24 V, ignores the barrier, and sums only the cable resistance will pass a segment that fails at the 17.5 V source and the 9 V device floor. The root cause is treating the supply as an ideal source and the barrier as a wire. Fix: compute the far-end voltage at the minimum source, add the barrier resistance, use the worst-case device current, and keep a margin of at least 10 percent above the floor. Then check the cable's stored energy against the gas group; a segment can pass voltage and fail ignition.
:::

### Where Ethernet meets the legacy bus

The plant's new backbone is PROFINET IO at 100 Mbit/s with a 4 ms cycle. The DP backbone is not replaced; it is proxied. A DP/PROFINET gateway sits on Segment A, acts as a DP master on the legacy side, and presents the 18 slaves as PROFINET devices on the new side. The DeviceNet cell is proxied by a DeviceNet/EtherNet-IP gateway, the HART loop by a HART-to-Modbus-TCP gateway, and the BACnet segment by a BACnet/IP router. The ISOBUS bus is read by a telematics gateway on the tractor. Each gateway is a small computer with two network stacks, a process image, and a buffer, and each one is the only element that appears in both timing analyses.

That is why the gateway's latency budget is the integration contract. The legacy bus has a cycle, the backbone has a cycle, and the gateway has a forwarding time. The composed worst case is the sum, not the average:

$$
T_{\text{composed}} = T_{\text{legacy}} + L_{\text{gw}} + T_{\text{backbone}} + J,
\qquad
L_{\text{gw}} = L_{\text{in}} + L_{\text{queue}} + L_{\text{map}} + L_{\text{out}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{composed}}\) | worst-case end-to-end time through the gateway | ms |
| \(T_{\text{legacy}}\) | legacy bus cycle or transaction time | ms |
| \(L_{\text{gw}}\) | worst-case gateway forwarding latency | ms |
| \(T_{\text{backbone}}\) | new backbone cycle time | ms |
| \(J\) | jitter allowance for scheduling and retries | ms |
| \(L_{\text{in}}\) | receive and decode time on the legacy side | ms |
| \(L_{\text{queue}}\) | worst-case queueing delay behind other traffic | ms |
| \(L_{\text{map}}\) | process-image mapping and validation time | ms |
| \(L_{\text{out}}\) | encode and transmit time on the backbone side | ms |

For the DP/PROFINET gateway, the measured worst case is 3.0 ms: 1.2 ms to receive and decode the DP response, 0.8 ms in the queue behind a diagnostic upload, 0.4 ms to map the process image, and 0.6 ms to encode and transmit the PROFINET frame. The DP cycle is 10 ms and the PROFINET cycle is 4 ms, so the composed time is 17 ms plus a 1 ms jitter allowance. The backwash interlock has a 50 ms deadline, which leaves 32 ms of margin. The average gateway latency is 1.1 ms. If the design had been checked against the average, the margin would have looked like 35 ms; the worst case is what the interlock actually sees.

| Seam | Legacy time base | New time base | Gateway worst case | Composed worst case | Deadline |
|:--|:--|:--|:--|:--|:--|
| DP to PROFINET | 10 ms DP cycle | 4 ms PROFINET cycle | 3.0 ms | 17 ms plus 1 ms jitter | 50 ms |
| DeviceNet to EtherNet/IP | 10 ms polled connection | 4 ms EtherNet/IP cycle | 2.0 ms | 16 ms plus 1 ms jitter | 30 ms |
| HART to Modbus TCP | 1 s poll, 2 s burst | 100 ms Modbus TCP poll | 5.0 ms | 1.105 s | 2 s |
| BACnet MS/TP to BACnet/IP | 1.8 s token rotation | 100 ms BACnet/IP cycle | 12 ms | 1.912 s | 2.5 s |
| ISOBUS to telematics | 200 ms VT update | 100 ms telematics cycle | 8 ms | 308 ms | 500 ms |

The gateway contract has three clauses, and each is testable. **Latency** is the worst-case forwarding time over the production traffic mix, measured at the process-image boundary, not by a ping. **Coherence** is the atomicity of the snapshot: a gateway that publishes half of a legacy process image while the other half is from the previous cycle has created a new failure mode that neither bus can report. **Liveness** is the failure path: if the legacy side stops, the gateway must publish a bad-quality timestamp within a bounded time, and the backbone must not hold the last good value forever. A gateway that passes the latency test and fails the liveness test is a frozen value with a healthy connection, which is the most dangerous state in the plant.

The gateway does not make the legacy bus faster. It makes its latency visible, bounded, and attributable. That is the whole value of the migration: the new backbone can be scheduled, but only if the old bus's time is written into the same schedule. The integration contract is therefore a number in the functional design specification, not a property of the gateway's datasheet. It says which legacy cycle, which backbone cycle, which queue, which jitter, and which deadline, and it is signed by the process engineer, the network engineer, and the safety engineer. Without that signature, each side will assume the other is fast enough.

### How to read this volume

Read Chapter 23 first. It establishes the vocabulary the rest of the volume uses: the token, the slot time, the station delay responder, the target rotation, the MBP current loop, the segment coupler, and the difference between a telegram and a cycle. Chapter 26 reuses the token vocabulary and adds the APDU tag; a reader who skips Chapter 23 will treat the token as a software mutex and miss that it is a timed contract with a worst-case rotation.

Chapter 24 may be read after Chapter 23 or independently if the reader already knows CAN from Volume III. It introduces the DeviceNet identifier partition, the MAC-ID claim, the CIP connection, the expected packet rate, and the fragment. Chapter 27 extends the same CAN base to ISOBUS; read it after Chapter 24 and after Chapter 15's J1939 address claim. Chapter 25 is the analog outlier and may be read after Chapter 18's UART framing and Chapter 19's Modbus transaction, because it shares the character framing and the master-slave request model. Chapters 24 and 27 are a pair; Chapters 23 and 26 are a pair; Chapter 25 is the bridge between the process loop and the digital bus.

```text
  23  PROFIBUS DP/PA
   |   token rotation, MBP power
   |        \
   |         +--> 26  BACnet MS/TP
   |                  token, APDU tags
   |
  24  DeviceNet/CIP
   |   MAC ID, CIP connection
   |        \
   |         +--> 27  ISOBUS
   |                  VT object pool, ETP
   |
  25  HART
       Bell 202 FSK, burst mode
```

The lab ladder is the same in every chapter. **Lab 1 — Guided** reproduces a trace, a budget, or a frame from the chapter and asks for observed values. **Lab 2 — Independent** removes one scaffold, changes one assumption, and requires a new test that fails when the invariant breaks. **Lab 3 — Challenge** adds a fault at the least convenient point, a different clock, or a second node, and requires a budget and evidence. The labs are written for the reference plant, but each can be run on a bench with the same segment topology and a smaller node count.

Every chapter's core invariant is a host test in `code/tests/`. The tests are named `test_ch23` through `test_ch27`. Each includes the chapter header and `test_support.hpp`, uses the `CHECK` macro, and returns `embedded::test::finish("test_chNN")`. The test must fail when the invariant is broken, not merely execute the happy path. A test that passes with the mechanism removed is a manuscript defect, because it proves only that the code ran.

| Chapter | Host test | What it proves | Target measurement |
|:--|:--|:--|:--|
| 23 | `test_ch23` | The token rotation is monotonic in station count and telegram length, the target and watchdog bounds reject an overlong scan, and the MBP check rejects a segment below the voltage floor or above the energy limit. | Scope: token-to-token rotation; meter: far-end voltage at minimum source |
| 24 | `test_ch24` | The MAC-ID claim rejects a duplicate and accepts the last valid ID, the CIP watchdog expires exactly one microsecond after four EPRs, and a fragment gap is rejected. | Analyzer: duplicate claim exchange; scanner: connection timeout |
| 25 | `test_ch25` | The loop budget leaves the transmitter above its minimum, the correlator resolves both tones at the stated sample rate, and burst mode refuses an interval shorter than the slowest response. | Scope: FSK amplitude and phase; loop: terminal voltage at 22 mA |
| 26 | `test_ch26` | Exactly one master holds the token in every state, the header and data CRCs reject a mutated frame, and an APDU tag cannot be read past its length. | Analyzer: token sequence; scan: object read after a duplicated address |
| 27 | `test_ch27` | Every uploaded object is reachable from the working set, the ETP window rejects a lost packet, and the reassembled length equals the declared length. | VT: screen after upload; bus: ETP sequence and window |

The commands below are normative. A chapter is not finished until both pass with the full warning set.

```bash
g++ -std=c++20 -Wall -Wextra -Werror -pedantic -Wconversion \
    -Wsign-conversion -Wshadow -Wundef -fno-exceptions -fno-rtti \
    -Icode/include -Icode/tests code/tests/test_ch23.cpp -o /tmp/test_ch23
/tmp/test_ch23

make verify-code
make check-links
```

Substitute the chapter number for `ch23`. The first command compiles one test with the full warning set; the second runs it. `make verify-code` configures `code/` with CMake, compiles every host test, and runs CTest. `make check-links` scans the Markdown for unresolved relative links. The flags are contract: `-Wconversion` catches the narrowing that turns a 16-bit station count into a wrapped token index, and `-Werror` makes that a build failure rather than a warning in a log.

::: {.note title="The host is not the plant"}
A host test proves the rotation arithmetic, the claim state machine, the correlator, the token transitions, and the object reachability. It cannot prove a far-end voltage on a cold morning, a duplicate address that was cloned during commissioning, a terminating resistor that was left in a drawer, or a gateway queue that fills when the historian archives. Those are measured with a meter, a scope, an analyzer, and a timestamp at both ends of the gateway. The host test is evidence for the logic; the measurement is evidence for the installation.
:::

::: {.checkpoint title="Before you start"}
You need an STM32G474RE board with a CAN transceiver and an RS-485 transceiver, two 120 Ω terminators, a 24 V supply, and a way to make a 4–20 mA loop. A PROFIBUS DP analyzer, a CAN analyzer, and a BACnet test tool are useful but not required for the host tests. The host tests need only `g++` and `make`. The plant labs need a meter, a scope with at least 100 MHz of bandwidth, and a gateway whose worst-case latency you can measure at both process-image boundaries.
:::

### Connections

Volume V stands on Volumes I through IV, Chapters 1 through 22. Chapter 1's linker map and vector table place every fieldbus receive interrupt; the DP, CAN, UART, and timer handlers are entries in the same table as the reset handler. Chapter 2's C++20 subset is the implementation style: fixed-capacity frames, no exceptions, no RTTI, no heap in the receive path, and explicit conversions at every register and protocol boundary. Chapter 3's exception model is the receive path itself, including the priority grouping that decides whether a DP telegram loses a byte to a higher-priority CAN interrupt. Chapter 4's DMA ownership rules are the model for the UART and CAN receive rings, where the engine and the CPU pass a buffer without copying it. Chapter 5's timer model is the time base for the token, the HART sample clock, and the PID loop that consumes the process value. Chapter 6's watchdog and fault log are the recovery policy for a segment that stops answering.

Volume II supplies the concurrency. Chapter 7's context switch is the boundary between the interrupt that receives a frame and the task that parses it; the queue is what makes the boundary safe. Chapter 8's response-time analysis gives the DP scan, the DeviceNet poll, the HART transaction, and the BACnet token rotation their deadlines, and it is the reason the reference plant states a 10 ms DP cycle rather than an average. Chapter 9's zero-copy pool is the frame-buffer contract for all five buses: a telegram, a CAN frame, a HART burst, and an APDU all borrow a fixed buffer and return it, and none allocates in the interrupt. Chapter 10's safety supervisor and MISRA discipline supply the vocabulary for the SIL claim, the Ex assessment, and the evidence that a stuck segment is contained rather than logged.

Volume III is the nearest neighbour on the CAN side. Chapter 11's bit timing is the same sampling problem that DeviceNet and ISOBUS inherit; the 500, 250, and 125 kbit/s limits are the same propagation window with different quanta. Chapter 12's FDCAN controller is the hardware that carries classical CAN for DeviceNet and ISOBUS, and the reason those buses do not use CAN FD is an application-profile decision, not a controller limit. Chapter 13's fault confinement is the policy behind a bus-off recovery that does not lose the conveyor's safety state. Chapter 14's DBC codec is the signal contract that DeviceNet assemblies and ISOBUS process data both assume. Chapter 15's J1939 address claim and transport protocol are the base of ISOBUS; Chapter 27 is the application profile built on them. Chapter 16's CANopen object dictionary is the contrast to CIP's object model and to the ISOBUS VT object pool. Chapter 17's ISO-TP segmentation is the contrast to ETP: both reassemble a large object, but ETP adds a session, a window, and a declared length.

Volume IV supplies the serial and physical-layer vocabulary. Chapter 18's UART framing and RS-485 turnaround are the physical layer of PROFIBUS DP and BACnet MS/TP, and its DE/RE timing is the same problem as a DP master's token handover. Chapter 19's Modbus silence and CRC are the contrast to PROFIBUS delimiters and to MS/TP's two CRCs; the gateway between Modbus RTU and Modbus TCP is the simplest example of the migration seam in this volume. Chapter 20's SPI and QSPI parameter storage is where a field device keeps its calibration and its object pool. Chapter 21's I2C and SMBus sensor bus is the local bus behind a field transmitter; the HART device's sensor and the PA device's sensor both terminate in a local digital bus before the fieldbus. Chapter 22's 1-Wire, LIN, and SENT links are the service and actuator links that sit below the fieldbus, and the 1-Wire tag is the identifier a service tool reads before it trusts a device.

Volume VI carries the migration forward, Chapters 28 through 32. Chapter 28's Ethernet MAC, PHY, and PTP servo is the new backbone's physical and time base; the gateway's timestamp is only as good as that clock. Chapter 29's EtherCAT is the cycle-based Ethernet answer to the DP scan, and its FMMU is the same process-image mapping problem the gateway solves. Chapter 30's PROFINET RT and IRT is the direct successor to the DP backbone in the reference plant. Chapter 31's EtherNet/IP and CIP is the sibling of DeviceNet: the same object model, a different transport. Chapter 32's TSN and OPC UA Pub/Sub is the future backbone that can carry scheduled and best-effort traffic on one wire; the gateway contract in this volume is the specification it must meet.

Volume VII closes the arc, Chapters 33 through 37. Chapter 33's FlexRay is the deterministic TDMA contrast to the token and the CAN identifier. Chapter 34's automotive Ethernet, SOME/IP, and DoIP is the vehicle's migration seam, with the same latency-budget problem as the plant's gateway. Chapter 35's black channel is the safety contract that can run over PROFIBUS, DeviceNet, or Ethernet, and it explains why PROFIsafe and CIP Safety are profiles rather than physical layers. Chapter 36's BLE and LoRaWAN is the wireless last link, where the time-on-air replaces the cable delay and the retry policy replaces the token. Chapter 37's protocol gateway and digital twin is the generalization of this volume's seam: a matrix of protocols, a latency budget per path, and a twin that must not drift from the plant.

Appendix C holds the worked solutions to every exercise in this volume, chapter by chapter. Appendix D places the five fieldbuses against the serial families of Volume IV and the Ethernet protocols of Volume VI, with the same columns used in this opener: medium, topology, rate, nodes, determinism class, frame size, and approval. Appendix A holds the Cortex-M registers the receive paths use, and Appendix B holds the STM32 FDCAN message RAM that DeviceNet and ISOBUS share. The cable is the plant's, the time is the process's, and the protocol is only the language in which the two agree.
