/* Stand-in for the start-up ROM's backup memory library, enough for one small file (up to 840 bytes) next to others.
 * Same calls, results and memory layout as documented for the real one:
 * 64-byte blocks on odd addresses; 0 = "BackUpRam Format" x 4, 1 = unused; a file's first block holds 80000000, name,
 * language, comment, date, size and a list of 16-bit block numbers ending in 0, followed by the first data bytes;
 * the listed blocks hold 4 zero bytes and 60 data bytes each. */
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned u32;
#define B(i) (*(volatile u8 *)(0x20180001 + (i) * 2))
#define BLOCKS 512
static const char head[] = "BackUpRam Format";
struct dir  { char name[12], comment[11]; u8 language; u32 date, size; u16 blocks; };
static u32 get(u32 a, int n) { u32 v = 0; while (n--) v = v << 8 | B(a++); return v; }
static void put(u32 a, u32 v, int n) { while (n--) B(a++) = v >> n * 8; }
static int formatted(void) { for (int i = 0; i < 64; i++) if (B(i) != (u8)head[i & 15]) return 0; return 1; }
static int first(u32 b) { return get(b * 64, 4) == 0x80000000; }
static u32 need(u32 size) { return (size + 29) / 58 + 1; }
static u32 find(const char *n)
{
    for (u32 b = 2; b < BLOCKS; b++) if (first(b)) {
        int i = 0; while (i < 11 && B(b * 64 + 4 + i) == (u8)n[i] && n[i]) i++;
        if (i == 11 || (!n[i] && !B(b * 64 + 4 + i))) return b;
    }
    return 0;
}
static void used(u8 *map)               /* bit per block; follows continuation blocks of larger files */
{
    for (int i = 0; i < 64; i++) map[i] = 0;
    map[0] = 3;
    for (u32 b = 2; b < BLOCKS; b++) if (first(b)) {
        u32 left = need(get(b * 64 + 30, 4)) - 1, conts = left > 14 ? (left - 14 + 29) / 30 : 0, c[20], nc = 0;
        map[b >> 3] |= 1 << (b & 7);
        for (int i = 0; i < 15 && left; i++) { u32 x = get(b * 64 + 34 + i * 2, 2); if (!x) break; map[x >> 3] |= 1 << (x & 7); left--; if (nc < conts && nc < 20) c[nc++] = x; }
        for (u32 k = 0; k < nc; k++) for (int i = 0; i < 30 && left; i++) { u32 x = get(c[k] * 64 + 4 + i * 2, 2); if (!x) break; map[x >> 3] |= 1 << (x & 7); left--; }
    }
}
static u32 count(void) { u8 m[64]; used(m); u32 n = 0; for (u32 b = 0; b < BLOCKS; b++) n += !(m[b >> 3] >> (b & 7) & 1); return n; }
static int selpart(u32 d, u16 n) { (void)n; return d == 0 ? 0 : 1; }
static int format(u32 d) { if (d) return 1; for (u32 i = 0; i < 32768; i++) B(i) = i < 64 ? head[i & 15] : 0; return 0; }
static int stat(u32 d, u32 size, u32 *s)
{
    if (d) return 1;
    if (!formatted()) return 2;
    u32 f = count(); s[0] = 32768; s[1] = 512; s[2] = 64; s[3] = f ? f * 58 - 30 : 0; s[4] = f; s[5] = f / need(size); return 0;
}
static int delete(u32 d, const char *n)
{
    if (d) return 1;
    if (!formatted()) return 2;
    u32 b = find(n); if (!b) return 5;
    put(b * 64, 0, 4); return 0;
}
static int bwrite(u32 d, const struct dir *e, const u8 *p, u8 keep)
{
    if (d) return 1;
    if (!formatted()) return 2;
    u32 old = find(e->name), n = need(e->size), at[16]; u8 m[64];
    if (old && keep) return 6;
    if (count() + (old ? need(get(old * 64 + 30, 4)) : 0) < n) return 4;
    if (old) delete(0, e->name);
    used(m); u32 k = 0;
    for (u32 b = 2; b < BLOCKS && k < n; b++) if (!(m[b >> 3] >> (b & 7) & 1)) at[k++] = b;
    u32 a = at[0] * 64, left = e->size;
    for (int i = 0, z = 0; i < 11; i++) { if (!e->name[i]) z = 1; B(a + 4 + i) = z ? 0 : e->name[i]; }
    B(a + 15) = e->language;
    for (int i = 0; i < 10; i++) B(a + 16 + i) = e->comment[i];
    put(a + 26, e->date, 4); put(a + 30, e->size, 4);
    for (k = 1; k < n; k++) put(a + 32 + k * 2, at[k], 2);
    put(a + 32 + n * 2, 0, 2);
    for (u32 i = 34 + n * 2; i < 64; i++) { B(a + i) = left ? *p++ : 0; if (left) left--; }
    for (k = 1; k < n; k++) for (u32 i = 0; i < 64; i++) { u8 v = 0; if (i >= 4 && left) { v = *p++; left--; } B(at[k] * 64 + i) = v; }
    put(a, 0x80000000, 4);
    return 0;
}
static int bread(u32 d, const char *n, u8 *p)
{
    if (d) return 1;
    if (!formatted()) return 2;
    u32 b = find(n); if (!b) return 5;
    u32 a = b * 64, left = get(a + 30, 4), i = 34, k = 0, l[15];
    while (k < 15) { l[k] = get(a + i, 2); i += 2; if (!l[k]) break; k++; }
    while (i < 64 && left) { *p++ = B(a + i++); left--; }
    for (u32 q = 0; q < k; q++) for (i = 4; i < 64 && left; i++) { *p++ = B(l[q] * 64 + i); left--; }
    return 0;
}
static int none(void) { return 1; }
void bios_bup_init(u32 *lib, u32 *work, u16 *conf)
{
    for (int i = 0; i < 0x1000; i++) lib[i] = 0;        /* the real one fills all of both */
    for (int i = 0; i < 0x800; i++) work[i] = 0xA5A5A5A5;
    u32 t[11] = { 0, (u32)selpart, (u32)format, (u32)stat, (u32)bwrite, (u32)bread, (u32)delete, (u32)none, (u32)none, (u32)none, (u32)none };
    for (int i = 0; i < 11; i++) lib[i] = t[i];
    *(u32 **)0x06000354 = lib;
    conf[0] = 1; conf[1] = 1; conf[2] = conf[3] = conf[4] = conf[5] = 0;
}
