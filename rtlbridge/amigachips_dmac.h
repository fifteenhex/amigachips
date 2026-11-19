/*
 * amigachips_dmac.h - the A3000's Super DMAC, behind a C interface.
 *
 * rtl/dmac/dmac_a3000.sv (over rtl/dmac/dmac.sv): the SCSI DMA
 * controller of an A3000 -- the registers, the FIFO, the /DRQ-/DACK
 * handshake with the WD33C93 and the interrupt onto /INT2.
 *
 * THIS CHIP IS A BUS MASTER, which is what makes its interface
 * different from every other one in this library. The others answer
 * cycles; this one STARTS them, so the host supplies memory and the
 * SCSI chip as callbacks and the model drives them.
 *
 * WHAT A HOST HAS TO GET RIGHT:
 *
 *   * THE DMA ADDRESS COUNTER IS NOT IN THIS CHIP. Its package has no
 *     address outputs at all -- A2-A6 are inputs, the register select,
 *     and the only address-ish pins are INC_ADD and /DMAEN, which step
 *     and enable a counter somewhere else on the board. So the full
 *     32-bit address is the HOST's to hold, loaded when software
 *     writes ACR and stepped once per word moved. The core's
 *     `mem_addr` is a model convenience with 23 bits in it, and this
 *     shim checks the two against each other rather than trusting
 *     either alone.
 *   * A BYTE IS A HANDSHAKE. The device puts /DRQ up, the chip answers
 *     with /DACK, and the byte moves; a host that holds /DRQ up and
 *     counts /DACK edges loses bytes whenever two land on consecutive
 *     clocks. amigachips_dmac_run() does the dance per byte, which is
 *     what a real WD33C93 does.
 *   * THE REGISTERS ARE A 16-BIT PORT. On a 68030 that means they sit
 *     on D31..D16 and a byte access is the host's to split.
 *   * THE SCSI CHIP'S REGISTERS ARE DECODED BY THIS CHIP, not by the
 *     host: SASR and SCMD are inside its window and it says which.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#ifndef AMIGACHIPS_DMAC_H
#define AMIGACHIPS_DMAC_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AmigaChipsDmac AmigaChipsDmac;

/* The board around the chip: memory, and the WD33C93. */
typedef struct {
    uint16_t (*mem_read)(void *opaque, uint32_t addr);
    void (*mem_write)(void *opaque, uint32_t addr, uint16_t val);

    /* The SCSI chip's two registers: reg 0 = SASR, 1 = SCMD. */
    uint8_t (*scsi_read)(void *opaque, int reg);
    void (*scsi_write)(void *opaque, int reg, uint8_t val);

    /* Its DMA port, a byte per /DACK. `dir` is >0 device to memory,
     * <0 memory to device, 0 for "not transferring". `pull` returns
     * the byte or -1; `push` returns 0 if the device would not take
     * it. */
    int (*scsi_dir)(void *opaque);
    int (*scsi_pull)(void *opaque);
    int (*scsi_push)(void *opaque, uint8_t b);

    /* PREST, the peripheral reset bit of CNTR. */
    void (*scsi_reset)(void *opaque);

    void *opaque;
} AmigaChipsDmacOps;

AmigaChipsDmac *amigachips_dmac_new(const AmigaChipsDmacOps *ops);
void amigachips_dmac_free(AmigaChipsDmac *d);
void amigachips_dmac_reset(AmigaChipsDmac *d);

/* One register cycle, 16 bits, at a byte offset in the board's window
 * -- the WD33C93's two registers included, which the chip decodes. */
uint16_t amigachips_dmac_read(AmigaChipsDmac *d, unsigned addr);
void amigachips_dmac_write(AmigaChipsDmac *d, unsigned addr, uint16_t val);

/* The SCSI chip's /INT, and its /DRQ, both as levels. */
void amigachips_dmac_set_int(AmigaChipsDmac *d, int level);
void amigachips_dmac_set_drq(AmigaChipsDmac *d, int level);

/* Is the board pulling /INT2? */
int amigachips_dmac_int2(const AmigaChipsDmac *d);

/* Move whatever the device is asking to move. Returns the number of
 * bytes that crossed. */
unsigned amigachips_dmac_run(AmigaChipsDmac *d);

/* How many times the core's own address and the board's counter have
 * disagreed -- which should be never, and is worth a host checking. */
unsigned amigachips_dmac_addr_mismatches(const AmigaChipsDmac *d);

#ifdef __cplusplus
}
#endif

#endif
