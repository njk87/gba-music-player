ENTRY(_start)
MEMORY {
    rom (rx) : ORIGIN = 0x08000000, LENGTH = 0x2df04c
    ram (rw) : ORIGIN = 0x02000000, LENGTH = 240K
    /* Between Emerald's relocated mixer code and its fixed sound state. */
    mixer (rwx) : ORIGIN = 0x03002400, LENGTH = 0x3c00
}
SECTIONS {
    .text : { KEEP(*(.boot)) *(.text*) *(.rodata*) } >rom
    .iwram : { iwram_start = .; *(.iwram*) . = ALIGN(4); iwram_end = .; } >mixer AT>rom
    iwram_source = LOADADDR(.iwram);
    .data : { *(.data*) } >ram AT>rom
    ASSERT(SIZEOF(.data) == 0, "Use ROM constants or initialize mutable data at boot")
    .bss (NOLOAD) : { *(.bss*) *(COMMON) . = ALIGN(4); } >ram
    /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment*) *(.note*) }
}
