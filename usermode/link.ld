/* Linker script for ZurichOS user programs */

ENTRY(_start)

SECTIONS
{
    . = 0x08048000;

    .text :
    {
        *(.text)
        *(.text.*)
    }

    .rodata :
    {
        *(.rodata)
        *(.rodata.*)
    }

    .data :
    {
        *(.data)
        *(.data.*)
    }

    .bss :
    {
        *(.bss)
        *(.bss.*)
        *(COMMON)
    }

    _end = .;
    PROVIDE(end = .);
}
