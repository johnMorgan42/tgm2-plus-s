"""play.py arcade|saturn|moved inputs outprefix frames [pokefile] : run a build in sh2run"""
import sys,subprocess,os,tempfile
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from compare import syms,secs
which,inp,out,frames=sys.argv[1:5]; B=os.path.join(os.path.dirname(os.path.abspath(__file__)),'../build/')
elf=B+which+'.elf'; S=syms(elf); X=secs(elf)
L=['ram 06000000 100000']
if which=='saturn': L.append('rom 200000 100000')   # nothing should write here: such writes are listed
else:
    v=S['HW_SPRITES']&0x1fffffff
    L+=['ram %x 10000'%v,'ram %x 5000'%(v+0x40000),'ram %x 1000'%(v+0x50000),'ram %x 1000'%(v+0x5f000),'ram %x 20000'%(v+0x60000)]
    L+=['rom 0 100000'] if which!='probe' else ['rom 13570000 100000']
d=tempfile.mkdtemp()
for n,(a,sz) in X.items():
    if n.startswith(('.game','.saturn')) and n!='.game_vars':
        f=d+'/'+n; subprocess.run(['/opt/sh/bin/sh-elf-objcopy','-O','binary','-j',n,elf,f],check=True); L.append('load %x %s'%(S['__data_rom'] if which=='saturn' and n=='.game_data' else a,f))
for n,k,z in(('sprites','HW_SPRITES',0x5000),('palette','HW_PALETTE',0x5000),('zoom','HW_ZOOM',0x200),('vregs','HW_VREGS',0x100)): L.append('win %s %x %x'%(n,S[k],z))
for n,v in dict(vars=S['__vars_start'],varsize=0x519b4,irq=S['irq_vblank'],entry=S['game_main'],stack=S['__stack'],io=S['HW_IO'],sound=S['HW_SOUND'],vregs=S['HW_VREGS'],code=S['__code_start'],codesize=X['.game_code'][1],budget=int(os.environ.get('BUDGET','464273'))).items(): L.append('sym %s %x'%(n,v))
L.append('sym reset %x'%S['boot_soft_reset'])
if which=='saturn': L.append('sym start 1')
L.append('sym data %x'%X['.game_data'][0]); L.append('sym datasize %x'%X['.game_data'][1])
if which in('arcade','moved'): L.append('load 0 '+B+which+'.rom')
L.append('eeprom /tmp/rom/tgm2p.default.nv')
SA=syms(B+'arcade.elf'); XA=secs(B+'arcade.elf')
for n in X:
    if n.startswith('.game') and n in XA: L.append('map %x %x %x'%(X[n][0],XA[n][0],X[n][1]+(1 if n=='.game_vars' else 0)))
for k,n in(('HW_SPRITES',0x10000),('HW_PALETTE',0x5000),('HW_ZOOM',0x200),('HW_VREGS',0x100),('HW_IO',8),('HW_SOUND',8)): L.append('map %x %x %x'%(S[k],SA[k],n))
L.append('map %x %x %x'%(S['__stack']-0x8000,SA['__stack']-0x8000,0x8000))
L.append('map %x %x %x'%(S['fix_effect_colours'],SA['fix_effect_colours'],0x3c))
open(out+'.layout','w').write('\n'.join(L)+'\n')
sys.exit(subprocess.run([B+'sh2run',out+'.layout',inp,out,frames]+sys.argv[5:]).returncode)
