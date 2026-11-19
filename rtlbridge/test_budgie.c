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

int main(void)
{
    AmigaChipsBudgie *b = amigachips_budgie_new();

    printf("budgie: an A1200's idea of what an address is\n");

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

    amigachips_budgie_free(b);
    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    return fails ? 1 : 0;
}
