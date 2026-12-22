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
#include "Vagnus_blitter_ocs.h"
#include "verilated.h"

#include <cstdlib>

/*
 * THE BLITTER IS THE PART THE MACHINE HAS. An ECS or AGA Agnus has
 * BLTCON0L, BLTSIZV and BLTSIZH (big blits); an OCS one has not, and
 * the block's default is the ECS one. So an A1000 was being given
 * registers its Agnus does not have. Two builds; the host says which.
 */
struct AmigaChipsBlitter {
    Vagnus_blitter *top;            /* ECS and AGA */
    Vagnus_blitter_ocs *ocs;        /* OCS */
    AmigaChipsBlitterOps ops;
    int irq;
};

/* Run `body` with `t` as whichever model this blitter is. */
#define WITH_T(b, body) do {                                   \
        if ((b)->ocs) { auto *t = (b)->ocs; body; }            \
        else          { auto *t = (b)->top; body; }            \
    } while (0)

template <typename M>
static void service_dma(AmigaChipsBlitter *b, M *t)
{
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

template <typename M>
static void step(AmigaChipsBlitter *b, M *t)
{
    t->eval();
    service_dma(b, t);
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

AmigaChipsBlitter *amigachips_blitter_new(const AmigaChipsBlitterOps *ops,
                                         int ecs)
{
    AmigaChipsBlitter *b = (AmigaChipsBlitter *)calloc(1, sizeof(*b));

    if (!b || !ops) {
        free(b);
        return NULL;
    }
    b->ops = *ops;
    if (ecs) {
        b->top = AC_NEW(Vagnus_blitter);
    } else {
        b->ocs = AC_NEW(Vagnus_blitter_ocs);
    }
    WITH_T(b, {
        t->clk = 0;
        t->rst = 1;
        t->we = 0;
        t->addr = 0;
        t->din = 0;
        t->dma_ena = 0;
        t->cyc = 1;     /* every step is a memory cycle (idle cycles last one) */
        t->dma_din = 0;
        t->dma_ack = 0;
        t->eval();
    });
    amigachips_blitter_reset(b);
    return b;
}

void amigachips_blitter_free(AmigaChipsBlitter *b)
{
    if (!b) {
        return;
    }
    delete b->top;
    delete b->ocs;
    free(b);
}

void amigachips_blitter_reset(AmigaChipsBlitter *b)
{
    WITH_T(b, {
        t->rst = 1;
        step(b, t);
        step(b, t);
        t->rst = 0;
        t->eval();
    });
    b->irq = 0;
}

void amigachips_blitter_write(AmigaChipsBlitter *b, unsigned addr,
                              uint16_t val)
{
    WITH_T(b, {
        t->addr = (addr >> 1) & 0xff;
        t->we = 1;
        t->din = val;
        t->eval();
        step(b, t);
        t->we = 0;
        t->eval();
    });
}

void amigachips_blitter_set_dma(AmigaChipsBlitter *b, int ena)
{
    WITH_T(b, { t->dma_ena = ena ? 1 : 0; t->eval(); });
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
    WITH_T(b, {
        while (n < max_cycles) {
            step(b, t);
            n++;
            if (!t->busy) {
                break;
            }
        }
    });
    return n;
}

int amigachips_blitter_busy(const AmigaChipsBlitter *b)
{
    int v;

    WITH_T(b, { v = t->busy; });
    return v;
}

int amigachips_blitter_zero(const AmigaChipsBlitter *b)
{
    int v;

    WITH_T(b, { v = t->zero; });
    return v;
}

int amigachips_blitter_take_irq(AmigaChipsBlitter *b)
{
    int v = b->irq;

    b->irq = 0;
    return v;
}

}
