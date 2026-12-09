#pragma once
// ---------------------------------------------------------------------------
//  Linker script vocabulary for the boot sequence.
//
//  The linker script is the single source of truth for the memory map. The
//  startup code receives three kinds of regions from it:
//
//    .data      initialized writable data, loaded from flash (LMA) and run
//               from RAM (VMA)
//    .bss       zero-initialized writable data, occupying RAM only
//    .vectors   the exception vector table, copied to a VTOR-aligned address
//
//  The structures below are pointer-typed and therefore host-testable. On the
//  target they are initialized from linker-defined symbols in a platform
//  adapter; no integer-to-pointer cast is allowed in this header.
//
//  MISRA C++:2023 intent: no dynamic storage, no virtual dispatch, explicit
//  conversions, and no magic numbers with semantic meaning.
// ---------------------------------------------------------------------------

#include "embedded/types.hpp"

namespace embedded::boot {

// VTOR has bits [6:0] reserved on ARMv7-M: a vector table must be at least
// 128-byte aligned. STM32G4 uses a 512-byte table and a 512-byte boundary is
// also the conservative cache-line-safe choice.
inline constexpr u32 kVectorAlignment = 128u;
inline constexpr usize kMaxVectorWords = 512u;  // 2 KiB at most

enum class BootError : u8 {
  none = 0,
  data_size_mismatch,
  vector_size_mismatch,
  vector_too_small,
  null_region,
  missing_hook,
  vector_too_large,
};

struct DataRegion {
  u32* destination;
  usize destination_words;
  const u32* source;
  usize source_words;
};

struct ZeroRegion {
  u32* destination;
  usize words;
};

struct VectorTable {
  u32* destination;
  usize destination_words;
  const u32* source;
  usize source_words;
};

struct BootConfig {
  DataRegion data;
  ZeroRegion bss;
  VectorTable vector;
};

// The result carries the exact work performed, not an estimate. The fields are
// useful in a boot self-test: a successful boot must have copied every word of
// .data, cleared every word of .bss, and copied the complete vector table.
struct BootReport {
  u32 data_words;
  u32 bss_words;
  u32 vector_words;
};

// Platform hooks. On the target the reset handler supplies these functions;
// the host test supplies recording stubs. A null function pointer is a valid
// reason to refuse boot, never a reason to dereference it.
struct BootHooks {
  void (*disable_interrupts)() noexcept;
  void (*set_vector_table)(const void* address) noexcept;
  void (*enable_fpu)() noexcept;
  void (*run_constructors)() noexcept;
  void (*enable_interrupts)() noexcept;
};

// Alignment helper for linker-script constants. The caller must pass a power
// of two. It is constexpr so the memory map can be checked at compile time.
[[nodiscard]] constexpr u32 align_up(u32 value, u32 alignment) noexcept {
  return (value + (alignment - 1u)) & ~(alignment - 1u);
}

}  // namespace embedded::boot