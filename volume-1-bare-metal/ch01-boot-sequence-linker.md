## Boot Sequence & Linker Scripts

::: {.chaptermeta}
Chapter 1 of 17 · Volume I · Time \(O(N)\) boot · Space \(O(1)\) auxiliary
:::

::: {.designcard title="Core invariant"}
Every initialized writable object has a load address in flash and a run address
in RAM; a zero-initialized object has only a run address. Startup alone
reconciles the image with the map, and it must do so before the first C++
constructor and before any interrupt can observe a partially initialized
object.
:::

The first instruction executed after reset is not `main()`. It is whatever the
processor finds at the address named by the second word of the vector table, and
it runs with no stack frame, no initialized C++ runtime, and no guarantee that
SRAM contains anything but the pattern left by the previous power cycle. A
firmware image that reaches `main()` on a development board has demonstrated
almost nothing about the production board. It has demonstrated that one memory
map happened to agree with one startup routine. Industrial firmware must make
that agreement explicit, inspectable, and testable.

This chapter derives that agreement. It starts at the ARMv7-M reset exception,
continues through the VMA/LMA split of a linker script, and ends with a
host-testable startup sequence that copies initialized data, clears zeroed data,
publishes a runtime vector table, enables the FPU, and runs the constructors in
a fixed order. The implementation is small enough to audit and is tested with
the same C++20 headers that the chapters on the kernel and the CAN controller
will use.

### Learning Objectives

By the end of this chapter the reader can:

1. Decode the ARMv7-M reset sequence from the initial `MSP` and `PC` words
   through the reset handler, and distinguish the architectural role of `MSP`,
   `PSP`, `CONTROL`, and `xPSR` at that moment.
2. Read a GNU linker script and compute the VMA, LMA, byte size, and 32-bit word
   count of `.isr_vector`, `.data`, and `.bss`, including the effect of
   `ALIGN(4)` on the copy loop.
3. Implement a freestanding startup sequence that returns
   `Expected<BootReport, BootError>`, copies exactly the linker-described
   regions, and has no dependency on the heap, exceptions, RTTI, or a C
   library's `memcpy`.
4. Prove that the vector table is copied before `VTOR` is written, that the FPU
   is enabled before the first C++ constructor can execute floating-point code,
   and that interrupts remain masked until all three conditions hold.
5. Calculate a boot-time budget and a RAM budget from section sizes, stack
   reservation, and the core clock, with explicit cycle and alignment
   assumptions.
6. Diagnose a production-only boot failure caused by a changed vector-table
   bank, a changed `.data` load address, or a missing zero-fill of `.bss`.

### The Problem

#### Problem — the production-board vector table

A four-axis motion controller boots correctly on the evaluation board and fails
on the production board. The two boards use the same STM32G474RE part and
application binary objects, but different linker scripts:

| Region                           | Evaluation board | Production board |
| :------------------------------- | :--------------- | :--------------- |
| Vector table load address        | `0x0800_0000`    | `0x0804_0000`    |
| `.text` load address             | `0x0800_0200`    | `0x0804_0200`    |
| `.data` load address (`_sidata`) | `0x0800_4000`    | `0x0804_4000`    |
| `.data` run address (`_sdata`)   | `0x2000_0200`    | `0x2000_0800`    |
| `.bss` run address (`_sbss`)     | `0x2000_0A00`    | `0x2000_1000`    |
| Runtime vector table             | `0x2000_0000`    | `0x2000_0400`    |

The production board reserves the first 1 KiB of SRAM for a bootloader
record. The linker script therefore moves the vector-table destination to
`0x2000_0400` and `.data` upward to `0x2000_0800`. The startup code was written
on the evaluation board with three hard-coded assumptions:

```cpp
// The failure: addresses that were true on one board.
constexpr u32 kVectorLoad = 0x0800'0000u;
constexpr u32 kDataLoad   = 0x0800'4000u;
constexpr u32 kDataRun    = 0x2000'0200u;
```

On the production board the reset handler still copies 2 KiB from
`0x0800_4000` to `0x2000_0200`. That source is in the first flash bank, inside
the stale evaluation image, not at `_sidata`, and the destination is inside the
bootloader record, which it overwrites before `main()` starts. The first C++
constructor that reads a calibration table sees a mixture of old SRAM and
unrelated flash bytes.

The symptoms mislead. Sometimes the application reaches `main()` and faults in
a constructor. Sometimes SysTick vectors to `Default_Handler`, because `VTOR`
still names the evaluation table in bank 1 while the production table was
linked into bank 2. Sometimes the device appears dead because `MSP` came from
the wrong vector word. A debugger showing `PC` at `Reset_Handler` proves only
that the reset vector was correct, not that the rest of the map is.

The failure has a precise form. Let \(A_{\text{vec}}\) be the runtime vector
table address, \(L_{\text{data}}\) the load address of `.data`, and
\(V_{\text{data}}\) its run address. The startup routine must use the values
that the linker resolved:

$$
A_{\text{vec}} = \operatorname{ADDR}(\mathtt{.vector\_table}), \qquad
L_{\text{data}} = \operatorname{LOADADDR}(\mathtt{.data}), \qquad
V_{\text{data}} = \operatorname{ADDR}(\mathtt{.data}).
$$

If the firmware substitutes a constant for any of these three symbols, it has
created a second memory map. The two maps agree on the evaluation board by
coincidence and disagree on the production board by design.

### The Solution

The solution is to make the linker script the only source of addresses and to
make the startup sequence an interpreter of linker-defined symbols rather than
a list of board-specific constants. The linker script emits a bounded region
descriptor for each object that must move or be cleared:

- `.isr_vector` is the load image of the vector table; `_svector` and
  `_evector` bound its destination in SRAM.
- `.data` has a VMA in SRAM and an LMA in flash. `_sidata` names the LMA;
  `_sdata` and `_edata` bound the VMA.
- `.bss` has no load image. `_sbss` and `_ebss` bound the region that must be
  cleared.
- `_estack` is the initial `MSP`, placed at the top of the RAM region and
  aligned to the 8-byte stack requirement of the AAPCS.

The startup sequence then executes in this order:

1. Validate every descriptor before writing memory. A missing hook, a null
   region, or a size mismatch is a boot error, not a best-effort warning.
2. Mask interrupts. The reset handler may already run with `PRIMASK` set, but
   the contract is local and testable: no interrupt may observe the transition.
3. Copy `.data` from `_sidata` to `_sdata` for exactly
   `N_data = (_edata - _sdata) / 4` words.
4. Clear `.bss` from `_sbss` to `_ebss` for exactly
   `N_bss = (_ebss - _sbss) / 4` words.
5. Copy the vector table from its flash image to `_svector` and write
   `SCB->VTOR` with that destination address.
6. Enable the FPU by setting CP10 and CP11 to full access in `SCB->CPACR`, then
   execute a data synchronization barrier and an instruction synchronization
   barrier.
7. Run the `.init_array` constructors. This is the C++ runtime's first
   observable construction of objects with dynamic initialization.
8. Open the interrupt gate and enter `main()`.

The sequence is a contract with one testable invariant: after a successful
return from the boot routine, every word in `.data` equals the image in flash,
every word in `.bss` is zero, `VTOR` names the copied table, and no constructor
has run before the FPU was enabled. The host test asserts each statement, and
failure paths show validation precedes the interrupt gate.

::: {.insight title="Why startup code deserves its own type system"}
Startup is the only firmware code that receives pointers from the linker
rather than from objects with lifetimes. Named region descriptors make size
mismatches and missing regions visible before the first write, which makes the
target's assumptions reviewable.
:::

### Theoretical Foundations & Hardware Architecture

#### Reset is an exception, not a function call

ARMv7-M defines reset as exception number 1. Before any application
instruction runs, the processor loads `MSP` from the vector table's first word
and `PC` from the second. `CONTROL` starts with `SPSEL = 0` and `FPCA = 0`;
`xPSR` starts with the Thumb bit set, because ARMv7-M executes Thumb-2
instructions only.

The vector table is a hardware lookup table whose first two words are consumed
by the reset exception itself. If the table is copied to SRAM, the copy must be
complete before any interrupt, fault, or SysTick exception can occur. If it
remains in flash, `VTOR` must still name the correct base before interrupts are
enabled. The first word must also describe a valid RAM address, because the
hardware loads it into `MSP` without checking that it points to writable memory.

The architectural register map for the two boot-critical system registers is:

| Address       | Register     | Bits      | Field          | Reset         | Access | Description                                           |
| :------------ | :----------- | :-------- | :------------- | :------------ | :----- | :---------------------------------------------------- |
| `0xE000_ED08` | `SCB->VTOR`  | `[31:7]`  | `TBLOFF`       | `0x0000_0000` | RW     | Vector-table base address, 128-byte aligned           |
| `0xE000_ED08` | `SCB->VTOR`  | `[6:0]`   | reserved       | `0`           | —      | Must be written as zero                               |
| `0xE000_ED88` | `SCB->CPACR` | `[23:20]` | `CP10`, `CP11` | `0x0`         | RW     | Coprocessor 10/11 access; `0b11` each enables the FPU |
| `0xE000_ED14` | `SCB->CCR`   | `[9]`     | `STKALIGN`     | `1` on reset  | RW     | 8-byte exception stack alignment                      |

The `VTOR` alignment rule follows directly from the encoding: bits `[6:0]` are
not part of the base. A table placed at an address whose low seven bits are not
zero is addressed by the processor at the aligned-down base. Entry \(n\) is then
fetched from `(VTOR & ~0x7F) + 4n`, not from the intended address. The result is
a table shifted by up to 31 whole entries plus a byte residue, which is why an
apparently valid `Reset_Handler` can coexist with an interrupt that jumps into
unrelated code.

#### Why `.data` has two addresses

Flash is read-only during normal execution. A mutable variable with a
non-zero initializer therefore needs two representations:

- the initializer bytes, stored in flash so they survive power loss;
- the variable's runtime storage in SRAM, because C++ writes to it.

The linker expresses this with a section that has a virtual memory address
(VMA) and a load memory address (LMA). In GNU `ld`, `> RAM AT > FLASH` gives
`.data` its VMA in RAM and its LMA in flash. The symbol `_sidata` is defined as
`LOADADDR(.data)`; `_sdata` and `_edata` are defined at the beginning and end of
the VMA. The startup loop is a relocation of the section image from LMA to VMA.

`.bss` is different. The C++ abstract machine requires zero-initialized static
storage before any code can observe it. The linker does not store zero bytes in
the image; that would waste flash. It defines a RAM-only section, and startup
writes zero to every word. A processor reset does not promise that SRAM is zero:
on-chip contents after power-up are undefined, and a warm reset may preserve the
previous values. Clearing `.bss` is the implementation of the C++ initialization
rule, not defensive programming.

#### C++ constructors and `.init_array`

A C++ object with dynamic initialization is not constructed by the linker. The
compiler emits a function that performs the initialization and places its
address in `.init_array`. The runtime startup code must call every entry between
`__init_array_start` and `__init_array_end` before `main()`. On a hosted system
this is normally done by `__libc_init_array`; on a freestanding target the
function may not exist, may pull in a C library, or may call `_init` in a way
that assumes a different memory layout. The boot code in this chapter therefore
takes a `run_constructors` hook. The target adapter can implement it as a simple
loop over the linker-provided array, or call the library routine if the project
has deliberately linked one.

Ordering matters. If a constructor reads a global that lives in `.data`, the
copy must have completed. If a constructor uses a floating-point literal, the
FPU must be enabled. If a constructor registers an interrupt handler by writing
a RAM vector table, the table must already be copied and `VTOR` must already
name it. These are not independent initialization steps; they form a partial
order, and the startup sequence is the proof that the order is respected.

#### The FPU is off after reset

On Cortex-M4F and Cortex-M7, the FPU is disabled until software grants access
in `SCB->CPACR`. The reset value of the CP10/CP11 fields is zero. A floating-point
instruction executed before the access is granted raises a UsageFault. The
correct sequence is a read-modify-write of CPACR followed by `DSB` and `ISB`:
the `DSB` ensures the write has completed before subsequent instructions are
fetched, and the `ISB` flushes the pipeline so the new access state is visible
to instruction execution.

Lazy stacking lets the processor defer saving the FPU registers until a
handler uses them. It is a performance feature, not permission to postpone
enabling the FPU: access must be granted before the first floating-point
instruction, and the stack budget must reserve the extended frame whenever
the handler touches the FPU.

#### Linker symbols are addresses, not objects

A linker-defined symbol such as `_sdata` is not a C++ object with a size. It is
an address in the linker's symbol table. Declaring it as an array of unknown
bound is a common way to let the C++ type system name the address without
inventing a size:

```cpp
extern "C" u32 _sdata[];
extern "C" u32 _edata[];
```

The array declaration does not allocate storage. It only tells the compiler
that the symbol names the first element of an array. The boot code must still
compute the word count from the addresses, and it must use the same unit as the
linker: bytes are the linker's unit, 32-bit words are the copy loop's unit. If a
section is not aligned to four bytes, the final partial word must be handled
separately or the linker must pad the section. The reference script uses
`ALIGN(4)` on both ends of every region and checks the load address with an
`ASSERT`.

The target adapter is the boundary where linker addresses become pointers:
the public header accepts pointer-typed descriptors, so no `reinterpret_cast`
appears in the reusable startup logic.

### Mathematical Derivations

#### 1. Section sizes, word counts, and copy time

Let \(S_{\text{data}}\) be the byte size of the `.data` section, obtained from
the linker as

$$
S_{\text{data}} = E_{\text{data}} - B_{\text{data}},
$$

where \(B_{\text{data}}\) and \(E_{\text{data}}\) are the byte addresses of
`_sdata` and `_edata`. The reference script aligns both ends to four bytes, so
the section size is a multiple of the word size \(w = 4\) bytes. The number of
32-bit words is therefore

$$
N_{\text{data}} = \frac{S_{\text{data}}}{w}.
$$

If a linker script does not align the end of the section, the startup code copies

$$
N_{\text{data}} = \left\lfloor \frac{S_{\text{data}}}{w} \right\rfloor
$$

whole words and then \(S_{\text{data}} - wN_{\text{data}}\) trailing bytes with a
byte loop. Copying a whole word past `_edata` would overwrite the first word of
the next section, so the rounding rule is part of the memory-safety proof, not an
optimization detail.

Assume the copy loop takes \(c_{\text{copy}}\) cycles per 32-bit word, including
the load, the store, the pointer increment, and the loop branch. The data-copy
time is

$$
T_{\text{data}} = \frac{N_{\text{data}} \, c_{\text{copy}}}{f_{\text{HCLK}}},
$$

where \(f_{\text{HCLK}}\) is the CPU clock in hertz. The zero-fill time has the
same form with \(c_{\text{zero}}\) cycles per word:

$$
T_{\text{bss}} = \frac{N_{\text{bss}} \, c_{\text{zero}}}{f_{\text{HCLK}}}.
$$

The vector-table copy uses \(N_{\text{vec}}\) words and the same copy cost. The
whole boot time is the sum of the region operations and the fixed
initialization costs:

$$
T_{\text{boot}} =
\frac{\left(N_{\text{vec}} + N_{\text{data}}\right)c_{\text{copy}}
      + N_{\text{bss}}c_{\text{zero}}}{f_{\text{HCLK}}}
+ T_{\text{fpu}} + T_{\text{init}} + \varepsilon,
$$

where \(T_{\text{fpu}}\) is the CPACR/barrier sequence, \(T_{\text{init}}\) is
the constructor array, and \(\varepsilon\) accounts for reset-vector fetch and
the final branch to `main()`. The budget condition is
\(T_{\text{boot}} \le D_{\text{boot}}\), where \(D_{\text{boot}}\) is the
platform's allowed reset-to-main interval.

| Symbol                               | Meaning                                    | Unit         |
| :----------------------------------- | :----------------------------------------- | :----------- |
| \(S_{\text{data}}\)                 | byte size of `.data`                       | byte         |
| \(B_{\text{data}}, E_{\text{data}}\) | begin/end byte addresses of `.data`        | byte address |
| \(w\)                                | machine word size, 4 on Cortex-M           | byte         |
| \(N_{\text{data}}\)                 | number of 32-bit words in `.data`          | word         |
| \(N_{\text{bss}}\)                  | number of 32-bit words in `.bss`           | word         |
| \(N_{\text{vec}}\)                  | number of 32-bit words in the vector table | word         |
| \(c_{\text{copy}}\)                 | cycles per copied word                     | cycle/word   |
| \(c_{\text{zero}}\)                 | cycles per cleared word                    | cycle/word   |
| \(f_{\text{HCLK}}\)                 | CPU clock frequency                        | Hz           |
| \(T_{\text{data}}\)                 | `.data` copy time                          | s            |
| \(T_{\text{bss}}\)                  | `.bss` clear time                          | s            |
| \(T_{\text{fpu}}\)                  | FPU enable and barrier time                | s            |
| \(T_{\text{init}}\)                 | constructor-array time                     | s            |
| \(D_{\text{boot}}\)                 | allowed reset-to-main deadline             | s            |

For a 64 KiB `.data` section at 80 MHz with \(c_{\text{copy}} = 3\), the loop
performs \(16384\) word copies, or \(49152\) cycles, which is \(614.4\,\mu s\).
At 170 MHz the same loop is \(289.1\,\mu s\). A 512-byte vector table is 128
words, or 384 cycles, which is \(4.8\,\mu s\) at 80 MHz. These numbers are a
budget, not a measurement; the target's flash wait states and bus arbitration
can make the actual loop slower. Measure with DWT `CYCCNT` as described in
Chapter 8 before committing to a deadline.

#### 2. VMA and LMA mapping

Let \(V_{\text{data}}\) be the run address of `.data` and
\(L_{\text{data}}\) its load address. For any byte at run address \(x\) inside
the section, the corresponding load byte is

$$
\operatorname{LMA}(x) = x - V_{\text{data}} + L_{\text{data}}.
$$

Equivalently, the section's load image is shifted by the constant

$$
\Delta_{\text{data}} = L_{\text{data}} - V_{\text{data}}.
$$

The startup loop does not need to compute \(\Delta_{\text{data}}\); it copies
from `_sidata` to `_sdata` for the same number of words. The equation matters
when debugging: if the source is off by one word, the first variable in `.data`
receives the second initializer word, and every subsequent object is shifted.
If the section is copied in the wrong direction and the regions overlap, the
copy can destroy its own source. The linker must ensure that the flash LMA and
the SRAM VMA do not overlap; the startup contract must ensure the copy uses a
forward loop and the exact word count.

| Symbol                    | Meaning                                       | Unit         |
| :------------------------ | :-------------------------------------------- | :----------- |
| \(x\)                     | byte address inside the `.data` run image     | byte address |
| \(V_{\text{data}}\)      | `.data` VMA, `_sdata`                         | byte address |
| \(L_{\text{data}}\)      | `.data` LMA, `_sidata`                        | byte address |
| \(\Delta_{\text{data}}\) | constant LMA-minus-VMA offset                 | byte         |
| \(\operatorname{LMA}(x)\) | flash address corresponding to run byte \(x\) | byte address |

#### 3. VTOR alignment and the shifted-vector error

ARMv7-M defines the vector-table base as `VTOR[31:7]`; the low seven bits are
reserved. Let \(A\) be the intended table address and let
\(\lfloor\cdot\rfloor\_{128}\) denote rounding down to a multiple of 128 bytes.
The address the processor actually uses is

$$
A_{\text{effective}} = 128\left\lfloor \frac{A}{128} \right\rfloor.
$$

Entry \(n\), for \(n = 0, 1, \ldots\), is fetched from

$$
A_{\text{entry}}(n) = A_{\text{effective}} + 4n.
$$

If the linker places the table at \(A = 0x2000_0184\), then
\(A_{\text{effective}} = 0x2000_0180\) and the processor reads entry \(n\)
four bytes early. The initial `MSP` is taken from the word before the table,
and the reset vector is taken from the intended `MSP` word. The core therefore
loads a stack pointer where it expects the address of `Reset_Handler`, and
faults before the handler runs. Every other vector shifts by one entry too: the
intended reset address becomes the NMI slot, and the intended SysTick address
becomes IRQ0. If the
linker places the table at \(A = 0x2000_0180\), the table is 128-byte aligned
but not 512-byte aligned. That is legal for VTOR, but on Cortex-M7 it may share
a cache line with mutable data. The reference script uses `ALIGN(512)` for both
reasons: architectural safety and cache-line isolation.

| Symbol                    | Meaning                                      | Unit         |
| :------------------------ | :------------------------------------------- | :----------- |
| \(A\)                     | intended vector-table address                | byte address |
| \(A_{\text{effective}}\) | address after VTOR reserved bits are cleared | byte address |
| \(A_{\text{entry}}(n)\)  | fetched address of vector entry \(n\)        | byte address |
| \(n\)                     | exception number; reset is 1, SysTick is 15  | index        |
| 128                       | VTOR alignment in bytes                      | byte         |

#### 4. FPU access mask and stack budget

The CPACR fields for CP10 and CP11 occupy bits 20 through 23. Full access for
both coprocessors is the four-bit pattern `0b1111`, so the update is

$$
\text{CPACR} \leftarrow
(\text{CPACR} \ \& \ \sim(0xF \ll 20)) \ | \ (0xF \ll 20).
$$

The read-modify-write preserves the access settings of other coprocessors. The
sequence is not complete until the write is followed by `DSB` and `ISB`,
because the access check is performed by the instruction pipeline, not by the
store unit.

The RAM budget is an inequality over the linker's regions. Let
\(S_{\text{vec}}\) be the reserved vector-table bytes, \(S_{\text{stack}}\) the
maximum stack usage including exception frames, and \(S_{\text{heap}}\) the
explicitly reserved heap (zero in this book). Then

$$
S_{\text{vec}} + S_{\text{data}} + S_{\text{bss}}
+ S_{\text{stack}} + S_{\text{heap}} \le S_{\text{RAM}}.
$$

The initial stack pointer is

$$
SP_0 = \text{ORIGIN(RAM)} + \text{LENGTH(RAM)}.
$$

The AAPCS requires 8-byte stack alignment at a public interface boundary, so
\(SP_0\) must be a multiple of 8. On Cortex-M the exception entry also aligns
the stack to 8 bytes when `CCR.STKALIGN` is set, which is the reset value. The
stack grows downward; the linker must reserve at least the worst-case depth
below \(SP_0\), and the script should fail the link if `.bss` reaches the
reserved stack limit. The reference script encodes that check as a link-time
`ASSERT` on `_ebss <= __stack_limit`.

| Symbol                | Meaning                             | Unit         |
| :-------------------- | :---------------------------------- | :----------- |
| \(S_{\text{vec}}\)   | reserved vector-table bytes         | byte         |
| \(S_{\text{data}}\)  | `.data` bytes in RAM                | byte         |
| \(S_{\text{bss}}\)   | `.bss` bytes in RAM                 | byte         |
| \(S_{\text{stack}}\) | worst-case stack reservation        | byte         |
| \(S_{\text{heap}}\)  | explicitly reserved heap; zero here | byte         |
| \(S_{\text{RAM}}\)   | usable SRAM bytes                   | byte         |
| \(SP_0\)              | initial main stack pointer          | byte address |

### Pattern Recognition

| Cue in the failure report                 | Mechanism to inspect                                   | Test that proves the fix                                          |
| :---------------------------------------- | :----------------------------------------------------- | :---------------------------------------------------------------- |
| Boots on one board, not another           | Vector-table bank and `.data` LMA in the linker script | Compare `_svector`, `_sidata`, `_sdata` in the ELF symbol table   |
| First interrupt goes to `Default_Handler` | `VTOR` value and table alignment                       | Read `SCB->VTOR` at the first breakpoint; compare with `_svector` |
| C++ constructor reads garbage             | `.data` copy size or source address                    | Host test with poisoned destination and known flash image         |
| Static booleans are non-zero before init  | `.bss` not cleared, or clear range too short           | Host test with `0xDEADBEEF` poison                                |
| HardFault on first float operation        | CPACR CP10/CP11 not enabled before constructors        | Inspect CPACR and the first FPU instruction                       |
| Stack corruption at reset                 | Initial MSP points outside RAM or not 8-byte aligned   | Check vector[0] against `ORIGIN(RAM)+LENGTH(RAM)`                 |
| Warm reset behaves differently            | Assumption that SRAM is zero after reset               | Clear `.bss` and test after a warm reset                          |

### Structured Diagrams & Register Maps

The reset path is a chain of consumed words and side effects. The left column is
the hardware action; the right column is the software phase that must complete
before the next observer is allowed to run.

```
 power-on or reset
        |
        v
 [0x0000_0000] -- initial MSP --> MSP register
 [0x0000_0004] -- reset PC  --> PC = Reset_Handler
        |
        v
 Reset_Handler
        |
        +--> save/disable interrupts (PRIMASK)
        |
        +--> copy .data:   _sidata -> _sdata .. _edata
        |
        +--> clear .bss:   _sbss .. _ebss = 0
        |
        +--> copy vectors: _svector <- _svector_load
        |
        +--> SCB->VTOR = _svector       (table complete)
        |
        +--> CPACR |= CP10/CP11 access; DSB; ISB
        |
        +--> run .init_array constructors
        |
        +--> enable interrupts
        |
        v
      main()
```

The corresponding memory map for the reference STM32G474RE layout is:

```
 Flash (LMA), 512 KiB                   SRAM (VMA), 128 KiB
 +----------------------+               +----------------------+
 | .isr_vector          |               | .vector_table        |
 | _svector_load        |  copy ----->  | _svector             |
 | 512 B                |               | 512 B                |
 +----------------------+               +----------------------+
 | .text / .rodata      |               | .data                |
 | .ARM.exidx           |               | _sdata .. _edata     |
 | .init_array          |               +----------------------+
 | .fini_array          |               | .bss                 |
 +----------------------+               | _sbss .. _ebss       |
 | .data load image     |  copy ----->  |                      |
 | _sidata              |               |                      |
 +----------------------+               +----------------------+
 | free                 |               | stack (grows down)   |
 |                      |               | _estack              |
 +----------------------+               +----------------------+
  0x0800_0000 .. 0x0808_0000            0x2000_0000 .. 0x2002_0000
```

The load image of `.data` follows the code; only the run addresses are
independent.

The exact numbers depend on the application, but the topology is fixed: the
vector table, `.data`, and `.bss` all have a source and a destination that the
linker names. The table below lists the symbols the startup code is allowed to
consume.

| Symbol          | Definition in the linker script | Used for                        |
| :-------------- | :------------------------------ | :------------------------------ |
| `_sidata`       | `LOADADDR(.data)`               | source of the `.data` copy      |
| `_sdata`        | start of `.data` VMA            | destination of the `.data` copy |
| `_edata`        | end of `.data` VMA              | end of the copy range           |
| `_sbss`         | start of `.bss`                 | start of the zero range         |
| `_ebss`         | end of `.bss`                   | end of the zero range           |
| `_svector_load` | start of `.isr_vector` in flash | source of the vector copy       |
| `_evector_load` | end of `.isr_vector` in flash   | end of the vector source range  |
| `_svector`      | start of `.vector_table`        | destination vector table        |
| `_evector`      | end of `.vector_table`          | end of the vector copy          |
| `_estack`       | top of RAM                      | initial MSP                     |

The vector table's first two words have a second, architectural meaning. The
runtime table must preserve the value of `_estack` in word 0 and the reset
handler address in word 1. A boot self-test can therefore validate that both
words lie in their expected regions before enabling interrupts.

#### Linker script

The following script is the reference contract. It is intentionally small
enough to read in one sitting, but it contains the alignment, load-address, and
budget assertions that a production script needs.

```ld
@@INCLUDE:code/target/stm32g4/stm32g474.ld@@
```

The `.isr_vector` section is padded to 512 bytes, so the copy count is the
hardware table size even if the startup file defines fewer entries; a larger
table fails the assertion instead of overlapping `.text`.

The `> RAM AT > FLASH` clause is the VMA/LMA mechanism in one line. The
`LOADADDR(.data)` expression is not a second copy of the address; it is the
linker asking itself where the load image was placed. The `ASSERT` expressions
are link-time failures: an oversized or unaligned vector table, a misaligned
load image, or a `.bss` that collides with the reserved stack stops the link
instead of producing an image that fails at run time.

### Implementation — Verified C++20

The implementation separates three concerns that are often mixed in a single
startup file:

- `boot/linker.hpp` defines the region descriptors and the error domain;
- `boot/startup.hpp` validates, copies, clears, and publishes in the required
  order;
- the platform adapter owns the target-specific hooks: `PRIMASK`, `VTOR`,
  CPACR, and the constructor array.

The headers are pointer-typed, host-testable, and depend on no C library, heap,
or C++ runtime.

```cpp
@@INCLUDE:code/include/boot/linker.hpp@@
```

```cpp
@@INCLUDE:code/include/boot/startup.hpp@@
```

The error type is a zero-overhead discriminated union. The implementation below
is the one used by the boot test; its `T` and `E` types are trivially copyable
and destructible, so the union is safe without a non-trivial destructor.

```cpp
@@INCLUDE:code/include/embedded/expected.hpp@@
```

The host test checks the boot contract, not the flash controller: a source
array stands in for the load image, a poisoned destination for SRAM, and a
recording hook observes the publishes. The test fails if `.data` is not copied,
if `.bss` is not cleared, if the vector table is published before it is complete,
or if the FPU is enabled after a constructor runs.

```cpp
@@INCLUDE:code/tests/test_boot_sequence.cpp@@
```

The verification command is:

```bash
g++ -std=c++20 -Wall -Wextra -Werror -pedantic -Wconversion \
    -Wsign-conversion -Wshadow -Wundef -fno-exceptions -fno-rtti \
    -Icode/include -Icode/tests code/tests/test_boot_sequence.cpp \
    -o /tmp/test_boot_sequence
/tmp/test_boot_sequence
```

The observed result is:

```text
test_boot_sequence: ok
```

The target adapter is deliberately outside the host-tested header and owns the
five processor- and runtime-dependent operations, supplied as `BootHooks`:

| Hook                 | Target responsibility                                                              | Host-test stand-in                                            |
| :------------------- | :--------------------------------------------------------------------------------- | :------------------------------------------------------------ |
| `disable_interrupts` | Execute `cpsid i` and preserve the previous `PRIMASK` so the caller can restore it | Set a trace flag                                              |
| `set_vector_table`   | Write `SCB->VTOR` with the destination address, then `DSB` and `ISB`               | Record the address and the vector word visible at publication |
| `enable_fpu`         | Set CPACR CP10 and CP11 to full access, then `DSB` and `ISB`                       | Set a trace flag                                              |
| `run_constructors`   | Walk `__init_array_start` through `__init_array_end` and call each entry           | Set a trace flag and check that the FPU is already enabled    |
| `enable_interrupts`  | Execute `cpsie i` or restore the saved `PRIMASK` state                             | Set a trace flag                                              |

The adapter is also the only place where linker-defined symbols become
pointers. `extern "C" u32 _sdata[];` gives a symbol an array type without
allocating storage; the adapter converts byte addresses into the word counts
that `DataRegion`, `ZeroRegion`, and `VectorTable` expect. The `VTOR` write and
the constructor table need documented pointer conversions, which do not appear
in the reusable headers.

If `run()` returns an error, the adapter must not call `main()`. It masks
interrupts, drives the outputs to the hazard-defined safe state, and waits for
the watchdog; a partially initialized image has no valid C++ lifetime.

The footprint on the Cortex-M ABI follows from the pointer and `usize` sizes:

| Object        | Size on Cortex-M | Contents                        |
| :------------ | :--------------- | :------------------------------ |
| `DataRegion`  | 16 B             | two pointers, two 32-bit counts |
| `ZeroRegion`  | 8 B              | one pointer, one count          |
| `VectorTable` | 16 B             | two pointers, two counts        |
| `BootConfig`  | 40 B             | the three regions above         |
| `BootReport`  | 12 B             | three 32-bit counters           |
| `BootHooks`   | 20 B             | five function pointers          |

The configuration is `constinit` and lives in flash. The two copy loops and the
clear loop are \(O(N)\), use one word of temporary state, and allocate nothing.
Code size depends on the compiler's loop lowering, but the algorithm has three
bounded loops and a fixed call sequence; it cannot grow with the number of
application objects. `run()` is \(O(N_{\text{vec}} + N_{\text{data}} +
N_{\text{bss}})\) and \(O(1)\) in auxiliary memory.

::: {.complexity title="Boot algorithm budget"}
The copy loops touch each word once. Validation is constant time. The
constructor array adds a term that is fixed by the link, not by run-time input.
No operation is superlinear, and no operation allocates.
:::

MISRA C++:2023 rationale for the reusable headers:

- every narrowing conversion is an explicit `static_cast`;
- no pointer arithmetic is performed beyond the array bound named by the
  linker descriptor;
- no `reinterpret_cast`, no virtual dispatch, no exception, no RTTI;
- the function-pointer hooks are checked for null before use;
- `Expected` uses a union whose members are trivially copyable and trivially
  destructible, so the object does not need a non-trivial destructor in a
  freestanding startup path;
- `BootError` is a scoped enumeration with a fixed underlying type, which keeps
  its size and ABI stable across compilers;
- the target adapter's linker-symbol arithmetic and `VTOR` integer conversion
  are documented deviations, not hidden language tricks.

::: {.note title="Freestanding copy loops"}
A word-copy loop written as a C++ `for` loop may be recognized by the compiler
as `memcpy`, especially at `-O2`. If the C library's `memcpy` is not linked, the
link fails; if it is linked but depends on initialized data or on a heap, the
boot sequence can recurse or read uninitialized state. Do not assume the
compiler will keep the loop primitive. Compile the startup translation unit
with the project's freestanding flags, inspect the object with `objdump -d`, and
if necessary provide a local
`extern "C" void* memcpy(void*, const void*, size_t)` before the C library's
version. The invariant is that the first bytes written by reset are
written by code that has no dependency on the runtime being initialized.
:::

### Lab 1 — Guided: Trace the reset vector on Cortex-M

**Goal.** Follow the first two vector-table words from flash into the core
registers, then observe the transition from the load image to the run image.

1. Build the ELF with the reference linker script and list the first eight
   entries:

   ```bash
   arm-none-eabi-objdump -s -j .isr_vector build/firmware.elf
   arm-none-eabi-nm -n build/firmware.elf | grep -E '(_estack|Reset_Handler|_sdata|_sidata|_edata)'
   ```

2. Confirm that word 0 is `_estack` and word 1 is `Reset_Handler`. The low bit of
   the handler address is the Thumb bit and must be 1. If the software debugger
   displays the handler with the bit stripped, compare the raw word, not the
   symbol display.

3. At the first instruction of `Reset_Handler`, record `MSP`, `PC`, `CONTROL`,
   and `CPACR`. `CONTROL.SPSEL` must be 0 (handler mode uses `MSP`) and
   `CPACR[23:20]` must be zero before the FPU hook runs.

4. Set a watchpoint or breakpoint immediately after the `.data` copy. Compare
   the first and last copied words with `_sidata` and `_sdata`. Then step over
   the `.bss` loop and confirm that `_sbss` through `_ebss - 4` are zero.

5. Read `SCB->VTOR` after the vector hook and compare it with the address of
   `_svector`. Confirm that the value is a multiple of 128 bytes and that the
   first eight entries match the source table.

**Deliverable.** A table with columns: symbol, ELF value, observed register or
memory value, and whether the value satisfies the invariant. The lab is complete
when every row has an observed value, not merely an expected one.

### Lab 2 — Independent: Split a linker script by memory region

**Goal.** Move the `.data` load image into a second flash bank without changing
the startup algorithm.

Starting from `code/target/stm32g4/stm32g474.ld`, add a second flash region:

```ld
FLASH_A (rx) : ORIGIN = 0x08000000, LENGTH = 256K
FLASH_B (rx) : ORIGIN = 0x08040000, LENGTH = 256K
```

Place `.isr_vector` and `.text` in `FLASH_A`, and place the `.data` load image
in `FLASH_B` with `> RAM AT > FLASH_B`. Keep `_sidata = LOADADDR(.data)`. The
startup code must continue to use only `_sidata`, `_sdata`, and `_edata`; it must
not contain either flash address.

Add a host test that constructs two different `BootConfig` values with the same
algorithm but different source arrays and destination arrays. The test must pass
for both configurations. Then deliberately change only the linker script's
`AT` region and show that the ELF's `_sidata` changes while the C++ source does
not. Explain why this is the property that the evaluation-board failure lacked.

### Lab 3 — Challenge: Add a boot-time self-test

**Goal.** Detect a broken boot contract before `main()` and enter a defined safe
state instead of running with a partially initialized image.

Design a `BootSelfTest` that runs after the copy and clear operations, before
the interrupt gate opens, and checks:

- every `.data` word equals its load-image word;
- every `.bss` word is zero;
- `_svector` is 128-byte aligned and the first two vector words are `_estack`
  and the reset handler;
- `_estack` lies inside the RAM region and is 8-byte aligned;
- the number of copied words matches the linker descriptor.

The self-test must be \(O(N)\) in the bytes checked, use no allocation, and
return `Expected<void, BootError>`. On failure, call the platform's fatal-error
routine, which disables interrupts and enters the safe state defined by the
hazard analysis; do not print a message from the reset path unless the debug
UART is known to be initialized. Measure the added boot time and show that the
worst case still meets the platform's reset-to-main deadline.

### Common Pitfalls

::: {.pitfall title="Pitfall 1 — Assuming SRAM is zero after reset"}
**Root cause.** C++ requires zero-initialized static storage; the silicon does
not promise zeroed SRAM on power-up or warm reset. **Symptom.** A flag or state
variable holds the previous image's value, and the application enters a
valid-looking wrong state. **Fix.** Clear `.bss` before constructors, verify the
range with a poison pattern, and re-check it in the boot self-test.
:::

::: {.pitfall title="Pitfall 2 — Copying from the VMA instead of the LMA"}
**Root cause.** `.data` has two addresses; using `_sdata` as the source reads
uninitialized SRAM, and a hard-coded flash address ignores bank placement.
**Symptom.** Globals contain zeros, old SRAM, or unrelated flash; a debugger
preload can hide the failure. **Fix.** Copy from `_sidata = LOADADDR(.data)` to
`_sdata` for `(_edata - _sdata)/4` words, and test with distinct source and
destination patterns.
:::

::: {.pitfall title="Pitfall 3 — Enabling interrupts before the vector table is complete"}
**Root cause.** The table is copied in pieces while an interrupt is pending;
the core can take the interrupt between stores and fetch a half-old entry.
**Symptom.** An interrupt jumps to `Default_Handler` or a stale handler under
load. **Fix.** Mask interrupts before the first vector store, publish `VTOR`
only after the last word, and issue `DSB`/`ISB` before opening the gate. A
flash-resident table still needs the correct `VTOR`.
:::

::: {.pitfall title="Pitfall 4 — Enabling the FPU after the first constructor"}
**Root cause.** A constructor executes a floating-point instruction before
reset writes CPACR. **Symptom.** UsageFault during static initialization, before
`main()`. **Fix.** Enable CP10/CP11 after the vector table is published and
before `.init_array`; follow with `DSB`/`ISB`, and budget for the FPU exception
frame. Lazy stacking defers register save, not FPU permission.
:::

### Chapter Summary

The reset vector is a hardware contract: word 0 becomes `MSP`, word 1 becomes
`PC`, and the reset handler runs before any C++ object has a lifetime. The
linker script turns that contract into a memory map with three distinct region
kinds. `.data` has a flash LMA and an SRAM VMA; `.bss` has only a VMA and must
be cleared; the vector table has a source image and a VTOR-aligned destination.
The startup sequence validates the complete descriptor, masks interrupts, copies
`.data`, clears `.bss`, copies and publishes the vector table, enables the FPU,
runs the constructors, and only then opens the interrupt gate.

The invariant is stronger than any one board. A correct image contains no
hard-coded flash or SRAM address in the boot algorithm: the only addresses are
the symbols the linker resolved, and only the startup sequence and its adapter
interpret them. The host test is the executable form of that statement; it
fails when a copy is skipped, a range is cleared incorrectly, a vector is
published too early, or the FPU is enabled after a constructor.

### Exercises

1. **Section arithmetic.** An image has `.data` from `0x2000_0200` to
   `0x2000_5200`, `.bss` from `0x2000_5200` to `0x2000_7A00`, and a 512-byte
   vector table. At 80 MHz, with \(c_{\text{copy}} = 3\) and
   \(c_{\text{zero}} = 2\), compute \(N_{\text{data}}\), \(N_{\text{bss}}\),
   \(N_{\text{vec}}\), and the region-copy portion of \(T_{\text{boot}}\). State
   the alignment assumption that makes the word counts exact.

2. **Two-bank linker script.** Write the `MEMORY` and `SECTIONS` fragments for
   an STM32G474RE with two 256 KiB flash banks, `.isr_vector` and `.text` in
   bank A, and the `.data` load image in bank B. Define `_sidata`, `_sdata`,
   `_edata`, `_sbss`, and `_ebss`, align the vector table to 512 bytes, and add
   an assertion that the vector table does not cross a bank boundary.

3. **VTOR alignment.** A linker script places the runtime vector table at
   `0x2000_0184`. The table's word 0 is `0x2000_8000` and word 1 is
   `0x0800_0201`. Explain what the processor reads for entries 0 and 1, derive
   the number of entries by which the table is shifted, and state two linker
   changes that fix the problem.

4. **Multiple load regions.** The application needs `.data` split into a
   DMA-capable SRAM region and a CPU-only CCM region. Design a C++20 descriptor
   that carries two `DataRegion` objects, preserves the validation-before-write
   property, and keeps the report accurate. Show the host-test setup and the
   failure that occurs if the two descriptor sizes are accidentally swapped.

5. **Boot self-test and budget.** Add the self-test from Lab 3 to the reference
   implementation. Derive its worst-case additional time, prove that it remains
   \(O(N)\), and show that the RAM budget still holds when the self-test uses no
   additional static storage. Describe the safe-state transition on failure and
   the evidence a safety auditor should expect.

### Connections

Chapter 2 builds on the same linker-defined symbols: a zero-overhead register
API is credible only if startup has established the memory map and FPU access.
Chapter 3 adds NVIC priority grouping and exception entry; its latency analysis
assumes `VTOR` already names a complete table. Chapter 4 adds DMA ownership and
cache maintenance; a DMA buffer is another linker-placed region whose alignment
and cacheability belong in the contract. Chapter 17 returns to this chapter's
image descriptor when a dual-bank bootloader chooses a slot. The volume opener
supplies the shared vocabulary; Appendix A maps the SCB registers, and
Appendix C holds the worked solutions.
