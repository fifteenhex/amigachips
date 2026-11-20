/*
 * paula_shim.cpp - amigachips_paula.h over the whole of Paula.
 *
 * The chip is rtl/paula8364/paula8364.sv. Three things the host has
 * to do that the block bridges do for it:
 *
 *   * ANSWER THE AUDIO AND DISK DMA. On a real machine Agnus does
 *     it: Paula pulls DMAL, Agnus grants a slot and writes the word
 *     into AUDxDAT or DSKDAT. Here the host plays Agnus.
 *   * CLOCK IT ALWAYS. A chip has no idea that nothing is happening,
 *     so there is no "run it while the disk is turning" to be had --
 *     which is the cost of this interface and the reason the block
 *     bridges exist beside it.
 *   * HOLD `cck` HIGH. It is an enable inside and never an edge, so
 *     one clock a colour clock is the same sequence of states for a
 *     quarter of the work -- the same trick the audio block's bridge
 *     uses, and checked the same way.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include "amigachips_paula.h"

#include "Vpaula8364.h"
#include "verilated.h"

#include <cstdlib>

#define AUD_BASE    0x0a0
#define AUD_STRIDE  0x010
#define AUD_DAT     0x00a
#define R_DSKDAT    0x026

struct AmigaChipsPaula {
    Vpaula8364 *top;
    AmigaChipsPaulaOps ops;
};

static void clk1(AmigaChipsPaula *p)
{
    Vpaula8364 *t = p->top;

    t->clk = 0;
    t->eval();
    t->clk = 1;
    t->eval();
}

/* A register write from the chip's own side: the host is Agnus here,
 * writing a fetched word into AUDxDAT or DSKDAT. */
static void feed(AmigaChipsPaula *p, unsigned reg, uint16_t val)
{
    Vpaula8364 *t = p->top;

    t->addr = (reg >> 1) & 0xff;
    t->we = 1;
    t->din = val;
    clk1(p);
    t->we = 0;
    t->eval();
}

extern "C" {

AmigaChipsPaula *amigachips_paula_new(const AmigaChipsPaulaOps *ops)
{
    AmigaChipsPaula *p = (AmigaChipsPaula *)calloc(1, sizeof(*p));

    if (!p || !ops) {
        free(p);
        return NULL;
    }
    p->ops = *ops;
    p->top = new Vpaula8364;
    p->top->clk = 0;
    p->top->rst = 1;
    p->top->cck = 1;            /* a level, held high: see the header */
    p->top->hsync_tick = 0;
    p->top->addr = 0;
    p->top->we = 0;
    p->top->din = 0;
    p->top->int2 = 0;
    p->top->int3 = 0;
    p->top->int6 = 0;
    p->top->vbl = 0;
    p->top->aud_dmaena = 0;
    p->top->strhor = 0;
    p->top->dsk_rd_data = 0;
    p->top->dsk_dma_din = 0;
    p->top->dsk_dma_ack = 0;
    p->top->rxd = 1;            /* an idle line is high */
    p->top->pot_in = 0xf;
    p->top->eval();
    amigachips_paula_reset(p);
    return p;
}

void amigachips_paula_free(AmigaChipsPaula *p)
{
    if (!p) {
        return;
    }
    delete p->top;
    free(p);
}

void amigachips_paula_reset(AmigaChipsPaula *p)
{
    p->top->rst = 1;
    clk1(p);
    clk1(p);
    p->top->rst = 0;
    p->top->eval();
}

void amigachips_paula_write(AmigaChipsPaula *p, unsigned reg, uint16_t val)
{
    feed(p, reg, val);
}

uint16_t amigachips_paula_read(AmigaChipsPaula *p, unsigned reg, int *oe)
{
    Vpaula8364 *t = p->top;
    uint16_t v;

    t->addr = (reg >> 1) & 0xff;
    t->we = 0;
    t->eval();
    v = t->dout;
    if (oe) {
        *oe = t->dout_oe;
    }
    t->addr = 0;
    t->eval();
    return v;
}

void amigachips_paula_set_lines(AmigaChipsPaula *p, int int2, int int3,
                                int int6, int vbl, unsigned aud_dmaena)
{
    p->top->int2 = int2 ? 1 : 0;
    p->top->int3 = int3 ? 1 : 0;
    p->top->int6 = int6 ? 1 : 0;
    p->top->vbl = vbl ? 1 : 0;
    p->top->aud_dmaena = aud_dmaena & 0xf;
    p->top->eval();
}

void amigachips_paula_set_rd_data(AmigaChipsPaula *p, int bit)
{
    p->top->dsk_rd_data = bit ? 1 : 0;
    p->top->eval();
}

void amigachips_paula_run(AmigaChipsPaula *p, unsigned ccks)
{
    Vpaula8364 *t = p->top;
    unsigned i, n;

    for (i = 0; i < ccks; i++) {
        unsigned req;

        t->eval();

        /*
         * AGNUS'S JOB, DONE BY THE HOST. Paula pulls DMAL to ask for
         * a slot; what comes back is a WRITE to AUDxDAT or DSKDAT,
         * which is how the words really arrive -- the chip has no
         * memory interface of its own and never did.
         */
        req = t->aud_dma_req & 0xf;
        if (req && p->ops.aud_fetch) {
            for (n = 0; n < 4; n++) {
                if (req & (1u << n)) {
                    uint16_t w = p->ops.aud_fetch(p->ops.opaque, n,
                                        (t->aud_dma_special >> n) & 1);

                    feed(p, AUD_BASE + n * AUD_STRIDE + AUD_DAT, w);
                }
            }
            /* ...and the strobe that clears a serviced request */
            t->strhor = 1;
            clk1(p);
            t->strhor = 0;
            t->eval();
        }

        if (t->dsk_dma_req) {
            if (t->dsk_dma_wr) {
                if (p->ops.dsk_write) {
                    p->ops.dsk_write(p->ops.opaque, t->dsk_dma_dout);
                }
            } else if (p->ops.dsk_read) {
                t->dsk_dma_din = p->ops.dsk_read(p->ops.opaque);
            }
            t->dsk_dma_ack = 1;
            clk1(p);
            t->dsk_dma_ack = 0;
            t->eval();
        }

        clk1(p);
    }
}

int amigachips_paula_ipl(const AmigaChipsPaula *p)
{
    return (~p->top->ipl_n) & 7;
}

int16_t amigachips_paula_left(const AmigaChipsPaula *p)
{
    return (int16_t)p->top->aud_left;
}

int16_t amigachips_paula_right(const AmigaChipsPaula *p)
{
    return (int16_t)p->top->aud_right;
}

int amigachips_paula_txd(const AmigaChipsPaula *p)
{
    return p->top->txd;
}

}
