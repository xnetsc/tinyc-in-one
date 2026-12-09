/* The peer stub's link: it is the first thing in the
 * machine, loaded at the RAM base by the harness, and
 * every hart enters at its first byte. */
ENTRY(_start)

SECTIONS {
    . = 0x80000000;
    .text : {
        *(.text.entry)
        *(.text*)
    }
    .rodata : { *(.rodata*) }
    .srodata : { *(.srodata*) }
    .data : { *(.data*) }
    .sdata : { *(.sdata*) }
    .bss : {
        *(.bss*)
        *(COMMON)
    }
    . = ALIGN(16);
    _end = .;
}
