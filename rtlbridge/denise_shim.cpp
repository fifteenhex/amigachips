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
#include "amigachips_models.h"

#include "Vdenise8362.h"
#include "Vdenise8362_pins_wrap.h"
#include "Vdenise_super_pins_wrap.h"
#include "Vdenise_lisa_pins_wrap.h"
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
/*
 * ...OR ANY OF THE THREE IN ITS SOCKET: denise8362_pins.sv,
 * denise_super_pins.sv and denise_lisa_pins.sv. Two things change,
 * and the second is a fact about the PACKAGE rather than about this
 * library:
 *
 *   * D(0:15) is one bidirectional bus, so a register read is probed
 *     off the wire rather than taken from an enable.
 *   * THE COLOUR COMES OUT AS PINS. An OCS or ECS Denise has FOUR
 *     bits a channel on the package and a Lisa has eight, so what a
 *     host can see of a pixel is what the part can drive -- where the
 *     core hands out a 24-bit value whatever the part. For everything
 *     but EHB the two agree exactly, because a 12-bit write is stored
 *     with its nibble in both halves; for EHB the chip halves the
 *     24-bit value and only the top nibble of that reaches the pins,
 *     which is what a real OCS machine shows.
 */
struct AmigaChipsDenise {
    Vdenise8362 *top;
    Vdenise_super_chip *super;
    Vdenise_lisa_chip *lisa;
    Vdenise8362_pins_wrap *topp;
    Vdenise_super_pins_wrap *superp;
    Vdenise_lisa_pins_wrap *lisap;
};

#define ON(d, expr) ((d)->top ? ((d)->top->expr) :              \
                     (d)->super ? ((d)->super->expr) :          \
                     (d)->lisa ? ((d)->lisa->expr) :            \
                     (d)->topp ? ((d)->topp->expr) :            \
                     (d)->superp ? ((d)->superp->expr) : ((d)->lisap->expr))

#define DENISE_PINS(d)  ((d)->topp || (d)->superp || (d)->lisap)
#define DENISE_PIN_DO(d, f, ...)                                \
    ((d)->topp ? f((d)->topp, ##__VA_ARGS__) :                  \
     (d)->superp ? f((d)->superp, ##__VA_ARGS__)                \
                 : f((d)->lisap, ##__VA_ARGS__))

template <typename T> static int denise_pin(T *t, unsigned bit)
{
    uint32_t oe = t->host_oe, drv = t->host_drv;
    int released, pulled;

    t->host_oe = 0;
    t->eval();
    released = (t->pin_val >> bit) & 1;
    t->host_oe = 1u << bit;
    t->host_drv = 0;
    t->eval();
    pulled = (t->pin_val >> bit) & 1;
    t->host_oe = oe;
    t->host_drv = drv;
    t->eval();
    if (!released) {
        return 0;
    }
    return pulled ? 1 : -1;
}

template <typename T> static uint16_t denise_bus(T *t)
{
    uint16_t v = 0;
    unsigned i;

    for (i = 0; i < 16; i++) {
        int b = denise_pin(t, i);

        if (b > 0) {
            v = (uint16_t)(v | (1u << i));
        }
    }
    return v;
}

template <typename T> static void denise_drive(T *t, uint16_t v, int on)
{
    t->host_drv = on ? v : 0;
    t->host_oe = on ? 0xffffu : 0;
    t->eval();
}

/* four bits a channel on the older parts, eight on a Lisa */
static uint32_t denise_rgb(Vdenise8362_pins_wrap *t)
{
    return ((uint32_t)(t->r * 0x11u) << 16) | ((t->g * 0x11u) << 8)
         | (t->b * 0x11u);
}

static uint32_t denise_rgb(Vdenise_super_pins_wrap *t)
{
    return ((uint32_t)(t->r * 0x11u) << 16) | ((t->g * 0x11u) << 8)
         | (t->b * 0x11u);
}

static uint32_t denise_rgb(Vdenise_lisa_pins_wrap *t)
{
    return ((uint32_t)t->r << 16) | ((uint32_t)t->g << 8) | t->b;
}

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
    } else if (d->lisa) {
        clk1(d->lisa);
    } else {
        DENISE_PIN_DO(d, clk1);
    }
}

/* The pins all three have. */
template <typename T> static void init_common(T *t)
{
    t->clk = 0;
    t->rst = 1;
    t->addr = 0;
    t->we = 0;
    t->pix_en = 0;
    t->hpos = 0;
    t->line_start = 0;
    t->window = 0;
    t->quad_a = 0;
    t->quad_b = 0;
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
        d->super = AC_NEW(Vdenise_super_chip);
        d->super->din = 0;
        d->super->ext_blank = 0;
        init_common(d->super);
        break;
    case AC_DENISE_LISA:
        d->lisa = AC_NEW(Vdenise_lisa_chip);
        /* the 32-bit path and the option straps are Lisa's alone */
        d->lisa->din = 0;
        d->lisa->din_hi = 0;
        d->lisa->wide = 0;
        d->lisa->mdat = 0;
        d->lisa->ext_blank = 0;
        init_common(d->lisa);
        break;
    default:
        d->top = AC_NEW(Vdenise8362);
        d->top->din = 0;
        d->top->din_hi = 0;
        d->top->wide = 0;
        d->top->ext_blank = 0;
        init_common(d->top);
        break;
    }
    amigachips_denise_reset(d);
    return d;
}

AmigaChipsDenise *amigachips_denise_new_pins(int part)
{
    AmigaChipsDenise *d = (AmigaChipsDenise *)calloc(1, sizeof(*d));

    if (!d) {
        return NULL;
    }
    switch (part) {
    case AC_DENISE_SUPER:
        d->superp = AC_NEW(Vdenise_super_pins_wrap);
        d->superp->host_drv = 0;
        d->superp->host_oe = 0;
        d->superp->ext_blank = 0;
        init_common(d->superp);
        break;
    case AC_DENISE_LISA:
        d->lisap = AC_NEW(Vdenise_lisa_pins_wrap);
        d->lisap->host_drv = 0;
        d->lisap->host_oe = 0;
        d->lisap->d_hi = 0;
        d->lisap->wide = 0;
        d->lisap->mdat = 0;
        d->lisap->ext_blank = 0;
        init_common(d->lisap);
        break;
    default:
        d->topp = AC_NEW(Vdenise8362_pins_wrap);
        d->topp->host_drv = 0;
        d->topp->host_oe = 0;
        init_common(d->topp);
        break;
    }
    amigachips_denise_reset(d);
    return d;
}

int amigachips_denise_is_pins(const AmigaChipsDenise *d)
{
    return DENISE_PINS(d);
}

void amigachips_denise_free(AmigaChipsDenise *d)
{
    if (!d) {
        return;
    }
    delete d->top;
    delete d->super;
    delete d->lisa;
    delete d->topp;
    delete d->superp;
    delete d->lisap;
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
    if (DENISE_PINS(d)) {
        DENISE_PIN_DO(d, denise_drive, val, 1);
    } else if (d->top) {
        d->top->din = val;
    } else if (d->super) {
        d->super->din = val;
    } else {
        d->lisa->din = val;
    }
    step(d);
    ON(d, we) = 0;
    if (DENISE_PINS(d)) {
        DENISE_PIN_DO(d, denise_drive, 0, 0);
    }
    ON(d, eval());
}

uint16_t amigachips_denise_read(AmigaChipsDenise *d, unsigned addr)
{
    uint16_t v;

    ON(d, addr) = (addr >> 1) & 0xff;
    ON(d, we) = 0;
    ON(d, eval());
    if (DENISE_PINS(d)) {
        v = DENISE_PIN_DO(d, denise_bus);
    } else if (d->top) {
        v = d->top->dout_oe ? d->top->dout : 0;
    } else if (d->super) {
        v = d->super->dout_oe ? d->super->dout : 0;
    } else {
        v = d->lisa->dout_oe ? d->lisa->dout : 0;
    }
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
    if (DENISE_PINS(d)) {
        /* what the PACKAGE carries: see the comment on the struct */
        rgb = DENISE_PIN_DO(d, denise_rgb);
    } else if (d->top) {
        rgb = d->top->rgb24;
    } else if (d->super) {
        rgb = d->super->rgb24;
    } else {
        rgb = d->lisa->rgb24;
    }
    step(d);
    ON(d, pix_en) = 0;
    return rgb;
}

int amigachips_denise_hires(const AmigaChipsDenise *d)
{
    AmigaChipsDenise *dd = (AmigaChipsDenise *)d;

    return ON(dd, hires);
}

}
