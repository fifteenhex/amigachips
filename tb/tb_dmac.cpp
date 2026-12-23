// tb_dmac.cpp - the DMAC: SCSI DMA for the A590, A2091 and A3000.
//
//     make check-dmac
//
// The specification this follows is the Linux driver's sequence, because
// that is what has to work. So the checks are built out of it:
//
//   start:  CNTR = PDMD | INTEN (| DDIR to write); ACR = address;
//           ST_DMA = 1
//   stop:   CNTR = PDMD (| DDIR); if reading FLUSH = 1 and spin on
//           ISTR FE_FLG; CINT = 1; SP_DMA = 1; CNTR = PDMD | INTEN
//
// The memory side is modelled: this testbench IS the memory, so what
// landed where can be checked word by word. That is the only way to
// catch the address counter walking by the wrong amount or the bytes
// going into the wrong halves of a word, both of which give a disk
// whose data is subtly scrambled rather than a controller that fails.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

#include "Vdmac.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>
#include <map>

static Vdmac *top;
static int fails;

// The A2091/A590 map, which is the default build.
enum { R_ISTR = 0x40, R_CNTR = 0x42, R_WTC_HI = 0x80, R_WTC_LO = 0x82,
       R_ACR_HI = 0x84, R_ACR_LO = 0x86, R_DAWR = 0x8E,
       R_SASR = 0x91, R_SCMD = 0x93,
       R_ST_DMA = 0xE0, R_SP_DMA = 0xE2, R_CINT = 0xE4, R_FLUSH = 0xE8 };

// CNTR bits, A2091 positions.
static const uint16_t TCEN = 1 << 7, PREST = 1 << 6, PDMD = 1 << 5,
                      INTEN = 1 << 4, DDIR = 1 << 3;
// ISTR bits.
static const uint16_t ISTR_INTX = 1 << 8, ISTR_INT_F = 1 << 7,
                      ISTR_INTS = 1 << 6, ISTR_E_INT = 1 << 5,
                      ISTR_INT_P = 1 << 4, ISTR_UE_INT = 1 << 3,
                      ISTR_OE_INT = 1 << 2, ISTR_FF_FLG = 1 << 1,
                      ISTR_FE_FLG = 1 << 0;

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ck16(const char *w, uint16_t got, uint16_t want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %04x want %04x\n", w, got, want); fails++; }
}
static void ckx(const char *w, long got, long want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %ld want %ld\n", w, got, want); fails++; }
}

// ---- the memory, which this testbench provides -------------------------
static std::map<uint32_t, uint16_t> mem;    // word address -> value
static int mem_writes, mem_reads;
static bool mem_stall;                      // make the DMAC wait

static void mem_service() {
    // One access per request, acknowledged on the next clock unless the
    // test has asked for a stall -- which is the point of a FIFO.
    if (top->mem_req && !mem_stall) {
        if (top->mem_wr) {
            mem[top->mem_addr] = top->mem_dout;
            mem_writes++;
        } else {
            top->mem_din = mem.count(top->mem_addr) ? mem[top->mem_addr]
                                                    : 0xDEAD;
            mem_reads++;
        }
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
    top->uds_n = 1; top->lds_n = 1;
    top->eval();
}
static uint16_t rd(int a, bool low_only = false) {
    top->cs = 1; top->we = 0; top->addr = a;
    top->uds_n = low_only ? 1 : 0; top->lds_n = 0;
    top->eval();
    uint16_t v = top->dout;
    top->cs = 0; top->uds_n = 1; top->lds_n = 1; top->eval();
    return v;
}
static void wr32(int a_hi, int a_lo, uint32_t v) {
    wr(a_hi, (uint16_t)(v >> 16));
    wr(a_lo, (uint16_t)(v & 0xFFFF));
}

// One byte through the DMA handshake, device to memory.
static void dev_write_byte(uint8_t b) {
    top->drq_din = b; top->drq = 1; top->eval();
    for (int i = 0; i < 20; i++) {
        if (top->dack) { clk1(); top->drq = 0; top->eval(); return; }
        clk1();
    }
    printf("  FAIL the DMAC never acknowledged DRQ\n"); fails++;
    top->drq = 0; top->eval();
}

// One byte out of the DMAC, memory to device.
static int dev_read_byte() {
    top->drq = 1; top->eval();
    for (int i = 0; i < 40; i++) {
        if (top->dack) {
            int b = top->drq_dout;
            clk1(); top->drq = 0; top->eval();
            return b;
        }
        clk1();
    }
    printf("  FAIL the DMAC never offered a byte\n"); fails++;
    top->drq = 0; top->eval();
    return -1;
}

static void idle(int n = 1) { for (int i = 0; i < n; i++) clk1(); }

static void reset_chip() {
    top->rst = 1;
    top->cs = 0; top->we = 0; top->addr = 0; top->din = 0;
    top->uds_n = 1; top->lds_n = 1;
    top->mem_din = 0; top->mem_ack = 0;
    top->scsi_din = 0; top->scsi_int = 0;
    top->drq = 0; top->drq_din = 0; top->intx = 0;
    mem.clear(); mem_writes = mem_reads = 0; mem_stall = false;
    clk1(); clk1();
    top->rst = 0; clk1();
}

// The driver's own two sequences, as functions, so the checks read like
// the code they have to satisfy.
static void dma_start(uint32_t addr, bool dir_in) {
    wr(R_CNTR, PDMD | INTEN | (dir_in ? 0 : DDIR));
    wr32(R_ACR_HI, R_ACR_LO, addr);
    wr(R_ST_DMA, 1);
}
static int dma_stop(bool dir_in) {
    wr(R_CNTR, PDMD | (dir_in ? 0 : DDIR));
    int spins = 0;
    if (dir_in) {
        wr(R_FLUSH, 1);
        while (!(rd(R_ISTR) & ISTR_FE_FLG) && spins < 1000) { idle(); spins++; }
    }
    wr(R_CINT, 1);
    wr(R_SP_DMA, 1);
    wr(R_CNTR, PDMD | INTEN);
    return spins;
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vdmac;
    reset_chip();

    // ---- the registers -------------------------------------------------------
    printf("the registers\n");
    wr(R_CNTR, PDMD | INTEN);
    ck16("CNTR reads back", rd(R_CNTR), PDMD | INTEN);
    wr32(R_ACR_HI, R_ACR_LO, 0x00123456);
    ck16("ACR's high half reads back", rd(R_ACR_HI), 0x0012);
    ck16("and its low half", rd(R_ACR_LO), 0x3456);
    wr32(R_WTC_HI, R_WTC_LO, 0x00000004);
    ckx("WTC reads back", ((long)rd(R_WTC_HI) << 16) | rd(R_WTC_LO), 4);
    ck16("an empty FIFO reports FE_FLG", rd(R_ISTR) & ISTR_FE_FLG,
         ISTR_FE_FLG);
    ck16("and not FF_FLG", rd(R_ISTR) & ISTR_FF_FLG, 0);

    // The WD33C93 is reached through two byte registers at odd
    // addresses. They are a passthrough: the DMAC decodes them and the
    // SCSI chip answers.
    printf("\nthe WD33C93 behind it\n");
    top->scsi_din = 0x5A; top->eval();
    ck("a read of SASR selects the SCSI chip",
       (rd(R_SASR, true) & 0xFF) == 0x5A && top->scsi_cs == 0);
    top->cs = 1; top->addr = R_SASR; top->we = 0; top->lds_n = 0;
    top->uds_n = 1; top->eval();
    ck("...with scsi_cs asserted during the access", top->scsi_cs == 1);
    ck("and SASR is register 0", top->scsi_reg == 0);
    top->addr = R_SCMD; top->eval();
    ck("SCMD is register 1", top->scsi_reg == 1);
    top->cs = 0; top->lds_n = 1; top->uds_n = 1; top->eval();
    ck("and nothing is selected between accesses", top->scsi_cs == 0);

    // A byte register at an odd address lives on the LOW half of the
    // bus, so an access without /LDS is not one of them.
    top->cs = 1; top->addr = R_SASR; top->lds_n = 1; top->uds_n = 0;
    top->eval();
    ck("an access with only /UDS does not reach the SCSI chip",
       top->scsi_cs == 0);
    top->cs = 0; top->uds_n = 1; top->eval();

    // ---- PREST ----------------------------------------------------------------
    printf("\nPREST resets the SCSI chip\n");
    reset_chip();
    ck("the SCSI chip is not held in reset to start with",
       top->scsi_res == 0);
    wr(R_CNTR, PREST);
    ck("setting PREST asserts its reset", top->scsi_res == 1);
    // It is a LEVEL, not a pulse: the driver sets it, waits, clears it.
    idle(10);
    ck("and holds it", top->scsi_res == 1);
    wr(R_CNTR, 0);
    ck("clearing PREST releases it", top->scsi_res == 0);

    // ---- a read from the device ------------------------------------------------
    //
    // Device to memory: the SCSI chip hands over bytes, the DMAC packs
    // them into words and writes them to ACR, which walks forward.
    printf("\nreading from the device into memory\n");
    reset_chip();
    dma_start(0x00040000, true);
    const uint8_t data[8] = { 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88 };
    for (int i = 0; i < 8; i++) dev_write_byte(data[i]);
    idle(20);
    dma_stop(true);

    // FOUR words at the address asked for, in order, high byte first.
    // This is a big-endian machine: the first byte off the wire is the
    // TOP half of the first word, and getting it the other way round
    // swaps every pair of bytes on the disk.
    ckx("four words were written", mem_writes, 4);
    ck16("the first word is the first two bytes, high byte first",
         mem[0x00040000 >> 1], 0x1122);
    ck16("the second", mem[(0x00040000 >> 1) + 1], 0x3344);
    ck16("the third", mem[(0x00040000 >> 1) + 2], 0x5566);
    ck16("the fourth", mem[(0x00040000 >> 1) + 3], 0x7788);

    // ACR walked forward by two BYTES per word.
    ckx("ACR has advanced by eight bytes",
        ((long)rd(R_ACR_HI) << 16) | rd(R_ACR_LO), 0x00040008);

    // ---- the FLUSH handshake ----------------------------------------------------
    //
    // The driver writes FLUSH and spins on FE_FLG, so FE_FLG must mean
    // "the flush has finished" and not "the FIFO happens to be empty".
    // With the memory stalled, the flush cannot finish, and a core that
    // reports FE_FLG anyway lets the driver through with the last words
    // of the transfer still inside the chip.
    printf("\nFLUSH and FE_FLG are a handshake\n");
    reset_chip();
    dma_start(0x00050000, true);
    mem_stall = true;
    for (int i = 0; i < 4; i++) dev_write_byte(data[i]);
    idle(10);
    ck16("with the FIFO holding data, FE_FLG is clear",
         rd(R_ISTR) & ISTR_FE_FLG, 0);
    wr(R_FLUSH, 1);
    idle(10);
    ck16("a flush that cannot complete does not report FE_FLG",
         rd(R_ISTR) & ISTR_FE_FLG, 0);
    ckx("and nothing has reached memory", mem_writes, 0);
    mem_stall = false;
    idle(20);
    ck16("once the memory answers, FE_FLG appears",
         rd(R_ISTR) & ISTR_FE_FLG, ISTR_FE_FLG);
    ckx("and the data is there", mem_writes, 2);
    ck16("first word", mem[0x00050000 >> 1], 0x1122);
    ck16("second word", mem[(0x00050000 >> 1) + 1], 0x3344);

    // An ODD number of bytes: the trailing byte must still be written,
    // because the SCSI chip's own count is what tells software how much
    // of the last word was real.
    printf("\nan odd trailing byte is still flushed\n");
    reset_chip();
    dma_start(0x00060000, true);
    dev_write_byte(0xAB);
    idle(10);
    ckx("one byte alone writes nothing yet", mem_writes, 0);
    wr(R_FLUSH, 1);
    int spins = 0;
    while (!(rd(R_ISTR) & ISTR_FE_FLG) && spins < 100) { idle(); spins++; }
    ckx("the flush writes the half word", mem_writes, 1);
    ck16("with the byte in its top half", mem[0x00060000 >> 1], 0xAB00);

    // ---- a write to the device --------------------------------------------------
    printf("\nwriting from memory to the device\n");
    reset_chip();
    mem[0x00070000 >> 1] = 0xCAFE;
    mem[(0x00070000 >> 1) + 1] = 0xBABE;
    dma_start(0x00070000, false);
    ckx("the first byte is the high half of the first word",
        dev_read_byte(), 0xCA);
    ckx("then its low half", dev_read_byte(), 0xFE);
    ckx("then the next word's high half", dev_read_byte(), 0xBA);
    ckx("and its low half", dev_read_byte(), 0xBE);
    ck("the DMAC read memory to get them", mem_reads >= 2);
    // The SCSI chip asks for the next byte while the DMAC is still
    // fetching the word: that is waiting, not an under-run, and it must
    // not raise the board's interrupt (Kickstart's server does not claim
    // an interrupt without INTS, so the CPU would never leave level 2).
    mem_stall = true;
    top->drq = 1; top->eval();
    idle(20);
    ck16("a device waiting on a slow fetch is not an under-run",
         rd(R_ISTR) & (ISTR_UE_INT | ISTR_INT_P), 0);
    ck("and the board's interrupt stays released", top->int_n == 1);
    top->drq = 0; top->eval();
    mem_stall = false;
    dma_stop(false);

    // ---- terminal count --------------------------------------------------------
    //
    // TCEN counts WTC down and raises E_INT at zero. The driver calls
    // it optional, and it is: with TCEN clear, WTC must not move.
    printf("\nterminal count\n");
    reset_chip();
    wr32(R_WTC_HI, R_WTC_LO, 2);
    wr(R_CNTR, PDMD | INTEN);            // TCEN clear
    wr32(R_ACR_HI, R_ACR_LO, 0x00080000);
    wr(R_ST_DMA, 1);
    for (int i = 0; i < 4; i++) dev_write_byte(data[i]);
    idle(20);
    ckx("with TCEN clear, WTC does not move",
        ((long)rd(R_WTC_HI) << 16) | rd(R_WTC_LO), 2);
    ck16("and there is no end-of-process interrupt",
         rd(R_ISTR) & ISTR_E_INT, 0);

    reset_chip();
    wr32(R_WTC_HI, R_WTC_LO, 2);
    wr(R_CNTR, PDMD | INTEN | TCEN);
    wr32(R_ACR_HI, R_ACR_LO, 0x00090000);
    wr(R_ST_DMA, 1);
    for (int i = 0; i < 2; i++) dev_write_byte(data[i]);
    idle(20);
    ckx("with TCEN set, one word counts WTC down",
        ((long)rd(R_WTC_HI) << 16) | rd(R_WTC_LO), 1);
    ck16("and no interrupt yet", rd(R_ISTR) & ISTR_E_INT, 0);
    for (int i = 2; i < 4; i++) dev_write_byte(data[i]);
    idle(20);
    ckx("the second word reaches zero",
        ((long)rd(R_WTC_HI) << 16) | rd(R_WTC_LO), 0);
    ck16("and raises E_INT", rd(R_ISTR) & ISTR_E_INT, ISTR_E_INT);
    ck("which drives the board's interrupt", top->int_n == 0);
    wr(R_CINT, 1);
    ck16("CINT clears it", rd(R_ISTR) & ISTR_E_INT, 0);
    ck("and releases the pin", top->int_n == 1);

    // ---- interrupts -------------------------------------------------------------
    printf("\nthe interrupt, and what INTEN gates\n");
    reset_chip();
    wr(R_CNTR, PDMD);                    // INTEN clear
    top->scsi_int = 1; top->eval();
    ck16("the SCSI chip's interrupt is reported in INTS",
         rd(R_ISTR) & ISTR_INTS, ISTR_INTS);
    ck16("and INT_P says something is pending",
         rd(R_ISTR) & ISTR_INT_P, ISTR_INT_P);
    ck("but with INTEN clear the pin is released", top->int_n == 1);
    ck16("and INT_F, which is the pin, is clear",
         rd(R_ISTR) & ISTR_INT_F, 0);
    wr(R_CNTR, PDMD | INTEN);
    ck("INTEN lets it through", top->int_n == 0);
    ck16("and INT_F follows the pin", rd(R_ISTR) & ISTR_INT_F, ISTR_INT_F);
    // The driver's own test is (INT_F | INT_P) && INTS, so both have to
    // be true at once for a SCSI interrupt. Checked explicitly because
    // it is the only part of ISTR the driver insists on.
    uint16_t st = rd(R_ISTR);
    ck("the driver's test recognises it",
       ((st & (ISTR_INT_F | ISTR_INT_P)) != 0) && ((st & ISTR_INTS) != 0));
    top->scsi_int = 0; top->eval();
    ck("and it goes away with the SCSI chip's pin", top->int_n == 1);
    // CINT must NOT clear a level-held source: the SCSI chip's own
    // interrupt is cleared by reading the SCSI chip.
    top->scsi_int = 1; top->eval();
    wr(R_CINT, 1);
    ck16("CINT does not clear the SCSI chip's interrupt",
         rd(R_ISTR) & ISTR_INTS, ISTR_INTS);
    top->scsi_int = 0; top->eval();

    // The A590's XT controller has its own line into ISTR, and it is
    // the same interrupt as far as the CPU is concerned.
    top->intx = 1; top->eval();
    ck16("the XT controller's interrupt is reported in INTX",
         rd(R_ISTR) & ISTR_INTX, ISTR_INTX);
    ck("and raises the board's interrupt too", top->int_n == 0);
    top->intx = 0; top->eval();

    // ---- ST_DMA and SP_DMA ------------------------------------------------------
    printf("\nstarting and stopping\n");
    reset_chip();
    wr(R_CNTR, PDMD | INTEN);
    wr32(R_ACR_HI, R_ACR_LO, 0x000A0000);
    // Without ST_DMA, DRQ must not be answered: a device that is still
    // finishing the previous command would otherwise scribble over
    // whatever ACR happens to hold.
    top->drq = 1; top->drq_din = 0x99; top->eval();
    idle(5);
    ck("before ST_DMA, DRQ is not acknowledged", top->dack == 0);
    top->drq = 0; top->eval();
    wr(R_ST_DMA, 1);
    dev_write_byte(0x11); dev_write_byte(0x22);
    idle(10);
    ckx("after ST_DMA the transfer runs", mem_writes, 1);
    wr(R_SP_DMA, 1);
    top->drq = 1; top->drq_din = 0x33; top->eval();
    idle(5);
    ck("after SP_DMA, DRQ is not acknowledged again", top->dack == 0);
    top->drq = 0; top->eval();

    // PDMD is the other gate, and the driver sets it in every CNTR
    // write -- so a core that ignored it would never be noticed by the
    // driver, and a core that required something else would never run.
    wr(R_CNTR, INTEN);                   // PDMD clear
    wr(R_ST_DMA, 1);
    top->drq = 1; top->drq_din = 0x44; top->eval();
    idle(5);
    ck("with PDMD clear, DRQ is not acknowledged", top->dack == 0);
    top->drq = 0; top->eval();

    printf("\nDAWR stretches the acknowledgement\n");
    // A slower peripheral needs a longer /DACK. The byte still moves on
    // the FIRST clock of it -- a device that saw the data move again on
    // each clock of a wide acknowledgement would transfer the same byte
    // several times.
    //
    // Measured as the width of the pulse in clocks, for each of several
    // DAWR values, which is the only thing a pulse width can be.
    for (int dawr = 0; dawr <= 3; dawr++) {
        reset_chip();
        wr(R_CNTR, PDMD | INTEN);
        wr32(R_ACR_HI, R_ACR_LO, 0x000A0000);
        wr(R_DAWR, (uint16_t)dawr);
        wr(R_ST_DMA, 1);
        top->drq = 1; top->drq_din = 0x5A; top->eval();
        // DRQ drops as soon as the byte is taken, which is what a real
        // device does -- holding it would simply ask for another byte
        // and the acknowledgement would never fall.
        int width = 0;
        for (int i = 0; i < 40; i++) {
            clk1();
            if (top->dack) {
                if (!width) { top->drq = 0; top->eval(); }
                width++;
            } else if (width) break;
        }
        char msg[72];
        snprintf(msg, sizeof msg, "DAWR %d gives a %d-clock pulse",
                 dawr, dawr + 1);
        ckx(msg, width, dawr + 1);
    }

    printf("\nand a wide acknowledgement still moves ONE byte\n");
    // The byte moves on the FIRST clock of /DACK. A device that saw
    // the data move again on each clock of a wide acknowledgement
    // would transfer the same byte several times -- which with DAWR 3
    // means four copies of it, and a transfer four times as long as
    // the one the driver asked for.
    //
    // Measured in WORDS WRITTEN TO MEMORY, which is the only place the
    // duplication would show.
    reset_chip();
    wr(R_CNTR, PDMD | INTEN);
    wr32(R_ACR_HI, R_ACR_LO, 0x000A0000);
    wr(R_DAWR, 3);
    wr(R_ST_DMA, 1);
    dev_write_byte(0x11);
    dev_write_byte(0x22);
    idle(20);
    ckx("one word, not several", mem_writes, 1);
    ckx("and it is the two bytes handed over", mem[0x50000] & 0xffff, 0x1122);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
