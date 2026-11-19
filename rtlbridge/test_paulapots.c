/*
 * test_paulapots.c - does the pot-port LIBRARY work?
 *
 * The chip is checked in tb/tb_paula_pots.cpp. This is the host's view,
 * and the thing a host gets wrong: the mouse buttons here are PINS read
 * through POTGOR, pulled low when pressed, and a host that reports them
 * the other way up gives a machine whose right button is held down for
 * ever -- which on Workbench means the menu bar never goes away.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include <stdio.h>
#include "amigachips_paulapots.h"

#define POT0DAT 0x012
#define POTGOR  0x016
#define POTGO   0x034

/*
 * THE PINS ARE SAMPLED ONCE A SCANLINE, counters and POTGOR's DAT bits
 * alike -- so a host that changes a pin and reads POTGOR in the same
 * breath reads the previous line's level. That is a scanline of lag on
 * a mouse button, which nothing notices, and a host that never ticks at
 * all has buttons that never change, which everything does.
 */
static void press(AmigaChipsPaulaPots *p, unsigned level)
{
    amigachips_paulapots_set_pins(p, level);
    amigachips_paulapots_hsync(p, 1);
}

/* the pins, {RY, RX, LY, LX} */
#define PIN_LX  0x1             /* port 0 X: the middle button */
#define PIN_LY  0x2             /* port 0 Y: the right button */

/*
 * POTGOR bit positions. The pairs run from bit 8 upwards, port 0 then
 * port 1, X then Y, with the OUT bit ABOVE the DAT bit in each pair:
 * 8 DATLX, 9 OUTLX, 10 DATLY, 11 OUTLY, and so on. The DAT bits read
 * the PINS, which is what makes them mouse buttons.
 */
#define GOR_LX_DAT  (1 << 8)
#define GOR_LY_DAT  (1 << 10)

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
    AmigaChipsPaulaPots *p = amigachips_paulapots_new();
    uint16_t gor;

    printf("the pot ports: the mouse buttons nobody thinks about\n");

    printf("\nnothing pressed: the pull-ups win\n");
    press(p, 0xf);
    gor = amigachips_paulapots_read(p, POTGOR);
    ck("the right button reads released", (gor & GOR_LY_DAT) != 0);
    ck("and the middle one too", (gor & GOR_LX_DAT) != 0);

    printf("\nthe right button pulls port 0's Y pin low\n");
    press(p, 0xf & ~PIN_LY);
    gor = amigachips_paulapots_read(p, POTGOR);
    ck("POTGOR shows it pressed", (gor & GOR_LY_DAT) == 0);
    ck("and the middle button is unaffected", (gor & GOR_LX_DAT) != 0);

    printf("\nand the middle button is port 0's X pin\n");
    press(p, 0xf & ~PIN_LX);
    gor = amigachips_paulapots_read(p, POTGOR);
    ck("POTGOR shows that one", (gor & GOR_LX_DAT) == 0);
    ck("and the right button is released again", (gor & GOR_LY_DAT) != 0);
    press(p, 0xf);

    printf("\na conversion counts scanlines\n");
    /*
     * A counter runs while its pin reads LOW -- that is the capacitor
     * charging -- so this holds port 0's pins down and starts a
     * conversion. A host that never ticks leaves a program that waits
     * for the count to settle waiting on a dead chip.
     */
    press(p, 0xf & ~(PIN_LX | PIN_LY));
    amigachips_paulapots_write(p, POTGO, 0x0001);
    amigachips_paulapots_hsync(p, 40);
    ck("the counters moved", amigachips_paulapots_read(p, POT0DAT) != 0);
    press(p, 0xf);

    amigachips_paulapots_free(p);
    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    return fails ? 1 : 0;
}
