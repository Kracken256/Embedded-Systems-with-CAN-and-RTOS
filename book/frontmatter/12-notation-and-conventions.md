# Notation and Conventions

**Verification.** The book uses the ARMv7-M architectural register names. The
vendor may alias them; the chapter on the boot sequence explains how the linker
script maps the aliases. Addresses are given in hexadecimal.

**Cost, not asymptotic notation.** Every mechanism in this book has a capacity
fixed at compile time: a CAN FD frame is at most 64 bytes, a scheduler holds a
stated number of tasks, a descriptor ring holds a stated number of slots.
Asymptotic notation hides the number that matters on such a system, so the
chapters state the worst-case cost directly: bytes copied, iterations executed,
descriptor slots touched, or cycles spent, together with the Flash and SRAM
footprint in bytes. Where an input really does vary at run time, such as a boot
image, an ISO-TP transfer, or a DBC file, the chapter names that input and gives
the bound in terms of it. A cost is always a budget the reader can check against
the deadline, not a growth rate. Each chapter header names the host test that
proves its invariant; the chapter index lists the same tests.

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

**Fieldbus and industrial Ethernet.** A *cycle* is the period at which a
controller repeats its schedule; a *slot* is the interval inside the cycle that
belongs to one station or one traffic class. A *process data object* (PDO) is
data the controller exchanges every cycle without an addressed request; a
*service data object* (SDO) is an addressed read or write that may span several
frames. The *working counter* counts the slaves that processed a frame, not the
slaves that received it. *Jitter* is measured at the application interface, so a
frame that arrives early and a frame that arrives late have the same magnitude
of error.

**Automotive and wireless.** FlexRay time is expressed in *microticks* (the
local oscillator unit) and *macroticks* (the synchronized cluster unit); a
*static slot* is time-triggered and a *minislot* is event-triggered. On a
wireless link, *time on air* is the transmitter occupancy for one frame and
*connection interval* is the period at which a BLE central and peripheral
rendezvous. Neither is a deadline: both are budgets the application must fit
inside.

**MISRA.** MISRA C++ is a set of rules, not a proof of safety. A conformance
claim is only meaningful together with a hazard analysis and a documented
deviation process.

**Typography.** Code is set in JetBrains Mono. Callout boxes carry a title and a
colour: blue for design invariants, green for key insights, amber for pitfalls,
and grey for notes. The colours are semantic; the mono interior keeps the same
structure with rules and weights.