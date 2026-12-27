/* SPDX-License-Identifier: GPL-2.0-only */
SECTIONS { . = 0x176984; .text : { KEEP(*(.begin)) KEEP(*(.sent)) *(.text*) *(.rodata*) } . = 0x1e0790; .two : { *(.two*) } .data : { *(.data*) *(.bss*) } /DISCARD/ : { *(.ARM*) *(.comment) *(.note*) } }
