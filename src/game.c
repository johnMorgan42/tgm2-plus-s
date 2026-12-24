/* Everything between the Saturn and the arcade game program: start-up, the interrupt, and the routines that
 * replace the game's own (see the @ lines in symbols.txt). */
#include "hw.h"

extern vu32 HW_IO[2] __asm__("HW_IO");
extern vu8 HW_VREGS[] __asm__("HW_VREGS");
extern vu32 ASM(v_06060030), ASM(v_0606002c);   /* 'a refresh has started', refresh counter */
extern u8 v_060ad6a0[] __asm__("v_060ad6a0"), v_060ad228[] __asm__("v_060ad228");   /* background layers, pages */
void saturn_init(void) __asm__("saturn_init");
void bg_map_page(int layer, int slot, int page) __asm__("bg_map_page");
extern u16 v_06060034[20] __asm__("v_06060034");        /* the game's copy of its settings, a byte in each word */
void nv_read_settings(void) __asm__("nv_read_settings");
void nv_write_settings(void) __asm__("nv_write_settings");
void nv_read(u8 at, u8 *to, int n) __asm__("nv_read");
void nv_write(u8 at, const u8 *from, int n) __asm__("nv_write");

extern void irq_entry(void) __asm__("irq_entry");     /* start.s */
extern const u32 sound_traps[32] __asm__("sound_traps");
extern void refresh_trap(void) __asm__("refresh_trap");
extern u8 wait_a[] __asm__("f_0602ad68"), wait_b[] __asm__("f_0602b4e4");    /* the game's 'wait for the next refresh' routines */
vu32 ASM(irq_pc);
static u32 vectors[128];
static u16 old_pad[2];
#ifndef INFO
#define INFO 0
#endif
static int show_info = INFO;                    /* counters on screen; Z switches them */
static u32 busy, worst, sound_worst, disc_worst, info_at, slow, refreshes;     /* times in timer steps */

/* ---- pause: Start of a player who is playing. The game is held by not telling it about new refreshes, so it stops
 * between two frames, and the last picture is drawn again, darker. ---- */
extern vu16 v_06060022 __asm__("v_06060022");   /* 0: title and demo, 1: somebody plays */
#define PLAYER_FLAGS(n) R16(0x06064BA2 + (n) * 0x3B4)
static int playing(int n) { return v_06060022 == 1 && (PLAYER_FLAGS(n) & 0x44) == 4; }  /* 4: in a game, 40: topped out */
static int paused, swallow[2];                  /* the Start press that ended or began a pause is not for the game */

static void set_pause(int on)
{
    paused = on;
    sound_quiet(on);
    VDP2(0x112) = 0;
    VDP2(0x114) = VDP2(0x116) = VDP2(0x118) = 0x200 - 0x50;
    VDP2(0x110) = on ? 0x0061 : 0;              /* background, backdrop and sprites, not the text */
    text_clear();
    if (on) { text(17, 13, "PAUSE"); text(11, 15, "START TO CONTINUE"); }
}

static void controls(void)
{
    pads_read();
    for (int n = 0; n < 2; n++) {
        u16 fresh = pads[n] & ~old_pad[n];
        old_pad[n] = pads[n];
        if (fresh & PAD_Z) { show_info ^= 1; text_clear(); if (paused) set_pause(1); }
        if ((fresh & PAD_START) && (pads[n] & PAD_TEST) != PAD_TEST && (paused || playing(n))) { set_pause(!paused); swallow[n] = 1; }
        if (!(pads[n] & PAD_START)) swallow[n] = 0;
        if (swallow[n]) pads[n] &= ~PAD_START;
    }
    HW_IO[0] = ~pads_arcade();
}

static void info(void)
{
    char b[12];
    text(1, 0, "SPR     CMD US       SLOW");
    text(5, 0, num(b, 3, spr_count));
    text(16, 0, num(b, 5, worst * 128 / 27)); text(27, 0, num(b, 5, slow));
    static const char hex[] = "0123456789ABCDEF";
    for (int i = 0; i < 6; i++) b[i] = hex[irq_pc >> (20 - i * 4) & 15];
    b[6] = 0; text(33, 0, b);
    text(1, 3, "SOUND US       DISC US       CRACKLE");
    text(10, 3, num(b, 5, sound_worst * 128 / 27)); text(24, 3, num(b, 5, disc_worst * 128 / 27)); text(38, 3, num(b, 2, snd_late));
    text(1, 1, "MISSING       LATE       BG LOADS");
    text(1, 2, "REFRESH       SAVE"); text(9, 2, num(b, 6, refreshes)); text(20, 2, num(b, 3, save_error));
    for (int i = 0; i < 6; i++) b[i] = hex[spr_missed >> (20 - i * 4) & 15];
    text(25, 2, "TILE"); text(30, 2, b);
    text(9, 1, num(b, 5, spr_missing)); text(20, 1, num(b, 5, spr_late)); text(35, 1, num(b, 3, bg_loads));
}

#ifdef VIEWER                                   /* test/saturn/viewer.c */
void viewer(void);
void viewer_init(void);
#endif

#define ARCADE_SPEED (v_06060034[0] == 1)       /* a setting in the test menu, see rename_setting */

static u8 nv[2048] __attribute__((aligned(4)));         /* 256 bytes used; the disc reader fills whole sectors */
static int nv_age = -1;                         /* refreshes since the game last changed it, -1: nothing to do */
static int saving;

static void again(void)                         /* one refresh of the picture as it was */
{
    sprites_commit();
    bg_commit();
    sprites_draw(1);
}

void __attribute__((interrupt_handler)) on_vblank(void) __asm__("on_vblank");
void on_vblank(void)
{
    u16 t = timer(), t2;
    refreshes++;
    if (saving) { again(); sound_update(); SCU(0xA0) = 0xFFFFFFFE; return; }     /* interrupted itself, see below */
    /* the game was still busy: its sprite list may be half written, so show the last picture once more */
    static int held;
    int late = !paused && ((u32)irq_pc < (u32)wait_a || (u32)irq_pc >= (u32)wait_b);
    if (late) slow++;
    held = late && held < 3 ? held + 1 : 0;     /* but not for ever */
    controls();
#ifdef VIEWER
    viewer();
#endif
    if (paused) {
        again();
        sound_update();
    } else {
        sprites_commit();
        bg_commit();
        /* what the arcade program's own handler did */
        HW_VREGS[0xDD] = 0xC0;
        /* The arcade refreshes 61.68 times a second, the Saturn 59.83. At arcade speed one more step of the game is due
         * about every 32 refreshes; the game then does two in a row, and the first is not seen. */
        static u32 fraction;
        int steps = 1;
        if (ARCADE_SPEED && (fraction += 3100) >= 100000) { fraction -= 100000; steps = 2; }
        if ((v_06060030 += steps) > 2) v_06060030 = 2;  /* the game catches up after a late frame, but not without end */
        if (!sound_holds_song()) v_0606002c += steps;   /* only the music uses it: how long since the last step */
        /* after a refresh that needed nearly all the time (many new pictures at once), let the game have one */
        int rest = held || busy > TIMER_FRAME * 3 / 4;
        if (!rest) sprites_translate();
        /* draw before anything that can take long, so that VDP1 has the rest of the refresh for it */
        int early = !(VDP2(4) & 8);
        if (early) sprites_draw(rest);
        t2 = timer();
        sound_update();
        if ((u16)(timer() - t2) > sound_worst) sound_worst = timer() - t2;
        if (!early) sprites_draw(rest);
        bg_update();
        t2 = timer();
        struct job *j = bg_job(1);              /* first what is missing now, then what the cartridge can hold ready */
        if (!j) j = sound_job(1);
        if (!j) j = sound_job(0);
        if (!j) j = bg_job(0);
        if (!j) j = items_job();
        cd_step(j);
        if ((u16)(timer() - t2) > disc_worst) disc_worst = timer() - t2;
    }
    pads_ask();
    busy = (u16)(timer() - t);
    if (busy > worst) worst = busy;
    if (++info_at >= 30) { if (show_info) info(); info_at = 0; worst = sound_worst = disc_worst = 0; }
    SCU(0xA0) = 0xFFFFFFFE;                     /* the SCU masks everything when it interrupts */
    if (nv_age >= 0 && ++nv_age > 40) {
        /* save now. It takes several refreshes, in which this routine interrupts itself to keep the picture up */
        nv_age = -1;
        if (save_needed(nv)) {
            u32 sr;
            __asm__ volatile("stc sr,%0" : "=r"(sr));
            saving = 1;
            __asm__ volatile("ldc %0,sr" :: "r"(sr & ~0xF0));
            save_write(nv);
            __asm__ volatile("ldc %0,sr" :: "r"(sr | 0xF0));
            saving = 0;
            busy = 0;
        }
    }
}

static void __attribute__((interrupt_handler)) on_other(void) {}

/* The arcade's setting 'Screen: Normal / Reverse' turned the picture for upside-down monitors. Here it chooses the speed. */
extern char data_copy[] __asm__("__data_rom");  /* the clean copy of the game's data, from which every reset starts */
static void rename_setting(void)
{
    static const struct { u16 at; char was[8], is[8]; } t[] = { { 0x1FDC, "Screen", "Speed " }, { 0x24A0, "Reverse", "Arcade " } };
    for (int i = 0; i < 2; i++) {
        char *p = data_copy + t[i].at; int k = 0;
        while (t[i].was[k] && p[k] == t[i].was[k]) k++;
        if (!t[i].was[k]) while (k--) p[k] = t[i].is[k];
    }
}

static void irq_init(void)
{
    for (int i = 0; i < 128; i++) vectors[i] = (u32)on_other;
    vectors[0x40] = (u32)irq_entry;
    vectors[95] = (u32)refresh_trap;
    for (int i = 0; i < 32; i++) if (sound_traps[i]) vectors[96 + i] = sound_traps[i];
    __asm__ volatile("ldc %0,vbr" :: "r"(vectors));
    R16(0xFFFFFEE0) = 1;                        /* the SCU supplies interrupt vectors */
    SCU(0xA0) = 0xFFFFFFFE;                     /* only VBlank-IN */
    SCU(0xA4) = 0;
}

/* A 4 MB cartridge says 5C. Trusted only if four places far apart also remember what was written. */
int cart;
static void cart_find(void)
{
    static const u32 at[4] = { 0, 0x080000, 0x200000, 0x3FFFFC };
    vu8 *m = UNCACHED(CART);
    u32 asr0 = SCU(0xB0), aref = SCU(0xB8);
    R16(0x257EFFFE) = 1;
    SCU(0xB0) = 0x23301FF0; SCU(0xB8) = 0x00000013;
    if (R8(0x24FFFFFF) == 0x5C) {
        cart = 1;
        for (int i = 0; i < 4; i++) R32(m + at[i]) = 0xA5C30F00 + i;
        for (int i = 0; i < 4; i++) if (R32(m + at[i]) != 0xA5C30F00u + i) cart = 0;
    }
    if (!cart) { SCU(0xB0) = asr0; SCU(0xB8) = aref; }
}

static void stop(const char *what, int r)
{
    char b[12];
    text(2, 12, what); text(2, 14, "ERROR"); text(8, 14, num(b, 3, -r));
    for (;;) ;
}

static void load(const char *name, u32 at)
{
    u32 fad, size;
    int r = cd_find(name, &fad, &size);
    if (!r) r = cd_read(fad, UNCACHED(at), size);
    if (r) stop(name, r);
}

/* The arcade's settings and ranking memory. It starts from the ROM set's factory contents, or from the last save. */
void nv_read(u8 at, u8 *to, int n) { while (n-- > 0) *to++ = nv[at++]; }
void nv_write(u8 at, const u8 *from, int n) { while (n-- > 0) nv[at++] = *from++; nv_age = 0; }
void nv_read_settings(void) { for (int i = 0; i < 20; i++) v_06060034[i] = nv[i]; }
void nv_write_settings(void) { for (int i = 0; i < 20; i++) nv[i] = v_06060034[i]; nv_age = 0; }

/* runs once, before the game's own start-up */
void saturn_init(void)
{
    __asm__ volatile("ldc %0,sr" :: "r"(0xF0));
    cache_purge();
    R8(0xFFFFFE16) = 2;                         /* timer: system clock / 128 */
    video_init();                               /* first, so that an error can be read */
    text(2, 12, "LOADING");
    cart_find();
    int r = cd_init();
    if (!r) {
        load("GAME.BIN", 0x00200000);
        load("SPR.BIN", SPR_AT);
        load("NV.BIN", (u32)nv);
        cache_purge();
        r = sprites_init();
    }
    if (!r) r = bg_init();
#ifndef VIEWER
    if (!r) r = sound_init();
#endif
    if (r) stop("DISC START", r);
    save_load(nv);
    rename_setting();
    text_clear();
    HW_IO[0] = 0xFFFFFFFF; HW_IO[1] = 0xFFFFFFFF;
    irq_init();
#ifdef VIEWER
    viewer_init();
    __asm__ volatile("ldc %0,sr" :: "r"(0));
    for (;;) ;
#endif
}

/* Replaces the routine at 06026870, which copied 512 tile numbers of a background into the arcade's video memory.
 * The Saturn shows whole pictures, so all it needs is which map and which part of it: the first two words of the page.
 * The rest keeps the game's own bookkeeping. */
void bg_map_page(int layer, int slot, int page)
{
    u8 *l = v_060ad6a0 + layer * 0xE50;
    int n = *(s16 *)(l + 24 + slot * 2);
    if (n == -1) return;
    u8 *g = v_060ad228 + n * 104;
    *(s16 *)(g + 86) = 1;
    int row = -*(s32 *)(g + 76) >> 4, col = -*(s32 *)(g + 80) >> 4;
    u32 *out = *(u32 **)(g + 4 + page * 4);
    out[0] = **(u32 **)(g + 16);
    out[1] = (row % 120 + (row % 120 < 0 ? 120 : 0)) << 16 | (col % 80 + (col % 80 < 0 ? 80 : 0));
    *(s16 *)(g + 56 + page * 2) %= 16;
    *(s16 *)(g + 60 + page * 2) %= 16;
}
