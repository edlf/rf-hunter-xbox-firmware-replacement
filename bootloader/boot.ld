/* SPDX-License-Identifier: GPL-3.0-only */
/* The bootloader: the first 4 KB of the flash. Page 0 has to work without the others (boot.c). */
MEMORY
{
    PAGE0 (rx)  : ORIGIN = 0x08000000, LENGTH = 512
    REST  (rx)  : ORIGIN = 0x08000200, LENGTH = 6 * 512
    MARK  (r)   : ORIGIN = 0x08000FF8, LENGTH = 8     /* alone in the last page */
    RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 0x7E8
}
_stack_top = ORIGIN(RAM) + LENGTH(RAM);
ENTRY(Reset_Handler)
SECTIONS
{
    .page0 : { KEEP(*(.vectors)) KEEP(*(.name)) *(.page0) } > PAGE0
    .text  : { *(.text.boot) *(.text .text.*) *(.rodata .rodata.*) } > REST
    .mark  : { KEEP(*(.mark)) } > MARK
    .data  : { *(.data .data.*) } > RAM
    ASSERT(SIZEOF(.data) == 0, "nothing copies .data")
    .bss (NOLOAD) : { _bss_start = .; *(.bss .bss.* COMMON) . = ALIGN(4); _bss_end = .; } > RAM
    ASSERT(_bss_end + 0x200 <= _stack_top, "less than 512 bytes of RAM left for the stack")
    /DISCARD/ : { *(.ARM.exidx* .ARM.extab* .comment .ARM.attributes) }
}
