/*
 * test_paula.c - the WHOLE of Paula, driven through her pins.
 *
 * The five bridges beside this one take her blocks and give a host a
 * transaction each. This one takes the chip, and the test is the
 * same question the Agnus one asks: does it work when it is driven
 * like a chip, and what does that cost?
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include <stdio.h>
#include <time.h>
#include "amigachips_paula.h"

#define R_INTENA    0x09a
#define R_INTREQ    0x09c
#define R_INTENAR   0x01c
#define R_INTREQR   0x01e
#define R_DMACON    0x096
#define R_AUD0LEN   0x0a4
#define R_AUD0PER   0x0a6
#define R_AUD0VOL   0x0a8
#define R_AUD0DAT   0x0aa
#define R_SERPER    0x032
#define R_SERDAT    0x030

#define SET         0x8000
#define CCKS        227
#define LINES       312

static int fails;
static unsigned fetches;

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

static uint16_t aud_fetch(void *o, int chan, int reload)
{
    fetches++;
    return 0x7f80;              /* two samples: +127 and -128 */
}

static uint16_t dsk_read(void *o)
{
    return 0;
}

static void dsk_write(void *o, uint16_t v)
{
}

static int run(const char *what, AmigaChipsPaula *p)
{
    struct timespec t0, t1;
    double ms;
    int oe;
    int before = fails;

    printf("\n==== %s ====\n", what);

    printf("\nan interrupt comes out of the IPL pins\n");
    ckx("nothing is pending to begin with", amigachips_paula_ipl(p), 0);
    /* INTREQ bit 1 is DSKBLK, which is interrupt level ONE */
    amigachips_paula_write(p, R_INTENA, SET | 0x4000 | 0x0002);
    amigachips_paula_write(p, R_INTREQ, SET | 0x0002);
    amigachips_paula_run(p, 2);
    printf("       IPL reads %d\n", amigachips_paula_ipl(p));
    ckx("a disk interrupt is level 1", amigachips_paula_ipl(p), 1);
    {
        uint16_t v = amigachips_paula_read(p, R_INTREQR, &oe);

        ck("INTREQR answers", oe);
        ck("...and says which", v & 0x0002);
    }
    amigachips_paula_write(p, R_INTREQ, 0x0002);     /* clear it */
    amigachips_paula_run(p, 2);
    ckx("and it goes away when it is cleared",
        amigachips_paula_ipl(p), 0);

    printf("\nthe three interrupt PINS are levels from the machine\n");
    amigachips_paula_write(p, R_INTENA, SET | 0x4000 | 0x0008); /* PORTS */
    amigachips_paula_set_lines(p, 1, 0, 0, 0, 0);    /* /INT2 from a CIA */
    amigachips_paula_run(p, 2);
    ckx("a CIA's interrupt is level 2", amigachips_paula_ipl(p), 2);
    amigachips_paula_set_lines(p, 0, 0, 0, 0, 0);
    amigachips_paula_write(p, R_INTREQ, 0x0008);
    amigachips_paula_run(p, 2);

    printf("\nand a channel plays, with the host standing in for Agnus\n");
    amigachips_paula_write(p, R_AUD0LEN, 2);
    amigachips_paula_write(p, R_AUD0PER, 200);
    amigachips_paula_write(p, R_AUD0VOL, 64);
    amigachips_paula_set_lines(p, 0, 0, 0, 0, 0x1);  /* AUD0 DMA on */
    amigachips_paula_write(p, R_DMACON, SET | 0x0201);
    fetches = 0;
    amigachips_paula_run(p, 4000);
    printf("       %u words fetched, output now %d\n",
           fetches, amigachips_paula_left(p));
    ck("the channel asked for words", fetches > 0);
    ck("and something came out of the pin",
       amigachips_paula_left(p) != 0);

    printf("\nwhat a frame of the whole chip costs\n");
    clock_gettime(CLOCK_MONOTONIC, &t0);
    amigachips_paula_run(p, LINES * CCKS);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    ms = (t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
    printf("       %d colour clocks: %.2f ms a frame, %.0f%% of a core\n",
           LINES * CCKS, ms, ms / 20.0 * 100.0);
    /*
     * AND THIS ONE IS CLOCKED WHATEVER IS HAPPENING, which is the
     * difference between a chip and a block: the five block bridges
     * are clocked when there is something to do -- a transfer, a
     * character, a sound -- and an idle machine pays them nothing.
     * A chip does not know that it is idle.
     */
    ck("a frame costs less than a frame is worth", ms < 20.0);

    amigachips_paula_free(p);
    return fails - before;
}

int main(void)
{
    AmigaChipsPaulaOps ops = { aud_fetch, dsk_read, dsk_write, NULL };
    int core, pads;

    printf("the whole of Paula, through her pins\n");

    /*
     * BOTH WAYS ROUND. The second one really is through her pins:
     * D(0:15) is a bidirectional bus there, so a register read has to
     * be taken off the wire rather than from an enable.
     */
    core = run("the core", amigachips_paula_new(&ops));
    pads = run("the part, in her socket", amigachips_paula_new_pins(&ops));
    printf("\ncore %d failure(s), pads %d failure(s)\n", core, pads);
    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    return fails ? 1 : 0;
}
