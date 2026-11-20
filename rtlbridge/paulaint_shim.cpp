/*
 * paulaint_shim.cpp - amigachips_paulaint.h on top of the verilated
 * interrupt controller.
 *
 * The chip is rtl/paula8364/paula_int.sv. One thing here is the
 * wrapper's: WHAT A CLOCK IS.
 *
 * This block has no counters -- it is masks, a priority encoder and a
 * set of flip-flops -- so it does not need a timebase, only enough
 * edges to settle. A host event is therefore one clock: a register
 * write takes effect on it, a pulsed source is high across exactly one
 * of them, and a level is just a level. That is also what the real
 * chip does with a colour clock; it simply has one all the time.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include "amigachips_paulaint.h"
#include "amigachips_models.h"

#include "Vpaula_int.h"
#include "verilated.h"

#include <cstdlib>

struct AmigaChipsPaulaInt {
    Vpaula_int *top;
};

static void step(Vpaula_int *t)
{
    t->clk = 0;
    t->eval();
    t->clk = 1;
    t->eval();
}

extern "C" {

AmigaChipsPaulaInt *amigachips_paulaint_new(void)
{
    AmigaChipsPaulaInt *p =
        (AmigaChipsPaulaInt *)calloc(1, sizeof(*p));

    if (!p) {
        return NULL;
    }
    p->top = AC_NEW(Vpaula_int);
    p->top->clk = 0;
    p->top->rst = 1;
    p->top->we = 0;
    p->top->addr = 0;
    p->top->din = 0;
    p->top->int2 = 0;
    p->top->int3 = 0;
    p->top->int6 = 0;
    p->top->vbl = 0;
    p->top->tbe = 0;
    p->top->rbf = 0;
    p->top->dskblk = 0;
    p->top->dsksyn = 0;
    p->top->aud = 0;
    p->top->eval();
    amigachips_paulaint_reset(p);
    return p;
}

void amigachips_paulaint_free(AmigaChipsPaulaInt *p)
{
    if (!p) {
        return;
    }
    delete p->top;
    free(p);
}

void amigachips_paulaint_reset(AmigaChipsPaulaInt *p)
{
    Vpaula_int *t = p->top;
    int i;

    t->rst = 1;
    for (i = 0; i < 2; i++) {
        step(t);
    }
    t->rst = 0;
    t->eval();
}

uint16_t amigachips_paulaint_read(AmigaChipsPaulaInt *p, unsigned addr)
{
    Vpaula_int *t = p->top;
    uint16_t val;

    t->we = 0;
    t->addr = (addr >> 1) & 0xff;
    t->eval();
    /* combinational: the value is there without a clock */
    val = t->dout_oe ? t->dout : 0;
    return val;
}

void amigachips_paulaint_write(AmigaChipsPaulaInt *p, unsigned addr,
                               uint16_t val)
{
    Vpaula_int *t = p->top;

    t->we = 1;
    t->addr = (addr >> 1) & 0xff;
    t->din = val;
    t->eval();
    step(t);
    t->we = 0;
    t->eval();
    /* THE PINS ARE REGISTERED, so the encoder's answer is a clock
     * behind the register it answers for. A host that writes and reads
     * /IPL in the same breath reads the previous interrupt. */
    step(t);
}

void amigachips_paulaint_set_levels(AmigaChipsPaulaInt *p,
                                    int int2, int int3, int int6)
{
    Vpaula_int *t = p->top;

    t->int2 = int2 ? 1 : 0;
    t->int3 = int3 ? 1 : 0;
    t->int6 = int6 ? 1 : 0;
    t->eval();
    step(t);
    step(t);                    /* ...and the pins settle */
}

void amigachips_paulaint_pulse(AmigaChipsPaulaInt *p, uint16_t mask)
{
    Vpaula_int *t = p->top;

    t->vbl    = (mask & AC_PAULAINT_VBL)    ? 1 : 0;
    t->tbe    = (mask & AC_PAULAINT_TBE)    ? 1 : 0;
    t->rbf    = (mask & AC_PAULAINT_RBF)    ? 1 : 0;
    t->dskblk = (mask & AC_PAULAINT_DSKBLK) ? 1 : 0;
    t->dsksyn = (mask & AC_PAULAINT_DSKSYN) ? 1 : 0;
    t->aud    = (mask >> 5) & 0xf;
    t->eval();
    step(t);
    /* ONE clock, and then down again: these are events, and a source
     * left high sets the bit back the moment software clears it. */
    t->vbl = t->tbe = t->rbf = t->dskblk = t->dsksyn = 0;
    t->aud = 0;
    t->eval();
    step(t);                    /* ...and the pins settle */
}

int amigachips_paulaint_ipl(const AmigaChipsPaulaInt *p)
{
    /* three pins, active low */
    return (~p->top->ipl_n) & 7;
}

int amigachips_paulaint_aud_pending(const AmigaChipsPaulaInt *p)
{
    return p->top->aud_pending;
}

int amigachips_paulaint_rbf(const AmigaChipsPaulaInt *p)
{
    return p->top->rbf_mirror;
}

}
