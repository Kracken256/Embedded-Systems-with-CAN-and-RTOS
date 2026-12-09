# Notation and Conventions

**Verification.** The book uses the ARMv7-M architectural register names. The
vendor may alias them; the chapter on the boot sequence explains how the linker
script maps the aliases. Addresses are given in hexadecimal.

**Time and space.** The complexity column in each chapter measures the cost of
the mechanism, not the cost of reading the chapter. `O(1)` means the operation
does not depend on the input size. `O(N)` means it touches every element once.
Space is auxiliary memory beyond the input and the returned value.

**C++20.** The code is written against C++20 with freestanding constraints:
no exceptions, no RTTI, no dynamic allocation in the interrupt path. Templates
and `constexpr` are used to move work from run time to compile time. The compiler
is expected to emit the same machine instructions a careful C implementation
would.

**CAN.** A CAN frame is identified by its identifier, not by a source or
destination address. `DLC` is the data length code; it encodes the number of
payload bytes. CAN FD extends the payload to 64 bytes and allows a faster data
phase; `BRS` is the bit-rate switch bit.

**RTOS.** A task is a schedulable entity with a priority and a worst-case
execution time. A deadline is the instant by which the task must complete. A
response time is the instant at which it actually completes. Jitter is the
difference between the worst and the best response time.

**MISRA.** MISRA C++ is a set of rules, not a proof of safety. A conformance
claim is only meaningful together with a hazard analysis and a documented
deviation process.

**Typography.** Code is set in JetBrains Mono. Callout boxes carry a title and a
colour: blue for design invariants, green for key insights, amber for pitfalls,
and grey for notes. The colours are semantic; the mono interior keeps the same
structure with rules and weights.