/* ARM code and data: ROM from $1800 (after the driver and the 6507 bank 0),
 * RAM after the 8 KB of display data. Nothing is initialized at link time:
 * main() clears .bss on the first call. */
OUTPUT_FORMAT("elf32-littlearm")
OUTPUT_ARCH(arm)
ENTRY(_entry)
MEMORY
{
    rom (RX)  : ORIGIN = 0x00001800, LENGTH = 0x0007E800
    ram (RW)  : ORIGIN = 0x40002800, LENGTH = 0x00005700
}
SECTIONS
{
    .text : {
        KEEP(*(.boot))
        *(.text) *(.text.*)
        *(.rodata) *(.rodata.*)
        . = ALIGN(4);
        _etext = .;
    } > rom
    .data : { *(.data) *(.data.*) } > ram AT > rom
    .bss (NOLOAD) : {
        . = ALIGN(4);
        _sbss = .;
        *(.bss) *(.bss.*) *(COMMON)
        . = ALIGN(4);
        _ebss = .;
    } > ram
    /DISCARD/ : { *(.ARM.exidx*) *(.ARM.attributes) *(.comment) }
}
