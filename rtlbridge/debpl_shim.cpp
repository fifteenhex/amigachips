/*
 * debpl_shim.cpp - amigachips_debpl.h over Denise's bitplane
 * shifters, built as both parts.
 *
 * TWO MODELS, ONE SHIM, exactly as the beam counters are: PLANES=6 is
 * a Denise or a Super Denise and PLANES=8 is a Lisa, and which a
 * machine has is the machine's business. The six-plane build has no
 * FMODE and no eighth shifter at all, so an OCS guest cannot reach
 * them by accident and a host does not have to pretend.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include "amigachips_debpl.h"
#include "amigachips_models.h"

#include "Vdenise_bitplanes.h"
#include "Vdenise_bitplanes_aga.h"
#include "verilated.h"

#include <cstdlib>

#define A_BPL1DAT   0x110

struct AmigaChipsDeBpl {
    Vdenise_bitplanes *ocs;
    Vdenise_bitplanes_aga *aga;
};

#define ON(d, expr) ((d)->aga ? ((d)->aga->expr) : ((d)->ocs->expr))

template <typename T> static void init(T *t)
{
    t->clk = 0;
    t->rst = 1;
    t->we = 0;
    t->addr = 0;
    t->din = 0;
    /*
     * WIDE is Lisa's pin 11, the 32-bit data path, and it is clear
     * here: this bridge hands the chip one word at a time, which is
     * what a 16-bit chip bus does and what every part before AGA
     * has. The wide fetch still works -- it is two or four writes
     * instead of one or two.
     */
    t->wide = 0;
    t->din_hi = 0;
    t->pix_en = 0;
    t->eval();
}

template <typename T> static void clk1(T *t)
{
    t->clk = 0;
    t->eval();
    t->clk = 1;
    t->eval();
}

static void step(AmigaChipsDeBpl *d)
{
    if (d->aga) {
        clk1(d->aga);
    } else {
        clk1(d->ocs);
    }
}

extern "C" {

AmigaChipsDeBpl *amigachips_debpl_new(int aga)
{
    AmigaChipsDeBpl *d = (AmigaChipsDeBpl *)calloc(1, sizeof(*d));

    if (!d) {
        return NULL;
    }
    if (aga) {
        d->aga = AC_NEW(Vdenise_bitplanes_aga);
        init(d->aga);
    } else {
        d->ocs = AC_NEW(Vdenise_bitplanes);
        init(d->ocs);
    }
    amigachips_debpl_reset(d);
    return d;
}

void amigachips_debpl_free(AmigaChipsDeBpl *d)
{
    if (!d) {
        return;
    }
    delete d->ocs;
    delete d->aga;
    free(d);
}

void amigachips_debpl_reset(AmigaChipsDeBpl *d)
{
    ON(d, rst) = 1;
    step(d);
    step(d);
    ON(d, rst) = 0;
    ON(d, eval());
}

void amigachips_debpl_write(AmigaChipsDeBpl *d, unsigned addr,
                            uint16_t val)
{
    ON(d, addr) = (addr >> 1) & 0xff;
    ON(d, we) = 1;
    ON(d, din) = val;
    step(d);
    ON(d, we) = 0;
    ON(d, eval());
}

unsigned amigachips_debpl_fetch(AmigaChipsDeBpl *d, const uint16_t *w,
                                unsigned nplanes, unsigned wpf,
                                uint8_t *idx, uint8_t *pf1, uint8_t *pf2)
{
    unsigned npix, i, p, k;

    if (!wpf) {
        wpf = 1;
    }
    npix = 16 * wpf;

    /*
     * HIGHEST PLANE FIRST AND BPL1DAT LAST, which is the order Agnus
     * writes them in and the reason BPL1DAT is the trigger: that
     * write loads every shifter at once. Writing them the other way
     * round shears the planes apart by a few pixels each.
     */
    for (p = nplanes; p-- > 0; ) {
        for (k = 0; k < wpf; k++) {
            amigachips_debpl_write(d, A_BPL1DAT + p * 2,
                                   w[p * wpf + k]);
        }
    }

    /*
     * THE ENABLE IS HELD, not pulsed. `pix_en` only gates the shift;
     * the pixel on the pins is combinational from the shifter, so a
     * host reads it and then clocks -- two evaluations a pixel rather
     * than three, which on the one block in this bridge that cannot
     * skip a clock is a quarter of the frame.
     */
    ON(d, pix_en) = 1;
    ON(d, eval());
    for (i = 0; i < npix; i++) {
        if (d->aga) {
            if (idx) {
                idx[i] = (uint8_t)d->aga->planes;
            }
            if (pf1) {
                pf1[i] = d->aga->pf1;
            }
            if (pf2) {
                pf2[i] = d->aga->pf2;
            }
            clk1(d->aga);
        } else {
            if (idx) {
                idx[i] = (uint8_t)d->ocs->planes;
            }
            if (pf1) {
                pf1[i] = d->ocs->pf1;
            }
            if (pf2) {
                pf2[i] = d->ocs->pf2;
            }
            clk1(d->ocs);
        }
    }
    ON(d, pix_en) = 0;
    ON(d, eval());
    return npix;
}

unsigned amigachips_debpl_bpu(const AmigaChipsDeBpl *d)
{
    return d->aga ? d->aga->bpu : d->ocs->bpu;
}

int amigachips_debpl_hires(const AmigaChipsDeBpl *d)
{
    return d->aga ? d->aga->hires : d->ocs->hires;
}

int amigachips_debpl_dblpf(const AmigaChipsDeBpl *d)
{
    return d->aga ? d->aga->dblpf : d->ocs->dblpf;
}

}
