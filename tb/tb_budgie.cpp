// tb_budgie.cpp - the A1200's bus controller.
//
//     make check-budgie
//
// Two things, and the second is the one that matters:
//
//   * the decode and the port sizes, swept page by page like Fat
//     Gary's -- see tb_fatgary.cpp for why a sweep and not samples, and
//     why "exactly one select" is a check of its own.
//
//   * HOLDING THE CPU OFF THE CHIP BUS while Alice is using it. In an
//     A1200 the chip RAM is the only RAM there is unless a trapdoor
//     card has been fitted, so this is what makes the machine slow down
//     when the display gets wide -- and an access to ROM or to a
//     trapdoor card must NOT wait, because those are not on the chip
//     bus.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

#include "Vbudgie.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>

static Vbudgie *top;
static int fails;

enum { SZ_8 = 2, SZ_16 = 1, SZ_32 = 0, SZ_NONE = 3 };

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckx(const char *w, long got, long want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %ld want %ld\n", w, got, want); fails++; }
}

enum { S_CHIP = 1 << 0, S_FAST = 1 << 1, S_ROM = 1 << 2, S_EXTROM = 1 << 3,
       S_RGA = 1 << 4, S_CIAA = 1 << 5, S_CIAB = 1 << 6, S_GAYLE = 1 << 7,
       S_GID = 1 << 8, S_PCM_M = 1 << 9, S_PCM_IO = 1 << 10,
       S_CLOCK = 1 << 11 };

static int selects() {
    int n = 0;
    n |= (!top->chipram_n)    << 0;
    n |= (!top->fastram_n)    << 1;
    n |= (!top->rom_n)        << 2;
    n |= (!top->extrom_n)     << 3;
    n |= (!top->rga_n)        << 4;
    n |= (!top->ciaa_n)       << 5;
    n |= (!top->ciab_n)       << 6;
    n |= (!top->gayle_n)      << 7;
    n |= (!top->gayle_id_n)   << 8;
    n |= (!top->pcmcia_mem_n) << 9;
    n |= (!top->pcmcia_io_n)  << 10;
    n |= (!top->clockport_n)  << 11;
    return n;
}
static int popcount(int v) { int n = 0; while (v) { n += v & 1; v >>= 1; } return n; }

static void cycle(uint32_t addr) {
    top->a = addr; top->as_n = 0; top->bgack_n = 1; top->eval();
}
static void no_cycle() { top->as_n = 1; top->eval(); }

static void idle_state() {
    top->a = 0; top->as_n = 1; top->bgack_n = 1; top->dbr_n = 1; top->ovl = 0;
    top->dra0 = 0;
    top->ras_in_n = 1; top->cas_in_n = 1; top->we_in_n = 1;
    top->siz = 2; top->a1a0 = 0; top->rw = 1;
    top->cpu_din = 0; top->ram_din = 0;
    top->eval();
}

// What should be selected at a 64 KB page, with the overlay off and the
// chip bus free. Written out as a statement of the map rather than
// derived from the decoder.
static int expect_page(unsigned p) {
    if (p <= 0x1F) return S_CHIP;
    if (p >= 0x60 && p <= 0x9F) return S_PCM_M;
    if (p >= 0xA0 && p <= 0xA7) return S_PCM_IO;
    if (p == 0xBF) return 0;             // the CIAs need A12/A13 too
    if (p == 0xD8) return S_CLOCK;
    if (p == 0xDA) return S_GAYLE;
    if (p == 0xDE) return 0;             // the ID register is a 4 KB page
    if (p == 0xDF) return S_RGA;
    if (p >= 0xF0 && p <= 0xF7) return S_EXTROM;
    if (p >= 0xF8) return S_ROM;
    return 0;
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vbudgie;
    idle_state();

    // ---- the 24-bit map, swept -----------------------------------------------
    printf("the A1200's memory map, swept\n");
    int bad = -1, bad_got = 0, bad_want = 0, multi = -1;
    for (unsigned p = 0; p < 256; p++) {
        if (p == 0xBF || p == 0xDE) continue;   // need the low lines
        cycle(((uint32_t)p) << 16);
        int got = selects(), want = expect_page(p);
        if (got != want && bad < 0) { bad = (int)p; bad_got = got; bad_want = want; }
        if (popcount(got) > 1 && multi < 0) multi = (int)p;
    }
    no_cycle();
    if (bad >= 0)
        printf("       first disagreement at page $%02X: got %04x want %04x\n",
               bad, bad_got, bad_want);
    ck("every page selects what the map says", bad < 0);
    ck("and no page selects two things at once", multi < 0);

    // The A1200 has no slow RAM and no Zorro bus, so those regions are
    // holes -- and a hole is not a fault, it is what the bus timeout is
    // for on machines that have one.
    cycle(0x00200000);
    ckx("$200000 is nothing on an A1200 -- no Zorro bus", selects(), 0);
    cycle(0x00C00000);
    ckx("$C00000 is nothing either -- no slow RAM", selects(), 0);
    no_cycle();

    // ---- the CIAs and Gayle's ID ----------------------------------------------
    printf("\nthe parts that need the low address lines\n");
    cycle(0x00BFE001);
    ckx("$BFE001 is CIA-A", selects(), S_CIAA);
    cycle(0x00BFD000);
    ckx("$BFD000 is CIA-B", selects(), S_CIAB);
    cycle(0x00DE1000);
    ckx("$DE1000 is Gayle's ID register", selects(), S_GID);
    cycle(0x00DE0000);
    ckx("and the rest of $DExxxx is nothing", selects(), 0);
    cycle(0x00DA0000);
    ckx("$DA0000 is Gayle's IDE window", selects(), S_GAYLE);
    no_cycle();

    // ---- the trapdoor card ----------------------------------------------------
    printf("\nthe trapdoor expansion\n");
    cycle(0x08000000);
    ckx("the fast RAM window is selected", selects(), S_FAST);
    cycle(0x0F000000);
    ckx("to the top of its range", selects(), S_FAST);
    cycle(0x10000000);
    ckx("and not beyond it", selects(), 0);
    no_cycle();

    // ---- the overlay ----------------------------------------------------------
    printf("\nthe ROM overlay\n");
    top->ovl = 1; top->eval();
    cycle(0x00000000);
    ckx("with OVL set, address 0 is the ROM", selects(), S_ROM);
    ckx("and it is a 32-bit port, as the A1200's ROM is",
        top->dsack_n, SZ_32);
    cycle(0x00080000);
    ckx("the overlay covers 512 KB and no more", selects(), S_CHIP);
    top->ovl = 0; top->eval();
    cycle(0x00000000);
    ckx("with OVL clear, address 0 is chip RAM", selects(), S_CHIP);
    no_cycle();

    // ---- port sizes -----------------------------------------------------------
    printf("\nthe port sizes\n");
    struct { uint32_t addr; int sz; const char *what; } sizes[] = {
        { 0x00000000, SZ_32, "chip RAM is 32 bits to the CPU, as the buffer is" },
        { 0x00DF0000, SZ_16, "the custom chips are 16 bits" },
        { 0x00DA0000, SZ_16, "Gayle's IDE window is 16 bits, because ATA is" },
        { 0x00600000, SZ_16, "PCMCIA memory space is 16 bits" },
        { 0x00A00000, SZ_8,  "PCMCIA I/O space is 8 bits" },
        { 0x00BFE001, SZ_8,  "a CIA is 8 bits" },
        { 0x00D80000, SZ_8,  "the clock port is 8 bits" },
        { 0x00DE1000, SZ_8,  "Gayle's ID register is 8 bits" },
        { 0x00F80000, SZ_32, "the ROM is 32 bits" },
        { 0x00F00000, SZ_32, "and so is the extended ROM window" },
    };
    for (auto &s : sizes) {
        cycle(s.addr);
        ckx(s.what, top->dsack_n, s.sz);
    }
    cycle(0x08000000);
    ckx("a trapdoor card answers for itself", top->dsack_n, SZ_NONE);
    cycle(0x00200000);
    ckx("and so does empty space -- by not answering", top->dsack_n, SZ_NONE);
    no_cycle();
    ckx("nothing is acknowledged between cycles", top->dsack_n, SZ_NONE);

    // ---- /DBR: Alice has the chip bus -----------------------------------------
    //
    // THE BEHAVIOUR SOFTWARE CAN FEEL. While Alice is using the chip
    // bus, a CPU access to anything on it waits -- and waiting means
    // the selects are NOT asserted, because asserting them would put
    // the custom chips' addresses on a bus somebody else is using.
    printf("\nwaiting for Alice to finish with the chip bus\n");
    idle_state();
    top->dbr_n = 0; top->eval();         // Alice has the bus

    cycle(0x00000000);
    ckx("a chip RAM access is held off", selects(), 0);
    ck("and told it is waiting", top->waiting == 1);
    ckx("with nothing acknowledged", top->dsack_n, SZ_NONE);

    cycle(0x00DF0000);
    ckx("so is a custom chip access", selects(), 0);
    ck("also waiting", top->waiting == 1);

    cycle(0x00BFE001);
    ckx("and a CIA access -- the CIAs are on the chip bus too",
        selects(), 0);

    // ...but NOT these. A core that held every cycle off would make a
    // machine with fast RAM no faster than one without.
    cycle(0x00F80000);
    ckx("a ROM access does not wait", selects(), S_ROM);
    ck("and is not told it is waiting", top->waiting == 0);
    ckx("and is acknowledged", top->dsack_n, SZ_32);

    cycle(0x08000000);
    ckx("nor does a trapdoor card access", selects(), S_FAST);
    ck("which is the point of fitting one", top->waiting == 0);

    cycle(0x00DA0000);
    ckx("nor Gayle's IDE window", selects(), S_GAYLE);
    cycle(0x00600000);
    ckx("nor the PCMCIA slot", selects(), S_PCM_M);

    // When Alice lets go, the held cycle goes through.
    cycle(0x00000000);
    ckx("while Alice has the bus, still held", selects(), 0);
    top->dbr_n = 1; top->eval();
    ckx("when she lets go, the access happens", selects(), S_CHIP);
    ck("and is no longer waiting", top->waiting == 0);
    ckx("and is acknowledged, 32 bits", top->dsack_n, SZ_32);
    no_cycle();

    // ---- no cycle, no selects --------------------------------------------------
    //
    // /AS is what says a cycle is happening at all. Without it the
    // address lines are whatever the CPU left on them, and a decoder
    // that ignored the strobe would select a chip for an address nobody
    // asked for -- continuously, between cycles.
    printf("\nwithout /AS there is no cycle\n");
    idle_state();
    top->a = 0x00DF0000; top->as_n = 1; top->eval();
    ckx("a stale custom chip address selects nothing", selects(), 0);
    ckx("and nothing is acknowledged", top->dsack_n, SZ_NONE);
    top->a = 0x00000000; top->eval();
    ckx("nor does a stale chip RAM address", selects(), 0);
    top->as_n = 0; top->eval();
    ckx("with /AS, the same address is a cycle", selects(), S_CHIP);

    // ---- during DMA ------------------------------------------------------------
    //
    // While someone else has the bus the address on the pins is theirs.
    printf("\nduring DMA, Budgie keeps its hands off\n");
    idle_state();
    top->bgack_n = 0; top->as_n = 0; top->a = 0x00DF0000; top->eval();
    ckx("nothing is selected while /BGACK is low", selects(), 0);
    ckx("and nothing is acknowledged", top->dsack_n, SZ_NONE);
    top->bgack_n = 1; top->eval();
    ckx("and the decode works again afterwards", selects(), S_RGA);

    // ---- the chip RAM's byte lanes and banks ----------------------------------
    //
    // The pin table (A1200 Rev 2, U20) has _CAS, _RAS and _DWE coming
    // IN from Alice and CAS_UU_, CAS_UM_, CAS_LM_, CAS_LL_, RAS_1_ and
    // RAS_0_ going out: Alice runs the memory and Budgie splits her
    // strobes into the four byte lanes of a 32-bit word and two banks.
    // The memory being 32 bits wide is also why Lisa's data bus is --
    // see doc/denise_lisa.md.
    printf("\nAlice's strobes, fanned out into lanes and banks\n");
    idle_state();
    top->as_n = 0; top->eval();          // the CPU has the bus

    auto lanes_for = [&](int siz, int off) {
        top->siz = siz; top->a1a0 = off;
        top->cas_in_n = 0; top->eval();
        int v = (~top->cas_lane_n) & 0xF;
        top->cas_in_n = 1; top->eval();
        return v;
    };
    // `cas_lane_n[3]` is CAS_UU_ -- the TOP byte, D31-D24 -- and
    // `[0]` is CAS_LL_, so a byte at offset 0 is bit 3 of these
    // readings. That is the 68020's convention and not a choice: the
    // first byte of a transfer goes on the high lanes.
    ckx("a long word takes all four lanes", lanes_for(0, 0), 0xF);
    ckx("a byte at offset 0 takes the top lane", lanes_for(1, 0), 0x8);
    ckx("a byte at offset 1 the next one down", lanes_for(1, 1), 0x4);
    ckx("a byte at offset 3 the bottom lane", lanes_for(1, 3), 0x1);
    ckx("a word at offset 0 takes the top two", lanes_for(2, 0), 0xC);
    ckx("a word at offset 2 takes the bottom two", lanes_for(2, 2), 0x3);
    ckx("three bytes at offset 1 take three", lanes_for(3, 1), 0x7);

    // ALICE'S CYCLES TAKE TWO LANES, AND DRA(0) SAYS WHICH TWO. Her own
    // chip RAM data bus is sixteen bits wide against the array's
    // thirty-two, so every access of hers is half a long word, and the
    // one DRAM address pin this chip has is the bit that says which
    // half -- see the note in budgie.sv, which works it out from the
    // pin counts.
    //
    // SIZ is the CPU's and she does not drive it, so it must make no
    // difference here: that is checked by reading the same answer with
    // two different SIZ values.
    top->dbr_n = 0; top->eval();
    // DRA(0) CLEAR is the EVEN word, which big-endian puts in D31-D16:
    // the lanes CAS_UU and CAS_UM, which read as bits 3 and 2 here.
    top->dra0 = 0; top->eval();
    ckx("Alice's cycle to the EVEN word takes the top two lanes",
        lanes_for(1, 2), 0xC);
    ckx("...whatever SIZ says", lanes_for(0, 0), 0xC);
    top->dra0 = 1; top->eval();
    ckx("and the ODD word the bottom two",
        lanes_for(1, 2), 0x3);
    ckx("...whatever SIZ says", lanes_for(0, 0), 0x3);
    // Which matters most on a WRITE: all four lanes would put her word
    // in the half she addressed AND in the one next to it, so every
    // blit and every disk sector would destroy the word beside it.
    top->we_in_n = 0; top->eval();
    ckx("a write to the odd word strobes two lanes, not four",
        lanes_for(0, 0), 0x3);
    top->dra0 = 0; top->eval();
    ckx("and a write to the even word the other two",
        lanes_for(0, 0), 0xC);
    top->we_in_n = 1; top->eval();
    top->dbr_n = 1; top->eval();

    // No /CAS from Alice, no /CAS out: this chip adds a decode, not a
    // cycle.
    top->cas_in_n = 1; top->siz = 0; top->eval();
    ckx("and no lane is strobed without Alice's /CAS",
        (~top->cas_lane_n) & 0xF, 0x0);

    printf("\nCAS_XX_ is the don't-care lane: Alice's /CAS, ungated\n");
    // The fifth /CAS where a word needs four. XX is not a byte
    // position, so it is the strobe for an access whose lanes do not
    // matter -- a refresh. What is tested is that it follows Alice and
    // ignores the lane decode: a one-byte access still strobes it.
    top->siz = 1; top->a1a0 = 1; top->dbr_n = 1;   // one byte, offset 1
    top->cas_in_n = 0; top->eval();
    ckx("only one byte lane", (~top->cas_lane_n) & 0xF, 0x4);
    ck("but CAS_XX_ is strobed anyway", top->cas_xx_n == 0);
    top->siz = 0; top->a1a0 = 0; top->eval();
    ck("and on a longword too", top->cas_xx_n == 0);
    top->cas_in_n = 1; top->eval();
    ck("and released with Alice's", top->cas_xx_n == 1);

    printf("\nand two banks, by one address bit\n");
    top->ras_in_n = 0;
    top->a = 0x000000; top->eval();
    ckx("bank 0 for an address below the boundary",
        (~top->ras_bank_n) & 0x3, 0x1);
    top->a = 1u << 20; top->eval();
    ckx("and bank 1 above it", (~top->ras_bank_n) & 0x3, 0x2);
    top->ras_in_n = 1; top->eval();
    ckx("neither without Alice's /RAS", (~top->ras_bank_n) & 0x3, 0x0);

    printf("\nthe data buffers face whoever has the bus\n");
    idle_state();
    top->as_n = 0; top->eval();
    ck("on for a CPU cycle", !top->oeb_n);
    top->dbr_n = 0; top->eval();
    ck("off while Alice has the bus", top->oeb_n);
    top->dbr_n = 1; top->bgack_n = 0; top->eval();
    ck("and off while another master has it", top->oeb_n);
    top->bgack_n = 1; top->as_n = 1; top->eval();
    ck("and off with no cycle at all", top->oeb_n);

    // ---- the data path --------------------------------------------------------
    //
    // D(0:31) to the CPU and DRD(0:31) to the chip RAM are separate
    // pins, so the chip is a buffer between them -- and a buffer has a
    // direction. Only one side may ever be driven: two drivers on one
    // bus is a short circuit through two output stages, not a wrong
    // answer.
    printf("\nthe data path between the CPU and the chip RAM\n");
    idle_state();
    top->ram_din = 0x12345678; top->cpu_din = 0xA5A5A5A5;

    cycle(0x000000);                     // chip RAM
    top->rw = 1; top->eval();
    ck("a read drives the CPU's bus", top->cpu_doe);
    ck("and not the memory's", !top->ram_doe);
    ckx("with what the memory is holding", top->cpu_dout, 0x12345678);

    top->rw = 0; top->eval();
    ckx("a write drives BOTH halves of the memory's bus",
        top->ram_doe, 0x3);
    ck("and not the CPU's", !top->cpu_doe);
    ckx("with what the CPU is holding", top->ram_dout, 0xA5A5A5A5u);

    // ---- AND THE TWO HALVES, WHICH IS WHAT DRA(0) IS FOR ------------------
    //
    // While Alice has the bus the CPU's side is off: she talks to the
    // memory directly and a buffer left on would put the CPU's last
    // data on her bus. The MEMORY side is a different matter, and this
    // is the one thing in this chip that the pin NAMES do not tell you
    // -- the schematic's bus index column does. Alice's DRD15..DRD0 tap
    // the array's DRD(31:0) at indices 31 down to 16, so her sixteen
    // data pins are on the HIGH half, which is where big-endian puts
    // the EVEN word. Her cycle to that word needs nothing moved; her
    // cycle to the ODD word needs this chip to join the two halves of
    // its own DRD bus, in the direction of the cycle.
    //
    // DRA(0) is the bit that says which, and the direction comes from
    // Alice's write strobe because she drives no R/W here.
    top->dbr_n = 0;
    top->dra0 = 0; top->we_in_n = 1; top->eval();
    ck("the CPU's side is off while Alice has the bus", !top->cpu_doe);
    ckx("and her cycle to the EVEN word needs nothing moved",
        top->ram_doe, 0x0);
    top->dra0 = 1; top->eval();
    ckx("an ODD-word read drives the high half, where her pins are",
        top->ram_doe, 0x2);
    ckx("...with the low half's data",
        (top->ram_dout >> 16) & 0xFFFF, 0x5678);
    top->we_in_n = 0; top->eval();
    ckx("an ODD-word write drives the low half", top->ram_doe, 0x1);
    ckx("...with Alice's word, which arrives on the high half",
        top->ram_dout & 0xFFFF, 0x1234);
    ck("and the CPU's side stays off throughout", !top->cpu_doe);
    // Never both halves at once on an Alice cycle: that would be this
    // chip driving the half the memory is driving.
    top->we_in_n = 1; top->eval();
    ck("never both halves on a cycle of hers", top->ram_doe != 0x3);
    top->dra0 = 0; top->we_in_n = 1; top->dbr_n = 1; top->eval();

    // ...nor for a cycle that is not the chip RAM's. The path exists
    // for the memory; a ROM or Gayle cycle has nothing to do with it.
    cycle(0xF80000);                     // the ROM
    top->rw = 1; top->eval();
    ck("nor for a ROM cycle", !top->cpu_doe && !top->ram_doe);
    cycle(0xDA0000);                     // Gayle's window
    ck("nor for Gayle's", !top->cpu_doe && !top->ram_doe);

    no_cycle();
    ck("and nothing is driven with no cycle at all",
       !top->cpu_doe && !top->ram_doe);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
