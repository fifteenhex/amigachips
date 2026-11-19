/*
 * akiko_shim.cpp - amigachips_akiko.h on top of the verilated Akiko.
 *
 * The chip is rtl/akiko/akiko.sv. Two notes:
 *
 * A CYCLE IS A CLOCK. The chip's registers are written on the clock
 * edge while /AS is low, and the C2P transpose counts those edges --
 * one per word -- so a cycle here is "assert the address and /AS, take
 * the read value, clock once, release". Clocking twice would fill the
 * pixel buffer twice from one write.
 *
 * AND THE READ VALUE IS COMBINATIONAL, so it is taken BEFORE the edge:
 * after it, the port has already moved on to the next plane.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include "amigachips_akiko.h"

#include "Vakiko.h"
#include "verilated.h"

#include <cstdlib>

struct AmigaChipsAkiko {
    Vakiko *top;
};

static void step(Vakiko *t)
{
    t->clk = 0;
    t->eval();
    t->clk = 1;
    t->eval();
}

extern "C" {

AmigaChipsAkiko *amigachips_akiko_new(void)
{
    AmigaChipsAkiko *a = (AmigaChipsAkiko *)calloc(1, sizeof(*a));

    if (!a) {
        return NULL;
    }
    a->top = new Vakiko;
    a->top->clk = 0;
    a->top->rst = 1;
    a->top->as_n = 1;
    a->top->rw = 1;
    a->top->addr = 0;
    a->top->din = 0;
    /* an idle I2C bus is both lines pulled up */
    a->top->sda_in = 1;
    a->top->scl_in = 1;
    a->top->eval();
    amigachips_akiko_reset(a);
    return a;
}

void amigachips_akiko_free(AmigaChipsAkiko *a)
{
    if (!a) {
        return;
    }
    delete a->top;
    free(a);
}

void amigachips_akiko_reset(AmigaChipsAkiko *a)
{
    Vakiko *t = a->top;
    int i;

    t->rst = 1;
    t->as_n = 1;
    for (i = 0; i < 4; i++) {
        step(t);
    }
    t->rst = 0;
    t->eval();
}

uint16_t amigachips_akiko_read(AmigaChipsAkiko *a, uint32_t addr)
{
    Vakiko *t = a->top;
    uint16_t val;

    t->addr = (addr >> 1) & 0x7fffff;
    t->rw = 1;
    t->as_n = 0;
    t->eval();
    val = t->dout_oe ? t->dout : 0xffff;
    step(t);
    t->as_n = 1;
    t->eval();
    return val;
}

void amigachips_akiko_write(AmigaChipsAkiko *a, uint32_t addr, uint16_t val)
{
    Vakiko *t = a->top;

    t->addr = (addr >> 1) & 0x7fffff;
    t->rw = 0;
    t->din = val;
    t->as_n = 0;
    t->eval();
    step(t);
    t->as_n = 1;
    t->rw = 1;
    t->eval();
}

void amigachips_akiko_set_i2c(AmigaChipsAkiko *a, int sda, int scl)
{
    a->top->sda_in = sda ? 1 : 0;
    a->top->scl_in = scl ? 1 : 0;
    a->top->eval();
}

int amigachips_akiko_sda_pull(const AmigaChipsAkiko *a)
{
    return a->top->sda_pull;
}

int amigachips_akiko_scl_pull(const AmigaChipsAkiko *a)
{
    return a->top->scl_pull;
}

}
