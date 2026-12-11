# How to Use This Book

This is a reference book, not a tutorial that must be read front to back. The
first reading should follow the order of the volumes in this book because each
volume assumes the vocabulary of the previous one. The second reading can be
driven by the problem in front of you.

**If you are bringing up a board**, start with Chapter 1 and Chapter 2. The
startup code and the linker script decide whether the image runs at all. Chapter
3 explains what happens when the first interrupt arrives, and Chapter 4 explains
why a DMA transfer can corrupt memory that looks correct in the debugger.

**If you are designing a control loop**, read Chapter 5 and Chapter 6. The timer
is the clock of the loop; the watchdog is the liveness contract of the system.
Chapter 8 gives the response-time analysis that turns a loop into a schedulable
task set.

**If you are writing a kernel**, read Chapters 7 through 10 in order. Chapter 7
is the context switch, Chapter 8 the scheduler, Chapter 9 the synchronization
primitives, and Chapter 10 the safety argument that ties them together.

**If you are integrating a CAN device**, read Chapters 11 and 12 first. Bit
timing and the CAN FD controller determine whether the bus is stable. Chapter 13
covers fault confinement, Chapter 14 the DBC serialization, and Chapters 15–17
the higher-layer protocols.

The companion book continues with the board-level serial links, the industrial
fieldbuses, the deterministic Ethernet stack, and the automotive and wireless
buses. When a mechanism here is reused there, the chapter names this book's
derivation.

The labs are the core of the book. Each chapter has three:

1. **Guided** — a walkthrough that keeps the invariant visible and compiles.
2. **Independent** — an extension that removes one scaffold and adds a test.
3. **Challenge** — a scenario with interrupts, a different clock, and a fault
   injected at the least convenient point.

The appendices hold the Cortex-M register map, the STM32 FDCAN model, and the
worked solutions for this book's chapters. The chapter index maps problems to
chapters; the running order is in `book/contents-book-one.txt`.