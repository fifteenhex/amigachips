/*
 * test_paulauart.c - does the serial LIBRARY work?
 *
 * The chip is checked in tb/tb_paula_uart.cpp. This is the host's
 * view, and the host here is THE OTHER END OF THE CABLE: a UART that
 * has to agree with this one about where the bits are. What a host
 * gets wrong is the frame -- the stop bit is software's, not the
 * chip's -- and the clock: nothing moves in this block without colour
 * clocks, so a host that forgets to run it has a port that never
 * finishes a character and a guest that waits for ever.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include <stdio.h>
#include <string.h>
#include "amigachips_paulauart.h"

#define A_SERDATR   0x018
#define A_SERDAT    0x030
#define A_SERPER    0x032

#define SERDATR_OVRUN   (1 << 15)
#define SERDATR_RBF     (1 << 14)
#define SERDATR_TBE     (1 << 13)
#define SERDATR_TSRE    (1 << 12)

/* 9600 baud on a PAL machine is 3546895/9600 - 1 = 368 */
#define SERPER_9600 368

static int fails;

static void ck(const char *w, int ok)
{
    printf(ok ? "  ok   %s\n" : "  FAIL %s\n", w);
    if (!ok) {
        fails++;
    }
}

static uint16_t sent[16];
static unsigned sent_n;

static void tx_byte(void *opaque, uint16_t word)
{
    if (sent_n < 16) {
        sent[sent_n++] = word;
    }
}

int main(void)
{
    AmigaChipsPaulaUartOps ops = { tx_byte, NULL };
    AmigaChipsPaulaUart *u = amigachips_paulauart_new(&ops);
    uint16_t datr;
    unsigned used;

    printf("paula's serial port: a cable with a UART at each end\n");

    printf("\nnothing happens without colour clocks\n");
    amigachips_paulauart_write(u, A_SERPER, SERPER_9600);
    ck("an idle port costs its host nothing",
       amigachips_paulauart_run(u, 100000) == 0);
    ck("and says it is idle", !amigachips_paulauart_busy(u));

    printf("\na character out, at the rate SERPER sets\n");
    /*
     * THE STOP BIT IS SOFTWARE'S: $100 | byte is how every Amiga
     * program sends eight bits, and a host that strips it leaves the
     * transmitter stopping as soon as the last 1 bit has gone.
     */
    sent_n = 0;
    amigachips_paulauart_write(u, A_SERDAT, 0x100 | 'A');
    ck("the chip is busy now", amigachips_paulauart_busy(u));
    used = amigachips_paulauart_run(u, 20 * (SERPER_9600 + 1));
    ck("a character arrived at the other end", sent_n == 1);
    if (sent_n) {
        ck("and it is the one that was sent", sent[0] == 'A');
    } else {
        fails++;
    }
    ck("TBE asked for the next one", amigachips_paulauart_take_tbe(u));
    ck("it took about ten bit periods",
       used > 9 * (SERPER_9600 + 1) && used < 12 * (SERPER_9600 + 1));

    printf("\nand SERDATR says what the transmitter is doing\n");
    datr = amigachips_paulauart_read(u, A_SERDATR);
    ck("the shift register is empty again", (datr & SERDATR_TSRE) != 0);
    ck("and so is the buffer", (datr & SERDATR_TBE) != 0);

    printf("\na character in, framed by the cable\n");
    ck("the line is free", amigachips_paulauart_rx_ready(u));
    ck("the host hands one over", amigachips_paulauart_rx(u, 'z'));
    ck("which makes the port busy again", amigachips_paulauart_busy(u));
    amigachips_paulauart_run(u, 20 * (SERPER_9600 + 1));
    ck("RBF fired", amigachips_paulauart_take_rbf(u));
    /*
     * RBF IN SERDATR IS THE INTERRUPT CONTROLLER'S, not this block's:
     * bit 14 mirrors INTREQ bit 11, so it is cleared by clearing the
     * interrupt and not by reading SERDATR. A host that does not feed
     * it back has a serial port whose received-data flag never sets.
     */
    amigachips_paulauart_set_rbf(u, 1);
    datr = amigachips_paulauart_read(u, A_SERDATR);
    ck("SERDATR says a word arrived", (datr & SERDATR_RBF) != 0);
    ck("and it is the one sent", (datr & 0xff) == 'z');
    amigachips_paulauart_set_rbf(u, 0);
    ck("clearing the interrupt clears the flag",
       (amigachips_paulauart_read(u, A_SERDATR) & SERDATR_RBF) == 0);

    printf("\nand a second one on top of an unread first is an overrun\n");
    amigachips_paulauart_set_rbf(u, 1);
    amigachips_paulauart_rx(u, 'q');
    amigachips_paulauart_run(u, 20 * (SERPER_9600 + 1));
    datr = amigachips_paulauart_read(u, A_SERDATR);
    ck("OVRUN is set", (datr & SERDATR_OVRUN) != 0);
    amigachips_paulauart_set_rbf(u, 0);

    printf("\na longer word, which is what SERPER's top bit is for\n");
    amigachips_paulauart_reset(u);
    amigachips_paulauart_write(u, A_SERPER, 0x8000 | SERPER_9600);
    sent_n = 0;
    amigachips_paulauart_write(u, A_SERDAT, 0x200 | 0x1ff);
    amigachips_paulauart_run(u, 24 * (SERPER_9600 + 1));
    ck("nine bits crossed", sent_n == 1 && sent[0] == 0x1ff);

    /*
     * SERPER WRITTEN WHILE A CHARACTER IS ON THE WIRE, which is what
     * acct's UART test does: it sets SERPER 99 while the last character
     * of the line before is still going out at 9600. The cable's
     * receiver sampled on rx_phase EQUAL to the next bit's position,
     * and a shorter period put that position behind it: it never
     * sampled again, every later character was lost, and the bridge
     * said "busy" for ever -- so the host ran it a frame at a time on
     * every access and the whole machine crawled. The character in
     * flight may arrive garbled, as on a real cable; the ones after it
     * must arrive.
     */
    printf("\nSERPER changed in the middle of a character\n");
    {
        int all = 1;

        for (unsigned mid = 100; mid < 3700; mid += 250) {
            amigachips_paulauart_reset(u);
            amigachips_paulauart_write(u, A_SERPER, SERPER_9600);
            amigachips_paulauart_write(u, A_SERDAT, 0x100 | '\n');
            amigachips_paulauart_run(u, mid);
            amigachips_paulauart_write(u, A_SERPER, 99);
            amigachips_paulauart_run(u, 20000);
            sent_n = 0;
            amigachips_paulauart_write(u, A_SERDAT, 0x155);
            amigachips_paulauart_run(u, 20000);
            amigachips_paulauart_write(u, A_SERPER, SERPER_9600);
            amigachips_paulauart_write(u, A_SERDAT, 0x100 | 'A');
            amigachips_paulauart_run(u, 200000);
            if (sent_n != 2 || sent[0] != 0x55 || sent[1] != 'A' ||
                amigachips_paulauart_busy(u)) {
                printf("       SERPER 99 %u clocks in: %u sent, busy %d\n",
                       mid, sent_n, amigachips_paulauart_busy(u));
                all = 0;
            }
        }
        ck("every character after the change arrives, and the cable goes idle",
           all);
    }

    printf("\na polled writer: the next word goes in as soon as TBE says so\n");
    /*
     * Linux's early console and exec's RawPutChar write SERDAT, then spin
     * on SERDATR's TBE. The second word lands while the first is still
     * shifting out; when the first has gone (TSRE back to 1) the second
     * is still in the buffer (TBE 0), and the port is NOT idle. A host
     * that took "TSRE went 0" to mean "the word was taken" stopped
     * clocking the chip there, and the second word sat for ever.
     */
    amigachips_paulauart_reset(u);
    amigachips_paulauart_write(u, A_SERPER, SERPER_9600);
    sent_n = 0;
    {
        const char *msg = "Linux";
        unsigned i, spins = 0;
        for (i = 0; msg[i]; i++) {
            amigachips_paulauart_write(u, A_SERDAT, 0x100 | (uint8_t)msg[i]);
            for (;;) {
                amigachips_paulauart_run(u, 3);
                if (amigachips_paulauart_read(u, A_SERDATR) & SERDATR_TBE) break;
                if (++spins > 100000) break;
            }
        }
        amigachips_paulauart_run(u, 20 * (SERPER_9600 + 1));
        ck("five words written back to back all arrive", sent_n == 5);
        ck("in order", sent_n == 5 && sent[0] == 'L' && sent[4] == 'x');
        ck("and the port is idle afterwards", !amigachips_paulauart_busy(u));
    }

    amigachips_paulauart_free(u);
    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    return fails ? 1 : 0;
}
