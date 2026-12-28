#!/usr/bin/env python3
"""Checks the VDP2 access timing in src/*.c against the rules of the VDP2 manual that emulators do not enforce (3.3).
usage: cycles.py src/sprites.c   (registers 10-1E, both banks split)"""
import re, sys
r = {int(a, 16): int(v, 16) for a, v in re.findall(r'VDP2\((0x1[02468ACE])\) = (0x[0-9A-F]{4});', open(sys.argv[1]).read())}
assert len(r) == 8, r
bank = [[r[0x10 + b * 4 + t // 4 * 2] >> (12 - t % 4 * 4) & 15 for t in range(8)] for b in range(4)]
bad = 0
for name, x, y in ('A', *bank[:2]), ('B', *bank[2:]):
    for t in range(8):
        cpu = x[t] == 14, y[t] == 14; q = (t - 1) % 8
        if cpu[0] != cpu[1]: bad += 1; print('bank %s step %d: processor in one half only' % (name, t))
        elif cpu[0] and not (x[q] == y[q] == 14 or x[q] == y[q] == 15): bad += 1; print('bank %s step %d: the step before is not free' % (name, t))
print('%d faults' % bad); sys.exit(bad > 0)
