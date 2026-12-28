/* The arcade's sound chip on the Saturn's.
 *
 * The game drives a Yamaha OPL4 and uses only its 24 sample voices. Its writes to the chip arrive here through the traps
 * at the end of start.s, which put them in a queue; once per refresh they are applied to the Saturn's SCSP, whose
 * voices work nearly the same: one voice each, volumes in the same steps, pitch in the same format. The sound
 * processor is not used. creator/sound.js describes where the samples are.
 */
#include "hw.h"

#define SRAM     0x25A00000
#define SLOT(c, r) R16(0x25B00000 + (c) * 32 + (r))
#define SCSP_MAIN R16(0x25B00400)
#define VOICES   24
#define RINGS    4
#define RING     8192                           /* samples, 8 bits each */
#define STRIDE   (RING + 4)                     /* the sound chip blends the last sample with the one behind it: a copy of the first */
#define RING_AT  (0x80000 - RINGS * STRIDE)
#define SOFTER   8                              /* everything this much quieter, in steps of 3/8 dB, so that the sum fits */
#define PER_STEP 13766                          /* samples per timer step at the full 44100 Hz, times 65536 */
#define AHEAD    (RING - 1024)                  /* how far unpacking may run ahead of the voice */

struct entry { u8 wave, eight; u16 len, loop, rate; u32 at; } __attribute__((packed, aligned(2)));
struct set { u32 n; struct entry e[21]; };
enum { RESIDENT, PACKED, SONG0 };
static struct set dir[16];                      /* ten in the file; the disc reader fills whole sectors */

/* filled by the traps in start.s: register << 8 | value */
#define QUEUE 1024
vu16 snd_queue[QUEUE] __asm__("snd_queue");
vu32 snd_head __asm__("snd_head");
vu8 snd_reg __asm__("snd_reg");
static u32 tail;

/* The game's music: for each of its 16 tracks where it reads next (0: ended) and where its loop starts. The game has a
 * variable for the number of the song too, but clears it as soon as the song has started. */
extern volatile struct { u32 wait, at, loop; } tracks[16] __asm__("v_060b1638");
extern u8 *const game_sounds __asm__("r_40034");
#define SONGS ((const u32 *)(game_sounds + 0xF00))  /* per song the starts of its 16 tracks */
u32 snd_late;

static u8 reg[256];
static struct voice { const struct entry *e; u16 control; u8 set, key, ring; } voice[32];  /* control: SLOT(c, 0); ring: number + 1 */
/* played: samples the voice has used, by the clock, not by counting refreshes: some take longer. done: samples unpacked */
static struct ring { int voice; u32 step, played, part, done; s32 value; int index; } ring[RINGS];
static u16 clock;
static u32 song_fad[8], song_size[8], song_at;
static struct job song_job, keep_job;          /* a song on its way to sound memory / to the cartridge */
static const u8 kept[2] = { 7, 0 };             /* songs kept in the cartridge: mode selection, and the start of a game */
static int keeping;                             /* how many of them are there */
static u32 copy_from, copy_to, copy_left;
static int song_in = -1, song_loading = -1, song_now = -1;    /* in sound memory, on its way there, wanted by the game */

static void find(struct voice *v, u32 wave)
{
    for (int k = RESIDENT; k <= SONG0; k++) {
        const struct set *s = &dir[k];
        v->set = k;
        if (k == SONG0) { if (song_in < 0) break; s += song_in; }
        for (u32 i = 0; i < s->n; i++) if (s->e[i].wave == wave) { v->e = &s->e[i]; return; }
    }
    v->e = 0;
}

static void keys(void) { SLOT(0, 0) = voice[0].control | 0x1000; }  /* acts on the keys of all voices */
static void key_up(int c) { voice[c].control &= ~0x0800; SLOT(c, 0) = voice[c].control; }
/* The key goes up and the voice falls silent at once. A voice takes 3 ms to fade out after its key went up, and in that
 * time it would play whatever its registers point to by then: the memory of the next note, from the middle. */
static void cut(int c) { key_up(c); SLOT(c, 0x16) = 0; }

/* ---- packed effects: IMA ADPCM in high work RAM, unpacked into a ring well ahead of where the voice plays ---- */
static const s16 steps[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143,
    157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552,
    1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487,
    12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767 };

static void unpack(struct ring *r, u32 to)      /* to: multiple of 4 */
{
    const struct entry *e = voice[r->voice].e;
    vu32 *out = (vu32 *)(SRAM + RING_AT + (r - ring) * STRIDE);
    s32 value = r->value; int index = r->index;
    while (r->done < to) {
        u32 n = to - r->done, word = 0;
        if (r->done >= e->len) {                /* silence after the end */
            u32 k = r->done % RING / 4;
            out[k] = 0; if (!k) out[RING / 4] = 0;
            r->done += 4;
            continue;
        }
        if (r->done + n > e->len) n = ((e->len + 3u) & ~3u) - r->done;
        const u8 *s = (const u8 *)e->at + r->done / 2;
        for (u32 i = 0; i < n; i++) {
            u32 c = i & 1 ? *s++ & 15 : *s >> 4;
            s32 st = steps[index], d = st >> 3;
            if (c & 4) d += st;
            if (c & 2) d += st >> 1;
            if (c & 1) d += st >> 2;
            if (c & 8) { value -= d; if (value < -32768) value = -32768; }
            else { value += d; if (value > 32767) value = 32767; }
            if (c & 4) { index += ((c & 3) + 1) * 2; if (index > 88) index = 88; }
            else if (index) index--;
            word = word << 8 | (value >> 8 & 255);
            if ((i & 3) == 3) {
                u32 k = (r->done + i) % RING / 4;
                out[k] = word; if (!k) out[RING / 4] = word;
            }
        }
        r->done += n;
    }
    r->value = value; r->index = index;
}

static void ring_free(int c)
{
    if (voice[c].ring) ring[voice[c].ring - 1].voice = -1;
    voice[c].ring = 0;
}

static void ring_take(int c)                    /* the ring nearest its end when none is free */
{
    int best = 0;
    for (int i = 0; i < RINGS; i++) {
        if (ring[i].voice < 0) { best = i; break; }
        if (ring[i].played > ring[best].played) best = i;
    }
    struct ring *r = &ring[best];
    if (r->voice >= 0) { cut(r->voice); keys(); voice[r->voice].ring = 0; voice[r->voice].e = 0; }
    r->voice = c; r->played = r->part = r->done = 0;
    r->value = (s16)voice[c].e->loop; r->index = 0;     /* the first sample is in the place of the loop start */
    voice[c].ring = best + 1;
}

/* ---- voices ---- */
static void pitch(int c)
{
    const struct entry *e = voice[c].e;
    if (!e) return;
    int oct = reg[0x38 + c] >> 4;
    u32 f = (0x400 | (reg[0x38 + c] & 7) << 7 | reg[0x20 + c] >> 1) * e->rate;
    if (oct > 7) oct -= 16;
    oct--;                                      /* octave 0 is half speed on the OPL4, full speed here */
    if (!f) return;
    while (f < 0x400 << 14) { f <<= 1; oct--; }
    while (f >= 0x800 << 14) { f >>= 1; oct++; }
    f = (f + (1 << 13)) >> 14;
    if (f > 0x7FF) f = 0x7FF;
    if (oct < -8) oct = -8;
    if (oct > 7) oct = 7;
    SLOT(c, 0x10) = (oct & 15) << 11 | (f & 0x3FF);
    if (voice[c].ring) {
        u32 s = PER_STEP * f >> 10;
        ring[voice[c].ring - 1].step = oct < 0 ? s >> -oct : s << oct;
    }
}

/* The arcade used the chip's left output for effects and the right one for music, each with its own volume in register
 * F9, and one loudspeaker for both. Here everything comes out of the middle. */
static void level(int c)
{
    u32 pan = reg[0x68 + c] & 15, mix = (pan > 0 && pan < 8 ? reg[0xF9] >> 3 : reg[0xF9]) & 7, tl = (reg[0x50 + c] >> 1) + mix * 8 + SOFTER;
    int on = mix != 7 && pan != 8;
    SLOT(c, 0x0C) = tl > 255 ? 255 : tl;
    SLOT(c, 0x16) = on ? 0xE000 : 0;
}

/* sets a voice up to play from the start; the key and the volume come later. A packed one has its ring already. */
static void prepare(int c)
{
    struct voice *v = &voice[c];
    find(v, reg[8 + c] | (reg[0x20 + c] & 1) << 8);
    if (v->set == PACKED && !v->ring) v->e = 0;
    if (!v->e) { v->key = 0; return; }
    const struct entry *e = v->e;
    u32 at = e->at, eight = e->eight, loop = e->loop, len = e->len;
    if (v->set == PACKED) {
        at = RING_AT + (v->ring - 1) * STRIDE; eight = 1; loop = 0; len = RING;
    }
    v->control = 0x0020 | eight << 4 | at >> 16;        /* loop forward */
    SLOT(c, 0x00) = v->control;
    SLOT(c, 0x02) = at;
    SLOT(c, 0x04) = loop;
    SLOT(c, 0x06) = len;
    SLOT(c, 0x08) = 0x001F;                     /* at once to full volume, and stay there */
    SLOT(c, 0x0A) = 0x001F;                     /* at once to silence when the key goes up */
    SLOT(c, 0x0E) = 0; SLOT(c, 0x12) = 0; SLOT(c, 0x14) = 0;
    pitch(c);
}

extern u8 __bss_end[] __asm__("__bss_end");

static int song_playing(void)                   /* the songs lie one after another */
{
    for (int i = 0; i < 16; i++) {
        u32 at = tracks[i].at;
        if (!at) continue;
        for (int s = 7; s >= 0; s--) if (at >= SONGS[s * 16]) return s;
    }
    return -1;
}

static void song_step(void)
{
    if (copy_left) {                            /* from the cartridge, a part per refresh */
        u32 n = copy_left < 12288 ? copy_left : 12288;
        const u32 *s = (const u32 *)UNCACHED(copy_from); vu32 *d = (vu32 *)copy_to;
        for (u32 i = n / 16; i; i--) { *d++ = *s++; *d++ = *s++; *d++ = *s++; *d++ = *s++; }
        copy_from += n; copy_to += n; copy_left -= n;
    }
    if (song_loading >= 0 && !copy_left && !job_left(&song_job)) { song_in = song_loading; song_loading = -1; }
    if (cart && keeping < 2) {
        if (!keep_job.sectors) job_set(&keep_job, song_fad[kept[keeping]], song_size[kept[keeping]], (u32)UNCACHED(CART_SONG + keeping * SONG_ROOM));
        else if (!job_left(&keep_job)) { keeping++; keep_job.sectors = 0; }
    }
    if (song_now < 0 || song_now == song_in || song_now == song_loading) return;
    for (int c = 0; c < VOICES; c++)            /* the old song's samples are about to go */
        if (voice[c].e && voice[c].set == SONG0) { key_up(c); voice[c].e = 0; voice[c].key = 0; }
    keys();
    song_in = -1; song_loading = song_now;
    song_job.sectors = song_job.done = copy_left = 0;
    for (int i = 0; i < keeping; i++) if (kept[i] == song_now) {
        copy_from = CART_SONG + i * SONG_ROOM; copy_to = SRAM + song_at; copy_left = (song_size[song_now] + 15) & ~15;
        return;
    }
    job_set(&song_job, song_fad[song_now], song_size[song_now], SRAM + song_at);
}

struct job *sound_job(int urgent)
{
    struct job *j = urgent ? &song_job : &keep_job;
    return job_left(j) ? j : 0;
}
int sound_holds_song(void) { song_now = song_playing(); return song_now >= 0 && song_now != song_in; }

void sound_quiet(int on) { SCSP_MAIN = on ? 0x0200 : 0x020F; }

/* once per refresh, inside the interrupt */
void sound_update(void)
{
    u32 start = 0, stop = 0, tune = 0, loud = 0, head = snd_head;
    if (!song_at) return;                       /* sound_init has not run */
    if (head - tail > QUEUE) tail = head - QUEUE;
    for (; tail != head; tail++) {
        u32 q = snd_queue[tail % QUEUE], r = q >> 8, v = q & 255;
        reg[r] = v;
        if (r == 0xF9) loud = 0xFFFFFF;
        if (r < 8 || r >= 0x80) continue;
        u32 c = (r - 8) % 24, bit = 1u << c;
        switch ((r - 8) / 24) {
        case 1: case 2: tune |= bit; break;
        case 3: loud |= bit; break;
        case 4:
            loud |= bit;
            if (v & 0x80) { if (!voice[c].key) { voice[c].key = 1; start |= bit; } }
            else { voice[c].key = 0; stop |= bit; start &= ~bit; }
            break;
        }
    }
    u16 t = timer(), passed = t - clock;
    clock = t;
    for (int i = 0; i < RINGS; i++) {
        struct ring *r = &ring[i];
        if (r->voice < 0) continue;
        if (start >> r->voice & 1) continue;
        r->part += passed * r->step;
        u32 used = r->part >> 16, at = r->played += used, len = voice[r->voice].e->len;
        r->part &= 0xFFFF;
        if (at > len + 64) { stop |= 1u << r->voice; continue; }
        if (at > r->done && r->done < len) snd_late++;
        u32 to = r->done + used + 512;          /* gains a little on the voice each time */
        if (to < at + 1536) to = at + 1536;
        if (to > at + AHEAD) to = at + AHEAD;
        unpack(r, to & ~3);
    }
    if (start | stop) {
        /* Packed ones first: unpacking their start takes milliseconds, and the others play on until it is done. */
        u32 packed = 0;
        for (int c = 0; c < VOICES; c++) if (start >> c & 1) {
            find(&voice[c], reg[8 + c] | (reg[0x20 + c] & 1) << 8);
            if (voice[c].e && voice[c].set == PACKED) packed |= 1u << c;
        }
        if (packed) {                           /* everything that gives up a ring, before a ring is filled again */
            for (int c = 0; c < VOICES; c++) if (packed >> c & 1 || ((start | stop) >> c & 1 && voice[c].ring)) { cut(c); ring_free(c); }
            keys();
            for (int c = 0; c < VOICES; c++) if (packed >> c & 1) { ring_take(c); unpack(&ring[voice[c].ring - 1], 2048); }
        }
        for (int c = 0; c < VOICES; c++) {
            if (start >> c & 1) { cut(c); if (!(packed >> c & 1)) ring_free(c); }
            else if (stop >> c & 1) { key_up(c); ring_free(c); }
        }
        keys();
        t = timer();
    }
    for (int c = 0; c < VOICES; c++) {
        if (start >> c & 1) prepare(c);
        else if (voice[c].key) {                /* a voice just let go takes a moment to end: leave it as it was */
            if (tune >> c & 1) pitch(c);
            if (loud >> c & 1) level(c);
        }
    }
    if (start) {
        while ((u16)(timer() - t) < 14) ;       /* three samples, for the voices to notice that their key went up */
        for (int c = 0; c < VOICES; c++) if (start >> c & 1 && voice[c].e) { voice[c].control |= 0x0800; SLOT(c, 0) = voice[c].control; }
        keys();
        t = timer();
        while ((u16)(timer() - t) < 14) ;       /* and to start again, before they are heard */
        for (int c = 0; c < VOICES; c++) if (start >> c & 1 && voice[c].e) level(c);
    }
    song_step();
}

int sound_init(void)
{
    static char name[] = "MUS0.BIN";
    u32 fad, size;
    int r;
    while (R8(0x20100063) & 1) ;
    R8(0x20100063) = 1; R8(0x2010001F) = 0x07;  /* sound processor off */
    while (R8(0x20100063) & 1) ;
    SCSP_MAIN = 0x0200;
    for (int c = 0; c < 32; c++) for (int i = 0; i < 0x18; i += 2) SLOT(c, i) = i == 0x0A ? 0x1F : i == 0x0C ? 0xFF : 0;
    SLOT(0, 0) = 0x1000;
    for (int i = 0; i < RINGS; i++) ring[i].voice = -1;
    if ((r = cd_load("SNDDIR.BIN", UNCACHED(dir), (sizeof dir + 2047) & ~2047))) return r;
    if ((r = cd_find("SND.BIN", &fad, &size)) || (r = cd_load("SND.BIN", (void *)SRAM, 0x80000))) return r;
    song_at = (size + 3) & ~3;
    for (int i = 0; i < 8; i++) {
        name[3] = '0' + i;
        if ((r = cd_find(name, &song_fad[i], &song_size[i]))) return r;
    }
    static const struct { char name[8]; u32 at, end; } packed[] = {
        { "FXA.BIN", FXA_AT, FXA_END }, { "FXB.BIN", FXB_AT, FXB_END }, { "FXC.BIN", 0, FXC_END } };
    for (int i = 0; i < 3; i++) {
        if ((r = cd_find(packed[i].name, &fad, &size))) return r;
        size = (size + 2047) & ~2047;
        u32 at = packed[i].at ? packed[i].at : packed[i].end - size;
        if (at + size > packed[i].end || (!packed[i].at && at < (u32)__bss_end)) return -33;
        if ((r = cd_load(packed[i].name, UNCACHED(at), size))) return r;
    }
    cache_purge();
    song_in = song_loading = song_now = -1; tail = snd_head;
    sound_quiet(0);
    return 0;
}
