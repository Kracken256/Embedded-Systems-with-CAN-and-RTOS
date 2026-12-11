# Chapter Index

Every chapter in the book, grouped by volume, with the host test that proves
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
| 18 | IV | UART, RS-485 Framing | `test_ch18` |
| 19 | IV | Modbus RTU, ASCII, TCP | `test_ch19` |
| 20 | IV | SPI, QSPI, DMA | `test_ch20` |
| 21 | IV | I2C, SMBus, I3C | `test_ch21` |
| 22 | IV | 1-Wire, LIN, SENT | `test_ch22` |
| 23 | V | PROFIBUS DP, PA | `test_ch23` |
| 24 | V | DeviceNet, CAN, CIP | `test_ch24` |
| 25 | V | HART, FieldComm | `test_ch25` |
| 26 | V | BACnet MS/TP, LonWorks | `test_ch26` |
| 27 | V | ISO 11783, ISOBUS | `test_ch27` |
| 28 | VI | Ethernet MAC, PHY, PTP | `test_ch28` |
| 29 | VI | EtherCAT, Internals | `test_ch29` |
| 30 | VI | PROFINET RT, IRT | `test_ch30` |
| 31 | VI | EtherNet/IP, CIP Sync | `test_ch31` |
| 32 | VI | TSN, OPC UA PubSub | `test_ch32` |
| 33 | VII | FlexRay, TDMA Bus | `test_ch33` |
| 34 | VII | Automotive Ethernet, SOME/IP | `test_ch34` |
| 35 | VII | Black-Channel Safety | `test_ch35` |
| 36 | VII | Industrial Wireless, BLE, LoRa | `test_ch36` |
| 37 | VII | Protocol Gateways, Digital Twin | `test_ch37` |

::: {.insight title="How to read the index"}
The host-test column is the executable form of the chapter's core invariant.
The test fails when the invariant is broken; it is not a demonstration of the
happy path. When two chapters look plausible, the constraint in the problem
usually settles the choice.
:::
