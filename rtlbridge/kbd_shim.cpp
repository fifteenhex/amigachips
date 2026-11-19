/*
 * kbd_shim.cpp - amigachips_kbd.h on top of the verilated 6570/6500-1.
 *
 * The chip is rtl/kbd6570/kbd6570.sv. Three things here are the
 * wrapper's rather than the chip's, and each is a decision:
 *
 * ONE CLOCK IS ONE MICROSECOND. The model takes a `tick_us` enable and
 * everything in it is counted in microseconds -- 20 us of KCLK low, 143
 * ms before a resend, 500 ms of reset warning -- so the host's unit is
 * the microsecond and the clock is driven at one edge per tick. The
 * keyboard has no pins that need a synchroniser, so unlike the CIA
 * there is nothing to settle between ticks.
 *
 * THE QUEUE IS THE SCANNER'S. The chip takes ONE key at a time and
 * holds `key_valid` until it acknowledges, because on the real part the
 * matrix scanner is what produces keys and it produces them one at a
 * time. A host's events arrive in bursts, so the burst is buffered here
 * -- which is also the keyboard's own buffer, the one that overflows
 * with $FA when a typist is faster than the handshake.
 *
 * AND THE WIRED-AND IS THE HOST'S. KDAT is pulled low by the keyboard
 * (data) and by the machine (the acknowledge), so the level on the wire
 * belongs to whoever can see both ends. This model is told what the
 * wire reads and says what it is pulling; it never guesses the other
 * end.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include "amigachips_kbd.h"

#include "Vkbd6570.h"
#include "verilated.h"

#include <cstdlib>
#include <cstring>

#define KBD_FIFO 16

/*
 * How long the host should keep clocking after the last thing happened.
 * Longer than the chip's own handshake timeout (143 ms), so that a
 * resend still happens when the machine never answers -- if the host
 * stopped the clock first, the chip would freeze mid-wait and the key
 * would be neither delivered nor reported lost.
 */
#define KBD_BUSY_US 200000

struct AmigaChipsKbd {
    Vkbd6570 *top;
    uint8_t fifo[KBD_FIFO];     /* code | 0x80 for key-up */
    unsigned head, tail;
    uint64_t busy_us;
};

static bool fifo_empty(const AmigaChipsKbd *k)
{
    return k->head == k->tail;
}

/* Present the head of the queue, if the chip is ready for one. */
static void present(AmigaChipsKbd *k)
{
    Vkbd6570 *t = k->top;

    if (t->key_valid || fifo_empty(k)) {
        return;
    }
    t->key_code = k->fifo[k->head] & 0x7f;
    t->key_up = (k->fifo[k->head] >> 7) & 1;
    t->key_valid = 1;
    t->eval();
}

static void step(AmigaChipsKbd *k)
{
    Vkbd6570 *t = k->top;

    t->tick_us = 1;
    t->clk = 0;
    t->eval();
    t->clk = 1;
    t->eval();
    t->tick_us = 0;
    t->eval();

    /* `key_ack` is a single-clock pulse: the key has been taken and the
     * next one may be presented. */
    if (t->key_ack && t->key_valid) {
        t->key_valid = 0;
        k->head = (k->head + 1) % KBD_FIFO;
        k->busy_us = KBD_BUSY_US;
        t->eval();
    }
    present(k);

    if (t->kclk_pull || t->kdat_pull) {
        k->busy_us = KBD_BUSY_US;
    } else if (k->busy_us) {
        k->busy_us--;
    }
}

extern "C" {

AmigaChipsKbd *amigachips_kbd_new(void)
{
    AmigaChipsKbd *k = (AmigaChipsKbd *)calloc(1, sizeof(*k));

    if (!k) {
        return NULL;
    }
    k->top = new Vkbd6570;
    k->top->clk = 0;
    k->top->rst = 1;
    k->top->tick_us = 0;
    k->top->key_valid = 0;
    k->top->key_code = 0;
    k->top->key_up = 0;
    k->top->reset_combo = 0;
    k->top->kdat_in = 1;        /* released: the board pulls it up */
    k->top->eval();
    amigachips_kbd_reset(k);
    return k;
}

void amigachips_kbd_free(AmigaChipsKbd *k)
{
    if (!k) {
        return;
    }
    delete k->top;
    free(k);
}

void amigachips_kbd_reset(AmigaChipsKbd *k)
{
    Vkbd6570 *t = k->top;
    int i;

    t->rst = 1;
    t->key_valid = 0;
    for (i = 0; i < 4; i++) {
        step(k);
    }
    t->rst = 0;
    t->eval();
    k->head = k->tail = 0;
    /*
     * Busy from the start: out of reset the keyboard sends its power-up
     * stream ($FD, then $FE) without being asked, and a host that waited
     * for a keypress before clocking it would never deliver that -- which
     * is the stream that tells the machine a keyboard is attached.
     */
    k->busy_us = KBD_BUSY_US;
}

void amigachips_kbd_tick_us(AmigaChipsKbd *k, uint64_t us)
{
    while (us--) {
        step(k);
    }
}

int amigachips_kbd_key(AmigaChipsKbd *k, uint8_t code, int key_up)
{
    unsigned next = (k->tail + 1) % KBD_FIFO;

    if (next == k->head) {
        return 0;               /* the keyboard's own overflow case */
    }
    k->fifo[k->tail] = (code & 0x7f) | (key_up ? 0x80 : 0);
    k->tail = next;
    k->busy_us = KBD_BUSY_US;
    present(k);
    return 1;
}

void amigachips_kbd_set_reset_combo(AmigaChipsKbd *k, int held)
{
    k->top->reset_combo = held ? 1 : 0;
    k->top->eval();
    if (held) {
        k->busy_us = KBD_BUSY_US;
    }
}

void amigachips_kbd_set_kdat_in(AmigaChipsKbd *k, int level)
{
    k->top->kdat_in = level ? 1 : 0;
    k->top->eval();
}

int amigachips_kbd_kclk_pull(const AmigaChipsKbd *k)
{
    return k->top->kclk_pull;
}

int amigachips_kbd_kdat_pull(const AmigaChipsKbd *k)
{
    return k->top->kdat_pull;
}

int amigachips_kbd_code_lost(const AmigaChipsKbd *k)
{
    return k->top->code_lost;
}

int amigachips_kbd_idle(const AmigaChipsKbd *k)
{
    return fifo_empty(k) && !k->top->key_valid && k->busy_us == 0
           && !k->top->kclk_pull && !k->top->kdat_pull;
}

}
