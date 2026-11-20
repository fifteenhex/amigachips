/*
 * amigachips_denise.h - Denise, behind a C interface.
 *
 * rtl/denise8362/denise8362.sv: the bitplane shifters and their
 * scroll, the eight sprites, the playfield priority and dual
 * playfield, the collision detector, the colour table with HAM and
 * EHB, the border and the colour burst. Everything between a
 * bitplane word and a pixel.
 *
 * IT IS A PIXEL PIPELINE, so this interface is a pixel pipeline: one
 * call per pixel, in order, along a line. There is no way to ask it
 * for pixel 100 without having asked for the 99 before it -- the
 * shifters, the HAM hold register and the sprite comparators all
 * carry state along the line, which is the whole reason the chip
 * looks the way it does.
 *
 * WHAT A HOST HAS TO GET RIGHT:
 *
 *   * AGNUS FEEDS IT. Denise has no memory port: the bitplane words
 *     arrive as writes to BPL1DAT..BPL6DAT, which Agnus does once per
 *     sixteen pixels, and WRITING BPL1DAT IS WHAT STARTS A LINE --
 *     Agnus writes the other planes first and BPL1DAT last, and that
 *     write loads every shifter. A host that writes them in the other
 *     order shifts out the previous word on every plane but one.
 *   * THE WINDOW IS AGNUS'S TOO. Inside it the chip shows the
 *     playfield, outside it the border, and the chip is told which by
 *     a pin rather than working it out.
 *   * AND SO IS THE BEAM. hpos and line_start come from Agnus; Denise
 *     counts nothing but pixels.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#ifndef AMIGACHIPS_DENISE_H
#define AMIGACHIPS_DENISE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AmigaChipsDenise AmigaChipsDenise;

/* WHICH PART: the 8362 itself, a Super Denise (ECS) or a LISA (AGA).
 * The pins differ as well as the silicon -- Super Denise has no
 * 32-bit data path and Lisa has the board's option straps on top. */
#define AC_DENISE_8362   0
#define AC_DENISE_SUPER  1
#define AC_DENISE_LISA   2

AmigaChipsDenise *amigachips_denise_new(int part);

/* ...or the same three parts in their sockets: D(0:15) is one
 * bidirectional bus, and the colour comes out as PINS -- four bits a
 * channel on an OCS or ECS Denise, eight on a Lisa, which is what the
 * package carries whatever the core computed. */
AmigaChipsDenise *amigachips_denise_new_pins(int part);
int amigachips_denise_is_pins(const AmigaChipsDenise *d);
void amigachips_denise_free(AmigaChipsDenise *d);
void amigachips_denise_reset(AmigaChipsDenise *d);

/* Any of Denise's registers, by byte offset: BPLCON0..3, BPLxDAT,
 * the sprite registers, COLORxx, DIWSTRT/STOP. */
void amigachips_denise_write(AmigaChipsDenise *d, unsigned addr,
                             uint16_t val);
uint16_t amigachips_denise_read(AmigaChipsDenise *d, unsigned addr);

/* The start of a scanline, and the display window as Agnus has it. */
void amigachips_denise_line_start(AmigaChipsDenise *d);
void amigachips_denise_set_window(AmigaChipsDenise *d, int inside);

/* One pixel: returns the 24-bit colour on the pins. `hpos` is the
 * beam's position, which the sprites compare against. */
uint32_t amigachips_denise_pixel(AmigaChipsDenise *d, unsigned hpos);

/* What the rest of the machine reads off it. */
int amigachips_denise_hires(const AmigaChipsDenise *d);

#ifdef __cplusplus
}
#endif

#endif
