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

// The A3000 map, from drivers/scsi/a3000.h.
enum { R_DAWR = 0x00, R_WTC_HI = 0x02, R_WTC_LO = 0x04, R_CNTR = 0x06,
       R_ACR_HI = 0x0A, R_ACR_LO = 0x0C, R_ST_DMA = 0x0E,
       R_ISTR = 0x10, R_CINT = 0x12, R_FLUSH = 0x16,
       R_SP_DMA = 0x32, R_SASR = 0x41, R_SCMD = 0x43 };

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
static void wr(int a, uint16_t v) {
    top->cs = 1; top->we = 1; top->addr = a; top->din = v;
    top->uds_n = 0; top->lds_n = 0;
    clk1();
    top->cs = 0; top->we = 0; top->addr = 0; top->din = 0;
    top->uds_n = 1; top->lds_n = 1; top->eval();
}
static uint16_t rd(int a) {
    top->cs = 1; top->we = 0; top->addr = a;
    top->uds_n = 0; top->lds_n = 0; top->eval();
    uint16_t v = top->dout;
    top->cs = 0; top->uds_n = 1; top->lds_n = 1; top->eval();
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
    top->cs = 0; top->we = 0; top->addr = 0; top->din = 0;
    top->uds_n = 1; top->lds_n = 1;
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

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
