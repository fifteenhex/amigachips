/*
 * paulaaudio_shim.cpp - amigachips_paulaaudio.h over the audio block.
 *
 * The chip is rtl/paula8364/paula_audio.sv, and the wrapper's one
 * decision is the same as the floppy's: WHAT A COLOUR CLOCK COSTS.
 *
 * The testbench drives four core clocks per colour clock, with the
 * enable high for one of them, which is what the real ratio is. The
 * chip only looks at the enable, so two clocks a colour clock --
 * enable high, enable low -- is the same sequence of states for half
 * the work. At 3.5 million colour clocks a second that halving is the
 * difference between a cost and a problem, and test_paulaaudio.c
 * prints the number either way.
 *
 * AND NOTHING IS CLOCKED WHILE NOTHING IS PLAYING. Every channel off
 * is the state a machine is in except when it is making a noise, and
 * in that state this costs its host nothing at all.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include "amigachips_paulaaudio.h"
#include "amigachips_models.h"

#include "Vpaula_audio.h"
#include "verilated.h"

#include <cstdlib>

/* AUDxDAT, for the host's answer to a DMA request. */
#define AUD_BASE    0x0a0
#define AUD_STRIDE  0x010
#define AUD_DAT     0x00a

struct AmigaChipsPaulaAudio {
    Vpaula_audio *top;
    AmigaChipsPaulaAudioOps ops;
    unsigned dmaena;
    unsigned ints;
    int playing;                /* a channel has been started */
};

static void clk1(AmigaChipsPaulaAudio *a, int cck)
{
    Vpaula_audio *t = a->top;

    t->cck = cck;
    t->eval();
    a->ints |= t->int_req;
    t->clk = 0;
    t->eval();
    t->clk = 1;
    t->eval();
    a->ints |= t->int_req;
}

extern "C" {

AmigaChipsPaulaAudio *amigachips_paulaaudio_new(
    const AmigaChipsPaulaAudioOps *ops)
{
    AmigaChipsPaulaAudio *a =
        (AmigaChipsPaulaAudio *)calloc(1, sizeof(*a));

    if (!a || !ops) {
        free(a);
        return NULL;
    }
    a->ops = *ops;
    a->top = AC_NEW(Vpaula_audio);
    a->top->clk = 0;
    a->top->rst = 1;
    a->top->cck = 0;
    a->top->we = 0;
    a->top->addr = 0;
    a->top->din = 0;
    a->top->adkcon_mod = 0;
    a->top->dmaena = 0;
    a->top->int_pending = 0;
    a->top->strhor = 0;
    a->top->eval();
    amigachips_paulaaudio_reset(a);
    return a;
}

void amigachips_paulaaudio_free(AmigaChipsPaulaAudio *a)
{
    if (!a) {
        return;
    }
    delete a->top;
    free(a);
}

void amigachips_paulaaudio_reset(AmigaChipsPaulaAudio *a)
{
    a->top->rst = 1;
    clk1(a, 1);
    clk1(a, 0);
    clk1(a, 1);
    clk1(a, 0);
    a->top->rst = 0;
    a->top->eval();
    a->ints = 0;
    a->playing = 0;
}

void amigachips_paulaaudio_write(AmigaChipsPaulaAudio *a, unsigned addr,
                                 uint16_t val)
{
    Vpaula_audio *t = a->top;

    t->addr = (addr >> 1) & 0xff;
    t->we = 1;
    t->din = val;
    clk1(a, 0);
    t->we = 0;
    t->eval();
    /*
     * A write to AUDxDAT or AUDxLEN with DMA off starts a channel
     * playing by hand, which is how every sound in Kickstart is made
     * -- so the host has to keep running the model afterwards even
     * with DMACON's audio bits clear.
     */
    a->playing = 1;
}

void amigachips_paulaaudio_set_dma(AmigaChipsPaulaAudio *a, unsigned mask)
{
    a->dmaena = mask & 0xf;
    a->top->dmaena = a->dmaena;
    a->top->eval();
    if (mask) {
        a->playing = 1;
    }
}

void amigachips_paulaaudio_set_adkcon(AmigaChipsPaulaAudio *a, uint8_t mod)
{
    a->top->adkcon_mod = mod;
    a->top->eval();
}

void amigachips_paulaaudio_set_int_pending(AmigaChipsPaulaAudio *a,
                                           unsigned mask)
{
    a->top->int_pending = mask & 0xf;
    a->top->eval();
}

int amigachips_paulaaudio_busy(const AmigaChipsPaulaAudio *a)
{
    return a->playing || a->dmaena != 0;
}

unsigned amigachips_paulaaudio_run(AmigaChipsPaulaAudio *a, unsigned ccks)
{
    Vpaula_audio *t = a->top;
    unsigned n;

    if (!amigachips_paulaaudio_busy(a)) {
        return 0;
    }

    /*
     * THE ENABLE STAYS HIGH. Every use of `cck` in this block is a
     * level -- `if (cck)` or `& cck`, never an edge -- so holding it
     * up makes every clock a colour clock, and the chip sees exactly
     * the sequence of states it would with the enable pulsed one
     * clock in four. That is four times less work for the same
     * answer, and at three and a half million colour clocks a second
     * it is the difference between a cost and a problem.
     */
    t->cck = 1;
    for (n = 0; n < ccks; n++) {
        unsigned req;

        t->clk = 0;
        t->eval();
        /*
         * THE REQUEST ONLY EXISTS WHILE THE ENABLE IS HIGH, because
         * it is decoded from the state and the period counter, both
         * qualified by the colour clock. Read it here or not at all.
         */
        req = t->dma_req & 0xf;
        a->ints |= t->int_req;
        t->clk = 1;
        t->eval();
        a->ints |= t->int_req;

        if (req) {
            int ch;

            for (ch = 0; ch < 4; ch++) {
                if (req & (1u << ch)) {
                    a->ops.dma_fetch(a->ops.opaque, ch,
                                     (t->dma_special >> ch) & 1);
                }
            }
            /*
             * ...and the strobe that clears a serviced request, which
             * on a real machine is the horizontal one. A host that
             * never issues it has requests pile up.
             */
            t->cck = 0;
            t->strhor = 1;
            clk1(a, 0);
            t->strhor = 0;
            t->cck = 1;
            t->eval();
        }
    }
    t->cck = 0;
    t->eval();
    return n;
}

int16_t amigachips_paulaaudio_left(const AmigaChipsPaulaAudio *a)
{
    return (int16_t)a->top->left;
}

int16_t amigachips_paulaaudio_right(const AmigaChipsPaulaAudio *a)
{
    return (int16_t)a->top->right;
}

unsigned amigachips_paulaaudio_take_int(AmigaChipsPaulaAudio *a)
{
    unsigned v = a->ints;

    a->ints = 0;
    return v;
}

}
