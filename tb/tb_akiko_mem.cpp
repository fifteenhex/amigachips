// tb_akiko_mem.cpp - the CD32's chip RAM controller.
//
//     make check-akiko_mem
//
// The lane decode is enumerated, not sampled: every size at every
// offset, sixteen combinations, because a wrong lane writes a byte to
// the wrong address and that is the failure this project most wants to
// be unable to ship.
//
// The other half is who owns the bus. Alice taking all four lanes, and
// neither data buffer being driven while she or another master has the
// bus, are the cases that distinguish a memory controller from a
// decoder.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

#include "Vakiko_mem.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>

static Vakiko_mem *top;
static int fails;

// SIZE_1, SIZE_0
enum { SZ_LONG = 0, SZ_BYTE = 1, SZ_WORD = 2, SZ_THREE = 3 };

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckx(const char *w, long got, long want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %ld want %ld\n", w, got, want); fails++; }
}

// The four /CAS pins as a nibble, active high for legibility, in pin
// order: {CAS_UU, CAS_UM, CAS_LM, CAS_LL}. CAS_UU is the byte at the
// LOWEST address.
static int cas(int siz, int off, bool dbr_free = true) {
    top->siz = siz; top->a1a0 = off;
    top->dbr_n = dbr_free ? 1 : 0;
    top->cas_in_n = 0;                 // Alice is strobing
    top->eval();
    return (~top->cas_lane_n) & 0xf;
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vakiko_mem;

    top->as_n = 0; top->rw = 1; top->ramen_n = 0;
    top->dbr_n = 1; top->bg_n = 1;
    top->ras_in_n = 1; top->cas_in_n = 1; top->we_in_n = 1;
    top->dra0_in = 0; top->dra1_in = 0;
    top->cpu_din = 0; top->ram_din = 0;
    top->eval();

    printf("\nthe byte lanes, every size at every offset\n");
    // CAS_UU is lane 3 of the internal numbering, so a byte at offset 0
    // is 0b1000 in pin order.
    ckx("one byte at offset 0: CAS_UU", cas(SZ_BYTE, 0), 0x8);
    ckx("one byte at offset 1: CAS_UM", cas(SZ_BYTE, 1), 0x4);
    ckx("one byte at offset 2: CAS_LM", cas(SZ_BYTE, 2), 0x2);
    ckx("one byte at offset 3: CAS_LL", cas(SZ_BYTE, 3), 0x1);

    ckx("two bytes at offset 0", cas(SZ_WORD, 0), 0xc);
    ckx("two bytes at offset 1", cas(SZ_WORD, 1), 0x6);
    ckx("two bytes at offset 2", cas(SZ_WORD, 2), 0x3);
    ckx("two bytes at offset 3: only the last lane fits",
        cas(SZ_WORD, 3), 0x1);

    ckx("three bytes at offset 0", cas(SZ_THREE, 0), 0xe);
    ckx("three bytes at offset 1", cas(SZ_THREE, 1), 0x7);
    ckx("three bytes at offset 2: two fit", cas(SZ_THREE, 2), 0x3);
    ckx("three bytes at offset 3: one fits", cas(SZ_THREE, 3), 0x1);

    printf("\nSIZE = 00 is a LONGWORD, which is the encoding trap\n");
    ckx("four bytes at offset 0: all four lanes", cas(SZ_LONG, 0), 0xf);
    ckx("four bytes at offset 1: three fit", cas(SZ_LONG, 1), 0x7);
    ckx("four bytes at offset 2: two fit", cas(SZ_LONG, 2), 0x3);
    ckx("four bytes at offset 3: one fits", cas(SZ_LONG, 3), 0x1);
    ck("and it is not treated as the small case",
       cas(SZ_LONG, 0) != cas(SZ_BYTE, 0));

    // ALICE TAKES TWO LANES AND DRA(0) SAYS WHICH TWO. Her own chip RAM
    // data bus is sixteen bits against this memory's thirty-two, so
    // every access of hers is half a long word -- see the note in
    // akiko_mem.sv, which works it out from the pin counts, and
    // doc/budgie.md, where the same argument closed the same pin on the
    // A1200's bridge.
    //
    // The CPU's SIZE is not hers and must make no difference, which is
    // checked by reading the same answer with two different sizes.
    printf("\nAlice takes TWO lanes, and DRA(0) says which two\n");
    top->dra0_in = 0; top->eval();
    ckx("her cycle to the EVEN word: the top two lanes",
        cas(SZ_BYTE, 1, false), 0xc);
    ckx("...whatever the CPU's SIZE says", cas(SZ_WORD, 3, false), 0xc);
    top->dra0_in = 1; top->eval();
    ckx("and to the ODD word: the bottom two",
        cas(SZ_BYTE, 1, false), 0x3);
    ckx("...whatever the CPU's SIZE says", cas(SZ_WORD, 3, false), 0x3);
    // Which matters most on a WRITE: all four lanes would put her word
    // in the half she addressed AND the one beside it, so every blit
    // and every disk sector would destroy the word next to it.
    top->we_in_n = 0; top->eval();
    ckx("a write of hers strobes two lanes, not four",
        cas(SZ_LONG, 0, false), 0x3);
    top->dra0_in = 0; top->eval();
    ckx("and the other two for the even word",
        cas(SZ_LONG, 0, false), 0xc);
    top->we_in_n = 1; top->eval();

    printf("\nno lane is strobed without Alice's /CAS\n");
    top->cas_in_n = 1; top->siz = SZ_LONG; top->a1a0 = 0;
    top->dbr_n = 1; top->eval();
    ckx("her /CAS high, all four lanes high", top->cas_lane_n & 0xf, 0xf);

    printf("\n/RAS and the write strobe are hers, passed on\n");
    top->ras_in_n = 0; top->we_in_n = 0; top->eval();
    ck("/RAS follows hers", top->ras_n == 0);
    ck("/BWE follows hers", top->bwe_n == 0);
    top->ras_in_n = 1; top->we_in_n = 1; top->eval();
    ck("and releases with hers", top->ras_n == 1 && top->bwe_n == 1);

    printf("\nBDRA(1) is DRA(1) buffered, as BWE_ is WE_\n");
    // Not inverted, and that is the check worth having: a buffer that
    // inverted a DRAM address bit would address the wrong row half the
    // time, which is to say it would work on half the accesses.
    top->dra1_in = 0; top->eval();
    ck("low follows low", top->bdra1_out == 0);
    top->dra1_in = 1; top->eval();
    ck("high follows high", top->bdra1_out == 1);
    // And it is DRA(1) it follows, not DRA(0): the two are different
    // pins and this chip buffers only one of them.
    top->dra1_in = 0; top->dra0_in = 1; top->eval();
    ck("and it follows DRA(1), not DRA(0)", top->bdra1_out == 0);
    top->dra0_in = 0; top->eval();

    printf("\nthe data path: one buffer with a direction\n");
    top->as_n = 0; top->ramen_n = 0; top->dbr_n = 1; top->bg_n = 1;
    top->cpu_din = 0x11223344u; top->ram_din = 0xaabbccddu;
    top->rw = 1; top->eval();
    ck("a read drives the CPU's bus", top->cpu_doe == 1);
    ckx("with what the memory holds", top->cpu_dout, 0xaabbccddu);
    ck("and not the memory's", top->ram_doe == 0);

    top->rw = 0; top->eval();
    ckx("a write drives BOTH halves of the memory's bus",
        top->ram_doe, 0x3);
    ckx("with what the CPU holds", top->ram_dout, 0x11223344u);
    ck("and not the CPU's", top->cpu_doe == 0);

    // ---- AND THE TWO HALVES, WHICH IS WHAT DRA(0) IS FOR --------------
    //
    // Alice's sixteen data pins are on the HIGH half of the array's
    // thirty-two -- the schematic's bus index column has her
    // DRD15..DRD0 tapping DRD(31:0) at 31 down to 16 -- and that is
    // where big-endian puts the EVEN word. So her cycle to the even
    // word needs nothing moved, and her cycle to the ODD word needs
    // this chip to join the two halves of its own DRD bus, in the
    // direction her write strobe gives.
    printf("\nAlice's half-word path, which DRA(0) picks\n");
    top->dbr_n = 0; top->rw = 1;
    top->dra0_in = 0; top->we_in_n = 1; top->eval();
    ck("the CPU's side is off while she has the bus", top->cpu_doe == 0);
    ckx("and her cycle to the EVEN word needs nothing moved",
        top->ram_doe, 0x0);
    top->dra0_in = 1; top->eval();
    ckx("an ODD-word read drives the high half, where her pins are",
        top->ram_doe, 0x2);
    ckx("...with the low half's data",
        (top->ram_dout >> 16) & 0xFFFF, 0xccdd);
    top->we_in_n = 0; top->eval();
    ckx("an ODD-word write drives the low half", top->ram_doe, 0x1);
    ckx("...with her word, which arrives on the high half",
        top->ram_dout & 0xFFFF, 0xaabb);
    ck("and the CPU's side stays off", top->cpu_doe == 0);
    top->we_in_n = 1; top->dra0_in = 0; top->eval();

    printf("\nand nobody is driven when the CPU does not own the cycle\n");
    top->rw = 1; top->dbr_n = 0; top->eval();
    ckx("not while Alice has the bus -- bar the half-word path, which"
        " needs her word address",
        (top->cpu_doe << 2) | top->ram_doe, 0);
    top->dra0_in = 0; top->eval();
    top->dbr_n = 1; top->bg_n = 0; top->eval();
    ckx("nor while another master has it",
        (top->cpu_doe << 2) | top->ram_doe, 0);
    top->bg_n = 1; top->ramen_n = 1; top->eval();
    ckx("nor for a cycle to somebody else",
        (top->cpu_doe << 2) | top->ram_doe, 0);
    top->ramen_n = 0; top->as_n = 1; top->eval();
    ckx("nor with no cycle at all",
        (top->cpu_doe << 2) | top->ram_doe, 0);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
