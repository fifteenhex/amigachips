/*
 * bridgette_shim.cpp - amigachips_bridgette.h over the A3000's bus
 * transceiver.
 *
 * There is no register bus here and no clock to speak of -- the one
 * clocked thing is the expansion latch -- so the wrapper is as thin
 * as a wrapper gets: set the pins for the transfer a host wants, let
 * the chip settle, and read the other side.
 *
 * WHAT THE PINS MEAN, because they are not what an emulator would
 * have chosen: XDIR and CDIR say who is the SOURCE, the enables are
 * per HALF of the 32-bit processor bus and every one of them is
 * active low. The combination is how a 16-bit expansion bus reaches
 * a 32-bit processor at all.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include "amigachips_bridgette.h"

#include "Vbridgette_8242.h"
#include "verilated.h"

#include <cstdlib>

struct AmigaChipsBridgette {
    Vbridgette_8242 *top;
};

static void idle(Vbridgette_8242 *t)
{
    t->cdir = 0;
    t->clatch_n = 1;
    t->coel_n = 1;
    t->coeh_n = 1;
    t->cbr_n = 1;
    t->cbr_dir = 0;
    t->xdir = 0;
    t->xoel_n = 1;
    t->xoeh_n = 1;
    t->xclk = 0;
    t->eval();
}

extern "C" {

AmigaChipsBridgette *amigachips_bridgette_new(void)
{
    AmigaChipsBridgette *b =
        (AmigaChipsBridgette *)calloc(1, sizeof(*b));

    if (!b) {
        return NULL;
    }
    b->top = new Vbridgette_8242;
    b->top->pd_in = 0;
    b->top->cd_in = 0;
    b->top->xd_in = 0;
    idle(b->top);
    return b;
}

void amigachips_bridgette_free(AmigaChipsBridgette *b)
{
    if (!b) {
        return;
    }
    delete b->top;
    free(b);
}

uint32_t amigachips_bridgette_xd_to_pd(AmigaChipsBridgette *b,
                                       uint16_t xd, int high, int *oe)
{
    Vbridgette_8242 *t = b->top;
    uint32_t pd;

    /*
     * THE EXPANSION LATCH IS EDGE TRIGGERED. XCLK is a clock pin and
     * not an enable, so the word has to be clocked IN before it can
     * be driven out -- which is what makes a 16-bit bus reach a
     * 32-bit one half at a time, and what XSTORED is for. A host
     * that only set the pins would read nothing at all.
     */
    t->xd_in = xd;
    t->xdir = 1;                /* the expansion bus is the source */
    t->xoel_n = high ? 1 : 0;
    t->xoeh_n = high ? 0 : 1;
    t->xclk = 0;
    t->eval();
    t->xclk = 1;
    t->eval();
    pd = t->pd_out;
    if (oe) {
        *oe = t->pd_oe;
    }
    idle(t);
    return pd;
}

uint16_t amigachips_bridgette_pd_to_xd(AmigaChipsBridgette *b,
                                       uint32_t pd, int high, int *oe)
{
    Vbridgette_8242 *t = b->top;
    uint16_t xd;

    t->pd_in = pd;
    t->xdir = 0;                /* the processor's bus is the source */
    t->xoel_n = high ? 1 : 0;
    t->xoeh_n = high ? 0 : 1;
    t->eval();
    xd = t->xd_out;
    if (oe) {
        *oe = t->xd_oe;
    }
    idle(t);
    return xd;
}

uint32_t amigachips_bridgette_chip(AmigaChipsBridgette *b, uint32_t pd,
                                   uint32_t cd, int chip_is_source,
                                   int *pd_oe, int *cd_oe)
{
    Vbridgette_8242 *t = b->top;
    uint32_t out;

    t->pd_in = pd;
    t->cd_in = cd;
    t->cdir = chip_is_source ? 1 : 0;
    t->clatch_n = 0;            /* the latch is open: a flow-through */
    t->coel_n = 0;
    t->coeh_n = 0;
    t->eval();
    out = chip_is_source ? t->pd_out : t->cd_out;
    if (pd_oe) {
        *pd_oe = t->pd_oe;
    }
    if (cd_oe) {
        *cd_oe = t->cd_oe;
    }
    idle(t);
    return out;
}

}
