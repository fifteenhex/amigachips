/*
 * dmac2091_shim.cpp - amigachips_dmac.h over the verilated Super DMAC.
 *
 * The chip is rtl/dmac/dmac_a3000.sv. Three wrapper decisions, and all
 * three are the board's rather than this file's taste:
 *
 * THE ADDRESS COUNTER IS OUTSIDE THE CHIP. The A3000's DMAC has no
 * address outputs -- its package's A2-A6 are the register select,
 * INPUTS, and the address-ish pins are INC_ADD and /DMAEN, which step
 * and enable a counter elsewhere on the board. So this shim holds the
 * 32-bit address, loads it when software writes ACR, and steps it by
 * two per word moved, which is what the counter chip does. The core's
 * own `mem_addr` carries 23 bits and is used as a CHECK: if the two
 * ever disagree the shim counts it, because that is a fault and not a
 * rounding.
 *
 * A BYTE IS A HANDSHAKE, not a level. The device raises /DRQ, the chip
 * answers /DACK and the byte moves on the first clock of it; DAWR then
 * holds /DACK up for longer, so a host counting edges on a held /DRQ
 * loses every byte whose acknowledgement runs into the next one. This
 * shim does what a WD33C93 does: offer one byte, wait for /DACK, one
 * clock, drop /DRQ.
 *
 * AND MEMORY IS SERVICED FROM INSIDE THE WAIT. The chip is a master:
 * it will not take the next byte until the word it has is in memory,
 * so a host that only looks at the pins between bytes deadlocks.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include "amigachips_dmac2091.h"

#include "Vdmac_2091.h"
#include "verilated.h"

#include <cstdlib>
#include <cstring>

/* The A2091 map, counted out of struct a2091_scsiregs. */
#define A_ACR_HI    0x84
#define A_ACR_LO    0x86

/* A byte should never need more clocks than this to be acknowledged. */
#define DACK_BUDGET 64

struct AmigaChipsDmac2091 {
    Vdmac_2091 *top;
    AmigaChipsDmac2091Ops ops;
    uint32_t addr;              /* the board's address counter */
    unsigned mismatches;
};

static void mem_service(AmigaChipsDmac2091 *d)
{
    Vdmac_2091 *t = d->top;

    if (!t->mem_req || t->mem_ack) {
        return;
    }
    /*
     * The core's address and the board's counter must say the same
     * thing about every bit the core has. They are different pieces of
     * hardware saying it, which is why it is worth checking.
     */
    if ((uint32_t)t->mem_addr != ((d->addr >> 1) & 0x7fffff)) {
        d->mismatches++;
    }
    if (t->mem_wr) {
        d->ops.mem_write(d->ops.opaque, d->addr, t->mem_dout);
    } else {
        t->mem_din = d->ops.mem_read(d->ops.opaque, d->addr);
    }
    d->addr += 2;
    t->mem_ack = 1;
}

static void step(AmigaChipsDmac2091 *d)
{
    Vdmac_2091 *t = d->top;

    mem_service(d);
    t->eval();
    t->clk = 0;
    t->eval();
    t->clk = 1;
    t->eval();
    t->mem_ack = 0;             /* one clock of acknowledgement */
    t->eval();
}

/*
 * Let the chip have the bus for a moment. A write to FLUSH, or to
 * ST_DMA with a FIFO already holding something, is a request to put
 * words in memory and the chip cannot do it without clocks.
 */
static void drain(AmigaChipsDmac2091 *d, int budget)
{
    int quiet = 0;

    while (budget-- > 0 && quiet < 2) {
        quiet = d->top->mem_req ? 0 : quiet + 1;
        step(d);
    }
}

static void idle(AmigaChipsDmac2091 *d)
{
    Vdmac_2091 *t = d->top;

    t->cs = 0;
    t->we = 0;
    t->uds_n = 1;
    t->lds_n = 1;
    t->eval();
}

extern "C" {

AmigaChipsDmac2091 *amigachips_dmac2091_new(const AmigaChipsDmac2091Ops *ops)
{
    AmigaChipsDmac2091 *d = (AmigaChipsDmac2091 *)calloc(1, sizeof(*d));

    if (!d || !ops) {
        free(d);
        return NULL;
    }
    d->ops = *ops;
    d->top = new Vdmac_2091;
    d->top->clk = 0;
    d->top->rst = 1;
    d->top->addr = 0;
    d->top->din = 0;
    d->top->mem_din = 0;
    d->top->mem_ack = 0;
    d->top->scsi_din = 0;
    d->top->scsi_int = 0;
    d->top->drq = 0;
    d->top->drq_din = 0;
    d->top->intx = 0;
    idle(d);
    amigachips_dmac2091_reset(d);
    return d;
}

void amigachips_dmac2091_free(AmigaChipsDmac2091 *d)
{
    if (!d) {
        return;
    }
    delete d->top;
    free(d);
}

void amigachips_dmac2091_reset(AmigaChipsDmac2091 *d)
{
    int i;

    d->top->rst = 1;
    idle(d);
    for (i = 0; i < 2; i++) {
        step(d);
    }
    d->top->rst = 0;
    d->addr = 0;
    d->top->eval();
}

/*
 * A register cycle. The chip decodes the WD33C93's two registers as
 * well as its own, so a read has to ask the device AFTER the chip has
 * said which register it is -- the value is combinational, so the
 * answer settles with a second eval and no second clock.
 */
uint16_t amigachips_dmac2091_read(AmigaChipsDmac2091 *d, unsigned addr,
                                  int uds, int lds)
{
    Vdmac_2091 *t = d->top;
    uint16_t val;

    t->cs = 1;
    t->we = 0;
    t->uds_n = uds ? 0 : 1;
    t->lds_n = lds ? 0 : 1;
    t->addr = addr & 0xff;
    t->eval();

    if (t->scsi_cs) {
        t->scsi_din = d->ops.scsi_read(d->ops.opaque, t->scsi_reg ? 1 : 0);
        t->eval();
    }
    val = t->dout;
    step(d);
    idle(d);
    return val;
}

void amigachips_dmac2091_write(AmigaChipsDmac2091 *d, unsigned addr,
                               uint16_t val, int uds, int lds)
{
    Vdmac_2091 *t = d->top;
    bool prest;

    t->cs = 1;
    t->we = 1;
    t->uds_n = uds ? 0 : 1;
    t->lds_n = lds ? 0 : 1;
    t->addr = addr & 0xff;
    /* a 16-bit port on a 68000 bus: the word is the word */
    t->din = val;
    t->eval();

    if (t->scsi_cs && t->scsi_we) {
        d->ops.scsi_write(d->ops.opaque, t->scsi_reg ? 1 : 0, t->scsi_dout);
    }
    prest = t->scsi_res;
    step(d);
    if (!prest && t->scsi_res) {
        /* PREST went up on this write: the SCSI chip is reset */
        d->ops.scsi_reset(d->ops.opaque);
    }
    idle(d);

    /*
     * THE BOARD'S ADDRESS COUNTER IS LOADED WHEN ACR IS WRITTEN. The
     * chip keeps its own copy and increments it; the counter outside
     * is what actually addresses memory, and this is where it is
     * filled.
     */
    drain(d, 32);

    if ((addr & 0xff) == A_ACR_HI) {
        d->addr = (d->addr & 0x0000ffff) | ((uint32_t)val << 16);
    } else if ((addr & 0xff) == A_ACR_LO) {
        d->addr = (d->addr & 0xffff0000) | val;
    }
}

void amigachips_dmac2091_set_int(AmigaChipsDmac2091 *d, int level)
{
    d->top->scsi_int = level ? 1 : 0;
    d->top->eval();
    step(d);
}

void amigachips_dmac2091_set_drq(AmigaChipsDmac2091 *d, int level)
{
    d->top->drq = level ? 1 : 0;
    d->top->eval();
}

int amigachips_dmac2091_int2(const AmigaChipsDmac2091 *d)
{
    return !d->top->int_n;
}

unsigned amigachips_dmac2091_addr_mismatches(const AmigaChipsDmac2091 *d)
{
    return d->mismatches;
}

/* Offer one byte to the chip, or take one from it. 0 = it did not
 * acknowledge, which means the transfer is over or has not started. */
static int one_byte(AmigaChipsDmac2091 *d, int dir)
{
    Vdmac_2091 *t = d->top;
    int i;

    if (dir > 0) {              /* device to memory */
        int b = d->ops.scsi_pull(d->ops.opaque);

        if (b < 0) {
            return 0;
        }
        t->drq_din = b & 0xff;
    }
    t->drq = 1;
    t->eval();

    for (i = 0; i < DACK_BUDGET; i++) {
        if (t->dack) {
            int b = t->drq_dout;

            step(d);            /* the byte moves on /DACK's first clock */
            t->drq = 0;
            t->eval();
            if (dir < 0 && !d->ops.scsi_push(d->ops.opaque, b & 0xff)) {
                return 0;
            }
            return 1;
        }
        step(d);                /* ...servicing memory while we wait */
    }
    t->drq = 0;
    t->eval();
    return 0;
}

unsigned amigachips_dmac2091_run(AmigaChipsDmac2091 *d)
{
    unsigned moved = 0;
    int dir;

    while ((dir = d->ops.scsi_dir(d->ops.opaque)) != 0) {
        if (!one_byte(d, dir)) {
            break;
        }
        moved++;
    }

    /*
     * And let the chip finish: the last word of a device-to-memory
     * transfer is still in the FIFO, and it wants the bus to put it
     * away.
     */
    for (int i = 0; i < DACK_BUDGET && d->top->mem_req; i++) {
        step(d);
    }
    return moved;
}

}
