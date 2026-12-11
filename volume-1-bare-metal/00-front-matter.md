# Volume I — Bare Metal Foundations

::: {.partintro title="About Volume I"}
Volume I establishes the machine-level contract the rest of the series depends
on: startup code that consumes only linker-resolved addresses, a C++20 subset with
no hidden runtime, bounded exception entry, ordered DMA, analysable timer and
field-I/O loops, and a watchdog that fails toward a defined safe state. It is
deliberately narrow: one Cortex-M4F reference part, one little-endian map, one
vector-table discipline, and one rule that the linker script and startup own every
code and data address. Volumes II and III treat it as settled.
:::

### Series preface

Most embedded books start with a blinking LED and stop before the questions that
decide whether a product ships. This series starts with the two words read at
reset and ends when a signed image has crossed an ISO-TP link. Each chapter adds a
mechanism the next assumes; no result is accepted without derivation or
measurement.

Three readers meet at the same boundary. A firmware engineer owns the reset path,
vector table, and flashing procedure. A controls engineer owns the loop from
sensor reading to motor current. An automotive or industrial engineer owns the
network and the safety case that says the connection fails in a defined way. All
three need a deterministic machine, a diagnosable failure path, and evidence for
both.

The book assumes C and a debugger, not a C++ expert; it teaches the C++20 subset
that compiles to the instructions a careful C implementation would emit. No RTOS
or CAN experience is assumed. Comfort with pointers, hexadecimal addresses, and
interrupts between any two instructions is enough; the mathematics is derived
step by step.

Volume I, Chapters 1 through 6, builds the machine contract. Volume II, Chapters 7
through 10, turns it into a fixed-priority kernel and proves its deadlines.
Volume III, Chapters 11 through 17, carries the kernel onto the bus, from the
differential pair to J1939, CANopen, and a secure bootloader. Numbers are
continuous across volumes. Read in order first; afterward use the index and
appendices.

*Industrial* is not a synonym for rugged. A waterproof connector can still sit on
firmware that misses a twenty-millisecond stop. Here industrial means four
inspectable properties:

- **Determinism.** A worst case, not an average, with the clock, prescaler,
  rounding rule, and measurement that confirmed it.
- **Diagnosability.** A failure leaves evidence: an error value, fault log,
  progress bitmap, bus-off counter, or reset cause.
- **Fault containment.** A failed task, node, or image cannot take the machine
  with it; the watchdog, MPU, gatekeeper, and dual-bank bootloader are
  containment mechanisms.
- **Evidence.** A claim is backed by a host test that fails when the invariant
  breaks, a response-time bound, a DWT cycle count, a trace, or a MISRA deviation
  with a rationale.

Determinism without diagnosis fails silently; diagnosis without containment fails
loudly and takes the plant with it. The four properties are the questions an
auditor asks, and the reason every chapter ends with a test.

Every production listing compiles. It is copied from `code/include` or
`code/tests` and passes the warning set in Verification with `-Werror`,
`-fno-exceptions`, and `-fno-rtti`. If a chapter shows an API, it exists; if it
shows a test, it runs. The prose may introduce an idea first, but the listing is
the source of truth.

#### Series map

The table is the complete path: the volume column gives reading order, the scope
column the mechanism each chapter proves. Appendix A holds the Cortex-M
registers, Appendix B the STM32 FDCAN message RAM, Appendix C the worked
solutions.

| Ch | Volume | Chapter | Scope |
|:--|:--|:--|:--|
| 1 | I | Boot Sequence & Linker Scripts | Reset vector, `.data`/`.bss` relocation, vector-table publication, FPU enable, boot budget |
| 2 | I | Zero-Overhead C++20 | `constexpr` register maps, concepts, CRTP, placement construction, binary audit for runtime helpers |
| 3 | I | Exceptions, NVIC Latency | Exception entry, priority grouping, tail-chaining, fault decoding, measured NVIC latency |
| 4 | I | DMA Memory Ordering | DMA descriptors, double buffering, acquire/release barriers, cache ownership on Cortex-M7 |
| 5 | I | Timers, Field I/O, PID | PWM timers, dead time, field input, fixed-point PID, control-loop timing budget |
| 6 | I | Bare-Metal Patterns & Watchdogs | Hierarchical state machines, windowed watchdog, progress bitmap, fault log, safe-state entry |
| 7 | II | Kernel Context Switch | MSP/PSP switching, exception return, context frame, TCB layout, scheduler lists |
| 8 | II | Scheduling, WCET, RTA | Fixed-priority scheduling, WCET measurement, response-time analysis, priority-ceiling mutexes |
| 9 | II | Synchronization, Zero-Copy Pools | Static block pools, zero-copy queues, priority inheritance, bounded synchronization |
| 10 | II | Functional Safety & MISRA | Safety states, supervisor, plausibility voting, MISRA conformance, safety case |
| 11 | III | CAN Physical Bit Timing | Transceiver physics, termination, propagation, sample point, SJW, bit-timing calculation |
| 12 | III | CAN FD, M_CAN Controller | M_CAN message RAM, acceptance filters, classic and FD frames, BRS, FDCAN driver |
| 13 | III | Fault Confinement, Gatekeeper | TEC/REC, error-active/passive, bus-off, Tx mailbox arbitration, gatekeeper recovery |
| 14 | III | DBC, Serialization, Codegen | DBC signals, Intel/Motorola packing, scaling, saturation, generated codecs |
| 15 | III | SAE J1939 Stack | PGN decomposition, address claim, BAM/RTS-CTS, J1939 diagnostic messages |
| 16 | III | CANopen, CiA 301 | Object dictionary, NMT states, PDO mapping, SDO transfer, CiA 301 conformance |
| 17 | III | ISO-TP, Secure Bootloader | ISO-TP segmentation, image header, dual-bank update, signature verification, rollback |

### Notation and units

One symbol, one quantity. A chapter may add a local symbol if its variable table
defines it, but a locked symbol is never reused. Units are SI; a dimensionless
ratio is marked 1, not left blank.

Two entries share \(R_i\): input resistance in an electrical section, worst-case
response time in scheduling. Unit and variable table disambiguate; a chapter
needing both renames one locally.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(f_{\text{CAN}}\) | CAN bit rate | bit/s |
| \(t_q\) | CAN time quantum | s |
| \(N_{\text{SYNC}}\) | synchronisation segment length | \(t_q\) |
| \(N_{\text{PROP}}\) | propagation segment length | \(t_q\) |
| \(N_{\text{PHASE1}}\) | phase buffer segment 1 length | \(t_q\) |
| \(N_{\text{PHASE2}}\) | phase buffer segment 2 length | \(t_q\) |
| \(\text{SJW}\) | synchronisation jump width | \(t_q\) |
| \(\Delta f\) | relative oscillator frequency tolerance | 1 |
| \(\text{TEC}\) | CAN transmit error counter | count |
| \(\text{REC}\) | CAN receive error counter | count |
| \(U_{\text{RMS}}\) | RMS voltage | V |
| \(R_i\) | input resistance | Ω |
| \(V_{\text{diff}}\) | differential bus voltage \(V_{\text{CAN\_H}}-V_{\text{CAN\_L}}\) | V |
| \(R_{\text{term}}\) | bus termination resistance | Ω |
| \(C_i\) | worst-case execution time of task \(i\) | s |
| \(T_i\) | release period of task \(i\) | s |
| \(D_i\) | relative deadline of task \(i\) | s |
| \(R_i\) | worst-case response time of task \(i\) (scheduling context) | s |
| \(B_i\) | blocking time of task \(i\) | s |
| \(hp(i)\) | set of tasks with priority higher than \(i\) | set |
| \(P_i\) | priority of task \(i\) | rank |
| \(Q_{m.n}\) | fixed-point value with \(m\) integer and \(n\) fractional bits | 1 |

Code conventions are part of the notation: the namespace, scalar aliases, and
error type are enough to read any listing.

| Concern | Convention |
|:--|:--|
| Namespaces | `embedded::hal`, `embedded::can`, `embedded::rtos`, `embedded::proto::dbc`, `embedded::proto::j1939`, `embedded::proto::canopen`, `embedded::proto::isotp`, `embedded::boot`; at most two levels below `embedded`, dependencies pointing downward |
| Scalars | `u8`, `u16`, `u32`, `u64`, `i8`, `i16`, `i32`, `i64`, `usize`; no bare `int`, `unsigned`, or `uint32_t` in a public API |
| Errors | `Expected<T, E>` or `Expected<void, E>`; `Unexpected<E>` and `unexpected()`; `[[nodiscard]]` on producers |
| Functions | `snake_case`, including `run()`, `valid()`, `read()`, `write()` |
| Types | `PascalCase`, including `Frame`, `BitTiming`, `BootConfig`, `SpscRingBuffer` |
| Constants | `kPascalCase`, including `kMaxPayload`, `kVectorAlignment`, `kInvalidTask` |
| Storage | `std::array` for owned fixed capacity, `std::span` for a non-owning view; no heap after startup |
| Language | C++20 freestanding subset; no exceptions, no RTTI, no virtual dispatch in a hot path |
| Registers | `Register<Address, Width>` and `Field<RegisterType, Mask, Shift>`; a field is a mask and a shift, never a C++ bit-field |
| Headers | Header-only, self-contained, `#pragma once`; no macro beyond an include guard or a HAL platform selection |

`Expected<T, E>` is the only error channel. A fallible operation returns a value
or an error; it never throws or sets a global code. `value()` and `error()` are
preconditions, producers are `[[nodiscard]]`, and the type is a discriminated
union of trivially copyable members. An interrupt handler may construct and return
one, but may not block, allocate, or log.

Storage is fixed at compile time. `std::array` and `std::span` name capacity and
view; tasks, queues, pools, frames, and reassembly buffers have compile-time
bounds. No heap exists after startup and no allocation occurs in the interrupt
path. A dynamic structure is rebuilt as a fixed-capacity one.

`Register<Address, Width>` and `Field<RegisterType, Mask, Shift>` are the only
place a compile-time integer becomes a pointer. A field is a mask and shift, never
a C++ bit-field: bit-field layout is implementation-defined, and a volatile
bit-field read is not a single access. Read-modify-write is used only where the
register permits it.

Headers are header-only and self-contained; they compile as the only project
header and add no global state beyond `inline constexpr` constants. Macros are
limited to `#pragma once`, vendor-header guards, and HAL platform selection.

### The Cortex-M memory architecture

ARMv7E-M defines a 4 GiB byte-addressed space, divided into architectural regions
with default attributes. The vendor maps memories and peripherals into apertures
inside them. Keep the layers separate: the region says what the core may do to an
address; the aperture says what answers on the STM32G474RE. Treating a reserved
range as usable memory is the classic error.

#### The 4 GiB map

The code region, `0x0000_0000` through `0x1FFF_FFFF`, is 512 MiB. It contains the
boot alias at `0x0000_0000`, the CCM aperture at `0x1000_0000`, and application
flash at `0x0800_0000`. The core fetches reset words 0 and 1 through the alias;
the STM32G4 maps it to flash, system memory, or SRAM per the boot option. The
application is linked at `0x0800_0000`. Both reach the same bytes normally, but
only the linked address survives a boot-option change. Naming the alias describes
the boot pins, not the image.

CCM is 32 KiB of CPU-private SRAM at `0x1000_0000`, inside the architectural code
region. Its default attributes are Normal, cacheable, and executable; its
practical property is exclusivity. DMA cannot reach it. Chapter 4 puts DMA buffers
in the 128 KiB SRAM at `0x2000_0000`.

SRAM starts at `0x2000_0000`; 128 KiB is populated of a 512 MiB region. The
peripheral region starts at `0x4000_0000`, with APB1, APB2, AHB1, and AHB2 at
`0x4000_0000`, `0x4001_0000`, `0x4002_0000`, and `0x4800_0000`. External RAM at
`0x6000_0000` and external device space at `0xA000_0000` are architecturally
Normal and Device but unpopulated: a load faults. PPB at `0xE000_0000` is 1 MiB
of core control space for ITM, DWT, FPB, NVIC, SCB, SysTick, and the MPU. Vendor
space above `0xE010_0000` is reserved. Gaps are marked reserved, never blank.

```text
 ARMv7E-M 4 GiB space                 STM32G474RE population
 0xFFFF_FFFF +----------------------+
             | vendor / reserved    |  reserved
 0xE010_0000 +----------------------+
             | PPB                  |  ITM, DWT, FPB, SCS, NVIC,
             |                      |  SCB, SysTick, MPU (1 MiB)
 0xE000_0000 +----------------------+
             | external device      |  reserved; no controller
 0xA000_0000 +----------------------+
             | external RAM         |  reserved; no controller
 0x6000_0000 +----------------------+
             | peripheral           |  APB1 0x4000_0000, APB2 0x4001_0000,
             |                      |  AHB1 0x4002_0000, AHB2 0x4800_0000
 0x4000_0000 +----------------------+
             | SRAM                 |  128 KiB at 0x2000_0000
 0x2000_0000 +----------------------+
             | code                 |  flash alias at 0x0000_0000,
             |                      |  CCM 32 KiB at 0x1000_0000,
             |                      |  flash 512 KiB at 0x0800_0000
 0x0000_0000 +----------------------+
```

| Start | End | Size | Region | Population on the reference part |
|:--|:--|:--|:--|:--|
| `0x0000_0000` | `0x1FFF_FFFF` | 512 MiB | Code | Boot alias at `0x0000_0000`; flash 512 KiB at `0x0800_0000`; CCM 32 KiB at `0x1000_0000`; remainder reserved |
| `0x2000_0000` | `0x3FFF_FFFF` | 512 MiB | SRAM | 128 KiB at `0x2000_0000`; remainder reserved |
| `0x4000_0000` | `0x5FFF_FFFF` | 512 MiB | Peripheral | APB1, APB2, AHB1, AHB2 apertures; remainder reserved |
| `0x6000_0000` | `0x9FFF_FFFF` | 1 GiB | External RAM | Reserved; no controller |
| `0xA000_0000` | `0xDFFF_FFFF` | 1 GiB | External device | Reserved; no controller |
| `0xE000_0000` | `0xE00F_FFFF` | 1 MiB | PPB | ITM, DWT, FPB, SCS, NVIC, SCB, SysTick, MPU |
| `0xE010_0000` | `0xFFFF_FFFF` | 511 MiB | Vendor | Reserved |

The linker places sections, startup consumes the symbols, and a human reads it
before writing a load.

#### The vector table and VTOR

The vector table is an array of 4-byte entries. Word 0 is initial MSP; word 1 is
the reset handler. System exceptions are 1 through 15; external interrupts start
at 16. In SRAM, startup must copy the table before any interrupt and publish its
base in VTOR. In flash, it must still publish the correct base: the reset alias
and linked address differ.

| Offset | Exception | Entry |
|:--|:--|:--|
| `0x00` | none | Initial MSP |
| `0x04` | 1 | Reset |
| `0x08`–`0x3C` | 2–15 | NMI, HardFault, MemManage, BusFault, UsageFault, SVCall, DebugMonitor, PendSV, SysTick; reserved slots |
| `0x40` | 16 | First external IRQ |

VTOR is a 32-bit register in system control space. Bits `[31:7]` hold the base;
`[6:0]` are reserved, so minimum alignment is 128 bytes. The reference uses 512
bytes so the table does not share a cache line with mutable data on Cortex-M7.
Entry \(n\) is fetched from

$$
A_{\text{entry}}(n) = A_{\text{base}} + 4n,
\qquad
A_{\text{base}} = 128\left\lfloor \frac{\text{VTOR}}{128} \right\rfloor .
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(A_{\text{entry}}(n)\) | fetched address of vector entry \(n\) | byte address |
| \(A_{\text{base}}\) | table base after VTOR bits `[6:0]` are cleared | byte address |
| \(n\) | exception number; reset is 1, SysTick is 15, first IRQ is 16 | index |
| \(\text{VTOR}\) | vector table offset register value | byte address |
| 128 | VTOR alignment | byte |

An unaligned table fails quietly. The core clears the low seven bits and fetches
from the aligned-down address, shifting every entry by up to 31 words. Initial MSP
comes from the word before the table and the reset vector from the intended MSP
slot. A debugger showing the right handler proves only that the first fetch
survived, not that the table is aligned.

#### Stacks, modes, and the MPU

ARMv7-M has two stack pointers. Handler mode always uses MSP; thread mode uses
MSP when `CONTROL.SPSEL` is zero and PSP when one. Reset enters thread mode with
SPSEL zero, so vector word 0 supplies the first stack. An exception from a PSP
task writes its frame to the task stack, then runs the handler on MSP; the task
stack must reserve the largest frame, not just its call chain.

`CONTROL` also carries `nPRIV` and `FPCA`. Handler mode is always privileged;
thread mode is privileged unless `nPRIV` is set. Unprivileged code cannot touch
PPB or privileged registers; it enters the kernel through `SVCall`. `FPCA` marks
an active floating-point context, which makes exception entry stack the extended
frame.

| Execution state | Mode | Privilege | Active stack | CONTROL |
|:--|:--|:--|:--|:--|
| Reset | Thread | Privileged | MSP | `nPRIV=0`, `SPSEL=0`, `FPCA=0` |
| Exception entry | Handler | Privileged | MSP for the handler; frame on the pre-entry MSP or PSP | `SPSEL` ignored |
| Privileged thread | Thread | Privileged | MSP or PSP | `nPRIV=0`, `SPSEL` selects |
| Unprivileged task | Thread | Unprivileged | PSP | `nPRIV=1`, `SPSEL=1` |

The MPU is optional in ARMv7-M and present on the reference part: eight regions,
32-byte minimum, power-of-two alignment, with access permissions, execute-never,
and cache attributes. It is disabled at reset, so the default map applies until
software enables it. Volume II uses it to separate task stacks and read-only
data; Chapter 10 ties the regions to the safety claim. The MPU does not replace
the linker script: the script says where objects live, the MPU enforces who may
read or execute them.

Stack alignment is eight bytes at every public interface; exception entry
preserves it when `CCR.STKALIGN` is set, the reset value. The basic frame is eight
words; the floating-point extension adds eighteen. A budget counting only the
call chain is short by at least the frame, and enabling the FPU without the
extension corrupts the stack on the first floating-point exception.

#### Memory attributes and the bus matrix

Every address has a memory type and attributes. Normal memory can be cached,
buffered, speculatively read, and reordered. Device memory is not speculated,
permits no unaligned access, and reads may have side effects. Strongly-ordered
memory is never reordered and serves the core's control space. The default map
assigns these before any MPU region exists.

| Region | Type | Cacheable | Shareable | Executable | Consequence |
|:--|:--|:--|:--|:--|:--|
| Code | Normal | WT, read-allocate | No | Yes | Instruction fetch and literal pools |
| SRAM | Normal | WBWA | No | Yes | Data, stacks, write buffer |
| Peripheral | Device | No | No | No | Register accesses; no speculation, no unaligned access |
| External RAM | Normal | WBWA | No | Yes | Absent; access faults |
| External device | Device | No | Yes | No | Absent; access faults |
| PPB | Strongly-ordered | No | — | No | Core control; never reordered |
| Vendor | Device | No | No | No | Reserved |

On Cortex-M4F there is no data cache, so cacheable governs write buffering and
ordering rather than a physical cache. On Cortex-M7 it is literal; Chapter 4 handles
cache maintenance. The model still holds on M4F: an
attribute that allows buffering allows a write to be observed after the store
retires.

The bus matrix connects the core's ICode, DCode, and System interfaces and the DMA
masters to flash, SRAM, and the peripheral bridges. ICode and DCode are AHB-Lite:
pipelined address then data phase, one master per interface. The bridges convert
AHB-Lite to APB, a two-phase non-pipelined bus: setup, then access. An APB write
costs more cycles than an SRAM write, and the bridge inserts wait states the core
does not see as a stall.

Retirement is not observation. A store can retire while the APB access is still in
the bridge. If the next action depends on the peripheral seeing the write, use
`DSB` or read back. Device memory is not speculated, so a status poll is a real
load every iteration; `Register::read()` is volatile for that reason.
Core-versus-DMA contention is a bandwidth term in worst-case execution time, not a
correctness term, if ownership and ordering rules hold. Chapter 8 measures it;
Chapter 4 budgets it.

#### Byte order and bit-band

Data is little-endian: byte 0 of a 32-bit word is least significant. Instruction
fetch is little-endian; BE8 is unsupported. A CAN payload is a byte sequence on
the wire, so byte order is a protocol property. DBC Motorola signals use a
big-endian bit order even on a little-endian core; Chapter 14 derives the sawtooth
order instead of casting a struct.

Unaligned accesses are allowed in Normal memory on ARMv7-M but not in Device
memory, and the compiler ABI assumes alignment. Wire formats are decoded through
`std::span<const u8>` and explicit shifts, not a packed struct or
`reinterpret_cast`. That costs a few cycles and is correct by construction; the
alternative depends on compiler layout and bus tolerance.

Bit-band is optional. Where present, each bit of a 1 MiB window maps to a 32-bit
alias word, so one store sets or clears a bit without read-modify-write. The alias
bases are `0x2200_0000` for SRAM and `0x4200_0000` for peripherals. The Cortex-M4
core implements the map; the STM32G4 bus fabric does not populate the apertures,
so an access faults. Treat it as absent on the reference part.

::: {.note title="Use the field API, not a bit-band habit"}
On this part a single-bit update is a read-modify-write through the field setter,
or a shadow byte when an interrupt shares the register; it must be atomic against
every writer. Write-one-to-clear bits never go through a generic setter.
:::

#### Why the linker script and startup own the addresses

The linker script owns the map: MEMORY regions, section placement, bounding
symbols, and link-time asserts. Startup alone moves bytes from load to run
address, publishes VTOR, enables the FPU, and runs constructors. Application C++
reads linker symbols through the boot adapter and names no flash or SRAM address.
Peripheral addresses belong to the HAL's `Register` definitions.

A hard-coded address is a second memory map. Two maps agree on one board by
coincidence and disagree on the next by design. Chapter 1 makes that concrete: a
production board moves the vector table and the `.data` load address, and startup
with three constants overwrites a bootloader record. The fix is to make the
linker the only source and startup its interpreter.

The arrangement yields two kinds of evidence. At link time an `ASSERT` stops an
image whose vector table crosses a bank or whose `.bss` reaches the reserved
stack. At run time startup validates every descriptor before writing and returns a
`BootError` rather than continue with a partial image. `nm` and `objdump` show
symbols and bytes; the host test runs the same algorithm on distinct patterns. A
map that cannot be inspected this way is not a contract.

### How to read this volume

Each chapter is a reference-manual entry, not an outline. The order is fixed
because each stage answers a question the previous stage raises.

1. **Problem.** A named industrial failure and its mechanism.
2. **Invariant.** One property that makes it solvable, in a design card.
3. **Theory.** The silicon, bus, or kernel mechanics.
4. **Derivation.** The formula step by step, with a variable and unit table.
5. **Pattern recognition.** A cue-to-mechanism table.
6. **Diagrams.** A timing, state, or memory diagram and a layout table.
7. **Implementation.** Compiled C++20, footprint, worst-case cost, MISRA rationale.
8. **Labs.** Guided, Independent, Challenge.
9. **Pitfalls.** Root cause, symptom, fix.
10. **Summary and exercises.** Exactly five problems, solved in Appendix C.
11. **Connections.** Chapter links forward and backward.

Read Chapters 1 through 6 in order first; each assumes the previous chapter's
vocabulary.

Labs are the core. **Lab 1 — Guided** reproduces a trace or measurement and asks
for observed, not expected, values. **Lab 2 — Independent** removes one scaffold,
changes one assumption, and requires a new test. **Lab 3 — Challenge** adds a fault
at the least convenient point, a different clock, or a second writer, with a budget
and evidence. An unmeasured challenge is a story.

Each chapter has exactly five exercises — mathematical, register-level, and C++20
design or debugging — with complete solutions in Appendix C.

::: {.checkpoint title="Before you start"}
You need a C++20 compiler, a Cortex-M4F board (the STM32G474RE is the reference), a
debug probe, and the ability to read a linker map. Host tests need only `g++` and
`make`. Volume I needs no RTOS, CAN transceiver, or prior CAN experience.
:::

### Verification

The book makes a falsifiable claim: the code compiles and the invariant is tested.
The commands below are normative. A chapter is not finished until both pass.

```bash
g++ -std=c++20 -Wall -Wextra -Werror -pedantic -Wconversion \
    -Wsign-conversion -Wshadow -Wundef -fno-exceptions -fno-rtti \
    -Icode/include -Icode/tests code/tests/test_<subject>.cpp -o /tmp/test_<subject>
/tmp/test_<subject>

make verify-code
make check-links
```

`<subject>` is `boot_sequence` for Chapter 1 and `chNN` for Chapters 2 through 17.
The first command compiles one test with the full warning set; the second runs it.
`make verify-code` configures `code/` with CMake, compiles every host test with the
same set, and runs CTest. `make check-links` scans Markdown for unresolved relative
links.

The flags are contract. `-Wconversion` and `-Wsign-conversion` catch narrowing that
turns a 16-bit timer compare into a silent wrap; `-Wshadow` catches a local hiding a
register field; `-Wundef` catches a macro tested before definition; `-pedantic`
rejects the extension that happens to work today.

Every production listing is copied from a compiled header or test. Code fences
match the file in `code/include` or `code/tests`; the build does not paraphrase. No
unfinished marker, omitted body, or invented API survives. A listing that cannot
compile is a manuscript defect, not an exercise.

A host test uses arrays for flash and SRAM and recording hooks for registers. It
proves ordering and arithmetic, not target timing. The labs measure with DWT
`CYCCNT`, and each chapter states clock, prescaler, and rounding rule. The host
test is evidence for the logic; the measurement is evidence for the budget.

::: {.note title="Warnings are defects"}
A build that passes with a warning is not a passing build: a narrowing conversion
the compiler can see is one the target will execute.
:::

### Connections

Volume I ends with a machine that boots from a linker script, executes bounded
C++20, takes interrupts, moves data with DMA, closes a control loop, and supervises
itself. Volume II makes it concurrent: Chapter 7 uses the MSP/PSP split to switch
tasks, Chapter 8 measures WCET and derives response-time bounds, Chapter 9 turns
DMA ownership into zero-copy pools, and Chapter 10 turns MPU, watchdog, and fault
log into a safety supervisor.

Volume III takes the kernel to the bus. Chapter 11 derives bit timing from the
timers and clocks of Chapters 3 and 5; Chapter 12 uses Chapter 4's DMA rules for
the M_CAN message RAM; Chapter 13 uses the NVIC model and gatekeeper pattern.
Chapters 14 through 17 use this volume's types and bootloader contract, and
Chapter 17 returns to Chapter 1's linker symbols and dual-bank image header.

Appendix A holds the Cortex-M register definitions used by the HAL, Appendix B the
STM32 FDCAN message RAM, Appendix C the worked solutions. The appendices are
reference material, not a shortcut through the labs.