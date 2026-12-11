# Preface

Embedded systems with CAN and RTOS are built at the intersection of three
constraints: the hardware will only do what the registers say, the compiler will
only emit what the type system allows, and the scheduler will only meet a
deadline if the worst case is known. This book is a practical guide to that
intersection.

This is **Book Two of a two-book set**, and it carries the second half of the
material, organised into four volumes. **Volume IV — Board-Level Serial
Protocols** turns the chip's serial peripherals into deterministic links: UART
and RS-485 framing, Modbus, SPI and QSPI with DMA, I2C/SMBus/I3C, and
1-Wire/LIN/SENT. **Volume V — Industrial Fieldbuses** covers the legacy and
heavy-industry networks that still run the plant: PROFIBUS DP/PA, DeviceNet and
CIP, HART, BACnet MS/TP and LonWorks, and ISO 11783 ISOBUS. **Volume VI —
Deterministic Industrial Ethernet** builds the real-time Ethernet path: MAC/PHY
and PTP, EtherCAT, PROFINET RT/IRT, EtherNet/IP and CIP Sync, and TSN with OPC
UA PubSub. **Volume VII — Automotive, Safety & Wireless** closes the arc:
FlexRay, automotive Ethernet and SOME/IP, black-channel functional safety, BLE
and LoRa, and the multi-protocol gateway that feeds a digital twin. Chapters
18–37 are in this book.

The companion book, **Book One**, lays the foundation: the machine-level
startup contract, the RTOS kernel and its analysis, and the CAN protocol stack
this book builds on. Where a mechanism is inherited from Book One, this book
names the chapter so the derivation can be cross-checked.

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

Read the volumes in order the first time; Book One remains the foundation for
the mechanisms used here. Afterward, the chapter index and Appendices A–D are
the working reference: the Cortex-M register map, the STM32 FDCAN programming
model, the worked solutions for this book's chapters, and the cross-protocol
comparison matrix.