/*
 * blitter_shim.cpp - amigachips_blitter.h over the verilated blitter.
 *
 * The chip is rtl/agnus8367/agnus_blitter.sv. The wrapper is the same
 * shape as the Super DMAC's: the chip asks for a word and the host --
 * which is Agnus's DMA slots, on a real machine -- supplies it on the
 * clock the request is seen.
 *
 * THE ADDRESS IS A WORD ADDRESS. The chip has twenty bits of it,
 * because Agnus addresses chip RAM and nothing else; the host thinks
 * in bytes, so the shim shifts. Getting that wrong is a blit that
 * reads and writes half way across memory, which looks like the
 * blitter working on the wrong bitplane.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include "amigachips_blitter.h"
#include "amigachips_models.h"

#include "Vagnus_blitter.h"
#include "verilated.h"

#include <cstdlib>

struct AmigaChipsBlitter {
    Vagnus_blitter *top;
    AmigaChipsBlitterOps ops;
    int irq;
};

static void service_dma(AmigaChipsBlitter *b)
{
    Vagnus_blitter *t = b->top;

    if (t->dma_req && !t->dma_ack) {
        uint32_t byte_addr = (uint32_t)t->dma_addr << 1;

        if (t->dma_wr) {
            b->ops.mem_write(b->ops.opaque, byte_addr, t->dma_dout);
        } else {
            t->dma_din = b->ops.mem_read(b->ops.opaque, byte_addr);
        }
        t->dma_ack = 1;
    } else {
        t->dma_ack = 0;
    }
}

static void step(AmigaChipsBlitter *b)
{
    Vagnus_blitter *t = b->top;

    t->eval();
    service_dma(b);
    t->eval();
    t->clk = 0;
    t->eval();
    t->clk = 1;
    t->eval();
    b->irq |= t->irq;
    t->dma_ack = 0;
    t->eval();
}

extern "C" {

AmigaChipsBlitter *amigachips_blitter_new(const AmigaChipsBlitterOps *ops)
{
    AmigaChipsBlitter *b = (AmigaChipsBlitter *)calloc(1, sizeof(*b));

    if (!b || !ops) {
        free(b);
        return NULL;
    }
    b->ops = *ops;
    b->top = AC_NEW(Vagnus_blitter);
    b->top->clk = 0;
    b->top->rst = 1;
    b->top->we = 0;
    b->top->addr = 0;
    b->top->din = 0;
    b->top->dma_ena = 0;
    b->top->cyc = 1;          /* every step is a memory cycle (idle cycles last one) */
    b->top->dma_din = 0;
    b->top->dma_ack = 0;
    b->top->eval();
    amigachips_blitter_reset(b);
    return b;
}

void amigachips_blitter_free(AmigaChipsBlitter *b)
{
    if (!b) {
        return;
    }
    delete b->top;
    free(b);
}

void amigachips_blitter_reset(AmigaChipsBlitter *b)
{
    b->top->rst = 1;
    step(b);
    step(b);
    b->top->rst = 0;
    b->top->eval();
    b->irq = 0;
}

void amigachips_blitter_write(AmigaChipsBlitter *b, unsigned addr,
                              uint16_t val)
{
    Vagnus_blitter *t = b->top;

    t->addr = (addr >> 1) & 0xff;
    t->we = 1;
    t->din = val;
    t->eval();
    step(b);
    t->we = 0;
    t->eval();
}

void amigachips_blitter_set_dma(AmigaChipsBlitter *b, int ena)
{
    b->top->dma_ena = ena ? 1 : 0;
    b->top->eval();
}

unsigned amigachips_blitter_run(AmigaChipsBlitter *b, unsigned max_cycles)
{
    unsigned n = 0;

    /*
     * CLOCK FIRST, THEN ASK. BBUSY rises on the clock after the write
     * to BLTSIZE, so a loop that tests it before clocking decides the
     * blit is over before it has begun -- and the one word that did
     * get out makes it look like a blitter that can only do one.
     */
    while (n < max_cycles) {
        step(b);
        n++;
        if (!b->top->busy) {
            break;
        }
    }
    return n;
}

int amigachips_blitter_busy(const AmigaChipsBlitter *b)
{
    return b->top->busy;
}

int amigachips_blitter_zero(const AmigaChipsBlitter *b)
{
    return b->top->zero;
}

int amigachips_blitter_take_irq(AmigaChipsBlitter *b)
{
    int v = b->irq;

    b->irq = 0;
    return v;
}

}
