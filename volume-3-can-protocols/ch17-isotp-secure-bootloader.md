## ISO-TP, Secure Bootloader

::: {.chaptermeta}
Chapter 17 of 17 · Volume III · Time O(N) transfer · Space O(1) page buffer
:::

::: {.draftnote}
Scaffold: the chapter card, the invariant, and the lab ladder are in place. The
prose, the worked examples, and the C++20 implementation notes are still to be
written.
:::

::: {.patterncard title="Core invariant"}
A secure bootloader is a chain of trust from ROM to application; each stage verifies the next before transferring control, and ISO-TP carries the update in segmented frames.
:::

### Introduction

A secure bootloader is a chain of trust from ROM to application. ISO-TP carries the update in segmented frames, and each stage verifies the next before transferring control.

This chapter is a self-contained entry in the *CAN Protocols* volume. It
states the problem, the invariant that solves it, and the three labs that turn
the invariant into working firmware.

### The Problem

#### Problem — iso tp secure bootloader

A bootloader accepts a firmware image that passes the transport check but has an invalid signature, because the signature covers only the payload and not the header.

### The Solution

Sign the header and payload together, verify the signature before any flash write, and keep the previous slot intact until the new image reaches a valid state.

### Pattern Recognition

| Cue in the statement | What it points at |
|:---|:---|
| ISO-TP | ISO-TP, Secure Bootloader |
| segmented transfer | ISO-TP, Secure Bootloader |
| signature | ISO-TP, Secure Bootloader |
| secure boot | ISO-TP, Secure Bootloader |
| rollback | ISO-TP, Secure Bootloader |

### Implementation

```cpp
// C++20 skeleton — header-only, no exceptions, no RTTI.
// The concrete types live in code/include; this block is the shape of the
// implementation the chapter will fill in.
namespace embedded::iso_tp_secure_bootloader {

struct Config {
  static constexpr std::uint32_t kBase = 0x40000000u;
};

template <typename Derived>
class Facade {
 public:
  constexpr void step() noexcept { static_cast<Derived*>(this)->step_impl(); }
};

}  // namespace embedded::iso_tp_secure_bootloader
```

### Lab 1 — Guided: Implement ISO-TP segmentation

Walk through the smallest example that exercises the invariant. Write down the
state before and after the operation, then compile the skeleton and inspect the
generated code.

### Lab 2 — Independent: Verify a signed firmware image

Extend the skeleton with the real peripheral or protocol data. Keep the
invariant visible in the type system and add a host-side test that fails when
the invariant is broken.

### Lab 3 — Challenge: Design a rollback-safe boot slot

Remove the safety net: run the same scenario with interrupts enabled, a
different clock, and a fault injected at the least convenient point. Document
the detection mechanism and the safe response.

### Common Pitfalls

::: {.pitfall title="Pitfall"}
Verifying the signature after writing the image to flash.
:::

### Exercises

1. Implement ISO-TP flow control.
2. Verify an image signature.
3. Test a power loss during update.

### Connections

This chapter belongs to Volume III — CAN Protocols. Read the volume
opener first for the shared vocabulary, then follow the neighbouring chapters
for the mechanisms this one assumes. Appendix A holds register maps; Appendix C
holds the worked solutions.
