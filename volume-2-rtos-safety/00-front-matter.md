# Volume II — RTOS Safety

::: {.partintro title="About Volume II"}
Context switches, fixed-priority scheduling, response-time analysis, zero-copy synchronization, and functional safety under MISRA. The volume turns the bare-metal mechanisms into a schedulable, analysable kernel.
:::

### Chapters in this volume

| # | Chapter | Time |
|:--|:----------------------------------------|:------------------|
| 7 | Kernel Context Switch | O(1) switch |
| 8 | Scheduling, WCET, RTA | O(N log N) analysis |
| 9 | Synchronization, Zero-Copy Pools | O(1) queue operation |
| 10 | Functional Safety & MISRA | O(1) safe state |

::: {.checkpoint title="Before you start"}
Read this opener first. The chapters assume the vocabulary introduced here and
the build conventions in `BUILDING.md`. Each chapter is a self-contained entry,
but the volume is written to be read in order.
:::
