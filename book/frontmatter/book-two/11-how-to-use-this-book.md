# How to Use This Book

This is a reference book, not a tutorial that must be read front to back. The
first reading should follow the order of the volumes in this book because each
volume assumes the vocabulary of the previous one. The second reading can be
driven by the problem in front of you.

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

Book One remains the foundation: the machine-level startup contract, the RTOS
kernel and its response-time analysis, and the CAN protocol stack. When a
mechanism is inherited from it, the chapter names the derivation rather than
repeating it.

The labs are the core of the book. Each chapter has three:

1. **Guided** — a walkthrough that keeps the invariant visible and compiles.
2. **Independent** — an extension that removes one scaffold and adds a test.
3. **Challenge** — a scenario with interrupts, a different clock, and a fault
   injected at the least convenient point.

The appendices hold the Cortex-M register map, the STM32 FDCAN model, the
worked solutions for this book's chapters, and the protocol comparison matrix.
Appendix D is the starting point for a design review: it puts cycle time,
jitter, payload, topology, and safety support side by side. The chapter index
maps problems to chapters; the running order is in `book/contents-book-two.txt`.