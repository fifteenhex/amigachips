/*
 * budgie_shim.cpp - amigachips_budgie.h over the verilated Budgie.
 *
 * The chip is rtl/budgie/budgie.sv and it has NO CLOCK: every output
 * is a function of the address, the strobes and /DBR, so a query is
 * drive-and-evaluate and there is nothing to reset.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include "amigachips_budgie.h"

#include "Vbudgie.h"
#include "Vbudgie_xbus.h"
#include "Vbudgie_clocks.h"
#include "verilated.h"

#include <cstdlib>

struct AmigaChipsBudgie {
    Vbudgie *top;
    Vbudgie_xbus *xbus;         /* 32 bits onto 16 */
    Vbudgie_clocks *clocks;     /* OSC downwards */
};

extern "C" {

AmigaChipsBudgie *amigachips_budgie_new(void)
{
    AmigaChipsBudgie *b = (AmigaChipsBudgie *)calloc(1, sizeof(*b));

    if (!b) {
        return NULL;
    }
    b->top = new Vbudgie;
    b->top->a = 0;
    b->top->as_n = 1;
    b->top->bgack_n = 1;
    b->top->dbr_n = 1;          /* Alice is not using the chip bus */
    b->top->ovl = 1;            /* the ROM is over address 0 at reset */
    b->top->ras_in_n = 1;
    b->top->dra0 = 0;
    b->top->cas_in_n = 1;
    b->top->we_in_n = 1;
    b->top->siz = 0;
    b->top->a1a0 = 0;
    b->top->rw = 1;
    b->top->cpu_din = 0;
    b->top->ram_din = 0;
    b->top->eval();

    /* The bus bridge has no state either: strobes in, strobes out. */
    b->xbus = new Vbudgie_xbus;
    b->xbus->as_n = 1;
    b->xbus->ds_n = 1;
    b->xbus->rw = 1;
    b->xbus->siz = 0;
    b->xbus->a0 = 0;
    b->xbus->rga_n = 1;
    b->xbus->dbr_n = 1;
    b->xbus->cpu_din = 0;
    b->xbus->x_din = 0;
    b->xbus->eval();

    /* The clock tree does, and its clock is OSC itself. */
    b->clocks = new Vbudgie_clocks;
    b->clocks->clk = 0;
    b->clocks->rst = 1;
    b->clocks->xclken_n = 1;
    b->clocks->eval();
    amigachips_budgie_clock_reset(b);
    return b;
}

void amigachips_budgie_free(AmigaChipsBudgie *b)
{
    if (!b) {
        return;
    }
    delete b->top;
    delete b->xbus;
    delete b->clocks;
    free(b);
}

void amigachips_budgie_set_ovl(AmigaChipsBudgie *b, int ovl)
{
    b->top->ovl = ovl ? 1 : 0;
    b->top->eval();
}

uint32_t amigachips_budgie_decode(AmigaChipsBudgie *b, uint32_t addr, int rw)
{
    Vbudgie *t = b->top;
    uint32_t sel = 0;

    t->a = addr;
    t->a1a0 = addr & 3;
    t->siz = 1;                 /* one byte, which asks for one lane */
    t->rw = rw ? 1 : 0;
    t->as_n = 0;
    t->bgack_n = 1;
    t->eval();

#define PIN(bit, pin) do { if (!t->pin) { sel |= (bit); } } while (0)
    PIN(AC_BUDGIE_CHIPRAM,   chipram_n);
    PIN(AC_BUDGIE_FASTRAM,   fastram_n);
    PIN(AC_BUDGIE_ROM,       rom_n);
    PIN(AC_BUDGIE_EXTROM,    extrom_n);
    PIN(AC_BUDGIE_RGA,       rga_n);
    PIN(AC_BUDGIE_CIAA,      ciaa_n);
    PIN(AC_BUDGIE_CIAB,      ciab_n);
    PIN(AC_BUDGIE_GAYLE,     gayle_n);
    PIN(AC_BUDGIE_GAYLE_ID,  gayle_id_n);
    PIN(AC_BUDGIE_CLOCKPORT, clockport_n);
#undef PIN
    if (!t->pcmcia_mem_n || !t->pcmcia_io_n) {
        sel |= AC_BUDGIE_PCMCIA;
    }

    t->as_n = 1;
    t->eval();
    return sel;
}


void amigachips_budgie_xbus(AmigaChipsBudgie *b, int as_n, int ds_n,
                            int rw, unsigned siz, int a0, int rga_n,
                            int dbr_n, uint32_t cpu_din, uint16_t x_din,
                            AmigaChipsBudgieXBus *out)
{
    Vbudgie_xbus *x = b->xbus;

    x->as_n = as_n ? 1 : 0;
    x->ds_n = ds_n ? 1 : 0;
    x->rw = rw ? 1 : 0;
    x->siz = siz & 3;
    x->a0 = a0 ? 1 : 0;
    x->rga_n = rga_n ? 1 : 0;
    x->dbr_n = dbr_n ? 1 : 0;
    x->cpu_din = cpu_din;
    x->x_din = x_din;
    x->eval();
    out->uds_n = x->uds_n;
    out->lds_n = x->lds_n;
    out->xen_n = x->xen_n;
    out->cpu_dout = x->cpu_dout;
    out->cpu_doe = x->cpu_doe;
    out->x_dout = x->x_dout;
    out->x_doe = x->x_doe;
}

void amigachips_budgie_clock_reset(AmigaChipsBudgie *b)
{
    Vbudgie_clocks *c = b->clocks;
    int i;

    c->rst = 1;
    for (i = 0; i < 4; i++) {
        c->clk = 0;
        c->eval();
        c->clk = 1;
        c->eval();
    }
    c->rst = 0;
    c->eval();
}

/*
 * ONE OSC PERIOD. The divider chain is clocked by the oscillator, so
 * a host that wants the machine's clocks asks for them one OSC period
 * at a time -- which is also the only way to see a clock that is a
 * function of two divider bits, like CCK_4 or /CDAC.
 */
void amigachips_budgie_clock(AmigaChipsBudgie *b, int xclk_en,
                             AmigaChipsBudgieClocks *out)
{
    Vbudgie_clocks *c = b->clocks;

    c->xclken_n = xclk_en ? 0 : 1;      /* the pin is active low */
    c->clk = 0;
    c->eval();
    c->clk = 1;
    c->eval();
    out->c28m = c->c28m;
    out->cpuclk = c->cpuclk;
    out->c7m = c->c7m;
    out->cdac_n = c->cdac_n;
    out->cck = c->cck;
    out->cck_4 = c->cck_4;
    out->osc_sel = c->osc_sel;
}

}
