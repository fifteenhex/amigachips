/*
 * amigachips_amber.h - Amber, the A3000's flicker fixer, behind a C
 * interface.
 *
 * rtl/amber/amber.sv: a scan doubler. It takes the Amiga's 15 kHz
 * video and shows every line twice at 31 kHz, which is what let an
 * A3000 use a VGA monitor and what stopped an interlaced Workbench
 * from flickering.
 *
 * THE PIXELS GO THROUGH IT, which is the whole chip: a line is
 * written into one of two stores while the other is read out twice.
 * So the interface is a line at a time -- push the pixels of a line
 * in, pull two lines out -- and that is not a convenience, it is the
 * shape of the part: its line stores are OUTSIDE it on a real board,
 * addressed by counters that the chip resets with three strobes and
 * advances on the pixel clock.
 *
 * BYPASS IS NOT A CONVENIENCE EITHER. An ECS productivity mode is
 * already 31 kHz, and doubling it again would ask the monitor for 63.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#ifndef AMIGACHIPS_AMBER_H
#define AMIGACHIPS_AMBER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AmigaChipsAmber AmigaChipsAmber;

AmigaChipsAmber *amigachips_amber_new(void);

/* ...or the part in the socket: rtl/amber/amber_pins.sv. Nothing on
 * this chip is bidirectional -- it sits between Denise and the
 * monitor -- so what the pad layer adds is the drive types and the
 * pin numbers, and a host cannot tell the two apart. */
AmigaChipsAmber *amigachips_amber_new_pins(void);
int amigachips_amber_is_pins(const AmigaChipsAmber *a);
void amigachips_amber_free(AmigaChipsAmber *a);
void amigachips_amber_reset(AmigaChipsAmber *a);

/* Straight through, for a mode that is 31 kHz already. */
void amigachips_amber_set_bypass(AmigaChipsAmber *a, int bypass);

/*
 * One input line in, up to `max_out` output pixels out: the chip's
 * own two copies of it, as 12-bit RGB. Returns how many it produced.
 * `in` is 12-bit RGB too -- four bits a gun, which is what Denise's
 * pins carry and what Amber's are wired to.
 */
unsigned amigachips_amber_line(AmigaChipsAmber *a, const uint16_t *in,
                               unsigned n, uint16_t *out,
                               unsigned max_out);

#ifdef __cplusplus
}
#endif

#endif
