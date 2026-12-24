/* The part of the stand-in start-up ROM that makes the disc readable: the drive refuses to read data until the
 * console has asked it to check the disc. */
#define R16(a) (*(volatile unsigned short *)(a))
#define HIRQ R16(0x25890008)
#define CR(n) R16(0x25890018 + (n) * 4)
static void wait(unsigned bit) { for (int i = 0; i < 3000000 && !(HIRQ & bit); i++) ; }
static unsigned cmd(unsigned a, unsigned b, unsigned c, unsigned d)
{
    HIRQ = 0xFFFE; CR(0) = a; CR(1) = b; CR(2) = c; CR(3) = d; wait(1);
    unsigned r = CR(0); CR(1); CR(2); CR(3); return r >> 8;
}
void bios_bup_init(void);                       /* bios_bup.c */
void bios_disc(void)
{
    *(volatile unsigned *)0x06000358 = (unsigned)bios_bup_init;
    for (volatile int i = 0; i < 400000; i++) ;
    for (int n = 0; n < 200; n++) {             /* wait until the drive has settled */
        unsigned s = cmd(0, 0, 0, 0) & 15;
        if (s == 1 || s == 2 || s == 5) break;
        for (volatile int i = 0; i < 20000; i++) ;
    }
    HIRQ = 0xFDFF; cmd(0xE000, 0, 0, 0); wait(0x200);
    for (volatile int i = 0; i < 20000; i++) ;
}
