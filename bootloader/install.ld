/* SPDX-License-Identifier: GPL-3.0-only */
/* The installer is in the place of the firmware. It uses no variables. */
MEMORY
{
    FLASH (rx)  : ORIGIN = 0x08001000, LENGTH = 26728
    RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 0x7E8
}
_stack_top = ORIGIN(RAM) + LENGTH(RAM);
ENTRY(Reset_Handler)
SECTIONS
{
    .text : { KEEP(*(.vectors)) *(.text .text.*) *(.rodata .rodata.*) } > FLASH
    .data : { *(.data .data.* .bss .bss.* COMMON) } > RAM
    ASSERT(SIZEOF(.data) == 0, "nothing sets up variables")
    /DISCARD/ : { *(.ARM.exidx* .ARM.extab* .comment .ARM.attributes) }
}
