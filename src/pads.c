/* The two control pads, turned into the arcade's control word.
 *
 * The console's controller chip collects the pads shortly before each vertical blank, once asked. So each refresh
 * picks up what the last request brought, then asks again.
 */
#include "hw.h"

#define OREG(n) R8(0x20100021 + (n) * 2)
#define SF      R8(0x20100063)

u16 pads[2];                                    /* 1 = pressed: PAD_* in hw.h */
static u16 direction[2], held[2];

/* The arcade has four-way sticks, so a diagonal never reaches the game. Here the direction pressed last wins, and
 * the one still held comes back when that is let go. */
static u16 four_way(int n, u16 p)
{
    u16 d = p & PAD_DIRS, fresh = d & ~held[n];
    held[n] = d;
    if (fresh) direction[n] = fresh & -fresh;
    if (!(direction[n] & d)) direction[n] = d & -d;
    return (p & ~PAD_DIRS) | direction[n];
}

void pads_read(void)
{
    if (SF & 1) return;                         /* not ready: keep the last state */
    u32 at = 0;
    for (int port = 0; port < 2; port++) {
        u32 count = OREG(at) & 15;              /* more than one with a multitap; only the first is used */
        at++;
        u16 p = 0;
        for (u32 i = 0; i < count && at < 32; i++) {
            u32 id = OREG(at), size = id & 15;
            if (id == 0xFF) { at++; continue; } /* empty multitap socket */
            if (!i && size >= 2 && at + 2 < 32 && id >> 4 != 0xE) p = ~(OREG(at + 1) << 8 | OREG(at + 2)) & PAD_ALL;
            at += 1 + size;
        }
        pads[port] = four_way(port, p);
    }
    R8(0x20100001) = 0x40;                      /* no more data wanted */
}

void pads_ask(void)
{
    if (SF & 1) return;
    SF = 1;
    R8(0x20100001) = 0x00; R8(0x20100003) = 0x08; R8(0x20100005) = 0xF0;
    R8(0x2010001F) = 0x10;                      /* INTBACK: pads only */
}

/* the arcade's control word, 1 = pressed: player 1 in the top byte, player 2 below, then coins and switches */
u32 pads_arcade(void)
{
    static const struct { u16 pad; u8 bit; } m[] = {
        { PAD_UP, 0x80 }, { PAD_DOWN, 0x40 }, { PAD_RIGHT, 0x20 }, { PAD_LEFT, 0x10 },
        { PAD_A, 0x08 }, { PAD_B, 0x04 }, { PAD_C, 0x02 }, { PAD_START, 0x01 } };
    u32 v = 0;
    for (int n = 0; n < 2; n++) {
        u16 p = pads[n];
        if ((p & PAD_TEST) == PAD_TEST) { v |= 0x20; continue; }        /* the operator's test switch */
        for (u32 i = 0; i < sizeof m / sizeof *m; i++) if (p & m[i].pad) v |= m[i].bit << (n ? 16 : 24);
        if (p & PAD_X) v |= 1 << n;                                     /* coin */
    }
    return v;
}
