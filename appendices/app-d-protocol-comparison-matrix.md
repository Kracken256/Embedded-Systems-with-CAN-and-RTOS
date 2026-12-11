## Appendix D — Protocol Comparison Matrix

Every chapter in Volumes III through VII defends one invariant on one network. Chapter 11 defends the sample point, Chapter 19 defends the silent interval, Chapter 29 defends the working counter, and Chapter 33 defends the static slot. This appendix puts those networks side by side so a design review can compare them without reading seven volumes in one sitting. It is a map, not a benchmark. A cell states what the standard permits or what the chapter derives; it does not promise that a particular product, cable, or firmware build achieves that number on a particular day.

The matrix is also not a ranking. A 100 Mbit/s Ethernet segment is not better than a 20 kbit/s LIN bus, and a 50 µs EtherCAT cycle is not better than a 5 ms FlexRay cycle. Each was designed for a different physical plant, cost target, and failure consequence. The useful question is not which protocol is fastest. The useful question is which contract can be made to fit the deadline, the topology, the payload, and the safety claim, with evidence the team can reproduce.

### The Three Contracts

A network is three contracts stacked on one another. The physical-layer contract is the analogue agreement that lets a receiver recover bits. It fixes the medium, termination, common-mode range, encoding, clock relationship, and allowed distance. It decides whether a bit arrives at all, not what the bit means. A CAN differential pair with the wrong termination, an RS-485 segment without fail-safe bias, a 100BASE-T1 link with a marginal PAM3 eye, and a LoRa chirp buried under the noise floor are all physical-layer failures. They are usually intermittent, temperature-dependent, and invisible to a protocol decoder that is handed a clean capture.

The framing contract is the digital agreement that lets a receiver find the start and end of a message and decide whether it is intact. It fixes the start delimiter, length encoding, bit stuffing, CRC, acknowledgment, and the rules for a fragment. A UART frame with a one-bit timing error, a CAN frame with a stuff-bit violation, an ISO-TP sequence number that repeats, and an Ethernet frame with a bad FCS are framing failures. They are detectable in principle, but only if the receiver checks the right field at the right layer.

The application-profile contract is the meaning layer. It fixes identifiers, addressing, state machines, timing expectations, and safety procedures. J1939 defines a parameter group and a transport session; CANopen defines an object dictionary and a network state machine; PROFIsafe and CIP Safety define how a safety function is encoded and supervised; SOME/IP defines service discovery and serialization. Two networks can share the same physical layer and framing and still be incompatible at this layer. A CAN analyzer that decodes raw frames is not a J1939 tool, and an Ethernet capture that shows valid UDP checksums does not prove that a PROFINET device is in the right state.

A design review that compares only the first contract will choose a cable. A review that compares only the second will choose a controller. A review that compares all three will choose a system, which is the only choice that survives commissioning.

### Determinism Classes

This appendix uses five determinism classes. They describe the mechanism that bounds latency, not the size of the number. A slow network with a hard schedule can be more deterministic than a fast network with a queue.

**T0, hard time-triggered.** A schedule grants each message a slot or a gate, and the deadline is proven by construction. FlexRay static slots, PROFINET IRT, TSN time-aware gates, and the EtherCAT distributed-clock cycle are in this class. The bound survives worst-case traffic because unscheduled traffic is not allowed to occupy the scheduled resource. The cost is configuration: the schedule must be computed, validated, and kept in sync with the application.

**T1, bounded cyclic or polled.** A master, token, or cyclic connection grants service in a defined order. The worst case is the scan or cycle time, and it is bounded if the master honors the schedule and every slave answers within its slot. Modbus RTU, PROFIBUS DP, BACnet MS/TP, LIN, HART, SPI, I2C, and EtherNet/IP class 1 connections are in this class. The bound is only as good as the master's implementation and the configured timeout.

**T2, priority or event arbitration.** Nodes contend, but the arbitration rule gives a deterministic winner. CAN, CAN FD, J1939, CANopen, DeviceNet, and ISOBUS are in this class. Latency is bounded when bus utilization and the priority assignment are bounded; it is not bounded by the protocol alone. A low-priority frame can be delayed indefinitely by a stream of higher-priority frames, which is why Chapter 8's response-time analysis and Chapter 13's fault confinement belong in the same review.

**T3, statistical contention or connection.** A scheduler or a backoff rule grants attempts, but delivery is statistical. BLE connection events and LonWorks predictive p-persistent CSMA are in this class. The connection interval or the backoff bounds when a node may speak, not whether the payload arrives; supervision or retry bounds detection, not delivery.

**T4, best effort.** The network offers no latency bound. LoRaWAN Class A is in this class: the end device transmits when it has data, the gateway forwards what it hears, and the network server decides what to do with a lost frame. Duty cycle, spreading factor, and retransmission set the practical probability, not a deadline.

### Reading the Master Matrix

The master matrix has one row per protocol, split into two tables so that it fits the page. The first carries the physical contract and the maximum payload; the second carries the timing, safety, and peripheral cost. Both tables list the protocols in the same order, so a design review reads one row in each. The volume and chapter column points to the chapter that derives the mechanism; a range means the protocol spans several chapters. The medium and topology columns describe the physical contract. Duplex distinguishes half-duplex shared media from full-duplex switched or point-to-point links. Maximum payload is the largest application unit the protocol can carry without fragmentation at the named layer; where a transport protocol extends it, both numbers are shown.

In the second table, bit rate or air time gives the nominal rate and, for wireless, the on-air time that dominates the deadline. The determinism column uses the classes just defined. The clock and sync column names the source of time, not the quality of the oscillator. Safety support names a standardized safety profile where one exists; "none" means the protocol has no safety layer, not that a safety function cannot be built on top of it. The final column names the MCU peripheral a firmware engineer will configure, which is often the real cost driver.

**Table D.1 — Physical and capacity contract.**

| Protocol | Volume / chapter | Medium | Topology | Duplex | Max payload |
|:--|:--|:--|:--|:--|:--|
| CAN 2.0A | III / 11–13 | Twisted pair, 120 Ω | Linear bus | Half | 8 B |
| CAN 2.0B | III / 11–13 | Twisted pair, 120 Ω | Linear bus | Half | 8 B |
| CAN FD | III / 12 | Twisted pair, 120 Ω | Linear bus | Half | 64 B |
| SAE J1939 | III / 15 | Twisted pair, 120 Ω | Linear bus | Half | 8 B per frame, 1785 B with transport |
| CANopen | III / 16 | Twisted pair, 120 Ω | Linear bus | Half | 8 B PDO, segmented SDO |
| ISO-TP | III / 17 | Inherited from CAN | Inherited | Half | 4095 B |
| Modbus RTU | IV / 19 | RS-485 twisted pair | Multidrop bus | Half | 253 B PDU, 256 B ADU |
| Modbus ASCII | IV / 19 | RS-485 twisted pair | Multidrop bus | Half | 253 B PDU, two characters per byte |
| Modbus TCP | IV / 19 | Ethernet | Switched star | Full | 253 B PDU, 260 B ADU |
| UART / RS-485 | IV / 18 | Twisted pair | Point-to-point or multidrop | Half or full | Byte stream, framed by the application |
| SPI | IV / 20 | Four-wire PCB | Point-to-point or daisy chain | Full | Byte stream, no standard frame |
| QSPI | IV / 20 | Six-wire PCB | Point-to-point | Full | Byte stream, four data lines |
| I2C | IV / 21 | Two-wire PCB | Multidrop bus | Half | Byte stream, 7-bit or 10-bit address |
| SMBus | IV / 21 | Two-wire PCB | Multidrop bus | Half | 32 B block |
| I3C | IV / 21 | Two-wire PCB | Multidrop bus | Half | Byte stream, dynamic address |
| 1-Wire | IV / 22 | One signal plus ground | Multidrop bus | Half | 64-bit ROM, device scratchpad |
| LIN | IV / 22 | Single wire, 12 V | Master-slave bus | Half | 8 B |
| SENT | IV / 22 | Three-wire sensor link | Point-to-point | Simplex | 24 bit data in six nibbles |
| PROFIBUS DP | V / 23 | RS-485 twisted pair | Multidrop bus | Half | 246 B |
| PROFIBUS PA | V / 23 | MBP-IS, 4–20 mA | Multidrop trunk | Half | 246 B |
| DeviceNet | V / 24 | CAN twisted pair | Linear bus | Half | 8 B per CAN frame, CIP fragments |
| HART | V / 25 | 4–20 mA current loop | Point-to-point or multidrop | Half | 32 B data, 64 B frame |
| BACnet MS/TP | V / 26 | RS-485 twisted pair | Multidrop bus | Half | 480 B |
| LonWorks | V / 26 | Transformer-isolated twisted pair | Free or bus topology | Half | 228 B |
| ISOBUS | V / 27 | CAN twisted pair | Linear bus | Half | 8 B per frame, 1785 B with transport |
| EtherCAT | VI / 29 | Ethernet | Line or ring | Full | 1498 B frame data |
| PROFINET RT | VI / 30 | Ethernet | Switched star or line | Full | 1440 B |
| PROFINET IRT | VI / 30 | Ethernet | Switched star or line | Full | 1440 B |
| EtherNet/IP | VI / 31 | Ethernet | Switched star | Full | 1500 B |
| TSN / 802.1Qbv | VI / 32 | Ethernet | Switched star or line | Full | 1522 B |
| OPC UA PubSub | VI / 32 | Ethernet or UDP | Switched star | Full | 256 B codec subset; 1300 B camera payload |
| FlexRay | VII / 33 | Two-wire differential | Bus or star | Half per channel | 254 B |
| 100BASE-T1 | VII / 34 | Single twisted pair | Point-to-point | Full | 1500 B |
| SOME/IP | VII / 34 | Ethernet | Switched star | Full | 16 B header plus payload |
| DoIP | VII / 34 | Ethernet | Switched star | Full | 8 B header plus diagnostic payload |
| BLE | VII / 36 | 2.4 GHz radio | Piconet | Half | ATT MTU 23–247 B, 20–244 B effective |
| LoRaWAN | VII / 36 | Sub-GHz radio | Star of stars | Half | 255 B |
| Black channel | VII / 35 | Any | Any | Inherited | 32 B payload, 13 B wire overhead |
| Protocol gateway | VII / 37 | Any | Any | Inherited | 2048 B frame slots |

**Table D.2 — Timing, safety, and peripheral cost.**

| Protocol | Bit rate or air time | Determinism | Clock / sync source | Safety support | Typical MCU peripheral |
|:--|:--|:--|:--|:--|:--|
| CAN 2.0A | 10 kbit/s to 1 Mbit/s | T2 priority | Bit clock, no global sync | None at protocol level | bxCAN or FDCAN |
| CAN 2.0B | 10 kbit/s to 1 Mbit/s | T2 priority | Bit clock, no global sync | None at protocol level | bxCAN or FDCAN |
| CAN FD | Up to 1 Mbit/s arbitration, 2–5 Mbit/s data phase | T2 priority | Bit clock with transmitter delay compensation | None; black channel optional | FDCAN or M_CAN |
| SAE J1939 | 250 kbit/s, 500 kbit/s in J1939-14 | T2 priority | Bit clock, no global time sync | None at protocol level | CAN controller with 29-bit filters |
| CANopen | 10 kbit/s to 1 Mbit/s | T2 priority with SYNC | SYNC object and heartbeat | CANopen Safety, SIL 3 capable | CAN controller |
| ISO-TP | Inherited from CAN | T2 priority | Inherited from CAN | None; used for secure bootloader | CAN controller |
| Modbus RTU | 1.2 kbit/s to 115.2 kbit/s | T1 polled | Master scan | None | UART with RS-485 transceiver |
| Modbus ASCII | 1.2 kbit/s to 115.2 kbit/s | T1 polled | Master scan | None | UART with RS-485 transceiver |
| Modbus TCP | 100 Mbit/s or 1 Gbit/s | T1 polled | TCP and master scan | None | Ethernet MAC |
| UART / RS-485 | 9.6 kbit/s to 10 Mbit/s | T1 point-to-point or polled | Asynchronous start bit | None | USART plus RS-485 transceiver |
| SPI | Up to 80 MHz clock | T1 master | Shared SCK | None | SPI |
| QSPI | 80 MHz kernel, 40 MHz flash clock | T1 master | Shared SCK | None | QSPI |
| I2C | 100 kbit/s standard, 400 kbit/s fast, 1 Mbit/s fast-plus, 3.4 Mbit/s high-speed | T1 master | SCL | None | I2C |
| SMBus | 100 kbit/s nominal, 35 ms transaction timeout | T1 master | SCL | None | I2C or SMBus peripheral |
| I3C | 12.5 Mbit/s SDR | T1 master | SCL | None | I3C |
| 1-Wire | 16.7 kbit/s standard, 125 kbit/s overdrive | T1 master | Master timing | None | GPIO and timer |
| LIN | 1 kbit/s to 20 kbit/s, 19.2 kbit/s typical | T1 master schedule | Master schedule | None | UART or LIN peripheral |
| SENT | Tick 3 µs to 90 µs | T1 sender | Sender clock | None | Timer and GPIO |
| PROFIBUS DP | 9.6 kbit/s to 12 Mbit/s | T1 token and poll | Master clock | PROFIsafe, SIL 3 capable | UART or PROFIBUS ASIC |
| PROFIBUS PA | 31.25 kbit/s | T1 token and poll | Master clock | PROFIsafe, SIL 3 capable | MBP-IS transceiver |
| DeviceNet | 125, 250, or 500 kbit/s | T2 priority | Bit clock, no global sync | CIP Safety, SIL 3 capable | CAN controller |
| HART | 1200 bit/s | T1 master | Master clock | None | UART and FSK modem |
| BACnet MS/TP | 9.6 kbit/s to 76.8 kbit/s | T1 token | Token and master clock | None | UART with RS-485 transceiver |
| LonWorks | 78.125 kbit/s | T3 statistical | Node clock | None | Neuron or LonWorks transceiver |
| ISOBUS | 250 kbit/s | T2 priority | Bit clock, no global time sync | None at protocol level | CAN controller |
| EtherCAT | 100 Mbit/s | T0 cyclic | Distributed clocks | Safety over EtherCAT, SIL 3 capable | EtherCAT slave controller |
| PROFINET RT | 100 Mbit/s or 1 Gbit/s | T1 cyclic | PTCP | PROFIsafe, SIL 3 capable | Ethernet MAC |
| PROFINET IRT | 100 Mbit/s | T0 scheduled | PTCP | PROFIsafe, SIL 3 capable | Ethernet MAC with IRT |
| EtherNet/IP | 100 Mbit/s or 1 Gbit/s | T1 cyclic | CIP Sync and PTP | CIP Safety, SIL 3 capable | Ethernet MAC |
| TSN / 802.1Qbv | 1 Gbit/s, 100 Mbit/s links allowed | T0 scheduled | gPTP | None inherent; black channel | Ethernet MAC with TSN |
| OPC UA PubSub | 100 Mbit/s or 1 Gbit/s | T1, T0 with TSN | PTP | None; security at OPC UA layer | Ethernet MAC |
| FlexRay | 10 Mbit/s per channel | T0 time-triggered | Global schedule and sync frames | None; bus guardian optional | FlexRay communication controller |
| 100BASE-T1 | 100 Mbit/s | T0 with TSN | gPTP | None inherent; black channel | Ethernet MAC-PHY |
| SOME/IP | 100 Mbit/s or 1 Gbit/s | T1 | PTP | None inherent; black channel | Ethernet MAC |
| DoIP | 100 Mbit/s or 1 Gbit/s | T1 | PTP | None inherent; black channel | Ethernet MAC |
| BLE | 1 or 2 Mbit/s | T3 statistical | Master connection events | None | BLE radio |
| LoRaWAN | 0.3–5.5 kbit/s at 125 kHz, 246.8 ms at SF9 for 33 B | T4 best effort | Network beacon in Class B | None | LoRa radio |
| Black channel | Inherited | Inherited | Inherited | SIL 3 capable | Any network peripheral |
| Protocol gateway | Inherited | Inherited | Multiple domains | Preserves the safety profile | Any network peripheral |

Read across one row at a time, using the first table for the physical contract and the second for timing, safety, and cost. The question is whether one protocol row satisfies the whole requirement, not whether one cell is larger than another.

### CAN and Its Profiles

CAN is the reference design for a priority-arbitrated bus. Every node sees every frame, the identifier doubles as the arbitration priority, and a dominant bit overwrites a recessive one without destroying the frame. CAN 2.0A uses an 11-bit identifier and CAN 2.0B a 29-bit identifier; both carry at most eight bytes and run at up to 1 Mbit/s. CAN FD keeps the arbitration phase compatible and switches to a second bit timing for the data phase, where the payload grows to 64 bytes and the rate can reach 5 Mbit/s under ISO 11898-1, with 8 Mbit/s available in some implementations. The price is a second sample point, transmitter delay compensation, and a controller that understands the larger DLC encoding. Chapter 11 derives the quantum, segment, and sample-point constraints for both phases; Chapter 12 maps them onto the M_CAN message RAM.

A CAN bus is a physical contract before it is a protocol. The pair needs 120 Ω termination at both ends, a common reference, and a propagation budget that fits before the sample point. The commonly quoted lengths of about 40 m at 1 Mbit/s and 500 m at 125 kbit/s are consequences of that budget, not independent rules. A star stub, a missing termination, or a node with a different oscillator can produce errors that only appear at the longest cable and the coldest temperature.

J1939, CANopen, ISO-TP, DeviceNet, and ISOBUS are profiles rather than different wires. J1939 decomposes the 29-bit identifier into priority, the EDP and DP bits, PDU format, PDU specific, and source address, and adds a transport protocol for up to 1785 bytes. CANopen replaces the raw identifier with an object dictionary, PDOs, SDOs, NMT, SYNC, and heartbeat. ISO-TP adds segmentation with a 4-bit sequence number and a 12-bit length for up to 4095 bytes. DeviceNet carries CIP over CAN at 125, 250, or 500 kbit/s. ISOBUS is the agricultural profile of J1939 with task-controller and virtual-terminal functions. The same controller can serve all of them; the firmware cannot, because the acceptance filters, state machines, and timing assumptions differ.

| Protocol | Standard | Identifier | Payload | Nominal rate | Arbitration | Error containment | Session layer | Safety profile |
|:--|:--|:--|:--|:--|:--|:--|:--|:--|
| CAN 2.0A | ISO 11898-1 | 11-bit | 8 B | Up to 1 Mbit/s | Bitwise, dominant wins | CRC, ACK, stuff count, TEC and REC | None | None |
| CAN 2.0B | ISO 11898-1 | 29-bit | 8 B | Up to 1 Mbit/s | Bitwise, dominant wins | CRC, ACK, stuff count, TEC and REC | None | None |
| CAN FD | ISO 11898-1:2015 | 11-bit or 29-bit | Up to 64 B | Up to 1 Mbit/s arbitration, 2–5 Mbit/s data | Bitwise in arbitration phase | CRC17 or CRC21, stuff count, TDC | None | None; black channel possible |
| SAE J1939 | SAE J1939-21 | 29-bit, PGN encoded | 8 B per frame, 1785 B with TP | 250 kbit/s, 500 kbit/s in J1939-14 | Bitwise, priority field | CAN CRC plus transport sequence | TP.CM, TP.DT, BAM or RTS/CTS | None |
| CANopen | CiA 301 | 11-bit, node ID 1–127 | 8 B PDO, segmented SDO | 10 kbit/s to 1 Mbit/s | Bitwise, identifier priority | CAN CRC plus SDO abort codes | PDO, SDO, NMT, SYNC, heartbeat | CANopen Safety, SIL 3 capable |
| ISO-TP | ISO 15765-2 | Inherited from CAN | 4095 B | Inherited from CAN | Inherited from CAN | CAN CRC plus sequence and flow control | Single frame, first frame, consecutive frame | None; used by secure bootloader |

Three numbers decide most CAN reviews. The first is the sample point: 75 to 80 percent for arbitration, 70 to 80 percent for the FD data phase, with the oscillator tolerance fitting the chosen segment split. The second is the arbitration ID map: a low-priority frame that shares an identifier with a high-priority stream is not a priority scheme. The third is the fault-confinement state: a node that has passed its error counters into bus-off must not be allowed to rejoin the bus without a bounded recovery, which is the gatekeeper invariant of Chapter 13.

### Serial and Board-Level Links

The serial family covers the links inside an enclosure and the field links that leave it. UART is the framing primitive: a start bit, five to nine data bits, an optional parity bit, and one or two stop bits, with no shared clock. RS-485 adds a differential transceiver, a terminated pair, and a direction control. The receiver needs fail-safe bias so an idle pair does not float into random start bits, and the driver needs a turnaround time that fits the transceiver and the cable. Chapter 18 derives the bias network and the frame-length boundary; the important review question is whether the idle interval is long enough for every receiver to re-arm.

Modbus RTU is the industrial profile of that link. It adds a slave address, a function code, a data field, and a CRC-16, with a 256-byte ADU and a 253-byte PDU. The frame boundary is a silent interval: 3.5 character times, fixed at 1.75 ms above 19.2 kbit/s, and 1.5 character times between characters, fixed at 750 µs above 19.2 kbit/s. Modbus ASCII uses two characters per byte and an LRC instead of a CRC, which makes it easier to read and slower on the wire. Modbus TCP keeps the PDU and replaces the serial framing with a 7-byte MBAP header and a TCP connection on port 502.

SPI and QSPI are synchronous board links with a shared clock and no defined message boundary. The controller asserts a chip select, clocks a configured number of bits, and the peripheral decides what the bits mean. Mode 0 through 3 select the clock polarity and phase; a mode mismatch produces a plausible but shifted word rather than a framing error. QSPI adds two or four data lines and is the usual path to a serial flash. The 80 MHz kernel clock and the 40 MHz flash clock that follows its divider are the book's reference operating point, not a promise that every board route can carry them; setup, hold, and round-trip delay decide the real limit.

I2C, SMBus, and I3C share a two-wire bus and a different failure model. I2C runs at 100 kbit/s in standard mode, 400 kbit/s in fast mode, 1 Mbit/s in fast-plus, and 3.4 Mbit/s in high-speed mode. The bus is open-drain, so the rise time is set by the pull-up and the bus capacitance, and clock stretching lets a slave hold the clock low. SMBus narrows the electrical and protocol rules and adds a 32-byte block transfer. I3C keeps the two wires but adds a 12.5 Mbit/s SDR mode, dynamic addressing, and in-band interrupts. A bus that works at 100 kbit/s and fails at 400 kbit/s is usually a rise-time or capacitance problem, not a protocol problem.

1-Wire, LIN, and SENT are the low-cost sensor and body links. 1-Wire uses one signal and a ground, a 64-bit ROM address, and a strict master-generated time slot; standard speed is about 16.7 kbit/s and overdrive reaches 125 kbit/s. LIN is a single-wire 12 V bus with a master schedule, a 13-bit break, a sync byte, and up to eight data bytes at 1 to 20 kbit/s, with 19.2 kbit/s as the common rate. SENT is a unidirectional sensor link with a tick between 3 µs and 90 µs, nibble encoding, six data nibbles, and a CRC nibble. None of the three has a safety layer, and none can be made deterministic beyond its master's schedule.

| Protocol | Physical layer | Framing | Max rate | Max distance | Max payload | Addressing | Error check | MCU peripheral |
|:--|:--|:--|:--|:--|:--|:--|:--|:--|
| UART / RS-485 | Differential pair, 120 Ω | Start, data, parity, stop | 10 Mbit/s | 1200 m at 100 kbit/s | Byte stream | None at the link layer | Parity optional | USART plus transceiver |
| Modbus RTU | RS-485 | Address, function, data, CRC | 115.2 kbit/s | 1200 m at low rate | 253 B PDU | 1–247 | CRC-16 | UART plus transceiver |
| Modbus ASCII | RS-485 | Colon, hex pairs, LRC | 115.2 kbit/s | 1200 m at low rate | 253 B PDU | 1–247 | LRC | UART plus transceiver |
| Modbus TCP | Ethernet | MBAP header plus PDU | 1 Gbit/s | Switched network | 253 B PDU | IP address and unit ID | TCP checksum | Ethernet MAC |
| SPI | Four-wire PCB | Chip select plus clocked bits | 80 MHz clock | Board scale | Byte stream | Chip select | None | SPI |
| QSPI | Six-wire PCB | Chip select plus four data lines | 80 MHz kernel, 40 MHz flash | Board scale | Byte stream | Chip select | None | QSPI |
| I2C | Two-wire open drain | Start, address, data, stop | 3.4 Mbit/s | Board scale | Byte stream | 7-bit or 10-bit | ACK per byte | I2C |
| SMBus | Two-wire open drain | Start, address, command, data | 100 kbit/s nominal | Board scale | 32 B block | 7-bit | PEC optional | I2C or SMBus |
| I3C | Two-wire open drain | Start, address, data, stop | 12.5 Mbit/s SDR | Board scale | Byte stream | Dynamic address | CRC optional | I3C |
| 1-Wire | One signal plus ground | Reset, presence, ROM, function | 125 kbit/s overdrive | About 100 m | 64-bit ROM | 64-bit ROM | CRC-8 | GPIO and timer |
| LIN | Single wire, 12 V | Break, sync, ID, data, checksum | 20 kbit/s | About 40 m | 8 B | 6-bit ID | Checksum | UART or LIN |
| SENT | Three-wire sensor link | Sync, status, data nibbles, CRC | Tick 3–90 µs | Sensor harness | 24 bit | None | CRC-4 | Timer and GPIO |

The serial table makes the trade explicit. A board link buys rate and determinism with distance and node count. A field link buys distance and noise immunity with rate. A sensor link buys cost with everything else. A design that needs 100 Mbit/s across a factory floor is not a serial problem, and a design that needs a 3.4 Mbit/s I2C transaction across a two-metre cable is usually a layout problem that no protocol can fix.

### Fieldbuses

The fieldbus generation solved a specific problem: how to connect many sensors and actuators to one controller over a cable that already exists in a plant. PROFIBUS DP uses RS-485 at 9.6 kbit/s to 12 Mbit/s, a token among active masters, and a master-slave cycle for up to 126 stations with a 246-byte data field and a 255-byte maximum frame. PROFIBUS PA keeps the protocol and changes the physical layer to MBP-IS, a 31.25 kbit/s current-modulated trunk that can carry power and data on the same pair. A PA segment is limited by the FISCO or Entity model, commonly 32 devices per segment and a 1900 m trunk, and the segment coupler is the place where the two physical layers meet.

DeviceNet is CIP over CAN. It runs at 125, 250, or 500 kbit/s, uses 64 MAC IDs, and defines a duplicate MAC ID check that a node performs before it claims an address. The trunk length falls with rate: about 500 m at 125 kbit/s, 250 m at 250 kbit/s, and 100 m at 500 kbit/s. A connection binds a scanner MAC, an adapter MAC, a connection type, and an expected packet rate; the four-EPR watchdog is the mechanism that turns a silent adapter into a detected failure. Chapter 24's duplicate-MAC scenario is the canonical fieldbus commissioning failure: two nodes with the same address both believe they own the line, and the symptom appears on a different station.

HART is the process-industry exception. It keeps the 4–20 mA analogue loop and superimposes a 1200 bit/s Bell 202 FSK signal at 1200 and 2200 Hz. A frame carries up to 32 bytes of data in a 64-byte frame, with a preamble of 5 to 20 bytes. Point-to-point mode uses the loop current for the primary variable and the digital signal for diagnostics and configuration. Multidrop mode puts up to 15 devices on one loop and loses the individual current signal, which is why the architecture decision precedes the protocol decision.

BACnet MS/TP and LonWorks are building-automation links. MS/TP is a token-passing RS-485 network at 9.6 to 76.8 kbit/s with a 480-octet data field and up to 127 masters. The token rotation bounds the scan: at 9,600 bit/s a 32-master segment with small frames rotates in about 10.3 s, and with 480-octet frames in about 24.6 s. LonWorks uses a 78.125 kbit/s transformer-isolated twisted pair, a predictive p-persistent CSMA scheme, and a 228-byte payload. Both are designed for a building's lifetime, not for a motion axis, and both need a gateway when they meet an industrial Ethernet backbone.

ISOBUS is J1939 in the field. ISO 11783 keeps the 250 kbit/s CAN physical layer, the 29-bit identifier, the 8-byte frame, and the 1785-byte transport protocol, and adds a task controller, a virtual terminal, and an implement ECU model. The review question is not whether the bus can carry the frame; it is whether the address claim, the task-controller geometry, and the virtual-terminal session survive a hot-plug at the headland.

| Protocol | Standard | Physical | Rate | Max nodes | Max payload | Determinism | Addressing | Safety profile |
|:--|:--|:--|:--|:--|:--|:--|:--|:--|
| PROFIBUS DP | IEC 61158 | RS-485, 120 Ω | 9.6 kbit/s to 12 Mbit/s | 126 stations | 246 B | T1 token and poll | Station address 0–125 | PROFIsafe, SIL 3 capable |
| PROFIBUS PA | IEC 61158-2 | MBP-IS, 31.25 kbit/s | 31.25 kbit/s | 32 devices per segment | 246 B | T1 token and poll | Station address | PROFIsafe, SIL 3 capable |
| DeviceNet | CIP over CAN | CAN pair, 120 Ω | 125, 250, or 500 kbit/s | 64 MAC IDs | 8 B per CAN frame | T2 priority | MAC ID 0–63 | CIP Safety, SIL 3 capable |
| HART | FieldComm HART 7 | 4–20 mA loop, Bell 202 | 1200 bit/s | 15 in multidrop | 32 B data | T1 master | Short or long address | None |
| BACnet MS/TP | ASHRAE 135 | RS-485 | 9.6–76.8 kbit/s | 127 masters | 480 B | T1 token | MAC address 0–127 | None |
| LonWorks | ANSI/CEA-709.1 | Twisted pair, transformer isolated | 78.125 kbit/s | 64 per channel | 228 B | T3 statistical | Neuron ID and domain | None |
| ISOBUS | ISO 11783 | CAN pair, 120 Ω | 250 kbit/s | 254 usable addresses | 8 B per frame, 1785 B with TP | T2 priority | 29-bit J1939 address | None at protocol level |

The fieldbus table exposes the common mistake of comparing only the rate. PROFIBUS DP at 12 Mbit/s and DeviceNet at 500 kbit/s are both "fast fieldbuses", but one is a token-passing RS-485 network with a 246-byte telegram and the other is a CAN priority network with an 8-byte frame and a connection-based application layer. The first has a bounded token rotation; the second has a bounded arbitration only under a bounded load. The numbers are not interchangeable, and neither is the commissioning procedure.

### Industrial Ethernet

Industrial Ethernet replaces the shared wire with a switched full-duplex link and then adds a schedule. The base is ordinary Ethernet: a 1500-byte payload, a 14-byte header, a 4-byte FCS, a preamble, and an inter-frame gap. At 100 Mbit/s a 1500-byte frame occupies about 123 µs on the wire, which is the number that matters when a cycle is 1 ms. At 1 Gbit/s the same frame is about 12.3 µs. A switched star removes collisions, but it does not remove queueing; a burst at a cycle boundary can still fill a port's descriptor ring.

PTP and its industrial profile gPTP provide the time base. The four timestamps of a sync exchange recover the path delay and the offset, and the servo must hold the slave clock inside the cycle budget after asymmetry and drift. Chapter 28's cold-corner example is the practical lesson: a crystal that is within its datasheet at 25 °C can drift by 2.4 ppm at the temperature extreme, and a proportional-only servo leaves a steady-state error equal to the frequency error.

EtherCAT is a master-polled Ethernet network that processes frames on the fly. The master sends an EtherType 0x88A4 frame through a line of slaves; each slave reads and writes its slice and forwards the frame, and the working counter records how many slaves served it. A frame carries up to 1498 bytes of EtherCAT data, up to 16 datagrams, and the slave controller provides 4 KiB of process RAM, 8 FMMUs, and 4 sync managers. Distributed clocks give a common time base, and the cycle can be as short as tens of microseconds. The invariant is not that the frame arrived; it is that the working counter equals the number of slaves that should have served the datagram, which is why a frame can be delivered and still be wrong.

PROFINET RT carries cyclic I/O over Ethernet with EtherType 0x8892 and a VLAN priority of 6. The RT cycle is typically 1 to 10 ms, and the watchdog is a multiple of the cycle. PROFINET IRT adds a scheduled phase with a cycle from 31.25 µs to 4 ms and a jitter below 1 µs, using PTCP for the time base. The same frame format carries RT and IRT; the difference is the schedule and the switch silicon. A network that is configured for RT and expected to behave like IRT will show jitter at the first burst, because RT has no reserved gate.

EtherNet/IP carries CIP over TCP for explicit messages and over UDP for class 1 implicit I/O. The encapsulation header is 24 bytes, the RPI is the producer's promised interval, and the consumer's deadline is a separate number. A 10 ms RPI with a 12 ms consumer deadline leaves 2 ms for jitter, queueing, and the consumer's own stack; a 4 ms late frame is a missed deadline even though every frame arrived. CIP Sync uses PTP to align producers and consumers, and CIP Safety provides the safety profile.

TSN and OPC UA PubSub are the convergence layer. IEEE 802.1Qbv adds time-aware gates to eight traffic classes, with a gate control list that opens and closes each class in a repeating cycle. A 16-entry list is enough for the examples in Chapter 32; a real schedule may need more. gPTP supplies the common time, and the gate closes the queue for best-effort traffic before the scheduled window. OPC UA PubSub carries UADP messages with a 23-byte header; the Chapter 32 codec subset admits a 256-byte payload, while the camera case carries 1300 bytes in a 1323-byte message. It is a data model and a publication pattern, not a safety protocol. TSN makes the publication window deterministic; it does not make the application safe.

| Protocol | Standard | Rate | Topology | Cycle | Jitter | Max payload | Sync | Safety profile |
|:--|:--|:--|:--|:--|:--|:--|:--|:--|
| Ethernet and PTP | IEEE 802.3, IEEE 1588 | 100 Mbit/s or 1 Gbit/s | Switched star | Best effort | Queue dependent | 1500 B | PTP or gPTP | None |
| EtherCAT | IEC 61158 | 100 Mbit/s | Line or ring | 250 µs typical; tens of µs possible | Sub-µs with DC | 1498 B frame data | Distributed clocks | FSoE, SIL 3 capable |
| PROFINET RT | IEC 61158 | 100 Mbit/s or 1 Gbit/s | Switched star or line | 1–10 ms | Sub-ms | 1440 B | PTCP | PROFIsafe, SIL 3 capable |
| PROFINET IRT | IEC 61158 | 100 Mbit/s | Switched star or line | 31.25 µs to 4 ms | Below 1 µs | 1440 B | PTCP | PROFIsafe, SIL 3 capable |
| EtherNet/IP | IEC 61158 | 100 Mbit/s or 1 Gbit/s | Switched star | RPI 1–3200 ms | RPI dependent | 1500 B | CIP Sync and PTP | CIP Safety, SIL 3 capable |
| TSN / 802.1Qbv | IEEE 802.1Q | 1 Gbit/s | Switched star or line | Configurable, 100 µs example | ns to µs | 1522 B | gPTP | None inherent; black channel |
| OPC UA PubSub | IEC 62541 | 100 Mbit/s or 1 Gbit/s | Switched star | Publisher interval | PTP dependent | 256 B codec subset; 1300 B camera payload | PTP | None; security at OPC UA layer |

The industrial Ethernet rows are not a ladder from RT to IRT to TSN. They are different contracts with different configuration costs. EtherCAT puts the schedule in the master and the slave controller; PROFINET IRT puts it in the switch and the engineering tool; TSN puts it in the network configuration and the gate control list. A team that cannot maintain the schedule should not choose the protocol that depends on it.

### Automotive and Safety Networks

The automotive family is organized by domain and by wire. Body and comfort functions use LIN at 1 to 20 kbit/s on a single 12 V wire with a master schedule. Powertrain and chassis functions use CAN or CAN FD on a terminated pair, with J1939 as the heavy-vehicle profile and ISO-TP for diagnostics and calibration. Safety-critical chassis functions use FlexRay when a fixed cycle and a static slot are required, or 100BASE-T1 when the bandwidth and the camera or radar payload justify Ethernet. Diagnostics use DoIP over Ethernet, and service-oriented communication uses SOME/IP.

FlexRay is the clearest example of a protocol that trades flexibility for a proof. A channel runs at 10 Mbit/s, the communication cycle is typically 5 ms, and the static segment is divided into slots of, for example, 100 µs. A 64-byte static payload fits that slot; a 254-byte frame does not, and Chapter 33's overrun is the arithmetic consequence. The global schedule is maintained by sync frames, the clock deviation window is plus or minus 1500 ppm, and coldstart requires at least two coldstart nodes and a bounded sequence of collision and consistency cycles. The bus guardian is an optional independent check that a node transmits only in its slot; it is not a safety certification.

100BASE-T1 is the automotive Ethernet physical layer. It runs 100 Mbit/s over a single unshielded twisted pair, uses PAM3 at three levels, and is specified for links up to 15 m in the vehicle. A 1500-byte frame occupies about 123 µs on the wire, which is why an Ethernet backbone can carry a camera stream and a control loop on the same physical infrastructure if the switch and the schedule separate them. gPTP provides the time base. SOME/IP adds a 16-byte header, service discovery, methods, events, and fields over UDP or TCP. DoIP adds an 8-byte header, a 32-bit length, tester and ECU addresses, and a separate activation line; its messages run over TCP or UDP port 13400.

The black channel in Chapter 35 is the safety answer that is independent of the wire. It wraps a 32-byte payload in 13 bytes of wire overhead, adds a 24-bit sequence number and a CRC-32C, and supervises the sequence and the safety-related timing at both ends. The SIL 3 budget is a PFH of \(8 \times 10^{-8}\) per hour, of which the black-channel share is \(1.6 \times 10^{-8}\) per hour. The profile can run over CAN, Ethernet, or a wireless link because it treats the underlying network as unreliable. It cannot make a network reliable; it can only detect the failures the network is allowed to have.

| Protocol | Standard | Rate | Topology | Payload | Cycle | Sync | Safety | Typical function |
|:--|:--|:--|:--|:--|:--|:--|:--|:--|
| CAN | ISO 11898-1 | Up to 1 Mbit/s | Linear bus | 8 B | Event | Bit clock | None | Powertrain and chassis |
| CAN FD | ISO 11898-1:2015 | 2–5 Mbit/s data phase | Linear bus | 64 B | Event | Bit clock with TDC | None; black channel optional | Powertrain and gateway |
| SAE J1939 | SAE J1939-21 | 250 kbit/s | Linear bus | 8 B, 1785 B with TP | Event | Bit clock | None | Heavy vehicle |
| ISO-TP | ISO 15765-2 | Inherited from CAN | Linear bus | 4095 B | Event | Inherited | None | Diagnostics and calibration |
| FlexRay | ISO 17458 | 10 Mbit/s per channel | Bus or star | 254 B | 5 ms typical | Global schedule | None; bus guardian optional | Chassis and safety |
| 100BASE-T1 | IEEE 802.3bw | 100 Mbit/s | Point-to-point | 1500 B | Event or TSN | gPTP | None inherent; black channel | Camera, radar, backbone |
| SOME/IP | AUTOSAR SOME/IP | 100 Mbit/s or 1 Gbit/s | Switched star | 16 B header plus payload | Event | PTP | None inherent; black channel | Service communication |
| DoIP | ISO 13400-2 | 100 Mbit/s or 1 Gbit/s | Switched star | 8 B header plus payload | Session | PTP | None inherent; black channel | Diagnostics |
| LIN | ISO 17987 | 1–20 kbit/s | Master-slave | 8 B | Master schedule | Master schedule | None | Body and comfort |
| SENT | SAE J2716 | Tick 3–90 µs | Point-to-point | 24 bit | Sender frame | Sender clock | None | Sensors |

The automotive table is a reminder that "automotive Ethernet" is not one protocol. 100BASE-T1 is a PHY, SOME/IP is a service layer, DoIP is a diagnostic transport, and gPTP is a time base. A design that says "we will use automotive Ethernet" has specified a cable and a connector, not an architecture.

### Wireless

BLE and LoRaWAN solve different problems and should not be compared on bit rate. BLE is a short-range, connection-oriented radio at 2.4 GHz with 1 or 2 Mbit/s on the air. A connection interval of 7.5 ms to 4 s sets when the master and slave may exchange; slave latency of 0 to 499 lets the slave skip that many events; the supervision timeout of 100 ms to 32 s declares the link dead. The ATT MTU is 23 to 247 bytes, with 20 to 244 bytes of effective payload after the headers. A 1 s interval with latency 9 gives a 10 s effective reporting period; the demonstrator's 21 s supervision timeout then gives the 31 s detection bound, which is the supervision arithmetic, not a guarantee that a sample arrives.

LoRaWAN is a long-range, low-power, star-of-stars network in the sub-GHz bands. A LoRa symbol uses a spreading factor from 7 to 12 and a bandwidth of 125, 250, or 500 kHz; at 125 kHz the raw rate is about 0.3 to 5.5 kbit/s. The demonstrator's 33-byte PHY payload at SF9 and 125 kHz occupies 246.8 ms on the air, and the EU868 duty cycle of 1 percent sets the ceiling; 246.8 ms every 60 s is 0.41 percent. The maximum PHY payload is 255 bytes, the link is AES-128 protected at the MAC and application layers, and Class A has no downlink schedule other than the receive windows after an uplink. A 53.8 dB link margin at 1 km is a planning number, not a commissioning certificate.

| Protocol | Standard | Band | Rate | Range | Payload | Topology | Determinism | Security | Safety |
|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|
| BLE | Bluetooth 5 | 2.4 GHz | 1 or 2 Mbit/s | About 10–100 m | 23–247 B ATT MTU | Piconet | T3 statistical | AES-CCM | None |
| LoRaWAN | LoRaWAN 1.0.x | Sub-GHz ISM | 0.3–5.5 kbit/s at 125 kHz | 1–15 km rural | 255 B PHY | Star of stars | T4 best effort | AES-128 | None |

The wireless rows belong in a design review only when the requirement is genuinely wireless. A cable that can be installed is almost always more deterministic, more secure, and easier to certify than a radio. A battery-powered sensor that must last five years is a genuine wireless requirement; a machine guard that must stop in 20 ms is not.

### Decision Tables

A protocol choice is a mapping from a requirement to a mechanism. The following table is a set of "choose this when" rules: read the left column as the dominant constraint, then take the first choice, consider the acceptable alternative, and reject the row's case when the stated condition applies. It is deliberately opinionated; the review should record the reason when it departs from it.

| Requirement | First choice | Acceptable alternative | Reject when |
|:--|:--|:--|:--|
| Hard motion control below 1 ms | EtherCAT or PROFINET IRT | TSN with 802.1Qbv | The team cannot maintain a schedule |
| Safety function at SIL 3 | PROFIsafe, CIP Safety, FSoE, or CANopen Safety | Black channel over the chosen network | The network has no diagnostic coverage for the failure modes |
| Large configuration or file transfer | Ethernet with TCP or OPC UA | ISO-TP over CAN FD | The payload is needed inside a 10 ms control loop |
| Long-distance process measurement | HART or PROFIBUS PA | RS-485 with a defined protocol | The loop must carry video or motion |
| Battery-powered sensor | BLE or LoRaWAN | Sub-GHz proprietary radio | The data is used in a closed-loop control |
| Body and comfort | LIN | CAN | The function needs more than 8 bytes per frame |
| Powertrain and chassis | CAN FD | FlexRay for a fixed schedule | The load and priority map are unbounded |
| Vehicle diagnostics | DoIP | ISO-TP over CAN | The vehicle has no Ethernet and the tester is CAN-only |
| Building HVAC | BACnet MS/TP or BACnet/IP | LonWorks | The building needs a motion-quality cycle |
| Mobile agricultural implement | ISOBUS | J1939 with a private profile | The implement needs a proprietary high-rate sensor stream |
| Noisy motor cable | RS-485, CAN, or 100BASE-T1 | Shielded Ethernet | The link is I2C or SPI over a long cable |
| Low-cost board sensor | I2C, SENT, or 1-Wire | SPI | The sensor needs a safety certificate |

The anti-pattern table is the complement. Each row is a failure that looks like a protocol problem but is really a contract mismatch.

| Symptom | Tempting choice | Mechanism of failure | Correct move |
|:--|:--|:--|:--|
| "We need more bandwidth, so use Ethernet" | Replace a fieldbus with Ethernet | The cycle and the queueing are unchanged; the new network has more configuration | Measure the deadline and jitter at the consumer first |
| "CAN is too slow for our 1 ms loop" | Raise the bit rate | Arbitration and frame length still bound the worst case | Reduce payload, split the network, or move to a scheduled Ethernet |
| "Modbus is simple, so it is deterministic" | Poll more slaves | The scan time is the sum of every transaction and timeout | Compute the scan with the slowest slave and the retry budget |
| "Wireless is cheaper than cable" | Use BLE for a control loop | Retransmission and supervision are not a deadline | Use wireless only for monitoring or non-critical reporting |
| "The gateway is transparent" | Forward frames without a model | Timestamps, sequence, and safety CRC cross domains with different clocks | Treat the gateway as a protocol translator with a budget |
| "The safety PLC certifies the network" | Assume SIL applies to the wire | The safety profile covers the end-to-end function, not the cable | Certify the function, including the gateway and the diagnosis |
| "The bus works on the bench" | Skip termination and bias | Reflections and floating idle appear only at the plant | Test the physical layer at the installed length and temperature |
| "The payload fits in one frame" | Ignore fragmentation | A transport protocol adds headers, sequence, and timeouts | Budget the largest message, not the typical one |
| "The clock is accurate enough" | Use the datasheet at 25 °C | Drift and asymmetry consume the sync budget at the temperature extreme | Measure the oscillator over temperature and the path asymmetry |
| "The protocol has a CRC, so it is safe" | Treat CRC as a safety mechanism | A CRC detects some errors, not stale data, addressing, or timing | Add a safety profile with sequence and timeout supervision |

The first table answers "which protocol"; the second answers "which argument is about to go wrong". A design review should keep both visible, because the most expensive mistakes are usually defended with a true statement about the wrong layer.

### Migration from Legacy Buses to an Ethernet Backbone

Most plants do not replace a fieldbus; they add an Ethernet backbone above it. The legacy segment keeps its devices, its wiring, and its commissioning records, and a gateway presents those devices to the new network. The migration is successful only when the gateway preserves the properties the legacy protocol used to guarantee. A gateway that forwards bytes without terminating the old protocol is a repeater with a new address, and it will fail at the first difference in cycle, timestamp, or safety supervision.

| Legacy bus | Ethernet backbone | Gateway function | Preserve | Failure if lost |
|:--|:--|:--|:--|:--|
| CAN or CAN FD | EtherCAT | Map CAN identifiers to PDO entries | Priority order and cycle phase | A high-priority frame arrives after a low-priority one |
| PROFIBUS DP | PROFINET | DP-to-PN proxy or coupler | Station address and diagnostic state | The controller writes the wrong device |
| DeviceNet | EtherNet/IP | CIP routing gateway | MAC identity and expected packet rate | The connection watchdog trips or never trips |
| Modbus RTU | Modbus TCP | Modbus gateway | Unit ID and register map | A write reaches the wrong slave |
| HART | OPC UA | HART-to-OPC UA server | Process value status and timestamp | A stale value is published as current |
| BACnet MS/TP | BACnet/IP | BACnet router | Device instance and COV subscriptions | Duplicate device instances appear |
| FlexRay | 100BASE-T1 with TSN | Domain gateway | Cycle, static slot, and sync phase | The schedule slips and jitter grows |
| LIN | 100BASE-T1 | Body gateway | Master schedule and frame ID | A body frame is missing or duplicated |
| J1939 or ISOBUS | Ethernet | Telematics gateway | PGN, source address, and timestamp | A fault is attributed to the wrong ECU |

The migration table is also a list of questions for the gateway vendor. Does the gateway terminate the old protocol, or does it tunnel it? Does it keep the old address space, or does it remap it? Does it timestamp at ingress, at egress, or both? Does it preserve the safety CRC end to end, or does it recompute it? A "yes" to the first question and "no" to the last is a common and dangerous combination.

### What a Gateway Must Preserve

A gateway is a protocol translator with a deadline. It terminates the ingress domain, validates the frame, reconstructs the application object, and re-encodes it for the egress domain. Six properties must cross the boundary even when the wire, the frame format, and the clock all change.

**Timestamps.** A timestamp taken at the gateway's egress describes when the gateway sent the frame, not when the sensor sampled it. If the consumer's deadline is measured from the sample, the gateway must carry the ingress timestamp and, where the protocols allow, the source's own timestamp. A gateway that re-stamps at egress silently removes the age of the data from the consumer's view.

**Sequence.** A sequence number detects loss, duplication, and reordering. If the ingress protocol has one, the gateway must either preserve it or maintain a mapping that the egress consumer can interpret. Restarting the sequence at zero on the egress side makes a duplicate look new after a gateway reboot, which is exactly the failure the sequence was meant to catch.

**Safety CRC.** A safety profile computes a CRC over the safety data and often over a connection identifier and a sequence counter. A gateway that recomputes the CRC with a new identifier creates a valid CRC over the wrong object. The safe design is to carry the safety PDU end to end, or to terminate the safety connection at the gateway and run a second safety connection on the egress side with an explicit, certified mapping.

**QoS and priority.** A CAN identifier's priority, a PROFINET VLAN tag, and a TSN traffic class are different mechanisms with the same purpose. The gateway must map the intent, not the number. A low-priority CAN frame does not become high priority because it lands in VLAN 6, and a high-priority safety frame does not become low priority because the gateway's default queue is best effort.

**Cycle and phase.** A cyclic protocol has a phase as well as a period. A gateway that forwards a 10 ms frame with a 3 ms queueing delay has changed the phase by 3 ms even though the period is still 10 ms. If the consumer closes its control loop on the arrival instant, the phase error is a control error. The gateway must either preserve the phase or publish the delay so the consumer can compensate.

**Identity and diagnostics.** An address is an identity in most fieldbuses, not a routing label. A device's station address, MAC ID, or source address appears in its diagnostic records and in the engineer's drawings. A gateway that hides the identity makes a fault report untraceable. The egress object should carry the original identity, the ingress port, and the gateway's own health.

The preservation table adds status as a seventh object. A value that survives the translation but loses its quality flag is not usable, because the consumer cannot distinguish a fresh measurement from a frozen one.

| Object | Why it matters | Preservation mechanism | Verification |
|:--|:--|:--|:--|
| Timestamp | The consumer needs the age of the sample | Carry the ingress timestamp in the payload or a companion object | Compare the timestamp with a known event at the source |
| Sequence | Detects loss, duplication, and reorder | Preserve the counter or publish an explicit mapping | Inject a duplicate and a gap at the ingress |
| Safety CRC | Proves the safety PDU is intact | Carry the safety PDU end to end or terminate and re-establish | Corrupt one byte and confirm the consumer rejects it |
| QoS and priority | Preserves the intended service class | Map by intent, not by numeric value | Measure the egress latency under background load |
| Cycle and phase | Preserves the control instant | Schedule the egress slot and report the queueing delay | Capture ingress and egress with a common time base |
| Identity | Keeps diagnostics traceable | Carry the original address and ingress port | Remove a device and check the diagnostic record |
| Status | Distinguishes valid, stale, and failed | Publish a quality flag with the value | Freeze the source and confirm the flag changes |

### The Latency Budget Question

The first question in a gateway review is not "what is the throughput" but "what is the deadline, and which terms consume it". Let the end-to-end latency be the sum of the sampling delay, the ingress queueing delay, the gateway's processing delay, the egress queueing delay, the network serialization delay, the switch queueing delay, the consumer's stack delay, and the application's jitter allowance:

$$L_{\max} = L_{\text{sample}} + L_{\text{ingress}} + L_{\text{gateway}} + L_{\text{egress}} + L_{\text{serial}} + L_{\text{switch}} + L_{\text{consumer}} + L_{\text{jitter}}.$$

Each term is measured at the point where it occurs. The sampling delay is set by the sensor's conversion and the source's task period. The ingress queueing delay is set by the source's stack and the gateway's receive ring. The gateway term is the decode, validation, mapping, and encode path. The egress term is the transmit queue. The serialization term is the frame length divided by the link rate. The switch term is the queue behind other traffic. The consumer term is the receive stack and the application's read. The jitter term is the allowance for the terms that are not worst-case simultaneously.

The Volume VII demonstrator's worked case has a worst-case sample age of 55.4 ms against a 60 ms deadline, a margin of 4.6 ms, or 7.7 percent. In the demonstrator's terms, the 55.4 ms is 5.0 ms of FlexRay cycle wait, 0.10 ms from the receive interrupt to the ring, 0.05 ms of route lookup, 0.20 ms of OPC UA encoding, 50.0 ms of publish queue, and 0.082 ms of Ethernet serialization at 1 KiB. The sum is 55.43 ms before rounding. The case passes the deadline and fails a 10 percent margin rule, which is the correct outcome for a review: the design is not automatically rejected, but the team must either reduce a term or justify why the margin is adequate for the measured distribution. A budget that is assembled from datasheet maxima and then compared with a deadline is not a proof; it is a hypothesis that the commissioning capture must confirm.

| Term | What it measures | Where it is observed | Review question |
|:--|:--|:--|:--|
| Sampling | Sensor conversion and source task period | Source application | Is the sample taken at the instant the control law assumes? |
| Ingress queue | Source stack and gateway receive ring | Gateway ingress capture | What is the worst-case queue depth at the cycle boundary? |
| Gateway processing | Decode, validate, map, encode | Gateway trace | Does the mapping allocate or block? |
| Egress queue | Gateway transmit ring | Gateway egress capture | Is the frame behind a burst of lower-priority traffic? |
| Serialization | Frame length divided by link rate | Wire capture | Is the frame length the worst case or the typical case? |
| Switch queue | Queueing behind other ports | Switch statistics | Which traffic class shares the egress port? |
| Consumer stack | Receive path and application read | Consumer trace | Does the consumer block on a lower-priority task? |
| Jitter allowance | Terms not simultaneously worst case | Statistical capture | Is the allowance measured or assumed? |

The budget question also has a direction. A gateway can add latency, but it cannot remove the source's sampling delay or the consumer's stack delay. If the sum already exceeds the deadline before the gateway is added, the correct move is to change the architecture, not to buy a faster gateway. A faster gateway reduces only the gateway and egress terms, and those are rarely the largest.

### Verification Map

Each chapter's invariant is executable. The test in `code/tests/test_chNN.cpp` includes the chapter header and `test_support.hpp`, uses the `CHECK` macro with a boolean condition, and returns `embedded::test::finish("test_chNN")`. The table below maps the protocol to the test and to the property that fails when the mechanism is removed. The tests are not a coverage report; they are the form in which the chapter's claim can be checked on a host without the target hardware.

| Protocol | Chapter | Test | Invariant proved |
|:--|:--|:--|:--|
| CAN bit timing | 11 | `test_ch11` | Every node's sample point lies inside the window at the configured rate |
| CAN FD and M_CAN | 12 | `test_ch12` | The DLC, payload length, and message-RAM layout agree with the frame |
| Fault confinement | 13 | `test_ch13` | A node reaches bus-off at the counter boundary and recovers only through the gate |
| DBC codec | 14 | `test_ch14` | Pack and unpack round-trip every signal without crossing a bit boundary |
| SAE J1939 | 15 | `test_ch15` | PGN extraction, transport reassembly, and address claim terminate correctly |
| CANopen | 16 | `test_ch16` | SDO, PDO, NMT, and heartbeat transitions match the object dictionary |
| ISO-TP and bootloader | 17 | `test_ch17` | Block size, STmin, sequence wrap, and image authentication hold |
| UART and RS-485 | 18 | `test_ch18` | The sampling margin survives both oscillator corners; bias and turnaround pass their own gates |
| Modbus | 19 | `test_ch19` | t3.5 and t1.5 boundaries, CRC, and exception responses are exact |
| SPI and QSPI | 20 | `test_ch20` | Round-trip setup and hold margins stay positive for the mode, clock, jitter, and temperature corner |
| I2C, SMBus, I3C | 21 | `test_ch21` | The installed pull-up lies inside the DC and rise-time window, and START/STOP decode at the same crossing |
| 1-Wire, LIN, SENT | 22 | `test_ch22` | ROM search CRC, LIN break, and SENT tick survive the single-wire time budget |
| PROFIBUS DP and PA | 23 | `test_ch23` | Token rotation and telegram timing stay inside the slot |
| DeviceNet | 24 | `test_ch24` | Duplicate MAC ID is rejected and the EPR watchdog expires exactly |
| HART | 25 | `test_ch25` | The DC loop, modulator phase continuity, and demodulator energy budget close together |
| BACnet MS/TP and LonWorks | 26 | `test_ch26` | One master holds the token, and timeouts and frame boundaries preserve the rotation |
| ISOBUS | 27 | `test_ch27` | Address claim, task controller, and virtual terminal sessions survive |
| Ethernet and PTP | 28 | `test_ch28` | Descriptor ownership and the PTP servo converge inside the budget |
| EtherCAT | 29 | `test_ch29` | Working counter and logical mapping agree with the served datagrams |
| PROFINET RT and IRT | 30 | `test_ch30` | EtherType, Frame ID, schedule fit, and redundancy budget all hold |
| EtherNet/IP and CIP Sync | 31 | `test_ch31` | Encapsulation, RPI, and consumer jitter stay inside the connection |
| TSN and OPC UA PubSub | 32 | `test_ch32` | Gate control list and UADP publication preserve the window |
| FlexRay | 33 | `test_ch33` | Oscillator window, static-slot fit, and sync midpoint all hold in the same cycle |
| Automotive Ethernet | 34 | `test_ch34` | PAM3 echo convergence, SOME/IP length, SD TTL, and DoIP activation all hold |
| Black channel | 35 | `test_ch35` | CRC, connection identifier, sequence, and SIL budget reject a corrupted or stale frame |
| BLE and LoRa | 36 | `test_ch36` | BLE latency and LoRa time-on-air fit the deadline and the duty cycle |
| Protocol gateway | 37 | `test_ch37` | No wildcard route, descriptor ownership survives a full ring, timestamp age is checked, and the latency bound rejects past the deadline |

The verification command is the one in the repository's working agreement:

```bash
g++ -std=c++20 -Wall -Wextra -Werror -pedantic -Wconversion \
    -Wsign-conversion -Wshadow -Wundef -fno-exceptions -fno-rtti \
    -Icode/include -Icode/tests code/tests/test_chNN.cpp -o /tmp/test_chNN
/tmp/test_chNN
```

A passing test prints `test_chNN: ok`. A test that still passes after the guarded mechanism is removed is not a test of the invariant; it is a smoke test. The mutation check is part of the review, not an optional extra.

### Design Review: Five Questions

A protocol review that starts with a product name will end with a preference. A review that starts with five questions will end with a decision record. The questions are ordered by the cost of getting them wrong, not by the order in which the protocols appear in this appendix.

**1. What is the deadline, and where is it measured?** The deadline is the worst-case time from the physical event that starts the function to the actuator that completes it. It is not the communication cycle, and it is not the controller's task period. A 1 ms bus cycle with a 10 ms sensor filter and a 5 ms actuator settling time has a 16 ms deadline, not a 1 ms deadline. The review must name the start event, the end event, and the measurement point for each. A team that cannot state the deadline in one sentence is not ready to choose a protocol.

The deadline also has a distribution. The worst case is the number that matters for a hard real-time function, but the 99.9th percentile is the number that matters for a soft function and for the field diagnosis. A design that meets 60 ms at the median and misses it once per shift is not a 60 ms design. The commissioning capture should record the distribution, not just the best cycle.

**2. What jitter does the control law tolerate?** Jitter is the variation in the time at which the consumer observes a sample, and it has three forms. Period jitter changes the interval between samples. Phase jitter changes the offset from the nominal instant. Latency jitter changes the age of the data at the consumer. A control loop can be tolerant of one and intolerant of another. A 1 ms cycle with 500 µs of phase jitter can excite a mechanical resonance that a 2 ms cycle with 50 µs of jitter would not. The review must state which form the control law assumes and what the measured distribution is.

The protocol's determinism class is only the starting point. A T0 network with a badly configured gate can produce more jitter than a T1 network with a well-configured master. A T2 network with bounded load can be more predictable than a T1 network with a retry storm. The class tells the team which mechanism to inspect; it does not replace the measurement.

**3. What is the largest payload, not the typical one?** The payload question is about the largest message the application will ever send, including the growth the team has not designed yet. A CAN frame carries 8 bytes and a J1939 transport carries 1785 bytes; a firmware update over ISO-TP can carry 4095 bytes; an Ethernet frame carries 1500 bytes before the transport headers. A design that budgets the typical 16-byte message and later adds a 512-byte configuration block has changed the latency of every other message on the segment.

The payload also has a wire cost. A 32-byte application object may become 45 bytes with a safety header, 53 bytes with a transport header, and 71 bytes with Ethernet framing. At 250 kbit/s, 71 bytes is about 2.3 ms of serialization before any queueing. The review should show the application size, the protocol size, and the wire size in the same row.

**4. What is the topology, including the installed length?** The topology question is not "bus or star". It is the drawing that the electrician will install: the number of nodes, the cable type, the termination points, the stub lengths, the power and isolation boundaries, and the gateways. A CAN bus with a 30 m stub is not the same network as a CAN bus with a 0.3 m stub even though both are "CAN". An RS-485 segment with the bias resistor at one end and the termination at the other is not the same segment as one with both at the same end.

The installed length is the length after the cable tray, the door, and the service loop, not the length on the schematic. The review should require the as-built drawing and the measured resistance between the pair and the shield. A protocol that is correct on a 1 m bench can fail at 24 m because the bias, the termination, or the common-mode range was never part of the bench.

**5. What is the safety claim, and what covers the gateway?** The safety question is not "does the protocol have a CRC". It is the allocation of the safety function to a profile, the diagnostic coverage for the failure modes, and the proof that the allocation survives every translation. PROFIsafe, CIP Safety, FSoE, and CANopen Safety each define a safety PDU, a connection identifier, a sequence, and a timeout. A black channel defines the same properties above any network. The claim must include the sensor, the network, the gateway, the controller, and the actuator.

The gateway is the usual hole. A safety connection that terminates at the gateway and restarts on the other side is two safety connections, not one, and the mapping between them is part of the claim. A gateway that forwards the safety PDU unchanged is one connection, but it must not re-stamp the timestamp, renumber the sequence, or recompute the CRC. The review should ask for the PFH budget and the share allocated to the gateway, not just the certificate of the endpoint.

### One-Page Checklist

The checklist is the minimum evidence for a design review. It is deliberately short enough to be read in one sitting and specific enough that a "yes" can be audited.

| Check | Question | Evidence required | Pass condition |
|:--|:--|:--|:--|
| Deadline | Is the end-to-end deadline stated from event to actuator? | Timing diagram with start and end events | One number per function, with a measurement point |
| Margin | Does the worst-case budget leave at least 10 percent? | Sum of sampling, queue, gateway, serialization, and consumer terms | Margin is measured, not assumed |
| Jitter | Is the control law's jitter tolerance stated by type? | Period, phase, and latency distributions | Worst case is inside the tolerance |
| Payload | Is the largest message budgeted, not the typical one? | Application, protocol, and wire sizes | The largest message fits the cycle and the buffer |
| Fragmentation | Is the transport session bounded and timed out? | Sequence, block size, STmin, and timeout settings | A lost fragment destroys the session, not the data |
| Topology | Is the as-built drawing available? | Node count, cable type, termination, stubs, isolation | Installed length and taps are inside the physical budget |
| Physical layer | Is termination and bias measured? | Resistance and waveform at the installed length | Idle state is defined and reflections are inside the eye |
| Clock | Is the sync source named and its drift measured? | Oscillator over temperature and path asymmetry | Sync error is inside the cycle budget |
| Determinism | Is the determinism class consistent with the deadline? | Traffic map and worst-case analysis | No unscheduled traffic shares the critical resource |
| Safety | Is the safety profile end to end, including the gateway? | Safety PDU, connection ID, sequence, timeout, PFH | The claim covers every translation |
| Gateway | Are timestamp, sequence, CRC, QoS, and identity preserved? | Gateway mapping table and capture | Each property has a test |
| Diagnostics | Can a failed node be identified without a bus capture? | Address map and diagnostic record | The record names the device and the port |
| Verification | Does the invariant test fail when the mechanism is removed? | `test_chNN` plus a mutation run | The mutation is detected |
| Obsolescence | Is the protocol supported for the plant lifetime? | Vendor roadmap and conformance certificate | A replacement path exists |

The checklist is not a score. A single "no" on deadline, safety, or determinism is a stop; a "no" on obsolescence is a risk to record. The review should end with a decision, an owner, and a date, not with a list of preferences.

### Closing

This appendix is a comparison, not a substitute for the chapters. The numbers in the master matrix are the ones the chapters derive or the standards define; the mechanisms behind them are in the referenced chapters, and the executable form of each invariant is in the test named in the verification map. A design team that uses the matrix without reading the chapter will have the right vocabulary and the wrong proof. A team that reads the chapter, runs the test, and measures the installed network will have both.

The final rule is the one the whole book repeats: the invariant is the test. A protocol is not deterministic because its datasheet says "real time". It is deterministic because the schedule, the queue, the clock, and the fault containment have been arranged so that the worst case is bounded and observed. The matrix can tell a team where to look. Only the measurement can tell it whether the look was enough.
