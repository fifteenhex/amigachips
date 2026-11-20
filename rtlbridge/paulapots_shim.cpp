/*
 * paulapots_shim.cpp - amigachips_paulapots.h on the verilated pots.
 *
 * The chip is rtl/paula8364/paula_pots.sv. The only wrapper decision is
 * the same one as the interrupt controller's: this block has no
 * timebase of its own beyond the scanline tick, so a host event is one
 * clock, and `hsync` is as many as the host says scanlines have passed.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include "amigachips_paulapots.h"
#include "amigachips_models.h"

#include "Vpaula_pots.h"
#include "verilated.h"

#include <cstdlib>

struct AmigaChipsPaulaPots {
    Vpaula_pots *top;
};

static void step(Vpaula_pots *t)
{
    t->clk = 0;
    t->eval();
    t->clk = 1;
    t->eval();
}

extern "C" {

AmigaChipsPaulaPots *amigachips_paulapots_new(void)
{
    AmigaChipsPaulaPots *p =
        (AmigaChipsPaulaPots *)calloc(1, sizeof(*p));

    if (!p) {
        return NULL;
    }
    p->top = AC_NEW(Vpaula_pots);
    p->top->clk = 0;
    p->top->rst = 1;
    p->top->we = 0;
    p->top->addr = 0;
    p->top->din = 0;
    p->top->hsync_tick = 0;
    p->top->pot_in = 0xf;       /* nothing pressed: the pull-ups win */
    p->top->eval();
    amigachips_paulapots_reset(p);
    return p;
}

void amigachips_paulapots_free(AmigaChipsPaulaPots *p)
{
    if (!p) {
        return;
    }
    delete p->top;
    free(p);
}

void amigachips_paulapots_reset(AmigaChipsPaulaPots *p)
{
    Vpaula_pots *t = p->top;
    int i;

    t->rst = 1;
    for (i = 0; i < 2; i++) {
        step(t);
    }
    t->rst = 0;
    t->eval();
}

uint16_t amigachips_paulapots_read(AmigaChipsPaulaPots *p, unsigned addr)
{
    Vpaula_pots *t = p->top;

    t->we = 0;
    t->addr = (addr >> 1) & 0xff;
    t->eval();
    return t->dout_oe ? t->dout : 0;
}

void amigachips_paulapots_write(AmigaChipsPaulaPots *p, unsigned addr,
                                uint16_t val)
{
    Vpaula_pots *t = p->top;

    t->we = 1;
    t->addr = (addr >> 1) & 0xff;
    t->din = val;
    t->eval();
    step(t);
    t->we = 0;
    t->eval();
}

void amigachips_paulapots_set_pins(AmigaChipsPaulaPots *p, unsigned level)
{
    p->top->pot_in = level & 0xf;
    p->top->eval();
    step(p->top);
}

void amigachips_paulapots_hsync(AmigaChipsPaulaPots *p, unsigned lines)
{
    Vpaula_pots *t = p->top;

    while (lines--) {
        t->hsync_tick = 1;
        t->eval();
        step(t);
        t->hsync_tick = 0;
        t->eval();
    }
}

}
