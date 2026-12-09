# Volume III — CAN Protocols

::: {.partintro title="About Volume III"}
Volume III carries the real-time kernel of Volume II onto the bus and treats it as a stack of contracts, not a wire. Seven chapters establish a bit-time budget every node must satisfy, a controller that moves frames between message RAM and the differential pair, a fault-confinement policy that removes a defective node without stopping the line, an encoding contract for every signal, and three application profiles that give those signals meaning. The volume ends at the product's life cycle: a signed image crossing an ISO-TP link, verified before it runs.
:::

### From a bus to a protocol stack

CAN is the network a factory installs because it is simple, and the network it spends the next decade debugging because simplicity at the physical layer does not imply simplicity in the stack. A two-node bench runs for weeks without error. The same protocol on a 20 m cell with eleven nodes, several application profiles, and a transceiver that drifts when cold is a different engineering problem. Nothing in the protocol changes; everything implicit on the bench becomes a contract someone must write down.

Line 4 of a battery-module plant is the reference network for this volume. Its first failure appeared at shift change on cold mornings: the line controller lost one servo axis for 200–400 ms, the axis dropped its enable, and the cell stopped. Maintenance replaced the drive; the replacement failed identically. Both ran 500 kbit/s, a nominal 87.5 percent sample point, and SJW = 1 tq, clocked from an internal RC oscillator rated at ±1.5 percent. At 17 tq per bit, SJW = 1 permits only 0.3 percent relative error. The node could not resynchronise when the transceiver delay moved cold. Bit errors raised TEC past 127 and then 255; the controller went bus-off, reset, rejoined at once, and failed again. The network reported a timing-budget violation as a connectivity problem.

The second failure was quieter. A torque signal read 1.2 N·m at zero command and 1.2 N·m at full command. The DBC declared Motorola; the generator treated the start bit as Intel, and the hand-written decoder implemented the sawtooth order. The two agreed on every bench frame, whose upper bytes were zero. The plant noticed only when a real load arrived.

The third was a node bricked by an overnight update. The tool segmented the image over ISO-TP, the bootloader wrote each page as it arrived, and the signature check ran after the final page. A power dip at eighty percent left a partial application and no valid signature; the bootloader refused to jump and had no previous slot. The transport worked exactly as specified. The chain of trust did not.

Three failures, one shape: a contract two components each believed they implemented, and a test that never exercised the disagreement. Both vendors "supported CAN"; both tools "used ISO-TP". Support is not a specification. This volume takes each contract in turn, derives it from silicon or protocol text, encodes the invalid case out of existence, and attaches a host test that fails when the contract breaks.

The stack is not a metaphor. A frame crosses six mechanisms before an application reads a value: bit timing, message RAM and filters, arbitration and confinement, signal encoding, profile semantics, and, for firmware, image trust. Each has its own failure mode and evidence, and a missing contract at one layer surfaces as a symptom at another — which is why Line 4's first repair replaced a healthy drive.

::: {.designcard title="The volume invariant"}
A CAN network is correct only when every contract in the stack holds independently: bit timing, frame transfer, fault confinement, signal encoding, application profile, and image trust. A gap at one layer appears as a failure at another, so each layer is tested where it is defined.
:::

### The seven chapters

The seven chapters are ordered by dependency, not protocol fashion. Each answers one question the previous chapter's mechanism makes unavoidable and proves one invariant a host test can fail.

| Ch | Chapter | Question it answers | Invariant it proves |
|:--|:--|:--|:--|
| 11 | CAN Physical Bit Timing | Where in the bit does each node sample, and what margin is left when the cable, the transceiver, and the oscillator have each taken their share? | Bit time is a budget: `SYNC + PROP + PHASE1 + PHASE2` quanta must absorb propagation delay and oscillator tolerance for every node on the bus. |
| 12 | CAN FD, M_CAN Controller | How does the controller move a frame between message RAM and the bus, and how does it switch bit rate at the BRS edge without losing CRC coherence? | The data-phase rate changes at exactly the BRS bit, and the CRC, stuff count, and frame length remain one coherent contract across the switch. |
| 13 | Fault Confinement, Gatekeeper | What keeps one defective node from taking the bus down, and when may it rejoin? | TEC and REC drive a total state machine from error-active to error-passive to bus-off; re-entry is gated by a quiet bus and a bounded back-off. |
| 14 | DBC, Serialization, Codegen | Where exactly does a signal live in the payload, and how is it scaled? | A signal is an encoding contract: start bit, length, byte order, scale, offset, and saturation are identical at every producer and consumer. |
| 15 | SAE J1939 Stack | How do 29-bit identifiers, PGNs, address claim, and transport sessions identify a message larger than one frame? | A PGN is decoded from an identifier with fixed fields, and a transport session is reassembled completely before any PGN dispatch. |
| 16 | CANopen, CiA 301 | How does a device expose its data model through PDOs and SDOs, and what controls the state? | The object dictionary is the single source of truth; PDO and SDO are views, mappings are validated before operational, and NMT is total. |
| 17 | ISO-TP, Secure Bootloader | How does a signed image cross the bus in segments and survive a power loss? | Each stage verifies the next before transferring control, and the previous slot remains valid until the new image is proven. |

The order is a proof chain: timing decides whether a bit can be sampled, the controller whether a frame moves without corrupting message RAM, confinement whether a defective node can be removed, the codec whether the bytes mean the same thing at both ends, the profiles what the bytes may mean, and the bootloader whether the code is trustworthy.

### The reference network

Line 4 is a two-segment machine. The cell segment is CAN FD at 500 kbit/s nominal and 1 Mbit/s in the data phase, 20 m of trunk with 120 Ω termination and drop leads no longer than 0.3 m. The plant segment is classical CAN at 250 kbit/s, 42 m, 120 Ω termination, stubs up to 1 m. The line controller is the only node with a port on both segments; it is gateway, cycle master, and bootloader host. Eleven nodes are distinct; twelve ports are in use.

| Segment | Node | Identifier | Role |
|:--|:--|:--|:--|
| Cell | Line controller | 11-bit `0x01` | Gateway, cycle master, bootloader host |
| Cell | Servo axis A, B, C | `0x11`–`0x13` | CiA 402 position, velocity, torque |
| Cell | I/O block 1, 2 | `0x21`–`0x22` | Clamp, light curtain, stack light |
| Cell | Safety controller | `0x31` | Safe torque off, guard status |
| Plant | Genset ECU | 29-bit J1939, SA `0x03` | EEC1 and EEC2 subset |
| Plant | Hydraulic power unit | `0x41` | CANopen pressure and valve PDOs |
| Plant | HMI | `0x51` | Operator command, recipe select |
| Plant | Diagnostic logger | `0x61` | DBC capture, ISO-TP service bridge |

The cell segment carries the motion: three servo axes exchange a 16-byte command and a 32-byte feedback every 5 ms, the safety controller publishes a 16-byte state at the same rate, two I/O blocks send 8-byte inputs every 10 ms, and a time-sync frame crosses every 100 ms. On the plant segment the genset ECU publishes J1939 status every 100 ms, the hydraulic unit exchanges two 8-byte CANopen PDOs every 20 ms, the HMI sends a command every 50 ms, and the logger heartbeats once per second.

| Segment | Frame | Format | Payload | Period | Count | Purpose |
|:--|:--|:--|:--|:--|:--|:--|
| Cell | Axis command | FD, BRS | 16 B | 5 ms | 3 | Position, velocity, torque limit |
| Cell | Axis feedback | FD, BRS | 32 B | 5 ms | 3 | Position, current, statusword |
| Cell | Safety state | FD | 16 B | 5 ms | 1 | STO, guard, reset request |
| Cell | I/O input | Classic | 8 B | 10 ms | 2 | Clamp, curtain |
| Cell | Time sync | Classic | 8 B | 100 ms | 1 | Cycle phase |
| Plant | Genset status | J1939 | 8 B | 100 ms | 1 | EEC1, EEC2 subset |
| Plant | Hydraulic PDO | Classic | 8 B | 20 ms | 2 | Pressure, valve |
| Plant | HMI command | Classic | 8 B | 50 ms | 1 | Mode, recipe |
| Plant | Diagnostic heartbeat | Classic | 8 B | 1 s | 1 | Logger liveness |

Budgeted rather than measured, the cell mix is thirty-two frames and about 674 payload bytes per 20 ms. At 500 kbit/s arbitration and 1 Mbit/s data it occupies roughly 8.4 ms of every 20 ms, or 42 percent. The plant mix is fourteen frames and 112 bytes per 100 ms, under 7 percent of its 250 kbit/s segment. The asymmetry is deliberate: the cell has the deadline, the plant the distance. Chapter 11's first lab reproduces this arithmetic, including stuffing and inter-frame space.

### Time, arbitration, and confinement

Three mechanisms decide whether those frames can exist: bit timing makes a bit samplable, arbitration makes simultaneous transmitters deterministic, and confinement makes a defective transmitter removable. An error in one makes the others appear to fail.

#### Bit time is a budget

A bit is not a symbol painted on the wire but a window in which every receiver must sample the same value, divided into time quanta. The bit time is the reciprocal of the bit rate, the quantum is the prescaler divided by the clock, and the quanta are split among four segments:

$$
t_{\text{bit}} = \frac{1}{f_{\text{CAN}}} = N_{\text{bit}}\,t_q,
\qquad
t_q = \frac{\text{BRP}}{f_{\text{clk}}},
\qquad
N_{\text{bit}} = N_{\text{SYNC}} + N_{\text{PROP}} + N_{\text{PHASE1}} + N_{\text{PHASE2}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{\text{bit}}\) | nominal bit time | s |
| \(f_{\text{CAN}}\) | CAN bit rate | bit/s |
| \(N_{\text{bit}}\) | number of time quanta in one bit | tq |
| \(t_q\) | time quantum | s |
| \(\text{BRP}\) | baud-rate prescaler, an integer divider | 1 |
| \(f_{\text{clk}}\) | CAN clock frequency | Hz |
| \(N_{\text{SYNC}}\) | synchronisation segment, fixed at one quantum | tq |
| \(N_{\text{PROP}}\) | propagation segment | tq |
| \(N_{\text{PHASE1}}\) | phase buffer segment 1 | tq |
| \(N_{\text{PHASE2}}\) | phase buffer segment 2 | tq |

The sample point is the instant the receiver reads the bus, at the end of phase segment 1. Propagation constrains how early it may be; oscillator tolerance constrains how late it may drift.

$$
s = \frac{N_{\text{SYNC}} + N_{\text{PROP}} + N_{\text{PHASE1}}}{N_{\text{bit}}},
\qquad
N_{\text{PROP}} \ge \left\lceil \frac{2\left(t_{\text{line}} + t_{\text{trx}}\right)}{t_q} \right\rceil.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(s\) | sample point as a fraction of the bit time | 1 |
| \(N_{\text{SYNC}}\) | synchronisation segment | tq |
| \(N_{\text{PROP}}\) | propagation segment | tq |
| \(N_{\text{PHASE1}}\) | phase buffer segment 1 | tq |
| \(N_{\text{bit}}\) | total quanta in the bit | tq |
| \(t_{\text{line}}\) | one-way cable delay | s |
| \(t_{\text{trx}}\) | transceiver loop delay, driver plus receiver | s |
| \(t_q\) | time quantum | s |
| \(\lceil \cdot \rceil\) | ceiling to the next integer | 1 |

Line 4's cell clock is 170 MHz. At 500 kbit/s, BRP = 20 gives \(t_q = 117.6\) ns and \(N_{\text{bit}} = 17\) — one sync, six propagation, six phase 1, four phase 2 — for a \(13/17 = 76.5\) percent sample point that leaves four quanta for phase 2. At 1 Mbit/s, BRP = 10 gives \(t_q = 58.8\) ns with the same shape.

At 20 m and 5 ns/m the round trip is 200 ns; two transceivers add 120 ns, so the propagation budget is 320 ns, or 2.7 tq at 500 kbit/s. Six propagation quanta leave more than 2× margin. At 1 Mbit/s the same 320 ns is 5.4 tq and the margin nearly disappears, which is why the cell trunk stops at 20 m and the plant stays at 250 kbit/s.

Oscillator tolerance is the other half: the synchronisation jump width bounds how far a receiver may move its sample point per resynchronisation, with \(\Delta f \le \text{SJW}/(20 N_{\text{bit}})\). At \(\text{SJW} = 3\) and \(N_{\text{bit}} = 17\) the permitted relative error is 0.88 percent. A ±30 ppm crystal uses a fraction of that; a ±1.5 percent RC oscillator cannot join. The cold-start failure on Line 4 was that inequality, not a broken drive.

#### Arbitration is a wired AND

Two nodes that start a frame in the same bit do not collide; they resolve. The bus is a wired AND: a dominant bit overrides a recessive one, and each transmitter reads the resolved level while it sends. That level is the conjunction of all transmitted bits:

$$
b_{\text{bus}} = b_1 \land b_2 \land \cdots \land b_n,
\qquad b_i \in \{0, 1\}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(b_{\text{bus}}\) | resolved bus level for the bit | 1 |
| \(b_i\) | bit transmitted by node \(i\), 0 dominant and 1 recessive | 1 |
| \(n\) | number of nodes transmitting in the bit | count |
| \(\land\) | logical AND, dominant wins | 1 |

A node that transmits recessive and reads dominant has lost arbitration. It stops transmitting, becomes a receiver for the rest of the frame, and retries at the next intermission. The winner continues without a gap, so arbitration is nondestructive: one frame reaches the bus, not a collision fragment. The identifier is the priority field: a lower numeric identifier has more leading dominant bits and wins.

::: {.insight title="Bus priority is not task priority"}
A high-priority RTOS task can lose arbitration to a lower-priority task's frame with a smaller identifier. The scheduler orders execution; the identifier orders the wire. Assign identifiers from deadline and coupling, not task priority, or the design will meet its task deadlines and miss its bus deadlines.
:::

Stuff bits are inserted after five consecutive identical bits and removed by the receiver; they change a frame's length, never the outcome of arbitration. An error frame is deliberately dominant, so every node sees it at the same bit and every error counter moves.

#### Confinement is a counter machine

A transmitter can fail stuck-dominant and hold the bus forever. CAN contains that with two counters and a state machine: a transmit error adds eight to TEC, a receive error adds one to REC, and a success subtracts one. The state is a total function of the counters, evaluated from the top:

$$
\text{state} =
\begin{cases}
\text{bus-off}, & \text{TEC} > 255, \\
\text{error-passive}, & \text{TEC} > 127 \ \text{or}\ \text{REC} > 127, \\
\text{error-active}, & \text{otherwise}.
\end{cases}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\text{state}\) | confinement state of the node | 1 |
| \(\text{TEC}\) | transmit error counter | count |
| \(\text{REC}\) | receive error counter | count |
| 127 | error-passive threshold | count |
| 255 | bus-off threshold | count |

An error-active node signals an error with a dominant flag. An error-passive node still detects errors but signals with a recessive flag, so it cannot disturb the bus; it may only listen and wait. A bus-off node disconnects entirely and may rejoin only after 128 occurrences of eleven consecutive recessive bits — the controller's proof that the bus is idle and its own transmitter silent.

The controller implements the counter; the product implements the policy. Line 4's gatekeeper waits for a 100 ms quiet window after bus-off, counts 128 occurrences of eleven recessive bits, then backs off 100, 200, 400, and 800 ms between attempts, capped at 2 s. Without that policy, a marginal node resets, rejoins, and fails again in a loop that looks like a network problem and is a timing problem.

```text
error-active -- TEC or REC > 127 / stop dominant error flag --> error-passive
error-passive -- TEC > 255 / disconnect from bus -----------> bus-off
bus-off -- quiet window + 128 x 11 recessive / resume ------> error-active
```

### From DBC to bootloader

The life of a signal is longer than a frame. It begins in a DBC file as a name, start bit, length, byte order, scale, offset, minimum, maximum, and unit, and ends in a bootloader that decides whether the code producing it may run. Every stage between leaves an artifact the next stage can check.

Take the torque request on Line 4. The DBC declares a 16-bit Motorola signal in an 8-byte frame, scale 0.1 N·m per count, offset −1000 N·m, range −1000 to 5500 N·m. A generator turns that into a `constexpr` descriptor and a pack/unpack pair. The host test checks boundaries, both endiannesses, and a pattern whose bits alternate across every byte boundary — the one that separates Intel from Motorola. The same vector file compiles into the receiver's test, so both ends are tested against one artifact.

The frame is the next contract. The driver sets DLC from payload length, sets BRS for FD, writes the descriptor into a Tx mailbox, and lets the controller arbitrate. On receive, the acceptance filter decides whether the frame reaches message RAM: too broad costs CPU, too narrow drops it before software can log it. The interrupt handler moves the frame into a fixed-capacity queue and returns; the task decodes later. The queue is the Chapter 9 ownership contract applied to frames.

The profile is the third contract. The same torque bytes may be a J1939 SPN inside a PGN, a CANopen object at index `0x6071` mapped into a PDO, or an OEM signal defined only by the DBC. The bytes do not change; the identifier and object model give them meaning. J1939 adds a source address, a PGN, and a transport session for messages longer than eight bytes. CANopen adds an object dictionary, a network state machine, and a mapping validated before operational. A stack that decodes before it reassembles, or maps a PDO before validating the object, is guessing.

The final contract is the image. A service tool opens an ISO-TP connection, sends a first frame, honours the flow-control block size and minimum separation time, and waits for each consecutive frame to be acknowledged by sequence number. The bootloader writes nothing until it has the complete image, or writes the inactive bank and verifies before switching. The header carries length, version, hash, and signature; the signature covers header and payload together. Only then does the bootloader transfer control, and the previous slot stays valid until the new image proves itself — which makes a power loss at eighty percent recoverable rather than fatal.

| Stage | Artifact | Contract | Failure it prevents |
|:--|:--|:--|:--|
| Signal definition | DBC | Start bit, length, byte order, scale, offset | A value that means different things at two nodes |
| Codec | Generated header and vectors | Round trip against golden vectors | Drift between generator and hand-written decoder |
| Frame | CAN or CAN FD frame | DLC, payload length, BRS | Truncated or misinterpreted payload |
| Timing | NBTP and DBTP | Sample point, SJW, propagation | Cold-start bit errors and bus-off |
| Session | TP or ISO-TP | Sequence number, block size, STmin | Lost or duplicated segment |
| Image | Signed header | Hash, signature, version, length | Unsigned, truncated, or rolled-back firmware |

### How to read this volume

Read Chapters 11 through 13 first: timing, controller, and confinement. Chapter 14 is the data contract the rest of the volume consumes. Chapters 15 and 16 may be read in either order once Chapter 14 is understood. Chapter 17 assumes the controller and confinement policy, borrows Chapter 15's segmentation vocabulary and Chapter 16's object discipline, then replaces both with ISO-TP and a signature.

```text
  11  bit timing
   |
   v
  12  FDCAN controller ---------------+
   |                                  |
   v                                  v
  13  fault confinement ----------> 17  ISO-TP bootloader
   |                                  ^
   v                                  |
  14  DBC codec --> 15  J1939 --------+
        |
        +----------> 16  CANopen -----+
```

Every chapter follows the Volume I and II rhythm: named problem, design card, theory, derivation with variable table, cue-to-mechanism table, diagram, compiled C++20, three labs, pitfalls, summary, exactly five exercises, and connections. **Lab 1 — Guided** reproduces a trace and asks for observed values. **Lab 2 — Independent** removes one scaffold, changes one assumption, and requires a new test that fails when the invariant breaks. **Lab 3 — Challenge** adds a fault at the least convenient point, with a budget and evidence.

::: {.checkpoint title="Before you start"}
You need a Cortex-M4F board with an FDCAN controller (STM32G474RE is the reference), an FD-capable transceiver, two 120 Ω terminators, a DWT-capable probe, and an analyser that triggers on identifiers and decodes both classical and FD frames. A second board is strongly recommended for the transport and bootloader labs. Host tests need only `g++` and `make`; the bus labs need the analyser.
:::

### Verification

Every chapter's core invariant is a host test in `code/tests/`. It includes the chapter header and `test_support.hpp`, uses `CHECK(...)`, and returns `embedded::test::finish("test_chNN")`. It must fail when the invariant is broken, not walk the happy path; a test that passes with the mechanism removed is a manuscript defect.

| Chapter | Host test proves | Target measurement |
|:--|:--|:--|
| 11 | The timing search returns a valid prescaler, segment split, and SJW, and rejects a sample point outside the permitted window | Scope: sample point and propagation margin at the far node |
| 12 | Message RAM offsets, filter acceptance, and DLC mapping match the reference map | Analyser: BRS edge and CRC across the rate switch |
| 13 | TEC and REC transitions, bus-off entry, and gatekeeper back-off are total and bounded | Fault injection: dominant bits held for a bounded interval |
| 14 | Pack and unpack round-trip both endiannesses against golden vectors | Cross-check: DBC tool versus generated codec on the same frame |
| 15 | PGN decomposition and transport reassembly reject a missing or duplicated sequence | Bus trace: BAM and RTS-CTS sessions |
| 16 | Object lookup, PDO mapping validation, and NMT transitions are complete | Conformance tool: SDO and PDO exchange against the node |
| 17 | ISO-TP reassembly, header verification, and rollback state are correct | Power cut: image bank remains bootable |

The commands below are normative. A chapter is not finished until both pass.

```bash
g++ -std=c++20 -Wall -Wextra -Werror -pedantic -Wconversion \
    -Wsign-conversion -Wshadow -Wundef -fno-exceptions -fno-rtti \
    -Icode/include -Icode/tests code/tests/test_ch11.cpp -o /tmp/test_ch11
/tmp/test_ch11

make verify-code
make check-links
```

Substitute the chapter number for `ch11`. The first command compiles one test with the full warning set; the second runs it. `make verify-code` configures `code/` with CMake, compiles every host test, and runs CTest. `make check-links` scans relative links. The flags are contract: `-Wconversion` catches the narrowing that turns a 16-bit DLC into a wrapped length, and `-Werror` makes that a build failure.

::: {.note title="The host is not the bus"}
A host test proves the packing arithmetic, the state machine, and the reassembly logic. It cannot prove a sample point, a propagation margin, or a bus-off recovery time on the target; those are measured with a scope, an analyser, and DWT `CYCCNT`. The host test is evidence for the logic; the measurement for the budget.
:::

Every production listing is copied from a compiled header or test. Code fences match the file in `code/include` or `code/tests`; the build does not paraphrase. No unfinished marker, omitted body, or invented API survives a chapter.

### Connections

Volume III stands on Chapters 1 through 10. Chapter 1's linker map is the memory the bootloader partitions into banks, and its vector table is what a secure image must not replace. Chapter 3's exception model is the CAN receive and error interrupt path, including the priority grouping that decides whether a frame is lost to a higher-priority handler. Chapter 4's DMA ownership rules model the M_CAN message RAM and the zero-copy frame queue. Chapter 5's timer is the clock every bit time is divided from, and Chapter 6's watchdog and fault log are the gatekeeper's last line of defence.

Volume II supplies the concurrency. Chapter 7's context switch is the boundary between the CAN interrupt and the decoding task. Chapter 8's response-time analysis gives each task a deadline; the bus adds a second priority order, and the two must be designed together. Chapter 9's zero-copy pool is the frame buffer contract, and its ownership rule makes ISO-TP reassembly safe without a heap. Chapter 10's safety supervisor and MISRA discipline supply the vocabulary for confinement and for the evidence that a defective node is contained, not merely logged.

Appendix A holds the Cortex-M registers the HAL uses, Appendix B the STM32 FDCAN message RAM and bit-timing map, and Appendix C the worked solutions. Chapter 17 returns to Chapter 1: the bootloader is the reset path again, with linker symbols, vector table, and dual-bank header in one chain of trust.