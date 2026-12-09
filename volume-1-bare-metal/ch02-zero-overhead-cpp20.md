## Zero-Overhead C++20

::: {.chaptermeta}
Chapter 2 of 17 · Volume I · Time O(1) compile-time · Space O(1) ROM
:::

::: {.draftnote}
Scaffold: the chapter card, the invariant, and the lab ladder are in place. The
prose, the worked examples, and the C++20 implementation notes are still to be
written.
:::

::: {.patterncard title="Core invariant"}
A C++ abstraction is zero-overhead when every language feature used maps to a machine instruction the C version would also need, and no runtime support is emitted.
:::

### Introduction

C++20 can express registers, state machines, and protocols without a runtime: `constexpr`, templates, concepts, and RAII compile down to the same instructions the C version emits.

This chapter is a self-contained entry in the *Bare Metal Foundations* volume. It
states the problem, the invariant that solves it, and the three labs that turn
the invariant into working firmware.

### The Problem

#### Problem — zero overhead c 20

A driver written with virtual functions and exceptions pulls in a runtime that does not fit the 32 KB flash part.

### The Solution

Replace dynamic dispatch with CRTP or function pointers, replace exceptions with expected-like return values, and verify the object dump for helper symbols.

### Pattern Recognition

| Cue in the statement | What it points at |
|:---|:---|
| constexpr | Zero-Overhead C++20 |
| concepts | Zero-Overhead C++20 |
| RAII | Zero-Overhead C++20 |
| no RTTI | Zero-Overhead C++20 |
| placement new | Zero-Overhead C++20 |

### Implementation

```cpp
// C++20 skeleton — header-only, no exceptions, no RTTI.
// The concrete types live in code/include; this block is the shape of the
// implementation the chapter will fill in.
namespace embedded::zero_overhead_c_20 {

struct Config {
  static constexpr std::uint32_t kBase = 0x40000000u;
};

template <typename Derived>
class Facade {
 public:
  constexpr void step() noexcept { static_cast<Derived*>(this)->step_impl(); }
};

}  // namespace embedded::zero_overhead_c_20
```

### Lab 1 — Guided: Compile a constexpr register map

Walk through the smallest example that exercises the invariant. Write down the
state before and after the operation, then compile the skeleton and inspect the
generated code.

### Lab 2 — Independent: Replace a virtual interface with a CRTP

Extend the skeleton with the real peripheral or protocol data. Keep the
invariant visible in the type system and add a host-side test that fails when
the invariant is broken.

### Lab 3 — Challenge: Audit a binary for runtime helpers

Remove the safety net: run the same scenario with interrupts enabled, a
different clock, and a fault injected at the least convenient point. Document
the detection mechanism and the safe response.

### Common Pitfalls

::: {.pitfall title="Pitfall"}
Using `std::function` or `std::shared_ptr` in an interrupt path and calling the result zero-overhead.
:::

### Exercises

1. Write a `constexpr` bit-field descriptor.
2. Build a CRTP register facade.
3. Prove the absence of runtime helpers with `nm`.

### Connections

This chapter belongs to Volume I — Bare Metal Foundations. Read the volume
opener first for the shared vocabulary, then follow the neighbouring chapters
for the mechanisms this one assumes. Appendix A holds register maps; Appendix C
holds the worked solutions.
