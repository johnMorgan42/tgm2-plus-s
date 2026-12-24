/* Runs one build of the game program on an SH-2 interpreter with only the memory that build should use.
   Any access outside it stops the run. Logs a digest of the video memory for every frame, every sound
   write, snapshots of the variables, and which program bytes were executed or read.
   usage: sh2run layout.txt inputs.bin outprefix frames [pokefile]
   layout.txt lines: load <addr> <file> | ram <addr> <size> | win <name> <addr> <size> | sym <name> <value> */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <setjmp.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef int32_t s32; typedef uint64_t u64; typedef int64_t s64;
#define NP 0x20000                         /* 4 KB pages over 29 address bits */
static u8 *rd[NP], *wr[NP];
static u8 rcov[0x200000];                 /* data reads: 0-FFFFF ROM or low RAM, then high RAM */
static u8 *cov;                            /* 1 executed, 2 read; indexed by page pointer offset */
typedef struct { char name[16]; u32 a, n; u8 *m; } Win; static Win win[16]; static int nwin;
static u32 r[16], pc, pr, gbr, vbr, mach, macl, sr; static u64 icount; static int frame;
static u8 onchip[512];
static FILE *fsnd, *ffrm, *fvar;
static u32 vars, vars_n, irqh, entry, stack, hw_io, hw_snd, hw_v, code_a, code_n;
static u32 inp = 0xffffffff;
static u8 ee[512]; 
static struct { int cs, clk, st, n; u32 sh; int op, ad, dout, wen; } e = {0};
static jmp_buf jb; static int probing; static u32 fault;
static struct { u32 here, there, n; } map[32]; static int nmap;
static u32 canon(u32 v) {                  /* translate an address of this layout to the arcade one */
  int i; for (i = 0; i < nmap; i++) { if (v - map[i].here < map[i].n) return v - map[i].here + map[i].there; if ((v ^ 0x20000000) - map[i].here < map[i].n) return ((v ^ 0x20000000) - map[i].here + map[i].there) ^ 0x20000000; }
  return v; }
static FILE *ftr; static u64 whash; static void wlog(u32 v) { if (ftr) fprintf(ftr, "%x\n", v); whash = (whash ^ v) * 0x100000001b3ull; whash ^= whash >> 29; }
static void die(const char *w, u32 a) { int i; if (probing) { fault = w[0]; longjmp(jb, 1); } fflush(0); printf("STOP %s %08x pc %08x pr %08x frame %d\n", w, a, pc, pr, frame);
  for (i = 0; i < 16; i++) printf("r%d=%08x%c", i, r[i], i % 8 == 7 ? '\n' : ' '); exit(2); }
static void ee_w(u8 d) {                   /* 93C56, 8-bit wide */
  int di = d >> 5 & 1, clk = d >> 6 & 1, cs = d >> 7 & 1;
  if (!cs) { e.st = 0; e.dout = 1; }
  else if (clk && !e.clk) switch (e.st) {
    case 0: if (di) { e.st = 1; e.n = 0; e.sh = 0; } break;
    case 1: e.sh = e.sh << 1 | di; if (++e.n == 11) { e.op = e.sh >> 9; e.ad = e.sh & 255; e.n = 0;
        if (e.op == 2) { e.st = 2; e.dout = 0; } else if (e.op == 1) { e.st = 3; e.sh = 0; }
        else { if (e.op == 3) { if (e.wen) ee[e.ad] = 0xff; } else { int s = e.sh >> 7 & 3; if (s == 3) e.wen = 1; if (s == 0) e.wen = 0; } e.st = 4; e.dout = 1; } } break;
    case 2: e.dout = ee[e.ad] >> (7 - e.n) & 1; if (++e.n == 8) { e.n = 0; e.ad = (e.ad + 1) & 255; } break;
    case 3: e.sh = e.sh << 1 | di; if (++e.n == 8) { if (e.wen) ee[e.ad] = e.sh; e.st = 4; e.dout = 1; } break; }
  e.clk = clk; e.cs = cs; }
static int irqline; static u32 watch;
static u32 io_r(u32 o, int n) { u32 v = o < 4 ? inp : (e.dout ? 0xffffffff : 0xefffffff); return v << (o & 3) * 8 >> (32 - n * 8); }
static u32 rdN(u32 a, int n) {
  if (a >= 0xfffffe00) { u32 v = 0; int i; for (i = 0; i < n; i++) v = v << 8 | onchip[(a & 511) + i]; return v; }
  if (a >= 0x40000000 || a & (n - 1)) die("read", a);
  a &= 0x1fffffff; 
  if (a - hw_io < 8) return io_r(a - hw_io, n);
  if (a - hw_snd < 8) return 0;
  if (a - (hw_v + 0xdc) < 4) return 0;
  if (probing && a >= 0x1000 && (a < 0x00400000 || a >> 20 == 0x135)) { int k; for (k = 0; k < nmap && a - map[k].here >= map[k].n; k++); if (k == nmap) die("read", a); }   /* gaps between tables */
  if (probing && a < 0x1000) return 0;
  if (a < 0x1000) {                        /* null pointer: ROM vectors on the arcade board, boot ROM on the Saturn */
    static u32 seen[64]; static int ns; int i; for (i = 0; i < ns && seen[i] != pc; i++); if (i == ns && ns < 64 && !probing) { seen[ns++] = pc; printf("null read %08x at %08x frame %d\n", a, pc - code_a, frame); }
    if (!rd[0]) { static const u8 bios[4] = { 0x20, 0, 2, 0 }; u32 v = 0; for (i = 0; i < n; i++) v = v << 8 | bios[(a + i) & 3]; return v; } }
  u8 *p = rd[a >> 12]; if (!p) die("read", a); p += a;
  rcov[(a & 0xfffff) | (a >= 0x06000000 ? 0x100000 : 0)] = n;
  if (a - code_a < code_n) { int i; for (i = 0; i < n; i++) cov[a - code_a + i] |= 2; }
  if (ftr) { u32 v = n == 1 ? *p : n == 2 ? p[0] << 8 | p[1] : (u32)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; fprintf(ftr, "  read %x = %x\n", canon(a), n == 4 ? canon(v) : v); }
  return n == 1 ? *p : n == 2 ? p[0] << 8 | p[1] : (u32)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static void wrN(u32 a, u32 v, int n) {
  if (probing) { wlog(canon(a)); wlog(n == 4 ? canon(v) : n == 2 ? (u16)v : (u8)v); }
  if (a >= 0xfffffe00) { int i; for (i = 0; i < n; i++) onchip[(a & 511) + i] = v >> (n - 1 - i) * 8; return; }
  if (a >= 0x40000000 || a & (n - 1)) die("write", a);
  a &= 0x1fffffff;
  if (watch && (a & ~3u) == (watch & 0x1ffffffc)) printf("write %08x = %x (%d) pc %08x pr %08x frame %d\n", a, v, n, pc, pr, frame);
  if (a - hw_io < 8) { if (a - hw_io == 4 && n == 1) ee_w(v); else die("io write", a); return; }
  if (a - hw_snd < 8) { fprintf(fsnd, "%d %x %x %x\n", frame, a - hw_snd, v, n); return; }
  if (a - (hw_v + 0xdc) < 4) { if (a == hw_v + 0xdd && !(v & 0xc0)) irqline = 0; return; }
  if (a == vars + 0xc) v = 0;            /* idle counter that seeds the randomiser: pinned, as FIXSEED does in MAME */
  u8 *p = wr[a >> 12];
  if (probing && a < 0x36304) die("write", a);
  if (!p && rd[a >> 12]) {                 /* writes to ROM do nothing on the arcade board; list who does it */
    static u32 seen[256]; static int ns; int i; for (i = 0; i < ns && seen[i] != pc; i++);
    if (i == ns && ns < 256) { seen[ns++] = pc; printf("rom write %05x at %05x%s\n", canon(a), pc - code_a, probing ? " (probe)" : ""); } return; }
  if (!p) die("write", a); p += a;
  if (n == 1) *p = v; else if (n == 2) { p[0] = v >> 8; p[1] = v; } else { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; } }
#define T (sr & 1)
#define ST(x) (sr = (sr & ~1u) | !!(x))
#define RN r[i >> 8 & 15]
#define RM r[i >> 4 & 15]
static u32 slotpc; 
static void step(void);
static void slot(u32 to) { icount++; u32 s = pc; pc = s; slotpc = 1; step(); slotpc = 0; pc = to; }
static u32 reset_at, saturn_start; static int booting; static void arcade_reset(void);
static void step(void) { if (watch && pc == watch) printf("at %08x r0=%08x r3=%08x r4=%08x r14=%08x pr=%08x f%d\n", pc, r[0], r[3], r[4], r[14], pr, frame);
  if (pc == reset_at) { if (saturn_start) { if (!booting) { booting = 1; printf("reset, frame %d\n", frame); } } else { arcade_reset(); printf("reset, frame %d\n", frame); return; } }
  if (booting && pc == entry) { int j; booting = 0; for (j = 0; j < 15; j++) r[j] = 0; }
  u32 a = pc & 0x1fffffff; u8 *p = rd[a >> 12]; if (!p) die("fetch", pc); p += a;
  if (a - code_a < code_n) { cov[a - code_a] |= 1; cov[a - code_a + 1] |= 1; }
  else if (!booting) die("fetch outside program", pc);
  u32 i = p[0] << 8 | p[1], n = i >> 8 & 15, m = i >> 4 & 15, d = i & 15, b = i & 255; s32 sb = (int8_t)b; u32 t; u32 me = pc;
  icount++; if (probing) wlog(canon(pc)); pc += 2;
  switch (i >> 12) {
  case 0: switch (d) {
    case 2: r[n] = m == 0 ? sr : m == 1 ? gbr : vbr; return;
    case 3: t = me + 4 + r[n]; if (m == 0) { pr = me + 4; slot(t); return; } if (m == 2) { slot(t); return; } break;
    case 4: wrN(r[0] + r[n], r[m], 1); return; case 5: wrN(r[0] + r[n], r[m], 2); return; case 6: wrN(r[0] + r[n], r[m], 4); return;
    case 7: macl = r[n] * r[m]; icount++; return;
    case 8: if (i == 8) { ST(0); return; } if (i == 0x18) { ST(1); return; } if (i == 0x28) { mach = macl = 0; return; } break;
    case 9: if (i == 9) return; if (i == 0x19) { sr &= ~0x301u; return; } if (m == 2) { r[n] = T; return; } break;
    case 10: r[n] = m == 0 ? mach : m == 1 ? macl : pr; return;
    case 11: if (i == 0xb) { slot(pr); return; } if (i == 0x2b) { u32 q = rdN(r[15], 4), s = rdN(r[15] + 4, 4); r[15] += 8; icount += 2; slot(q); sr = s & 0x3f3; return; } break;
    case 12: r[n] = (int8_t)rdN(r[0] + r[m], 1); return; case 13: r[n] = (int16_t)rdN(r[0] + r[m], 2); return; case 14: r[n] = rdN(r[0] + r[m], 4); return;
    case 15: { s64 x = (s32)rdN(r[n], 4); r[n] += 4; s64 y = (s32)rdN(r[m], 4); r[m] += 4; s64 z = ((s64)mach << 32 | macl) + x * y; mach = z >> 32; macl = z; return; } } break;
  case 1: wrN(r[n] + d * 4, r[m], 4); return;
  case 2: switch (d) {
    case 0: wrN(r[n], r[m], 1); return; case 1: wrN(r[n], r[m], 2); return; case 2: wrN(r[n], r[m], 4); return;
    case 4: t = r[m]; r[n] -= 1; wrN(r[n], t, 1); return; case 5: t = r[m]; r[n] -= 2; wrN(r[n], t, 2); return; case 6: t = r[m]; r[n] -= 4; wrN(r[n], t, 4); return;
    case 7: { int q = r[n] >> 31, mm = r[m] >> 31; sr = (sr & ~0x301u) | q << 8 | mm << 9 | (q ^ mm); return; }
    case 8: ST(!(r[n] & r[m])); return; case 9: r[n] &= r[m]; return; case 10: r[n] ^= r[m]; return; case 11: r[n] |= r[m]; return;
    case 12: t = r[n] ^ r[m]; ST(!(t >> 24) || !(t >> 16 & 255) || !(t >> 8 & 255) || !(t & 255)); return;
    case 13: r[n] = r[n] >> 16 | r[m] << 16; return; case 14: macl = (u16)r[n] * (u16)r[m]; return; case 15: macl = (int16_t)r[n] * (int16_t)r[m]; return; } break;
  case 3: switch (d) {
    case 0: ST(r[n] == r[m]); return; case 2: ST(r[n] >= r[m]); return; case 3: ST((s32)r[n] >= (s32)r[m]); return;
    case 4: { u32 oq = sr >> 8 & 1, mm = sr >> 9 & 1, q = r[n] >> 31, t0, c; r[n] = r[n] << 1 | T; t0 = r[n];
      if (oq == mm) { r[n] -= r[m]; c = r[n] > t0; } else { r[n] += r[m]; c = r[n] < t0; }
      q = q ^ mm ^ c; /* Q = msb ^ M ^ carry */ sr = (sr & ~0x101u) | q << 8 | (q == mm); return; }
    case 5: { u64 z = (u64)r[n] * r[m]; mach = z >> 32; macl = z; icount++; return; } case 13: { icount++; s64 z = (s64)(s32)r[n] * (s32)r[m]; mach = z >> 32; macl = z; return; }
    case 6: ST(r[n] > r[m]); return; case 7: ST((s32)r[n] > (s32)r[m]); return; case 8: r[n] -= r[m]; return;
    case 10: { u32 x = r[n] - r[m], y = x - T; int c = x > r[n] || y > x; r[n] = y; ST(c); return; }
    case 11: { s32 z; ST(__builtin_sub_overflow((s32)r[n], (s32)r[m], &z)); r[n] = z; return; }
    case 12: r[n] += r[m]; return;
    case 14: { u32 x = r[n] + r[m], y = x + T; int c = x < r[n] || y < x; r[n] = y; ST(c); return; }
    case 15: { s32 z; ST(__builtin_add_overflow((s32)r[n], (s32)r[m], &z)); r[n] = z; return; } } break;
  case 4: switch (b) {
    case 0x00: case 0x20: ST(r[n] >> 31); r[n] <<= 1; return; case 0x01: ST(r[n] & 1); r[n] >>= 1; return; case 0x21: ST(r[n] & 1); r[n] = (s32)r[n] >> 1; return;
    case 0x04: r[n] = r[n] << 1 | r[n] >> 31; ST(r[n] & 1); return; case 0x05: ST(r[n] & 1); r[n] = r[n] >> 1 | r[n] << 31; return;
    case 0x24: t = r[n] >> 31; r[n] = r[n] << 1 | T; ST(t); return; case 0x25: t = r[n] & 1; r[n] = r[n] >> 1 | (u32)T << 31; ST(t); return;
    case 0x08: r[n] <<= 2; return; case 0x18: r[n] <<= 8; return; case 0x28: r[n] <<= 16; return;
    case 0x09: r[n] >>= 2; return; case 0x19: r[n] >>= 8; return; case 0x29: r[n] >>= 16; return;
    case 0x10: ST(--r[n] == 0); return; case 0x11: ST((s32)r[n] >= 0); return; case 0x15: ST((s32)r[n] > 0); return;
    case 0x0b: t = r[n]; pr = me + 4; slot(t); return; case 0x2b: t = r[n]; slot(t); return;
    case 0x02: t = mach; goto push; case 0x12: t = macl; goto push; case 0x22: t = pr; goto push; case 0x03: t = sr; goto push; case 0x13: t = gbr; goto push; case 0x23: t = vbr; push: r[n] -= 4; wrN(r[n], t, 4); return;
    case 0x06: mach = rdN(r[n], 4); r[n] += 4; return; case 0x16: macl = rdN(r[n], 4); r[n] += 4; return; case 0x26: pr = rdN(r[n], 4); r[n] += 4; return;
    case 0x07: sr = rdN(r[n], 4) & 0x3f3; r[n] += 4; return; case 0x17: gbr = rdN(r[n], 4); r[n] += 4; return; case 0x27: vbr = rdN(r[n], 4); r[n] += 4; return;
    case 0x0a: mach = r[n]; return; case 0x1a: macl = r[n]; return; case 0x2a: pr = r[n]; return; case 0x0e: sr = r[n] & 0x3f3; return; case 0x1e: gbr = r[n]; return; case 0x2e: vbr = r[n]; return; } break;
  case 5: r[n] = rdN(r[m] + d * 4, 4); return;
  case 6: switch (d) {
    case 0: r[n] = (int8_t)rdN(r[m], 1); return; case 1: r[n] = (int16_t)rdN(r[m], 2); return; case 2: r[n] = rdN(r[m], 4); return; case 3: r[n] = r[m]; return;
    case 4: t = (int8_t)rdN(r[m], 1); r[m] += 1; r[n] = t; return; case 5: t = (int16_t)rdN(r[m], 2); r[m] += 2; r[n] = t; return; case 6: t = rdN(r[m], 4); r[m] += 4; r[n] = t; return;
    case 7: r[n] = ~r[m]; return; case 8: t = r[m]; r[n] = (t & 0xffff0000) | (t & 255) << 8 | (t >> 8 & 255); return; case 9: t = r[m]; r[n] = t << 16 | t >> 16; return;
    case 10: { u32 x = 0 - r[m], y = x - T; int c = x > 0 || y > x; r[n] = y; ST(c); return; } case 11: r[n] = 0 - r[m]; return;
    case 12: r[n] = (u8)r[m]; return; case 13: r[n] = (u16)r[m]; return; case 14: r[n] = (int8_t)r[m]; return; case 15: r[n] = (int16_t)r[m]; return; } break;
  case 7: r[n] += sb; return;
  case 8: switch (n) {
    case 0: wrN(r[m] + d, r[0], 1); return; case 1: wrN(r[m] + d * 2, r[0], 2); return; case 4: r[0] = (int8_t)rdN(r[m] + d, 1); return; case 5: r[0] = (int16_t)rdN(r[m] + d * 2, 2); return;
    case 8: ST(r[0] == (u32)sb); return; case 9: if (T) { pc = me + 4 + sb * 2; icount += 2; } return; case 11: if (!T) { pc = me + 4 + sb * 2; icount += 2; } return;
    case 13: if (T) slot(me + 4 + sb * 2); return; case 15: if (!T) slot(me + 4 + sb * 2); return; } break;
  case 9: r[n] = (int16_t)rdN(me + 4 + b * 2, 2); return;
  case 10: slot(me + 4 + ((s32)(i << 20) >> 19)); return;
  case 11: pr = me + 4; slot(me + 4 + ((s32)(i << 20) >> 19)); return;
  case 12: switch (n) {
    case 0: wrN(gbr + b, r[0], 1); return; case 1: wrN(gbr + b * 2, r[0], 2); return; case 2: wrN(gbr + b * 4, r[0], 4); return;
    case 4: r[0] = (int8_t)rdN(gbr + b, 1); return; case 5: r[0] = (int16_t)rdN(gbr + b * 2, 2); return; case 6: r[0] = rdN(gbr + b * 4, 4); return;
    case 7: r[0] = (me & ~3u) + 4 + b * 4; return; case 8: ST(!(r[0] & b)); return; case 9: r[0] &= b; return; case 10: r[0] ^= b; return; case 11: r[0] |= b; return; } break;
  case 13: r[n] = rdN((me & ~3u) + 4 + b * 4, 4); return;
  case 14: r[n] = sb; return; }
  pc = me; die("bad instruction", i); }
static u32 crctab[256];
static u32 crc(const u8 *p, u32 n) { u32 c = ~0u; while (n--) c = crctab[(c ^ *p++) & 255] ^ c >> 8; return ~c; }
static u32 data_a, data_n; static u8 *data_copy;
/* The arcade start-up in short: fresh data, cleared variables and video memory, 'RAM is good' marks, checksum. */
static void arcade_reset(void) {
  static const u32 m[6] = { 0x35530f0f, 0x35530f0f, 0x35530f0f, 0x35530f0f, 1, 0x345197af }; int i;
  memcpy(rd[data_a >> 12] + data_a, data_copy, data_n); memset(rd[vars >> 12] + vars, 0, vars_n);
  for (i = 0; i < nwin; i++) memset(rd[win[i].a >> 12] + win[i].a, 0, win[i].n);
  for (i = 0; i < 6; i++) wrN(vars + 0x175a8 + i * 4, m[i], 4);
  for (i = 0; i < 15; i++) r[i] = 0;
  pc = entry; r[15] = stack; sr = 0; pr = 0xdead0000; }
int main(int ac, char **av) {
  char l[400], w[16], x[300]; u32 a, n; int i, j; FILE *f = fopen(av[1], "r"), *fi = fopen(av[2], "rb"); if (getenv("SKIP")) fseek(fi, 4 * atoi(getenv("SKIP")), 0); int frames = atoi(av[4]);
  for (i = 0; i < 256; i++) { u32 c = i; for (j = 0; j < 8; j++) c = c & 1 ? 0xedb88320 ^ c >> 1 : c >> 1; crctab[i] = c; }
  u32 budget = 464273;             /* cycles per frame: 28.636 MHz at 61.68 Hz, counted the way MAME does */
  while (fgets(l, sizeof l, f)) {
    if (sscanf(l, "ram %x %x", &a, &n) == 2) { u8 *m = calloc(1, n); for (i = 0; i < (int)(n >> 12); i++) rd[(a >> 12) + i] = wr[(a >> 12) + i] = m - a; }
    else if (sscanf(l, "rom %x %x", &a, &n) == 2) { u8 *m = malloc(n); memset(m, 0xdb, n); for (i = 0; i < (int)(n >> 12); i++) rd[(a >> 12) + i] = m - a; }
    else if (sscanf(l, "load %x %299s", &a, x) == 2) { FILE *g = fopen(x, "rb"); int c; if (!g) die(x, a); while ((c = getc(g)) != EOF) { rd[a >> 12][a] = c; a++; } fclose(g); }
    else if (sscanf(l, "map %x %x %x", &a, &n, &i) == 3) { map[nmap].here = a; map[nmap].there = n; map[nmap++].n = i; }
    else if (sscanf(l, "win %15s %x %x", w, &a, &n) == 3) { strcpy(win[nwin].name, w); win[nwin].a = a & 0x1fffffff; win[nwin++].n = n; }
    else if (sscanf(l, "eeprom %299s", x) == 1) { FILE *g = fopen(x, "rb"); fread(ee, 1, 256, g); fclose(g); }
    else if (sscanf(l, "sym %15s %x", w, &a) == 2) {
      if (!strcmp(w, "vars")) vars = a; if (!strcmp(w, "varsize")) vars_n = a; if (!strcmp(w, "irq")) irqh = a; if (!strcmp(w, "entry")) entry = a; if (!strcmp(w, "stack")) stack = a;
      if (!strcmp(w, "io")) hw_io = a & 0x1fffffff; if (!strcmp(w, "sound")) hw_snd = a & 0x1fffffff; if (!strcmp(w, "vregs")) hw_v = a & 0x1fffffff; if (!strcmp(w, "code")) code_a = a; if (!strcmp(w, "codesize")) code_n = a; if (!strcmp(w, "reset")) reset_at = a; if (!strcmp(w, "start")) saturn_start = a; if (!strcmp(w, "data")) data_a = a; if (!strcmp(w, "datasize")) data_n = a;
      if (!strcmp(w, "budget")) budget = a; } }
  if (getenv("WATCH")) watch = strtoul(getenv("WATCH"), 0, 16);
  cov = calloc(1, code_n); struct { int f; u32 o, v, n; } pk[256]; int npk = 0;
  if (ac > 5) { FILE *g = fopen(av[5], "r"); while (fgets(l, sizeof l, g)) if (sscanf(l, "%d %x %x %u", &pk[npk].f, &pk[npk].o, &pk[npk].v, &pk[npk].n) == 4) npk++; }
  snprintf(x, 300, "%s.sound", av[3]); fsnd = fopen(x, "w"); snprintf(x, 300, "%s.frames", av[3]); ffrm = fopen(x, "w"); snprintf(x, 300, "%s.vars", av[3]); fvar = fopen(x, "wb");
  if (saturn_start) { u32 k; for (k = 0; k < vars_n; k += 4) wrN(vars + k, 0xa5a5a5a5, 4); pc = reset_at; }   /* junk in RAM, then the real start-up code */
  else { data_copy = malloc(data_n); memcpy(data_copy, rd[data_a >> 12] + data_a, data_n); arcade_reset(); }
  if (getenv("PROBE")) printf("probe after %d frames\n", frames);
  for (frame = 1; frame <= frames; frame++) {
    u8 q[4]; if (fread(q, 1, 4, fi) == 4) inp = (u32)q[0] << 24 | q[1] << 16 | q[2] << 8 | q[3];
    for (i = 0; i < npk; i++) if (pk[i].f == frame) wrN(vars + pk[i].o, pk[i].v, pk[i].n);
    /* ASSIST: keep the games alive and moving up: every 100 frames empty both playfields but for three full
       bottom rows (cleared by the next piece) and add to both levels */
    if (getenv("ASSIST") && frame % 100 == 0) { static const u32 fld[2] = { 0x18608, 0x18c38 }, lev[2] = { 0x4bba, 0x4f6e }; int k, y, c;
      for (k = 0; k < 2; k++) { u8 *q = rd[vars >> 12] + vars; if (q[fld[k] + 1] != 1 || q[fld[k] + 72 + 1] != 1) continue;
        for (y = 1; y < 21; y++) for (c = 1; c < 11; c++) { u8 *z = q + fld[k] + y * 72 + c * 6; memset(z, 0, 6); if (y < 4) z[1] = 0x12; }
        y = q[lev[k]] << 8 | q[lev[k] + 1]; if (y > 0 && y < 990) { y += atoi(getenv("ASSIST")); q[lev[k]] = y >> 8; q[lev[k] + 1] = y; } } }
    if (getenv("LEVELS") && frame % 500 == 0) { u8 *q = rd[vars >> 12] + vars; printf("frame %d levels %d %d\n", frame, q[0x4bba] << 8 | q[0x4bbb], q[0x4f6e] << 8 | q[0x4f6f]); }
    u64 end = icount + budget; irqline = 1;
    while (icount < end) { if (irqline && (sr >> 4 & 15) < 4) { r[15] -= 4; wrN(r[15], sr, 4); r[15] -= 4; wrN(r[15], pc, 4); sr = (sr & ~0xf0u) | 4 << 4; pc = irqh; } u64 was = icount; step(); if (booting) icount = was; }   /* start-up is not timed */
    if (getenv("PCLOG")) printf("f%d pc %08x pr %08x\n", frame, pc, pr);
    fprintf(ffrm, "%d", frame);
    for (i = 0; i < nwin; i++) { a = win[i].a; fprintf(ffrm, " %08x", crc(rd[a >> 12] + a, win[i].n)); } putc('\n', ffrm);
    if (getenv("VRAM") && frame % atoi(getenv("VRAM")) == 0) { static FILE *fv; static const u32 sz[4] = { 0x10000, 0x5000, 0x200, 0x100 }; if (!fv) { snprintf(x, 300, "%s.vram", av[3]); fv = fopen(x, "wb"); }   /* for video/ref */
      for (i = 0; i < 4; i++) for (a = 0; a < sz[i]; a += 4) { u8 *p = rd[(win[i].a + a) >> 12] + win[i].a + a, s[4] = { p[3], p[2], p[1], p[0] }; fwrite(s, 1, 4, fv); } }
    if (getenv("DUMP") && atoi(getenv("DUMP")) == frame) { snprintf(x, 300, "%s.dump", av[3]); f = fopen(x, "wb"); fwrite(rd[win[0].a >> 12] + win[0].a, 1, 0x5000, f); fwrite(rd[vars >> 12] + vars, 1, vars_n, f); fclose(f); }
    if ((frame + (getenv("SKIP") ? atoi(getenv("SKIP")) : 0)) % 200 == 0) { u8 *p = rd[vars >> 12] + vars; for (a = 0; a < vars_n; a += 4) { u8 s[4] = { p[a + 3], p[a + 2], p[a + 1], p[a] }; fwrite(s, 1, 4, fvar); } } }
  if (getenv("PROBE")) {                   /* call every routine on its own from the state reached, with made-up arguments */
    FILE *g = fopen(getenv("PROBE"), "r"); u32 fn, k, t; static u8 hi[0x100000]; u8 *hr = rd[0x6000] + 0x06000000; memcpy(hi, hr, sizeof hi);
    static u8 vi[4][0x10000]; for (i = 0; i < nwin; i++) memcpy(vi[i], rd[win[i].a >> 12] + win[i].a, win[i].n = i ? win[i].n : 0x10000);
    static const u32 ptrs[] = { 0x06064898, 0x06064bec, 0x060ce000 };   /* player 1, player 2, scratch space */
    snprintf(x, 300, "%s.probe", av[3]); f = fopen(x, "w");
    while (fscanf(g, "%x", &fn) == 1) for (t = 0; t < 12; t++) {
      u32 seed = fn * 2654435761u + t * 40503; memcpy(hr, hi, sizeof hi); for (i = 0; i < nwin; i++) memcpy(rd[win[i].a >> 12] + win[i].a, vi[i], win[i].n); memset(onchip, 0, sizeof onchip); memset(&e, 0, sizeof e);
      for (k = 0; k < 16; k++) { seed = seed * 1103515245 + 12345; u32 q = seed >> 16; r[k] = 0;
        if (k >= 4 && k < 8) { u32 v = (q & 15) < 7 + (k == 4) * 6 ? ptrs[(q >> 4) % 3] : (q >> 4) % (t < 6 ? 12 : 300);
          if (k == 4 && t < 4) v = ptrs[t % 3];
          int m; r[k] = v; for (m = 0; m < nmap; m++) if (v - map[m].there < map[m].n) { r[k] = v - map[m].there + map[m].here; break; } } }
      sr = 0xf0; r[15] = stack - 0x4000; pr = 0x05fffffc; mach = macl = 0; pc = code_a + fn; whash = 1469598103934665603ull; fault = 0; irqline = 0; frame = 0;
      { char key[40]; sprintf(key, "%x:%u,", fn, t); ftr = 0;      /* PTRACE=fn:trial,fn:trial, writes every step of those calls to a file */
        if (getenv("PTRACE") && strstr(getenv("PTRACE"), key)) { snprintf(x, 300, "%s.%x.trace", av[3], fn); ftr = fopen(x, "w"); } }
      u64 st = icount; probing = 1; if (!setjmp(jb)) while (pc != 0x05fffffc && icount - st < 60000) step(); probing = 0; if (ftr) fclose(ftr); ftr = 0;
      fprintf(f, "%05x %u %s %llu %016llx r0=%x\n", fn, t, fault ? "fault" : pc == 0x05fffffc ? "ok" : "long", (unsigned long long)(icount - st), (unsigned long long)whash, canon(r[0])); }
    fclose(f); }
  snprintf(x, 300, "%s.cov", av[3]); f = fopen(x, "wb"); fwrite(cov, 1, code_n, f); fclose(f);
  snprintf(x, 300, "%s.rcov", av[3]); f = fopen(x, "wb"); fwrite(rcov, 1, sizeof rcov, f); fclose(f);
  printf("ran %d frames, %llu cycles\n", frames, (unsigned long long)icount); return 0; }
