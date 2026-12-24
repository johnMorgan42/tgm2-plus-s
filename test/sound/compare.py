#!/usr/bin/env python3
"""Compares the Saturn's sound with the reference: compare.py saturn.raw reference.raw
Prints, per half second, the loudness of both and how alike their spectra are (1: the same)."""
import sys
import numpy as np
a, b = (np.fromfile(f, '<i2').reshape(-1, 2).astype(float) for f in sys.argv[1:3]); n = min(len(a), len(b)); a, b = a[:n], b[:n]
print('peaks', abs(a).max(), abs(b).max(), 'clipped', (abs(a) >= 32767).sum())
# delay: the player applies the writes one refresh later
ea, eb = (np.convolve((x ** 2).sum(1), np.ones(64), 'same')[::64] ** .5 for x in (a, b))
k = max(range(-10, 60), key=lambda d: np.dot(ea[60 + d:len(ea) - 60 + d], eb[60:len(eb) - 60])); print('delay %.1f ms' % (k * 64 / 44.1))
a = np.roll(a, -k * 64, 0); win = np.hanning(2048)[:, None]; N = 22050; out = []
def spec(x):
    f = [np.abs(np.fft.rfft(x[i:i + 2048] * win, axis=0)) for i in range(0, len(x) - 2048, 1024)]
    e = np.array(f); edges = np.unique(np.geomspace(2, 1024, 40).astype(int))
    return np.sqrt(np.add.reduceat(e ** 2, edges, axis=1)[:, :-1])
for i in range(0, n - N, N):
    x, y = a[i:i + N], b[i:i + N]; rx, ry = (np.sqrt((u ** 2).mean()) for u in (x, y))
    if ry < 20 and rx < 20: continue
    X, Y = spec(x).ravel(), spec(y).ravel(); out.append((i / 44100, 20 * np.log10(rx + 1), 20 * np.log10(ry + 1), X @ Y / np.sqrt(X @ X * (Y @ Y) + 1)))
for t, x, y, c in out if len(out) < 60 or '-v' in sys.argv else sorted(out, key=lambda o: o[3])[:12]: print('%6.1f s  %5.1f dB  %5.1f dB  difference %5.1f  alike %.3f' % (t, x, y, x - y, c))
d = np.array([o[1] - o[2] for o in out]); print('parts', len(out), 'level difference median %.2f spread %.2f' % (np.median(d), d.std()), 'alike median %.3f, lowest %.3f' % (np.median([o[3] for o in out]), min(o[3] for o in out)))
