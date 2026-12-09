# Appendices

::: {.partintro title="About the Appendices"}
The appendices hold the material that is useful across volumes: the Cortex-M
register map, the STM32 FDCAN message-RAM map, and the worked solutions.
:::

```{=latex}
\appendix
```

## Appendix A — Cortex-M Registers

### System control block

| Register | Address | Purpose |
|:--|:--|:--|
| `SCB->VTOR` | `0xE000ED08` | Vector-table offset |
| `SCB->AIRCR` | `0xE000ED0C` | Priority grouping and reset |
| `SCB->SCR` | `0xE000ED10` | Sleep and deep-sleep control |
| `SCB->CCR` | `0xE000ED14` | Stack alignment and fault handling |

### NVIC registers

| Register | Address | Purpose |
|:--|:--|:--|
| `NVIC->ISER[0]` | `0xE000E100` | Interrupt set-enable |
| `NVIC->IP[0]` | `0xE000E400` | Interrupt priority |
| `NVIC->STIR` | `0xE000EF00` | Software-triggered interrupt |

### SysTick and DWT

| Register | Address | Purpose |
|:--|:--|:--|
| `SysTick->CTRL` | `0xE000E010` | Timer control |
| `SysTick->LOAD` | `0xE000E014` | Reload value |
| `DWT->CYCCNT` | `0xE0001004` | Cycle counter |
| `DWT->CTRL` | `0xE0001000` | Trace control |

::: {.note title="Reading the tables"}
Addresses are the architectural addresses from the ARMv7-M manual. The vendor
may alias them; the chapter on boot sequence explains how the linker script
maps the aliases.
:::
