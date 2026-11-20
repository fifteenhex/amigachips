/*
 * amigachips_bridgette.h - the A3000's bus transceiver, behind a C
 * interface.
 *
 * rtl/bridgette/bridgette_8242.sv. Three buses meet in this chip and
 * none of them is a register: PD(0:31) is the processor's,
 * CD(0:31) is the chip bus and XD(0:15) is the expansion one, and
 * what the chip does is DRIVE one of them from another according to
 * its direction and enable pins. There is nothing to read back and
 * nothing to configure; it is a switch matrix with a latch in it.
 *
 * WHICH IS WHY IT IS HERE AT ALL. An emulator has no transceivers --
 * a value simply arrives -- so the only honest way to use this chip
 * is to put the value THROUGH it: a host that reads one of the
 * A3000's $DE0000 registers has a word on XD, and the word the 68000
 * sees is the word Bridgette puts on PD. That is a real data path on
 * a real machine, and this is the part that carries it.
 *
 * WHAT A HOST HAS TO GET RIGHT:
 *
 *   * THE DIRECTION PINS SAY WHO IS THE SOURCE, not who is the
 *     destination: `xdir` set means the expansion bus is driving and
 *     the processor's side is listening.
 *   * THE ENABLES ARE PER HALF. XOEL and XOEH choose which half of
 *     PD the 16-bit expansion bus is wired to, which is how a 16-bit
 *     bus reaches a 32-bit one at all.
 *   * EVERY ENABLE IS ACTIVE LOW.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#ifndef AMIGACHIPS_BRIDGETTE_H
#define AMIGACHIPS_BRIDGETTE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AmigaChipsBridgette AmigaChipsBridgette;

AmigaChipsBridgette *amigachips_bridgette_new(void);

/* ...or both parts in their sockets. This chip is nothing but pads,
 * so the pad layer is the clearest case in the library of what one
 * is: the core's pd_in/pd_out/pd_oe triplet is ONE bidirectional bus
 * on the package, and so are the other two. */
AmigaChipsBridgette *amigachips_bridgette_new_pins(void);
int amigachips_bridgette_is_pins(const AmigaChipsBridgette *b);
void amigachips_bridgette_free(AmigaChipsBridgette *b);

/*
 * A WORD FROM THE EXPANSION BUS TO THE PROCESSOR'S, which is what a
 * read of a register on XD looks like: the word goes on XD, the
 * transceiver drives it onto the half of PD the enables name, and
 * the host takes it from there. `high` picks the half.
 *
 * Returns what came out of PD; `oe` takes the two drive-enable bits
 * so a host can tell "nothing was driven" from "zero was driven".
 */
uint32_t amigachips_bridgette_xd_to_pd(AmigaChipsBridgette *b,
                                       uint16_t xd, int high, int *oe);

/* ...and the other way, which is a write. Returns what came out of
 * the expansion bus. */
uint16_t amigachips_bridgette_pd_to_xd(AmigaChipsBridgette *b,
                                       uint32_t pd, int high, int *oe);

/*
 * THE CHIP BUS SIDE, which is the other transceiver: a 68030 cycle
 * to chip RAM, or Alice's own cycle in the other direction. `chip_is
 * _source` is CDIR.
 */
uint32_t amigachips_bridgette_chip(AmigaChipsBridgette *b, uint32_t pd,
                                   uint32_t cd, int chip_is_source,
                                   int *pd_oe, int *cd_oe);

/*
 * ---- AND THE OTHER HALF OF THE SAME JOB -------------------------
 *
 * rtl/bridgette/bridgette.sv is the A3000's FUNCTION rather than its
 * transceiver: a 68030 has no data strobes at all -- it has SIZ1,
 * SIZ0 and A0 -- and every Amiga custom chip was designed around a
 * 68000's /UDS and /LDS. Somebody has to make them, and the rule is
 * the MC68030 User's Manual's dynamic bus sizing for a 16-bit port:
 *
 *     /UDS is active when A0 is 0
 *     /LDS when A0 is 1, or when the transfer is longer than a byte
 *
 * A host that places a byte in the wrong lane of a 16-bit port gets
 * a register that reads back what the other half of the bus had.
 */
typedef struct {
    int uds;                    /* the strobes, as levels */
    int lds;
    int buf_en;
    int buf_dir;                /* 1 = the chipset is driving */
    uint32_t cpu_dout;          /* what the 68030 reads */
    uint16_t chip_dout;         /* ...and what the chipset is given */
} AmigaChipsBridgeCycle;

void amigachips_bridgette_cycle(AmigaChipsBridgette *b, int rw,
                                unsigned siz, int a0, uint32_t cpu_din,
                                uint16_t chip_din, int chip_sel,
                                AmigaChipsBridgeCycle *out);

#ifdef __cplusplus
}
#endif

#endif
