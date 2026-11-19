/*
 * amigachips_akiko.h - the CD32's system chip, behind a C interface.
 *
 * rtl/akiko/akiko.sv: the identification register, the
 * chunky-to-planar transpose, and the two I2C wires of the NVRAM.
 *
 * WHAT A HOST HAS TO GET RIGHT:
 *
 *   * EVERYTHING IS A WORD CYCLE. The chip's bus is 16 bits, so a
 *     longword access -- which is what the C2P port and the
 *     identification register take -- is TWO cycles, high half first.
 *     The transpose depends on it: a plane advances on the second of
 *     the pair, so a host that hands the chip 32 bits at a time reads
 *     every other plane and gets the first four twice.
 *   * THE I2C LINES ARE OPEN DRAIN. The chip drives them low or lets
 *     go; it never drives one high. So the host says what the wires
 *     actually read -- with the EEPROM's pull-down in it -- and the
 *     chip says which it is pulling.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#ifndef AMIGACHIPS_AKIKO_H
#define AMIGACHIPS_AKIKO_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AmigaChipsAkiko AmigaChipsAkiko;

AmigaChipsAkiko *amigachips_akiko_new(void);
void amigachips_akiko_free(AmigaChipsAkiko *a);
void amigachips_akiko_reset(AmigaChipsAkiko *a);

/*
 * One bus cycle. `addr` is the chip's own 24-bit byte address with bit
 * 0 ignored -- $B80000 and up -- and the data is a word. A longword
 * access is two of these, high half first.
 */
uint16_t amigachips_akiko_read(AmigaChipsAkiko *a, uint32_t addr);
void amigachips_akiko_write(AmigaChipsAkiko *a, uint32_t addr, uint16_t val);

/* The two I2C wires as they read, after everything on the bus has had
 * its say; and what this chip is pulling low. */
void amigachips_akiko_set_i2c(AmigaChipsAkiko *a, int sda, int scl);
int amigachips_akiko_sda_pull(const AmigaChipsAkiko *a);
int amigachips_akiko_scl_pull(const AmigaChipsAkiko *a);

#ifdef __cplusplus
}
#endif

#endif
