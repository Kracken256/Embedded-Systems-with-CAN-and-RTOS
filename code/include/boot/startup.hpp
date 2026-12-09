#pragma once
// ---------------------------------------------------------------------------
//  Boot sequence.
//
//  The reset handler calls run() exactly once; run masks interrupts before
//  touching memory. The function validates the linker contract, copies .data
//  from its load address to its run address, clears .bss, copies and publishes
//  the vector table, enables the FPU, runs the C++ constructors, and finally
//  opens the interrupt gate.
//
//  The code is header-only, has no exceptions, no RTTI, no dynamic allocation,
//  and no hidden recursion through memcpy or memset in the interrupt path.
//
//  MISRA C++:2023 intent: explicit conversions, no implicit narrowing, no
//  pointer arithmetic beyond array bounds, no virtual dispatch. The only
//  pointer arithmetic is over the arrays whose bounds come from the linker.
// ---------------------------------------------------------------------------

#include "boot/linker.hpp"
#include "embedded/expected.hpp"

namespace embedded::boot {

namespace detail {

inline void copy_words(u32* destination,
                       const u32* source,
                       usize words) noexcept {
  for (usize i = 0; i < words; ++i) {
    destination[i] = source[i];
  }
}

inline void clear_words(u32* destination, usize words) noexcept {
  for (usize i = 0; i < words; ++i) {
    destination[i] = 0u;
  }
}

}  // namespace detail

// Precondition: the reset handler has established a stack, the linker script
// has placed every region, and the platform hooks are valid function pointers.
// A null hook is rejected, never called.
[[nodiscard]] inline Expected<BootReport, BootError> run(
    const BootConfig& config,
    const BootHooks& hooks) noexcept {
  if (hooks.disable_interrupts == nullptr ||
      hooks.set_vector_table == nullptr ||
      hooks.enable_fpu == nullptr ||
      hooks.run_constructors == nullptr ||
      hooks.enable_interrupts == nullptr) {
    return unexpected(BootError::missing_hook);
  }

  if (config.data.destination_words != config.data.source_words) {
    return unexpected(BootError::data_size_mismatch);
  }

  if (config.vector.destination_words != config.vector.source_words) {
    return unexpected(BootError::vector_size_mismatch);
  }

  if (config.vector.destination_words < 2u) {
    return unexpected(BootError::vector_too_small);
  }

  if (config.data.destination_words != 0u &&
      (config.data.destination == nullptr || config.data.source == nullptr)) {
    return unexpected(BootError::null_region);
  }

  if (config.bss.words != 0u && config.bss.destination == nullptr) {
    return unexpected(BootError::null_region);
  }

  if (config.vector.destination_words != 0u &&
      (config.vector.destination == nullptr || config.vector.source == nullptr)) {
    return unexpected(BootError::null_region);
  }

  if (config.vector.destination_words > kMaxVectorWords) {
    return unexpected(BootError::vector_too_large);
  }

  hooks.disable_interrupts();

  detail::copy_words(config.data.destination, config.data.source,
                     config.data.destination_words);
  detail::clear_words(config.bss.destination, config.bss.words);
  detail::copy_words(config.vector.destination, config.vector.source,
                     config.vector.destination_words);

  hooks.set_vector_table(config.vector.destination);
  hooks.enable_fpu();
  hooks.run_constructors();
  hooks.enable_interrupts();

  return BootReport{static_cast<u32>(config.data.destination_words),
                    static_cast<u32>(config.bss.words),
                    static_cast<u32>(config.vector.destination_words)};
}

}  // namespace embedded::boot