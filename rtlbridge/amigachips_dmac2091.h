/*
 * amigachips_dmac2091.h - the A2091's SCSI DMA controller, behind a
 * C interface.
 *
 * rtl/dmac/dmac.sv built as the A590/A2091 part (`A3000 = 0`), which
 * is the same silicon as the A3000's Super DMAC with a different
 * register map, different CNTR bits and a 68000 bus instead of a
 * 68030 one. The other build is behind amigachips_dmac.h.
 *
 * THE TWO MAPS DO NOT OVERLAP ANYWHERE, which is the easy failure:
 * a card built to the wrong one is simply silent where the driver
 * looks. ISTR is at $40 here and $1E there; the WD33C93's two
 * registers are at $91 and $93 here and $41 and $43 there. The chip
 * decodes them, not the host.
 *
 * THIS CHIP IS A BUS MASTER. It does not answer cycles, it starts
 * them, so the host supplies memory and the SCSI device as callbacks
 * and the model drives them -- the same arrangement the A3000's
 * bridge uses, for the same reason.
 *
 * WHAT A HOST HAS TO GET RIGHT:
 *
 *   * THE REGISTERS ARE A 16-BIT PORT ON A 68000 BUS: /UDS and /LDS
 *     say which byte lane a cycle is in, and the WD33C93's registers
 *     are at ODD addresses, which means the LOW lane.
 *   * A BYTE IS A HANDSHAKE. The device raises /DRQ, the chip
 *     answers with /DACK and the byte moves; holding /DRQ up and
 *     counting edges loses bytes.
 *   * THE ADDRESS COUNTER IS LOADED FROM ACR, at $84 and $86 on this
 *     part, and steps two per word. The core keeps 23 bits of it and
 *     the board keeps the rest, which is why the shim holds a copy
 *     and checks the two against each other.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#ifndef AMIGACHIPS_DMAC2091_H
#define AMIGACHIPS_DMAC2091_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AmigaChipsDmac2091 AmigaChipsDmac2091;

/* The board around the chip: memory, and the WD33C93. */
typedef struct {
    uint16_t (*mem_read)(void *opaque, uint32_t addr);
    void (*mem_write)(void *opaque, uint32_t addr, uint16_t val);

    /* The SCSI chip's two registers: reg 0 = SASR, 1 = SCMD. */
    uint8_t (*scsi_read)(void *opaque, int reg);
    void (*scsi_write)(void *opaque, int reg, uint8_t val);

    /* Its DMA port, a byte per /DACK. `dir` is >0 device to memory,
     * <0 memory to device, 0 for "not transferring". */
    int (*scsi_dir)(void *opaque);
    int (*scsi_pull)(void *opaque);
    int (*scsi_push)(void *opaque, uint8_t b);

    /* PREST, the peripheral reset bit of CNTR. */
    void (*scsi_reset)(void *opaque);

    void *opaque;
} AmigaChipsDmac2091Ops;

AmigaChipsDmac2091 *amigachips_dmac2091_new(const AmigaChipsDmac2091Ops *o);

/*
 * ...or the part on the card: rtl/dmac/dmac_pins.sv. The package
 * tells a host something the core does not: THE MEMORY DATA AND THE
 * REGISTER DATA ARE THE SAME SIXTEEN PINS. The core has mem_din and
 * mem_dout beside din and dout, as though there were two buses; the
 * A2091 has one, and /MEMREQ and MEMWR say which role it is in.
 */
AmigaChipsDmac2091 *
amigachips_dmac2091_new_pins(const AmigaChipsDmac2091Ops *o);
int amigachips_dmac2091_is_pins(const AmigaChipsDmac2091 *d);
void amigachips_dmac2091_free(AmigaChipsDmac2091 *d);
void amigachips_dmac2091_reset(AmigaChipsDmac2091 *d);

/*
 * One register cycle at a byte offset in the board's window, with
 * the byte lanes the 68000 would have driven: `uds` and `lds`.
 */
uint16_t amigachips_dmac2091_read(AmigaChipsDmac2091 *d, unsigned addr,
                                  int uds, int lds);
void amigachips_dmac2091_write(AmigaChipsDmac2091 *d, unsigned addr,
                               uint16_t val, int uds, int lds);

/* The SCSI chip's /INT and /DRQ, both as levels. */
void amigachips_dmac2091_set_int(AmigaChipsDmac2091 *d, int level);
void amigachips_dmac2091_set_drq(AmigaChipsDmac2091 *d, int level);

/* Is the board pulling /INT2? */
int amigachips_dmac2091_int2(const AmigaChipsDmac2091 *d);

/* Move whatever the device is asking to move; returns the bytes. */
unsigned amigachips_dmac2091_run(AmigaChipsDmac2091 *d);

/* How often the core's address and the board's counter disagreed. */
unsigned amigachips_dmac2091_addr_mismatches(const AmigaChipsDmac2091 *d);

#ifdef __cplusplus
}
#endif

#endif
