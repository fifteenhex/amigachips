// tb_denise_burst.cpp - Lisa's colour burst gate and its read of the
// board's option straps.
//
//     make check-denise_burst
//
// The strap read is tested against a MODEL OF THE 74HCT166 on the
// other end of the wire -- loaded from eight jumpers, shifted out MSB
// first -- rather than against the core's own shift register. That is
// the only way to catch a clock edge the wrong way round or a bit
// order reversed, and it is the same reason tb_akiko_cd.cpp plays the
// CD drive.
//
// The burst gate's test is the window: where it opens, how long it
// stays open, that it is once per line, and that vertical sync
// suppresses it. A receiver phase-locks its subcarrier oscillator to
// that burst, so a window in the wrong place is a monochrome picture
// and a window during the broad pulses is worse.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

#include "Vdenise_burst.h"
#include "verilated.h"
#include <cstdio>

static Vdenise_burst *top;
static int fails;

enum { BURST_START = 20, BURST_LEN = 8, OPTS = 8 };

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckx(const char *w, long got, long want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %ld want %ld\n", w, got, want); fails++; }
}

// ---- the 74HCT166 on the other end --------------------------------------
//
// Parallel in, serial out. While shift/load is LOW a clock edge loads
// the parallel inputs; while it is HIGH a clock edge shifts towards QH.
// QH is the MSB of what is loaded, which is why the first bit out is
// the first bit in.
struct Hct166 {
    unsigned char reg = 0;
    unsigned char straps = 0;
    int prev_clk = 0;

    void settle(int sclk, int mld_n) {
        if (!prev_clk && sclk) {           // a rising edge
            if (!mld_n) reg = straps;      // load
            else        reg <<= 1;         // shift towards QH
        }
        prev_clk = sclk;
    }
    int qh() const { return (reg >> 7) & 1; }
};

static Hct166 part;

// The core's `mld` is active HIGH ("loading"); the pin is _MLD. The
// model wants the pin, so the inversion lives here -- in one place,
// which is the point of the helper.
static int mld_pin() { return top->mld ? 0 : 1; }

static void tick() {
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
    // The part sees the pins this chip drives, settled after the edge
    // as a real device would be.
    part.settle(top->sclk, mld_pin());
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vdenise_burst;

    top->clk = 0; top->rst = 1;
    top->pix_en = 0; top->line_start = 0; top->vsync = 0; top->mdat = 0;
    part.straps = 0xA5;
    tick(); tick();
    top->rst = 0; top->eval();

    printf("\nthe option straps are read once, through the 74HCT166\n");
    // Run the engine, driving MDAT from the model's QH each clock.
    for (int i = 0; i < 400 && !top->opts_valid; i++) {
        top->mdat = part.qh(); top->eval();
        top->clk = 0; top->eval();
        top->clk = 1; top->eval();
        part.settle(top->sclk, mld_pin());
    }
    ck("the read completed", top->opts_valid == 1);
    ckx("and the straps arrived, MSB first", top->opts & 0xff, 0xA5);

    printf("\nand not read again: jumpers do not move\n");
    int sclk_edges = 0, prev = top->sclk;
    for (int i = 0; i < 400; i++) {
        top->mdat = part.qh(); top->eval();
        top->clk = 0; top->eval();
        top->clk = 1; top->eval();
        if (prev != top->sclk) sclk_edges++;
        prev = top->sclk;
        part.settle(top->sclk, mld_pin());
    }
    ckx("the shift clock has stopped", sclk_edges, 0);
    ck("the clock is parked low", top->sclk == 0);
    ck("and /MLD is released", mld_pin() == 1);
    ckx("the straps are still there", top->opts & 0xff, 0xA5);

    printf("\na different strap pattern, to show it is not a constant\n");
    top->rst = 1; tick(); tick(); top->rst = 0;
    part = Hct166(); part.straps = 0x3C;
    for (int i = 0; i < 400 && !top->opts_valid; i++) {
        top->mdat = part.qh(); top->eval();
        top->clk = 0; top->eval();
        top->clk = 1; top->eval();
        part.settle(top->sclk, mld_pin());
    }
    ckx("read correctly too", top->opts & 0xff, 0x3C);

    top->rst = 1; tick(); tick(); top->rst = 0;
    part = Hct166(); part.straps = 0x01;
    for (int i = 0; i < 400 && !top->opts_valid; i++) {
        top->mdat = part.qh(); top->eval();
        top->clk = 0; top->eval();
        top->clk = 1; top->eval();
        part.settle(top->sclk, mld_pin());
    }
    // $01 and $80 between them catch a reversed shift, which a
    // symmetrical pattern cannot.
    ckx("and $01 is not $80", top->opts & 0xff, 0x01);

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
