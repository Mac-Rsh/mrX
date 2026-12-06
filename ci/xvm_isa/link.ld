/* SPDX-License-Identifier: Apache-2.0 */
ENTRY(_start)
SECTIONS
{
    .text 0 : { *(.text .text.*) }
    . = 0x10000;
    .data : { *(.data .data.* .rodata .rodata.* .sdata .sdata.*) }
    .bss : { *(.bss .bss.* .sbss .sbss.* COMMON) }
    ASSERT(_start == 0, "XVM starts at PC zero")
    ASSERT(SIZEOF(.text) <= 0x10000, "XVM ROM overlaps RAM")
    ASSERT(. <= 0x11000, "XVM RAM overflow")
}
