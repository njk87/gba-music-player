ENTRY(_start)
MEMORY {
    rom (rx) : ORIGIN = 0x08000000, LENGTH = 0x2df04c
    ram (rw) : ORIGIN = 0x02000000, LENGTH = 240K
}
SECTIONS {
    .text : { KEEP(*(.boot)) *(.text*) *(.rodata*) } >rom
    .data : { *(.data*) } >ram AT>rom
    ASSERT(SIZEOF(.data) == 0, "Use ROM constants or initialize mutable data at boot")
    .bss (NOLOAD) : { *(.bss*) *(COMMON) . = ALIGN(4); } >ram
    /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment*) *(.note*) }
}
