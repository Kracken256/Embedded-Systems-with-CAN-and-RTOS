/*
 * STM32G474RE reference linker script for the boot-sequence chapter.
 *
 * Memory map assumed by this script:
 *   FLASH  0x0800_0000  512 KiB
 *   SRAM1  0x2000_0000  128 KiB
 *   CCM    0x1000_0000   32 KiB (not used by the DMA-capable default map)
 *
 * The .data section has two addresses: a load address (LMA) in flash and a
 * virtual address (VMA) in SRAM. _sidata is the LMA; _sdata and _edata bound
 * the VMA. The startup code copies between them before constructors run.
 */

OUTPUT_FORMAT("elf32-littlearm")
OUTPUT_ARCH(arm)
ENTRY(Reset_Handler)

MEMORY
{
  FLASH (rx)  : ORIGIN = 0x08000000, LENGTH = 512K
  RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 128K
  CCM   (rw)  : ORIGIN = 0x10000000, LENGTH = 32K
}

_min_stack_size = 0x00000800;       /* 2 KiB, checked below */
_estack          = ORIGIN(RAM) + LENGTH(RAM);
__stack_limit    = _estack - _min_stack_size;

SECTIONS
{
  .isr_vector :
  {
    . = ALIGN(512);
    _svector_load = .;
    KEEP(*(.isr_vector))
    . = ALIGN(4);
    . = MAX(., _svector_load + 512);
    _evector_load = .;
  } > FLASH

  .text :
  {
    . = ALIGN(4);
    *(.text*)
    *(.rodata*)
    . = ALIGN(4);
  } > FLASH

  .ARM.exidx :
  {
    *(.ARM.exidx*)
  } > FLASH

  .init_array :
  {
    . = ALIGN(4);
    __init_array_start = .;
    KEEP(*(SORT_BY_INIT_PRIORITY(.init_array.*)))
    KEEP(*(.init_array))
    __init_array_end = .;
    . = ALIGN(4);
  } > FLASH

  .fini_array :
  {
    . = ALIGN(4);
    __fini_array_start = .;
    KEEP(*(SORT_BY_INIT_PRIORITY(.fini_array.*)))
    KEEP(*(.fini_array))
    __fini_array_end = .;
    . = ALIGN(4);
  } > FLASH

  /*
   * The destination vector table is reserved in SRAM. The source table lives
   * in .isr_vector in flash; startup copies exactly 512 bytes and then writes
   * SCB->VTOR with _svector.
   */
  .vector_table (NOLOAD) :
  {
    . = ALIGN(512);
    _svector = .;
    . = . + 512;
    _evector = .;
  } > RAM

  .data :
  {
    . = ALIGN(4);
    _sdata = .;
    *(.data*)
    . = ALIGN(4);
    _edata = .;
  } > RAM AT > FLASH
  _sidata = LOADADDR(.data);

  .bss (NOLOAD) :
  {
    . = ALIGN(4);
    _sbss = .;
    *(.bss*)
    *(COMMON)
    . = ALIGN(4);
    _ebss = .;
  } > RAM

  .ccm (NOLOAD) :
  {
    . = ALIGN(4);
    _sccm = .;
    *(.ccm*)
    . = ALIGN(4);
    _eccm = .;
  } > CCM

  _end = .;

  /* The vector table must satisfy the VTOR alignment contract. */
  ASSERT(SIZEOF(.isr_vector) <= 512, "vector table exceeds 512 bytes")
  ASSERT((_svector & 0x7F) == 0, "vector table is not 128-byte aligned")
  ASSERT((_svector_load & 0x1FF) == 0, "vector load image is not 512-byte aligned")
  ASSERT((_sidata & 0x3) == 0, ".data load address is not word aligned")
  ASSERT(_ebss <= __stack_limit, "RAM overflow: .bss collides with stack")
}