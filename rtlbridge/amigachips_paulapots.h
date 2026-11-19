/*
 * amigachips_paulapots.h - Paula's pot ports, behind a C interface.
 *
 * rtl/paula8364/paula_pots.sv: POTGO, the four paddle counters, and the
 * two extra button inputs on each controller port.
 *
 * ALMOST NOTHING USED PADDLES and almost everything uses these as the
 * extra mouse buttons -- on a standard Amiga mouse the RIGHT button is
 * on port 0's Y pin and the MIDDLE button on its X pin, both read
 * through POTGOR. (The left button is not here at all: it is CIA-A
 * PA6.) So the plain-input path is the one software hits every time it
 * looks at the mouse, and the one a host has to get right.
 *
 * The pins are {RY, RX, LY, LX} -- port 1 Y, port 1 X, port 0 Y, port 0
 * X -- which is the order their bit pairs appear in POTGO. A button
 * PRESSED pulls its pin LOW.
 *
 * AND THE PINS ARE SAMPLED ONCE A SCANLINE, POTGOR's DAT bits as much
 * as the counters: the chip has a register between the pin and the bus.
 * So a host that sets a pin and reads POTGOR in the same breath reads
 * the PREVIOUS line's level, and a host that never calls
 * amigachips_paulapots_hsync() has buttons that never change at all --
 * which looks exactly like a dead chip from the other side. Tick first,
 * then read.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#ifndef AMIGACHIPS_PAULAPOTS_H
#define AMIGACHIPS_PAULAPOTS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AmigaChipsPaulaPots AmigaChipsPaulaPots;

AmigaChipsPaulaPots *amigachips_paulapots_new(void);
void amigachips_paulapots_free(AmigaChipsPaulaPots *p);
void amigachips_paulapots_reset(AmigaChipsPaulaPots *p);

/* $012 POT0DAT, $014 POT1DAT, $016 POTGOR read; $034 POTGO written. */
uint16_t amigachips_paulapots_read(AmigaChipsPaulaPots *p, unsigned addr);
void amigachips_paulapots_write(AmigaChipsPaulaPots *p, unsigned addr,
                                uint16_t val);

/* The four pin levels, {RY, RX, LY, LX} in bits 3..0: 1 = released. */
void amigachips_paulapots_set_pins(AmigaChipsPaulaPots *p, unsigned level);

/* The counters count scanlines while charging; a host that has no
 * paddles still has to tick, or a program that starts a conversion and
 * waits for the count to stop changing waits for ever. */
void amigachips_paulapots_hsync(AmigaChipsPaulaPots *p, unsigned lines);

#ifdef __cplusplus
}
#endif

#endif
