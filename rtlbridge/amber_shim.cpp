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
#include "amigachips_models.h"

#include "Vamber.h"
#include "Vamber_pins_wrap.h"
#include "verilated.h"

#include <cstdlib>

/*
 * ...OR THE PART IN THE SOCKET: amber_pins.sv. This chip has no
 * bidirectional pin at all -- it sits between Denise and the monitor
 * and everything goes one way -- so the pad layer is the drive types
 * and the pin numbers, and a host cannot tell the two apart. Which is
 * the result worth having: AMBER_PINS=1 in qemu-amiga runs the A3000's
 * line doubler through it and the picture is the same.
 */
struct AmigaChipsAmber {
    Vamber *top;
    Vamber_pins_wrap *pins;
};

template <typename T> static void step1(T *t)
{
    t->eval();
    t->clk = 0;
    t->eval();
    t->clk = 1;
    t->eval();
}

static void step(AmigaChipsAmber *a)
{
    if (a->pins) {
        step1(a->pins);
    } else {
        step1(a->top);
    }
}

template <typename T> static void amber_init(T *t)
{
    t->clk = 0;
    t->rst = 1;
    t->in_pix_en = 0;
    t->in_rgb = 0;
    t->in_line = 0;
    t->in_vsync = 0;
    t->in_hsync = 0;
    t->bypass = 0;
    t->buf_c_in = 0;
    t->buf_d_in = 0;
    t->eval();
}

template <typename T>
static unsigned amber_line1(T *t, const uint16_t *in, unsigned n,
                            uint16_t *out, unsigned max_out)
{
    unsigned i, got = 0;

    /* the start of an input line */
    t->in_line = 1;
    t->in_pix_en = 0;
    step1(t);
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
            /*
             * THE PIXEL OF A CLOCK IS WHAT IS ON THE PINS DURING IT,
             * so it is taken BEFORE the edge that ends the clock. The
             * read address is a register and out_rgb a function of it:
             * sampled after the edge it has already moved on, and the
             * first pixel of every copy was lost -- the A3000's whole
             * picture sat one pixel left, with the last pixel of each
             * copy shown black.
             */
            t->eval();
            if (t->out_pix_en && got < max_out) {
                out[got++] = t->out_rgb;
            }
            step1(t);
            t->in_pix_en = 0;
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

extern "C" {

AmigaChipsAmber *amigachips_amber_new(void)
{
    AmigaChipsAmber *a = (AmigaChipsAmber *)calloc(1, sizeof(*a));

    if (!a) {
        return NULL;
    }
    a->top = AC_NEW(Vamber);
    amber_init(a->top);
    amigachips_amber_reset(a);
    return a;
}

AmigaChipsAmber *amigachips_amber_new_pins(void)
{
    AmigaChipsAmber *a = (AmigaChipsAmber *)calloc(1, sizeof(*a));

    if (!a) {
        return NULL;
    }
    a->pins = AC_NEW(Vamber_pins_wrap);
    a->pins->host_drv = 0;
    a->pins->host_oe = 0;       /* no inout on this part */
    amber_init(a->pins);
    amigachips_amber_reset(a);
    return a;
}

int amigachips_amber_is_pins(const AmigaChipsAmber *a)
{
    return a->pins != NULL;
}

void amigachips_amber_free(AmigaChipsAmber *a)
{
    if (!a) {
        return;
    }
    delete a->top;
    delete a->pins;
    free(a);
}

void amigachips_amber_reset(AmigaChipsAmber *a)
{
    if (a->pins) {
        a->pins->rst = 1;
        step(a);
        step(a);
        a->pins->rst = 0;
        a->pins->eval();
        return;
    }
    a->top->rst = 1;
    step(a);
    step(a);
    a->top->rst = 0;
    a->top->eval();
}

void amigachips_amber_set_bypass(AmigaChipsAmber *a, int bypass)
{
    if (a->pins) {
        a->pins->bypass = bypass ? 1 : 0;
        a->pins->eval();
        return;
    }
    a->top->bypass = bypass ? 1 : 0;
    a->top->eval();
}


unsigned amigachips_amber_line(AmigaChipsAmber *a, const uint16_t *in,
                               unsigned n, uint16_t *out,
                               unsigned max_out)
{
    return a->pins ? amber_line1(a->pins, in, n, out, max_out)
                   : amber_line1(a->top, in, n, out, max_out);
}

}
