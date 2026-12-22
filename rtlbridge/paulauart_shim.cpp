/*
 * paulauart_shim.cpp - amigachips_paulauart.h over Paula's UART.
 *
 * The chip is rtl/paula8364/paula_uart.sv. The wrapper is the OTHER
 * END OF THE CABLE: a UART of its own, in C, sharing the chip's bit
 * period because that is what a null-modem cable with both ends set
 * the same amounts to.
 *
 * Both halves are deliberately dumb:
 *
 *   * the receiver watches TXD for a start bit, then samples the
 *     MIDDLE of each of the next 8 (or 9, with SERPER's LONG bit) bit
 *     periods, LSB first, as every asynchronous receiver does;
 *   * the transmitter holds a start bit, the data bits LSB first and a
 *     stop bit on RXD, one bit period each.
 *
 * AND NOTHING IS CLOCKED WHILE NOTHING IS HAPPENING. The chip has no
 * counters that matter when the transmitter is empty and the line is
 * idle, so amigachips_paulauart_run() returns without touching the
 * model unless there is something in flight. A serial port nobody is
 * using costs its host nothing, which matters when the alternative is
 * three and a half million evaluations a second.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include "amigachips_paulauart.h"
#include "amigachips_models.h"

#include "Vpaula_uart.h"
#include "verilated.h"

#include <cstdlib>

#define A_SERDATR   0x018
#define A_SERDAT    0x030
#define A_SERPER    0x032

#define SERDATR_TSRE    (1 << 12)
#define SERDATR_TBE     (1 << 13)

struct AmigaChipsPaulaUart {
    Vpaula_uart *top;
    AmigaChipsPaulaUartOps ops;

    unsigned bitper;            /* colour clocks per bit, from SERPER */
    int longmode;

    /* the cable's receiving end: what the chip is sending */
    int rx_state;               /* 0 idle, 1 framing */
    unsigned rx_phase;          /* colour clocks into the current bit */
    int rx_bits;
    uint16_t rx_word;

    /* the cable's sending end: what the host wants the chip to hear */
    int tx_state;               /* 0 idle, 1 sending */
    unsigned tx_phase;
    int tx_bits;
    uint16_t tx_frame;          /* start bit, data, stop, LSB first */

    int tbe, rbf;
    int pending;                /* SERDAT written, not yet picked up */
};

static void step(AmigaChipsPaulaUart *u, int cck)
{
    Vpaula_uart *t = u->top;

    t->cck = cck;
    t->eval();
    t->clk = 0;
    t->eval();
    t->clk = 1;
    t->eval();
    u->tbe |= t->txint;
    u->rbf |= t->rxint;
    t->cck = 0;
    t->eval();
}

/* One colour clock: the enable high for a clock, then low for one. */
static void colour(AmigaChipsPaulaUart *u)
{
    step(u, 1);
    step(u, 0);
}

/* The receiving end of the cable, a bit period at a time. */
static void cable_rx(AmigaChipsPaulaUart *u)
{
    Vpaula_uart *t = u->top;
    unsigned want = u->longmode ? 9 : 8;

    if (u->rx_state == 2) {
        /*
         * WAIT FOR THE LINE TO GO IDLE before looking for the next
         * start bit. The last data bit may well be a zero -- 'A' ends
         * in one -- and a receiver that re-armed on the sample it had
         * just taken would frame a second character out of the stop
         * bit and whatever followed.
         */
        if (t->txd) {
            u->rx_state = 0;
        }
        return;
    }
    if (!u->rx_state) {
        if (!t->txd) {                  /* a start bit */
            u->rx_state = 1;
            u->rx_phase = 0;
            u->rx_bits = 0;
            u->rx_word = 0;
        }
        return;
    }

    u->rx_phase++;
    /*
     * Sample in the middle of each data bit: 1.5 periods in, then one.
     * AT OR PAST, not equal: SERPER can be written while a character
     * is on the wire, and a shorter period puts the next sample point
     * behind rx_phase. With an equality the receiver never sampled
     * again, every later character was lost and the cable said "busy"
     * for ever -- which made the host run it a frame at a time on
     * every access (acct's UART test, after cia.b.alarm). The
     * character in flight arrives garbled, as on a real cable.
     */
    if (u->rx_phase >= u->bitper + u->bitper / 2 +
                       (unsigned)u->rx_bits * u->bitper) {
        if ((unsigned)u->rx_bits < want) {
            u->rx_word |= (t->txd ? 1 : 0) << u->rx_bits;
            u->rx_bits++;
        }
        if ((unsigned)u->rx_bits == want) {
            if (u->ops.tx_byte) {
                u->ops.tx_byte(u->ops.opaque, u->rx_word);
            }
            u->rx_state = 2;
        }
    }
}

/* ...and the sending end. */
static void cable_tx(AmigaChipsPaulaUart *u)
{
    Vpaula_uart *t = u->top;

    if (!u->tx_state) {
        t->rxd = 1;                     /* idle high */
        return;
    }
    t->rxd = (u->tx_frame >> u->tx_bits) & 1;
    u->tx_phase++;
    if (u->tx_phase >= u->bitper) {
        u->tx_phase = 0;
        u->tx_bits++;
        if (u->tx_bits > (u->longmode ? 10 : 9)) {
            u->tx_state = 0;
            t->rxd = 1;
        }
    }
}

extern "C" {

AmigaChipsPaulaUart *amigachips_paulauart_new(
    const AmigaChipsPaulaUartOps *ops)
{
    AmigaChipsPaulaUart *u =
        (AmigaChipsPaulaUart *)calloc(1, sizeof(*u));

    if (!u || !ops) {
        free(u);
        return NULL;
    }
    u->ops = *ops;
    u->top = AC_NEW(Vpaula_uart);
    u->top->clk = 0;
    u->top->rst = 1;
    u->top->cck = 0;
    u->top->we = 0;
    u->top->addr = 0;
    u->top->din = 0;
    u->top->uartbrk = 0;
    u->top->rbf_mirror = 0;
    u->top->rxd = 1;
    u->top->eval();
    amigachips_paulauart_reset(u);
    return u;
}

void amigachips_paulauart_free(AmigaChipsPaulaUart *u)
{
    if (!u) {
        return;
    }
    delete u->top;
    free(u);
}

void amigachips_paulauart_reset(AmigaChipsPaulaUart *u)
{
    u->top->rst = 1;
    colour(u);
    colour(u);
    u->top->rst = 0;
    u->top->eval();
    u->bitper = 1;
    u->longmode = 0;
    u->rx_state = 0;
    u->tx_state = 0;
    u->pending = 0;
    u->tbe = 0;
    u->rbf = 0;
}

uint16_t amigachips_paulauart_read(AmigaChipsPaulaUart *u, unsigned addr)
{
    Vpaula_uart *t = u->top;

    t->we = 0;
    t->addr = (addr >> 1) & 0xff;
    t->eval();
    return t->dout_oe ? t->dout : 0;
}

void amigachips_paulauart_write(AmigaChipsPaulaUart *u, unsigned addr,
                                uint16_t val)
{
    Vpaula_uart *t = u->top;

    t->addr = (addr >> 1) & 0xff;
    t->we = 1;
    t->din = val;
    t->eval();
    step(u, 0);
    t->we = 0;
    t->eval();

    if ((addr & 0x1ff) == A_SERDAT) {
        /*
         * THE TRANSMITTER DOES NOT START UNTIL THE NEXT COLOUR CLOCK,
         * so TSRE still says "empty" at this moment. A host that asked
         * the chip whether it was busy right after the write would be
         * told no, run it for nothing, and leave the character sitting
         * in the register for ever.
         */
        u->pending = 1;
    } else if ((addr & 0x1ff) == A_SERPER) {
        /* THE CABLE TAKES ITS RATE FROM THE SAME REGISTER the chip
         * does: one bit every SERPER+1 colour clocks. */
        u->bitper = (val & 0x7fff) + 1;
        u->longmode = (val >> 15) & 1;
    }
}

int amigachips_paulauart_rx(AmigaChipsPaulaUart *u, uint8_t byte)
{
    unsigned bits = u->longmode ? 9 : 8;

    if (u->tx_state) {
        return 0;
    }
    /* start bit low, the data LSB first, then the stop bit high */
    u->tx_frame = (uint16_t)(((uint16_t)byte << 1) | (1u << (bits + 1)));
    u->tx_bits = 0;
    u->tx_phase = 0;
    u->tx_state = 1;
    return 1;
}

int amigachips_paulauart_rx_ready(const AmigaChipsPaulaUart *u)
{
    return !u->tx_state;
}

int amigachips_paulauart_busy(const AmigaChipsPaulaUart *u)
{
    Vpaula_uart *t = u->top;

    if (u->tx_state || u->rx_state || u->pending) {
        return 1;
    }
    /* The transmitter: TSRE clear means the shift register has
     * something in it, and TBE clear means a word is waiting in the
     * buffer behind it. BOTH: a polled writer puts the next word in
     * while the last is still shifting, so when the shifter empties
     * (TSRE back to 1) the buffer is still full, and a host that looked
     * only at TSRE stopped clocking the chip with a word in it (Linux's
     * early console printed one character and spun on TBE for ever). */
    t->we = 0;
    t->addr = A_SERDATR >> 1;
    t->eval();
    return ((t->dout & SERDATR_TSRE) && (t->dout & SERDATR_TBE)) ? 0 : 1;
}

unsigned amigachips_paulauart_run(AmigaChipsPaulaUart *u, unsigned cck)
{
    unsigned n = 0;

    while (n < cck && amigachips_paulauart_busy(u)) {
        cable_tx(u);
        colour(u);
        cable_rx(u);
        if (u->pending) {
            u->top->we = 0;
            u->top->addr = A_SERDATR >> 1;
            u->top->eval();
            if (!(u->top->dout & SERDATR_TSRE)) {
                u->pending = 0;     /* the chip has taken it */
            }
        }
        n++;
    }
    return n;
}

int amigachips_paulauart_take_tbe(AmigaChipsPaulaUart *u)
{
    int v = u->tbe;

    u->tbe = 0;
    return v;
}

int amigachips_paulauart_take_rbf(AmigaChipsPaulaUart *u)
{
    int v = u->rbf;

    u->rbf = 0;
    return v;
}

void amigachips_paulauart_set_rbf(AmigaChipsPaulaUart *u, int rbf)
{
    u->top->rbf_mirror = rbf ? 1 : 0;
    u->top->eval();
}

void amigachips_paulauart_set_break(AmigaChipsPaulaUart *u, int brk)
{
    u->top->uartbrk = brk ? 1 : 0;
    u->top->eval();
}

}
