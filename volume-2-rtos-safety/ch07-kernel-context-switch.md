## Kernel Context Switch

::: {.chaptermeta}
Chapter 7 of 17 · Volume II · Time O(1) switch · Space O(1) stack frame
:::

::: {.draftnote}
Scaffold: the chapter card, the invariant, and the lab ladder are in place. The
prose, the worked examples, and the C++20 implementation notes are still to be
written.
:::

::: {.patterncard title="Core invariant"}
A context switch is a change of the stack pointer plus the saved register set; the kernel's job is to make that change atomic with respect to scheduling and interrupts.
:::

### Introduction

A context switch saves the current stack pointer and register set, then loads another. The kernel must make that change atomic with respect to scheduling and interrupts.

This chapter is a self-contained entry in the *RTOS Safety* volume. It
states the problem, the invariant that solves it, and the three labs that turn
the invariant into working firmware.

### The Problem

#### Problem — kernel context switch

A context switch corrupts the FPU state because the lazy stacking policy is disabled but the switch routine does not save the extended frame.

### The Solution

Enable lazy FPU stacking or save the extended frame in the switch path; verify the stack alignment and the EXC_RETURN value.

### Pattern Recognition

| Cue in the statement | What it points at |
|:---|:---|
| PendSV | Kernel Context Switch |
| stack frame | Kernel Context Switch |
| critical section | Kernel Context Switch |
| context switch | Kernel Context Switch |

### Implementation

```cpp
// C++20 skeleton — header-only, no exceptions, no RTTI.
// The concrete types live in code/include; this block is the shape of the
// implementation the chapter will fill in.
namespace embedded::kernel_context_switch {

struct Config {
  static constexpr std::uint32_t kBase = 0x40000000u;
};

template <typename Derived>
class Facade {
 public:
  constexpr void step() noexcept { static_cast<Derived*>(this)->step_impl(); }
};

}  // namespace embedded::kernel_context_switch
```

### Lab 1 — Guided: Trace PendSV on Cortex-M

Walk through the smallest example that exercises the invariant. Write down the
state before and after the operation, then compile the skeleton and inspect the
generated code.

### Lab 2 — Independent: Measure switch cost

Extend the skeleton with the real peripheral or protocol data. Keep the
invariant visible in the type system and add a host-side test that fails when
the invariant is broken.

### Lab 3 — Challenge: Add a stack overflow check

Remove the safety net: run the same scenario with interrupts enabled, a
different clock, and a fault injected at the least convenient point. Document
the detection mechanism and the safe response.

### Common Pitfalls

::: {.pitfall title="Pitfall"}
Switching context inside an interrupt without masking the highest-priority exception.
:::

### Exercises

1. Trace a PendSV switch.
2. Measure the switch in cycles.
3. Paint the stack with a canary.

### Connections

This chapter belongs to Volume II — RTOS Safety. Read the volume
opener first for the shared vocabulary, then follow the neighbouring chapters
for the mechanisms this one assumes. Appendix A holds register maps; Appendix C
holds the worked solutions.
