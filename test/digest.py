import sys,zlib,array
f=open(sys.argv[1],'w'); r=sys.stdin.buffer; n=0
while 1:
    b=r.read(0x5000+0x5000+0x100)
    if len(b)<0xa100: break
    b=array.array('I',b); b.byteswap(); b=b.tobytes()   # MAME hands over 32-bit words in PC byte order
    n+=1; f.write('%d %08x %08x %08x\n'%(n,zlib.crc32(b[:0x5000]),zlib.crc32(b[0x5000:0xa000]),zlib.crc32(b[0xa000:])))
