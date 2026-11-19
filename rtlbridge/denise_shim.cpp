/*
 * denise_shim.cpp - amigachips_denise.h over the whole of Denise.
 *
 * The chip is rtl/denise8362/denise8362.sv -- bitplanes, sprites,
 * priority, collisions, the colour table and the border -- and the
 * wrapper is thin on purpose: a pixel pipeline cannot be asked
 * anything except "the next pixel", so there is nothing to be clever
 * about. What this file is for is MEASURING that, which
 * test_denise.c does: a frame of pixels through the real thing, timed.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include "amigachips_denise.h"

#include "Vdenise8362.h"
#include "verilated.h"

#include <cstdlib>

struct AmigaChipsDenise {
    Vdenise8362 *top;
};

static void step(AmigaChipsDenise *d)
{
    Vdenise8362 *t = d->top;

    t->eval();
    t->clk = 0;
    t->eval();
    t->clk = 1;
    t->eval();
}

extern "C" {

AmigaChipsDenise *amigachips_denise_new(void)
{
    AmigaChipsDenise *d = (AmigaChipsDenise *)calloc(1, sizeof(*d));

    if (!d) {
        return NULL;
    }
    d->top = new Vdenise8362;
    d->top->clk = 0;
    d->top->rst = 1;
    d->top->addr = 0;
    d->top->we = 0;
    d->top->din = 0;
    d->top->din_hi = 0;
    d->top->wide = 0;
    d->top->pix_en = 0;
    d->top->hpos = 0;
    d->top->line_start = 0;
    d->top->window = 0;
    d->top->quad_a = 0;
    d->top->quad_b = 0;
    d->top->ext_blank = 0;
    d->top->vsync = 0;
    d->top->eval();
    amigachips_denise_reset(d);
    return d;
}

void amigachips_denise_free(AmigaChipsDenise *d)
{
    if (!d) {
        return;
    }
    delete d->top;
    free(d);
}

void amigachips_denise_reset(AmigaChipsDenise *d)
{
    d->top->rst = 1;
    step(d);
    step(d);
    d->top->rst = 0;
    d->top->eval();
}

void amigachips_denise_write(AmigaChipsDenise *d, unsigned addr,
                             uint16_t val)
{
    Vdenise8362 *t = d->top;

    t->addr = (addr >> 1) & 0xff;
    t->we = 1;
    t->din = val;
    step(d);
    t->we = 0;
    t->eval();
}

uint16_t amigachips_denise_read(AmigaChipsDenise *d, unsigned addr)
{
    Vdenise8362 *t = d->top;
    uint16_t v;

    t->addr = (addr >> 1) & 0xff;
    t->we = 0;
    t->eval();
    v = t->dout_oe ? t->dout : 0;
    step(d);
    return v;
}

void amigachips_denise_line_start(AmigaChipsDenise *d)
{
    Vdenise8362 *t = d->top;

    t->line_start = 1;
    t->pix_en = 0;
    step(d);
    t->line_start = 0;
    t->eval();
}

void amigachips_denise_set_window(AmigaChipsDenise *d, int inside)
{
    d->top->window = inside ? 1 : 0;
    d->top->eval();
}

uint32_t amigachips_denise_pixel(AmigaChipsDenise *d, unsigned hpos)
{
    Vdenise8362 *t = d->top;
    uint32_t rgb;

    t->hpos = hpos & 0x1ff;
    t->pix_en = 1;
    t->eval();
    rgb = t->rgb24;
    step(d);
    t->pix_en = 0;
    return rgb;
}

int amigachips_denise_hires(const AmigaChipsDenise *d)
{
    return d->top->hires;
}

}
