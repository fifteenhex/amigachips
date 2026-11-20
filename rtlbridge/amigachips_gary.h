/*
 * amigachips_gary.h - Gary (5719), behind a C interface.
 *
 * rtl/gary5719/gary5719.sv: the A500 and A2000 bus decoder. It is the
 * chip that says what every address in the machine IS -- chip RAM,
 * the ROM, the custom chips, the CIAs, the clock -- and the chip that
 * puts the ROM over address 0 at reset so the CPU can fetch its
 * vectors.
 *
 * AN EMULATOR CANNOT ROUTE ITS CYCLES THROUGH A DECODER, and should
 * not pretend to: QEMU resolves an address through a tree of memory
 * regions long before any device sees it, and putting a verilated
 * chip in that path would cost more than the machine it emulates.
 * What a decoder can still do -- and what this interface is for -- is
 * ANSWER THE QUESTION:
 *
 *   * which select does this address assert? A host with a memory map
 *     of its own can ask the chip whether the two agree, which is a
 *     check nothing else in an emulator performs;
 *   * and with OVL set, is address 0 the ROM or the chip RAM? That one
 *     is not a check but a decision, and it is the chip's: the overlay
 *     is Gary's doing on every machine that has one.
 *
 * SEVEN ADDRESS PINS, A23..A17, which is the real part's decode
 * granularity: 128 KB. An interface that took a byte address and
 * pretended to more would be inventing pins.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#ifndef AMIGACHIPS_GARY_H
#define AMIGACHIPS_GARY_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AmigaChipsGary AmigaChipsGary;

/* The selects, as amigachips_gary_decode() reports them. */
#define AC_GARY_RAM     (1u << 0)   /* chip RAM, expansion included */
#define AC_GARY_ROM     (1u << 1)   /* the Kickstart */
#define AC_GARY_RGA     (1u << 2)   /* the custom chips */
#define AC_GARY_CIA     (1u << 3)   /* a 6800-style cycle: the CIAs */
#define AC_GARY_RTCR    (1u << 4)   /* the clock, read */
#define AC_GARY_RTCW    (1u << 5)   /* ...and written */
#define AC_GARY_BLS     (1u << 6)   /* the blitter slowdown */
#define AC_GARY_DTACK   (1u << 7)   /* the chip is ending the cycle */

AmigaChipsGary *amigachips_gary_new(void);

/* ...or the part in the socket: rtl/gary5719/gary5719_pins.sv, where
 * /DTACK, /RESET and /HALT are open drain rather than "pull" outputs
 * and every other pin has its real drive type. Same interface. */
AmigaChipsGary *amigachips_gary_new_pins(void);
int amigachips_gary_is_pins(const AmigaChipsGary *g);
void amigachips_gary_free(AmigaChipsGary *g);

/* The ROM overlay, which comes from CIA-A port A bit 0. */
void amigachips_gary_set_ovl(AmigaChipsGary *g, int ovl);

/* Expansion RAM fitted (/EXP), and a card overriding the decode
 * (/OVR). Both are board inputs and both are active low on the part;
 * these take them the way a host thinks of them: 1 = present. */
void amigachips_gary_set_exp(AmigaChipsGary *g, int present);
void amigachips_gary_set_ovr(AmigaChipsGary *g, int overriding);

/*
 * What this address is, as a mask of AC_GARY_*. `rw` is 1 for a read;
 * it matters, because the ROM is read-only and the clock has separate
 * read and write strobes.
 */
uint32_t amigachips_gary_decode(AmigaChipsGary *g, uint32_t addr, int rw);

#ifdef __cplusplus
}
#endif

#endif
