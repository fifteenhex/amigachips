/*
 * agnus_shim.cpp - amigachips_agnus.h over the WHOLE of Alice.
 *
 * The chip is rtl/agnus8367/agnus_alice.sv with agnus_fat.sv and
 * agnus8367.sv under it, which is nine modules and a DRAM controller.
 * The host's side of it is three pins' worth of work:
 *
 *   * THE REGISTER BUS, which is a write a clock;
 *   * THE DRAM STROBES -- /RAS latches the row, /CAS the column, and
 *     the word address is the two of them together. A read has to be
 *     on `mem_din` when /CAS falls;
 *   * THE RGA BUS, which is every register the chip writes into
 *     Denise and Paula: the fetched bitplane and sprite words, and
 *     the copper's MOVEs.
 *
 * EIGHT MASTER CLOCKS A COLOUR CLOCK, because the memory cycle is six
 * states and has to fit inside a slot. That ratio is the whole cost
 * difference between this bridge and the block ones: they ask the
 * chip for a transaction and evaluate once a colour clock, and this
 * one drives the pins.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include "amigachips_agnus.h"

#include "Vagnus_alice.h"
#include "Vagnus_ecs_chip.h"
#include "Vagnus_fat_chip.h"
#include "verilated.h"

#include <cstdlib>

#define CLKS_PER_CCK    8

/*
 * THREE PARTS, one shim: a Fat Agnus, a Fatter (ECS) one and an
 * Alice. The pins are identical -- all three are the same package
 * with different silicon behind it -- so the host's side is the same
 * code and only the build differs.
 */
struct AmigaChipsAgnus {
    Vagnus_alice *top;
    Vagnus_ecs_chip *ecs;
    Vagnus_fat_chip *fat;
    AmigaChipsAgnusOps ops;
    int prev_ras, prev_cas;
    unsigned row;
    unsigned reads, writes;
    unsigned clks;              /* master clocks a colour clock */
};

#define ANY(a, expr) ((a)->top ? ((a)->top->expr) \
                     : (a)->ecs ? ((a)->ecs->expr) : ((a)->fat->expr))

/* One master clock, with the pins read afterwards. */
template <typename T> static void clk_pins(AmigaChipsAgnus *a, T *t, int cck)
{
    t->cck = cck;
    t->eval();
    t->clk = 0;
    t->eval();
    t->clk = 1;
    t->eval();

    /*
     * THE MEMORY IS DRAM. The row arrives with /RAS and the column
     * with /CAS, and the word address is bits 20..11 and 10..1 of
     * what the chip wanted -- see agnus_fat.sv, which splits it.
     */
    if (a->prev_ras && !t->ras_n) {
        a->row = t->dram_addr;
    }
    if (a->prev_cas && !t->cas_n) {
        uint32_t addr = (a->row << 10) | t->dram_addr;

        if (!t->dram_we_n) {
            a->ops.write16(a->ops.opaque, addr, t->mem_dout);
            a->writes++;
        } else {
            t->mem_din = a->ops.read16(a->ops.opaque, addr);
            a->reads++;
        }
    }
    a->prev_ras = t->ras_n;
    a->prev_cas = t->cas_n;

    /* ...and what the chip wrote into the rest of the chipset */
    if (t->rga_we && a->ops.rga_write) {
        a->ops.rga_write(a->ops.opaque, (unsigned)t->rga_addr << 1,
                         t->rga_data);
    }

    t->cck = 0;
    t->eval();
}

static void clk1(AmigaChipsAgnus *a, int cck)
{
    if (a->top) {
        clk_pins(a, a->top, cck);
    } else if (a->ecs) {
        clk_pins(a, a->ecs, cck);
    } else {
        clk_pins(a, a->fat, cck);
    }
}

template <typename T> static void init(T *t)
{
    t->clk = 0;
    t->rst = 1;
    t->cck = 0;
    t->ntsc = 0;
    t->lace = 0;
    t->ersy = 0;
    t->hsy_n = 1;
    t->vsy_n = 1;
    t->lpen = 0;
    t->lp_n = 1;
    t->cpu_we = 0;
    t->cpu_addr = 0;
    t->cpu_din = 0;
    t->mem_din = 0;
    t->dsk_req = 0;
    t->aud_req = 0;
    t->aud_reload = 0;
    t->cpu_req = 0;
    t->eval();
}

extern "C" {

AmigaChipsAgnus *amigachips_agnus_new(const AmigaChipsAgnusOps *ops,
                                      int part)
{
    AmigaChipsAgnus *a = (AmigaChipsAgnus *)calloc(1, sizeof(*a));

    if (!a || !ops || !ops->read16 || !ops->write16) {
        free(a);
        return NULL;
    }
    a->ops = *ops;
    a->prev_ras = 1;
    a->prev_cas = 1;
    a->clks = CLKS_PER_CCK;
    switch (part) {
    case AC_AGNUS_FAT:
        a->fat = new Vagnus_fat_chip;
        init(a->fat);
        break;
    case AC_AGNUS_ECS:
        a->ecs = new Vagnus_ecs_chip;
        init(a->ecs);
        break;
    default:
        a->top = new Vagnus_alice;
        init(a->top);
        break;
    }
    amigachips_agnus_reset(a);
    return a;
}

void amigachips_agnus_free(AmigaChipsAgnus *a)
{
    if (!a) {
        return;
    }
    delete a->top;
    delete a->ecs;
    delete a->fat;
    free(a);
}

void amigachips_agnus_reset(AmigaChipsAgnus *a)
{
    ANY(a, rst) = 1;
    clk1(a, 0);
    clk1(a, 0);
    ANY(a, rst) = 0;
    clk1(a, 0);
    a->reads = 0;
    a->writes = 0;
}

void amigachips_agnus_write(AmigaChipsAgnus *a, unsigned reg, uint16_t val)
{
    ANY(a, cpu_addr) = (reg >> 1) & 0xff;
    ANY(a, cpu_we) = 1;
    ANY(a, cpu_din) = val;
    clk1(a, 0);
    ANY(a, cpu_we) = 0;
    ANY(a, cpu_addr) = 0;
    ANY(a, eval());
}

uint16_t amigachips_agnus_read(AmigaChipsAgnus *a, unsigned reg, int *oe)
{
    uint16_t v;

    ANY(a, cpu_addr) = (reg >> 1) & 0xff;
    ANY(a, cpu_we) = 0;
    ANY(a, eval());
    v = ANY(a, dout);
    if (oe) {
        *oe = ANY(a, dout_oe);
    }
    ANY(a, cpu_addr) = 0;
    ANY(a, eval());
    return v;
}

void amigachips_agnus_set_clocks(AmigaChipsAgnus *a, unsigned clks)
{
    a->clks = clks < 2 ? 2 : clks;
}

void amigachips_agnus_run(AmigaChipsAgnus *a, unsigned ccks)
{
    unsigned h, i;

    for (h = 0; h < ccks; h++) {
        clk1(a, 1);
        for (i = 1; i < a->clks; i++) {
            clk1(a, 0);
        }
    }
}

unsigned amigachips_agnus_vpos(const AmigaChipsAgnus *a)
{
    return a->top ? a->top->vpos : a->ecs ? a->ecs->vpos : a->fat->vpos;
}

unsigned amigachips_agnus_hpos(const AmigaChipsAgnus *a)
{
    return a->top ? a->top->hpos : a->ecs ? a->ecs->hpos : a->fat->hpos;
}

unsigned amigachips_agnus_reads(const AmigaChipsAgnus *a)
{
    return a->reads;
}

unsigned amigachips_agnus_writes(const AmigaChipsAgnus *a)
{
    return a->writes;
}

}
