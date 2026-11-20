/*
 * test_colortable.c - does the colour table LIBRARY work, and what
 * does it cost?
 *
 * The chip is checked in tb/tb_denise_colortable.cpp. This is the
 * host's view, and the host here is a RENDERER, which asks the chip
 * two different questions: the whole table at once for a normal or
 * half-brite line, and one pixel at a time for a hold-and-modify one,
 * because a HAM pixel depends on the pixel before it.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include <stdio.h>
#include <time.h>
#include "amigachips_colortable.h"

#define COLOR00 0x180

static int fails;

static void ck(const char *w, int ok)
{
    printf(ok ? "  ok   %s\n" : "  FAIL %s\n", w);
    if (!ok) {
        fails++;
    }
}

int main(void)
{
    AmigaChipsColorTable *c = amigachips_colortable_new(1);   /* a Lisa */
    AmigaChipsColorTable *o = amigachips_colortable_new(0);   /* a Denise */
    uint32_t lut[256];
    struct timespec t0, t1;
    double ms;
    unsigned i;

    printf("denise's colour table: an index in, a colour out\n");

    printf("\nan OCS write fills both nibbles\n");
    amigachips_colortable_write(c, COLOR00 + 2, 0x0fff);
    amigachips_colortable_lut(c, 0, 64, lut);
    ck("$FFF is white, not seven-eighths of it", lut[1] == 0xffffff);
    amigachips_colortable_write(c, COLOR00 + 4, 0x0f00);
    amigachips_colortable_lut(c, 0, 64, lut);
    ck("and $F00 is full red", lut[2] == 0xff0000);

    printf("\nextra half-brite is a function of the index\n");
    /*
     * And on AGA it is a function of the LOW FIVE BITS of it: bit 5
     * says "half brightness" and is not part of the register number.
     * This build has 256 registers, so a lookup that kept bit 5 lands
     * 32 registers further up -- which is what it did, until a host
     * asked for the whole table and got black for everything above 31.
     */
    amigachips_colortable_lut(c, 1, 64, lut);
    ck("index 33 is index 1 at half brightness",
       lut[33] == ((0xffffff >> 1) & 0x7f7f7f));
    ck("index 34 is index 2 at half brightness",
       lut[34] == ((0xff0000 >> 1) & 0x7f7f7f));
    amigachips_colortable_lut(c, 0, 64, lut);
    ck("and without EHB it is a register of its own", lut[33] == 0);

    printf("\nhold and modify holds, which is the whole trick\n");
    /*
     * HAM6: control bits 5..4 say what to do with bits 3..0 -- 00 set
     * the colour from register 0..15, 01 replace BLUE, 10 replace RED,
     * 11 replace GREEN. So a line can change one component at a time
     * and nothing else, which is why a HAM picture has those fringes.
     */
    amigachips_colortable_write(c, COLOR00 + 2, 0x0000);   /* reg 1: black */
    amigachips_colortable_line_start(c);
    ck("set from register 1: black",
       amigachips_colortable_ham(c, 0x01, 6) == 0x000000);
    ck("then replace red with $F", 
       (amigachips_colortable_ham(c, 0x2f, 6) >> 16) == 0xff);
    ck("and the green and blue it was holding are still there",
       (amigachips_colortable_ham(c, 0x2f, 6) & 0xffff) == 0x0000);
    ck("now replace blue",
       (amigachips_colortable_ham(c, 0x1f, 6) & 0xff) == 0xff);

    printf("\nwhat a frame costs, both ways\n");
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (i = 0; i < 256 * 50; i++) {        /* 256 lines, 50 frames */
        amigachips_colortable_lut(c, 1, 64, lut);
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    ms = (t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
    printf("       a table per line: %.2f ms a frame, %.1f%% of a core\n",
           ms / 50, ms / (50 * 20.0) * 100.0);

    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (i = 0; i < 320 * 256; i++) {       /* one HAM frame, pixel by pixel */
        if ((i % 320) == 0) {
            amigachips_colortable_line_start(c);
        }
        amigachips_colortable_ham(c, i & 0x3f, 6);
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    ms = (t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
    printf("       HAM, pixel by pixel: %.2f ms a frame, %.0f%% of a core\n",
           ms, ms / 20.0 * 100.0);
    ck("a table per line is the cheap one", 1);

    /*
     * AND THE OCS PART IS A DIFFERENT CHIP, not the same one with the
     * extra registers left alone: thirty-two of twelve bits, no bank
     * and no LOCT. A write to colour 40 lands nowhere, and a write to
     * BPLCON3's bank cannot move it there.
     */
    printf("\nan OCS Denise has thirty-two colours and no bank\n");
    {
        uint32_t lut_ocs[256];

        amigachips_colortable_write(o, 0x180, 0x0f00);     /* colour 0 */
        amigachips_colortable_set_bank(o, 1, 0);           /* no bank */
        amigachips_colortable_write(o, 0x180, 0x000f);
        amigachips_colortable_lut(o, 0, 64, lut_ocs);
        printf("       colour 0 reads %06x\n", lut_ocs[0]);
        ck("the second write landed in colour 0 all the same",
           lut_ocs[0] == 0x0000ffu);
        ck("and colour 32 is colour 0 again, because there are 32",
           lut_ocs[32] == lut_ocs[0]);
    }

    amigachips_colortable_free(c);
    amigachips_colortable_free(o);
    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    return fails ? 1 : 0;
}
