## DBC, Serialization, Codegen

::: {.chaptermeta}
Chapter 14 of 17 · Volume III · Time O(1) pack/unpack · Space O(1) frame
:::

::: {.draftnote}
Scaffold: the chapter card, the invariant, and the lab ladder are in place. The
prose, the worked examples, and the C++20 implementation notes are still to be
written.
:::

::: {.patterncard title="Core invariant"}
A CAN signal is an encoding contract: bit position, length, endianness, scale, and offset must agree across every producer and consumer.
:::

### Introduction

A DBC file is an encoding contract. Bit position, length, endianness, scale, and offset must agree across every producer and consumer of the signal.

This chapter is a self-contained entry in the *CAN Protocols* volume. It
states the problem, the invariant that solves it, and the three labs that turn
the invariant into working firmware.

### The Problem

#### Problem — dbc serialization codegen

A generated packer writes a little-endian signal in the wrong bit order because the DBC start bit is interpreted as an MSB position.

### The Solution

Implement the DBC bit numbering explicitly, generate tests from the signal table, and compare against a reference vector for both endiannesses.

### Pattern Recognition

| Cue in the statement | What it points at |
|:---|:---|
| DBC | DBC, Serialization, Codegen |
| signal | DBC, Serialization, Codegen |
| endianness | DBC, Serialization, Codegen |
| scaling | DBC, Serialization, Codegen |
| code generation | DBC, Serialization, Codegen |

### Implementation

```cpp
// C++20 skeleton — header-only, no exceptions, no RTTI.
// The concrete types live in code/include; this block is the shape of the
// implementation the chapter will fill in.
namespace embedded::dbc_serialization_codegen {

struct Config {
  static constexpr std::uint32_t kBase = 0x40000000u;
};

template <typename Derived>
class Facade {
 public:
  constexpr void step() noexcept { static_cast<Derived*>(this)->step_impl(); }
};

}  // namespace embedded::dbc_serialization_codegen
```

### Lab 1 — Guided: Parse a DBC file

Walk through the smallest example that exercises the invariant. Write down the
state before and after the operation, then compile the skeleton and inspect the
generated code.

### Lab 2 — Independent: Generate pack/unpack code

Extend the skeleton with the real peripheral or protocol data. Keep the
invariant visible in the type system and add a host-side test that fails when
the invariant is broken.

### Lab 3 — Challenge: Fuzz the serializer contracts

Remove the safety net: run the same scenario with interrupts enabled, a
different clock, and a fault injected at the least convenient point. Document
the detection mechanism and the safe response.

### Common Pitfalls

::: {.pitfall title="Pitfall"}
Mixing bit numbering conventions between the DBC parser and the code generator.
:::

### Exercises

1. Parse a DBC signal table.
2. Generate a packer and test it.
3. Fuzz a serializer with random frames.

### Connections

This chapter belongs to Volume III — CAN Protocols. Read the volume
opener first for the shared vocabulary, then follow the neighbouring chapters
for the mechanisms this one assumes. Appendix A holds register maps; Appendix C
holds the worked solutions.
