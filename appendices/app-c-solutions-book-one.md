## Appendix C — Solutions Manual

The full worked solutions for the end-of-chapter labs. Each row names the
chapter, the guided walkthrough, the independent implementation, and the
challenge.

This book carries the worked solutions for Chapters 1–17; the companion volume carries Chapters 18–37.

| # | Chapter | Guided | Independent | Challenge |
|:--|:----------------------------------------|:----------------------------------------|:----------------------------------------|:----------------------------------------|
| 1 | Boot Sequence & Linker Scripts | Trace the reset vector on Cortex-M | Split a linker script by memory region | Add a boot-time self-test |
| 2 | Zero-Overhead C++20 | Compile a constexpr register map | Replace a virtual interface with a CRTP | Audit a binary for runtime helpers |
| 3 | Exceptions, NVIC Latency | Measure exception entry latency | Configure priority grouping | Build a tail-chained ISR |
| 4 | DMA Memory Ordering | Write a cache-clean DMA handoff | Double-buffer an ADC stream | Prove ordering with a stress test |
| 5 | Timers, Field I/O, PID | Measure timer jitter | Decode quadrature in hardware | Tune a PID loop with real deadlines |
| 6 | Bare-Metal Patterns & Watchdogs | Implement a cooperative scheduler | Design a watchdog checkpoint protocol | Inject a hung task and verify reset |
| 7 | Kernel Context Switch | Trace PendSV on Cortex-M | Measure switch cost | Add a stack overflow check |
| 8 | Scheduling, WCET, RTA | Compute response times by hand | Implement rate-monotonic priority assignment | Stress-test a deadline miss |
| 9 | Synchronization, Zero-Copy Pools | Build a zero-copy queue | Add priority inheritance to a mutex | Find a lost-wakeup race |
| 10 | Functional Safety & MISRA | Write a hazard analysis | Enforce MISRA C++ rules in CI | Design a safe-state transition |
| 11 | CAN Physical Bit Timing | Calculate a 500 kbit/s bit timing | Measure sample-point margin | Stress the bus with worst-case stubs |
| 12 | CAN FD, M_CAN Controller | Configure an M_CAN for FD | Map the message RAM | Inject a BRS timing error |
| 13 | Fault Confinement, Gatekeeper | Implement TEC/REC transitions | Build a bus-off recovery policy | Simulate a babbling node |
| 14 | DBC, Serialization, Codegen | Parse a DBC file | Generate pack/unpack code | Fuzz the serializer contracts |
| 15 | SAE J1939 Stack | Decode a PGN by hand | Build a TP.CM reassembly | Stress the address-claim state machine |
| 16 | CANopen, CiA 301 | Implement an object dictionary | Configure a PDO mapping | Run NMT state transitions |
| 17 | ISO-TP, Secure Bootloader | Implement ISO-TP segmentation | Verify a signed firmware image | Design a rollback-safe boot slot |

### How to use the solutions

Read the invariant in the chapter first. The solution below the problem is a
witness, not the definition: reconstruct the mechanism from the invariant, then
compare the result. If the two differ, the invariant was too weak.

### Chapter 1 — Boot Sequence & Linker Scripts

#### Exercise 1 — Section arithmetic

The byte sizes come directly from the address difference:

$$
S_{\text{data}} = 0x2000\_5200 - 0x2000\_0200 = 0x5000 = 20{,}480\ \text{B},
$$

$$
S_{\text{bss}} = 0x2000\_7A00 - 0x2000\_5200 = 0x2800 = 10{,}240\ \text{B}.
$$

With a 32-bit word, \(w = 4\) bytes, the word counts are

$$
N_{\text{data}} = \frac{20{,}480}{4} = 5{,}120,
\qquad
N_{\text{bss}} = \frac{10{,}240}{4} = 2{,}560.
$$

The 512-byte vector table contains

$$
N_{\text{vec}} = \frac{512}{4} = 128
$$

words. The region-copy portion of the boot time is

$$
T_{\text{region}} =
\frac{(N_{\text{data}} + N_{\text{vec}})c_{\text{copy}}
      + N_{\text{bss}}c_{\text{zero}}}{f_{\text{HCLK}}}.
$$

Substituting \(c_{\text{copy}} = 3\), \(c_{\text{zero}} = 2\), and
\(f_{\text{HCLK}} = 80\ \text{MHz}\):

$$
T_{\text{region}} =
\frac{(5{,}120 + 128)(3) + (2{,}560)(2)}{80\times10^6}
=
\frac{15{,}744 + 5{,}120}{80\times10^6}
=
\frac{20{,}864}{80\times10^6}
= 260.8\ \mu\text{s}.
$$

The word counts are exact only if `_sdata`, `_edata`, `_sbss`, and `_ebss` are
all multiples of four. The addresses in the problem are 4-byte aligned, so the
copy and clear loops can operate on whole words. If the linker does not align
the end of a section, the startup code copies

$$
N = \left\lfloor \frac{S}{w} \right\rfloor
$$

whole words and then \(S - wN\) trailing bytes with a byte loop. Copying a full
word past `_edata` would overwrite the first word of the following section.

The vector table is 128 words, so its copy costs 384 cycles and 4.8 µs at
80 MHz. The total region time is dominated by `.data`: 15,360 cycles, or
192 µs. The remaining `.bss` clear is 5,120 cycles, or 64 µs. A compiler that
unrolls the loops or uses a wider store can change the per-word cost; the
budget must be re-measured on the target, not inferred from this arithmetic.

#### Exercise 2 — Two-bank linker script

The two flash banks are separate output regions, so the linker can place the
load image of `.data` in bank B while the code and the source vector table stay
in bank A. The RAM regions are unchanged.

```ld
MEMORY
{
  FLASH_A (rx) : ORIGIN = 0x08000000, LENGTH = 256K
  FLASH_B (rx) : ORIGIN = 0x08040000, LENGTH = 256K
  RAM     (rwx): ORIGIN = 0x20000000, LENGTH = 128K
}

SECTIONS
{
  .isr_vector :
  {
    . = ALIGN(512);
    _svector_load = .;
    KEEP(*(.isr_vector))
    . = ALIGN(4);
    . = MAX(., _svector_load + 512);
    _evector_load = .;
  } > FLASH_A

  .text :
  {
    . = ALIGN(4);
    *(.text*)
    *(.rodata*)
    . = ALIGN(4);
  } > FLASH_A

  .ARM.exidx :
  {
    *(.ARM.exidx*)
  } > FLASH_A

  .init_array :
  {
    . = ALIGN(4);
    __init_array_start = .;
    KEEP(*(SORT_BY_INIT_PRIORITY(.init_array.*)))
    KEEP(*(.init_array))
    __init_array_end = .;
  } > FLASH_A

  .fini_array :
  {
    . = ALIGN(4);
    __fini_array_start = .;
    KEEP(*(SORT_BY_INIT_PRIORITY(.fini_array.*)))
    KEEP(*(.fini_array))
    __fini_array_end = .;
  } > FLASH_A

  .vector_table (NOLOAD) :
  {
    . = ALIGN(512);
    _svector = .;
    . = . + 512;
    _evector = .;
  } > RAM

  .data :
  {
    . = ALIGN(4);
    _sdata = .;
    *(.data*)
    . = ALIGN(4);
    _edata = .;
  } > RAM AT > FLASH_B
  _sidata = LOADADDR(.data);

  .bss (NOLOAD) :
  {
    . = ALIGN(4);
    _sbss = .;
    *(.bss*)
    *(COMMON)
    . = ALIGN(4);
    _ebss = .;
  } > RAM

  ASSERT(ADDR(.isr_vector) + SIZEOF(.isr_vector)
           <= ORIGIN(FLASH_A) + LENGTH(FLASH_A),
         "vector table crosses the bank A boundary")
  ASSERT(SIZEOF(.isr_vector) <= 512,
         "vector table exceeds 512 bytes")
  ASSERT(LOADADDR(.data) + SIZEOF(.data)
           <= ORIGIN(FLASH_B) + LENGTH(FLASH_B),
         ".data load image overflows bank B")
  ASSERT(ADDR(.data) + SIZEOF(.data)
           <= ORIGIN(RAM) + LENGTH(RAM),
         ".data run image overflows RAM")
  ASSERT((_svector & 0x7F) == 0,
         "vector table is not 128-byte aligned")
  ASSERT((_svector_load & 0x1FF) == 0,
         "vector load image is not 512-byte aligned")
}
```

The important line is `> RAM AT > FLASH_B`. The `.data` section still has its
VMA in RAM, but its load image is now placed in bank B. `_sidata` is defined
with `LOADADDR(.data)`, so it automatically follows the new bank. The startup
sequence is unchanged: it copies from `_sidata` to `_sdata` for
`(_edata - _sdata)/4` words, clears `.bss`, copies the vector table from
`_svector_load` to `_svector`, and publishes `_svector` only when the copy is
complete.

The vector-table assertion is written against the bank A end, not against
`FLASH_B`. An `.isr_vector` that would cross the bank A end cannot fit the
region, so the link fails instead of emitting a table whose second half lies in
bank B. A table that fits wholly inside bank A passes; keeping it there is the
point, because the hardware fetch of an entry must not depend on which bank is
mapped at that address.

Switching the `AT` region changes only the ELF symbol `_sidata`; it does not
change the C++ source. This is the property the evaluation-board firmware
lacked. Its `.data` source was a literal, so the linker could move the load
image without the startup code noticing.

#### Exercise 3 — VTOR alignment

The intended address is \(A = 0x2000\_0184\). VTOR ignores the low seven bits,
so the effective base is

$$
A_{\text{effective}} =
128\left\lfloor \frac{0x2000\_0184}{128} \right\rfloor
= 0x2000\_0180.
$$

The processor fetches entry \(n\) from \(A_{\text{effective}} + 4n\). Therefore:

| Fetched entry | Address | Word read | Architectural meaning |
|:--|:--|:--|:--|
| 0 | `0x2000_0180` | the word before the intended table | initial MSP; unknown |
| 1 | `0x2000_0184` | `0x2000_8000` (intended entry 0) | reset PC; bit 0 is 0 |
| 2 | `0x2000_0188` | `0x0800_0201` (intended entry 1) | NMI; Thumb address |
| 3 | `0x2000_018C` | intended entry 2 | HardFault |

The table is shifted down by one entry. The general shift is

$$
s = \frac{A \operatorname{mod} 128}{4}\ \text{entries},
$$

so \(s = 4/4 = 1\) here. The maximum shift is \(124/4 = 31\) entries when the
low bits are `0x7C`. The reset vector loaded from entry 1 is `0x2000_8000`,
which has bit 0 clear. Cortex-M requires the Thumb bit in a reset vector; the
core faults instead of entering the intended `Reset_Handler` at the Thumb
address `0x0800_0201`.

Two linker changes fix the problem. First, align the destination section to at
least 128 bytes, preferably 512 bytes for cache-line isolation:

```ld
.vector_table (NOLOAD) :
{
  . = ALIGN(512);
  _svector = .;
  . = . + 512;
  _evector = .;
} > RAM
```

Second, make the alignment a link-time assertion so a future edit cannot
silently reintroduce the bug:

```ld
ASSERT((_svector & 0x7F) == 0, "vector table is not 128-byte aligned")
```

Alignment alone is sufficient for VTOR. The 512-byte choice is a stronger
constraint that also prevents the table from sharing a 32-byte cache line with
mutable data on Cortex-M7. The software must write `_svector` to `VTOR`, not the
unaligned intended address; the hardware would align that value down and
reproduce the same shift.

#### Exercise 4 — Multiple load regions

The single-region descriptor is not sufficient when `.data` is split between
DMA-capable SRAM and CPU-only CCM. The boot contract needs two independently
validated copy descriptors, one zero region, and one vector table. The report
must count both copies, not just one.

```cpp
namespace embedded::boot {

struct MultiRegionConfig {
  DataRegion sram;
  DataRegion ccm;
  ZeroRegion bss;
  VectorTable vector;
};

struct MultiRegionReport {
  u32 sram_words;
  u32 ccm_words;
  u32 bss_words;
  u32 vector_words;
};

enum class MultiRegionError : u8 {
  sram_size_mismatch = 1,
  ccm_size_mismatch,
  vector_size_mismatch,
  null_region,
  missing_hook,
  vector_too_large,
};

[[nodiscard]] inline Expected<MultiRegionReport, MultiRegionError>
run_multi(const MultiRegionConfig& config, const BootHooks& hooks) noexcept {
  if (hooks.disable_interrupts == nullptr ||
      hooks.set_vector_table == nullptr ||
      hooks.enable_fpu == nullptr ||
      hooks.run_constructors == nullptr ||
      hooks.enable_interrupts == nullptr) {
    return unexpected(MultiRegionError::missing_hook);
  }

  if (config.sram.destination_words != config.sram.source_words) {
    return unexpected(MultiRegionError::sram_size_mismatch);
  }
  if (config.ccm.destination_words != config.ccm.source_words) {
    return unexpected(MultiRegionError::ccm_size_mismatch);
  }
  if (config.vector.destination_words != config.vector.source_words) {
    return unexpected(MultiRegionError::vector_size_mismatch);
  }
  if (config.sram.destination_words != 0u &&
      (config.sram.destination == nullptr || config.sram.source == nullptr)) {
    return unexpected(MultiRegionError::null_region);
  }
  if (config.ccm.destination_words != 0u &&
      (config.ccm.destination == nullptr || config.ccm.source == nullptr)) {
    return unexpected(MultiRegionError::null_region);
  }
  if (config.bss.words != 0u && config.bss.destination == nullptr) {
    return unexpected(MultiRegionError::null_region);
  }
  if (config.vector.destination_words != 0u &&
      (config.vector.destination == nullptr || config.vector.source == nullptr)) {
    return unexpected(MultiRegionError::null_region);
  }
  if (config.vector.destination_words > kMaxVectorWords) {
    return unexpected(MultiRegionError::vector_too_large);
  }

  hooks.disable_interrupts();

  detail::copy_words(config.sram.destination, config.sram.source,
                     config.sram.destination_words);
  detail::copy_words(config.ccm.destination, config.ccm.source,
                     config.ccm.destination_words);
  detail::clear_words(config.bss.destination, config.bss.words);
  detail::copy_words(config.vector.destination, config.vector.source,
                     config.vector.destination_words);

  hooks.set_vector_table(config.vector.destination);
  hooks.enable_fpu();
  hooks.run_constructors();
  hooks.enable_interrupts();

  return MultiRegionReport{
      static_cast<u32>(config.sram.destination_words),
      static_cast<u32>(config.ccm.destination_words),
      static_cast<u32>(config.bss.words),
      static_cast<u32>(config.vector.destination_words)};
}

}  // namespace embedded::boot
```

The order of the validation checks is part of the proof. Every size, null, and
capacity condition is evaluated before the first hook runs and before the first
store. The host test uses two source arrays with different patterns and two
poisoned destinations:

```cpp
std::array<u32, 4> sram_load{0x1111'1111u, 0x2222'2222u,
                             0x3333'3333u, 0x4444'4444u};
std::array<u32, 6> ccm_load{0xAAAA'AAAAu, 0xBBBB'BBBBu,
                            0xCCCC'CCCCu, 0xDDDD'DDDDu,
                            0xEEEE'EEEEu, 0xFFFF'FFFFu};
std::array<u32, 4> sram_ram{0xDEAD'BEEFu, 0xDEAD'BEEFu,
                            0xDEAD'BEEFu, 0xDEAD'BEEFu};
std::array<u32, 6> ccm_ram{0xDEAD'BEEFu, 0xDEAD'BEEFu,
                           0xDEAD'BEEFu, 0xDEAD'BEEFu,
                           0xDEAD'BEEFu, 0xDEAD'BEEFu};

MultiRegionConfig config{
    DataRegion{sram_ram.data(), sram_ram.size(),
               sram_load.data(), sram_load.size()},
    DataRegion{ccm_ram.data(), ccm_ram.size(),
               ccm_load.data(), ccm_load.size()},
    ZeroRegion{bss.data(), bss.size()},
    VectorTable{vector_ram.data(), vector_ram.size(),
                vector_load.data(), vector_load.size()}};
```

The successful run must satisfy: the four words of `sram_ram` equal
`sram_load`, the six words of `ccm_ram` equal `ccm_load`, and
`report.sram_words == 4`, `report.ccm_words == 6`. If the CCM count is
accidentally replaced by the SRAM count,

```cpp
config.ccm.destination_words = config.sram.destination_words;
```

the validation returns `ccm_size_mismatch` before any byte of either destination
is written. The test asserts that both poison patterns are intact and that
`disable_interrupts` was never called. That is the validation-before-write
property in executable form.

Swapping the entire descriptor objects is a different failure: both size checks
still pass, so the data is copied to the wrong memory. The named fields reduce
the chance of this mistake, but they do not make it impossible. A
safety-related implementation adds a region tag:

```cpp
enum class RegionId : u8 { sram, ccm };
struct TaggedDataRegion {
  RegionId id;
  DataRegion region;
};
```

`run_multi` then rejects `sram.id != RegionId::sram` or
`ccm.id != RegionId::ccm` before the copy. That check is cheap and turns a
silent address swap into a reported boot error.

The report is accurate because each count comes from the descriptor that was
actually copied. It is not derived from the linker symbols after the fact, and
it does not assume that the two regions have equal size. The function touches
each sram, ccm, bss, and vector word once and uses a fixed number of auxiliary
words.

#### Exercise 5 — Boot self-test and budget

The self-test must run after the copies and clears, but before the `.init_array`
constructors. A constructor is allowed to modify `.data`; if the self-test ran
after it, a legitimate constructor write would look like a boot failure. The
check therefore observes the raw post-relocation image.

A self-test descriptor needs the addresses that the generic `BootConfig` does
not carry: the vector-table destination as an integer, the initial stack
pointer, the stack limit, the RAM end, and the expected reset-handler address.
The target adapter supplies those values; the generic verifier performs no
pointer-to-integer conversion.

```cpp
namespace embedded::boot {

enum class SelfTestError : u8 {
  report_mismatch = 1,
  data_mismatch,
  bss_not_zero,
  vector_misaligned,
  vector_out_of_range,
  vector_content_mismatch,
  stack_invalid,
};

struct SelfTestConfig {
  const BootConfig* boot;
  BootReport report;
  u32 vector_address;
  u32 ram_start;
  u32 ram_end;
  u32 initial_sp;
  u32 stack_limit;
  u32 reset_handler;
};

[[nodiscard]] inline Expected<void, SelfTestError>
verify(const SelfTestConfig& config) noexcept {
  if (config.boot == nullptr) {
    return unexpected(SelfTestError::report_mismatch);
  }
  const BootConfig& boot = *config.boot;

  if (config.report.data_words != boot.data.destination_words ||
      config.report.bss_words != boot.bss.words ||
      config.report.vector_words != boot.vector.destination_words) {
    return unexpected(SelfTestError::report_mismatch);
  }

  for (usize i = 0; i < boot.data.destination_words; ++i) {
    if (boot.data.destination[i] != boot.data.source[i]) {
      return unexpected(SelfTestError::data_mismatch);
    }
  }

  for (usize i = 0; i < boot.bss.words; ++i) {
    if (boot.bss.destination[i] != 0u) {
      return unexpected(SelfTestError::bss_not_zero);
    }
  }

  if ((config.vector_address & (kVectorAlignment - 1u)) != 0u) {
    return unexpected(SelfTestError::vector_misaligned);
  }
  const u32 vector_bytes =
      static_cast<u32>(boot.vector.destination_words) * 4u;
  if (config.vector_address < config.ram_start ||
      config.vector_address > config.ram_end ||
      vector_bytes > config.ram_end - config.vector_address) {
    return unexpected(SelfTestError::vector_out_of_range);
  }

  if (boot.vector.destination == nullptr ||
      boot.vector.destination_words < 2u ||
      boot.vector.destination[0] != config.initial_sp ||
      boot.vector.destination[1] != config.reset_handler) {
    return unexpected(SelfTestError::vector_content_mismatch);
  }

  if (config.initial_sp <= config.stack_limit ||
      config.initial_sp > config.ram_end ||
      (config.initial_sp & 0x7u) != 0u) {
    return unexpected(SelfTestError::stack_invalid);
  }

  return {};
}

}  // namespace embedded::boot
```

The verifier reads every copied word, every zeroed word, and the first two vector
words. Its cost is

$$
T_{\text{verify}} =
\frac{N_{\text{data}}c_{\text{v,data}}
      + N_{\text{bss}}c_{\text{v,bss}}
      + 2c_{\text{v,vec}}}{f_{\text{HCLK}}}.
$$

With \(c_{\text{v,data}} = 2\) (load destination, compare source, branch),
\(c_{\text{v,bss}} = 1\), and \(c_{\text{v,vec}} = 1\), the exercise-1 image
requires

$$
T_{\text{verify}} =
\frac{5{,}120(2) + 2{,}560(1) + 2(1)}{80\times10^6}
=
\frac{12{,}802}{80\times10^6}
= 160.0\ \mu\text{s}.
$$

Adding the region time from Exercise 1 gives 420.8 µs, before the FPU sequence
and the constructors. The total remains linear in the number of words and has
no superlinear term. The loops are separate and each touches its region once;
there is no nested scan over the same data.

The additional RAM is limited to the `SelfTestConfig` object (one pointer, a
three-word report, and six 32-bit addresses: 40 bytes) and a few scalar
temporaries. No second image is stored, so the RAM budget inequality gains only
the worst-case stack depth of the verifier, which is bounded by the call frame
plus the largest callee. On Cortex-M a conservative allowance is 32–48 bytes.
If the original design had less than that margin below
`_ebss`, the linker's `ASSERT(_ebss <= __stack_limit)` must be tightened; the
self-test cannot be added by borrowing stack space that the worst-case path
already needs.

The safe-state transition has four steps. Mask interrupts, because a partially
verified image must not be observed by a handler. Disable the actuators that
the hazard analysis names, typically the motor gate drivers and the PWM
outputs, and assert any independent hardware inhibit. Then enter a supervised
loop that services the watchdog only if the platform's safe-state policy
requires a live controller; otherwise let the watchdog reset the device. Do not
call `main()`, and do not print from the reset path unless the debug UART is
known to be initialized and its pins are known to be safe.

The evidence a safety auditor should expect is not a successful boot log. It is
the hazard analysis that names the failure modes, the linker map that proves the
region sizes and stack reservation, the measured WCET of the verifier and the
copy loops, the fault-injection record that shows each `SelfTestError` is
reachable, the test that proves validation precedes the first write, and the
review record for the target adapter's documented pointer conversions. The
self-test is a diagnostic layer, not a replacement for the linker assertions or
for the startup sequence's ordering proof.

### Chapter 2 — Zero-Overhead C++20

#### Exercise 1 — Static image budget

The budget must count each byte once. The given `.rodata` contains both RTTI
descriptors and the eight vtables, so neither can be added on top of it. Define

$$
S_{\text{text}} = S_{\text{.text}} + \left(S_{\text{.rodata}} - S_{\text{rtti}}
- N_v S_v\right)
= 26{,}496 + (4{,}096 - 864 - 224) = 29{,}504\ \text{B}.
$$

The exception term is the two metadata sections only; landing pads are code and
are already inside `.text`:

$$
S_{\text{eh}} = 1{,}152 + 640 = 1{,}792\ \text{B}.
$$

The initial image, flash, and SRAM totals are therefore

$$
S_{\text{image}} = 29{,}504 + 1{,}152 + 2{,}560 + 1{,}792 + 864 + 224
= 36{,}096\ \text{B},
$$

$$
S_{\text{flash}} = 29{,}504 + 1{,}152 + 1{,}792 + 864 + 224
= 33{,}536\ \text{B},
$$

$$
S_{\text{ram}} = 1{,}152 + 2{,}560 + 1{,}024 = 4{,}736\ \text{B}.
$$

| Symbol | Value (B) | Meaning |
| :----- | --------: | :------ |
| \(S_{\text{image}}\) | 36,096 | all sections counted once |
| \(S_{\text{flash}}\) | 33,536 | `.text`, `.rodata`, exception tables, `.data` load image |
| \(S_{\text{ram}}\) | 4,736 | `.data` run image, `.bss`, reserved stack |

The image does not fit: flash is over by

$$
33{,}536 - 32{,}768 = 768\ \text{B}.
$$

SRAM fits with \(8{,}192 - 4{,}736 = 3{,}456\ \text{B}\) free. This is the same
failure shape as the PT-32: flash is exhausted while RAM still has room.

Removing the eight vtables, the RTTI, and the exception metadata removes

$$
8(28) + 864 + 1{,}792 = 224 + 864 + 1{,}792 = 2{,}880\ \text{B}.
$$

The recomputed totals are

$$
S_{\text{image}} = 33{,}216\ \text{B}, \qquad
S_{\text{flash}} = 30{,}656\ \text{B}, \qquad
S_{\text{ram}} = 4{,}736\ \text{B}.
$$

Flash now fits with \(32{,}768 - 30{,}656 = 2{,}112\ \text{B}\) of headroom;
SRAM is unchanged.

The assumptions matter as much as the arithmetic:

1. `.rodata` includes the 864 bytes of RTTI and the 224 bytes of vtables. They
   are subtracted once when forming \(S_{\text{text}}\), or the raw section sum
   is used instead, but never both.
2. `.data` has a flash load image and an SRAM run image. One source byte
   occupies one flash byte and one SRAM byte; the two budgets are separate, so
   this is not double counting.
3. `.bss` occupies SRAM only. It has no flash load image.
4. The 1,024-byte stack is a RAM reservation, not initialized data.
5. `.ARM.exidx` and `.gcc_except_table` are the whole \(S_{\text{eh}}\) term;
   landing-pad instructions are inside `.text` and are not added again.
6. Removing metadata is assumed to leave `.text` unchanged. If `--gc-sections`
   also reclaims vptr stores, landing pads, and RTTI accesses, the saving is
   larger; the conservative calculation does not claim it.

The last assumption is the one a reviewer should challenge with a rebuild.
Section arithmetic predicts; the linker map proves. The difference between the
predicted 2,880 bytes and the observed delta is the code that the source feature
also dragged in.

#### Exercise 2 — Vtable and object layout

The interface has three ordinary virtual functions, `read()`, `write()`, and
`name()`, plus a virtual destructor. The vtable has two header words, three
function slots, and two destructor slots:

$$
S_v = 4\left(2 + n_f + 2\right) = 4(2 + 3 + 2) = 28\ \text{B}.
$$

The offset-to-top word and the `type_info` pointer precede the address point;
the two destructor slots are the complete and deleting destructors. The object
layout is

$$
S_{\text{obj}} = S_{\text{payload}} + 4 + p = 4 + 4 + 0 = 8\ \text{B}.
$$

The payload is one `u32`, and its four-byte size already satisfies the object's
four-byte alignment, so \(p = 0\). Eight implementations produce

| Item | Per class (B) | Eight classes (B) |
| :--- | ------------: | ----------------: |
| vtable | 28 | 224 |
| vptr in one object | 4 | 32 |
| `type_info` object | 8 | 64 |
| name string, padded | 8 | 64 |
| payload | 4 | 32 |
| **vtable plus RTTI** | **44** | **352** |
| **including per-object vptr** | **48** | **384** |

The `type_info` estimate is two words: a vptr and a pointer to the mangled name.
The name `"Sensor"` is six characters plus a null, seven bytes, rounded to eight
for word alignment. A longer class name changes the RTTI column, not the vtable
column. If the implementation uses `dynamic_cast`, the cast routine itself is
code in `.text` and is not part of the 352-byte data term. This table is a
layout estimate; `nm -S` and `readelf -S` give the emitted sizes. The 1,088-byte
term in the Problem also counts vptr stores and longer RTTI names, so it is
larger than the 352-byte ABI data minimum; the audit table separates the terms.

Adding a second polymorphic base with two virtual functions adds one vptr to
every object:

$$
S_{\text{obj}} = S_{\text{payload}} + 4n_{\text{poly}} + p
= 4 + 4(2) + 0 = 12\ \text{B}.
$$

The secondary base needs its own vtable. If it declares only the two ordinary
virtual functions, that table is \(4(2 + 2) = 16\) bytes. If it also declares a
virtual destructor, add the two destructor slots: \(4(2 + 2 + 2) = 24\) bytes.
The number of this-adjustment thunks is one per secondary-base entry point that
must adjust `this`. With two ordinary virtual functions, that is two thunks;
with a virtual destructor as well, the complete and deleting destructors need
their own adjustments, for four. Each thunk is a small code sequence, not a
table word, so it appears in `.text`, not in the vtable-size calculation.

A call through the primary base needs no adjustment and no thunk. That
asymmetry is why multiple inheritance is not simply "one more vtable": the
secondary-base call pays an add-immediate before the indirect branch, and the
object pays a second vptr even when the second base is never used.

#### Exercise 3 — Binary-search bound

Let \(n = \mathit{high} - \mathit{low}\) be the number of candidates. The loop
chooses

$$
\mathit{mid} = \mathit{low} + \left\lfloor \frac{n}{2} \right\rfloor
$$

and performs one comparison, `entries_[mid] < key`. The two possible next
intervals have sizes

$$
n_1 = \left\lfloor \frac{n}{2} \right\rfloor,
\qquad
n_2 = n - \left\lfloor \frac{n}{2} \right\rfloor - 1
= \left\lceil \frac{n}{2} \right\rceil - 1.
$$

For every \(n \ge 2\), the larger is \(n_1 = \lfloor n/2 \rfloor\): at \(n=2\)
the sizes are 1 and 0, at \(n=3\) they are 1 and 1, and at \(n=4\) they are 2 and
1. Therefore the worst-case comparison count \(T(n)\) satisfies

$$
T(0) = 0, \qquad T(1) = 1, \qquad
T(n) = 1 + T\left(\left\lfloor \frac{n}{2} \right\rfloor\right)
\quad (n \ge 2).
$$

Claim: \(T(n) = \lfloor \log_2 n \rfloor + 1\) for \(n \ge 1\). For the base
case, \(T(1) = 1 = 0 + 1\). For the inductive step, let
\(k = \lfloor \log_2 n \rfloor\), so \(2^k \le n < 2^{k+1}\). Then

$$
2^{k-1} \le \left\lfloor \frac{n}{2} \right\rfloor < 2^k,
$$

so the induction hypothesis gives
\(T(\lfloor n/2 \rfloor) = (k-1) + 1 = k\), and

$$
T(n) = 1 + k = \left\lfloor \log_2 n \right\rfloor + 1.
$$

This is the bound on the lower-bound loop. After the loop, `find_index()`
performs at most one more comparison, `key < entries_[low]`, to reject an
insertion point that is not an exact match. The strict worst case is therefore

$$
T_{\text{find}}(N) \le \left\lfloor \log_2 N \right\rfloor + 2.
$$

The extra comparison is necessary with a `<`-only interface: the last loop
comparison establishes `!(entries_[low] < key)`, which does not establish
`!(key < entries_[low])` when the two values are equivalent. The
information-theoretic lower bound for \(N+1\) outcomes is
\(\lceil \log_2(N+1) \rceil = \lfloor \log_2 N \rfloor + 1\), so the
implementation is within one comparison of the optimum.

| \(N\) | Loop bound \(\lfloor \log_2 N \rfloor + 1\) | With equality gate | Linear scan |
| ----: | ------------------------------------------: | -----------------: | ----------: |
| 5 | 3 | 4 | 5 |
| 64 | 7 | 8 | 64 |
| 1000 | 10 | 11 | 1000 |

The linear comparison is the worst case for an unsuccessful scan; an exact
match at the last position also costs \(N\) comparisons. The binary search wins
because the table is sorted, and the table stays sorted by construction: the
`consteval` factory rejects an unsorted non-type template argument.

The boundary tests use a five-entry table \(e_0 < e_1 < e_2 < e_3 < e_4\):

| Case | Key | Expected `find_index` | What it proves |
| :--- | :-- | --------------------: | :------------- |
| first entry | \(e_0\) | 0 | the left edge is reachable |
| last entry | \(e_4\) | 4 | the right valid index is reachable |
| below first | \(< e_0\) | 5 | the gate rejects insertion point 0 |
| above last | \(> e_4\) | 5 | `low == N` exits without a gate |
| interior miss | \(e_1 < k < e_2\) | 5 | an insertion point is not a match |
| duplicate | \(k = e_1 = e_2\) | 1 | lower bound returns the first copy |

The duplicate case assumes the table permits equivalent keys; `sorted()` rejects
only a decrease, so duplicates are legal and the first one wins. If the design
requires unique keys, the factory must reject `!(entries[i-1] < entries[i])` as
well.

The absent result is \(N\), not \(-1\), for four reasons. First,
`find_index()` returns `usize`; \(-1\) would wrap to a large value and require a
signed conversion at every call. Second, \(N\) is the one-past-the-end index and
cannot collide with a valid entry, so the result stays in the closed range
\([0,N]\). Third, `find()` and `contains()` both reduce to one `index < N` test,
with no pointer comparison. Fourth, a signed sentinel would force a second
comparison and a signed/unsigned conversion, which is exactly the kind of
implicit conversion MISRA C++:2023 rejects.

#### Exercise 4 — Write-one-to-clear policy

A write-one-to-clear register clears a bit when software writes a one to it;
writing zero leaves that bit unchanged. The policy therefore writes the caller's
mask directly and never reads the register first.

```cpp
namespace embedded::hal {

struct ReadNone {
  static constexpr bool readable = false;
  static constexpr bool writable = false;
};

struct WriteOneToClear {
  static constexpr bool readable = false;
  static constexpr bool writable = true;

  template <typename RegisterType>
  static void write(typename RegisterType::Value mask) noexcept {
    RegisterType::write(mask);
  }
};

using StatusW1c =
    Register<0x4000'0010u, 4u, Access::write_only>;
using ClearAck =
    PolicyRegister<StatusW1c, ReadNone, WriteOneToClear>;

}  // namespace embedded::hal
```

`ReadNone` supplies the "no read policy" half of the composition. `PolicyRegister`
requires `ReadPolicyType::readable || WritePolicyType::writable`; the
write policy satisfies it. The call

```cpp
embedded::hal::ClearAck::write(embedded::hal::bit(0));
```

emits one store of `0x0000_0001` to the status register. Bit 0 set clears the
ACK flag; the other fifteen low-half bits are zero, so no other flag is touched.

The read rejection happens at three levels. First,
`PolicyRegister<StatusW1c, ReadOnce, WriteOneToClear>` fails the class
`static_assert` because `StatusW1c::access == Access::write_only` and
`ReadOnce::readable` is true. Second, `ClearAck::read()` fails the function
`static_assert` because `ReadNone::readable` is false. Third, even a direct
`StatusW1c::read()` fails the `Register` assertion for a write-only register.
A status register that the hardware permits reading but the driver exposes as
write-only uses `Access::read_write`; the second check still rejects
`ClearAck::read()`, because the policy, not the register, decides the view.

`Field::set(1)` is the wrong operation because it is a read-modify-write:

```cpp
using StatusRw = Register<0x4000'0010u, 4u, Access::read_write>;
using Ack = Field<StatusRw, 0x0000'0001u, 0u>;
Ack::set(1u);  // reads the status register, then writes (raw & ~1) | 1
```

Suppose the status register reads as `0x0000_00F1`, with `ACK` and several
other W1C flags set. `Field::set(1)` computes

$$
\mathit{raw} \mathbin{\&} \lnot 1 \mathbin{|} 1
= 0x0000\_00F1,
$$

and writes that value back. Writing one to every set flag clears all of them,
including flags the driver never intended to acknowledge. If the field were
wider, the masked value would be shifted into place and the same collateral
clear would occur across the field. The correct operation is

```cpp
StatusRw::write(0x0000'0001u);  // clear ACK only
```

or `ClearAck::write(mask)` for the policy view. The zero bits in the mask leave
the corresponding flags unchanged, which is the hardware contract.

The host-test plan uses a fake register with the same static surface as the
target type:

```cpp
struct FakeW1c {
  using Value = u32;
  static constexpr std::uintptr_t address = 0x4000'0010u;
  static constexpr u32 width = 4u;
  static constexpr Access access = Access::write_only;
  static inline u32 reads = 0u;
  static inline u32 writes = 0u;
  static inline u32 last = 0u;

  static Value read() noexcept { ++reads; return last; }
  static void write(Value value) noexcept { ++writes; last = value; }
};
```

Construct `PolicyRegister<FakeW1c, ReadNone, WriteOneToClear>`, call
`write(0x0000_0001u)`, and assert

$$
\mathit{reads} = 0, \qquad \mathit{writes} = 1, \qquad
\mathit{last} = 0x0000\_0001.
$$

The write counter proves exactly one bus store; the read counter proves the
policy did not perform a read-modify-write. A second test uses a read-write
variant of the fake, seeds the raw value with `0x0000_00F1`, calls the
`Field::set` equivalent, and asserts that the recorded write is
`0x0000_00F1`, not `0x0000_0001`; the read counter is 1, which is the
read-modify-write the policy avoids. That is the collateral clear in executable
form. Finally, a scratch translation unit attempts
`ClearAck::read()` and `PolicyRegister<FakeW1c, ReadOnce, WriteOneToClear>` and
must fail to compile with the named assertion messages. The negative build is
the proof of the access rule; a runtime test cannot prove a compile-time
rejection.

#### Exercise 5 — Binary audit and lifetime bug

Each symbol names a source feature and a replacement:

| Symbol | Source feature | Replacement | Audit evidence |
| :----- | :------------- | :---------- | :------------ |
| `_ZTV6Sensor` | virtual functions and a virtual destructor on `Sensor`; the vtable is emitted even if every call is direct | CRTP `SensorBase<Derived>`, or `PolicyRegister` for register access | no `_ZTV*` in `nm`; `sizeof(Adc) == sizeof(payload)` |
| `_ZTI6Sensor` | RTTI for `typeid(sensor).name()`, `dynamic_cast`, or a polymorphic class compiled with RTTI enabled | an explicit `enum class SensorKind : u8` tag and an integer comparison; `-fno-rtti` | no `_ZTI*` or `_ZTS*`; no type-name string |
| `__cxa_atexit` | a static object with a non-trivial destructor, a function-local static, or a type-erased callback whose capture has a destructor | `PlacementBuffer<T>` with explicit `destroy()`, trivial static data, `constexpr` tables | no `__cxa_atexit` or `__cxa_guard_*`; destructor list empty |
| `_Unwind_Resume` | a `throw`, a `try`/`catch`, or a cleanup path for a non-trivial local | `Expected<T, E>` with a tag branch; `-fno-exceptions` | empty `.gcc_except_table`; no `_Unwind_*` in the driver path |
| `operator new` | heap allocation behind `std::function`, `std::shared_ptr`, `std::vector`, `std::string`, or a direct `new` | fixed-capacity `std::array`, `PlacementBuffer<T>`, a static driver table | no `operator new` or `operator delete`; fixed `.bss` |

The vtable and typeinfo replacements are not merely smaller; they remove the
runtime choice that created the cost. A CRTP call is a direct call after a
compile-time cast, and a tag comparison is one integer branch. The exception
replacement is a value with a discriminant, so the caller handles failure on
the normal path. The allocation replacement is static storage, so its capacity
is visible in the map file and its lifetime is explicit.

The `__cxa_atexit` row deserves a separate note. Removing the destructor call
does not remove the registration if a static object still has a non-trivial
destructor. A `PlacementBuffer<T>` whose own destructor is trivial does not
register, because it does not destroy a live `T`; the owner calls `destroy()`
at the point the protocol defines. That is the same contract as a C driver's
`init`/`deinit` pair, and it is why the buffer is not a smart pointer.

Now consider the lifetime bug:

```cpp
template <typename T>
class BadBuffer {
 public:
  template <typename... Args>
  T& emplace(Args&&... args) noexcept {
    ::new (static_cast<void*>(storage_)) T(static_cast<Args&&>(args)...);
    return *reinterpret_cast<T*>(storage_);  // no std::launder
  }

 private:
  alignas(T) std::byte storage_[sizeof(T)];
};
```

`storage_` is an array of bytes, not a `T`. The placement-new expression begins
the lifetime of a `T` nested inside that array and returns a pointer to the new
object. The `reinterpret_cast<T*>(storage_)` instead starts from the address of
the array and produces a pointer to the storage location. After the new object
has been created, that pointer is not automatically a pointer to the new object;
the standard's lifetime rules require `std::launder` when a pointer is computed
from the storage rather than obtained from the new expression. Reading or
writing through the unlaundered pointer is undefined behaviour, even though the
address value is the same on Cortex-M.

The second failure is reuse. Constructing a second `T` in the same storage ends
the first object's lifetime. Any pointer to the first object, including one
saved from the first placement-new expression, is invalid; the second object
needs its own pointer. A buffer that caches the first pointer and reconstructs
without refreshing it reads a dead object. The host test must construct,
destroy, construct a different value, and assert that the second read sees the
second value and that the constructor and destructor counters are balanced.

There are two correct fixes. The first is the chapter's: store the exact pointer
returned by placement new in a member, and use that member in `get()`. The
pointer is obtained from the new expression, so no cast and no launder is
needed. The second is to recompute the address on every access and apply the
launder rule:

```cpp
return *std::launder(reinterpret_cast<T*>(storage_));
```

The second form is correct only while the object whose lifetime began in that
storage is still alive; after reuse it must be recomputed, and it repeats the
cast on every access. The first form costs one four-byte pointer in the buffer
and makes the lifetime proof local to `emplace()` and `destroy()`. On a 32 KiB
part, four bytes is the cheaper side of that trade. The third apparent fix,
casting a runtime integer to `T*`, is not a fix at all: it moves the address into
the program as data, defeats the compile-time address rule, and is the conversion
the HAL layer exists to confine.

The audit closes the loop. `nm` proves the symbols are absent, `size -A` proves
the sections shrank, and the host test proves the replacement performs the same
single register access and the same object construction. A build that merely
compiles with `-fno-exceptions -fno-rtti` proves none of the three.

### Chapter 3 — Exceptions, NVIC Latency

#### Exercise 1 — Entry and nested latency

The entry latency is the sum of the four phases named in the chapter:

$$
L_{\text{entry}} = c_{\text{stack}} + c_{\text{vec}} + c_{\text{refill}} + c_{\text{first}}
= 12 + 3 + 12 + 7 = 34\ \text{cycles}.
$$

At \(f_{\text{HCLK}} = 170\ \text{MHz}\),

$$
T_{\text{entry}} = \frac{L_{\text{entry}}}{f_{\text{HCLK}}}
= \frac{34}{170\times10^6}
= 200\ \text{ns}.
$$

The handler reaches its critical store 58 cycles after the first handler
instruction, so \(C_{\text{crit}} = 58\) and, with no non-preemptible blocking
interval (\(B = 0\)),

$$
T_{\text{react}} = \frac{L_{\text{entry}} + C_{\text{crit}} + B}{f_{\text{HCLK}}}
= \frac{34 + 58 + 0}{170\times10^6}
= \frac{92}{170\times10^6}
= 541.2\ \text{ns}.
$$

For the nested case, \(N = 3\) higher-group handlers preempt the 250-cycle
target. Each of the four handlers pays one entry and one return, and each
handler's own cost is charged once:

$$
L_{\text{complete}}(3) = (3+1)(L_{\text{entry}} + L_{\text{return}})
+ \sum_{k=0}^{3} C_k
= 4(34 + 12) + (250 + 420 + 380 + 640).
$$

$$
L_{\text{complete}}(3) = 4 \times 46 + 1690 = 184 + 1690 = 1874\ \text{cycles}.
$$

$$
T_{\text{complete}} = \frac{1874}{170\times10^6}
= 11.02\ \mu\text{s}.
$$

The valve adds 3 ms, so the requirement-to-command time is

$$
T_{\text{total}} = 3\ \text{ms} + 11.02\ \mu\text{s}
= 3.011\ \text{ms}.
$$

The 20 ms deadline is met with \(20 - 3.011 = 16.989\ \text{ms}\) of margin.
The useful warning is that the 200 ns entry figure is not the number to report
for an output written late in the handler. One 640-cycle preemptor alone adds
\(46 + 640 = 686\) cycles, or \(4.04\ \mu\text{s}\), which is more than twenty
times the raw entry latency. The deadline still holds because the valve, not the
software, dominates; the software term is bounded rather than negligible by
accident.

#### Exercise 2 — Grouping arithmetic

With `AIRCR.PRIGROUP = 5` on a four-bit implementation,

$$
b_g = \min(7 - 5, 4) = 2, \qquad b_s = 4 - 2 = 2.
$$

The group is the upper two bits of the implemented nibble and the subpriority is
the lower two bits. The bytes decode as follows:

| Entry | Byte | Nibble | Nibble binary | Group | Sub | Decode |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| A | `0x00` | `0x0` | `0000` | 0 | 0 | group 0, sub 0 |
| B | `0x40` | `0x4` | `0100` | 1 | 0 | group 1, sub 0 |
| C | `0x50` | `0x5` | `0101` | 1 | 1 | group 1, sub 1 |
| D | `0x60` | `0x6` | `0110` | 1 | 2 | group 1, sub 2 |
| E | `0xA0` | `0xA` | `1010` | 2 | 2 | group 2, sub 2 |

With B, C, and D pending together, all three are in group 1. No one preempts
another, because preemption requires a strictly lower group number. The
subpriority only orders them when the NVIC has to choose among simultaneously
pending exceptions. B has subpriority 0, C has 1, and D has 2, so the order is
B, then C, then D. B runs to completion; C is selected at B's exception return;
D is selected at C's.

If B is active and C and D are pending, the execution priority is group 1. C and
D are also group 1, so neither satisfies the strict inequality and neither
preempts. At B's return, C runs first (subpriority 1), then D (subpriority 2).
The same rule means that C, arriving while B is active, waits for B even though
the two have different subpriorities.

If A becomes pending while B is active, A's group is 0 and B's group is 1, so
\(0 < 1\) and A preempts at the next instruction boundary. If A, B, C, and D are
all pending together, A runs first, then the B/C/D sequence.

This grouping provides \(2^{b_g} = 2^2 = 4\) preemption levels, one per group,
and \(2^{b_s} = 4\) sublevels within each group. The product is 16, the number
of distinct priority bytes. Subpriority does not create a preemption level: two
exceptions in the same group never preempt each other. E, in group 2, is less
urgent than every group-1 entry and runs only after all of B, C, and D have
completed. The header's `preemption_priority(0x50, PriorityGroup::prigroup5)`
returns 1 and `subpriority(0x50, PriorityGroup::prigroup5)` returns 1, which
confirms the hand decode.

#### Exercise 3 — Compile-time priority proof

The table records the IRQ number, the priority byte as it will be written to
`NVIC->IP[n]`, and whether the entry is a safety function. The predicate extracts
the group with `preemption_priority` and requires every safety group to be
strictly less than every non-safety group:

```cpp
#include <array>

#include "hal/ch03_nvic_fault.hpp"
#include "test_support.hpp"

namespace {

using embedded::hal::PriorityGroup;
using embedded::hal::preemption_priority;
using embedded::u8;

struct PriorityEntry {
  u8 irq;
  u8 priority;
  bool safety;
};

constexpr std::array<PriorityEntry, 4> kPriorityTable{{
    {40u, 0x00u, true},
    {18u, 0x80u, false},
    {19u, 0x90u, false},
    {41u, 0xC0u, false},
}};

constexpr bool safety_dominates(
    const std::array<PriorityEntry, 4>& table) noexcept {
  for (const PriorityEntry& safety : table) {
    if (!safety.safety) {
      continue;
    }
    for (const PriorityEntry& other : table) {
      if (other.safety) {
        continue;
      }
      if (preemption_priority(safety.priority, PriorityGroup::prigroup4) >=
          preemption_priority(other.priority, PriorityGroup::prigroup4)) {
        return false;
      }
    }
  }
  return true;
}

static_assert(safety_dominates(kPriorityTable),
              "a safety IRQ shares a group with a non-safety IRQ");

// A failing static_assert cannot be part of a passing build, so the negative
// case is exercised at run time. It proves the predicate is not vacuous.
constexpr std::array<PriorityEntry, 4> kSharedGroupTable{{
    {40u, 0x00u, true},
    {18u, 0x00u, false},
    {19u, 0x90u, false},
    {41u, 0xC0u, false},
}};

}  // namespace

void test_priority_proof() {
  CHECK(safety_dominates(kPriorityTable));
  CHECK(!safety_dominates(kSharedGroupTable));
  CHECK(preemption_priority(0x00u, PriorityGroup::prigroup4) == 0u);
  CHECK(preemption_priority(0x80u, PriorityGroup::prigroup4) == 4u);
  CHECK(preemption_priority(0x90u, PriorityGroup::prigroup4) == 4u);
  CHECK(preemption_priority(0xC0u, PriorityGroup::prigroup4) == 6u);
}
```

With `PRIGROUP = 4`, \(b_g = 3\), so the group is the implemented nibble shifted
right by one: `0x00` is group 0, `0x80` and `0x90` are both group 4, and `0xC0`
is group 6. The valid table satisfies \(0 < 4\), \(0 < 4\), and \(0 < 6\). The
shared table changes the ADC to `0x00`, making the safety group equal to the
ADC group; the predicate returns false, and the `static_assert` would reject
that table at compile time.

A runtime check cannot replace the `static_assert` for a fixed configuration.
It can be compiled out of a release build, it runs only after startup has
programmed the priorities, and it checks whichever table object the code
happened to reach rather than every build of the table. Worse, the bytes
actually written to `NVIC->IP` can be hand-written in an initialization
function and diverge from the table the check examines. The `static_assert`
makes the invalid configuration unbuildable, before any interrupt can fire, and
the host test's negative case proves the predicate rejects the shared group
rather than accepting everything.

#### Exercise 4 — HardFault diagnosis

Split `CFSR = 0x0000_8200` into its three subregisters:

| Field | Bits | Value | Decode |
| :--- | :--- | :--- | :--- |
| `MMFSR` | `[7:0]` | `0x00` | No MemManage fault; `MMARVALID = 0` |
| `BFSR` | `[15:8]` | `0x82` | `PRECISERR` (bit 1) and `BFARVALID` (bit 7) |
| `UFSR` | `[31:16]` | `0x0000` | No UsageFault |

`BFSR = 0x82` is `1000_0010`: bit 1 is `PRECISERR`, a precise data bus error,
and bit 7 is `BFARVALID`. There is no `IBUSERR`, `IMPRECISERR`, `UNSTKERR`, or
`STKERR`. `HFSR = 0x4000_0000` sets bit 30, `FORCED`, so the BusFault escalated
to HardFault. That is the expected result when `SHCSR.BUSFAULTENA` is clear: the
configurable BusFault handler is disabled, so the processor takes HardFault and
records the original cause in `CFSR`.

`BFAR = 0x5000_0000` is valid because `BFARVALID` is set. `MMFAR` is not valid,
because `MMARVALID` is clear. On the STM32G4, `0x5000_0000` is the ADC register
block, so the first diagnostic question is whether the ADC clock was enabled
before the store. The fault is precise, which means the store did not complete;
the peripheral state is not trustworthy.

`EXC_RETURN = 0xFFFF_FFED` decodes as follows:

| Bit | Value | Meaning |
| :--- | :--- | :--- |
| 4 | 0 | Extended frame, 104 bytes including the 18-word FP area |
| 3 | 1 | Return to thread mode |
| 2 | 1 | The frame is on `PSP` |
| 1 | 0 | Always zero in the valid encodings |
| 0 | 1 | `EXC_RETURN` marker |

The faulting thread used the process stack and had a live FP context. Because
the frame is extended, the basic frame begins 18 words above the captured
`PSP`: `PC` is at `PSP + 0x60`, not `PSP + 0x18`, and `xPSR` is at
`PSP + 0x64`. `frame_from_stack(psp, 0xFFFF_FFED)` performs that adjustment.
The handler itself runs on `MSP`, so it must read `PSP` to find the frame.

The first three actions of the fault handler are:

1. Capture the record before clearing anything: save `LR` (`EXC_RETURN`) and
   `PSP` at handler entry, before any function call can clobber them; read
   `CFSR`, `HFSR`, `MMFAR`, and `BFAR`, copy the stacked `PC` and `xPSR`, then
   clear the write-one-to-clear bits in `CFSR` and `HFSR`. Store the record in
   a `.noinit` region that reset does not erase.
2. Drive the outputs to the hazard-defined safe state: open the hydraulic dump
   valve, disable the motor PWM, and apply the brake. This happens before reset,
   because reset takes time and the ram may still be moving.
3. Reset the MCU or wait for the watchdog. Do not return to the faulting
   instruction; a precise store that faulted has not completed, and the thread's
   register and memory state cannot be trusted to resume.

The safe-state decision is therefore to latch the fault and stop the machine,
not to attempt recovery in place. A bus fault on a peripheral register can mean
a missing clock, a bad address, or a peripheral that has been reset; retrying
the same store in the same context faults again. If reset is suppressed for
diagnostics, the outputs must remain in the safe state for the entire waiting
period.

The `SHCSR` bit that would have kept the fault at BusFault priority is
`BUSFAULTENA`, bit 17 (`0x0002_0000`). With it set, a precise data bus fault in
thread mode enters the BusFault handler with `HFSR.FORCED` clear. If the fault
occurs inside a handler whose priority is equal to or more urgent than the
BusFault priority, the fault can still escalate, so the BusFault priority must
also be more urgent than the handlers that can fault.

#### Exercise 5 — Tail-chain and late-arrival timing

Take cycle 0 as the completion of A's last instruction. B is pending in the same
group.

| Case | Calculation | B or C first instruction |
| :--- | :--- | :--- |
| B tail-chained at A's return | \(0 + 6\) | cycle 6 |
| B after a full return and fresh entry | \(0 + 12 + 34\) | cycle 46 |
| C higher group at cycle 4 of A's stacking | \(12 + 6\) | cycle 18 |
| C higher group at cycle 50, after A's first instruction | \(50 + 34\) | cycle 84 |

The tail-chain reuses the frame already on the stack. It skips the 12-cycle
unstacking and the thread-mode excursion, so B starts 6 cycles after A's last
instruction. A full return plus a fresh entry costs \(12 + 34 = 46\) cycles, so
tail-chaining saves 40 cycles.

Late arrival is different. At cycle 4, A's 12-cycle stacking is already in
progress. The core cannot discard the words it has written; it finishes the
committed stacking and substitutes C's vector before the first handler
instruction. The switch adds about 6 cycles to the entry that was already under
way, so C's first instruction is at \(12 + 6 = 18\). A full second entry after
A's frame completed would have cost \(12 + 34 = 46\) cycles, so late arrival
saves 28 cycles in this case.

At cycle 50, A has already executed its first instruction at cycle 34. C's
arrival is a normal preemption, not a late arrival: the hardware stacks A's
handler context and performs a full 34-cycle entry, so C's first instruction is
at \(50 + 34 = 84\). The 6-cycle late-arrival penalty does not apply because no
stacking was in progress when C asserted.

The press brake is the cycle-50 case with C's group set equal to A's group: the
safety edge arrives while the ADC handler is already running, but the brake is
not in a strictly more urgent group. The higher-group late arrival therefore
never occurs, and the brake does not preempt. At A's return the brake is pending,
but so is the ADC again; both have the same group, and IRQ 18 wins the
exception-number tie-break over IRQ 40. The 6-cycle tail-chain is awarded to the
ADC, not to the brake. In the overloaded case the ADC is pending at every
return, so the brake never becomes the selected exception and its wait is
unbounded. The press brake's 63 ms delay is one observation of that unbounded
wait, not a missing 6-cycle optimization.

The 6-cycle tail-chain is therefore not a safety mechanism. It accelerates
whichever exception wins the group, subpriority, and exception-number
arbitration. Only the strict group inequality makes the safety path independent
of the aggressor's execution time. With that inequality in place, the brake
preempts the ADC directly (34 cycles) or late-arrives during the ADC's entry
(18 cycles), and the tail-chain is no longer needed to bound the safety path.

### Chapter 4 — DMA Memory Ordering

#### Exercise 1 — Bandwidth and deadline

The transfer is 512 bytes on a 32-bit AHB at \(f_{\text{HCLK}} = 170\ \text{MHz}\). Three masters compete, each beat pays two wait states, and arbitration adds one cycle per beat. The raw beat rate is four bytes per clock, so the effective bandwidth of one master is

$$
B_{\text{eff}} = \frac{4\,f_{\text{HCLK}}}{M_{\text{asters}}\,(1 + w_s + a)}
= \frac{4 \times 170\times10^6}{3 \times (1 + 2 + 1)}
= \frac{680\times10^6}{12}
= 56.67\times10^6\ \text{B/s}.
$$

The transfer time follows from the byte count:

$$
T_{\text{transfer}} = \frac{N_{\text{bytes}}}{B_{\text{eff}}}
= \frac{512}{56.67\times10^6}
= 9.04\ \mu\text{s}.
$$

The worst-case response adds the arbitration boundary before the first beat and charges every beat the full three-master round:

$$
R_{\text{transfer}} =
\left(\left\lceil \frac{512}{4} \right\rceil + 1\right)
\frac{3 \times (1 + 2 + 1)}{170\times10^6}
= (128 + 1)\frac{12}{170\times10^6}
= \frac{1548}{170\times10^6}
= 9.11\ \mu\text{s}.
$$

The M7 handoff maintains the cache one 32-byte line at a time. A 512-byte buffer spans

$$
N_{\text{lines}} = \left\lceil \frac{512}{32} \right\rceil = 16
$$

lines, so

$$
T_{\text{handoff}} =
\frac{c_{\text{dmb}} + N_{\text{lines}}\,c_{\text{cache}}}{f_{\text{HCLK}}}
= \frac{2 + 16 \times 32}{170\times10^6}
= \frac{514}{170\times10^6}
= 3.02\ \mu\text{s}.
$$

If the deadline covers the transfer and the CPU-side handoff, the total is

$$
T_{\text{total}} = R_{\text{transfer}} + T_{\text{handoff}}
= 9.11 + 3.02 = 12.13\ \mu\text{s}.
$$

The 20-microsecond deadline holds with \(20 - 12.13 = 7.87\ \mu\text{s}\) of margin, or 39.4 percent. The margin belongs to the worst case, not the average: if a fourth master is added later, the response term rises from \(3 \times 4 = 12\) to \(4 \times 4 = 16\) cycles per beat, \(R_{\text{transfer}}\) becomes \(129 \times 16 / 170\times10^6 = 12.14\ \mu\text{s}\), and the total becomes \(15.16\ \mu\text{s}\). The deadline still holds, but the margin falls to 4.84 microseconds. A budget that used the 9.04-microsecond average would have hidden that growth.

#### Exercise 2 — Register decode

Write `CCR = 0x0000_00D1` as 16 bits:

```text
bit  15 14 13 12 11 10  9  8  7  6  5  4  3  2  1  0
val   0  0  0  0  0  0  0  0  1  1  0  1  0  0  0  1
```

The decoded fields are:

| Field | Bits | Value | Meaning |
| :---- | :--- | :---- | :------ |
| `EN` | `[0]` | 1 | Channel enabled |
| `DIR` | `[4]` | 1 | Memory-to-peripheral |
| `CIRC` | `[5]` | 0 | Normal mode, not circular |
| `PINC` | `[6]` | 1 | Peripheral address increments |
| `MINC` | `[7]` | 1 | Memory address increments |
| `PSIZE` | `[9:8]` | 00 | 8-bit peripheral transfers |
| `MSIZE` | `[11:10]` | 00 | 8-bit memory transfers |
| `PRIO` | `[13:12]` | 00 | Low priority |
| `MEM2MEM` | `[14]` | 0 | Not memory-to-memory mode |

`CNDTR = 0x0000_0040` is 64 data items. Because both `PSIZE` and `MSIZE` are 00, each item is one byte, so the remaining payload is

$$
N_{\text{remaining}} = 64 \times 1 = 64\ \text{B}.
$$

If the design intended 32-bit items, `PSIZE` and `MSIZE` would both have to be 10, which adds `0x0A00` to `CCR`; the given value does not, and 64 items would then mean 256 bytes. The given register says 64 bytes.

`ISR = 0x0000_0007` sets bits 0, 1, and 2:

| Field | Bit | Value | Meaning |
| :---- | :-- | :---- | :------ |
| `GIF1` | `[0]` | 1 | At least one channel-1 event is pending |
| `TCIF1` | `[1]` | 1 | Transfer complete |
| `HTIF1` | `[2]` | 1 | Half transfer |
| `TEIF1` | `[3]` | 0 | No transfer error |

The direction is memory-to-peripheral, and `CIRC = 0` means the channel is in normal mode.

Two consistency checks matter. First, both increment bits are set while `MEM2MEM = 0`. For a normal memory-to-peripheral transfer from a buffer to a fixed peripheral data register, the memory address increments and the peripheral address stays fixed, so the correct value would be `CCR = 0x0000_0091` (`EN | DIR | MINC`). The given `0xD1` adds `PINC`. That combination is legal hardware only if the destination peripheral really expects an incrementing address, which a UART data register does not. If the intent was a memory-to-memory copy, `MEM2MEM` must also be set; with `MEM2MEM = 0`, the descriptor is misconfigured for either normal use.

Second, in normal mode a completed transfer clears `EN` and leaves `CNDTR = 0`. The snapshot has `EN = 1`, `CNDTR = 64`, and `TCIF1 = 1`, so it cannot be a channel that has just finished. The consistent reading is a channel that was re-armed (reload `CNDTR`, set `EN`) before the stale flags were cleared, or a register snapshot taken across a re-arm. Firmware should clear the flags before re-arming and should never poll a flag it has not cleared.

The exact `IFCR` value that clears transfer-complete and half-transfer without writing the global-clear bit is

$$
\text{IFCR} = 2^1 + 2^2 = 0x0000_0006.
$$

Bit 0 (`CGIF1`) is zero in that write, so the global flag is not cleared directly. On STM32G4 `GIF1` is the logical OR of `TCIF1`, `HTIF1`, and `TEIF1`; once the two source flags fall, `GIF1` falls with them. There is no write that clears the sources and leaves the OR standing, because the OR is combinational.

#### Exercise 3 — Double-buffer ownership

Start from the default state of `DoubleBuffer<u32, 8>`: `write_index_ = 0`, `read_index_ = 0`, `write_ready_ = false`, `published_ = false`, `publish_count_ = 0`, `swap_count_ = 0`. The call sequence and the state after each call are:

| Step | Call | `write_index_` | `read_index_` | `write_ready_` | `published_` | `publish_count_` | `swap_count_` | Result |
| :--- | :--- | :------------- | :------------ | :------------- | :----------- | :--------------- | :------------ | :----- |
| 0 | initial state | 0 | 0 | false | false | 0 | 0 | — |
| 1 | `swap()` | 0 | 0 | false | false | 0 | 0 | false |
| 2 | `read_span()` | 0 | 0 | false | false | 0 | 0 | empty span |
| 3 | `publish()` | 0 | 0 | false | false | 0 | 0 | false |
| 4 | `write_span()` | 0 | 0 | true | false | 0 | 0 | span over half 0 |
| 5 | `publish()` | 1 | 0 | false | true | 1 | 0 | true |
| 6 | `publish()` | 1 | 0 | false | true | 1 | 0 | false |
| 7 | `write_span()` | 1 | 0 | true | true | 1 | 0 | span over half 1 |
| 8 | `publish()` | 1 | 0 | true | true | 1 | 0 | false |
| 9 | `swap()` | 1 | 0 | true | false | 1 | 1 | true |
| 10 | `publish()` | 0 | 1 | false | true | 2 | 1 | true |
| 11 | `swap()` | 0 | 1 | false | false | 2 | 2 | true |
| 12 | `swap()` | 0 | 1 | false | false | 2 | 2 | false |

The test that produces this table is:

```cpp
void test_double_buffer_ownership() {
  embedded::hal::DoubleBuffer<embedded::u32, 8> buffer;

  CHECK(!buffer.swap());
  CHECK(buffer.read_span().empty());
  CHECK(!buffer.publish());

  auto first = buffer.write_span();
  CHECK(first.size() == 8u);
  CHECK(buffer.publish());
  CHECK(!buffer.publish());

  auto second = buffer.write_span();
  CHECK(second.size() == 8u);
  CHECK(!buffer.publish());
  CHECK(buffer.swap());
  CHECK(buffer.publish());
  CHECK(buffer.swap());
  CHECK(!buffer.swap());
}
```

Step 1 proves that `swap()` cannot succeed without a published half. Step 3 proves that `publish()` cannot succeed before a `write_span()`. Steps 6 and 8 prove that `publish()` cannot succeed twice without an intervening `swap()`.

Step 8 is the important one. `write_span()` sets `write_ready_ = true` and leaves `write_index_ = 1`, so the producer has a half ready. But `published_` is still true from step 5: `read_index_ = 0`, and the consumer owns half 0. If `publish()` succeeded, it would execute `read_index_ = 1`, replacing the consumer's half with the producer's next half. The consumer's next `read_span()` would return half 1 while the producer started overwriting half 0, so the frame the consumer was reading would be lost or mixed. The `published_` flag is therefore the consumer's ownership token, not a duplicate of `write_ready_`; only `swap()` clears it.

Step 9 shows the correct handshake. `swap()` clears `published_` but leaves `write_ready_ = true`, because the producer's pending half 1 is still valid. Step 10 can then publish that half, sets `read_index_ = 1`, toggles `write_index_` to 0, and increments `publish_count_` to 2. Step 11 releases half 1, and step 12 fails because there is no published half left. The test fails if any of the five rejection checks returns true, if either span has the wrong size, or if the two successful publishes are not paired with a successful swap.

#### Exercise 4 — Stale UART frame

The handler polls `DMA_ISR.GIF1`, reads the 64-byte buffer at `-O2` on a Cortex-M7, and clears `GIF1` with `IFCR.CGIF1`. The buffer is in DMA-capable SRAM, so the CCM-address pitfall does not apply. Two operations are missing, and a third is in the wrong position for a circular channel.

1. **Missing acquire after the flag load.** The compiler may hoist the payload loads above the polling loop because it cannot see that the DMA engine writes the buffer. The core may also commit an independent payload load before the flag load becomes visible. Insert a `DMB SY` plus a compiler barrier after `GIF1` is observed and before any payload load. In C++20 this is `std::atomic_thread_fence(std::memory_order_acquire)` on the flag's atomic, or an explicit `OrderingBarrier::acquire()` in this book's model.

2. **Missing D-cache invalidate.** A 64-byte buffer aligned to 32 bytes spans two lines. The DMA engine writes SRAM and does not touch the D-cache, so a valid clean line can still hold the previous frame. After the acquire and before the payload loads, write `SCB->DCIMVAC` for the line at `buffer + 0` and for the line at `buffer + 32`, or use `SCB->DCISW` for a set/way invalidate. Follow the maintenance with `DSB` so the invalidation completes; add `ISB` as a safe pipeline flush.

3. **The clear must not run before the copy.** Clearing `GIF1` first acknowledges a completion the CPU has not consumed, and a second completion during the copy is then erased. Clearing after the copy is correct only if the channel cannot complete another transfer during the copy. In circular mode it can, so the single buffer needs a double buffer; the flag then selects the half and the handler clears the flag before processing the captured half while the DMA engine writes the other half.

Before the channel is armed, the receive buffer must also be cleaned and invalidated. If a dirty CPU line covers the buffer when the DMA engine starts writing, the line can be evicted later and overwrite the new data in SRAM. The pre-arm sequence is clean, then invalidate, then `DSB`, then set `CCR.EN`. The buffer must be 32-byte aligned so that the invalidate does not touch a neighbouring object.

The corrected single-frame sequence is:

```text
  poll: load DMA_ISR
        if GIF1 = 0: poll
        acquire barrier                 DMB SY and compiler barrier
        DCIMVAC <- &buffer[0]           invalidate line 0
        DCIMVAC <- &buffer[32]          invalidate line 1
        DSB                             wait for invalidation
        ISB                             refill pipeline
        copy 64 bytes to local frame    payload loads now see SRAM
        IFCR <- 0x0000_0001             clear CGIF1 after the copy
        process the local frame
```

For a circular stream, the last two steps become: clear the flag for the half just captured, copy that half, then release it for reuse; the DMA engine writes the other half throughout. That is the ping-pong protocol, and it removes the single-buffer race.

A host test distinguishes the two missing operations with a fake cache and a trace. Model SRAM and a one-line cache holding a valid copy of the previous frame. The fake DMA writes the new frame into SRAM but leaves the cache line valid and stale. The invalidate hook drops the line; the next load misses and copies the new SRAM contents. The `OrderingBarrier` hook appends `A` when the acquire runs, and the payload copy appends `R`. The expected trace is `F`, `A`, `I`, `R`, and the expected payload is the new frame.

A missing acquire leaves the trace as `F`, `I`, `R`: the data check may still pass because the fake cache was invalidated, but the order assertion fails. A missing invalidate leaves the trace as `F`, `A`, `R`, or `F`, `A`, `I` absent while `R` returns the stale cache line: the order assertion passes and the payload assertion fails. If both are missing, both assertions fail, and the test reports the first failure without proving which operation was omitted; run the two single-fault variants to localize it.

#### Exercise 5 — SPSC proof and linearization

The ring has \(N = 8\), \(H = 13\), and \(T = 9\). The occupancy is

$$
H - T = 13 - 9 = 4,
$$

so four items are queued. The producer's slot is

$$
h = H \operatorname{mod} N = 13 \operatorname{mod} 8 = 5,
$$

and the consumer's slot is

$$
t = T \operatorname{mod} N = 9 \operatorname{mod} 8 = 1.
$$

The capacity invariant is \(0 \le H - T \le N - 1 = 7\), and \(4 \le 7\) holds.

For a push, the precondition is \(H - T < N - 1\), because one slot is reserved to distinguish full from empty. Here \(4 < 7\), so the push is legal. The producer writes slot 5, then release-stores \(H = 14\). The consumer's occupied window before the push is \(T, \ldots, H - 1 = 9, 10, 11, 12\), which maps to slots 1, 2, 3, and 4. Slot 5 is outside that window, so the push cannot overwrite an unconsumed item. After the release, the occupancy is \(14 - 9 = 5 \le 7\), so the invariant is preserved.

For a pop, the precondition is \(T < H\), and \(9 < 13\) holds. Slot 1 holds item 9. That item was published when the producer's release store advanced \(H\) to 10. The consumer's acquire load observes \(H = 13\), which is at least 10, so the release/acquire pair makes the item's payload visible. The pop reads slot 1 and release-stores \(T = 10\); the occupancy becomes \(13 - 10 = 3\), and the next consumer slot is \(10 \operatorname{mod} 8 = 2\).

A pop cannot read a partially written slot. The producer writes slot 5 before it publishes \(H = 14\), and the consumer at \(T = 9\) can read only slots 1 through 4. The consumer reaches slot 5 only when \(T = 13\), and at that point the acquire load must observe \(H \ge 14\) for the slot to be in the window, which means the push's release store has completed and the payload store is visible. The release/acquire pair closes the window on both sides: the consumer never reads a slot whose payload store is still in flight, and the producer never writes a slot the consumer is reading.

The linearization points are the release stores that publish the counters:

- push: the release store \(H: 13 \rightarrow 14\);
- pop: the release store \(T: 9 \rightarrow 10\).

The acquire load of \(H\) is the observation point, not the push's linearization point. The producer and consumer never write the same counter: the producer owns \(H\), the consumer owns \(T\), and each reads the other's counter only with acquire semantics.

On the M7, the same abstract proof needs cache maintenance on the payload and a non-cached control block. If the CPU is the producer and the DMA engine is the consumer, the CPU must clean each payload line with `DCCMVAC` and execute `DSB` before the release store to \(H\); otherwise the DMA engine reads stale SRAM. The word that holds \(H\) must live in DMA-capable, non-cached SRAM: a release store to a cacheable \(H\) can sit dirty, and the DMA engine will not observe the publication. If the CPU is the consumer and the DMA engine is the producer, the CPU must acquire-load \(H\) from non-cached SRAM, or invalidate its line before the load, then invalidate each payload line with `DCIMVAC`, execute `DSB`, and only then read the slot. The linearization points do not move: the release store still publishes, and the acquire load still observes, but the cache maintenance and its `DSB` must be ordered before the release or after the acquire, never in the middle of the payload copy.

### Chapter 5 — Timers, Field I/O, PID

#### Exercise 1 — Jitter and phase margin

The nominal period is \(T_s = 1/20\,\text{kHz} = 50\,\mu s\). The measured
jitter is the sum of the entry latency and the preemption:

$$
t_{\text{jitter}} = t_{\text{ISR latency}} + t_{\text{preemption}}
= 12\,\mu s + 48\,\mu s = 60\,\mu s.
$$

Let sample \(k\) occur at \(t_k = t_0 + kT_s + j_k\), with \(j_k\) the delay
of that sample. The controller observes

$$
\Delta t_k = t_k - t_{k-1} = T_s + j_k - j_{k-1}.
$$

Because \(j_k \in [0,\,60]\,\mu s\), the interval error
\(\delta_k = j_k - j_{k-1}\) lies in \([-60,\,+60]\,\mu s\), and

$$
\Delta t_k \in [50 - 60,\; 50 + 60]\,\mu s
= [-10,\; +110]\,\mu s.
$$

A negative interval is not a measurement. It means the timer update was missed
or two samples were merged because the ISR did not finish before the next
event. The firmware must reject such a sample and flag the overrun; with
ordered samples the valid interval is \(0 < \Delta t \le 110\,\mu s\).

The derivative gain actually applied is

$$
\frac{K_{d,\text{eff}}}{K_d}
= \frac{T_s}{T_s + \delta_k}
= \frac{T_s}{\Delta t_k}.
$$

At the long end, \(\delta_k = +60\,\mu s\) and \(\Delta t_k = 110\,\mu s\):

$$
\frac{K_{d,\text{eff}}}{K_d} = \frac{50}{110} = 0.4545.
$$

At the short end, \(\delta_k = -60\,\mu s\) and \(\Delta t_k = -10\,\mu s\):

$$
\frac{K_{d,\text{eff}}}{K_d} = \frac{50}{-10} = -5.0.
$$

The negative ratio is the mathematical signature of an invalid interval: the
derivative term flips sign and the loop is no longer differentiating. As
\(\Delta t \to 0^+\), the ratio tends to \(+\infty\), so the gain spread is
unbounded on the short side.

The gain-margin condition keeps the ratio inside
\([1/G_m,\,G_m] = [0.4,\,2.5]\). The long-side bound is

$$
\frac{T_s}{T_s + \delta} \ge \frac{1}{G_m}
\quad\Longleftrightarrow\quad
\delta \le T_s (G_m - 1)
= 50\,\mu s \cdot 1.5 = 75\,\mu s.
$$

The short-side bound is

$$
\frac{T_s}{T_s + \delta} \le G_m
\quad\Longleftrightarrow\quad
\delta \ge T_s \left(\frac{1}{G_m} - 1\right)
= 50\,\mu s \cdot (0.4 - 1) = -30\,\mu s.
$$

Positivity of the interval requires \(\delta > -T_s = -50\,\mu s\), which is
inside the short-side gain bound. The combined admissible band is therefore

$$
-30\,\mu s \le \delta_k \le +75\,\mu s.
$$

| Bound | Condition | Value |
| :-- | :-- | :-- |
| Long-interval gain | \(\delta \le T_s(G_m - 1)\) | \(+75\,\mu s\) |
| Short-interval gain | \(\delta \ge T_s(1/G_m - 1)\) | \(-30\,\mu s\) |
| Positive interval | \(\delta > -T_s\) | \(-50\,\mu s\) |
| Admissible band | \(-30 \le \delta \le 75\) | \(105\,\mu s\) wide |

The measured jitter \(60\,\mu s\) is inside the long-side bound (\(60 < 75\)),
but the admissible band ends at \(-30\,\mu s\). The worst-case interval is
also negative because the jitter is larger than the period itself
(\(60 > 50\)), so the loop does **not** meet the full condition. It passes the
long-interval test quoted in the chapter while failing the interval-domain
test that actually protects the derivative.

The phase error at the \(2\,\text{kHz}\) crossover is

$$
\phi = 2\pi f_c t_{\text{jitter}}
= 2\pi \cdot 2000 \cdot 60 \times 10^{-6}
= 0.754\ \text{rad} = 43.2^\circ.
$$

The exercise does not restate the design phase margin. Against the \(48^\circ\)
margin of the chapter's running example, only \(4.8^\circ\) would remain; with
the derivative gain error on top of that, the loop is at the edge. The jitter
dominates the phase budget.

**First change.** Remove the \(48\,\mu s\) preemption from the current-loop ISR.
Run the control ISR at the highest priority, or mask the DMA completion handler
during the critical section, so the jitter falls to the \(12\,\mu s\) entry
latency. Then

$$
\delta_k \in [-12,\,+12]\,\mu s,
\qquad
\Delta t_k \in [38,\,62]\,\mu s,
$$

and the gain ratio runs from \(50/62 = 0.806\) to \(50/38 = 1.316\), well
inside \([0.4,\,2.5]\). The phase error becomes
\(2\pi \cdot 2000 \cdot 12 \times 10^{-6} = 0.151\,\text{rad} = 8.6^\circ\).
This change preserves the 20 kHz rate and the control law.

If preemption cannot be removed, lowering the loop to 10 kHz gives
\(T_s = 100\,\mu s\), \(\Delta t \in [40,\,160]\,\mu s\), and a gain ratio of
\(100/40 = 2.5\) at the short end: the gain band is met with zero margin, and
the \(43.2^\circ\) phase error is unchanged. That is a fallback, not a cure.
Rejecting intervals outside a sanity band is a detector; it does not restore
the lost phase margin.

#### Exercise 2 — Dead time and center alignment

The dead-time clock period is

$$
t_{\text{DTS}} = \frac{1}{170\,\text{MHz}} = 5.882\ \text{ns}.
$$

The requested dead time is \(1.2\,\mu s\), which is

$$
N = t_{\text{DTS}}^{-1} \cdot 1.2\,\mu s
= 170 \times 10^6 \cdot 1.2 \times 10^{-6}
= 204\ \text{ticks}.
$$

The four encoding groups are selected by the tick range:

| Tick range | Step | Code range | Encode |
| :-- | :-- | :-- | :-- |
| 0–127 | 1 tick/count | `0x00`–`0x7F` | \(N\) |
| 128–254 | 2 ticks/count | `0x80`–`0xBF` | `0x80` \| \((N/2 - 64)\) |
| 256–504 | 8 ticks/count | `0xC0`–`0xDF` | `0xC0` \| \((N/8 - 32)\) |
| 512–1008 | 16 ticks/count | `0xE0`–`0xFF` | `0xE0` \| \((N/16 - 32)\) |

The value 204 lies in the second group, where each count is two ticks. The
arithmetic is

$$
204 = 2 \cdot (64 + n)
\quad\Longrightarrow\quad
n = \frac{204}{2} - 64 = 102 - 64 = 38 = \mathtt{0x26}.
$$

The encoded byte is

$$
\text{DTG} = \mathtt{0x80} \mid \mathtt{0x26} = \mathtt{0xA6}.
$$

Decoding checks the result:

$$
(64 + 38) \cdot 2 = 204\ \text{ticks}
= 204 \cdot 5.882\ \text{ns} = 1.2\,\mu s.
$$

The encoding is exact, so the physical dead time equals the requested value.
This is the important property: the encoder rounds up when the requested value
is not representable, so the physical dead time is never shorter than asked
for. A dead time that is too short lets both transistors of a complementary
pair conduct.

The center-aligned PWM period at 20 kHz is

$$
T_p = \frac{1}{20\,\text{kHz}} = 50\,\mu s
= 50 \times 10^{-6} \cdot 170 \times 10^6 = 8500\ \text{ticks}.
$$

The chapter's center-aligned convention is \(T_p = 2 \cdot \text{ARR}\),
because the counter visits the peak once per up/down cycle. Hence

$$
\text{ARR} = \frac{8500}{2} = 4250.
$$

`CR1` selects center-aligned mode 1, enables the `ARR` preload, and starts the
counter:

$$
\text{CR1} = \mathtt{CMS}=01,\ \mathtt{ARPE}=1,\ \mathtt{CEN}=1
= \mathtt{0x000000A1}.
$$

`CCER` enables the main and complementary outputs of channel 1, both
active-high:

$$
\text{CCER} = \mathtt{CC1E}=1,\ \mathtt{CC1P}=0,\
\mathtt{CC1NE}=1,\ \mathtt{CC1NP}=0
= \mathtt{0x00000005}.
$$

`BDTR` carries the dead-time byte and the main output enable:

$$
\text{BDTR} = \mathtt{DTG}=\mathtt{0xA6},\ \mathtt{MOE}=1
= \mathtt{0x000080A6}.
$$

| Register | Value | Meaning |
| :-- | :-- | :-- |
| `TIM1_CR1` | `0x000000A1` | `CMS=01`, `ARPE=1`, `CEN=1`, `PSC=0` |
| `TIM1_ARR` | `4250` | \(2 \cdot 4250 = 8500\) ticks \(= 50\,\mu s\) |
| `TIM1_CCER` | `0x00000005` | `CC1E=1`, `CC1P=0`, `CC1NE=1`, `CC1NP=0` |
| `TIM1_BDTR` | `0x000080A6` | `DTG=0xA6` (204 ticks \(= 1.2\,\mu s\)), `MOE=1` |

`MOE` must be set after `ARR`, `CCR`, `CCER`, and `DTG` are configured. It is
the final switch that connects the outputs; with `MOE=0`, `CH1` and `CH1N`
stay inactive even though the `CCER` bits are set. A break event clears `MOE`
in hardware, so the fault handler must re-enable it only after the fault is
cleared. If break is used, `BKE=1` and `BKP` select the polarity; the break
path forces the outputs off without waiting for the PID or the ISR.

One timing detail: in center-aligned mode the update event can occur at both
the peak and the valley. With `RCR=0` the PID would be interrupted at twice
the PWM rate; set `RCR=1` when the loop must run once per 20 kHz period, and
use the measured interval in the PID so the doubled event does not corrupt
\(\Delta t\).

#### Exercise 3 — Fixed-point boundary

For `FixedQ<12,4>`, the raw storage uses

$$
\text{IntBits} + \text{FracBits} = 12 + 4 = 16\ \text{bits}.
$$

The raw range is therefore

$$
k_{\text{RawMin}} = -2^{15} = -32768,
\qquad
k_{\text{RawMax}} = 2^{15} - 1 = 32767.
$$

The represented range and resolution are

$$
x \in \left[\frac{-32768}{16},\ \frac{32767}{16}\right]
= [-2048,\ 2047.9375],
\qquad
\Delta x = 2^{-4} = 0.0625.
$$

The range is a property of the Q format, not of the 32-bit container. A
`FixedQ<12,4>` that saturated at the `i32` limits would behave like Q31.0 and
would lose the fractional resolution.

| Quantity | Raw | Real |
| :-- | :-- | :-- |
| `kRawMin` | \(-32768\) | \(-2048.0\) |
| `kRawMax` | \(32767\) | \(2047.9375\) |
| Resolution | \(1\) | \(0.0625\) |

For the product \((-1.25) \times (0.75)\), the operands are

$$
r_a = -1.25 \cdot 16 = -20,
\qquad
r_b = 0.75 \cdot 16 = 12.
$$

The `i64` intermediate is

$$
r_a r_b = (-20)(12) = -240.
$$

The exact conversion back to Q12.4 truncates toward zero:

$$
r_{ab} = \operatorname{trunc}\left(\frac{-240}{16}\right)
= -15,
\qquad
x = \frac{-15}{16} = -0.9375.
$$

The round-to-nearest conversion subtracts half the divisor for a negative
product before the truncation:

$$
r_{ab} = \operatorname{trunc}\left(\frac{-240 - 8}{16}\right)
= \operatorname{trunc}(-15.5) = -15,
\qquad
x = -0.9375.
$$

Both methods agree because \(-0.9375 = -15/16\) is exactly representable. The
chosen operands do not exercise the rounding difference.

A companion case does. For \((-1.25) \times (0.6875)\), the second raw value
is \(0.6875 \cdot 16 = 11\), and the product is

$$
(-20)(11) = -220.
$$

Truncation gives

$$
\operatorname{trunc}\left(\frac{-220}{16}\right)
= \operatorname{trunc}(-13.75) = -13
\quad\Longrightarrow\quad
x = -0.8125.
$$

Round-to-nearest gives

$$
\operatorname{trunc}\left(\frac{-220 - 8}{16}\right)
= \operatorname{trunc}(-14.25) = -14
\quad\Longrightarrow\quad
x = -0.875.
$$

The exact real product is \(-0.859375\), which is closer to \(-0.875\) than to
\(-0.8125\). The truncating product loses up to one count, \(2^{-4} = 0.0625\);
the rounding product halves that bias. This is why the header carries both
`saturating_mul` and `saturating_mul_rn`.

For the sum \(2000.0 + 500.0\), the raw values are

$$
r_a = 2000 \cdot 16 = 32000,
\qquad
r_b = 500 \cdot 16 = 8000,
\qquad
r_a + r_b = 40000.
$$

Since \(40000 > 32767\), the exact sum exceeds the Q12.4 range, and the
saturating add clamps to

$$
k_{\text{RawMax}} = 32767
\quad\Longrightarrow\quad
x = \frac{32767}{16} = 2047.9375.
$$

A \(500.0 + 500.0\) sum would give \(16000 < 32767\) and would not saturate:
the real sum \(1000.0\) lies inside the Q12.4 range \([-2048,\,2047.9375]\).
Saturation happens when the raw sum crosses \(\pm32768\), the represented
boundary, not at the 32-bit container boundary.
The same \(2500.0\) sum in `FixedQ<10,6>` saturates at \(511.984375\), because
that format's range is only \(\pm 512\). The format, not the arithmetic, sets
the limit.

The `i64` intermediate matters for the wider instantiations the template
permits. For Q12.4 the largest product is

$$
(-32768)^2 = 2^{30} \approx 1.07 \times 10^9,
$$

which fits in `i32` (maximum \(2^{31} - 1\)). A 32-bit product is therefore
safe for Q12.4 itself. The header still forms every product in `i64` because
`FixedQ` accepts `IntBits + FracBits` up to 31. For a `FixedQ<31,0>`, a raw
value is up to \(2^{30}\), and the product is up to \(2^{60}\), which overflows
`i32` before the shift. Uniform `i64` arithmetic makes the shift correct for
every instantiation and removes a format-dependent overflow class.

#### Exercise 4 — 4–20 mA with a divider

The shunt is \(R_{\text{shunt}} = 165\,\Omega\). The loop current produces

$$
V_{4} = 4\,\text{mA} \cdot 165\,\Omega = 0.66\,\text{V},
\qquad
V_{20} = 20\,\text{mA} \cdot 165\,\Omega = 3.30\,\text{V}.
$$

With a 12-bit ADC and a 3.3 V reference, the full-scale code is
\(2^{12} - 1 = 4095\), and

$$
c = \frac{V}{3.3} \cdot 4095.
$$

The two endpoints are

$$
c_4 = \frac{0.66}{3.3} \cdot 4095 = 0.2 \cdot 4095 = 819,
\qquad
c_{20} = \frac{3.30}{3.3} \cdot 4095 = 4095.
$$

The 20 mA point is exactly at full scale. There is no headroom: a 20.5 mA
over-range current, or a shunt tolerance that raises the voltage above
3.3 V, clips at 4095 and is reported as 16.0 bar. The firmware cannot
distinguish a valid full-scale signal from an over-range fault. A 150 \(\Omega\)
shunt would give 3.0 V at 20 mA and leave about 10 % headroom.

For the 0–16 bar range, the scale and offset are

$$
\text{scale} = \frac{16 - 0}{4095 - 819}
= \frac{16}{3276} = \frac{4}{819}
= 0.004884\ \text{bar/count},
$$

$$
\text{offset} = 0 - \text{scale} \cdot 819 = -4.0\ \text{bar}.
$$

The affine conversion is

$$
x(c) = \frac{4}{819} c - 4.
$$

At count 2048,

$$
x(2048) = \frac{4 \cdot 2048}{819} - 4
= \frac{8192}{819} - 4
= 10.002442 - 4
= 6.002442\ \text{bar}.
$$

The result is not 8 bar: count 2048 is not the midpoint of the 4–20 mA span.
The midpoint count is

$$
\frac{819 + 4095}{2} = 2457,
$$

and

$$
x(2457) = \frac{4 \cdot 2457}{819} - 4 = 12 - 4 = 8.0\ \text{bar}.
$$

The quantization step is 0.004884 bar per count, which is
\(0.0305\,\%\) of the 16 bar span. One count of ADC noise is therefore a
0.0049 bar step at the controller input.

The 0–10 V auxiliary input uses \(R_1 = 100\,\text{k}\Omega\) and
\(R_2 = 33\,\text{k}\Omega\). The divider ratio is

$$
\frac{R_2}{R_1 + R_2} = \frac{33}{133} = 0.2481203.
$$

At 10 V the ADC pin sees

$$
V_{\text{ADC}} = 10 \cdot 0.2481203 = 2.481203\ \text{V},
$$

which is

$$
c = \frac{2.481203}{3.3} \cdot 4095 = 3078.947 \rightarrow 3079\ \text{counts}.
$$

The input resistance is

$$
R_i = R_1 + R_2 = 133\,\text{k}\Omega.
$$

A source with a significant output impedance loads the divider. If the source
has \(1\,\text{k}\Omega\) output impedance, the actual voltage at the divider
is \(10 \cdot 133/134 = 9.925\,\text{V}\), a \(0.75\,\%\) error before the
ADC. The firmware's scale assumes the unloaded ratio, so the reading is low
by roughly 0.1 bar over the 16 bar span.

The failure mode of a too-small \(R_2\) is the loss of signal and resolution.
With \(R_2 = 1\,\text{k}\Omega\), the ratio is \(1/101 = 0.009901\), so 10 V
becomes 0.099 V, or 123 counts. The resolution is then
\(16/123 = 0.13\,\text{bar/count}\), about 27 times coarser than the 3079-count
design. The ADC offset and noise dominate the measurement, and the divider
also loads the source more as \(R_i\) falls toward \(R_1\). A too-small \(R_2\)
does not merely scale the reading; it destroys the resolution the control loop
needs.

| Quantity | Value |
| :-- | :-- |
| \(V\) at 4 mA | 0.66 V |
| \(V\) at 20 mA | 3.30 V |
| Counts at 4 mA | 819 |
| Counts at 20 mA | 4095 |
| Scale | \(4/819 = 0.004884\) bar/count |
| Offset | \(-4.0\) bar |
| Value at count 2048 | 6.0024 bar |
| Divider ratio | \(33/133 = 0.24812\) |
| Divider output at 10 V | 2.4812 V |
| Counts at 10 V | 3079 |
| Input resistance | 133 k\(\Omega\) |

#### Exercise 5 — PID, anti-windup, and transfer

The controller uses \(K_p = 0.5\), \(K_i = 4\), \(K_d = 0.5\), output limits
\([-20,\,20]\), and a measured interval \(\Delta t = 10\,\text{ms} = 0.01\,\text{s}\).
The state equations are

$$
e_k = SP_k - m_k,
\qquad
d_k = \frac{m_k - m_{k-1}}{\Delta t},
$$

$$
I_k = \operatorname{clamp}\left(I_{k-1} + e_k \Delta t,\
\frac{u_{\min}}{K_i},\ \frac{u_{\max}}{K_i}\right),
$$

$$
u_k^{*} = K_p e_k + K_i I_k - K_d d_k,
$$

followed by the conditional hold and the output clamp. If the candidate
exceeds \(u_{\max}\) with positive error, or falls below \(u_{\min}\) with
negative error, the integrator keeps its previous value and the candidate is
recomputed from that value.

The measurement is constant at 0, so \(d_k = 0\) on every update. The
derivative term is therefore inactive in this hand calculation; it is
exercised by the chapter's host test.

**Update 1.** The error is \(10\), the proportional term is \(0.5 \cdot 10 = 5\),
and the integral candidate is

$$
I_1 = 0 + 10 \cdot 0.01 = 0.1.
$$

The candidate is inside the integral limits \(\pm 20/4 = \pm 5\), and the
output candidate is

$$
u_1 = 5 + 4 \cdot 0.1 = 5.4,
$$

which is inside \(\pm 20\). The state is \(I_1 = 0.1\), \(u_1 = 5.4\).

**Update 2.** The error is again \(10\):

$$
I_2 = 0.1 + 0.1 = 0.2,
\qquad
u_2 = 5 + 4 \cdot 0.2 = 5.8.
$$

**Update 3.**

$$
I_3 = 0.2 + 0.1 = 0.3,
\qquad
u_3 = 5 + 4 \cdot 0.3 = 6.2.
$$

The exact value is 6.2; the float implementation prints 6.199999 because the
gains and the interval are not exactly representable in binary. The difference
is far below one count of the 12-bit field signal.

**Update 4.** The setpoint steps to 50, so the error is 50 and the
proportional term is 25. The integral candidate is

$$
I_4^{\text{raw}} = 0.3 + 50 \cdot 0.01 = 0.3 + 0.5 = 0.8,
$$

still inside the \(\pm 5\) integral clamp. The unconstrained output is

$$
u_4^{*} = 25 + 4 \cdot 0.8 = 28.2 > 20.
$$

The error is positive and the candidate is above the upper limit, so the
conditional anti-windup path holds the integrator at its previous value:

$$
I_4 = I_3 = 0.3,
\qquad
u_4 = 25 + 4 \cdot 0.3 = 26.2 \rightarrow 20.0.
$$

The output clamps at 20, and the integrator stores 0.3, not 0.8. Without the
conditional hold, the next update would start from 0.8 and stay saturated
longer. The difference is visible when the setpoint returns to 10: with
\(I = 0.3\) the next output is \(5 + 4 \cdot 0.4 = 6.6\), while with
\(I = 0.8\) it is \(5 + 4 \cdot 0.9 = 8.6\), closer to the limit.

| Update | \(SP\) | \(m\) | \(e\) | \(P\) | \(I\) before | \(e \Delta t\) | \(I\) candidate | \(u^{*}\) | Saturated | \(I\) after | \(u\) |
| :-- | :-- | :-- | :-- | :-- | :-- | :-- | :-- | :-- | :-- | :-- | :-- |
| 1 | 10 | 0 | 10 | 5 | 0 | 0.1 | 0.1 | 5.4 | no | 0.1 | 5.4 |
| 2 | 10 | 0 | 10 | 5 | 0.1 | 0.1 | 0.2 | 5.8 | no | 0.2 | 5.8 |
| 3 | 10 | 0 | 10 | 5 | 0.2 | 0.1 | 0.3 | 6.2 | no | 0.3 | 6.2 |
| 4 | 50 | 0 | 50 | 25 | 0.3 | 0.5 | 0.8 | 28.2 | yes, hold | 0.3 | 20.0 |

**Bumpless transfer.** The gains change to \(K_p' = 0.25\), \(K_i' = 1\),
\(K_d' = 0.125\). The integral state for the new gains is chosen so the
output is continuous:

$$
u = K_p' e + K_i' I' - K_d' d,
$$

so

$$
I' = \frac{u - K_p' e + K_d' d}{K_i'}.
$$

Substituting \(u = 20\), \(e = 50\), \(d = 0\):

$$
I' = \frac{20 - 0.25 \cdot 50 + 0}{1}
= \frac{20 - 12.5}{1} = 7.5.
$$

The new integral limits are \(\pm 20/1 = \pm 20\), and 7.5 is inside them.
Check the output:

$$
u = 0.25 \cdot 50 + 1 \cdot 7.5 - 0 = 12.5 + 7.5 = 20.0.
$$

The output does not move at the transfer, but the integral state does: it
moves from 0.3 to 7.5 because the new \(K_i\) is smaller. The same physical
integral term \(K_i I\) requires a larger \(I\) when \(K_i\) falls, and the
transfer chooses the state that reproduces the present output under the new
gains. The state is therefore recomputed, not carried unchanged; the next
update integrates from the new value, and the clamp keeps it inside the new
limits.

If \(K_i'\) were zero, the transfer would be undefined and the integral term
vanishes; the header skips the recomputation and leaves the stored state
unchanged. The transfer is applied only after at least one update, because the
formula uses the last error and derivative.

### Chapter 6 — Bare-Metal Patterns & Watchdogs

#### Exercise 1 — Superloop service interval and starvation

The four jobs run in the stated priority order. The pass duration is the sum of
execution times and dispatch overhead:

$$
T_{\text{loop}} = \sum_{i=1}^{4}\left(C_i + O_i\right)
= (40 + 120 + 300 + 80) + 4 \cdot 20
= 620\ \mu s.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(T_{\text{loop}}\) | duration of one complete pass | µs |
| \(C_i\) | worst-case execution time of job \(i\) | µs |
| \(O_i\) | dispatch and bookkeeping overhead per job | µs |
| \(4\) | number of jobs in the pass | job |

Utilization is the fraction of the pass spent executing:

$$
U = \frac{\sum_{i=1}^{4} C_i}{T_{\text{loop}}}
= \frac{540}{620} = 0.871.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(U\) | loop utilization | dimensionless |
| \(\sum C_i\) | total execution time per pass | µs |
| \(T_{\text{loop}}\) | pass duration | µs |

The response time of job \(i\) is the cumulative cost of every job at or above
its priority:

$$
R_i = \sum_{j=1}^{i}\left(C_j + O_j\right).
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(R_i\) | response time of job \(i\) from the start of the pass | µs |
| \(C_j, O_j\) | execution time and overhead of job \(j\) | µs |
| \(i\) | priority position, 1 is highest | position |

The pass leaves 380 µs against the 1 ms deadline:

| Job | \(C_i\) (µs) | \(R_i\) (µs) | Slack \(1000 - R_i\) (µs) | Verdict at 1 ms |
| :-- | ----------: | -----------: | --------------------------: | :-------------- |
| J1 | 40 | 60 | 940 | meets |
| J2 | 120 | 200 | 800 | meets |
| J3 | 300 | 520 | 480 | meets |
| J4 | 80 | 620 | 380 | meets |

The last job's service interval is the pass duration, 620 µs, and the smallest
slack is 380 µs. Now the 120 µs job becomes a blocking `Comms` handler with
\(C_{\text{comm}} = 5\ \text{ms}\):

$$
T_{\text{loop}}' = T_{\text{loop}} - 120 + 5000
= 620 - 120 + 5000 = 5500\ \mu s.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(T_{\text{loop}}'\) | pass duration with the blocking handler | µs |
| \(120\) | original execution time of the 120 µs job | µs |
| \(5000\) | blocking execution time \(C_{\text{comm}}\) | µs |

The utilization rises to

$$
U' = \frac{40 + 5000 + 300 + 80}{5500} = \frac{5420}{5500} = 0.985,
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(U'\) | utilization with the blocking handler | dimensionless |
| \(5420\) | execution time per pass with \(C_{\text{comm}}\) | µs |
| \(5500\) | pass duration with \(C_{\text{comm}}\) | µs |

and every response time exceeds the 1 ms deadline:

| Job | \(R_i'\) (µs) | \(R_i' - 1000\) (µs) | Verdict at 1 ms |
| :-- | ------------: | -------------------: | :-------------- |
| J1 | 60 | \(-940\) | meets |
| J2 (`Comms`) | 5080 | 4080 | misses |
| J3 | 5400 | 4400 | misses |
| J4 | 5500 | 4500 | misses |

The highest-priority job still meets; the blocking job and every job below it
miss. A finite 5 ms wait is already a deadline failure for three jobs, and the
loop utilization of 98.5 percent leaves no room for jitter. If the wait is
replaced by an infinite loop,

$$
C_{\text{comm}} \to \infty
\quad\Longrightarrow\quad
T_{\text{service},i} \to \infty \ \text{for every } i \ge 2,
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(C_{\text{comm}}\) | execution time of the blocking handler | µs |
| \(T_{\text{service},i}\) | interval between successive starts of job \(i\) | µs |
| \(i \ge 2\) | jobs at or below the blocking job in priority | position |

so the service interval is no longer a number. J3 and J4 never receive the CPU,
the only watchdog refresh at the end of the low-priority job never executes, and
the independent watchdog expires 512 ms after the last refresh. The reset is
correct for the contract it enforces and wrong about the health of the machine.

#### Exercise 2 — IWDG register selection

The prescaler divides the LSI by \(4 \cdot 2^{PR}\). With \(PR = 2\):

$$
\text{divisor} = 4 \cdot 2^{2} = 16.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(PR\) | prescaler exponent, 0 to 6 | dimensionless |
| \(\text{divisor}\) | LSI division factor | dimensionless |

The nominal timeout and its tolerance extremes are

$$
t_{\text{IWDG}} = \frac{16\left(RL + 1\right)}{f_{\text{LSI}}}
= \frac{16 \cdot 1064}{32{,}000} = 532\ \text{ms},
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(RL\) | 12-bit reload value, 1063 | count |
| \(f_{\text{LSI}}\) | nominal LSI frequency, 32 kHz | Hz |
| \(t_{\text{IWDG}}\) | nominal timeout | ms |

with the fastest and slowest oscillators giving

$$
t_{\min} = \frac{16 \cdot 1064}{34{,}000} = 500.7\ \text{ms},
\qquad
t_{\max} = \frac{16 \cdot 1064}{29{,}500} = 577.1\ \text{ms}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(t_{\min}\) | timeout at the fastest LSI, 34 kHz | ms |
| \(t_{\max}\) | timeout at the slowest LSI, 29.5 kHz | ms |
| \(1064\) | \(RL + 1\), the counter reload span | count |

The minimum is 500.7 ms, so a 500 ms deadline is met with 0.7 ms of margin at
the fastest LSI. Choose the window value so the lower bound opens exactly 100 ms
before the 500 ms budget at the fastest LSI:

$$
t_{\text{early}} = \frac{16\left(RL - WIN\right)}{34{,}000}
= \frac{16 \cdot 850}{34{,}000} = 400.0\ \text{ms}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(t_{\text{early}}\) | earliest legal refresh | ms |
| \(WIN\) | 12-bit window value, 213 | count |
| \(850\) | \(RL - WIN\), counter ticks before the window opens | count |

Thus \(PR = 2\), \(RL = 1063\), and \(WIN = 213\). The legal band at the fastest
LSI is \(500.7 - 400.0 = 100.7\) ms, rendered as 100 ms by the integer-ms model.
The register sequence is:

1. Write `IWDG_KR = 0x5555` to unlock `PR`, `RLR`, and `WINR`.
2. Wait until `IWDG_SR` reports `PVU`, `RVU`, and `WVU` clear.
3. Write `IWDG_PR = 2`, `IWDG_RLR = 1063`, `IWDG_WINR = 213`.
4. Write `IWDG_KR = 0xAAAA` to reload the counter.
5. Write `IWDG_KR = 0xCCCC` to start the watchdog. There is no stop path.

| Register | Value | Meaning |
| :------- | ----: | :------ |
| `IWDG_KR` | `0x5555` | unlock the prescaler, reload, and window |
| `IWDG_PR` | 2 | divide the LSI by 16 |
| `IWDG_RLR` | 1063 | reload value, 500.7 ms minimum |
| `IWDG_WINR` | 213 | window opens at 400 ms |
| `IWDG_KR` | `0xAAAA` | reload the counter |
| `IWDG_KR` | `0xCCCC` | start, one-way door |

A refresh while the counter is above `WIN` resets the device; the earliest legal
refresh is the transition from `RL` to `WIN`. Setting \(WIN = RL\) disables the
lower bound, and \(WIN > RL\) is invalid because the window would never open.

#### Exercise 3 — WWDG register arithmetic

At 170 MHz with \(WDGTB = 6\), one tick is

$$
t_{\text{tick}} = \frac{4096 \cdot 2^{6}}{170 \cdot 10^{6}}
= \frac{262{,}144}{170 \cdot 10^{6}}
= 1.5414\ \text{ms}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(t_{\text{tick}}\) | counter tick | ms |
| \(WDGTB\) | 3-bit prescaler exponent, 6 | dimensionless |
| \(4096\) | PCLK1 cycles per tick at divisor 1 | cycle |
| \(170 \cdot 10^{6}\) | PCLK1 frequency | Hz |

The counter reloads to `0x7F` (127) and resets at `0x3F` (63). With
\(W = 0x60 = 96\), the first legal refresh is

$$
t_{\text{early}} = \left(127 - 96\right) t_{\text{tick}}
= 31 \cdot 1.5414 = 47.78\ \text{ms},
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(t_{\text{early}}\) | first legal refresh | ms |
| \(127\) | reload value `0x7F` | count |
| \(96\) | window value \(W = 0x60\) | count |
| \(31\) | ticks from reload to the window | count |

the last legal refresh is one tick above the reset guard,

$$
t_{\text{late}} = \left(127 - 64\right) t_{\text{tick}}
= 63 \cdot 1.5414 = 97.11\ \text{ms},
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(t_{\text{late}}\) | last legal tick before the reset | ms |
| \(64\) | early-wakeup guard value `0x40` | count |
| \(63\) | ticks from reload to the guard | count |

and the legal band is

$$
W_{\text{band}} = \left(96 - 64\right) t_{\text{tick}}
= 32 \cdot 1.5414 = 49.33\ \text{ms}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(W_{\text{band}}\) | duration of the legal refresh band | ms |
| \(32\) | ticks from the guard to the window | count |

The public unit is one millisecond, so the model truncates the tick:

| \(WDGTB\) | Cycles per tick | Exact tick | Integer `tick_ms()` | Verdict |
| --------: | --------------: | ---------: | ------------------: | :------ |
| 0 | 4096 | 24.09 µs | 0 ms | invalid, tick collapses |
| 6 | 262,144 | 1.5414 ms | 1 ms | valid, lossy |

With \(WDGTB = 0\) the hardware tick is 24.09 µs and the peripheral works, but
the millisecond model truncates it to zero and `valid()` rejects the
configuration rather than dividing by zero. With \(WDGTB = 6\) the model uses
1 ms instead of 1.5414 ms, which would report a 31 ms early bound and a 32 ms
band instead of 47.78 ms and 49.33 ms. That is a 35 percent loss of range, so the
register adapter must derive the edges from the cycle count or select a
prescaler whose tick is an integer number of milliseconds.

The `CFR` value packs the prescaler, early-wakeup enable, and window:

$$
\text{CFR} = \left(6 \ll 11\right) \mid \left(1 \ll 9\right) \mid 0x60
= 0x3000 \mid 0x200 \mid 0x60 = 0x3260.
$$

| Field | Bits | Value | Meaning |
| :---- | :--- | ----: | :------ |
| `WDGTB` | `[13:11]` | `110` | divide PCLK1 by 64 |
| `EWI` | `[9]` | `1` | early-wakeup interrupt enabled |
| `W` | `[6:0]` | `0x60` | window opens at 96 ticks |
| `CFR` | `[15:0]` | `0x3260` | packed register value |

The write requires the window option in the option bytes, the `EWI` enable, and
the update-flag wait before the value is used.

#### Exercise 4 — Progress bitmap windows

The required mask is \(R = 0b1011 = 0x0B\), covering tasks 0, 1, and 3. The
refresh gate is

$$
G_k = \left[\left(S_k \& R\right) = R\right] \land
      \left[\left(A_k \& R\right) = R\right] \land
      \left(R \neq 0\right).
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(G_k\) | refresh gate in window \(k\) | boolean |
| \(S_k\) | seen mask, history of reports | 64-bit mask |
| \(A_k\) | advanced mask, reports in the current window | 64-bit mask |
| \(R\) | required mask | 64-bit mask |
| \(k\) | window generation | count |

Window 0 starts empty. Tasks 0, 1, and 3 mark once, so

$$
S_0 = A_0 = 0b0001011 = 0x0B,
$$

| Symbol | Meaning | Value |
| :----- | :------ | :---- |
| \(S_0\) | seen after window 0 | `0x0B` |
| \(A_0\) | advanced after window 0 | `0x0B` |
| mark 0, 1, 3 | bits set by the three tasks | `0x0B` |

and the gate is true because both masks contain \(R\) and \(R\) is non-zero. A
successful refresh clears only the advanced mask:

$$
S_1 = S_0, \qquad A_1 = 0, \qquad k = 1.
$$

| Symbol | Meaning | Value |
| :----- | :------ | :---- |
| \(S_1\) | seen retained across the refresh | `0x0B` |
| \(A_1\) | advanced after the clear | `0x00` |
| \(k\) | generation after the refresh | 1 |

In window 1, task 1 does not report; tasks 0 and 3 report twice; task 2 reports
although it is not required. The marks accumulate to

$$
S_1 = 0x0B \mid 0b0001 \mid 0b1000 \mid 0b0100 = 0x0F,
\qquad
A_1 = 0 \mid 0b0001 \mid 0b1000 \mid 0b0100 = 0x0D.
$$

| Symbol | Meaning | Value |
| :----- | :------ | :---- |
| \(S_1\) | seen after window 1 | `0x0F` |
| \(A_1\) | advanced after window 1 | `0x0D` |
| task 2 bit | not required, ignored by the gate | `0x04` |

The gate now fails on the advanced mask:

$$
S_1 \& R = 0x0F \& 0x0B = 0x0B = R,
\qquad
A_1 \& R = 0x0D \& 0x0B = 0x09 \neq R.
$$

| Expression | Value | Meaning |
| :--------- | ----: | :------ |
| \(S_1 \& R\) | `0x0B` | history covers every required task |
| \(A_1 \& R\) | `0x09` | task 1 missing in the current window |
| \(G_1\) | false | refresh refused |

If the protocol forces a second clear despite the false gate, the snapshot
becomes

$$
S = 0x0F, \qquad A = 0, \qquad k = 2.
$$

| Symbol | Meaning | After forced clear |
| :----- | :------ | -----------------: |
| \(S\) | seen mask | `0x0F` |
| \(A\) | advanced mask | `0x00` |
| \(k\) | generation | 2 |

That clear is a defect. It discards the partial advancement of tasks 0 and 3
without a successful refresh. If task 1 reports later, the gate still fails until
tasks 0 and 3 report again, because their window-1 marks were erased. A premature
clear can therefore starve the refresh and cause a false reset. The protocol must
clear only when the gate is true; a failed gate leaves the advanced mask intact
so the next window can complete it.

With the required mask at the top bit, \(R = \{0x00000000, 0x80000000\}\) for
`u64{1} << 63`, repeat the window sequence with task 63 as the required
activity. Window 0 marks task 63; the gate is true and the advanced mask is
cleared. In window 1 tasks 0 and 1 report and task 63 does not:

$$
S_1 = \{0x03, 0x80000000\}, \qquad
A_1 = \{0x03, 0x00000000\}.
$$

| Symbol | Meaning | Value |
| :----- | :------ | :---- |
| \(S_1\) | seen, task 63 marked in window 0 | `{0x03, 0x80000000}` |
| \(A_1\) | advanced, task 63 absent in window 1 | `{0x03, 0x00000000}` |
| word index | \(63 / 32 = 1\) | 1 |
| bit offset | \(63 \operatorname{mod} 32 = 31\) | 31 |

The gate fails because the advanced word does not contain the required bit,
although tasks 0 and 1 reported. A one-word implementation would read outside
the mask; the two-word snapshot is mandatory. A forced second clear leaves
\(S = \{0x03, 0x80000000\}\), \(A = \{0, 0\}\), and \(k = 2\), so the history of
task 63 survives while the current-window evidence is gone.

With an empty required mask, \(R = \{0, 0\}\), `all_marked` returns false before
it reads any mask:

$$
R = 0 \quad\Longrightarrow\quad G_k = \text{false for every } k.
$$

| Symbol | Meaning | Value |
| :----- | :------ | :---- |
| \(R\) | empty required mask | `{0, 0}` |
| \(G_k\) | gate with an empty requirement | false |
| \(S, A\) | masks after all bits set | all ones |

A forced clear leaves \(S\) all ones, \(A = \{0, 0\}\), and the generation
advanced by one; the verdict is still false because the requirement is absent. A watchdog that
monitors nothing must not report progress. The empty mask is a configuration
error, and failing closed is the safe outcome: the device resets until the mask
is derived from the hazard analysis. Clearing the window does not change the
verdict because the requirement itself is absent.

#### Exercise 5 — Fault log endurance and recovery

The two-page pool holds

$$
N_{\text{capacity}} = 2P = 2 \cdot 4 = 8\ \text{records}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(N_{\text{capacity}}\) | records in the pool | record |
| \(P\) | records per page, 4 | record |
| \(2\) | pages in the pool | page |

Each compaction erases each page once per full pool cycle, so the record count
before wear-out is

$$
N_{\text{records}} = P \, E_{\text{page}} = 4 \cdot 10{,}000 = 40{,}000\ \text{records}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(N_{\text{records}}\) | records logged before page wear-out | record |
| \(E_{\text{page}}\) | page erase endurance, 10,000 | cycle |
| \(P\) | records added per page cycle | record |

The reset-loop period is boot time plus watchdog timeout plus reset assertion:

$$
T_{\text{cycle}} = 1.0 + 0.512 + 0.00025 = 1.51225\ \text{s},
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(T_{\text{cycle}}\) | reset-loop period | s |
| \(1.0\) | reset-to-main and initialization | s |
| \(0.512\) | nominal IWDG timeout | s |
| \(0.00025\) | reset assertion and vector fetch | s |

so the log's lifetime is

$$
t_{\text{wear}} = \frac{40{,}000 \cdot 1.51225}{3600} = 16.8\ \text{h}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(t_{\text{wear}}\) | time to exhaust the log | h |
| \(3600\) | seconds per hour | s/h |
| \(1.51225\) | reset-loop period | s |

At one record per 1.512 s the instrument wears out in under a day, which is why
the reset loop destroys its own evidence. Doubling \(P\) to 16 raises the record
count to 160,000 and the lifetime to 67.2 h, still under three days.

Recovery treats a torn record as absent. A record with valid magic but no commit
word fails `valid()` before the CRC is considered:

$$
\text{valid}(r) = \left[r.\text{magic} = \text{kMagic}\right] \land
                 \left[r.\text{commit} = \text{kCommitWord}\right] \land
                 \left[r.\text{crc} = \text{CRC}(r)\right].
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(\text{valid}(r)\) | record is complete and committed | boolean |
| `kMagic` | record magic, `0x464C4F47` | word |
| `kCommitWord` | commit marker, `0xA5A55A5A` | word |
| \(\text{CRC}(r)\) | CRC-32 over the first four words | word |

With four valid records and one torn record, `recover()` returns 4, `latest()`
returns the sequence-4 record, and the next append uses sequence 5. A record with
a bad CRC is skipped the same way; recovery never repairs a record in place.

A reset after the destination is written but before the source is erased leaves
both pages holding the same kept sequences. If the kept records are 5 through 8,
`recover()` returns 8 because both copies pass `valid()`, `latest()` still
returns sequence 8, and the next append uses sequence 9. The next `compact()`
collects the 8 valid records, sorts them oldest-first, dedupes by sequence
equality, keeps the newest 4, erases the destination, copies the kept records,
erases the source, and returns 4. Active page becomes the destination, and the
next append is sequence 9. The duplicates are removed without losing a record.

The sequence comparison is a signed difference modulo \(2^{32}\):

$$
\Delta = \left(1 - 0xFFFFFFFE\right) \operatorname{mod} 2^{32}
= \left(-4{,}294{,}967{,}293\right) \operatorname{mod} 4{,}294{,}967{,}296 = 3.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(\Delta\) | signed sequence difference | count |
| `0xFFFFFFFE` | older sequence | count |
| \(1\) | newer sequence | count |
| \(2^{32}\) | sequence modulus | count |

The second record is newer by three, not older by four billion and not newer by
two: the sequence wraps through `0xFFFFFFFF` and `0`, so two increments are
consumed by the wrap. An unsigned comparison would lose the newest record at the
wrap and misorder the log.

### Chapter 7 — Kernel Context Switch

#### Exercise 1 — Frame length, addresses, and EXC_RETURN

`CONTROL = 0x0000_0006` is binary `110`: `nPRIV = 0`, `SPSEL = 1`, and
`FPCA = 1`. `FPCCR = 0x8000_0000` has `ASPEN = 1` and `LSPEN = 0`. The task
uses S0-S31, so both the hardware FP area and the callee-saved software block
are present. The frame is

$$
W = 8 + 8 + 18 + 16 = 50\ \text{words},
\qquad
S = 4W = 200\ \text{bytes}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(W\) | frame length from the saved PSP to the frame top | word |
| \(S\) | frame length in bytes | byte |
| \(8\) | R4-R11 software block | word |
| \(8\) | R0-R3, R12, LR, PC, xPSR hardware block | word |
| \(18\) | S0-S15, FPSCR, reserved | word |
| \(16\) | S16-S31 callee-saved block | word |

The layout from the saved PSP upward follows the push order:

| Index | Contents | Address from PSP \(0x2000\_1F80\) |
| ----: | :------- | :-------------------------------- |
| 0-7 | R4-R11 | \(0x1F80\) to \(0x1F9C\) |
| 8-23 | S16-S31 | \(0x1FA0\) to \(0x1FBC\) |
| 24-39 | S0-S15 | \(0x1FE0\) to \(0x201C\) |
| 40 | FPSCR | \(0x2020\) |
| 41 | reserved | \(0x2024\) |
| 42-49 | R0, R1, R2, R3, R12, LR, PC, xPSR | \(0x2028\) to \(0x2044\) |

R0 is at index 42:

$$
a_{R0} = 0x2000\_1F80 + 4 \cdot 42 = 0x2000\_2028.
$$

The stacked PC is at index 48:

$$
a_{PC} = 0x2000\_1F80 + 4 \cdot 48 = 0x2000\_2040.
$$

With a full FP context, bit 4 of `EXC_RETURN` is zero, and the encoding is
thread mode on PSP:

$$
\text{EXC\_RETURN} = \mathtt{0xFFFFFFE1} \mid (0 \ll 4) \mid (1 \ll 3) \mid (1 \ll 2)
= \mathtt{0xFFFFFFED}.
$$

| Symbol | Meaning | Bit |
| :----- | :------ | :-- |
| `0xFFFFFFE1` | all-ones marker with bit 0 set | pattern |
| \(b = 0\) | extended frame | bit 4 |
| \(m = 1\) | thread mode | bit 3 |
| \(s = 1\) | PSP | bit 2 |

On the return the software prologue first pops the 24-word software block:
R4-R11 and S16-S31. The PSP it hands to the hardware is

$$
PSP_{\text{hw}} = 0x2000\_1F80 + 4 \cdot 24 = 0x2000\_1FE0,
$$

which is the first word of the hardware FP area. The hardware then pops 26
words, so the final PSP is \(0x2000\_1FE0 + 104 = 0x2000\_2048\), the top of
the frame.

For the second task, `CONTROL = 0x0000_0002` has `SPSEL = 1` and `FPCA = 0`.
`FPCCR.ASPEN` only permits automatic stacking; it does not create an FP frame
by itself. The frame is basic, \(W = 16\) words and \(S = 64\) bytes. R0 is at
index 8, address \(0x2000\_1FA0\). PC is at index 14, address
\(0x2000\_1FB8\). The encoding is `0xFFFFFFFD`. The software pops eight words,
leaving PSP at \(0x2000\_1FA0\) for the hardware, and the final PSP is
\(0x2000\_1FC0\). The identical `FPCCR` is irrelevant because the task never
set `CONTROL.FPCA`.

#### Exercise 2 — Switching overhead and the 2 percent budget

The switching cost per task is its switch rate multiplied by its frame cost:

| Task | Rate \(f\) (Hz) | Frame | \(C\) (cycle) | \(fC\) (cycle/s) |
| :--- | --------------: | :---- | ------------: | ---------------: |
| `Current` | 20,000 | full | 130 | 2,600,000 |
| `Speed` | 1,000 | extended | 96 | 96,000 |
| `Comms` | 2,000 | basic | 60 | 120,000 |
| Total | | | | 2,816,000 |

The CPU fraction is

$$
U_{\text{switch}} = \frac{\sum_i f_i C_i}{f_{\text{cpu}}}
= \frac{2{,}816{,}000}{170 \times 10^6}
= 0.0165647.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(f_i\) | switch rate of task \(i\) | Hz |
| \(C_i\) | frame cost of task \(i\) | cycle |
| \(f_{\text{cpu}}\) | core clock, \(170 \times 10^6\) | Hz |
| \(U_{\text{switch}}\) | fraction of CPU spent switching | dimensionless |

That is 1.656 percent. Over a 365.25-day year of \(31{,}557{,}600\) seconds,
the switch consumes

$$
T_{\text{year}} = U_{\text{switch}} \cdot 31{,}557{,}600
= 522{,}742\ \text{s} = 145.2\ \text{hours}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(T_{\text{year}}\) | CPU time spent switching in one year | s |
| \(31{,}557{,}600\) | seconds in 365.25 days | s |

If every switch were full-frame, the 2 percent budget would allow

$$
f_{s,\max} = \frac{0.02 \cdot 170 \times 10^6}{130}
= 26{,}153.8\ \text{Hz}.
$$

The presented mix is cheaper per switch, so the whole mix can scale by

$$
k = \frac{0.02 \cdot 170 \times 10^6}{2{,}816{,}000} = 1.2074.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(f_{s,\max}\) | maximum all-full switch rate | Hz |
| \(k\) | scale factor on every rate in the mix | dimensionless |

The scaled rates are 24,147.7 Hz for `Current`, 1,207.4 Hz for `Speed`, and
2,414.8 Hz for `Comms`.

Adding 12 cycles of flash wait state and 14 cycles of validation adds 26
cycles to every switch:

| Task | \(C + 26\) (cycle) | \(f(C+26)\) (cycle/s) |
| :--- | -----------------: | --------------------: |
| `Current` | 156 | 3,120,000 |
| `Speed` | 122 | 122,000 |
| `Comms` | 86 | 172,000 |
| Total | | 3,414,000 |

The new fraction is

$$
U_{\text{switch}}' = \frac{3{,}414{,}000}{170 \times 10^6}
= 0.0200824,
$$

which is 2.0082 percent, slightly over the budget. The annual cost rises to
176.0 hours. The 0.35 percent of headroom that the zero-wait-state model
reported is consumed by 26 cycles per switch. The design must either accept a
2.01 percent budget, lower the current-loop switch rate, or reduce the
validation path. The all-full rate under the corrected cost is

$$
f_{s,\max}' = \frac{0.02 \cdot 170 \times 10^6}{156}
= 21{,}794.9\ \text{Hz}.
$$

#### Exercise 3 — Stack depth, margin, and the paint probability

The stack holds 256 words. The high-water scan returns \(H = 142\), meaning
indices 0 to 141 still hold the paint and indices 142 to 255 were touched. With
the guard at indices 1 to 4 and the canary at index 0:

$$
\text{used} = 256 - 142 = 114\ \text{words} = 456\ \text{bytes},
$$

$$
\text{free} = 142\ \text{words} = 568\ \text{bytes},
$$

$$
\text{margin} = H - G = 142 - 4 = 138\ \text{words} = 552\ \text{bytes}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(H\) | lowest index still holding the paint | word |
| \(G\) | highest guard-band index, 4 | word |
| \(\text{used}\) | words between \(H\) and the stack top | word |
| \(\text{margin}\) | words between the guard and the deepest use | word |

The first overflow indication is \(H \le 4\): the deepest write reached the
guard band. \(H = 0\) means the canary itself was overwritten. The margin is
positive here by 138 words, so the task has 552 bytes of unused stack.

A 4-byte overflow below the frame touches index 205, the word immediately
below the 50-word full frame at indices 206 to 255. The scan then returns
\(H = 205\), not 142. The canary at index 0 is untouched, so it cannot see this
event; the MPU guard below index 0 faults only when the pointer reaches the
base. Between the frame and the base, the paint scan is the only detector, and
it reports after the run rather than at the faulting store. For production,
place an MPU no-access region at a configured waterline, keep the canary as a
cheap backstop, and treat the high-water result as diagnostic evidence.

A random 32-bit write equals the paint with probability \(2^{-32}\). Over
\(n\) painted words and \(r\) runs the expected number of false untouched words
is

$$
E_{\text{false}} = n r \, 2^{-32}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(E_{\text{false}}\) | expected words made equal to the paint | word |
| \(n\) | painted words per scan, 200 | word |
| \(r\) | runs, 10,000 | run |
| \(2^{-32}\) | probability a random word equals the paint | dimensionless |

For the measured configuration:

$$
E_{\text{false}} = 200 \cdot 10{,}000 \cdot 2^{-32}
= 4.66 \times 10^{-4}.
$$

The probability of at least one false word is
\(1 - e^{-E} \approx 4.66 \times 10^{-4}\). That is small per test campaign and
far too large for a safety argument: the canary is a detector, not a proof.

#### Exercise 4 — Blocking and unblocking a task

The extension adds one flag to `MiniTcb` and two operations to `MiniKernel`.
The flag distinguishes a task that is waiting from one that is merely ready:

```cpp
struct MiniTcb {
  // existing fields
  bool blocked{false};
};
```

`block_current()` has five preconditions: the kernel has started, `current_` is
a valid task, that task is not already blocked, its frame is consistent and its
canary is intact, and at least one other task is ready. The last condition is
the idle guarantee: a blocked task cannot be the only runnable context. The
operation marks the task blocked, leaves it out of the ready lists, raises
`switch_pending_`, and services the request unless a critical section is
active:

```cpp
[[nodiscard]] SwitchResult block_current() noexcept {
  if (!started_ || current_ == kInvalidTask || critical_depth_ != 0u) {
    if (!started_ || current_ == kInvalidTask) {
      return SwitchResult::rejected;
    }
  }
  MiniTcb& from = tasks_[static_cast<usize>(current_)];
  if (from.blocked || !from.consistent() || !from.canary_ok()) {
    return SwitchResult::rejected;
  }
  if (lists_.best() == kInvalidTask) {
    return SwitchResult::rejected;  // no idle context to run
  }
  from.blocked = true;
  switch_pending_ = true;
  if (critical_depth_ != 0u) {
    return SwitchResult::deferred;
  }
  const SwitchResult result =
      service_pendsv() == PendSvOutcome::refused ? SwitchResult::rejected
                                                  : SwitchResult::serviced;
  if (result == SwitchResult::rejected) {
    from.blocked = false;  // the task is still running
  }
  return result;
}
```

The first `if` is clumsy as written; the cleaner form is a single guard:

```cpp
if (!started_ || current_ == kInvalidTask) {
  return SwitchResult::rejected;
}
```

`service_pendsv()` needs two changes. The outgoing task must not be reinserted
when it is blocked, and selection must switch even to a less urgent idle task:

```cpp
const TaskId candidate = lists_.best();
TaskId next = current_;
if (candidate != kInvalidTask) {
  const Priority candidate_priority = lists_.priority_of(candidate);
  if (from.blocked || candidate_priority <= from.priority) {
    next = candidate;
  }
}
if (from.blocked && next == current_) {
  return PendSvOutcome::refused;
}
```

After the save, the state and list update become

```cpp
from.state = from.blocked ? TaskState::blocked : TaskState::ready;
if (!from.blocked) {
  if (!lists_.insert(current_, from.priority)) {
    return PendSvOutcome::refused;
  }
}
```

`unblock(TaskId id)` requires a started kernel, a valid task, the blocked flag
set, state `blocked`, a consistent frame, and an intact canary. It clears the
flag, marks the task ready, inserts it at the tail of its priority list, and
pends a switch if the task is more urgent than the running one:

```cpp
[[nodiscard]] bool unblock(TaskId id) noexcept {
  if (!started_) {
    return false;
  }
  MiniTcb* tcb = task(id);
  if (tcb == nullptr || !tcb->blocked ||
      tcb->state != TaskState::blocked ||
      !tcb->consistent() || !tcb->canary_ok()) {
    return false;
  }
  tcb->blocked = false;
  tcb->state = TaskState::ready;
  if (!lists_.insert(id, tcb->priority)) {
    tcb->blocked = true;
    tcb->state = TaskState::blocked;
    return false;
  }
  if (current_ != kInvalidTask &&
      tcb->priority < tasks_[static_cast<usize>(current_)].priority) {
    switch_pending_ = true;
    if (critical_depth_ == 0u) {
      (void)service_pendsv();
    }
  }
  return true;
}
```

The effects are summarised in one table:

| Item | `block_current()` | `unblock(id)` |
| :--- | :---------------- | :------------ |
| `switch_pending_` | set true; cleared when serviced | set only if more urgent |
| `current_` | unchanged until PendSV selects | unchanged until PendSV selects |
| ready lists | blocked task is absent | inserted at the tail of its priority |
| task state | `running` to `blocked` | `blocked` to `ready` |
| canary | checked before blocking | checked before unblocking |
| frame | saved by the outgoing switch | unchanged |

Both operations touch a fixed number of fields: one list insert or none, one
bitmap lookup, and no loop over tasks. The blocked task's saved frame stays in its stack, so the
context survives any number of switches while it waits.

The host test uses three tasks: `worker` at priority 1, `other` at priority 3,
and `idle` at priority 7. It fails if a blocked task is ever selected, if the
deferral does not hold across a critical section, or if `unblock` inserts twice:

```cpp
void test_blocking() {
  MiniKernel<4> kernel;
  std::array<u32, 64> worker_stack{};
  std::array<u32, 64> other_stack{};
  std::array<u32, 64> idle_stack{};
  const TaskId worker = kernel.add_task(
      {"worker", Priority{1u}, worker_stack, FrameKind::basic,
       0x0800'0101u, 0x0800'0201u});
  const TaskId other = kernel.add_task(
      {"other", Priority{3u}, other_stack, FrameKind::basic,
       0x0800'0301u, 0x0800'0401u});
  const TaskId idle = kernel.add_task(
      {"idle", Priority{7u}, idle_stack, FrameKind::basic,
       0x0800'0501u, 0x0800'0601u});
  CHECK(worker != kInvalidTask);
  CHECK(other != kInvalidTask);
  CHECK(idle != kInvalidTask);
  CHECK(kernel.start());
  CHECK(kernel.current() == worker);

  kernel.enter_critical();
  CHECK(kernel.block_current() == SwitchResult::deferred);
  CHECK(kernel.current() == worker);
  CHECK(kernel.switch_pending());
  kernel.exit_critical();
  CHECK(kernel.current() == other);
  CHECK(kernel.task(worker)->state == TaskState::blocked);
  CHECK(!kernel.lists().contains(worker));

  CHECK(kernel.yield() == SwitchResult::no_switch);
  CHECK(kernel.current() == other);  // the blocked worker was not selected

  CHECK(kernel.unblock(worker));
  CHECK(kernel.current() == worker);
  CHECK(!kernel.unblock(worker));  // already unblocked
  CHECK(!kernel.unblock(kInvalidTask));

  std::array<u32, 64> solo_stack{};
  MiniKernel<2> solo;
  const TaskId only = solo.add_task(
      {"only", Priority{1u}, solo_stack, FrameKind::basic,
       0x0800'0701u, 0x0800'0801u});
  CHECK(solo.start());
  CHECK(solo.block_current() == SwitchResult::rejected);
  CHECK(solo.current() == only);
  CHECK(!solo.task(only)->blocked);
}
```

The `yield()` after the block is the critical assertion: the worker is blocked
and absent from the ready lists, so the switch cannot return to it even though
its priority is the most urgent. The solo case fails the idle guarantee and
leaves the running task current instead of stranding the CPU.

#### Exercise 5 — Reconstructing the field dump

Decode the reported registers first. `CONTROL = 0x0000_0006` is
`nPRIV = 0`, `SPSEL = 1`, `FPCA = 1`. `FPCCR = 0x8000_0000` is `ASPEN = 1`,
`LSPEN = 0`. The current task has used the FPU, and automatic stacking is
enabled, so the hardware entry stacked the 18-word FP area below the basic
frame. The true frame is extended:

$$
W = 8 + 8 + 18 = 34\ \text{words},
\qquad
S = 136\ \text{bytes}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(W\) | true frame length from the saved PSP | word |
| \(S\) | true frame length in bytes | byte |
| \(18\) | S0-S15, FPSCR, reserved | word |

The correct encoding is

$$
\text{EXC\_RETURN} = \mathtt{0xFFFFFFE1} \mid (0 \ll 4) \mid (1 \ll 3) \mid (1 \ll 2)
= \mathtt{0xFFFFFFED}.
$$

The TCB records a 16-word basic frame and the same saved PSP. The mismatch is
therefore in `EXC_RETURN` and the frame length, not in the stack pointer. With
`LR = 0xFFFF_FFFD` the hardware is told to pop a basic frame:

| Step | PSP value | What happens |
| :--- | :-------- | :----------- |
| Saved PSP | \(0x2000\_1F60\) | points at R4 |
| After the R4-R11 pop | \(0x2000\_1F80\) | hardware base of the wrong frame |
| Hardware reads PC at \(+24\) | \(0x2000\_1F98\) | index 14 of the true frame |
| True extended PC slot | \(0x2000\_1FE0\) | index 32, after S0-S15 |

| Symbol | Meaning | Address |
| :----- | :------ | :------ |
| \(PSP\) | saved pointer, first word is R4 | \(0x2000\_1F60\) |
| \(PSP_{\text{basic}}\) | base after popping eight software words | \(0x2000\_1F80\) |
| \(a_{PC,\text{wrong}}\) | slot the basic return reads as PC | \(0x2000\_1F98\) |
| \(a_{PC,\text{right}}\) | slot the extended return reads as PC | \(0x2000\_1FE0\) |

In the true extended layout, \(0x2000\_1F98\) is index 14 from the saved PSP:
the FP base is index 8, so index 14 is S6. The dump's value at that address is
`0x3F80_0000`, the representation of 1.0. The basic return loads it into PC,
the core branches to a non-executable address, and the fault escalates to
HardFault. The frame top is \(0x2000\_1F60 + 136 = 0x2000\_1FE8\).

Two code changes remove both failure modes. First, PendSV must save the
hardware's `LR` in the TCB beside the PSP and load it back before `BX LR`;
the kernel must never synthesize the encoding from a compile-time policy.
Second, the frame kind must follow the live context: read bit 4 of the saved
encoding, and when the task also owns S16-S31, save and restore the 16
callee-saved words and upgrade the kind to full. A TCB that promises a basic
frame while `fpu_live` is set must be refused rather than truncated.

The reproduction test builds a legitimate extended task, then asks the model
to describe it as basic and checks the refusal:

```cpp
void test_ex5_mismatch() {
  std::array<u32, 64> stack{};
  embedded::rtos::MiniTcb tcb{};
  tcb.name = "field";
  tcb.stack = stack;
  tcb.priority = Priority{1u};
  tcb.sp_index = 64u - 34u;
  tcb.frame_kind = FrameKind::extended;
  tcb.fpu_live = true;
  tcb.exc_return = ContextFrame::exc_return_for(
      FrameKind::extended, true, true);
  ContextFrame frame = tcb.frame();
  CHECK(frame.initialize(0x0800'0101u, 0x0800'0201u));
  CHECK(tcb.consistent());
  CHECK(tcb.exc_return == 0xFFFF'FFEDu);
  CHECK(tcb.frame_word_count() == 34u);
  CHECK(frame.layout().hw_base == 26u);
  CHECK(frame.pc() == stack[64u - 34u + 32u]);

  stack[64u - 34u + 14u] = 0x3F80'0000u;
  tcb.exc_return = ContextFrame::kExcReturnThreadPspBasic;
  CHECK(!tcb.consistent());  // the encoding and the length disagree

  tcb.exc_return = ContextFrame::exc_return_for(
      FrameKind::extended, true, true);
  CHECK(tcb.consistent());
  tcb.frame_kind = FrameKind::basic;
  CHECK(!tcb.consistent());  // FPU-live task cannot be a basic frame

  MiniKernel<2> kernel;
  std::array<u32, 64> task_stack{};
  const TaskId task = kernel.add_task(
      {"field", Priority{1u}, task_stack, FrameKind::basic,
       0x0800'0101u, 0x0800'0201u});
  CHECK(task != kInvalidTask);
  CHECK(kernel.start());
  kernel.note_fpu_used();
  CHECK(kernel.yield() == SwitchResult::rejected);
  CHECK(kernel.current() == task);
  CHECK(kernel.switch_count() == 0u);
}
```

The decisive checks are that the mismatched TCB is inconsistent, that `yield()`
returns `rejected`, that the current task does not change, and that
`switch_count()` stays at zero. A kernel that returned with the basic encoding
would increment the switch counter and resume at `0x3F80_0000`; the test fails
in exactly that case.

### Chapter 8 — Scheduling, WCET, RTA

#### Exercise 1 — The four-task table

The utilisation is the sum of the four ratios:

$$
U = \frac{100}{1000} + \frac{200}{2000} + \frac{300}{4000} + \frac{100}{5000}
= 0.1 + 0.1 + 0.075 + 0.02 = 0.295.
$$

The four-task Liu–Layland bound is

$$
4\left(2^{1/4}-1\right) = 4\left(1.189207 - 1\right) = 0.7568.
$$

The number \(0.295\) is below the bound, but the bound does not apply to this
set: task \(D\) has \(D_D = 1500\) µs and \(T_D = 5000\) µs, and the theorem
assumes \(D_i = T_i\). The subset \(\{A, B, C\}\) has \(U = 0.275\), below the
three-task bound of 0.7798, so that subset is guaranteed schedulable under
rate-monotonic order. Task \(D\) needs the exact recurrence.

Rate-monotonic order is \(A\) (1000), \(B\) (2000), \(C\) (4000), \(D\) (5000).
The evaluations are:

| Task | \(R^{(0)}\) | \(R^{(1)}\) | \(R^{(2)}\) | \(R^{(3)}\) | \(D_i\) | Verdict |
|:--|--:|--:|--:|--:|--:|:--|
| \(A\) | 100 | — | — | — | 1000 | met |
| \(B\) | 200 | 300 | 300 | — | 2000 | met |
| \(C\) | 300 | 600 | 600 | — | 4000 | met |
| \(D\) | 100 | 700 | 700 | — | 1500 | met |

The first iteration for \(D\) is
\(100 + 100 + 200 + 300 = 700\), counting one release of each higher-priority
task. The second iteration repeats 700, because none of the three periods
divides into a window shorter than itself. The set is schedulable, and the
tightest task is \(D\) with 800 µs of slack.

The largest blocking term on \(B\) is found by the piecewise method of Section
2. Task \(B\) has \(C = 200\), \(T_{hp} = 1000\), \(C_{hp} = 100\), and
\(D = 2000\):

| Least-fixed-point regime | \(k\) | Fixed point \(R\) | Regime condition | Feasible |
|:--|--:|:--|:--|:--|
| \(R \le T_{hp}\) | 1 | \(300 + B\) | \(B \le 700\) | yes |
| \(T_{hp} < R \le 2T_{hp}\) | 2 | \(400 + B\) | \(700 < B \le 1600\) | yes, up to 1600 |
| — | \(\ge 3\) | \(> 2000\) | \(B > 1600\) | no |

The largest consistent value is \(B = 1600\) µs. At that value the base is
1800, the first evaluation is \(2000\), and the second repeats 2000, so
\(R_B = D_B\) exactly. At \(B = 1601\) the first evaluation is 2001 and the
task misses on the first iteration. The answer is a boundary of the
recurrence, not a rounded safety factor.

#### Exercise 2 — The counter that lies

Two mechanisms produce a sample near \(2^{32}\) cycles.

The first is a genuine long window. If interrupts are enabled and the task is
blocked, or if the harness measures a response window instead of the task
body, the counter difference really is close to \(2^{32}\). The sample is a
valid count but not a \(C_i\): it contains the blocking or the interference
that the recurrence adds separately. Inserting it as \(C_i\) double-counts.

The second is aliasing. The subtraction returns
\((E - S) \operatorname{mod} 2^{32}\), so a true interval of
\(2^{32} + \delta\) cycles reports \(\delta\). A sample near \(2^{32}\) is
therefore consistent with a true interval of \(2 \times 2^{32} - 296\) cycles,
which is 50.5 s, as well as with a true interval of \(2^{32} - 296\). The
harness cannot distinguish them from the counter alone.

The wrap time at 170 MHz is

$$
t_{\text{wrap}} = \frac{2^{32}}{170 \times 10^{6}}
= 25.2645\ \text{s}.
$$

The largest interval that can be measured unambiguously is strictly less than
\(2^{32}\) cycles, that is 25.2645 s; a single wrap is handled by the unsigned
subtraction, and a second wrap is not. One cycle is
\(1/170\times10^{6} = 5.8824\) ns.

The bring-up sequence distinguishes the three failure modes:

1. Set `DEMCR.TRCENA` (bit 24) and read `DEMCR` back.
2. Set `DWT_CTRL.CYCCNTENA` (bit 0).
3. Read `DWT_CYCCNT`, spin a bounded volatile loop, and read it again. Require
   the difference to be greater than zero and smaller than the loop's upper
   bound.
4. If the difference is zero, read `DWT_LAR`. A locked value means a debug
   probe owns the DWT; the lock is released only with the key `0xC5ACCE55`, and
   only when the probe permits it. If the register is not locked, check that the
   debug clock is enabled and that the core is not in a sleep mode that gates
   the counter.
5. Reject zero samples in the profiler, and reject samples longer than the
   measured task's period in the analysis: a \(C_i\) larger than \(T_i\) means
   the sample is not a task body.

The check is a second read, not a read-back of the enable bit. The enable bit
reads as written even when the counter is frozen.

#### Exercise 3 — Two blocking bounds, one API

The table is a fixed-capacity array of critical sections, each naming the
owner, the mutex ceiling, and the measured length:

```cpp
struct CriticalSection {
  TaskId owner;
  Priority ceiling;      // most urgent user of that mutex
  u32 length_cycles;
};

template <usize Capacity>
class BlockingTable {
 public:
  Expected<void, BlockingError> add(const CriticalSection& section) noexcept;

  // Sum over lower-priority tasks sharing a mutex with the subject.
  Expected<u32, BlockingError> inheritance_bound(TaskId subject,
                                                 Priority base) const noexcept;

  // Maximum over lower-priority users whose ceiling is at least as urgent.
  Expected<u32, BlockingError> ceiling_bound(TaskId subject,
                                              Priority base) const noexcept;
};
```

The validation at `add` is the part that makes the table an argument rather
than a list. Each mutex has one ceiling, and that ceiling must equal the most
urgent base priority of its declared users; a section whose `ceiling` is more
urgent than its owner's base priority is a table error, because the owner could
never run at a priority more urgent than its own without inheritance. A section
of zero length is rejected, and the capacity is a template argument, so the
table never allocates.

The inheritance bound sums the longest section of every lower-priority task
that shares at least one mutex with the subject. The reason is that each such
task can block the subject once per shared mutex, and a task that shares two
mutexes can block twice; the sum is therefore the worst case over the set, not
a pessimism about one task. The ceiling bound takes the maximum over the same
tasks, filtered by the ceiling: the holder runs at the ceiling, so it cannot be
preempted by any declared user, and the subject can be blocked by at most one
section. The two bounds differ by a sum versus a maximum, which is the whole
safety argument of the protocol.

Both functions saturate at \(2^{32}-1\) and return the saturated value with a
flag, rather than wrapping. The subject's base priority is passed in, because
the table does not store the task set and the ceiling comparison is a property
of the caller's intended order.

#### Exercise 4 — The field failure in the table

The three modelling errors are:

1. **Mean WCET.** The logger's 1.1 ms mean replaces its 3 ms maximum. The long
   flash write is rare, so it barely moves the mean and completely determines
   the response.
2. **Zero blocking.** The 1.7 ms critical section is absent from \(B_i\), so
   telemetry is analysed as if the bus were private.
3. **Utilisation used as the proof.** The set is above the three-task bound of
   0.7798, so the utilisation table says nothing; the passing column is a
   necessary condition misread as a sufficient one.

The rate-monotonic order is *not* an error here, because every deadline equals
its period. It would be an error only if a deadline were shorter, in which case
rate-monotonic order could fail while another order passes.

Only the blocking term changes the verdict on its own. With the maximum WCET
and \(B = 0\), the responses are 100 µs, 300 µs, and 3,800 µs, all within their
deadlines. With \(B = 1.7\) ms, telemetry's first evaluation is 2.1 ms against
a 2 ms deadline and the set fails. The mean WCET alone, with \(B = 0\), still
passes; the utilisation argument alone never produced a miss verdict at all.

Fix the errors in this order: first measure the maximum WCET, so the table
describes the real task; then measure the longest critical section and insert
\(B_i\), which flips the verdict; then replace the utilisation argument with
the exact recurrence, so the report names telemetry as the first failing task
and records the iteration count. Each intermediate table is conservative: the
mean table understates the truth, the maximum table with \(B = 0\) is still an
under-approximation of the response, and the final table is the only one that
can prove a miss.

#### Exercise 5 — The chain

Under basic priority inheritance, \(H\) blocks on the mutex held by \(L_1\)
for 40 µs, and \(L_1\) is blocked on the mutex held by \(L_2\) for 30 µs. The
chain contributes both sections:

$$
B_H^{\text{inherit}} = 40 + 30 = 70\ \mu\text{s}.
$$

With \(C_H = 100\) µs and no higher-priority tasks, the response is

$$
R_H^{\text{inherit}} = 100 + 70 = 170\ \mu\text{s},
$$

which still meets the 1 ms deadline, so the chain costs margin rather than the
verdict in this example.

Under the full ceiling protocol, the mutex held by \(L_1\) has ceiling
\(P_H = 1\), because \(H\) is a user, and the mutex held by \(L_2\) has ceiling
\(P_{L_1} = 2\), because \(L_1\) is a user. The admission rule refuses a lock
when the caller's priority is not more urgent than the ceiling of a resource
held by another task. \(L_1\) at priority 2 cannot acquire the first mutex while
\(L_2\) holds the second, whose ceiling is 2: the request is refused before
\(L_1\) takes ownership. \(H\) therefore finds the first mutex free, or waits
only for a section that \(L_1\) already owns:

$$
B_H^{\text{ceiling}} = 40\ \mu\text{s}, \qquad
R_H^{\text{ceiling}} = 100 + 40 = 140\ \mu\text{s}.
$$

The difference is exactly the 30 µs section that the admission rule removes.
Note the scope of the header: `PriorityCeilingMutex<Ceiling>` implements the
single-mutex boost, which bounds one mutex at a time. A task that already owns
one mutex can still block on a second, so the chained bound of 70 µs is the
correct one unless the admission rule is added on top. The two-mutex example is
the reason the rule exists; the single-mutex type is the primitive on which it
is built.

### Chapter 9 — Synchronization, Zero-Copy Pools

#### Exercise 1 — Conservation and sizing

The ring reserves one slot to distinguish full from empty, so its usable depth is

$$
D_u = D - 1 = 8 - 1 = 7\ \text{handles}.
$$

The mean number of blocks in flight follows from Little's law:

$$
L = \lambda W = 8000\ \text{s}^{-1} \times 400\times10^{-6}\ \text{s}
= 3.2\ \text{blocks}.
$$

The deterministic pool minimum adds one block to the ceiling of the mean occupancy, because the block being acquired or released is not part of the steady-state in-flight count:

$$
N_{\min} = \left\lceil \lambda W_{\max} \right\rceil + 1
= \left\lceil 3.2 \right\rceil + 1 = 4 + 1 = 5\ \text{blocks}.
$$

The independent-occupancy model gives the exhaustion probability:

$$
P_{\text{exhaust}} = u^N = 0.75^{12}
= 0.031676\ldots \approx 3.17\%.
$$

The quantities are collected below.

| Quantity | Formula | Value |
| :------- | :------ | :---- |
| usable ring depth | \(D - 1\) | 7 handles |
| mean blocks in flight | \(\lambda W\) | 3.2 blocks |
| deterministic pool minimum | \(\lceil \lambda W \rceil + 1\) | 5 blocks |
| blocks above the minimum | \(N - N_{\min}\) | 7 blocks |
| cost of the extra blocks | \(7 \times 76\) | 532 B |
| total pool footprint | \(12 \times 76 + 8\) | 920 B |
| exhaustion probability | \(0.75^{12}\) | 3.17% |

Twelve blocks exceed the deterministic minimum by seven, so the pool itself is sufficient for the stated mean load. Two qualifications matter. First, the ring depth is the tighter constraint: only seven handles can be queued at once, so a burst that acquires more than seven blocks cannot publish all of them until the consumer drains the ring. If all twelve blocks may legitimately be outstanding, the ring must be enlarged to \(D = 16\), whose usable depth is 15. Second, the independent model predicts a 3.17% chance that all twelve blocks are in use, which is too high for a protection path that must not drop a sample. If the loss budget is one percent, the pool needs

$$
N \ge \left\lceil \frac{\ln 0.01}{\ln 0.75} \right\rceil
= \left\lceil \frac{-4.60517}{-0.28768} \right\rceil
= \left\lceil 16.008 \right\rceil = 17\ \text{blocks}.
$$

Seventeen blocks cost \(17 \times 76 + 8 = 1300\) bytes, or 380 bytes more than twelve. If the loss budget is five percent, eleven blocks suffice (\(0.75^{11} = 4.22\%\)). The sizing decision is therefore a loss-budget decision, not a property of the conservation law: conservation says the pool cannot lose a block it owns, not that it owns enough blocks.

#### Exercise 2 — Handle decode

Evaluate the word field by field:

$$
\begin{aligned}
\text{raw} &= \mathtt{0x8000\_0000} \mid (\mathtt{0x2A} \ll 12) \mid \mathtt{0x0B5} \\
&= \mathtt{0x8000\_0000} \mid \mathtt{0x0002\_A000} \mid \mathtt{0x0000\_00B5} \\
&= \mathtt{0x8002\_A0B5}.
\end{aligned}
$$

The decode uses the masks defined by the header:

$$
\text{valid} = (\text{raw} \gg 31) \mathbin{\&} 1 = 1,
$$

$$
\text{index} = \text{raw} \mathbin{\&} \mathtt{0x0FFF} = \mathtt{0x0B5} = 181,
$$

$$
\text{generation} = (\text{raw} \gg 12) \mathbin{\&} \mathtt{0x7FFFF}
= \mathtt{0x2A} = 42.
$$

| Field | Mask | Value | Meaning |
| :---- | :--- | :---- | :------ |
| valid | `0x8000_0000` | 1 | live handle, not the null handle |
| generation | `0x7FFF_F000`, shifted right 12 | 42 | the slot has been returned 41 times |
| index | `0x0000_0FFF` | 181 | names slot 181 of the pool array |

For a pool with 64 blocks, the valid bit passes but the index test fails, because \(181 \ge 64\). The operation returns

```text
PoolError::invalid_handle
```

before it reads the block state or compares the generation. The index is a capability, and the range check is the first gate that makes it safe.

For a pool with at least 182 blocks, the remaining checks are:

1. the block state is `checked_out`; a free block returns `stale_handle`, a queued block returns `queued`;
2. the block generation equals 42; any other value returns `stale_handle`.

The generation field holds 19 bits, so the counter has \(2^{19} - 1 = 524287\) distinct nonzero values. Starting from generation 42, the counter reaches 1 after

$$
524287 - 42 + 1 = 524246\ \text{returns},
$$

and the original value 42 reappears after exactly 524287 returns. At that instant a retained handle with generation 42 is indistinguishable from a freshly acquired handle for the same slot. If the block is checked out, the pool accepts the stale handle and the ABA alias has occurred; if the block is free, the pool returns `stale_handle`; if it is queued, the pool returns `queued`. The alias is the documented limit of the generation defence, not a violation of it: the design promises detection within the wrap horizon, and the test exercises the boundary so the promise is visible.

#### Exercise 3 — Mutex timeout and restore

The timeout is a kernel policy layered on the existing mutex. `PriorityMutex::cancel_wait(task)` removes a registered waiter and recomputes the owner's effective priority. A timer expiry calls it; the waiting task, when it next runs, observes that it is no longer in the waiter array and reports a timeout to its caller. No new mutex state is needed, because the mutex's job is to say who owns the lock and who is waiting, not to measure ticks.

The host test uses three tasks and a fixed event order. The owner runs at priority 6, the high waiter at priority 1, and the medium waiter at priority 3. A lower number is more urgent.

| Event | Owner base | Owner effective | Waiters | Assertion |
| :---- | :--------- | :-------------- | :------ | :-------- |
| owner locks | 6 | 6 | none | `lock(10, 6) == acquired` |
| high locks | 6 | 1 | 20 | `lock(20, 1) == blocked`, `boosted()` |
| medium locks | 6 | 1 | 20, 30 | effective stays 1 |
| high times out | 6 | 3 | 30 | `cancel_wait(20)` succeeds, effective is 3 |
| medium times out | 6 | 6 | none | `boosted()` is false |
| owner unlocks | — | — | none | restore report is 6, next owner invalid |

The test body follows the table directly:

```cpp
PriorityMutex mutex;

CHECK(mutex.lock(10u, 6u).value() == LockOutcome::acquired);
CHECK(mutex.lock(20u, 1u).value() == LockOutcome::blocked);
CHECK(mutex.effective_priority() == 1u);
CHECK(mutex.boosted());

CHECK(mutex.lock(30u, 3u).value() == LockOutcome::blocked);
CHECK(mutex.effective_priority() == 1u);

CHECK(mutex.cancel_wait(20u).has_value());
CHECK(!mutex.is_waiting(20u));
CHECK(mutex.effective_priority() == 3u);

CHECK(mutex.cancel_wait(30u).has_value());
CHECK(mutex.effective_priority() == 6u);
CHECK(!mutex.boosted());
CHECK(mutex.waiter_count() == 0u);

auto report = mutex.unlock(10u);
CHECK(report.has_value());
CHECK(report.value().restored_priority == 6u);
CHECK(report.value().next_owner == kInvalidTask);
CHECK(report.value().inherited_priority == kInvalidPriority);
```

The proof has three parts. First, the boost is recomputed from the remaining waiters, not from a cached maximum: after the priority-1 waiter cancels, the owner falls back to the priority-3 waiter rather than staying at 1. Second, a timed-out waiter cannot become the owner later, because `cancel_wait()` removes its entry before returning; an `unlock()` after both cancellations reports `next_owner == kInvalidTask`, and a stale `unlock(20u)` returns `not_owner`. Third, the restore is explicit: `restored_priority` is the owner's base priority, so the caller has the value it needs to reprogram the kernel's priority field. A test that only checked `effective_priority() == base` after unlock would miss a mutex that restored the field but reported the wrong value, or reported the right value but left the kernel at the inherited level.

The failure injection is one line in `cancel_wait()`: remove the `recompute_effective()` call. The high waiter's cancellation then leaves the owner at priority 1, the assertion `effective_priority() == 3u` fails, and the test names the missing recomputation. A second injection removes the `remove_waiter()` call; `is_waiting(20u)` stays true and the later `unlock()` hands the mutex to the timed-out task, which the `next_owner` assertion catches.

The wait-chain bound is part of the timing argument for two reasons. Operationally, `recompute_effective()` and `most_urgent_waiter()` scan the waiter array, so an unbounded array would make the unlock path's execution time grow with load; at `kMaxWaiters = 8` the scan is a fixed eight comparisons, and the inheritance cost is a constant in the response-time recurrence. Structurally, the bound caps the number of wait-for edges incident on one mutex, so the blocking term \(B_i\) is a finite sum over the mutexes in the task set. A ninth waiter is rejected with `chain_full`; that is a deliberate design limit, not an implementation detail. An unbounded chain can hide a deadlock or make the blocking term a function of the number of tasks, and then the response-time claim of Chapter 8 no longer holds.

#### Exercise 4 — Lost-wakeup diagnosis

The trace has two defects that reinforce each other. The first is ordering: the producer signals the token before the handle publication is visible, so the consumer can consume the signal, load the head with acquire semantics, and still read the old value. The second is liveness: a binary token is an edge, not a count. After the consumer consumes the token for the first block, a second publication without a second signal leaves the consumer asleep with a non-empty queue. The consumer must drain the queue after a wake, and the producer must signal after every successful push; either rule alone leaves a window.

The broken sequence is:

```text
consumer: pop() -> empty
producer: signal()
consumer: try_consume() -> true, token now empty
consumer: pop() -> empty (head not published or not acquired)
consumer: sleep
producer: push(H1), no signal
state:     asleep = true, queue non-empty, token empty
```

The corrected sequence publishes first, signals second, and drains on wake:

```text
producer: fill H1
producer: push(H1)          release-store the head after the slot write
producer: signal()          release-store the token
consumer: pop()             acquire-load the head, observe H1
consumer: process H1
consumer: pop()             keep draining until empty
consumer: try_consume()     consume one token, re-test
consumer: sleep             only if the queue is still empty
```

The exact host predicate is the one in the chapter test:

$$
\text{lost} = \text{asleep} \land (\text{queue.size} > 0)
\land \lnot \text{token.pending}.
$$

A normal empty queue has `queue.size() == 0`, so the predicate is false whether the consumer is asleep or awake. A correctly signalled non-empty queue has `token.pending() == true`, so the predicate is also false. The failure case is the only one with all three terms true: the consumer is asleep, work is queued, and no wakeup is pending. The assertions are:

```cpp
CHECK(asleep);
CHECK(queue.size() == 1u);
CHECK(!token.pending());
CHECK(lost_wakeup(asleep, queue, token));
```

The one-line change that makes the test fail before the fix is to reverse the two operations in the correct-order test:

```cpp
token.signal();
CHECK(queue.push(handle).has_value());
```

The consumer consumes the token, re-tests an empty queue, and sleeps; the later push leaves the block queued with no pending token. The `CHECK(lost_wakeup(asleep, queue, token))` that follows the push now reports the defect. In production the fix has three parts, not one: the producer's head store must be a release after the slot write, the consumer's head load must be an acquire before the slot read, and the consumer must loop over `pop()` after a wake rather than processing exactly one item per token. The latch removes the test-to-sleep race; the drain removes the one-token-per-item assumption; the publish-before-signal order removes the signal-to-data race.

#### Exercise 5 — Multi-producer pool

The single-producer ring has one writer for `head_`, and that is the property the release/acquire proof depends on. Adding a second producer breaks it at the head update. Two producers can read the same head value \(h\), both compute \(h+1\), and both store it:

| Step | Producer A | Producer B | `head_` | `slots_[h]` |
| :--- | :--------- | :--------- | :------ | :---------- |
| 1 | load head = h | | h | old |
| 2 | | load head = h | h | old |
| 3 | write A's handle | | h | A |
| 4 | | write B's handle | h | B, A lost |
| 5 | store h+1 | | h+1 | B |
| 6 | | store h+1 | h+1 | B |

One handle is lost and one slot is overwritten. Making the store a `fetch_add` or a compare-exchange is not sufficient by itself: a producer that reserves a slot can be preempted before writing it, while a second producer reserves the next slot and publishes; the consumer can then observe a head that covers a slot whose payload has not been written. The reservation and the publication must be separated, or the whole push must be serialized.

For this chapter's Cortex-M target, the simplest correct change is to put the entire push under `hal::CriticalSection`: the head check, the queue bitmap set, the pool transfer, the slot write, and the head store. The free list already uses a critical section for `acquire()` and `release()`, and the push is a handful of instructions, so the added latency is the same order as the pool operation. The consumer's `pop()` keeps its acquire load, and the release store on the head remains for the boundary where the consumer is not masked by the producer's critical section. The alternative is a bounded MPMC ring with a reservation counter and a separate publication counter: producers reserve with `fetch_add`, write their slot, and publish in ticket order behind a per-slot sequence number; the consumer advances only over published slots. That is lock-free but needs two counters, per-slot sequence state, and a careful wrap proof. The critical section is the right trade for a 10 kHz ISR on a single-core M4.

The generation check is unchanged and still detects a double return. `release()` increments the block's generation under the same pool critical section, no matter which producer calls it. A second return of the same handle, from either producer, fails the generation comparison with `stale_handle`; a handle retained across a re-acquire fails the same check. The generation is per block, not per producer, so adding a producer does not weaken the double-free detector.

The wait-chain bound does not change, because it bounds tasks waiting on a `PriorityMutex`, not producers pushing handles. If the two producers share a mutex, the bound still applies per mutex and the ninth waiter is still rejected with `chain_full`; the task set must be sized so that the bound is not reached in normal operation. The pool capacity does change in its inputs, not in its invariant. With two channels each acquiring at 8 kHz and holding a block for 400 microseconds,

$$
\lambda_{\text{total}} = \lambda_1 + \lambda_2 = 16000\ \text{s}^{-1},
$$

$$
L = \lambda_{\text{total}} W = 16000 \times 400\times10^{-6} = 6.4\ \text{blocks},
$$

$$
N_{\min} = \left\lceil 6.4 \right\rceil + 1 = 8\ \text{blocks}.
$$

Twelve blocks still clear the deterministic minimum, but the ring's usable depth of seven is now below the mean in-flight count, so the ring becomes the limiting resource before the pool does. Increase \(D\) to 16 (usable 15) or 32, and keep the conservation law \(F + O + Q = N\) as the postcondition after every push, pop, acquire, and release. The law itself is unchanged: a second producer changes the arrival rate and the contention, not the number of states a block can occupy.

### Chapter 10 — Functional Safety & MISRA

The five exercises are worked in the order they appear in the chapter. Each
solution states the computation, the result, and the engineering consequence.
The chapter's notation is used throughout: \(\lambda\) is a dangerous failure
rate per hour, \(\mathrm{DC}\) is diagnostic coverage, \(\mathrm{MTTR}\) is the
mean time to repair, \(T_p\) is the proof-test interval, \(T_s\) is the
supervisor period, \(C_s\) is the supervisor's worst-case execution time, and
\(t_a\), \(t_s\) are the actuator response and plant settle times.

#### Exercise 1 — PFH and diagnostic coverage

The channel has \(\lambda = 2 \times 10^{-6}\) per hour and
\(\mathrm{DC} = 0.95\). The detected and undetected rates are

$$
\lambda_D = \lambda \cdot \mathrm{DC}
= 2 \times 10^{-6} \cdot 0.95
= 1.9 \times 10^{-6}\ \text{per hour},
$$

$$
\lambda_U = \lambda \cdot (1 - \mathrm{DC})
= 2 \times 10^{-6} \cdot 0.05
= 1.0 \times 10^{-7}\ \text{per hour}.
$$

An undetected dangerous failure stays latent until the proof test, so it
contributes its full rate. A detected failure is repaired, and its contribution
is the detected rate multiplied by the repair time over the proof-test
interval. With \(\mathrm{MTTR} = 4\) hours and \(T_p = 8760\) hours:

$$
\mathrm{PFH}_{1oo1}
= \lambda_U + \frac{\lambda_D \cdot \mathrm{MTTR}}{T_p}
= 1.0 \times 10^{-7}
+ \frac{1.9 \times 10^{-6} \cdot 4}{8760}.
$$

The repair term is

$$
\frac{1.9 \times 10^{-6} \cdot 4}{8760}
= \frac{7.6 \times 10^{-6}}{8760}
= 8.6758 \times 10^{-10}\ \text{per hour},
$$

so

$$
\mathrm{PFH}_{1oo1}
= 1.0 \times 10^{-7} + 8.6758 \times 10^{-10}
= 1.0087 \times 10^{-7}\ \text{per hour}.
$$

This is inside the SIL 2 band, which runs from \(10^{-7}\) to \(10^{-6}\) per
hour. It is close to the lower edge of the band, which means the undetected
rate dominates and the repair term is almost irrelevant.

For a SIL 3 target of \(1 \times 10^{-8}\) per hour, the required coverage is

$$
\mathrm{DC} \ge 1 - \frac{\mathrm{PFH}_{\mathrm{target}}}{\lambda}
= 1 - \frac{1 \times 10^{-8}}{2 \times 10^{-6}}
= 1 - 0.005
= 0.995.
$$

The channel has \(0.95\), so it fails the SIL 3 target. The undetected rate is
\(1.0 \times 10^{-7}\) per hour, ten times the target. There are two ways to
close the gap: raise the coverage from \(0.95\) to \(0.995\), or reduce the
channel failure rate to

$$
\lambda \le \frac{\mathrm{PFH}_{\mathrm{target}}}{1 - \mathrm{DC}}
= \frac{1 \times 10^{-8}}{0.05}
= 2.0 \times 10^{-7}\ \text{per hour},
$$

which is one tenth of the present rate. The first option is a better diagnostic;
the second option is a better channel. A claim that says "the channel is SIL 3"
without naming which option was taken is not falsifiable.

| Quantity | Value | Unit |
| :------- | :---- | :--- |
| \(\lambda\) | \(2 \times 10^{-6}\) | per hour |
| \(\mathrm{DC}\) | 0.95 | dimensionless |
| \(\lambda_D\) | \(1.9 \times 10^{-6}\) | per hour |
| \(\lambda_U\) | \(1.0 \times 10^{-7}\) | per hour |
| \(\mathrm{PFH}_{1oo1}\) | \(1.0087 \times 10^{-7}\) | per hour |
| SIL band | SIL 2 | band |
| SIL 3 required coverage | 0.995 | dimensionless |

#### Exercise 2 — Voter reliability and mission time

Let one channel have reliability \(R(t) = e^{-\lambda t}\) with
\(\lambda = 5 \times 10^{-7}\) per hour. A 2oo3 voter works when at least two of
three channels work, so

$$
R_{2oo3}(t) = 3R(t)^2 - 2R(t)^3.
$$

The difference from a single channel is

$$
R_{2oo3}(t) - R(t)
= 3R^2 - 2R^3 - R
= -R(2R^2 - 3R + 1)
= R(1 - R)(2R - 1).
$$

The product is positive exactly when \(R > 0.5\). The crossover is therefore

$$
R(t) = e^{-\lambda t} = \frac{1}{2}
\quad\Longrightarrow\quad
t = \frac{\ln 2}{\lambda}
= \frac{0.693147}{5 \times 10^{-7}}
= 1.3863 \times 10^{6}\ \text{hours}.
$$

In years, with 8760 hours per year, the crossover is

$$
t = \frac{1.3863 \times 10^{6}}{8760}
= 158.3\ \text{years}.
$$

For missions shorter than that, the vote is more reliable than a single
channel. For longer missions the vote is less reliable, because the vote needs
two channels alive while a single channel needs only itself.

The mean time to failure of the vote is the integral of its reliability:

$$
\mathrm{MTTF}_{2oo3}
= \int_0^\infty \left(3e^{-2\lambda t} - 2e^{-3\lambda t}\right) dt
= \frac{3}{2\lambda} - \frac{2}{3\lambda}
= \frac{9 - 4}{6\lambda}
= \frac{5}{6\lambda}.
$$

With \(\lambda = 5 \times 10^{-7}\) per hour:

$$
\mathrm{MTTF}_{2oo3}
= \frac{5}{6 \cdot 5 \times 10^{-7}}
= \frac{5}{3 \times 10^{-6}}
= 1.6667 \times 10^{6}\ \text{hours}.
$$

A single channel has

$$
\mathrm{MTTF}_{1oo1} = \frac{1}{\lambda}
= 2.0 \times 10^{6}\ \text{hours}.
$$

The vote's MTTF is lower even though the vote is more reliable for short
missions. The reason is the tail of the distribution: when two channels have
failed, the vote fails even if the third channel is still alive, while a single
channel fails only when it fails. The integral weights the whole mission space,
including that tail. This is why a 2oo3 architecture is chosen for its
behaviour inside the mission and for its ability to tolerate one lying channel,
not because it maximizes MTTF. If the mission is shorter than 158 years, and a
safety mission usually is, the vote wins on the measure that matters.

| Quantity | Value | Unit |
| :------- | :---- | :--- |
| \(\lambda\) | \(5 \times 10^{-7}\) | per hour |
| Crossover \(t\) | \(1.3863 \times 10^{6}\) | hour |
| Crossover in years | 158.3 | year |
| \(\mathrm{MTTF}_{2oo3}\) | \(1.6667 \times 10^{6}\) | hour |
| \(\mathrm{MTTF}_{1oo1}\) | \(2.0 \times 10^{6}\) | hour |

#### Exercise 3 — Latency budget

The supervisor period is \(T_s = 2\) ms, the worst-case execution time is
\(C_s = 40\,\mu s = 0.04\) ms, the actuator response is \(t_a = 6\) ms, and the
plant settle time is \(t_s = 2\) ms. Detection needs two windows because the
first missing report degrades the function and the second removes the actuator
supply:

$$
t_{\mathrm{det}} = 2T_s = 2 \cdot 2 = 4\ \text{ms}.
$$

The decision time is the supervisor's worst case:

$$
t_{\mathrm{dec}} = C_s = 0.04\ \text{ms}.
$$

The reaction time is actuation plus settling:

$$
t_{\mathrm{react}} = t_a + t_s = 6 + 2 = 8\ \text{ms}.
$$

The total latency is

$$
t_{\mathrm{lat}} = t_{\mathrm{det}} + t_{\mathrm{dec}} + t_{\mathrm{react}}
= 4 + 0.04 + 8 = 12.04\ \text{ms}.
$$

Against a 15 ms fault-tolerant time interval the margin is

$$
t_{\mathrm{margin}} = 15 - 12.04 = 2.96\ \text{ms},
$$

or

$$
\frac{2.96}{15} = 0.1973 = 19.73\ \text{percent}.
$$

The largest legal period for the same interval is found by rearranging the
budget:

$$
T_s \le \frac{t_{\mathrm{FTTI}} - C_s - t_a - t_s}{2}
= \frac{15 - 0.04 - 6 - 2}{2}
= \frac{6.96}{2}
= 3.48\ \text{ms}.
$$

The design uses 2 ms, so it has room. If the actuator response doubles to
12 ms, the total becomes

$$
t_{\mathrm{lat}} = 4 + 0.04 + 12 + 2 = 18.04\ \text{ms},
$$

which is 3.04 ms over the 15 ms budget. The largest legal period becomes

$$
T_s \le \frac{15 - 0.04 - 12 - 2}{2}
= \frac{0.96}{2}
= 0.48\ \text{ms}.
$$

The lesson is that the sampling period cannot be chosen before the actuator is
chosen. A period that looks comfortable with a 6 ms actuator is illegal with a
12 ms actuator, even though the supervisor code did not change. The budget is a
property of the whole loop, and the FTTI must be compared with the sum, not with
each term separately.

| Quantity | Value | Unit |
| :------- | :---- | :--- |
| \(T_s\) | 2 | millisecond |
| \(C_s\) | 0.04 | millisecond |
| \(t_a\) | 6 | millisecond |
| \(t_s\) | 2 | millisecond |
| \(t_{\mathrm{det}}\) | 4 | millisecond |
| \(t_{\mathrm{dec}}\) | 0.04 | millisecond |
| \(t_{\mathrm{react}}\) | 8 | millisecond |
| \(t_{\mathrm{lat}}\) | 12.04 | millisecond |
| Margin in 15 ms FTTI | 2.96 | millisecond |
| Largest legal \(T_s\) | 3.48 | millisecond |
| Largest legal \(T_s\), doubled actuator | 0.48 | millisecond |

#### Exercise 4 — Bitmap and fault-log decode

The supervisor has `MaxTasks = 8` and `FaultCapacity = 4`, and five faults have
been reported oldest first:

1. `task_stalled`, task 2, detail `0b100`
2. `channel_disagreement`, invalid task, detail 3
3. `safe_state_unconfirmed`, invalid task, detail 0
4. `task_stalled`, task 3, detail `0b1000`
5. `monitor_stale`, invalid task, detail 0

The ring buffer has four slots. The first four reports fill slots 0, 1, 2, and
3, and the fifth report overwrites slot 0, which held the oldest record. After
the fifth report the write head is at slot 1:

$$
\operatorname{head} = 5 \operatorname{mod} 4 = 1.
$$

The retained records are reports 2 through 5. The `fault(index, out)` accessor
computes the oldest retained slot as

$$
\operatorname{start}
= (\operatorname{head} + \mathrm{FaultCapacity} - \operatorname{count})
  \operatorname{mod} \mathrm{FaultCapacity}
= (1 + 4 - 4) \operatorname{mod} 4
= 1.
$$

The logical order is therefore:

| Logical index | Ring slot | Record | Code | Task | Detail |
| :------------ | :-------- | :----- | :--- | :--- | :----- |
| 0 (oldest) | 1 | report 2 | `channel_disagreement` | invalid | 3 |
| 1 | 2 | report 3 | `safe_state_unconfirmed` | invalid | 0 |
| 2 | 3 | report 4 | `task_stalled` | 3 | `0b1000` |
| 3 (newest) | 0 | report 5 | `monitor_stale` | invalid | 0 |

The first report, `task_stalled` for task 2, is gone from the log but its code
is still in the bitmap. The bitmap is sticky: it is the live diagnostic, and it
is cleared only by `reset()`. The four retained records contain one
`task_stalled` entry, but the bitmap records that the code occurred at least
once.

The bitmap is the OR of the fault bits of all five reports. With
`task_stalled = 2`, `channel_disagreement = 3`, `safe_state_unconfirmed = 5`,
and `monitor_stale = 8`:

$$
0b1'0010'1100
= 2^{8} + 2^{5} + 2^{3} + 2^{2}
= 256 + 32 + 8 + 4
= 300
= 0x12C.
$$

Bit 0 is reserved for `none`, so the pattern `0b1'0010'1100` has bit 8 set for
`monitor_stale`, bit 5 for `safe_state_unconfirmed`, bit 3 for
`channel_disagreement`, and bit 2 for `task_stalled`. Bits 1 and 0 are zero, so
`self_test` and `none` are clear.

The first missing task in the mask `0b1001` is found by scanning from task 0
upward. The mask has bit 0 set (task 0) and bit 3 set (task 3). The scan stops
at the first set bit:

$$
\operatorname{first\_missing}(0b1001) = 0.
$$

The answer is task 0, not task 3. The function returns the lowest missing task
identifier, because the log and the ladder need one canonical detail value.

The next report is written at the current head, which is ring slot 1. That
overwrites the retained `channel_disagreement` record, which is the oldest
retained record. The count stays at 4, not 5, because `log_count_` saturates at
`FaultCapacity`:

$$
\operatorname{count} = \min(5, 4) = 4.
$$

The log is a bounded record of the most recent faults, not a full history. The
sticky bitmap is what preserves the fact that a fault code occurred, and the
ring buffer is what preserves the most recent detail for diagnosis. A design
that needs the full history must copy the records out before they are
overwritten, or use a larger capacity with a larger RAM budget.

#### Exercise 5 — C++20 design and debugging

The buggy guard destructor bumps the sequence to an even value
unconditionally. The constructor still marks the write in progress by storing
an odd sequence, so a complete writer is published correctly. The defect is the
guard that stores only the low half: the destructor publishes an even sequence
even though the high half is old. A reader then sees an even sequence before
and after the data, both sequence reads are equal, and the read succeeds with a
new low half and an old high half. That is the tear.

The buggy destructor is

```cpp
~WriteGuard() noexcept {
  const u32 sequence =
      cell_->sequence_.load(std::memory_order_relaxed);
  cell_->sequence_.store(sequence + 1u, std::memory_order_release);
}
```

The minimal patch is to publish the even sequence only when both halves were
stored:

```cpp
~WriteGuard() noexcept {
  if (low_done_ && high_done_) {
    const u32 sequence =
        cell_->sequence_.load(std::memory_order_relaxed);
    cell_->sequence_.store(sequence + 1u, std::memory_order_release);
  }
}
```

With the patch, a guard that stored only the low half leaves the sequence odd.
The next reader sees an odd sequence, retries, and fails closed. The next
complete writer sees the odd sequence in its constructor, moves it to the next
even boundary, stores the odd sequence again, publishes both halves, and
publishes the even sequence. The sequence counter is the publication protocol,
and an incomplete publication is a detected fault, not a stale value.

The reader must not reorder the second sequence load before the data loads.
The fence after the data loads is what makes the two sequence samples observe
the same publication state:

```cpp
[[nodiscard]] bool read(u64& value) const noexcept {
  for (u32 attempt = 0u; attempt < kMaxRetries; ++attempt) {
    const u32 before = sequence_.load(std::memory_order_acquire);
    if ((before & 1u) != 0u) {
      continue;
    }
    const u32 low = low_.load(std::memory_order_relaxed);
    const u32 high = high_.load(std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_acquire);
    const u32 after = sequence_.load(std::memory_order_relaxed);
    if (before == after) {
      value = (static_cast<u64>(high) << 32u)
              | static_cast<u64>(low);
      return true;
    }
  }
  return false;
}
```

The test that fails before the patch and passes after it uses a low-only guard.
The first complete publication establishes a full value. The low-only guard
then publishes a new low half and leaves the high half old. The buggy
destructor publishes an even sequence, so the reader accepts the mixed value
and returns `true`. The patched destructor leaves the sequence odd, so the
reader refuses the value, retries the bounded number of times, and returns
`false` with the output untouched. A complete publication afterwards recovers.

```cpp
TEST(MonitorCell, LowOnlyWriteFailsClosed) {
  MonitorCell cell{};
  cell.publish(0x0000'0001'0000'0002ull);
  u64 value = 0u;
  CHECK(cell.read(value));
  CHECK(value == 0x0000'0001'0000'0002ull);
  {
    MonitorCell::WriteGuard guard = cell.begin_write();
    guard.store_low(0x0000'0003u);
  }
  CHECK(!cell.read(value));
  CHECK(value == 0x0000'0001'0000'0002ull);
  cell.publish(0x0000'0004'0000'0005ull);
  CHECK(cell.read(value));
  CHECK(value == 0x0000'0004'0000'0005ull);
}
```

The mirrored test for a high-only guard is the same shape, with
`store_high(0x0000'0006u)`. In the buggy version the reader accepts
`0x0000'0006'0000'0002`; in the patched version it fails closed and the output
keeps the previous complete value.

The test is a mutation detector. Restore the unconditional destructor and the
low-only test fails on the `CHECK(!cell.read(value))` line, because the reader
returns `true` with the mixed value. Remove the acquire fence and the test can
fail intermittently under optimization, because the second sequence load can
move before the data loads. Remove the second sequence check and the reader
accepts the odd sequence. Each mutation has a distinct failure signature, which
is what makes the test evidence rather than a demonstration of the happy path.

### Chapter 11 — CAN Physical Bit Timing

#### Exercise 1 — Decode a tolerance-invalid tuple

The fields decode with the minus-one rule. `NBRP=19` is a functional prescaler
of 20, `NTSEG1=11` is 12 quanta before the sample point, `NTSEG2=3` is four
quanta after it, and `NSJW=0` is a one-quantum jump:

$$
\begin{gathered}
P = \text{NBRP}+1 = 20,
\qquad
\text{tseg1} = \text{NTSEG1}+1 = 12,
\qquad
\text{tseg2} = \text{NTSEG2}+1 = 4,\\
\text{SJW} = \text{NSJW}+1 = 1.
\end{gathered}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(P\) | functional prescaler | 1 |
| \(\text{tseg1}\) | functional segment 1 | tq |
| \(\text{tseg2}\) | functional segment 2 | tq |
| \(\text{SJW}\) | functional jump width | tq |

The total is

$$
N_{\text{bit}} = 1 + \text{tseg1} + \text{tseg2} = 1 + 12 + 4 = 17\ \text{tq}.
$$

The quantum, bit time, and sample point follow from the kernel clock:

$$
t_q = \frac{P}{f_{\text{ker}}}
= \frac{20}{170\,\text{MHz}} = 117.647\ \text{ns},
\qquad
t_{\text{bit}} = 17\,t_q = 2.000\,\mu s,
$$

$$
s = \frac{1+\text{tseg1}}{N_{\text{bit}}}
= \frac{13}{17} = 0.7647 = 76.5\ \text{percent}.
$$

The programmed jump width supports

$$
d_{\max} = \frac{\text{SJW}}{20\,N_{\text{bit}}}
= \frac{1}{20 \cdot 17}
= 0.002941 = 0.294\ \text{percent} = 2{,}941\ \text{ppm}.
$$

For ±1.5 percent the requirement is

$$
\text{SJW}_{\text{req}}
= \left\lceil 20 \cdot 0.015 \cdot 17 \right\rceil
= \left\lceil 5.1 \right\rceil = 6\ \text{quanta}.
$$

The tuple cannot hold it: \( \text{SJW} \le \text{tseg2} \), and
\( \text{tseg2}=4 \). The shortfall is two quanta, so the RC clock cannot join
this bit even if the 87.5 percent target is abandoned. The same holds at 20
quanta: a 75 percent split has \( \text{tseg2}=5 \), still one quantum short of
six.

The latest sample point that a 17-quantum bit could use with a six-quantum
jump is

$$
\text{tseg2} \ge 6
\quad\Longrightarrow\quad
\text{tseg1} \le 17 - 1 - 6 = 10,
$$

$$
s_{\max} = \frac{1+\text{tseg1}}{17} = \frac{11}{17} = 0.647
= 64.7\ \text{percent}.
$$

That is far below the 75–80 percent arbitration window, so the 17-quantum bit
cannot serve both the window and the RC oscillator. The physical mechanism is
the drift between resynchronisation edges: two nodes at ±1.5 percent separate
by

$$
\Delta t = 2 \cdot 0.015 \cdot 10 \cdot 17\,t_q
= 5.1\,t_q = 5.1 \cdot 117.647\ \text{ns} = 600\ \text{ns},
$$

while the receiver can move its sample point by one quantum, 117.6 ns, per
edge. The error persists, the controller reports bit errors, TEC rises by
eight per error, and after 16 errors the node is error-passive and after 32 it
is bus-off.

#### Exercise 2 — Propagation budget at two bit rates

The round-trip budget is the cable twice, the transceiver loop delay, and one
nanosecond per drop tap:

$$
t_{\text{prop}}
= 2L\,t_{\text{cable}} + t_{\text{trx,loop}} + n_{\text{node}}\,t_{\text{tap}}
= 2 \cdot 42 \cdot 5 + 180 + 12 \cdot 1
= 420 + 180 + 12 = 612\ \text{ns}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L\) | trunk length, 42 | m |
| \(t_{\text{cable}}\) | cable delay, 5 | ns/m |
| \(t_{\text{trx,loop}}\) | cold transceiver loop delay, 180 | ns |
| \(n_{\text{node}}\) | drop taps, 12 | count |
| \(t_{\text{tap}}\) | tap allowance, 1 | ns |

At 250 kbit/s and 170 MHz, a 20-quantum bit has

$$
P = \frac{f_{\text{ker}}}{f_{\text{CAN}}\,N_{\text{bit}}}
= \frac{170\,\text{MHz}}{250\,\text{kbit/s} \cdot 20} = 34,
\qquad
t_q = \frac{34}{170\,\text{MHz}} = 200\ \text{ns}.
$$

The required segment 1 is

$$
\text{tseg1} \ge \left\lceil \frac{t_{\text{prop}}}{t_q} \right\rceil
= \left\lceil \frac{612}{200} \right\rceil = \lceil 3.06 \rceil = 4\ \text{quanta}.
$$

With \( \text{tseg1}=14 \) the pre-sample window is \( 14 \cdot 200 = 2{,}800\ \text{ns} \),
and the margin is

$$
2{,}800 - 612 = 2{,}188\ \text{ns}.
$$

At 1 Mbit/s and 170 MHz, a 17-quantum bit has

$$
P = \frac{170\,\text{MHz}}{1\,\text{Mbit/s} \cdot 17} = 10,
\qquad
t_q = \frac{10}{170\,\text{MHz}} = 58.824\ \text{ns},
$$

and the requirement is

$$
\text{tseg1} \ge \left\lceil \frac{612}{58.824} \right\rceil
= \lceil 10.40 \rceil = 11\ \text{quanta}.
$$

The stated \( \text{tseg1}=10 \) provides \( 10 \cdot 58.824 = 588.24\ \text{ns} \),
so the 1 Mbit/s case fails by

$$
612 - 588.24 = 23.76\ \text{ns}.
$$

Adding the eleventh quantum moves the sample point to
\( 12/17 = 70.6 \) percent, below the 75 percent arbitration floor, so the
17-quantum split is unusable at this rate and length: the window and the
topology cannot both be satisfied. The arithmetic also shows why the warm
measurement is a trap. With the 25 °C loop delay of 120 ns the budget is 552 ns
and \( \text{tseg1}=10 \) passes with 36 ns to spare; the extra 60 ns of cold
delay is what turns a passing design into a failing one.

Two repairs are available. The first is a shorter bit with a larger quantum:
at 1 Mbit/s and 10 quanta per bit, \( P=17 \), \( t_q=100\ \text{ns} \), and
\( \text{tseg1}=7 \) is exactly the 80 percent split, giving
\( 700 - 612 = 88\ \text{ns} \) of margin. The second is to keep 17 quanta and
reduce the rate or the trunk until the requirement falls to 12 quanta or fewer,
which is the only split the arbitration window allows.

#### Exercise 3 — Decode and encode the nominal and data registers

`NBTP=0x0610_0D04` splits into four fields, each read as the functional value:

| Bits | Field | Raw | Functional value |
|:--|:--|--:|:--|
| 31:25 | `NSJW` | 3 | `SJW = 4` |
| 24:16 | `NBRP` | 16 | `P = 17` |
| 15:8 | `NTSEG1` | 13 | `tseg1 = 14` |
| 7:0 | `NTSEG2` | 4 | `tseg2 = 5` |

The total is \( N_{\text{bit}} = 1 + 14 + 5 = 20 \) and the sample point is
\( s = 15/20 = 75 \) percent. The bit rate depends on the clock:

$$
\text{160 MHz:}\quad
t_q = \frac{17}{160\,\text{MHz}} = 106.25\ \text{ns},
\quad
t_{\text{bit}} = 20\,t_q = 2{,}125\ \text{ns},
\quad
f_{\text{CAN}} = 470.6\ \text{kbit/s},
$$

$$
\text{170 MHz:}\quad
t_q = \frac{17}{170\,\text{MHz}} = 100\ \text{ns},
\quad
t_{\text{bit}} = 2.000\,\mu s,
\quad
f_{\text{CAN}} = 500\ \text{kbit/s}.
$$

The register is exact only for the clock it was computed for. A value copied
from a 170 MHz integration produces 470.6 kbit/s on a 160 MHz part, a
5.9 percent rate error that no node can resynchronise.

`DBTP=0x0083_0D43` at 160 MHz decodes as follows. The data register has
narrower fields than `NBTP`:

| Bits | Field | Raw | Functional value |
|:--|:--|--:|:--|
| 23 | `TDC` | 1 | compensation enabled |
| 20:16 | `DBRP` | 3 | `P = 4` |
| 12:8 | `DTSEG1` | 13 | `tseg1 = 14` |
| 7:4 | `DTSEG2` | 4 | `tseg2 = 5` |
| 3:0 | `DSJW` | 3 | `SJW = 4` |

The data quantum is \( t_{q,d} = 4/160\,\text{MHz} = 25\ \text{ns} \), the data
bit is \( 20 \cdot 25 = 500\ \text{ns} \), and the data rate is 2 Mbit/s at a 75
percent sample point. Bit 23 is the `TDC` enable; the other fields are the same
minus-one encoding as `NBTP`.

Encoding the 500 kbit/s nominal timing with \( P=16 \), \( \text{tseg1}=14 \),
\( \text{tseg2}=5 \), and \( \text{SJW}=4 \) subtracts one from every field:

$$
\text{NBRP} = 16-1 = 15,
\quad
\text{NTSEG1} = 14-1 = 13,
\quad
\text{NTSEG2} = 5-1 = 4,
\quad
\text{NSJW} = 4-1 = 3.
$$

Packing the fields at their bit positions gives

$$
\begin{aligned}
\text{NBTP} &= (3 \ll 25) \,|\, (15 \ll 16) \,|\, (13 \ll 8) \,|\, 4 \\
&= 0x0600\_0000 \,|\, 0x000F\_0000 \,|\, 0x0000\_0D00 \,|\, 0x04
= 0x060F\_0D04.
\end{aligned}
$$

Every field stores one less because the hardware adds one back: a zero
prescaler field means a prescaler of one, and a zero segment field means one
quantum. Writing the functional value instead of the field value lengthens the
quantum by one kernel period and moves the sample point one quantum late. The
readback looks plausible, which is why the mistake survives a visual check.

#### Exercise 4 — Transmitter delay compensation at 2 Mbit/s

The kernel period is the minimum time quantum; at 160 MHz

$$
t_{\text{mtq}} = \frac{1}{f_{\text{ker}}} = \frac{1}{160\,\text{MHz}}
= 6.25\ \text{ns},
$$

while the data-phase quantum is \( t_{q,d} = 4/160\,\text{MHz} = 25\ \text{ns} \)
and the data bit is \( 20 \cdot 25 = 500\ \text{ns} \). The measured loop delay
in minimum quanta is

$$
\frac{t_{\text{loop}}}{t_{\text{mtq}}}
= \frac{160}{6.25} = 25.6\ \text{mtq}.
$$

To place the secondary sample point at 75 percent of the data bit,

$$
\text{TDCO} = \left\lfloor
\frac{s_d\,N_d\,t_{q,d} - t_{\text{loop}}}{t_{\text{mtq}}}
\right\rfloor
= \left\lfloor \frac{0.75 \cdot 500 - 160}{6.25} \right\rfloor
= \left\lfloor \frac{375-160}{6.25} \right\rfloor
= \lfloor 34.4 \rfloor = 34.
$$

| Symbol | Meaning | Value |
|:--|:--|--:|
| \(s_d\) | desired SSP fraction | 0.75 |
| \(N_d\) | data quanta per bit | 20 tq |
| \(t_{q,d}\) | data quantum | 25 ns |
| \(t_{\text{loop}}\) | measured loop delay | 160 ns |
| \(t_{\text{mtq}}\) | kernel period | 6.25 ns |
| \(\text{TDCO}\) | programmed offset | 34 mtq |

The resulting secondary sample point is

$$
t_{\text{SSP}} = t_{\text{loop}} + \text{TDCO}\,t_{\text{mtq}}
= 160 + 34 \cdot 6.25 = 372.5\ \text{ns} = 74.5\ \text{percent of the bit}.
$$

Both bounds hold. The field maximum is \( 34 \le 127 \), and the six-bit-time
bound is

$$
t_{\text{SSP}} = 372.5\ \text{ns} < 6\,t_{\text{bit},d} = 3{,}000\ \text{ns},
\qquad
25.6 + 34 = 59.6\ \text{mtq} \ll 127.
$$

If the loop delay rises to 400 ns, the subtraction is negative:

$$
\frac{0.75 \cdot 500 - 400}{6.25} = -4,
$$

and the offset cannot be negative, so it clamps to zero and the SSP collapses
to the loop delay itself, 400 ns, or 80 percent of the data bit. The controller
can only delay its comparison, never advance it. The driver should first
shorten the loop (lower-delay transceiver, shorter stubs) and, if that is not
enough, reduce the data rate so the loop delay becomes a smaller fraction of
the data bit. The six-bit-time ceiling is not what fails here; the sign of the
offset is.

#### Exercise 5 — Readback off-by-one and error precedence

`0x080F_0D04` decodes to \( \text{NSJW}=4 \), \( \text{NBRP}=15 \),
\( \text{NTSEG1}=13 \), and \( \text{NTSEG2}=4 \), that is, a 5-quantum jump, a
prescaler of 16, 14 quanta before the sample, and five after. The correct
register `0x060F_0D04` has the same prescaler and segments but \( \text{NSJW}=3 \),
a 4-quantum jump. The single differing bit is bit 25, the top bit of `NSJW`.

The error is that `NSJW` was written with the functional jump width, 4, instead
of the field value, \( \text{SJW}-1=3 \). The write programs a jump one quantum
wider than the calculator's solution. The arithmetic still produces the
requested bit rate because the prescaler and segments are correct, so the
readback check passes unless the reader decodes the field; the corrected
expectation is

```cpp
CHECK(timing.nbtp() == 0x060F0D04u);
```

At 150 m the round-trip budget is

$$
t_{\text{prop}} = 2 \cdot 150 \cdot 5 + 120 + 11 \cdot 1
= 1{,}500 + 131 = 1{,}631\ \text{ns},
$$

and with a 100 ns quantum the topology needs

$$
\text{tseg1} \ge \left\lceil \frac{1{,}631}{100} \right\rceil
= \lceil 16.31 \rceil = 17\ \text{quanta}.
$$

At 160 MHz and 500 kbit/s the exact-rate quantum counts are 8, 10, 16, and 20,
and the split that survives the 75–80 percent window at 20 quanta has at most
\( \text{tseg1}=15 \). Every window split fails the topology gate. The
calculator returns `propagation_unreachable` because the earlier gates recorded
passes: an exact prescaler exists, in-window splits exist, and the 30 ppm
crystal passes the SJW gate with the production floor. The failure is
attributed to the gate that actually rejected the candidates. `no_solution` is
the terminal fall-through for the case where candidates passed every stage yet
none survived; with this gate order that cannot occur, and it is kept only as a
defensive value.

The rejection of the ±1.5 percent RC does not depend on the production floor.
Re-running the 160 MHz, 500 kbit/s case with \( \text{SJW}_{\min}=1 \) and
15,000 ppm gives

$$
\text{SJW}_{\text{req}}
= \left\lceil 20 \cdot 0.015 \cdot 20 \right\rceil = 6\ \text{quanta},
$$

while the 20-quantum bit offers \( \text{tseg2}=5 \) at 75 percent and
\( \text{tseg2}=4 \) at 80 percent. No candidate reaches the tolerance gate, so
the result is still `oscillator_tolerance_unreachable`. A check that fails the
test if the RC is accepted is

```cpp
constexpr TimingConstraints kRcNoFloor{
    160'000'000u, 500'000u, 750u, 800u, 750u, 15'000u,
    static_cast<u16>(1u), static_cast<u16>(25u)};
constexpr auto rc = BitTimingCalculator::solve(kRcNoFloor, kLine4Bus);
CHECK(!rc.has_value());
if (!rc.has_value()) {
  CHECK(rc.error() == BitTimingError::oscillator_tolerance_unreachable);
}
```

If the calculator ever returned a timing for this request, the first `CHECK`
would fail the test. Lowering the floor only hides the size of the shortfall;
it does not create room in phase segment 2.

### Chapter 12 — CAN FD, M_CAN Controller

#### Exercise 1 — Two phases, one clock

The functional fields are `NTSEG1 = 14`, `NTSEG2 = 5`, `DTSEG1 = 14`,
`DTSEG2 = 5`, `SJW = 4`, and both phases use 20 quanta per bit.

For the nominal phase the quantum is

$$
t_q = \frac{1}{500{,}000 \times 20} = 100\ \text{ns},
\qquad
P = t_q f_{\text{ker}} = 100\ \text{ns} \times 160\ \text{MHz} = 16.
$$

The sample point is

$$
\frac{1 + \text{tseg1}}{N} = \frac{15}{20} = 75\ \text{percent},
$$

so the register fields are `NBRP = 15`, `NTSEG1 = 13`, `NTSEG2 = 4`, and
`NSJW = 3`. The encoded value is

$$
\text{NBTP} = 3 \times 2^{25} + 15 \times 2^{16} + 13 \times 2^8 + 4
= \mathtt{0x060F0D04}.
$$

For the data phase the quantum is

$$
t_q = \frac{1}{2{,}000{,}000 \times 20} = 25\ \text{ns},
\qquad
P = 25\ \text{ns} \times 160\ \text{MHz} = 4.
$$

The register fields are `DBRP = 3`, `DTSEG1 = 13`, `DTSEG2 = 4`, and
`DSJW = 3`. With `TDC = 1` the encoded value is

$$
\text{DBTP} = 2^{23} + 3 \times 2^{16} + 13 \times 2^8 + 4 \times 2^4 + 3
= \mathtt{0x00830D43}.
$$

For a 12-byte frame the CRC is 17 bits, so the complete CRC field is
\(4 + 17 + 1 + 6 = 28\) bits. With BRS the frame has 17 arbitration bits,
\(5 + 96 + 28 = 129\) data bits, and 9 footer bits:

$$
T = \frac{17}{500{,}000} + \frac{129}{2{,}000{,}000} + \frac{9}{500{,}000}
= 34 + 64.5 + 18 = 116.5\ \mu\text{s}.
$$

Without BRS the same frame has \(31 + 96 + 28 = 155\) nominal bits, so
\(T = 155/500{,}000 = 310\ \mu\text{s}\).

For a 32-byte frame the CRC is 21 bits and the CRC field is
\(4 + 21 + 1 + 7 = 33\) bits. With BRS the data phase is
\(5 + 256 + 33 = 294\) bits:

$$
T = \frac{17}{500{,}000} + \frac{294}{2{,}000{,}000} + \frac{9}{500{,}000}
= 34 + 147 + 18 = 199\ \mu\text{s}.
$$

Without BRS the frame has \(31 + 256 + 33 = 320\) nominal bits, so
\(T = 320/500{,}000 = 640\ \mu\text{s}\). The 12-byte frame selects the
17-bit CRC sequence; the 32-byte frame selects the 21-bit sequence.

#### Exercise 2 — Decode the register set

`CCCR = 0x0000_0301` decodes to `INIT = 1`, `CCE = 0`, `FDOE = 1`, and
`BRSE = 1`. Because `INIT = 1` and `CCE = 0`, writes to `CCCR` itself are
accepted, but writes to `NBTP`, `DBTP`, and `TDCR` are ignored. The FD enable
reads as one because the `CCCR` write took effect; the subsequent timing write
is ignored because the configuration-change enable is zero. To change the
timing, set `CCE = 1`, write the timing registers, then clear `CCE`.

`DBTP = 0x0083_0D43` decodes to `TDC = 1`, `DBRP = 3`,
`DTSEG1 = 13`, `DTSEG2 = 4`, and `DSJW = 3`. The functional data tuple is
therefore a prescaler of 4, 14 quanta before the sample, 5 quanta after it,
and a 4-quantum jump. Since

$$
N = 1 + 14 + 5 = 20,
\qquad
t_q = \frac{4}{160\ \text{MHz}} = 25\ \text{ns},
$$

the bit time is \(20 \times 25 = 500\) ns and the data rate is 2 Mbit/s.

`TDCR = 0x050A` decodes to `TDCO = 5` and `TDCF = 10`. `TDCO` is the delay
compensation offset in mtq; `TDCF` is the 10-mtq filter window. The encoder is
`TDCO << 8 | TDCF`, which gives `0x050A`.

`RXGFC = 0x081C_022C` decodes to `RRFE = 0`, `RRFS = 0`, `ANFE = 3`,
`ANFS = 2`, `F0OM = 1`, `LSS = 28`, and `LSE = 8`. The controller therefore
accepts remote standard and remote extended frames, routes non-matching
standard frames to FIFO 1, rejects non-matching extended frames, and enables
overwrite mode for FIFO 0. The filter lists hold 28 standard elements and
8 extended elements.

#### Exercise 3 — Partition arithmetic

The element sizes are 4 bytes for a standard filter, 8 bytes for an extended
filter, 72 bytes for an Rx or Tx element, and 8 bytes for a Tx event. With
20 standard filters, 4 extended filters, four Rx FIFO 0 elements, two Rx
FIFO 1 elements, two Tx events, and two Tx buffers, the offsets are

$$
\begin{aligned}
o_0 &= 0, \\
o_1 &= 0 + 20 \times 4 = 80, \\
o_2 &= 80 + 4 \times 8 = 112, \\
o_3 &= 112 + 4 \times 72 = 400, \\
o_4 &= 400 + 2 \times 72 = 544, \\
o_5 &= 544 + 2 \times 8 = 560, \\
o_6 &= 560 + 2 \times 72 = 704.
\end{aligned}
$$

The word addresses are the offsets divided by four: `0x00`, `0x14`, `0x1C`,
`0x64`, `0x88`, `0x8C`, and the end is `0xB0`. All starts are word aligned,
the sections do not overlap, and the last section ends at 704 bytes, below
the 848-byte limit.

The smallest change that makes the layout overlap is to move the Rx FIFO 1
start down by four bytes, from 400 to 396; it then overlaps the last four
bytes of Rx FIFO 0. The smallest change that exceeds 848 bytes is to raise
the Tx buffer count from two to five: \(704 + 3 \times 72 = 920\) bytes.
Four buffers still fit exactly (\(704 + 2 \times 72 = 848\)), so the largest
Tx buffer count that fits the remaining space is four.

#### Exercise 4 — Error precedence

The data tuple was built by copying the nominal prescaler into the data
phase while the data clock is 80 MHz. Its `valid()` check fails because the
copied prescaler does not close on that clock, so the first error is
`invalid_data_timing`. Removing that fault exposes `clock_mismatch`: the data
tuple names 80 MHz and the nominal tuple names 160 MHz. Making the clocks
agree exposes `data_rate_below_nominal` if the resulting data rate is below
500 kbit/s. Raising the data rate to the nominal rate exposes
`brs_data_rate_not_faster`, because BRS requires the data phase to be
strictly faster than the nominal phase. The complete order is therefore

```
invalid_data_timing
clock_mismatch
data_rate_below_nominal
brs_data_rate_not_faster
```

The function returns `Expected<void, FdcanConfigError>` instead of a bool
because the caller needs to distinguish which constraint failed. A bool
would collapse four different repairs into one rejection and invite the
caller to proceed on a default. The precedence is pinned by

```cpp
CHECK(!bad.validate().has_value());
CHECK(bad.validate().error() == FdcanConfigError::invalid_data_timing);
CHECK(clock_bad.validate().error() == FdcanConfigError::clock_mismatch);
```

The first assertion proves rejection, the second proves the first failing
constraint, and the third proves the next constraint in the fixed order.

#### Exercise 5 — Repair the data-phase timing

The arbitration bit is 2 µs, which is 500 kbit/s. The bit after BRS is also
2 µs, so the data phase is still running at the nominal rate: the data
prescaler was copied from the nominal phase instead of being derived from
the 2 Mbit/s target. The receiver expects 500 ns data bits, so it samples
the slow waveform at the wrong points and reports `DLEC = 6`.

The correct data prescaler is

$$
\text{DBRP} = \frac{160\ \text{MHz}}{2\ \text{Mbit/s} \times 20} - 1 = 3,
$$

so `DBTP` must carry `DBRP = 3`, `DTSEG1 = 13`, `DTSEG2 = 4`, `DSJW = 3`,
and `TDC = 1`. At 2 Mbit/s the quantum is 25 ns. A 150 ns loop delay is

$$
\frac{150}{25} = 6\ \text{mtq}.
$$

The secondary sample point is placed at half a bit, 250 ns, so

$$
\text{TDCO} = \left\lfloor \frac{250 - 150}{25} \right\rfloor = 4.
$$

Keeping the 10-mtq filter window gives `TDCF = 10`, hence
`TDCR = 0x040A`. The two repaired register values are `DBTP = 0x0083_0D43`
and `TDCR = 0x040A`.

The regression assertions are

```cpp
CHECK(config.dbtp() == 0x00830D43u);
CHECK(config.tdcr() == 0x040Au);
```

If either repair is reverted, one of these checks fails before a frame is
queued. `PSR.TDCV` is the field that proves the compensation is active: a
nonzero `TDCV` means the transmitter has measured the loop delay and is
using the programmed offset, whereas the reset value zero means the
secondary sample point sits at the raw loop delay.

### Chapter 13 — Fault Confinement, Gatekeeper

The five exercises are worked in the order they appear in the chapter. Each
solution states the computation, the result, and the engineering consequence.
The notation follows the chapter: \(t_{\text{bit}}\) is the nominal bit time,
\(t_{\text{rec}}\) the recovery sequence, \(t_k\) the back-off delay, and
\(t_{\text{quiet}}\) the fresh quiet window.

#### Exercise 1 — Counter trajectory and the 1/9 threshold

With a failure probability \(e\) per transmit attempt, a failure adds 8 and a
success subtracts 1. The expected change is

$$
\Delta \mathrm{TEC} = 8e - (1 - e) = 9e - 1.
$$

At \(e = 0.125\),

$$
\Delta \mathrm{TEC} = 9 \cdot 0.125 - 1 = 1.125 - 1 = +0.125
$$

counts per attempt. The counter drifts upward. The equilibrium is

$$
9e - 1 = 0 \quad\Longrightarrow\quad e = \frac{1}{9} = 0.1111,
$$

so 11.11 percent is the boundary between a counter that decays and a counter
that climbs. At \(e = 0.10\),

$$
\Delta \mathrm{TEC} = 0.9 - 1 = -0.1
$$

counts per attempt. The counter drifts toward zero, so the node is not confined;
it is merely losing one frame in ten. Fault confinement protects the bus, not
the application's message stream, and a 10 percent loss rate is still a
functional defect even though it never reaches bus-off.

With a persistent fault, every attempt fails, and after \(n\) attempts

$$
\mathrm{TEC}_n = \min(8n, 256).
$$

The passive threshold is crossed when \(8n > 127\), so \(n = 16\). The bus-off
threshold is crossed when \(8n > 255\), so \(n = 32\). At a 2 ms frame period
the time is \(32 \cdot 2 = 64\) ms, and the counter reaches 128 after 32 ms.
The 8:1 gain is what makes this fast: a 1:1 counter would need 256 failures for
bus-off, and a 1:1 decrement would let a single success undo a failure.

The probabilistic case is different from the persistent case. At \(e = 0.125\),
the probability of 32 consecutive failures is

$$
0.125^{32} = 2^{-96} \approx 1.26 \times 10^{-29},
$$

so a run of 32 failures is not the mechanism. The mechanism is the positive
drift. A rough first-passage estimate is \(256 / 0.125 = 2048\) attempts, or
4.1 s at 2 ms per attempt; the variance is large because the steps are +8 and
-1, but the order of magnitude shows why a 12.5 percent error rate is a
confinement problem on a seconds scale, not a 64 ms scale. The exact time
depends on the error correlation; a bursty fault reaches bus-off much faster
than an independent one.

The receive counter follows the same 8:1 rule but saturates at 128, so it can
make the node error-passive and cannot make it bus-off. The first-success rule
takes a receiver from 128 to 127 in one step, then subtracts 1 per success.
Starting at 128, the number of successful receptions to reach zero is

$$
1 + 127 = 128
$$

successes: the first sets 127, and the remaining 127 decrement one at a time.
At one reception per 2 ms that is 256 ms, but the count is in receptions, not
time, because a busy receiver may see several frames per period.

| Quantity | Value | Unit |
|:--|--:|:--|
| \(\Delta \mathrm{TEC}\) at \(e = 0.125\) | +0.125 | count per attempt |
| \(\Delta \mathrm{TEC}\) at \(e = 0.10\) | -0.1 | count per attempt |
| equilibrium error rate | 0.1111 | 1 |
| failures to error-passive | 16 | attempt |
| failures to bus-off | 32 | attempt |
| time to bus-off, 2 ms period | 64 | ms |
| consecutive-failure probability at \(e = 0.125\) | \(1.26 \times 10^{-29}\) | 1 |
| successes from `REC` 128 to 0 | 128 | reception |

#### Exercise 2 — Decoding `ECR` and `PSR`

`ECR = 0x0000_817F` has bit 15 set, so `RP = 1`. Bits 14:8 are
`0x7F = 127`, and bits 7:0 are `0x7F = 127`. Bits 23:16 are zero, so
`CEL = 0`. The receive counter has reached 128, which is why `RP` is set; the
7-bit `REC` field saturates at 127 and cannot show the 128. The transmit
counter is 127, which is exactly at the passive boundary and not above it. The
node is therefore error-passive because of the receiver, not the transmitter:

$$
\mathrm{REC} = 128 > 127, \qquad \mathrm{TEC} = 127 \not> 127.
$$

`PSR = 0x0000_0071` is `0b0111_0001`. The fields are:

| Field | Bits | Value | Meaning |
|:--|:--|--:|:--|
| `LEC[2:0]` | 2:0 | 1 | stuff error, the last bus event |
| `ACT[1:0]` | 4:3 | 2 | receiver |
| `EP` | 5 | 1 | error-passive |
| `EW` | 6 | 1 | error warning, at least one counter ≥ 96 |
| `BO` | 7 | 0 | not bus-off |
| `DLEC[2:0]` | 10:8 | 0 | no data-phase error since the last read |
| `TDCV[6:0]` | 22:16 | 0 | no secondary sample point measured |

The two registers agree: `EP = 1` and `BO = 0`. The `EW` bit is set because
`REC = 128` is above the warning level of 96, which is a separate threshold from
the passive level and is often the first indication in a log. The last error is
a stuff error, not a bit error; that is a clue about the physical layer, but it
is not the counter state.

After one successful reception, the first-success rule sets `REC` from 128 to
127 in one step. `TEC` stays at 127. Both counters are now at 127, so the node
returns to error-active:

$$
\mathrm{ECR} = 0x0000\_7F7F, \qquad RP = 0.
$$

The change is dramatic and fragile: one good frame moves the node from passive
to active, and one subsequent transmit error moves it back:

$$
\mathrm{TEC} = 127 + 8 = 135,
\qquad
\mathrm{ECR} = 0x0000\_7F87,
\qquad
\text{error-passive again}.
$$

A driver that reads only the `REC` field sees 127 in both the first and the
second register and concludes "active" in the first case. The correct decode is
the pair `(RP, REC)`: `RP = 1` means the internal counter has reached 128, and
the field is a saturated view, not the whole value. This is why the chapter's
test checks `RP`-equivalent state through `rec()` and `state()`, not through a
single 7-bit comparison.

The reset value `0x0000_0707` is often misread as "error code 7". It is
`LEC = 7` and `DLEC = 7`, and code 7 in both fields means "no event since the
last read". The `LEC` field is set-on-read: a read of `PSR` reinitializes it to
7, so 7 is the absence of a recorded event, not an error type. A diagnostic
that logs the reset value as a fault will report an error on every healthy
boot. The correct interpretation is the pair `(BO, EP, EW, LEC)` together with
`ECR`; a single field is never the state.

#### Exercise 3 — Ladder and rejoin latency at 250 kbit/s

At 250 kbit/s, \(t_{\text{bit}} = 4\,\mu\text{s}\). The ladder is

$$
t_k = \min(1408 \cdot 2^k,\ 45056)\, t_{\text{bit}}.
$$

| \(k\) | Bits | Milliseconds at 250 kbit/s | Note |
|--:|--:|--:|:--|
| 0 | 1408 | 5.632 | one recovery window |
| 1 | 2816 | 11.264 | first repeat |
| 2 | 5632 | 22.528 | |
| 3 | 11264 | 45.056 | |
| 4 | 22528 | 90.112 | |
| 5 | 45056 | 180.224 | ceiling |
| 6 | 45056 | 180.224 | clamped; unclamped would be 360.448 |

The concurrent model gives

$$
t_{\text{rejoin}}(5)
= \max(1408,\ 45056) + 11
= 45067\, t_{\text{bit}}
= 180.268\ \text{ms}.
$$

The serialized model, which holds `INIT` for the back-off and then runs the
recovery, gives

$$
t_{\text{rejoin}}(5)
= 1408 + 45056 + 11
= 46475\, t_{\text{bit}}
= 185.9\ \text{ms}.
$$

Both fit a 250 ms axis watchdog at 250 kbit/s. At 125 kbit/s,
\(t_{\text{bit}} = 8\,\mu\text{s}\), so the same 45067 bits become 360.536 ms,
and the serialized form becomes 371.8 ms. The watchdog now trips before the
node can rejoin, which means the axis is declared missing even though the
protocol is still recovering. Two changes restore the margin:

1. Cap the exponent at four. The ceiling becomes 22528 bits, the concurrent
   rejoin is 22539 bits = 180.312 ms at 125 kbit/s, and the serialized rejoin
   is 23947 bits = 191.576 ms.
2. Raise the watchdog to 500 ms, or raise the bit rate to 250 kbit/s, where the
   concurrent worst case is 180.268 ms.

The first change costs a shorter rest for a repeatedly failing node; the second
costs a slower detection of a dead axis. The choice belongs in the timing
budget, not in a constant chosen at the bench.

A minimum delay shorter than the recovery window is ineffective in the
concurrent model. If \(t_{\min} < 1408\) bits, the deadline expires before the
recovery sequence completes, so

$$
\max(t_{\text{rec}},\ t_k) = t_{\text{rec}},
$$

and the back-off adds nothing to the rejoin time. In the serialized model a
short delay still delays the start of recovery, but the total is dominated by
\(t_{\text{rec}}\), and the node gets no meaningful rest. The design rule is
\(t_{\min} = t_{\text{rec}}\): the first delay is exactly one recovery window,
and every later delay is a multiple of it.

#### Exercise 4 — Serializing the back-off and recovery

The current `CanGatekeeper` computes the deadline at bus-off entry:

$$
t_{\text{retry}} = t_{\text{bus-off}} + t_k,
$$

and `advance_bits()` feeds the recovery counter at the same time. The two
intervals are concurrent, so the deadline is a lower bound: if recovery takes
longer than \(t_k\), the recovery dominates; if \(t_k\) is longer, the deadline
dominates.

The serialized policy holds `INIT` for \(t_k\), then starts the recovery, then
proves the quiet window. The rejoin time becomes

$$
t_{\text{rejoin}} = t_k + t_{\text{rec}} + t_{\text{quiet}}.
$$

The gatekeeper needs three pieces of state: the bus-off instant
`bus_off_at_bits_`, the deadline `recovery_start_at_bits_ = bus_off_at_bits_ +
t_k`, and a flag `recovery_started_`. A new operation, `begin_recovery()`, is
legal only when `now_bits() >= recovery_start_at_bits_`; it sets
`recovery_started_` and the recovery deadline `now_bits() + kRecoveryBits`.
`advance_bits()` forwards recessive bits to the manager only when
`recovery_started_` is true, so a dominant bit before `INIT` is cleared does not
count toward the 128 sequences. `try_rejoin()` then checks recovery complete,
deadline, quiet window, and permit, in that order.

The three test assertions that distinguish the policies are:

1. After the second bus-off (delay 2816 bits), advance 2816 bits and assert
   that `try_rejoin()` returns `GateError::recovery_incomplete`. The concurrent
   policy would return success here, because the recovery has been counting
   since entry.
2. Advance `kRecoveryBits - 1` more bits and assert `recovery_incomplete`; one
   more bit completes the 128th sequence, and the quiet window is proven by the
   same recessive run, so `try_rejoin()` succeeds at 4224 bits.
3. Inject a dominant bit at 4224 bits, advance 9 bits, and assert
   `GateError::quiet_window_unproven`; advance 2 more and assert success.

The existing `check_backoff_gate_blocks_early_rejoin()` pins the concurrent
policy. At the second bus-off it advances 1408 bits, asserts that recovery is
complete, and expects `GateError::backoff_active`; under the serialized policy
the recovery has not started at 1408 bits, so the same call would return
`GateError::recovery_incomplete`, and the test's error assertion would fail.
The patch is therefore a policy change with a test change, not a refactor that
keeps the old assertions.

The trade-off is latency versus confidence. The concurrent form is the
protocol minimum and keeps the axis visible sooner. The serialized form gives a
faulty node a longer rest and makes the state machine easier to audit, at the
cost of a rejoin that is 1408 bits later. On a 500 kbit/s line the difference at
the ceiling is 2.816 ms, which is small against a 250 ms watchdog; on a 125
kbit/s line it is 11.264 ms, which is still inside a 500 ms budget but worth
stating in the network timing table.

#### Exercise 5 — Debugging the rejoin test

The first failure is a policy error in the test, not the gatekeeper. The first
bus-off has delay \(t_0 = 1408\) bits and recovery \(t_{\text{rec}} = 1408\)
bits, so at 1408 bits both conditions are satisfied and the rejoin succeeds.
The second bus-off has delay \(t_1 = 2816\) bits. At 1408 bits the recovery is
complete but the deadline is not, so `try_rejoin()` returns

$$
\mathtt{GateError::backoff\_active}.
$$

The corrected sequence advances 2816 bits in total, either as one call or as
two calls of 1408. The assertion should check the error value before checking
success; a test that ignores the error and only checks `has_value()` gives a
less useful failure message.

The second bug is a recovery-count error. After 1407 recessive bits the manager
has completed \(1407 / 11 = 127\) sequences with a 10-bit partial run. A
dominant bit at bit 1407 resets the run to zero but preserves the 127 completed
sequences. Advancing one more bit to 1408 leaves 127 sequences and a 1-bit run,
so the result is

$$
\mathtt{GateError::recovery\_incomplete},
$$

not success. Eleven recessive bits after the dominant complete the 128th
sequence; at 1419 bits the recovery is complete, the quiet window is 11 bits,
and the first bus-off deadline of 1408 has passed, so the rejoin succeeds. The
corrected test must either expect `recovery_incomplete` at 1408 and success at
1419, or inject the dominant after a complete recovery if the intent is to test
the quiet window rather than the sequence count. The two cases are different
and should be separate checks.

The quiet-window check is the mutation detector. After a complete recovery and
an elapsed deadline, inject a dominant bit and advance 9 bits:

$$
\mathtt{quiet\_proven} = (9 \ge 11) = \text{false},
\qquad
\mathtt{try\_rejoin()} \rightarrow
\mathtt{GateError::quiet\_window\_unproven}.
$$

Advance 2 more bits and the window is 11, so the call succeeds. If the
`quiet_run_ < kQuietWindowBits` comparison is deleted from `try_rejoin()`, the
9-bit call succeeds, and the assertion

$$
\mathtt{CHECK(!refused.has\_value())}
$$

fails. That is the required property: the test must fail when the gate is
removed, not merely exercise a different path.

| Scenario | Bits since dominant | Expected result |
|:--|--:|:--|
| second bus-off, 1408 bits after entry | recovery complete, deadline not | `backoff_active` |
| second bus-off, 2816 bits after entry | both complete | success |
| dominant at 1407, then 1 bit | 127 sequences, 1-bit run | `recovery_incomplete` |
| dominant at 1407, then 11 bits | 128 sequences, 11-bit run | success at 1419 |
| dominant after recovery, 9 bits | window 9 | `quiet_window_unproven` |
| dominant after recovery, 11 bits | window 11 | success |

The general rule is that `advance_bits()` feeds two state machines with
different memories. The recovery counter remembers completed 11-bit sequences
across a dominant bit; the quiet run remembers only the current recessive run.
A test that treats the two as one counter will pass on the first bus-off and
fail on the second, which is exactly the pattern the chapter's opening story
produces in the field.

### Chapter 14 — DBC, Serialization, Codegen

The five exercises are worked in the order they appear in the chapter. Each
solution states the computation, the result, and the engineering consequence.
The symbol table below is shared by all five.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(y\) | physical value (torque, speed) | N·m, km/h |
| \(r\) | raw count carried in the field | count |
| \(s\) | declared start bit | bit position |
| \(L\) | field length | bit |
| \(b_0, b_1\) | payload byte 0 and byte 1 | byte |
| \(f\) | DBC factor | unit per count |

#### Exercise 1 — Torque counts and the transposition

The torque signal is Motorola 7|16, \(f = 0.1\) N·m/count, offset
\(-1000\) N·m. The raw count of a physical value is

$$
r = \frac{y - \text{offset}}{f} = \frac{y + 1000}{0.1} = (y + 1000) \cdot 10 .
$$

For the three values:

$$
r(-500) = 500 \cdot 10 = 5000 = \mathtt{0x1388},
$$

$$
r(+100) = 1100 \cdot 10 = 11000 = \mathtt{0x2AF8},
$$

$$
r(4500) = 5500 \cdot 10 = 55000 = \mathtt{0xD6D8}.
$$

Under the Motorola walk the most significant byte comes first, so
\(b_0 = \lfloor r/256 \rfloor\) and \(b_1 = r \operatorname{mod} 256\):

| \(y\) | \(r\) | \(b_0\) | \(b_1\) | Intel \(b_0, b_1\) |
|:--|--:|:--|:--|:--|
| −500 | 5000 | 0x13 | 0x88 | 0x88, 0x13 |
| +100 | 11000 | 0x2A | 0xF8 | 0xF8, 0x2A |
| 4500 | 55000 | 0xD6 | 0xD8 | 0xD8, 0xD6 |

The Intel column is the same count with the bytes exchanged: the little-endian
walk puts the LSB in byte 0.

For the frame \(\{0x10, 0x27\}\) the two decodes are

$$
r_{\text{Intel}} = 0x10 + 0x27 \cdot 256 = 16 + 9984 = 10000,
\qquad y = 10000 \cdot 0.1 - 1000 = 0\ \text{N·m},
$$

$$
r_{\text{Motorola}} = 0x10 \cdot 256 + 0x27 = 4135,
\qquad y = 4135 \cdot 0.1 - 1000 = -586.5\ \text{N·m}.
$$

So the Intel walk decodes the frame to 0 N·m and the Motorola walk to
−586.5 N·m. The consequence is the opening lesson in one line: the same two
bytes are two different measurements, and nothing in the payload says which
one is intended — only the descriptor does. On the wire grid both values are
exact decimals; a host test compares them with a tolerance because
\(0.1\) is not a binary fraction.

#### Exercise 2 — Occupancy masks and the first collision

All three signals live in the first 16 positions, so word 0 carries every
mask and words 1–7 are zero. Motorola 7|8 walks \(7,6,\ldots,0\), which is the
whole of byte 0:

$$
\operatorname{mask}(A) = \mathtt{0x00FF}.
$$

Intel 0|4 occupies positions 0–3, and Intel 4|8 occupies positions 4–11:

$$
\operatorname{mask}(B) = \mathtt{0x000F},
\qquad
\operatorname{mask}(C) = \mathtt{0x0FF0}.
$$

\(C\) cannot be handled by a single-byte rule because \(s + L = 4 + 8 = 12 > 8\):
its low nibble sits in byte 0 bits 4–7 and its high nibble in byte 1 bits 0–3.
\(B\) fits because \(0 + 4 = 4 \le 8\).

The intersections are

$$
A \cap B = \mathtt{0x000F} \neq 0,
\qquad
A \cap C = \mathtt{0x00F0} \neq 0,
\qquad
B \cap C = \mathtt{0x0000}.
$$

With declaration order \(A, B, C\), the second signal \(B\) collides with
\(A\) at positions 0–3; the first colliding position is 0, and
`DbcDatabase::parse` returns `DbcError::overlap`. If the order were
\(A, C, B\), \(C\) would collide with \(A\) at positions 4–7 and the first
colliding position would be 4. The parse is atomic: the error propagates and
no partial database escapes, so a file with one bad signal cannot half-load.

#### Exercise 3 — A window the field cannot reach

For a field of width \(L\) the representable raw span is

$$
r_{\min} = \begin{cases} -2^{L-1} & \text{signed} \\ 0 & \text{unsigned} \end{cases},
\qquad
r_{\max} = \begin{cases} 2^{L-1} - 1 & \text{signed} \\ 2^{L} - 1 & \text{unsigned} \end{cases}.
$$

Because the factor is positive, \(y = f r + \text{offset}\) is monotone
increasing in \(r\), so the reachable physical interval is

$$
\left[\,\text{offset} + f r_{\min},\ \text{offset} + f r_{\max}\,\right].
$$

The predicate is therefore

$$
\text{window within field}
\iff
\min \ge \text{offset} + f r_{\min}
\ \wedge\
\max \le \text{offset} + f r_{\max}.
$$

It belongs in `DbcSignal::scale_ok()` (or a sibling checked by
`SignalCodec::validate`), so both the codec and the parser reject the same
wrong descriptor. For a signed 8-bit field with \(f = 1\), offset 0, the
reachable interval is \([-128, 127]\): the window \([-128\,|\,127]\) passes,
and \([-200\,|\,200]\) fails on both endpoints, so parse must return
`DbcError::bad_scale`.

The existing `bad_scale` pins are the `bad_factor` vector in
`check_error_paths()` and its text twin `negative_factor` in
`check_database_error_paths()`: both pin \(f > 0\). The new rule needs a third
vector, a window outside the field, and it changes the meaning of the check
from "the scale is well-formed" to "the scale and the field agree". The
engineering consequence: a window that the field cannot reach guarantees
silent saturation at both rails for every value near the boundary, so the
file is self-contradictory and must fail at load, where the supplier can fix
it, not at encode, where the firmware can only clamp.

#### Exercise 4 — Two walks, two values

With \(f = -0.1\) and offset 799, the bytes \(\{0x12, 0x34\}\) decode as

$$
r_{\text{Intel}} = 0x12 + 0x34 \cdot 256 = 13330,
\qquad
y_{\text{Intel}} = 13330 \cdot (-0.1) + 799 = -534.0,
$$

$$
r_{\text{Motorola}} = 0x12 \cdot 256 + 0x34 = 4660,
\qquad
y_{\text{Motorola}} = 4660 \cdot (-0.1) + 799 = 333.0.
$$

The difference is \(333.0 - (-534.0) = 867.0\). In general, for a two-byte
frame,

$$
r_{\text{Intel}} - r_{\text{Motorola}}
= (b_0 + 256 b_1) - (256 b_0 + b_1)
= 255 (b_1 - b_0),
$$

so

$$
\Delta y = f \cdot 255 (b_1 - b_0)
= (-0.1) \cdot 255 \cdot (0x34 - 0x12)
= (-0.1) \cdot 255 \cdot 34
= -867.0.
$$

The sign of \(\Delta y\) carries the sign of \(f\) as well as the byte order:
had the factor been \(+0.1\), the same frame would differ by \(+867.0\). A
bench test that checks one value cannot separate the two errors — a wrong
factor sign and a wrong walk can conspire to agree on that one value while
disagreeing on every other, because the two mistakes multiply rather than
add. Pin the bytes and the factor independently, as `test_ch14.cpp` does with
`check_convention_is_not_interchangeable()` and the `signed16` vector.

#### Exercise 5 — The inverse proof and the conversion rule

Let \(x \in [0, 2^L)\) with bits \(x_j = (x \gg j) \& 1\), \(j = 0,\ldots,L-1\).
Define the position map \(\varphi\) by

$$
\varphi(j) =
\begin{cases}
s + j & \text{Intel} \\
s & j = L - 1 \\
\text{next}(\varphi(j+1)) & j < L - 1 \end{cases}
\quad\text{with}\quad
\text{next}(p) =
\begin{cases}
p + 15 & p \equiv 0 \pmod 8 \\
p - 1 & \text{otherwise.}
\end{cases}
$$

`pack_raw` writes \(x_j\) at \(\varphi(j)\); `unpack_raw` reads position
\(\varphi(j)\) into bit \(j\). Both loops visit the field bits in the same
order — \(j = 0, 1, \ldots, L-1\) for Intel, \(j = L-1, L-2, \ldots, 0\) for
Motorola — so the \(i\)-th iteration of the encoder writes exactly the bit
that the \(i\)-th iteration of the decoder reads. Induct on the iteration
index with the hypothesis that after \(i\) iterations every bit already
visited satisfies \(\text{unpacked}_j = x_j\): the base case is the empty
assignment; the step reads position \(\varphi(j_i)\), which by injectivity of
\(\varphi\) was written by this iteration and by no other, so the new bit
joins the hypothesis. After \(L\) iterations every \(j\) is covered, hence
\(\text{unpack}(\text{pack}(x)) = x\) for every \(x < 2^L\);
`pack_raw` masks with \(\text{mask\_raw}\), so a caller who passes wider
values gets the low \(L\) bits and the identity holds on the masked value.

Injectivity of \(\varphi\): for Intel it is immediate. For Motorola, reduce
positions modulo 8. Each step either subtracts 1 or, at residue 0, adds 15,
which is \(-1\) modulo 8; so the residue decreases by 1 modulo 8 and cycles
through all eight residues in eight steps. In any block of eight consecutive
steps exactly one position is a multiple of 8, and that step adds 16 relative
to eight subtractions, so

$$
\varphi(j - 8) = \varphi(j) + 8 .
$$

Different blocks differ in absolute position by multiples of 8, and within a
block the residues are distinct, so no position repeats. Since the walk
visits exactly \(L\) distinct positions,
\(\operatorname{popcount}(\operatorname{occupancy}) = L\) — the mask has one
bit per field bit, which is the property `DbcDatabase::parse` relies on when
it tests two signals' masks for intersection.

The conversion rule is: raw bit \(j\) is carried at exactly the position the
descriptor's walk assigns to \(j\). It is a bijection on the visited set, so
the inverse statement is also true, but only relative to the same descriptor.
No convention-independent translation exists: position 7 carries raw bit 7
under Intel 0|16 (where \(\varphi(j) = j\)) and raw bit 15 under Motorola
7|16 (where \(\varphi(15) = 7\)). A decoder that maps positions to bits
without \(s\), \(L\), and the order is guessing; the two conventions agree
only on frames whose involved bytes happen to be equal.

### Chapter 15 — SAE J1939 Stack

The five exercises are worked in the order they appear in the chapter. Each
solution states the computation, the result, and the engineering consequence.
The notation follows the chapter: \(id\) is the 29-bit identifier,
\(\mathrm{PGN}\) the parameter group number, \(S\) the announced payload size,
\(N\) the number of TP.DT packets, and \(W = 250\) ms the claim window.

#### Exercise 1 — Decompose the identifiers and apply the PDU rules

The fields are extracted with shifts and masks. Priority is bits 28–26, EDP is
bit 25, DP is bit 24, PF is byte 2, PS is byte 1, and the source address is
byte 0:

$$
\mathrm{Priority} = \left\lfloor \frac{id}{2^{26}} \right\rfloor, \qquad
\mathrm{PF} = (id \gg 16) \mathbin{\&} \mathtt{0xFF}, \qquad
\mathrm{PS} = (id \gg 8) \mathbin{\&} \mathtt{0xFF}, \qquad
\mathrm{SA} = id \mathbin{\&} \mathtt{0xFF}.
$$

The PGN is the page bits and the format byte, plus the specific byte only when
the format selects PDU2:

$$
\mathrm{PGN} = 256\,\mathrm{PF} + 65536\,\mathrm{DP}
+ 131072\,\mathrm{EDP} + 256\,\mathrm{PS} \cdot [\mathrm{PF} \ge 240].
$$

The six identifiers decode as follows. Destination is meaningful only in PDU1;
a PDU2 frame is a broadcast and PS belongs to the PGN.

| Identifier | Priority | EDP | DP | PF | PS | SA | Format | PGN | Destination |
|:--|--:|--:|--:|--:|--:|--:|:--|:--|:--|
| `0x18EEFF03` | 6 | 0 | 0 | 0xEE | 0xFF | 0x03 | PDU1 | `0x00EE00` | global `0xFF` |
| `0x18EC6103` | 6 | 0 | 0 | 0xEC | 0x61 | 0x03 | PDU1 | `0x00EC00` | `0x61` |
| `0x18EBFF03` | 6 | 0 | 0 | 0xEB | 0xFF | 0x03 | PDU1 | `0x00EB00` | global `0xFF` |
| `0x18F00403` | 6 | 0 | 0 | 0xF0 | 0x04 | 0x03 | PDU2 | `0x00F004` | global |
| `0x0CF00403` | 3 | 0 | 0 | 0xF0 | 0x04 | 0x03 | PDU2 | `0x00F004` | global |
| `0x18FECA03` | 6 | 0 | 0 | 0xFE | 0xCA | 0x03 | PDU2 | `0x00FECA` | global |

The arithmetic for the first row is \(256 \cdot 0xEE = 60\,928 = 0xEE00\) with
no PS term, because PF 0xEE is below 240. The EEC1 rows give
\(256 \cdot 0xF0 + 0x04 = 0xF004\), and the DM1 row gives
\(256 \cdot 0xFE + 0xCA = 0xFECA\). The last two rows show that priority and
PS are independent of the PGN field: 0x18F00403 and 0x0CF00403 are the same
group at different arbitration ranks.

The comparison pair is `0x18EEFF03` and `0x18F0EE03`. The first has PF 0xEE,
below 240, so PS 0xFF is a destination and the PGN is `0x00EE00`. The second
has PF 0xF0, at or above 240, so PS 0xEE is a group extension and the PGN is
`0x00F0EE`. Exchanging the PF and PS bytes is not a cosmetic difference; the
format test decides whether those eight bits belong to the destination or to
the parameter group, and the two results match different signal definitions.

#### Exercise 2 — Packet count and the supervision bound

A transfer of \(S\) payload bytes is split into seven-byte packets, because the
sequence number consumes the first byte of every TP.DT frame:

$$
N = \left\lceil \frac{S}{7} \right\rceil.
$$

For \(S = 400\), \(57 \cdot 7 = 399\), so \(N = 58\) and the final packet
carries

$$
400 - 57 \cdot 7 = 1
$$

byte. Under T1 supervision with a 750 ms maximum gap and a 524 µs frame time
at 250 kbit/s, the worst case is

$$
T_{\text{complete}} \le 57 \cdot 750 + 58 \cdot 0.524
= 42\,750 + 30.392 = 42\,780.392\ \text{ms},
$$

or 42.78 s. The dominant term is the supervision, not the wire: 57 gaps of
750 ms cost 42.75 s while the 58 frames cost 30 ms.

For \(S = 16\), \(N = 3\) and the final packet carries \(16 - 14 = 2\) bytes.
The bound is

$$
T_{\text{complete}} \le 2 \cdot 750 + 3 \cdot 0.524
= 1\,501.572\ \text{ms},
$$

or 1.502 s. The group still needs the transport protocol even though it
occupies only three short packets. The transport rule is not "a group that
needs more than two frames"; it is "a group longer than the eight-byte
single-frame limit". J1939-21 applies at \(S > 8\), and a 16-byte group that
bypassed TP.DT would be delivered as two unrelated frames with no way to
detect the truncation.

For the 30 s budget with every inter-packet gap exactly 500 ms, the bound is

$$
T_{\text{complete}} \le (N - 1) \cdot 500 + N \cdot 0.524.
$$

At \(N = 60\) the value is \(59 \cdot 500 + 31.44 = 29\,531.44\) ms, inside
30 s. At \(N = 61\) it is \(60 \cdot 500 + 31.964 = 30\,031.964\) ms, outside.
The largest payload is therefore \(60 \cdot 7 = 420\) bytes, whose last packet
is full.

| \(S\) | \(N\) | Final packet | Gap rule | \(T_{\text{complete}}\) |
|--:|--:|--:|:--|--:|
| 400 | 58 | 1 byte | T1, 750 ms | 42.78 s |
| 16 | 3 | 2 bytes | T1, 750 ms | 1.502 s |
| 420 | 60 | 7 bytes | 500 ms | 29.531 s |
| 421 | 61 | 1 byte | 500 ms | 30.032 s |

#### Exercise 3 — Claim loss 120 ms into the window

The timeline is measured from power-up. The node waits one window before its
first transmission, so the claim leaves at \(t = 250\) ms. The loss is observed
120 ms into the observation window, at

$$
t_{\text{loss}} = W + 120 = 250 + 120 = 370\ \text{ms}.
$$

A fixed NAME has bit 63 clear. It has no arbitrary-address capability and no
legal next address, so the only transition is

$$
\mathtt{send\_cannot\_claim}, \qquad
\mathtt{state} = \mathtt{cannot\_claim}, \qquad
\mathtt{address} = 254.
$$

Cannot Claim is transmitted at \(t = 370\) ms, the instant the loss is
observed, and the machine then stays silent. Address 254 is the null address;
nothing may transmit application data from it, and there is no edge from
`cannot_claim` back to `claiming`.

Claiming 0x91 is not among the legal next states for this node. The
next-address branch is guarded by the arbitrary-capable bit, and a fixed NAME
does not have it. J1939-81 gives the right to choose another address only to a
NAME that declares itself capable of arbitrary addresses; a fixed-function
NAME that could not keep its preferred address must go to the null address and
stay there. Legal is not the same as unused: 0x91 is a usable address in the
0–253 range, but this NAME may not claim it.

An arbitrary-capable NAME losing at the same instant re-claims immediately.
It computes the next candidate, wraps 254 and 255 to zero, and at \(t = 370\)
ms performs

$$
\mathtt{state} = \mathtt{claiming}, \qquad
\mathtt{address} = 0x90 + 1 = 0x91, \qquad
\mathtt{action} = \mathtt{send\_claim},
$$

with a fresh 250 ms window. If 0x91 is uncontested, the transition to
`claimed` happens at \(t = 370 + 250 = 620\) ms. If 0x91 is contested and lost,
the same branch runs again; the attempt counter stops at 253, so even a
pathological bus converges inside \(2W + 253W = 63.75\) s.

| Event | Fixed NAME | Arbitrary-capable NAME |
|:--|:--|:--|
| Claim 0x90 transmitted | \(t = 250\) ms | \(t = 250\) ms |
| Lower NAME observed | \(t = 370\) ms | \(t = 370\) ms |
| Immediate action | Cannot Claim, address 254 | Claim 0x91, fresh window |
| Terminal state | `cannot_claim` at 370 ms | `claimed` at 620 ms if uncontested |
| Further transmissions | none | claim 0x91 only |

#### Exercise 4 — Decode the two DM1 payloads

A DM1 payload starts with two lamp bytes, then one or more four-byte trouble
codes. Each code is a 19-bit SPN, a 5-bit FMI, a conversion-method bit, and a
7-bit occurrence count, least significant byte first. For the first payload
`0x30, 0x00, 0xBE, 0x00, 0x04, 0x03, 0xFF, 0xFF` the fields are

$$
\mathrm{SPN} = 0xBE + 256 \cdot 0x00
+ 65536 \cdot \left\lfloor \frac{0x04}{32} \right\rfloor = 190,
$$

$$
\mathrm{FMI} = 0x04 \mathbin{\&} \mathtt{0x1F} = 4, \qquad
\mathrm{OC} = 0x03 \mathbin{\&} \mathtt{0x7F} = 3, \qquad
\mathrm{CM} = 0x03 \gg 7 = 0.
$$

The lamp byte 0x30 is `0b0011_0000`: the red stop lamp pair is set and the
other three lamp pairs are off. The flash byte is zero, so none of the lamps
flashes. The two trailing bytes 0xFF, 0xFF are pad; the decoder computes
\((8 - 2) / 4 = 1\) code and does not parse them.

The second payload `0x00, 0x00, 0x10, 0x00, 0x8C, 0x85, 0xFF, 0xFF` widens the
SPN into the top three bits:

$$
\mathrm{SPN} = 0x10 + 256 \cdot 0x00
+ 65536 \cdot \left\lfloor \frac{0x8C}{32} \right\rfloor
= 0x10 + 4 \cdot 65536 = 262\,160,
$$

$$
\mathrm{FMI} = 0x8C \mathbin{\&} \mathtt{0x1F} = 12, \qquad
\mathrm{OC} = 0x85 \mathbin{\&} \mathtt{0x7F} = 5, \qquad
\mathrm{CM} = 0x85 \gg 7 = 1.
$$

The lamp bytes are now zero, so all lamps are off. The changes are: SPN 190 to
262 160, which no longer fits 16 bits; FMI 4 to 12; conversion method 0 to 1,
and occurrence count 3 to 5. A decoder that kept only 16 SPN bits would report
16 and select a different signal definition, which is why the extraction
takes the top three bits from byte 3 of the code.

Both payloads are decoded against PGN `0x00FECB`, the DM2 PGN. The message
carries PGN `0x00FECA`, so `DmMessage::decode` returns

$$
\mathtt{DmError::wrong\_pgn}
$$

for both, before reading a lamp byte or a fault field. DM1 and DM2 share one
payload layout; without the PGN check each would parse the other's bytes into
a plausible but different fault code. The check is one comparison of the
expected and the carried PGN, and it must precede every field extraction.

| Field | Payload A | Payload B |
|:--|--:|--:|
| Lamp status | 0x30, red stop lamp on | 0x00, all lamps off |
| Flash status | 0x00 | 0x00 |
| SPN | 190 | 262 160 |
| FMI | 4 | 12 |
| Conversion method | 0 | 1 |
| Occurrence count | 3 | 5 |
| Decode against DM2 | `wrong_pgn` | `wrong_pgn` |

#### Exercise 5 — The one-byte shift and the corrected check

The two values differ by 5 750 milli-rpm, and that difference is an exact
number of counts at the SPN 190 resolution:

$$
1\,477\,750 - 1\,472\,000 = 5\,750 = 46 \cdot 125.
$$

The correct raw value is assembled from payload bytes 3 and 4,

$$
\text{raw} = P[3] + 256\,P[4] = 0x2E + 256 \cdot 0x2E = 11\,822,
$$

and the broken value from payload bytes 2 and 3,

$$
\text{raw}' = P[2] + 256\,P[3] = 0x00 + 256 \cdot 0x2E = 11\,776.
$$

The broken path reads frame byte 3, which is payload byte 2, where the correct
path reads frame byte 4, which is payload byte 3. It has shifted every field
one byte toward the start of the frame because it treated the TP.DT sequence
number as payload. In the reassembled message the same bytes sit at payload
index 3 and 4, so the corrected check is

```cpp
const u32 correct_raw =
    static_cast<u32>(std::to_integer<u8>(done.value().message.data[3])) |
    (static_cast<u32>(std::to_integer<u8>(done.value().message.data[4]))
     << 8u);
CHECK(correct_raw == 0x2E2Eu);
CHECK(scale_spn(correct_raw, kEngineSpeedScale) == 1'477'750);
CHECK(scale_spn(naive_raw, kEngineSpeedScale) == 1'472'000);
```

The second and third checks are the mutation detector: if the payload offset
moves back to 2, the first check fails because the raw value becomes 0x2E00,
and the scaled value becomes 1 472 000. A test that asserted only
`scale_spn(naive_raw, kEngineSpeedScale) != 0` would pass on both paths.

At payload bytes 6 and 7 the shift becomes wild instead of small, because the
pair crosses a packet boundary. Payload byte 6 is the last payload byte of the
frame; in a reader that concatenates frames without stripping index 0, the
next frame's sequence number sits between payload bytes 6 and 7. The reader
therefore assembles

$$
\text{raw}' = P[6] + 256\,\text{seq}, \qquad
\text{raw} = P[6] + 256\,P[7],
$$

so the error is

$$
\text{raw}' - \text{raw} = 256(\text{seq} - P[7])
$$

counts. Each sequence step moves the value by 256 counts, which is
\(256 \cdot 125 = 32\,000\) milli-rpm, and the sequence number runs from 1 to
255, so the apparent speed can move by thousands of rpm between packets. With
\(P[6] = P[7] = 0x2E\), the reassembled value is 1 477 750 milli-rpm; a reader
that takes sequence 1 gets raw 0x012E = 302 counts = 37 750 milli-rpm, and one
that takes sequence 9 gets raw 0x092E = 2 350 counts = 293 750 milli-rpm. The
deltas 1 440 000 and 1 184 000 are both multiples of 32 000, which is the
signature of a sequence byte entering the value.

The check that detects it feeds the same payload bytes with two different
sequence numbers and asserts that the pre-reassembly decode changes while the
reassembled decode does not:

```cpp
CHECK(scale_spn(concatenated(1u), kEngineSpeedScale) == 37'750);
CHECK(scale_spn(concatenated(9u), kEngineSpeedScale) == 293'750);
CHECK(scale_spn(reassembled, kEngineSpeedScale) == 1'477'750);
CHECK(scale_spn(reassembled, kEngineSpeedScale)
      - scale_spn(concatenated(1u), kEngineSpeedScale) == 1'440'000);
```

A reader that strips the sequence number returns 1 477 750 for both sequence
values, so the first two checks fail on the broken path and the third passes
on both. This is the difference between a small constant shift and a wild
value: the small shift misreads one payload byte, and the wild one reads a
protocol counter as if it were signal data.

### Chapter 16 — CANopen, CiA 301

#### Exercise 1 — Pack a TPDO and trip the payload budget

The bit offset of each entry is the sum of the declared lengths before it:

$$
s_1 = 0,
\qquad
s_2 = 16,
\qquad
s_3 = 16 + 4 = 20,
\qquad
s_4 = 16 + 4 + 12 = 32.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(s_i\) | bit offset of entry \(i\) | bit |
| \(b_i\) | declared bit length of entry \(i\) | bit |
| \(m\) | number of mapping entries, 4 | count |

The total and the frame length are

$$
B = \sum_{i=1}^{4} b_i = 16 + 4 + 12 + 32 = 64,
\qquad
\text{DLC} = \left\lceil \frac{64}{8} \right\rceil = 8.
$$

Packing places each value at its offset, least significant bit first, masked
to its declared length:

$$
V = 0x1234 + 0xA \cdot 2^{16} + 0xBCD \cdot 2^{20}
    + 0xDEADBEEF \cdot 2^{32}
  = 0xDEADBEEFBCDA1234.
$$

The byte order on the wire is the little-endian decomposition of \(V\):

| Byte | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 |
|:--|:--|:--|:--|:--|:--|:--|:--|:--|
| Value | 0x34 | 0x12 | 0xDA | 0xBC | 0xEF | 0xBE | 0xAD | 0xDE |

Byte 2 carries two fields: its low nibble is the 4-bit 0xA, and its high
nibble is the low nibble 0xD of the 12-bit 0xBCD, whose remaining 0xBC lands
in byte 3. Nothing is padded between fields, which is why the 4-bit and 12-bit
entries cannot be copied as bytes.

A fifth entry 0x2102:02 with 32 bits raises \(B\) to 96, and the budget test
runs before the entry walk:

$$
B = 64 + 32 = 96 > 64
\quad\Longrightarrow\quad
\mathtt{payload\_exceeds\_8\_bytes}.
$$

`PdoError::payload_exceeds_8_bytes` is therefore the first failure, not a
duplicate or a length error. A stack that truncated the payload to the first
64 bits would transmit a well-formed frame with the fifth object silently
dropped, which is the same class of failure as the Line 4 mapping write.

#### Exercise 2 — Enumerate NMT and time the heartbeat

Each cell is (next state, boot-up owed, configuration accepted). The command
bytes are 0x01 start, 0x02 stop, 0x80 enter pre-operational, 0x81 reset node,
and 0x82 reset communication.

| State | 0x01 | 0x02 | 0x80 | 0x81 | 0x82 |
|:--|:--|:--|:--|:--|:--|
| initialising | (initialising, no, no) | (initialising, no, no) | (initialising, no, no) | (initialising, no, no) | (initialising, no, no) |
| pre-operational | (operational, no, no) | (stopped, no, no) | (pre-operational, no, yes) | (pre-operational, yes, yes) | (pre-operational, yes, yes) |
| operational | (operational, no, no) | (stopped, no, no) | (pre-operational, no, yes) | (pre-operational, yes, yes) | (pre-operational, yes, yes) |
| stopped | (operational, no, no) | (stopped, no, no) | (pre-operational, no, yes) | (pre-operational, yes, yes) | (pre-operational, yes, yes) |

The initialising row is the one the pure transition function and the executed
API disagree on, deliberately. \(\delta\) maps a reset command from
initialising to pre-operational, but `apply` refuses every command from
initialising with `not_ready` before calling \(\delta\), because a node that
has not finished its self-test must not be commanded into a running state.
Configuration is accepted only in pre-operational state, so the third element
is `yes` exactly in the cells whose next state is pre-operational.

The trace of node 0x41, taking the owed heartbeat at each step:

| Step | Action | State | Boot-up owed | Byte |
|:--|:--|:--|:--|:--|
| 0 | power-up | initialising | no | — |
| 1 | `finish_initialisation` | pre-operational | yes | 0x00 |
| 2 | 0x80 | pre-operational | no | 0x7F |
| 3 | 0x02 | stopped | no | 0x04 |
| 4 | 0x01 | operational | no | 0x05 |
| 5 | 0x82 | pre-operational | yes | 0x00 |

Step 2 is a self-transition; it does not owe a second boot-up. Step 5 owes a
boot-up because both reset commands do, and it also clears 0x1017, so
heartbeat production stays off until `configure_heartbeat` is called again.
Until the boot-up is taken, `heartbeat_byte()` returns 0x00 regardless of
state, which is why the table records the byte after the owed message.

For \(T_p = 1000\) ms and \(f = 3\),

$$
W = T_p f = 1000 \cdot 3 = 3000\ \text{ms},
\qquad
\Delta = (t_{\text{now}} - t_{\text{last}}) \operatorname{mod} 2^{32},
\qquad
\text{timeout} \iff \Delta > W.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_p\) | producer heartbeat period, 0x1017 | ms |
| \(f\) | consumer timeout factor | 1 |
| \(W\) | monitoring window | ms |
| \(\Delta\) | elapsed since the last heartbeat | ms |

With the last heartbeat at 0xFFFFFF00 and the poll at 0x00000100,

$$
\Delta_1 = 0x00000100 - 0xFFFFFF00
\equiv 0x200 = 512\ \text{ms} \le 3000,
$$

so the node is `alive`. With the poll at 0x00000D00,

$$
\Delta_2 = 0x00000D00 - 0xFFFFFF00
\equiv 0xE00 = 3584\ \text{ms} > 3000,
$$

so it is `timed_out`. The check 0xFFFFFF00 + 0x200 = 0x00000100 confirms the
first difference; a signed subtraction would have produced a negative number
and declared the healthy node dead. Before the first heartbeat is observed
the status is `unknown`, because the consumer has no timestamp to subtract
from.

#### Exercise 3 — Derive the connection set and gate three mappings

For node 0x2A the pre-defined set is:

| Function | COB-ID | Function | COB-ID |
|:--|:--|:--|:--|
| NMT | 0x000 | SDO server to client | 0x5AA |
| SYNC | 0x080 | SDO client to server | 0x62A |
| EMCY | 0x0AA | Heartbeat | 0x72A |
| TPDO 1 to 4 | 0x1AA, 0x2AA, 0x3AA, 0x4AA | RPDO 1 to 4 | 0x22A, 0x32A, 0x42A, 0x52A |

All twelve identifiers are distinct for the fixed node, and the seven-bit
node field keeps the ranges of any two different nodes disjoint.

The three mappings are judged against the dictionary in the chapter, and the
order of `configure`'s checks matters:

| Mapping | Existence | Length | Direction | Verdict |
|:--|:--|:--|:--|:--|
| (a) 0x2101:01, 16 bits, TPDO1 | yes | 16 = 16 | write-only, not readable | `object_not_readable` |
| (b) 0x1000:00, declared 16 bits, TPDO1 | yes | 16 \(\ne\) 32 | read-only, readable | `length_mismatch` |
| (c) 0x2104:00, 64 bits, TPDO1 | yes | 64 = 64 | read-write, readable | accepted |

(a) fails because a TPDO reads its mapped objects and 0x2101:01 is write-only.
(b) fails on the length comparison before the access check is reached; the
read-only device type would have passed the direction test, but its declared
length is half its 32 bits. (c) is accepted: \(B = 64\), DLC 8, default COB-ID
0x1AA, and the call must be made while the node is pre-operational. A
configuration attempted in operational state returns `wrong_state` before any
entry is examined.

#### Exercise 4 — Walk a segmented SDO transfer

The frame count for payload length \(L\) is

$$
N_f(L) =
\begin{cases}
2, & L \le 4, \\
2 + 2\left\lceil \dfrac{L}{7} \right\rceil, & L > 4.
\end{cases}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L\) | payload length | byte |
| \(N_f\) | frames end to end | count |
| 7 | data bytes per segment | byte |
| 4 | expedited capacity | byte |

For the eight-byte object, \(N_f(8) = 2 + 2\lceil 8/7 \rceil = 6\) frames; for
a 64-byte object, \(N_f(64) = 2 + 2\lceil 64/7 \rceil = 2 + 2 \cdot 10 = 22\).
At 0.44 ms per frame the transfers take 2.64 ms and 9.68 ms, respectively.

Node 0x41 receives on 0x641 and answers on 0x5C1. The upload of 0x2104:00,
whose value is 0x0102030405060708 and whose bytes are 08 07 06 05 04 03 02 01:

| Step | COB-ID | Byte 0 | Bytes 1 to 7 |
|:--|:--|:--|:--|
| Upload initiate request | 0x641 | 0x40 | 04 21 00 00 00 00 00 |
| Upload initiate response | 0x5C1 | 0x41 | 04 21 00 08 00 00 00 |
| Upload segment 1 response | 0x5C1 | 0x00 | 08 07 06 05 04 03 02 |
| Upload segment 2 response | 0x5C1 | 0x1D | 01 00 00 00 00 00 00 |

The client's segment requests are 0x60 and 0x70, the command specifier 3 with
the toggle alternating; the server's responses carry specifier 0. The
initiate response has \(e = 0\), \(s = 1\), and the byte count 8 in bytes 4 to
7. The second segment response is 0x1D: toggle 1, six unused bytes
(\(n = 6\)), and the last-segment bit set, because only one data byte remains.

The download of the same object:

| Step | COB-ID | Byte 0 | Bytes 1 to 7 |
|:--|:--|:--|:--|
| Download initiate request | 0x641 | 0x21 | 04 21 00 08 00 00 00 |
| Download initiate response | 0x5C1 | 0x60 | 04 21 00 00 00 00 00 |
| Download segment 1 request | 0x641 | 0x00 | 08 07 06 05 04 03 02 |
| Download segment 2 request | 0x641 | 0x1D | 01 00 00 00 00 00 00 |

The initiate request has command specifier 1, \(n = 0\), \(e = 0\), \(s = 1\),
and the declared size 8 in bytes 4 to 7; the server acknowledges with 0x60.
The segment acknowledgements are 0x20 then 0x30 as the toggle alternates. A
wrong toggle on the second segment produces the abort frame

| Byte 0 | Bytes 1 to 3 | Bytes 4 to 7 |
|:--|:--|:--|
| 0x80 | 04 21 00 | 00 00 03 05 |

whose abort code 0x05030000 is `kAbortToggle`. A download that declares seven
bytes for the eight-byte object fails the length comparison in the initiate
and returns 0x06070013, `kAbortLengthLow` — the declared length is below the
object's length, and the transfer never starts.

#### Exercise 5 — Diagnose a post-start mapping write

Both observations follow from the commit rule. The reconfiguration runs while
the node is operational, so `configure` returns `wrong_state` before touching
the slot; the stored configuration is still the one committed at the earlier
transition and the producer keeps transmitting it on 0x1C1. Nothing in the
frame announces the rejected write, so the test sees the old COB-ID and the
payload still looks healthy. The later power cycle rebuilds the node from its
descriptor table, which installs the reset mapping, so 0x1C1 is not a
reversion of the late write but the default the late write never replaced.

The error is `PdoError::wrong_state`, and the two checks that pin the rule are:

```cpp
PdoConfig updated = telemetry;  // telemetry mapping from Lab 2
updated.cob_id = 0x2C1u;
const auto refused = pdo.configure(PdoDirection::transmit, 1u, updated,
                                   NmtState::operational);
CHECK(!refused.has_value());
CHECK(refused.error() == PdoError::wrong_state);
CHECK(pdo.configuration(PdoDirection::transmit, 1u).value().cob_id == 0x1C1u);
```

The first `CHECK` fails if `configure` ever accepts a mapping in operational
state; the second fails if a rejected call mutates the committed slot. The
corrected sequence is the one the standard prescribes:

1. command 0x80 and confirm the state is pre-operational;
2. call `configure` with the new COB-ID and check the result;
3. command 0x01 only after every `configure` has succeeded.

A second check pins that the committed configuration survives inside the
stack's `PdoServer`, which NMT does not clear — the reset command changes the
node state, not the slot — while the pre-operational mapping is what the
producer transmits after the next start:

```cpp
CHECK(pdo.configure(PdoDirection::transmit, 1u, updated,
                    NmtState::pre_operational).has_value());
CHECK(nmt.apply(NmtCommand::reset_node, 0x41u).has_value());
CHECK(nmt.state() == NmtState::pre_operational);
CHECK(pdo.configuration(PdoDirection::transmit, 1u).value().cob_id == 0x2C1u);
```

The commissioning script must treat the first `wrong_state` as a failure and
stop, because continuing past it is exactly how the Line 4 unit ended up
operational with a mapping no one had committed. The reversion after a power
cycle is the signature of a write that never became configuration: the
descriptor table rebuilds 0x1C1, and the same mis-ordered script will appear
to work again until the next reboot.

### Chapter 17 — ISO-TP, Secure Bootloader

#### Exercise 1 — Frame count and transfer time at two frame sizes

The message is the application plus the header:

$$
L = 3840 + 128 = 3968\ \text{bytes}.
$$

The first frame carries six payload bytes and each consecutive frame carries
seven. The number of consecutive frames is the ceiling of the remaining bytes
divided by seven:

$$
N_{CF} = \left\lceil \frac{3968 - 6}{7} \right\rceil
      = \left\lceil \frac{3962}{7} \right\rceil = 566,
$$

because \(7 \times 566 = 3962\). The total frame count is one first frame plus
566 consecutive frames, or 567 frames.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L\) | message length including header | bytes |
| \(N_{CF}\) | number of consecutive frames | frames |
| \(6\) | payload bytes in the first frame | bytes |
| \(7\) | payload bytes in a consecutive frame | bytes |
| \(567\) | total frame count | frames |

The transfer time sums the per-frame transmission time and the receiver's
minimum separation over the consecutive frames:

$$
t_{transfer} = N_{CF}\left(t_{frame} + \max\left(ST_{\min}, t_{proc}\right)\right)
             + t_{FF}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{transfer}\) | total transfer time | s |
| \(t_{frame}\) | time on the bus for one classical frame | s |
| \(ST_{\min}\) | receiver's minimum separation time | s |
| \(t_{proc}\) | receiver's processing time per frame | s |
| \(t_{FF}\) | first-frame transmission time | s |

With \(t_{frame} = 260\ \mu s\), \(t_{FF} = 260\ \mu s\), and
\(ST_{\min} = 10\ \text{ms}\), the separation dominates:

$$
t_{transfer} = 566 \times (0.260 + 10)\ \text{ms} + 0.260\ \text{ms}
             = 5807.4\ \text{ms} \approx 5.81\ \text{s}.
$$

With \(ST_{\min} = 0\) the transfer collapses to the bus time:

$$
t_{transfer} = 566 \times 0.260\ \text{ms} + 0.260\ \text{ms}
             = 147.4\ \text{ms}.
$$

For the 64-byte CAN FD payload the first frame carries 62 bytes and each
consecutive frame carries 63, so

$$
N_{CF} = \left\lceil \frac{3968 - 62}{63} \right\rceil
       = \left\lceil \frac{3906}{63} \right\rceil = 62,
$$

and the total is 63 frames. The ratio is

$$
\frac{567}{63} = 9,
$$

which is the factor-of-nine reduction: a classical frame carries seven payload
bytes after the PCI byte, while a CAN FD frame carries up to 63 after the PCI
byte, and \(63 / 7 = 9\). With a 130 µs CAN FD frame time and \(ST_{\min} = 10\)
ms the transfer is \(62 \times 10.13\ \text{ms} + 0.13\ \text{ms} \approx 628\)
ms; at \(ST_{\min} = 0\) it is \(62 \times 0.13\ \text{ms} + 0.13\ \text{ms}
\approx 8.2\) ms.

The lesson is that the 12-bit length field is not the limit that matters at
500 kbit/s; the separation time is. The frame count sets the number of
flow-control opportunities, not the number of bytes the receiver can hold.

#### Exercise 2 — Decode a PCI sequence and its wrap point

The first two bytes are one first-frame PCI header:

| Byte | Value | Bits 7:4 | Bits 3:0 |
|:--|:--|:--|:--|
| 0 | 0x1F | 0x1, first frame | high nibble of length |
| 1 | 0x80 | length bits 11:8 | length bits 7:0 |

The 12-bit total length is assembled as

$$
L = (0x1 \ll 8)\ |\ 0x80 = 0x0F80 = 3968\ \text{bytes},
$$

which is the 3840-byte application plus the 128-byte header. The first frame
therefore carries six payload bytes and the remaining frames carry seven.

The consecutive frames decode with the low nibble as the sequence number:

| PCI byte | High nibble | Sequence | Meaning |
|:--|:--|:--|:--|
| 0x2E | 0x2, consecutive | 14 | frame 14 of the wrap |
| 0x2F | 0x2, consecutive | 15 | last sequence before wrap |
| 0x20 | 0x2, consecutive | 0 | wrapped sequence |
| 0x21 | 0x2, consecutive | 1 | one after the wrap |

The sequence number is four bits, so it wraps through

$$
S_i = (S_1 + i - 1) \operatorname{mod} 16,
$$

with frame 15 followed by frame 0, then 1, and so on. After 0x2F the receiver
expects sequence 0; after 0x20 it expects 1.

If the frame with sequence 0 arrives before the frame with sequence 15, the
receiver's expected sequence is still 15 (or whatever it holds), the guard

```cpp
if (sequence != expected_sequence_) {
  return unexpected(IsoTpError::sequence_mismatch);
}
```

fires, and the reassembly aborts to idle. The transport does not buffer the
early frame: a byte copied from the wrong position would corrupt the image
silently, so an out-of-sequence frame is a protocol violation and the message
must be retransmitted from the start. The host test asserts exactly this —
frame 3 arriving where frame 1 is expected yields `sequence_mismatch` and the
engine returns to `IsoTpState::idle`.

The byte offset of the first payload byte of the frame with sequence 0 is
computed from the bytes already placed. The first frame carried six bytes, and
the fifteen consecutive frames with sequences 1 through 15 carry seven bytes
each:

$$
\text{offset} = 6 + 15 \times 7 = 111.
$$

So the frame with sequence 0 copies the message bytes starting at offset 111.
The check at the wrap point is the only one that proves the modulus: a test at
frame 2 only proves equality, while a test at frame 16 proves that 15 is
followed by 0 and not by 16 or by a refusal.

#### Exercise 3 — Header CRC and signature ordering

The header is 128 bytes. From the layout table:

| Offset | Size | Field |
|:--|:--|:--|
| 0x00 | 4 | magic |
| 0x04 | 2 | header_version |
| 0x06 | 2 | image_version |
| 0x08 | 4 | length |
| 0x0C | 4 | load_address |
| 0x10 | 4 | payload_crc32 |
| 0x14 | 4 | header_crc32 |
| 0x18 | 8 | reserved |
| 0x20 | 64 | signature |
| 0x60 | 32 | reserved |

The header CRC occupies bytes 0x14 through 0x17 (four bytes), and the
signature occupies bytes 0x20 through 0x5F (64 bytes). The header CRC is
computed over the whole 128-byte header with two regions zeroed:

1. the `header_crc32` field at 0x14..0x17, because a field cannot contain its
   own checksum; and
2. the `signature` field at 0x20..0x5F, because the signature does not exist
   yet when the header CRC is computed.

The order must be structural, then CRC, then signature:

$$
\mathtt{serialize} \rightarrow \mathtt{compute\_header\_crc}
\rightarrow \mathtt{sign}(\mathtt{signing\_bytes} \,\|\, \text{payload}).
$$

The header CRC first because the signature must cover a *final* header: if the
signature were computed before the header CRC was written, the signed bytes
would contain a stale or zero CRC, and the verifier — which
recomputes the CRC on the received header and then checks the signature over
the canonical bytes — would compare against different bytes. The signature last
because it is the only field that authenticates the header CRC; writing the
signature after signing would leave the signature over a header that no longer
exists.

If the two computations are reversed, two failures appear. First, if the header
CRC is computed over a header whose signature is already nonzero, the receiver
zeros the signature before computing its own CRC and obtains a different value,
so every valid image is refused with a header-CRC mismatch. Second, if the
signature is computed over a header whose CRC field is not final, the signed
bytes and the verified bytes differ in bytes 0x14..0x17, so the signature no
longer matches even though nothing was tampered with. Both failures are
self-inflicted; the layout rule — each computation zeros the field it cannot
know — prevents them.

The signing bytes are therefore the serialized header with the 64-byte
signature field zeroed, followed by the payload:

```
signing_bytes = header[0x00..0x1F] || 0^(64) || header[0x60..0x7F] || payload
```

The header CRC remains inside the signed region, so an attacker who changes the
load address must repair the header CRC and then still cannot repair the
signature. This is the mechanism the host test exercises when it raises the
image version, recomputes the header CRC, leaves the old signature, and expects
`signature_invalid`.

#### Exercise 4 — Torn staging slot and a monotonic rollback counter

Before the power loss the state is:

| Slot | Version | Commit word | State |
|:--|:--|:--|:--|
| A | 3 (staging) | absent | staging: not erased, not committed |
| B | 2 | present | valid, committed |

The version 3 image was being staged in slot A, which is the inactive slot
because slot B holds the committed version 2. Power fails after word 900 of the
1024-word slot. Words 0 through 899 are programmed, the commit record at words
1021, 1022, and 1023 is untouched, and the slot is therefore torn:

$$
\mathtt{torn}(A) = \neg\mathtt{erased}(A) \wedge \neg\mathtt{committed}(A)
                 = \text{true}.
$$

`select_boot_slot()` scans both slots, finds only B valid, and returns B. The
device boots version 2. `rollback()` erases slot A, keeps slot B, and increments
the counter from 0 to 1:

$$
\mathtt{rollback\_count} \leftarrow \mathtt{rollback\_count} + 1 = 1.
$$

After the rollback, slot A is erased (all words 0xFFFFFFFF), slot B is
committed at version 2, and the counter is 1. A second torn cycle increments it
to 2; a `recover()` with nothing torn returns `nothing_to_roll_back` and leaves
the counter unchanged.

The counter must not reset after a successful boot because it records a
*history*, not a state. A successful boot from slot B does not prove that slot A
was never torn, and a replay of the version 1 image is exactly the attack the
counter and the version floor answer together:

$$
\mathtt{minimum\_version} = \mathtt{committed version} + 1 = 3.
$$

A version 1 replay is below the floor of 3 and is refused with
`version_rejected`; erasing the floor at boot would let an attacker replay the
old signed image indefinitely, because the signature over the version 1 image
is still valid. The monotonic counter is the second witness: even if the floor
were lost, a rollback count that only increases makes a successful update
distinguishable from a replay, and it makes the recovery path safe to run
twice. The cost is one word of SRAM that is never cleared; the benefit is that
a replay cannot be mistaken for progress.

#### Exercise 5 — Reject reserved STmin and overflow, and test the wrap point

The change has two refusal paths, both returning `Expected`:

```cpp
[[nodiscard]] Expected<IsoTpEvent, IsoTpError>
accept_flow_control(const std::array<std::uint8_t, 8>& frame,
                    const std::uint32_t now_us) noexcept {
  const std::uint8_t status = static_cast<std::uint8_t>(frame[0] & 0x0Fu);
  std::uint32_t separation_us = 0u;
  if (!st_min_microseconds(frame[2], separation_us)) {
    abort();
    return unexpected(IsoTpError::invalid_stmin);
  }
  if (status == 0x2u) {
    abort();
    return unexpected(IsoTpError::aborted);
  }
  // ... wait / continue handling ...
}
```

`Expected<T, E>` prevents the caller from ignoring either refusal because the
value is only reachable through `has_value()`/`value()`, the function carries
`[[nodiscard]]`, and a caller who writes `sender.accept_flow_control(frame,
now);` as a statement triggers `-Wunused-result` under `-Werror`. A caller who
checks only the value but not the error loses the distinction between
`invalid_stmin` and `aborted`; the test therefore reads `error()` in both
branches.

The host-test check presses the sequence at the wrap point:

```cpp
// First frame declares 100 bytes, then fifteen consecutive frames drive the
// sequence to 15. Frame 0 must be accepted next; frame 0 arriving before the
// frame with sequence 15 must be refused.
std::array<std::uint8_t, 8> frame{};
frame[0] = static_cast<std::uint8_t>(0x10u);
frame[1] = static_cast<std::uint8_t>(0x64u);
CHECK(receiver.accept(frame, 0u).has_value());
for (std::uint8_t sequence = 1u; sequence <= 15u; ++sequence) {
  frame[0] = static_cast<std::uint8_t>(0x20u | sequence);
  CHECK(receiver.accept(frame, sequence * 100u).has_value());
}
frame[0] = static_cast<std::uint8_t>(0x20u);  // sequence 0, after 15
CHECK(receiver.accept(frame, 1'600u).has_value());
```

A check at frame 2 only proves that a wrong number is refused. The wrap point
is where the four-bit modulus is actually exercised: the expected sequence
after 15 is 0, and an implementation that stores the expected sequence as an
`std::uint8_t` and increments it without the mask would expect 16, refuse the
valid frame 0, and accept nothing until the next wrap. The check must also
place frame 0 *before* frame 15 in a second receiver to prove the refusal
direction, which is the `sequence_mismatch` case in the test.

The change must respect the exact conversion and lifetime rules of the
normative build to stay at zero warnings:

| Rule | Application |
|:--|:--|
| Explicit narrowing | `static_cast<std::uint8_t>` for PCI nibbles, sequence, block size, and STmin code |
| No implicit sign conversion | counters and timestamps are `std::uint32_t`; `frame.size()` yields `std::size_t` and is compared against a named constant |
| No pointer arithmetic | indexing only, inside `[0, frame.size())`; the static buffer is a `std::span` |
| Lifetime | `std::span<const std::byte>` and `std::array` are passed by value or const reference; no view outlives the engine |
| Fallibility | `accept_flow_control` returns `Expected<IsoTpEvent, IsoTpError>`; no sentinel and no exception |
| Uniform initialization | `std::array<std::byte, 8> frame{}` zero-initializes every field |

With those rules the engine still compiles under `-std=c++20 -Wall -Wextra
-Werror -pedantic -Wconversion -Wsign-conversion -Wshadow -Wundef
-fno-exceptions -fno-rtti`, and the test prints `test_ch17: ok` with no
warnings.
