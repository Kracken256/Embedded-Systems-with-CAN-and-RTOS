## Appendix B — STM32 FDCAN Map

### Message RAM layout

| Region | Offset | Size | Purpose |
|:--|:--|:--|:--|
| Standard filters | `0x000` | 128 B | 11-bit filter elements |
| Extended filters | `0x080` | 256 B | 29-bit filter elements |
| RX FIFO 0 | `0x180` | 512 B | Received frames |
| RX FIFO 1 | `0x380` | 512 B | Received frames |
| TX FIFO | `0x580` | 512 B | Frames to transmit |
| TX event FIFO | `0x780` | 128 B | Transmission events |

### Bit timing registers

| Register | Field | Purpose |
|:--|:--|:--|
| `NBTP` | `NTSEG1` | Nominal phase segment 1 |
| `NBTP` | `NTSEG2` | Nominal phase segment 2 |
| `NBTP` | `NSJW` | Nominal synchronization jump width |
| `DBTP` | `DTSEG1` | Data phase segment 1 |
| `DBTP` | `DTSEG2` | Data phase segment 2 |
| `DBTP` | `DSJW` | Data synchronization jump width |

::: {.pitfall title="Message RAM aliasing"}
The message RAM is not part of the CAN register block. Its base address comes
from the chip's memory map, and a wrong offset silently corrupts filters or
FIFO elements. Check the reference manual for the exact base.
:::
