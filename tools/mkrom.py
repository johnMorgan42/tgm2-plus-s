"""Finish a rebuilt program image. usage: mkrom.py built.bin out.bin [--poison]
Default: pad to 1 MB the way the original chips are padded (repeat the last 32 KB,
with 256 zero bytes at 0xB0000).
--poison: fill every byte the build does not define with junk (needs a map of defined bytes: built.elf)."""
import sys,subprocess
b=bytearray(open(sys.argv[1],'rb').read())
if len(sys.argv)>3:
    import re
    t=subprocess.run(['/opt/sh/bin/sh-elf-objdump','-h',sys.argv[4]],capture_output=True,text=True).stdout.splitlines()
    out=bytearray(b'\xdb\x5b\xdb\x5b'*0x40000)
    for l,n in zip(t,t[1:]):
        f=l.split()
        if len(f)>6 and f[0].isdigit() and 'LOAD' in n:
            lma,sz=int(f[4],16),int(f[2],16); out[lma:lma+sz]=b[lma:lma+sz]
    b=out
else:
    for i in range(len(b),0x100000): b.append(0 if 0xb0000<=i<0xb0100 else b[i-0x8000])
open(sys.argv[2],'wb').write(b)
