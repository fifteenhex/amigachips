/*
 * amber_shim.cpp - amigachips_amber.h over the verilated Amber.
 *
 * The chip is rtl/amber/amber.sv, built with its line stores inside
 * it (EXTERNAL_BUFFERS = 0), because a host has no board to put them
 * on -- the strobes that would drive the board's two buffers are
 * emitted either way, and cost nothing when nobody is listening.
 *
 * THE OUTPUT CLOCK IS TWICE THE INPUT'S, which is the whole chip: the
 * `clk` here is the output pixel clock and `in_pix_en` says when an
 * input pixel arrives, so this shim clocks twice per input pixel and
 * collects what comes out.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include "amigachips_amber.h"

#include "Vamber.h"
#include "verilated.h"

#include <cstdlib>

struct AmigaChipsAmber {
    Vamber *top;
};

static void step(AmigaChipsAmber *a)
{
    Vamber *t = a->top;

    t->eval();
    t->clk = 0;
    t->eval();
    t->clk = 1;
    t->eval();
}

extern "C" {

AmigaChipsAmber *amigachips_amber_new(void)
{
    AmigaChipsAmber *a = (AmigaChipsAmber *)calloc(1, sizeof(*a));

    if (!a) {
        return NULL;
    }
    a->top = new Vamber;
    a->top->clk = 0;
    a->top->rst = 1;
    a->top->in_pix_en = 0;
    a->top->in_rgb = 0;
    a->top->in_line = 0;
    a->top->in_vsync = 0;
    a->top->in_hsync = 0;
    a->top->bypass = 0;
    a->top->buf_c_in = 0;
    a->top->buf_d_in = 0;
    a->top->eval();
    amigachips_amber_reset(a);
    return a;
}

void amigachips_amber_free(AmigaChipsAmber *a)
{
    if (!a) {
        return;
    }
    delete a->top;
    free(a);
}

void amigachips_amber_reset(AmigaChipsAmber *a)
{
    a->top->rst = 1;
    step(a);
    step(a);
    a->top->rst = 0;
    a->top->eval();
}

void amigachips_amber_set_bypass(AmigaChipsAmber *a, int bypass)
{
    a->top->bypass = bypass ? 1 : 0;
    a->top->eval();
}

unsigned amigachips_amber_line(AmigaChipsAmber *a, const uint16_t *in,
                               unsigned n, uint16_t *out,
                               unsigned max_out)
{
    Vamber *t = a->top;
    unsigned i, got = 0;

    /* the start of an input line */
    t->in_line = 1;
    t->in_pix_en = 0;
    step(a);
    t->in_line = 0;

    for (i = 0; i < n; i++) {
        unsigned half;

        t->in_rgb = in[i] & 0xfff;
        t->in_pix_en = 1;
        /*
         * TWO OUTPUT CLOCKS PER INPUT PIXEL, which is what a scan
         * doubler is: the line goes out in half the time it came in,
         * twice.
         */
        for (half = 0; half < 2; half++) {
            step(a);
            t->in_pix_en = 0;
            if (t->out_pix_en && got < max_out) {
                out[got++] = t->out_rgb;
            }
        }
    }

    /*
     * AND NOTHING MORE. The two copies of a line come out WHILE THE
     * NEXT ONE IS GOING IN -- that is what the two stores are for, one
     * written while the other is read twice -- so the output a host
     * collects here is the PREVIOUS line, and the picture is a line
     * behind. A real monitor sees exactly that.
     */
    return got;
}

}
