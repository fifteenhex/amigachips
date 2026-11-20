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
#include "Vdenise_super_chip.h"
#include "Vdenise_lisa_chip.h"
#include "verilated.h"

#include <cstdlib>

/*
 * THREE PARTS, and this time the PINS differ as well as the silicon:
 * a Super Denise has no 32-bit data path (no `din_hi`, no `wide`)
 * and a Lisa has the option straps on top -- MDAT, SCLK, /MLD and
 * the eight bits they shift in. The wrappers are what bring those
 * out, which is why the bridge builds the wrappers and not just the
 * parameterised core underneath them.
 */
struct AmigaChipsDenise {
    Vdenise8362 *top;
    Vdenise_super_chip *super;
    Vdenise_lisa_chip *lisa;
};

#define ON(d, expr) ((d)->top ? ((d)->top->expr) \
                   : (d)->super ? ((d)->super->expr) : ((d)->lisa->expr))

template <typename T> static void clk1(T *t)
{
    t->eval();
    t->clk = 0;
    t->eval();
    t->clk = 1;
    t->eval();
}

static void step(AmigaChipsDenise *d)
{
    if (d->top) {
        clk1(d->top);
    } else if (d->super) {
        clk1(d->super);
    } else {
        clk1(d->lisa);
    }
}

/* The pins all three have. */
template <typename T> static void init_common(T *t)
{
    t->clk = 0;
    t->rst = 1;
    t->addr = 0;
    t->we = 0;
    t->din = 0;
    t->pix_en = 0;
    t->hpos = 0;
    t->line_start = 0;
    t->window = 0;
    t->quad_a = 0;
    t->quad_b = 0;
    t->ext_blank = 0;
    t->vsync = 0;
    t->eval();
}

extern "C" {

AmigaChipsDenise *amigachips_denise_new(int part)
{
    AmigaChipsDenise *d = (AmigaChipsDenise *)calloc(1, sizeof(*d));

    if (!d) {
        return NULL;
    }
    switch (part) {
    case AC_DENISE_SUPER:
        d->super = new Vdenise_super_chip;
        init_common(d->super);
        break;
    case AC_DENISE_LISA:
        d->lisa = new Vdenise_lisa_chip;
        /* the 32-bit path and the option straps are Lisa's alone */
        d->lisa->din_hi = 0;
        d->lisa->wide = 0;
        d->lisa->mdat = 0;
        init_common(d->lisa);
        break;
    default:
        d->top = new Vdenise8362;
        d->top->din_hi = 0;
        d->top->wide = 0;
        init_common(d->top);
        break;
    }
    amigachips_denise_reset(d);
    return d;
}

void amigachips_denise_free(AmigaChipsDenise *d)
{
    if (!d) {
        return;
    }
    delete d->top;
    delete d->super;
    delete d->lisa;
    free(d);
}

void amigachips_denise_reset(AmigaChipsDenise *d)
{
    ON(d, rst) = 1;
    step(d);
    step(d);
    ON(d, rst) = 0;
    ON(d, eval());
}

void amigachips_denise_write(AmigaChipsDenise *d, unsigned addr,
                             uint16_t val)
{
    ON(d, addr) = (addr >> 1) & 0xff;
    ON(d, we) = 1;
    ON(d, din) = val;
    step(d);
    ON(d, we) = 0;
    ON(d, eval());
}

uint16_t amigachips_denise_read(AmigaChipsDenise *d, unsigned addr)
{
    uint16_t v;

    ON(d, addr) = (addr >> 1) & 0xff;
    ON(d, we) = 0;
    ON(d, eval());
    v = ON(d, dout_oe) ? ON(d, dout) : 0;
    step(d);
    return v;
}

void amigachips_denise_line_start(AmigaChipsDenise *d)
{
    ON(d, line_start) = 1;
    ON(d, pix_en) = 0;
    step(d);
    ON(d, line_start) = 0;
    ON(d, eval());
}

void amigachips_denise_set_window(AmigaChipsDenise *d, int inside)
{
    ON(d, window) = inside ? 1 : 0;
    ON(d, eval());
}

uint32_t amigachips_denise_pixel(AmigaChipsDenise *d, unsigned hpos)
{
    uint32_t rgb;

    ON(d, hpos) = hpos & 0x1ff;
    ON(d, pix_en) = 1;
    ON(d, eval());
    rgb = ON(d, rgb24);
    step(d);
    ON(d, pix_en) = 0;
    return rgb;
}

int amigachips_denise_hires(const AmigaChipsDenise *d)
{
    return d->top ? d->top->hires
         : d->super ? d->super->hires : d->lisa->hires;
}

}
