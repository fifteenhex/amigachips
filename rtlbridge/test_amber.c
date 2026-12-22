/*
 * test_amber.c - does the Amber LIBRARY work, and what does it cost?
 *
 * The chip is checked in tb/tb_amber.cpp. This is the host's view: a
 * renderer with a line of pixels, handing it over and getting the two
 * copies a VGA monitor sees.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include <stdio.h>
#include <time.h>
#include "amigachips_amber.h"

static int fails;

static void ck(const char *w, int ok)
{
    printf(ok ? "  ok   %s\n" : "  FAIL %s\n", w);
    if (!ok) {
        fails++;
    }
}

static int run(const char *what, AmigaChipsAmber *a)
{
    int before = fails;
    uint16_t in[640], out[4096];
    struct timespec t0, t1;
    unsigned got, i, y;
    double ms;
    int ok;

    printf("\n==== %s ====\n", what);

    for (i = 0; i < 320; i++) {
        in[i] = (uint16_t)(i & 0xfff);
    }

    printf("\na line in, the one before it out twice\n");
    /*
     * THE PICTURE IS A LINE BEHIND, because the two stores are one
     * written while the other is read twice. So the first line in
     * produces whatever the stores held, and the second produces the
     * first -- twice.
     */
    amigachips_amber_line(a, in, 320, out, 4096);
    got = amigachips_amber_line(a, in, 320, out, 4096);
    printf("       %u pixels out of 320 in\n", got);
    ck("two lines' worth, exactly", got == 640);
    /*
     * BOTH COPIES ARE THE LINE, PIXEL 0 FIRST. This used to check only
     * that the copies were a line apart, and excused the stream for
     * "starting a pixel into the line" as the counters' business. It
     * was the library's: it sampled each output pixel AFTER the clock
     * edge that ended it, when the read address had already moved on,
     * so pixel 0 of every copy was lost and the A3000 in qemu-amiga
     * showed its whole picture a pixel left. Two copies a line apart
     * that both start at pixel 1 pass the old check and fail this.
     */
    ok = 1;
    for (i = 0; i < 640 && i < got; i++) {
        if (out[i] != in[i % 320]) {
            printf("       output %u: %03x where the line has %03x\n", i,
                   out[i], in[i % 320]);
            ok = 0;
            break;
        }
    }
    ck("both copies are the line, pixel 0 first", ok);

    printf("\nbypass puts the video straight through\n");
    amigachips_amber_set_bypass(a, 1);
    got = amigachips_amber_line(a, in, 320, out, 4096);
    ck("one line's worth, not two", got <= 400);
    amigachips_amber_set_bypass(a, 0);

    printf("\nwhat a frame costs\n");
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (y = 0; y < 256; y++) {
        amigachips_amber_line(a, in, 320, out, 4096);
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    ms = (t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
    printf("       320x256 doubled: %.1f ms a frame, %.0f%% of a core\n",
           ms, ms / 20.0 * 100.0);
    ck("a frame takes less than a second", ms < 1000.0);

    amigachips_amber_free(a);
    return fails - before;
}

int main(void)
{
    int core, pads;

    printf("amber: every line twice, which is what a VGA monitor wants\n");

    /* BOTH WAYS ROUND. Nothing on this chip is bidirectional, so the
     * two columns agreeing is the expected answer and a difference
     * would mean the pad layer had changed a drive that matters. */
    core = run("the core", amigachips_amber_new());
    pads = run("the part, through its pins", amigachips_amber_new_pins());
    printf("\ncore %d failure(s), pads %d failure(s)\n", core, pads);
    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    return fails ? 1 : 0;
}
