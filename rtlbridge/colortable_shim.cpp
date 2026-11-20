/*
 * colortable_shim.cpp - amigachips_colortable.h over Denise's colour
 * table, built as AGA.
 *
 * The chip is rtl/denise8362/denise_colortable.sv. The wrapper's one
 * decision is WHICH QUESTION TO ASK IT, and the answer is different
 * for the two kinds of mode it implements:
 *
 *   * a normal or half-brite pixel is a function of its index, so the
 *     table can be read out once and used many times -- 64 or 256
 *     evaluations a line instead of one a pixel;
 *   * a hold-and-modify pixel is a function of the pixel before it,
 *     so there is nothing to read out: the indices have to go through
 *     the chip in order.
 *
 * Reading the table out uses `pix_en` with an index and takes the
 * RGB, which is the chip's own path and not a back door: the colour
 * for an index is what that path produces.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include "amigachips_colortable.h"
#include "amigachips_models.h"

#include "Vdenise_colortable.h"
#include "Vdenise_colortable_ocs.h"
#include "verilated.h"

#include <cstdlib>

/*
 * TWO PARTS, not one built as the superset. A Lisa has 256 registers
 * of 24 bits, the LOCT half-writes and the BPLCON3 bank; a Denise or
 * a Super Denise has 32 of twelve and none of the rest. Building the
 * AGA one for every machine worked -- an OCS guest never writes
 * BPLCON3 -- but it also meant an OCS guest that DID write it got
 * AGA behaviour out of a chip that has not got the registers, and
 * the machine knows which part it has.
 */
struct AmigaChipsColorTable {
    Vdenise_colortable *top;
    Vdenise_colortable_ocs *ocs;
};

#define ON(c, expr) ((c)->ocs ? ((c)->ocs->expr) : ((c)->top->expr))

template <typename T> static void clk1(T *t)
{
    t->eval();
    t->clk = 0;
    t->eval();
    t->clk = 1;
    t->eval();
}

static void step(AmigaChipsColorTable *c)
{
    if (c->ocs) {
        clk1(c->ocs);
    } else {
        clk1(c->top);
    }
}

template <typename T> static void init(T *t)
{
    t->clk = 0;
    t->rst = 1;
    t->we = 0;
    t->addr = 0;
    t->din = 0;
    t->pix_en = 0;
    t->index = 0;
    t->ham = 0;
    t->ham8 = 0;
    t->ehb = 0;
    t->line_start = 0;
    t->bank = 0;
    t->loct = 0;
    t->eval();
}

template <typename T> static void lut(T *t, int ehb, unsigned n,
                                      uint32_t *out)
{
    unsigned i;

    t->ham = 0;
    t->ham8 = 0;
    t->ehb = ehb ? 1 : 0;
    t->pix_en = 1;
    for (i = 0; i < n; i++) {
        t->index = i & 0xff;
        t->eval();
        out[i] = t->rgb24;
    }
    t->pix_en = 0;
    t->eval();
}

extern "C" {

AmigaChipsColorTable *amigachips_colortable_new(int aga)
{
    AmigaChipsColorTable *c =
        (AmigaChipsColorTable *)calloc(1, sizeof(*c));

    if (!c) {
        return NULL;
    }
    if (aga) {
        c->top = AC_NEW(Vdenise_colortable);
        init(c->top);
    } else {
        c->ocs = AC_NEW(Vdenise_colortable_ocs);
        init(c->ocs);
    }
    amigachips_colortable_reset(c);
    return c;
}

void amigachips_colortable_free(AmigaChipsColorTable *c)
{
    if (!c) {
        return;
    }
    delete c->top;
    delete c->ocs;
    free(c);
}

void amigachips_colortable_reset(AmigaChipsColorTable *c)
{
    ON(c, rst) = 1;
    step(c);
    step(c);
    ON(c, rst) = 0;
    ON(c, eval());
}

void amigachips_colortable_write(AmigaChipsColorTable *c, unsigned addr,
                                 uint16_t val)
{
    ON(c, addr) = (addr >> 1) & 0xff;
    ON(c, we) = 1;
    ON(c, din) = val;
    step(c);
    ON(c, we) = 0;
    ON(c, eval());
}

void amigachips_colortable_set_bank(AmigaChipsColorTable *c, unsigned bank,
                                    int loct)
{
    ON(c, bank) = bank & 7;
    ON(c, loct) = loct ? 1 : 0;
    ON(c, eval());
}

void amigachips_colortable_lut(AmigaChipsColorTable *c, int ehb,
                               unsigned n, uint32_t *out)
{
    if (c->ocs) {
        lut(c->ocs, ehb, n, out);
    } else {
        lut(c->top, ehb, n, out);
    }
}

void amigachips_colortable_line_start(AmigaChipsColorTable *c)
{
    ON(c, line_start) = 1;
    ON(c, pix_en) = 0;
    step(c);
    ON(c, line_start) = 0;
    ON(c, eval());
}

uint32_t amigachips_colortable_ham(AmigaChipsColorTable *c, unsigned index,
                                   int planes)
{
    uint32_t rgb;

    ON(c, ham) = 1;
    ON(c, ham8) = planes >= 7;
    ON(c, ehb) = 0;
    ON(c, index) = index & 0xff;
    ON(c, pix_en) = 1;
    ON(c, eval());
    rgb = ON(c, rgb24);
    /*
     * THE HOLD REGISTER MOVES ON THE CLOCK, which is what makes a HAM
     * pixel depend on the one before it -- so the value is read
     * before the edge and the edge is what carries it to the next
     * pixel.
     */
    step(c);
    ON(c, pix_en) = 0;
    ON(c, eval());
    return rgb;
}

}
