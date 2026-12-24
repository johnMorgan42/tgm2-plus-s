/* Test build only (make viewer): shows captured arcade screens from SCENES.BIN one after another instead of running
 * the game. Each is held for 12 refreshes once its background is up, with 6 dark refreshes in between.
 * Needs the 4 MB cartridge, and holds at most 13 screens there, where the game keeps songs. */
#include "hw.h"
extern u32 HW_SPRITES[] __asm__("HW_SPRITES"), HW_PALETTE[] __asm__("HW_PALETTE"), HW_ZOOM[] __asm__("HW_ZOOM"), HW_VREGS[] __asm__("HW_VREGS");
extern const u32 r_68b58[11] __asm__("r_68b58");
#define SCENE 0xB300

void viewer_init(void)
{
    u32 fad, size;
    R16(0x257EFFFE) = 1; SCU(0xB0) = 0x23301FF0; SCU(0xB8) = 0x13;
    if (cd_find("SCENES.BIN", &fad, &size) || size > CART_BG - CART_SONG || cd_read(fad, UNCACHED(CART_SONG), size)) { text(2, 12, "SCENES"); for (;;) ; }
    R32(0x26000F00) = size / SCENE;
}

static void put(u32 *to, const u32 **from, u32 bytes) { const u32 *s = *from; for (u32 n = bytes / 4; n; n--) *to++ = *s++; *from = s; }

void viewer(void)
{
    static int scene = -1, age, held;
    if (held) held++;
    if (scene < 0 || held > 18) {
        if (++scene >= (int)R32(0x26000F00)) { scene = R32(0x26000F00) - 1; return; }
        const u32 *s = (const u32 *)UNCACHED(CART_SONG + scene * SCENE);
        put(HW_SPRITES, &s, 0x6000); put(HW_PALETTE, &s, 0x5000);
        put(HW_ZOOM, &s, 0x200); put(HW_VREGS, &s, 0x100);
        for (u32 b = 12; b < 32; b++) { u32 *p = HW_SPRITES + b * 0x200; p[0] = p[1] = 0; }
        /* the map: scenes carry number and frame of the background in place of the unused word at the end */
        u32 bg = HW_VREGS[0], *p = HW_SPRITES + 12 * 0x200;
        if (bg != BG_NONE) for (int i = 0; i < 2; i++, p += 0x200) { p[0] = r_68b58[bg >> 8]; p[1] = ((bg & 255) / 4 * 15) << 16 | (bg & 3) * 20; }
        held = age = 0;
    }
    age++;
    if (!held && age > 4 && bg_settled() && !items_job()) { held = 1; }
    VDP2(0x110) = held && held <= 12 ? 0 : 0x7F;        /* dark: every layer minus 256 */
    VDP2(0x114) = VDP2(0x116) = VDP2(0x118) = 0x100;
}
