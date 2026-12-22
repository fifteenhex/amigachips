/*
 * amigachips_copper.h - Agnus's copper, behind a C interface.
 *
 * rtl/agnus8367/agnus_copper.sv: the three-instruction display
 * coprocessor that runs from chip RAM in its own DMA slots,
 * synchronised to the beam. MOVE, WAIT, SKIP, CDANG and all.
 *
 * ITS PACING IS THE BEAM, which is what makes this interface
 * different from the blitter's. The copper has no colour-clock enable
 * -- it advances when it is granted a DMA slot -- so the host runs it
 * by WALKING THE BEAM past it: amigachips_copper_run_frame() steps
 * vpos and hpos across a frame and hands over each fetch, and every
 * MOVE the copper performs comes back through a callback with the
 * beam position it happened at. That is exactly what a renderer needs
 * to replay a list that changes the palette half way down the screen.
 *
 * TWO CHIP LIMITS WORTH KNOWING, because they look like bugs:
 *
 *   * A WAIT LANDS ON AN EVEN COLOUR CLOCK. The comparison is
 *     {vpos[7:0], hpos[7:0]} against {VP, HP, 0}, so HP's low bit is
 *     forced to zero -- which is why this interface walks the beam two
 *     colour clocks at a time by default and loses nothing by it.
 *   * VPOS BIT 8 TAKES NO PART, so a list cannot wait past line 255
 *     without waiting twice. Both are the chip's, not this bridge's.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#ifndef AMIGACHIPS_COPPER_H
#define AMIGACHIPS_COPPER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AmigaChipsCopper AmigaChipsCopper;

typedef struct {
    /* One instruction word out of chip RAM, by BYTE address. */
    uint16_t (*mem_read)(void *opaque, uint32_t addr);

    /* A MOVE the copper performed, and where the beam was. */
    void (*reg_write)(void *opaque, unsigned reg, uint16_t val,
                      unsigned vpos, unsigned hpos);

    void *opaque;
} AmigaChipsCopperOps;

/*
 * `ecs` picks the part, and the difference is CDANG (COPCON bit 1):
 * on an OCS Agnus it lets the copper write $040..$07E as well as
 * $080 up, on an ECS or AGA one it lets it write every register.
 * Without CDANG both stop below $080.
 */
AmigaChipsCopper *amigachips_copper_new(const AmigaChipsCopperOps *ops,
                                       int ecs);
void amigachips_copper_free(AmigaChipsCopper *c);
void amigachips_copper_reset(AmigaChipsCopper *c);

/* $080 COP1LCH .. $08A COPJMP2, and $02E COPCON. Writing either
 * COPJMP is a strobe: it loads the PC and restarts. */
void amigachips_copper_write(AmigaChipsCopper *c, unsigned addr,
                             uint16_t val);

/* DMACON's DMAEN and COPEN together, and the blitter's busy line,
 * which a WAIT without BFD waits for as well. */
void amigachips_copper_set_dma(AmigaChipsCopper *c, int ena);
void amigachips_copper_set_blitter_busy(AmigaChipsCopper *c, int busy);

/*
 * Walk the beam across a frame, running the copper as it goes. The
 * vertical blank restarts the list from COP1LC, which is why a copper
 * list runs again every frame without being told to.
 *
 * `stride` is the colour clocks per step; 2 is the chip's own
 * resolution and 0 means 2. Returns the number of steps taken.
 */
unsigned amigachips_copper_run_frame(AmigaChipsCopper *c, unsigned lines,
                                     unsigned ccks_per_line,
                                     unsigned stride);

/*
 * ...or `n` lines of it from line `first`, for a host that keeps the
 * copper level with the beam rather than running a frame at once.
 * Line 0 begins with the vertical blank's restart from COP1LC, so
 * lines 0..n-1 run in any number of pieces take exactly the steps
 * run_frame() takes for a frame of n lines.
 */
unsigned amigachips_copper_run_lines(AmigaChipsCopper *c, unsigned first,
                                     unsigned n, unsigned ccks_per_line,
                                     unsigned stride);

/*
 * ...or colour clocks `h0` up to (not including) `h1` of line `vpos`:
 * a host that lets the CPU see the copper's effects where the beam is
 * runs it up to the beam's colour clock, not to the end of the line.
 * Pieces of a line at the same stride take the steps the whole line
 * does; (0, 0) starts with the vertical blank's restart.
 */
unsigned amigachips_copper_run_part(AmigaChipsCopper *c, unsigned vpos,
                                    unsigned h0, unsigned h1,
                                    unsigned stride);

#ifdef __cplusplus
}
#endif

#endif
