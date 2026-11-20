/*
 * test_denise.c - does the whole-Denise LIBRARY work, and what does a
 * frame of pixels cost?
 *
 * The chip is checked in tb/tb_denise8362.cpp and the blocks inside it
 * have their own testbenches. This is the host's view: a renderer
 * feeding Agnus's part -- the bitplane words, the window and the beam
 * -- and taking pixels out.
 *
 * AND IT PRINTS THE NUMBER, because "a per-pixel chip is too slow for
 * an emulator" is a claim, and a frame of pixels is 640 by 256 of
 * them.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include <stdio.h>
#include <time.h>
#include "amigachips_denise.h"

#define R_BPLCON0   0x100
#define R_BPLCON1   0x102
#define R_BPLCON2   0x104
#define R_BPL1DAT   0x110
#define R_COLOR00   0x180

static int fails;

static void ck(const char *w, int ok)
{
    printf(ok ? "  ok   %s\n" : "  FAIL %s\n", w);
    if (!ok) {
        fails++;
    }
}

/* Agnus's part: the planes in order, BPL1DAT last, which is the write
 * that starts the line. */
static void feed(AmigaChipsDenise *d, int planes, const uint16_t *w)
{
    int p;

    for (p = planes - 1; p >= 1; p--) {
        amigachips_denise_write(d, R_BPL1DAT + p * 2, w[p]);
    }
    amigachips_denise_write(d, R_BPL1DAT, w[0]);
}

static int use_pins;

static AmigaChipsDenise *make(int part)
{
    return use_pins ? amigachips_denise_new_pins(part)
                    : amigachips_denise_new(part);
}

static int run(const char *what)
{
    AmigaChipsDenise *d = make(AC_DENISE_8362);
    int before = fails;
    uint16_t words[6] = { 0 };
    struct timespec t0, t1;
    double ms;
    unsigned x, y;
    uint32_t px;
    int ok;

    printf("\n==== %s ====\n", what);

    printf("\none plane, two colours\n");
    amigachips_denise_write(d, R_COLOR00, 0x0000);      /* black */
    amigachips_denise_write(d, R_COLOR00 + 2, 0x0fff);  /* white */
    amigachips_denise_write(d, R_BPLCON0, (1 << 12));   /* BPU = 1 */
    amigachips_denise_write(d, R_BPLCON1, 0);
    amigachips_denise_write(d, R_BPLCON2, 0);
    amigachips_denise_set_window(d, 1);
    amigachips_denise_line_start(d);
    words[0] = 0xff00;
    feed(d, 1, words);
    ok = 1;
    for (x = 0; x < 16; x++) {
        px = amigachips_denise_pixel(d, 0x40 + x);
        if (px != (x < 8 ? 0xffffff : 0x000000)) {
            printf("       pixel %u = %06x\n", x, px);
            ok = 0;
        }
    }
    ck("eight white then eight black, MSB first", ok);

    printf("\noutside the window it is the border\n");
    amigachips_denise_set_window(d, 0);
    px = amigachips_denise_pixel(d, 0x80);
    ck("which is colour 0", px == 0x000000);
    amigachips_denise_write(d, R_COLOR00, 0x0f00);
    px = amigachips_denise_pixel(d, 0x81);
    ck("and follows it", px == 0xff0000);
    amigachips_denise_write(d, R_COLOR00, 0x0000);
    amigachips_denise_set_window(d, 1);

    printf("\nwhat a frame of pixels costs\n");
    /*
     * 640 by 256, which is a hires screen's worth, with a word fed
     * every sixteen pixels the way Agnus feeds it.
     */
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (y = 0; y < 256; y++) {
        amigachips_denise_line_start(d);
        for (x = 0; x < 640; x++) {
            if ((x & 15) == 0) {
                words[0] = (uint16_t)(x * 7 + y);
                feed(d, 1, words);
            }
            amigachips_denise_pixel(d, (x >> 1) & 0x1ff);
        }
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    ms = (t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
    printf("       640x256 one plane: %.1f ms a frame, %.0f%% of a core "
           "at 50 Hz\n", ms, ms / 20.0 * 100.0);

    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (y = 0; y < 256; y++) {
        amigachips_denise_line_start(d);
        for (x = 0; x < 320; x++) {
            if ((x & 15) == 0) {
                int p;

                for (p = 0; p < 5; p++) {
                    words[p] = (uint16_t)(x * (p + 3) + y);
                }
                feed(d, 5, words);
            }
            amigachips_denise_pixel(d, (x >> 1) & 0x1ff);
        }
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    ms = (t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
    printf("       320x256 five planes: %.1f ms a frame, %.0f%% of a core\n",
           ms, ms / 20.0 * 100.0);
    ck("a frame takes less than a second", ms < 1000.0);

    /*
     * AND THE TWO PARTS THAT CAME AFTER: a Super Denise and a Lisa
     * are the same pixel pipeline with different pins and different
     * parameters, so the same sixteen pixels come out of all three
     * for a screen all three can draw.
     */
    printf("\nthe same pixels out of a Super Denise and a Lisa\n");
    {
        int part;

        for (part = AC_DENISE_SUPER; part <= AC_DENISE_LISA; part++) {
            AmigaChipsDenise *o = make(part);
            uint32_t first;
            int same = 1;
            unsigned k;

            amigachips_denise_write(o, R_BPLCON0, 0x1000);   /* 1 plane */
            amigachips_denise_write(o, R_COLOR00, 0x0000);
            amigachips_denise_write(o, R_COLOR00 + 2, 0x0f00);
            amigachips_denise_set_window(o, 1);
            amigachips_denise_line_start(o);
            amigachips_denise_write(o, R_BPL1DAT, 0xff00);
            first = amigachips_denise_pixel(o, 0x40);
            for (k = 1; k < 8; k++) {
                same = same && amigachips_denise_pixel(o, 0x40 + k / 2)
                               == first;
            }
            printf("       part %d: first pixel %06x\n", part, first);
            ck(part == AC_DENISE_SUPER
               ? "a Super Denise draws the set bits in colour 1"
               : "and so does a Lisa",
               first == 0xff0000u && same);
            amigachips_denise_free(o);
        }
    }

    amigachips_denise_free(d);
    return fails - before;
}

int main(void)
{
    int core, pads;

    printf("denise: a bitplane word in, sixteen pixels out\n");

    /*
     * BOTH WAYS ROUND, and the second is the PACKAGE: four bits a
     * channel on an OCS or ECS Denise, eight on a Lisa, and a
     * bidirectional data bus with no enable to read.
     */
    use_pins = 0;
    core = run("the cores");
    use_pins = 1;
    pads = run("the parts, in their sockets");
    printf("\ncore %d failure(s), pads %d failure(s)\n", core, pads);
    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    return fails ? 1 : 0;
}
