/*
 * copper_shim.cpp - amigachips_copper.h over the verilated copper.
 *
 * The chip is rtl/agnus8367/agnus_copper.sv, and the one thing this
 * wrapper decides is WHEN THE COPPER GETS A CLOCK.
 *
 * It has no colour-clock enable: it advances when it is granted a DMA
 * slot, and while it is waiting it compares the beam against the
 * position it wants, every clock. So the host's job is to walk the
 * beam past it -- and the only question is how finely.
 *
 * TWO COLOUR CLOCKS A STEP loses nothing, because the chip's own
 * comparison forces HP's low bit to zero: a WAIT can only land on an
 * even colour clock. That halves the work for free. A frame is then
 * 312 lines of 113 steps, which is the number to beat if this is ever
 * too slow -- and the measurement is in test_copper.c rather than in
 * anybody's head.
 *
 * The fetch is serviced on the clock the request is seen, as Agnus's
 * copper slots do; one word per grant.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include "amigachips_copper.h"
#include "amigachips_models.h"

#include "Vagnus_copper.h"
#include "Vagnus_copper_ocs.h"
#include "verilated.h"

#include <cstdlib>

/*
 * THE COPPER IS THE PART THE MACHINE HAS. The one thing that differs
 * is CDANG: an OCS Agnus's copper may then write $040..$07E (the
 * blitter) and nothing below, an ECS or AGA one may write every
 * register (agnus_copper.sv). The chip sets ECS from the part; this
 * bridge used to build the block with its default, OCS, for every
 * machine. So there are two builds and the host says which.
 */
struct AmigaChipsCopper {
    Vagnus_copper *top;         /* ECS and AGA */
    Vagnus_copper_ocs *ocs;     /* OCS */
    AmigaChipsCopperOps ops;
};

/* Run `body` with `t` as whichever model this copper is. */
#define WITH_T(c, body) do {                                   \
        if ((c)->ocs) { auto *t = (c)->ocs; body; }            \
        else          { auto *t = (c)->top; body; }            \
    } while (0)

template <typename M>
static void service(AmigaChipsCopper *c, M *t)
{
    if (t->dma_req && !t->dma_ack) {
        t->dma_data = c->ops.mem_read(c->ops.opaque,
                                      (uint32_t)t->dma_addr << 1);
        t->dma_ack = 1;
    } else {
        t->dma_ack = 0;
    }
}

template <typename M>
static void step(AmigaChipsCopper *c, M *t)
{
    t->eval();
    service(c, t);
    t->eval();
    t->clk = 0;
    t->eval();
    t->clk = 1;
    t->eval();
    if (t->cop_we && c->ops.reg_write) {
        c->ops.reg_write(c->ops.opaque, (unsigned)t->cop_addr << 1,
                         t->cop_data, t->vpos, t->hpos);
    }
    t->dma_ack = 0;
    t->eval();
}

/*
 * ONE STEP OF THE BEAM WALK, with the evaluations it needs and no
 * more: the new beam position settles with the clock low, the fetch
 * is answered (and settled again only if it was), and the clock rises.
 * step() evaluates five times and the walk evaluated once more before
 * it, with nothing changed in between for most of them; this is the
 * same sequence of edges and of inputs at each edge, in two or three.
 * A frame is 35,000 of these, so it is most of what the copper costs.
 */
template <typename M>
static void walk_step(AmigaChipsCopper *c, M *t, unsigned vpos, unsigned hpos)
{
    t->vpos = vpos & 0x1ff;
    t->hpos = hpos & 0x1ff;
    t->clk = 0;
    t->eval();
    service(c, t);
    if (t->dma_ack) {
        t->eval();
    }
    t->clk = 1;
    t->eval();
    if (t->cop_we && c->ops.reg_write) {
        c->ops.reg_write(c->ops.opaque, (unsigned)t->cop_addr << 1,
                         t->cop_data, t->vpos, t->hpos);
    }
    t->dma_ack = 0;
}

extern "C" {

AmigaChipsCopper *amigachips_copper_new(const AmigaChipsCopperOps *ops,
                                       int ecs)
{
    AmigaChipsCopper *c = (AmigaChipsCopper *)calloc(1, sizeof(*c));

    if (!c || !ops) {
        free(c);
        return NULL;
    }
    c->ops = *ops;
    if (ecs) {
        c->top = AC_NEW(Vagnus_copper);
    } else {
        c->ocs = AC_NEW(Vagnus_copper_ocs);
    }
    WITH_T(c, {
        t->clk = 0;
        t->rst = 1;
        t->we = 0;
        t->addr = 0;
        t->din = 0;
        t->dma_ena = 0;
        t->vpos = 0;
        t->hpos = 0;
        t->blitter_busy = 0;
        t->vblank_start = 0;
        t->dma_data = 0;
        t->dma_ack = 0;
        t->eval();
    });
    amigachips_copper_reset(c);
    return c;
}

void amigachips_copper_free(AmigaChipsCopper *c)
{
    if (!c) {
        return;
    }
    delete c->top;
    delete c->ocs;
    free(c);
}

void amigachips_copper_reset(AmigaChipsCopper *c)
{
    WITH_T(c, {
        t->rst = 1;
        step(c, t);
        step(c, t);
        t->rst = 0;
        t->eval();
    });
}

void amigachips_copper_write(AmigaChipsCopper *c, unsigned addr,
                             uint16_t val)
{
    WITH_T(c, {
        t->addr = (addr >> 1) & 0xff;
        t->we = 1;
        t->din = val;
        t->eval();
        step(c, t);
        t->we = 0;
        t->eval();
    });
}

void amigachips_copper_set_dma(AmigaChipsCopper *c, int ena)
{
    WITH_T(c, { t->dma_ena = ena ? 1 : 0; t->eval(); });
}

void amigachips_copper_set_blitter_busy(AmigaChipsCopper *c, int busy)
{
    WITH_T(c, { t->blitter_busy = busy ? 1 : 0; t->eval(); });
}

}

template <typename M>
static unsigned run_frame(AmigaChipsCopper *c, M *t, unsigned lines,
                          unsigned ccks_per_line, unsigned stride)
{
    unsigned steps = 0;
    unsigned v, h;

    if (!stride) {
        stride = 2;
    }

    /* The vertical blank restarts the list from COP1LC. */
    t->vpos = 0;
    t->hpos = 0;
    t->vblank_start = 1;
    t->eval();
    step(c, t);
    steps++;
    t->vblank_start = 0;
    t->eval();

    for (v = 0; v < lines; v++) {
        for (h = 0; h < ccks_per_line; h += stride) {
            walk_step(c, t, v, h);
            steps++;
        }
    }
    t->eval();
    return steps;
}

/*
 * The same walk a line at a time, so that a host can keep the copper
 * level with the beam instead of running a frame in one go. Line 0
 * starts with the vertical blank's restart, exactly as run_frame()
 * does, so running lines 0..n-1 in pieces takes the same steps as a
 * frame of n lines.
 */
template <typename M>
static unsigned run_lines(AmigaChipsCopper *c, M *t, unsigned first,
                          unsigned n, unsigned ccks_per_line,
                          unsigned stride)
{
    unsigned steps = 0;
    unsigned v, h;

    if (!stride) {
        stride = 2;
    }
    for (v = first; v < first + n; v++) {
        if (v == 0) {
            t->vpos = 0;
            t->hpos = 0;
            t->vblank_start = 1;
            t->eval();
            step(c, t);
            steps++;
            t->vblank_start = 0;
            t->eval();
        }
        for (h = 0; h < ccks_per_line; h += stride) {
            walk_step(c, t, v, h);
            steps++;
        }
    }
    t->eval();
    return steps;
}

/* Part of one line: colour clocks h0 up to h1, at the walk's stride. */
template <typename M>
static unsigned run_part(AmigaChipsCopper *c, M *t, unsigned v, unsigned h0,
                         unsigned h1, unsigned stride)
{
    unsigned steps = 0, h;

    if (!stride) {
        stride = 2;
    }
    if (v == 0 && h0 == 0) {
        t->vpos = 0;
        t->hpos = 0;
        t->vblank_start = 1;
        t->eval();
        step(c, t);
        steps++;
        t->vblank_start = 0;
        t->eval();
    }
    /* the same colour clocks the whole-line walk visits */
    for (h = (h0 + stride - 1) / stride * stride; h < h1; h += stride) {
        walk_step(c, t, v, h);
        steps++;
    }
    t->eval();
    return steps;
}

extern "C" {

unsigned amigachips_copper_run_part(AmigaChipsCopper *c, unsigned vpos,
                                    unsigned h0, unsigned h1,
                                    unsigned stride)
{
    unsigned r;

    WITH_T(c, { r = run_part(c, t, vpos, h0, h1, stride); });
    return r;
}

unsigned amigachips_copper_run_lines(AmigaChipsCopper *c, unsigned first,
                                     unsigned n, unsigned ccks_per_line,
                                     unsigned stride)
{
    unsigned r;

    WITH_T(c, { r = run_lines(c, t, first, n, ccks_per_line, stride); });
    return r;
}

unsigned amigachips_copper_run_frame(AmigaChipsCopper *c, unsigned lines,
                                     unsigned ccks_per_line,
                                     unsigned stride)
{
    unsigned n;

    WITH_T(c, { n = run_frame(c, t, lines, ccks_per_line, stride); });
    return n;
}

}
