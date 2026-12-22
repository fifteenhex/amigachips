/*
 * amigachips_agnusdma.h - Agnus's display DMA, behind a C interface.
 *
 * FOUR BLOCKS, because on the real chip they are four blocks that
 * cannot be separated: the bitplane fetch engine
 * (rtl/agnus8367/agnus_bpldma.sv), the sprite engine
 * (agnus_sprdma.sv), the pointers both of them fetch from
 * (agnus_ptrdma.sv) and the SLOT ALLOCATOR that paces all of it
 * (agnus_dma.sv). A host that bridged them one at a time would have
 * to invent the arbitration between them, and the arbitration is the
 * interesting part -- "display DMA outranks sprite DMA in certain
 * conditions" means a wide display eats the sprite slots and the
 * sprites lose their data, which is a real Amiga behaviour and comes
 * out of this bridge for free.
 *
 * TWO WINDOWS, AND THEY ARE NOT THE SAME THING, which is the part
 * every emulator gets wrong once. The DISPLAY window (DIWSTRT /
 * DIWSTOP) is where Denise may put pixels on the screen; the DATA
 * FETCH window (DDFSTRT / DDFSTOP) is where Agnus fetches the words,
 * and it has to start EARLIER, because the shifters need loading
 * before anything can be shown. A host that conflates them gets a
 * display of the right size in the wrong place.
 *
 * THE BEAM DRIVES IT. The engines are clocked by colour clocks and
 * the fetches fall where the windows and the slots put them, so the
 * interface is a LINE at a time: hand it the line number and every
 * word comes back through a callback -- the bitplane words with the
 * plane they belong to, and the sprite words as the register writes
 * the chip makes into Denise, which is what the sprite engine's
 * output actually is.
 *
 * WHAT A HOST HAS TO GET RIGHT:
 *
 *   * RUN THE WHOLE FRAME, not just the displayed lines. A sprite's
 *     list is read during vertical blank -- the engine picks up a
 *     POS/CTL pair on the LAST line of blanking -- so a host that
 *     starts at the top of the display has sprites that never start.
 *     `vblank` and `vblend` are inputs for that reason.
 *   * THE SPRITE ENGINE WRITES INTO DENISE AND NOTHING ELSE. It does
 *     not say where a sprite is or whether it is visible: it writes
 *     SPRxPOS, SPRxCTL, SPRxDATA and SPRxDATB over the RGA bus and
 *     Denise does the rest. The arming rule is Denise's too -- a
 *     DATA write arms a sprite for its line, a CTL write disarms it
 *     -- and a host drawing the pixels itself has to follow it.
 *   * A LINE OUTSIDE THE DISPLAY WINDOW FETCHES NOTHING, and that is
 *     the chip's decision, not the host's: ask it with
 *     amigachips_agnusdma_diw_line().
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#ifndef AMIGACHIPS_AGNUSDMA_H
#define AMIGACHIPS_AGNUSDMA_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AmigaChipsAgnusDma AmigaChipsAgnusDma;

typedef struct {
    /* A bitplane word the engine asked for: chip RAM at `addr`, for
     * `plane`. The host puts it where it keeps that plane's line. */
    void (*bpl_fetch)(void *opaque, int plane, uint32_t addr);

    /* A sprite word, which the engine needs back: it parses the
     * control words itself. Chip RAM at `addr`, big-endian word. */
    uint16_t (*read16)(void *opaque, uint32_t addr);

    /* A write the sprite engine made into Denise over the RGA bus:
     * SPR0POS ($140) to SPR7DATB ($17E), by byte address. */
    void (*rga_write)(void *opaque, unsigned reg, uint16_t val);

    void *opaque;
} AmigaChipsAgnusDmaOps;

/*
 * `ecs` and `aga` pick the fetch engine, which is three parts: ALICE
 * (aga; `ecs` is implied) has eight bitplane pointers, FMODE and chip
 * RAM page mode; an ECS Agnus has six pointers and DIWHIGH ($1E4),
 * the display window's high bits as real registers; an OCS one has
 * six pointers and neither. The sprite engine, the pointers and the
 * allocator are the same part on all three.
 */
AmigaChipsAgnusDma *amigachips_agnusdma_new(const AmigaChipsAgnusDmaOps *ops,
                                            int ecs, int aga);
void amigachips_agnusdma_free(AmigaChipsAgnusDma *a);
void amigachips_agnusdma_reset(AmigaChipsAgnusDma *a);

/*
 * The registers, by byte address: BPLxPTH/L, BPL1MOD, BPL2MOD,
 * DIWSTRT/STOP, DDFSTRT/STOP, SPRxPTH/L, SPRxPOS, SPRxCTL and DMACON.
 * Every one of them goes to whichever block owns it, which is the
 * chip's business and not the host's.
 */
void amigachips_agnusdma_write(AmigaChipsAgnusDma *a, unsigned addr,
                               uint16_t val);

/*
 * BPLCON0's bitplane count and its HIRES bit, which neither block can
 * see: the engine needs the count to know how many words a line is,
 * and the slot allocator needs both to know how many slots of each
 * group a display takes -- one word per plane per word period, which
 * is eight colour clocks in lores and four in hires.
 */
void amigachips_agnusdma_set_mode(AmigaChipsAgnusDma *a, unsigned bpu,
                                  int hires);

/*
 * ...and BPLCON0's SHRES (bit 6), ECS and AGA: a super-hires word
 * period of two colour clocks, in the fetch engine and the allocator
 * both. An OCS part has no SHRES and the bridge ties it low, as the
 * chip does. Separate from set_mode() so a host that never draws
 * super-hires need not know it exists.
 */
void amigachips_agnusdma_set_shres(AmigaChipsAgnusDma *a, int shres);

/*
 * One scanline: `ccks` colour clocks of beam at line `vpos`, with
 * every fetch handed to the callbacks. `vblank` says this line is in
 * vertical blanking and `vblend` that it is the LAST line of it,
 * which is when the sprite engine picks up its first control words.
 * Returns how many bitplane words it asked for.
 */
unsigned amigachips_agnusdma_line(AmigaChipsAgnusDma *a, unsigned vpos,
                                  unsigned ccks, int vblank, int vblend);
/*
 * PART OF A LINE: colour clocks `h0` up to (not including) `h1` of a
 * line of `ccks`. A host that has other things happening on the line
 * -- the copper moving a pointer, the CPU writing a register -- runs
 * the beam up to each of them and then makes the write, which is what
 * the chip sees. Running 0..ccks in any number of pieces is the same
 * as one call to amigachips_agnusdma_line().
 */
unsigned amigachips_agnusdma_line_part(AmigaChipsAgnusDma *a, unsigned vpos,
                                       unsigned h0, unsigned h1,
                                       unsigned ccks, int vblank, int vblend);

/*
 * CLOCK EVERY COLOUR CLOCK, whether or not the chip can act on it.
 * Off by default: the fetch engine's state moves on a register write,
 * a granted fetch and the end of a line, and the sprite engine's on
 * the start of a line and a granted fetch, so the clock is skipped
 * where neither can change -- which is most of a line and most of the
 * cost. That is a property of the RTL rather than an approximation,
 * and this exists so a host can prove it: run a frame each way and
 * compare. test_agnusdma.c does, and prints what each costs.
 */
void amigachips_agnusdma_clock_every(AmigaChipsAgnusDma *a, int on);

/*
 * BEAMCON0's HARDDIS, already resolved against the two programmable
 * enables -- which is agnus_beam.sv's job, not this block's: see
 * amigachips_beam.h. With it set the fetch window's HARDWARE limits
 * are off and DDFSTRT and DDFSTOP are obeyed as written, which is
 * what a programmable display needs. An OCS machine never has it.
 */
void amigachips_agnusdma_set_harddis(AmigaChipsAgnusDma *a, int on);

/*
 * WHERE THE LINE'S FETCH BEGAN: the colour clock of the start of the
 * fetch unit its first bitplane word belongs to, or -1 if the line
 * fetched none. That is DDFSTRT on most lines -- but not where the
 * fetch window opened somewhere else: at the hard start ($18) when
 * agnus_bpldma.sv's DDF flip-flop carried over from the line before (a
 * DDFSTOP the line never reaches, AGA), or wherever HARDDIS lets it.
 * A host placing the fetched pixels on the screen wants this, not the
 * register.
 */
int amigachips_agnusdma_fetch_start(const AmigaChipsAgnusDma *a);

/* Is this line inside the display window? The chip's answer. */
int amigachips_agnusdma_diw_line(const AmigaChipsAgnusDma *a);

#ifdef __cplusplus
}
#endif

#endif
