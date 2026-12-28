#ifndef HW_H
#define HW_H
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32;
typedef signed char s8; typedef short s16; typedef int s32;
typedef volatile u8 vu8; typedef volatile u16 vu16; typedef volatile u32 vu32;

#define R8(a)  (*(vu8  *)(a))
#define R16(a) (*(vu16 *)(a))
#define R32(a) (*(vu32 *)(a))
/* a name shared with the assembler sources, which have no leading underscore */
#define ASM(n) n __asm__(#n)
#define UNCACHED(p) ((void *)((u32)(p) | 0x20000000))

/* The 4 MB cartridge, cached view. Without one the game does the same with less: 16 of the 32 pictures per background,
 * no item animations, and backgrounds and songs are read from the disc when they are needed. */
#define CART      0x02400000
#define CART_PICS 0x02400000            /* title, copyright screen, logo */
#define CART_ITEM 0x02434000            /* item animations */
#define CART_SONG 0x024AC000            /* two songs */
#define CART_BG   0x02548000            /* two backgrounds: the current and the next */
#define SONG_ROOM 0x0004E000
#define BG_ROOM   0x00142000
#define VRAM1   0x25C00000              /* VDP1: commands and sprites */
#define VDP1(r) R16(0x25D00000 + (r))
#define VRAM    0x25E00000              /* VDP2: backgrounds and text */
#define CRAM    0x25F00000
#define VDP2(r) R16(0x25F80000 + (r))
#define SCU(r)  R32(0x25FE0000 + (r))

/* where the big files go in slow work RAM; ld/saturn.ld keeps the game's own data below this */
#define SPR_AT  0x00237000
#define BG_AT   0x0025E000
#define BG_END  0x00300000
/* the longer sound effects, in high work RAM: after the game's variables, and after the stand-ins for video memory */
#define FXA_AT  0x060B2000
#define FXA_END 0x060CC000                      /* the stack comes down from 060D0000 and needs less than 1 KB */
#define FXB_AT  0x060E6000
#define FXB_END 0x06100000
#define FXC_END 0x0605B000                      /* the third part ends here, below the clean copy of the game's data */

static inline void cache_purge(void) { R8(0xFFFFFE92) = 0x10; R8(0xFFFFFE92) = 0x01; }

/* free-running counter, system clock / 128: 3503 steps per screen refresh */
static inline u16 timer(void) { u8 h = R8(0xFFFFFE12); return h << 8 | R8(0xFFFFFE13); }
#define TIMER_FRAME 3503

extern int cart_wrong;                          /* words that came back wrong in the test of the cartridge */
extern int cart;                                /* game.c: there is a 4 MB cartridge */

/* cd.c: functions that return int give 0 when they succeed */
int cd_init(void);
int cd_find(const char *name, u32 *fad, u32 *size);
int cd_read(u32 fad, void *dst, u32 size);      /* waits until everything is there */
int cd_load(const char *name, void *dst, u32 room);     /* a whole file, by name, checked against SUMS.BIN and read again if need be */
u32 cd_sum(const char *name);                   /* what a file's sectors should add up to, or 0; only while loading */
int cd_sums(void);                              /* reads the sums; call it before cd_load */
void stage(const char *what);                   /* game.c: names the step on the loading screen */
extern u32 bup_library[], bup_work[];
/* a file on its way to memory. done: sectors that are there, part: most to copy per refresh, sum: of all longwords there */
struct job { u32 fad, sectors, dst, done, fresh, part, sum; };
static inline void job_set(struct job *j, u32 fad, u32 size, u32 dst)
{
    j->fad = fad; j->sectors = (size + 2047) / 2048; j->dst = dst; j->done = 0; j->fresh = 1; j->part = 4; j->sum = 0;
}
static inline int job_left(const struct job *j) { return j->done < j->sectors; }
int  cd_busy(void);
extern u32 cd_again;
void cd_step(struct job *j);                    /* once per refresh, with the most urgent unfinished job, or 0 */

/* sound.c */
int  sound_init(void);
void sound_update(void);                        /* once per refresh */
void sound_quiet(int on);
struct job *sound_job(int urgent);              /* a song to be read, needed now or later, or 0 */
int  sound_holds_song(void);                    /* the song the game wants is not there yet */
extern u32 snd_late;                            /* times an effect ran out of unpacked samples */

/* pads.c */
#define PAD_RIGHT 0x8000
#define PAD_LEFT  0x4000
#define PAD_DOWN  0x2000
#define PAD_UP    0x1000
#define PAD_DIRS  0xF000
#define PAD_START 0x0800
#define PAD_A     0x0400
#define PAD_C     0x0200
#define PAD_B     0x0100
#define PAD_R     0x0080
#define PAD_X     0x0040
#define PAD_Y     0x0020
#define PAD_Z     0x0010
#define PAD_L     0x0008
#define PAD_ALL   0xFFF8
#define PAD_TEST  (PAD_L | PAD_R | PAD_START)
extern u16 pads[2];
void pads_read(void);                           /* once per refresh, then pads_ask at its end */
void pads_ask(void);
u32  pads_arcade(void);

/* save.c */
void save_load(u8 *nv);
int  save_needed(const u8 *nv);
void save_write(const u8 *nv);
extern int save_error;

/* text.c: NBG1 */
void text_init(void);
void text(int x, int y, const char *s);
void text_clear(void);
char *num(char *b, int width, u32 v);

/* background.c */
extern u32 bg_wanted;                           /* picture << 8 | frame, or BG_NONE */
extern int bg_dim[2][4];                        /* two blends over the background: colour r, g, b, share of it (0-256) */
extern int bg_loads, bg_bad, bg_cart;
u32 bg_fixed(int half);                         /* words of video memory that had to be written again, bank A or B */
#define BG_NONE 0xFFFFFFFF
int  bg_init(void);                             /* finds the files */
void bg_commit(void);                           /* at the start of the vertical blank */
void bg_update(void);                           /* later in the same interrupt */
struct job *bg_job(int urgent);                 /* a background to be read, needed now or later, or 0 */
int  bg_settled(void);                          /* nonzero once the wanted picture is on screen */
void slave_main(void);

/* sprites.c */
void video_init(void);
int  sprites_init(void);
struct job *items_job(void);                    /* the item animations, until they are in the cartridge */
int  sprites_commit(void);                      /* nonzero: sprites_translate and sprites_draw may follow */
void sprites_translate(void);
void sprites_draw(void);
extern u32 spr_count, spr_missing, spr_loaded, spr_late, spr_missed;   /* the last: tile number of the last one missing */
#endif
