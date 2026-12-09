# Appendices

::: {.partintro title="About the Appendices"}
The appendices hold the material that is useful across volumes: the Cortex-M
register map, the STM32 FDCAN message-RAM map, and the worked solutions.
:::

```{=latex}
\appendix
```

## Appendix A — Cortex-M Registers

Every Cortex-M profile defines a private peripheral bus (PPB) at
`0xE000_0000`. The core's control, interrupt, timer, trace, and protection
registers live there, at addresses that do not move between vendors. A
STM32G4, an nRF52, and an LPC55 all place the NVIC enable register at
`0xE000_E100`. This appendix is the map the chapters refer to when they say
"the architectural address": it is the address the ARM manual specifies, not
the address a vendor header may alias it to.

Three conventions apply to every register below. First, all registers are
32-bit and must be accessed with 32-bit loads and stores; a byte write to a
word register is not guaranteed to merge correctly and is a MISRA violation
in this book's code. Second, the PPB is privileged except where a register
explicitly says otherwise, so an unprivileged task that touches it faults.
Third, the map is not cacheable or bufferable, but the core pipeline and the
write buffer still reorder observations unless a barrier says otherwise. The
`DSB` and `ISB` sequences in the boot chapter exist because a register write
is not complete when the store instruction retires.

### System control block

The system control block (SCB) is the core's configuration and fault panel. It
starts at `0xE000_ED00`; the offsets below are fixed by the architecture.

| Register | Address | Width | Purpose |
|:--|:--|:--|:--|
| `CPUID` | `0xE000_ED00` | 32 | Part number, variant, revision |
| `ICSR` | `0xE000_ED04` | 32 | Pending exceptions and active vector |
| `VTOR` | `0xE000_ED08` | 32 | Vector table base offset |
| `AIRCR` | `0xE000_ED0C` | 32 | Priority grouping and system reset |
| `SCR` | `0xE000_ED10` | 32 | Sleep and event behaviour |
| `CCR` | `0xE000_ED14` | 32 | Trap and stack alignment control |
| `SHPR1` | `0xE000_ED18` | 32 | Priorities for exceptions 4–7 |
| `SHPR2` | `0xE000_ED1C` | 32 | Priorities for exceptions 8–11 |
| `SHPR3` | `0xE000_ED20` | 32 | Priorities for exceptions 12–15 |
| `SHCSR` | `0xE000_ED24` | 32 | System handler control and state |
| `CFSR` | `0xE000_ED28` | 32 | Configurable fault status |
| `HFSR` | `0xE000_ED2C` | 32 | HardFault status |
| `DFSR` | `0xE000_ED30` | 32 | Debug fault status |
| `MMFAR` | `0xE000_ED34` | 32 | MemManage fault address |
| `BFAR` | `0xE000_ED38` | 32 | BusFault address |
| `AFSR` | `0xE000_ED3C` | 32 | Auxiliary fault status |

`VTOR` holds the base of the vector table and must be aligned to the table
size, at least 128 bytes. The boot chapter uses it to move the table from
flash to SRAM during a firmware update. The write must be followed by a
`DSB` and an `ISB`, because the core may have prefetched a vector from the old
base.

`AIRCR` is write-keyed: bits 31:16 must contain `0x05FA` or the write is
ignored. Bits 10:8 select the priority grouping, bit 2 requests a system
reset, and bit 0 requests a local vector reset. The key is not security; it
exists to stop a stray store from resetting the device.

`SCR` controls sleep entry. `SLEEPONEXIT` (bit 1) makes the core sleep when
the last active exception returns to thread mode, `SLEEPDEEP` (bit 2) selects
deep sleep, and `SEVONPEND` (bit 4) makes a pending exception wake the core
even when that exception is disabled. A firmware that enables `SEVONPEND`
and forgets it will wake on every interrupt, including ones it deliberately
masked.

`CCR` controls traps. `UNALIGN_TRP` (bit 3) turns unaligned accesses into a
UsageFault, `DIV_0_TRP` (bit 4) turns integer division by zero into a
UsageFault, and `STKALIGN` (bit 9) selects the eight-byte stack alignment used
by the exception entry. Production firmware sets `STKALIGN` and normally
leaves the traps on during development, then decides deliberately whether to
keep them in release.

### NVIC registers

The nested vectored interrupt controller (NVIC) occupies `0xE000_E100` through
`0xE000_E4FF`. Its registers are arrays: one bit or one byte per interrupt
request line, packed 32 lines per word.

| Register | Address | Access | Purpose |
|:--|:--|:--|:--|
| `ISER[n]` | `0xE000_E100 + 4n` | RW | Set-enable IRQ `32n`…`32n+31` |
| `ICER[n]` | `0xE000_E180 + 4n` | RW | Clear-enable IRQ `32n`…`32n+31` |
| `ISPR[n]` | `0xE000_E200 + 4n` | RW | Set-pending IRQ `32n`…`32n+31` |
| `ICPR[n]` | `0xE000_E280 + 4n` | RW | Clear-pending IRQ `32n`…`32n+31` |
| `IABR[n]` | `0xE000_E300 + 4n` | RO | Active state of IRQ `32n`…`32n+31` |
| `IPR[n]` | `0xE000_E400 + 4n` | RW | Four priority bytes, IRQ `4n`…`4n+3` |
| `STIR` | `0xE000_EF00` | WO | Software-triggered interrupt |

The set/clear pairs are write-one-to-act. Writing a zero to `ISER` does
nothing; writing a one to `ICER` disables the line. Code that reads
`ISER`, modifies the word, and writes it back is correct only if no other
context changes the same word between the read and the write. The enable and
disable sequences in Chapter 3 therefore use the set/clear registers directly,
with a `DSB` after the store and an `ISB` before the next instruction that
depends on the new state.

A pending bit can be set by software even when the line is disabled. That is
the mechanism behind a deferred interrupt: the handler sets the bit for a
lower-priority line, and the NVIC takes it as soon as the current handler
returns. Clearing a pending bit with `ICPR` is the only way to cancel work
that has been queued but not yet acknowledged; disabling the line alone
leaves the bit set and the interrupt fires the moment the line is enabled
again.

Each priority byte implements only the upper bits. A part with four
implemented priority bits reads back the low four bits as zero, so the
usable priorities are `0x00`, `0x10`, `0x20`, …, `0xF0`. Code that writes
`0x0F` and reads back `0xF0` has not found a bug in the NVIC; it has found the
implemented width. The number of implemented bits is discoverable by writing
`0xFF` and reading the byte back, and a portable initialisation routine does
exactly that before it assigns priorities.

### Priority grouping

`AIRCR.PRIGROUP` splits each 8-bit priority field into a group priority and a
subpriority. The group priority decides preemption; the subpriority only
orders interrupts that are already pending at the same group level.

| `PRIGROUP` | Group bits | Subpriority bits | Preemption granularity |
|:--|--:|--:|:--|
| 0 | 7 | 0 | Every priority level preempts every other |
| 1 | 6 | 1 | Two sublevels share a preemption level |
| 2 | 5 | 2 | Four sublevels share a preemption level |
| 3 | 4 | 3 | Eight sublevels share a preemption level |
| 4 | 3 | 4 | Sixteen sublevels share a preemption level |
| 5 | 2 | 5 | Thirty-two sublevels share a preemption level |
| 6 | 1 | 6 | Sixty-four sublevels share a preemption level |
| 7 | 0 | 7 | No preemption; strict arrival order |

The counts assume eight implemented priority bits. On a part with four
implemented bits, the same table applies after shifting the written byte right
by four. The grouping is global: changing `PRIGROUP` at run time reinterprets
every priority already programmed, so it is a boot-time decision. Chapter 8's
response-time analysis assumes grouping 0 unless it states otherwise, because
that is the only setting where the numeric priority is also the preemption
order.

### SysTick

SysTick is the 24-bit down-counter the RTOS chapters use as the kernel tick.
It is part of the core, so it is available on every Cortex-M part without a
vendor timer.

| Register | Address | Purpose |
|:--|:--|:--|
| `CTRL` | `0xE000_E010` | Enable, tick interrupt, clock source, count flag |
| `LOAD` | `0xE000_E014` | Reload value, 24 bits |
| `VAL` | `0xE000_E018` | Current value; any write clears it |
| `CALIB` | `0xE000_E01C` | Ten-millisecond calibration and reference flags |

`CTRL.ENABLE` is bit 0, `TICKINT` is bit 1, `CLKSOURCE` is bit 2, and
`COUNTFLAG` is bit 16. `COUNTFLAG` reads as one after the counter reaches zero
and clears when read, which makes it a convenient polled delay source without
an interrupt. `LOAD` is 24 bits; writing `0x0100_0000` truncates to zero and
stops the counter. The maximum reload is `0x00FF_FFFF`.

`CALIB.TENMS` gives the number of reference-clock ticks in 10 ms, `SKEW` says
whether that value is exact, and `NOREF` says whether no separate reference
clock is available. Firmware that derives a millisecond from `TENMS` must
honour `SKEW`; firmware that derives it from the CPU clock must not read
`CALIB` at all, because the field describes the reference oscillator, not the
processor clock.

### DWT and cycle accounting

The data watchpoint and trace unit (DWT) provides the cycle counter used for
WCET measurement and the watchpoints used to catch a buffer overrun in
hardware.

| Register | Address | Purpose |
|:--|:--|:--|
| `CTRL` | `0xE000_1000` | Enable the cycle counter and counters |
| `CYCCNT` | `0xE000_1004` | Free-running 32-bit cycle counter |
| `CPICNT` | `0xE000_1008` | Cycles lost to multi-cycle instructions |
| `EXCCNT` | `0xE000_100C` | Cycles spent in exception entry and exit |
| `SLEEPCNT` | `0xE000_1010` | Sleep cycles |
| `LSUCNT` | `0xE000_1014` | Load/store extra cycles |
| `FOLDCNT` | `0xE000_1018` | Folded instruction cycles |
| `PCSR` | `0xE000_101C` | Program counter sample |
| `COMP0` | `0xE000_1020` | Watchpoint comparator 0 |
| `MASK0` | `0xE000_1024` | Watchpoint mask 0 |
| `FUNCTION0` | `0xE000_1028` | Watchpoint action 0 |

`DWT->CTRL.CYCCNTENA` is bit 0. The DWT is disabled out of reset and also
gated by `DEMCR.TRCENA`; a program that writes `CYCCNTENA` without setting the
trace enable bit sees a counter that never moves. `CYCCNT` wraps at
\(2^{32}\), so a measurement longer than 25 seconds at 170 MHz must
accumulate the wrap count or use a slower timebase. Chapter 8 takes the wrap
into account in its WCET harness.

The watchpoint comparators are the cheapest way to find the exact store that
corrupts a variable. `COMP0` holds the address, `MASK0` selects which address
bits are compared, and `FUNCTION0` selects whether to halt, emit an event, or
both. A watchpoint on a `volatile` flag catches a write from an interrupt
handler that the source-level review missed.

### Memory protection unit

The MPU is optional on Cortex-M0 and M0+, and present on the M3, M4, M7, M33,
and most industrial M23 parts. Its register block sits just above the SCB.

| Register | Address | Purpose |
|:--|:--|:--|
| `TYPE` | `0xE000_ED90` | Region count and unified/separate flag |
| `CTRL` | `0xE000_ED94` | Enable, background map, fault in hard fault |
| `RNR` | `0xE000_ED98` | Region number selector |
| `RBAR` | `0xE000_ED9C` | Region base address |
| `RASR` | `0xE000_EDA0` | Region size, attributes, access |

`CTRL.ENABLE` is bit 0, `HFNMIENA` is bit 1 (keep the MPU active in HardFault
and NMI), and `PRIVDEFENA` is bit 2 (privileged code keeps the default map for
regions it has not configured). Production firmware sets `PRIVDEFENA` only
during bring-up; a safety case generally wants an explicit region for every
address the software may touch.

`RBAR` holds the base in bits 31:5, a valid bit 4, and the region number in
bits 3:0 when the alias registers are used. `RASR` holds `ENABLE` in bit 0,
`SIZE` in bits 5:1, the subregion disable mask in bits 15:8, `B`, `C`, `S`,
and `TEX` in bits 18:16 and 21:19, `AP` in bits 26:24, and `XN` in bit 28.
The size field encodes the region as \(2^{N+1}\) bytes:

| `SIZE` | Region size | `SIZE` | Region size |
|--:|--:|--:|--:|
| 4 | 32 B | 16 | 128 KiB |
| 5 | 64 B | 17 | 256 KiB |
| 6 | 128 B | 18 | 512 KiB |
| 7 | 256 B | 19 | 1 MiB |
| 8 | 512 B | 20 | 2 MiB |
| 9 | 1 KiB | 21 | 4 MiB |
| 10 | 2 KiB | 22 | 8 MiB |
| 11 | 4 KiB | 23 | 16 MiB |
| 12 | 8 KiB | 24 | 32 MiB |
| 13 | 16 KiB | 25 | 64 MiB |
| 14 | 32 KiB | 26 | 128 MiB |
| 15 | 64 KiB | 27 | 256 MiB |

A region must be aligned to its own size; a 4 KiB region based at
`0x2000_0800` is silently rounded down, and the configured region no longer
covers the buffer the programmer intended. `XN` marks a region
execute-never, which is how a data-only SRAM region stops a wild branch from
executing whatever bytes happen to be there.

### Floating point and lazy stacking

The FPU is enabled through the coprocessor access control register at
`0xE000_ED88`. `CPACR.CP10` and `CPACR.CP11` occupy bits 23:20; writing `0xF`
in those bits grants full access to the floating-point unit. The reset value
is zero, so the first floating-point instruction after reset faults with
`NOCP` until the access is granted.

| Register | Address | Purpose |
|:--|:--|:--|
| `CPACR` | `0xE000_ED88` | Coprocessor 10/11 access |
| `FPCCR` | `0xE000_EF34` | Lazy stacking and context control |
| `FPCAR` | `0xE000_EF38` | Address of the lazy-stacked context |
| `FPDSCR` | `0xE000_EF3C` | Default floating-point status |
| `MVFR0` | `0xE000_EF40` | FPU feature register 0 |
| `MVFR1` | `0xE000_EF44` | FPU feature register 1 |

`FPCCR.LSPEN` (bit 30) and `ASPEN` (bit 31) enable lazy stacking. With lazy
stacking on, exception entry reserves space for the floating-point context
but does not copy the registers unless the handler executes a floating-point
instruction. This keeps interrupt latency low for integer-only handlers, at
the cost of a longer worst-case entry when the handler does touch the FPU. A
real-time analysis that quotes the fast entry number while the handler uses
`float` is measuring the wrong path; Chapter 8 treats the lazy-stacking case
as part of the handler's execution time.

### Fault status registers

`CFSR` is three status bytes in one word. The low byte is the MemManage
status, the middle byte is the BusFault status, and the high halfword is the
UsageFault status.

| Bit | Field | Meaning |
|--:|:--|:--|
| 0 | `IACCVIOL` | Instruction access violation |
| 1 | `DACCVIOL` | Data access violation |
| 3 | `MUNSTKERR` | MemManage fault during unstacking |
| 4 | `MSTKERR` | MemManage fault during stacking |
| 5 | `MLSTKERR` | MemManage fault during lazy stacking |
| 7 | `MMARVALID` | `MMFAR` holds a valid address |
| 8 | `IBUSERR` | Instruction bus error |
| 9 | `PRECISERR` | Precise data bus error |
| 10 | `IMPRECISERR` | Imprecise data bus error |
| 11 | `UNSTKERR` | BusFault during unstacking |
| 12 | `STKERR` | BusFault during stacking |
| 13 | `LSTKERR` | BusFault during lazy stacking |
| 15 | `BFARVALID` | `BFAR` holds a valid address |
| 16 | `UNDEFINSTR` | Undefined instruction |
| 17 | `INVSTATE` | Invalid EPSR state (for example, Thumb bit clear) |
| 18 | `INVPC` | Invalid program counter on exception return |
| 19 | `NOCP` | Coprocessor access denied |
| 20 | `STKOF` | Stack overflow |
| 24 | `UNALIGNED` | Unaligned access when trapping is enabled |
| 25 | `DIVBYZERO` | Integer division by zero when trapping is enabled |

`HFSR` records faults that escalated to HardFault. `VECTTBL` (bit 1) means a
bus fault occurred during vector fetch, usually a wrong `VTOR`. `FORCED` (bit
30) means the fault was escalated from a configurable fault, so the real
cause is in `CFSR`. `DEBUGEVT` (bit 31) means a debug event was treated as a
fault.

`DFSR` records debug events: `HALTED` (bit 0), `BKPT` (bit 1), `DWTTRAP`
(bit 2), `VCATCH` (bit 3), and `EXTERNAL` (bit 4). A watchdog reset that
arrives while a debugger is halted sets `HALTED` and explains why the device
did not run.

A worked decode: suppose the fault handler reads `CFSR = 0x0000_8200`. The
low byte is zero, so no MemManage condition. Bit 9 is set, so `PRECISERR`:
a precise data bus access failed. Bit 15 is set, so `BFAR` is valid; reading
`BFAR` yields the address that faulted. The fix is at that address, not in
the handler. If instead `CFSR = 0x0200_0000`, bit 25 is set and the cause is
an integer division by zero with `CCR.DIV_0_TRP` enabled; the handler should
record the PC from the stacked frame and return to a safe state, because the
faulting instruction cannot be resumed.

### CoreDebug and trace enable

The CoreDebug block is the debugger's door into the core. It sits at
`0xE000_EDF0` and is normally accessed only by a debug probe, but firmware
uses `DEMCR` to enable the DWT and ITM.

| Register | Address | Purpose |
|:--|:--|:--|
| `DHCSR` | `0xE000_EDF0` | Debug halt, step, and status |
| `DCRSR` | `0xE000_EDF4` | Core register selector |
| `DCRDR` | `0xE000_EDF8` | Core register data |
| `DEMCR` | `0xE000_EDFC` | Vector catch and trace enable |

`DHCSR` is write-keyed like `AIRCR`: bits 31:16 must contain `0xA05F`. The
`C_DEBUGEN` bit 0 enables debug, `C_HALT` bit 1 halts the core, and `C_STEP`
bit 2 single-steps. The status bits report `S_HALT`, `S_SLEEP`, `S_LOCKUP`,
and `S_REGRDY`. A self-hosted debug monitor that writes `DHCSR` without the
key appears to succeed at the store and changes nothing.

`DEMCR.TRCENA` is bit 24. It gates the DWT and ITM, and it is the bit that
must be set before `DWT->CTRL.CYCCNTENA` has any effect. The vector-catch bits
`VC_HARDERR` (bit 10), `VC_BUSERR` (bit 8), `VC_MMERR` (bit 4), and
`VC_CORERESET` (bit 0) make the core halt at the first fault instead of
running into a handler that may mask the cause. They are development aids,
not production settings.

### Access rules and a safe sequence

The PPB tolerates ordinary loads and stores, but the surrounding pipeline does
not guarantee ordering. The following sequence is the one the chapters use
when a core register change must be visible before the next instruction:

1. Write the register with a single 32-bit store.
2. Execute `DSB` so the write completes on the bus.
3. Execute `ISB` so the pipeline refetches and observes the new state.
4. Only then enable the interrupt or branch to the code that depends on it.

For a vector-table move, the sequence is `VTOR = base; DSB; ISB;` and the
interrupts that could fire from the old table are disabled across the move.
For an NVIC enable, the sequence is `ISER[n] = mask; DSB; ISB;`. For a
priority change, the write to `IPR` is followed by `DSB`; an `ISB` is not
required because the priority is read by the hardware at arbitration, not by
the instruction pipeline.

The PPB is also the place where a memory-protection fault can be *caused* by
the handler itself: if the MPU does not grant the handler access to the SCB,
the attempt to read `CFSR` faults again and the device lockups. A production
MPU map grants privileged read-write access to `0xE000_0000`–`0xE000_FFFF` and
nothing else in the PPB, and it leaves the fault registers readable from the
handler that needs them.

| CMSIS name | Architectural address | Appendix table |
|:--|:--|:--|
| `SCB->VTOR` | `0xE000_ED08` | System control block |
| `SCB->AIRCR` | `0xE000_ED0C` | System control block |
| `SCB->CFSR` | `0xE000_ED28` | Fault status registers |
| `NVIC->ISER[0]` | `0xE000_E100` | NVIC registers |
| `NVIC->IP[0]` | `0xE000_E400` | NVIC registers |
| `SysTick->CTRL` | `0xE000_E010` | SysTick |
| `DWT->CYCCNT` | `0xE000_1004` | DWT and cycle accounting |
| `MPU->RASR` | `0xE000_EDA0` | Memory protection unit |
| `FPU->FPCCR` | `0xE000_EF34` | Floating point and lazy stacking |
| `CoreDebug->DEMCR` | `0xE000_EDFC` | CoreDebug and trace enable |

::: {.note title="Reading the tables"}
Addresses are the architectural addresses from the ARMv7-M manual. The vendor
may alias them; Chapter 1 explains how the linker script maps the aliases, and
Chapter 3 uses the NVIC map to bound interrupt latency.
:::