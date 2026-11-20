/*
 * amigachips_mobo.h - Fat Gary and Ramsey, behind a C interface.
 *
 * rtl/fatgary/fatgary.sv and rtl/ramsey/ramsey.sv: the two chips that
 * share the $00DE0000 page on an A3000 and an A4000. They are one
 * header because they are one register page and a host cannot ask
 * either of them a question without asking the other -- which is the
 * whole point:
 *
 *   $DE0001  TOENB          Fat Gary: the bus timeout enable
 *   $DE0002  rekick         Fat Gary: the A3000's hard-reboot flag
 *   $DE0003  control        Ramsey: refresh rate, page mode, burst
 *   $DE0043  version        Ramsey: $0D a -04, $0F a -07
 *
 * TWO CHIPS, ONE PAGE, AND NEITHER MAY ANSWER FOR THE OTHER. Each
 * access goes to both and each says whether it answered; a host that
 * sees both claim one address has found a bug, and should say so
 * rather than pick one. (Two did claim $DE0002, which is how Ramsey
 * got the A0 pin its own pin table always had.)
 *
 * WHAT A HOST HAS TO GET RIGHT:
 *
 *   * THE REGISTERS ARE SINGLE BITS IN THE TOP OF A BYTE. TOENB and the
 *     rekick flag are bit 7 and nothing else; Ramsey's are whole bytes.
 *   * FAT GARY IS THE MACHINE'S CLOCK DISTRIBUTOR, so it wants clocks
 *     whether or not anything is addressing it. amigachips_mobo_tick()
 *     is how a host that cares gives it some; a host that only wants
 *     the registers can leave it alone.
 *   * THE DECODE IS THE CHIP'S. Fat Gary decides what every address in
 *     the machine is -- chip RAM, the custom chips, the CIAs, Zorro II
 *     and III, the ROM -- and amigachips_mobo_decode() reports it. A
 *     host whose own memory map disagrees with the chip's has found
 *     something, even if it goes on using its own.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#ifndef AMIGACHIPS_MOBO_H
#define AMIGACHIPS_MOBO_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AmigaChipsMobo AmigaChipsMobo;

/* Which chip answered a cycle, as a bitmask. */
#define AC_MOBO_GARY    0x1
#define AC_MOBO_RAMSEY  0x2

/* Fat Gary's selects, as amigachips_mobo_decode() reports them. */
#define AC_MOBO_CHIPRAM     (1u << 0)
#define AC_MOBO_SLOWRAM     (1u << 1)
#define AC_MOBO_MBRAM       (1u << 2)
#define AC_MOBO_ROM         (1u << 3)
#define AC_MOBO_EXTROM      (1u << 4)
#define AC_MOBO_RGA         (1u << 5)   /* the custom chips */
#define AC_MOBO_CIAA        (1u << 6)
#define AC_MOBO_CIAB        (1u << 7)
#define AC_MOBO_RTC         (1u << 8)
#define AC_MOBO_SCSI        (1u << 9)
#define AC_MOBO_GARYREG     (1u << 10)  /* the $DE page: these two chips */
#define AC_MOBO_ZORRO2      (1u << 11)
#define AC_MOBO_ZORRO3      (1u << 12)
#define AC_MOBO_AUTOCONF    (1u << 13)
#define AC_MOBO_RAMSLOT     (1u << 14)
#define AC_MOBO_FPU         (1u << 15)

AmigaChipsMobo *amigachips_mobo_new(void);

/* ...or both parts in their sockets: fatgary_pins.sv and
 * ramsey_pins.sv. The register data is then on a PIN, so "who
 * answered" has to be probed rather than read -- which is also true
 * of the board, and is why the cores have an enable at all. Fat
 * Gary's register is one pin wide: D31 and nothing else. */
AmigaChipsMobo *amigachips_mobo_new_pins(void);
int amigachips_mobo_is_pins(const AmigaChipsMobo *m);
void amigachips_mobo_free(AmigaChipsMobo *m);
void amigachips_mobo_reset(AmigaChipsMobo *m);

/*
 * One byte-wide register cycle at `addr`. Returns the mask of chips
 * that answered (0 if neither did) and stores the byte in *val.
 */
unsigned amigachips_mobo_read(AmigaChipsMobo *m, uint32_t addr,
                              uint8_t *val);
void amigachips_mobo_write(AmigaChipsMobo *m, uint32_t addr, uint8_t val);

/* What Fat Gary makes of an address: a mask of AC_MOBO_* selects. */
uint32_t amigachips_mobo_decode(AmigaChipsMobo *m, uint32_t addr);

/* The ROM overlay, which comes from CIA-A on a real machine. */
void amigachips_mobo_set_ovl(AmigaChipsMobo *m, int ovl);

/* Clocks, for the parts of these chips that are not registers. */
void amigachips_mobo_tick(AmigaChipsMobo *m, unsigned clocks);

#ifdef __cplusplus
}
#endif

#endif
