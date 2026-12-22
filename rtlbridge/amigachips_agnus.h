/*
 * amigachips_agnus.h - the WHOLE of Agnus, behind a C interface.
 *
 * rtl/agnus8367/agnus_alice.sv and everything under it: the beam
 * counters, the copper, the blitter, the slot allocator, the bitplane
 * and sprite fetch engines, every pointer in the machine, and the
 * DRAM controller that talks to chip RAM. Not a block -- the CHIP,
 * with the real pins between its parts.
 *
 * THIS IS THE OTHER WAY TO BRIDGE A CHIP, and it is here so that the
 * difference can be measured rather than argued about. Every other
 * header in this directory takes a BLOCK and gives the host a
 * transaction -- a line of fetches, a blit, a frame of copper -- and
 * the host supplies what the chip level would have supplied. This one
 * takes the chip and gives the host its PINS: a register bus, the
 * DRAM strobes, and the RGA bus that the chipset's registers travel
 * on.
 *
 * WHAT IT COSTS, and the number is the point: a colour clock is
 * EIGHT master clocks here, because the DRAM controller inside needs
 * six states to do a memory cycle, where a block's `mem_req`/`mem_ack`
 * interface needs one evaluation. test_agnus.c measures a frame at
 * about 136 ms -- seven frames' worth of time -- against about 10 ms
 * for the same fetches through amigachips_agnusdma.h. That is why
 * qemu-amiga uses the blocks and this exists beside them.
 *
 * WHAT A HOST HAS TO GET RIGHT:
 *
 *   * THE MEMORY IS DRAM, not a bus. /RAS falling puts the ROW on
 *     `dram_addr` and /CAS falling the COLUMN, and the word address
 *     is {row, col} -- bits 20..11 and 10..1. A host answers a read
 *     by having the word ready when /CAS falls.
 *   * EIGHT CLOCKS A COLOUR CLOCK, with `cck` high on the first.
 *     Fewer and the memory cycle does not fit; the chip reports it as
 *     an overrun and loses a fetch.
 *   * THE CHIP WRITES ITS OWN REGISTERS. What comes out of the RGA
 *     bus is what Denise and Paula see: BPLxDAT, SPRxPOS and the
 *     rest, and the copper's MOVEs as well. A host that also walked
 *     the copper list itself would do everything twice.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#ifndef AMIGACHIPS_AGNUS_H
#define AMIGACHIPS_AGNUS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AmigaChipsAgnus AmigaChipsAgnus;

typedef struct {
    /* Chip RAM, by WORD address. The chip addresses nothing else. */
    uint16_t (*read16)(void *opaque, uint32_t word_addr);
    void (*write16)(void *opaque, uint32_t word_addr, uint16_t val);
    /* A register the chip wrote over the RGA bus, by byte address. */
    void (*rga_write)(void *opaque, unsigned reg, uint16_t val);
    void *opaque;
} AmigaChipsAgnusOps;

/* WHICH PART. The three share a package and a pinout and differ
 * inside: a Fat Agnus, a Fatter (ECS) one with BEAMCON0 and the
 * programmable beam, and an Alice with eight planes and FMODE. */
#define AC_AGNUS_FAT    0
#define AC_AGNUS_ECS    1
#define AC_AGNUS_ALICE  2
/* ...and the original 8367, which exists only as a pad layer in this
 * repo: the part an A1000 has, beside the Fat, the Fatter and Alice.
 * Only amigachips_agnus_new_pins() accepts it. */
#define AC_AGNUS_8367   3

/*
 * ...AND WHICH ONE OF IT: `chip_id` is VPOSR bits 14..8 on a PAL
 * machine and `ram_512k` the chip RAM the part addresses, in 512 KB
 * units. Each is a parameter of the core, so each pair is a separate
 * build, and the library has these:
 *
 *   AC_AGNUS_FAT    $00, 1 (512 KB)      the 8371 Fat Agnus
 *   AC_AGNUS_ECS    $20, 2 (1 MB)        the 8372A Fatter Agnus
 *                   $22, 4 (2 MB)        the 2 MB 8375
 *   AC_AGNUS_ALICE  $22, 4               an Alice as the core's default
 *                   $23, 4               the Alice every AGA machine
 *                                        here declares
 *
 * Anything else returns NULL rather than the nearest build: a host
 * that got a 1 MB part for a 2 MB machine would see a fetch above
 * 1 MB wrap in the chip and nowhere else.
 */
AmigaChipsAgnus *amigachips_agnus_new(const AmigaChipsAgnusOps *ops,
                                      int part, unsigned chip_id,
                                      unsigned ram_512k);

/*
 * ...or the part in its socket. AGNUS HAS ONE DATA BUS: the core has
 * cpu_din, dout, mem_din, mem_dout and rga_data, and the package has
 * D(0:15) carrying every one of them in turn -- which is why the
 * register read below cannot report an enable the way the core's can.
 * The sync pins are bidirectional as well, because a genlocked
 * machine takes its sync from outside.
 */
AmigaChipsAgnus *amigachips_agnus_new_pins(const AmigaChipsAgnusOps *ops,
                                           int part, unsigned chip_id,
                                           unsigned ram_512k);
int amigachips_agnus_is_pins(const AmigaChipsAgnus *a);
void amigachips_agnus_free(AmigaChipsAgnus *a);
void amigachips_agnus_reset(AmigaChipsAgnus *a);

/* A 68000 write to a custom register, by byte address. */
void amigachips_agnus_write(AmigaChipsAgnus *a, unsigned reg, uint16_t val);
/* ...and a read, for the registers Agnus answers: VPOSR, VHPOSR,
 * DMACONR. `oe` says whether the chip answered at all. */
uint16_t amigachips_agnus_read(AmigaChipsAgnus *a, unsigned reg, int *oe);

/*
 * HOW MANY MASTER CLOCKS A COLOUR CLOCK IS. Eight is enough for a
 * 16-bit fetch -- the memory cycle is six states -- and NOT enough
 * for an AGA one: a 64-bit fetch is four cycles on this core's
 * 16-bit memory interface and will not fit in eight clocks, so the
 * chip reports an overrun and loses the rest of the fetch. A host
 * driving an Alice with FMODE set wants 32, and pays four times the
 * time for it. The default is eight.
 */
void amigachips_agnus_set_clocks(AmigaChipsAgnus *a, unsigned clks);

/* Run the chip for `ccks` colour clocks. */
void amigachips_agnus_run(AmigaChipsAgnus *a, unsigned ccks);

unsigned amigachips_agnus_vpos(const AmigaChipsAgnus *a);
unsigned amigachips_agnus_hpos(const AmigaChipsAgnus *a);

/* How many memory cycles the chip has done, which is what a slot
 * table is for. */
unsigned amigachips_agnus_reads(const AmigaChipsAgnus *a);
unsigned amigachips_agnus_writes(const AmigaChipsAgnus *a);

#ifdef __cplusplus
}
#endif

#endif
