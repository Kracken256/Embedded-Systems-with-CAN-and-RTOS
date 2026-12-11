# Preface

Embedded systems with CAN and RTOS are built at the intersection of three
constraints: the hardware will only do what the registers say, the compiler will
only emit what the type system allows, and the scheduler will only meet a
deadline if the worst case is known. This book is a practical guide to that
intersection.

This is **Book One of a two-book set**, and it carries the first half of the
material, organised into three volumes. **Volume I — Bare Metal Foundations**
builds the machine-level contract: startup code, linker scripts, zero-overhead
C++20, exception entry, DMA ordering, timer I/O, and watchdog supervision.
**Volume II — RTOS Safety** turns those mechanisms into a schedulable kernel:
context switching, fixed-priority scheduling, response-time analysis, zero-copy
synchronization, and functional safety under MISRA. **Volume III — CAN
Protocols** carries the kernel onto the bus: bit timing, CAN FD controllers,
fault confinement, DBC serialization, SAE J1939, CANopen, and ISO-TP secure
boot. Chapters 1–17 are in this book.

The companion book, **Book Two**, continues the arc through board-level serial
protocols, industrial fieldbuses, deterministic industrial Ethernet, and the
automotive, safety, and wireless buses. The two books share the same axioms,
the same register API, and the same C++20 style, so a Chapter 18 in Book Two
reads like a Chapter 10 in this one.

Every chapter follows the same shape. A problem is stated in terms of a concrete
device or protocol. An invariant is isolated: the one property that makes the
problem solvable. The mechanism is derived from the invariant, implemented in
C++20, and exercised through three labs. The labs are graduated: a guided
walkthrough, an independent extension, and a challenge that removes the safety
net.

The code in `code/` is header-only and compiles on a host as well as on Cortex-M
targets. The target is a moving one; where a register or a protocol revision
differs, the chapter names the manual and the constraint rather than pretending
there is one universal truth.

Read the volumes in order the first time. Afterward, the chapter index and
Appendices A–C are the working reference: the Cortex-M register map, the STM32
FDCAN programming model, and the worked solutions for this book's chapters.