/* Test build for the arcade board: code at its Saturn address, and constants, data package, variables
   all somewhere new too, so that a pointer the generator missed goes wrong. */
CODE_AT = 0x06004000; LINKTAB_AT = 0x313fc; DATA_AT = CODE_AT + 0x30c7c; CONST_AT = 0x80120; PACK_AT = 0x8a1a0;
VARS_AT = 0x06066a00; STACK_AT = 0x060d0000;
LOAD_CODE = 0x780; LOAD_LINKTAB = 0x313fc; LOAD_DATA = 0x3141c; LOAD_CONST = CONST_AT; LOAD_PACK = PACK_AT;
fix_effect_colours = r_3b340;
INCLUDE arcade_hw.ld
SECTIONS { .boot 0 : { *(.boot) } }
INCLUDE game.ld
