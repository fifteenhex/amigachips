/*
 * test_mobo.c - does the Fat Gary + Ramsey LIBRARY work?
 *
 * The chips are checked in tb/tb_fatgary.cpp and tb/tb_ramsey.cpp.
 * This is the host's view, and the question a host asks that neither
 * testbench can: WHICH CHIP ANSWERS THIS ADDRESS? They share the
 * $00DE0000 page, so every byte of it has to belong to exactly one of
 * them or neither -- and the first time this was asked, both answered
 * $DE0002.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include <stdio.h>
#include "amigachips_mobo.h"

#define GARY_TOENB      0x00DE0001
#define GARY_REKICK     0x00DE0002
#define RAMSEY_CTRL     0x00DE0003
#define RAMSEY_VERSION  0x00DE0043

static int fails;

static void ck(const char *w, int ok)
{
    printf(ok ? "  ok   %s\n" : "  FAIL %s\n", w);
    if (!ok) {
        fails++;
    }
}

static unsigned who(AmigaChipsMobo *m, uint32_t addr)
{
    return amigachips_mobo_read(m, addr, NULL);
}

static int run(const char *what, AmigaChipsMobo *m)
{
    uint8_t v;
    int before = fails;

    printf("\n==== %s ====\n", what);

    printf("\nexactly one chip answers each address\n");
    ck("$DE0001 is Fat Gary's TOENB", who(m, GARY_TOENB) == AC_MOBO_GARY);
    ck("$DE0002 is Fat Gary's rekick flag",
       who(m, GARY_REKICK) == AC_MOBO_GARY);
    ck("$DE0003 is Ramsey's control register",
       who(m, RAMSEY_CTRL) == AC_MOBO_RAMSEY);
    ck("$DE0043 is Ramsey's version",
       who(m, RAMSEY_VERSION) == AC_MOBO_RAMSEY);
    ck("and nobody answers $DE0000", who(m, 0x00DE0000) == 0);
    ck("nor $DE0042, the byte below the version",
       who(m, 0x00DE0042) == 0);
    ck("nor $DE1000, which is nothing of theirs",
       who(m, 0x00DE1000) == 0);

    printf("\nthe registers themselves\n");
    amigachips_mobo_read(m, RAMSEY_VERSION, &v);
    ck("Ramsey identifies as a -07 ($0F)", v == 0x0f);
    amigachips_mobo_read(m, GARY_TOENB, &v);
    ck("the bus timeout comes up enabled", (v & 0x80) != 0);
    amigachips_mobo_write(m, GARY_TOENB, 0x00);
    amigachips_mobo_read(m, GARY_TOENB, &v);
    ck("and software can turn it off", (v & 0x80) == 0);
    amigachips_mobo_write(m, RAMSEY_CTRL, 0x47);
    amigachips_mobo_read(m, RAMSEY_CTRL, &v);
    ck("Ramsey's control register reads back", v == 0x47);
    amigachips_mobo_read(m, GARY_TOENB, &v);
    ck("and writing it did not disturb Gary's", (v & 0x80) == 0);

    printf("\nthe memory map is the chip's\n");
    ck("$000000 with the overlay off is chip RAM",
       amigachips_mobo_decode(m, 0x00000000) == AC_MOBO_CHIPRAM);
    amigachips_mobo_set_ovl(m, 1);
    ck("and the ROM with it on",
       amigachips_mobo_decode(m, 0x00000000) == AC_MOBO_ROM);
    amigachips_mobo_set_ovl(m, 0);
    ck("$DFF000 is the custom chips",
       amigachips_mobo_decode(m, 0x00DFF000) == AC_MOBO_RGA);
    ck("$BFE001 is CIA-A",
       (amigachips_mobo_decode(m, 0x00BFE001) & AC_MOBO_CIAA) != 0);
    ck("$F80000 is the Kickstart",
       amigachips_mobo_decode(m, 0x00F80000) == AC_MOBO_ROM);
    ck("$E80000 is autoconfig space",
       amigachips_mobo_decode(m, 0x00E80000) == AC_MOBO_AUTOCONF);
    ck("$DE0000 is this page",
       amigachips_mobo_decode(m, 0x00DE0001) == AC_MOBO_GARYREG);

    amigachips_mobo_free(m);
    return fails - before;
}

int main(void)
{
    int core, pads;

    printf("fat gary and ramsey: two chips in one register page\n");

    /*
     * BOTH WAYS ROUND, and this pair is the hardest case for a pad
     * layer: with the data on a pin there is no enable to read, so
     * "which chip answered" has to be probed off the wire -- which is
     * all a board can do either.
     */
    core = run("the cores", amigachips_mobo_new());
    pads = run("the parts, in their sockets", amigachips_mobo_new_pins());
    printf("\ncore %d failure(s), pads %d failure(s)\n", core, pads);
    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    return fails ? 1 : 0;
}
