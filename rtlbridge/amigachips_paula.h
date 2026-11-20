/*
 * amigachips_paula.h - the WHOLE of Paula, behind a C interface.
 *
 * rtl/paula8364/paula8364.sv and everything under it: the interrupt
 * controller and the three /IPL pins, the four audio channels and
 * their mixer, the disk's bit engine with its DMA, the UART, the
 * paddle counters, and DMAL -- the one wire Paula uses to ask Agnus
 * for a slot.
 *
 * THE OTHER WAY TO BRIDGE A CHIP, as amigachips_agnus.h is for
 * Agnus. The five `amigachips_paula*.h` headers beside this one take
 * Paula's BLOCKS and give a host a transaction each: an interrupt, a
 * line of paddle counting, a disk transfer, a character, a second of
 * sound. This one takes the chip and gives the host its pins, and
 * the difference is what it costs: the blocks are clocked when
 * something is happening and the chip is clocked ALWAYS, because a
 * chip does not know when nothing is happening.
 *
 * WHAT A HOST HAS TO GET RIGHT:
 *
 *   * A COLOUR CLOCK IS A LEVEL. `cck` is used as an enable inside
 *     and never as an edge, so this bridge holds it high and clocks
 *     once per colour clock -- the same sequence of states for a
 *     quarter of the work.
 *   * THE DISK IS A BIT STREAM AND A DMA CHANNEL, and they are
 *     different things: `dsk_rd_data` is the head's own signal, one
 *     pulse per flux reversal, and the DMA is Agnus fetching the
 *     words once the engine has assembled them.
 *   * THE INTERRUPT INPUTS ARE LEVELS from the rest of the machine:
 *     /INT2 from the CIAs and Gayle, /INT3 from the chipset, /INT6
 *     from CIA-B, and VBL from Agnus.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#ifndef AMIGACHIPS_PAULA_H
#define AMIGACHIPS_PAULA_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AmigaChipsPaula AmigaChipsPaula;

typedef struct {
    /* An audio channel wants its next word: Agnus would fetch it. */
    uint16_t (*aud_fetch)(void *opaque, int chan, int reload);
    /* The disk wants a word, or has one. */
    uint16_t (*dsk_read)(void *opaque);
    void (*dsk_write)(void *opaque, uint16_t val);
    void *opaque;
} AmigaChipsPaulaOps;

AmigaChipsPaula *amigachips_paula_new(const AmigaChipsPaulaOps *ops);

/* ...or the part in the socket: rtl/paula8364/paula8364_pins.sv,
 * where D(0:15) is one bidirectional bus and POT(0:3) are the paddle
 * pins the chip drives low to discharge and then releases to time. */
AmigaChipsPaula *amigachips_paula_new_pins(const AmigaChipsPaulaOps *ops);
int amigachips_paula_is_pins(const AmigaChipsPaula *p);
void amigachips_paula_free(AmigaChipsPaula *p);
void amigachips_paula_reset(AmigaChipsPaula *p);

void amigachips_paula_write(AmigaChipsPaula *p, unsigned reg, uint16_t val);
uint16_t amigachips_paula_read(AmigaChipsPaula *p, unsigned reg, int *oe);

/* The lines the rest of the machine drives: the three interrupt
 * inputs, Agnus's vertical blank, and the DMACON audio enables. */
void amigachips_paula_set_lines(AmigaChipsPaula *p, int int2, int int3,
                                int int6, int vbl, unsigned aud_dmaena);

/* The disk head's data pin, and the horizontal strobe that clears a
 * serviced DMA request. */
void amigachips_paula_set_rd_data(AmigaChipsPaula *p, int bit);

/* Run the chip for `ccks` colour clocks. */
void amigachips_paula_run(AmigaChipsPaula *p, unsigned ccks);

/* What comes out of the pins: the interrupt level the 68000 sees,
 * the two audio outputs, and the serial line. */
int amigachips_paula_ipl(const AmigaChipsPaula *p);
int16_t amigachips_paula_left(const AmigaChipsPaula *p);
int16_t amigachips_paula_right(const AmigaChipsPaula *p);
int amigachips_paula_txd(const AmigaChipsPaula *p);

#ifdef __cplusplus
}
#endif

#endif
