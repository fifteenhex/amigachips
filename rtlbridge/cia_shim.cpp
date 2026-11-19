/*
 * cia_shim.cpp - amigachips_cia.h on top of the Verilated 8520 core.
 *
 * Everything here is plumbing; the chip is rtl/cia8520/cia8520.sv. The
 * three things worth knowing:
 *
 * ONE HOST CALL IS ONE PHI2 TICK. `clk` is stepped with `phi2_en` high,
 * so the model's idea of time is the host's tick count -- and a bus
 * access is a tick with `bus_en` and `cs` high, which is what the core
 * wants: the registers whose READ has an effect (ICR clears, TOD
 * latches) act on that one pulse.
 *
 * THE PINS ARE RESOLVED HERE, not in the core. The core hands out
 * `pa_out`/`pa_oe` pairs, and a port pin reads as the driven value
 * where the chip drives and the board's level elsewhere -- the pull-ups
 * are the host's business, exactly as they are the board's.
 *
 * AND THE OUTPUTS THAT ARE OPEN COLLECTOR STAY THAT WAY: /IRQ, /PC and
 * SP come back as "pulling low", because on a real machine two CIAs and
 * the keyboard share those wires and only a host that knows who is
 * pulling can model the wired-AND.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include "amigachips_cia.h"

#include "Vcia8520.h"
#include "verilated.h"

#include <cstdlib>

struct AmigaChipsCia {
    Vcia8520 *top;
};

static void step(Vcia8520 *top)
{
    top->clk = 0;
    top->eval();
    top->clk = 1;
    top->eval();
}

/*
 * One PHI2 period: THREE CLOCKS, with the enable on the last.
 *
 * `clk` is the FPGA clock and `phi2_en` a slow enable on it, and the
 * gap between them is not decoration -- every input pin goes through
 * two free-running metastability flops before the tick-sampled one
 * (rtl/common/ac_edge.sv), so a level needs two clocks to reach the
 * flop the tick looks at. Collapsing a PHI2 period into a single clock,
 * which is the obvious thing for a host to do, makes every input pin
 * arrive THREE PHI2 PERIODS LATE: port reads return the previous
 * level, and a keyboard byte clocked at one tick per level shifts in
 * nothing at all.
 *
 * Three clocks is the minimum that keeps the synchroniser honest, and
 * it costs nothing a host will notice.
 */
static void tick1(Vcia8520 *top)
{
    top->phi2_en = 0;
    step(top);
    step(top);
    top->phi2_en = 1;
    step(top);
    top->phi2_en = 0;
    top->eval();
}

extern "C" {

AmigaChipsCia *amigachips_cia_new(void)
{
    AmigaChipsCia *c = (AmigaChipsCia *)calloc(1, sizeof(*c));
    if (!c) {
        return NULL;
    }
    c->top = new Vcia8520;
    Vcia8520 *t = c->top;

    t->clk = 0;
    t->rst = 1;
    t->phi2_en = 0;
    t->bus_en = 0;
    t->cs = 0;
    t->rw = 1;
    t->rs = 0;
    t->din = 0;
    /* Pulled-up pins, which is what an Amiga's board does to all of
     * them: the drives and the keyboard pull down. */
    t->pa_in = 0xff;
    t->pb_in = 0xff;
    t->tod_pin = 0;
    t->flag_n = 1;
    t->sp_in = 1;
    t->cnt_in = 1;
    t->eval();
    amigachips_cia_reset(c);
    return c;
}

void amigachips_cia_free(AmigaChipsCia *c)
{
    if (!c) {
        return;
    }
    delete c->top;
    free(c);
}

void amigachips_cia_reset(AmigaChipsCia *c)
{
    Vcia8520 *t = c->top;
    int i;

    t->rst = 1;
    for (i = 0; i < 4; i++) {
        tick1(t);
    }
    t->rst = 0;
    t->eval();
}

void amigachips_cia_tick(AmigaChipsCia *c, uint64_t n)
{
    Vcia8520 *t = c->top;

    while (n--) {
        tick1(t);
    }
}

uint8_t amigachips_cia_read(AmigaChipsCia *c, unsigned rs)
{
    Vcia8520 *t = c->top;
    uint8_t val;

    t->cs = 1;
    t->rw = 1;
    t->rs = rs & 0xf;
    t->eval();
    /* The chip's own two clocks of settling, then the access tick. */
    t->phi2_en = 0;
    step(t);
    step(t);
    t->bus_en = 1;
    t->phi2_en = 1;
    t->eval();
    /* The read value is combinational from the register file, so it is
     * taken BEFORE the edge -- after it, a register that clears on
     * read has already cleared. */
    val = t->dout;
    step(t);
    t->bus_en = 0;
    t->phi2_en = 0;
    t->cs = 0;
    t->eval();
    return val;
}

void amigachips_cia_write(AmigaChipsCia *c, unsigned rs, uint8_t val)
{
    Vcia8520 *t = c->top;

    t->cs = 1;
    t->rw = 0;
    t->rs = rs & 0xf;
    t->din = val;
    t->eval();
    t->phi2_en = 0;
    step(t);
    step(t);
    t->bus_en = 1;
    t->phi2_en = 1;
    t->eval();
    step(t);
    t->bus_en = 0;
    t->phi2_en = 0;
    t->cs = 0;
    t->rw = 1;
    t->eval();
}

void amigachips_cia_set_pa_in(AmigaChipsCia *c, uint8_t level)
{
    c->top->pa_in = level;
    c->top->eval();
}

void amigachips_cia_set_pb_in(AmigaChipsCia *c, uint8_t level)
{
    c->top->pb_in = level;
    c->top->eval();
}

/* The resolved pin: what the chip drives where it drives, and what the
 * board holds elsewhere. */
uint8_t amigachips_cia_pa(const AmigaChipsCia *c)
{
    const Vcia8520 *t = c->top;

    return (t->pa_out & t->pa_oe) | (t->pa_in & ~t->pa_oe);
}

uint8_t amigachips_cia_pb(const AmigaChipsCia *c)
{
    const Vcia8520 *t = c->top;

    return (t->pb_out & t->pb_oe) | (t->pb_in & ~t->pb_oe);
}

void amigachips_cia_set_flag_n(AmigaChipsCia *c, int level)
{
    c->top->flag_n = level ? 1 : 0;
    c->top->eval();
}

void amigachips_cia_set_tod(AmigaChipsCia *c, int level)
{
    c->top->tod_pin = level ? 1 : 0;
    c->top->eval();
}

void amigachips_cia_set_sp(AmigaChipsCia *c, int level)
{
    c->top->sp_in = level ? 1 : 0;
    c->top->eval();
}

void amigachips_cia_set_cnt(AmigaChipsCia *c, int level)
{
    c->top->cnt_in = level ? 1 : 0;
    c->top->eval();
}

/*
 * A byte clocked in the way a keyboard clocks one: the data bit on SP
 * and a falling-then-rising CNT per bit, MSB first.
 *
 * TWO PHI2 TICKS AT EACH LEVEL, not one. Every input pin on this chip
 * goes through a synchroniser before anything looks at it -- which is
 * what silicon does with an asynchronous pin, and what rtl/common/
 * ac_edge.sv models -- so a level that is held for a single tick is a
 * level the chip never sees. One tick per level shifts in nothing at
 * all, which is an afternoon's debugging if the host guesses here.
 */
void amigachips_cia_sp_byte(AmigaChipsCia *c, uint8_t byte)
{
    Vcia8520 *t = c->top;
    int bit;

    for (bit = 7; bit >= 0; bit--) {
        t->sp_in = (byte >> bit) & 1;
        t->cnt_in = 0;
        t->eval();
        amigachips_cia_tick(c, 2);
        t->cnt_in = 1;
        t->eval();
        amigachips_cia_tick(c, 2);
    }
    t->sp_in = 1;
    t->eval();
}

int amigachips_cia_irq_pull(const AmigaChipsCia *c)
{
    return c->top->irq_pull;
}

int amigachips_cia_pc_pull(const AmigaChipsCia *c)
{
    return c->top->pc_pull;
}

int amigachips_cia_sp_pull(const AmigaChipsCia *c)
{
    return c->top->sp_pull;
}

/* CNT as an output is push-pull in the core; "pulling" here means it is
 * driving the line low, which is the only thing a host sharing the wire
 * needs to know. */
int amigachips_cia_cnt_pull(const AmigaChipsCia *c)
{
    return c->top->cnt_oe && !c->top->cnt_out;
}

}
