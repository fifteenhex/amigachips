/*
 * amigachips_beam.h - Agnus's beam counters, behind a C interface.
 *
 * rtl/agnus8367/agnus_beam.sv: the horizontal and vertical counters,
 * VPOSR and VHPOSR, the long frame and the long line, interlace, the
 * syncs and the blanks, the light-pen latch, and -- on an ECS part --
 * BEAMCON0 and the whole programmable beam.
 *
 * BUILT TWICE, which is what an ECS or AGA "variant" amounts to for
 * this block: an OCS Agnus has no BEAMCON0 at all and ignores every
 * write to it, an ECS one has it and the ten registers that go with
 * it. amigachips_beam_new() takes which, so a machine gets the part
 * it was built with rather than a superset.
 *
 * WHAT A HOST HAS TO GET RIGHT:
 *
 *   * THE COUNTERS COUNT. There is no way to set them to "now" --
 *     VPOS and VHPOS are writable, but that is software moving the
 *     beam, not a host synchronising one. A host whose own time base
 *     is elsewhere has to CLOCK the chip the number of colour clocks
 *     that have passed, which is what amigachips_beam_run() is for,
 *     and do it before every read.
 *   * A COLOUR CLOCK IS A LEVEL HERE, `cck`, and this bridge holds it
 *     high: every clock is a colour clock, which is the same sequence
 *     of states for a quarter of the work.
 *   * THE CHIP IDENTIFICATION IS NOT THIS BLOCK'S. VPOSR bits 14..8
 *     are the part number and they live at the chip level
 *     (agnus_fat.sv, agnus_ecs.sv, agnus_alice.sv), so this reads
 *     zero there and a host that wants an identification must say so
 *     itself.
 *   * HARDDIS IS AN OUTPUT, not just BEAMCON0's bit 14: it is that
 *     bit OR either programmable enable, because a programmable mode
 *     is exactly the case where a display wider than the hardware
 *     fetch window is wanted. The fetch engine needs it.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#ifndef AMIGACHIPS_BEAM_H
#define AMIGACHIPS_BEAM_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AmigaChipsBeam AmigaChipsBeam;

/* `ecs` picks the part: 0 is an OCS Agnus, 1 an ECS one (and an
 * Alice, which has the same beam). */
AmigaChipsBeam *amigachips_beam_new(int ecs);
void amigachips_beam_free(AmigaChipsBeam *b);
void amigachips_beam_reset(AmigaChipsBeam *b);

/* The registers, by byte address: VPOS, VHPOS, and on ECS BEAMCON0,
 * HTOTAL, HSSTOP, HBSTRT, HBSTOP, VTOTAL, VSSTOP, VBSTRT, VBSTOP,
 * HSSTRT, VSSTRT and HCENTER. */
void amigachips_beam_write(AmigaChipsBeam *b, unsigned addr, uint16_t val);

/* VPOSR ($004) and VHPOSR ($006), as the chip answers them. */
uint16_t amigachips_beam_read(AmigaChipsBeam *b, unsigned addr);

/*
 * BPLCON0's three bits this block is given rather than decoding --
 * LACE, ERSY and LPEN -- and the machine's own PAL/NTSC strap.
 */
void amigachips_beam_set_mode(AmigaChipsBeam *b, int ntsc, int lace,
                              int ersy, int lpen);

/* The light pen's pin, active low: a falling edge latches the beam. */
void amigachips_beam_set_lp(AmigaChipsBeam *b, int lp_n);

/* Advance the beam by `ccks` colour clocks. */
void amigachips_beam_run(AmigaChipsBeam *b, unsigned ccks);

unsigned amigachips_beam_vpos(const AmigaChipsBeam *b);
unsigned amigachips_beam_hpos(const AmigaChipsBeam *b);

/* The flags a host needs from it: the hard fetch limits being off,
 * and where vertical blanking is -- the sprite engine picks a list up
 * on the LAST line of it. */
int amigachips_beam_harddis(const AmigaChipsBeam *b);
int amigachips_beam_vblank(const AmigaChipsBeam *b);
int amigachips_beam_vblend(const AmigaChipsBeam *b);
int amigachips_beam_lof(const AmigaChipsBeam *b);

#ifdef __cplusplus
}
#endif

#endif
