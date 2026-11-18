// tb_denise_burst.cpp - the colour burst gate.
//
//     make check-denise_burst
//
// The test is the WINDOW: where it opens, how long it stays open, that
// it is once per line, and that vertical sync suppresses it. A receiver
// phase-locks its subcarrier oscillator to that burst, so a window in
// the wrong place is a monochrome picture and a window during the broad
// pulses is worse.
//
// Every Denise has the pin -- 18 on the 8362 and 58 on Lisa -- so this
// block is instantiated by both, and the option straps that used to
// share the file are their own block now (tb_denise_opts.cpp): they are
// a feature of the A4000's BOARD, not of the video standard.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

#include "Vdenise_burst.h"
#include "verilated.h"
#include <cstdio>

static Vdenise_burst *top;
static int fails;

enum { BURST_START = 20, BURST_LEN = 8 };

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

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vdenise_burst;

    top->clk = 0; top->rst = 1;
    top->pix_en = 0; top->line_start = 0; top->vsync = 0;
    tick(); tick();
    top->rst = 0; top->eval();
    top->pix_en = 1;

    printf("\nthe colour burst: one window a line, on the back porch\n");
    top->vsync = 0;
    // Walk a line and record where the gate is high.
    int first = -1, last = -1, count = 0;
    top->line_start = 1; top->pix_en = 1; tick();
    top->line_start = 0;
    for (int h = 0; h < 227; h++) {
        if (top->burst) {
            if (first < 0) first = h;
            last = h;
            count++;
        }
        tick();
    }
    ckx("it opens where the back porch is", first, BURST_START);
    ckx("and closes after its length", last, BURST_START + BURST_LEN - 1);
    ckx("one continuous window", count, BURST_LEN);

    printf("\nand it happens again on the next line\n");
    top->line_start = 1; tick();
    top->line_start = 0;
    int first2 = -1, count2 = 0;
    for (int h = 0; h < 227; h++) {
        if (top->burst) { if (first2 < 0) first2 = h; count2++; }
        tick();
    }
    ckx("at the same place", first2, BURST_START);
    ckx("and the same length", count2, BURST_LEN);

    printf("\nvertical sync suppresses it\n");
    // In both PAL and NTSC the broad pulses carry no burst. A receiver
    // that saw one there would phase-lock to something that is not on
    // a back porch.
    top->vsync = 1;
    top->line_start = 1; tick();
    top->line_start = 0;
    int during_vsync = 0;
    for (int h = 0; h < 227; h++) {
        if (top->burst) during_vsync++;
        tick();
    }
    ckx("no burst at all", during_vsync, 0);

    top->vsync = 0;
    top->line_start = 1; tick();
    top->line_start = 0;
    int after = 0;
    for (int h = 0; h < 227; h++) { if (top->burst) after++; tick(); }
    ckx("and it comes back afterwards", after, BURST_LEN);

    printf("\nthe window counts colour clocks, not core clocks\n");
    // pix_en is one tick per colour clock, so with it low nothing
    // advances: a core that counted its own clock would put the burst
    // in a different place at every pixel rate.
    top->line_start = 1; tick();
    top->line_start = 0; top->pix_en = 0;
    int stalled = 0;
    for (int i = 0; i < 100; i++) { if (top->burst) stalled++; tick(); }
    ckx("with no colour clocks, the window never opens", stalled, 0);
    top->pix_en = 1;

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
