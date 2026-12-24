! Saturn start-up for the game program. Does what the arcade board's start-up did, minus its RAM tests:
! fresh initialised data, cleared variables and video stand-ins, and the marks the game expects to find.
! The test menu's reset also comes here, so the clean copy of the data must stay in low work RAM.
        .section .saturn.entry,"ax"
        .global _start
_start: mov.l   1f, r15
        mov.l   2f, r1                  ! clear the new code's variables
        mov.l   3f, r2
        mov     #0, r0
4:      cmp/hs  r2, r1
        bt      5f
        mov.l   r0, @r1
        bra     4b
        add     #4, r1
5:      mov.l   6f, r0
        jsr     @r0                     ! video, disc, controls (src/game.c)
        nop
        mov.l   7f, r0
        jmp     @r0
        nop
        .balign 4
1:      .long   __stack
2:      .long   __bss_start
3:      .long   __bss_end
6:      .long   saturn_init
7:      .long   boot_soft_reset

        .section .saturn.text,"ax"
        .balign 4
        .global boot_soft_reset
boot_soft_reset:
        mov     #-16, r0                ! 0xF0: interrupts off
        extu.b  r0, r0
        ldc     r0, sr
        mov.l   a_stack, r15
        mov.l   a_from, r1              ! initialised data: clean copy to its working place
        mov.l   a_to, r2
        mov.l   a_len, r3
        add     #3, r3
        shlr2   r3
1:      mov.l   @r1+, r0
        mov.l   r0, @r2
        dt      r3
        bf/s    1b
        add     #4, r2
        mov.l   a_vars, r1              ! variables
        mov.l   a_vend, r2
        bsr     clear
        nop
        mov.l   a_hw, r1                ! stand-ins for the arcade video memory
        mov.l   a_hwend, r2
        bsr     clear
        nop
        mov.l   a_marks, r1             ! four 'RAM is good' marks, then the original program's checksum;
        mov.l   a_good, r0              ! without the marks the game stops on a hardware error screen
        mov.l   r0, @r1
        mov.l   r0, @(4,r1)
        mov.l   r0, @(8,r1)
        mov.l   r0, @(12,r1)
        mov     #1, r0
        mov.l   r0, @(16,r1)
        mov.l   a_sum, r0
        mov.l   r0, @(20,r1)
        mov.l   a_main, r1
        mov     #0, r0
        ldc     r0, sr                  ! interrupts on
        jsr     @r1
        nop
2:      bra     2b
        nop
! notes where the game was when the refresh began, then goes to the handler in src/game.c
        .balign 4
        .global irq_entry
irq_entry:
        mov.l   r0, @-r15
        mov.l   r1, @-r15
        mov.l   @(8,r15), r0
        mov.l   a_irqpc, r1
        mov.l   r0, @r1
        mov.l   a_irq, r0
        mov.l   @r15+, r1
        jmp     @r0
        mov.l   @r15+, r0
        .balign 4
a_irqpc: .long  irq_pc
a_irq:  .long   on_vblank
clear:  mov     #0, r0
1:      mov.l   r0, @r1
        add     #4, r1
        cmp/hs  r2, r1
        bf      1b
        rts
        nop
        .balign 4
a_stack: .long  __stack
a_from: .long   __data_rom
a_to:   .long   __data_start
a_len:  .long   __data_size
a_vars: .long   __vars_start
a_vend: .long   __vars_end
a_hw:   .long   HW_SPRITES
a_hwend: .long  HW_VREGS + 0x100
a_marks: .long  boot_results
a_good: .long   0x35530f0f
a_sum:  .long   0x345197af
a_main: .long   game_main

! trap 95: takes one off the count of refreshes the game has yet to answer. The interrupt adds to it.
        .balign 4
        .global refresh_trap
refresh_trap:
        mov.l   r0, @-r15
        mov.l   r1, @-r15
        mov     #-16, r0                ! 0xF0: interrupts off until the rte
        extu.b  r0, r0
        ldc     r0, sr
        mov.l   a_due, r1
        mov.l   @r1, r0
        tst     r0, r0
        bt      1f
        add     #-1, r0
        mov.l   r0, @r1
1:      mov.l   @r15+, r1
        mov.l   @r15+, r0
        rte
        nop
        .balign 4
a_due:  .long   v_06060030

! The game's writes to the sound chip. tools/gen.py turns each into a trap: 96 + n stores register n as the chip's
! register number, 112 + n as the value for it. Queue and reader: src/sound.c.
        .macro  sound_number n
        .balign 4
sound_number_\n:
        mov.l   r0, @-r15
        mov.l   r1, @-r15
        mov     r\n, r0
        mov.l   a_reg, r1
        mov.b   r0, @r1
        mov.l   @r15+, r1
        mov.l   @r15+, r0
        rte
        nop
        .endm
        .macro  sound_value n
        .balign 4
sound_value_\n:
        mov.l   r0, @-r15
        mov     r\n, r0
        bra     sound_put
        mov.l   r1, @-r15
        .endm
        .irp    n, 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14
        sound_number \n
        .endr
        .balign 4
a_reg:  .long   snd_reg
        .irp    n, 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14
        sound_value \n
        .endr
        .balign 4
sound_put:
        mov.l   r2, @-r15
        mov.l   r3, @-r15
        extu.b  r0, r2
        mov.l   a_reg2, r1
        mov.b   @r1, r0
        shll8   r0
        or      r0, r2                  ! register << 8 | value
        extu.w  r2, r2
        mov.l   a_head, r1
        mov.l   @r1, r3
        mov.w   c_mask, r0
        and     r3, r0
        add     r0, r0
        mov.l   a_queue, r1
        mov.w   r2, @(r0,r1)
        add     #1, r3
        mov.l   a_head, r1
        mov.l   r3, @r1                 ! after the entry, because the reader can interrupt this
        mov.l   @r15+, r3
        mov.l   @r15+, r2
        mov.l   @r15+, r1
        mov.l   @r15+, r0
        rte
        nop
c_mask: .short  1023
        .balign 4
a_reg2: .long   snd_reg
a_head: .long   snd_head
a_queue: .long  snd_queue
        .global sound_traps
sound_traps:
        .irp    n, 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14
        .long   sound_number_\n
        .endr
        .long   0
        .irp    n, 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14
        .long   sound_value_\n
        .endr
        .long   0
