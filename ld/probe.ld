/* Only for test/probe.sh: Saturn-style, but the read-only parts and hardware stand-ins sit at addresses that no
   ordinary number in the game can be mistaken for. */
CODE_AT = 0x06004100; LINKTAB_AT = 0x06039ff0; DATA_AT = CODE_AT + 0x30c7c; CONST_AT = 0x13571000; PACK_AT = 0x13585010;
VARS_AT = 0x06060000; STACK_AT = 0x060d0000;
LOAD_CODE = CODE_AT; LOAD_LINKTAB = LINKTAB_AT; LOAD_DATA = DATA_AT; LOAD_CONST = CONST_AT; LOAD_PACK = PACK_AT;
boot_soft_reset = 0x686;
HW_IO = 0x3b000000; HW_SOUND = 0x3b100000; HW_SPRITES = 0x3c000000; HW_PALETTE = 0x3c040000;
HW_ZOOM = 0x3c050000; HW_VREGS = 0x3c05ff00; HW_GFXROM = 0x3c060000;
INCLUDE game.ld
SECTIONS { .saturn_fixes 0x13660000 : { *fixes.o(.saturn.rodata) } }
