/*
 * deniseio_shim.cpp - amigachips_deniseio.h over Denise's mouse
 * counters and her collision detector.
 *
 * THE QUADRATURE IS THE HOST'S TO GENERATE, and it is four lines and
 * not two numbers: each axis is a pair of switches a quarter-cycle
 * apart, and which one changes first is the direction. The sequence
 * below is the Gray code a mouse's wheel produces --
 * 00, 01, 11, 10 -- walked forwards or backwards a step at a time,
 * because that is what the hardware sees and what the chip counts.
 *
 * `quad_a` and `quad_b` are {port1 V, port1 H, port0 V, port0 H}, so
 * a port's two axes are two bits of each vector.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include "amigachips_deniseio.h"
#include "amigachips_models.h"

#include "Vdenise_mouse.h"
#include "Vdenise_collision.h"
#include "Vdenise_collision_ocs.h"
#include "verilated.h"

#include <cstdlib>

struct AmigaChipsDeniseIo {
    Vdenise_mouse *mouse;
    Vdenise_collision *clx;         /* eight planes */
    Vdenise_collision_ocs *clx6;    /* six */
    /* the quadrature phase of each axis: port0 H, port0 V, port1 H,
     * port1 V, each 0..3 round the Gray code */
    uint8_t phase[4];
};

#define CLX(d, expr) ((d)->clx6 ? ((d)->clx6->expr) : ((d)->clx->expr))

template <typename T> static void clk1(T *t)
{
    t->eval();
    t->clk = 0;
    t->eval();
    t->clk = 1;
    t->eval();
}

static void step_both(AmigaChipsDeniseIo *d)
{
    clk1(d->mouse);
    if (d->clx6) {
        clk1(d->clx6);
    } else {
        clk1(d->clx);
    }
}

/* The Gray code a quarter turn at a time: A and B, one changing at a
 * time, which is what makes the direction readable at all. */
static const uint8_t gray_a[4] = { 0, 0, 1, 1 };
static const uint8_t gray_b[4] = { 0, 1, 1, 0 };

static void drive_quadrature(AmigaChipsDeniseIo *d)
{
    unsigned a = 0, b = 0, i;

    for (i = 0; i < 4; i++) {
        a |= (unsigned)gray_a[d->phase[i] & 3] << i;
        b |= (unsigned)gray_b[d->phase[i] & 3] << i;
    }
    d->mouse->quad_a = a;
    d->mouse->quad_b = b;
    d->mouse->eval();
}

extern "C" {

AmigaChipsDeniseIo *amigachips_deniseio_new(int aga)
{
    AmigaChipsDeniseIo *d =
        (AmigaChipsDeniseIo *)calloc(1, sizeof(*d));

    if (!d) {
        return NULL;
    }
    d->mouse = AC_NEW(Vdenise_mouse);
    d->mouse->clk = 0;
    d->mouse->rst = 1;
    d->mouse->we = 0;
    d->mouse->addr = 0;
    d->mouse->din = 0;
    d->mouse->quad_a = 0;
    d->mouse->quad_b = 0;
    d->mouse->eval();

    if (aga) {
        d->clx = AC_NEW(Vdenise_collision);
        d->clx->clk = 0;
        d->clx->rst = 1;
        d->clx->we = 0;
        d->clx->addr = 0;
        d->clx->din = 0;
        d->clx->pix_en = 0;
        d->clx->planes = 0;
        d->clx->spr_active = 0;
        d->clx->dblpf = 0;
        d->clx->eval();
    } else {
        d->clx6 = AC_NEW(Vdenise_collision_ocs);
        d->clx6->clk = 0;
        d->clx6->rst = 1;
        d->clx6->we = 0;
        d->clx6->addr = 0;
        d->clx6->din = 0;
        d->clx6->pix_en = 0;
        d->clx6->planes = 0;
        d->clx6->spr_active = 0;
        d->clx6->dblpf = 0;
        d->clx6->eval();
    }
    amigachips_deniseio_reset(d);
    return d;
}

void amigachips_deniseio_free(AmigaChipsDeniseIo *d)
{
    if (!d) {
        return;
    }
    delete d->mouse;
    delete d->clx;
    delete d->clx6;
    free(d);
}

void amigachips_deniseio_reset(AmigaChipsDeniseIo *d)
{
    d->mouse->rst = 1;
    CLX(d, rst) = 1;
    step_both(d);
    step_both(d);
    d->mouse->rst = 0;
    CLX(d, rst) = 0;
    d->mouse->eval();
    CLX(d, eval());
    drive_quadrature(d);
}

void amigachips_deniseio_write(AmigaChipsDeniseIo *d, unsigned reg,
                               uint16_t val)
{
    unsigned r = (reg >> 1) & 0xff;

    d->mouse->addr = r;
    d->mouse->we = 1;
    d->mouse->din = val;
    CLX(d, addr) = r;
    CLX(d, we) = 1;
    CLX(d, din) = val;
    step_both(d);
    d->mouse->we = 0;
    CLX(d, we) = 0;
    d->mouse->eval();
    CLX(d, eval());
}

uint16_t amigachips_deniseio_read(AmigaChipsDeniseIo *d, unsigned reg)
{
    unsigned r = (reg >> 1) & 0xff;
    uint16_t v = 0;

    d->mouse->addr = r;
    CLX(d, addr) = r;
    d->mouse->eval();
    CLX(d, eval());
    if (d->mouse->dout_oe) {
        v = d->mouse->dout;
    } else if (CLX(d, dout_oe)) {
        v = CLX(d, dout);
    }
    /*
     * CLXDAT CLEARS ON READ, and the clearing is a clocked thing
     * inside the chip -- so the cycle has to be finished, not just
     * sampled. A host that only evaluated would read the same
     * collisions for ever.
     */
    step_both(d);
    d->mouse->addr = 0;
    CLX(d, addr) = 0;
    d->mouse->eval();
    CLX(d, eval());
    return v;
}

void amigachips_deniseio_mouse_step(AmigaChipsDeniseIo *d, int port,
                                    int dx, int dy)
{
    int h = (port ? 2 : 0), v = h + 1;

    /*
     * TWO PHASES TO A COUNT, ONE AT A TIME. The chip counts every
     * transition of each axis's primary line and a four-phase Gray
     * cycle has two of them, so a host's unit of motion is half a
     * cycle -- but the two phases have to be walked SEPARATELY,
     * because a quadrature pair only ever changes one line at a
     * time. Changing both at once is not a direction at all, and the
     * chip read it as backwards motion in whichever direction the
     * host was moving.
     */
    int k;

    for (k = 0; k < 2; k++) {
        if (dx) {
            d->phase[h] = (uint8_t)((d->phase[h] + (dx > 0 ? 3 : 1)) & 3);
        }
        if (dy) {
            d->phase[v] = (uint8_t)((d->phase[v] + (dy > 0 ? 3 : 1)) & 3);
        }
        drive_quadrature(d);
        for (int c = 0; c < 4; c++) {
            clk1(d->mouse);
        }
    }
    drive_quadrature(d);
    /*
     * THE PINS ARE SYNCHRONISED BEFORE THEY ARE COUNTED -- two flops
     * and then the edge detect, which is what a chip does with an
     * asynchronous input from a cable. So a step is not one clock: it
     * is enough clocks for the new level to reach the edge detector,
     * and a host that clocked once would lose most of the motion.
     */
    for (int i = 0; i < 4; i++) {
        clk1(d->mouse);
    }
}

void amigachips_deniseio_pixel(AmigaChipsDeniseIo *d, unsigned planes,
                               unsigned spr_active, int dblpf)
{
    CLX(d, planes) = planes;
    CLX(d, spr_active) = spr_active & 0xff;
    CLX(d, dblpf) = dblpf ? 1 : 0;
    CLX(d, pix_en) = 1;
    if (d->clx6) {
        clk1(d->clx6);
    } else {
        clk1(d->clx);
    }
    CLX(d, pix_en) = 0;
    CLX(d, eval());
}

}
