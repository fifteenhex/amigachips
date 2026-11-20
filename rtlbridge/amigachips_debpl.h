/*
 * amigachips_debpl.h - Denise's bitplane shifters, behind a C
 * interface.
 *
 * rtl/denise8362/denise_bitplanes.sv: the six (or eight) shift
 * registers, BPLCON1's scroll, the dual-playfield split, and the AGA
 * widths. Agnus fetches a word per plane and writes it to BPLxDAT;
 * this is what turns those words into one colour index per pixel,
 * MSB first, all planes in lockstep.
 *
 * WHAT A HOST GETS THAT IT DID NOT HAVE. A renderer can pull the bits
 * out of the fetched words itself -- qemu-amiga did for years -- and
 * get the right answer for a screen that does not scroll and has one
 * playfield. BPLCON1 and DBLPF are the two things that arithmetic
 * cannot do without becoming this block, and they are why it is here.
 *
 * WHAT A HOST HAS TO GET RIGHT:
 *
 *   * BPL1DAT IS THE TRIGGER. Agnus writes the planes highest-first
 *     and BPL1DAT last, and that last write loads every shifter at
 *     once. A host that wrote them in the other order would shear the
 *     planes apart by a few pixels each -- colour fringing on every
 *     vertical edge.
 *   * A FETCH IS ONE, TWO OR FOUR WORDS per plane on AGA, and the
 *     words of one fetch go to the SAME register one after another:
 *     the shifter assembles them and shows 16, 32 or 64 pixels.
 *   * THE SCROLL COMES OUT OF THE SHIFTER, not out of an offset. A
 *     delayed playfield shows the END of the previous fetch in its
 *     first pixels, which is exactly why the fetch window opens
 *     before the display window on a real machine.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#ifndef AMIGACHIPS_DEBPL_H
#define AMIGACHIPS_DEBPL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AmigaChipsDeBpl AmigaChipsDeBpl;

/* `aga` picks the part: eight planes and the wide fetches, or six. */
AmigaChipsDeBpl *amigachips_debpl_new(int aga);
void amigachips_debpl_free(AmigaChipsDeBpl *d);
void amigachips_debpl_reset(AmigaChipsDeBpl *d);

/* BPLCON0 ($100), BPLCON1 ($102) and FMODE ($1FC) -- and BPLxDAT, if
 * a host wants to write them itself rather than through _fetch(). */
void amigachips_debpl_write(AmigaChipsDeBpl *d, unsigned addr,
                            uint16_t val);

/*
 * ONE FETCH'S WORTH OF PIXELS. `w` holds `nplanes * wpf` words, plane
 * by plane with plane 1 first and the words of each plane in fetch
 * order; `wpf` is 1, 2 or 4 as FMODE says. The shim writes them in
 * the chip's own order -- highest plane first, BPL1DAT last -- and
 * then clocks 16 * wpf pixels out.
 *
 * `idx` takes the colour index for each of those pixels. `pf1` and
 * `pf2` take the two playfields' own indices and may be NULL; they
 * are only interesting with DBLPF set, where the index alone is not
 * the whole answer and the priority block has to decide.
 *
 * Returns the number of pixels written.
 */
unsigned amigachips_debpl_fetch(AmigaChipsDeBpl *d, const uint16_t *w,
                                unsigned nplanes, unsigned wpf,
                                uint8_t *idx, uint8_t *pf1, uint8_t *pf2);

/* What the chip makes of BPLCON0: the plane count, HIRES and DBLPF.
 * A host that has its own copy can check it against these. */
unsigned amigachips_debpl_bpu(const AmigaChipsDeBpl *d);
int amigachips_debpl_hires(const AmigaChipsDeBpl *d);
int amigachips_debpl_dblpf(const AmigaChipsDeBpl *d);

#ifdef __cplusplus
}
#endif

#endif
