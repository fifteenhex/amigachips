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
#include "verilated.h"

#include <cstdlib>

struct AmigaChipsCopper {
    Vagnus_copper *top;
    AmigaChipsCopperOps ops;
};

static void service(AmigaChipsCopper *c)
{
    Vagnus_copper *t = c->top;

    if (t->dma_req && !t->dma_ack) {
        t->dma_data = c->ops.mem_read(c->ops.opaque,
                                      (uint32_t)t->dma_addr << 1);
        t->dma_ack = 1;
    } else {
        t->dma_ack = 0;
    }
}

static void step(AmigaChipsCopper *c)
{
    Vagnus_copper *t = c->top;

    t->eval();
    service(c);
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

extern "C" {

AmigaChipsCopper *amigachips_copper_new(const AmigaChipsCopperOps *ops)
{
    AmigaChipsCopper *c = (AmigaChipsCopper *)calloc(1, sizeof(*c));

    if (!c || !ops) {
        free(c);
        return NULL;
    }
    c->ops = *ops;
    c->top = AC_NEW(Vagnus_copper);
    c->top->clk = 0;
    c->top->rst = 1;
    c->top->we = 0;
    c->top->addr = 0;
    c->top->din = 0;
    c->top->dma_ena = 0;
    c->top->vpos = 0;
    c->top->hpos = 0;
    c->top->blitter_busy = 0;
    c->top->vblank_start = 0;
    c->top->dma_data = 0;
    c->top->dma_ack = 0;
    c->top->eval();
    amigachips_copper_reset(c);
    return c;
}

void amigachips_copper_free(AmigaChipsCopper *c)
{
    if (!c) {
        return;
    }
    delete c->top;
    free(c);
}

void amigachips_copper_reset(AmigaChipsCopper *c)
{
    c->top->rst = 1;
    step(c);
    step(c);
    c->top->rst = 0;
    c->top->eval();
}

void amigachips_copper_write(AmigaChipsCopper *c, unsigned addr,
                             uint16_t val)
{
    Vagnus_copper *t = c->top;

    t->addr = (addr >> 1) & 0xff;
    t->we = 1;
    t->din = val;
    t->eval();
    step(c);
    t->we = 0;
    t->eval();
}

void amigachips_copper_set_dma(AmigaChipsCopper *c, int ena)
{
    c->top->dma_ena = ena ? 1 : 0;
    c->top->eval();
}

void amigachips_copper_set_blitter_busy(AmigaChipsCopper *c, int busy)
{
    c->top->blitter_busy = busy ? 1 : 0;
    c->top->eval();
}

unsigned amigachips_copper_run_frame(AmigaChipsCopper *c, unsigned lines,
                                     unsigned ccks_per_line,
                                     unsigned stride)
{
    Vagnus_copper *t = c->top;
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
    step(c);
    steps++;
    t->vblank_start = 0;
    t->eval();

    for (v = 0; v < lines; v++) {
        t->vpos = v & 0x1ff;
        for (h = 0; h < ccks_per_line; h += stride) {
            t->hpos = h & 0x1ff;
            t->eval();
            step(c);
            steps++;
        }
    }
    return steps;
}

}
