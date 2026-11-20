/*
 * amigachips_colortable.h - Denise's colour registers, behind a C
 * interface.
 *
 * rtl/denise8362/denise_colortable.sv, built as AGA (Lisa): 256
 * registers of 24 bits, the LOCT half-writes, the BPLCON3 bank, extra
 * half-brite, and hold-and-modify in both its sizes. It is the last
 * stage of Denise's pixel pipeline -- a colour index in, a colour out
 * -- and it is where three of the Amiga's display modes actually
 * live.
 *
 * TWO WAYS TO USE IT, because the modes are not alike:
 *
 *   * NORMAL and EXTRA HALF-BRITE are a function of the index alone,
 *     so a host can ask the chip for the whole table at once --
 *     amigachips_colortable_lut() -- and then look pixels up itself.
 *     That is 64 evaluations a line rather than one a pixel, and it
 *     is exact, because half-brite IS a function of the index.
 *   * HOLD AND MODIFY is not: a HAM pixel changes one component of
 *     the pixel BEFORE it, so the chip holds a colour across the line
 *     and the host must feed it the indices in order, with
 *     amigachips_colortable_line_start() at the left edge.
 *
 * WHAT A HOST HAS TO GET RIGHT:
 *
 *   * THE REGISTERS ARE WRITE-ONLY on an OCS Denise and readable on
 *     AGA, which is why this build is the AGA one: a host that wants
 *     to read a colour back can, and an OCS guest that never writes
 *     BPLCON3 gets the OCS behaviour anyway.
 *   * AN OCS WRITE FILLS BOTH NIBBLES. A 4-bit $F becomes $FF and not
 *     $F0, so white is white; a host that shifted the 4 bits up by
 *     four would darken every colour on the screen by a sixteenth.
 *   * EHB IS SIX PLANES, NOT HAM, NOT DUAL PLAYFIELD. The chip takes
 *     that as an input because it cannot see BPLCON0.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#ifndef AMIGACHIPS_COLORTABLE_H
#define AMIGACHIPS_COLORTABLE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AmigaChipsColorTable AmigaChipsColorTable;

/* `aga` picks the part: a Lisa's 256 registers of 24 bits, or a
 * Denise's 32 of twelve. */
AmigaChipsColorTable *amigachips_colortable_new(int aga);
void amigachips_colortable_free(AmigaChipsColorTable *c);
void amigachips_colortable_reset(AmigaChipsColorTable *c);

/* A COLORxx write, by byte offset: $180..$1BE. */
void amigachips_colortable_write(AmigaChipsColorTable *c, unsigned addr,
                                 uint16_t val);

/* BPLCON3's colour bank and LOCT, which say which 32 registers a
 * write lands in and whether it is the low nibbles. */
void amigachips_colortable_set_bank(AmigaChipsColorTable *c, unsigned bank,
                                    int loct);

/* The whole table as 24-bit colours, `n` entries. With `ehb` set the
 * entries from 32 up are the half-bright ones, which is what six
 * bitplanes without HAM means. */
void amigachips_colortable_lut(AmigaChipsColorTable *c, int ehb,
                               unsigned n, uint32_t *out);

/* Hold and modify: the left edge of a line, then one pixel at a time
 * in order. `planes` is 6 or 8 and chooses which HAM it is. */
void amigachips_colortable_line_start(AmigaChipsColorTable *c);
uint32_t amigachips_colortable_ham(AmigaChipsColorTable *c, unsigned index,
                                   int planes);

#ifdef __cplusplus
}
#endif

#endif
