/* Minimal CD block driver: read files from the root folder of the disc.
 * Command sequence follows libyaul's cd-block code (MIT). */
#include "hw.h"

#define HIRQ R16(0x25890008)
#define CR(n) R16(0x25890018 + (n) * 4)
#define DTR  R32(0x25818000)              /* data port, read as longwords */
#define CMOK 0x0001
#define DRDY 0x0002
#define ESEL 0x0040
#define EHST 0x0080

static u16 rs[4];
#define sector ((u8 *)bup_library)              /* 2 KB; the backup library moves in when the last file is found */
static u32 root_fad, root_size, rd_sum;
struct sum { char name[12]; u32 sum; };         /* SUMS.BIN: the sum of all longwords of every file's sectors */
#define sums ((struct sum *)bup_work)           /* 64 */

static int wait_hirq(u16 mask)
{
    for (u32 i = 0; i < 2000000; i++)
        if (HIRQ & mask) return 0;
    return -1;
}

static int cmd(u16 c1, u16 c2, u16 c3, u16 c4, u16 clear)
{
    for (int tries = 0; tries < 200; tries++) {
        if (wait_hirq(CMOK)) return -1;
        HIRQ = (u16)~(CMOK | clear);
        CR(0) = c1; CR(1) = c2; CR(2) = c3; CR(3) = c4;
        if (wait_hirq(CMOK)) return -1;
        for (int i = 0; i < 4; i++) rs[i] = CR(i);
        u8 st = rs[0] >> 8;
        if (st == 0xFF) return -2;              /* rejected */
        if (!(st & 0x80)) return 0;             /* 0x80: busy, try again */
        for (vu32 d = 0; d < 2000; d++) ;
    }
    return -3;
}

static u32 *rd_out, rd_left;

static int start(u32 fad, void *dst, u32 size)
{
    rd_out = dst;
    rd_left = (size + 2047) / 2048;
    if (cmd(0x4800, 0, 0, 0, ESEL) || wait_hirq(ESEL)) return -10;   /* empty partition 0 */
    if (cmd(0x3000, 0, 0, 0, ESEL) || wait_hirq(ESEL)) return -11;   /* drive -> filter 0 */
    if (cmd(0x1080 | fad >> 16, fad, 0x0080 | rd_left >> 16, rd_left, 0)) return -12;
    return 0;
}

/* take up to max sectors that have arrived; returns how many, or a negative error */
static int take(u32 max)
{
    if (cmd(0x5100, 0, 0, 0, 0)) return -13;
    u32 n = rs[3];
    if (n > rd_left) n = rd_left;
    if (n > max) n = max;
    if (!n) return 0;
    if (cmd(0x6300, 0, 0, n, DRDY | EHST) || wait_hirq(DRDY)) return -15;
    u32 *out = rd_out, w, s = rd_sum;
    for (u32 i = 0; i < n * 512; i++) { w = DTR; *out++ = w; s += w; }
    rd_sum = s;
    rd_out = out;
    if (cmd(0x0600, 0, 0, 0, 0)) return -16;
    if (wait_hirq(EHST)) return -17;
    rd_left -= n;
    return n;
}

int cd_read(u32 fad, void *dst, u32 size)
{
    rd_sum = 0;
    int r = start(fad, dst, size);
    if (r) return r;
    u16 t = timer(); u32 idle = 0;              /* time without data, in timer steps */
    while (rd_left) {
        r = take(16);
        if (r < 0) return r;
        if (r) idle = 0;
        else {
            for (vu32 d = 0; d < 200; d++) ;
            idle += (u16)(timer() - t);
            if (idle > 4 * 60 * TIMER_FRAME) return -14;        /* four seconds */
        }
        t = timer();
    }
    return 0;
}

/* ---- reading while the game runs. The drive can take long to answer a command, so nothing here waits for it: each call
 * goes on from where the last one stopped, and spends at most WAIT on answers that may come at once. ---- */
#define WAIT 25                                 /* timer steps, about 0.12 ms */
static enum { REST, STOPPED, PAUSE, PAUSED, EMPTY, SELECT, CONNECT, PLAY, RUN, COUNT, WHICH, GET, COPY, END } state;
static struct job *active;
static u32 got, copied, idle_calls, sum, polls, strikes;
u32 cd_again;                                   /* times a read was started again because another sector came first */
static u16 since;

static int ready(u16 mask)
{
    do if ((HIRQ & mask) == mask) return 1; while ((u16)(timer() - since) < WAIT);
    return 0;
}

static int send(u16 c1, u16 c2, u16 c3, u16 c4, u16 clear)
{
    if (!ready(CMOK)) return 0;
    HIRQ = (u16)~(CMOK | clear);
    CR(0) = c1; CR(1) = c2; CR(2) = c3; CR(3) = c4;
    return 1;
}

static int answer(void)                         /* 0: not yet, 1: here, 2: replaced by a regular report, -1: refused */
{
    if (!ready(CMOK)) return 0;
    for (int i = 0; i < 4; i++) rs[i] = CR(i);
    u8 st = rs[0] >> 8;
    if (st & 0x80) return -1;                   /* also FF */
    return st & 0x20 ? 2 : 1;
}

int cd_busy(void) { return state != REST; }

void cd_step(struct job *j)
{
    int a;
    since = timer();
    if (j && j->fresh) { j->fresh = 0; state = REST; }          /* the same job, for another file */
    if (++idle_calls > 180) { state = REST; idle_calls = 0; }   /* no data for three seconds: start again */
    for (;;) switch (state) {
    case REST:
        idle_calls = 0;
        if (!j || !send(0x0600, 0, 0, 0, 0)) return;            /* end any transfer */
        state = STOPPED;
        break;
    /* A read that was given up may still be running. Stop the drive and wait until it stands, and only then empty the
     * buffer: otherwise one more of its sectors can arrive in front of the new ones, and everything is shifted. */
    case STOPPED:
        if (!j) { state = REST; return; }
        if (!send(0x11FF, 0xFFFF, 0, 0, 0)) return;
        polls = 0; state = PAUSE;
        break;
    case PAUSE:
        if (!answer() || !send(0x0000, 0, 0, 0, 0)) return;     /* how is the drive? */
        state = PAUSED;
        break;
    case PAUSED:
        if (!(a = answer())) return;
        a = rs[0] >> 8 & 15;
        if ((a == 0 || (a >= 3 && a <= 5)) && ++polls < 60) { state = PAUSE; return; }     /* busy, playing, seeking, scanning */
        state = EMPTY;
        break;
    case EMPTY:
        if (!j) { state = REST; return; }
        if (!send(0x4800, 0, 0, 0, ESEL)) return;               /* empty partition 0 */
        active = j; state = SELECT;
        break;
    case SELECT:
        if (!(a = answer())) return;
        if (a < 0) { state = REST; return; }
        if (!ready(ESEL) || !send(0x3000, 0, 0, 0, ESEL)) return;       /* drive -> filter 0 */
        state = CONNECT;
        break;
    case CONNECT: {
        if (!(a = answer())) return;
        if (a < 0) { state = REST; return; }
        u32 fad = active->fad + active->done, n = active->sectors - active->done;
        if (!ready(ESEL) || !send(0x1080 | fad >> 16, fad, 0x0080 | n >> 16, n, 0)) return;
        state = PLAY;
        break;
    }
    case PLAY:
        if (!(a = answer())) return;
        state = a < 0 ? REST : RUN;
        return;
    case RUN:
        if (j != active || active->done >= active->sectors) { active = 0; state = REST; if (j) break; return; }
        if (!send(0x5100, 0, 0, 0, 0)) return;
        state = COUNT;
        break;
    case COUNT:
        if (!(a = answer())) return;
        got = rs[3]; copied = 0;
        if (got > active->sectors - active->done) got = active->sectors - active->done;
        if (got > 2 * active->part) got = 2 * active->part;
        if (a != 1 || !got) { state = RUN; return; }
        if (!send(0x5400, 0, 0, 0, 0)) { state = RUN; return; }  /* which sector is the first one? */
        state = WHICH;
        break;
    case WHICH: {
        if (!(a = answer())) return;
        if (a == 2) { state = RUN; return; }
        u32 fad = (rs[0] & 0xFF) << 16 | rs[1];
        /* the wrong one: start again. A drive that keeps saying so is not believed. */
        if (a == 1 && fad != active->fad + active->done && ++strikes < 8) { cd_again++; state = REST; return; }
        if (a == 1 && fad == active->fad + active->done) strikes = 0;
        if (!send(0x6300, 0, 0, got, DRDY | EHST)) { state = RUN; return; }
        sum = active->sum;
        state = GET;
        break;
    }
    case GET:
        if (!(a = answer())) return;
        if (a < 0) { state = RUN; return; }
        if (!ready(DRDY)) return;
        state = COPY;
        break;
    case COPY: {
        u32 n = got - copied < active->part ? got - copied : active->part;
        u32 *out = (u32 *)(active->dst + (active->done + copied) * 2048);
        u32 t = sum, w;
        for (u32 i = 0; i < n * 128; i++) {
            w = DTR; *out++ = w; t += w; w = DTR; *out++ = w; t += w;
            w = DTR; *out++ = w; t += w; w = DTR; *out++ = w; t += w;
        }
        sum = t;
        idle_calls = 0;
        if ((copied += n) < got) return;
        state = END;
        since = timer();
        break;
    }
    case END:                                   /* two steps, told apart by 'copied' */
        if (copied) { if (!send(0x0600, 0, 0, 0, 0)) return; copied = 0; }
        if (!(a = answer())) return;
        if (a < 0) { copied = 1; return; }
        if (!ready(EHST)) return;
        active->done += got; active->sum = sum;
        state = RUN;
        return;
    }
}

static u32 be32(const u8 *p) { return p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

/* before a second try: stop the drive and wait until it stands, two seconds at most */
static void settle(void)
{
    cmd(0x0600, 0, 0, 0, 0);
    cmd(0x11FF, 0xFFFF, 0, 0, 0);
    for (int i = 0; i < 200; i++) {
        for (u16 t = timer(); (u16)(timer() - t) < 2200; ) ;            /* 10 ms */
        if (cmd(0x0000, 0, 0, 0, 0)) continue;
        int a = rs[0] >> 8 & 15;
        if (a == 1 || a == 2) break;
    }
}

/* one sector of the disc's directory, with more tries */
static int cd_sector(u32 fad)
{
    int r = 0;
    for (int tries = 0; tries < 4; tries++) {
        if (tries) settle();
        if (!(r = cd_read(fad, sector, 2048))) break;
    }
    return r;
}

int cd_init(void)
{
    int r;
    cmd(0x7500, 0, 0, 0, 0);                    /* stop any file access */
    cmd(0x0600, 0, 0, 0, 0);                    /* end any transfer */
    /* Standard settings; above all, double speed. Not every drive says when it is done, or needs this at all, so
     * nothing depends on the outcome: the commands after it are repeated while the drive is busy. */
    cmd(0x0400, 0, 0, 0x040F, ESEL);
    for (u32 i = 0; i < 100000 && !(HIRQ & ESEL); i++) ;
    if ((r = cmd(0x48FC, 0, 0, 0, ESEL))) return r;      /* reset all selectors */
    if (wait_hirq(ESEL)) return -4;
    if ((r = cmd(0x6000, 0, 0, 0, ESEL))) return r;      /* 2048-byte sectors */
    if (wait_hirq(ESEL)) return -5;
    if ((r = cd_sector(150 + 16))) return r;
    root_fad = be32(sector + 156 + 6) + 150;
    root_size = be32(sector + 156 + 14);
    return 0;
}

int cd_find(const char *name, u32 *fad, u32 *size)
{
    for (u32 s = 0; s < root_size / 2048; s++) {
        int r = cd_sector(root_fad + s);
        if (r) return r;
        for (u32 p = 0; p < 2048 && sector[p]; p += sector[p]) {
            const u8 *e = sector + p + 33;
            int i = 0;
            while (name[i] && e[i] == (u8)name[i]) i++;
            if (!name[i] && (i == e[-1] || e[i] == ';')) {
                *fad = be32(sector + p + 6) + 150;
                *size = be32(sector + p + 14);
                return 0;
            }
        }
    }
    return -20;
}

u32 cd_sum(const char *name)
{
    for (int i = 0; i < 63 && sums[i].name[0]; i++) {
        int k = 0;
        while (k < 12 && name[k] && sums[i].name[k] == name[k]) k++;
        if (!name[k]) return sums[i].sum;
    }
    return 0;
}

int cd_load(const char *name, void *dst, u32 room)
{
    int r = 0;
    stage(name);
    for (int tries = 0; tries < 6; tries++) {
        u32 fad, size;
        if (tries) { char b[4]; text(2, 16, "READ AGAIN"); text(13, 16, num(b, 1, tries)); settle(); }
        if ((r = cd_find(name, &fad, &size))) continue;
        if (((size + 2047) & ~2047u) > room) return -33;
        if ((r = cd_read(fad, dst, size))) continue;
        u32 s = cd_sum(name);
        if (!s || s == rd_sum) return 0;
        r = -40;                                /* arrived damaged */
    }
    return r;
}

/* the list of sums; its last entry is the sum of the longwords before it */
int cd_sums(void)
{
    int r = 0;
    stage("SUMS.BIN");
    for (int tries = 0; tries < 6; tries++) {
        u32 fad, size, s = 0;
        const u32 *p = (const u32 *)sector;
        if (tries) settle();
        if ((r = cd_find("SUMS.BIN", &fad, &size)) || (r = cd_read(fad, sector, 2048))) continue;
        for (int i = 0; i < 255; i++) s += p[i];
        if (s != p[255]) { r = -41; continue; }
        for (int i = 0; i < 256; i++) bup_work[i] = i < 252 ? p[i] : 0;
        return 0;
    }
    return r;
}
