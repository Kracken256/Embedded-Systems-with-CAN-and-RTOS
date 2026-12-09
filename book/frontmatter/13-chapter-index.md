# Chapter Index

Every chapter in the book, grouped by volume, with the cost signature that
makes it recognisable.

| # | Volume | Chapter | Time | Space |
|:--|:--|:----------------------------------------|:------------------|:------------|
| 1 | I | Boot Sequence & Linker Scripts | O(1) boot | O(1) ROM |
| 2 | I | Zero-Overhead C++20 | O(1) compile-time | O(1) ROM |
| 3 | I | Exceptions, NVIC Latency | O(1) entry | O(1) stack frame |
| 4 | I | DMA Memory Ordering | O(1) per transfer | O(1) buffer |
| 5 | I | Timers, Field I/O, PID | O(1) per tick | O(1) state |
| 6 | I | Bare-Metal Patterns & Watchdogs | O(1) check | O(1) state |
| 7 | II | Kernel Context Switch | O(1) switch | O(1) stack frame |
| 8 | II | Scheduling, WCET, RTA | O(N log N) analysis | O(N) state |
| 9 | II | Synchronization, Zero-Copy Pools | O(1) queue operation | O(1) per buffer |
| 10 | II | Functional Safety & MISRA | O(1) safe state | O(1) diagnostic |
| 11 | III | CAN Physical Bit Timing | O(1) register write | O(1) configuration |
| 12 | III | CAN FD, M_CAN Controller | O(1) frame | O(1) message RAM |
| 13 | III | Fault Confinement, Gatekeeper | O(1) state check | O(1) counters |
| 14 | III | DBC, Serialization, Codegen | O(1) pack/unpack | O(1) frame |
| 15 | III | SAE J1939 Stack | O(1) per PGN | O(1) per connection |
| 16 | III | CANopen, CiA 301 | O(1) object access | O(1) per object |
| 17 | III | ISO-TP, Secure Bootloader | O(N) transfer | O(1) page buffer |

::: {.insight title="How to read the index"}
The time column is the dominant cost of the chapter's mechanism, not the cost
of reading the chapter. When two chapters look plausible, the constraint in the
problem usually settles the choice.
:::
