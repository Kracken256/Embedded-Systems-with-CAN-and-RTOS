# How to Use This Book

This is a reference book, not a tutorial that must be read front to back. The
first reading should follow the order of the volumes because each volume assumes
the vocabulary of the previous one. The second reading can be driven by the
problem in front of you.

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

**If you are bringing up a serial peripheral**, read Chapter 18 for the framing
and Chapter 19 for the register-level protocol on top of it. Chapter 20 covers
SPI and QSPI with DMA, Chapter 21 the shared-bus electrical contract of I2C,
SMBus, and I3C, and Chapter 22 the single-wire and time-encoded links.

**If you are connecting a plant to a PLC**, read Chapters 23 through 27. The
fieldbus volumes move from the token ring of PROFIBUS to the producer/consumer
model of DeviceNet, the current loop of HART, the token bus of BACnet MS/TP,
and the object pool of ISOBUS.

**If you are building a real-time Ethernet device**, read Chapter 28 first:
MAC, PHY, and PTP decide the timestamp every later protocol relies on. Chapter
29 covers EtherCAT, Chapter 30 PROFINET RT and IRT, Chapter 31 EtherNet/IP with
CIP Sync, and Chapter 32 the TSN shapers and OPC UA PubSub.

**If you are closing a safety or automotive design**, read Chapters 33 through
37. FlexRay and automotive Ethernet cover the time-triggered and
service-oriented vehicle buses, Chapter 35 the black-channel safety argument,
Chapter 36 the wireless links, and Chapter 37 the gateway that joins them into
one timestamped system.

The labs are the core of the book. Each chapter has three:

1. **Guided** — a walkthrough that keeps the invariant visible and compiles.
2. **Independent** — an extension that removes one scaffold and adds a test.
3. **Challenge** — a scenario with interrupts, a different clock, and a fault
   injected at the least convenient point.

The appendices hold the Cortex-M register map, the STM32 FDCAN model, the
worked solutions, and the protocol comparison matrix. Appendix D is the
starting point for a design review: it puts cycle time, jitter, payload,
topology, and safety support side by side. The chapter index maps problems to
chapters; the running order is in `book/contents.txt`.