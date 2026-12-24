! A minimal stand-in for the console's start-up ROM, for running test discs in Mednafen: it copies the program that
! mkbios.py puts behind it to 06004000 and starts it. It is not a replacement for the real one.
        .text
        .long   0x20000200, 0x06002000, 0x20000200, 0x06002000
        .org    0x200
        mov.l   bcr1, r0
        mov.l   @r0, r1
        mov.w   bit15, r2
        tst     r2, r1
        bf      slave
        mov.l   regs, r4                ! memory timing
1:      mov.l   @r4+, r0
        tst     r0, r0
        bt      2f
        mov.l   @r4+, r1
        bra     1b
        mov.l   r1, @r0
2:      mov.l   from, r1
        mov.l   to, r2
        mov.l   @r1+, r3                ! length in words
3:      mov.l   @r1+, r0
        mov.l   r0, @r2
        dt      r3
        bf/s    3b
        add     #4, r2
        mov.l   disc, r0
        jsr     @r0
        nop
        mov.l   to, r0
        jmp     @r0
        nop
slave:  mov.l   sstack, r15
        mov.l   sentry, r0
        mov.l   @r0, r0
        jmp     @r0
        nop
        .align 2
bit15:  .word   0x8000
        .align 2
bcr1:   .long   0xffffffe0
from:   .long   0x20002000
to:     .long   0x06004000
disc:   .long   _bios_disc
sstack: .long   0x06001000
sentry: .long   0x26000250
regs:   .long   regs2
        .org    0x280
regs2:  .long   0xffffffe0, 0xa55a03f1, 0xffffffe4, 0xa55a00fc, 0xffffffe8, 0xa55a5555, 0xffffffec, 0xa55a0078
        .long   0xfffffff0, 0xa55a0008, 0xfffffff8, 0xa55a0036, 0
