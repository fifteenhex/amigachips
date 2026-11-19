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

#include "Vdenise_colortable.h"
#include "verilated.h"

#include <cstdlib>

struct AmigaChipsColorTable {
    Vdenise_colortable *top;
};

static void step(AmigaChipsColorTable *c)
{
    Vdenise_colortable *t = c->top;

    t->eval();
    t->clk = 0;
    t->eval();
    t->clk = 1;
    t->eval();
}

extern "C" {

AmigaChipsColorTable *amigachips_colortable_new(void)
{
    AmigaChipsColorTable *c =
        (AmigaChipsColorTable *)calloc(1, sizeof(*c));

    if (!c) {
        return NULL;
    }
    c->top = new Vdenise_colortable;
    c->top->clk = 0;
    c->top->rst = 1;
    c->top->we = 0;
    c->top->addr = 0;
    c->top->din = 0;
    c->top->pix_en = 0;
    c->top->index = 0;
    c->top->ham = 0;
    c->top->ham8 = 0;
    c->top->ehb = 0;
    c->top->line_start = 0;
    c->top->bank = 0;
    c->top->loct = 0;
    c->top->eval();
    amigachips_colortable_reset(c);
    return c;
}

void amigachips_colortable_free(AmigaChipsColorTable *c)
{
    if (!c) {
        return;
    }
    delete c->top;
    free(c);
}

void amigachips_colortable_reset(AmigaChipsColorTable *c)
{
    c->top->rst = 1;
    step(c);
    step(c);
    c->top->rst = 0;
    c->top->eval();
}

void amigachips_colortable_write(AmigaChipsColorTable *c, unsigned addr,
                                 uint16_t val)
{
    Vdenise_colortable *t = c->top;

    t->addr = (addr >> 1) & 0xff;
    t->we = 1;
    t->din = val;
    step(c);
    t->we = 0;
    t->eval();
}

void amigachips_colortable_set_bank(AmigaChipsColorTable *c, unsigned bank,
                                    int loct)
{
    c->top->bank = bank & 7;
    c->top->loct = loct ? 1 : 0;
    c->top->eval();
}

void amigachips_colortable_lut(AmigaChipsColorTable *c, int ehb,
                               unsigned n, uint32_t *out)
{
    Vdenise_colortable *t = c->top;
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

void amigachips_colortable_line_start(AmigaChipsColorTable *c)
{
    Vdenise_colortable *t = c->top;

    t->line_start = 1;
    t->pix_en = 0;
    step(c);
    t->line_start = 0;
    t->eval();
}

uint32_t amigachips_colortable_ham(AmigaChipsColorTable *c, unsigned index,
                                   int planes)
{
    Vdenise_colortable *t = c->top;
    uint32_t rgb;

    t->ham = 1;
    t->ham8 = planes >= 7;
    t->ehb = 0;
    t->index = index & 0xff;
    t->pix_en = 1;
    t->eval();
    rgb = t->rgb24;
    /*
     * THE HOLD REGISTER MOVES ON THE CLOCK, which is what makes a HAM
     * pixel depend on the one before it -- so the value is read
     * before the edge and the edge is what carries it to the next
     * pixel.
     */
    step(c);
    t->pix_en = 0;
    t->eval();
    return rgb;
}

}
