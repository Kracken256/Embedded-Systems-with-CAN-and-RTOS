# SPEC.md — locked names, types, and terminology

This document is the contract between the manuscript and the code. If a
chapter uses a name that is not defined here or in `code/include/`, either the
chapter or this document is wrong. Changes require a deliberate update to both.

## 1. Book identity

| Item | Value |
|:--|:--|
| Title | *Embedded Systems with CAN and RTOS* |
| Subtitle | A Practical Guide to Real-Time Firmware, CAN Networking, and Concurrent System Design |
| Author | Wesley Jones |
| Edition | First Edition, 2026 |
| Interior | 8 × 10 in, 10 pt body, white paper |
| Language | C++20 (freestanding subset) |
| Volumes | I Bare Metal Foundations, II RTOS Safety, III CAN Protocols |
| Chapters | 17, numbered continuously across the volumes |
| Appendices | A Cortex-M registers, B STM32 FDCAN map, C solutions manual |

Volume ranges are fixed: Volume I is Chapters 1–6, Volume II is Chapters 7–10,
Volume III is Chapters 11–17. There are no sub-parts inside a volume.

## 2. Terminology

These terms have exactly one meaning in the book. Do not use a synonym where
the locked term applies.

| Term | Meaning |
|:--|:--|
| **Frame** | The unit transmitted on the CAN bus: identifier, control bits, payload, CRC, acknowledge. |
| **Message** | The semantic payload carried by one or more frames (J1939 TP, ISO-TP). |
| **Signal** | A named field inside a frame payload, defined by a DBC entry. |
| **PGN / SPN** | J1939 parameter group number / suspect parameter number. |
| **PDO / SDO** | CANopen process data object / service data object. |
| **Task** | A schedulable entity with a priority, a period, and a worst-case execution time. |
| **ISR** | The handler that runs in exception context; it never blocks and never allocates. |
| **Deadline** | The instant by which a task must complete, measured from its release. |
| **Response time** | Completion instant minus release instant, including interference and blocking. |
| **WCET** | Worst-case execution time of a task on the target, not an average. |
| **Jitter** | Difference between the worst and the best response time. |
| **Ownership** | The single agent (CPU, DMA, producer, consumer) allowed to access a buffer at a given time. |
| **Barrier** | A compiler or memory ordering constraint that makes ownership transfer visible in a defined order. |
| **Volatile** | A compiler constraint for memory-mapped access. It is not synchronization and it is not a memory barrier. |
| **Safe state** | The state a system enters when a fault is detected; defined by the hazard analysis, not by the code. |
| **Bus-off** | The CAN controller state in which the node has removed itself after TEC > 255. |
| **TEC / REC** | Transmit / receive error counter. |
| **Sample point** | The position inside a bit time at which the bus level is sampled. |
| **BRS** | Bit-rate switch: the CAN FD bit that starts the data phase. |

CAN FD is written with a space; the controller is written `M_CAN` (the Bosch
IP) or `FDCAN` (the STM32 peripheral). Classic CAN is never called "CAN 2.0A/B"
unless the frame format is the subject.

## 3. Namespaces

```
embedded::hal      memory-mapped registers, clock, interrupt control
embedded::rtos     tasks, scheduler, synchronization
embedded::can      identifiers, frames, timing, controller model
embedded::proto    DBC, J1939, CANopen, ISO-TP
embedded::         fixed-width aliases and small vocabulary types
```

Rules:

- Nothing in `embedded::can` includes a header from `embedded::proto`, and
  nothing in `embedded::hal` includes `embedded::rtos`. Dependencies point
  downward: `proto → can → hal`, `rtos → hal`.
- No nested namespace deeper than two levels below `embedded`.
- No namespace alias in a public header; use the full name in prose.

## 4. Scalar vocabulary

Defined in `code/include/embedded/types.hpp`:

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

The aliases are used everywhere; `uint32_t` and `unsigned` are not used in new
code. Booleans are `bool`; flags in registers are `u32` masks, not bit-fields.

## 5. HAL register API

Defined in `code/include/hal/register.hpp`. This is the only place allowed to
cast an integer to a pointer.

```cpp
namespace embedded::hal {

enum class Access : u8 { read_only, write_only, read_write };

template <std::uintptr_t Address, u32 Width, Access A = Access::read_write>
class Register;

template <typename RegisterType, u32 Mask, u8 Shift = 0>
class Field;

template <std::uintptr_t Address>
using mmio32 = Register<Address, 4, Access::read_write>;

template <std::uintptr_t Address>
using ro32 = Register<Address, 4, Access::read_only>;

template <std::uintptr_t Address>
using wo32 = Register<Address, 4, Access::write_only>;

constexpr u32 bit(u8 index) noexcept;
template <u32 Width> constexpr u32 mask() noexcept;
constexpr u32 field_value(u32 raw, u32 mask, u8 shift) noexcept;

}
```

`Register<Address, Width, Access>` provides:

```cpp
using Value = /* u8, u16, or u32, selected by Width */;
static constexpr std::uintptr_t address = Address;
static constexpr u32 width = Width;
static constexpr Access access = A;
static Value read() noexcept;          // ill-formed for write_only
static void write(Value value) noexcept; // ill-formed for read_only
```

`Field<RegisterType, Mask, Shift>` provides:

```cpp
using value_type = typename RegisterType::Value;
static value_type get() noexcept;      // ill-formed for write_only
static void set(value_type value) noexcept; // read-modify-write
```

A chapter writes `hal::mmio32<0x40021000>::write(...)`, not
`*reinterpret_cast<volatile u32*>(0x40021000)`. A field writes
`hal::Field<hal::mmio32<0x40021000>, 0x3u, 0>::set(2u)`.

## 6. CAN types

Defined in `code/include/can/`.

```cpp
namespace embedded::can {

class Id {
 public:
  static constexpr Id standard(u16 raw) noexcept;   // 11-bit
  static constexpr Id extended(u32 raw) noexcept;   // 29-bit
  constexpr bool valid() const noexcept;
  constexpr bool is_extended() const noexcept;
  constexpr u32 raw() const noexcept;
};

enum class Dlc : u8 {
  d0 = 0, d1, d2, d3, d4, d5, d6, d7, d8,
  d12 = 9, d16 = 10, d20 = 11, d24 = 12, d32 = 13, d48 = 14, d64 = 15
};

constexpr u8 payload_size(Dlc dlc) noexcept;
constexpr bool is_fd_size(Dlc dlc) noexcept;

struct Frame {
  Id id{};
  Dlc dlc{Dlc::d0};
  bool fd{false};
  bool brs{false};
  bool esi{false};
  bool rtr{false};
  std::array<std::byte, 64> data{};

  constexpr u8 size() const noexcept;
  constexpr std::byte* bytes() noexcept;
  constexpr const std::byte* bytes() const noexcept;
  constexpr bool valid() const noexcept;
};

struct BitTiming {
  u32 clock_hz{0};
  u32 bit_rate_hz{0};
  u16 prescaler{0};
  u16 tseg1{0};
  u16 tseg2{0};
  u16 sjw{0};

  constexpr u32 bit_rate() const noexcept;
  constexpr u32 sample_point_permille() const noexcept;
  constexpr bool valid() const noexcept;
};

constexpr BitTiming make_bit_timing(u32 clock_hz, u32 bit_rate_hz) noexcept;

}
```

`Dlc::d12` … `Dlc::d64` are CAN FD only. `Frame::valid()` rejects those codes
when `fd` is false. `BitTiming::valid()` requires a prescaler of at least 1, at
least one time quantum in each phase segment, `sjw <= tseg2`, and a total bit
time of at most 25 time quanta.

## 7. RTOS types

Defined in `code/include/rtos/`.

```cpp
namespace embedded::rtos {

using TaskId = u8;
inline constexpr TaskId kInvalidTask = 0xFFu;
using Priority = u8; // numerically lower is more urgent (CMSIS convention)

enum class TaskState : u8 { dormant, ready, running, blocked, suspended };

struct TaskControlBlock {
  const char* name;
  Priority priority;
  TaskState state;
  u32 period_ticks;
  u32 remaining_ticks;
  u32 releases;
  u32 deadline_misses;
};

template <usize Capacity>
class Scheduler;

}
```

`Scheduler<Capacity>` provides `add_task(name, priority, period)`,
`highest_ready()`, `dispatch()`, `complete(id)`, `tick()`, `task(id)`, and
`size()`. The scheduler is a fixed-capacity, statically allocated model; it does
not allocate and it does not depend on a particular kernel.

## 8. Protocol types

Defined in `code/include/proto/`.

```cpp
namespace embedded::proto::dbc {

enum class ByteOrder : u8 { little_endian, big_endian };

struct Signal {
  const char* name;
  u8 start_bit;
  u8 length;
  ByteOrder order;
  double scale;
  double offset;
  double minimum;
  double maximum;
  const char* unit;

  constexpr bool valid() const noexcept;
};

constexpr u64 pack_raw(const Signal& signal, u64 value) noexcept;
constexpr u64 unpack_raw(const Signal& signal,
                         const std::array<std::byte, 8>& payload) noexcept;
constexpr double decode(const Signal& signal, u64 raw) noexcept;

}
```

`pack_raw` and `unpack_raw` operate on the raw (unscaled) signal value and use
DBC bit numbering: little-endian start bit is the least significant bit;
big-endian start bit is the most significant bit and subsequent bits follow the
Motorola sawtooth order. `decode` applies scale and offset.

J1939 and ISO-TP names are introduced in their chapters and must follow the
same pattern: a value type, a `constexpr` parser, and a host-side test.

## 9. File and symbol naming

- Headers: lowercase with underscores, e.g. `bit_timing.hpp`.
- Types: `PascalCase`; functions and methods: `snake_case`; constants:
  `kPascalCase` (`kInvalidTask`, `kMaxPayload`); data members: `snake_case_`
  with a trailing underscore only in classes with behaviour.
- Macros are not introduced. The only preprocessor use is include guards
  (`#pragma once`) and conditional compilation of platform headers.
- Chapter files: `chNN-kebab-case.md`; appendix files: `app-X-kebab-case.md`;
  volume openers: `00-front-matter.md`.
- Test files: `test_<subject>.cpp`, one executable per subject.

## 10. Manuscript structure

Every chapter has, in this order:

1. `## Chapter title`
2. `.chaptermeta` line: chapter number, volume, time, space.
3. Hook and `.designcard` core invariant.
4. `### The Problem`, with a named problem.
5. `### The Solution`.
6. `### Pattern Recognition` table (cue → mechanism).
7. `### Implementation` with C++20 that compiles against `code/include`.
8. `### Lab 1 — Guided`, `### Lab 2 — Independent`,
   `### Lab 3 — Challenge`.
9. `### Common Pitfalls` with a `.pitfall` callout.
10. `### Exercises` and `### Connections`.

The generated stubs in the volume directories are the authority for the exact
headings. Appendices are reference material and do not use the lab ladder.

## 11. Build contract

- `./build.sh pdf` reads `book/contents.txt`, concatenates the body, renders
  Markdown front matter, and invokes Pandoc with `book/book-template.tex`,
  `book/styles/preamble.tex`, the four Lua filters, and the highlight theme.
- `./build.sh cover` writes the KDP wrap, the ebook cover, the title motif, and
  one motif per volume (`part-01-bare-metal`, `part-02-rtos-safety`,
  `part-03-can-protocols`).
- `make verify-code` configures `code/` with CMake, builds the headers and the
  tests, and runs CTest.
- `make check-links` verifies every relative Markdown link resolves.
- `book/config.env` is the only place trim size, paper, body size, and default
  mode are set. `book/metadata.yaml` is the only place title, author, and ISBN
  are set.