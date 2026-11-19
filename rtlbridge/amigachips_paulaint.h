/*
 * amigachips_paulaint.h - Paula's interrupt controller, behind a C
 * interface.
 *
 * rtl/paula8364/paula_int.sv: the whole Amiga's interrupt system.
 * Fourteen sources in, four registers, and three pins out -- nothing
 * else in the machine does any part of it, and the CIAs' own /IRQ lines
 * are two of the fourteen inputs rather than a route to the CPU.
 *
 * WHAT A HOST HAS TO GET RIGHT:
 *
 *   * SOME SOURCES ARE LEVELS AND SOME ARE PULSES. The two CIAs and
 *     the blitter hold a line; the vertical blank, the serial port,
 *     the disk and the audio channels are events. A host that pulses a
 *     level loses an interrupt that is still asserted; one that holds a
 *     pulse sets the bit again the moment software clears it.
 *   * THE REGISTERS ARE SET/CLEAR. Bit 15 of a write says whether the
 *     one bits set or clear -- the chipset's usual convention -- and
 *     the chip does that itself.
 *   * /IPL IS ACTIVE LOW. Three pins, and the level the 68000 sees is
 *     their complement; amigachips_paulaint_ipl() does that for you.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#ifndef AMIGACHIPS_PAULAINT_H
#define AMIGACHIPS_PAULAINT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AmigaChipsPaulaInt AmigaChipsPaulaInt;

/* The pulsed sources, as a mask for amigachips_paulaint_pulse(). */
#define AC_PAULAINT_VBL     0x0001
#define AC_PAULAINT_TBE     0x0002
#define AC_PAULAINT_RBF     0x0004
#define AC_PAULAINT_DSKBLK  0x0008
#define AC_PAULAINT_DSKSYN  0x0010
#define AC_PAULAINT_AUD0    0x0020
#define AC_PAULAINT_AUD1    0x0040
#define AC_PAULAINT_AUD2    0x0080
#define AC_PAULAINT_AUD3    0x0100

AmigaChipsPaulaInt *amigachips_paulaint_new(void);
void amigachips_paulaint_free(AmigaChipsPaulaInt *p);
void amigachips_paulaint_reset(AmigaChipsPaulaInt *p);

/* The register bus: `addr` is the byte offset in the custom chip space
 * ($01C, $01E, $09A, $09C). Reads of anything else give 0. */
uint16_t amigachips_paulaint_read(AmigaChipsPaulaInt *p, unsigned addr);
void amigachips_paulaint_write(AmigaChipsPaulaInt *p, unsigned addr,
                               uint16_t val);

/* The level-held sources: CIA-A's /IRQ (PORTS), the blitter's done line
 * (BLIT) and CIA-B's /IRQ (EXTER), as levels -- 1 = asserted. */
void amigachips_paulaint_set_levels(AmigaChipsPaulaInt *p,
                                    int int2, int int3, int int6);

/* The pulsed sources: one clock each, whatever the host's timebase. */
void amigachips_paulaint_pulse(AmigaChipsPaulaInt *p, uint16_t mask);

/* The 68000 interrupt level, 0 to 6, from the three /IPL pins. */
int amigachips_paulaint_ipl(const AmigaChipsPaulaInt *p);

/* AUD3..AUD0 still pending, which the audio channels use to decide
 * whether to reload; and RBF, which SERDATR mirrors in bit 14. */
int amigachips_paulaint_aud_pending(const AmigaChipsPaulaInt *p);
int amigachips_paulaint_rbf(const AmigaChipsPaulaInt *p);

#ifdef __cplusplus
}
#endif

#endif
