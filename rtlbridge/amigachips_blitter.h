/*
 * amigachips_blitter.h - Agnus's blitter, behind a C interface.
 *
 * rtl/agnus8367/agnus_blitter.sv: three source channels, one
 * destination, an arbitrary boolean function of the three, barrel
 * shifters on two of them, a fill mode and descending mode. The
 * single most-used piece of the chipset after the display itself --
 * every window an Amiga drags and every sprite a game scrolls is
 * this.
 *
 * IT IS A BUS MASTER, like the Super DMAC and unlike the register
 * blocks: it asks for a word at a time and the host supplies chip
 * RAM. One grant, one word, which is exactly what Agnus gives it in
 * the blitter's DMA slots.
 *
 * WHAT A HOST HAS TO GET RIGHT:
 *
 *   * BLTSIZE STARTS THE BLIT. Writing it is not configuration, it is
 *     a command, and the blit runs from that write -- so a host that
 *     writes the size before the pointers blits from wherever the
 *     pointers last were.
 *   * THE ADDRESS IS A WORD ADDRESS, 20 bits of it: Agnus addresses
 *     chip RAM and nothing else, which is why a blit cannot touch
 *     fast RAM on any Amiga ever made.
 *   * NO LINE MODE. BLTCON1's LINE bit is a recorded gap in this core
 *     (see doc/agnus8367.md), so a host still has to draw lines
 *     itself and must not hand a line blit to this one.
 *   * THE BLIT TAKES TIME on a real machine -- one memory slot per
 *     word per channel -- and this interface lets the host decide how
 *     much of it to spend at once. Running it to completion in the
 *     BLTSIZE write is what every emulator does and what software
 *     mostly cannot tell, because it waits for BBUSY or the
 *     interrupt.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#ifndef AMIGACHIPS_BLITTER_H
#define AMIGACHIPS_BLITTER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AmigaChipsBlitter AmigaChipsBlitter;

typedef struct {
    /* Chip RAM, by BYTE address, which is what the host thinks in. */
    uint16_t (*mem_read)(void *opaque, uint32_t addr);
    void (*mem_write)(void *opaque, uint32_t addr, uint16_t val);
    void *opaque;
} AmigaChipsBlitterOps;

/*
 * `ecs` picks the part: an ECS or AGA Agnus has BLTCON0L ($05A),
 * BLTSIZV ($05C) and BLTSIZH ($05E, which starts a big blit); an OCS
 * one has not, and a write to them there lands on nothing.
 */
AmigaChipsBlitter *amigachips_blitter_new(const AmigaChipsBlitterOps *ops,
                                         int ecs);
void amigachips_blitter_free(AmigaChipsBlitter *b);
void amigachips_blitter_reset(AmigaChipsBlitter *b);

/* Any of the blitter's registers, by byte offset in the chip space.
 * $058 BLTSIZE starts a blit. */
void amigachips_blitter_write(AmigaChipsBlitter *b, unsigned addr,
                              uint16_t val);

/* DMACON's DMAEN and BLTEN, together: the blitter does nothing
 * without them, which is how software stops one. */
void amigachips_blitter_set_dma(AmigaChipsBlitter *b, int ena);

/* Give the blitter up to `max_cycles` clocks. Returns the clocks
 * used; a host that wants the blit finished calls it with a budget
 * and checks amigachips_blitter_busy(). */
unsigned amigachips_blitter_run(AmigaChipsBlitter *b, unsigned max_cycles);

int amigachips_blitter_busy(const AmigaChipsBlitter *b);   /* BBUSY */
int amigachips_blitter_zero(const AmigaChipsBlitter *b);   /* BZERO */
int amigachips_blitter_take_irq(AmigaChipsBlitter *b);     /* the BLIT int */

#ifdef __cplusplus
}
#endif

#endif
