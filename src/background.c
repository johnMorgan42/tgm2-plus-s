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
enum { IDLE, UPLOAD, DRAW };
static struct { vu32 job, frame, side, bg; } sh __attribute__((aligned(16)));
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

static void draw_frame(const struct bg *bg, u32 f, u32 side)
{
    const u8 *cells = (const u8 *)bg + bg->offset;
    const u8 *cpal = (const u8 *)bg->map[bg->frames];
    const u16 *m = bg->map[f];
    u32 keep = bg->keep, first = bg->tr[f].first, n = bg->tr[f].count;
    u32 base = keep + side * bg->most;
    const u8 *tpal = cpal + first;
    if (n) copy(VRAM + base * 32, cells + (keep + first) * 32, n * 32);
    vu32 *out = (vu32 *)(VRAM + MAP0) + (side ? 32 * 64 : 0);
    for (int y = 0; y < 30; y++, out += 64)
        for (int x = 0; x < 40; x++) {
            u32 w = *m++, c = w & 0x3FFF;
            if (c < keep) out[x] = (w & 0xC000) << 16 | cpal[c] << 16 | c;
            else out[x] = (w & 0xC000) << 16 | tpal[c] << 16 | (c + base - keep);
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
            copy(VRAM, (const u8 *)bg + bg->offset, bg->keep * 32);
            copy((u32)UNCACHED(pal), bg->pal, 2048);
        } else {
            draw_frame(bg, SH.frame, SH.side);
        }
        SH.job = IDLE;
    }
}

/* ---- main processor, inside the vertical blank interrupt ---- */
u32 bg_wanted = BG_NONE;
int bg_dim[2][4];
int bg_loads;
static struct { u32 fad, size; } file[NPIC];
static struct job job;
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
    for (int i = 0; i < NPIC; i++) {
        name[2] = '0' + i / 10; name[3] = '0' + i % 10;
        name[5] = cart && !PICTURE(i) ? '3' : '1'; name[6] = cart && !PICTURE(i) ? '2' : '6';
        int r = cd_find(name, &file[i].fad, &file[i].size);
        if (r) return r;
        if (file[i].size > (cart ? BG_ROOM : BG_END - BG_AT)) return -30;
        if (cart && PICTURE(i)) { pic_at[i] = pics; pics += (file[i].size + 2047) & ~2047; }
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

/* starts reading a file */
static void fetch(int pic, int early)
{
    u32 to = BG_AT;
    int s = 0;
    if (pic_at[pic]) { to = pic_at[pic]; s = -1; }
    else if (cart) {
        int want = bg_wanted == BG_NONE ? -1 : (int)(bg_wanted >> 8);
        /* not over the one on screen, nor over the one that is wanted */
        if (slot[0] >= 0 && (slot[0] == in_vram || slot[0] == want)) s = 1;
        to = CART_BG + s * BG_ROOM;
    }
    if (s >= 0) { if (slot[s] >= 0) at[slot[s]] = 0; slot[s] = pic; }
    job_set(&job, file[pic].fad, file[pic].size, (u32)UNCACHED(to));
    loading = pic; ahead = early;
    if (early) job.part = 2;
}

void bg_update(void)
{
    if (SH.job == IDLE) {
        if (uploading >= 0) { in_vram = uploading; uploading = -1; now[0][0] = -1; }
        else if (drawing != shown) drawn = 1;
    }
    if (loading >= 0) {
        if (!job_left(&job)) { cache_purge(); at[loading] = job.dst & ~0x20000000; loading = -1; bg_loads++; }
    }
    int want = bg_wanted == BG_NONE ? -1 : (int)(bg_wanted >> 8);
    /* Nothing urgent: read ahead. Not before the wanted one is in VRAM: until then both places are taken, by it and by
     * the one on screen. */
    if (cart && loading < 0 && (want < 0 || (at[want] && in_vram == want))) {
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
        u32 f = bg_wanted & 0xFF, frames = ((const struct bg *)UNCACHED(at[want]))->frames;
        if (!PICTURE(want) && frames == 16) f >>= 1;
        target = want << 8 | f;
        if (target == shown || f >= frames) return;
        drawing = target; SH.bg = at[want]; SH.frame = f; SH.side = back; SH.job = DRAW;
    }
}
