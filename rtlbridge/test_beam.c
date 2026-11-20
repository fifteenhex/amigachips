/*
 * test_beam.c - does the beam counter LIBRARY work, and what does a
 * frame of counting cost?
 *
 * The chip is checked in tb/tb_agnus_beam.cpp. This is the host's
 * view, and the host's problem is the one the header names: the
 * counters COUNT, so a host whose own time base is elsewhere has to
 * clock the chip forward and then read it.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include <stdio.h>
#include <time.h>
#include "amigachips_beam.h"

#define R_VPOSR     0x004
#define R_VHPOSR    0x006
#define R_BEAMCON0  0x1dc

#define CCKS        227
#define LINES       312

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
    AmigaChipsBeam *b = amigachips_beam_new(0);
    AmigaChipsBeam *e = amigachips_beam_new(1);
    struct timespec t0, t1;
    double ms;
    unsigned i, v, h;

    printf("agnus's beam counters: PAL, 227 colour clocks and 312 lines\n");

    printf("\nthe counters count\n");
    amigachips_beam_run(b, 10);
    ckx("ten colour clocks is colour clock ten",
        amigachips_beam_hpos(b), 10);
    ckx("and still line zero", amigachips_beam_vpos(b), 0);
    amigachips_beam_run(b, CCKS - 10);
    ckx("a line's worth wraps to line one", amigachips_beam_vpos(b), 1);
    ckx("...at colour clock zero", amigachips_beam_hpos(b), 0);

    printf("\nand VHPOSR says where they are\n");
    amigachips_beam_run(b, 100 * CCKS + 64);
    v = amigachips_beam_vpos(b);
    h = amigachips_beam_hpos(b);
    printf("       the beam is at line %u, colour clock %u\n", v, h);
    ckx("VHPOSR's low byte is the colour clock",
        amigachips_beam_read(b, R_VHPOSR) & 0xff, h);
    ckx("...and its high byte the line",
        (amigachips_beam_read(b, R_VHPOSR) >> 8) & 0xff, v & 0xff);
    ck("VPOSR's bit 15 is the long frame",
       (amigachips_beam_read(b, R_VPOSR) & 0x8000) ==
       (amigachips_beam_lof(b) ? 0x8000 : 0));
    ck("and bits 14..8 are zero, because the identification is not "
       "this block's",
       (amigachips_beam_read(b, R_VPOSR) & 0x7f00) == 0);

    printf("\na frame is 312 lines, and the blanking is at the top\n");
    amigachips_beam_reset(b);
    {
        unsigned lines = 0, blanked = 0, last_v = 0, ends = 0;

        for (i = 0; i < LINES * CCKS; i++) {
            amigachips_beam_run(b, 1);
            if (amigachips_beam_vpos(b) != last_v) {
                last_v = amigachips_beam_vpos(b);
                lines++;
                if (amigachips_beam_vblank(b)) {
                    blanked++;
                }
            }
            if (amigachips_beam_vblend(b)) {
                ends++;
            }
        }
        printf("       %u lines, %u of them blanked, vblend on %u "
               "colour clocks\n", lines, blanked, ends);
        /* 311 increments and the wrap back to line 0 */
        ckx("312 line changes in a frame", lines, LINES);
        ck("a couple of dozen lines are blanked",
           blanked > 10 && blanked < 40);
        ck("and the last line of the blanking is marked", ends > 0);
    }

    printf("\nBEAMCON0 is an ECS register and an OCS part has not got it\n");
    /* HARDDIS, bit 14: the hard fetch limits off. */
    amigachips_beam_write(e, R_BEAMCON0, 0x4000);
    ck("an ECS Agnus takes HARDDIS", amigachips_beam_harddis(e));
    amigachips_beam_write(b, R_BEAMCON0, 0x4000);
    ck("an OCS one ignores it, because the register is not there",
       !amigachips_beam_harddis(b));
    amigachips_beam_write(e, R_BEAMCON0, 0x0000);
    ck("and it goes away again", !amigachips_beam_harddis(e));
    /*
     * ...AND SO DOES EITHER PROGRAMMABLE ENABLE. A programmable mode
     * is exactly the case where a display wider than the hardware
     * fetch window is wanted, so VARBEAMEN (bit 7) removes the limits
     * as surely as HARDDIS does.
     */
    amigachips_beam_write(e, R_BEAMCON0, 0x0080);
    ck("VARBEAMEN removes them too", amigachips_beam_harddis(e));
    amigachips_beam_write(e, R_BEAMCON0, 0x0000);

    printf("\nwhat a frame of counting costs\n");
    amigachips_beam_reset(b);
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (i = 0; i < LINES; i++) {
        amigachips_beam_run(b, CCKS);
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    ms = (t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
    printf("       %d colour clocks: %.2f ms a frame, %.1f%% of a core\n",
           LINES * CCKS, ms, ms / 20.0 * 100.0);
    ck("a frame costs less than a frame is worth", ms < 20.0);
    /*
     * AND A HOST ONLY PAYS FOR TIME THAT HAS PASSED. The cost above
     * is the whole frame whether software looks at the beam or not;
     * a host that catches the counters up before a read pays the same
     * for a thousand reads as for one, because the clocks are the
     * beam's and not the reader's.
     */

    amigachips_beam_free(b);
    amigachips_beam_free(e);
    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    return fails ? 1 : 0;
}
