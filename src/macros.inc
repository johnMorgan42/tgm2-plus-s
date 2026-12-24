! A store into read-only data: kept in the arcade build, dropped on the Saturn, where that data sits in RAM.
! Also used for ports of the arcade hardware that must keep reading as "ready".
        .macro  rom_store insn:vararg
        .ifdef  SATURN
        nop
        .else
        \insn
        .endif
        .endm
! A store to the sound chip (port: 96 for its register number, 112 for the value), a trap to src/start.s on the Saturn
        .macro  snd_store port, reg, insn:vararg
        .ifdef  SATURN
        trapa   #\port+\reg
        .else
        \insn
        .endif
        .endm
! The game has seen that a refresh began: the arcade clears the mark, the Saturn takes one off the count
        .macro  used_refresh insn:vararg
        .ifdef  SATURN
        trapa   #95
        .else
        \insn
        .endif
        .endm
