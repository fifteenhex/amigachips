// tb_akiko_decode.cpp - the CD32's address decode.
//
//     make check-akiko_decode
//
// A decode's failure mode is answering for somebody else's address, so
// the test is a SWEEP: every one of the 256 pages of the 24-bit map,
// checked against exactly one expected select. That is the only form
// of test that catches a boundary that is one page out, which is the
// mistake a hand-written decode actually makes.
//
// Then the three things that are not address arithmetic: the overlay
// (set by reset, so the CPU can fetch its vectors), /DBR (waiting
// means the selects are NOT asserted), and /PUNT (an expansion card
// answering means this chip answers for nothing at all).
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

#include "Vakiko_decode.h"
#include "verilated.h"
#include <cstdio>

static Vakiko_decode *top;
static int fails;

enum { OVL_OFFSET = 0x0028 };

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckx(const char *w, long got, long want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %ld want %ld\n", w, got, want); fails++; }
}

static void tick() {
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
}

// The three selects as a nibble, active high: {rom, reg, ram}.
static int sel_at(int page) {
    top->a = page; top->eval();
    return ((top->romen_n ? 0 : 4) | (top->regen_n ? 0 : 2) |
            (top->ramen_n ? 0 : 1));
}

enum { NOTHING = 0, RAM = 1, REG = 2, ROM = 4 };

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vakiko_decode;

    top->clk = 0; top->rst = 1;
    top->a = 0; top->as_n = 1; top->bg_n = 1; top->dbr_n = 1;
    top->punt_n = 1; top->scanen_n = 1; top->cpu_in = 1;
    top->addr = 0; top->sel = 0; top->we = 0; top->din = 0;
    tick(); tick();
    top->rst = 0; top->eval();

    printf("\nthe overlay is set BY reset\n");
    ck("so the CPU can fetch its vectors out of ROM",
       top->overlay_out == 1);
    top->as_n = 0; top->eval();
    ckx("page $00 reads as ROM, not chip RAM", sel_at(0x00), ROM);
    ckx("and so does page $07, the top of the window", sel_at(0x07), ROM);
    ckx("page $08 is past it and is chip RAM", sel_at(0x08), RAM);

    printf("\nand a register write clears it\n");
    top->addr = OVL_OFFSET; top->sel = 1; top->we = 1; top->din = 0;
    tick();
    top->sel = 0; top->we = 0; top->eval();
    ck("the overlay is off", top->overlay_out == 0);
    ckx("page $00 is chip RAM now", sel_at(0x00), RAM);

    printf("\nthe whole 24-bit map, page by page\n");
    // Every page gets exactly one answer, and the sweep is what makes
    // a boundary one page out visible.
    int wrong = 0, first_wrong = -1;
    for (int p = 0; p < 256; p++) {
        int want = NOTHING;
        if (p <= 0x1F)      want = RAM;     // 2 MB of chip RAM
        else if (p == 0xDF) want = REG;     // the custom registers
        else if (p >= 0xF8) want = ROM;     // 512 KB of ROM
        if (sel_at(p) != want) {
            wrong++;
            if (first_wrong < 0) first_wrong = p;
        }
    }
    if (wrong) printf("       first wrong page: $%02X\n", first_wrong);
    ckx("all 256 pages decode to exactly one select", wrong, 0);

    // The boundaries themselves, named, so a failure says which one.
    ckx("$1F is the last chip RAM page", sel_at(0x1F), RAM);
    ckx("$20 is nothing", sel_at(0x20), NOTHING);
    ckx("$DE is nothing: the CD32 has no Gayle ID", sel_at(0xDE), NOTHING);
    ckx("$DF is the custom registers", sel_at(0xDF), REG);
    ckx("$E0 is nothing", sel_at(0xE0), NOTHING);
    ckx("$F7 is nothing: one ROM, 512 KB", sel_at(0xF7), NOTHING);
    ckx("$F8 is the first ROM page", sel_at(0xF8), ROM);
    ckx("$FF is the last", sel_at(0xFF), ROM);

    printf("\n/BLS is BANK6, and is not qualified by the cycle\n");
    // Gary's specification does not qualify it; nor does Gary's core.
    top->as_n = 1; top->a = 0xC0; top->eval();
    ck("asserted in $C00000 with no cycle at all", top->bls_n == 0);
    top->a = 0xDF; top->eval();
    ck("and at the top of the bank", top->bls_n == 0);
    top->a = 0xE0; top->eval();
    ck("released above it", top->bls_n == 1);
    top->a = 0xBF; top->eval();
    ck("and below it", top->bls_n == 1);

    printf("\nwaiting for Alice means the selects are NOT asserted\n");
    top->as_n = 0; top->dbr_n = 0; top->eval();
    ckx("a chip RAM cycle while she has the bus: nothing", sel_at(0x00),
        NOTHING);
    ck("and it is reported as waiting", top->waiting == 1);
    ckx("a register cycle likewise", sel_at(0xDF), NOTHING);
    // ROM is not on the chip bus, so it does not wait. A decode that
    // held every cycle would make a machine with fast ROM no faster
    // than one without.
    ckx("but a ROM cycle does not wait", sel_at(0xF8), ROM);
    ck("and is not reported as waiting", top->waiting == 0);
    top->dbr_n = 1; top->eval();

    printf("\nan expansion card asserting /PUNT takes the whole cycle\n");
    top->punt_n = 0; top->eval();
    ckx("chip RAM: nothing", sel_at(0x00), NOTHING);
    ckx("the registers: nothing", sel_at(0xDF), NOTHING);
    ckx("the ROM: nothing", sel_at(0xF8), NOTHING);
    ck("and not reported as waiting either -- it is not a wait",
       top->waiting == 0);
    top->punt_n = 1; top->eval();

    printf("\nnor does anything answer without a cycle\n");
    top->as_n = 1; top->eval();
    ckx("no /AS: nothing", sel_at(0x00), NOTHING);
    top->as_n = 0; top->bg_n = 0; top->eval();
    ckx("another master has the bus: nothing", sel_at(0x00), NOTHING);
    top->bg_n = 1; top->eval();
    ckx("and back to normal", sel_at(0x00), RAM);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
