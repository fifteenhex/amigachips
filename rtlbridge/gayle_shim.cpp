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
#include "amigachips_models.h"

#include "Vgayle.h"
#include "Vgayle_a600.h"
#include "Vgayle_pins_wrap.h"
#include "verilated.h"

#include <cstdlib>

/*
 * TWO PARTS, and the difference is the BUS they answer on: an
 * A1200's Gayle terminates a 68020 cycle with /DSACK and an A600's
 * terminates a 68000 one with /DTACK. Everything else -- the IDE
 * windows, the interrupt latch, the ID sequence, the credit-card
 * slot -- is the same chip, and the machine says which it has.
 */
/*
 * ...OR THE A1200'S PART IN ITS SOCKET: gayle_pins.sv, where the
 * sixteen data lines are one bidirectional bus and /DTACK and /INT2
 * are open-drain pins rather than "pull" outputs. Everything else is
 * named the same, so only the data path is written twice -- and the
 * data path is exactly where a pad layer costs a host something: the
 * chip's "I am answering" is not a signal on the package, so it has
 * to be probed off the wire.
 */
struct AmigaChipsGayle {
    Vgayle *top;
    Vgayle_a600 *a600;
    Vgayle_pins_wrap *pins;
};

#define ON(g, expr) ((g)->a600 ? ((g)->a600->expr) :    \
                     (g)->pins ? ((g)->pins->expr) : ((g)->top->expr))

/* What the chip alone is driving on a data pin: -1 if nothing.
 * See mobo_shim.cpp, which has the same problem and the reasoning. */
static int gayle_pin(Vgayle_pins_wrap *t, unsigned bit)
{
    uint32_t oe = t->host_oe, drv = t->host_drv;
    int released, pulled;

    t->host_oe = 0;
    t->eval();
    released = (t->pin_val >> bit) & 1;
    t->host_oe = 1u << bit;
    t->host_drv = 0;
    t->eval();
    pulled = (t->pin_val >> bit) & 1;
    t->host_oe = oe;
    t->host_drv = drv;
    t->eval();
    if (!released) {
        return 0;
    }
    return pulled ? 1 : -1;
}

static void gayle_set_din(AmigaChipsGayle *g, uint16_t v, int rw)
{
    if (!g->pins) {
        if (g->a600) {
            g->a600->din = v;
        } else {
            g->top->din = v;
        }
        return;
    }
    /* the CPU holds the data on the bus for a write and is off it
     * for a read, which is what the pads are there to arbitrate */
    g->pins->host_drv = rw ? 0 : v;
    g->pins->host_oe = rw ? 0 : 0xffffu;
    g->pins->eval();
}

static uint16_t gayle_dout(AmigaChipsGayle *g, int *oe)
{
    uint16_t v = 0;
    unsigned i;
    int any = 0;

    if (!g->pins) {
        if (g->a600) {
            if (oe) {
                *oe = g->a600->dout_oe;
            }
            return g->a600->dout;
        }
        if (oe) {
            *oe = g->top->dout_oe;
        }
        return g->top->dout;
    }
    for (i = 0; i < 16; i++) {
        int b = gayle_pin(g->pins, i);

        if (b >= 0) {
            any = 1;
            v = (uint16_t)(v | ((unsigned)b << i));
        }
    }
    if (oe) {
        *oe = any;
    }
    return v;
}

template <typename T> static void clk1(T *t)
{
    t->clk = 0;
    t->eval();
    t->clk = 1;
    t->eval();
}

static void step(AmigaChipsGayle *g)
{
    if (g->a600) {
        clk1(g->a600);
    } else if (g->pins) {
        clk1(g->pins);
    } else {
        clk1(g->top);
    }
}

template <typename T> static void idle_pins(T *t)
{
    t->as_n = 1;
    t->uds_n = 1;
    t->lds_n = 1;
    t->rw = 1;
    t->eval();
}

static void idle(AmigaChipsGayle *g)
{
    if (g->a600) {
        idle_pins(g->a600);
    } else if (g->pins) {
        idle_pins(g->pins);
        g->pins->ds_n = 1;
        g->pins->host_oe = 0;   /* off the bus between cycles */
        g->pins->eval();
    } else {
        idle_pins(g->top);
        g->top->ds_n = 1;
        g->top->eval();
    }
}

template <typename T> static void init(T *t)
{
    t->clk = 0;
    t->rst = 1;
    t->addr = 0;
    t->ovl = 0;
    t->a0 = 0;
    t->ide_intrq = 0;
    /* an empty slot: every status pin is active low and released */
    t->cc_cd1_n = 1;
    t->cc_cd2_n = 1;
    t->cc_bvd1_n = 1;
    t->cc_bvd2_n = 1;
    t->cc_wp_n = 1;
    t->cc_busy_n = 1;
}

extern "C" {

AmigaChipsGayle *amigachips_gayle_new(int a600)
{
    AmigaChipsGayle *g = (AmigaChipsGayle *)calloc(1, sizeof(*g));

    if (!g) {
        return NULL;
    }
    if (a600) {
        g->a600 = AC_NEW(Vgayle_a600);
        init(g->a600);
        g->a600->din = 0;
    } else {
        g->top = AC_NEW(Vgayle);
        init(g->top);
        g->top->din = 0;
        g->top->ds_n = 1;
    }
    idle(g);
    amigachips_gayle_reset(g);
    return g;
}

/*
 * The A1200's part in its socket. There is no A600 variant of this:
 * rtl/gayle has one pad layer, and which /DTACK-or-/DSACK pin the
 * package carries is the difference between the two parts -- so the
 * A600 build stays the core until that pad layer exists.
 */
AmigaChipsGayle *amigachips_gayle_new_pins(void)
{
    AmigaChipsGayle *g = (AmigaChipsGayle *)calloc(1, sizeof(*g));

    if (!g) {
        return NULL;
    }
    g->pins = AC_NEW(Vgayle_pins_wrap);
    g->pins->host_drv = 0;
    g->pins->host_oe = 0;
    init(g->pins);
    g->pins->ds_n = 1;
    idle(g);
    amigachips_gayle_reset(g);
    return g;
}

int amigachips_gayle_is_pins(const AmigaChipsGayle *g)
{
    return g->pins != NULL;
}

void amigachips_gayle_free(AmigaChipsGayle *g)
{
    if (!g) {
        return;
    }
    delete g->top;
    delete g->a600;
    delete g->pins;
    free(g);
}

void amigachips_gayle_reset(AmigaChipsGayle *g)
{
    int i;

    ON(g, rst) = 1;
    idle(g);
    for (i = 0; i < 2; i++) {
        step(g);
    }
    ON(g, rst) = 0;
    ON(g, eval());
}

void amigachips_gayle_cycle(AmigaChipsGayle *g, uint32_t addr, int rw,
                            int uds, int lds, uint16_t din,
                            AmigaChipsGayleCycle *out)
{
    ON(g, addr) = (addr >> 1) & 0x7fffff;
    ON(g, a0) = addr & 1;
    ON(g, rw) = rw ? 1 : 0;
    gayle_set_din(g, din, rw);
    ON(g, as_n) = 0;
    ON(g, uds_n) = uds ? 0 : 1;
    ON(g, lds_n) = lds ? 0 : 1;
    if (!g->a600) {
        /* the A1200's part has a separate data strobe; the A600's
         * 68000 bus has /UDS and /LDS and nothing else */
        if (g->pins) {
            g->pins->ds_n = 0;
        } else {
            g->top->ds_n = 0;
        }
    }
    ON(g, eval());

    if (out) {
        int oe = 0;

        out->dout     = gayle_dout(g, &oe);
        out->dout_oe  = oe;
        out->ide_cs1  = !ON(g, ide_cs1_n);
        out->ide_cs2  = !ON(g, ide_cs2_n);
        out->ide_reg  = ON(g, ide_reg);
        out->ide_slow = ON(g, ide_slow);
        out->iord     = !ON(g, iord_n);
        out->iowr     = !ON(g, iowr_n);
    }

    step(g);
    idle(g);
    step(g);                    /* ...and a latch that must re-arm does */
}

void amigachips_gayle_set_ovl(AmigaChipsGayle *g, int ovl)
{
    ON(g, ovl) = ovl ? 1 : 0;
    ON(g, eval());
}

uint32_t amigachips_gayle_decode(AmigaChipsGayle *g, uint32_t addr, int rw)
{
    uint32_t sel = 0;

    ON(g, addr) = (addr >> 1) & 0x7fffff;
    ON(g, a0) = addr & 1;
    ON(g, rw) = rw ? 1 : 0;
    ON(g, as_n) = 0;
    ON(g, uds_n) = 0;
    ON(g, lds_n) = 0;
    if (!g->a600) {
        if (g->pins) {
            g->pins->ds_n = 0;
        } else {
            g->top->ds_n = 0;
        }
    }
    ON(g, eval());

    if (!ON(g, rame_n)) {
        sel |= AC_GAYLE_RAM;
    }
    if (!ON(g, rome_n)) {
        sel |= AC_GAYLE_ROM;
    }
    if (!ON(g, rgae_n)) {
        sel |= AC_GAYLE_RGA;
    }
    if (!ON(g, vpa_n)) {
        sel |= AC_GAYLE_CIA;
    }
    if (!ON(g, ide_cs1_n) || !ON(g, ide_cs2_n)) {
        sel |= AC_GAYLE_IDE;
    }

    idle(g);
    return sel;
}

void amigachips_gayle_set_intrq(AmigaChipsGayle *g, int level)
{
    ON(g, ide_intrq) = level ? 1 : 0;
    ON(g, eval());
    step(g);
}

int amigachips_gayle_int2(const AmigaChipsGayle *g)
{
    if (g->pins) {
        /* an open-drain pin on a pulled-up net: low means pulling */
        return !g->pins->int2_n;
    }
    return g->a600 ? g->a600->int2_pull : g->top->int2_pull;
}

void amigachips_gayle_set_card(AmigaChipsGayle *g, int cd1_n, int cd2_n,
                               int bvd1_n, int bvd2_n, int wp_n,
                               int busy_n)
{
    ON(g, cc_cd1_n) = cd1_n ? 1 : 0;
    ON(g, cc_cd2_n) = cd2_n ? 1 : 0;
    ON(g, cc_bvd1_n) = bvd1_n ? 1 : 0;
    ON(g, cc_bvd2_n) = bvd2_n ? 1 : 0;
    ON(g, cc_wp_n) = wp_n ? 1 : 0;
    ON(g, cc_busy_n) = busy_n ? 1 : 0;
    ON(g, eval());
}

}
