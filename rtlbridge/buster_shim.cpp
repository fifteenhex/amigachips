/*
 * buster_shim.cpp - amigachips_buster.h over the two bus
 * controllers.
 *
 * TWO PARTS AND TWO DIFFERENT ANSWERS TO THE SAME QUESTION. Buster
 * has `any_slave` and `collision` as outputs of their own; Super
 * Buster folds the collision into /BERR, because that is what the
 * Zorro III specification says a controller does with it -- §3.1.2,
 * "the bus controller will generate a /BERR signal if more than one
 * slave responds to an address". So the shim drives the cycle strobe
 * each part has (/AS or /FCS) and reads the answer where that part
 * puts it.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include "amigachips_buster.h"

#include "Vbuster.h"
#include "Vsuperbuster.h"
#include "verilated.h"

#include <cstdlib>

struct AmigaChipsBuster {
    Vbuster *z2;
    Vsuperbuster *z3;
};

template <typename T> static void clk1(T *t)
{
    t->eval();
    t->clk = 0;
    t->eval();
    t->clk = 1;
    t->eval();
}

static void step(AmigaChipsBuster *b)
{
    if (b->z2) {
        clk1(b->z2);
    } else {
        clk1(b->z3);
    }
}

extern "C" {

AmigaChipsBuster *amigachips_buster_new(int part)
{
    AmigaChipsBuster *b = (AmigaChipsBuster *)calloc(1, sizeof(*b));

    if (!b) {
        return NULL;
    }
    if (part == AC_BUSTER_Z3) {
        b->z3 = new Vsuperbuster;
        b->z3->clk = 0;
        b->z3->rst = 1;
        b->z3->c7m_rise = 0;
        b->z3->c7m_fall = 0;
        b->z3->cdac_fall = 0;
        b->z3->br_n = 0x7f;
        b->z3->cpu_bg_n = 1;
        b->z3->bgack_n = 1;
        b->z3->as_n = 1;
        b->z3->dtack_n = 1;
        b->z3->fcs_n = 1;
        b->z3->z3_cycle = 0;
        b->z3->local_cycle = 0;
        b->z3->cpu_master = 1;
        b->z3->rw = 1;
        b->z3->xrdy = 1;
        b->z3->wait_n = 1;
        b->z3->lock_n = 1;
        b->z3->ciin_n = 1;
        b->z3->slave_n = 0x7f;
        b->z3->mt_want = 0;
        b->z3->mtack_n = 1;
        b->z3->xfer_done = 0;
        b->z3->eval();
    } else {
        b->z2 = new Vbuster;
        b->z2->clk = 0;
        b->z2->rst = 1;
        b->z2->br_n = 0x7f;
        b->z2->cpu_bg_n = 1;
        b->z2->bgack_n = 1;
        b->z2->as_n = 1;
        b->z2->dtack_n = 1;
        b->z2->slave_n = 0x7f;
        b->z2->rw = 1;
        b->z2->eval();
    }
    amigachips_buster_reset(b);
    return b;
}

void amigachips_buster_free(AmigaChipsBuster *b)
{
    if (!b) {
        return;
    }
    delete b->z2;
    delete b->z3;
    free(b);
}

void amigachips_buster_reset(AmigaChipsBuster *b)
{
    if (b->z2) {
        b->z2->rst = 1;
        step(b);
        step(b);
        b->z2->rst = 0;
        b->z2->eval();
    } else {
        b->z3->rst = 1;
        step(b);
        step(b);
        b->z3->rst = 0;
        b->z3->eval();
    }
}

int amigachips_buster_decode(AmigaChipsBuster *b, unsigned slave_n,
                             int *collision)
{
    int any;

    if (b->z2) {
        b->z2->slave_n = slave_n & 0x7f;
        b->z2->as_n = 0;               /* a cycle is happening */
        b->z2->eval();
        any = b->z2->any_slave;
        if (collision) {
            *collision = b->z2->collision;
        }
        b->z2->as_n = 1;
        b->z2->eval();
    } else {
        /*
         * SUPER BUSTER SAYS IT WITH /BERR, which is the Zorro III
         * answer to a collision -- so the cycle strobe has to be low
         * for the chip to be in a cycle at all, and the answer is
         * read while it is.
         */
        b->z3->slave_n = slave_n & 0x7f;
        b->z3->fcs_n = 0;
        b->z3->as_n = 0;
        b->z3->eval();
        step(b);
        any = (slave_n & 0x7f) != 0x7f;
        if (collision) {
            *collision = !b->z3->berr_n;
        }
        b->z3->fcs_n = 1;
        b->z3->as_n = 1;
        b->z3->slave_n = 0x7f;
        b->z3->eval();
        step(b);
    }
    return any;
}

unsigned amigachips_buster_arbitrate(AmigaChipsBuster *b, unsigned br_n,
                                     int cpu_bg_n, int bgack_n,
                                     int *cpu_br_n)
{
    unsigned bg;

    if (b->z2) {
        b->z2->br_n = br_n & 0x7f;
        b->z2->cpu_bg_n = cpu_bg_n ? 1 : 0;
        b->z2->bgack_n = bgack_n ? 1 : 0;
        step(b);
        bg = b->z2->bg_n;
        if (cpu_br_n) {
            *cpu_br_n = b->z2->cpu_br_n;
        }
    } else {
        b->z3->br_n = br_n & 0x7f;
        b->z3->cpu_bg_n = cpu_bg_n ? 1 : 0;
        b->z3->bgack_n = bgack_n ? 1 : 0;
        step(b);
        bg = b->z3->bg_n;
        if (cpu_br_n) {
            *cpu_br_n = b->z3->cpu_br_n;
        }
    }
    return bg;
}

int amigachips_buster_own(const AmigaChipsBuster *b)
{
    return b->z2 ? !b->z2->own_n : !b->z3->own_n;
}

int amigachips_buster_ddir(const AmigaChipsBuster *b)
{
    return b->z2 ? b->z2->ddir : b->z3->ddir;
}

}
