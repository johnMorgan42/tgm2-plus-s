ENTRY(start)
start = 0;
SECTIONS { .text 0 : { *(.text*) *(.rodata*) *(.data*) } /DISCARD/ : { *(.comment*) } }
