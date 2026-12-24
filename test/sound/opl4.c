/* Reference for the sound: plays a log of writes to the arcade's sound chip (OPL4, sample voices only) with the
 * original samples. opl4 97ts_snd.u52 writes.txt samples out.raw ; log lines: time in samples, register, value (hex).
 * The game puts music on the right output and effects on the left; the arcade adds the two up, and so does this.
 * Output: 44100 Hz, two equal channels, 16 bits. The envelope is left out because all samples of this game use the same one:
 * at once to full volume, at once to silence. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* The board gives its chip 28.636 MHz instead of the usual 33.8688, so everything sounds 2.9 semitones lower */
#define CLOCK (57.272727 / 2 / 33.8688)
static unsigned char rom[0x400000], reg[256];
static struct { int on, bits, start, loop, len; double pos, step; } v[24];
static double db[1024];
static double sample(int c, int i)
{
    if (i >= v[c].len) i -= v[c].len - v[c].loop;
    const unsigned char *p = rom + v[c].start;
    return v[c].bits ? (short)(p[i * 2] << 8 | p[i * 2 + 1]) : (short)(p[i] << 8);
}
static void put(int r, int x)
{
    int old = reg[r]; reg[r] = x;
    if (r < 0x20 || r >= 0x80) return;
    int c = (r - 8) % 24, oct = (signed char)(reg[0x38 + c]) >> 4;
    v[c].step = CLOCK * .5 * pow(2, oct) * (1 + ((reg[0x38 + c] & 7) << 7 | reg[0x20 + c] >> 1) / 1024.);
    if (r >= 0x68 && (x & 0x80) && !(old & 0x80)) {
        const unsigned char *h = rom + (reg[8 + c] | (reg[0x20 + c] & 1) << 8) * 12;
        v[c].bits = h[0] >> 6; v[c].start = (h[0] & 63) << 16 | h[1] << 8 | h[2];
        v[c].loop = h[3] << 8 | h[4]; v[c].len = 65536 - (h[5] << 8 | h[6]); v[c].pos = 0; v[c].on = 1;
    }
    if (r >= 0x68 && !(x & 0x80)) v[c].on = 0;
}
int main(int n, char **a)
{
    if (n < 5) return 1;
    FILE *f = fopen(a[1], "rb"), *w = fopen(a[2], "r"), *o = fopen(a[4], "wb");
    if (!f || !w || !o || fread(rom, 1, sizeof rom, f) != sizeof rom) return 1;
    for (int i = 0; i < 1024; i++) db[i] = pow(10, -i * .09375 / 20);
    long at = -1, end = atol(a[3]); int r = 0, x = 0;
    if (fscanf(w, "%ld %x %x", &at, &r, &x) != 3) at = end;
    for (long t = 0; t < end; t++) {
        while (at <= t) { put(r, x); if (fscanf(w, "%ld %x %x", &at, &r, &x) != 3) at = end; }
        double l = 0;
        for (int c = 0; c < 24; c++) if (v[c].on) {
            int i = v[c].pos, pan = (signed char)(reg[0x68 + c] << 4) >> 4, m = reg[0xF9] >> (pan > 0 ? 3 : 0) & 7, e = (reg[0x50 + c] >> 1) * 4 + m * 32; double fr = v[c].pos - i;
            double s = sample(c, i) * (1 - fr) + sample(c, i + 1) * fr;
            if (pan != -8 && m != 7 && e < 1024) l += s * db[e];
            v[c].pos += v[c].step;
            while (v[c].pos >= v[c].len) v[c].pos -= v[c].len - v[c].loop;
        }
        l /= 4;                                 /* 12 dB down, to leave room for the sum */
        short s = l > 32767 ? 32767 : l < -32768 ? -32768 : l;
        fwrite(&s, 2, 1, o); fwrite(&s, 2, 1, o);
    }
    return 0;
}
