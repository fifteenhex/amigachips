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
#include "amigachips_models.h"

#include "Vbudgie.h"
#include "Vbudgie_xbus.h"
#include "Vbudgie_clocks.h"
#include "Vbudgie_pins_wrap.h"
#include "verilated.h"

#include <cstdlib>

/*
 * ...OR THE WHOLE PART IN ITS SOCKET: budgie_pins.sv, which is the
 * three jobs above on ONE package -- and that is not a repackaging,
 * it changes what the host has to supply. The decode's /RGA is an
 * OUTPUT there and feeds the bus bridge inside the chip, so a host
 * drives an ADDRESS and the chip decides whether the cycle is the
 * chipset's; the core's bus bridge has to be told. The three buses
 * are bidirectional (D and DRD are 32 bits each, XD is 16, which is
 * eighty pins and does not fit in a word) and OSC is the clock pin.
 */
struct AmigaChipsBudgie {
    Vbudgie *top;
    Vbudgie_xbus *xbus;         /* 32 bits onto 16 */
    Vbudgie_clocks *clocks;     /* OSC downwards */
    Vbudgie_pins_wrap *pins;    /* ...or all three at once */
};

/* the packed pin vector, in port order: D(0:31), DRD(0:31), XD(0:15) */
#define BG_PIN_D        0
#define BG_PIN_DRD      32
#define BG_PIN_XD       64

template <typename V> static uint32_t bg_get(const V &v, unsigned base,
                                             unsigned bits)
{
    uint32_t out = 0;
    unsigned i;

    for (i = 0; i < bits; i++) {
        unsigned b = base + i;

        if ((v[b >> 5] >> (b & 31)) & 1) {
            out |= 1u << i;
        }
    }
    return out;
}

template <typename V> static void bg_put(V &v, unsigned base, unsigned bits,
                                         uint32_t val)
{
    unsigned i;

    for (i = 0; i < bits; i++) {
        unsigned b = base + i;

        if ((val >> i) & 1) {
            v[b >> 5] |= 1u << (b & 31);
        } else {
            v[b >> 5] &= ~(1u << (b & 31));
        }
    }
}

/* The decode is the same port names on both, so it is written once. */
template <typename T> static uint32_t budgie_decode1(T *t, uint32_t addr,
                                                     int rw)
{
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

extern "C" {

AmigaChipsBudgie *amigachips_budgie_new(void)
{
    AmigaChipsBudgie *b = (AmigaChipsBudgie *)calloc(1, sizeof(*b));

    if (!b) {
        return NULL;
    }
    b->top = AC_NEW(Vbudgie);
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
    b->xbus = AC_NEW(Vbudgie_xbus);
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
    b->clocks = AC_NEW(Vbudgie_clocks);
    b->clocks->clk = 0;
    b->clocks->rst = 1;
    b->clocks->xclken_n = 1;
    b->clocks->eval();
    amigachips_budgie_clock_reset(b);
    return b;
}

AmigaChipsBudgie *amigachips_budgie_new_pins(void)
{
    AmigaChipsBudgie *b = (AmigaChipsBudgie *)calloc(1, sizeof(*b));

    if (!b) {
        return NULL;
    }
    b->pins = AC_NEW(Vbudgie_pins_wrap);
    bg_put(b->pins->host_drv, 0, 80, 0);
    bg_put(b->pins->host_oe, 0, 80, 0);
    b->pins->osc = 0;
    b->pins->rst = 1;
    b->pins->a = 0;
    b->pins->as_n = 1;
    b->pins->ds_n = 1;
    b->pins->bgack_n = 1;
    b->pins->dbr_n = 1;
    b->pins->ovl = 1;
    b->pins->ras_in_n = 1;
    b->pins->dra0 = 0;
    b->pins->cas_in_n = 1;
    b->pins->we_in_n = 1;
    b->pins->siz = 0;
    b->pins->a1a0 = 0;
    b->pins->rw = 1;
    b->pins->xclk = 0;
    b->pins->xclken_n = 1;
    b->pins->eval();
    amigachips_budgie_clock_reset(b);
    return b;
}

int amigachips_budgie_is_pins(const AmigaChipsBudgie *b)
{
    return b->pins != NULL;
}

void amigachips_budgie_free(AmigaChipsBudgie *b)
{
    if (!b) {
        return;
    }
    delete b->top;
    delete b->xbus;
    delete b->clocks;
    delete b->pins;
    free(b);
}

void amigachips_budgie_set_ovl(AmigaChipsBudgie *b, int ovl)
{
    if (b->pins) {
        b->pins->ovl = ovl ? 1 : 0;
        b->pins->eval();
        return;
    }
    b->top->ovl = ovl ? 1 : 0;
    b->top->eval();
}


uint32_t amigachips_budgie_decode(AmigaChipsBudgie *b, uint32_t addr, int rw)
{
    return b->pins ? budgie_decode1(b->pins, addr, rw)
                   : budgie_decode1(b->top, addr, rw);
}


void amigachips_budgie_xbus(AmigaChipsBudgie *b, int as_n, int ds_n,
                            int rw, unsigned siz, int a0, int rga_n,
                            int dbr_n, uint32_t cpu_din, uint16_t x_din,
                            AmigaChipsBudgieXBus *out)
{
    if (b->pins) {
        Vbudgie_pins_wrap *t = b->pins;

        /*
         * /RGA IS AN OUTPUT ON THE PART, so the host cannot say "this
         * cycle is the chipset's" -- it says WHERE, and the chip
         * decides. $DFFxxx is the custom chips' on an A1200.
         */
        t->a = rga_n ? 0x00000000u : 0x00dff000u;
        t->as_n = as_n ? 1 : 0;
        t->ds_n = ds_n ? 1 : 0;
        t->rw = rw ? 1 : 0;
        t->siz = siz & 3;
        t->a1a0 = a0 ? 1 : 0;
        t->dbr_n = dbr_n ? 1 : 0;
        t->ovl = 0;
        if (rw) {
            /* a read: the chipset drives XD and the chip answers on D */
            bg_put(t->host_drv, BG_PIN_XD, 16, x_din);
            bg_put(t->host_oe, BG_PIN_XD, 16, 0xffffu);
            bg_put(t->host_oe, BG_PIN_D, 32, 0);
        } else {
            bg_put(t->host_drv, BG_PIN_D, 32, cpu_din);
            bg_put(t->host_oe, BG_PIN_D, 32, 0xffffffffu);
            bg_put(t->host_oe, BG_PIN_XD, 16, 0);
        }
        t->eval();
        out->uds_n = t->uds_n;
        out->lds_n = t->lds_n;
        out->xen_n = t->xen_n;
        out->cpu_dout = bg_get(t->pin_val, BG_PIN_D, 32);
        out->cpu_doe = rw && !t->xen_n;
        out->x_dout = (uint16_t)bg_get(t->pin_val, BG_PIN_XD, 16);
        out->x_doe = !rw && !t->xen_n;
        bg_put(t->host_oe, BG_PIN_D, 32, 0);
        bg_put(t->host_oe, BG_PIN_XD, 16, 0);
        t->as_n = 1;
        t->ds_n = 1;
        t->eval();
        return;
    }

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
    int i;

    if (b->pins) {
        b->pins->rst = 1;
        for (i = 0; i < 4; i++) {
            b->pins->osc = 0;
            b->pins->eval();
            b->pins->osc = 1;
            b->pins->eval();
        }
        b->pins->rst = 0;
        b->pins->eval();
        return;
    }

    Vbudgie_clocks *c = b->clocks;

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
    if (b->pins) {
        Vbudgie_pins_wrap *t = b->pins;

        t->xclken_n = xclk_en ? 0 : 1;
        t->osc = 0;
        t->eval();
        t->osc = 1;
        t->eval();
        out->c28m = t->c28m;
        out->cpuclk = t->cpuclk;
        out->c7m = t->c7m;
        out->cdac_n = t->cdac_n;
        out->cck = t->cck;
        out->cck_4 = t->cck_4;
        out->osc_sel = t->osc_sel;
        return;
    }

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
