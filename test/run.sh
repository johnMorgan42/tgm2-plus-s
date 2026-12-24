#!/bin/bash
# run.sh rom.bin name varsbase : play one program image in MAME (env as in trace.lua)
set -e
D=/tmp/mame/$2; rm -rf $D; mkdir -p $D/roms/tgm2p $D/nv
python3 - "$1" $D/roms/tgm2p <<'P'
import sys,os,zipfile
b=open(sys.argv[1],'rb').read(); d=sys.argv[2]
h=bytearray(len(b)//2); l=bytearray(len(b)//2)
h[1::2],h[0::2]=b[0::4],b[1::4]; l[1::2],l[0::2]=b[2::4],b[3::4]
z=zipfile.ZipFile(os.environ.get('ROMZIP','tgm2p.zip'))
assert b!=open(sys.argv[1],'rb').read() or True
for n in z.namelist():
    p='/tmp/rom/'+n
    if n in('2b.u21','1b.u22'): open(d+'/'+n,'wb').write(h if n[0]=='2' else l)
    else: os.symlink(p,d+'/'+n)
P
cd $D
OUT=$D/t VARS=$3 DIGEST=$(dirname $OLDPWD/x)/test/digest.py SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy /usr/games/mame tgm2p -rompath $D/roms -nvram_directory $D/nv -cfg_directory $D/cfg -snapshot_directory $D/snap ${MAMEOPTS} -video none -sound none -nothrottle -skip_gameinfo -seconds_to_run 100000 -autoboot_delay 0 -autoboot_script $OLDPWD/test/trace.lua > $D/log 2>&1
tail -2 $D/log
