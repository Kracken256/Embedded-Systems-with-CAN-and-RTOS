# Volume I — Bare Metal Foundations

::: {.partintro title="About Volume I"}
Startup code, linker scripts, zero-overhead C++20, exception latency, DMA ordering, timer I/O, and watchdog supervision. The volume builds the machine-level contract the rest of the book stands on.
:::

### Chapters in this volume

| # | Chapter | Time |
|:--|:----------------------------------------|:------------------|
| 1 | Boot Sequence & Linker Scripts | O(1) boot |
| 2 | Zero-Overhead C++20 | O(1) compile-time |
| 3 | Exceptions, NVIC Latency | O(1) entry |
| 4 | DMA Memory Ordering | O(1) per transfer |
| 5 | Timers, Field I/O, PID | O(1) per tick |
| 6 | Bare-Metal Patterns & Watchdogs | O(1) check |

::: {.checkpoint title="Before you start"}
Read this opener first. The chapters assume the vocabulary introduced here and
the build conventions in `BUILDING.md`. Each chapter is a self-contained entry,
but the volume is written to be read in order.
:::
