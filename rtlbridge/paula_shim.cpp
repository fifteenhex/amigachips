/*
 * paula_shim.cpp - amigachips_paula.h over the whole of Paula.
 *
 * The chip is rtl/paula8364/paula8364.sv. Three things the host has
 * to do that the block bridges do for it:
 *
 *   * ANSWER THE AUDIO AND DISK DMA. On a real machine Agnus does
 *     it: Paula pulls DMAL, Agnus grants a slot and writes the word
 *     into AUDxDAT or DSKDAT. Here the host plays Agnus.
 *   * CLOCK IT ALWAYS. A chip has no idea that nothing is happening,
 *     so there is no "run it while the disk is turning" to be had --
 *     which is the cost of this interface and the reason the block
 *     bridges exist beside it.
 *   * HOLD `cck` HIGH. It is an enable inside and never an edge, so
 *     one clock a colour clock is the same sequence of states for a
 *     quarter of the work -- the same trick the audio block's bridge
 *     uses, and checked the same way.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include "amigachips_paula.h"
#include "amigachips_models.h"

#include "Vpaula8364.h"
#include "Vpaula8364_pins_wrap.h"
#include "verilated.h"

#include <cstdlib>

#define AUD_BASE    0x0a0
#define AUD_STRIDE  0x010
#define AUD_DAT     0x00a
#define R_DSKDAT    0x026

/*
 * ...OR THE PART IN THE SOCKET: paula8364_pins.sv. Two of this chip's
 * port groups are bidirectional on the package and are not in the
 * core at all:
 *
 *   * D(0:15), where the host drives a write and lets go for a read.
 *     The chip's "I am answering" is not a pin, so a read has to be
 *     probed off the wire -- see mobo_shim.cpp for the method and why
 *     a board has the same problem.
 *   * POT(0:3), the paddle pins, which Paula DRIVES low to discharge
 *     the capacitors and then releases to time how long they take to
 *     charge. That is the only way a digital chip measures an
 *     analogue thing, and it needs a pin that can do both.
 */
struct AmigaChipsPaula {
    Vpaula8364 *top;
    Vpaula8364_pins_wrap *pins;
    AmigaChipsPaulaOps ops;
};

#define PAULA(p, expr) ((p)->pins ? ((p)->pins->expr) : ((p)->top->expr))

/* the packed pin vector: D(0:15) then POT(0:3) */
#define PAULA_PIN_D     0
#define PAULA_PIN_POT   16

static int paula_pin(Vpaula8364_pins_wrap *t, unsigned bit)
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

template <typename T> static void clk2(T *t)
{
    t->clk = 0;
    t->eval();
    t->clk = 1;
    t->eval();
}

static void clk1(AmigaChipsPaula *p)
{
    if (p->pins) {
        clk2(p->pins);
    } else {
        clk2(p->top);
    }
}

/* A register write from the chip's own side: the host is Agnus here,
 * writing a fetched word into AUDxDAT or DSKDAT. */
static void feed(AmigaChipsPaula *p, unsigned reg, uint16_t val)
{
    if (p->pins) {
        Vpaula8364_pins_wrap *t = p->pins;

        t->addr = (reg >> 1) & 0xff;
        t->we = 1;
        /* the writer holds the word on the bus for the cycle */
        t->host_drv = (uint32_t)val << PAULA_PIN_D;
        t->host_oe = 0xffffu << PAULA_PIN_D;
        clk1(p);
        t->we = 0;
        t->host_oe = 0;
        t->eval();
        return;
    }

    Vpaula8364 *t = p->top;

    t->addr = (reg >> 1) & 0xff;
    t->we = 1;
    t->din = val;
    clk1(p);
    t->we = 0;
    t->eval();
}

extern "C" {

AmigaChipsPaula *amigachips_paula_new(const AmigaChipsPaulaOps *ops)
{
    AmigaChipsPaula *p = (AmigaChipsPaula *)calloc(1, sizeof(*p));

    if (!p || !ops) {
        free(p);
        return NULL;
    }
    p->ops = *ops;
    p->top = AC_NEW(Vpaula8364);
    p->top->din = 0;
    p->top->pot_in = 0xf;
    p->top->clk = 0;
    p->top->rst = 1;
    p->top->cck = 1;            /* a level, held high: see the header */
    p->top->hsync_tick = 0;
    p->top->addr = 0;
    p->top->we = 0;
    p->top->din = 0;
    p->top->int2 = 0;
    p->top->int3 = 0;
    p->top->int6 = 0;
    p->top->vbl = 0;
    p->top->aud_dmaena = 0;
    p->top->strhor = 0;
    p->top->dsk_rd_data = 0;
    p->top->dsk_dma_din = 0;
    p->top->dsk_dma_ack = 0;
    p->top->rxd = 1;            /* an idle line is high */
    p->top->eval();
    amigachips_paula_reset(p);
    return p;
}

AmigaChipsPaula *amigachips_paula_new_pins(const AmigaChipsPaulaOps *ops)
{
    AmigaChipsPaula *p = (AmigaChipsPaula *)calloc(1, sizeof(*p));

    if (!p || !ops) {
        free(p);
        return NULL;
    }
    p->ops = *ops;
    p->pins = AC_NEW(Vpaula8364_pins_wrap);
    p->pins->host_drv = 0;
    /* released: the data bus is somebody else's until a cycle, and
     * the paddle pins are the capacitors' */
    p->pins->host_oe = 0;
    p->pins->clk = 0;
    p->pins->rst = 1;
    p->pins->cck = 1;
    p->pins->hsync_tick = 0;
    p->pins->addr = 0;
    p->pins->we = 0;
    p->pins->int2 = 0;
    p->pins->int3 = 0;
    p->pins->int6 = 0;
    p->pins->vbl = 0;
    p->pins->aud_dmaena = 0;
    p->pins->strhor = 0;
    p->pins->dsk_rd_data = 0;
    p->pins->dsk_dma_din = 0;
    p->pins->dsk_dma_ack = 0;
    p->pins->rxd = 1;
    p->pins->eval();
    amigachips_paula_reset(p);
    return p;
}

int amigachips_paula_is_pins(const AmigaChipsPaula *p)
{
    return p->pins != NULL;
}

void amigachips_paula_free(AmigaChipsPaula *p)
{
    if (!p) {
        return;
    }
    delete p->top;
    delete p->pins;
    free(p);
}

void amigachips_paula_reset(AmigaChipsPaula *p)
{
    PAULA(p, rst) = 1;
    clk1(p);
    clk1(p);
    PAULA(p, rst) = 0;
    PAULA(p, eval());
}

void amigachips_paula_write(AmigaChipsPaula *p, unsigned reg, uint16_t val)
{
    feed(p, reg, val);
}

uint16_t amigachips_paula_read(AmigaChipsPaula *p, unsigned reg, int *oe)
{
    uint16_t v = 0;

    if (p->pins) {
        Vpaula8364_pins_wrap *t = p->pins;
        unsigned i;
        int any = 0;

        t->addr = (reg >> 1) & 0xff;
        t->we = 0;
        t->host_oe = 0;         /* the reader is off the bus */
        t->eval();
        for (i = 0; i < 16; i++) {
            int b = paula_pin(t, PAULA_PIN_D + i);

            if (b >= 0) {
                any = 1;
                v = (uint16_t)(v | ((unsigned)b << i));
            }
        }
        if (oe) {
            *oe = any;
        }
        t->addr = 0;
        t->eval();
        return v;
    }

    Vpaula8364 *t = p->top;

    t->addr = (reg >> 1) & 0xff;
    t->we = 0;
    t->eval();
    v = t->dout;
    if (oe) {
        *oe = t->dout_oe;
    }
    t->addr = 0;
    t->eval();
    return v;
}

void amigachips_paula_set_lines(AmigaChipsPaula *p, int int2, int int3,
                                int int6, int vbl, unsigned aud_dmaena)
{
    PAULA(p, int2) = int2 ? 1 : 0;
    PAULA(p, int3) = int3 ? 1 : 0;
    PAULA(p, int6) = int6 ? 1 : 0;
    PAULA(p, vbl) = vbl ? 1 : 0;
    PAULA(p, aud_dmaena) = aud_dmaena & 0xf;
    PAULA(p, eval());
}

void amigachips_paula_set_rd_data(AmigaChipsPaula *p, int bit)
{
    PAULA(p, dsk_rd_data) = bit ? 1 : 0;
    PAULA(p, eval());
}

void amigachips_paula_run(AmigaChipsPaula *p, unsigned ccks)
{
    unsigned i, n;

    for (i = 0; i < ccks; i++) {
        unsigned req;

        PAULA(p, eval());

        /*
         * AGNUS'S JOB, DONE BY THE HOST. Paula pulls DMAL to ask for
         * a slot; what comes back is a WRITE to AUDxDAT or DSKDAT,
         * which is how the words really arrive -- the chip has no
         * memory interface of its own and never did.
         */
        req = PAULA(p, aud_dma_req) & 0xf;
        if (req && p->ops.aud_fetch) {
            for (n = 0; n < 4; n++) {
                if (req & (1u << n)) {
                    uint16_t w = p->ops.aud_fetch(p->ops.opaque, n,
                                        (PAULA(p, aud_dma_special) >> n) & 1);

                    feed(p, AUD_BASE + n * AUD_STRIDE + AUD_DAT, w);
                }
            }
            /* ...and the strobe that clears a serviced request */
            PAULA(p, strhor) = 1;
            clk1(p);
            PAULA(p, strhor) = 0;
            PAULA(p, eval());
        }

        if (PAULA(p, dsk_dma_req)) {
            if (PAULA(p, dsk_dma_wr)) {
                if (p->ops.dsk_write) {
                    p->ops.dsk_write(p->ops.opaque, PAULA(p, dsk_dma_dout));
                }
            } else if (p->ops.dsk_read) {
                PAULA(p, dsk_dma_din) = p->ops.dsk_read(p->ops.opaque);
            }
            PAULA(p, dsk_dma_ack) = 1;
            clk1(p);
            PAULA(p, dsk_dma_ack) = 0;
            PAULA(p, eval());
        }

        clk1(p);
    }
}

int amigachips_paula_ipl(const AmigaChipsPaula *p)
{
    return (~(p->pins ? p->pins->ipl_n : p->top->ipl_n)) & 7;
}

int16_t amigachips_paula_left(const AmigaChipsPaula *p)
{
    return (int16_t)(p->pins ? p->pins->aud_left : p->top->aud_left);
}

int16_t amigachips_paula_right(const AmigaChipsPaula *p)
{
    return (int16_t)(p->pins ? p->pins->aud_right : p->top->aud_right);
}

int amigachips_paula_txd(const AmigaChipsPaula *p)
{
    return p->pins ? p->pins->txd : p->top->txd;
}

}
