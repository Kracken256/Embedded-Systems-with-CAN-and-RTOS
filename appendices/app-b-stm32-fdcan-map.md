## Appendix B — STM32 FDCAN Map

This appendix records the register and message-RAM map of the FDCAN controller
as implemented on the STM32G4 family (RM0440). It is the reference the CAN
chapters use when they say "the controller" without repeating an offset. Three
instances are present on the larger parts, they share one message-RAM block,
and the register block is identical for all three, so a driver written against
one instance works against the others after the base address and the RAM
partition change.

### Instances, bases, and clocking

| Instance | Register base | Message-RAM start | Kernel clock |
|:--|:--|:--|:--|
| FDCAN1 | `0x4000_6400` | `0x4000_A400` | `fdcan_ker_ck` |
| FDCAN2 | `0x4000_6800` | `0x4000_A750` | `fdcan_ker_ck` |
| FDCAN3 | `0x4000_6C00` | `0x4000_AAA0` | `fdcan_ker_ck` |

The register bases come from the device header. The message-RAM starts are
derived, not independent: each instance owns exactly `0x350` bytes (848 bytes,
212 words), and the next instance starts four bytes after the previous
instance's end. FDCAN1 ends at `0x4000_A74C`, FDCAN2 at `0x4000_AA9C`, and
FDCAN3 at `0x4000_ADEC`. A configuration that places FDCAN2's filters at
`0x4000_A400` as well does not fault; it silently overwrites FDCAN1's filter
list, and both controllers then accept the wrong frames.

The kernel clock is not the APB clock. `fdcan_ker_ck` is selected in the RCC
and may come from PLL, HSE, or PCLK1 depending on the part and the clock tree.
The bit-timing registers count kernel-clock periods, so changing the RCC
selection after the controller is initialised changes the bit rate. The driver
in Chapter 12 captures the kernel frequency once, computes the timing
registers from it, and refuses to arm the controller if the frequency is
outside the range the timing calculator supports.

### Register block

The block is 0x0EC bytes long. Every register is 32 bits and must be accessed
with 32-bit transfers.

| Offset | Register | Purpose |
|:--|:--|:--|
| `0x000` | `CREL` | Core release: day, month, year, subrelease |
| `0x004` | `ENDN` | Endianness test value |
| `0x00C` | `DBTP` | Data-phase bit timing and prescaler |
| `0x010` | `TEST` | Test modes; write access requires `CCCR.TEST` |
| `0x014` | `RWD` | RAM watchdog |
| `0x018` | `CCCR` | Control: init, configuration enable, modes |
| `0x01C` | `NBTP` | Nominal bit timing and prescaler |
| `0x020` | `TSCC` | Timestamp counter configuration |
| `0x024` | `TSCV` | Timestamp counter value |
| `0x028` | `TOCC` | Timeout counter configuration |
| `0x02C` | `TOCV` | Timeout counter value |
| `0x040` | `ECR` | Transmit and receive error counters |
| `0x044` | `PSR` | Protocol status and last error code |
| `0x048` | `TDCR` | Transmitter delay compensation |
| `0x050` | `IR` | Interrupt flags, write-one-to-clear |
| `0x054` | `IE` | Interrupt enable |
| `0x058` | `ILS` | Interrupt line select |
| `0x05C` | `ILE` | Interrupt line enable |
| `0x080` | `RXGFC` | Global filter configuration |
| `0x084` | `XIDAM` | Extended-ID AND mask |
| `0x088` | `HPMS` | High-priority message status |
| `0x090` | `RXF0S` | Rx FIFO 0 status |
| `0x094` | `RXF0A` | Rx FIFO 0 acknowledge |
| `0x098` | `RXF1S` | Rx FIFO 1 status |
| `0x09C` | `RXF1A` | Rx FIFO 1 acknowledge |
| `0x0C0` | `TXBC` | Tx buffer configuration |
| `0x0C4` | `TXFQS` | Tx FIFO/queue status |
| `0x0C8` | `TXBRP` | Tx buffer request pending |
| `0x0CC` | `TXBAR` | Tx buffer add request |
| `0x0D0` | `TXBCR` | Tx buffer cancellation request |
| `0x0D4` | `TXBTO` | Tx buffer transmission occurred |
| `0x0D8` | `TXBCF` | Tx buffer cancellation finished |
| `0x0DC` | `TXBTIE` | Tx buffer transmission interrupt enable |
| `0x0E0` | `TXBCIE` | Tx buffer cancellation finished interrupt enable |
| `0x0E4` | `TXEFS` | Tx event FIFO status |
| `0x0E8` | `TXEFA` | Tx event FIFO acknowledge |

### Message-RAM partition

The message RAM holds every element the controller reads or writes: filters,
receive FIFOs, transmit buffers, and the transmit-event FIFO. The reference
manual's default partition fills it exactly, and the HAL uses the same one.
All offsets below are relative to the instance's message-RAM start.

| Region | Offset | Elements | Bytes per element | Bytes | Ends at |
|:--|--:|--:|--:|--:|--:|
| Standard filters | `0x000` | 28 | 4 | 112 | `0x070` |
| Extended filters | `0x070` | 8 | 8 | 64 | `0x0B0` |
| Rx FIFO 0 | `0x0B0` | 3 | 72 | 216 | `0x188` |
| Rx FIFO 1 | `0x188` | 3 | 72 | 216 | `0x260` |
| Tx event FIFO | `0x260` | 3 | 8 | 24 | `0x278` |
| Tx buffers | `0x278` | 3 | 72 | 216 | `0x350` |

The element counts are a configuration choice, not a hardware constant. What
is fixed is the element size: a standard filter is one word, an extended
filter and a transmit-event element are two words, and a receive or transmit
element is eighteen words. A 64-byte CAN FD frame needs sixteen data words
plus two header words, which is why the element is 72 bytes and why a classic
CAN frame wastes the tail of its element.

A design that wants four receive elements per FIFO and eight transmit buffers
must recompute every start offset after the first changed region and write the
new start addresses into `RXGFC`, `TXBC`, and the filter start fields. The
regions must not overlap; an overlap is not detected by the controller, and
the symptom is a frame that appears in the wrong FIFO or a filter that
disappears after a transmission.

Start addresses are expressed in 32-bit words, not bytes. The address fields
occupy bits 15:2 of the register, and the two least-significant bits are
ignored when the controller decodes them. Writing a byte offset into a start
field therefore addresses four times too far into the RAM unless the offset is
divided by four first. This is the most common FDCAN bring-up defect: the
filters work, the first transmit appears to work, and the receive FIFO reads
garbage because `RXF0S` points into the middle of the transmit-event region.

### Element formats

A receive element begins with two header words. `R0` carries the identifier,
the extended-identifier flag (`XTD`, bit 30), and the remote-frame flag (`RTR`,
bit 29). `R1` carries the accepted non-matching flag (`ANMF`, bit 31), the
filter index (`FIDX`, bits 30:24), the FD format flag (`FDF`, bit 21), the bit
rate switch flag (`BRS`, bit 20), the data length code (`DLC`, bits 19:16), and
a 16-bit receive timestamp. The data begins at `R2`, four bytes per word, most
significant byte first.

| Word | Bits 31:24 | Bits 23:16 | Bits 15:8 | Bits 7:0 |
|:--|:--|:--|:--|:--|
| `R0` | `ESI` (31), `XTD` (30), `RTR` (29) | `ID[28:21]` | `ID[20:13]` | `ID[12:0]` |
| `R1` | `ANMF` (31), `FIDX[6:0]` (30:24) | `FDF` (21), `BRS` (20), `DLC[3:0]` (19:16) | `RXTS[15:8]` | `RXTS[7:0]` |
| `R2` | data byte 3 | data byte 2 | data byte 1 | data byte 0 |
| `R3` | data byte 7 | data byte 6 | data byte 5 | data byte 4 |

The transmit element uses the same shape with different names. `T0` carries
`ESI` (bit 31), `XTD` (bit 30), `RTR` (bit 29), and the identifier in bits
28:0. `T1` carries the message marker (`MM`, bits 31:24), the event FIFO
control (`EFC`, bit 23), `FDF` (bit 21), `BRS` (bit 20), and `DLC` (bits
19:16); bits 22 and 15:0 are reserved. `T2` onward holds the data.
The driver writes the identifier and `DLC` before it sets the buffer's request
bit in `TXBAR`; a buffer that is armed before its header is written transmits
whatever the previous frame left in the element.

The transmit-event element is two words. `E0` mirrors the identifier fields of
the transmitted frame. `E1` carries the message marker (`MM`, bits 31:24), the
event type (`ET`, bits 23:22), the extended-data-length flag (`EDL`, bit 21),
`BRS` (bit 20), the DLC (bits 19:16), and a 16-bit transmit timestamp. Reading the event FIFO is how a driver
confirms that a frame actually left the controller rather than merely being
queued.

A standard filter element is one word: `SFT` in bits 31:30 selects range,
dual-ID, classic (ID plus mask), or disabled; `SFEC` in bits 29:27 selects
acceptance, rejection, FIFO 0 or 1, and priority; `SFID1` in bits 26:16 is the
first identifier; `SFID2` in bits 10:0 is the second identifier or the mask.
An extended filter element is two words: `EFEC` in bits 31:29 of the first
word, `EFID1` in bits 28:0, `EFT` in bits 31:30 of the second word, and
`EFID2` in bits 28:0. The filter lists are scanned from element zero and stop
at the first match, so the order of the elements is part of the acceptance
policy.

### Bit timing

`NBTP` and `DBTP` share a layout. The prescaler field holds the prescaler
minus one, the segment fields hold the segment length minus one, and the
synchronisation jump width holds the jump width minus one.

| Register | Field | Bits | Meaning |
|:--|:--|:--|:--|
| `NBTP` | `NTSEG2` | 6:0 | Nominal phase segment 2, minus one |
| `NBTP` | `NTSEG1` | 15:8 | Nominal phase segment 1, minus one |
| `NBTP` | `NBRP` | 24:16 | Nominal prescaler, minus one |
| `NBTP` | `NSJW` | 31:25 | Nominal jump width, minus one |
| `DBTP` | `DSJW` | 3:0 | Data jump width, minus one |
| `DBTP` | `DTSEG2` | 7:4 | Data phase segment 2, minus one |
| `DBTP` | `DTSEG1` | 12:8 | Data phase segment 1, minus one |
| `DBTP` | `DBRP` | 20:16 | Data prescaler, minus one |
| `DBTP` | `TDC` | 23 | Transmitter delay compensation enable |

With a kernel clock \(f_{\text{ker}}\), the nominal time quantum and bit time
are

$$
t_{\text{q}} = \frac{NBRP + 1}{f_{\text{ker}}}, \qquad
t_{\text{bit}} = t_{\text{q}}\,(NTSEG1 + NTSEG2 + 3).
$$

The three added quanta are the synchronisation segment and the two segment
fields' own plus-one. The sample point is

$$
s = \frac{NTSEG1 + 2}{NTSEG1 + NTSEG2 + 3},
$$

and the data phase uses the same expressions with `DTSEG1`, `DTSEG2`, and
`DBRP`. A 500 kbit/s nominal rate at 160 MHz with 16 quanta per bit needs
`NBRP = 19`, `NTSEG1 = 13`, and `NTSEG2 = 1`, which gives a sample point of
15/16 = 93.75 percent. The same frame at 2 Mbit/s in the data phase needs a
prescaler of four and appropriate segment values; the exact split is chosen so
that the sample point stays above 75 percent at both rates.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(f_{\text{ker}}\) | FDCAN kernel clock | Hz |
| \(NBRP\) | nominal prescaler field value | — |
| \(NTSEG1\) | nominal phase segment 1 field value | tq |
| \(NTSEG2\) | nominal phase segment 2 field value | tq |
| \(t_{\text{q}}\) | nominal time quantum | s |
| \(t_{\text{bit}}\) | nominal bit time | s |
| \(s\) | sample point as a fraction of the bit | — |

`TDCR` controls transmitter delay compensation. `TDCO` in bits 6:0 is the
compensation offset, and `TDCF` in bits 14:8 is the filter value. Compensation
is required when the data-phase bit time is short enough that the transceiver
loop delay plus the controller's own delay is a significant fraction of a
quantum. A 5 Mbit/s data phase with a 100 ns loop delay loses half a bit; the
controller can measure the delay and shift its sample point, but only if
`DBTP.TDC` is set and the offset is in range. Chapter 11 derives the range.

### Operating modes

`CCCR` is the mode register. The fields that matter at bring-up are:

| Bit | Field | Effect |
|--:|:--|:--|
| 0 | `INIT` | Initialisation mode; configuration writes are accepted |
| 1 | `CCE` | Configuration change enable; required with `INIT` |
| 2 | `ASM` | Restricted operation: acknowledge but do not transmit |
| 3 | `CSA` | Clock stop acknowledge, read-only |
| 4 | `CSR` | Clock stop request |
| 5 | `MON` | Bus monitoring, no transmission, no acknowledge |
| 6 | `DAR` | Disable automatic retransmission |
| 7 | `TEST` | Test-mode enable |
| 8 | `FDOE` | CAN FD operation enable |
| 9 | `BRSE` | Bit rate switching enable |
| 12 | `PXHD` | Protocol exception handling disable |
| 13 | `EFBI` | Edge filtering enable |
| 14 | `TXP` | Transmit pause |
| 15 | `NISO` | Non-ISO operation |

The controller accepts writes to `NBTP`, `DBTP`, the filter start fields, and
the buffer configuration only while `INIT` and `CCE` are both set. Writing
`NBTP` in normal mode does not fault; the write is ignored. The correct entry
sequence is to set `INIT`, wait for `INIT` to read back as one, set `CCE`, make
the configuration writes, clear `CCE`, clear `INIT`, and wait for the controller
to reach normal mode. The wait is bounded; a controller that never leaves
initialisation is usually missing its kernel clock or has written a reserved
bit pattern into `CCCR`.

`DAR` is the field-service switch. With automatic retransmission enabled, a
frame that loses arbitration or encounters an error is retried forever, which
is correct for a control loop and wrong for a diagnostic burst that must not
block the bus. `MON` is the listen-only mode used to bring a new node onto a
live bus without disturbing it. `ASM` is the restricted mode a node enters
when it has no valid configuration; it acknowledges frames so the bus stays
alive but transmits nothing.

### Acceptance filters

`RXGFC` controls how the two filter lists are used.

| Field | Bits | Meaning |
|:--|:--|:--|
| `RRFE` | 0 | Reject remote frames, standard |
| `RRFS` | 1 | Reject remote frames, extended |
| `ANFE` | 3:2 | Accept non-matching extended frames: 0 filter, 1 FIFO 0, 2 FIFO 1, 3 reject |
| `ANFS` | 5:4 | Accept non-matching standard frames, same encoding |
| `F1OM` | 8 | FIFO 1 operation: 0 blocking, 1 overwrite |
| `F0OM` | 9 | FIFO 0 operation: 0 blocking, 1 overwrite |
| `LSS` | 20:16 | Standard filter list size, in elements |
| `LSE` | 27:24 | Extended filter list size, in elements |

`LSS` and `LSE` must match the space reserved in the message RAM. Setting
`LSS` to 28 uses the whole standard region; setting it to 29 makes the
controller read one element past the region, which lands in the extended
filter list. A blocking FIFO stops accepting new frames when full and sets the
lost-frame flag in `RXF0S`; an overwriting FIFO discards the oldest element.
Neither is free: a blocking FIFO back-pressures the bus through the
acknowledge delay, and an overwriting FIFO loses the frame that the consumer
was about to read. The choice belongs in the timing analysis, not in the
bring-up.

`XIDAM` masks the extended identifier before comparison. Bits 28:0 of the
register are ANDed with the received identifier; a mask of `0x1FFF_FFFF`
compares all 29 bits, and a smaller mask makes a group of identifiers match
one filter element. `HPMS` reports the filter index and message storage index
of the frame that matched a filter configured for priority. It is read after
the high-priority interrupt, not polled.

### Interrupts and error state

`IR` flags are edge-sensitive and write-one-to-clear. `IE` enables the same
bits, and `ILS` routes each flag to interrupt line 0 or 1. The flags a
production driver uses are:

| Bit | Flag | Event |
|--:|:--|:--|
| 0 | `RF0N` | Rx FIFO 0 new message |
| 1 | `RF0F` | Rx FIFO 0 full |
| 2 | `RF0L` | Rx FIFO 0 message lost |
| 3 | `RF1N` | Rx FIFO 1 new message |
| 4 | `RF1F` | Rx FIFO 1 full |
| 5 | `RF1L` | Rx FIFO 1 message lost |
| 6 | `HPM` | High-priority message |
| 7 | `TC` | Transmission completed |
| 8 | `TCF` | Transmission cancellation finished |
| 9 | `TFE` | Tx FIFO empty |
| 10 | `TEFN` | Tx event FIFO new element |
| 14 | `MRAF` | Message RAM access failure |
| 15 | `TOO` | Timeout occurred |
| 16 | `ELO` | Error logging overflow |
| 17 | `EP` | Error passive |
| 18 | `EW` | Error warning |
| 19 | `BO` | Bus-off |
| 20 | `WDI` | RAM watchdog interrupt |
| 21 | `PEA` | Protocol error in arbitration phase |
| 22 | `PED` | Protocol error in data phase |
| 23 | `ARA` | Access to reserved address |

A handler that reads `IR` once and then clears only the bits it recognised
leaves the others pending forever; the flag is cleared by writing the same
mask back. A handler that writes `0xFFFF_FFFF` loses the distinction between a
new frame and a lost frame that arrived between the read and the write.

`PSR` reports the protocol state. `LEC` in bits 2:0 is the last error code:
0 none, 1 stuff, 2 form, 3 acknowledge, 4 bit 1, 5 bit 0, 6 CRC, 7 no change.
`ACT` in bits 4:3 is 0 synchronising, 1 idle, 2 receiver, 3 transmitter. `EP`
is error passive, `EW` is error warning, and `BO` is bus-off. `DLEC` in bits
10:8 is the data-phase equivalent of `LEC`. `ECR` holds the transmit error
counter in bits 7:0 and the receive error counter in bits 14:8. The counters
are the evidence a fault-confinement chapter needs: a node that reaches 128
sets `EW`, a node that reaches 256 sets `EP`, and a transmit counter that
passes 255 drives the node bus-off.

### Initialisation sequence

The order below is the one the driver in Chapter 12 implements. Each step
waits for a read-back, and each wait has a bound.

1. Enable the FDCAN kernel clock and the register interface clock.
2. Release the instance from reset and wait for `CREL` to read a nonzero
   release value.
3. Set `CCCR.INIT`, wait for `INIT` to read one.
4. Set `CCCR.CCE`.
5. Write `NBTP` and, for CAN FD, `DBTP` and `TDCR`.
6. Partition the message RAM and write the start addresses into `RXGFC` and
   `TXBC`.
7. Write the filter elements and set `LSS` and `LSE` to the counts actually
   programmed.
8. Configure `RXGFC` acceptance of non-matching frames, FIFO operation, and
   remote-frame handling.
9. Clear `CCCR.CCE`, clear `CCCR.INIT`, and wait for normal mode.
10. Enable the interrupt flags in `IE`, route them in `ILS`, and enable the
    lines in `ILE`.
11. Only then allow the application to request a transmission.

A driver that enables interrupts before step 9 receives a storm of flags from
the initialisation itself, because the controller sets status flags while it
is configuring. A driver that skips step 7's count update has filters in RAM
that the controller never scans.

### Invariants and pitfalls

The message-RAM base is not part of the register block. It comes from the
device memory map, it is shared by all instances, and its per-instance split
is fixed at `0x350` bytes only for the default partition. A wrong base does not
fault; it corrupts another peripheral's memory or another instance's filters.

The start-address fields are word addresses. A byte offset written without
shifting right by two points four times too far. The failure is silent because
the controller happily reads whatever is at the address it was given.

`CCCR` writes are ignored outside initialisation. Bit timing, filter counts,
and buffer configuration must be written with `INIT` and `CCE` set. The
read-back check is the only way to know the write landed.

`TXBAR` arms a buffer. Writing the identifier or the data after the request
bit is set races the transmitter. The header and payload are written first,
then the request bit, then the event FIFO is read to confirm transmission.

The RAM watchdog (`RWD`) is not a bus watchdog. It detects a missing READY
signal from the message-RAM arbiter, which is a hardware fault, not a lost
frame. A driver that treats `WDI` as a receive timeout will reset the
controller for a condition the controller did not cause.

### CMSIS cross-reference

| CMSIS expression | Architectural address | This appendix |
|:--|:--|:--|
| `FDCAN1` | `0x4000_6400` | Instances, bases, and clocking |
| `FDCAN2` | `0x4000_6800` | Instances, bases, and clocking |
| `FDCAN3` | `0x4000_6C00` | Instances, bases, and clocking |
| `FDCAN1->NBTP` | `0x4000_641C` | Bit timing |
| `FDCAN1->DBTP` | `0x4000_640C` | Bit timing |
| `FDCAN1->CCCR` | `0x4000_6418` | Operating modes |
| `FDCAN1->RXGFC` | `0x4000_6480` | Acceptance filters |
| `FDCAN1->IR` | `0x4000_6450` | Interrupts and error state |
| `FDCAN1->ECR` | `0x4000_6440` | Interrupts and error state |
| `FDCAN1->TXBAR` | `0x4000_64CC` | Register block |

::: {.pitfall title="Message RAM aliasing"}
The message RAM is not part of the CAN register block. Its base address comes
from the chip's memory map, and a wrong offset silently corrupts filters or
FIFO elements. On the STM32G4 the base is `0x4000_A400`, and the three
instances are spaced `0x350` bytes apart. Check the reference manual for the
exact base on any other part before reusing this map.
:::