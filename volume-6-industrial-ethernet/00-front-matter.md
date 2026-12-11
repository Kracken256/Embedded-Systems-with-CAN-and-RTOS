# Volume VI — Deterministic Industrial Ethernet

::: {.partintro title="About Volume VI"}
Volume VI is about the network a factory installs after it has run out of fieldbus addresses, and then asks to behave like a fieldbus. Ethernet was designed for best-effort delivery: a frame may wait behind any other frame, and the standard offers no promise about how long. The five chapters in this volume show how that promise is manufactured. Chapter 28 builds the physical and MAC pipeline and the PTP clock that gives every frame a common instant. Chapter 29 takes the frame apart in flight, so an EtherCAT slave can read and write its process data without store-and-forward. Chapter 30 reserves a slice of the cycle for PROFINET IRT and protects it with a schedule. Chapter 31 binds producers and consumers with CIP connections and synchronises them with CIP Sync. Chapter 32 adds the TSN toolkit: gPTP, gate control lists, frame preemption, and OPC UA PubSub. The reference machine is a packaging line with a 1 ms IRT cycle, a 250 µs EtherCAT motion segment, a 10 ms EtherNet/IP cell, a TSN backbone, and one PTP grandmaster. Every claim is paired with a host test and a measurement.
:::

### The wire that was never deterministic

A cartoner closes a carton every 500 ms. The sealing jaw is driven by a servo that must be at 42 mm at the instant the anvil arrives, and the anvil is driven by a second servo on the same line. If the two axes are 200 µs apart, the seal is weak; if they are 2 ms apart, the carton jams. The controller does not need more bandwidth. A 100 Mbit/s link carries the entire command and feedback set of the machine in under 100 µs. It needs the two axes to act on the same instant, and it needs that agreement to survive a switch reboot, a firmware download, and a cold morning. That is a different requirement from throughput, and Ethernet did not ship with it.

Ethernet's original medium was a coaxial cable shared by every station. A station with a frame waited for the medium to be idle, transmitted, and listened. If two stations started inside the collision window, both detected the collision, aborted, and chose a random backoff from an exponentially growing range. The mechanism is elegant and it has no worst case: the retry limit is sixteen, after which the frame is dropped, and the time to win arbitration depends on the number of contending stations and their backoff draws. A control loop cannot be built on a random variable with a sixteen-attempt tail.

The switch removed the collision by giving every station its own collision domain. On a full-duplex port the transmit and receive pairs are independent, so a station can send and receive at the same time and no other station can interfere. The physical layer became a set of point-to-point links, and the frame became a packet in a queue. That is where determinism went. A switch is not a wire; it is a buffer with a scheduler. The scheduler decides which of eight queues is served, and the buffer decides how long a frame can wait. A 1 MB buffer on a 100 Mbit/s port holds 80 ms of traffic. If the queue is first-in first-out, a control frame can wait 80 ms behind a backup. The link is faster than the fieldbus it replaced, and the latency is worse.

The first recovery is over-provisioning, and it is the most common. Run the plant at 1 Gbit/s, keep utilization below ten percent, use short frames, and measure the tail. The queue stays short because arrivals are sparse, and the 99.9th percentile looks healthy. The method works until a firmware update, a camera, or a historian arrives; then the tail moves, and no one has a proof of where it moved to. Over-provisioning buys margin, not a bound.

The second recovery is prioritisation. IEEE 802.1Q adds a three-bit priority code point to the VLAN tag, and a switch maps it to one of eight queues. Strict priority serves the highest non-empty queue first, so a control frame waits behind at most one lower-priority frame already in transmission, plus the control frames queued ahead of it. At 100 Mbit/s one 1522-byte frame is 123 µs, and that is the interference term a priority scheme can bound. What it cannot bound is the behaviour of the control class itself: if ten control frames arrive at once, the tenth waits for nine. PROFINET RT is built on this mechanism, and its cycle time is chosen so the control class never has more than a few frames outstanding.

The third recovery is time-aware scheduling. A gate control list in the bridge opens and closes the transmission gates for each queue on a fixed cycle. A frame may leave only while its gate is open. The schedule is computed from the frame sizes, the link rate, the bridge latencies, and the clock; every bridge in the path executes the same list against the same time base. The bound is constructive: a frame that fits its window by the guard band is transmitted before the gate closes, and no best-effort frame can be in front of it because the gate for that class was closed when the scheduled frame arrived. IEEE 802.1Qbv standardises the mechanism; PROFINET IRT and EtherCAT achieve the same effect with a master-driven cycle and a frame that is forwarded on the fly. The cost is configuration: a schedule must be computed, distributed, and validated, and a change to any frame size invalidates it.

| Recovery | Mechanism | What it bounds | What it leaves open | Where the volume uses it |
|:--|:--|:--|:--|:--|
| Over-provisioning | link rate far above load, shallow queues | the measured tail at a stated load | a burst from an unmodelled source | diagnostics, HMI, engineering access |
| Prioritisation | 802.1Q PCP, eight queues, strict priority | interference from lower priorities | backlog inside the same class | PROFINET RT, EtherNet/IP QoS |
| Time-aware scheduling | 802.1Qbv gate list, master cycle, cut-through | every admitted frame, by construction | a fault in the schedule or the clock | PROFINET IRT, EtherCAT, TSN |

The three recoveries are not alternatives on a menu; they are layers that answer different questions. Over-provisioning answers "how much traffic is there"; prioritisation answers "which traffic matters when the link is busy"; scheduling answers "what instant does this frame belong to". A network that has the first two and not the third still has a queue, and the queue still decides the latency of the frame that arrives one microsecond after the gate would have closed.

Determinism, then, is not a property of Ethernet. The cable, the magnetics, the PHY, and the MAC are the same in a scheduled network and a best-effort one. What changes is the layer above: the schedule that admits the frame, the timestamp that says which instant it belongs to, and the queue discipline that decides what happens when the schedule is silent. Remove any one and the machine works on the bench and fails at the first production burst.

::: {.designcard title="The volume invariant"}
Ethernet is deterministic only when three contracts hold at once: every real-time frame is admitted by a schedule with a proven window, every node shares a timestamp whose error is inside the jitter budget, and every queue serves the scheduled class before the best-effort class. A missing contract turns a 100 Mbit/s link into an unbounded delay, and the protocol above it reports the symptom as a lost connection.
:::

### The pipeline between the cable and the process image

A frame crosses six stages before an application reads a value: the cable and magnetics, the PHY, the MII or RMII interface, the MAC, the DMA descriptor ring, and the driver's receive queue. Each stage has a delay and a jitter, and the schedule must absorb both. The first job of Chapter 28 is to turn each stage into a number.

The medium interface is a choice with a timing consequence. MII is a 4-bit interface clocked at 25 MHz for 100 Mbit/s, with separate transmit and receive clocks. RMII halves the data width and doubles the clock to 50 MHz, using one reference clock for both directions. The choice is usually made on pin count, but it decides where the timestamp can be taken. MII gives the MAC a receive clock recovered by the PHY, so the MAC and the PHY are already in separate clock domains; RMII forces both directions onto the same 50 MHz reference, which removes one domain and makes the timestamp point unambiguous. RGMII moves 1 Gbit/s over four data lines at 125 MHz double data rate. In every case the MAC sees the frame after the PHY's receive pipeline, and the PHY sees it after the magnetics and the cable. A timestamp is only as good as the point at which it is taken.

The DMA descriptor ring is the contract between the CPU and the engine. A descriptor holds a buffer address, a length, a control word, and a status word. The control word carries an ownership bit: one value means the DMA engine may read the buffer, the other means the CPU owns it again. The CPU writes the length, sets ownership to the engine, and advances the producer index. The engine reads the descriptor, moves the bytes, writes back the status, and clears ownership. The consumer index trails the producer, and the ring capacity is a power of two so the index arithmetic wraps with a mask instead of a division. The rule is absolute: the CPU may not reuse a buffer until the engine has returned ownership, and the engine may not read a descriptor until the CPU has published it. On Cortex-M7 the publication also requires a cache clean before transmit and an invalidate after receive; on the Cortex-M4F reference part there is no data cache, but the compiler and the bus still require a barrier so the descriptor write is visible before the doorbell.

| Bits | Field | Reset | Access | Description |
|:--|:--|:--|:--|:--|
| 31 | OWN | 0 | read-write | 1 = DMA owns the descriptor; 0 = CPU owns it |
| 30 | FD | 0 | read-write | first descriptor of a frame |
| 29 | LD | 0 | read-write | last descriptor of a frame |
| 28:16 | STATUS | 0 | read-only | error, collision, and frame status written back by the DMA |
| 15:0 | LENGTH | 0 | read-write | buffer length in bytes, written before ownership is released |

The ring is sized by the service interval, not by the average frame rate. At 100 Mbit/s a 1522-byte frame occupies the wire for 123 µs. If the CPU can be kept away from the ring for 40 µs by a higher-priority interrupt, two descriptors cover the interval; if a burst of eight frames can arrive while the stack is compacting a log, eight descriptors do not. The correct size is the worst-case number of frames that can arrive between two services, plus one for the frame in flight. A 32-descriptor ring of 1536-byte buffers is 48 KiB, which is 37 percent of the reference SRAM; that is why the ring is derived from the interrupt latency and the burst, not copied from a vendor example.

The switch's forwarding mode decides how much of the frame's serialization time appears in the path. Store-and-forward receives the whole frame before it forwards, so its latency is 6.7 µs for a 64-byte frame and 123 µs for a 1522-byte frame at 100 Mbit/s. Cut-through reads the destination address and starts forwarding after 14 bytes, so its latency is about 1.1 µs at 100 Mbit/s plus the PHY and the switch pipeline. Fragment-free waits for 64 bytes, which covers the collision fragment and costs 5.1 µs. The difference is not a constant: it scales with frame size, so a schedule that mixes 64-byte I/O frames with 1518-byte diagnostics sees a latency that depends on the mix. Industrial switches for IRT and EtherCAT are cut-through for that reason, and the schedule bounds the frame size so the cut-through latency stays inside its window.

| Stage | 100BASE-TX | 1000BASE-T | 100BASE-T1 |
|:--|:--|:--|:--|
| Serialization, 1522-byte frame | 123.4 µs | 12.3 µs | 123.4 µs |
| PHY transmit and receive | 0.6 µs | 0.4 µs | 1.2 µs |
| Magnetics and connectors | 0.15 µs | 0.15 µs | 0.1 µs |
| Cable, 100 m | 0.5 µs | 0.5 µs | 0.5 µs |
| Cut-through forwarding | 1.1 µs | 0.11 µs | 1.1 µs |
| Store-and-forward forwarding | 123.4 µs | 12.3 µs | 123.4 µs |

The physical layer also fixes the reach. The encodings below are the ones the volume uses; the reach figures are standard limits for the stated cable, not guarantees for a particular installation with a particular connector and a particular temperature.

| Standard | Rate | Encoding | Pairs | Cable | Reach | Volume use |
|:--|:--|:--|:--|:--|:--|:--|
| 100BASE-TX | 100 Mbit/s | 4B/5B, MLT-3 | 2 | Cat5 UTP | 100 m | PROFINET RT and IRT, EtherCAT, EtherNet/IP |
| 1000BASE-T | 1 Gbit/s | 4D-PAM5 | 4 | Cat5e UTP | 100 m | TSN backbone, switch uplinks |
| 100BASE-T1 | 100 Mbit/s | PAM3 | 1 | shielded twisted pair | 15 m | compact cells, automotive Ethernet |
| 1000BASE-T1 | 1 Gbit/s | PAM3 | 1 | shielded twisted pair | 40 m | motion devices, automotive backbone |
| 10BASE-T1L | 10 Mbit/s | PAM3 | 1 | single twisted pair | 1000 m | process instruments, long spurs |
| 1000BASE-SX | 1 Gbit/s | 8B/10B | fiber | 850 nm multimode | 550 m | plant backbone |

Two conclusions follow from the table. First, the serialization time at 100 Mbit/s is large enough to matter in a 1 ms cycle: a single maximum-length frame is twelve percent of the cycle, and a store-and-forward hop spends it twice, once on ingress and once on egress. Second, the PHY and cable delays are small compared with the serialization and queueing delays, which is why a PTP timestamp taken at the MII boundary is usually good enough and why the switch's queue, not the wire, is the component to budget.

### Time is the instrument

A schedule without a clock is a plan without a calendar. Every node in a scheduled network must agree on the instant a cycle begins, and the agreement must be better than the jitter the cycle can tolerate. IEEE 1588 defines the messages and the arithmetic; IEEE 802.1AS defines the profile that a TSN network uses. The mechanism is a four-timestamp exchange.

The master reads \(t_1\) when a Sync message leaves its timestamp point. The slave reads \(t_2\) when the message arrives at its timestamp point. The slave reads \(t_3\) when it sends a Delay_Req, and the master reads \(t_4\) when that request arrives. The slave knows \(t_2\) and \(t_3\) from its own clock and learns \(t_1\) and \(t_4\) from the messages. If the path is symmetric, the mean delay is the average of the two one-way trips, and the offset is the measured arrival minus that delay.

$$
d = \frac{(t_2 - t_1) + (t_4 - t_3)}{2},
\qquad
\theta = (t_2 - t_1) - d = \frac{(t_2 - t_1) - (t_4 - t_3)}{2}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_1\) | master transmit timestamp of the Sync message | s |
| \(t_2\) | slave receive timestamp of the Sync message | s |
| \(t_3\) | slave transmit timestamp of the Delay_Req message | s |
| \(t_4\) | master receive timestamp of the Delay_Req message | s |
| \(d\) | mean path delay over the link | s |
| \(\theta\) | slave clock offset from the master | s |

Two assumptions are hidden in the division by two. The first is that the path is symmetric; the second is that the timestamps are taken at the same point in each direction. A copper PHY with different transmit and receive latencies violates the second, and a network with asymmetric buffering violates the first. The error is half the asymmetry:

$$
\theta_{\text{err}} = \frac{\Delta}{2}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\theta_{\text{err}}\) | offset error caused by path asymmetry | s |
| \(\Delta\) | difference between the two one-way path delays | s |

A 100 ns asymmetry is a 50 ns error, which is inside a 1 µs budget but not inside a 100 ns one. This is why a PTP implementation states its timestamp point, its PHY latency asymmetry, and its cable assumption instead of quoting a single accuracy number.

A transparent clock does not terminate PTP. It measures the residence time of the message inside the bridge and adds that time to the correction field. The slave's delay calculation subtracts the accumulated residence time, so the queueing delay of a busy switch does not appear as path delay. Without a transparent clock, every Sync message that waits behind a frame reports the wait as a longer path, and the slave's servo corrects a delay that did not exist. With one, the switch can carry best-effort traffic between PTP messages and the time error stays bounded. A boundary clock goes further and terminates PTP on each port, regenerating the messages from its own disciplined clock; it is the right choice for a large tree, and it is what a TSN bridge with gPTP implements.

In one-step mode the timestamp is inserted into the Sync message as it leaves. In two-step mode a Follow_Up message carries the precise transmit timestamp after the fact. Two-step is easier to implement in a MAC that cannot modify a frame in flight, and most industrial devices use it. The cost is an extra frame and a slightly later offset calculation, which the servo absorbs because it runs at the sync interval rather than at the frame rate.

The servo is a PI controller. The phase error is the measured offset, the proportional term corrects the phase, and the integral term corrects the frequency. The output is an addend that scales the PTP clock's accumulator, so the clock runs slightly fast or slow. The correction must be bounded: a large phase error after a cable swap must not produce a step that the motion loop sees as a discontinuity. Anti-windup stops the integrator from accumulating while the loop is saturated, and a holdover mode freezes the frequency when the Sync messages stop. The loop bandwidth is set by the sync interval: a 125 ms interval supports a few hertz, a 1 s interval a fraction of a hertz. A servo tuned for the wrong interval either oscillates or lags the master's drift, and both failures look like a network problem.

IEEE 802.1AS is the profile that TSN and automotive Ethernet use. It measures the delay of each link with the peer delay mechanism, so every bridge corrects its own link instead of relying on an end-to-end measurement. It elects a grandmaster with the best master clock algorithm, distributes time in a spanning tree, and uses the PTP timescale. The default sync interval is 125 ms and the peer delay interval is 1 s. The profile is stricter than the default: the messages are Layer 2, the domain is fixed, and every bridge must be a transparent or boundary clock. That strictness is why a TSN network can promise a bounded time error while a generic PTP network cannot.

| Profile | Standard | Transport | Delay measurement | Default sync | Time base | Where it appears |
|:--|:--|:--|:--|:--|:--|:--|
| Default PTP | IEEE 1588-2019 | UDP/IPv4 or Layer 2 | end-to-end Delay_Req | 1 s | arbitrary epoch | generic PTP, base for CIP Sync |
| gPTP | IEEE 802.1AS-2020 | Layer 2, EtherType 0x88F7 | peer delay on every link | 125 ms | PTP timescale | TSN, automotive Ethernet |
| PROFINET PTCP | IEC 61158 | Layer 2 | 1588-derived, per IRT domain | tens of milliseconds | device time | PROFINET IRT |
| CIP Sync | ODVA specification | UDP/IPv4 | end-to-end, 1588 default profile | configured, 0.1 to 2 s | arbitrary epoch | EtherNet/IP motion and sequence-of-events |
| EtherCAT DC | IEC 61158 | EtherCAT datagrams | propagation delay read and write | every cycle | 64-bit system time | EtherCAT motion |

EtherCAT's distributed clock is not PTP, but it solves the same problem with a different mechanism: the master reads and writes the slave's local clock with a datagram, measures the propagation delay from the round trip, and offsets each slave so all of them share the reference clock's time. The result is a cycle-synchronous time base with an offset below 100 ns and a jitter below 1 µs. It is worth studying beside PTP because it shows that the four-timestamp exchange is one implementation of a general contract, not the contract itself.

### Five chapters, one schedule

The five chapters are ordered by dependency, and each one adds a different mechanism to the same three-part contract. Chapter 28 builds the pipeline and the clock; Chapters 29, 30, and 31 apply the clock to three different scheduling disciplines; Chapter 32 makes the schedule explicit and adds the northbound payload.

| Ch | Chapter | Cycle time | Jitter budget | Topology | Silicon requirement | Configuration model |
|:--|:--|:--|:--|:--|:--|:--|
| 28 | Ethernet MAC, PHY, PTP | not a cycle; 8 ns timestamp resolution, 1 µs servo budget | 50 ns per hop, 1 µs end to end | star or line, one MAC per port | MAC with DMA and hardware timestamp; PHY with PTP clock | register-level descriptor ring and servo gains |
| 29 | EtherCAT | 250 µs typical, 100 µs minimum | below 1 µs, DC offset below 100 ns | line or ring, up to 65,535 slaves | ESC in every slave, standard MAC in the master | ESI file, master scan, FMMU and sync-manager map, CoE |
| 30 | PROFINET RT and IRT | RT 1 to 10 ms; IRT send clock 31.25 µs to 4 ms | below 1 µs for IRT; RT bounded by priority | star, line, or ring with MRP | switch with an IRT schedule; standard MAC for RT | GSDML, DCP, engineering tool, MRP domain |
| 31 | EtherNet/IP, CIP Sync | RPI 1 to 100 ms, 10 ms typical | 2 ms at a 10 ms RPI | star with managed switches | standard MAC, optional 1588 hardware | EDS, CIP connection, RPI, encapsulation session |
| 32 | TSN, OPC UA PubSub | gate cycle 125 µs to 1 ms | below 10 µs end to end | arbitrary 802.1Q bridged network | switch with Qbv, Qbu, and gPTP | YANG and NETCONF, gate control list, PubSub XML |

Chapter 28 is the platform. It derives the descriptor ring from the service interval, the PHY latency from the encoding and the cable, and the PTP servo from the sync interval. Its invariant is that a frame is valid only when the ring has a free descriptor, the PHY margins are positive, and the servo keeps the path delay inside the budget. The chapter's labs size a ring for a 1 ms cycle, derive the path delay from four timestamps, and tune the PI servo. Every later chapter assumes this layer: EtherCAT's distributed clock, PROFINET's PTCP, CIP Sync, and gPTP all read a clock that Chapter 28 defines.

Chapter 29 removes the store-and-forward step. An EtherCAT frame is a train of datagrams; each slave reads and writes its slice as the frame passes, and the working counter records how many slaves completed an operation. The FMMU maps a logical address to a physical memory location, the sync manager separates the master's buffer from the slave's, and the distributed clock aligns the slave's local time with the reference. The invariant is that the FMMU mapping, the sync-manager direction, and the working counter agree. A slave that writes the wrong location can still increment the counter, which is why the chapter checks the direction and the mapped length as well as the count. The cycle is 250 µs, the jitter is below 1 µs, and the offset is below 100 ns.

Chapter 30 keeps the frame but reserves the time. PROFINET RT classifies frames with a VLAN priority and lets the switch's strict-priority scheduler bound the interference; IRT goes further and divides the cycle into a red phase for isochronous frames, a green phase for RT, and a yellow phase for TCP/IP. The send clock is 31.25 µs, and the cycle is a multiple of it, so a 1 ms cycle has thirty-two send-clock ticks. The chapter derives the frame packing, validates the MRP failover budget, and keeps the IRT schedule in the device rather than in the engineering tool. The invariant is that the packed frames fit the red phase and the redundancy path recovers inside the cycle.

Chapter 31 keeps the frame and the queue but binds the endpoints. EtherNet/IP encapsulates CIP in a 24-byte header, uses TCP for explicit messages and UDP for implicit I/O, and lets the producer and consumer agree on a requested packet interval. Class 1 connections are cyclic; class 3 connections are explicit. The RPI is the contract, and the jitter budget is the part of the RPI that the consumer can tolerate. CIP Sync adds the 1588 time base so a consumer can align samples from several producers. The invariant is that the encapsulation length and the session handle match the connection, and the RPI jitter stays inside the consumer's tolerance. The chapter's problem is a 10 ms RPI that reaches 14 ms of jitter because TCP explicit traffic shares the same stack.

Chapter 32 makes the schedule explicit and the payload publishable. gPTP supplies the time, 802.1Qbv supplies the gate control list, 802.1Qbu supplies preemption, and OPC UA PubSub supplies the northbound payload. The gate list is a sequence of intervals with a bit mask per queue; the guard band is the maximum frame time plus the bridge's latency; preemption lets an express frame interrupt a best-effort frame at a 64-byte boundary. The invariant is that every stream has a positive transmission window at every bridge after the guard band. The chapter builds a gate list for three priorities, derives the guard band at 1 Gbit/s, and encodes a UADP network message.

The five chapters also differ in what they assume about the switch. EtherCAT assumes almost nothing: the slave's ESC is the switch, and the frame is processed in flight. PROFINET IRT assumes a switch that executes a schedule and a device that shares the send clock. EtherNet/IP assumes a standard switch with priority queues and a MAC that can timestamp, and it pays for that assumption with a larger jitter budget. TSN assumes a bridge that implements the whole toolkit and a configuration protocol that can distribute the schedule. A reader who compares the jitter budgets without comparing those assumptions will conclude that one protocol is better than another, when the real difference is what each one is allowed to require of the silicon.

### The reference line

The reference machine is a cartoner at a contract packager: 120 cartons per minute, one carton every 500 ms, with an infeed conveyor, a forming platen, a filling station, a sealing jaw, and an outfeed conveyor. The line controller is a PLC-class device with a PROFINET IRT interface and a PTP boundary clock. A separate motion controller owns the EtherCAT segment. An EtherNet/IP cell handles the case packer and the palletiser at the end of the line. A TSN backbone connects the three controllers, the line historian, the MES gateway, and the vision system. One grandmaster, the line controller's boundary clock, disciplines the whole machine.

The PROFINET IRT domain has fourteen devices: the PLC, two IRT switches, four servo drives on the forming and sealing stations, three remote I/O stations, two vision cameras, one safety controller, and one HMI. The cable is 90 m of Cat5e, and the path from the PLC to the farthest drive crosses three switch hops. The cycle is 1 ms, the red phase is 500 µs, and the send clock is 31.25 µs, so the cycle has thirty-two ticks. Each device exchanges a 64-byte frame, so fourteen frames occupy 94 µs of the red phase at 100 Mbit/s. Three cut-through hops add about 9 µs. The schedule leaves 397 µs of the red phase unused, which is the margin that absorbs a retry, a clock correction, and a frame that grew by a few bytes during commissioning.

The EtherCAT motion segment has thirteen nodes: the motion controller as master, eight axes on the forming, filling, and sealing stations, and four I/O slices. The cable is 40 m of shielded twisted pair in a line topology, and every slave has two ports, so there is no switch hop in the usual sense; the frame passes through each slave's ESC. The cycle is 250 µs. The process frame is 128 bytes, which occupies 11.8 µs on the wire including the preamble and the interpacket gap, and thirteen forwarding delays of about 0.8 µs add 10.4 µs. The segment uses 22.2 µs of its 250 µs cycle, or 8.9 percent, and the distributed clock holds the axes within 100 ns of one another.

The EtherNet/IP cell has twelve nodes: a scanner, four drives on the case packer, two safety I/O blocks, two barcode readers, a robot interface, a gateway to the TSN backbone, and an HMI. The cable is 120 m of Cat5e with two switch hops. The RPI is 10 ms, and each node exchanges a 90-byte frame, so the cell's cyclic traffic is about 106 µs of a 10 ms period. The bandwidth is not the issue; the jitter is. The cell shares its switches with explicit TCP traffic from the HMI and the barcode readers, and the design budget allows 2 ms of jitter at the consumer, which is twenty percent of the RPI. The gateway to the TSN backbone is the only node that appears in two schedules.

The TSN backbone runs at 1 Gbit/s over six switches and 300 m of mixed fiber and copper. It carries eighteen endpoints, including the three controllers, the historian, the MES gateway, the vision system, and the engineering workstation. The gate cycle is 125 µs. A 1500-byte frame occupies 12.3 µs at 1 Gbit/s, and the guard band is 13 µs, so a gate window that carries eight maximum-length frames needs 111 µs of the 125 µs cycle. The backbone is not a replacement for the southbound networks; it is the network that carries their aggregated process images and their diagnostics without touching their schedules. Three devices appear in two domains: the line controller on PROFINET and TSN, the motion controller on EtherCAT and TSN, and the EtherNet/IP gateway on EtherNet/IP and TSN. The machine therefore has fifty-four distinct devices, and the PTP domain spans all of them.

| Domain | Cycle | Nodes | Hops | Cable | Jitter budget | Mechanism |
|:--|:--|:--|:--|:--|:--|:--|
| PROFINET IRT | 1 ms | 14 | 3 switch hops | 90 m Cat5e | below 1 µs | red phase, cut-through, PTCP |
| EtherCAT motion | 250 µs | 13 | 13 forwarding hops | 40 m shielded pair | below 1 µs, DC offset below 100 ns | processing on the fly, distributed clock |
| EtherNet/IP cell | 10 ms RPI | 12 | 2 switch hops | 120 m Cat5e | 2 ms | RPI, priority queues, CIP Sync |
| TSN backbone | 125 µs gate | 18 | 6 switches | 300 m fiber and copper | below 10 µs end to end | 802.1Qbv, gPTP, guard bands |
| PTP time base | 125 ms sync | 54 | 4 hops | whole machine | below 1 µs absolute | gPTP, transparent clocks, PI servo |

The jitter budgets are not independent. The PTP budget is the floor: if the grandmaster and the transparent clocks hold the endpoints inside 1 µs, the IRT schedule can place a frame in a 500 µs window with 499 µs to spare. The EtherCAT distributed clock is disciplined from the same grandmaster through the motion controller, so a 1 µs time error at the controller appears as a 1 µs shift of the whole segment, not as a per-axis error. The EtherNet/IP cell does not use a scheduled window, so its 2 ms budget is dominated by the switch queues and the TCP traffic, and the CIP Sync timestamp is used for sequence-of-events rather than for cycle alignment.

::: {.budget title="The line budget"}
The machine's four domains use 94 µs of a 500 µs IRT red phase, 22.2 µs of a 250 µs EtherCAT cycle, 106 µs of a 10 ms EtherNet/IP RPI, and 111 µs of a 125 µs TSN gate cycle. The PTP servo holds the farthest endpoint inside 1 µs. Each number is a wire time or a schedule occupancy, not an average, and each leaves a stated margin for retries, diagnostics, and the frames that grow during commissioning.
:::

The first failure on the line appeared during commissioning, and it was not a protocol error. A service laptop was connected to the HMI port to download a firmware update. The IRT switch classified untagged frames on that port with the port's default priority, which the integrator had set to 6 to make the HMI's own traffic "real-time". A 1518-byte diagnostic frame entered the IRT queue 40 µs before an IRT frame was due. The switch was cut-through, but the diagnostic frame was already in transmission, and the IRT frame waited 123 µs behind it. The drive saw two consecutive cycles miss their window and dropped its enable. The schedule was correct; the classification was not. The fix was a default priority of 0 on the access ports, a separate VLAN for diagnostics, and a 512-byte frame-size limit on the IRT VLAN.

The second failure was quieter and took a week to find. The grandmaster's servo had been tuned for a 1 s sync interval, but the network ran gPTP at 125 ms. During a cable swap on the backbone, the servo lost three Sync messages and the integrator wound up. When the link returned, the phase error was 3 µs, and the servo corrected it in one step. The step propagated through the boundary clock to the EtherCAT distributed clock, the motion segment shifted by 3 µs, and one axis missed its 250 µs cycle during the sealing phase. The fix was anti-windup, a holdover threshold that froze the frequency after two missed Sync messages, and a gain that matched the 125 ms interval. The timestamp was present; the servo that consumed it was tuned for a different contract.

### Northbound without disturbing the southbound

The plant does not buy a packaging machine to keep its data. It buys the machine to produce cartons, and then it asks the machine to report what it did. The reporting path runs northbound: from the controllers to the historian, the MES, and the enterprise. The control path runs southbound: from the controllers to the drives and the I/O. The two paths share the TSN backbone, and the design question is how to carry the first without disturbing the second.

OPC UA PubSub is the payload convention for the northbound path. A publisher encodes a NetworkMessage with a publisher identifier, a dataset writer identifier, a sequence number, a timestamp, and the dataset fields, and sends it over UDP with the UADP binary encoding. The publishing interval is independent of the southbound cycle: 10 ms is a common choice for a historian, 100 ms for an MES, and 1 s for a dashboard. The bandwidth is trivial. A 1 KiB message every 10 ms is 0.8 Mbit/s, which is 0.08 percent of a 1 Gbit/s backbone. The problem is not bandwidth; it is the queue and the instant.

The first rule is queue isolation. A northbound burst must not enter the southbound queue, even if the link has capacity. The gateway that terminates the southbound protocol owns a process image, and it publishes a snapshot of that image from a queue that is separate from the one that serves the cyclic frames. If the two share a queue, a historian that reconnects after an outage can offer a megabyte of buffered messages, and the southbound frame behind them waits for the queue to drain. With separate queues, the burst waits, and the cyclic frame does not.

The second rule is gate admission. On a TSN backbone, the northbound stream is admitted to a gate window that is disjoint from the southbound window, or to a queue with a credit-based shaper that is not allowed to borrow the southbound queue's credits. A 1 ms gate cycle can reserve 600 µs for the aggregated southbound images, 300 µs for the northbound stream, and 100 µs for the guard bands. If the northbound demand exceeds its window, it waits for the next cycle. That wait is the price of the guarantee, and it is visible in the timestamp of the published sample.

The third rule is snapshot atomicity. A gateway that reads half of the process image before a cycle and half after it publishes a state that never existed. The snapshot must be taken at one point in the southbound cycle, with the cycle number and the PTP time attached, and it must be published as one immutable message. The timestamp is taken at the snapshot, not at the egress. If the gateway timestamps on egress, the sample's age is lost, and the historian cannot distinguish a slow network from a slow process. If it timestamps at the snapshot and publishes later, the subscriber can compute the age and the sequence number can detect a lost message.

| Boundary | Southbound contract | Northbound contract | Isolation mechanism | Failure it prevents |
|:--|:--|:--|:--|:--|
| IRT controller to historian | 1 ms scheduled red phase | 10 ms PubSub interval | separate VLAN and queue, gate window | a diagnostic burst delaying an IRT frame |
| EtherCAT master to MES | 250 µs distributed-clock cycle | 100 ms dataset publication | snapshot at cycle boundary, separate egress queue | a torn process image |
| EtherNet/IP scanner to MES | 10 ms RPI, 2 ms jitter | 100 ms PubSub interval | CIP Sync timestamp, sequence number | a sample with unknown age |
| TSN backbone to enterprise | 125 µs gate cycle | 1 s dashboard refresh | 802.1Qbv gate list, credit shaper | northbound traffic consuming the southbound window |

The northbound path does not make the southbound loop faster. It makes the data later but bounded, and it makes the delay visible. That is the whole value of the edge: the machine's schedule stays a schedule, and the plant's data acquires a timestamp that can be trusted.

### How to read this volume

Read Chapter 28 first. It establishes the vocabulary the rest of the volume uses: the descriptor ring, the ownership bit, the timestamp point, the path delay, the correction field, and the servo. A reader who skips it will treat PTP as a library call and miss that the timestamp point and the path asymmetry decide the accuracy.

Chapters 29, 30, and 31 may be read in any order after Chapter 28. They are three answers to the same question. EtherCAT removes the store-and-forward step and processes the frame in flight; PROFINET IRT reserves a slice of the cycle and protects it with a schedule; EtherNet/IP keeps the standard switch and binds the endpoints with a connection and an RPI. Read them as a comparison, not as a list. Chapter 32 assumes Chapter 28's clock and Chapter 30's schedule, and it generalises both into the TSN toolkit.

```text
  28  MAC / PHY / PTP
   |   descriptor ring, timestamp, servo
   |
   +--> 29  EtherCAT
   |        frame in flight, FMMU, distributed clock
   |
   +--> 30  PROFINET RT / IRT
   |        red phase, send clock, MRP
   |
   +--> 31  EtherNet/IP, CIP Sync
   |        encapsulation, RPI, CIP connection
   |
   +--> 32  TSN, OPC UA PubSub
            gPTP, gate list, preemption, UADP
```

The lab ladder is the same as in the earlier volumes. **Lab 1 — Guided** reproduces a trace, a budget, or a frame from the chapter and asks for observed values. **Lab 2 — Independent** removes one scaffold, changes one assumption, and requires a new test that fails when the invariant breaks. **Lab 3 — Challenge** adds a fault at the least convenient point, a different clock, or a second node, and requires a budget and evidence. An unmeasured challenge is a story, not an exercise.

### Verification

Every chapter's core invariant is a host test in `code/tests/`. The tests are named `test_ch28` through `test_ch32`. Each includes the chapter header and `test_support.hpp`, uses the `CHECK` macro, and returns `embedded::test::finish("test_chNN")`. The test must fail when the invariant is broken, not merely execute the happy path. A test that passes with the mechanism removed is a manuscript defect, because it proves only that the code ran.

| Chapter | Host test | What it proves | Target measurement |
|:--|:--|:--|:--|
| 28 | `test_ch28` | The descriptor ring never overwrites an unowned buffer, the timestamp arithmetic recovers a known offset, and the servo rejects a correction outside its bound. | Scope: MII transmit and receive timing; analyzer: PTP offset at the slave |
| 29 | `test_ch29` | The FMMU mapping and sync-manager direction agree, the working counter matches the expected slave count, and a malformed datagram is rejected. | Analyzer: EtherCAT frame and working counter; scope: distributed-clock sync signal |
| 30 | `test_ch30` | The packed frames fit the red phase, the DCP state machine completes discovery, and the MRP failover budget is inside the cycle. | Analyzer: PROFINET frame IDs and cycle; network tester: MRP failover |
| 31 | `test_ch31` | The encapsulation length and session handle match the CIP connection, and the RPI jitter stays inside the consumer's tolerance. | Analyzer: EtherNet/IP implicit traffic; timestamp: producer and consumer |
| 32 | `test_ch32` | Every stream has a positive window after the guard band, the gate list is monotonic in time, and a UADP message round-trips its dataset. | Analyzer: gate open and close; scope: preemption fragment boundary |

The commands below are normative. A chapter is not finished until both pass with the full warning set.

```bash
g++ -std=c++20 -Wall -Wextra -Werror -pedantic -Wconversion \
    -Wsign-conversion -Wshadow -Wundef -fno-exceptions -fno-rtti \
    -Icode/include -Icode/tests code/tests/test_ch28.cpp -o /tmp/test_ch28
/tmp/test_ch28

make verify-code
make check-links
```

Substitute the chapter number for `ch28`. The first command compiles one test with the full warning set; the second runs it. `make verify-code` configures `code/` with CMake, compiles every host test, and runs CTest. `make check-links` scans the Markdown for unresolved relative links. The flags are contract: `-Wconversion` catches the narrowing that turns a 32-bit timestamp difference into a wrapped 16-bit correction, and `-Werror` makes that a build failure rather than a warning in a log.

::: {.note title="The host is not the wire"}
A host test proves the ring arithmetic, the timestamp equations, the FMMU mapping, the frame packing, the gate-list arithmetic, and the UADP encoding. It cannot prove a PHY latency, a cable asymmetry, a switch's cut-through delay, or a grandmaster's holdover on a cold morning. Those are measured with a scope, an analyzer, and a timestamp at both ends of the path. The host test is evidence for the logic; the measurement is evidence for the budget.
:::

::: {.checkpoint title="Before you start"}
You need two Cortex-M4F boards with Ethernet MACs and PHYs, a managed switch that exposes its per-port counters, a PTP-capable grandmaster or a board that can act as one, and a capture point that can see the MII or RMII traffic. For the EtherCAT and PROFINET labs, an ESC-based slave and an IRT-capable switch are required; the host tests need only `g++` and `make`. A scope with at least 100 MHz of bandwidth and a protocol analyzer that decodes PTP, EtherCAT, and PROFINET are the instruments that turn a schedule into evidence.
:::

### Connections

Volume VI stands on Volumes I through V, Chapters 1 through 27. Chapter 1's linker map and vector table place every Ethernet interrupt and every DMA descriptor array; the receive handler is an entry in the same table as the reset handler. Chapter 2's C++20 subset is the implementation style: fixed-capacity rings, no exceptions, no RTTI, no heap in the receive path, and explicit conversions at every register and timestamp boundary. Chapter 3's exception model is the receive path itself, including the priority grouping that decides whether an Ethernet frame loses a descriptor to a higher-priority CAN interrupt. Chapter 4's DMA ownership rules are the direct model for the descriptor ring: the CPU and the engine pass a buffer without copying it, and the ownership bit is the same publication contract. Chapter 5's timer model is the time base that the PTP clock disciplines, and Chapter 6's watchdog and fault log are the recovery policy for a PHY that stops linking.

Volume II supplies the concurrency. Chapter 7's context switch is the boundary between the interrupt that receives a frame and the task that parses it; the receive queue is what makes the boundary safe. Chapter 8's response-time analysis gives the IRT cycle, the EtherCAT cycle, the CIP connection, and the TSN gate list their deadlines, and it is the reason the reference line states a 1 ms cycle rather than an average. Chapter 9's zero-copy pool is the frame-buffer contract for all four domains: a descriptor, an EtherCAT datagram, a CIP connection, and a UADP message all borrow a fixed buffer and return it, and none allocates in the interrupt. Chapter 10's safety supervisor and MISRA discipline supply the vocabulary for the SIL claim, the black-channel argument, and the evidence that a missed cycle is contained rather than merely logged.

Volume III is the contrast on the wire. Chapter 11's bit timing is the same sampling problem on a differential pair, but CAN arbitrates while Ethernet queues; the absence of arbitration is why Ethernet needs a schedule. Chapter 12's M_CAN controller moves frames between message RAM and the bus, which is the same producer and consumer problem as the descriptor ring. Chapter 13's fault confinement is the policy behind a PHY that must be removed from a redundant ring without dropping the cycle. Chapter 14's DBC serialization and code generation are the ancestors of the payload descriptions that CIP EDS files and OPC UA information models provide, and Chapter 15's J1939 address claim is the ancestor of the EtherNet/IP connection identity. Chapter 16's CANopen object dictionary is the direct ancestor of EtherCAT's CoE object dictionary, and Chapter 17's ISO-TP segmentation is the contrast to CIP's explicit messaging and to UADP's datagram.

Volume IV supplies the board-level vocabulary. Chapter 18's UART and RS-485 framing is the physical-layer contrast to Ethernet's Manchester and 4B/5B encodings; the same question, how a receiver recovers a clock, has a different answer. Chapter 19's Modbus transaction is the contrast to a cyclic Ethernet connection: one is a request and a response, the other is a producer and a consumer. Chapter 20's SPI and QSPI DMA transfers are the local ancestor of the Ethernet DMA engine, and their setup and hold margins are the same PHY margin problem at a shorter distance. Chapter 21's I2C pull-up window is the local bus behind a network device, and Chapter 22's 1-Wire, LIN, and SENT links are the service and actuator links below the cell.

Volume V is the nearest neighbour on the plant side. Chapter 23's PROFIBUS DP token and slot time are the direct ancestors of PROFINET's cycle and send clock; the migration from DP to PROFINET is the same process image with a new envelope. Chapter 24's DeviceNet and CIP connection model is the direct ancestor of EtherNet/IP: the same object model, the same producer and consumer pattern, a different transport. Chapter 25's HART loop is the analog contrast to a digital network, and its burst interval is the same publication contract as OPC UA PubSub. Chapter 26's BACnet MS/TP token is the contrast to a scheduled Ethernet cycle, and Chapter 27's ISOBUS object pool is the ancestor of the OPC UA information model that PubSub publishes. The gateway contract of Chapter 37 is the generalisation of the seam this volume crosses at the TSN backbone.

Volume VII closes the arc, Chapters 33 through 37. Chapter 33's FlexRay is another scheduled bus, with a TDMA cycle instead of a gate list, and it is the cleanest contrast to 802.1Qbv. Chapter 34's automotive Ethernet, SOME/IP, and DoIP apply the same 100BASE-T1 PHY, the same gPTP time base, and the same service-oriented payload to the vehicle. Chapter 35's black channel is the safety contract that runs over EtherCAT, PROFINET, EtherNet/IP, or TSN without changing the application; it explains why functional safety is a layer above the schedule, not a property of it. Chapter 36's BLE and LoRaWAN are the wireless last link, where the time-on-air replaces the cable delay and the retry policy replaces the gate. Chapter 37's protocol gateway and digital twin is the generalisation of the northbound path: a matrix of protocols, a latency budget per path, and a twin that must not drift from the plant.

Appendix A holds the Cortex-M registers that the MAC, DMA, and timer paths use. Appendix B holds the STM32 FDCAN message RAM that Volume III builds on, and it is the contrast to the Ethernet descriptor ring: both are fixed-capacity producer and consumer structures, and both fail when ownership is inferred rather than stored. Appendix C holds the worked solutions to every exercise in this volume, chapter by chapter. Appendix D places the five Ethernet protocols against the fieldbuses of Volume V and the automotive networks of Volume VII, with columns for medium, topology, rate, nodes, cycle, jitter, and configuration model.

The cable is the plant's, the clock is the grandmaster's, and the schedule is the contract that makes the two agree. Read the chapters in order, and when a frame arrives late, ask which of the three contracts it crossed: the schedule that admitted it, the timestamp that placed it, or the queue that served it.