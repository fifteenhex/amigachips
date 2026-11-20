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
#include "amigachips_models.h"

#include "Vgary5719.h"
#include "Vgary5719_pins_wrap.h"
#include "verilated.h"

#include <cstdlib>

/*
 * ...OR THE PART IN THE SOCKET. gary5719_pins.sv is the same decode
 * with the real pins around it: every output a wire with its drive
 * type, and /DTACK, /RESET and /HALT open drain rather than a pair of
 * "pull" outputs. The port names are the chip's either way, so the
 * body below is written once as a template and only the open-drain
 * reads differ -- which is the whole difference a pad layer makes to
 * a host.
 */
struct AmigaChipsGary {
    Vgary5719 *top;
    Vgary5719_pins_wrap *pins;
};

template <typename T> static void gary_init(T *t)
{
    t->clk = 0;
    t->a = 0;
    t->as_n = 1;
    t->uds_n = 1;
    t->lds_n = 1;
    t->prw = 1;
    t->bgack_n = 1;
    t->dbr_n = 1;
    t->ovr_n = 1;               /* no card overriding the decode */
    t->ovl = 1;                 /* the ROM is over address 0 at reset */
    t->xrdy = 1;
    t->exp_n = 1;               /* no expansion RAM */
    t->c1 = 0;
    t->c3 = 0;
    t->cdac_n = 1;
    t->kres_n = 1;
    t->mtr_n = 1;
    t->dkwd_n = 1;
    t->dkwe = 0;
    t->sel0_n = 1;
    t->eval();
}

template <typename T> static uint32_t gary_cycle(T *t, uint32_t addr, int rw)
{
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

    t->as_n = 1;
    t->uds_n = 1;
    t->lds_n = 1;
    t->eval();
    return sel;
}

extern "C" {

AmigaChipsGary *amigachips_gary_new(void)
{
    AmigaChipsGary *g = (AmigaChipsGary *)calloc(1, sizeof(*g));

    if (!g) {
        return NULL;
    }
    g->top = AC_NEW(Vgary5719);
    gary_init(g->top);
    return g;
}

/* The same decode through its pins: see the comment on the struct. */
AmigaChipsGary *amigachips_gary_new_pins(void)
{
    AmigaChipsGary *g = (AmigaChipsGary *)calloc(1, sizeof(*g));

    if (!g) {
        return NULL;
    }
    g->pins = AC_NEW(Vgary5719_pins_wrap);
    g->pins->host_drv = 0;
    g->pins->host_oe = 0;       /* this part has no inout at all */
    gary_init(g->pins);
    return g;
}

int amigachips_gary_is_pins(const AmigaChipsGary *g)
{
    return g->pins != NULL;
}

void amigachips_gary_free(AmigaChipsGary *g)
{
    if (!g) {
        return;
    }
    delete g->top;
    delete g->pins;
    free(g);
}

void amigachips_gary_set_ovl(AmigaChipsGary *g, int ovl)
{
    if (g->pins) {
        g->pins->ovl = ovl ? 1 : 0;
        g->pins->eval();
        return;
    }
    g->top->ovl = ovl ? 1 : 0;
    g->top->eval();
}

void amigachips_gary_set_exp(AmigaChipsGary *g, int present)
{
    if (g->pins) {
        g->pins->exp_n = present ? 0 : 1;
        g->pins->eval();
        return;
    }
    g->top->exp_n = present ? 0 : 1;        /* active low on the part */
    g->top->eval();
}

void amigachips_gary_set_ovr(AmigaChipsGary *g, int overriding)
{
    if (g->pins) {
        g->pins->ovr_n = overriding ? 0 : 1;
        g->pins->eval();
        return;
    }
    g->top->ovr_n = overriding ? 0 : 1;
    g->top->eval();
}

uint32_t amigachips_gary_decode(AmigaChipsGary *g, uint32_t addr, int rw)
{
    uint32_t sel;

    if (g->pins) {
        sel = gary_cycle(g->pins, addr, rw);
        /* /DTACK is OPEN DRAIN on the part: a level, pulled low, and
         * not a "pull" output -- which is the only thing about this
         * decode a host has to read differently through the pads. */
        if (!g->pins->dtack_n) {
            sel |= AC_GARY_DTACK;
        }
        return sel;
    }
    sel = gary_cycle(g->top, addr, rw);
    if (g->top->dtack_pull) {
        sel |= AC_GARY_DTACK;
    }
    return sel;
}

}
