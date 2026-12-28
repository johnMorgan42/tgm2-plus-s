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
static u32 busy, worst, sound_worst, disc_worst, info_at, slow, missed, refreshes;     /* times in timer steps */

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
    text(1, 1, "SPR     CMD US       SLOW");
    text(5, 1, num(b, 3, spr_count));
    text(16, 1, num(b, 5, worst * 128 / 27)); text(27, 1, num(b, 5, slow));
    static const char hex[] = "0123456789ABCDEF";
    for (int i = 0; i < 6; i++) b[i] = hex[irq_pc >> (20 - i * 4) & 15];
    b[6] = 0; text(33, 1, b);
    text(1, 4, "SOUND US       DISC US       CRACKLE");
    text(10, 4, num(b, 5, sound_worst * 128 / 27)); text(24, 4, num(b, 5, disc_worst * 128 / 27)); text(38, 4, num(b, 2, snd_late));
    text(1, 2, "MISSING       LATE       BG LOADS");
    text(1, 3, "REFRESH       SAVE"); text(9, 3, num(b, 6, refreshes)); text(20, 3, num(b, 3, save_error));
    for (int i = 0; i < 6; i++) b[i] = hex[spr_missed >> (20 - i * 4) & 15];
    text(25, 3, "TILE"); text(30, 3, b);
    text(9, 2, num(b, 5, spr_missing)); text(20, 2, num(b, 5, spr_late)); text(35, 2, num(b, 3, bg_loads));
    text(1, 6, "CART     WRONG"); text(6, 6, num(b, 1, cart + bg_cart)); text(16, 6, num(b, 6, cart_wrong));
    text(1, 5, "FIXED A       B      MISS      REREAD");
    text(9, 5, num(b, 5, bg_fixed(0))); text(17, 5, num(b, 5, bg_fixed(1))); text(27, 5, num(b, 4, missed)); text(38, 5, num(b, 2, cd_again + bg_bad));
}

#ifdef VIEWER                                   /* test/saturn/viewer.c */
void viewer(void);
void viewer_init(void);
#endif

#define ARCADE_SPEED (v_06060034[0] == 1)       /* a setting in the test menu, see rename_setting */

static u8 nv[256] __attribute__((aligned(4)));
static int nv_age = -1;                         /* refreshes since the game last changed it, -1: nothing to do */
static int saving;

static void again(void)                         /* one refresh of the picture as it was */
{
    if (!(VDP2(4) & 8)) return;
    sprites_commit();
    bg_commit();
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
        /* Came too late, because the last refresh took too long: the picture is being shown, so leave it alone. */
        int blank = VDP2(4) & 8, ready = 0;
        if (blank) { ready = sprites_commit(); bg_commit(); } else missed++;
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
        int rest = !ready || held || busy > TIMER_FRAME * 3 / 4;
        if (!rest) sprites_translate();
        /* draw before anything that can take long, so that VDP1 has the rest of the refresh for it */
        int early = !(VDP2(4) & 8);
        if (early && !rest) sprites_draw();
        t2 = timer();
        sound_update();
        if ((u16)(timer() - t2) > sound_worst) sound_worst = timer() - t2;
        if (!early && !rest) sprites_draw();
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
    /* not while the disc is read: a SAROO does both jobs with one processor and one card */
    if (nv_age >= 0 && ++nv_age > 40 && (!cd_busy() || nv_age > 900)) {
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

/* A 4 MB cartridge says 5C. It is used only when 1 MB of it, in pieces from everywhere, twice comes back as written, read the
 * way the game reads it: through the cache, in bursts.
 * The timing: Sega's 23301FF0 is too fast for a SAROO. Its author takes that setting out of every game that uses a cartridge;
 * 38803880 is what it runs with itself. More waiting does not trouble a real cartridge. */
int cart, cart_wrong;
static void cart_find(void)
{
    R16(0x257EFFFE) = 1;
    SCU(0xB0) = 0x38803880; SCU(0xB8) = 0x00000013;
    if (R8(0x24FFFFFF) != 0x5C) return;
    text(2, 14, "CARTRIDGE");
    for (u32 turn = 0; turn < 2; turn++) {
        for (u32 b = 0; b < 16; b++) {
            vu32 *p = UNCACHED(CART + b * 0x40000 + turn * 0x30000);
            for (u32 i = 0; i < 0x4000; i++) p[i] = ((u32)(p + i) * 0x9E3779B1) ^ -turn;
        }
        cache_purge();
        for (u32 b = 0; b < 16; b++) {
            vu32 *p = (vu32 *)(CART + b * 0x40000 + turn * 0x30000), *u = UNCACHED(p);
            for (u32 i = 0; i < 0x4000; i++) if (p[i] != (((u32)(u + i) * 0x9E3779B1) ^ -turn)) cart_wrong++;
        }
    }
    cart = !cart_wrong;
    cache_purge();
}

static void stop(const char *what, int r)
{
    char b[12];
    stage(what); text(2, 18, "ERROR"); text(8, 18, num(b, 3, -r));
    for (;;) ;
}

void stage(const char *what) { text(2, 14, "            "); text(2, 14, what); text(2, 16, "            "); }

static void load(const char *name, u32 at, u32 room)
{
    int r = cd_load(name, UNCACHED(at), room);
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
    for (vu32 *p = HW_IO; (u32)p < 0x060E6000; ) *p++ = 0;      /* stand-ins for ports: work RAM holds anything at power-on */
    video_init();                               /* first, so that an error can be read */
    text(2, 12, "LOADING");
    /* Held from power-on: B leaves the saved data alone, C the cartridge. */
    u16 keys = 0;
    for (int i = 0; i < 4; i++) {
        pads_ask();
        for (int k = 0; k < 4; k++) for (u16 t = timer(); (u16)(timer() - t) < 2200; ) ;
        pads_read();
        keys |= pads[0];
    }
    if (!(keys & PAD_C)) cart_find();
    int r = cd_init();
    if (!r) {
        stage("CHECK LIST"); r = cd_sums();
        if (r) stop("SUMS.BIN", r);
        load("GAME.BIN", 0x00200000, SPR_AT - 0x00200000);
        load("SPR.BIN", SPR_AT, BG_AT - SPR_AT);
        load("NV.BIN", (u32)bup_library, 2048);
        cache_purge();
        for (int i = 0; i < 256; i++) nv[i] = ((u8 *)bup_library)[i];
        stage("PICTURES");
        r = sprites_init();
    }
    if (!r) { stage("BACKGROUNDS"); r = bg_init(); }
#ifndef VIEWER
    if (!r) r = sound_init();
#endif
    if (r) stop("DISC START", r);
    stage("SAVED DATA");
    if (!(keys & PAD_B)) save_load(nv);
    stage("START");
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
