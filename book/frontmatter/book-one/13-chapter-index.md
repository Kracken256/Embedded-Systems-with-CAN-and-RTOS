# Chapter Index

Every chapter in this book, grouped by volume, with the host test that proves
its core invariant. Run `make verify-code` to execute them all.

| # | Volume | Chapter | Host test |
|:--|:--|:----------------------------------------|:--|
| 1 | I | Boot Sequence & Linker Scripts | `test_boot_sequence` |
| 2 | I | Zero-Overhead C++20 | `test_ch02` |
| 3 | I | Exceptions, NVIC Latency | `test_ch03` |
| 4 | I | DMA Memory Ordering | `test_ch04` |
| 5 | I | Timers, Field I/O, PID | `test_ch05` |
| 6 | I | Bare-Metal Patterns & Watchdogs | `test_ch06` |
| 7 | II | Kernel Context Switch | `test_ch07` |
| 8 | II | Scheduling, WCET, RTA | `test_ch08` |
| 9 | II | Synchronization, Zero-Copy Pools | `test_ch09` |
| 10 | II | Functional Safety & MISRA | `test_ch10` |
| 11 | III | CAN Physical Bit Timing | `test_ch11` |
| 12 | III | CAN FD, M_CAN Controller | `test_ch12` |
| 13 | III | Fault Confinement, Gatekeeper | `test_ch13` |
| 14 | III | DBC, Serialization, Codegen | `test_ch14` |
| 15 | III | SAE J1939 Stack | `test_ch15` |
| 16 | III | CANopen, CiA 301 | `test_ch16` |
| 17 | III | ISO-TP, Secure Bootloader | `test_ch17` |

::: {.insight title="How to read the index"}
The host-test column is the executable form of the chapter's core invariant.
The test fails when the invariant is broken; it is not a demonstration of the
happy path. When two chapters look plausible, the constraint in the problem
usually settles the choice.
:::
