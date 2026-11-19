/*
 * amigachips_paulafloppy.h - Paula's disk block, behind a C interface.
 *
 * rtl/paula8364/paula_floppy.sv: the bit shifter, the sync-word
 * comparator, the DMA engine, the DSKLEN interlock and ADKCON.
 *
 * PAULA DOES NOT DO MFM, which is the first thing a host has to
 * believe. This chip shifts RAW BITS to and from the drive; the MFM
 * encoding and decoding are trackdisk.device's, in software. So the
 * host supplies a BIT STREAM -- whatever is under the head -- and the
 * chip finds the sync word in it, frames the words and counts them.
 *
 * WHAT A HOST HAS TO GET RIGHT:
 *
 *   * THE SYNC SEARCH IS BIT-ALIGNED. That is the whole point of
 *     DSKSYNC: a host that scans its track buffer for a sync word two
 *     bytes at a time finds only the syncs that happen to be
 *     word-aligned, and every custom loader ever written depends on
 *     the ones that are not.
 *   * DSKLEN MUST BE WRITTEN TWICE. Bit 15 set, twice in a row, before
 *     DMA starts -- an interlock so that one stray write cannot start
 *     a disk WRITE and destroy a disk. The chip does it; a host that
 *     starts on the first write has removed a safety feature.
 *   * THE DMA IS A HANDSHAKE, one word per request, and on a real
 *     machine Agnus services it in the disk slots. Here the host is
 *     Agnus: it also owns DSKPT, because every DMA pointer in the
 *     machine lives in Agnus and none of them is in Paula.
 *   * A WRITE'S DSKBLK COMES BEFORE ITS LAST BITS. The length counts
 *     words FETCHED from memory and the shift register is one word
 *     behind them, so the interrupt arrives while the last word is
 *     still going to the head. amigachips_paulafloppy_run() turns the
 *     disk a little further while the write gate is open; a host that
 *     stopped the motor on the interrupt would truncate every track
 *     it wrote by two words.
 *   * A READ THAT FINDS NOTHING NEVER FINISHES, as on hardware -- no
 *     disk, no motor, or a sync word that is not on this track. So
 *     amigachips_paulafloppy_run() takes a budget in bit cells and
 *     returns having done nothing, rather than spinning for ever.
 *
 * THE BIT RATE IS NOT THE CHIP'S HERE. The core takes the colour
 * clocks per bit cell as a parameter, because the real divisor is not
 * documented anywhere this project has found; this build uses TWO
 * colour clocks per cell rather than the seven that 2 us works out to
 * (two, and not one, so that the cell still has a middle for the
 * drive to sample in).
 * What is being borrowed from the chip is the bit ENGINE -- the sync
 * search, the framing, the counting, the interlock -- and the host
 * supplies the timing from its own clock, as it already did. Anything
 * that depends on the real cell time (precompensation, a loader timing
 * a gap) is not modelled by this bridge and would need the seven back.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#ifndef AMIGACHIPS_PAULAFLOPPY_H
#define AMIGACHIPS_PAULAFLOPPY_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AmigaChipsPaulaFloppy AmigaChipsPaulaFloppy;

typedef struct {
    /* The drive: one raw bit per cell, and where the written ones go.
     * `gate` is /WRGATE -- the head is only energised while it is up. */
    int (*rd_bit)(void *opaque);
    void (*wr_bit)(void *opaque, int bit, int gate);

    /* Chip RAM, through the pointer the HOST owns: Agnus's DSKPT. */
    void (*dma_write)(void *opaque, uint16_t word);
    uint16_t (*dma_read)(void *opaque);

    void *opaque;
} AmigaChipsPaulaFloppyOps;

AmigaChipsPaulaFloppy *amigachips_paulafloppy_new(
    const AmigaChipsPaulaFloppyOps *ops);
void amigachips_paulafloppy_free(AmigaChipsPaulaFloppy *f);
void amigachips_paulafloppy_reset(AmigaChipsPaulaFloppy *f);

/* The registers: $008 DSKDATR, $010 ADKCONR, $01A DSKBYTR read;
 * $024 DSKLEN, $026 DSKDAT, $07E DSKSYNC, $09E ADKCON written. */
uint16_t amigachips_paulafloppy_read(AmigaChipsPaulaFloppy *f,
                                     unsigned addr);
void amigachips_paulafloppy_write(AmigaChipsPaulaFloppy *f, unsigned addr,
                                  uint16_t val);

/* Turn the disk under the head for up to `max_cells` bit cells, or
 * until the block finishes. Returns the cells actually used. */
unsigned amigachips_paulafloppy_run(AmigaChipsPaulaFloppy *f,
                                    unsigned max_cells);

/* The two interrupt pulses, latched since the last call. */
int amigachips_paulafloppy_take_dskblk(AmigaChipsPaulaFloppy *f);
int amigachips_paulafloppy_take_dsksyn(AmigaChipsPaulaFloppy *f);

/* ADKCON lives in this block and three others need its bits. */
uint16_t amigachips_paulafloppy_adkcon(const AmigaChipsPaulaFloppy *f);

#ifdef __cplusplus
}
#endif

#endif
