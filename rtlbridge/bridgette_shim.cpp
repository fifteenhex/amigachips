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
#include "amigachips_models.h"

#include "Vbridgette_8242.h"
#include "Vbridgette_8242_pins_wrap.h"
#include "Vbridgette_pins_wrap.h"
#include "Vbridgette.h"
#include "verilated.h"

#include <cstdlib>

/*
 * TWO MODULES, ONE CHIP'S WORTH OF WORK: the 8242 transceiver and
 * the A3000's strobe-making function, which is what turns a 68030's
 * SIZ and A0 into the /UDS and /LDS every custom chip was designed
 * around.
 */
/*
 * ...OR BOTH PARTS IN THEIR SOCKETS: bridgette_8242_pins.sv and
 * bridgette_pins.sv. This chip is the clearest case in the library
 * for what a pad layer IS, because the chip is nothing but pads: the
 * core's pd_in/pd_out/pd_oe triplets are one bidirectional bus on the
 * package, and so are the other two. There is no register, no clock
 * and no state beyond the expansion latch.
 *
 * EIGHTY PINS DO NOT FIT IN A WORD. PD and CD are 32 bits each and XD
 * is 16, so Verilator gives the pin vector as an array of 32-bit
 * words rather than a number, and every access goes through the
 * helpers below. (The A3000 function's 48 fit, and are read the same
 * way so there is one method and not two.)
 */
struct AmigaChipsBridgette {
    Vbridgette_8242 *top;
    Vbridgette *fn;
    Vbridgette_8242_pins_wrap *topp;
    Vbridgette_pins_wrap *fnp;
};

/* the packed pin vectors, in port order */
#define BR_PIN_PD       0       /* 32 */
#define BR_PIN_CD       32      /* 32 */
#define BR_PIN_XD       64      /* 16 */
#define BR_FN_CPUD      0       /* 32 */
#define BR_FN_CHIPD     32      /* 16 */

template <typename V> static uint32_t vec_get(const V &v, unsigned base,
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

template <typename V> static void vec_put(V &v, unsigned base, unsigned bits,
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

/*
 * The same two for a vector Verilator gave as a plain integer, which
 * is what happens under 64 bits -- the A3000 function's forty-eight.
 */
static uint32_t vec_get(const uint64_t &v, unsigned base, unsigned bits)
{
    uint64_t mask = (bits >= 64) ? ~0ull : ((1ull << bits) - 1);

    return (uint32_t)((v >> base) & mask);
}

static void vec_put(uint64_t &v, unsigned base, unsigned bits, uint32_t val)
{
    uint64_t mask = ((bits >= 64) ? ~0ull : ((1ull << bits) - 1)) << base;

    v = (v & ~mask) | (((uint64_t)val << base) & mask);
}

template <typename T> static void idle(T *t)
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
    b->fn = AC_NEW(Vbridgette);
    b->fn->as_n = 1;
    b->fn->rw = 1;
    b->fn->siz = 0;
    b->fn->a0 = 0;
    b->fn->cpu_din = 0;
    b->fn->chip_sel = 0;
    b->fn->chip_din = 0;
    b->fn->eval();

    b->top = AC_NEW(Vbridgette_8242);
    b->top->pd_in = 0;
    b->top->cd_in = 0;
    b->top->xd_in = 0;
    idle(b->top);
    return b;
}

AmigaChipsBridgette *amigachips_bridgette_new_pins(void)
{
    AmigaChipsBridgette *b =
        (AmigaChipsBridgette *)calloc(1, sizeof(*b));

    if (!b) {
        return NULL;
    }
    b->fnp = AC_NEW(Vbridgette_pins_wrap);
    b->fnp->as_n = 1;
    b->fnp->rw = 1;
    b->fnp->siz = 0;
    b->fnp->a0 = 0;
    b->fnp->chip_sel = 0;
    vec_put(b->fnp->host_drv, 0, 48, 0);
    vec_put(b->fnp->host_oe, 0, 48, 0);
    b->fnp->eval();

    b->topp = AC_NEW(Vbridgette_8242_pins_wrap);
    vec_put(b->topp->host_drv, 0, 32, 0);
    vec_put(b->topp->host_oe, 0, 32, 0);
    vec_put(b->topp->host_drv, 32, 32, 0);
    vec_put(b->topp->host_oe, 32, 32, 0);
    vec_put(b->topp->host_drv, 64, 16, 0);
    vec_put(b->topp->host_oe, 64, 16, 0);
    idle(b->topp);
    return b;
}

int amigachips_bridgette_is_pins(const AmigaChipsBridgette *b)
{
    return b->topp != NULL;
}

void amigachips_bridgette_free(AmigaChipsBridgette *b)
{
    if (!b) {
        return;
    }
    delete b->top;
    delete b->fn;
    delete b->topp;
    delete b->fnp;
    free(b);
}

uint32_t amigachips_bridgette_xd_to_pd(AmigaChipsBridgette *b,
                                       uint16_t xd, int high, int *oe)
{
    uint32_t pd;

    /*
     * THE EXPANSION LATCH IS EDGE TRIGGERED. XCLK is a clock pin and
     * not an enable, so the word has to be clocked IN before it can
     * be driven out -- which is what makes a 16-bit bus reach a
     * 32-bit one half at a time, and what XSTORED is for. A host
     * that only set the pins would read nothing at all.
     */
    if (b->topp) {
        Vbridgette_8242_pins_wrap *t = b->topp;

        vec_put(t->host_drv, BR_PIN_XD, 16, xd);
        vec_put(t->host_oe, BR_PIN_XD, 16, 0xffffu);
        vec_put(t->host_oe, BR_PIN_PD, 32, 0);  /* the chip drives PD */
        t->xdir = 1;
        t->xoel_n = high ? 1 : 0;
        t->xoeh_n = high ? 0 : 1;
        t->xclk = 0;
        t->eval();
        t->xclk = 1;
        t->eval();
        pd = vec_get(t->pin_val, BR_PIN_PD, 32);
        if (oe) {
            /* the enable is not a pin: what a board sees is the half
             * the chip was told to drive */
            *oe = high ? 2 : 1;
        }
        vec_put(t->host_oe, BR_PIN_XD, 16, 0);
        idle(t);
        return pd;
    }

    Vbridgette_8242 *t = b->top;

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
    uint16_t xd;

    if (b->topp) {
        Vbridgette_8242_pins_wrap *t = b->topp;

        vec_put(t->host_drv, BR_PIN_PD, 32, pd);
        vec_put(t->host_oe, BR_PIN_PD, 32, 0xffffffffu);
        vec_put(t->host_oe, BR_PIN_XD, 16, 0);
        t->xdir = 0;
        t->xoel_n = high ? 1 : 0;
        t->xoeh_n = high ? 0 : 1;
        t->eval();
        xd = (uint16_t)vec_get(t->pin_val, BR_PIN_XD, 16);
        if (oe) {
            *oe = 1;
        }
        vec_put(t->host_oe, BR_PIN_PD, 32, 0);
        idle(t);
        return xd;
    }

    Vbridgette_8242 *t = b->top;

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

void amigachips_bridgette_cycle(AmigaChipsBridgette *b, int rw,
                                unsigned siz, int a0, uint32_t cpu_din,
                                uint16_t chip_din, int chip_sel,
                                AmigaChipsBridgeCycle *out)
{
    if (b->fnp) {
        Vbridgette_pins_wrap *f = b->fnp;

        f->as_n = 0;
        f->rw = rw ? 1 : 0;
        f->siz = siz & 3;
        f->a0 = a0 ? 1 : 0;
        f->chip_sel = chip_sel ? 1 : 0;
        /*
         * ON THE PACKAGE THE SOURCE DRIVES AND THE CHIP ANSWERS: for
         * a read the chipset is on CHIPD and the chip puts the word
         * on CPUD; for a write it is the other way round. The core
         * takes both at once because it has four ports where the
         * part has two buses.
         */
        if (rw) {
            vec_put(f->host_drv, BR_FN_CHIPD, 16, chip_din);
            vec_put(f->host_oe, BR_FN_CHIPD, 16, 0xffffu);
            vec_put(f->host_oe, BR_FN_CPUD, 32, 0);
        } else {
            vec_put(f->host_drv, BR_FN_CPUD, 32, cpu_din);
            vec_put(f->host_oe, BR_FN_CPUD, 32, 0xffffffffu);
            vec_put(f->host_oe, BR_FN_CHIPD, 16, 0);
        }
        f->eval();
        if (out) {
            out->uds = !f->uds_n;
            out->lds = !f->lds_n;
            out->buf_en = f->buf_en;
            out->buf_dir = f->buf_dir;
            out->cpu_dout = vec_get(f->pin_val, BR_FN_CPUD, 32);
            out->chip_dout =
                (uint16_t)vec_get(f->pin_val, BR_FN_CHIPD, 16);
        }
        f->as_n = 1;
        f->chip_sel = 0;
        vec_put(f->host_oe, BR_FN_CPUD, 32, 0);
        vec_put(f->host_oe, BR_FN_CHIPD, 16, 0);
        f->eval();
        return;
    }

    Vbridgette *f = b->fn;

    f->as_n = 0;
    f->rw = rw ? 1 : 0;
    f->siz = siz & 3;
    f->a0 = a0 ? 1 : 0;
    f->cpu_din = cpu_din;
    f->chip_din = chip_din;
    f->chip_sel = chip_sel ? 1 : 0;
    f->eval();
    if (out) {
        out->uds = !f->uds_n;
        out->lds = !f->lds_n;
        out->buf_en = f->buf_en;
        out->buf_dir = f->buf_dir;
        out->cpu_dout = f->cpu_dout;
        out->chip_dout = f->chip_dout;
    }
    f->as_n = 1;
    f->chip_sel = 0;
    f->eval();
}

uint32_t amigachips_bridgette_chip(AmigaChipsBridgette *b, uint32_t pd,
                                   uint32_t cd, int chip_is_source,
                                   int *pd_oe, int *cd_oe)
{
    uint32_t out;

    if (b->topp) {
        Vbridgette_8242_pins_wrap *t = b->topp;
        unsigned src = chip_is_source ? BR_PIN_CD : BR_PIN_PD;
        unsigned dst = chip_is_source ? BR_PIN_PD : BR_PIN_CD;

        vec_put(t->host_drv, src, 32, chip_is_source ? cd : pd);
        vec_put(t->host_oe, src, 32, 0xffffffffu);
        vec_put(t->host_oe, dst, 32, 0);
        t->cdir = chip_is_source ? 1 : 0;
        t->clatch_n = 0;        /* the latch is open: a flow-through */
        t->coel_n = 0;
        t->coeh_n = 0;
        t->eval();
        out = vec_get(t->pin_val, dst, 32);
        if (pd_oe) {
            *pd_oe = chip_is_source ? 3 : 0;
        }
        if (cd_oe) {
            *cd_oe = chip_is_source ? 0 : 3;
        }
        vec_put(t->host_oe, src, 32, 0);
        idle(t);
        return out;
    }

    Vbridgette_8242 *t = b->top;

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
