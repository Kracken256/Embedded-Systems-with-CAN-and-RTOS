# Volume III — CAN Protocols

::: {.partintro title="About Volume III"}
Bit timing, CAN FD controllers, fault confinement, DBC serialization, SAE J1939, CANopen, and ISO-TP secure boot. The volume carries the real-time kernel onto the bus.
:::

### Chapters in this volume

| # | Chapter | Time |
|:--|:----------------------------------------|:------------------|
| 11 | CAN Physical Bit Timing | O(1) register write |
| 12 | CAN FD, M_CAN Controller | O(1) frame |
| 13 | Fault Confinement, Gatekeeper | O(1) state check |
| 14 | DBC, Serialization, Codegen | O(1) pack/unpack |
| 15 | SAE J1939 Stack | O(1) per PGN |
| 16 | CANopen, CiA 301 | O(1) object access |
| 17 | ISO-TP, Secure Bootloader | O(N) transfer |

::: {.checkpoint title="Before you start"}
Read this opener first. The chapters assume the vocabulary introduced here and
the build conventions in `BUILDING.md`. Each chapter is a self-contained entry,
but the volume is written to be read in order.
:::
