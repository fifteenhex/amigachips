/*
 * gary_shim.cpp - amigachips_gary.h over the verilated Gary.
 *
 * The chip is rtl/gary5719/gary5719.sv, and it is the only one in
 * this library with no state worth clocking for its answers: the
 * decode is combinational, so a query is "drive the pins, evaluate,
 * read the selects". The clock is still toggled, because the part has
 * one and the latched outputs (the floppy motor, /HALT) follow it.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include "amigachips_gary.h"

#include "Vgary5719.h"
#include "verilated.h"

#include <cstdlib>

struct AmigaChipsGary {
    Vgary5719 *top;
};

extern "C" {

AmigaChipsGary *amigachips_gary_new(void)
{
    AmigaChipsGary *g = (AmigaChipsGary *)calloc(1, sizeof(*g));

    if (!g) {
        return NULL;
    }
    g->top = new Vgary5719;
    g->top->clk = 0;
    g->top->a = 0;
    g->top->as_n = 1;
    g->top->uds_n = 1;
    g->top->lds_n = 1;
    g->top->prw = 1;
    g->top->bgack_n = 1;
    g->top->dbr_n = 1;
    g->top->ovr_n = 1;          /* no card overriding the decode */
    g->top->ovl = 1;            /* the ROM is over address 0 at reset */
    g->top->xrdy = 1;
    g->top->exp_n = 1;          /* no expansion RAM */
    g->top->c1 = 0;
    g->top->c3 = 0;
    g->top->cdac_n = 1;
    g->top->kres_n = 1;
    g->top->mtr_n = 1;
    g->top->dkwd_n = 1;
    g->top->dkwe = 0;
    g->top->sel0_n = 1;
    g->top->eval();
    return g;
}

void amigachips_gary_free(AmigaChipsGary *g)
{
    if (!g) {
        return;
    }
    delete g->top;
    free(g);
}

void amigachips_gary_set_ovl(AmigaChipsGary *g, int ovl)
{
    g->top->ovl = ovl ? 1 : 0;
    g->top->eval();
}

void amigachips_gary_set_exp(AmigaChipsGary *g, int present)
{
    g->top->exp_n = present ? 0 : 1;        /* active low on the part */
    g->top->eval();
}

void amigachips_gary_set_ovr(AmigaChipsGary *g, int overriding)
{
    g->top->ovr_n = overriding ? 0 : 1;
    g->top->eval();
}

uint32_t amigachips_gary_decode(AmigaChipsGary *g, uint32_t addr, int rw)
{
    Vgary5719 *t = g->top;
    uint32_t sel = 0;

    /* SEVEN ADDRESS PINS: A23..A17, and nothing below them. */
    t->a = (addr >> 17) & 0x7f;
    t->as_n = 0;
    t->uds_n = 0;
    t->lds_n = 0;
    t->prw = rw ? 1 : 0;
    t->eval();
    t->clk = 0;
    t->eval();
    t->clk = 1;
    t->eval();

    if (!t->rame_n) {
        sel |= AC_GARY_RAM;
    }
    if (!t->rome_n) {
        sel |= AC_GARY_ROM;
    }
    if (!t->rgae_n) {
        sel |= AC_GARY_RGA;
    }
    if (!t->vpa_n) {
        sel |= AC_GARY_CIA;
    }
    if (!t->rtcr_n) {
        sel |= AC_GARY_RTCR;
    }
    if (!t->rtcw_n) {
        sel |= AC_GARY_RTCW;
    }
    if (!t->bls_n) {
        sel |= AC_GARY_BLS;
    }
    if (t->dtack_pull) {
        sel |= AC_GARY_DTACK;
    }

    t->as_n = 1;
    t->uds_n = 1;
    t->lds_n = 1;
    t->eval();
    return sel;
}

}
