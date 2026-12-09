# SPEC.md — Master Architectural Specification

This document is the normative contract for the manuscript and the code. It
locks the hardware baseline, the public namespaces, the type shapes, the
mathematical notation, and the verification procedure. A chapter may explain a
mechanism in more detail, but it may not rename it. If prose and this document
disagree, the prose is wrong until this document is deliberately revised.

Changes to a locked name require, in one change set:

1. an edit here;
2. the matching header and host test in `code/`;
3. every chapter that uses the name;
4. a clean `make verify-code` and `make check-links`.

## 1. Book identity and scope

| Item | Value |
|:--|:--|
| Series title | *Industrial Embedded Systems & Controller Area Network Architecture* |
| Cover title | *Embedded Systems with CAN and RTOS* |
| Subtitle | *A Practical Guide to Real-Time Firmware, CAN Networking, and Concurrent System Design* |
| Author | Wesley Jones |
| Edition | First Edition, 2026 |
| Interior | 8 × 10 in, 10 pt body, white paper |
| Language | C++20, freestanding subset |
| Volumes | I Bare Metal Foundations, II RTOS Safety, III CAN Protocols |
| Chapters | 17, numbered continuously across the volumes |
| Appendices | A Cortex-M registers, B STM32 FDCAN map, C solutions manual |

Volume ranges are immutable: Volume I is Chapters 1–6, Volume II is Chapters
7–10, Volume III is Chapters 11–17. There are no sub-parts inside a volume. A
chapter is self-contained but assumes the vocabulary of the preceding volume.

The series teaches a single continuous engineering path: reset and memory
layout, deterministic C++20, exception and DMA ordering, timer and control
loops, watchdog supervision, a fixed-priority kernel, the scheduling
mathematics that proves its deadlines, industrial functional-safety practice,
the CAN physical layer, the M_CAN/FDCAN controller, fault confinement,
serialization, SAE J1939, CANopen CiA 301, and a secure ISO-TP bootloader.

## 2. Target hardware baseline

The reference target is deliberately narrow so that a statement about timing,
memory, or register behaviour has one answer.

| Resource | Reference value | Notes |
|:--|:--|:--|
| Core | ARM Cortex-M4F, ARMv7E-M | primary target; Cortex-M7 used only where explicitly stated |
| Endianness | little-endian data, little-endian instruction fetch | no BE8 configuration is supported |
| Word size | 32 bits | all register and linker-symbol addresses are 32-bit |
| Flash | 512 KiB at `0x0800_0000` | STM32G474RE reference part |
| SRAM | 128 KiB at `0x2000_0000` | DMA-capable |
| CCM SRAM | 32 KiB at `0x1000_0000` | CPU-only, not used for DMA |
| Core clock | up to 170 MHz | examples state their exact frequency |
| FPU | FPv4-SP, single precision | CPACR CP10/CP11 must be enabled before use |
| CAN controller | Bosch M_CAN / STM32 FDCAN | message RAM model in Appendix B |
| RTOS | FreeRTOS static kernel primitives | no heap after scheduler start |
| Debug | DWT CYCCNT and ITM | cycle counts, not wall-clock guesses |

The Cortex-M exception model, vector table, `MSP`, `PSP`, `xPSR`, `PRIMASK`,
`BASEPRI`, `FAULTMASK`, `CONTROL`, `SCB`, `NVIC`, `SysTick`, `MPU`, and DWT
register names follow *ARMv7-M Architecture Reference Manual*. Vendor aliases
are explained where a chapter uses them, but the architectural name is primary.

The CAN physical layer baseline is a differential bus, nominal 120 Ω
termination at both ends, a common-mode range fixed by the chosen transceiver,
and a bit time decomposed into `SYNC`, `PROP`, `PHASE1`, `PHASE2`, and `SJW`.
CAN FD uses a separate data-phase timing and the `BRS` switch. The controller
memory map follows the Bosch M_CAN register block and the STM32 FDCAN message
RAM layout in Appendix B.

### 2.1 Memory-map rules

- Flash is read-only at run time and holds the initial vector table, `.text`,
  `.rodata`, `.init_array`, and the load image of `.data`.
- SRAM holds `.data`, `.bss`, the runtime vector table, stacks, and static
  kernel objects.
- The linker script is the only source of section addresses. C++ code reads
  linker-defined symbols; it does not hard-code a flash or RAM address.
- Every writable object has one VMA (run address). An initialized object also
  has an LMA (load address) in flash. The startup code is the only code allowed
  to move a byte from LMA to VMA.
- A vector table is at least 128-byte aligned because ARMv7-M reserves
  `VTOR[6:0]`. The reference layout uses 512-byte alignment so the table does
  not share a cache line with mutable data on Cortex-M7.
- A DMA buffer is never placed in CCM on the reference part and is aligned to
  the data-transfer size. Cache maintenance is discussed in Chapter 4.
- No dynamic heap exists after startup. Every task, queue, pool, frame buffer,
  and protocol reassembly buffer has a compile-time capacity.

## 3. Namespace and dependency contract

```
embedded::hal             registers, critical sections, lock-free SPSC storage
embedded::can             identifiers, frames, bit timing, FDCAN driver model
embedded::rtos            static tasks, queues, mutexes, gatekeeper
embedded::proto::dbc      DBC signals, packing, scaling
embedded::proto::j1939    PGN, NAME, address claim, transport protocol
embedded::proto::canopen  object dictionary, NMT, PDO, SDO
embedded::proto::isotp    ISO 15765-2 segmentation and reassembly
embedded::boot            linker handoff, startup, image and dual-bank manager
```

Dependencies point downward:

```
proto::j1939 ─┐
proto::canopen├─> can ─> hal
proto::isotp ─┤
boot ─────────┘
rtos ───────────> hal
```

Rules:

- Nothing in `embedded::can` includes `embedded::proto`.
- Nothing in `embedded::hal` includes `embedded::rtos`, `embedded::can`, or
  `embedded::proto`.
- `embedded::boot` may use `embedded::hal` and the ISO-TP engine; it must not
  depend on a particular scheduler.
- A namespace is at most two levels below `embedded` (`embedded::proto::j1939`
  is the deepest permitted form). No public header defines a namespace alias.
- Free functions are `snake_case`; types are `PascalCase`; constants are
  `kPascalCase`; private data members end in `_` only in classes with behaviour.
- No macro is introduced except `#pragma once`, include guards for generated
  vendor headers, and compile-time platform selection required by the HAL.
- Public headers are header-only and compile with the flags in §13.

## 4. Scalar vocabulary

`code/include/embedded/types.hpp` defines the only scalar aliases used in new
code:

```cpp
namespace embedded {
using u8  = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;
using i8  = std::int8_t;
using i16 = std::int16_t;
using i32 = std::int32_t;
using i64 = std::int64_t;
using usize = std::size_t;
}
```

`uint32_t`, `unsigned`, and `int` do not appear in new public API. A hardware
register field is a `u32` mask, not a C++ bit-field. Booleans are `bool` only
when the value is genuinely two-valued; a two-bit state is an `enum class`.

## 5. Error handling: `Expected<T, E>`

There are no exceptions. Every fallible operation returns
`embedded::Expected<T, E>` (or `Expected<void, E>`) from
`code/include/embedded/expected.hpp`.

```cpp
template <typename E> struct Unexpected { E error; };
template <typename E> constexpr Unexpected<E> unexpected(E error) noexcept;

template <typename T, typename E>
class Expected {
 public:
  constexpr Expected(T value) noexcept;
  constexpr Expected(Unexpected<E> error) noexcept;
  [[nodiscard]] constexpr bool has_value() const noexcept;
  [[nodiscard]] constexpr explicit operator bool() const noexcept;
  [[nodiscard]] constexpr T& value() & noexcept;             // precondition: has_value()
  [[nodiscard]] constexpr E& error() & noexcept;             // precondition: !has_value()
  [[nodiscard]] constexpr T value_or(T fallback) const noexcept;
};
```

The storage is a discriminated union. `T` and `E` must be trivially copyable
and trivially destructible. The object has no exception table, no RTTI, no
allocation, and no hidden ownership. `value()` and `error()` are preconditions,
not throwing accessors. A caller that ignores a result violates the API
contract; producing functions are `[[nodiscard]]`.

An interrupt handler may construct and return an `Expected` because the type is
trivial. It may not call a function that blocks, allocates, or logs.

## 6. HAL: registers, fields, and critical sections

`code/include/hal/register.hpp` is the only header allowed to convert a
compile-time integer address into a pointer. The public API is:

```cpp
namespace embedded::hal {

enum class Access : u8 { read_only, write_only, read_write };

template <std::uintptr_t Address, u32 Width, Access A = Access::read_write>
class Register;

template <typename RegisterType, u32 Mask, u8 Shift = 0>
class Field;

template <std::uintptr_t Address> using mmio32 = Register<Address, 4>;
template <std::uintptr_t Address> using ro32   = Register<Address, 4, Access::read_only>;
template <std::uintptr_t Address> using wo32   = Register<Address, 4, Access::write_only>;

constexpr u32 bit(u8 index) noexcept;
template <u32 Width> constexpr u32 mask() noexcept;
constexpr u32 field_value(u32 raw, u32 field_mask, u8 shift) noexcept;
}
```

`Register` provides `address`, `width`, `access`, `read()`, and `write()`.
`read()` is ill-formed for write-only registers; `write()` is ill-formed for
read-only registers. `Field<RegisterType, Mask, Shift>` provides `get()` and
`set()` with read-modify-write semantics. A field never uses a C++ bit-field,
because the layout of a bit-field is implementation-defined and a read of a
volatile bit-field is not a single memory access.

`code/include/hal/sync.hpp` defines:

```cpp
namespace embedded::hal {

class CriticalSection {
 public:
  CriticalSection() noexcept;   // saves and masks the interrupt state
  ~CriticalSection() noexcept;  // restores the saved state
  CriticalSection(const CriticalSection&) = delete;
  CriticalSection& operator=(const CriticalSection&) = delete;
};

template <typename T, usize N>
class SpscRingBuffer {
 public:
  [[nodiscard]] bool push(const T& value) noexcept;
  [[nodiscard]] bool pop(T& value) noexcept;
  [[nodiscard]] constexpr usize capacity() const noexcept;
  [[nodiscard]] usize size() const noexcept;
};
}
```

`SpscRingBuffer` has exactly one producer and one consumer, a power-of-two
capacity, and acquire/release publication. It does not disable interrupts.

## 7. Boot and linker API

`code/include/boot/linker.hpp` and `code/include/boot/startup.hpp` define the
reset contract used by Chapter 1:

```cpp
namespace embedded::boot {

inline constexpr u32 kVectorAlignment = 128u;
inline constexpr usize kMaxVectorWords = 512u;

enum class BootError : u8 {
  none, data_size_mismatch, vector_size_mismatch,
  null_region, missing_hook, vector_too_large
};

struct DataRegion  { u32* destination; usize destination_words;
                     const u32* source; usize source_words; };
struct ZeroRegion  { u32* destination; usize words; };
struct VectorTable { u32* destination; usize destination_words;
                     const u32* source; usize source_words; };
struct BootConfig  { DataRegion data; ZeroRegion bss; VectorTable vector; };
struct BootReport  { u32 data_words; u32 bss_words; u32 vector_words; };
struct BootHooks   { void (*disable_interrupts)() noexcept;
                     void (*set_vector_table)(const void*) noexcept;
                     void (*enable_fpu)() noexcept;
                     void (*run_constructors)() noexcept;
                     void (*enable_interrupts)() noexcept; };

[[nodiscard]] Expected<BootReport, BootError>
run(const BootConfig& config, const BootHooks& hooks) noexcept;

constexpr u32 align_up(u32 value, u32 alignment) noexcept;
}
```

The reset handler must have interrupts masked before calling `run()`. `run()`
validates the complete descriptor before touching memory, disables interrupts
again defensively, copies `.data` and the vector table, clears `.bss`, publishes
`VTOR`, enables the FPU, runs the `.init_array` constructors, and only then
opens the interrupt gate. The function is `O(N)` in the bytes copied or cleared
and `O(1)` in auxiliary storage.

`ImageHeader` and `DualBankManager` are defined in `boot/` when Chapter 17 is
written. `IsoTpEngine` names the concrete ISO-TP engine owned by the bootloader;
its transport types are defined in `proto/isotp.hpp`.

## 8. CAN API

`code/include/can/` defines the bus types. The canonical names expose the
existing compact names as aliases, so a chapter may use the descriptive form:

```cpp
namespace embedded::can {

class Id;
struct Frame;
struct BitTiming;

using CanId = Id;
using CanFrame = Frame;
using BitTimingConfig = BitTiming;

// Introduced in Chapter 12 when the FDCAN driver is written:
class FdcanDriver;

}
```

`Id` is an 11-bit or 29-bit identifier; `valid()` rejects out-of-range and
reserved encodings. `Frame` owns a 64-byte payload array; `size()` derives the
valid byte count from `Dlc`. `Dlc::d12` … `Dlc::d64` are FD-only and
`Frame::valid()` rejects them in a classic frame. `BitTiming` carries the
prescaler, `tseg1`, `tseg2`, and `sjw`; `valid()` enforces the rules in Chapter
11. `FdcanDriver` is the only type allowed to write an FDCAN register block.

CAN identifiers are never called "addresses". A J1939 source address is an
8-bit node address inside the 29-bit identifier; that distinction is normative.

## 9. RTOS API

`code/include/rtos/` defines fixed-capacity kernel primitives. The FreeRTOS
binding uses the static creation functions only; the C++ wrappers never call
`pvPortMalloc`.

```cpp
namespace embedded::rtos {

using TaskId = u8;
inline constexpr TaskId kInvalidTask = 0xFFu;
using Priority = u8;  // numerically lower is more urgent (CMSIS convention)

enum class TaskState : u8 { dormant, ready, running, blocked, suspended };

template <usize StackWords> class StaticTask;
template <typename T, usize N> class StaticQueue;
class PriorityMutex;
class CanGatekeeper;

struct TaskControlBlock { /* fields locked in Chapter 7 */ };
template <usize Capacity> class Scheduler;
}
```

`StaticTask<N>` owns exactly `N` 32-bit stack words and a static TCB. The stack
is aligned to 8 bytes. `StaticQueue<T,N>` owns `N` slots and no heap. A
`PriorityMutex` implements the priority-inheritance protocol described in
Chapter 8 and documents its worst-case analysis. `CanGatekeeper` serializes
CAN transmit requests and owns the bus-off recovery policy described in
Chapter 13.

## 10. Protocol APIs

### 10.1 DBC and serialization

`proto/dbc.hpp` defines `Signal`, `ByteOrder`, `pack_raw`, `unpack_raw`, and
`decode`. DBC bit numbering is fixed:

- little-endian (Intel): the start bit is the least significant bit;
- big-endian (Motorola): the start bit is the most significant bit, and
  subsequent bits follow the sawtooth order across byte boundaries.

Scaling and offset use `physical = raw * scale + offset`; saturation is applied
to the physical value at the DBC minimum and maximum, never by wrapping a
fixed-point type accidentally.

### 10.2 SAE J1939

`proto::j1939` defines `Pgn`, `J1939Name`, `AddressClaimer`, and
`TransportProtocol`. A 29-bit identifier decomposes as priority (3 bits), EDP
(1), DP (1), PF (8), PS (8), and SA (8). A PDU1 PGN has PF < 240 and uses PS as
the destination address; a PDU2 PGN has PF ≥ 240 and PS is a group extension.
The namespace owns the NAME-to-address claim state machine and the BAM/
RTS-CTS transport protocol.

### 10.3 CANopen CiA 301

`proto::canopen` defines `OdEntry`, `ObjectDictionary`, `NmtState`, and
`PdoMapping`. The object dictionary is a fixed `constexpr` array sorted by
index/sub-index and searched with binary search. NMT states are `initialising`,
`pre-operational`, `operational`, and `stopped`. PDO mapping is validated at
configuration time; an out-of-range mapping is a rejected SDO write.

### 10.4 ISO-TP

`proto::isotp` defines the PCI types (SF, FF, CF, FC), the block size `BS`, the
minimum separation time `STmin`, and the reassembly state machine.
`boot::IsoTpEngine` is the bootloader's instantiation of that engine. ISO-TP
payloads are never copied into a dynamically sized buffer.

## 11. Mathematical notation

The following symbols have one meaning throughout the series. A chapter may
introduce a local symbol, but it must list it in that chapter's variable table
and must not reuse a locked symbol for a different quantity.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(f_{\text{CAN}}\) | CAN bit rate | bit/s |
| \(t_q\) | CAN time quantum | s |
| \(N_{\text{SYNC}}\) | synchronisation segment length | \(t_q\) |
| \(N_{\text{PROP}}\) | propagation segment length | \(t_q\) |
| \(N_{\text{PHASE1}}\) | phase buffer segment 1 length | \(t_q\) |
| \(N_{\text{PHASE2}}\) | phase buffer segment 2 length | \(t_q\) |
| \(\text{SJW}\) | synchronisation jump width | \(t_q\) |
| \(\Delta f\) | relative oscillator frequency tolerance | dimensionless |
| \(\text{TEC}\) | CAN transmit error counter | count |
| \(\text{REC}\) | CAN receive error counter | count |
| \(U_{\text{RMS}}\) | RMS voltage | V |
| \(R_i\) | input resistance | Ω |
| \(V_{\text{diff}}\) | differential bus voltage \(V_{\text{CAN\_H}}-V_{\text{CAN\_L}}\) | V |
| \(R_{\text{term}}\) | bus termination resistance | Ω |
| \(C_i\) | worst-case execution time of task \(i\) | s |
| \(T_i\) | release period of task \(i\) | s |
| \(D_i\) | relative deadline of task \(i\) | s |
| \(R_i\) | worst-case response time of task \(i\) | s |
| \(B_i\) | blocking time of task \(i\) | s |
| \(hp(i)\) | set of tasks with priority higher than \(i\) | set |
| \(P_i\) | priority of task \(i\) | rank |
| \(Q_{m.n}\) | fixed-point value with \(m\) integer and \(n\) fractional bits | dimensionless |

Rules:

- A displayed derivation uses `$$ ... $$` and is followed immediately by a
  variable and unit table. An equation without its symbols is incomplete.
- Units are written in SI form (`ms`, `µs`, `bit/s`, `Ω`, `V`, `KiB`); a
  dimensionless ratio is marked "1".
- Timing diagrams label the clock edge, the sample point, and the propagation
  direction. A CAN bit is drawn from left to right, with the sample point marked
  by `▼`.
- Register maps are Markdown tables with columns: bits, field, reset, access,
  description. They are not screenshots.
- Memory maps are byte-addressed; a gap is marked `reserved`, not left blank.
- State machines label every edge with `event / action`. A state with no exit is
  a fault.
- Complexity is stated per operation, with the input that drives `N`.
- Numerical examples state the clock, the prescaler, and the rounding rule.

## 12. Manuscript structure

Every chapter is 3,500–5,500 words of body prose, excluding code listings and
tables, and uses this order:

1. `## Chapter title`
2. `.chaptermeta` line: chapter number, volume, time, space.
3. Hook and `.designcard` or `.patterncard` core invariant.
4. **Learning Objectives**: 4–6 concrete outcomes.
5. `### The Problem`, with a named industrial failure.
6. `### The Solution`, stated as a mechanism and its invariant.
7. `### Theoretical Foundations`, first-principles silicon, bus, or kernel
   behaviour.
8. `### Mathematical Derivation`, step-by-step LaTeX plus the variable table.
9. `### Pattern Recognition`, a cue → mechanism table.
10. `### Implementation`, verified C++20 from `code/include` with footprint,
    complexity, and MISRA rationale.
11. `### Lab 1 — Guided`, `### Lab 2 — Independent`, `### Lab 3 — Challenge`.
12. `### Common Pitfalls`, 3–4 `.pitfall` callouts with root cause and fix.
13. `### Chapter Summary` and `### Exercises`, exactly five rigorous problems.
14. `### Connections`.

Every chapter has at least one timing, state, or memory diagram; at least one
register or layout table; at least one complete, compiled C++ listing; and a
worked solution for every exercise in Appendix C. A stub carries `.draftnote`;
a written chapter removes it. The scaffold generator must not overwrite a
chapter without `.draftnote`.

## 13. Build and verification contract

The commands below are normative. A chapter is not finished until both pass.

```bash
g++ -std=c++20 -Wall -Wextra -Werror -pedantic -Wconversion \
    -Wsign-conversion -Wshadow -Wundef -fno-exceptions -fno-rtti \
    -Icode/include -Icode/tests code/tests/test_<subject>.cpp -o /tmp/test_<subject>
/tmp/test_<subject>

make verify-code
make check-links
```

`make verify-code` configures `code/` with CMake, compiles every host test with
the warning set above, and runs CTest. The library headers are header-only:
there is no `.cpp` runtime, no hidden translation unit, and no link-time
allocation. `-fno-exceptions -fno-rtti` are not aspirations; they are compile
flags and the tests must pass with them.

A chapter's core invariant must be a test in `code/tests/` that fails when the
invariant is broken. A listing pasted into a chapter must match the tested
header or test body. No `// TODO`, no `...`, no pseudo-code in a production
listing.

The PDF, EPUB, and cover pipelines are mechanical and are defined by
`build.sh`, `book/contents.txt`, and `book/metadata.yaml`. The build must not
edit a source file in `dist/`.
## 14. Chapter implementation registry

The chapter wave is parallel, so every chapter has a reserved header, test, and
primary symbol set. A header may add helpers, but the reserved names below are
its public entry points, and no other chapter header may define them. The
solution file is the staging document that Phase 3 merges into Appendix C.

| Ch | Chapter file | Header | Host test | Primary symbols | Solutions |
|:--|:--|:--|:--|:--|:--|
| 1 | `volume-1-bare-metal/ch01-boot-sequence-linker.md` | `boot/linker.hpp`, `boot/startup.hpp` | `test_boot_sequence` | `BootConfig`, `BootReport`, `run()` | `sol-ch01.md` |
| 2 | `volume-1-bare-metal/ch02-zero-overhead-cpp20.md` | `hal/ch02_mmio_patterns.hpp` | `test_ch02` | `PolicyRegister`, `RegisterMap`, `ConstexprTable`, `PlacementBuffer` | `sol-ch02.md` |
| 3 | `volume-1-bare-metal/ch03-exceptions-nvic-latency.md` | `hal/ch03_nvic_fault.hpp` | `test_ch03` | `Nvic`, `PriorityGroup`, `ExceptionFrame`, `FaultDecoder`, `IrqGuard` | `sol-ch03.md` |
| 4 | `volume-1-bare-metal/ch04-dma-memory-ordering.md` | `hal/ch04_dma_spsc.hpp` | `test_ch04` | `DmaDescriptor`, `DmaChannel`, `DoubleBuffer`, `OrderingBarrier` | `sol-ch04.md` |
| 5 | `volume-1-bare-metal/ch05-timers-field-io-pid.md` | `hal/ch05_pwm_pid.hpp` | `test_ch05` | `PwmTimer`, `DeadTime`, `PidController`, `FixedQ`, `FieldInput` | `sol-ch05.md` |
| 6 | `volume-1-bare-metal/ch06-bare-metal-patterns-wdt.md` | `hal/ch06_hfsm_wdt.hpp` | `test_ch06` | `Hfsm`, `WatchdogWindow`, `ProgressBitmap`, `FaultLog` | `sol-ch06.md` |
| 7 | `volume-2-rtos-safety/ch07-kernel-context-switch.md` | `rtos/ch07_mini_kernel.hpp` | `test_ch07` | `ContextFrame`, `MiniTcb`, `MiniKernel`, `SchedulerLists` | `sol-ch07.md` |
| 8 | `volume-2-rtos-safety/ch08-scheduling-wcet-rta.md` | `rtos/ch08_rta_profiler.hpp` | `test_ch08` | `RtaTask`, `RtaAnalysis`, `WcetProfiler`, `PriorityCeilingMutex` | `sol-ch08.md` |
| 9 | `volume-2-rtos-safety/ch09-sync-zero-copy-pools.md` | `rtos/ch09_zero_copy_pool.hpp` | `test_ch09` | `BlockPool`, `ZeroCopyQueue`, `PriorityMutex` | `sol-ch09.md` |
| 10 | `volume-2-rtos-safety/ch10-functional-safety-misra.md` | `rtos/ch10_safety_supervisor.hpp` | `test_ch10` | `SafetyState`, `SafetySupervisor`, `PlausibilityVoter`, `SafetyClaim` | `sol-ch10.md` |
| 11 | `volume-3-can-protocols/ch11-can-physical-bit-timing.md` | `can/ch11_bit_timing_calc.hpp` | `test_ch11` | `BitTimingSolution`, `BitTimingCalculator`, `BusTopology` | `sol-ch11.md` |
| 12 | `volume-3-can-protocols/ch12-can-fd-mcan-controller.md` | `can/ch12_fdcan_driver.hpp` | `test_ch12` | `FdcanConfig`, `FdcanDriver`, `MessageRam`, `AcceptanceFilter` | `sol-ch12.md` |
| 13 | `volume-3-can-protocols/ch13-fault-confinement-gatekeeper.md` | `can/ch13_busoff_gatekeeper.hpp` | `test_ch13` | `BusOffManager`, `TxMailbox`, `CanGatekeeper` | `sol-ch13.md` |
| 14 | `volume-3-can-protocols/ch14-dbc-serialization-codegen.md` | `can/ch14_dbc_codec.hpp` | `test_ch14` | `DbcSignal`, `SignalCodec`, `DbcDatabase` | `sol-ch14.md` |
| 15 | `volume-3-can-protocols/ch15-sae-j1939-stack.md` | `proto/ch15_j1939_stack.hpp` | `test_ch15` | `AddressClaimer`, `TransportProtocol`, `J1939Stack`, `DmMessage` | `sol-ch15.md` |
| 16 | `volume-3-can-protocols/ch16-canopen-cia301.md` | `proto/ch16_canopen_stack.hpp` | `test_ch16` | `ObjectDictionary`, `NmtController`, `PdoServer`, `SdoServer` | `sol-ch16.md` |
| 17 | `volume-3-can-protocols/ch17-isotp-secure-bootloader.md` | `boot/ch17_isotp_bootloader.hpp` | `test_ch17` | `IsoTpEngine`, `ImageHeader`, `DualBankManager`, `SecureBootloader` | `sol-ch17.md` |

`can/ch17_isotp_bootloader.hpp` is a one-line compatibility header that includes
the `boot/` implementation; it exists because early drafts named the path
`can/ch17_isotp_bootloader.hpp`, and the dependency rule still places image
verification under `embedded::boot`.

## 15. Shared base headers

The following headers are locked before the parallel chapter wave. A chapter may
include them and may not edit them. A needed change is reported to the
orchestrator and made once, with a full rebuild.

| Header | Locked contract |
|:--|:--|
| `embedded/types.hpp` | scalar aliases `u8`…`i64`, `usize` |
| `embedded/expected.hpp` | `Expected<T,E>`, `Unexpected<E>`, `unexpected()` |
| `hal/register.hpp` | `Register`, `Field`, `Access`, `bit`, `mask`, `field_value` |
| `hal/mmio.hpp` | `write_masked`, `set_bits`, `clear_bits`, `all_set`, `any_set` |
| `hal/sync.hpp` | `CriticalSection`, `SpscRingBuffer<T,N>` |
| `rtos/scheduler.hpp` | `TaskId`, `Priority`, `TaskState`, `TaskControlBlock`, `Scheduler<N>` |
| `rtos/static_rtos.hpp` | `StaticTask<N>`, `StaticQueue<T,N>` |
| `can/id.hpp`, `can/frame.hpp` | `Id`/`CanId`, `Dlc`, `Frame`/`CanFrame`, `kMaxPayload` |
| `can/bit_timing.hpp` | `BitTiming`/`BitTimingConfig`, `make_bit_timing` |
| `can/can_types.hpp` | aggregator for the three CAN headers |
| `proto/dbc.hpp` | `Signal`, `ByteOrder`, `pack_raw`, `unpack_raw`, `decode` |
| `proto/j1939.hpp`, `proto/j1939_types.hpp` | `Pgn`, `Packet`, identifier decomposition, address constants |
| `proto/canopen_types.hpp` | `OdEntry`, `NmtState`, `PdoMapping`, `NmtCommand` |
| `proto/isotp.hpp`, `boot/isotp_types.hpp` | PCI types, `FlowStatus`, `FlowControl`, `st_min_microseconds` |
| `boot/linker.hpp`, `boot/startup.hpp` | boot regions, hooks, `run()` |

A chapter header is self-contained: it compiles when it is the only project
header included, it includes every dependency it uses, and it adds no global
state other than `inline constexpr` constants. A Phase 3 translation unit
includes every chapter header at once; a duplicate definition is a release
blocker, not a warning.
