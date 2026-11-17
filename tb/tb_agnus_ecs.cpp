// tb_agnus_ecs.cpp - the ECS Agnus: 8372A and 8375.
//
// Only what ECS ADDS is tested here. Agnus itself, and the Fat Agnus
// additions (the DRAM controller, the clocks, the chip RAM wrap), have
// their own testbenches; this one is about the three things that make an
// 8372A a different chip from an 8371:
//
//   * THE IDENTIFICATION in VPOSR bits 14..8, which is how Kickstart
//     decides whether the ECS modes exist and how much chip RAM to put
//     on the free list. Bit 12 of the word is NTSC mode and is LIVE: it
//     follows BEAMCON0's PAL bit, which software can change.
//
//   * THE PROGRAMMABLE BEAM. BEAMCON0 and eleven registers that give
//     the line length, the frame length and the sync and blanking
//     positions outright. The checks here set a deliberately absurd
//     40-colour-clock line and 20-line frame and COUNT, because a
//     recreation that stores the registers and goes on using 227x312
//     passes every check that only reads them back.
//
//   * DIWHIGH, and the rule that makes it safe: writing DIWSTRT or
//     DIWSTOP puts the made-up high bits BACK, which is why software
//     written for an OCS machine still gets its display window right on
//     an ECS one.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

#include <cstdio>
#include <cstdint>
#include "Vagnus_ecs.h"
#include "verilated.h"

static Vagnus_ecs *top;
static int fails;

enum { A_VPOSR = 0x004 >> 1, A_VHPOSR = 0x006 >> 1, A_VPOS = 0x02A >> 1,
       A_VHPOS = 0x02C >> 1,
       A_DMACON = 0x096 >> 1, A_BPLCON0 = 0x100 >> 1,
       A_DIWSTRT = 0x08E >> 1, A_DIWSTOP = 0x090 >> 1,
       A_DDFSTRT = 0x092 >> 1, A_DDFSTOP = 0x094 >> 1,
       A_BPL1PTH = 0x0E0 >> 1,
       A_HTOTAL = 0x1C0 >> 1, A_HSSTOP = 0x1C2 >> 1,
       A_HBSTRT = 0x1C4 >> 1, A_HBSTOP = 0x1C6 >> 1,
       A_VTOTAL = 0x1C8 >> 1, A_VSSTOP = 0x1CA >> 1,
       A_VBSTRT = 0x1CC >> 1, A_VBSTOP = 0x1CE >> 1,
       A_BEAMCON0 = 0x1DC >> 1, A_HSSTRT = 0x1DE >> 1,
       A_VSSTRT = 0x1E0 >> 1, A_DIWHIGH = 0x1E4 >> 1 };

// BEAMCON0
static const uint16_t VARVBEN = 1 << 12, LOLDIS = 1 << 11,
                      VARVSYEN = 1 << 9, VARHSYEN = 1 << 8,
                      VARBEAMEN = 1 << 7, DISPLAYPAL = 1 << 5;

static const uint16_t SET = 0x8000, DMAEN = 0x0200, BPLEN = 0x0100;

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckx(const char *w, int got, int want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %d want %d\n", w, got, want); fails++; }
}

static int line_starts, hsync_cycles, hblank_cycles, vblank_lines;
static int diw_lines, vertb_count;
// Slots granted while the memory was still busy: see colour().
static int overruns;
// The row of the FIRST DRAM cycle. /RAS falling is what latches the
// row, and the address still holds it at that instant -- a sample taken
// while /RAS is low gets the column, and one taken at the end of a
// frame gets whatever the pointer has advanced to.
static int first_row = -1;
static int prev_ras = 1;

static void clk1(bool cck) {
    top->cck = cck; top->eval();
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
    if (cck) {
        if (top->line_start) line_starts++;
        if (top->int_vertb)  vertb_count++;
        if (top->mem_overrun) overruns++;
        if (top->hsync)  hsync_cycles++;
        if (top->hblank) hblank_cycles++;
        if (top->line_start) {
            if (top->vblank) vblank_lines++;
            if (top->diw_line) diw_lines++;
        }
    }
    // The DRAM strobes are watched on EVERY master clock and not only
    // on the colour clocks: a memory cycle happens between them, and a
    // sampler that only looks once per colour clock sees one clock in
    // eight and misses every edge.
    if (prev_ras && !top->ras_n && first_row < 0) first_row = top->dram_addr;
    prev_ras = top->ras_n;
    top->cck = 0; top->eval();
}
// A COLOUR CLOCK IS EIGHT MASTER CLOCKS, not one. That matters here and
// nowhere else: Fat Agnus has a real DRAM controller under it, a memory
// cycle takes several clocks, and a slot has to be long enough to
// contain one. On hardware it is -- 280 ns against a DRAM access -- and
// a simulation that asserts the colour clock every master clock grants
// slots faster than the memory can serve them, which loses fetches.
// `mem_overrun` says when that has happened and is checked below.
static const int CLKS_PER_CCK = 8;
static void colour(int n = 1) {
    for (int i = 0; i < n; i++) {
        clk1(true);
        for (int j = 1; j < CLKS_PER_CCK; j++) clk1(false);
    }
}

static void wr(int a, uint16_t v) {
    top->cpu_addr = a; top->cpu_we = 1; top->cpu_din = v;
    clk1(false);
    top->cpu_we = 0; top->cpu_addr = 0; top->cpu_din = 0; top->eval();
}
static uint16_t rd(int a) {
    top->cpu_addr = a; top->cpu_we = 0; top->eval();
    uint16_t v = top->dout;
    top->cpu_addr = 0; top->eval();
    return v;
}

static void reset_chip() {
    top->ersy = 0; top->hsy_n = 1; top->vsy_n = 1;
    top->rst = 1; top->cpu_we = 0; top->cpu_addr = 0; top->cpu_din = 0;
    top->cck = 0; top->lace = 0;
    top->dsk_req = 0; top->aud_req = 0; top->aud_reload = 0;
    top->cpu_req = 0; top->mem_din = 0;
    line_starts = hsync_cycles = hblank_cycles = 0;
    vblank_lines = diw_lines = vertb_count = 0;
    clk1(false); clk1(false);
    top->rst = 0; clk1(false);
}

// Colour clocks from one line_start to the next: the line length the
// counter is ACTUALLY using, rather than the one in the register.
//
// line_start is a PULSE on a colour clock -- it is a function of the
// clock enable, so it is already gone by the time colour() returns.
// Everything here therefore watches the counters that clk1() keeps from
// INSIDE the clock. Reading top->line_start after colour() sees zero
// every time, which is a trap that costs an hour each time it is fallen
// into.
static void align() {
    int n0 = line_starts;
    for (int i = 0; i < 8000 && line_starts == n0; i++) colour();
}
// Measures the line that starts HERE, and leaves the beam at the start
// of the next one -- so consecutive calls measure consecutive lines.
// They have to: an NTSC line length alternates, and a measurement that
// re-aligns first would measure every other line and find them all the
// same length.
static int measure_line() {
    int n0 = line_starts, n = 0;
    for (; n < 8000 && line_starts == n0; n++) colour();
    return n;
}
// The same, reporting LOL for the line being measured -- taken from
// VPOSR, which is where software reads it, so the register and the
// counter are checked together.
//
// line_start is high on the LAST colour clock of a line, not the first
// -- it is what makes the counter wrap -- so at the moment the count
// rolls over, LOL still describes the line that is ending. The bit for
// the new line is there one colour clock later, which is why this reads
// it after the first step rather than before.
static int measure_line_lol(int &lol) {
    int n0 = line_starts;
    colour();
    lol = (rd(A_VPOSR) >> 7) & 1;
    if (lol != (int)top->lol) {
        printf("  FAIL VPOSR bit 7 disagrees with the LOL pin\n");
        fails++;
    }
    int n = 1;
    for (; n < 8000 && line_starts == n0; n++) colour();
    return n;
}
// To the start of the next frame.
static void wait_frame() {
    int n0 = vertb_count;
    for (int i = 0; i < 400000 && vertb_count == n0; i++) colour();
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vagnus_ecs;

    // ---- the chip identification ---------------------------------------------
    printf("the chip identification says ECS\n");
    top->ntsc = 0;
    reset_chip();
    ckx("an 8372A reports $20 in VPOSR bits 14..8",
        (rd(A_VPOSR) >> 8) & 0x7F, 0x20);

    // THE ANSWER REACHES THE PINS. `dout_oe` is what the pad layer
    // turns into a bus driver, and it comes from the Agnus inside --
    // so a wrapper that forgot to connect it would read every register
    // correctly in simulation and drive nothing in the machine.
    top->cpu_addr = A_VPOSR; top->cpu_we = 0; top->eval();
    ck("the bus is driven for VPOSR", top->dout_oe != 0);
    top->cpu_addr = A_BPLCON0; top->eval();
    ck("and not for a write-only register", top->dout_oe == 0);

    // Bit 12 of the word is NTSC mode. On an ECS part that is not the
    // pin: it is BEAMCON0's PAL bit, which software writes -- an A500+
    // can be switched to 60 Hz from software and the identification
    // tells the truth about it afterwards.
    ckx("and in PAL the NTSC bit is clear", (rd(A_VPOSR) >> 12) & 1, 0);
    wr(A_BEAMCON0, 0);                      // PAL bit clear = NTSC
    ckx("clearing BEAMCON0's PAL bit reports NTSC",
        (rd(A_VPOSR) >> 12) & 1, 1);
    ckx("and the rest of the identification is unchanged",
        (rd(A_VPOSR) >> 8) & 0x7F, 0x30);
    wr(A_BEAMCON0, DISPLAYPAL);
    ckx("setting it reports PAL again", (rd(A_VPOSR) >> 12) & 1, 0);

    // The pin still decides at reset, which is how a machine comes up in
    // its own standard before any software runs.
    top->ntsc = 1;
    reset_chip();
    ckx("after reset the identification follows the PAL/NTSC pin",
        (rd(A_VPOSR) >> 12) & 1, 1);
    top->ntsc = 0;
    reset_chip();

    // ---- VPOSR carries more on ECS -------------------------------------------
    printf("\nVPOSR reports the wider counter and the long line\n");
    // Three bits of vertical position instead of one, because the
    // counter is eleven bits wide -- VTOTAL can ask for more than 512
    // lines. Writing VPOS places all three.
    wr(A_VPOS, 0x0005);
    ckx("VPOS writes V10..V8 and VPOSR reads them back",
        rd(A_VPOSR) & 0x7, 0x5);
    wr(A_VPOS, 0x0000);
    ckx("and zero is zero", rd(A_VPOSR) & 0x7, 0x0);

    // ---- the programmable beam ------------------------------------------------
    printf("\nthe programmable beam\n");
    reset_chip();
    align();
    ckx("a PAL line is 227 colour clocks to start with", measure_line(), 227);

    // Writing the registers is not enough: VARBEAMEN is the master
    // switch, and that is deliberate -- software sets up eleven
    // registers and then switches over, and the display must not change
    // half way through.
    wr(A_HTOTAL, 39);                       // HTOTAL names the LAST count
    align();
    ckx("HTOTAL alone changes nothing without VARBEAMEN",
        measure_line(), 227);
    wr(A_BEAMCON0, DISPLAYPAL | VARBEAMEN);
    align();
    ckx("with VARBEAMEN the line is HTOTAL+1 colour clocks",
        measure_line(), 40);
    wr(A_HTOTAL, 99);
    align();
    ckx("and it follows the register", measure_line(), 100);

    // The frame length, the same way. Counted in line_starts, so a
    // broken HTOTAL cannot fake it.
    wr(A_BEAMCON0, DISPLAYPAL);
    wr(A_HTOTAL, 39);
    wr(A_VTOTAL, 19);                       // 20 lines
    wr(A_BEAMCON0, DISPLAYPAL | VARBEAMEN);
    // Find a frame boundary, then count lines to the next one.
    wait_frame();
    line_starts = 0;
    wait_frame();
    ckx("a frame is VTOTAL+1 lines", line_starts, 20);

    // ---- programmable sync ----------------------------------------------------
    printf("\nprogrammable sync and blanking\n");
    reset_chip();
    wr(A_HTOTAL, 99);
    // A five-colour-clock pulse, chosen because the FIXED pulse is ten
    // wide: an earlier version of this check asked for ten and passed
    // whether or not VARHSYEN did anything at all.
    wr(A_HSSTRT, 10);
    wr(A_HSSTOP, 15);
    wr(A_BEAMCON0, DISPLAYPAL | VARBEAMEN);
    // VARHSYEN is a SEPARATE enable: a programmable line length with
    // the standard sync position is a real configuration, and it is
    // what you get before HSSTRT/HSSTOP are trusted.
    (void)measure_line();
    hsync_cycles = 0;
    (void)measure_line();
    ckx("without VARHSYEN the sync is still the fixed ten wide",
        hsync_cycles, 10);
    wr(A_BEAMCON0, DISPLAYPAL | VARBEAMEN | VARHSYEN);
    hsync_cycles = 0;
    (void)measure_line();
    ckx("with it, HSYNC is HSSTRT..HSSTOP wide", hsync_cycles, 5);

    // Blanking is a flip-flop, not a comparison, because the horizontal
    // blank WRAPS around the end of a line: it starts late and ends
    // early in the next one. A comparison cannot express that at all.
    reset_chip();
    wr(A_HTOTAL, 99);
    wr(A_HBSTRT, 90);
    wr(A_HBSTOP, 10);
    wr(A_BEAMCON0, DISPLAYPAL | VARBEAMEN);
    align();
    hblank_cycles = 0;
    (void)measure_line();
    ckx("a blank that wraps the line end is 20 colour clocks long",
        hblank_cycles, 20);

    // Vertical blanking has its own enable too, and its default VBSTRT
    // is line 0 -- where a "v >= vbstrt" comparison would be true for
    // the whole frame and blank the entire display.
    reset_chip();
    wr(A_HTOTAL, 39);
    wr(A_VTOTAL, 99);
    wr(A_VBSTRT, 0);
    wr(A_VBSTOP, 10);
    // Without VARVBEN the vertical blank is the fixed one, even with a
    // programmable frame: the enables are separate because setting the
    // frame length and setting the blanking are separate decisions.
    wr(A_BEAMCON0, DISPLAYPAL | VARBEAMEN);
    wait_frame();
    vblank_lines = 0; line_starts = 0;
    while (line_starts < 100) colour();
    ckx("without VARVBEN the blanking is the fixed 26 lines",
        vblank_lines, 26);

    wr(A_BEAMCON0, DISPLAYPAL | VARBEAMEN | VARVBEN);
    wait_frame();
    vblank_lines = 0; line_starts = 0;
    while (line_starts < 100) colour();
    ckx("with it, vertical blanking is VBSTRT..VBSTOP lines",
        vblank_lines, 10);

    // ---- long lines -----------------------------------------------------------
    printf("\nlong lines, and switching them off\n");
    // NTSC lines alternate 227 and 228 to average 227.5. LOLDIS makes
    // every line the same length, which a programmable mode needs: a
    // line that is sometimes one colour clock longer puts a VGA
    // monitor's sync out.
    top->ntsc = 1;
    reset_chip();
    align();
    // LOL is read at the START of each line, before that line is
    // measured, so the bit and the length describe the same line. An
    // earlier version read it once at the end and compared against
    // whichever answer happened to fit, which a core that always reads
    // zero also satisfies.
    int lol_a, lol_b;
    int a = measure_line_lol(lol_a);
    int b = measure_line_lol(lol_b);
    ck("in NTSC the line length alternates", a != b);
    ck("by exactly one colour clock", (a - b == 1) || (b - a == 1));
    ck("and LOL is set on exactly the long one",
       lol_a == (a == 228) && lol_b == (b == 228));
    ck("so one of the two lines read LOL set", lol_a || lol_b);
    wr(A_BEAMCON0, VARBEAMEN | LOLDIS);
    // HTOTAL has its reset value, which is the PAL length; what matters
    // is that the two measurements now agree.
    align();
    int c = measure_line(), d = measure_line();
    ckx("with LOLDIS every line is the same length", c, d);
    ckx("and LOL reads zero", (rd(A_VPOSR) >> 7) & 1, 0);


    // PAL has no long lines at all -- 227 is not an average of
    // anything, it is the line. So LOL stays clear whatever BEAMCON0
    // says, and a core that toggles it anyway tells software a lie
    // about a PAL machine.
    top->ntsc = 0;
    reset_chip();
    align();
    int pal_lol = 0;
    for (int i = 0; i < 8; i++) {
        int l;
        (void)measure_line_lol(l);
        pal_lol |= l;
    }
    ckx("in PAL there is never a long line", pal_lol, 0);

    // ---- DIWHIGH ---------------------------------------------------------------
    printf("\nDIWHIGH, the ECS display window\n");
    reset_chip();
    // A window from line 44 to line 300: the usual DIWSTRT $2C81 and a
    // DIWSTOP whose vertical byte is $2C again, with the +256 rule
    // making it line 300.
    wr(A_DIWSTRT, 0x2C81);
    wr(A_DIWSTOP, 0x2CC1);
    wr(A_DMACON, SET | DMAEN | BPLEN);
    wr(A_BPLCON0, 0x1000);
    wait_frame();
    diw_lines = 0; line_starts = 0;
    while (line_starts < 312) colour();
    ckx("the +256 rule still gives a 256-line window", diw_lines, 300 - 44);

    // Now move the START above 255 with DIWHIGH: V10..V8 in bits 2..0.
    // DIWHIGH carries the start's high bits AND the stop's, so moving
    // only the start means writing the stop's back at the same time:
    // bits 2..0 are the start's V10..V8 and bits 10..8 the stop's. Line
    // 300 to line 300 is an empty window, which is the clearest thing
    // to count.
    wr(A_DIWHIGH, 0x0101);               // both V8s set: 300 to 300
    wait_frame();
    diw_lines = 0; line_starts = 0;
    while (line_starts < 312) colour();
    ckx("DIWHIGH moves the start above line 255", diw_lines, 0);

    // AND THE RULE THAT MAKES IT SAFE. Writing DIWSTRT puts the START's
    // made-up high bits back -- and only the start's, which is why the
    // stop is still the 300 DIWHIGH set. Software that knows nothing
    // about DIWHIGH therefore cannot be poisoned by whatever was left in
    // it, which is how OCS programs keep working on an ECS machine.
    wr(A_DIWSTRT, 0x2C81);
    wait_frame();
    diw_lines = 0; line_starts = 0;
    while (line_starts < 312) colour();
    ckx("and writing DIWSTRT puts the made-up high bits back",
        diw_lines, 300 - 44);

    // The stop's high bits are the same story in the other direction:
    // DIWHIGH bits 10..8 replace the complement-of-bit-7 rule.
    wr(A_DIWHIGH, 0x0100);               // stop V8 = 1 -> line 44+256 = 300
    wait_frame();
    diw_lines = 0; line_starts = 0;
    while (line_starts < 312) colour();
    ckx("DIWHIGH's stop bits replace the +256 rule", diw_lines, 300 - 44);
    // ...and writing DIWSTOP puts ITS made-up bit back: the complement
    // of bit 7. With a vertical stop byte of $2C, bit 7 is 0, so the
    // ninth bit becomes 1 and the window stops at 300 again -- the same
    // answer by a different route, so the window is set to stop at line
    // 44 instead, where the two cannot agree.
    wr(A_DIWSTOP, 0xACC1);               // vertical stop byte $AC, bit 7 = 1
    wait_frame();
    diw_lines = 0; line_starts = 0;
    while (line_starts < 312) colour();
    ckx("and writing DIWSTOP puts its own made-up bit back",
        diw_lines, 0x0AC - 44);

    // ---- the chip RAM is bigger ------------------------------------------------
    printf("\n1 MB of chip RAM\n");
    // The same test the Fat Agnus testbench does, with the opposite
    // answer: on a 512 KB part word $40100 IS word $100, and on this one
    // it is not.
    reset_chip();
    wr(A_DIWSTRT, 0x2C81); wr(A_DIWSTOP, 0xF4C1);
    wr(A_DDFSTRT, 0x0038); wr(A_DDFSTOP, 0x00D0);
    wr(A_BPLCON0, 0x1000);
    wr(A_BPL1PTH, 0x0008);               // pointer bit 19 = word $40000
    wr(A_BPL1PTH + 1, 0x0200);           // + word $100
    wr(A_DMACON, SET | DMAEN | BPLEN);
    first_row = -1; prev_ras = 1;
    for (int i = 0; i < 227 * 50; i++) colour();
    int row_hi = first_row;
    // Word $40100: row = bits 20..11 = $40100 >> 10 = $100.
    ckx("word $40100 is reachable on a 1 MB part", row_hi, 0x100);

    // And nothing was lost along the way: a slot granted while the
    // memory was still busy loses a fetch, and the whole run is
    // supposed to be free of them.
    ckx("no DMA slot outran the memory", overruns, 0);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
