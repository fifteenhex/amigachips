// tb_dmac_a3000.cpp - the DMAC as the A3000 wires it.
//
//     make check-dmac_a3000
//
// The same chip at a different register map, so this does not re-test
// the data path -- tb_dmac does that. What has to be checked is that
// the map and the CNTR bit positions are the A3000's, because the only
// source for either is drivers/scsi/a3000.h and a core built to the
// A2091 map answers nothing where the A3000 driver looks.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

#include "Vdmac_a3000.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>
#include <map>

static Vdmac_a3000 *top;
static int fails;

// The A3000 map, COUNTED OUT of struct a3000_scsiregs in
// drivers/scsi/a3000.h rather than transcribed from it -- which is how
// this table was wrong in nine places, in the same way, in the core and
// in this file at once:
//
//   pad1[2] $00, DAWR u16 $02, WTC u32 $04, pad2[2] $08, CNTR u16 $0A,
//   ACR u32 $0C, pad3[2] $10, ST_DMA $12, pad4[2] $14, FLUSH $16,
//   pad5[2] $18, CINT $1A, pad6[2] $1C, ISTR $1E, pad7[30] $20,
//   SP_DMA $3E, pad8 $40, SASR u8 $41, pad9 $42, SCMD u8 $43.
enum { R_DAWR = 0x02, R_WTC_HI = 0x04, R_WTC_LO = 0x06, R_CNTR = 0x0A,
       R_ACR_HI = 0x0C, R_ACR_LO = 0x0E, R_ST_DMA = 0x12,
       R_ISTR = 0x1E, R_CINT = 0x1A, R_FLUSH = 0x16,
       R_SP_DMA = 0x3E, R_SASR = 0x41, R_SCMD = 0x43 };

// CNTR bits, A3000 positions: TCEN 5, PREST 4, PDMD 3, INTEN 2, DDIR 1,
// IO_DX 0 -- the same five fields the A2091 has at 7..3.
static const uint16_t TCEN = 1 << 5, PREST = 1 << 4, PDMD = 1 << 3,
                      INTEN = 1 << 2, DDIR = 1 << 1;
static const uint16_t ISTR_INTS = 1 << 6, ISTR_E_INT = 1 << 5,
                      ISTR_INT_P = 1 << 4, ISTR_FE_FLG = 1 << 0;

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ck16(const char *w, uint16_t got, uint16_t want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %04x want %04x\n", w, got, want); fails++; }
}

static std::map<uint32_t, uint16_t> mem;
static int mem_writes;

static void mem_service() {
    if (top->mem_req) {
        if (top->mem_wr) { mem[top->mem_addr] = top->mem_dout; mem_writes++; }
        else             { top->mem_din = 0x1234; }
        top->mem_ack = 1;
    } else {
        top->mem_ack = 0;
    }
    top->eval();
}
static void clk1() {
    mem_service();
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
    top->mem_ack = 0; top->eval();
}
// A 68030 cycle, not a 68000 one: the A3000 part has a 32-bit bus and
// /DSACK termination. A 16-bit port lives in D31..D16, which is where
// the CPU aligns the operand -- see doc/bridgette.md for the rule.
static void wr(int a, uint16_t v) {
    top->cs = 1; top->rw = 0; top->addr = a;
    top->d_in = (uint32_t)v << 16;
    top->as_n = 0; top->ds_n = 0;
    clk1();
    top->cs = 0; top->rw = 1; top->addr = 0; top->d_in = 0;
    top->as_n = 1; top->ds_n = 1; top->eval();
}
static uint16_t rd(int a) {
    top->cs = 1; top->rw = 1; top->addr = a;
    top->as_n = 0; top->ds_n = 0; top->eval();
    uint16_t v = (uint16_t)(top->d_out >> 16);
    top->cs = 0; top->as_n = 1; top->ds_n = 1; top->eval();
    return v;
}
static void idle(int n = 1) { for (int i = 0; i < n; i++) clk1(); }

static void dev_write_byte(uint8_t b) {
    top->drq_din = b; top->drq = 1; top->eval();
    for (int i = 0; i < 20; i++) {
        if (top->dack) { clk1(); top->drq = 0; top->eval(); return; }
        clk1();
    }
    printf("  FAIL the DMAC never acknowledged DRQ\n"); fails++;
    top->drq = 0; top->eval();
}

static void reset_chip() {
    top->rst = 1;
    top->cs = 0; top->rw = 1; top->addr = 0; top->d_in = 0;
    top->as_n = 1; top->ds_n = 1;
    top->mem_din = 0; top->mem_ack = 0;
    top->scsi_din = 0; top->scsi_int = 0;
    top->drq = 0; top->drq_din = 0; top->intx = 0;
    mem.clear(); mem_writes = 0;
    clk1(); clk1();
    top->rst = 0; clk1();
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vdmac_a3000;
    reset_chip();

    printf("the A3000 register map\n");
    wr(R_CNTR, PDMD | INTEN);
    ck16("CNTR is at $06", rd(R_CNTR), PDMD | INTEN);
    wr(R_ACR_HI, 0x0012); wr(R_ACR_LO, 0x3456);
    ck16("ACR is at $0A and $0C (high)", rd(R_ACR_HI), 0x0012);
    ck16("...and low", rd(R_ACR_LO), 0x3456);
    wr(R_WTC_HI, 0x0000); wr(R_WTC_LO, 0x0002);
    ck16("WTC is at $02 and $04", rd(R_WTC_LO), 0x0002);
    ck16("ISTR is at $10 and reports an empty FIFO",
         rd(R_ISTR) & ISTR_FE_FLG, ISTR_FE_FLG);
    // And the A2091's addresses answer nothing here: the two maps do
    // not overlap, so a core built to the wrong one is silent.
    ck16("the A2091's ISTR address reads nothing", rd(0x40), 0x0000);
    ck16("nor its CNTR", rd(0x42), 0x0000);

    printf("\nthe CNTR bits are in the A3000 positions\n");
    reset_chip();
    ck("PREST at bit 4 resets the SCSI chip", (wr(R_CNTR, PREST), top->scsi_res == 1));
    wr(R_CNTR, 0);
    ck("and clearing it releases it", top->scsi_res == 0);
    // PDMD at bit 3 gates the transfer, INTEN at bit 2 the pin.
    wr(R_CNTR, INTEN);                   // PDMD clear
    wr(R_ST_DMA, 1);
    top->drq = 1; top->drq_din = 0x55; top->eval();
    idle(5);
    ck("PDMD at bit 3 is what lets DRQ through", top->dack == 0);
    top->drq = 0; top->eval();
    wr(R_CNTR, PDMD | INTEN);
    dev_write_byte(0x11); dev_write_byte(0x22);
    idle(10);
    ck16("a word reached memory", (uint16_t)mem_writes, 1);
    top->scsi_int = 1; top->eval();
    ck("INTEN at bit 2 lets the interrupt out", top->int_n == 0);
    wr(R_CNTR, PDMD);
    ck("and clearing it holds the pin", top->int_n == 1);
    top->scsi_int = 0; top->eval();

    printf("\nthe driver\'s sequence, at the A3000 offsets\n");
    reset_chip();
    wr(R_CNTR, PDMD | INTEN);
    wr(R_ACR_HI, 0x0004); wr(R_ACR_LO, 0x0000);
    wr(R_ST_DMA, 1);
    dev_write_byte(0xAA); dev_write_byte(0xBB); dev_write_byte(0xCC);
    idle(10);
    wr(R_CNTR, PDMD);
    wr(R_FLUSH, 1);
    int spins = 0;
    while (!(rd(R_ISTR) & ISTR_FE_FLG) && spins < 200) { idle(); spins++; }
    // The spin has to have spun. With a trailing byte still inside the
    // chip, FE_FLG cannot already be set when FLUSH is written -- and
    // if it is, the driver walks on and the byte never reaches memory.
    // This is also the only check that tells FLUSH's address from
    // CINT's, since writing the wrong one of the two does nothing
    // visible on its own.
    ck("the flush took at least one clock to finish", spins > 0);
    ck16("and both words are in memory BEFORE anything else is written",
         (uint16_t)mem_writes, 2);
    wr(R_CINT, 1);
    wr(R_SP_DMA, 1);
    wr(R_CNTR, PDMD | INTEN);
    ck16("two words are in memory", (uint16_t)mem_writes, 2);
    ck16("the first", mem[0x00040000 >> 1], 0xAABB);
    ck16("the trailing byte in the second", mem[(0x00040000 >> 1) + 1], 0xCC00);
    ck("and SP_DMA at $32 stopped it",
       (top->drq = 1, top->eval(), idle(3), top->dack == 0));
    top->drq = 0; top->eval();

    printf("\nthe 68030 slave interface the A3000 part has\n");
    // The pin table says D0-D31 with /DSACK1, /DSACK0 and /STERM where
    // an A2091 has a 68000's /UDS and /LDS. The registers are 16 bits,
    // so they are a 16-BIT PORT on a 32-bit bus -- which on a 68030
    // means D31..D16, because the CPU aligns every operand to the most
    // significant end of the transfer.
    reset_chip();
    wr(R_WTC_LO, 0x1234);
    ck16("a register written through the top half reads back",
        rd(R_WTC_LO), 0x1234);

    printf("\nthe register is in D31..D16 and nothing is in the bottom\n");
    top->cs = 1; top->rw = 1; top->addr = R_WTC_LO;
    top->as_n = 0; top->ds_n = 0; top->eval();
    ck16("the top half carries it", (top->d_out >> 16) & 0xffff, 0x1234);
    ck16("and the bottom half is zero, not a mirror", top->d_out & 0xffff, 0);
    ck("the bus is driven", top->d_oe == 1);

    printf("\nand a 16-bit port is acknowledged as one\n");
    // /DSACK1 asserted, /DSACK0 released. The pair the other way round
    // tells the CPU the port is 8 bits and it comes back for the other
    // halves of everything -- which works, at half the speed, and gets
    // blamed on the drive.
    ck16("/DSACK says sixteen bits", top->dsack_n, 0x2);
    ck("and /STERM is not asserted: that is a 32-bit port's",
       top->sterm_n == 1);

    // ---- the SCSI chip's registers, and the mirrors -------------------------
    //
    // THE A3000'S PART HAS NO A1. Its package carries A2-A6 and the
    // chip selects and strobes for the WD33C93, so the BOARD wires A1
    // to that chip's own register select and every odd address in the
    // upper half of the window reaches one of the two registers.
    // Kickstart's scsi.device relies on it -- it writes SASR at $49
    // and reads it back there in its interrupt handler -- so a decode
    // of $41 exactly leaves a machine waiting for an interrupt it can
    // never acknowledge. This is the half of the chip that a register
    // test cannot see on its own: nothing here is wrong until some
    // software uses an address the table does not name.
    printf("\nthe SCSI registers are a WINDOW, not two addresses\n");
    reset_chip();
    top->cs = 1; top->rw = 1; top->ds_n = 0; top->as_n = 0;
    struct { int a; const char *w; bool cs, reg; } cases[] = {
        { 0x41, "$41 selects SASR",                    true,  false },
        { 0x43, "$43 selects SCMD",                    true,  true  },
        { 0x49, "$49 selects SASR too, which the ROM uses", true, false },
        { 0x4B, "$4B selects SCMD",                    true,  true  },
        { 0x7D, "$7D is still SASR at the top of the window", true, false },
        { 0x48, "an even address selects nothing",     false, false },
        { 0x3F, "and nothing below the window does",   false, false },
    };
    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        top->addr = cases[i].a; top->eval();
        if (top->scsi_cs != cases[i].cs ||
            (cases[i].cs && top->scsi_reg != cases[i].reg)) {
            printf("  FAIL %s (cs=%d reg=%d)\n", cases[i].w,
                   top->scsi_cs, top->scsi_reg);
            fails++;
        } else {
            printf("  ok   %s\n", cases[i].w);
        }
    }
    // Put the bus back the way the next section found it: a live read
    // cycle of one of this chip's own registers. (It checks that each
    // pin going away stops the chip answering, so it has to start from
    // a cycle the chip IS answering -- and a section that left the bus
    // idle would make every one of those checks pass by itself.)
    top->cs = 1; top->rw = 1; top->addr = R_ISTR;
    top->as_n = 0; top->ds_n = 0; top->eval();

    printf("\nnothing is driven or acknowledged outside a cycle\n");
    top->rw = 0; top->eval();
    ck("not on a write", top->d_oe == 0);
    top->rw = 1; top->as_n = 1; top->eval();
    ck("not with no /AS", top->d_oe == 0);
    ck16("and nothing is acknowledged", top->dsack_n, 0x3);
    top->as_n = 0; top->ds_n = 1; top->eval();
    ck16("nor outside the data phase", top->dsack_n, 0x3);
    top->ds_n = 0; top->cs = 0; top->eval();
    ck16("nor for another board's address", top->dsack_n, 0x3);
    ck("and the bus is left alone", top->d_oe == 0);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
