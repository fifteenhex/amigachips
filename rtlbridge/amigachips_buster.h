/*
 * amigachips_buster.h - the Zorro bus controller, behind a C
 * interface.
 *
 * rtl/buster/buster.sv is the A2000's: the slot arbiter that hands
 * the bus from the 68000 to a card and back, the buffer direction
 * that goes with it, and the /SLAVEn lines -- one per slot, not
 * bussed, which is the whole point of them.
 * rtl/superbuster/superbuster.sv is the A3000 and A4000's, with
 * Zorro III's cycle types and its multiple-transfer burst on top.
 *
 * WHAT THIS CHIP IS FOR, and it is not what an emulator usually
 * bothers with: it is the part that notices when the bus is being
 * driven by two things at once. A card answers an address by pulling
 * its own /SLAVEn, and because the controller has all of them
 * separately it can see TWO cards answer -- which the Zorro III
 * specification calls a bus collision and says "should never happen
 * in normal operation". It happens when autoconfig has gone wrong
 * and two boards are at the same address, and on a real machine the
 * result is two sets of buffers fighting.
 *
 * WHAT A HOST HAS TO GET RIGHT:
 *
 *   * EVERY LINE IS ACTIVE LOW and this interface keeps it that way:
 *     a slot's `slave_n` bit is 0 when that card is answering.
 *   * THE ARBITRATION IS A HANDSHAKE, not a decision: a card pulls
 *     /BRn, the controller asks the 68000 for the bus with /BR and
 *     waits for /BG, and only then does a card get /BGn. A host that
 *     granted the bus without the CPU's /BG would be inventing an
 *     arbiter the machine has not got.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#ifndef AMIGACHIPS_BUSTER_H
#define AMIGACHIPS_BUSTER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AmigaChipsBuster AmigaChipsBuster;

/* Which part: the A2000's Buster, or the A3000/A4000's Super. */
#define AC_BUSTER_Z2    0
#define AC_BUSTER_Z3    1

AmigaChipsBuster *amigachips_buster_new(int part);

/* ...or the part in its socket: buster_pins.sv, superbuster_pins.sv.
 * /OWN and /CPUBR are open drain on both, and Super Buster's /DTACK
 * is a tri-state pin rather than a value and an enable. */
AmigaChipsBuster *amigachips_buster_new_pins(int part);
int amigachips_buster_is_pins(const AmigaChipsBuster *b);
void amigachips_buster_free(AmigaChipsBuster *b);
void amigachips_buster_reset(AmigaChipsBuster *b);

/*
 * One bus cycle's worth of decode: `slave_n` has a zero bit for each
 * slot that is answering this address. Returns 1 if anybody is, and
 * sets `*collision` if more than one is.
 */
int amigachips_buster_decode(AmigaChipsBuster *b, unsigned slave_n,
                             int *collision);

/*
 * THE ARBITRATION. A card asks for the bus by pulling its /BRn;
 * `cpu_bg` says the 68000 has granted it. Returns the /BGn vector --
 * a zero bit is a grant -- and `*cpu_br` is the controller's own
 * request to the CPU, active low as the pin is.
 */
unsigned amigachips_buster_arbitrate(AmigaChipsBuster *b, unsigned br_n,
                                     int cpu_bg_n, int bgack_n,
                                     int *cpu_br_n);

/* Is a card driving the bus, and which way are the buffers pointing?
 * `own` is the /OWN pin inverted: 1 means a card has the bus. */
int amigachips_buster_own(const AmigaChipsBuster *b);
int amigachips_buster_ddir(const AmigaChipsBuster *b);

#ifdef __cplusplus
}
#endif

#endif
