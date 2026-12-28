/* Keeps the game's settings and rankings in the console's own backup memory, through the start-up ROM's library.
 *
 * The arcade had 256 bytes of such memory. The game reads and writes it in small pieces, so a save waits until it
 * has been quiet for a moment, and is skipped when nothing changed.
 */
#include "hw.h"

#define BUP_INIT   (*(void (**)(void *, void *, void *))0x06000358)
#define BUP(n)     ((*(u32 **)0x06000354)[n])
#define DEV        0                            /* the console's own memory, not a cartridge */
enum { SELPART = 1, FORMAT, STAT, WRITE, READ, DELETE, DIR, VERIFY };
#define UNFORMATTED 2

struct dir  { char name[12], comment[11]; u8 language; u32 date, size; u16 blocks; };
struct stat { u32 total, blocks, block, free, free_blocks, files; };
struct file { u32 magic; u16 version, sum; u8 nv[256]; };
#define MAGIC 0x54474D32                        /* TGM2 */

u32 bup_library[0x4000 / 4];                     /* until save_load, the disc reader's buffer (cd.c) */
u32 bup_work[0x2000 / 4];                       /* until save_load, the sums of the files (cd.c) */
#define library bup_library
#define work bup_work
static struct file saved;                       /* what is in backup memory */
static char name[12] = "TGM2PLUS_01";
static int ready;
int save_error;                                 /* last result of the library, for the counters */

static u16 sum(const u8 *p) { u32 s = 0x1234; for (int i = 0; i < 256; i++) s = s * 31 + p[i]; return s ^ s >> 16; }

/* replaces nv, which holds the factory contents, when there is a good save */
void save_load(u8 *nv)
{
    u16 conf[6];
    struct stat st;
    if (!BUP_INIT) { save_error = 90; return; }
    BUP_INIT(library, work, conf);
    cache_purge();
    int r = ((int (*)(u32, u16))BUP(SELPART))(DEV, 0);
    r = ((int (*)(u32, u32, struct stat *))BUP(STAT))(DEV, sizeof saved, &st);
    if (r == UNFORMATTED) {                     /* never used, or its battery ran out: there is nothing to lose */
        r = ((int (*)(u32))BUP(FORMAT))(DEV);
        if (!r) r = ((int (*)(u32, u32, struct stat *))BUP(STAT))(DEV, sizeof saved, &st);
    }
    save_error = r;
    if (r) return;
    ready = 1;
    r = ((int (*)(u32, char *, void *))BUP(READ))(DEV, name, &saved);
    if (!r && saved.magic == MAGIC && saved.version == 1 && saved.sum == sum(saved.nv))
        for (int i = 0; i < 256; i++) nv[i] = saved.nv[i];
    else {                                      /* the first write by the game makes the file */
        saved.magic = 0;
        for (int i = 0; i < 256; i++) saved.nv[i] = nv[i];
    }
}

/* nonzero when there is something new to write */
int save_needed(const u8 *nv)
{
    if (!ready) return 0;
    for (int i = 0; i < 256; i++) if (nv[i] != saved.nv[i]) return 1;
    return 0;
}

/* takes up to a few refreshes; interrupts may stay on */
void save_write(const u8 *nv)
{
    static struct dir d = { "", "TGM2 PLUS", 1, 0, sizeof saved, 0 };
    for (int i = 0; i < 12; i++) d.name[i] = name[i];
    for (int i = 0; i < 256; i++) saved.nv[i] = nv[i];
    saved.magic = MAGIC; saved.version = 1; saved.sum = sum(saved.nv);
    save_error = ((int (*)(u32, struct dir *, const void *, u8))BUP(WRITE))(DEV, &d, &saved, 0);    /* 0: replace */
    if (save_error) ready = 0;                  /* full or broken: do not try again every few seconds */
}
