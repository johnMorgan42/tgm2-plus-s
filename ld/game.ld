/* Shared by every layout. The including script sets CODE_AT, CONST_AT, PACK_AT, VARS_AT, STACK_AT, LOAD_* and HW_*. */
OUTPUT_FORMAT("elf32-sh")
OUTPUT_ARCH(sh2)
SECTIONS {
  .game_code CODE_AT : AT(LOAD_CODE) { __code_start = .; INCLUDE files.ld }
  .linktab LINKTAB_AT : AT(LOAD_LINKTAB) { *(.linktab) }
  .game_data DATA_AT : AT(LOAD_DATA) { __data_start = .; *(.data.game) }
  .game_const CONST_AT : AT(LOAD_CONST) { *(.rodata.const) }
  .game_pack PACK_AT : AT(LOAD_PACK) { *(.rodata.pack) __pack_end = .; }
  .game_vars VARS_AT (NOLOAD) : { __vars_start = .; *(.bss.game) __vars_end = .; }
}
__code_size = SIZEOF(.game_code);
__data_size = 0x4ee5;            /* the original counts the exact bytes, without padding */
__code_rom = LOAD_CODE;
__data_rom = LOAD_DATA;
__stack = STACK_AT;
