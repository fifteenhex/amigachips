/*
 * test_debpl.c - do Denise's bitplane shifters work from C, and what
 * does a screen through them cost?
 *
 * The chip is checked in tb/tb_denise_bitplanes.cpp. This is the
 * host's view: a renderer that has a line's fetched words -- Agnus
 * handed them over -- and wants the colour index of every pixel,
 * including the two things it cannot work out for itself, which are
 * BPLCON1's scroll and the dual-playfield split.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "amigachips_debpl.h"

#define R_BPLCON0   0x100
#define R_BPLCON1   0x102
#define R_FMODE     0x1fc

static int fails;

static void ck(const char *w, int ok)
{
    printf(ok ? "  ok   %s\n" : "  FAIL %s\n", w);
    if (!ok) {
        fails++;
    }
}

static void ckx(const char *w, unsigned got, unsigned want)
{
    if (got == want) {
        printf("  ok   %s\n", w);
    } else {
        printf("  FAIL %s: got %x want %x\n", w, got, want);
        fails++;
    }
}

int main(void)
{
    AmigaChipsDeBpl *d = amigachips_debpl_new(0);
    AmigaChipsDeBpl *l = amigachips_debpl_new(1);
    struct timespec t0, t1;
    double ms;
    uint8_t idx[64], pf1[64], pf2[64];
    uint16_t w[8 * 4];
    unsigned i, n, line, word;

    printf("denise's bitplanes: a word a plane, a bit a pixel\n");

    printf("\nthree planes, and the bits line up\n");
    amigachips_debpl_write(d, R_BPLCON0, 0x3000);   /* three planes */
    amigachips_debpl_write(d, R_BPLCON1, 0x0000);
    ckx("the chip read three planes out of BPLCON0",
        amigachips_debpl_bpu(d), 3);
    w[0] = 0xff00;                  /* plane 1: left half */
    w[1] = 0x0ff0;                  /* plane 2: middle */
    w[2] = 0x00ff;                  /* plane 3: right half */
    n = amigachips_debpl_fetch(d, w, 3, 1, idx, NULL, NULL);
    ckx("sixteen pixels came out", n, 16);
    printf("       the indices:");
    for (i = 0; i < 16; i++) {
        printf(" %u", idx[i]);
    }
    printf("\n");
    {
        int ok = 1;

        for (i = 0; i < 4; i++) {
            ok = ok && idx[i] == 1;         /* plane 1 only */
        }
        for (i = 4; i < 8; i++) {
            ok = ok && idx[i] == 3;         /* planes 1 and 2 */
        }
        for (i = 8; i < 12; i++) {
            ok = ok && idx[i] == 6;         /* planes 2 and 3 */
        }
        for (i = 12; i < 16; i++) {
            ok = ok && idx[i] == 4;         /* plane 3 only */
        }
        ck("1, 3, 6 and 4 -- one bit per plane, MSB first", ok);
    }

    printf("\nand BPLCON1 scrolls the playfield, which arithmetic "
           "cannot\n");
    amigachips_debpl_write(d, R_BPLCON1, 0x0004);   /* PF1 delayed 4 */
    w[0] = 0xffff;
    w[1] = 0x0000;
    w[2] = 0x0000;
    amigachips_debpl_fetch(d, w, 3, 1, idx, NULL, NULL);
    printf("       with a delay of four:");
    for (i = 0; i < 8; i++) {
        printf(" %u", idx[i]);
    }
    printf("\n");
    {
        /*
         * THE DELAY SHOWS THE PREVIOUS FETCH, which is the whole
         * mechanism and not an edge case: a scrolled playfield is
         * four pixels behind, so its first four pixels are the last
         * four of the fetch before -- plane 3's $00FF, delayed with
         * plane 1 because both are ODD planes and take PF1's delay.
         * That is why the fetch window opens before the display
         * window on a real machine.
         */
        int ok = 1;

        for (i = 0; i < 4; i++) {
            ok = ok && idx[i] == 4;
        }
        for (i = 4; i < 16; i++) {
            ok = ok && idx[i] == 1;
        }
        ck("the first four pixels are the tail of the fetch before",
           ok);
    }
    amigachips_debpl_write(d, R_BPLCON1, 0x0000);

    printf("\nand DBLPF splits the planes into two playfields\n");
    amigachips_debpl_write(d, R_BPLCON0, 0x3400);   /* three, DBLPF */
    ck("the chip says dual playfield", amigachips_debpl_dblpf(d));
    w[0] = 0xffff;                  /* plane 1 -> playfield 1 */
    w[1] = 0xffff;                  /* plane 2 -> playfield 2 */
    w[2] = 0x0000;
    amigachips_debpl_fetch(d, w, 3, 1, idx, pf1, pf2);
    ckx("playfield 1 has its own index", pf1[0], 1);
    ckx("...and so has playfield 2", pf2[0], 1);
    amigachips_debpl_write(d, R_BPLCON0, 0x3000);

    printf("\nan AGA part is a different build, with eight planes\n");
    amigachips_debpl_write(l, R_BPLCON0, 0x0010);   /* BPU3: eight */
    ckx("a Lisa reads eight planes out of BPLCON0",
        amigachips_debpl_bpu(l), 8);
    amigachips_debpl_write(d, R_BPLCON0, 0x0010);
    ck("a Denise cannot: the eighth plane is not in the part",
       amigachips_debpl_bpu(d) != 8);
    amigachips_debpl_write(d, R_BPLCON0, 0x3000);

    printf("\nand FMODE makes one fetch sixty-four pixels\n");
    amigachips_debpl_write(l, R_BPLCON0, 0x1000);   /* one plane */
    amigachips_debpl_write(l, R_FMODE, 0x0003);
    for (i = 0; i < 4; i++) {
        w[i] = (uint16_t)(i & 1 ? 0x0000 : 0xffff);
    }
    n = amigachips_debpl_fetch(l, w, 1, 4, idx, NULL, NULL);
    ckx("a 64-bit fetch is sixty-four pixels", n, 64);
    ck("and the four words come out in order",
       idx[0] == 1 && idx[16] == 0 && idx[32] == 1 && idx[48] == 0);

    printf("\nwhat a screen through the shifters costs\n");
    amigachips_debpl_write(d, R_BPLCON0, 0x3000);
    memset(w, 0xa5, sizeof(w));
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (line = 0; line < 256; line++) {
        for (word = 0; word < 44; word++) {
            amigachips_debpl_fetch(d, w, 3, 1, idx, NULL, NULL);
        }
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    ms = (t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
    printf("       256 lines of 44 words, three planes: %.2f ms a "
           "frame, %.0f%% of a core\n", ms, ms / 20.0 * 100.0);
    /*
     * THIS IS THE EXPENSIVE ONE, and the number is the point: every
     * pixel of a screen is a bitplane pixel, so there is no span to
     * walk as there is for the sprites and no clock to skip as there
     * is for the fetch engine. A host pays it for the whole picture
     * or not at all.
     */
    ck("a frame costs less than a frame is worth", ms < 20.0);

    amigachips_debpl_free(d);
    amigachips_debpl_free(l);
    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    return fails ? 1 : 0;
}
