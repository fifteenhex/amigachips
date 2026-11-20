/*
 * amigachips_gayle.h - the A600/A1200 gate array, behind a C interface.
 *
 * rtl/gayle/gayle.sv: the address decode, the IDE windows, the
 * interrupt latch and enable, the configuration register, the serially
 * read ID, and the credit-card slot's status pins.
 *
 * WHAT GAYLE IS NOT is the point of the interface below. There is no
 * ATA task file in this chip -- the task file lives in the DRIVE, and
 * Gayle only decides which chip select and which register number an
 * address lands on. So a cycle here does not return "the data": it
 * returns what the chip DECIDED, and a host with a drive of its own
 * does the rest. A bridge that let the chip answer for the drive would
 * be emulating a disk, not recreating a gate array.
 *
 * WHAT A HOST HAS TO GET RIGHT:
 *
 *   * THE REGISTERS ANSWER ON D15. They are byte-wide registers at even
 *     addresses, so their bit 7 is bit 15 of the word -- a host that
 *     puts a written byte in the low lane clears nothing and enables
 *     nothing.
 *   * THE INTERRUPT REGISTER'S CLEAR IS INVERTED. Writing a ZERO to the
 *     bit clears it; writing a ONE leaves it alone. The opposite of
 *     every other register in the machine.
 *   * THE DRIVE'S INTRQ IS A LEVEL AND THE CHIP LATCHES IT ON A CLOCK.
 *     amigachips_gayle_set_intrq() clocks the model, so a host that
 *     only tells the chip about interrupts during bus cycles has a
 *     drive whose interrupt arrives whenever the guest next polls --
 *     which is to say never, since it is waiting for the interrupt.
 *   * THE ID REGISTER IS A SEQUENCE. Four reads give 1, 1, 0, 1 on bit
 *     7 and a write restarts it; software identifies Gayle by doing
 *     exactly that, so a constant is identified as some other chip.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#ifndef AMIGACHIPS_GAYLE_H
#define AMIGACHIPS_GAYLE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AmigaChipsGayle AmigaChipsGayle;

/* What the chip decided about one bus cycle. */
typedef struct {
    uint16_t dout;              /* the chip's own answer... */
    uint8_t  dout_oe;           /* ...if it answered at all */
    uint8_t  ide_cs1;           /* the drive's two chip selects */
    uint8_t  ide_cs2;
    uint8_t  ide_reg;           /* ATA register number, 0-7 */
    uint8_t  ide_slow;          /* the 8-bit timing window */
    uint8_t  iord;              /* the shared I/O strobes */
    uint8_t  iowr;
} AmigaChipsGayleCycle;

/* `a600` picks the part: an A600's Gayle terminates a 68000 cycle
 * with /DTACK, an A1200's terminates a 68020's with /DSACK. */
AmigaChipsGayle *amigachips_gayle_new(int a600);

/* ...or the A1200's part in its socket: rtl/gayle/gayle_pins.sv,
 * where the sixteen data lines are one bidirectional bus and /DTACK
 * and /INT2 are open-drain pins. There is no A600 pad layer in the
 * repo, so that build stays the core. */
AmigaChipsGayle *amigachips_gayle_new_pins(void);
int amigachips_gayle_is_pins(const AmigaChipsGayle *g);
void amigachips_gayle_free(AmigaChipsGayle *g);
void amigachips_gayle_reset(AmigaChipsGayle *g);

/*
 * One 68000 bus cycle. `addr` is the byte address; `uds` and `lds` say
 * which byte lanes are in it (both for a word); `rw` is 1 for a read.
 * `din` is the word being written, in the lanes the strobes name.
 */
void amigachips_gayle_cycle(AmigaChipsGayle *g, uint32_t addr, int rw,
                            int uds, int lds, uint16_t din,
                            AmigaChipsGayleCycle *out);

/* The drive's interrupt line, as a level. */
void amigachips_gayle_set_intrq(AmigaChipsGayle *g, int level);

/*
 * GAYLE IS AN A600's AND AN A1200's BUS DECODER as well as its IDE
 * interface -- it is Gary's job on those machines -- so it can be
 * asked what an address is, and which is where the ROM overlay
 * decision lives on an A600.
 */
#define AC_GAYLE_RAM    (1u << 0)
#define AC_GAYLE_ROM    (1u << 1)
#define AC_GAYLE_RGA    (1u << 2)   /* the custom chips */
#define AC_GAYLE_CIA    (1u << 3)
#define AC_GAYLE_IDE    (1u << 4)

void amigachips_gayle_set_ovl(AmigaChipsGayle *g, int ovl);
uint32_t amigachips_gayle_decode(AmigaChipsGayle *g, uint32_t addr, int rw);

/* Is the chip pulling /INT2? */
int amigachips_gayle_int2(const AmigaChipsGayle *g);

/*
 * The credit-card slot's status pins, all active low and all released
 * (no card) after a reset: the two card detects at opposite corners of
 * the connector, the two battery-voltage pins, write protect and busy.
 */
void amigachips_gayle_set_card(AmigaChipsGayle *g, int cd1_n, int cd2_n,
                               int bvd1_n, int bvd2_n, int wp_n,
                               int busy_n);

#ifdef __cplusplus
}
#endif

#endif
