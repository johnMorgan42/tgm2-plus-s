/* Backgrounds, and the three pictures the arcade draws as full-screen sprites, on NBG0.
 *
 * The files come from creator/pictures.js (format described there). Rows 0-29 and 32-61 of the plane hold two complete
 * screens: one is shown while the second processor writes the other, and a scroll change in the vertical blank swaps
 * them. Loading runs a few sectors per refresh, so the game keeps going; meanwhile the old background stands still.
 * With a cartridge, the background that usually comes next is read ahead, and the three pictures stay there.
 */
#include "hw.h"

#define CELLS     1200
#define MAP0      0x78000               /* 2 words per cell */
#define NPIC      14
#define PICTURE(id) ((id) >= 11)

struct bg {
    u32 magic, frames, keep, cells, offset, size, sum, most;
    struct { u32 first, count; } tr[60];
    u16 pal[1024];
    u16 map[][CELLS];
};

/* ---- second processor ---- */
#define MAGIC 0x54474247
enum { IDLE, UPLOAD, DRAW, SUM };
static struct { vu32 job, frame, side, bg, fixed[2], sum, bad; } sh __attribute__((aligned(16)));
#define SH (*(__typeof__(sh) *)UNCACHED(&sh))
static u16 pal[1024] __attribute__((aligned(16)));      /* colours of the background in VRAM; use UNCACHED */

static void copy(u32 dst, const void *src, u32 bytes)
{
    vu32 *d = (vu32 *)dst; const u32 *s = src;
    for (u32 n = bytes / 32; n; n--, d += 8, s += 8) {
        d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = s[3];
        d[4] = s[4]; d[5] = s[5]; d[6] = s[6]; d[7] = s[7];
    }
}

/* Reads back what was written and writes again what did not arrive. */
static void check(u32 dst, const void *src, u32 bytes)
{
    const u32 *s = src;
    for (int pass = 0; pass < 4; pass++) {
        u32 wrong = 0;
        for (u32 i = 0; i < bytes / 4; i++) if (((vu32 *)dst)[i] != s[i]) { ((vu32 *)dst)[i] = s[i]; wrong++; }
        SH.fixed[dst >= VRAM + 0x40000] += wrong;
        if (!wrong) break;
    }
}

/* The numbers at the start of the file in use, copied to work RAM and checked there. They decide where and how much is
 * written, so nothing read from a cartridge later can send the writes astray. */
static struct head { u32 magic, frames, keep, cells, offset, size, sum, most; struct { u32 first, count; } tr[33]; } head;
static int sound_head(void)
{
    const struct head *h = &head;
    if (h->magic != MAGIC || !h->frames || h->frames > 32 || h->cells > 0x10000 || h->keep > h->cells || h->most > 0x4000) return 0;
    if ((h->keep + 2 * h->most) * 32 > MAP0 || h->size > BG_ROOM || h->offset > h->size || (h->offset & 3)) return 0;
    if (h->cells * 32 > h->size - h->offset || sizeof(struct bg) + h->frames * CELLS * 2 + h->cells > h->offset) return 0;
    for (u32 i = 0; i < h->frames; i++)
        if (h->tr[i].count > h->most || h->tr[i].first > h->cells || h->keep + h->tr[i].first + h->tr[i].count > h->cells) return 0;
    return 1;
}

static void draw_frame(const struct bg *bg, u32 f, u32 side)
{
    const u8 *cells = (const u8 *)bg + head.offset;
    const u8 *cpal = (const u8 *)bg->map[head.frames];
    const u16 *m = bg->map[f];
    u32 keep = head.keep, first = head.tr[f].first, n = head.tr[f].count;
    u32 base = keep + side * head.most;
    const u8 *tpal = cpal + first;
    if (n) copy(VRAM + base * 32, cells + (keep + first) * 32, n * 32);
    if (n && (base + n) * 32 > 0x40000) check(VRAM + base * 32, cells + (keep + first) * 32, n * 32);
    vu32 *out = (vu32 *)(VRAM + MAP0) + (side ? 32 * 64 : 0);
    /* the map: written once, then read back until all of it is there. One lost entry is a wrong block on screen. */
    for (int pass = 0; pass < 5; pass++) {
        const u16 *q = m; vu32 *o = out; u32 wrong = 0;
        for (int y = 0; y < 30; y++, o += 64)
            for (int x = 0; x < 40; x++) {
                u32 w = *q++, c = w & 0x3FFF;
                if (c >= head.cells) c = 0;
                w = (w & 0xC000) << 16 | (c < keep ? cpal[c] << 16 | c : tpal[c] << 16 | (c + base - keep));
                if (!pass) o[x] = w;
                else if (o[x] != w) { o[x] = w; wrong++; }
            }
        SH.fixed[1] += wrong;
        if (pass && !wrong) break;
    }
}

void slave_main(void)
{
    for (;;) {
        for (vu32 d = 0; d < 20; d++) ;
        u32 job = SH.job;
        if (job == IDLE) continue;
        cache_purge();
        const struct bg *bg = (const struct bg *)SH.bg;
        if (job == UPLOAD) {
            for (u32 i = 0; i < sizeof head / 4; i++) ((u32 *)&head)[i] = ((const u32 *)bg)[i];
            if ((SH.bad = !sound_head())) { SH.job = IDLE; continue; }
            const u8 *from = (const u8 *)bg + head.offset;
            u32 n = head.keep * 32;
            copy(VRAM, from, n);
            check(VRAM, from, n < 0x40000 ? n : 0x40000);
            if (n > 0x40000) check(VRAM + 0x40000, from + 0x40000, n - 0x40000);
            copy((u32)UNCACHED(pal), bg->pal, 2048);
        } else if (job == SUM) {                /* a piece of a file: SH.bg is where, SH.frame how many bytes */
            u32 t = 0;
            const u32 *p = (const u32 *)bg;
            for (u32 n = SH.frame / 16; n; n--, p += 4) t += p[0] + p[1] + p[2] + p[3];
            SH.sum += t;
        } else {
            draw_frame(bg, SH.frame, SH.side);
        }
        SH.job = IDLE;
    }
}

/* ---- main processor, inside the vertical blank interrupt ---- */
u32 bg_wanted = BG_NONE;
int bg_dim[2][4];
int bg_loads, bg_bad;                          /* files read, and read again because they arrived damaged */
static struct { u32 fad, size; } file[NPIC], small[NPIC];      /* small: for work RAM, half the pictures */
int bg_cart;                                    /* the backgrounds go to the cartridge */
static struct job job;
#define SLICE 0x10000                           /* bytes added up in one go */
static u32 summed;                              /* how much of the file that was read is added up */
static int bad_in_a_row;
static int loading = -1, ahead;                 /* file being read, and whether it is not needed yet */
static u32 at[NPIC];                            /* where a file is complete, or 0 */
static int slot[2] = { -1, -1 };                /* the backgrounds in the places at CART_BG, or the file at BG_AT */
static u32 pic_at[NPIC];                        /* the fixed places of the three pictures in the cartridge */
static int in_vram = -1, uploading = -1;        /* background whose fixed cells are in VRAM */
static u32 target = BG_NONE, drawing = BG_NONE, shown = BG_NONE;    /* frame wanted of the file that is there / being written / on screen */
static int drawn;                               /* the written frame can be shown */
static u32 back;                                /* side to write next */
static int now[2][4] = { { -1 } };              /* blends the colours in CRAM were made with */
static int on;

int bg_init(void)
{
    static char name[] = "BG00_16.BIN";
    u32 pics = CART_PICS;
    bg_cart = cart;
    for (int i = 0; i < NPIC; i++) {
        name[2] = '0' + i / 10; name[3] = '0' + i % 10; name[5] = '1'; name[6] = '6';
        int r = cd_find(name, &small[i].fad, &small[i].size);
        if (r) return r;
        if (small[i].size > BG_END - BG_AT) return -30;
        file[i] = small[i];
        if (!cart) continue;
        if (PICTURE(i)) { pic_at[i] = pics; pics += (file[i].size + 2047) & ~2047; continue; }
        name[5] = '3'; name[6] = '2';
        if ((r = cd_find(name, &file[i].fad, &file[i].size))) return r;
        if (file[i].size > BG_ROOM) return -30;
    }
    if (pics > CART_ITEM) return -35;
    SH.job = IDLE;
    /* second processor off, entry address, on. The flag must be set before each command: that is what the wait sees */
    while (R8(0x20100063) & 1) ;
    R8(0x20100063) = 1; R8(0x2010001F) = 0x03;
    while (R8(0x20100063) & 1) ;
    R32(0x26000250) = (u32)slave_main;
    R8(0x20100063) = 1; R8(0x2010001F) = 0x02;
    while (R8(0x20100063) & 1) ;
    return 0;
}

struct job *bg_job(int urgent) { return loading >= 0 && job_left(&job) && ahead == !urgent ? &job : 0; }
u32 bg_fixed(int half) { return SH.fixed[half]; }
int bg_settled(void) { return bg_wanted == BG_NONE ? !on : on && shown == target && (target ^ bg_wanted) < 256; }

/* colours, faded the way the arcade's blend stages did it */
static void colours(void)
{
    u8 t[3][32];
    int same = 1;
    for (int i = 0; i < 2; i++) for (int k = 0; k < 4; k++) if (now[i][k] != bg_dim[i][k]) { same = 0; now[i][k] = bg_dim[i][k]; }
    if (same) return;
    for (int c = 0; c < 3; c++)
        for (int v = 0; v < 32; v++) {
            int x = v << 3 | v >> 2;
            for (int i = 0; i < 2; i++) x = (x * (256 - now[i][3]) + now[i][c] * now[i][3]) >> 8;
            t[c][v] = (x * 31 + 127) / 255;
        }
    const u16 *p = UNCACHED(pal); vu32 *o = (vu32 *)CRAM;
    for (int i = 0; i < 1024; i += 2) {
        u32 a = p[i], b = p[i + 1];
        a = t[2][a >> 10 & 31] << 10 | t[1][a >> 5 & 31] << 5 | t[0][a & 31];
        b = t[2][b >> 10 & 31] << 10 | t[1][b >> 5 & 31] << 5 | t[0][b & 31];
        *o++ = a << 16 | b;
    }
}

void bg_commit(void)
{
    if (drawn) {
        VDP2(0x74) = back ? 256 : 0;            /* NBG0 vertical scroll */
        back ^= 1; drawn = 0; shown = drawing;
    }
    int want = bg_wanted == BG_NONE ? -1 : (int)(bg_wanted >> 8);
    /* an old background may stand still until the new one is ready, but not an old picture */
    on = want >= 0 && shown != BG_NONE && in_vram >= 0 && (in_vram == want || (!PICTURE(want) && !PICTURE(in_vram)));
    if (on) colours();
    VDP2(0x20) = on ? 0x0103 : 0x0102;
}


/* what usually comes after each background, every hundred levels; a game starts with 5 */
static const u8 follows[NPIC] = { 3, 7, 9, 6, 0, 4, 1, 8, 2, 10, 5, 5, 5, 5 };

/* did the file arrive whole? The sum covers everything after the first eight longwords. */
static int whole(void)
{
    if (SH.sum != job.sum && (bg_cart || bad_in_a_row < 3)) return 0;        /* the memory does not hold what the disc gave */
    const u32 *h = UNCACHED(job.dst);
    u32 s = job.sum;
    for (int i = 0; i < 8; i++) s -= h[i];
    if (h[0] != MAGIC) return 0;
    /* one that never comes out right is used all the same, as long as its header is sound */
    return s == h[6] || (!bg_cart && bad_in_a_row >= 3);
}

/* The cartridge keeps giving back something else than was written: go on without it, as on a console that has none.
 * Called when the second processor is idle. */
static void leave_cart(void)
{
    bg_cart = 0;
    for (int i = 0; i < NPIC; i++) { at[i] = pic_at[i] = 0; file[i] = small[i]; }
    slot[0] = slot[1] = in_vram = uploading = -1;
    shown = drawing = target = BG_NONE; drawn = 0; bad_in_a_row = 0;
}

/* starts reading a file */
static void fetch(int pic, int early)
{
    u32 to = BG_AT;
    int s = 0;
    if (pic_at[pic]) { to = pic_at[pic]; s = -1; }
    else if (bg_cart) {
        int want = bg_wanted == BG_NONE ? -1 : (int)(bg_wanted >> 8);
        /* not over the one on screen, nor over the one that is wanted */
        if (slot[0] >= 0 && (slot[0] == in_vram || slot[0] == want)) s = 1;
        to = CART_BG + s * BG_ROOM;
    }
    if (s >= 0) { if (slot[s] >= 0) at[slot[s]] = 0; slot[s] = pic; }
    job_set(&job, file[pic].fad, file[pic].size, (u32)UNCACHED(to));
    loading = pic; ahead = early; summed = 0;
    if (early) job.part = 2;
}

static int leaving;
static void step(void)
{
    if (leaving && SH.job == IDLE) { leaving = 0; loading = -1; leave_cart(); }
    if (SH.job == IDLE) {
        if (uploading >= 0) {
            if (SH.bad) { at[uploading] = 0; bg_bad++; if (bg_cart) leaving = 1; }          /* read it again */
            else { in_vram = uploading; now[0][0] = -1; }
            uploading = -1;
        }
        else if (drawing != shown && !drawn) {
            /* repairs in frame after frame: the cartridge does not give the same thing twice */
            static u32 before; static int unsure;
            u32 n = SH.fixed[0] + SH.fixed[1];
            if (n != before && bg_cart && ++unsure == 20) leaving = 1;
            before = n; drawn = 1;
        }
    }
    if (loading >= 0) {
        if (!job_left(&job) && summed == job.sectors * 2048 && SH.job != SUM) {
            if (whole()) { cache_purge(); at[loading] = job.dst & ~0x20000000; bad_in_a_row = 0; bg_loads++; }
            else { bad_in_a_row++; bg_bad++; }          /* not marked as there, so it is read again */
            loading = -1;
        }
        if (bg_cart && loading < 0 && bad_in_a_row == 3) leaving = 1;
    }
    int want = bg_wanted == BG_NONE ? -1 : (int)(bg_wanted >> 8);
    /* Nothing urgent: read ahead. Not before the wanted one is in VRAM: until then both places are taken, by it and by
     * the one on screen. */
    if (bg_cart && loading < 0 && (want < 0 || (at[want] && in_vram == want))) {
        int next = -1;
        for (int i = NPIC - 1; i >= 11; i--) if (!at[i]) next = i;
        if (next < 0 && want >= 0) next = follows[want];
        if (next >= 0 && !at[next]) fetch(next, 1);
    }
    if (want < 0 || SH.job != IDLE || drawn) return;
    if (!at[want]) {
        if (loading != want) fetch(want, 0);
        ahead = 0; job.part = 4;
    } else if (want != in_vram) {
        /* first take the old one off the screen, which happens in the next vertical blank: its cells are overwritten here */
        if (on) { in_vram = -1; shown = drawing = BG_NONE; return; }
        in_vram = -1; shown = drawing = BG_NONE; uploading = want; SH.bg = at[want]; SH.job = UPLOAD;
    } else {
        u32 f = bg_wanted & 0xFF, frames = ((const struct head *)UNCACHED(&head))->frames;
        if (!PICTURE(want) && frames == 16) f >>= 1;
        target = want << 8 | f;
        if (target == shown || f >= frames) return;
        drawing = target; SH.bg = at[want]; SH.frame = f; SH.side = back; SH.job = DRAW;
    }
}

void bg_update(void)
{
    step();
    /* A file is all there: the second processor adds it up as it lies in memory, a piece at a time, when it has nothing to draw. */
    if (SH.job != IDLE || loading < 0 || job_left(&job) || summed == job.sectors * 2048) return;
    if (uploading >= 0 || (drawing != shown && !drawn)) return;         /* finished just now: step() has to see that first */
    u32 n = job.sectors * 2048 - summed;
    if (n > SLICE) n = SLICE;
    if (!summed) SH.sum = 0;
    SH.bg = (job.dst & ~0x20000000) + summed; SH.frame = n; summed += n; SH.job = SUM;
}
