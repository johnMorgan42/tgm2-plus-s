! Places where the original program only works because of what happened to lie next to a table.
        .section .saturn.rodata,"a"
        .balign 4
! Several drawing routines look up a colour by (block type - 2). For an empty cell that reads two entries before
! the table, which on the arcade board is the top half of an address, 000A. The address differs here, so
! this copy of the table keeps the original two values in front of it.
        .short  0x000a, 0x785c
        .global fix_effect_colours
fix_effect_colours:
        .incbin "prog.bin", 0x3b340, 0x3c
