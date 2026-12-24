"""Join the two program chips. usage: extract.py tgm2p.zip prog.bin"""
import sys,zipfile,hashlib
z=zipfile.ZipFile(sys.argv[1]); h,l=z.read('2b.u21'),z.read('1b.u22')
o=bytearray(len(h)*2)
# each chip holds byte-swapped 16-bit words; 2b is the high half of every 32 bits
o[0::4],o[1::4]=h[1::2],h[0::2]; o[2::4],o[3::4]=l[1::2],l[0::2]
assert hashlib.md5(o).hexdigest()=='f21d162343f9eb612334a1184c445458','unexpected program version'
open(sys.argv[2],'wb').write(o)
