/*
 * gayle_shim.cpp - amigachips_gayle.h on top of the verilated Gayle.
 *
 * The chip is rtl/gayle/gayle.sv. Two wrapper decisions:
 *
 * A CYCLE IS ASSERT, SAMPLE, CLOCK, RELEASE, CLOCK. The registers are
 * written on the clock edge while /AS is low and the read value is
 * combinational, so it is taken BEFORE the edge. The release and the
 * second clock are not decoration: the ID counter and the interrupt
 * latch must not see the address again, and the interrupt that is
 * still asserted when software clears it has to come back -- which on
 * this chip takes the clock after the clearing one, exactly as it does
 * on the real part.
 *
 * AND THE DATA PHASE IS PART OF IT. /DS gates the I/O strobes, so a
 * cycle driven with it still high asserts a chip select and no strobe,
 * which from the drive's side is nothing happening at all.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include "amigachips_gayle.h"

#include "Vgayle.h"
#include "verilated.h"

#include <cstdlib>

struct AmigaChipsGayle {
    Vgayle *top;
};

static void step(Vgayle *t)
{
    t->clk = 0;
    t->eval();
    t->clk = 1;
    t->eval();
}

static void idle(Vgayle *t)
{
    t->as_n = 1;
    t->uds_n = 1;
    t->lds_n = 1;
    t->ds_n = 1;
    t->rw = 1;
    t->eval();
}

extern "C" {

AmigaChipsGayle *amigachips_gayle_new(void)
{
    AmigaChipsGayle *g = (AmigaChipsGayle *)calloc(1, sizeof(*g));

    if (!g) {
        return NULL;
    }
    g->top = new Vgayle;
    g->top->clk = 0;
    g->top->rst = 1;
    g->top->addr = 0;
    g->top->din = 0;
    g->top->ovl = 0;
    g->top->a0 = 0;
    g->top->ide_intrq = 0;
    /* an empty slot: every status pin is active low and released */
    g->top->cc_cd1_n = 1;
    g->top->cc_cd2_n = 1;
    g->top->cc_bvd1_n = 1;
    g->top->cc_bvd2_n = 1;
    g->top->cc_wp_n = 1;
    g->top->cc_busy_n = 1;
    idle(g->top);
    amigachips_gayle_reset(g);
    return g;
}

void amigachips_gayle_free(AmigaChipsGayle *g)
{
    if (!g) {
        return;
    }
    delete g->top;
    free(g);
}

void amigachips_gayle_reset(AmigaChipsGayle *g)
{
    Vgayle *t = g->top;
    int i;

    t->rst = 1;
    idle(t);
    for (i = 0; i < 2; i++) {
        step(t);
    }
    t->rst = 0;
    t->eval();
}

void amigachips_gayle_cycle(AmigaChipsGayle *g, uint32_t addr, int rw,
                            int uds, int lds, uint16_t din,
                            AmigaChipsGayleCycle *out)
{
    Vgayle *t = g->top;

    t->addr = (addr >> 1) & 0x7fffff;
    t->a0 = addr & 1;
    t->rw = rw ? 1 : 0;
    t->din = din;
    t->as_n = 0;
    t->uds_n = uds ? 0 : 1;
    t->lds_n = lds ? 0 : 1;
    t->ds_n = 0;                /* the data phase: the strobes need it */
    t->eval();

    if (out) {
        out->dout     = t->dout;
        out->dout_oe  = t->dout_oe;
        out->ide_cs1  = !t->ide_cs1_n;
        out->ide_cs2  = !t->ide_cs2_n;
        out->ide_reg  = t->ide_reg;
        out->ide_slow = t->ide_slow;
        out->iord     = !t->iord_n;
        out->iowr     = !t->iowr_n;
    }

    step(t);
    idle(t);
    step(t);                    /* ...and a latch that must re-arm does */
}

void amigachips_gayle_set_ovl(AmigaChipsGayle *g, int ovl)
{
    g->top->ovl = ovl ? 1 : 0;
    g->top->eval();
}

uint32_t amigachips_gayle_decode(AmigaChipsGayle *g, uint32_t addr, int rw)
{
    Vgayle *t = g->top;
    uint32_t sel = 0;

    t->addr = (addr >> 1) & 0x7fffff;
    t->a0 = addr & 1;
    t->rw = rw ? 1 : 0;
    t->as_n = 0;
    t->uds_n = 0;
    t->lds_n = 0;
    t->ds_n = 0;
    t->eval();

    if (!t->rame_n) {
        sel |= AC_GAYLE_RAM;
    }
    if (!t->rome_n) {
        sel |= AC_GAYLE_ROM;
    }
    if (!t->rgae_n) {
        sel |= AC_GAYLE_RGA;
    }
    if (!t->vpa_n) {
        sel |= AC_GAYLE_CIA;
    }
    if (!t->ide_cs1_n || !t->ide_cs2_n) {
        sel |= AC_GAYLE_IDE;
    }

    idle(t);
    return sel;
}

void amigachips_gayle_set_intrq(AmigaChipsGayle *g, int level)
{
    Vgayle *t = g->top;

    t->ide_intrq = level ? 1 : 0;
    t->eval();
    step(t);
}

int amigachips_gayle_int2(const AmigaChipsGayle *g)
{
    return g->top->int2_pull;
}

void amigachips_gayle_set_card(AmigaChipsGayle *g, int cd1_n, int cd2_n,
                               int bvd1_n, int bvd2_n, int wp_n,
                               int busy_n)
{
    Vgayle *t = g->top;

    t->cc_cd1_n = cd1_n ? 1 : 0;
    t->cc_cd2_n = cd2_n ? 1 : 0;
    t->cc_bvd1_n = bvd1_n ? 1 : 0;
    t->cc_bvd2_n = bvd2_n ? 1 : 0;
    t->cc_wp_n = wp_n ? 1 : 0;
    t->cc_busy_n = busy_n ? 1 : 0;
    t->eval();
}

}
