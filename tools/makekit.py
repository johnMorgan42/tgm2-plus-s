"""Describe how to make the Saturn program out of the arcade one, without including any of the arcade one.

usage: makekit.py prog.bin saturn.elf MAIN.BIN GAME.BIN kit.json

The game's own code and data reach the Saturn unchanged but for three things, and kit.json lists only those:
  copy    [file, to, from, length]: where each part of the arcade program goes (file 0: MAIN.BIN, 1: GAME.BIN)
  moved   places of 32-bit addresses that change because the part they point to moved, one list per distance
  own     [file, to, bytes]: this project's own code, and the few instructions of the game that it replaces
Lists of places are written as differences, seven bits to a byte, lowest first, top bit set when more follow.
"""
import base64, json, os, struct, subprocess, sys
prog, elf, main, game, out = sys.argv[1:]
P = open(prog, 'rb').read(); files = [open(main, 'rb').read(), open(game, 'rb').read()]
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from layout import *
nm = subprocess.run([os.environ.get('CROSS', '/opt/sh/bin/sh-elf-') + 'nm', elf], capture_output=True, text=True, check=True).stdout
sym = {l.split()[2]: int(l.split()[0], 16) for l in nm.splitlines() if len(l.split()) == 3}
L = lambda b, a: struct.unpack_from('>I', b, a)[0]
MAIN = 0x06004000; CODE_AT = sym['__code_start'] - MAIN; DATA_AT = sym['__data_rom'] - MAIN
FIX = sym['fix_effect_colours'] - MAIN

copy = [(0, CODE_AT, CODE[0], CODE[1] - CODE[0]), (0, DATA_AT, INIT[0], INIT[1] - INIT[0]), (0, FIX, 0x3b340, 0x3c)]
cend = CONST[1]
while P[cend - 1] == 0: cend -= 1
cend = cend + 3 & ~3
copy.append((1, 0, CONST[0], cend - CONST[0]))
# the data package without the background maps, which only the picture converter needs
at = cend - CONST[0]; o = PACK[0]                       # objcopy leaves the gap between the two sections in the file
at = len(files[1]) - (PACK[1] - PACK[0] - sum(9600 * (4 if L(P, m) & 0x100000 else 2) for m in {L(P, 0x68b58 + i * 4) for i in range(11)}))
for m in sorted({L(P, 0x68b58 + i * 4) for i in range(11)}):
    copy.append((1, at, o, m + 8 - o)); at += m + 8 - o; o = m + 8 + 9600 * (4 if L(P, m) & 0x100000 else 2)
copy.append((1, at, o, PACK[1] - o)); at += PACK[1] - o
assert at == len(files[1]), (at, len(files[1]))

made = [bytearray(len(f)) for f in files]; origin = [{}, {}]
for f, to, frm, n in copy:
    made[f][to:to + n] = P[frm:frm + n]
# every pointer in the game that moved: same place, a value that differs by one of a few distances
moved = {}; own = []
inside = [[(to, to + n) for g, to, frm, n in copy if g == f] for f in (0, 1)]
dist = {sym['__code_start'] - CODE_RAM, sym['__data_start'] - INIT_RAM, 0x00200000 - CONST[0]}
off = 0x00206000 - PACK[0]; dist.add(off)
for m in sorted({L(P, 0x68b58 + i * 4) for i in range(11)}): off -= 9600 * (4 if L(P, m) & 0x100000 else 2); dist.add(off)
hw = {0x23000000: 'HW_IO', 0x23100000: 'HW_SOUND', 0x24000000: 'HW_SPRITES', 0x24040000: 'HW_PALETTE', 0x24050000: 'HW_ZOOM', 0x2405ff00: 'HW_VREGS', 0x24060000: 'HW_GFXROM'}
dist |= {sym[n] - a for a, n in hw.items()}
for f, new in enumerate(files):
    i = 0
    while i < len(new):
        if new[i] == made[f][i]: i += 1; continue
        hit = None
        for s in range(max(0, i - 3), i + 1):            # some pointers are only 2-byte aligned
            if s % 2 or s + 4 > len(new) or not any(a <= s and s + 4 <= b for a, b in inside[f]): continue
            d = L(new, s) - L(made[f], s)
            if d in dist: hit = (s, d); break
        if hit:
            s, d = hit; moved.setdefault(d, []).append((f, s)); struct.pack_into('>I', made[f], s, L(new, s)); i = s + 4; continue
        a = i & ~1; game_part = any(x <= a < y for x, y in inside[f] if x != FIX); b = a + 2
        if game_part:                                    # only the words that really differ
            while b < len(new) and new[b:b + 2] != made[f][b:b + 2] and b - a < 12: b += 2
        else:
            b = min([x for x, y in inside[f] if x > a] + [len(new)])
        own.append((f, a, new[a:b] if game_part else new[a:b].rstrip(b'\0'), game_part)); made[f][a:b] = new[a:b]; i = b
assert [bytes(m) for m in made] == files
inner = [(f, a, d) for f, a, d, g in own if g]
print('moved', {hex(d): len(v) for d, v in moved.items()})
print('own code', sum(len(d) for f, a, d, g in own if not g), 'bytes; in the game', len(inner), 'places,', sum(len(d) for _, _, d in inner), 'bytes, longest', max(len(d) for _, _, d in inner))
if '-v' in os.environ.get('KIT', ''):
    for f, a, d in inner: print(f, hex(a + (MAIN if f == 0 else 0)), d.hex())
def places(v):
    o = bytearray(); last = 0
    for f, s in sorted(v):
        n = (f * len(files[0]) + s - last) // 2; last = f * len(files[0]) + s
        while n > 127: o.append(n & 127 | 128); n >>= 7
        o.append(n)
    return base64.b64encode(o).decode()
json.dump(dict(sizes=[len(f) for f in files], copy=copy, moved=[[d, places(v)] for d, v in moved.items()],
               own=[[f, a, base64.b64encode(d).decode()] for f, a, d, _ in own]), open(out, 'w'), separators=(',', ':'))
print('kit', os.path.getsize(out), 'bytes')
