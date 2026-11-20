/*
 * paulafloppy_shim.cpp - amigachips_paulafloppy.h over the disk block.
 *
 * The chip is rtl/paula8364/paula_floppy.sv, built with TWO colour
 * clocks per bit cell instead of the seven that 2 us works out to: see
 * the header for why that is a bridge decision and not a claim about
 * the part. Everything else here is the testbench's contract --
 * tb/tb_paula_floppy.cpp -- in C:
 *
 *   * a colour clock is `cck` high for one clock and low for one;
 *   * the DMA is serviced on the clock the request is seen, one word
 *     per request, which is what Agnus does in a disk slot;
 *   * a bit is held on `rd_data` for a whole cell;
 *   * and the written bit is sampled in the MIDDLE of the cell, which
 *     is where a drive's write amplifier looks.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include "amigachips_paulafloppy.h"
#include "amigachips_models.h"

#include "Vpaula_floppy.h"
#include "verilated.h"

#include <cstdlib>

/*
 * The bit cell, in colour clocks, as the library builds the core --
 * these two must be the Makefile's -G values. A host that turns the
 * disk at a different rate from the chip's own divisor feeds every bit
 * several times or skips most of them, and the words come out of the
 * shifter as nonsense that looks like a decoding bug.
 */
#define CCK_PER_BIT_FAST 2
#define CCK_PER_BIT_SLOW 4

#define ADKCON_FAST 0x0100

struct AmigaChipsPaulaFloppy {
    Vpaula_floppy *top;
    AmigaChipsPaulaFloppyOps ops;
    int dskblk, dsksyn;
};

static void service_dma(AmigaChipsPaulaFloppy *f)
{
    Vpaula_floppy *t = f->top;

    if (t->dma_req && !t->dma_ack) {
        if (t->dma_wr) {
            f->ops.dma_write(f->ops.opaque, t->dma_dout);
        } else {
            t->dma_din = f->ops.dma_read(f->ops.opaque);
        }
        t->dma_ack = 1;
    } else {
        t->dma_ack = 0;
    }
}

/* One clock, with `cck` as given: the colour-clock enable is a level
 * the chip samples, not an edge of its own. */
static void clk1(AmigaChipsPaulaFloppy *f, int cck)
{
    Vpaula_floppy *t = f->top;

    t->cck = cck;
    t->eval();
    service_dma(f);
    t->eval();
    t->clk = 0;
    t->eval();
    t->clk = 1;
    t->eval();
    f->dskblk |= t->int_dskblk;
    f->dsksyn |= t->int_dsksyn;
    t->cck = 0;
    t->dma_ack = 0;
    t->eval();
}

static void colour(AmigaChipsPaulaFloppy *f, int n)
{
    while (n-- > 0) {
        clk1(f, 1);
        clk1(f, 0);
    }
}

extern "C" {

AmigaChipsPaulaFloppy *amigachips_paulafloppy_new(
    const AmigaChipsPaulaFloppyOps *ops)
{
    AmigaChipsPaulaFloppy *f =
        (AmigaChipsPaulaFloppy *)calloc(1, sizeof(*f));

    if (!f || !ops) {
        free(f);
        return NULL;
    }
    f->ops = *ops;
    f->top = AC_NEW(Vpaula_floppy);
    f->top->clk = 0;
    f->top->rst = 1;
    f->top->cck = 0;
    f->top->we = 0;
    f->top->addr = 0;
    f->top->din = 0;
    f->top->rd_data = 0;
    f->top->dma_din = 0;
    f->top->dma_ack = 0;
    f->top->eval();
    amigachips_paulafloppy_reset(f);
    return f;
}

void amigachips_paulafloppy_free(AmigaChipsPaulaFloppy *f)
{
    if (!f) {
        return;
    }
    delete f->top;
    free(f);
}

void amigachips_paulafloppy_reset(AmigaChipsPaulaFloppy *f)
{
    f->top->rst = 1;
    f->top->we = 0;
    f->top->eval();
    colour(f, 2);
    f->top->rst = 0;
    colour(f, 1);
    f->dskblk = 0;
    f->dsksyn = 0;
}

uint16_t amigachips_paulafloppy_read(AmigaChipsPaulaFloppy *f, unsigned addr)
{
    Vpaula_floppy *t = f->top;
    uint16_t val;

    t->we = 0;
    t->addr = (addr >> 1) & 0xff;
    t->eval();
    val = t->dout_oe ? t->dout : 0;
    /* The read STROBE matters: DSKBYTR's "a byte arrived" bit clears
     * on it, which is how software can tell one byte from the next. */
    clk1(f, 0);
    return val;
}

void amigachips_paulafloppy_write(AmigaChipsPaulaFloppy *f, unsigned addr,
                                  uint16_t val)
{
    Vpaula_floppy *t = f->top;

    t->addr = (addr >> 1) & 0xff;
    t->we = 1;
    t->din = val;
    clk1(f, 0);
    t->we = 0;
    t->eval();
}

unsigned amigachips_paulafloppy_run(AmigaChipsPaulaFloppy *f,
                                    unsigned max_cells)
{
    Vpaula_floppy *t = f->top;
    unsigned cells = 0;
    int done_at = -1;

    while (cells < max_cells) {
        /*
         * A READ is finished when the chip says so. A WRITE is not:
         * the length counts words FETCHED from memory and the shift
         * register is one word behind them, so DSKBLK arrives while
         * the last word is still on its way to the head. Turning the
         * disk a little further is what a real drive does anyway --
         * the motor does not stop on an interrupt.
         */
        if (f->dskblk && done_at < 0) {
            done_at = (int)cells;
        }
        if (done_at >= 0 &&
            (!t->wr_gate || (int)cells - done_at >= 32)) {
            break;
        }
        int cell = (t->adkcon_out & ADKCON_FAST) ? CCK_PER_BIT_FAST
                                                 : CCK_PER_BIT_SLOW;

        if (t->wr_gate) {
            /*
             * Writing: the chip drives the stream and the drive samples
             * it IN THE MIDDLE of the cell, which is where a write
             * amplifier looks and is what tb/tb_paula_floppy.cpp does.
             * Sampling at the end instead takes the next bit: the
             * cell's own tick has already shifted.
             */
            colour(f, cell / 2);
            f->ops.wr_bit(f->ops.opaque, t->wr_data ? 1 : 0, 1);
            colour(f, cell - cell / 2);
        } else {
            t->rd_data = f->ops.rd_bit(f->ops.opaque) ? 1 : 0;
            colour(f, cell);
        }
        cells++;
    }
    return cells;
}

int amigachips_paulafloppy_take_dskblk(AmigaChipsPaulaFloppy *f)
{
    int v = f->dskblk;

    f->dskblk = 0;
    return v;
}

int amigachips_paulafloppy_take_dsksyn(AmigaChipsPaulaFloppy *f)
{
    int v = f->dsksyn;

    f->dsksyn = 0;
    return v;
}

uint16_t amigachips_paulafloppy_adkcon(const AmigaChipsPaulaFloppy *f)
{
    return f->top->adkcon_out;
}

}
