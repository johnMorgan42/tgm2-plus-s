/* Every address as in the original: must rebuild to the same bytes. */
CODE_AT = 0x06000000; LINKTAB_AT = 0x313fc; DATA_AT = 0x06030c7c; CONST_AT = 0x36304; PACK_AT = 0x40000;
VARS_AT = 0x06060000; STACK_AT = 0x060d0000;
LOAD_CODE = 0x780; LOAD_LINKTAB = 0x313fc; LOAD_DATA = 0x3141c; LOAD_CONST = 0x36304; LOAD_PACK = 0x40000;
fix_effect_colours = r_3b340;
INCLUDE arcade_hw.ld
SECTIONS { .boot 0 : { *(.boot) } }
INCLUDE game.ld
