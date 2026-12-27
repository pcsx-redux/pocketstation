/*
 * PocketStation application. The file is mapped to virtual flash at 0x02000000 with its header
 * sectors first; code and constants follow. .data and .bss live in user RAM (0x200..0x800, the
 * stack grows down from 0x800).
 */
OUTPUT_FORMAT("elf32-littlearm")
OUTPUT_ARCH(arm)
ENTRY(_start)

MEMORY {
    FLASH (rx) : ORIGIN = 0x02000000, LENGTH = 8K
    BLOCK2 (rx) : ORIGIN = 0x02002000, LENGTH = 8K
    RAM (rwx)  : ORIGIN = 0x00000200, LENGTH = 1K
}

SECTIONS {
    .text : {
        KEEP(*(SORT(.psk_header.*)))
        KEEP(*(.text.start))
        *(.text*)
        *(.rodata*)
        . = ALIGN(4);
    } > FLASH

    .data : {
        . = ALIGN(4);
        __data_start = .;
        *(.data*)
        . = ALIGN(4);
        __data_end = .;
    } > RAM AT > FLASH
    __data_load = LOADADDR(.data);

    .bss (NOLOAD) : {
        . = ALIGN(4);
        __bss_start = .;
        *(.bss*)
        *(COMMON)
        . = ALIGN(4);
        __bss_end = .;
    } > RAM

    /* Fixed sectors at the end of the block (the exchange example's mailbox). */
    .psk_data 0x02001F00 : { KEEP(*(.psk_data)) } > FLASH

    /* What a two-block file keeps in its second block (the exit example). */
    .psk_block2 : { KEEP(*(.psk_block2)) } > BLOCK2

    /DISCARD/ : { *(.comment) *(.ARM.attributes) *(.note*) }
}
