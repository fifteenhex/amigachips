/*
 * amigachips_cia.h - the 8520 core, behind a C interface.
 *
 * WHAT THIS IS FOR. The RTL in this repo has never met software: every
 * check in it is a testbench this project wrote. This wraps the 8520
 * core so an EMULATOR can drive it instead -- qemu-amiga's `mos8520`
 * device calls these functions and the chip that answers is
 * rtl/cia8520/cia8520.sv, cycle by cycle. Kickstart then becomes the
 * testbench, which is a harsher one than anything here.
 *
 * THE MODEL IS CLOCKED, NOT CALLED. A real 8520 advances on PHI2 (the
 * 68000's E clock, 709379 Hz on a PAL Amiga) whether or not the CPU is
 * talking to it, so the host has to give it clocks:
 *
 *   amigachips_cia_tick(c, n)    advance n PHI2 periods
 *   amigachips_cia_read/write    one bus access, on its own PHI2 tick
 *
 * A host that only ticked on access would have a chip whose timers run
 * when software looks at them, which is the kind of model this project
 * exists to avoid.
 *
 * PINS ARE PINS. Inputs are the levels on the package pins -- the host
 * is responsible for the pull-ups, as the board is -- and the port
 * readers return the RESOLVED pin level, driven where the chip drives
 * and the input level elsewhere. /IRQ, /PC and SP are open collector in
 * the core, so they come back as "pulling low" rather than as a level.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#ifndef AMIGACHIPS_CIA_H
#define AMIGACHIPS_CIA_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AmigaChipsCia AmigaChipsCia;

AmigaChipsCia *amigachips_cia_new(void);

/*
 * ...OR THE SAME CHIP THROUGH ITS PADS, which is the DIP-40 part
 * rather than the core: rtl/cia8520/cia8520_pins.sv, with
 * cia8520_bus.sv under it. Every function below behaves the same way,
 * so a host swaps one call and nothing else -- but what it is talking
 * to is different in three ways that are the whole point of a pad
 * layer:
 *
 *   * THERE IS NO `bus_en`. A bus access is /CS low across an E high
 *     phase and a write is taken at the end of it, because that is
 *     the 6800-style bus the 6526 family has and the 68000 makes E
 *     for. The shim generates E; the chip synchronises and edge-
 *     detects it, as it does on a board.
 *   * THE PADS DECIDE WHO DRIVES. The data bus is released except
 *     during a write, the ports are driven only where the board
 *     drives them, and the open-collector pins are pulled up rather
 *     than driven -- so /IRQ reads high when nothing is pulling it.
 *   * IT IS SLOWER, and measurably: see rtlbridge/README.md.
 *
 * This is the only path in the library that reaches a pad layer or
 * the chip's bus interface at all.
 */
AmigaChipsCia *amigachips_cia_new_pins(void);

/* Which of the two this is, for a host that wants to say so. */
int amigachips_cia_is_pins(const AmigaChipsCia *c);

void amigachips_cia_free(AmigaChipsCia *c);

/* Hold reset for a few PHI2 ticks and release it. */
void amigachips_cia_reset(AmigaChipsCia *c);

/* Advance the chip by `n` PHI2 periods with no bus access. */
void amigachips_cia_tick(AmigaChipsCia *c, uint64_t n);

/* One bus access, `rs` being RS3..RS0 (A11..A8 on an Amiga). Each is a
 * single PHI2 tick, which matters for the registers whose READ has an
 * effect: ICR clears on read and TOD latches on it. */
uint8_t amigachips_cia_read(AmigaChipsCia *c, unsigned rs);
void amigachips_cia_write(AmigaChipsCia *c, unsigned rs, uint8_t val);

/* The port pins the board drives, and the resolved levels back.
 *
 * AN INPUT IS SAMPLED, NOT READ: every pin goes through a synchroniser,
 * so the chip does not see a level until it has been given a PHI2 tick
 * or two with that level present. A host that sets a pin and reads the
 * port in the same breath reads the old one. */
void amigachips_cia_set_pa_in(AmigaChipsCia *c, uint8_t level);
void amigachips_cia_set_pb_in(AmigaChipsCia *c, uint8_t level);
uint8_t amigachips_cia_pa(const AmigaChipsCia *c);
uint8_t amigachips_cia_pb(const AmigaChipsCia *c);

/* /FLAG and the TOD pin, as levels; the chip finds the edges itself. */
void amigachips_cia_set_flag_n(AmigaChipsCia *c, int level);
void amigachips_cia_set_tod(AmigaChipsCia *c, int level);

/* The serial port. `cnt` and `sp` are pin levels; a keyboard clocks a
 * byte in by toggling CNT with the data bit on SP, which
 * amigachips_cia_sp_byte() does for a host that has only the byte. */
void amigachips_cia_set_sp(AmigaChipsCia *c, int level);
void amigachips_cia_set_cnt(AmigaChipsCia *c, int level);
void amigachips_cia_sp_byte(AmigaChipsCia *c, uint8_t byte);

/* Open-collector outputs: 1 means the chip is pulling the line low. */
int amigachips_cia_irq_pull(const AmigaChipsCia *c);
int amigachips_cia_pc_pull(const AmigaChipsCia *c);
int amigachips_cia_sp_pull(const AmigaChipsCia *c);
int amigachips_cia_cnt_pull(const AmigaChipsCia *c);

#ifdef __cplusplus
}
#endif

#endif
