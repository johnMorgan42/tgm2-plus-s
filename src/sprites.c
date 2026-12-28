/* Turns the arcade's sprite list into VDP1 drawing commands, once per refresh, and works out what the background
 * layer should show. The arcade video memory is ordinary RAM here (HW_* in ld/saturn.ld); the game still writes it
 * exactly as it did on the arcade board.
 *
 * Colours: 16-colour sprites use a colour table in VDP1 memory holding finished RGB values, so any number of arcade
 * palettes can be on screen. The few 256-colour sprites (the playfield frames) use the second half of colour RAM.
 * See-through sprites are always drawn straight onto the background, so they become palette-type dots with their own
 * priority, and VDP2 blends those with the background: 8 levels, set in sprites_init.
 */
#include "hw.h"

extern u32 HW_SPRITES[] __asm__("HW_SPRITES"), HW_PALETTE[] __asm__("HW_PALETTE"), HW_VREGS[] __asm__("HW_VREGS");
extern u16 HW_ZOOM[] __asm__("HW_ZOOM");
extern const u32 r_68b58[11] __asm__("r_68b58"); /* the game's background maps */

struct spr   { u32 tile; u16 first; u8 pieces, kind; };
struct piece { u8 x, y, w8, h; u32 data; u16 size8, vram; };
struct file  { u32 magic, sprites, pieces, data; struct spr s[]; };
enum { FLAT16, DEEP, STRIP, PICTURE, SOLID };

/* VDP1 memory: start command, two command lists, two sets of colour tables, then a store of recently used pictures */
#define MAXCMD  508
#define LIST(b) (0x00020 + (b) * MAXCMD * 32)
#define LUT(b)  (0x08000 + (b) * 0x1000)        /* 128 tables of 16 colours each */
#define STRIPLUT 0x0A000
#define STORE   0x0A020
#define STORE_END 0x80000

#define SEE     0x47FF                          /* see-through black: priority bit, level in bits 11-13, colour 2047 */
#define DEEP0   1024                            /* colour RAM for three 256-colour palettes */

u32 spr_count, spr_missing, spr_loaded, spr_late, spr_missed;

static struct spr *S;
static struct piece *P;
static const u8 *D;
/* the item animations: the same kind of file, in the cartridge. Their numbers follow those of the main file. */
static struct spr *S2;
static struct piece *P2;
static const u8 *D2;
static u32 NS, NP;
static struct job items;
static u32 items_sum, items_at, items_tried, items_should;     /* added up so far, and how far */
#define SPR(k)   ((k) < NS ? &S[k] : &S2[(k) - NS])
#define PIECE(i) ((i) < NP ? &P[i] : &P2[(i) - NP])
#define HASH 4096
static u16 hash[HASH];
static u8 round5[256];                          /* 8-bit to 5-bit colour */
static u8 fade5[3][256];                        /* the same, after the arcade's final blend */
static int fade[4] = { 0, 0, 0, -1 };
static u32 bank;                                /* list being written */
static u8 lut_of[2][256];                       /* colour table for a palette, plain and faded */
static u32 lut_made[2][256 / 32], luts;
static struct { int pal; u32 used; int dirty; u16 c[256]; } deep[3];
static u16 backdrop[240];
static u32 now;                                 /* refresh counter */

static u8 raw[19200] __attribute__((aligned(4)));

void video_init(void)
{
    VDP2(0x00) = 0;
    for (int i = 0x0E; i < 0x120; i += 2) VDP2(i) = 0;
    VDP2(0x0E) = 0x1300;                /* 2048 colours, both VRAM banks split */
    for (u32 a = 0; a < 0x80000; a += 4) R32(VRAM + a) = 0;
    for (u32 a = 0; a < 0x1000; a += 2) R16(CRAM + a) = 0;
    /* Who may read the video memory in each of the eight steps of a cycle: E the processor, F nobody, 0/1 maps, 4/5 cells.
     * A step for the processor has to be one in both halves of bank A or B, and the step before its first one has to be
     * free in both (VDP2 manual, 3.3). A real console shows stripes and wrong cells otherwise; emulators do not.
     * test/cycles.py checks these numbers. */
    VDP2(0x10) = 0xEEEE; VDP2(0x12) = 0x4FEE;           /* A0, A1: NBG0 cells */
    VDP2(0x14) = 0xEEEE; VDP2(0x16) = 0x4FEE;
    VDP2(0x18) = 0xFFFE; VDP2(0x1A) = 0x4FFE;           /* B0: NBG0 cells */
    VDP2(0x1C) = 0x01FE; VDP2(0x1E) = 0x45FE;           /* B1: NBG0 cells, both maps, the font */
    VDP2(0x30) = 0x0000;                /* NBG0: 2-word names */
    VDP2(0x32) = 0x80EF;                /* NBG1: 1-word names, cells at the font */
    VDP2(0x40) = VDP2(0x42) = (0x78000 / 0x4000) * 0x0101;
    VDP2(0x44) = VDP2(0x46) = (0x7C000 / 0x2000) * 0x0101;
    VDP2(0x78) = VDP2(0x7C) = 1;        /* no zoom */
    VDP2(0x88) = VDP2(0x8C) = 1;
    VDP2(0xAC) = 0x8000 | (0x7F000 / 2) >> 16;          /* a backdrop colour for every line */
    VDP2(0xAE) = (0x7F000 / 2) & 0xFFFF;
    VDP2(0xE0) = 0x0522;                /* sprites: RGB and palette mixed, type 2; blend those with priority <= 5 */
    VDP2(0xF0) = 0x0506;                /* normal dots 6, see-through dots 5 */
    VDP2(0xF8) = 0x0704;                /* text 7, background 4 */
    VDP2(0xEC) = 0x0040;                /* blend sprites only, by the sprite's level */
    static const u8 share[8] = { 3, 29, 25, 21, 17, 13, 9, 6 };     /* of 32: background; LEVELS in creator/sprites.js */
    for (int i = 0; i < 8; i += 2) VDP2(0x100 + i) = (share[i + 1] - 1) << 8 | (share[i] - 1);
    text_init();
    R16(CRAM + 2047 * 2) = 0x0421;

    VDP1(0x00) = 0;                     /* one field per picture, 16 bits per dot */
    VDP1(0x02) = 0;                     /* swap and erase at every refresh, until sprites_commit takes over */
    VDP1(0x04) = 0;                     /* draw when told */
    VDP1(0x06) = 0;                     /* erase to 'nothing' */
    VDP1(0x08) = 0;
    VDP1(0x0A) = (320 / 8) << 9 | 239;
    for (u32 a = 0; a < 0x40; a += 4) R32(VRAM1 + a) = 0;
    R16(VRAM1) = 0x8000;
    for (int k = 0; k < 16; k++) R16(VRAM1 + STRIPLUT + k * 2) = k < 8 ? SEE | k << 11 : 0;
    VDP2(0x20) = 0x0102;
    VDP2(0x00) = 0x8010;                /* display on, 320x240 */
}

/* ---- picture store. The pictures of blocks, line-clear effects and playfield frames are unpacked once at start-up and
 * stay: an effect needs dozens of new ones within a few refreshes. The others share a ring behind them, where the oldest
 * is thrown out first, but never one used in the last two refreshes. ---- */
#define RING 1024                                               /* more than there are pieces */
static struct { u16 piece; u16 start; u32 used; } ring[RING];   /* start in units of 8 bytes */
static u32 r_head, r_count, store_at, store_lo = STORE;         /* oldest entry, entries, next free address, start of the ring */
static u16 ring_of[2048];
#define KEPT 0xFFFF

static int keep(u32 tile) { return (tile >= 0x18200 && tile < 0x19600) || (tile >= 0x19900 && tile < 0x19B00); }

static void unpack(const u8 *s, u8 *o, u32 n)
{
    u8 *e = o + n;
    while (o < e) {
        u32 c = *s++;
        if (c < 128) { do *o++ = *s++; while (c--); }
        else { const u8 *b = o - 1 - *s++; c = (c & 127) + 3; do *o++ = *b++; while (--c); }
    }
}

static u32 room(const struct piece *p) { return (p->size8 * 8 + 31) & ~31; }    /* addresses in steps of 32 */

static void put(u32 i, u32 at)
{
    struct piece *p = PIECE(i);
    unpack((i < NP ? D : D2) + p->data, raw, p->size8 * 8);
    vu32 *d = (vu32 *)(VRAM1 + at); const u32 *s = (const u32 *)raw;
    for (u32 k = p->size8; k; k--, d += 2, s += 2) { d[0] = s[0]; d[1] = s[1]; }
    p->vram = at / 8;
}

/* address / 8 of a piece in VDP1 memory, or 0 when there is no room */
static u32 fetch(u32 i)
{
    struct piece *p = PIECE(i);
    if (p->vram) { if (ring_of[i] != KEPT) ring[ring_of[i]].used = now; return p->vram; }
    u32 n = room(p), passed = 0;
    if (!r_count) store_at = store_lo;
    while (r_count) {
        u32 old = ring[r_head].start * 8, k = ring[r_head].piece;
        if (store_at > old) {                                   /* free: from here to the end, then from the start to 'old' */
            if (store_at + n <= STORE_END) break;
            store_at = store_lo;
        }
        if (store_at + n <= old) break;
        if (ring[r_head].used + 1 >= now) {                     /* still on screen: step over it */
            if (passed++ > r_count) return 0;
            u32 r = (r_head + r_count) % RING;
            ring[r] = ring[r_head]; ring_of[k] = r;
            store_at = old + room(PIECE(k));
        } else { PIECE(k)->vram = 0; r_count--; }
        r_head = (r_head + 1) % RING;
    }
    if (store_at + n > STORE_END) return 0;
    put(i, store_at);
    u32 r = (r_head + r_count++) % RING;
    ring[r].piece = i; ring[r].start = store_at / 8; ring[r].used = now;
    ring_of[i] = r;
    store_at += n;
    spr_loaded++;
    return p->vram;
}

/* ---- colours ---- */
static u32 table(u32 pal, u32 faded)
{
    u32 bit = 1u << (pal & 31), *m = &lut_made[faded][pal >> 5];
    if (*m & bit) return lut_of[faded][pal];
    if (luts == 128) return 0;
    *m |= bit;
    u32 n = lut_of[faded][pal] = luts++;
    const u32 *c = HW_PALETTE + pal * 16;
    vu32 *o = (vu32 *)(VRAM1 + LUT(bank) + n * 32);
    const u8 *r = faded ? fade5[0] : round5, *g = faded ? fade5[1] : round5, *b = faded ? fade5[2] : round5;
    for (int i = 0; i < 8; i++) {
        u32 x = *c++, y = *c++;
        x = 0x8000 | b[x >> 8 & 255] << 10 | g[x >> 16 & 255] << 5 | r[x >> 24];
        y = 0x8000 | b[y >> 8 & 255] << 10 | g[y >> 16 & 255] << 5 | r[y >> 24];
        *o++ = x << 16 | y;
    }
    return n;
}

static u32 dimmed(u32 c, u32 a)                 /* one colour over black */
{
    return 0x8000 | round5[(c >> 8 & 255) * a >> 8] << 10 | round5[(c >> 16 & 255) * a >> 8] << 5 | round5[(c >> 24) * a >> 8];
}

static u32 dim_table(u32 pal, u32 a)            /* a whole palette over black */
{
    if (luts == 128) return 0;
    const u32 *c = HW_PALETTE + pal * 16;
    for (int i = 0; i < 16; i++) R16(VRAM1 + LUT(bank) + luts * 32 + i * 2) = dimmed(c[i], a);
    return luts++;
}

static int deep_palette(u32 pal, u32 faded)
{
    int k, best = 0, key = pal | faded << 8 | 0x1000;
    for (k = 0; k < 3; k++) if (deep[k].pal == key) break;
    if (k == 3) {
        for (k = 0; k < 3; k++) if (deep[k].used < deep[best].used) best = k;
        k = best; deep[k].pal = key; deep[k].used = 0;
    }
    if (deep[k].used == now) return k;
    deep[k].used = now;
    const u32 *c = HW_PALETTE + pal * 16;
    const u8 *r = faded ? fade5[0] : round5, *g = faded ? fade5[1] : round5, *b = faded ? fade5[2] : round5;
    for (int i = 0; i < 256; i++) {
        u32 x = c[i], v = b[x >> 8 & 255] << 10 | g[x >> 16 & 255] << 5 | r[x >> 24];
        if (v != deep[k].c[i]) { deep[k].c[i] = v; deep[k].dirty = 1; }
    }
    return k;
}

static void set_fade(u32 q)                     /* q: the blend register, RRGGBBaa with aa 0-7F */
{
    int a = (q & 0x7F) * 2, c[3] = { q >> 24, q >> 16 & 255, q >> 8 & 255 };
    if (fade[3] == a && fade[0] == c[0] && fade[1] == c[1] && fade[2] == c[2]) return;
    fade[3] = a;
    for (int i = 0; i < 3; i++) {
        fade[i] = c[i];
        for (int v = 0; v < 256; v++) fade5[i][v] = round5[(v * (256 - a) + c[i] * a) >> 8];
    }
}

static void add(u32 tile, u32 i)
{
    u32 h = tile * 37 & (HASH - 1);
    while (hash[h]) h = (h + 1) & (HASH - 1);
    hash[h] = i + 1;
}

struct job *items_job(void)
{
    if (S2 || !items.sectors) return 0;
    if (job_left(&items)) return &items;
    /* add up what lies in the cartridge, 16 KB per refresh; a wrong tile list could upset everything that draws */
    if (items_at < items.sectors * 2048) {
        const u32 *p = (const u32 *)(CART_ITEM + items_at);
        if (!items_at) cache_purge();
        for (u32 n = 0; n < 16384 && items_at < items.sectors * 2048; n += 2048, items_at += 2048)
            for (int i = 0; i < 128; i++, p += 4) items_sum += p[0] + p[1] + p[2] + p[3];
        return 0;
    }
    if (items_sum != items_should) {            /* read it again, twice at most; then play without */
        items_sum = items_at = 0; items.done = 0; items.sum = 0; items.fresh = 1;
        if (++items_tried == 3) items.sectors = 0;
        return 0;
    }
    const struct file *f = (const struct file *)CART_ITEM;
    items.sectors = 0;
    if (f->magic != 0x53505231 || NP + f->pieces > 2048 || NS + f->sprites > HASH / 2) return 0;
    S2 = (struct spr *)f->s; P2 = (struct piece *)(S2 + f->sprites); D2 = (const u8 *)f + f->data;
    for (u32 i = 0; i < f->sprites; i++) add(S2[i].tile, NS + i);
    return 0;
}

int sprites_init(void)
{
    const struct file *f = (const struct file *)SPR_AT;
    if (f->magic != 0x53505231 || f->pieces > 1024) return -31;
    S = (struct spr *)f->s; P = (struct piece *)(S + f->sprites); D = (const u8 *)f + f->data;
    NS = f->sprites; NP = f->pieces;
    for (u32 i = 0; i < NS; i++) {
        add(S[i].tile, i);
        if (S[i].kind <= STRIP && keep(S[i].tile)) for (u32 k = S[i].first; k < S[i].first + (u32)S[i].pieces; k++) {
            put(k, store_lo); ring_of[k] = KEPT; store_lo += room(&P[k]);
        }
    }
    if (store_lo > STORE_END - 0x10000) return -32;
    for (int v = 0; v < 256; v++) round5[v] = (v * 31 + 127) / 255;
    if (cart) {
        u32 fad, size;
        int r = cd_find("ITEM.BIN", &fad, &size);
        if (r) return r;
        if (size > CART_SONG - CART_ITEM) return -34;
        job_set(&items, fad, size, (u32)UNCACHED(CART_ITEM)); items.part = 2; items_should = cd_sum("ITEM.BIN");
    }
    return 0;
}

/* ---- at the start of the vertical blank: show the last picture, but only once it is finished. Until then the one
 * before stays on screen: the frame buffers swap when told, and every list clears its buffer itself. Returns nonzero when
 * the sprite chip can take a new list. ---- */
static int issued, waited;                      /* a list was started and its picture is not on screen yet; refreshes it took */
int sprites_commit(void)
{
    static int begun;
    now++;
    if (!issued && begun) return 1;
    if (issued && !(VDP1(0x10) & 2) && ++waited < 10) { spr_late++; return 0; }
    begun = 1; issued = waited = 0;
    VDP1(0x02) = 3;                             /* swap at the end of this blank */
    for (int k = 0; k < 3; k++) if (deep[k].dirty) {
        vu32 *o = (vu32 *)(CRAM + (DEEP0 + k * 256) * 2); const u32 *s = (const u32 *)deep[k].c;
        for (int i = 0; i < 128; i++) *o++ = *s++;
        deep[k].dirty = 0;
    }
    vu16 *b = (vu16 *)(VRAM + 0x7F000);
    if (b[0] != backdrop[0] || b[120] != backdrop[120] || b[239] != backdrop[239])
        for (int y = 0; y < 240; y++) b[y] = backdrop[y];
    return 1;
}

static u32 cmd_at;                              /* where the next command goes */
#define CMD(o, v) R32(VRAM1 + cmd_at + (o)) = (v)
#define XY(x, y)  ((u32)(x) << 16 | ((y) & 0xFFFF))

static void picture_layer(void)
{
    /* the one background layer the game uses. The game's map routine is replaced by bg_map_page in game.c, which
       leaves the map's address and position in the first two words of the tile bank */
    const u32 *v = HW_VREGS + 0xE0 / 4;
    bg_wanted = BG_NONE;
    if (!(v[7] & 0x8000)) return;
    const u32 *regs = HW_SPRITES + (v[6] >> 24 & 31) * 0x200;
    u32 pz = regs[0x100 + 0xFC], tb = pz & 0xFF;
    if (tb < 10 || tb > 31) return;
    const u32 *page = HW_SPRITES + tb * 0x200;
    for (int i = 0; i < 11; i++) if (r_68b58[i] == page[0]) {
        u32 frame = (page[1] >> 16) / 15 * 4 + (page[1] & 0xFFFF) / 20;
        if (frame < 32) bg_wanted = i << 8 | frame;
    }
    u32 a = pz >> 8 & 0x3F;                     /* how much of the backdrop shows through */
    bg_dim[0][3] = a ? (a << 2 | a >> 4) + 1 : 0;
}

void sprites_translate(void)
{
    const u32 *v = HW_VREGS + 0xE0 / 4, *lines = HW_SPRITES + (v[7] >> 24 & 31) * 0x200;
    u32 list = LIST(bank), limit = list + (MAXCMD - 8) * 32, post = lines[0x100 + 120], post_pri = v[2] & 15;
    cmd_at = list;
    for (int i = 0; i < 8; i++) lut_made[0][i] = lut_made[1][i] = 0;
    luts = 0; spr_count = 0;

    picture_layer();
    /* final blend: over everything up to a priority. Solid at priority 0 is just the backdrop colour. */
    const u32 *back = lines;
    int solid = 0;
    if (post & 0x80) { if (post_pri) solid = 1; back = lines + 0x100; post = 0; }
    set_fade(post);
    for (int i = 0; i < 3; i++) bg_dim[1][i] = fade[i];
    bg_dim[1][3] = fade[3];
    u32 was = 0, c5 = 0;
    for (int y = 0; y < 240; y++) {
        u32 c = back[y];
        if (c != was || !y) { was = c; c5 = fade5[2][c >> 8 & 255] << 10 | fade5[1][c >> 16 & 255] << 5 | fade5[0][c >> 24]; }
        backdrop[y] = c5;
    }
    bg_dim[0][0] = back[120] >> 24; bg_dim[0][1] = back[120] >> 16 & 255; bg_dim[0][2] = back[120] >> 8 & 255;
    if (solid) bg_wanted = BG_NONE;

    CMD(0, 0x00090000); CMD(4, 0); CMD(8, 0); CMD(12, 0); CMD(16, 0); CMD(20, XY(319, 239)); CMD(24, 0); CMD(28, 0);
    cmd_at += 32;
    CMD(0, 0x000A0000); CMD(4, 0); CMD(8, 0); CMD(12, 0); cmd_at += 32;
    /* clears the frame buffer */
    CMD(0, 0x00040000); CMD(4, 0x00C00000); CMD(8, 0); CMD(12, 0); CMD(16, XY(319, 0)); CMD(20, XY(319, 239)); CMD(24, XY(0, 239)); CMD(28, 0);
    cmd_at += 32;

    const u16 *w = (const u16 *)(HW_SPRITES + 0x3800 / 4);
    for (int i = 0; i < 0x400 && !(solid && post_pri >= 7); i++, w++) {
        const u32 *s = HW_SPRITES + (*w & 0x3FF) * 4;
        u32 pos = s[0], size = s[1], look = s[2];
        int x = (s32)(pos << 22) >> 22, y = (s32)(pos << 6) >> 22;
        if (x > -256 && x < 320 && y > -256 && y < 240 && (look | size)) {   /* the list is all zeros at start-up */
            u32 tile = look & 0x7FFFF, h = tile * 37 & (HASH - 1), pal = look >> 24, k;
            while ((k = hash[h]) && SPR(k - 1)->tile != tile) h = (h + 1) & (HASH - 1);
            if (!k) { if (tile) { spr_missing++; spr_missed = tile; } goto next; }   /* 0: not set up yet */
            const struct spr *e = SPR(k - 1);
            u32 pri = v[2] >> (28 - 4 * (size >> 12 & 3)) & 15, faded = pri <= post_pri;
            if (solid && faded) goto next;
            u32 level = ((const u8 *)v)[look >> 20 & 7];
            u32 zy = HW_ZOOM[size >> 16 & 255], zx = HW_ZOOM[size & 255];
            if (!zx || !zy) goto next;
            spr_count++;
            faded = faded && fade[3];
            if (e->kind == PICTURE) {
                if (e->first != 0xFFFF) { bg_wanted = e->first; bg_dim[0][3] = 0; if (!faded) bg_dim[1][3] = 0; }
                goto next;
            }
            u32 colr = 0, mode = 0x88;
            int see = 0;
            switch (e->kind) {
            case STRIP: colr = STRIPLUT / 8; break;
            case DEEP: colr = DEEP0 + deep_palette(pal, faded) * 256; mode = 0xA0; break;
            case FLAT16: case SOLID:
                if (level & 0x3F) see = 1;
                break;
            }
            u32 id = e->first + (k - 1 < NS ? 0 : NP);
            const struct piece *p = PIECE(id);
            for (u32 n = 0; n < e->pieces; n++, p++, id++) {
                if (cmd_at >= limit) goto done;
                int px = p->x, py = p->y, pw = p->w8 * 8, ph = p->h, zoomed = zx != 0x400 || zy != 0x400;
                if (e->kind == SOLID) pw = p->w8;
                int x0 = x + px, y0 = y + py, x1 = x0 + pw, y1 = y0 + ph;
                if (zoomed) {
                    x0 = x + (px * 0x400 + (int)zx - 1) / (int)zx; x1 = x + ((px + pw) * 0x400 + (int)zx - 1) / (int)zx;
                    y0 = y + (py * 0x400 + (int)zy - 1) / (int)zy; y1 = y + ((py + ph) * 0x400 + (int)zy - 1) / (int)zy;
                    if (x1 <= x0 || y1 <= y0) continue;
                }
                if (x0 >= 320 || y0 >= 240 || x1 <= 0 || y1 <= 0) continue;
                if (e->kind == SOLID) {
                    u32 c = HW_PALETTE[pal * 16 + (id < NP ? D : D2)[p->data]];
                    if (see) c = (level & 0x3F) < 16 ? SEE : dimmed(c, 255 - ((level & 0x3F) * 4));
                    else c = faded ? 0x8000u | fade5[2][c >> 8 & 255] << 10 | fade5[1][c >> 16 & 255] << 5 | fade5[0][c >> 24] : dimmed(c, 256);
                    CMD(0, 0x00040000); CMD(4, 0x00C00000 | c); CMD(8, 0);
                    CMD(12, XY(x0, y0)); CMD(16, XY(x1 - 1, y0)); CMD(20, XY(x1 - 1, y1 - 1)); CMD(24, XY(x0, y1 - 1)); CMD(28, 0);
                    cmd_at += 32;
                    continue;
                }
                u32 at = fetch(id);
                if (!at) { spr_missing++; spr_missed = tile; continue; }
                if (e->kind == FLAT16) colr = (LUT(bank) + (see ? dim_table(pal, 255 - (level & 0x3F) * 4) : table(pal, faded)) * 32) / 8;
                CMD(0, zoomed ? 0x00010000 : 0); CMD(4, mode << 16 | colr); CMD(8, at << 16 | p->w8 << 8 | ph);
                CMD(12, XY(x0, y0)); CMD(16, 0); CMD(20, XY(x1 - 1, y1 - 1)); CMD(24, 0); CMD(28, 0);
                cmd_at += 32;
            }
        }
next:
        if (*w & 0x4000) break;
    }
done:
    CMD(0, 0x80000000);
}

/* start drawing. The frame buffers swap one line after the mark for the vertical blank goes away, and a list that is
 * started before that is cut off. The swap also clears 'finished' (bit 1); if it should not, wait about three lines. */
void sprites_draw(void)
{
    R16(VRAM1 + 2) = LIST(bank) / 8;
    R16(VRAM1) = 0x5000;                        /* go straight to the list */
    for (u16 t = timer(); (VDP2(4) & 8) && (u16)(timer() - t) < TIMER_FRAME / 8; ) ;
    for (u16 t = timer(); (u16)(timer() - t) < 14 || ((VDP1(0x10) & 2) && (u16)(timer() - t) < 42); ) ;
    VDP1(0x04) = 1;
    bank ^= 1; issued = 1;
}
