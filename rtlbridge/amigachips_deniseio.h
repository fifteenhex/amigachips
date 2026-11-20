/*
 * amigachips_deniseio.h - Denise's other two blocks, behind a C
 * interface: the mouse counters and the collision detector.
 *
 *   rtl/denise8362/denise_mouse.sv     JOY0DAT, JOY1DAT, JOYTEST
 *   rtl/denise8362/denise_collision.sv CLXDAT, CLXCON
 *
 * They are together here because they are what is left of Denise
 * once the pixel path is accounted for, and because a host wires
 * them to the same two things: its pointing device, and the pixels
 * it is already drawing.
 *
 * THE MOUSE IS A QUADRATURE ENCODER, which is the part an emulator
 * usually skips: a real Amiga mouse has no counter in it at all, it
 * closes two switches a quarter-cycle apart and DENISE counts the
 * edges. That is why a joystick works on the same pins -- a
 * direction is one of the two lines held -- and why counting a
 * host's relative motion into a register is not the same thing. A
 * host hands this block STEPS, and the chip does the counting.
 *
 * THE COLLISION DETECTOR IS PER PIXEL and is read once a frame, so
 * it is the clearest case in this library for "only while something
 * is looking": a host that feeds it every pixel pays for a second
 * pixel pipeline, and a host that feeds it only after software has
 * read CLXDAT pays nothing on a screen that never asks. CLXDAT
 * CLEARS ON READ, which is what makes a missed frame a missed
 * collision rather than a stale one.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#ifndef AMIGACHIPS_DENISEIO_H
#define AMIGACHIPS_DENISEIO_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AmigaChipsDeniseIo AmigaChipsDeniseIo;

/* `aga` picks the collision detector's width: eight planes or six. */
AmigaChipsDeniseIo *amigachips_deniseio_new(int aga);
void amigachips_deniseio_free(AmigaChipsDeniseIo *d);
void amigachips_deniseio_reset(AmigaChipsDeniseIo *d);

/* JOYTEST ($036) and CLXCON ($098); both blocks see every write. */
void amigachips_deniseio_write(AmigaChipsDeniseIo *d, unsigned reg,
                               uint16_t val);
/* JOY0DAT ($00A), JOY1DAT ($00C) and CLXDAT ($00E). Reading CLXDAT
 * clears it, in the chip, as it does on the part. */
uint16_t amigachips_deniseio_read(AmigaChipsDeniseIo *d, unsigned reg);

/*
 * ONE STEP OF A MOUSE, on port 0 or 1: `dx` and `dy` are -1, 0 or 1
 * and each one moves that axis's quadrature pair one position round
 * its cycle. A host with a relative motion event calls this once per
 * unit of it, which is what the mouse's switches would have done.
 */
void amigachips_deniseio_mouse_step(AmigaChipsDeniseIo *d, int port,
                                    int dx, int dy);

/*
 * A PIXEL, for the collision detector: the playfield's bitplane bits
 * and which sprites are covering it. The host already has both --
 * they are what it is drawing -- and this is the only way the chip
 * can see a collision, because a collision is two things in one
 * pixel and nothing else in the machine looks at pixels.
 */
void amigachips_deniseio_pixel(AmigaChipsDeniseIo *d, unsigned planes,
                               unsigned spr_active, int dblpf);

#ifdef __cplusplus
}
#endif

#endif
