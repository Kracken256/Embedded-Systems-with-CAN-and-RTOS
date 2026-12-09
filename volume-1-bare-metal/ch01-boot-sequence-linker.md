## Boot Sequence & Linker Scripts

::: {.chaptermeta}
Chapter 1 of 17 · Volume I · Time O(1) boot · Space O(1) ROM
:::

::: {.draftnote}
Scaffold: the chapter card, the invariant, and the lab ladder are in place. The
prose, the worked examples, and the C++20 implementation notes are still to be
written.
:::

::: {.patterncard title="Core invariant"}
The boot sequence is a contract between the linker script and the reset handler: every symbol the startup code reads is an address the linker resolved, and every initialization runs before the first C++ constructor.
:::

### Introduction

Before `main()` runs, the reset handler must copy `.data`, clear `.bss`, initialize the FPU, and hand the application a memory map that matches the linker script exactly.

This chapter is a self-contained entry in the *Bare Metal Foundations* volume. It
states the problem, the invariant that solves it, and the three labs that turn
the invariant into working firmware.

### The Problem

#### Problem — boot sequence and linker scripts

A firmware image boots on the evaluation board but not on the production board, because the production linker script places the vector table in a different flash bank.

### The Solution

Make the linker script the single source of addresses; the startup code reads only linker-defined symbols and copies the vector table to the runtime location.

### Pattern Recognition

| Cue in the statement | What it points at |
|:---|:---|
| reset vector | Boot Sequence & Linker Scripts |
| vector table | Boot Sequence & Linker Scripts |
| section placement | Boot Sequence & Linker Scripts |
| startup code | Boot Sequence & Linker Scripts |

### Implementation

```cpp
// C++20 skeleton — header-only, no exceptions, no RTTI.
// The concrete types live in code/include; this block is the shape of the
// implementation the chapter will fill in.
namespace embedded::boot_sequence_and_linker_scripts {

struct Config {
  static constexpr std::uint32_t kBase = 0x40000000u;
};

template <typename Derived>
class Facade {
 public:
  constexpr void step() noexcept { static_cast<Derived*>(this)->step_impl(); }
};

}  // namespace embedded::boot_sequence_and_linker_scripts
```

### Lab 1 — Guided: Trace the reset vector on Cortex-M

Walk through the smallest example that exercises the invariant. Write down the
state before and after the operation, then compile the skeleton and inspect the
generated code.

### Lab 2 — Independent: Split a linker script by memory region

Extend the skeleton with the real peripheral or protocol data. Keep the
invariant visible in the type system and add a host-side test that fails when
the invariant is broken.

### Lab 3 — Challenge: Add a boot-time self-test

Remove the safety net: run the same scenario with interrupts enabled, a
different clock, and a fault injected at the least convenient point. Document
the detection mechanism and the safe response.

### Common Pitfalls

::: {.pitfall title="Pitfall"}
Assuming `.bss` is zeroed by hardware and forgetting to copy `.data` before the first constructor runs.
:::

### Exercises

1. Map the sections of a minimal image.
2. Write a linker script with two flash banks.
3. Measure the reset-to-main latency.

### Connections

This chapter belongs to Volume I — Bare Metal Foundations. Read the volume
opener first for the shared vocabulary, then follow the neighbouring chapters
for the mechanisms this one assumes. Appendix A holds register maps; Appendix C
holds the worked solutions.
