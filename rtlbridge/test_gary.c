/*
 * test_gary.c - does the Gary LIBRARY work?
 *
 * The chip is checked in tb/tb_gary5719.cpp. This is the host's view,
 * and the host's use of a DECODER is unlike any other chip here: an
 * emulator resolves addresses through its own memory map, so what it
 * wants from Gary is not a route but an ANSWER -- does my map agree
 * with the chip's? -- and one decision, which is whether the ROM is
 * over address 0.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include <stdio.h>
#include "amigachips_gary.h"

static int fails;

static void ck(const char *w, int ok)
{
    printf(ok ? "  ok   %s\n" : "  FAIL %s\n", w);
    if (!ok) {
        fails++;
    }
}

static int run(const char *what, AmigaChipsGary *g)
{
    int before = fails;

    printf("\n==== %s ====\n", what);

    printf("\nthe overlay is a decision, and it is Gary's\n");
    amigachips_gary_set_ovl(g, 1);
    ck("with OVL set, address 0 is the ROM",
       (amigachips_gary_decode(g, 0x000000, 1) & AC_GARY_ROM) != 0);
    ck("and not the RAM",
       (amigachips_gary_decode(g, 0x000000, 1) & AC_GARY_RAM) == 0);
    amigachips_gary_set_ovl(g, 0);
    ck("with OVL clear it is chip RAM",
       (amigachips_gary_decode(g, 0x000000, 1) & AC_GARY_RAM) != 0);
    ck("and the ROM is not there",
       (amigachips_gary_decode(g, 0x000000, 1) & AC_GARY_ROM) == 0);

    printf("\nand the rest of the map is the published one\n");
    ck("$DFF000 is the custom chips",
       (amigachips_gary_decode(g, 0x00dff000, 1) & AC_GARY_RGA) != 0);
    ck("$BFE001 is a 6800 cycle, which is the CIAs",
       (amigachips_gary_decode(g, 0x00bfe001, 1) & AC_GARY_CIA) != 0);
    ck("$F80000 is the Kickstart",
       (amigachips_gary_decode(g, 0x00f80000, 1) & AC_GARY_ROM) != 0);
    ck("and the Kickstart cannot be written",
       (amigachips_gary_decode(g, 0x00f80000, 0) & AC_GARY_ROM) == 0);
    ck("$DC0000 read is the clock",
       (amigachips_gary_decode(g, 0x00dc0000, 1) & AC_GARY_RTCR) != 0);
    ck("...and written is the other strobe",
       (amigachips_gary_decode(g, 0x00dc0000, 0) & AC_GARY_RTCW) != 0);

    printf("\nexpansion RAM is a board input, not an address\n");
    ck("without it, $C00000 is nobody's",
       (amigachips_gary_decode(g, 0x00c00000, 1) & AC_GARY_RAM) == 0);
    amigachips_gary_set_exp(g, 1);
    ck("with it fitted, that is RAM",
       (amigachips_gary_decode(g, 0x00c00000, 1) & AC_GARY_RAM) != 0);
    amigachips_gary_set_exp(g, 0);

    printf("\nand a card can take the decode away\n");
    amigachips_gary_set_ovr(g, 1);
    ck("/OVR silences the chip RAM select",
       (amigachips_gary_decode(g, 0x000004, 1) & AC_GARY_RAM) == 0);
    amigachips_gary_set_ovr(g, 0);

    amigachips_gary_free(g);
    return fails - before;
}

int main(void)
{
    int core, pads;

    printf("gary: the chip that says what an address IS\n");

    /* BOTH WAYS ROUND: the core, and the part in the socket, where
     * /DTACK is an open-drain pin rather than a "pull" output. */
    core = run("the core", amigachips_gary_new());
    pads = run("the part, through its pins", amigachips_gary_new_pins());
    printf("\ncore %d failure(s), pads %d failure(s)\n", core, pads);
    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    return fails ? 1 : 0;
}
