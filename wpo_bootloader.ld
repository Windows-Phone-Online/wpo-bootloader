/*
 * Linker script for WPO-Bootloader.efi (ARMv7 Thumb-2 PIE -> PE32 ARMNT).
 * ImageBase = 0x00400000;
 *   PT_LOAD[0] (.text + .rodata) at RVA 0x1000 (RX)
 *   PT_LOAD[1] (.data + .got + .bss) at next 4 KiB page (RW, BSS uninitialized in file)
 */
ENTRY(_start)

PHDRS
{
    text PT_LOAD FLAGS(5); /* R | X */
    data PT_LOAD FLAGS(6); /* R | W */
}

SECTIONS
{
    . = 0x00401000;

    .text : ALIGN(0x1000) {
        *(.text.entry)
        *(.text .text.*)
        *(.rodata .rodata.*)
    } :text

    . = ALIGN(0x1000);

    .data : ALIGN(0x1000) {
        *(.data .data.*)
        *(.got .got.*)
    } :data

    .bss (NOLOAD) : ALIGN(16) {
        *(.bss .bss.* COMMON)
    } :data

    .rel.dyn : {
        *(.rel.dyn)
    } :NONE

    /DISCARD/ : {
        *(.interp .dynamic .dynsym .dynstr .hash .gnu.hash .ARM.exidx* .ARM.extab* .comment .note* .eh_frame*)
    }
}
