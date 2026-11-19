/*
 * test_bpldma.c - does the bitplane DMA LIBRARY work, and what does a
 * frame of fetching cost?
 *
 * The chip is checked in tb/tb_agnus_bpldma.cpp. This is the host's
 * view: a renderer that wants a line's worth of bitplane words and
 * lets the chip decide WHERE they come from -- which is the whole
 * point, because the fetch window, the pointers and the modulos are
 * the three things an emulator usually reimplements and gets subtly
 * wrong.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include <stdio.h>
#include <time.h>
#include "amigachips_bpldma.h"

#define R_DIWSTRT   0x08e
#define R_DIWSTOP   0x090
#define R_DDFSTRT   0x092
#define R_DDFSTOP   0x094
#define R_BPL1MOD   0x108
#define R_BPL2MOD   0x10a
#define R_BPL1PTH   0x0e0

#define CCKS        227

static int fails;

static void ck(const char *w, int ok)
{
    printf(ok ? "  ok   %s\n" : "  FAIL %s\n", w);
    if (!ok) {
        fails++;
    }
}

static struct {
    int plane;
    uint32_t addr;
} got[256];
static unsigned ngot;

static void fetch(void *o, int plane, uint32_t addr)
{
    if (ngot < 256) {
        got[ngot].plane = plane;
        got[ngot].addr = addr;
        ngot++;
    }
}

static void ptr(AmigaChipsBplDma *b, int plane, uint32_t addr)
{
    amigachips_bpldma_write(b, R_BPL1PTH + plane * 4, addr >> 16);
    amigachips_bpldma_write(b, R_BPL1PTH + plane * 4 + 2, addr & 0xffff);
}

int main(void)
{
    AmigaChipsBplDmaOps ops = { fetch, NULL };
    AmigaChipsBplDma *b = amigachips_bpldma_new(&ops);
    struct timespec t0, t1;
    double ms;
    unsigned n, y, i;
    int ok;

    printf("agnus's bitplane DMA: two windows, and they differ\n");

    /* A standard lores screen: DDF $38..$D0, DIW $2C81..$2CC1 */
    amigachips_bpldma_write(b, R_DDFSTRT, 0x0038);
    amigachips_bpldma_write(b, R_DDFSTOP, 0x00d0);
    amigachips_bpldma_write(b, R_DIWSTRT, 0x2c81);
    amigachips_bpldma_write(b, R_DIWSTOP, 0x2cc1);
    amigachips_bpldma_write(b, R_BPL1MOD, 0);
    amigachips_bpldma_write(b, R_BPL2MOD, 0);
    ptr(b, 0, 0x001000);
    amigachips_bpldma_set_mode(b, 1, 0);

    printf("\nnothing is fetched above the display window\n");
    ngot = 0;
    amigachips_bpldma_line(b, 0x10, CCKS);
    ck("line $10 fetches nothing", ngot == 0);
    ck("and the chip says the line is not displayed",
       !amigachips_bpldma_diw_line(b));

    printf("\nand inside it, a line's worth\n");
    ngot = 0;
    n = amigachips_bpldma_line(b, 0x2c, CCKS);
    printf("       %u words on the first displayed line\n", n);
    ck("twenty words, which is 320 pixels", n == 20);
    ck("the chip says this line is displayed",
       amigachips_bpldma_diw_line(b));
    ok = 1;
    for (i = 0; i < ngot && i < 20; i++) {
        if (got[i].plane != 0 || got[i].addr != 0x1000 + i * 2) {
            printf("       fetch %u: plane %d at %06x\n", i, got[i].plane,
                   got[i].addr);
            ok = 0;
        }
    }
    ck("consecutive words of plane 1, from its pointer", ok);

    printf("\nand the modulo is added at the end of the line\n");
    amigachips_bpldma_write(b, R_BPL1MOD, 40);
    ngot = 0;
    amigachips_bpldma_line(b, 0x2d, CCKS);
    /*
     * THE MODULO IS ADDED AT THE END OF A LINE, so a modulo written
     * after a line has run shows up on the line after THAT -- which
     * is why this runs two.
     */
    amigachips_bpldma_line(b, 0x2d, CCKS);
    ngot = 0;
    amigachips_bpldma_line(b, 0x2e, CCKS);
    ck("the line after starts a modulo further on",
       ngot > 0 && got[0].addr == 0x1000 + 3 * 20 * 2 + 2 * 40);
    amigachips_bpldma_write(b, R_BPL1MOD, 0);

    printf("\nthree planes are fetched in the chip's own order\n");
    ptr(b, 0, 0x002000);
    ptr(b, 1, 0x003000);
    ptr(b, 2, 0x004000);
    amigachips_bpldma_set_mode(b, 3, 0);
    ngot = 0;
    n = amigachips_bpldma_line(b, 0x2e, CCKS);
    printf("       %u words for three planes\n", n);
    ck("sixty words: twenty of each", n == 60);
    {
        unsigned per[8] = { 0 };

        for (i = 0; i < ngot; i++) {
            if (got[i].plane < 8) {
                per[got[i].plane]++;
            }
        }
        ck("and each plane got twenty",
           per[0] == 20 && per[1] == 20 && per[2] == 20);
    }

    printf("\nwhat a frame of fetching costs\n");
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (y = 0; y < 312; y++) {
        ngot = 0;
        amigachips_bpldma_line(b, y, CCKS);
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    ms = (t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
    printf("       312 lines of 227 colour clocks: %.2f ms a frame, "
           "%.1f%% of a core\n", ms, ms / 20.0 * 100.0);
    ck("a frame costs less than a frame is worth", ms < 20.0);

    amigachips_bpldma_free(b);
    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    return fails ? 1 : 0;
}
