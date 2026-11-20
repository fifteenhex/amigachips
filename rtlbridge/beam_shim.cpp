/*
 * beam_shim.cpp - amigachips_beam.h over Agnus's beam counters.
 *
 * TWO MODELS, ONE SHIM, because they are the same block built as two
 * different parts: ECS=0 is an OCS Agnus, which has no BEAMCON0 and
 * no programmable beam, and ECS=1 is a Fatter Agnus or an Alice,
 * which has both. A host asks for the one its machine has, and the
 * difference is the chip's rather than the host's -- an OCS part
 * ignores a BEAMCON0 write because the register is not there, not
 * because the host declined to pass it on.
 *
 * The pair is done with a template rather than two copies: every call
 * is the same on both classes, and Verilator gives them different
 * types only because they are different builds.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include "amigachips_beam.h"
#include "amigachips_models.h"

#include "Vagnus_beam.h"
#include "Vagnus_beam_ecs.h"
#include "verilated.h"

#include <cstdlib>

struct AmigaChipsBeam {
    Vagnus_beam *ocs;
    Vagnus_beam_ecs *ecs;
};

/* The one that exists, whichever it is. */
#define ON(b, expr) ((b)->ecs ? ((b)->ecs->expr) : ((b)->ocs->expr))

template <typename T> static void init(T *t)
{
    t->clk = 0;
    t->rst = 1;
    t->cck = 1;                 /* a level, held high: see the header */
    t->ntsc = 0;
    t->lace = 0;
    t->ersy = 0;
    t->hsy_n = 1;
    t->vsy_n = 1;
    t->lpen = 0;
    t->lp_n = 1;
    t->we = 0;
    t->addr = 0;
    t->din = 0;
    t->eval();
}

/*
 * TWO EVALUATIONS A CLOCK, NOT THREE. The usual shape here is
 * settle-low-high, and the settle is only needed when an input has
 * changed since the last call -- which for a free-running counter is
 * never. Dropping it took a frame of counting from about 7 ms to about 4.
 * The inputs that DO change (a register write, the light pen) settle
 * themselves before they clock.
 */
template <typename T> static void clk1(T *t)
{
    t->clk = 0;
    t->eval();
    t->clk = 1;
    t->eval();
}

static void step(AmigaChipsBeam *b)
{
    if (b->ecs) {
        clk1(b->ecs);
    } else {
        clk1(b->ocs);
    }
}

extern "C" {

AmigaChipsBeam *amigachips_beam_new(int ecs)
{
    AmigaChipsBeam *b = (AmigaChipsBeam *)calloc(1, sizeof(*b));

    if (!b) {
        return NULL;
    }
    if (ecs) {
        b->ecs = AC_NEW(Vagnus_beam_ecs);
        init(b->ecs);
    } else {
        b->ocs = AC_NEW(Vagnus_beam);
        init(b->ocs);
    }
    amigachips_beam_reset(b);
    return b;
}

void amigachips_beam_free(AmigaChipsBeam *b)
{
    if (!b) {
        return;
    }
    delete b->ocs;
    delete b->ecs;
    free(b);
}

void amigachips_beam_reset(AmigaChipsBeam *b)
{
    ON(b, rst) = 1;
    step(b);
    step(b);
    ON(b, rst) = 0;
    ON(b, eval());
}

void amigachips_beam_write(AmigaChipsBeam *b, unsigned addr, uint16_t val)
{
    ON(b, addr) = (addr >> 1) & 0xff;
    ON(b, we) = 1;
    ON(b, din) = val;
    step(b);
    ON(b, we) = 0;
    ON(b, eval());
}

uint16_t amigachips_beam_read(AmigaChipsBeam *b, unsigned addr)
{
    uint16_t v;

    ON(b, addr) = (addr >> 1) & 0xff;
    ON(b, eval());
    /*
     * THE READ IS COMBINATIONAL and the address is left selected for
     * no longer than the read: VPOSR's answer depends on where the
     * beam is, and the beam moves on the clock.
     */
    v = (uint16_t)ON(b, dout);
    ON(b, addr) = 0;
    ON(b, eval());
    return v;
}

void amigachips_beam_set_mode(AmigaChipsBeam *b, int ntsc, int lace,
                              int ersy, int lpen)
{
    ON(b, ntsc) = ntsc ? 1 : 0;
    ON(b, lace) = lace ? 1 : 0;
    ON(b, ersy) = ersy ? 1 : 0;
    ON(b, lpen) = lpen ? 1 : 0;
    ON(b, eval());
}

void amigachips_beam_set_lp(AmigaChipsBeam *b, int lp_n)
{
    ON(b, lp_n) = lp_n ? 1 : 0;
    ON(b, eval());
}

void amigachips_beam_run(AmigaChipsBeam *b, unsigned ccks)
{
    unsigned i;

    for (i = 0; i < ccks; i++) {
        step(b);
    }
}

unsigned amigachips_beam_vpos(const AmigaChipsBeam *b)
{
    return b->ecs ? b->ecs->vpos : b->ocs->vpos;
}

unsigned amigachips_beam_hpos(const AmigaChipsBeam *b)
{
    return b->ecs ? b->ecs->hpos : b->ocs->hpos;
}

int amigachips_beam_harddis(const AmigaChipsBeam *b)
{
    return b->ecs ? b->ecs->harddis : b->ocs->harddis;
}

int amigachips_beam_vblank(const AmigaChipsBeam *b)
{
    return b->ecs ? b->ecs->vblank : b->ocs->vblank;
}

int amigachips_beam_vblend(const AmigaChipsBeam *b)
{
    return b->ecs ? b->ecs->vblend : b->ocs->vblend;
}

int amigachips_beam_lof(const AmigaChipsBeam *b)
{
    return b->ecs ? b->ecs->lof : b->ocs->lof;
}

}
