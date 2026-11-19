/*
 * bpldma_shim.cpp - amigachips_bpldma.h over Agnus's bitplane DMA.
 *
 * The chip is rtl/agnus8367/agnus_bpldma.sv, and like the copper it
 * is paced by the beam: the host walks a line's colour clocks past it
 * and the fetches fall where the fetch window puts them. One grant,
 * one word, which is what Agnus's own display slots give it.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include "amigachips_bpldma.h"

#include "Vagnus_bpldma.h"
#include "Vagnus_dma.h"
#include "verilated.h"

#include <cstdlib>

/*
 * TWO MODELS, WIRED TOGETHER AS THE CHIP LEVEL WIRES THEM. The fetch
 * engine asks for a word and the SLOT ALLOCATOR grants it, and the
 * allocator is what paces a display: one bitplane slot per plane per
 * eight colour clocks in lores, per four in hires, in the slots left
 * over after refresh, the disk, the audio and the sprites. A host
 * that granted every request as it arrived -- which is what this shim
 * did first -- fetches a word every colour clock and reads a hundred
 * and fifty words where a line has twenty.
 */
struct AmigaChipsBplDma {
    Vagnus_bpldma *top;
    Vagnus_dma *slots;
    AmigaChipsBplDmaOps ops;
};

static void step(AmigaChipsBplDma *b)
{
    Vagnus_bpldma *t = b->top;
    Vagnus_dma *d = b->slots;

    t->eval();
    d->eval();
    t->clk = 0;
    d->clk = 0;
    t->eval();
    d->eval();
    t->clk = 1;
    d->clk = 1;
    t->eval();
    d->eval();
}

extern "C" {

AmigaChipsBplDma *amigachips_bpldma_new(const AmigaChipsBplDmaOps *ops)
{
    AmigaChipsBplDma *b = (AmigaChipsBplDma *)calloc(1, sizeof(*b));

    if (!b || !ops) {
        free(b);
        return NULL;
    }
    b->ops = *ops;
    b->top = new Vagnus_bpldma;
    b->slots = new Vagnus_dma;
    b->slots->clk = 0;
    b->slots->rst = 1;
    b->slots->cck = 1;          /* every clock here is a colour clock */
    b->slots->we = 0;
    b->slots->addr = 0;
    b->slots->din = 0;
    b->slots->hpos = 0;
    b->slots->display_window = 0;
    b->slots->dsk_req = 0;
    b->slots->aud_req = 0;
    b->slots->spr_req = 0;
    b->slots->bpl_req = 0;
    b->slots->cop_req = 0;
    b->slots->blt_req = 0;
    b->slots->cpu_req = 0;
    b->slots->blt_busy = 0;
    b->slots->blt_zero = 0;
    b->top->clk = 0;
    b->top->rst = 1;
    b->top->we = 0;
    b->top->addr = 0;
    b->top->din = 0;
    b->top->hpos = 0;
    b->top->vpos = 0;
    b->top->line_end = 0;
    b->top->bpu = 0;
    b->top->dma_ack = 0;
    b->top->hard_disable = 0;
    b->top->hires = 0;
    b->top->eval();
    amigachips_bpldma_reset(b);
    return b;
}

void amigachips_bpldma_free(AmigaChipsBplDma *b)
{
    if (!b) {
        return;
    }
    delete b->top;
    delete b->slots;
    free(b);
}

void amigachips_bpldma_reset(AmigaChipsBplDma *b)
{
    b->top->rst = 1;
    b->slots->rst = 1;
    step(b);
    step(b);
    b->top->rst = 0;
    b->slots->rst = 0;
    b->top->eval();
    b->slots->eval();
    /* bitplane DMA on, which is DMACON's DMAEN and BPLEN */
    amigachips_bpldma_write(b, 0x096, 0x8300);
}

void amigachips_bpldma_write(AmigaChipsBplDma *b, unsigned addr,
                             uint16_t val)
{
    Vagnus_bpldma *t = b->top;
    Vagnus_dma *d = b->slots;

    /* DMACON is the allocator's; everything else is the engine's. */
    t->addr = (addr >> 1) & 0xff;
    t->we = 1;
    t->din = val;
    d->addr = (addr >> 1) & 0xff;
    d->we = 1;
    d->din = val;
    step(b);
    t->we = 0;
    d->we = 0;
    t->eval();
    d->eval();
}

void amigachips_bpldma_set_mode(AmigaChipsBplDma *b, unsigned bpu,
                                int hires)
{
    b->top->bpu = bpu & 0xf;
    b->top->hires = hires ? 1 : 0;
    b->slots->bpu = bpu & 0xf;
    b->slots->hires = hires ? 1 : 0;
    b->top->eval();
    b->slots->eval();
}

unsigned amigachips_bpldma_line(AmigaChipsBplDma *b, unsigned vpos,
                                unsigned ccks)
{
    Vagnus_bpldma *t = b->top;
    Vagnus_dma *d = b->slots;
    unsigned h, got = 0;

    t->vpos = vpos & 0x7ff;
    for (h = 0; h < ccks; h++) {
        t->hpos = h & 0x1ff;
        d->hpos = h & 0x1ff;
        t->line_end = (h == ccks - 1);
        t->eval();

        /* the engine asks, the allocator decides whose slot this is */
        d->display_window = t->display_window;
        d->bpl_req = t->dma_req;
        d->eval();

        if (t->dma_req && d->bpl_ack) {
            b->ops.fetch(b->ops.opaque, t->fetch_plane,
                         (uint32_t)t->dma_addr << 1);
            t->dma_ack = 1;
            got++;
        }
        step(b);
        t->dma_ack = 0;
    }
    t->line_end = 0;
    t->eval();
    return got;
}

int amigachips_bpldma_diw_line(const AmigaChipsBplDma *b)
{
    return b->top->diw_line;
}

}
