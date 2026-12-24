/* The Saturn layout. 06000000-06003FFF belongs to the console's own routines.
   High work RAM: 06004000 entry, 06004100 game code and initialised data, 0603A000 new code and its variables,
   0605B000 clean copy of the initialised data, 06060000 game variables, 060B19B4-060CFFFF stack, 060D0000 stand-ins
   for the arcade video memory.
   Low work RAM: 00200000 constants, 00206000 data package without the background maps, 00237000 sprites,
   0025E000-002FFFFF the current background. The last two are set in src/hw.h. */
CODE_AT = 0x06004100; LINKTAB_AT = 0x06039ff0; DATA_AT = CODE_AT + 0x30c7c; CONST_AT = 0x00200000; PACK_AT = 0x00206000;
VARS_AT = 0x06060000; STACK_AT = 0x060d0000;
LOAD_CODE = CODE_AT; LOAD_LINKTAB = LINKTAB_AT; LOAD_DATA = 0x0605b000; LOAD_CONST = CONST_AT; LOAD_PACK = PACK_AT;
/* Arcade hardware, pointed at ordinary RAM until the video, sound and controls stages replace the code that uses it. */
HW_SPRITES = 0x060d0000; HW_PALETTE = 0x060e0000; HW_ZOOM = 0x060e5000; HW_VREGS = 0x060e5200;
HW_IO = 0x060e5300; HW_SOUND = 0x060e5308; HW_GFXROM = 0x060e6000;
ENTRY(_start)
SECTIONS {
  .saturn_entry 0x06004000 : { *(.saturn.entry) }
  .saturn_text 0x0603a000 : { *(.saturn.text) *(.saturn.rodata) */c/*.o(.text .text.* .rodata .rodata.* .data .data.*) *libgcc.a:*(.text .text.* .rodata .rodata.*) }
  .saturn_bss (NOLOAD) : { . = ALIGN(16); __bss_start = .; */c/*.o(.bss .bss.*) . = ALIGN(4); __bss_end = .; }
}
INCLUDE game.ld
ASSERT(__bss_end <= 0x06054000, "new code and variables run into the packed effects (FXC in src/hw.h)")
ASSERT(__pack_end <= 0x00237000, "the data package runs into the sprites")
