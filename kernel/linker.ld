/* TinkerOS x86_64 kernel linker script (own UEFI loader). */

OUTPUT_FORMAT(elf64-x86-64)
ENTRY(kmain)

PHDRS
{
    text   PT_LOAD FLAGS(0x05); /* read + execute */
    rodata PT_LOAD FLAGS(0x04); /* read */
    data   PT_LOAD FLAGS(0x06); /* read + write */
}

SECTIONS
{
    /* The TinkerOS UEFI loader maps this fixed higher-half address. */
    . = 0xffffffff80000000;

    .text : {
        *(.text .text.*)
    } :text

    . = ALIGN(CONSTANT(MAXPAGESIZE));

    .rodata : {
        *(.rodata .rodata.*)
    } :rodata

    .note.gnu.build-id : {
        *(.note.gnu.build-id)
    } :rodata

    . = ALIGN(CONSTANT(MAXPAGESIZE));

    .data : {
        *(.data .data.*)
    } :data

    /* .bss must stay last so the loader does not write megabytes of zeros. */
    .bss : {
        *(.bss .bss.*)
        *(COMMON)
    } :data

    /DISCARD/ : {
        *(.eh_frame*)
        *(.note .note.*)
        *(.got .got.*)
    }
}
