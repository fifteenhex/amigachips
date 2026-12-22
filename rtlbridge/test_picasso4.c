/*
 * test_picasso4.c - checks the LIBRARY: that amigachips_picasso4.h's calls
 * reach the verilated card the way the header says (68000 lanes in each
 * window, the configuration space and _configure(), the flash, the
 * frame both ways, /INT2), not the board, which is tb/tb_picasso4's
 * business. Measures the cost of a tick and a frame.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include "amigachips_picasso4.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

static int fails, checks;
static void ck(const char *w, unsigned long got, unsigned long want) {
    checks++;
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %lx want %lx\n", w, got, want); fails++; }
}
static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
    return t.tv_sec + t.tv_nsec * 1e-9;
}

#define BASE 0x40000000u
#define IO (BASE + 0x600000u)
#define VRAM1 (BASE + 0x1000000u)

static AmigaChipsPicasso4 *p;
static void wsr(int i, int v) { amigachips_picasso4_write(p, IO + 0x3c4, 2, (unsigned)(i << 8 | v), NULL); }
static void wcr(int i, int v) { amigachips_picasso4_write(p, IO + 0x3d4, 2, (unsigned)(i << 8 | v), NULL); }
static void wgr(int i, int v) { amigachips_picasso4_write(p, IO + 0x3ce, 2, (unsigned)(i << 8 | v), NULL); }
static unsigned rgr(int i) {
    amigachips_picasso4_write(p, IO + 0x3ce, 1, (unsigned)i, NULL);
    return amigachips_picasso4_read(p, IO + 0x3cf, 1, NULL);
}
static void out8(uint32_t port, int v) { amigachips_picasso4_write(p, IO + port, 1, (unsigned)v, NULL); }
static unsigned in8(uint32_t port) { return amigachips_picasso4_read(p, IO + port, 1, NULL); }

static void set_mode(int w, int h, int pitch, int bpp, int hdr) {
    int chars = w / 8, htot = chars + 8, hbe = chars + 7;
    int vtot = h + 8, vde = h - 1, vbs = h, vbe = h + 7, vss = h + 2, vse = h + 5;
    out8(0x3c2, 0x0f);
    wcr(0x11, 0x00);
    wcr(0x00, htot - 5); wcr(0x01, chars - 1); wcr(0x02, chars); wcr(0x03, hbe & 0x1f);
    wcr(0x04, chars + 2); wcr(0x05, ((chars + 5) & 0x1f) | ((hbe & 0x20) ? 0x80 : 0));
    wcr(0x06, (vtot - 2) & 0xff);
    wcr(0x07, (((vtot - 2) >> 8) & 1) | (((vde >> 8) & 1) << 1) | (((vss >> 8) & 1) << 2) |
              (((vbs >> 8) & 1) << 3) | 0x10 | ((((vtot - 2) >> 9) & 1) << 5) | (((vde >> 9) & 1) << 6) | (((vss >> 9) & 1) << 7));
    wcr(0x09, 0x40); wcr(0x10, vss & 0xff); wcr(0x11, vse & 0x0f); wcr(0x12, vde & 0xff);
    wcr(0x13, (pitch / 8) & 0xff); wcr(0x14, 0); wcr(0x15, vbs & 0xff); wcr(0x16, vbe & 0xff); wcr(0x18, 0xff);
    wcr(0x0c, 0); wcr(0x0d, 0); wcr(0x1b, 0x02 | (((pitch / 8) >> 8) & 1) << 4); wcr(0x1d, 0); wcr(0x1a, 0);
    wsr(0x07, 0xa0 | ((bpp == 8 ? 0 : bpp == 16 ? 3 : bpp == 24 ? 2 : 4) << 1) | 1);
    wsr(0x01, 0x01);
    for (int i = 0; i < 4; i++) in8(0x3c6);
    out8(0x3c6, hdr); out8(0x3c6, 0xff);
    wcr(0x17, 0xc3);
}

int main(void) {
    static uint8_t flash[128 * 1024];
    for (unsigned i = 0; i < sizeof flash; i++) flash[i] = (uint8_t)(i ^ (i >> 9));
    int slave = -1;

    /* without a flash: the ROM bit clear, the flash window FFh */
    p = amigachips_picasso4_new(NULL, 0);
    uint8_t t, pr, fl; uint16_t mf; uint32_t sz;
    amigachips_picasso4_autoconfig(p, &t, &pr, &fl, &mf, &sz);
    ck("autoconfig without flash: er_Type 81h", t, 0x81);
    ck("...product 18h, manufacturer 0877h, 32 Mbytes", (unsigned long)pr | mf << 8 | (unsigned long)(sz >> 20) << 24, 0x18 | 0x0877 << 8 | 32ul << 24);
    ck("er_Type's high nybble through the configuration space", amigachips_picasso4_cfg_read(p, 0x00, 1) & 0xf0, 0x80);
    ck("er_Product, inverted", amigachips_picasso4_cfg_read(p, 0x04, 1), 0xef);
    amigachips_picasso4_configure(p, BASE);
    uint32_t b = 0;
    ck("_configure(): configured at the base", amigachips_picasso4_configured(p, &b) && b == BASE, 1);
    amigachips_picasso4_read(p, BASE + 0x200, 1, &slave);
    ck("the flash window reads FFh with no flash", amigachips_picasso4_read(p, BASE + 0x200, 1, &slave), 0xff);
    ck("...and the board answered", slave, 1);
    amigachips_picasso4_free(p);

    /* with the flash */
    p = amigachips_picasso4_new(flash, sizeof flash);
    amigachips_picasso4_autoconfig(p, &t, NULL, NULL, NULL, NULL);
    ck("autoconfig with flash: er_Type 91h (diag ROM)", t, 0x91);
    ck("shut up: not yet", amigachips_picasso4_shutup(p), 0);
    amigachips_picasso4_set_cfgin(p, 0);
    ck("without /CFGIN the configuration space is open bus", amigachips_picasso4_cfg_read(p, 0x00, 1), 0xff);
    amigachips_picasso4_set_cfgin(p, 1);
    amigachips_picasso4_cfg_write(p, 0x44, 2, BASE >> 16);
    ck("a word to 44h configures", amigachips_picasso4_configured(p, &b) && b == BASE, 1);
    uint64_t t0 = amigachips_picasso4_ticks(p);
    ck("flash: byte at +200h is flash[100h]", amigachips_picasso4_read(p, BASE + 0x200, 1, NULL), flash[0x100]);
    ck("an access took ticks", amigachips_picasso4_ticks(p) - t0 > 2, 1);
    amigachips_picasso4_read(p, BASE - 4, 4, &slave);
    ck("below the board nobody answers", slave, 0);

    /* lanes: a long, a word, a byte in each window */
    uint8_t *vram = amigachips_picasso4_vram(p, NULL);
    wsr(0x02, 0x0f);
    amigachips_picasso4_write(p, VRAM1 + 0x100, 4, 0x11223344u, NULL);
    ck("a long at 1000100h lands in address order", vram[0x100] | vram[0x101] << 8 | vram[0x102] << 16 | vram[0x103] << 24, 0x44332211u);
    ck("...and reads back as the long", amigachips_picasso4_read(p, VRAM1 + 0x100, 4, NULL), 0x11223344u);
    amigachips_picasso4_write(p, VRAM1 + 0x106, 2, 0xaabb, NULL);
    ck("a word at +106h: AA at 106h, BB at 107h", vram[0x106] | vram[0x107] << 8, 0xbbaa);
    ck("...reads back as the word", amigachips_picasso4_read(p, VRAM1 + 0x106, 2, NULL), 0xaabb);
    amigachips_picasso4_write(p, VRAM1 + 0x109, 1, 0x5c, NULL);
    ck("a byte at +109h", vram[0x109], 0x5c);
    ck("...reads back", amigachips_picasso4_read(p, VRAM1 + 0x109, 1, NULL), 0x5c);
    amigachips_picasso4_write(p, VRAM1 + 0x400100, 2, 0x1234, NULL);
    ck("aperture 1 (1400000h): the word swapped", vram[0x100] | vram[0x101] << 8, 0x1234);
    amigachips_picasso4_write(p, IO + 0x3c4, 2, 0x0612, NULL);
    out8(0x3c4, 0x06);
    ck("I/O window: a word to 3C4h is index then data (SR6 = 12h)", in8(0x3c5), 0x12);
    ck("PCI config window: PCI00 as a long", amigachips_picasso4_read(p, BASE + 0x401000, 4, NULL), 0x00b81013u);
    ck("PCI config window: its byte 3", amigachips_picasso4_read(p, BASE + 0x401003, 1, NULL), 0x13);

    /* a fill with the poll boost */
    out8(0x3c2, 0x01);
    wgr(0x0e, 0x20);
    wgr(0x01, 0x5a); wgr(0x20, 0xff); wgr(0x21, 0x00); wgr(0x22, 0x3f); wgr(0x23, 0x00);
    wgr(0x24, 0x00); wgr(0x25, 0x01); wgr(0x30, 0xc0); wgr(0x32, 0x0d); wgr(0x33, 0x04);
    wgr(0x28, 0x00); wgr(0x29, 0x00); wgr(0x2a, 0x08);
    wgr(0x31, 0x02);
    ck("the engine is busy", amigachips_picasso4_blt_busy(p), 1);
    int polls = 0;
    while ((rgr(0x31) & 1) && polls < 100000) polls++;
    ck("256 x 64 fill done, polling made progress", vram[0x80000 + 63 * 256 + 255] == 0x5a && polls < 100000, 1);

    /* a frame both ways */
    for (int i = 0; i < 256; i++) {
        out8(0x3c8, i); out8(0x3c9, i >> 2); out8(0x3c9, (255 - i) >> 2); out8(0x3c9, ((i * 3) >> 2) & 0x3f);
    }
    enum { W = 128, H = 32 };
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) vram[y * 256 + x] = (uint8_t)(x + 2 * y);
    set_mode(W, H, 256, 8, 0x00);
    int w, h, bpp; uint32_t hz, ft;
    ck("mode()", amigachips_picasso4_mode(p, &w, &h, &bpp, &hz, &ft) && w == W && h == H && bpp == 8, 1);
    const uint32_t *pix; int fw, fh;
    amigachips_picasso4_run_frame(p, 10000000, &pix, &fw, &fh);
    double a = now();
    ck("run_frame", amigachips_picasso4_run_frame(p, 10000000, &pix, &fw, &fh) && fw == W && fh == H, 1);
    double frame_s = now() - a;
    static uint32_t rendered[W * H];
    ck("render() size", (unsigned long)amigachips_picasso4_render(p, rendered, W * H), W * H);
    int diff = 0;
    for (int i = 0; i < W * H; i++) if ((pix[i] & 0xffffff) != (rendered[i] & 0xffffff)) diff++;
    ck("RTL frame and render agree through the board: pixels differing", (unsigned long)diff, 0);
    uint8_t i0 = vram[3 * 256 + 9];
    ck("pixel (9,3) is palette[x+2y]'s red", (pix[3 * W + 9] >> 16) & 0xff, (unsigned long)((i0 >> 2) << 2 | (i0 >> 2) >> 4));

    /* /INT2 from the vertical interrupt */
    wcr(0x11, 0x05); wcr(0x11, 0x15);           /* enabled and cleared (CR11[4] = 0), then armed */
    wgr(0x17, 0x04);
    amigachips_picasso4_write(p, BASE + 0, 1, 0x02, NULL);     /* the bank byte: registers, not flash */
    amigachips_picasso4_run_frame(p, 10000000, NULL, NULL, NULL);
    amigachips_picasso4_run(p, 4);
    ck("/INT2 pulled by the vertical interrupt", amigachips_picasso4_int2(p), 1);
    ck("+408h bit 7 shows it", amigachips_picasso4_read(p, BASE + 0x408, 1, NULL) >> 7, 1);
    wcr(0x11, 0x05);
    ck("cleared", amigachips_picasso4_int2(p), 0);

    a = now();
    amigachips_picasso4_run(p, 1000000);
    double ns = (now() - a) * 1e9 / 1000000;
    printf("  cost: %.0f ns per tick displaying %dx%d at 8 bpp; a frame of %u ticks %.1f ms\n", ns, W, H, ft, frame_s * 1e3);
    amigachips_picasso4_free(p);
    printf("test_picasso4: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
