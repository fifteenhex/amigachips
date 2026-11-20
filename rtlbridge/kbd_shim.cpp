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
#include "amigachips_models.h"

#include "Vkbd6570.h"
#include "Vkbd6570_pins_wrap.h"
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

/*
 * ...OR THE SAME MCU THROUGH ITS PADS: kbd6570_pins.sv, which is the
 * connector rather than the core. Both wires to CIA-A are open drain
 * and KDAT is bidirectional -- the computer answers on the same wire
 * the keyboard sends on -- so the pad layer is where that actually
 * happens, and everything below asks the PIN rather than a pair of
 * "pull" outputs. The C interface is identical; see
 * amigachips_kbd_new_pins().
 */
struct AmigaChipsKbd {
    Vkbd6570 *top;
    Vkbd6570_pins_wrap *pins;   /* ...or the part on the end of the cable */
    uint8_t fifo[KBD_FIFO];     /* code | 0x80 for key-up */
    unsigned head, tail;
    uint64_t busy_us;
};

/*
 * WHAT THE CHIP ALONE IS DOING TO A SHARED WIRE. KDAT is pulled up
 * and both ends pull it low, so the pin reads the whole wire and the
 * host is on it -- release it for one evaluation to see the chip's
 * own drive. The pads are combinational, so this advances nothing.
 * (The CIA's shim has the same function for the same reason, and
 * learned it the expensive way: reporting the wire made qemu-amiga's
 * wired-AND feed itself.)
 */
static int kdat_chip_level(const AmigaChipsKbd *kk)
{
    AmigaChipsKbd *k = (AmigaChipsKbd *)kk;
    Vkbd6570_pins_wrap *t = k->pins;
    uint8_t oe = t->host_oe;
    int v;

    t->host_oe = 0;
    t->eval();
    v = t->pin_val & 1;
    t->host_oe = oe;
    t->eval();
    return v;
}

static int kbd_key_valid(const AmigaChipsKbd *k)
{
    return k->pins ? k->pins->key_valid : k->top->key_valid;
}

static int kbd_key_ack(const AmigaChipsKbd *k)
{
    return k->pins ? k->pins->key_ack : k->top->key_ack;
}

static int kbd_kclk_pull(const AmigaChipsKbd *k)
{
    /* an open-drain output on a pulled-up net: low means pulling */
    return k->pins ? !k->pins->kclk : k->top->kclk_pull;
}

static int kbd_kdat_pull(const AmigaChipsKbd *k)
{
    return k->pins ? !kdat_chip_level(k) : k->top->kdat_pull;
}

static bool fifo_empty(const AmigaChipsKbd *k)
{
    return k->head == k->tail;
}

/* Present the head of the queue, if the chip is ready for one. */
static void present(AmigaChipsKbd *k)
{
    if (kbd_key_valid(k) || fifo_empty(k)) {
        return;
    }
    if (k->pins) {
        k->pins->key_code = k->fifo[k->head] & 0x7f;
        k->pins->key_up = (k->fifo[k->head] >> 7) & 1;
        k->pins->key_valid = 1;
        k->pins->eval();
    } else {
        k->top->key_code = k->fifo[k->head] & 0x7f;
        k->top->key_up = (k->fifo[k->head] >> 7) & 1;
        k->top->key_valid = 1;
        k->top->eval();
    }
}

template <typename T> static void step1(T *t)
{
    t->tick_us = 1;
    t->clk = 0;
    t->eval();
    t->clk = 1;
    t->eval();
    t->tick_us = 0;
    t->eval();
}

static void step(AmigaChipsKbd *k)
{
    if (k->pins) {
        step1(k->pins);
    } else {
        step1(k->top);
    }

    /* `key_ack` is a single-clock pulse: the key has been taken and the
     * next one may be presented. */
    if (kbd_key_ack(k) && kbd_key_valid(k)) {
        if (k->pins) {
            k->pins->key_valid = 0;
            k->pins->eval();
        } else {
            k->top->key_valid = 0;
            k->top->eval();
        }
        k->head = (k->head + 1) % KBD_FIFO;
        k->busy_us = KBD_BUSY_US;
    }
    present(k);

    if (kbd_kclk_pull(k) || kbd_kdat_pull(k)) {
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
    k->top = AC_NEW(Vkbd6570);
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

/*
 * THE SAME MCU, THROUGH THE CONNECTOR. Every function above behaves
 * identically; what is different is that KDAT is one wire with two
 * open-drain ends on it, resolved by the pads rather than by this
 * file, and that KCLK is read as a level rather than taken from a
 * "pull" output. It is the second pad layer in this library and the
 * cheapest one to wire, because this chip's connector is three pins.
 */
AmigaChipsKbd *amigachips_kbd_new_pins(void)
{
    AmigaChipsKbd *k = (AmigaChipsKbd *)calloc(1, sizeof(*k));

    if (!k) {
        return NULL;
    }
    k->pins = AC_NEW(Vkbd6570_pins_wrap);
    k->pins->clk = 0;
    k->pins->rst = 1;
    k->pins->tick_us = 0;
    k->pins->key_valid = 0;
    k->pins->key_code = 0;
    k->pins->key_up = 0;
    k->pins->reset_combo = 0;
    k->pins->host_drv = 0;
    k->pins->host_oe = 0;       /* released: the board pulls KDAT up */
    k->pins->eval();
    amigachips_kbd_reset(k);
    return k;
}

void amigachips_kbd_free(AmigaChipsKbd *k)
{
    if (!k) {
        return;
    }
    delete k->top;
    delete k->pins;
    free(k);
}

void amigachips_kbd_reset(AmigaChipsKbd *k)
{
    int i;

    if (k->pins) {
        k->pins->rst = 1;
        k->pins->key_valid = 0;
    } else {
        k->top->rst = 1;
        k->top->key_valid = 0;
    }
    for (i = 0; i < 4; i++) {
        step(k);
    }
    if (k->pins) {
        k->pins->rst = 0;
        k->pins->eval();
    } else {
        k->top->rst = 0;
        k->top->eval();
    }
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
    if (k->pins) {
        k->pins->reset_combo = held ? 1 : 0;
        k->pins->eval();
    } else {
        k->top->reset_combo = held ? 1 : 0;
        k->top->eval();
    }
    if (held) {
        k->busy_us = KBD_BUSY_US;
    }
}

void amigachips_kbd_set_kdat_in(AmigaChipsKbd *k, int level)
{
    if (k->pins) {
        /* THE COMPUTER'S END PULLS THE WIRE LOW OR LETS GO -- there is
         * no third thing an open-drain end can do, and driving the 1
         * would be this host fighting the keyboard on every handshake */
        k->pins->host_drv = 0;
        k->pins->host_oe = level ? 0 : 1;
        k->pins->eval();
        return;
    }
    k->top->kdat_in = level ? 1 : 0;
    k->top->eval();
}

int amigachips_kbd_kclk_pull(const AmigaChipsKbd *k)
{
    return kbd_kclk_pull(k);
}

int amigachips_kbd_kdat_pull(const AmigaChipsKbd *k)
{
    return kbd_kdat_pull(k);
}

int amigachips_kbd_code_lost(const AmigaChipsKbd *k)
{
    return k->pins ? k->pins->code_lost : k->top->code_lost;
}

int amigachips_kbd_idle(const AmigaChipsKbd *k)
{
    return fifo_empty(k) && !kbd_key_valid(k) && k->busy_us == 0
           && !kbd_kclk_pull(k) && !kbd_kdat_pull(k);
}

int amigachips_kbd_is_pins(const AmigaChipsKbd *k)
{
    return k->pins != NULL;
}

}
