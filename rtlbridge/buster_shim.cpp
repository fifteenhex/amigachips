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
#include "amigachips_models.h"

#include "Vbuster.h"
#include "Vsuperbuster.h"
#include "Vbuster_pins_wrap.h"
#include "Vsuperbuster_pins_wrap.h"
#include "verilated.h"

#include <cstdlib>

/*
 * FOUR MODELS, TWO CHIPS. The A2000's Buster and the A3000/A4000's
 * Super Buster, each as a core and as the part in the socket --
 * buster_pins.sv and superbuster_pins.sv, where /OWN and /CPUBR are
 * open-drain pins and Super Buster's /DTACK is a real tri-state
 * output rather than a value-and-enable pair.
 *
 * Every field this file touches is named the same in all four, so the
 * work is done by templates and the dispatch below picks one.
 */
struct AmigaChipsBuster {
    Vbuster *z2;
    Vsuperbuster *z3;
    Vbuster_pins_wrap *z2p;
    Vsuperbuster_pins_wrap *z3p;
};

#define BUSTER_Z2(b)   ((b)->z2 || (b)->z2p)
#define BUSTER_DO(b, f, ...)                                    \
    ((b)->z2  ? f((b)->z2,  ##__VA_ARGS__) :                    \
     (b)->z3  ? f((b)->z3,  ##__VA_ARGS__) :                    \
     (b)->z2p ? f((b)->z2p, ##__VA_ARGS__) : f((b)->z3p, ##__VA_ARGS__))

/*
 * SUPER BUSTER'S /SLAVEn IS AN INOUT ON THE PART, and that is a real
 * difference rather than a packaging one: the chip drives those lines
 * as well as reading them (it answers for the board's own slaves), so
 * on the pad layer they are in the host's pin vector and a card
 * answering is the HOST pulling one low. Everywhere else slave_n is a
 * plain input and the assignment is the obvious one.
 */
template <typename T> static void set_slave(T *t, unsigned v)
{
    t->slave_n = v & 0x7f;
}

static void set_slave(Vsuperbuster_pins_wrap *t, unsigned v)
{
    t->host_drv = 0;                    /* a card pulls low or lets go */
    t->host_oe = (~v) & 0x7f;
    t->eval();
}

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
    BUSTER_DO(b, clk1);
}

template <typename T> static void buster_init_z2(T *t)
{
    t->clk = 0;
    t->rst = 1;
    t->br_n = 0x7f;
    t->cpu_bg_n = 1;
    t->bgack_n = 1;
    t->as_n = 1;
    t->dtack_n = 1;
    set_slave(t, 0x7f);
    t->rw = 1;
    t->eval();
}

template <typename T> static void buster_init_z3(T *t)
{
    t->clk = 0;
    t->rst = 1;
    t->c7m_rise = 0;
    t->c7m_fall = 0;
    t->cdac_fall = 0;
    t->br_n = 0x7f;
    t->cpu_bg_n = 1;
    t->bgack_n = 1;
    t->as_n = 1;
    t->dtack_n = 1;
    t->fcs_n = 1;
    t->z3_cycle = 0;
    t->local_cycle = 0;
    t->cpu_master = 1;
    t->rw = 1;
    t->xrdy = 1;
    t->wait_n = 1;
    t->lock_n = 1;
    t->ciin_n = 1;
    set_slave(t, 0x7f);
    t->mt_want = 0;
    t->mtack_n = 1;
    t->xfer_done = 0;
    t->eval();
}

template <typename T> static void buster_rst(T *t, int level)
{
    t->rst = level;
    t->eval();
}

template <typename T> static int decode_z2(T *t, unsigned slave_n,
                                           int *collision)
{
    int any;

    set_slave(t, slave_n);
    t->as_n = 0;                       /* a cycle is happening */
    t->eval();
    any = t->any_slave;
    if (collision) {
        *collision = t->collision;
    }
    t->as_n = 1;
    t->eval();
    return any;
}

/*
 * SUPER BUSTER SAYS IT WITH /BERR, which is the Zorro III answer to a
 * collision -- so the cycle strobe has to be low for the chip to be
 * in a cycle at all, and the answer is read while it is.
 */
template <typename T> static int decode_z3(T *t, unsigned slave_n,
                                           int *collision)
{
    set_slave(t, slave_n);
    t->fcs_n = 0;
    t->as_n = 0;
    t->eval();
    clk1(t);
    if (collision) {
        *collision = !t->berr_n;
    }
    t->fcs_n = 1;
    t->as_n = 1;
    set_slave(t, 0x7f);
    t->eval();
    clk1(t);
    return (slave_n & 0x7f) != 0x7f;
}

template <typename T> static unsigned arbitrate1(T *t, unsigned br_n,
                                                 int cpu_bg_n, int bgack_n,
                                                 int *cpu_br_n)
{
    t->br_n = br_n & 0x7f;
    t->cpu_bg_n = cpu_bg_n ? 1 : 0;
    t->bgack_n = bgack_n ? 1 : 0;
    clk1(t);
    if (cpu_br_n) {
        *cpu_br_n = t->cpu_br_n;
    }
    return t->bg_n;
}

template <typename T> static int own1(T *t)
{
    return !t->own_n;
}

template <typename T> static int ddir1(T *t)
{
    return t->ddir;
}

extern "C" {

AmigaChipsBuster *amigachips_buster_new(int part)
{
    AmigaChipsBuster *b = (AmigaChipsBuster *)calloc(1, sizeof(*b));

    if (!b) {
        return NULL;
    }
    if (part == AC_BUSTER_Z3) {
        b->z3 = AC_NEW(Vsuperbuster);
        buster_init_z3(b->z3);
    } else {
        b->z2 = AC_NEW(Vbuster);
        buster_init_z2(b->z2);
    }
    amigachips_buster_reset(b);
    return b;
}

/*
 * ...and the same two chips in their sockets. What a host gains is
 * the drive types: /OWN and /CPUBR are open drain on both parts, and
 * on Super Buster /DTACK is a tri-state pin rather than the core's
 * value-and-enable pair -- so the pads are where "not driving" and
 * "driving a one" stop being the same thing.
 */
AmigaChipsBuster *amigachips_buster_new_pins(int part)
{
    AmigaChipsBuster *b = (AmigaChipsBuster *)calloc(1, sizeof(*b));

    if (!b) {
        return NULL;
    }
    if (part == AC_BUSTER_Z3) {
        b->z3p = AC_NEW(Vsuperbuster_pins_wrap);
        b->z3p->host_drv = 0;
        b->z3p->host_oe = 0;
        buster_init_z3(b->z3p);
    } else {
        b->z2p = AC_NEW(Vbuster_pins_wrap);
        b->z2p->host_drv = 0;
        b->z2p->host_oe = 0;
        buster_init_z2(b->z2p);
    }
    amigachips_buster_reset(b);
    return b;
}

int amigachips_buster_is_pins(const AmigaChipsBuster *b)
{
    return b->z2p || b->z3p;
}

void amigachips_buster_free(AmigaChipsBuster *b)
{
    if (!b) {
        return;
    }
    delete b->z2;
    delete b->z3;
    delete b->z2p;
    delete b->z3p;
    free(b);
}

void amigachips_buster_reset(AmigaChipsBuster *b)
{
    BUSTER_DO(b, buster_rst, 1);
    step(b);
    step(b);
    BUSTER_DO(b, buster_rst, 0);
}

int amigachips_buster_decode(AmigaChipsBuster *b, unsigned slave_n,
                             int *collision)
{
    if (b->z2) {
        return decode_z2(b->z2, slave_n, collision);
    }
    if (b->z2p) {
        return decode_z2(b->z2p, slave_n, collision);
    }
    if (b->z3) {
        return decode_z3(b->z3, slave_n, collision);
    }
    return decode_z3(b->z3p, slave_n, collision);
}

unsigned amigachips_buster_arbitrate(AmigaChipsBuster *b, unsigned br_n,
                                     int cpu_bg_n, int bgack_n,
                                     int *cpu_br_n)
{
    return BUSTER_DO(b, arbitrate1, br_n, cpu_bg_n, bgack_n, cpu_br_n);
}

int amigachips_buster_own(const AmigaChipsBuster *b)
{
    AmigaChipsBuster *bb = (AmigaChipsBuster *)b;

    return BUSTER_DO(bb, own1);
}

int amigachips_buster_ddir(const AmigaChipsBuster *b)
{
    AmigaChipsBuster *bb = (AmigaChipsBuster *)b;

    return BUSTER_DO(bb, ddir1);
}

}
