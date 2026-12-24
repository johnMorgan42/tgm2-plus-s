/* Plain text on NBG1, above everything else. */
#include "hw.h"
#include "font.h"
#define MAP1 0x7C000                    /* 1 word per cell */
#define FONT 0x7E000

void text(int x, int y, const char *s)
{
    vu16 *p = (vu16 *)(VRAM + MAP1) + y * 64 + x;
    while (*s) *p++ = 0xF300 + (*s++ - 31);     /* palette 127; cell 0 is empty, 1 is a space */
}

char *num(char *b, int width, u32 v)
{
    b[width] = 0;
    for (int i = width - 1; i >= 0; i--) { b[i] = v || i == width - 1 ? '0' + v % 10 : ' '; v /= 10; }
    return b;
}

void text_clear(void)
{
    for (int i = 0; i < 64 * 32; i++) ((vu16 *)(VRAM + MAP1))[i] = 0x300;
}

void text_init(void)
{
    for (int c = 0; c < 96; c++)
        for (int y = 0; y < 8; y++) {
            u32 v = 0;
            for (int x = 0; x < 8; x++) v = v << 4 | (font8x8_basic[c + 32][y] >> x & 1 ? 1 : 2);
            R32(VRAM + FONT + 32 + c * 32 + y * 4) = v;
        }
    R16(CRAM + 2032 * 2 + 2) = 0xFFFF;
    R16(CRAM + 2032 * 2 + 4) = 0x8000;
    text_clear();
}
