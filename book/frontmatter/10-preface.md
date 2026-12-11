# Preface

Embedded systems with CAN and RTOS are built at the intersection of three
constraints: the hardware will only do what the registers say, the compiler will
only emit what the type system allows, and the scheduler will only meet a
deadline if the worst case is known. This book is a practical guide to that
intersection.

The material is organised into seven volumes. **Volume I — Bare Metal
Foundations** builds the machine-level contract: startup code, linker scripts,
zero-overhead C++20, exception entry, DMA ordering, timer I/O, and watchdog
supervision. **Volume II — RTOS Safety** turns those mechanisms into a
schedulable kernel: context switching, fixed-priority scheduling, response-time
analysis, zero-copy synchronization, and functional safety under MISRA.
**Volume III — CAN Protocols** carries the kernel onto the bus: bit timing,
CAN FD controllers, fault confinement, DBC serialization, SAE J1939, CANopen,
and ISO-TP secure boot. **Volume IV — Board-Level Serial Protocols** turns the
chip's serial peripherals into deterministic links: UART and RS-485 framing,
Modbus, SPI and QSPI with DMA, I2C/SMBus/I3C, and 1-Wire/LIN/SENT. **Volume V —
Industrial Fieldbuses** covers the legacy and heavy-industry networks that still
run the plant: PROFIBUS DP/PA, DeviceNet and CIP, HART, BACnet MS/TP and
LonWorks, and ISO 11783 ISOBUS. **Volume VI — Deterministic Industrial
Ethernet** builds the real-time Ethernet path: MAC/PHY and PTP, EtherCAT,
PROFINET RT/IRT, EtherNet/IP and CIP Sync, and TSN with OPC UA PubSub.
**Volume VII — Automotive, Safety & Wireless** closes the arc: FlexRay,
automotive Ethernet and SOME/IP, black-channel functional safety, BLE and LoRa,
and the multi-protocol gateway that feeds a digital twin.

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
Appendices A–D are the working reference: the Cortex-M register map, the STM32
FDCAN programming model, the worked solutions, and the cross-protocol
comparison matrix.