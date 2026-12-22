/*
 * test_kbd.c - does the keyboard LIBRARY work?
 *
 * The chip is checked in tb/tb_kbd6570.cpp. This is the host's view: a
 * key pressed through the C interface has to come out of the two wires
 * as the Amiga's wire format -- eight bits, MSB first, rotated left one
 * and inverted -- and the chip has to wait for the acknowledge before
 * sending the next one.
 *
 * It is also the test that would have caught a host clocking the
 * keyboard in the wrong unit: every figure in the part is microseconds,
 * so a host that ticked it per millisecond would produce KCLK pulses a
 * thousand times too wide and a CIA that saw one bit per keypress.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include <stdio.h>
#include "amigachips_kbd.h"

static int fails;

static void ck(const char *what, int ok)
{
    printf(ok ? "  ok   %s\n" : "  FAIL %s\n", what);
    if (!ok) {
        fails++;
    }
}

static void ckx(const char *what, unsigned got, unsigned want)
{
    if (got == want) {
        printf("  ok   %s\n", what);
    } else {
        printf("  FAIL %s: got %02x want %02x\n", what, got, want);
        fails++;
    }
}

/*
 * THE MACHINE AT THE OTHER END, which has to be a state machine and not
 * a pair of function calls.
 *
 * A keyboard does not wait politely: the moment it is acknowledged it
 * starts the next byte, about 25us later. A test that receives a byte,
 * then blocks for the 85us of the acknowledge, then starts listening
 * again has already missed the first bits of the next one -- which
 * looks exactly like a keyboard that stopped talking. So this receives
 * and acknowledges at the same time, one microsecond at a time, the way
 * CIA-A and the ROM between them do.
 */
struct Machine {
    int bits, byte, prev;       /* the shift register */
    int ack_us;                 /* microseconds left of the handshake */
    int got[8];                 /* bytes received */
    int ngot;
    int deaf;                   /* receives, but never acknowledges */
};

static void pump(AmigaChipsKbd *k, struct Machine *m, unsigned us)
{
    while (us--) {
        int clk_low = amigachips_kbd_kclk_pull(k);

        if (clk_low && !m->prev) {          /* KCLK pulled low: a bit */
            m->byte = (m->byte << 1)
                    | (amigachips_kbd_kdat_pull(k) ? 0 : 1);
            if (++m->bits == 8) {
                if (m->ngot < 8) {
                    m->got[m->ngot++] = m->byte & 0xff;
                }
                m->bits = 0;
                m->byte = 0;
                if (!m->deaf) {
                    m->ack_us = 85;         /* CIA-A turns SP to output */
                }
            }
        }
        m->prev = clk_low;

        if (m->ack_us) {
            amigachips_kbd_set_kdat_in(k, 0);
            if (--m->ack_us == 0) {
                amigachips_kbd_set_kdat_in(k, 1);
            }
        }
        amigachips_kbd_tick_us(k, 1);
    }
}

static int run(const char *what, AmigaChipsKbd *k)
{
    struct Machine m = { .prev = 0 };
    int before = fails;

    printf("\n==== %s ====\n", what);

    /*
     * Out of reset the keyboard is out of sync and sends nothing but
     * single 1 bits until a handshake answers one; Kickstart's answer is
     * the pulse it gives when it sets the keyboard up. Turning CIA-A's
     * serial port round clears its bit counter, so the receiver starts
     * afresh too.
     */
    printf("\nit waits to be answered, then sends the power-up stream\n");
    pump(k, &m, 100);
    ckx("one resync bit, and no byte", (unsigned)(m.bits * 16 + m.ngot), 0x10);
    m.bits = 0;
    m.byte = 0;
    m.ack_us = 85;                  /* the ROM sets the keyboard up */
    pump(k, &m, 2000);
    ck("two bytes arrived unasked", m.ngot == 2);
    /* $FD "here come the keys that were already down", then $FE, both
     * in the wire format: rotated left one and inverted. */
    ckx("the first is the power-up start", m.ngot > 0 ? m.got[0] : 0, 0x04);
    ckx("the second is the terminator", m.ngot > 1 ? m.got[1] : 0, 0x02);

    printf("\na key comes out in the wire format\n");
    m.ngot = 0;
    ck("the key was queued", amigachips_kbd_key(k, 0x20, 0) == 1);
    pump(k, &m, 2000);
    /* 'A' is raw code $20: ~((0x20 << 1) | 0) = 0xbf */
    ckx("rotated left one and inverted", m.ngot > 0 ? m.got[0] : 0, 0xbf);

    printf("\nand the key-up is the same code with the flag set\n");
    m.ngot = 0;
    ck("queued", amigachips_kbd_key(k, 0x20, 1) == 1);
    pump(k, &m, 2000);
    /* up: $A0 -> rotate left -> $41 -> invert -> $BE */
    ckx("the up flag arrives LAST, in bit 0",
        m.ngot > 0 ? m.got[0] : 0, 0xbe);

    printf("\nkeys queue up behind the handshake\n");
    m.ngot = 0;
    amigachips_kbd_key(k, 0x21, 0);
    amigachips_kbd_key(k, 0x22, 0);
    amigachips_kbd_key(k, 0x23, 0);
    pump(k, &m, 4000);
    ck("all three arrived", m.ngot == 3);
    ckx("in order (1)", m.ngot > 0 ? m.got[0] : 0, 0xbd);
    ckx("in order (2)", m.ngot > 1 ? m.got[1] : 0, 0xbb);
    ckx("in order (3)", m.ngot > 2 ? m.got[2] : 0, 0xb9);

    /*
     * The HRM's "Out-of-Sync Condition": a single 1 bit every 143 ms
     * until a handshake answers, then $F9, then THE SAME CODE. A
     * keyboard that sent $F9 and stopped there lost the key -- and a
     * lost key RELEASE is a key AmigaOS repeats until another arrives.
     */
    printf("\nwithout an acknowledge it resyncs, says so and sends it again\n");
    m.ngot = 0;
    m.deaf = 1;                     /* the machine has gone away */
    amigachips_kbd_key(k, 0x24, 0);
    pump(k, &m, 300000);
    ckx("the key went out once", m.ngot > 0 ? m.got[0] : 0, 0xb7);
    ckx("then two single 1 bits, 143 ms apart", (unsigned)m.bits, 2);
    ck("and it says it lost one", amigachips_kbd_code_lost(k) == 1);
    m.deaf = 0;                     /* ...and is back */
    pump(k, &m, 1300000);
    ck("four bytes in all", m.ngot == 4);
    ckx("the resync bits made a byte of ones",
        m.ngot > 1 ? m.got[1] : 0xff, 0x00);
    ckx("then $F9, the lost-code report", m.ngot > 2 ? m.got[2] : 0, 0x0c);
    ckx("then the key AGAIN", m.ngot > 3 ? m.got[3] : 0, 0xb7);
    ck("and the loss is over", amigachips_kbd_code_lost(k) == 0);

    printf("\nthe clock can stop when there is nothing to do\n");
    m.ngot = 0;
    pump(k, &m, 500000);   /* longer than the 143 ms resend */
    ck("idle once the queue has drained", amigachips_kbd_idle(k) == 1);
    amigachips_kbd_key(k, 0x25, 0);
    ck("and busy again the moment a key arrives",
       amigachips_kbd_idle(k) == 0);

    amigachips_kbd_free(k);
    return fails - before;
}

int main(void)
{
    int core, pads;

    printf("the keyboard library: what a host has to get right\n");

    /*
     * BOTH WAYS ROUND, as test_cia.c does: the core with its two
     * "pull" outputs, and the MCU through its connector, where KDAT
     * is one wire with an open-drain end on each side of it. The
     * machine at the other end below is the same either way, which is
     * the point -- if the pads are right, a host cannot tell.
     */
    core = run("the core, with pull outputs", amigachips_kbd_new());
    pads = run("the MCU, through its connector",
               amigachips_kbd_new_pins());
    printf("\ncore %d failure(s), pads %d failure(s)\n", core, pads);
    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    return fails ? 1 : 0;
}
