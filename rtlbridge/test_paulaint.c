/*
 * test_paulaint.c - does the interrupt-controller LIBRARY work?
 *
 * The chip is checked in tb/tb_paula_int.cpp. This is the host's view,
 * and the things a host gets wrong -- every one of which is a machine
 * that hangs, because an interrupt that never arrives looks exactly
 * like a chip that is not there:
 *
 *   * a LEVEL source held while software clears the request bit has to
 *     set it again, and a PULSED one must not;
 *   * the registers are SET/CLEAR, with bit 15 saying which;
 *   * /IPL is three active-low pins, and the level is their complement.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include <stdio.h>
#include "amigachips_paulaint.h"

#define INTENAR 0x01c
#define INTREQR 0x01e
#define INTENA  0x09a
#define INTREQ  0x09c

#define SET     0x8000
#define INTEN   0x4000
#define EXTER   0x2000
#define VERTB   0x0020
#define PORTS   0x0008
#define TBE     0x0001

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
        printf("  FAIL %s: got %04x want %04x\n", w, got, want);
        fails++;
    }
}

int main(void)
{
    AmigaChipsPaulaInt *p = amigachips_paulaint_new();

    printf("the interrupt controller: what a host has to get right\n");

    printf("\nthe registers are set/clear, bit 15 saying which\n");
    amigachips_paulaint_write(p, INTENA, SET | INTEN | VERTB | PORTS);
    ckx("enables read back", amigachips_paulaint_read(p, INTENAR),
        INTEN | VERTB | PORTS);
    amigachips_paulaint_write(p, INTENA, PORTS);     /* no bit 15: clear */
    ckx("and a write without bit 15 clears",
        amigachips_paulaint_read(p, INTENAR), INTEN | VERTB);
    amigachips_paulaint_write(p, INTENA, SET | PORTS);

    printf("\na pulsed source sets its bit, and stays set until cleared\n");
    ckx("nothing pending yet", amigachips_paulaint_read(p, INTREQR), 0);
    amigachips_paulaint_pulse(p, AC_PAULAINT_VBL);
    ckx("the vertical blank is pending",
        amigachips_paulaint_read(p, INTREQR) & VERTB, VERTB);
    ckx("and the 68000 sees level 3", amigachips_paulaint_ipl(p), 3);
    amigachips_paulaint_write(p, INTREQ, VERTB);     /* clear it */
    ckx("cleared", amigachips_paulaint_read(p, INTREQR) & VERTB, 0);
    ck("and the line drops", amigachips_paulaint_ipl(p) == 0);

    printf("\na LEVEL source sets it again, which is the whole point\n");
    /* CIA-A holds /IRQ low until software reads its ICR: clearing the
     * request bit while the line is still asserted has to set it
     * straight back, or the machine takes one interrupt and stops. */
    amigachips_paulaint_set_levels(p, 1, 0, 0);
    ckx("PORTS is pending", amigachips_paulaint_read(p, INTREQR) & PORTS,
        PORTS);
    ckx("level 2", amigachips_paulaint_ipl(p), 2);
    amigachips_paulaint_write(p, INTREQ, PORTS);
    ckx("clearing it with the line still held sets it again",
        amigachips_paulaint_read(p, INTREQR) & PORTS, PORTS);
    amigachips_paulaint_set_levels(p, 0, 0, 0);
    amigachips_paulaint_write(p, INTREQ, PORTS);
    ckx("and once the line lets go it stays clear",
        amigachips_paulaint_read(p, INTREQR) & PORTS, 0);

    printf("\nthe master enable gates the pins, not the register\n");
    amigachips_paulaint_pulse(p, AC_PAULAINT_VBL);
    ck("pending and signalled", amigachips_paulaint_ipl(p) == 3);
    amigachips_paulaint_write(p, INTENA, INTEN);     /* master off */
    ck("master off: no interrupt", amigachips_paulaint_ipl(p) == 0);
    ckx("but the request is still there",
        amigachips_paulaint_read(p, INTREQR) & VERTB, VERTB);
    amigachips_paulaint_write(p, INTENA, SET | INTEN);
    ck("and it comes back on", amigachips_paulaint_ipl(p) == 3);

    printf("\nthe highest pending level wins\n");
    amigachips_paulaint_write(p, INTENA, SET | EXTER);
    amigachips_paulaint_set_levels(p, 0, 0, 1);      /* CIA-B: EXTER, 6 */
    ckx("six beats three", amigachips_paulaint_ipl(p), 6);
    amigachips_paulaint_set_levels(p, 0, 0, 0);
    amigachips_paulaint_write(p, INTREQ, EXTER);
    ckx("and three is left", amigachips_paulaint_ipl(p), 3);

    amigachips_paulaint_free(p);
    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    return fails ? 1 : 0;
}
