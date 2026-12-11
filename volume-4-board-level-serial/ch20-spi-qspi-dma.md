## SPI, QSPI, DMA

::: {.chaptermeta}
Chapter 20 of 37 · Volume IV · test_ch20
:::

At 06:40 on a February morning, the QSPI bring-up at Plant 4, line 3, was on
its third day. The board-level serial controller read its boot image and its
device IDs from a QSPI flash. On the bench the flash answered `0xEF4018` at
80 MHz, every time, warm or cold. On the production board the same firmware,
the same flash, and the same firmware image returned `0xEF0018` on one unit and
`0xEF6018` on the next. The line controller reported a defective flash. The
replacement flash failed identically. The oscilloscope, triggered on the clock
and looking at the data eye at the flash pins, showed the eye closing before
the flash had finished sampling the previous bit.

::: {.designcard title="The round-trip margin"}
An SPI transfer is valid only when the round-trip setup and hold margins are
positive at every slave for the chosen CPOL/CPHA mode and clock, including the
master output delay, the PCB trace, the slave's setup and hold requirements,
the clock jitter, and the temperature derating. A link that passes on the bench
and fails on the board has a margin budget that went negative, not a firmware
bug.
:::

### Learning Objectives

By the end of this chapter you will be able to:

1. Derive the round-trip setup and hold margins for any CPOL/CPHA mode from the
   clock period, the slave's `tSU` and `tH`, the master output delay, the PCB
   trace, the clock jitter, and the temperature derating.
2. Compute the maximum clock frequency that a given slave and board can
   support, and derate a failing 80 MHz link to a legal rate without touching
   the protocol firmware.
3. Explain which clock edge samples in modes 0 through 3, and why modes 0 and
   3 are the two common cases even though one idles low and the other idles
   high.
4. Size a full-duplex DMA descriptor ring from the transfer size and the
   worst-case service interval, and explain the ownership bit, the watermark
   level, and the zero-copy path.
5. Encode a QSPI XIP window with its instruction, address, dummy, and data
   phases, and reject a burst that does not fit the window or its alignment.

### The Problem

#### The bench that was not the board

The product is a board-level serial controller built around an STM32G474RE,
with a Winbond W25Q80 flash on the QSPI bus. The flash holds the boot image and
the calibration IDs. The bring-up was done on a bench board with a short
ribbon cable, a 25 °C room, and a 1 GHz probe. At 80 MHz the flash returned the
expected ID `0xEF4018` for three days of testing. The logic analyser showed a
clean clock, a clean chip select, and a data eye with visible margin.

The production board is the same schematic with two changes that the bring-up
never saw. First, the flash sits 3 ns of PCB trace farther from the controller
than on the bench. Second, the cabinet runs at 70 °C, and the flash's hold
requirement and the controller's output delay both grow with temperature. The
first production units returned `0xEF0018` and `0xEF6018`: the high byte of the
device ID was intact, and the second byte had one bit sampled at the wrong
instant. The maintenance log called it a QSPI driver defect. The production
line replaced two flashes and one controller before the scope was moved to the
flash pins.

#### The mechanism: a margin measured in nanoseconds

At 80 MHz the clock period is 12.5 ns, so the steady-state room between a
launch edge and the sampling edge is half a period, 6.25 ns. The master's
output delay is 2 ns, the flash's hold requirement is 2 ns, and the measured
clock jitter plus the hot-corner temperature derating is 1 ns. On the bench,
with essentially no trace, the hold margin
is

> 6.25 ns − 2 ns − 0 ns − 2 ns − 1 ns = 1.25 ns.

The bring-up log rounded that to 1 ns and called it margin. The production
board adds 3 ns of trace, so the same subtraction returns −1.75 ns. The setup
window fails too: with a 1 ns slave setup requirement and the same 3 ns trace,
the production margin is −0.75 ns. The flash is still driving bit `n` when the
controller has already launched bit `n+1`, and the flash's input shift register
captures the transition instead of the bit. Because the corrupted bit depends
on the data pattern and on the temperature, it looks like a software defect
that appears "only on some boards". It is a budget that went negative, and the
budget was never written down.

### The Solution

The solution is to make the round-trip margin a first-class value and to refuse
a configuration that does not keep it positive. The invariant has four parts,
checked in this order:

1. **Configuration.** The mode is 0, 1, 2, or 3, and a master clock exists. A
   mode written after the first byte has been clocked is a different protocol,
   not a tuning option.
2. **Setup window.** The half period, reduced by the master output delay, the
   trace, the slave setup requirement, the jitter, and the temperature
   derating, must be non-negative.
3. **Hold window.** The same half period, reduced by the master output delay,
   the trace, the slave hold requirement, the jitter, and the temperature
   derating, must be non-negative.
4. **Transport capacity.** The DMA ring must hold the descriptors that the
   transfer needs, and the QSPI window must hold the burst.

`SpiTiming` owns the first three. It keeps every input in nanoseconds, computes
in integer picoseconds so that a 6.25 ns half period stays exact, and returns
`Expected<u32, SpiError>` from `setup_margin_ns()`, `hold_margin_ns()`, and
`max_clock_hz()`. A caller cannot read a margin without acknowledging either
the value or the error, because the producing functions are `[[nodiscard]]`
and the error type is a discriminated union.

For the Plant 4 board the repair is a clock change, not a firmware change. At
50 MHz the half period is 10 ns, the setup margin is 3 ns and the hold margin
is 2 ns. The bootloader does not need 80 MHz: the QSPI data phase moves four
bits per clock, so 50 MHz still delivers 200 Mbit/s, or 25 MB/s, of payload, and the DMA path
delivers it without a per-byte interrupt. The alternative repairs are a shorter
trace, a flash with a larger `tH`, or a temperature-compensated clock. The
mechanism is the same in all four cases: the budget is computed before the
board is built, and the host test rejects the old 80 MHz tuple.

### Theoretical Foundations

#### The shift register and the two clock phases

An SPI link is two shift registers connected by two data wires and one clock.
The master shifts a bit out on one edge and the slave shifts a bit in on the
other. There is no address and no acknowledgement: the chip select chooses the
slave, and the clock alone decides when a bit is valid. Two bits of
configuration, CPOL and CPHA, choose the idle level and the sampling edge. CPOL
is the clock polarity: zero idles low, one idles high. CPHA is the clock phase:
zero samples on the first edge of each period and launches on the second, one
launches on the first edge and samples on the second.

The combination is the mode number:

| Mode | CPOL | CPHA | Idle level | Sampling edge | Launch edge | Typical device |
|:--|:--|:--|:--|:--|:--|:--|
| 0 | 0 | 0 | low | rising, leading | falling, trailing | flash, ADC |
| 1 | 0 | 1 | low | falling, trailing | rising, leading | uncommon |
| 2 | 1 | 0 | high | falling, leading | rising, trailing | uncommon |
| 3 | 1 | 1 | high | rising, trailing | falling, leading | flash, SRAM, EEPROM |

Modes 0 and 3 are the common cases because both sample on the rising edge, and
the rising edge is the edge that most slave input registers are built around.
They differ only in the idle level and in whether the rising edge is the first
or the second edge of the period. Mode 0 is the power-on default of most flash
and ADC parts; mode 3 is used by parts that want the clock to rest high so that
a glitch during chip-select assertion cannot be mistaken for a clock. Modes 1
and 2 sample on the falling edge. They exist, and a driver must support them,
but they are rare enough that a bring-up which "works in mode 0" often hides a
mode field that was never written.

The important consequence is that the margin arithmetic is the same for all
four modes. CPHA=0 launches on the trailing edge and samples on the leading
edge of the next period; CPHA=1 launches on the leading edge and samples on the
trailing edge of the same period. In both cases the launch-to-sample spacing is
half a period. What changes is which physical edge carries the sample, and
therefore which edge the scope must trigger on. The first bit of a CPHA=0
transfer is special: the data is valid from the chip-select assertion, so the
first setup window can be longer than half a period. The steady state, and the
one the margin test must use, is still half a period.

#### The full-duplex wire and the ownership bit

A full-duplex SPI master clocks one bit out on MOSI and one bit in on MISO in
the same clock period. The DMA master therefore moves descriptors, not bytes:
each TX descriptor describes a buffer the master will shift out, and each RX
descriptor describes a buffer the master will fill. A descriptor holds an
address, a length, a last-descriptor flag, and one ownership bit. The bit is the
whole synchronization protocol. When the CPU pushes a descriptor, it sets the
bit and hands the buffer to the DMA. When the DMA has completed the buffer, it
clears the bit. The CPU never copies the payload; it only moves the ownership
bit, which is why the path is called zero-copy.

The ring is a fixed-capacity `std::array` whose capacity is a template
parameter. `push_tx` and `push_rx` append at the tail, `pop_rx` removes from the
head, and `service()` advances one descriptor pair per call. The service
machine has three stored states: `idle`, `active`, and `fault`. It is stored in
a member and switched on explicitly, because a state inferred from counter
values cannot distinguish "the TX ring is empty" from "the RX ring was never
primed". A TX descriptor without a matching RX descriptor is a fault: the DMA
has nowhere to put the received bit, and the only safe response is to stop and
let firmware reset the rings.

The watermark levels are the two counts the driver watches. `tx_level()` is the
number of TX descriptors the DMA has not consumed; `rx_level()` is the number
of RX descriptors in the ring, including the completed ones the CPU has not
popped. A driver that refills the TX ring when `tx_level()` reaches half the
capacity keeps the DMA fed without a per-descriptor interrupt. The worst-case
service interval is what sizes the ring, not the average interval, because the
DMA does not slow down when the CPU is late.

#### The quad lane and the XIP window

QSPI keeps the SPI clock and chip select but uses four data lines after the
command. The command itself is partly serial: the instruction shifts on one
line, the 24-bit address shifts on four lines (six clocks), and the dummy
cycles give the flash time to turn the bus around. After that the flash behaves
like a memory: a read at an address inside the memory-mapped window returns
four bits per clock, and the controller's XIP unit can hand the bytes to the
CPU without a software transaction.

The window is an aperture, not a buffer. Its size is the number of bytes the
flash maps, and a burst either fits inside the aperture or it does not. The
`QspiMap` type records the instruction width, the address width, the dummy
cycle count, the lane count, and the window size. `fits(bytes)` applies the
capacity and alignment gates: a burst must be a non-zero multiple of four bytes
and no larger than the window. A 16 MiB window accepts a 16 MiB burst and
rejects 16 MiB plus four; it also rejects a two-byte burst, because the XIP
read granularity is 32 bits. The command phases are not free: at 80 MHz, the
22 clocks of instruction, address, and dummy cycles are 275 ns of every
transaction, and a 64-byte burst pays that overhead on top of its 128 data
clocks.

### Mathematical Derivation

#### Round-trip setup and hold

The sampling instant is the active clock edge at the slave. For the data to be
captured, it must be stable for `tSU` before that edge and for `tH` after it.
The master launches the data at the opposite edge, one half period earlier, so
the room available at the slave is the half period minus every delay on the
path:

$$T_{\text{setup}} = \frac{T_{\text{clock}}}{2} - t_{\text{master,out}} - t_{\text{trace}} - t_{\text{slave,setup}} - t_{\text{jitter}} - t_{\text{temp}}$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{setup}}\) | round-trip setup margin at the slave | ns |
| \(T_{\text{clock}}\) | SPI clock period | ns |
| \(t_{\text{master,out}}\) | master output delay, clock edge to data valid | ns |
| \(t_{\text{trace}}\) | PCB trace delay, one way | ns |
| \(t_{\text{slave,setup}}\) | slave setup requirement, `tSU` | ns |
| \(t_{\text{jitter}}\) | peak-to-peak clock jitter derating | ns |
| \(t_{\text{temp}}\) | temperature derating of the delay chain | ns |

The hold margin is the same subtraction with the slave's hold requirement:

$$T_{\text{hold}} = \frac{T_{\text{clock}}}{2} - t_{\text{master,out}} - t_{\text{trace}} - t_{\text{slave,hold}} - t_{\text{jitter}} - t_{\text{temp}}$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{hold}}\) | round-trip hold margin at the slave | ns |
| \(T_{\text{clock}}\) | SPI clock period | ns |
| \(t_{\text{master,out}}\) | master output delay, clock edge to data change | ns |
| \(t_{\text{trace}}\) | PCB trace delay, one way | ns |
| \(t_{\text{slave,hold}}\) | slave hold requirement, `tH` | ns |
| \(t_{\text{jitter}}\) | peak-to-peak clock jitter derating | ns |
| \(t_{\text{temp}}\) | temperature derating of the delay chain | ns |

Both equations use the same half period because both edges of the clock are
half a period apart. The derivation does not assume a particular mode: it
assumes that the master launches on one edge and the slave samples on the
other, which is true for CPHA=0 and CPHA=1 alike. The direct consequence is
that a link with a small hold margin fails when the trace grows, regardless of
which edge the scope is triggering on.

#### The maximum clock frequency

A configuration is legal when both margins are non-negative. Solve each
inequality for the period and take the worse of the two:

$$f_{\text{max}} = \frac{1}{2\left(\max\left(t_{\text{master,out}} + t_{\text{trace}} + t_{\text{slave,setup}},\ t_{\text{master,out}} + t_{\text{trace}} + t_{\text{slave,hold}}\right) + t_{\text{jitter}} + t_{\text{temp}}\right)}$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(f_{\text{max}}\) | maximum clock frequency that keeps both margins non-negative | Hz |
| \(t_{\text{master,out}}\) | master output delay | ns |
| \(t_{\text{trace}}\) | PCB trace delay, one way | ns |
| \(t_{\text{slave,setup}}\) | slave setup requirement | ns |
| \(t_{\text{slave,hold}}\) | slave hold requirement | ns |
| \(t_{\text{jitter}}\) | peak-to-peak clock jitter derating | ns |
| \(t_{\text{temp}}\) | temperature derating | ns |

For the Plant 4 slave, the path sums are 3 ns and 4 ns on the bench; adding the
1 ns of combined jitter and temperature derating gives budgets of 4 ns and
5 ns, so the binding budget is 5 ns and the bench limit is 100 MHz. On the
production board the path sums are 6 ns and 7 ns; the same 1 ns derating gives
budgets of 7 ns and 8 ns, so the binding budget is 8 ns and the limit is
62.5 MHz. The 80 MHz operating point is
therefore legal on the bench and illegal in production, which is exactly the
failure the line reported. The repair at 50 MHz has a 10 ns half period, and
the margins are 3 ns and 2 ns.

#### The 80 MHz part on the production board

The numbers are small enough to check by hand. The half period is 6.25 ns. The
setup budget is the master delay 2 ns, the trace 3 ns, the slave setup 1 ns,
and the jitter 1 ns, for 7 ns; the margin is 6.25 − 7 = −0.75 ns. The hold
budget is 2 + 3 + 2 + 1 = 8 ns, and the margin is 6.25 − 8 = −1.75 ns. The hold
window is the one that fails first as the trace grows, because the hold
requirement is larger than the setup requirement. The corrupted ID is
consistent with that order: the byte is sampled one bit late, not one bit
early, and the high nibble stays intact because it is launched first.

| Rate | Half period | Setup budget | Hold budget | Setup margin | Hold margin |
|:--|--:|--:|--:|--:|--:|
| 80 MHz, bench | 6.25 ns | 4 ns | 5 ns | 2.25 ns | 1.25 ns |
| 80 MHz, production | 6.25 ns | 7 ns | 8 ns | −0.75 ns | −1.75 ns |
| 62.5 MHz, production | 8.00 ns | 7 ns | 8 ns | 1.00 ns | 0.00 ns |
| 50 MHz, production | 10.00 ns | 7 ns | 8 ns | 3.00 ns | 2.00 ns |

The 62.5 MHz row is the exact boundary: the hold margin is zero and the
configuration is still legal. One more hertz is a hold violation. This is why
`max_clock_hz()` returns the frequency at which the margin is exactly zero, and
why the host test checks both sides of that boundary.

#### DMA ring capacity

The ring must hold every descriptor the transfer needs, and it must also hold
the descriptors the DMA consumes while the CPU is away. The second term is the
worst-case service interval divided by the time to move one descriptor, plus
one free slot so the producer always finds room when it wakes:

$$N \ge \left\lceil \frac{T_{\text{service}}}{T_{\text{descriptor}}} \right\rceil + 1$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(N\) | ring capacity in descriptors | descriptors |
| \(T_{\text{service}}\) | worst-case interval between CPU refills | ns |
| \(T_{\text{descriptor}}\) | time for the DMA to move one descriptor | ns |
| \(\lceil\cdot\rceil\) | ceiling to the next integer | 1 |

The one-shot term is the number of descriptors the whole transfer needs:

$$N_{\text{total}} = \left\lceil \frac{L_{\text{transfer}}}{B_{\text{descriptor}}} \right\rceil$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(N_{\text{total}}\) | descriptors needed for the transfer with no refill | descriptors |
| \(L_{\text{transfer}}\) | transfer length in bytes | bytes |
| \(B_{\text{descriptor}}\) | payload bytes per descriptor | bytes |

The ring capacity is the larger of the two. For a 64 KiB transfer with 64-byte
descriptors, `N_total` is 1024, so a ring of 1024 descriptors runs the transfer
without a single refill. If the CPU refills every 300 µs and one descriptor
takes 200 ns, the service term is `ceil(300000/200) + 1 = 1501`, which is
larger than 1024; the ring must be 1501 descriptors even though the transfer
needs only 1024. If the CPU refills every 1 µs, the service term is 6 and the
one-shot term of 1024 dominates. The worst case is what goes into the
configuration header, not the average measured on the bench.

#### QSPI command overhead

The command is not a data byte, and its cost is counted in clock cycles:

$$n_{\text{command}} = 8\,n_{\text{instr}} + \frac{8\,n_{\text{addr}}}{lanes} + n_{\text{dummy}}$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(n_{\text{command}}\) | clock cycles spent on the command phases | clocks |
| \(n_{\text{instr}}\) | instruction width in bytes, one lane | bytes |
| \(n_{\text{addr}}\) | address width in bytes | bytes |
| \(lanes\) | data lanes used for the address phase | 1 |
| \(n_{\text{dummy}}\) | dummy cycles inserted before the data phase | clocks |

For a 1-byte instruction, a 3-byte address, four lanes, and 8 dummy cycles,
the command is 8 + 6 + 8 = 22 clocks. At 80 MHz one clock is 12.5 ns, so the
command costs 275 ns. A 64-byte burst then needs 128 data clocks and 1875 ns in
total, which is an effective 34.1 MB/s. The raw data phase alone would be
40 MB/s, so the command overhead is 15 percent of a short burst. A 1 KiB burst
amortizes the same command over 2048 data clocks and reaches 39.5 MB/s.

### Pattern Recognition

| Cue in the statement | What it points at | Check that separates it |
|:--|:--|:--|
| Works on the bench, fails on the machine | Trace and temperature erode a margin that was never computed | `setup_margin_ns()` and `hold_margin_ns()` at the production trace |
| Corrupted ID, high nibble intact | Hold violation: the previous bit is removed before the slave samples it | Hold margin at the exact frequency, with the real `tH` |
| Fails only in a warm cabinet | Temperature derating of the master output and the trace | Budget recomputed at the hot corner, not at 25 °C |
| Same firmware passes on one board, fails on another | Board-to-board trace difference inside the half period | Compute the margin from the measured trace, not the nominal |
| First byte after chip select is always correct | CPHA=0 first-bit window uses the chip-select assertion | Compare the first-bit window with the steady-state half period |
| Flash works at 80 MHz in the lab, not at 80 MHz in the field | Jitter and temperature consume the leftover margin | `max_clock_hz()` versus the operating frequency |
| DMA works until the CPU is busy | Ring sized for the average service interval, not the worst case | `spi_dma_ring_capacity()` with the worst-case interval |
| QSPI read returns the right first word and garbage after | Window burst crosses the aperture or misses the alignment | `QspiMap::fits()` with the burst length and alignment |

### Structured Diagrams

A mode-0 transfer samples on the leading rising edge and launches on the
trailing falling edge. Both windows are half a period, and the sample points
are marked `▼`:

```text
mode 0: CPOL=0, CPHA=0

              :          :          :
SCLK     ____/‾‾‾‾‾‾‾‾‾\_______/‾‾‾‾‾‾‾‾‾\_______/‾‾‾‾‾‾
             ^         ^         ^         ^
             |         |         |         |
MOSI     ====X== bit n ==X== bit n+1 ==X== bit n+2 ==
             |         |         |         |
MISO     ====X== bit n ==X== bit n+1 ==X== bit n+2 ==
             |         |         |         |
             |<-T setup->|<-T hold->|         |
             ▼ sample     ▼ sample   ▼ sample
```

The master changes the data on the falling edge. The first setup window starts
at the chip-select assertion and is longer than half a period; the steady-state
windows shown above are the ones the margin test must use. The hold window
runs from the sample edge to the next data change, and it is the first to fail
when the trace grows.

The SPI control register carries the fields the timing calculator and the DMA
master share. The reset value is the mode-0, 8-bit, polled configuration:

| Bits | Field | Reset | Access | Description |
|:--|:--|:--|:--|:--|
| 31:24 | Reserved | 0x00 | read-only | Keep at reset value |
| 23:16 | `PRESC` | 0x02 | read-write | Clock prescaler, divider = `PRESC` + 1 |
| 15:14 | `MODE` | 0x0 | read-write | CPOL in bit 15, CPHA in bit 14 |
| 13 | `DMA_TX` | 0 | read-write | TX descriptor ring enable |
| 12 | `DMA_RX` | 0 | read-write | RX descriptor ring enable |
| 11 | `DATA16` | 0 | read-write | 16-bit data size; zero means 8-bit |
| 10:9 | `FIFO_THR` | 0x0 | read-write | FIFO threshold: 1/4, 1/2, 3/4, full |
| 8 | `SPE` | 0 | read-write | SPI enable |
| 7:0 | Reserved | 0x00 | read-only | Keep at reset value |

A QSPI command lays the same fields out in time rather than in a register. The
address phase is the one that benefits from the four lanes:

| Phase | Lines | Clocks | Bits | Content |
|:--|:--|--:|--:|:--|
| Instruction | 1 | 8 | 8 | `0xEB`, fast read |
| Address | 4 | 6 | 24 | XIP address inside the window |
| Dummy | 4 | 8 | 32 | Mode and turnaround cycles |
| Data | 4 | 2n | 8n | Four bits per clock, n bytes |

The DMA master is a stored state machine. The state is a member, not a value
inferred from the counters, so the fault is observable:

| State | Event | Action | Next state |
|:--|:--|:--|:--|
| `idle` | `push_tx` and `push_rx` | Prime both rings | `idle` |
| `idle` | `service()` with TX empty | Return 0 | `idle` |
| `idle` | `service()` with TX pending | Complete one pair | `active` |
| `active` | `service()` with RX available | Clear both ownership bits, advance heads | `active` |
| `active` | `service()` with RX empty | Stop the transfer | `fault` |
| `active` | Last TX descriptor completed | Return 1 | `idle` |
| `fault` | `service()` | Reject with `ring_full` | `fault` |

### Implementation

`SpiTiming` is a plain aggregate of eight integer fields. It computes the
period, the two budgets, the two margins, and the maximum clock without a
register access. All arithmetic is in `u64` picoseconds, because a 6.25 ns half
period is not an integer number of nanoseconds and a rounded nanosecond budget
would turn the 1.25 ns bench margin into a wrong answer. The margin functions
convert to nanoseconds only at the return boundary, after the comparison, so a
negative margin is an error and never an unsigned underflow.

`SpiMasterDma<N>` owns two `std::array<Descriptor, N>` rings and seven `usize`
indices and counters. The template parameter is the compile-time capacity, and
the class has no allocation, no exception, and no virtual dispatch. `push_tx`
and `push_rx` check alignment before capacity; `pop_rx` checks the completed
count; `service()` switches on the stored state and completes one pair. The
counters are `usize` because they index the arrays, and every narrowing
conversion at the boundary is explicit.

`QspiMap` is a 12-byte aggregate. `valid()` checks the mode, the instruction
and address widths, the lane count, the dummy bound, and the window alignment;
`fits()` adds the burst alignment and capacity checks. The command clock count
is computed, not stored, so a change of lane count cannot leave a stale
overhead behind.

**Footprint.** On the 32-bit target, `SpiTiming` is 32 bytes, `QspiMap` is 12
bytes, and `SpiDescriptor` is 12 bytes after padding. `SpiMasterDma<4>` is 124
bytes: two rings of 48 bytes, seven 4-byte indices/counters, and the state
byte. The test build's `SpiMasterDma<4>` object is the only mutable storage in
the chapter.

**Cost.** Every margin call performs one 64-bit division for the period, two
multiplications for the budgets, and two comparisons. `max_clock_hz()` adds one
more division. `service()` is one switch and a constant number of index updates.
`spi_dma_ring_capacity()` performs two 64-bit divisions. The ring capacity `N`
sizes the arrays but appears in no loop; the service path touches one descriptor
pair.

**MISRA C++:2023 rationale.** Every narrowing conversion is explicit:
`static_cast<u32>` at the nanosecond boundary, `static_cast<u64>` before any
product that can exceed 32 bits, and `static_cast<u32>` for the ring-capacity
ceiling. There is no pointer arithmetic, no `reinterpret_cast`, no dynamic
allocation, no exception, no RTTI, and no virtual call. The constants 4, 8, 32,
and 200 MHz are named at their point of use or in the chapter text; a production
driver lifts them into its own configuration header. The returning functions
are `[[nodiscard]]`, so a caller that ignores a refusal gets a warning instead
of a silent zero margin.

The margin is the half period minus the whole budget. A zero margin is legal; the next nanosecond is not. `max_clock_hz()` uses the larger of the two budgets, because the binding window sets the ceiling.

```cpp
@@EXCERPT:code/include/serial/ch20_spi_qspi.hpp:113:160@@
```

`QspiMap::valid()` checks the mode, the instruction and address widths, the lane count, the dummy bound, and the window alignment before any clock is counted. `fits()` adds the 32-bit burst alignment and the capacity check.

```cpp
@@EXCERPT:code/include/serial/ch20_spi_qspi.hpp:180:230@@
```

`push_tx` and `push_rx` check alignment before capacity, because a misaligned descriptor is a configuration error rather than a full ring. `service()` completes one descriptor pair per call and turns a TX descriptor without a matching RX descriptor into a fault, not a silent stall.

```cpp
@@EXCERPT:code/include/serial/ch20_spi_qspi.hpp:307:370@@
```

The test excerpt pins the two failure modes that a happy-path transfer hides: a TX descriptor with no RX partner faults the ring, and the ring-capacity formula grows with the service interval but returns zero when the descriptor time is zero rather than dividing by it.

```cpp
@@EXCERPT:code/tests/test_ch20.cpp:251:274@@
```

### Lab 1 — Guided: Derive the margins at 16 MHz

Work at 16 MHz in mode 0. The period is 62.5 ns and the half period is
31.25 ns. Use a 5 ns master output delay, a 2 ns trace, an 8 ns slave setup
requirement, a 4 ns slave hold requirement, 1 ns of jitter, and 1 ns of
temperature derating. Compute both margins by hand: the setup budget is
5 + 2 + 8 + 1 + 1 = 17 ns, so the margin is 14.25 ns; the hold budget is
5 + 2 + 4 + 1 + 1 = 13 ns, so the margin is 18.25 ns. The header reports 14 ns
and 18 ns because it floors at the nanosecond boundary.

Compile the test, confirm the two values, then change the slave hold requirement
to 5 ns and confirm that the hold margin becomes 17 ns. Change it to 14 ns and
confirm that the hold margin becomes 3 ns. The exercise is complete when the
same change in the test moves exactly one check and no other.

### Lab 2 — Independent: Trace a full-duplex DMA transfer

Extend the four-descriptor ring to eight descriptors. Push eight TX and eight
RX descriptors, verify that the ninth push of each is `ring_full`, then service
four pairs and pop the first four RX descriptors. Confirm that the popped
addresses are in push order, that the ownership bit is cleared, and that the
state is `idle` only after the last TX descriptor has been consumed.

Then compute the ring capacity for a 64 KiB transfer with 32-byte descriptors
and a 500 µs worst-case service interval at a 200 ns descriptor time. Compare
the one-shot term with the service term, and decide whether the ring should be
sized by the transfer or by the service interval. Measure the actual service
interval with the DWT cycle counter and record the worst case over 1000
transfers. The deliverable is a one-line capacity justification in the
configuration header.

### Lab 3 — Challenge: Map the QSPI flash into the XIP window

Remove the safety net. Run the Plant 4 board at 80 MHz with the production
trace, enable interrupts, and read a 64-byte burst from the XIP window while a
higher-priority interrupt preempts the DMA service. Record the first burst that
returns a wrong byte, then repeat with the clock at 50 MHz. Explain why the
80 MHz failure is a hold violation rather than a QSPI protocol error, and show
that the 50 MHz configuration has positive margins.

Then inject a second fault: change the window size so that a 64-byte burst
starts four bytes before the end of the aperture. Confirm that `fits()` rejects
the burst even though the window is large. The deliverable is a one-page budget
table with columns for rate, trace, half period, setup margin, hold margin, and
the pass or fail decision.

### Common Pitfalls

::: {.pitfall title="Register validity is not timing validity"}
`SpiTiming` proves that the mode is legal and that the arithmetic produces a
frequency. It does not know the slave's `tSU` and `tH`, the board's trace, or
the cabinet temperature. A configuration can pass `mode_valid()` and still fail
at the slave. The fix is to make the margins part of the same decision, not a
comment in a bring-up note.
:::

::: {.pitfall title="The mode changed after the first byte"}
Selecting CPHA after the first byte has been clocked moves the sample point to
the other edge. The first byte is shifted correctly, and every later byte is
sampled on the wrong edge. The fix is a mode guard that latches the mode at the
first transfer and rejects a later write with `mode_invalid`; the test must
exercise the write, not just the register readback.
:::

::: {.pitfall title="The DMA ring sized for the average"}
A ring sized for the measured average service interval runs dry whenever the
CPU is delayed by a higher-priority interrupt. The service term is derived from
the worst-case interval and includes one free slot. The fix is
`spi_dma_ring_capacity()` with the worst-case interval, verified by a test that
delays the service call and expects `ring_full` rather than a lost descriptor.
:::

::: {.pitfall title="The QSPI window checked by capacity only"}
A window can be large enough for the burst and still reject it because the
burst crosses the aperture or starts at an unaligned address. `fits()` checks
the alignment and the capacity together. The fix is to call `fits()` with the
real burst length at configuration time, and to keep the window size a
multiple of the four-byte XIP granularity.
:::

### Chapter Summary

An SPI link is a round-trip budget expressed in nanoseconds. The clock period
is split in half, and each half must hold the master output delay, the PCB
trace, the slave's setup or hold requirement, the clock jitter, and the
temperature derating. The margin is positive or it is not; the mode does not
change the arithmetic, only which edge carries the sample. The Plant 4 failure
was a 1 ns hold margin on the bench and a 3 ns trace in production, and the
repair was a clock change from 80 MHz to 50 MHz, not a firmware patch.

The code in this chapter makes the budget executable. `SpiTiming` computes both
margins and the maximum clock in integer picoseconds. `SpiMasterDma<N>` moves
descriptors through a fixed-capacity full-duplex ring with an ownership bit and
a stored state machine. `QspiMap` gates the memory-mapped window by phase
length, alignment, and capacity. The host test pins the 16 MHz margins, both
boundary violations, the 62.5 MHz production limit, the pop order, and the
window fit, so a regression in any one of them fails the build.

### Exercises

#### Exercise 1 — Setup and hold at 80 MHz with a 3 ns trace

A QSPI flash runs at 80 MHz with a 2 ns master output delay, a 1 ns slave setup
requirement, a 2 ns slave hold requirement, 1 ns of clock jitter, and 1 ns of
temperature derating. Compute the setup and hold margins on a bench board with
no trace and on a production board with a 3 ns trace. Then compute the maximum
clock frequency on the production board and choose the highest standard rate
below it that leaves at least 1 ns of hold margin.

#### Exercise 2 — Size a DMA descriptor ring for a 64 KiB transfer

A full-duplex DMA master moves 64 KiB through 32-byte descriptors. The DMA
takes 200 ns per descriptor, and the CPU's worst-case service interval is
250 µs. Compute the one-shot descriptor count, the service-term count, and the
ring capacity. Repeat for a 1 µs service interval. Explain which term sets the
capacity in each case and why the ring must not be sized by the average
interval.

#### Exercise 3 — QSPI command layout and window fit

A QSPI map has a 1-byte instruction on one lane, a 3-byte address on four
lanes, 8 dummy cycles, and a 64 MiB window. Compute the command clocks and the
command time at 80 MHz. Then compute the effective bandwidth for a 64-byte
burst and for a 4 KiB burst. State whether a 64 MiB burst, a 64 MiB plus four
burst, and a 6-byte burst fit the window, with the reason for each answer.

#### Exercise 4 — Decode the SPI control register

The SPI control register reads `0x00024100`. Decode the prescaler, the mode,
the DMA enables, the data size, the FIFO threshold, and the enable bit. If the
master clock is 16 MHz, compute the resulting SPI clock. Then write the value
that selects mode 3, a divider of 4, 16-bit data, both DMA rings enabled, and a
half-full FIFO threshold, with the enable bit set.

#### Exercise 5 — C++20: reject a mode change after the first byte

Add a mode guard to `SpiMasterDma<N>`. The guard stores the committed mode and a
`bool` that records whether a transfer has started. `commit_mode(u8 mode)`
returns `Expected<void, SpiError>`: it accepts the first write, latches the
value, and rejects a later write with `mode_invalid`. `begin_transfer()` marks
the first transfer. Explain why the guard must be stored in the object rather
than derived from the mode field, and why the rejection must be an error value
rather than a silent write.

### Connections

This chapter is the third entry in Volume IV. Chapter 18 derives the baud-rate
prescaler and the oversampling machine that the UART and RS-485 drivers share;
Chapter 19 adds the Modbus framing state machine on top of that clock. The
present chapter takes the same clock arithmetic and applies it to a synchronous
bus where the slave, not the receiver, decides the sampling instant. Chapter 4's
DMA ownership rules reappear here as the descriptor ownership bit, and the
zero-copy path is the same fixed-capacity discipline applied to a peripheral
ring rather than a memory pool.

Forward, Chapter 21 uses the same open-drain margin arithmetic for I2C and I3C,
where the rise time replaces the trace delay. Chapter 22 carries the one-wire
timing and the sentinel decoder, and Chapter 28 revisits the descriptor ring at
Ethernet scale, where the ring capacity is derived from the frame rate rather
than the SPI clock. Appendix A holds the register maps; Appendix B holds the
DMA channel and message-RAM layout; Appendix C holds the worked solutions to
the five exercises above. The QSPI command layout in this chapter is the
reference for the XIP window that Chapter 28's external memory interface
reuses.