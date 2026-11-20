/*
 * test_budgie.c - does the Budgie LIBRARY work?
 *
 * The chip is checked in tb/tb_budgie.cpp. This is the host's view,
 * and it is a decoder's: an emulator cannot route its cycles through
 * one, so what it asks for is an ANSWER about an address and a
 * DECISION about the overlay.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include <stdio.h>
#include "amigachips_budgie.h"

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
        printf("  FAIL %s: got %u want %u\n", w, got, want);
        fails++;
    }
}

static int run(const char *what, AmigaChipsBudgie *b)
{
    int before = fails;

    printf("\n==== %s ====\n", what);

    printf("\nthe overlay is a decision, and it is Budgie's here\n");
    amigachips_budgie_set_ovl(b, 1);
    ck("with OVL set, address 0 is the ROM",
       (amigachips_budgie_decode(b, 0x000000, 1) & AC_BUDGIE_ROM) != 0);
    ck("and not the chip RAM",
       (amigachips_budgie_decode(b, 0x000000, 1) & AC_BUDGIE_CHIPRAM) == 0);
    amigachips_budgie_set_ovl(b, 0);
    ck("with OVL clear it is chip RAM",
       (amigachips_budgie_decode(b, 0x000000, 1) & AC_BUDGIE_CHIPRAM) != 0);

    printf("\nand the rest of an A1200's map\n");
    ck("$DFF000 is the custom chips",
       (amigachips_budgie_decode(b, 0x00dff000, 1) & AC_BUDGIE_RGA) != 0);
    ck("$BFE001 is CIA-A",
       (amigachips_budgie_decode(b, 0x00bfe001, 1) & AC_BUDGIE_CIAA) != 0);
    ck("$BFD000 is CIA-B",
       (amigachips_budgie_decode(b, 0x00bfd000, 1) & AC_BUDGIE_CIAB) != 0);
    ck("$F80000 is the Kickstart",
       (amigachips_budgie_decode(b, 0x00f80000, 1) & AC_BUDGIE_ROM) != 0);
    ck("$DA0000 is Gayle, which an A500 does not have",
       (amigachips_budgie_decode(b, 0x00da0000, 1) & AC_BUDGIE_GAYLE) != 0);
    ck("$DE1000 is Gayle's ID register",
       (amigachips_budgie_decode(b, 0x00de1000, 1) & AC_BUDGIE_GAYLE_ID) != 0);
    ck("$08000000 is the trapdoor's fast RAM",
       (amigachips_budgie_decode(b, 0x08000000, 1) & AC_BUDGIE_FASTRAM) != 0);
    ck("and $00200000 is nobody's: an A1200 has 2 MB of chip RAM",
       amigachips_budgie_decode(b, 0x00300000, 1) == 0);


    printf("\nthe bus bridge makes the strobes a 68020 does not have\n");
    {
        AmigaChipsBudgieXBus x;

        /* a word to a custom register: both strobes, both lanes */
        amigachips_budgie_xbus(b, 0, 0, 0, 3, 0, 0, 1, 0x12345678u,
                               0x0000, &x);
        ck("a word write strikes /UDS and /LDS", !x.uds_n && !x.lds_n);
        ck("and the chipset side is driven", x.x_doe);

        /* a byte at an even address: the UPPER half of the port, which
         * is where a 16-bit port's A0 = 0 lives */
        amigachips_budgie_xbus(b, 0, 0, 0, 1, 0, 0, 1, 0x000000aau,
                               0x0000, &x);
        ck("an even byte is /UDS alone", !x.uds_n && x.lds_n);

        amigachips_budgie_xbus(b, 0, 0, 0, 1, 1, 0, 1, 0x000000aau,
                               0x0000, &x);
        ck("and an odd byte is /LDS alone", x.uds_n && !x.lds_n);

        /* a read: the chipset drives and the CPU side is driven */
        amigachips_budgie_xbus(b, 0, 0, 1, 3, 0, 0, 1, 0, 0xbeefu, &x);
        ck("a read drives the CPU's bus", x.cpu_doe);
        ck("and not the chipset's", !x.x_doe);

        /* NOT A CUSTOM CYCLE AT ALL: /RGA high, so nothing is struck.
         * A bridge that answered every cycle would fight the fast RAM
         * on an A1200, which is the fault this check exists for. */
        amigachips_budgie_xbus(b, 0, 0, 0, 3, 0, 1, 1, 0x12345678u,
                               0x0000, &x);
        ck("a cycle that is not the chipset's strikes nothing",
           x.uds_n && x.lds_n && !x.x_doe);
    }

    printf("\nand the clock tree is this chip's, not Gary's\n");
    {
        AmigaChipsBudgieClocks c;
        int i, c7m_edges = 0, cck_edges = 0, prev7 = -1, prevc = -1;

        /*
         * THREE DIVIDER STAGES, because OSC is on this package: 28 MHz
         * in, 14 (CPUCLK), 7 (C7M) and 3.5 (CCK) out. C7M is one
         * period every four of OSC and CCK one every eight, so 64 OSC
         * periods carry exactly 16 rising edges of C7M and 8 of CCK.
         * Any other answer is a divider at the wrong rate, which is a
         * machine whose every timing is wrong by a factor of two.
         */
        amigachips_budgie_clock_reset(b);
        for (i = 0; i < 64; i++) {
            amigachips_budgie_clock(b, 0, &c);
            if (prev7 == 0 && c.c7m) {
                c7m_edges++;
            }
            if (prevc == 0 && c.cck) {
                cck_edges++;
            }
            prev7 = c.c7m;
            prevc = c.cck;
        }
        ckx("C7M is OSC divided by four", c7m_edges, 16);
        ckx("and CCK by eight", cck_edges, 8);
        amigachips_budgie_clock(b, 0, &c);
        ck("the crystal is selected with no genlock", !c.osc_sel);
        amigachips_budgie_clock(b, 1, &c);
        ck("and XCLK when one asks for it", c.osc_sel);
    }

    amigachips_budgie_free(b);
    return fails - before;
}

int main(void)
{
    int core, pads;

    printf("budgie: an A1200's idea of what an address is\n");

    /*
     * BOTH WAYS ROUND, and the part is one chip where the cores are
     * three: on the package /RGA is an output, so the bus bridge is
     * fed by the chip's own decode and the host supplies an address
     * rather than a verdict.
     */
    core = run("the cores", amigachips_budgie_new());
    pads = run("the part, in its socket", amigachips_budgie_new_pins());
    printf("\ncore %d failure(s), pads %d failure(s)\n", core, pads);
    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    return fails ? 1 : 0;
}
