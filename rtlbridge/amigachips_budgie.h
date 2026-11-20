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

/* ...or the WHOLE part in its socket: budgie_pins.sv has all three
 * jobs on one package, and /RGA is an output there -- so the bus
 * bridge is fed by the chip's own decode rather than by the host. */
AmigaChipsBudgie *amigachips_budgie_new_pins(void);
int amigachips_budgie_is_pins(const AmigaChipsBudgie *b);
void amigachips_budgie_free(AmigaChipsBudgie *b);

/* The ROM overlay, which comes from CIA-A port A bit 0. */
void amigachips_budgie_set_ovl(AmigaChipsBudgie *b, int ovl);

/* What this address is, as a mask of AC_BUDGIE_*. */
uint32_t amigachips_budgie_decode(AmigaChipsBudgie *b, uint32_t addr,
                                  int rw);

/*
 * ---- AND THE OTHER TWO THINGS IN THE PACKAGE ----------------------
 *
 * budgie.sv is the decode. The chip is three jobs, and the other two
 * are their own top levels in rtl/budgie -- siblings of budgie.sv,
 * not submodules of it, so nothing compiled them until this
 * interface existed:
 *
 *   budgie_xbus.sv    32 bits of CPU bus onto the chipset's 16
 *   budgie_clocks.sv  the whole clock tree, OSC downwards
 *
 * THE BUS BRIDGE IS WHY AN A1200 CAN TALK TO A CHIP DESIGNED FOR A
 * 68000 AT ALL. A 68020 has no /UDS and /LDS -- it has SIZ1, SIZ0 and
 * A0 -- and every custom register in the machine is a 16-bit port
 * expecting the older strobes. This is the part that makes them, and
 * that moves the halves of the bus about so a byte lands in the lane
 * the chipset reads.
 */
typedef struct {
    int uds_n;                  /* the strobes Budgie makes... */
    int lds_n;
    int xen_n;                  /* ...and the chipset-side buffers */
    uint32_t cpu_dout;          /* what the 68020 is given */
    int cpu_doe;
    uint16_t x_dout;            /* ...and what reaches the chipset */
    int x_doe;
} AmigaChipsBudgieXBus;

void amigachips_budgie_xbus(AmigaChipsBudgie *b, int as_n, int ds_n,
                            int rw, unsigned siz, int a0, int rga_n,
                            int dbr_n, uint32_t cpu_din, uint16_t x_din,
                            AmigaChipsBudgieXBus *out);

/*
 * THE CLOCK TREE, which is this chip's and not Fat Gary's: OSC is on
 * the Budgie package, so it divides it three times where Gary
 * divides twice. One call is one OSC period (28 MHz), and what comes
 * back is the state of every clock in the machine after it.
 *
 * `xclk_en` is the genlock input: low selects an external clock, and
 * `osc_sel` says which the chip chose.
 */
typedef struct {
    int c28m, cpuclk, c7m, cdac_n, cck, cck_4, osc_sel;
} AmigaChipsBudgieClocks;

void amigachips_budgie_clock(AmigaChipsBudgie *b, int xclk_en,
                             AmigaChipsBudgieClocks *out);
void amigachips_budgie_clock_reset(AmigaChipsBudgie *b);

#ifdef __cplusplus
}
#endif

#endif
