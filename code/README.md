# code/ — the header-only C++20 model

The chapters share a small, freestanding C++20 library. It is header-only so a
listing can be pasted into a target project without a build system, and it is
tested on the host so every invariant in the prose has an executable witness.

```
include/embedded/types.hpp     fixed-width aliases (u8, u32, ...)
include/hal/register.hpp       memory-mapped registers and fields
include/can/id.hpp             standard / extended identifiers, DLC
include/can/frame.hpp          classic and CAN FD frame
include/can/bit_timing.hpp     bit-time budget and sample point
include/rtos/scheduler.hpp     fixed-capacity task model and priority scheduler
include/proto/dbc.hpp          DBC signal pack/unpack, scale and offset
include/proto/j1939.hpp        PGN and address decoding
include/proto/isotp.hpp        ISO-TP frame classification
tests/                         one executable per invariant
toolchains/cortex-m4f.cmake    cross-compile settings for a Cortex-M4F
```

## Build and test on the host

```bash
cmake -S code -B code/build -DCMAKE_BUILD_TYPE=Release
cmake --build code/build -j
ctest --test-dir code/build --output-on-failure
```

Or simply `make verify-code` from the repository root.

## Compile a listing for the target

```bash
cmake -S code -B code/build-arm \
      -DCMAKE_TOOLCHAIN_FILE=code/toolchains/cortex-m4f.cmake
cmake --build code/build-arm -j
```

A full target image needs the startup code and linker script from the chapter's
lab; this directory deliberately provides only the portable headers.

## Rules

The full contract is in `../SPEC.md` and `../AGENTS.md`. In short:

- C++20, no exceptions, no RTTI, no heap in library headers.
- `embedded::hal::Register` is the only integer-to-pointer cast in the library.
- All capacities are template parameters; no `new`, no `std::vector`.
- Every public type has a host test when its chapter introduces an invariant.
- Add a new header only with a test and, when the name is public, a `SPEC.md`
  update.

## Status

The library is complete for all 37 chapters. The headers compile under the
normative C++20 warning set, and all 45 host tests pass with `make verify-code`.
Every production listing in the manuscript is extracted from one of these
headers or tests.