"""mkbios.py MAIN.BIN out.bin : the stand-in start-up ROM with a program behind it"""
import subprocess,sys,os,struct,tempfile
d=os.path.dirname(os.path.abspath(__file__)); t=tempfile.mkdtemp(); X='/opt/sh/bin/sh-elf-'
run=lambda *a: subprocess.run([X+a[0],*a[1:]],check=True)
run('as','--isa=sh2','--big',d+'/bios.s','-o',t+'/b.o')
run('gcc','-m2','-mb','-O2','-ffreestanding','-c',d+'/bios.c','-o',t+'/c.o')
run('gcc','-m2','-mb','-Os','-ffreestanding','-fno-tree-loop-distribute-patterns','-c',d+'/bios_bup.c','-o',t+'/s.o')
lg=subprocess.run([X+'gcc','-m2','-mb','-print-libgcc-file-name'],capture_output=True,text=True).stdout.strip()
run('ld','-T',d+'/bios.ld',t+'/b.o',t+'/c.o',t+'/s.o',lg,'-o',t+'/b.elf')
run('objcopy','-O','binary','-j','.text',t+'/b.elf',t+'/b.bin')
b=open(t+'/b.bin','rb').read(); p=open(sys.argv[1],'rb').read(); p+=b'\0'*(-len(p)%4)
assert len(b)<=0x2000
b=b.ljust(0x2000,b'\0')+struct.pack('>I',len(p)//4)+p
assert len(b)<=0x80000
open(sys.argv[2],'wb').write(b.ljust(0x80000,b'\0'))
