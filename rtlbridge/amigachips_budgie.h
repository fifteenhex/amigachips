/*
 * amigachips_budgie.h - Budgie, behind a C interface.
 *
 * rtl/budgie/budgie.sv: the A1200's address decoder -- and rather
 * more, because Budgie is Fat Gary and Bridgette in one package. It
 * decides what every address in that machine is, bridges the 32-bit
 * CPU bus to the chipset's 16, and makes the clock tree.
 *
 * WHAT IS HERE IS THE DECODE, for the same reason as Gary's: an
 * emulator resolves an address through its own memory regions long
 * before a device sees it, so what a decoder can do for it is ANSWER
 * -- does my map agree with the chip's? -- and DECIDE the one thing
 * that is a decision rather than a route, which is whether the ROM is
 * over address 0.
 *
 * NO CLOCK. There is no state in this chip: every output is a
 * function of the address, the strobes and /DBR, which is why this
 * interface has no reset and no tick.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#ifndef AMIGACHIPS_BUDGIE_H
#define AMIGACHIPS_BUDGIE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AmigaChipsBudgie AmigaChipsBudgie;

/* The selects, as amigachips_budgie_decode() reports them. */
#define AC_BUDGIE_CHIPRAM   (1u << 0)
#define AC_BUDGIE_FASTRAM   (1u << 1)
#define AC_BUDGIE_ROM       (1u << 2)
#define AC_BUDGIE_EXTROM    (1u << 3)
#define AC_BUDGIE_RGA       (1u << 4)   /* the custom chips */
#define AC_BUDGIE_CIAA      (1u << 5)
#define AC_BUDGIE_CIAB      (1u << 6)
#define AC_BUDGIE_GAYLE     (1u << 7)   /* $DAxxxx: IDE and the card */
#define AC_BUDGIE_GAYLE_ID  (1u << 8)   /* $DE1000 */
#define AC_BUDGIE_PCMCIA    (1u << 9)
#define AC_BUDGIE_CLOCKPORT (1u << 10)

AmigaChipsBudgie *amigachips_budgie_new(void);
void amigachips_budgie_free(AmigaChipsBudgie *b);

/* The ROM overlay, which comes from CIA-A port A bit 0. */
void amigachips_budgie_set_ovl(AmigaChipsBudgie *b, int ovl);

/* What this address is, as a mask of AC_BUDGIE_*. */
uint32_t amigachips_budgie_decode(AmigaChipsBudgie *b, uint32_t addr,
                                  int rw);

#ifdef __cplusplus
}
#endif

#endif
