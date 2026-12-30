/* SPDX-License-Identifier: GPL-3.0-only */
/* Where things go. The bootloader has the first 4 KB of flash and starts the
 * application through the vector table at 0x08001000. */

MEMORY
{
    FLASH (rx)  : ORIGIN = 0x08001000, LENGTH = 26728   /* the size of the official image */
    RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 0x7E8   /* 2 KB, less 24 bytes that the official firmware leaves alone too */
}

_stack_top = ORIGIN(RAM) + LENGTH(RAM);
_min_stack = 0x200;

/* The stick calibration (src/stick_cal.c): the last 16 bytes of the 32 KB flash. The
 * image must not reach this 512-byte page, because it is erased as a whole. */
_stick_cal = 0x08008000 - 16;
ASSERT(ORIGIN(FLASH) + LENGTH(FLASH) <= 0x08007E00, "the image reaches the page of the stick calibration")

ENTRY(Reset_Handler)

SECTIONS
{
    .text :
    {
        KEEP(*(.vectors))
        *(.text .text.*)
        *(.rodata .rodata.*)
        . = ALIGN(4);
    } > FLASH

    .data :
    {
        _data_start = .;
        *(.data .data.*)
        . = ALIGN(4);
        _data_end = .;
    } > RAM AT > FLASH
    _data_load = LOADADDR(.data);

    .bss (NOLOAD) :
    {
        *(.bss .bss.* COMMON)
        . = ALIGN(4);
        _bss_end = .;
    } > RAM

    ASSERT(_bss_end + _min_stack <= _stack_top, "less than 512 bytes of RAM left for the stack")

    /DISCARD/ : { *(.ARM.exidx* .ARM.extab* .comment .ARM.attributes) }
}
