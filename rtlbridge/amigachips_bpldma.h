/*
 * amigachips_bpldma.h - Agnus's bitplane DMA, behind a C interface.
 *
 * rtl/agnus8367/agnus_bpldma.sv: the six bitplane pointers, the two
 * modulos, and the two windows that decide where a display is.
 *
 * TWO WINDOWS, AND THEY ARE NOT THE SAME THING, which is the part
 * every emulator gets wrong once. The DISPLAY window (DIWSTRT /
 * DIWSTOP) is where Denise may put pixels on the screen; the DATA
 * FETCH window (DDFSTRT / DDFSTOP) is where Agnus fetches the words,
 * and it has to start EARLIER, because the shifters need loading
 * before anything can be shown. A host that conflates them gets a
 * display of the right size in the wrong place.
 *
 * THE BEAM DRIVES IT. The engine is clocked by colour clocks and the
 * fetches fall where the fetch window puts them, so the interface is
 * a LINE at a time: hand it the line number, and every word it asks
 * for comes back through a callback with the plane it belongs to --
 * which is what a host needs, because the order words arrive in is
 * the chip's business and not the host's.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#ifndef AMIGACHIPS_BPLDMA_H
#define AMIGACHIPS_BPLDMA_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AmigaChipsBplDma AmigaChipsBplDma;

typedef struct {
    /* A word the engine asked for: chip RAM at `addr`, for `plane`. */
    void (*fetch)(void *opaque, int plane, uint32_t addr);
    void *opaque;
} AmigaChipsBplDmaOps;

AmigaChipsBplDma *amigachips_bpldma_new(const AmigaChipsBplDmaOps *ops);
void amigachips_bpldma_free(AmigaChipsBplDma *b);
void amigachips_bpldma_reset(AmigaChipsBplDma *b);

/* The registers: BPLxPTH/L, BPL1MOD, BPL2MOD, DIWSTRT/STOP,
 * DDFSTRT/STOP. */
void amigachips_bpldma_write(AmigaChipsBplDma *b, unsigned addr,
                             uint16_t val);

/*
 * BPLCON0's bitplane count and its HIRES bit, which neither block can
 * see: the engine needs the count to know how many words a line is,
 * and the slot allocator needs both to know how many slots of each
 * group a display takes -- one word per plane per word period, which
 * is eight colour clocks in lores and four in hires.
 */
void amigachips_bpldma_set_mode(AmigaChipsBplDma *b, unsigned bpu,
                                int hires);

/*
 * One scanline: `ccks` colour clocks of beam at line `vpos`, with
 * every fetch handed to the callback. Returns how many words it
 * asked for -- zero on a line outside the display window, which is
 * the engine's decision and not the host's.
 */
unsigned amigachips_bpldma_line(AmigaChipsBplDma *b, unsigned vpos,
                                unsigned ccks);

/* Is this line inside the display window? The chip's answer. */
int amigachips_bpldma_diw_line(const AmigaChipsBplDma *b);

#ifdef __cplusplus
}
#endif

#endif
