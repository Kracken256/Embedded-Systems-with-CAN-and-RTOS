# Volume IV — Board-Level Serial Protocols

::: {.partintro title="About Volume IV"}
Volume IV turns the machine of Volume I and the kernel of Volume II onto the board-level serial links that connect a controller to its memory, its sensors, and its actuators. It treats "serial" not as one protocol but as a family of physical-layer contracts: start/stop framing over an asynchronous pair, a clocked push-pull bus, an open-drain two-wire bus, and a single-wire time-slot link. Five chapters establish a baud-rate and turnaround budget for UART and RS-485, a silent-interval and CRC boundary for Modbus, setup/hold and descriptor-ring budgets for SPI and QSPI, a pull-up and arbitration window for I2C/SMBus/I3C, and a time-slot and ROM-search contract for 1-Wire, LIN, and SENT. The volume is deliberately narrow: one 115.2 kbit/s RS-485 cell, one gateway, six Modbus slaves, one QSPI flash, one I2C sensor bus, and one LIN actuator. Every claim is paired with a host test and a measurement, and every number carries its clock, cable, and node count.
:::

### From a wire to a family of contracts

An engineer who asks for "a serial port" usually means a UART, and a UART is only the first member of a family. The board-level links in an industrial controller share a physical problem — one transmitter, one receiver, one slice of time — and solve it in four different ways. The asynchronous pair carries no clock; the receiver recovers timing from a start bit and trusts its own oscillator for the rest of the frame. The clocked bus carries the clock on a separate wire; the receiver samples on an edge the master chose. The open-drain bus lets either side pull a line low and lets a resistor pull it high; the high level is a charge, not a drive. The single-wire link puts power and data on the same conductor and divides time into slots that the master owns.

These are not variations of one protocol. They are different contracts about the same wire, and each contract fails in its own way. A UART with a two percent baud error reads the last data bit at the wrong instant and returns a different byte. An SPI link with a negative hold margin returns the previous bit. An I2C link with too weak a pull-up never reaches the high threshold before the clock edge. A 1-Wire link with a slow release cannot distinguish a zero from a one. An engineer who treats all four as "serial" will debug the same class of fault four times under four different names.

The thesis of this volume is that a serial link is a physical-layer contract before it is a protocol. The contract states the medium, the transmitter, the receiver, the clock source, the framing, and the failure mode. The protocol above it — Modbus, SMBus, a LIN schedule, or a flash command — is a payload convention that assumes the contract holds. When the contract is broken, the protocol does not report a physical error; it reports a bad CRC, a missing response, or a byte that changed value. The diagnostic path therefore runs downward, from the protocol symptom to the electrical cause.

A second thesis follows from the first: the contract belongs to the link, not to the product. The same firmware can run a UART at 9600 bit/s on a 1,200 m cable and at 921.6 kbit/s on a 0.3 m backplane, and a configuration that is correct in one setting is wrong in the other. A serial driver is therefore not a library of register writes; it is a solver that takes a clock, a baud rate, a cable, and a set of node tolerances, and returns a configuration that satisfies the contract — or an error that names the constraint that failed. That solver is the subject of the five chapters.

::: {.designcard title="The volume invariant"}
A board-level serial link is correct only when five contracts hold independently: the baud and turnaround budget, the frame-boundary rule, the clock-edge margin, the pull-up window, and the time-slot window. A gap in one appears as a protocol error in another, so each is tested where it is defined rather than inferred from a working bench.
:::

### The synchronous/asynchronous split

Serial communication divides first by where the receiver's timing comes from. In an asynchronous link, the transmitter and receiver share no clock wire. The line idles high, a start bit pulls it low, the data bits follow least significant bit first, an optional parity bit covers them, and a stop bit returns the line to idle. The receiver oversamples the line, detects the falling edge of the start bit, and samples the data bits near their centres — at sixteen times oversampling, samples eight, nine, and ten are voted. The start bit re-aligns the receiver at every frame, but within a frame the receiver free-runs on its own clock. The baud rate must therefore be accurate enough that the last sample is still inside the last bit, not merely close to it on average.

The error budget is a fraction of a bit, not a fraction of a second. Each bit of the frame the sampling instant slips by the relative baud error, so over a ten-bit frame the slip is ten times that error, and the limit is half a bit at the last sample. The arithmetic gives a theoretical tolerance near five percent; the practical budget is closer to two percent, because start-bit detection, stop-bit checking, and the receiver's own oscillator each consume margin. A crystal at thirty parts per million is comfortable. An internal RC oscillator rated at plus or minus two percent is not, and that single fact explains a large share of field failures in low-cost UART links.

Synchronous serial replaces the accumulated budget with a single edge. SPI has a master-generated clock, a chip select per slave, and two data wires that are push-pull in both directions. The master shifts data out on one edge and the slave samples it on another; CPOL sets the idle level of the clock, and CPHA selects the first or the second edge as the sampling edge. The receiver's budget is setup and hold around that edge, a fraction of the clock period rather than a fraction of the frame. At 40 MHz the period is 25 ns, and a board trace that adds 3 ns of delay can consume the entire hold margin. The clock is push-pull, so rise time is short; the limit is propagation, loading, and the round trip through the slave.

Open-drain serial is synchronous in clock but asynchronous in voltage. I2C and SMBus share two wires, SCL and SDA, and both are open-drain: a low level is driven by a transistor, a high level is released and produced by a pull-up resistor. The clock can be stretched by a slave that is not ready, and arbitration is a wired AND in which a master that sends high and reads low has lost. The budget is the rise time within the clock low period, and the pull-up must also be strong enough to sink the specified current at the low-level threshold. A bus that passes at 100 kHz with a 4.7 kΩ pull-up can fail at 400 kHz with the same resistor and the same wire, because the period shrank while the charge time did not.

Single-wire serial is asynchronous in wiring and synchronous in schedule. 1-Wire and LIN put data and, in the 1-Wire case, power on one conductor; the master defines the time slots and the slave responds inside a window. 1-Wire begins with a reset pulse and a presence pulse, then uses slots for read and write bits and a binary-tree search to enumerate ROM identifiers. LIN begins with a break of at least thirteen bit times, a sync byte of `0x55`, and a protected identifier, then follows a master schedule of frames. SENT is unidirectional and nibble-coded, with a tick time that sets the width of each pulse. In all three, the budget is the slot width against the slave's response window, the wire's RC release, and the two nodes' clock drift.

| Family | Framing | Clock source | Wires | Duplex | Typical rate |
|:--|:--|:--|:--|:--|:--|
| Asynchronous UART | start bit, data, parity, stop bit | none; receiver oversampling | 2 data plus ground | full | 9.6–921.6 kbit/s |
| Clocked SPI | chip select plus clock, no address | master, push-pull | 4 (SCK, MOSI, MISO, CS) | full | 1–80 Mbit/s |
| Open-drain I2C | start, address, ACK, stop | master, wired AND, stretchable | 2 (SCL, SDA) | half | 100 kbit/s–3.4 Mbit/s |
| Single-wire 1-Wire | reset, presence, slots | master, RC edge | 1 data and power plus ground | half | 15.4–125 kbit/s |
| Single-wire LIN | break, sync, PID, schedule | master schedule | 1 plus ground | half | 1–20 kbit/s |

### Physical transceiver signalling

The protocol does not choose the transceiver; the medium does. A UART peripheral produces a single-ended logic signal referenced to ground. On a board, that signal is adequate: a 3.3 V TTL link runs at 1 Mbit/s over a metre of cable and at 3 Mbit/s over short traces. Across a cabinet, the same signal meets ground offset, common-mode noise from motor drives, and cable capacitance. The link that worked on the bench then returns framing errors at random, and the fault is not the baud rate but the reference. TTL serial is a board-level medium, not a field medium, and a design that extends it past the cabinet boundary is borrowing margin it does not have.

RS-232 keeps the single-ended topology but raises the voltage. A compliant driver swings across plus or minus three to fifteen volts, so the receiver's threshold sits near zero and the noise margin is doubled by the negative swing. The cost is a charge pump and a cable that carries a voltage that no modern microcontroller pin can survive. RS-232 is point-to-point, reaches about 15 m at 19.2 kbit/s, and reaches 115.2 kbit/s only over a shorter cable. It is a legacy console link, not a fieldbus, and it appears in this volume only as the historical contrast to the differential pair.

RS-485 is the field medium of the volume. Two wires carry a differential signal, A and B, with a common-mode range of minus seven to plus twelve volts, multi-drop topology, and up to thirty-two unit loads on one segment. The pair is terminated with 120 Ω at both physical ends, and a bias network holds the idle differential above the 200 mV threshold when no driver is active. A half-duplex segment uses one pair: the driver is enabled by DE, the receiver by RE, and the two directions share the same wires. The driver must be enabled before the first start bit and released after the last stop bit; the receiver must be enabled before the response and disabled before the next request. If DE and RE are not complementary, the transceiver hears its own echo, and if the next node drives while the previous driver is still enabled, the first bits of the response are a collision. The medium reaches 10 Mbit/s at 12 m and 115.2 kbit/s at 1,200 m; the same pair cannot do both at once.

SPI is push-pull and single-ended, with a dedicated chip select per slave. The master drives the clock and MOSI, the selected slave drives MISO, and every other slave tri-states its output. On a short board trace, no termination is needed; on a long or loaded trace, a series resistor at the source dampens the edge and preserves the setup and hold window. The medium is fast because both directions are driven, and it is fragile for the same reason: a slave that drives MISO while not selected, or a master that changes the clock before the slave has released the line, produces a bus contention that looks like a data error.

I2C is open-drain on both wires. A low level is a driven transistor, a high level is a resistor charging the bus capacitance, and the rise time follows the RC product of the pull-up and the capacitance. The standard limits the bus to 400 pF in the common modes and sets a maximum rise time that shrinks as the clock rises: 1,000 ns at 100 kHz, 300 ns at 400 kHz, and 120 ns at 1 Mbit/s. The pull-up must be small enough that the rise time fits and large enough that the driver's low-level sink current stays within the device rating. That window, not the nominal resistor value, is the contract. Clock stretching and multi-master arbitration add a second layer: every master must see the same high and low thresholds, and a master that loses arbitration must release both lines without disturbing the winner.

1-Wire uses one open-drain wire for data and, in parasitic mode, for power. The slave charges a local capacitor while the line is idle high and draws from it when the line is pulled low; a temperature conversion may need a strong pull-up because the conversion current exceeds what the idle high can supply. The master's pull-down must be strong enough to reach the low threshold, and its release must be fast enough for the slave's sample window. LIN uses a single 12 V wire with a master pull-up of 1 kΩ and slave pull-ups of 30 kΩ; a dominant bit pulls the line low and a recessive bit releases it. The medium is slow and robust, and its contract is a schedule rather than a clock.

| Medium | Topology | Duplex | Max bit rate | Clock source | Determinism class |
|:--|:--|:--|:--|:--|:--|
| UART TTL | point-to-point, single-ended | full | 1 Mbit/s at 1 m; 3 Mbit/s on traces | none; receiver oversampling | A — oscillator-bounded |
| RS-232 | point-to-point, single-ended bipolar | full | 115.2 kbit/s over a short cable | none | A — oscillator-bounded |
| RS-485 | multi-drop, differential | half with one pair; full with two | 10 Mbit/s at 12 m; 115.2 kbit/s at 1,200 m | none | A — oscillator-bounded plus DE/RE turnaround |
| SPI | master and slaves, push-pull | full | 80 Mbit/s on a board | master | B — edge-bounded |
| I2C | multi-master, open-drain | half | 400 kbit/s fast mode; 3.4 Mbit/s high speed | master, stretchable | C — RC-bounded |
| 1-Wire | multi-drop, single wire | half | 15.4 kbit/s standard; 125 kbit/s overdrive | master | D — schedule-bounded |
| LIN | master and slaves, single wire | half | 20 kbit/s | master schedule | D — schedule-bounded |

The determinism classes are a reading aid, not a ranking. Class A accumulates error over the frame, so its budget is a fraction of a bit and its enemy is oscillator drift. Class B spends its budget at one edge, so its enemy is propagation and loading. Class C spends its budget on charge, so its enemy is capacitance and pull-up tolerance. Class D spends its budget on a slot, so its enemy is the difference between the master's time base and the slave's response window. A single board can host all four classes, and the reference network in this volume does exactly that.

### Five chapters, five contracts

The five chapters are ordered by dependency, not by protocol fashion. Each answers a question the previous chapter's mechanism makes unavoidable, and each proves one invariant with a host test. The order is a proof chain: a baud rate must be solvable before a protocol can use silence as a delimiter; a frame boundary must be stable before a CRC can mean anything; a clock edge must be margin-positive before a descriptor ring can move bytes; a pull-up must fit its window before arbitration can be trusted; a time slot must be wide enough before a ROM search can enumerate a wire.

| Ch | Chapter | Question it answers | Invariant it proves |
|:--|:--|:--|:--|
| 18 | UART, RS-485 Framing | Where in the bit does the receiver sample, and when may the driver release the pair? | A baud rate is valid only when the prescaler and oversampling ratio place every sample point inside the same bit for the whole frame, including the drift of both oscillators; a half-duplex turnaround is valid only when DE and RE never overlap. |
| 19 | Modbus RTU, ASCII, TCP | Where does a frame end when the wire carries no length field? | A Modbus RTU frame is valid only when the silent-interval timer and the CRC-16/IBM check agree on the boundary and the payload; ASCII and TCP preserve the same PDU under a different envelope. |
| 20 | SPI, QSPI, DMA | Which clock edge samples the bit, and how does a descriptor ring keep the flash fed? | A transfer is valid only when setup and hold margins are positive at every slave for the chosen CPOL/CPHA mode and clock; a DMA ring is valid only when the producer and consumer indices never cross. |
| 21 | I2C, SMBus, I3C | How high can the bus go before the pull-up cannot charge the capacitance in time? | The bus is valid only when the pull-up lies inside the Rmin/Rmax window for the bus capacitance, and every master observes the same arbitration and timeout rules. |
| 22 | 1-Wire, LIN, SENT | How does one wire carry power, a clock, and a response? | A slot is valid only when the slave's response window and the master's sample point lie inside the same slot after the wire RC delay and both node clocks have drifted; a ROM search enumerates every device without collision. |

Chapter 18 builds the asynchronous budget. A UART frame is a start bit, eight data bits, a parity bit, and a stop bit; the receiver samples at sixteen times the baud rate and votes on three adjacent samples. The divider that produces the baud rate from the peripheral clock is rarely an integer, so the chapter solves for the prescaler and the oversampling ratio together, then checks the accumulated error at the last stop bit. The second half of the chapter is the RS-485 turnaround: DE and RE are not software flags but timed edges, and the gap between the last stop bit and the next driver enable must absorb the transceiver's enable time, the cable's propagation delay, and a firmware guard. The invariant fails when a solver picks a divider that is exact at the start bit and late at the stop bit, or when a driver releases the pair before the stop bit has cleared the far end.

Chapter 19 turns silence into a delimiter. Modbus RTU has no length field and no start-of-frame marker; a frame ends when the line has been idle for 3.5 character times, and characters within a frame are separated by at most 1.5 character times. The state machine measures from the last byte, not from the first, and it must not reset the timer on a byte that belongs to the next frame. At 115.2 kbit/s a character is about 95 µs, so 3.5 characters are about 334 µs; at 9600 bit/s the same interval is about 4 ms. The CRC-16/IBM check is computed over the address, function, and data fields with the reflected polynomial `0xA001` and an initial value of `0xFFFF`. ASCII framing replaces the silence with a colon and a CRLF and the CRC with an LRC; TCP replaces the silence with a seven-byte MBAP header whose length field makes the boundary explicit. The invariant is the same in all three: the boundary and the check must agree, or the receiver will hand a valid-looking fragment to the application.

Chapter 20 makes the clock edge a contract. SPI has four modes, selected by CPOL and CPHA, and the mode determines which edge samples the first bit.

| Mode | CPOL | CPHA | Idle clock | Sampling edge |
|:--|:--|:--|:--|:--|
| 0 | 0 | 0 | low | rising |
| 1 | 0 | 1 | low | falling |
| 2 | 1 | 0 | high | falling |
| 3 | 1 | 1 | high | rising |

The chapter derives setup and hold from the clock period, the master's output delay, the board trace, and the slave's requirements, then derates until both margins are positive at every slave. QSPI adds four data lines and a memory-mapped execute-in-place window; the flash needs dummy cycles after the address before it drives data, and the controller must count them. The DMA ring is the bookkeeping contract: a fixed-capacity array of descriptors, a producer index written by the CPU, a consumer index written by the DMA engine, and a rule that a descriptor is free only after the consumer has retired it. The ring capacity is a power of two so the index arithmetic wraps without a division. The invariant fails when a mode is changed after the first byte has been clocked, or when the producer wraps onto a descriptor the consumer has not yet read.

Chapter 21 sizes the pull-up window. The minimum resistance is set by the sink current at the low-level threshold, and the maximum by the rise time against the bus capacitance. At 3.3 V with a 0.4 V low threshold and a 3 mA sink, the minimum is about 967 Ω; at 400 kHz with 160 pF and a 300 ns rise-time limit, the maximum is about 2.2 kΩ. A 1.5 kΩ pull-up sits inside that window, and the same resistor at 400 pF sits outside it. The chapter also derives arbitration: both masters drive the bus, a dominant zero overrides a recessive one, and a master that reads back a zero while sending a one has lost and must release SDA. SMBus adds a timeout in the 25–35 ms range so a stuck slave cannot hold the bus forever. I3C keeps open-drain only for arbitration and moves data to push-pull, which changes the rise-time budget and the electrical contract.

Chapter 22 divides the single wire into slots. A 1-Wire reset pulse holds the line low for at least 480 µs, then releases it; a present device pulls it low again after 15–60 µs. Read and write slots follow, and the master samples a read slot near the end of its window. The ROM search walks a binary tree of identifier bits: at each discrepancy the master chooses a branch, records the other, and returns to it after the first branch is exhausted, so every device is enumerated once. LIN replaces the reset with a break of at least thirteen bit times, then a sync byte and a protected identifier; the master's schedule places each frame in a slot, and the slave answers inside its own window. SENT encodes a nibble as a pulse whose width is a multiple of the tick time, with a pause between nibbles. The invariant fails when the break is counted in bit times without the transceiver's propagation delay, or when the sample point is placed at the slot boundary rather than inside it.

### The reference network

The reference network for the volume is one cabinet cell: a gateway, a multi-drop RS-485 segment, a QSPI flash, an I2C sensor bus, and a LIN actuator. The gateway is an STM32G474RE running at 170 MHz. Its UART peripheral is clocked from a 14.7456 MHz serial clock, which divides exactly by eight at sixteen-times oversampling to 115.2 kbit/s; the same clock domain divides by forty-eight to 19.2 kbit/s for LIN. The QSPI kernel runs at 80 MHz and divides by two to a 40 MHz flash clock. The I2C kernel runs at 16 MHz. These frequencies are not decorative: every divider in the five chapters is derived from one of them, and a change to any one changes the arithmetic of the chapter that consumes it.

The RS-485 segment is 24 m of shielded twisted pair at 115.2 kbit/s. It carries one gateway and six Modbus RTU slaves, addressed 1 through 6, for seven nodes on the segment. Both physical ends are terminated with 120 Ω, and the gateway provides a 390 Ω pull-up and a 390 Ω pull-down as a failsafe bias, which holds the idle differential at about 236 mV. The transceiver's driver enable takes 150 ns and its receiver enable takes 150 ns; the firmware adds a 3 µs guard between the end of its own transmission and the start of the next driver. The cable delay is about 5 ns per metre, so 24 m adds 120 ns one way. The turnaround budget is therefore 150 ns plus 120 ns plus 3 µs, well inside the 3.5-character silence that Modbus uses at this rate.

The gateway polls the six slaves in a 100 ms cycle. A request of eight bytes and a response of sixteen bytes is twenty-four bytes, or 264 bits at eleven bits per character, which occupies 2.29 ms at 115.2 kbit/s. Six such transactions occupy 13.7 ms, and the six turnarounds add about 20 µs. The remaining 86 ms of the cycle is margin for retries, diagnostics, and the occasional slave that is late. The QSPI flash holds the gateway's firmware image and a 64 KiB data log; a full log read at 40 MHz takes 13.1 ms, and the DMA ring has eight descriptors of 8 KiB each, so the CPU prepares the next descriptor while the engine drains the current one. The I2C bus runs at 400 kHz with three sensors and a total capacitance of 160 pF; a 1.5 kΩ pull-up gives a rise time of about 203 ns, inside the 300 ns limit, and a sixteen-byte read takes about 0.45 ms. The LIN actuator runs at 19.2 kbit/s on a 10 ms schedule; an eight-byte frame is eighty bits, or 4.17 ms, and the break, sync, and protected identifier add about 1.5 ms, so the frame fits with margin.

| Link | Setting | Nodes | Clock | Termination |
|:--|:--|:--|:--|:--|
| RS-485 cell | 115.2 kbit/s, 24 m | gateway plus six slaves | 14.7456 MHz divided by 8 | 120 Ω at both ends; 390 Ω bias at gateway |
| QSPI flash | 40 MHz, 64 KiB transfer | gateway plus flash | 80 MHz divided by 2 | 33 Ω series at source |
| I2C sensor bus | 400 kHz, 160 pF | gateway plus three sensors | 16 MHz kernel | 1.5 kΩ pull-up |
| LIN actuator | 19.2 kbit/s, 10 ms schedule | gateway plus actuator | 14.7456 MHz divided by 48 | 1 kΩ master pull-up |

::: {.budget title="The cell budget"}
The cell is budgeted rather than measured: 13.7 ms of Modbus traffic in a 100 ms poll cycle, 13.1 ms for a 64 KiB QSPI read, 0.45 ms for a sixteen-byte I2C read, and 5.7 ms for a LIN frame in a 10 ms schedule. Each number is wire time at the stated clock, not an average, and each leaves a stated margin for retries and diagnostics.
:::

The first failure in this cell appeared at shift change, when the cabinet was cold. The gateway forwarded a Modbus response to the master before the 3.5-character interval had expired; the master concatenated the response with the next request, the CRC failed, and the master retried the whole transaction. The retry pushed the poll cycle past its deadline, and a downstream interlock saw a stale register. The cause was not the CRC and not the baud rate: the firmware reset the silence timer on the last byte it had queued rather than the last byte it had transmitted, so the timer started early by the length of the driver's FIFO. The fix was to start the timer from the transmit-complete interrupt, which is the moment the last stop bit leaves the shift register. The second failure was quieter: a fourth sensor added 40 pF to the I2C bus, the rise time crossed 300 ns, and the bus began to return NACKs only on the coldest mornings. The pull-up was inside the window for the old capacitance and outside it for the new one. Both failures are contract failures, and both are testable before the cabinet is cold.

### How to read this volume

Read Chapter 18 first. It establishes the vocabulary the rest of the volume uses: prescaler, oversampling ratio, sample point, accumulated drift, driver enable, receiver enable, and the difference between a bit time and a character time. Chapter 19 applies that vocabulary to a protocol that uses silence as its only delimiter; a reader who skips Chapter 18 will treat the silent interval as a constant and miss that it is a function of the baud rate. Chapters 20, 21, and 22 branch from Chapter 18 and may be read in any order after it. Chapter 20 borrows the DMA ownership rules of Chapter 4 and the clock arithmetic of Chapter 18. Chapter 21 borrows the critical-section discipline of Chapter 3 and the electrical vocabulary of Chapter 18. Chapter 22 borrows the timer model of Chapter 5 and the slot vocabulary of Chapter 18.

```text
  18  UART / RS-485
   |   baud rate, DE/RE turnaround
   +--> 19  Modbus RTU / ASCII / TCP
   |        silent interval, CRC-16/IBM
   +--> 20  SPI / QSPI / DMA
   |        CPOL/CPHA, setup and hold, descriptor ring
   +--> 21  I2C / SMBus / I3C
   |        pull-up window, arbitration, timeout
   +--> 22  1-Wire / LIN / SENT
            time slots, ROM search
```

Every chapter follows the Volume I rhythm: a named problem, a design card that states the invariant, the theory that makes the invariant plausible, a derivation with a variable and unit table, a cue-to-mechanism table, a diagram, compiled C++20, three labs, pitfalls, a summary, exactly five exercises, and connections. The three labs are the same ladder as the earlier volumes. **Lab 1 — Guided** reproduces a trace or a measurement and asks for observed values. **Lab 2 — Independent** removes one scaffold, changes one assumption, and requires a new test that fails when the invariant breaks. **Lab 3 — Challenge** adds a fault at the least convenient point, a different clock, or a second node, with a budget and evidence. An unmeasured challenge is a story, not an exercise.

Every timing claim in this volume names three things: the clock, the cable, and the measurement method. A baud rate without its peripheral clock is not a configuration. A turnaround without its cable length is not a budget. A rise time without its capacitance and pull-up is not a number. The host tests prove the arithmetic and the state machines; the scope and the protocol analyzer prove the analog margins. The reader needs both kinds of evidence, and neither substitutes for the other.

::: {.checkpoint title="Before you start"}
You need an STM32G474RE board, an RS-485 transceiver with DE and RE brought out, two 120 Ω terminators, a QSPI flash, an I2C sensor bus with two or three devices, and a LIN actuator or a second LIN node. For the labs you need a scope with at least 100 MHz of bandwidth, a protocol analyzer that decodes UART and I2C, and a DWT-capable probe. The host tests need only `g++` and `make`. The board proves the contract; the host test proves the logic.
:::

### Verification

Every chapter's core invariant is a host test in `code/tests/`. The tests are named `test_ch18` through `test_ch22`. Each includes the chapter header and `test_support.hpp`, uses the `CHECK` macro, and returns `embedded::test::finish("test_chNN")`. The test must fail when the invariant is broken, not merely execute the happy path. A test that passes with the mechanism removed is a manuscript defect, because it proves only that the code ran.

| Chapter | Host test | What it proves | Target measurement |
|:--|:--|:--|:--|
| 18 | `test_ch18` | The baud-rate solver returns a prescaler and sample point inside the drift window, and rejects a divider that is late at the stop bit; the DE/RE schedule never overlaps. | Scope: first and last bit at the far node, driver enable to line active |
| 19 | `test_ch19` | The silent-interval state machine measures from the last byte, and the CRC-16/IBM check rejects a frame with one altered bit. | Analyzer: frame boundary after 3.5 characters, CRC field |
| 20 | `test_ch20` | Setup and hold are positive for every CPOL/CPHA mode at the stated clock, and the DMA ring never overwrites an unread descriptor. | Scope: clock edge to data hold, MISO release |
| 21 | `test_ch21` | The pull-up solver returns a resistance inside Rmin/Rmax, and arbitration yields exactly one winner when two masters start together. | Scope: rise time at 400 kHz, SDA arbitration |
| 22 | `test_ch22` | The slot solver places the sample point inside the response window, and the ROM search enumerates every identifier once. | Scope: reset/presence, LIN break, slot boundary |

The commands below are normative. A chapter is not finished until both pass with the full warning set.

```bash
g++ -std=c++20 -Wall -Wextra -Werror -pedantic -Wconversion \
    -Wsign-conversion -Wshadow -Wundef -fno-exceptions -fno-rtti \
    -Icode/include -Icode/tests code/tests/test_ch18.cpp -o /tmp/test_ch18
/tmp/test_ch18

make verify-code
make check-links
```

Substitute the chapter number for `ch18`. The first command compiles one test with the full warning set; the second runs it. `make verify-code` configures `code/` with CMake, compiles every host test, and runs CTest. `make check-links` scans the Markdown for unresolved relative links. The flags are contract: `-Wconversion` catches the narrowing that turns a 32-bit divider into a wrapped 16-bit register value, and `-Werror` makes that a build failure rather than a log line.

::: {.note title="The host is not the wire"}
A host test proves the baud arithmetic, the frame-boundary state machine, the setup/hold inequality, the pull-up window, and the ROM-search recursion. It cannot prove a sample point on a cold cabinet, a rise time with a fourth sensor attached, or a driver enable that arrives 200 ns late. Those are measured with a scope and an analyzer, and the measurement is the evidence for the budget.
:::

### Connections

Volume IV stands on Volumes I through III, Chapters 1 through 17. Chapter 1's linker map and vector table are the entry points for every serial interrupt in this volume; the UART, SPI, and I2C handlers are placed by the same table that places the reset handler. Chapter 2's C++20 subset is the implementation style: no exceptions, no RTTI, no heap in the receive path, and explicit conversions at every register boundary. Chapter 3's exception model is the receive interrupt itself, including the priority grouping that decides whether a UART overrun loses a byte to a higher-priority handler. Chapter 4's DMA ownership rules are the model for the QSPI descriptor ring, where ownership moves from the CPU to the engine and back without a copy. Chapter 5's timer model is the time base for the baud-rate solver and the LIN schedule, and Chapter 6's watchdog and fault log are the recovery policy for a bus that is stuck low.

Volume II supplies the concurrency. Chapter 7's context switch is the boundary between the interrupt that receives a byte and the task that parses a frame; the receive queue is the mechanism that makes the boundary safe. Chapter 8's response-time analysis gives the deadline for the silent-interval timer and the polling cycle, and it is the reason the reference network states a 100 ms cycle rather than an average. Chapter 9's zero-copy pool is the frame buffer contract: a Modbus frame, a QSPI descriptor, and an I2C transaction all borrow a fixed-capacity buffer and return it, and none of them allocates in the interrupt. Chapter 10's safety supervisor and MISRA discipline supply the vocabulary for the timeout policy and the evidence that a stuck bus is contained rather than merely logged.

Volume III is the nearest neighbour. Chapter 11's bit timing is the same sampling problem on a differential pair; the difference is that CAN arbitrates while RS-485 turns the driver around. Chapter 12's controller moves frames between message RAM and the bus, which is the same producer/consumer problem as the QSPI ring. Chapter 13's fault confinement is the policy behind the Modbus retry and the RS-485 driver release. Chapter 14's codec is the field contract that sits above the link, and Chapters 15 through 17 are the application profiles that assume a reliable frame. A reader who understands CAN's bit timing will recognize the UART's accumulated drift as the same inequality with a different clock source.

Volumes V through VII carry the same links forward, Chapters 23 through 37. Volume V covers the industrial fieldbuses: Chapters 23 through 27 cover PROFIBUS, DeviceNet/CIP, HART, BACnet MS/TP, and ISO 11783. The RS-485 transceiver of Chapter 18 becomes the PROFIBUS physical layer; the Modbus silence of Chapter 19 becomes the token rotation and station delay of PROFIBUS and the MS/TP timing of BACnet; the QSPI and I2C configuration memories of Chapters 20 and 21 become the parameter storage of a field device; the 1-Wire identification of Chapter 22 becomes the tag that a service tool reads. Volume VI moves from board-level serial to Ethernet: Chapters 28 through 32 cover the MAC and PHY, EtherCAT, PROFINET, EtherNet/IP, and TSN. The descriptor ring of Chapter 20 becomes the Ethernet DMA ring, the CRC of Chapter 19 becomes the frame check sequence, and the schedule of Chapter 22 becomes the gPTP time base and the 802.1Qbv gate. Volume VII moves to automotive, safety, and wireless: Chapters 33 through 37 cover FlexRay, automotive Ethernet, the black channel, BLE and LoRa, and the protocol gateway. The arbitration of Chapter 21 becomes channel access, the black channel of Chapter 35 is the safety contract that can run over any of these links, and the gateway of Chapter 37 is the reference network's gateway generalized to many protocols.

Appendix C holds the worked solutions to every exercise in this volume, chapter by chapter, and Appendix D places the five serial families against the fieldbus and Ethernet protocols that follow. The cell is the unit; the contract is the invariant. Read the chapters in order, and when a link fails, ask which of the five contracts the symptom has crossed.