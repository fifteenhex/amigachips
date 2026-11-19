/*
 * amigachips_paulauart.h - Paula's serial port, behind a C interface.
 *
 * rtl/paula8364/paula_uart.sv: SERPER, SERDAT, SERDATR, the
 * transmitter, the receiver and the two interrupts.
 *
 * THIS ONE IS BIT-SERIAL, which is what makes its interface different
 * from the register blocks. The chip has a TXD pin and an RXD pin and
 * a bit rate of its own -- one bit every SERPER+1 colour clocks, which
 * is why Amiga baud rates are the odd numbers they are and why a PAL
 * machine and an NTSC one disagree about what 9600 baud is. So the
 * host supplies COLOUR CLOCKS and this shim is the other end of the
 * cable: it frames the bits the chip sends into bytes and serialises
 * the bytes a host gives it back onto the chip's RXD.
 *
 * The other end of a real cable is a UART too, and it has to agree
 * about the baud rate. This one takes its rate from the same SERPER
 * the chip does, which is what a null-modem cable with both ends set
 * the same amounts to -- and it is the honest arrangement, because the
 * alternative is a host deciding for itself where the bits are.
 *
 * WHAT A HOST HAS TO GET RIGHT:
 *
 *   * THE STOP BIT IS SOFTWARE'S. SERDAT is not "the byte to send":
 *     the shift register shifts right and transmission ends when it
 *     reads zero, so the stop bit is whatever highest bit software
 *     set. To send 8-bit data a program writes $100 | byte. A host
 *     that strips the $100 leaves the transmitter stopping as soon as
 *     the last 1 bit has gone.
 *   * RBF COMES FROM THE INTERRUPT CONTROLLER, not from here. SERDATR
 *     bit 14 is INTREQ bit 11, so the flag is cleared by clearing the
 *     interrupt and not by reading SERDATR -- which means the host has
 *     to feed paula_int's view of it back in.
 *   * TIME ONLY PASSES WHEN THE HOST SAYS SO. Nothing in this block
 *     moves without colour clocks, so a host that forgets to run it
 *     has a serial port that never finishes sending a character and a
 *     guest that waits for ever.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#ifndef AMIGACHIPS_PAULAUART_H
#define AMIGACHIPS_PAULAUART_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AmigaChipsPaulaUart AmigaChipsPaulaUart;

typedef struct {
    /* A character the chip has finished sending, framed off its TXD. */
    void (*tx_byte)(void *opaque, uint16_t word);
    void *opaque;
} AmigaChipsPaulaUartOps;

AmigaChipsPaulaUart *amigachips_paulauart_new(
    const AmigaChipsPaulaUartOps *ops);
void amigachips_paulauart_free(AmigaChipsPaulaUart *u);
void amigachips_paulauart_reset(AmigaChipsPaulaUart *u);

/* $018 SERDATR read; $030 SERDAT, $032 SERPER written. */
uint16_t amigachips_paulauart_read(AmigaChipsPaulaUart *u, unsigned addr);
void amigachips_paulauart_write(AmigaChipsPaulaUart *u, unsigned addr,
                                uint16_t val);

/* Hand a character to the other end of the cable. Returns 0 if the
 * line is still busy with the last one. */
int amigachips_paulauart_rx(AmigaChipsPaulaUart *u, uint8_t byte);

/* Is the receiver's line free for another character? */
int amigachips_paulauart_rx_ready(const AmigaChipsPaulaUart *u);

/* Let time pass. Returns the colour clocks actually used -- which is
 * zero when there is nothing to do, so a host may call this as often
 * as it likes. */
unsigned amigachips_paulauart_run(AmigaChipsPaulaUart *u, unsigned cck);

/* Is there anything in flight? A host can skip the clock when not. */
int amigachips_paulauart_busy(const AmigaChipsPaulaUart *u);

/* The two interrupts, latched since the last call: TBE and RBF. */
int amigachips_paulauart_take_tbe(AmigaChipsPaulaUart *u);
int amigachips_paulauart_take_rbf(AmigaChipsPaulaUart *u);

/* INTREQ bit 11 as the interrupt controller holds it (SERDATR bit 14),
 * and ADKCON bit 11, the break. */
void amigachips_paulauart_set_rbf(AmigaChipsPaulaUart *u, int rbf);
void amigachips_paulauart_set_break(AmigaChipsPaulaUart *u, int brk);

#ifdef __cplusplus
}
#endif

#endif
