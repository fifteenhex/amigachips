/*
 * amigachips_desprites.h - Denise's half of the sprites, behind a C
 * interface.
 *
 * TWO BLOCKS, because a sprite pixel is not finished until something
 * has decided whether it is in front of the playfield:
 *
 *   rtl/denise8362/denise_sprites.sv  - the eight shift registers,
 *       the horizontal comparison, arming and disarming, ATTACH, and
 *       the AGA widths;
 *   rtl/denise8362/denise_priority.sv - BPLCON2's priority fields,
 *       which of the playfield and the sprites wins each pixel, and
 *       the colour index that comes out.
 *
 * AGNUS HAS THE OTHER HALF. The vertical comparison, the list walk
 * and the fetches are agnus_sprdma.sv -- see amigachips_agnusdma.h --
 * and what arrives here is what Agnus wrote into SPRxPOS, SPRxCTL,
 * SPRxDATA and SPRxDATB. A host that has both bridges has the whole
 * sprite path between them.
 *
 * WHAT A HOST HAS TO GET RIGHT:
 *
 *   * A SPRITE COSTS WHAT IT COVERS. The blocks are per PIXEL, which
 *     would be eleven milliseconds a frame if every pixel went
 *     through them -- but a sprite is sixteen pixels wide (or 32 or
 *     64 on AGA), so a host that walks only the pixels a sprite
 *     covers pays for those and no more. amigachips_desprites_span()
 *     is that walk, and the host works out where to put it from
 *     SPRxPOS, which it has.
 *   * THE WALK IS IN ORDER. The eight sprites share one horizontal
 *     position, so the span has to run from the leftmost sprite to
 *     the rightmost; jumping backwards would leave another sprite's
 *     shift register half way through its pixels.
 *   * HSTART IS IN LORES PIXELS and the comparison is against colour
 *     clocks: SPRxPOS holds bits 8..1 and SPRxCTL bit 0 is the odd
 *     lores pixel, which moves the sprite half a colour clock right.
 *     A host that treated the whole nine bits as a colour clock would
 *     put every sprite at twice its programmed position.
 *   * THE PLAYFIELD IS AN INPUT. The priority block compares the two
 *     of them, so a host that wants the right answer in front of a
 *     playfield has to hand over the bitplane bits for each pixel of
 *     the span -- which is what it is drawing anyway.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#ifndef AMIGACHIPS_DESPRITES_H
#define AMIGACHIPS_DESPRITES_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AmigaChipsDeSprites AmigaChipsDeSprites;

/* `aga` picks the part: a Lisa's 64-bit shifters and eight-plane
 * comparison, or a Denise's sixteen and six. */
AmigaChipsDeSprites *amigachips_desprites_new(int aga);
void amigachips_desprites_free(AmigaChipsDeSprites *d);
void amigachips_desprites_reset(AmigaChipsDeSprites *d);

/*
 * The registers, by byte address: SPR0POS ($140) to SPR7DATB ($17E),
 * BPLCON2 ($104), BPLCON3 ($106), BPLCON4 ($10C) and FMODE ($1FC).
 * Both blocks see every write, which is what the register bus does.
 */
void amigachips_desprites_write(AmigaChipsDeSprites *d, unsigned addr,
                                uint16_t val);

/*
 * One span of pixels, starting at colour clock `hpos`. `pf` is the
 * playfield's bitplane bits for each pixel and `out` takes the colour
 * index the chip decides on -- 0 where nothing is in front of the
 * background, 16..31 for a sprite, the playfield's own index
 * otherwise. `ppc` is pixels per colour clock: 2 in lores, 4 in
 * hires.
 *
 * `hires` is for the arithmetic only; the blocks do not see it.
 */
void amigachips_desprites_span(AmigaChipsDeSprites *d, unsigned hpos,
                               unsigned npix, unsigned ppc,
                               const uint8_t *pf, uint8_t *out);

/*
 * ...and the same walk, saying for each pixel WHICH SPRITES ARE
 * SHOWING A PIXEL THERE: bit n for sprite n, a non-zero pixel of an
 * armed sprite (denise_sprites.sv's `active`). That is what the
 * collision detector is fed, and it is not recoverable from `out`,
 * which is only the sprite that WON. `out` and `active` may each be
 * NULL.
 */
void amigachips_desprites_span_active(AmigaChipsDeSprites *d, unsigned hpos,
                                      unsigned npix, unsigned ppc,
                                      const uint8_t *pf, uint8_t *out,
                                      uint8_t *active);

/* Is any sprite armed? A host with nothing to draw can skip the walk
 * entirely, and on most lines of most screens that is the answer. */
int amigachips_desprites_any(const AmigaChipsDeSprites *d);

#ifdef __cplusplus
}
#endif

#endif
