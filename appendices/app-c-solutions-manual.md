## Appendix C — Solutions Manual

The full worked solutions for the end-of-chapter labs. Each row names the
chapter, the guided walkthrough, the independent implementation, and the
challenge.

| # | Chapter | Guided | Independent | Challenge |
|:--|:----------------------------------------|:----------------------------------------|:----------------------------------------|:----------------------------------------|
| 1 | Boot Sequence & Linker Scripts | Trace the reset vector on Cortex-M | Split a linker script by memory region | Add a boot-time self-test |
| 2 | Zero-Overhead C++20 | Compile a constexpr register map | Replace a virtual interface with a CRTP | Audit a binary for runtime helpers |
| 3 | Exceptions, NVIC Latency | Measure exception entry latency | Configure priority grouping | Build a tail-chained ISR |
| 4 | DMA Memory Ordering | Write a cache-clean DMA handoff | Double-buffer an ADC stream | Prove ordering with a stress test |
| 5 | Timers, Field I/O, PID | Measure timer jitter | Decode quadrature in hardware | Tune a PID loop with real deadlines |
| 6 | Bare-Metal Patterns & Watchdogs | Implement a cooperative scheduler | Design a watchdog checkpoint protocol | Inject a hung task and verify reset |
| 7 | Kernel Context Switch | Trace PendSV on Cortex-M | Measure switch cost | Add a stack overflow check |
| 8 | Scheduling, WCET, RTA | Compute response times by hand | Implement rate-monotonic priority assignment | Stress-test a deadline miss |
| 9 | Synchronization, Zero-Copy Pools | Build a zero-copy queue | Add priority inheritance to a mutex | Find a lost-wakeup race |
| 10 | Functional Safety & MISRA | Write a hazard analysis | Enforce MISRA C++ rules in CI | Design a safe-state transition |
| 11 | CAN Physical Bit Timing | Calculate a 500 kbit/s bit timing | Measure sample-point margin | Stress the bus with worst-case stubs |
| 12 | CAN FD, M_CAN Controller | Configure an M_CAN for FD | Map the message RAM | Inject a BRS timing error |
| 13 | Fault Confinement, Gatekeeper | Implement TEC/REC transitions | Build a bus-off recovery policy | Simulate a babbling node |
| 14 | DBC, Serialization, Codegen | Parse a DBC file | Generate pack/unpack code | Fuzz the serializer contracts |
| 15 | SAE J1939 Stack | Decode a PGN by hand | Build a TP.CM reassembly | Stress the address-claim state machine |
| 16 | CANopen, CiA 301 | Implement an object dictionary | Configure a PDO mapping | Run NMT state transitions |
| 17 | ISO-TP, Secure Bootloader | Implement ISO-TP segmentation | Verify a signed firmware image | Design a rollback-safe boot slot |

### How to use the solutions

Read the invariant in the chapter first. The solution below the problem is a
witness, not the definition: reconstruct the mechanism from the invariant, then
compare the result. If the two differ, the invariant was too weak.
