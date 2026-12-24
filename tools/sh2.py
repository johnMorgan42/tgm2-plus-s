"""SH-2 instruction decoder that prints GNU assembler syntax."""
def s8(x): return x-256 if x&128 else x
def s12(x): return x-4096 if x&2048 else x
Z={0x0008:'clrt',0x0009:'nop',0x000b:'rts',0x0018:'sett',0x0019:'div0u',0x001b:'sleep',0x0028:'clrmac',0x002b:'rte'}
N0={0x02:'stc sr,{n}',0x12:'stc gbr,{n}',0x22:'stc vbr,{n}',0x03:'bsrf {n}',0x23:'braf {n}',0x0a:'sts mach,{n}',0x1a:'sts macl,{n}',0x2a:'sts pr,{n}',0x29:'movt {n}'}
N0m={4:'mov.b {m},@(r0,{n})',5:'mov.w {m},@(r0,{n})',6:'mov.l {m},@(r0,{n})',7:'mul.l {m},{n}',12:'mov.b @(r0,{m}),{n}',13:'mov.w @(r0,{m}),{n}',14:'mov.l @(r0,{m}),{n}',15:'mac.l @{m}+,@{n}+'}
N2=['mov.b {m},@{n}','mov.w {m},@{n}','mov.l {m},@{n}',None,'mov.b {m},@-{n}','mov.w {m},@-{n}','mov.l {m},@-{n}','div0s {m},{n}','tst {m},{n}','and {m},{n}','xor {m},{n}','or {m},{n}','cmp/str {m},{n}','xtrct {m},{n}','mulu.w {m},{n}','muls.w {m},{n}']
N3=['cmp/eq {m},{n}',None,'cmp/hs {m},{n}','cmp/ge {m},{n}','div1 {m},{n}','dmulu.l {m},{n}','cmp/hi {m},{n}','cmp/gt {m},{n}','sub {m},{n}',None,'subc {m},{n}','subv {m},{n}','add {m},{n}','dmuls.l {m},{n}','addc {m},{n}','addv {m},{n}']
N4={0x00:'shll',0x01:'shlr',0x04:'rotl',0x05:'rotr',0x08:'shll2',0x09:'shlr2',0x10:'dt',0x11:'cmp/pz',0x15:'cmp/pl',0x18:'shll8',0x19:'shlr8',0x20:'shal',0x21:'shar',0x24:'rotcl',0x25:'rotcr',0x28:'shll16',0x29:'shlr16'}
N4x={0x02:'sts.l mach,@-{n}',0x12:'sts.l macl,@-{n}',0x22:'sts.l pr,@-{n}',0x03:'stc.l sr,@-{n}',0x13:'stc.l gbr,@-{n}',0x23:'stc.l vbr,@-{n}',0x06:'lds.l @{n}+,mach',0x16:'lds.l @{n}+,macl',0x26:'lds.l @{n}+,pr',0x07:'ldc.l @{n}+,sr',0x17:'ldc.l @{n}+,gbr',0x27:'ldc.l @{n}+,vbr',0x0a:'lds {n},mach',0x1a:'lds {n},macl',0x2a:'lds {n},pr',0x0e:'ldc {n},sr',0x1e:'ldc {n},gbr',0x2e:'ldc {n},vbr',0x0b:'jsr @{n}',0x2b:'jmp @{n}',0x1b:'tas.b @{n}'}
N6=['mov.b @{m},{n}','mov.w @{m},{n}','mov.l @{m},{n}','mov {m},{n}','mov.b @{m}+,{n}','mov.w @{m}+,{n}','mov.l @{m}+,{n}','not {m},{n}','swap.b {m},{n}','swap.w {m},{n}','negc {m},{n}','neg {m},{n}','extu.b {m},{n}','extu.w {m},{n}','exts.b {m},{n}','exts.w {m},{n}']
def decode(w,a):
    """Return (text, kind, target). kind: '' plain; b/bs/bc = bra/bsr/conditional; l/w/m = literal .l/.w/mova;
    end = rts,rte,jmp,braf (delay slot follows); call = jsr,bsrf. None when not an instruction."""
    if w in Z: return Z[w],('end' if w in(0xb,0x2b) else ''),None
    h=w>>12; n='r%d'%(w>>8&15); m='r%d'%(w>>4&15); d=w&15; b=w&255; f=dict(n=n,m=m)
    t=None;k=''
    if h==0:
        if b in N0: t=N0[b]; k={0x23:'end',0x03:'call'}.get(b,'')
        else: t=N0m.get(d)
    elif h==1: t='mov.l {m},@(%d,{n})'%(d*4)
    elif h==2: t=N2[d]
    elif h==3: t=N3[d]
    elif h==4:
        if b in N4: t=N4[b]+' {n}'
        elif b in N4x: t=N4x[b]; k={0x0b:'call',0x2b:'end'}.get(b,'')
        elif d==15: t='mac.w @{m}+,@{n}+'
    elif h==5: t='mov.l @(%d,{m}),{n}'%(d*4)
    elif h==6: t=N6[d]
    elif h==7: t='add #%d,{n}'%s8(b)
    elif h==8:
        s=w>>8&15
        if s==0: t='mov.b r0,@(%d,{m})'%d
        elif s==1: t='mov.w r0,@(%d,{m})'%(d*2)
        elif s==4: t='mov.b @(%d,{m}),r0'%d
        elif s==5: t='mov.w @(%d,{m}),r0'%(d*2)
        elif s==8: t='cmp/eq #%d,r0'%s8(b)
        elif s in(9,11,13,15): return {9:'bt',11:'bf',13:'bt/s',15:'bf/s'}[s],'bc',a+4+s8(b)*2
    elif h==9: return 'mov.w {T},'+n,'w',a+4+b*2
    elif h==10: return 'bra','b',a+4+s12(w&0xfff)*2
    elif h==11: return 'bsr','bs',a+4+s12(w&0xfff)*2
    elif h==12:
        s=w>>8&15
        if s==7: return 'mova {T},r0','m',(a&~3)+4+b*4
        t={0:'mov.b r0,@(%d,gbr)'%b,1:'mov.w r0,@(%d,gbr)'%(b*2),2:'mov.l r0,@(%d,gbr)'%(b*4),3:'trapa #%d'%b,4:'mov.b @(%d,gbr),r0'%b,5:'mov.w @(%d,gbr),r0'%(b*2),6:'mov.l @(%d,gbr),r0'%(b*4),8:'tst #%d,r0'%b,9:'and #%d,r0'%b,10:'xor #%d,r0'%b,11:'or #%d,r0'%b,12:'tst.b #%d,@(r0,gbr)'%b,13:'and.b #%d,@(r0,gbr)'%b,14:'xor.b #%d,@(r0,gbr)'%b,15:'or.b #%d,@(r0,gbr)'%b}.get(s)
    elif h==13: return 'mov.l {T},'+n,'l',(a&~3)+4+b*4
    elif h==14: t='mov #%d,{n}'%s8(b)
    if t is None: return None
    return t.format(**f),k,None
