/*
 * cia_shim.cpp - amigachips_cia.h on top of the Verilated 8520, either
 * as the core or as the DIP-40 part.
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
 * ---- AND THE SAME API OVER THE PADS -------------------------------
 *
 * amigachips_cia_new_pins() builds the other model: cia8520_pins.sv,
 * which is the part in a socket, with cia8520_bus.sv under it. Then
 * none of the three paragraphs above applies, and that is the point of
 * having it:
 *
 *   * there is no phi2_en and no bus_en -- the shim makes an E CLOCK
 *     and the chip finds its own edges in it, so a host access is a
 *     6800-style cycle (/CS low across E high, write taken at the
 *     fall) rather than a function call with an enable;
 *   * the pads resolve the pins, not this file. The host DRIVES the
 *     lines a board drives and RELEASES the rest, and a released line
 *     reads high because the generated wrapper makes every pin a
 *     pulled-up net;
 *   * so the open-collector pins are read as levels and converted back
 *     to "who is pulling", which is the one place the pad path has
 *     LESS information than the core path: if the host is itself
 *     pulling SP low it cannot see whether the chip is too.
 *
 * It costs about 4x the clocks of the core path per access, measured,
 * which is why it is a second constructor and not the only one.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include "amigachips_cia.h"
#include "amigachips_models.h"

#include "Vcia8520.h"
#include "Vcia8520_pins_wrap.h"
#include "verilated.h"

#include <cstdlib>

/*
 * THE PIN VECTOR'S LAYOUT, which is the pad layer's inout ports in
 * declaration order -- mkpinwrap.py packs them that way and this is
 * the only place in the library that has to agree with it.
 */
#define PIN_D       0           /* pins 33..26  D0..D7   */
#define PIN_PA      8           /* pins 2..9    PA0..PA7 */
#define PIN_PB      16          /* pins 10..17  PB0..PB7 */
#define PIN_SP      24          /* pin 39 */
#define PIN_CNT     25          /* pin 40 */

struct AmigaChipsCia {
    Vcia8520 *top;                      /* the core... */
    Vcia8520_pins_wrap *pins;           /* ...or the part in a socket */

    /*
     * WHAT THE BOARD HOLDS, for the pad path only. The core takes
     * pin levels as inputs; a pad layer has no inputs to take them
     * on, so the host's levels are kept here and turned into drives.
     */
    uint8_t pa_in, pb_in;
    uint8_t sp_in, cnt_in, tod, flag_n;
};

static void step(Vcia8520 *top)
{
    top->clk = 0;
    top->eval();
    top->clk = 1;
    top->eval();
}

static void pstep(Vcia8520_pins_wrap *top)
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

/* ---- the pad path's board ------------------------------------------
 *
 * A BOARD PULLS A LINE LOW OR LEAVES IT ALONE. Every port pin on an
 * Amiga's CIAs has a pull-up and what the board puts on it is a drive
 * to ground -- the drive's /TRK0, the keyboard's KCLK -- so the host
 * drives a 0 where its level is 0 and RELEASES the pin where it is 1.
 * Driving the 1 as well would be the host fighting the chip on every
 * pin software has made an output.
 */
static void drive_board(AmigaChipsCia *c)
{
    Vcia8520_pins_wrap *t = c->pins;
    uint32_t oe = t->host_oe & 0xffu;    /* keep the data bus's enables */
    uint32_t drv = t->host_drv & 0xffu;

    oe |= (uint32_t)(uint8_t)~c->pa_in << PIN_PA;
    oe |= (uint32_t)(uint8_t)~c->pb_in << PIN_PB;
    if (!c->sp_in) {
        oe |= 1u << PIN_SP;
    }
    if (!c->cnt_in) {
        oe |= 1u << PIN_CNT;
    }
    t->host_oe = oe;
    t->host_drv = drv;              /* every board drive is a low */
    t->eval();
}

/*
 * WHAT THE CHIP ALONE IS DOING TO A SHARED PIN, which a pad layer
 * does not tell anyone: the pin reads the whole wire, and the host is
 * on it too. So let go of it for one evaluation and look.
 *
 * SAFE BECAUSE THE PADS ARE COMBINATIONAL -- eval() with no clock
 * edge resolves the nets again and advances no state -- and necessary
 * because an open-collector line in a machine is a wired AND with the
 * host at the other end. A sp_pull that reported the WIRE instead of
 * the CHIP sent qemu-amiga into infinite recursion on KDAT: the
 * keyboard's end of the AND fed the CIA's SP input, which changed the
 * value this function returned, which changed the keyboard's end...
 * 167,000 stack frames and a segfault, from an answer that was true
 * about the wire and useless about the chip.
 */
static int chip_level(const AmigaChipsCia *cc, unsigned bit)
{
    /* evaluated, not advanced: see above */
    AmigaChipsCia *c = (AmigaChipsCia *)cc;
    Vcia8520_pins_wrap *t = c->pins;
    uint32_t oe = t->host_oe;
    int v;

    t->host_oe = oe & ~(1u << bit);
    t->eval();
    v = (int)((t->pin_val >> bit) & 1);
    t->host_oe = oe;
    t->eval();
    return v;
}

/*
 * ONE E PERIOD, which is what a PHI2 tick is on the real part: the
 * high phase, and the fall at the end that the chip ticks on.
 *
 * THREE CLOCKS A PHASE, AND THREE IS THE MINIMUM. E arrives as a
 * signal and is synchronised with two flops before the edge detector
 * sees it (cia8520_bus.sv), so a phase shorter than three clocks is a
 * phase the chip never notices: at two, the fall is detected in the
 * next period and every access lands one E period late; at one,
 * nothing happens at all. The same reason the core path uses three
 * clocks a tick, one layer further out.
 *
 * It was twelve clocks here before it was measured. Six makes the pad
 * path about 2.3x real time for one CIA on a quiet machine instead of
 * 1.1x -- and a machine has two of them, which is the difference
 * between a console that boots and one that falls behind for ever.
 *
 * `sample` is where a read's data comes from: the chip drives the bus
 * for as long as E is high and /CS is low, so it is taken in the high
 * phase, before the fall that clears an ICR.
 */
static void e_period(AmigaChipsCia *c, uint8_t *sample)
{
    Vcia8520_pins_wrap *t = c->pins;
    int i;

    t->e_clk = 1;
    for (i = 0; i < 3; i++) {
        pstep(t);
    }
    if (sample) {
        *sample = (uint8_t)(t->pin_val >> PIN_D);
    }
    t->e_clk = 0;
    for (i = 0; i < 3; i++) {
        pstep(t);
    }
}

extern "C" {

AmigaChipsCia *amigachips_cia_new(void)
{
    AmigaChipsCia *c = (AmigaChipsCia *)calloc(1, sizeof(*c));
    if (!c) {
        return NULL;
    }
    c->top = AC_NEW(Vcia8520);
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

AmigaChipsCia *amigachips_cia_new_pins(void)
{
    AmigaChipsCia *c = (AmigaChipsCia *)calloc(1, sizeof(*c));
    if (!c) {
        return NULL;
    }
    c->pins = AC_NEW(Vcia8520_pins_wrap);
    Vcia8520_pins_wrap *t = c->pins;

    t->clk = 0;
    t->e_clk = 0;
    t->cs_n = 1;
    t->rw = 1;
    t->rs = 0;
    t->res_n = 0;
    t->tod = 0;
    t->flag_n = 1;
    t->host_drv = 0;
    t->host_oe = 0;
    c->pa_in = 0xff;
    c->pb_in = 0xff;
    c->sp_in = 1;
    c->cnt_in = 1;
    c->tod = 0;
    c->flag_n = 1;
    t->eval();
    drive_board(c);
    amigachips_cia_reset(c);
    return c;
}

int amigachips_cia_is_pins(const AmigaChipsCia *c)
{
    return c->pins != NULL;
}

void amigachips_cia_free(AmigaChipsCia *c)
{
    if (!c) {
        return;
    }
    delete c->top;
    delete c->pins;
    free(c);
}

void amigachips_cia_reset(AmigaChipsCia *c)
{
    int i;

    if (c->pins) {
        /*
         * /RES IS FILTERED IN THE PART, not taken as a level: 16
         * clocks of it before the chip believes it, because on an
         * A500 this line comes from the keyboard through glue and
         * bounces. So a host that pulses it for one clock has not
         * reset anything.
         */
        c->pins->res_n = 0;
        for (i = 0; i < 64; i++) {
            pstep(c->pins);
        }
        c->pins->res_n = 1;
        for (i = 0; i < 64; i++) {
            pstep(c->pins);
        }
        for (i = 0; i < 4; i++) {
            e_period(c, NULL);
        }
        return;
    }

    Vcia8520 *t = c->top;

    t->rst = 1;
    for (i = 0; i < 4; i++) {
        tick1(t);
    }
    t->rst = 0;
    t->eval();
}

void amigachips_cia_tick(AmigaChipsCia *c, uint64_t n)
{
    if (c->pins) {
        while (n--) {
            e_period(c, NULL);
        }
        return;
    }

    Vcia8520 *t = c->top;

    while (n--) {
        tick1(t);
    }
}

uint8_t amigachips_cia_read(AmigaChipsCia *c, unsigned rs)
{
    uint8_t val;

    if (c->pins) {
        Vcia8520_pins_wrap *t = c->pins;

        /* the host is off the data bus for a read: the chip drives it */
        t->host_oe &= ~0xffu;
        t->cs_n = 0;
        t->rw = 1;
        t->rs = rs & 0xf;
        t->eval();
        e_period(c, &val);
        t->cs_n = 1;
        t->eval();
        return val;
    }

    Vcia8520 *t = c->top;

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
    if (c->pins) {
        Vcia8520_pins_wrap *t = c->pins;

        /* the CPU holds the data on the bus across the whole cycle */
        t->host_drv = (t->host_drv & ~0xffu) | val;
        t->host_oe |= 0xffu;
        t->cs_n = 0;
        t->rw = 0;
        t->rs = rs & 0xf;
        t->eval();
        e_period(c, NULL);
        t->cs_n = 1;
        t->rw = 1;
        t->host_oe &= ~0xffu;
        t->eval();
        return;
    }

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
    if (c->pins) {
        c->pa_in = level;
        drive_board(c);
        return;
    }
    c->top->pa_in = level;
    c->top->eval();
}

void amigachips_cia_set_pb_in(AmigaChipsCia *c, uint8_t level)
{
    if (c->pins) {
        c->pb_in = level;
        drive_board(c);
        return;
    }
    c->top->pb_in = level;
    c->top->eval();
}

/* The resolved pin: what the chip drives where it drives, and what the
 * board holds elsewhere. On the pad path the PADS have already done
 * that resolution, which is what they are for. */
uint8_t amigachips_cia_pa(const AmigaChipsCia *c)
{
    if (c->pins) {
        return (uint8_t)(c->pins->pin_val >> PIN_PA);
    }

    const Vcia8520 *t = c->top;

    return (t->pa_out & t->pa_oe) | (t->pa_in & ~t->pa_oe);
}

uint8_t amigachips_cia_pb(const AmigaChipsCia *c)
{
    if (c->pins) {
        return (uint8_t)(c->pins->pin_val >> PIN_PB);
    }

    const Vcia8520 *t = c->top;

    return (t->pb_out & t->pb_oe) | (t->pb_in & ~t->pb_oe);
}

void amigachips_cia_set_flag_n(AmigaChipsCia *c, int level)
{
    if (c->pins) {
        c->pins->flag_n = level ? 1 : 0;
        c->pins->eval();
        return;
    }
    c->top->flag_n = level ? 1 : 0;
    c->top->eval();
}

void amigachips_cia_set_tod(AmigaChipsCia *c, int level)
{
    if (c->pins) {
        c->pins->tod = level ? 1 : 0;
        c->pins->eval();
        return;
    }
    c->top->tod_pin = level ? 1 : 0;
    c->top->eval();
}

void amigachips_cia_set_sp(AmigaChipsCia *c, int level)
{
    if (c->pins) {
        c->sp_in = level ? 1 : 0;
        drive_board(c);
        return;
    }
    c->top->sp_in = level ? 1 : 0;
    c->top->eval();
}

void amigachips_cia_set_cnt(AmigaChipsCia *c, int level)
{
    if (c->pins) {
        c->cnt_in = level ? 1 : 0;
        drive_board(c);
        return;
    }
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
    int bit;

    for (bit = 7; bit >= 0; bit--) {
        amigachips_cia_set_sp(c, (byte >> bit) & 1);
        amigachips_cia_set_cnt(c, 0);
        amigachips_cia_tick(c, 2);
        amigachips_cia_set_cnt(c, 1);
        amigachips_cia_tick(c, 2);
    }
    amigachips_cia_set_sp(c, 1);
}

int amigachips_cia_irq_pull(const AmigaChipsCia *c)
{
    if (c->pins) {
        /* an open-drain pin on a pulled-up net: low means pulling */
        return !c->pins->irq_n;
    }
    return c->top->irq_pull;
}

int amigachips_cia_pc_pull(const AmigaChipsCia *c)
{
    if (c->pins) {
        return !c->pins->pc_n;
    }
    return c->top->pc_pull;
}

int amigachips_cia_sp_pull(const AmigaChipsCia *c)
{
    if (c->pins) {
        return !chip_level(c, PIN_SP);
    }
    return c->top->sp_pull;
}

/* CNT as an output is push-pull in the core; "pulling" here means it is
 * driving the line low, which is the only thing a host sharing the wire
 * needs to know. */
int amigachips_cia_cnt_pull(const AmigaChipsCia *c)
{
    if (c->pins) {
        return !chip_level(c, PIN_CNT);
    }
    return c->top->cnt_oe && !c->top->cnt_out;
}

}
