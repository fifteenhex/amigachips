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
       A_VSSTRT = 0x1E0 >> 1, A_HCENTER = 0x1E2 >> 1,
       A_DIWHIGH = 0x1E4 >> 1 };

// BEAMCON0
static const uint16_t HARDDIS = 1 << 14, VARVBEN = 1 << 12, LOLDIS = 1 << 11,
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
// Writes to BPLxDAT, which is how much was actually fetched -- the one
// way to see the fetch window's edges from outside this chip.
static int bpl_writes;
// VSYNC's RISING EDGE: where in the line it happened, and in which kind
// of field. This is what HCENTER moves, and nothing else can see it.
static int vs_rise_h = -1, vs_rise_v = -1, vs_rise_lof = -1, vs_rises;
static int prev_vsync = 0;
// Composite sync: the colour clocks on which it was asserted while
// neither horizontal nor vertical sync was, and the ones inside a
// vertical sync pulse where it was RELEASED -- the serration.
static int csync_cycles, csync_alone, vsync_serrations;
// Clocks where HORIZONTAL sync was asserted and composite sync was
// NOT. Must be none: whatever else /CSY does, every line's horizontal
// pulse has to be on it, or a receiver has no line lock at all. The
// serration window is BEFORE hsync, not during it.
static int hsync_missing_from_csync;
// Colour clocks of VERTICAL sync, per field, and which field.
static int vs_len, vs_len_short = -1, vs_len_long = -1;

static void clk1(bool cck) {
    top->cck = cck; top->eval();
    // THE BEAM POSITION BEFORE THE EDGE, which is the one the chip's
    // comparisons are made against: by the time the clock has been
    // taken, `hpos` has moved on. Sampling after the edge reports every
    // position one colour clock late, which is an hour lost each time.
    int h_before = top->hpos;
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
    if (cck) {
        if (top->line_start) line_starts++;
        if (top->int_vertb)  vertb_count++;
        if (top->mem_overrun) overruns++;
        if (top->hsync)  hsync_cycles++;
        if (top->hblank) hblank_cycles++;
        if (top->csync)  csync_cycles++;
        if (top->csync && !top->hsync && !top->vsync) csync_alone++;
        if (top->vsync && !top->csync) vsync_serrations++;
        if (top->hsync && !top->csync) hsync_missing_from_csync++;
        if (top->vsync && !prev_vsync) {
            vs_rise_h   = h_before;
            vs_rise_v   = top->vpos;
            vs_rise_lof = top->lof;
            vs_rises++;
            vs_len = 0;
        }
        if (top->vsync) vs_len++;
        if (!top->vsync && prev_vsync) {
            // The pulse has ended: record its length against the field
            // it belongs to, which is the one it STARTED in.
            if (vs_rise_lof == 0) vs_len_short = vs_len;
            else                  vs_len_long  = vs_len;
        }
        prev_vsync = top->vsync;
        if (top->line_start) {
            if (top->vblank) vblank_lines++;
            if (top->diw_line) diw_lines++;
        }
    }
    // The RGA bus is watched on every master clock for the same reason
    // as the strobes below: a fetch finishes when the memory answers,
    // which is not on a colour clock.
    if (top->rga_we && top->rga_addr >= (0x110 >> 1)
                    && top->rga_addr <= (0x11E >> 1))
        bpl_writes++;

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
    // The light pen: no pen on the port, and software not asking.
    top->lp_n = 1; top->lpen = 0;
    top->rst = 1; top->cpu_we = 0; top->cpu_addr = 0; top->cpu_din = 0;
    top->cck = 0; top->lace = 0;
    top->dsk_req = 0; top->aud_req = 0; top->aud_reload = 0;
    top->cpu_req = 0; top->mem_din = 0;
    line_starts = hsync_cycles = hblank_cycles = 0;
    vblank_lines = diw_lines = vertb_count = 0;
    bpl_writes = 0;
    vs_rise_h = vs_rise_v = vs_rise_lof = -1; vs_rises = 0; prev_vsync = 0;
    csync_cycles = csync_alone = vsync_serrations = 0;
    hsync_missing_from_csync = 0;
    vs_len = 0; vs_len_short = vs_len_long = -1;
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

    // ---- HCENTER: the half line that makes interlace work --------------------
    //
    // An interlaced display's two fields are HALF A LINE apart, and that
    // half line lives in the VERTICAL SYNC: one field's pulse starts
    // where horizontal sync starts, the other's starts halfway along the
    // line -- at HCENTER. A receiver measures the displacement and puts
    // the field between the other's scanlines; without it both fields
    // land on top of each other and an interlaced picture is a
    // flickering non-interlaced one.
    //
    // Which means HCENTER cannot be seen by reading the register, or by
    // counting lines, or anywhere but in WHERE IN THE LINE vertical sync
    // begins -- so that is what this measures, in both kinds of field.
    printf("\nHCENTER: vertical sync starts half a line later in the long field\n");
    reset_chip();
    top->lace = 1; top->eval();          // interlaced: the fields alternate
    wr(A_HTOTAL,   40 - 1);
    wr(A_VTOTAL,   20 - 1);
    wr(A_HSSTRT,   10);
    wr(A_HSSTOP,   14);
    wr(A_VSSTRT,    2);
    wr(A_VSSTOP,    4);
    wr(A_HCENTER,  25);                  // not half of 40: a position
    wr(A_BEAMCON0, VARBEAMEN | VARHSYEN | VARVSYEN);
    // Two frames, recording each field's vsync rise.
    int h_short = -1, h_long = -1;
    for (int f = 0; f < 6 && (h_short < 0 || h_long < 0); f++) {
        vs_rises = 0; vs_rise_h = -1; vs_rise_lof = -1; prev_vsync = 0;
        for (int i = 0; i < 40 * 20 + 8; i++) colour();
        if (vs_rises > 0) {
            if (vs_rise_lof == 0 && h_short < 0) h_short = vs_rise_h;
            if (vs_rise_lof == 1 && h_long  < 0) h_long  = vs_rise_h;
        }
    }
    printf("       vsync rose at h=%d in the short field, h=%d in the long\n",
           h_short, h_long);
    ckx("the short field's pulse starts at HSSTRT", h_short, 10);
    ckx("and the long field's at HCENTER", h_long, 25);

    // ...and HCENTER is a register, so moving it moves the long field's
    // pulse and leaves the short one alone.
    wr(A_HCENTER, 33);
    h_short = h_long = -1;
    for (int f = 0; f < 6 && (h_short < 0 || h_long < 0); f++) {
        vs_rises = 0; vs_rise_h = -1; vs_rise_lof = -1; prev_vsync = 0;
        for (int i = 0; i < 40 * 20 + 8; i++) colour();
        if (vs_rises > 0) {
            if (vs_rise_lof == 0 && h_short < 0) h_short = vs_rise_h;
            if (vs_rise_lof == 1 && h_long  < 0) h_long  = vs_rise_h;
        }
    }
    ckx("moving HCENTER moves the long field's pulse", h_long, 33);
    ckx("and not the short field's", h_short, 10);

    // ...AND THE TWO PULSES ARE THE SAME LENGTH, which is why the long
    // field's ends on the line AFTER VSSTOP. It starts half a line late
    // and so must end half a line late; a core that cleared at VSSTOP
    // would make the long field's pulse a whole line short, and a
    // receiver would see two fields with different vertical timing.
    //
    // "Half a line" means HCENTER at HSSTRT plus half the line, which
    // is what software sets it to -- here a 40-clock line, HSSTRT 10,
    // so HCENTER 30.
    wr(A_HCENTER, 30);
    vs_len_short = vs_len_long = -1;
    for (int f = 0; f < 8 && (vs_len_short < 0 || vs_len_long < 0); f++)
        for (int i = 0; i < 40 * 20 + 8; i++) colour();
    printf("       the pulse is %d clocks in the short field and %d in"
           " the long\n", vs_len_short, vs_len_long);
    ckx("the short field's pulse is two and a half lines", vs_len_short, 100);
    ckx("and the long field's is the same length", vs_len_long, 100);

    // A DEGENERATE PROGRAMMABLE MODE must not hang the sync on. With
    // VSSTRT equal to VSSTOP and HCENTER equal to HSSTRT the set and
    // clear conditions land on the same colour clock, and a core that
    // let the SET win would latch vertical sync high for ever -- a
    // monitor shown a permanently asserted vertical sync displays
    // nothing at all. The clear wins, so the answer is no pulse.
    reset_chip();
    top->lace = 0; top->eval();
    wr(A_HTOTAL,   40 - 1);
    wr(A_VTOTAL,   20 - 1);
    wr(A_HSSTRT,   10);
    wr(A_HSSTOP,   14);
    wr(A_VSSTRT,    2);
    wr(A_VSSTOP,    2);                  // the same line
    wr(A_HCENTER,  10);                  // and the same position
    wr(A_BEAMCON0, VARBEAMEN | VARHSYEN | VARVSYEN);
    int vs_clocks = 0;
    for (int i = 0; i < 40 * 20 * 3; i++) {
        colour();
        if (top->vsync) vs_clocks++;
    }
    ckx("VSSTRT equal to VSSTOP gives no vertical sync at all",
        vs_clocks, 0);

    // EACH ENABLE IS ITS OWN. VARBEAMEN is the master switch and
    // VARVSYEN is what makes the VERTICAL sync registers take effect:
    // with the master on and this one off, the vertical pulse stays
    // where a fixed display puts it even though VSSTRT and VSSTOP hold
    // something else. Software sets up eleven registers one at a time
    // and the enables are how it decides which of them are live.
    reset_chip();
    wr(A_HTOTAL,   40 - 1);
    wr(A_VTOTAL,   20 - 1);
    wr(A_HSSTRT,   10);
    wr(A_HSSTOP,   14);
    wr(A_VSSTRT,    7);                  // deliberately not the default
    wr(A_VSSTOP,    9);
    wr(A_HCENTER,  30);
    wr(A_BEAMCON0, VARBEAMEN | VARHSYEN);     // ...and NOT VARVSYEN
    vs_rises = 0; vs_rise_v = -1; prev_vsync = 0;
    for (int i = 0; i < 40 * 20 * 2; i++) colour();
    printf("       without VARVSYEN the pulse rose on line %d\n", vs_rise_v);
    ck("without VARVSYEN the vertical registers are not used",
       vs_rise_v != 7);
    ckx("and the pulse is where a fixed display puts it", vs_rise_v, 2);
    // Turn it on and the registers take effect.
    wr(A_BEAMCON0, VARBEAMEN | VARHSYEN | VARVSYEN);
    vs_rises = 0; vs_rise_v = -1; prev_vsync = 0;
    for (int i = 0; i < 40 * 20 * 2; i++) colour();
    ckx("VARVSYEN makes VSSTRT live", vs_rise_v, 7);
    top->lace = 0; top->eval();

    // ---- composite sync, on the /CSY pin -------------------------------------
    //
    // The two syncs on one wire, which is what a composite or S-video
    // encoder is given. Two things have to be true and each is its own
    // check: it carries BOTH pulses, and it is SERRATED -- broken just
    // before each horizontal sync position -- so that a receiver has
    // something to lock its line oscillator to through a vertical sync
    // pulse that would otherwise swallow three lines of them.
    printf("\ncomposite sync carries both pulses, and is serrated\n");
    reset_chip();
    wr(A_HTOTAL,   40 - 1);
    wr(A_VTOTAL,   20 - 1);
    wr(A_HSSTRT,   10);
    wr(A_HSSTOP,   14);
    wr(A_VSSTRT,    2);
    wr(A_VSSTOP,    4);
    wr(A_HCENTER,  25);
    wr(A_BEAMCON0, VARBEAMEN | VARHSYEN | VARVSYEN);
    hsync_cycles = csync_cycles = csync_alone = vsync_serrations = 0;
    for (int i = 0; i < 40 * 20 * 3; i++) colour();
    printf("       %d hsync clocks, %d csync clocks, %d of them with"
           " neither sync, %d serrations\n",
           hsync_cycles, csync_cycles, csync_alone, vsync_serrations);
    ck("composite sync is asserted for more clocks than hsync alone",
       csync_cycles > hsync_cycles);
    ckx("and never when neither pulse is happening", csync_alone, 0);
    // EVERY horizontal pulse is on it. This is the check that tells a
    // composite sync from a vertical sync with extra: without it a core
    // could put only the vertical pulse on the pin, or serrate DURING
    // the horizontal pulse instead of before it, and the counts above
    // would still come out right.
    ckx("every horizontal pulse is on the composite sync",
        hsync_missing_from_csync, 0);
    ck("and it is broken before each hsync inside a vertical pulse",
       vsync_serrations > 0);

    // ---- BEAMCON0 2..0: the sync POLARITIES ----------------------------------
    //
    // Which way round a pulse is ON THE PIN. They come out of the core
    // as a bus for the pad layer to apply, because what they change is
    // the pin and not when the pulse happens -- see
    // rtl/agnus8367/agnus8367_pins.sv, where a set bit makes the pulse
    // active high instead of active low.
    printf("\nthe sync polarities come out for the pads\n");
    reset_chip();
    ckx("all three are zero after reset: every pin active low",
        top->sync_true, 0);
    wr(A_BEAMCON0, 0x0001);              // HSYNCTRUE
    ckx("HSYNCTRUE is bit 0", top->sync_true, 1);
    wr(A_BEAMCON0, 0x0002);              // VSYNCTRUE
    ckx("VSYNCTRUE is bit 1", top->sync_true, 2);
    wr(A_BEAMCON0, 0x0004);              // CSYNCTRUE
    ckx("CSYNCTRUE is bit 2", top->sync_true, 4);
    wr(A_BEAMCON0, 0x0007);
    ckx("and all three together", top->sync_true, 7);
    // They must not disturb the pulses themselves: the polarity is the
    // pad's business and the counters do not change.
    wr(A_BEAMCON0, 0x0000);
    hsync_cycles = 0;
    for (int i = 0; i < 227 * 4; i++) colour();
    int hs_low = hsync_cycles;
    wr(A_BEAMCON0, 0x0007);
    hsync_cycles = 0;
    for (int i = 0; i < 227 * 4; i++) colour();
    ckx("the pulse is the same length whichever way round the pin is",
        hsync_cycles, hs_low);

    // ---- LPENDIS: the light pen, and turning it off --------------------------
    //
    // A light pen pulses /LP when the beam passes under it and Agnus
    // latches where that was, reported through VPOSR and VHPOSR -- the
    // 8367 suite tests the latch itself. What ECS adds is BEAMCON0 bit
    // 13, LPENDIS, which turns the whole thing off: the pin is an input
    // with a pull-up on the board, and on a machine with no pen noise
    // on it would otherwise freeze what software reads from VPOSR.
    printf("\nLPENDIS turns the light pen off\n");
    reset_chip();
    // A short programmable frame, so that waiting for the next one is
    // cheap: 40 colour clocks by 20 lines.
    wr(A_HTOTAL, 40 - 1);
    wr(A_VTOTAL, 20 - 1);
    wr(A_BEAMCON0, VARBEAMEN);
    top->lpen = 1; top->eval();

    auto pulse_at = [&](int v, int h) {
        for (int i = 0; i < 4000 && !((int)top->vpos == v
                                      && (int)top->hpos == h); i++)
            colour();
        int got_v = top->vpos, got_h = top->hpos;
        top->lp_n = 0; top->eval();
        clk1(false); clk1(false);
        top->lp_n = 1; top->eval();
        for (int i = 0; i < 7; i++) colour();   // let the beam move on
        return (got_v << 8) | (got_h & 0xFF);
    };
    auto next_frame = [&]() {
        int n0 = vertb_count;
        for (int i = 0; i < 4000 && vertb_count == n0; i++) colour();
        for (int i = 0; i < 5; i++) colour();
    };

    int want = pulse_at(10, 20);
    ckx("with LPENDIS clear the position is latched", rd(A_VHPOSR), want);
    ck("and the beam has moved on since", (int)top->hpos != (want & 0xFF));

    // Now with the bit set. A new frame first, so the latch is re-armed
    // and the test is about the bit and not about what was there.
    wr(A_BEAMCON0, VARBEAMEN | (1 << 13));
    next_frame();
    (void)pulse_at(10, 20);
    ckx("with LPENDIS set a pulse latches nothing: the beam is live",
        rd(A_VHPOSR),
        (int)((top->vpos << 8) | (top->hpos & 0xFF)));

    // ...and clearing it again brings the pen back.
    wr(A_BEAMCON0, VARBEAMEN);
    next_frame();
    int want2 = pulse_at(12, 24);
    ckx("and clearing it brings the pen back", rd(A_VHPOSR), want2);
    top->lpen = 0; top->eval();
    wr(A_BEAMCON0, 0x0000);

    // ---- HARDDIS: the hardware limits of the fetch window --------------------
    //
    // $18 to $D8 in colour clocks, whatever DDFSTRT and DDFSTOP say --
    // and BEAMCON0 bit 14 removes them. So does either programmable
    // enable, because software that has taken the beam over has already
    // said what its display window is and the limits exist to protect a
    // FIXED one. (From minimig: `harddis_out = harddis || varbeamen ||
    // varvben`.) Measured in BPLxDAT writes, which is the amount
    // actually fetched.
    printf("\nHARDDIS removes the hardware limits of the fetch\n");
    auto fetch_with = [&](uint16_t beamcon0) {
        reset_chip();
        wr(A_BEAMCON0, beamcon0);
        wr(A_DIWSTRT, 0x2C81); wr(A_DIWSTOP, 0xF4C1);
        wr(A_DDFSTRT, 0x0000);           // ask for the whole line
        wr(A_DDFSTOP, 0x00FF);
        wr(A_BPLCON0, 0x1000);           // one plane
        wr(A_BPL1PTH, 0x0000); wr(A_BPL1PTH + 1, 0x0000);
        wr(A_DMACON, SET | DMAEN | BPLEN);
        bpl_writes = 0;
        for (int i = 0; i < 227 * 80; i++) colour();
        return bpl_writes;
    };
    int limited = fetch_with(0x0000);
    int freed   = fetch_with(HARDDIS);   // HARDDIS alone
    printf("       %d words fetched with the limits, %d with HARDDIS\n",
           limited, freed);
    ck("something was fetched either way", limited > 100);
    ck("HARDDIS fetches more of the line", freed > limited);
    // The hard window is $18..$D8, 192 colour clocks of the 256 asked
    // for, so the ratio is bounded on both sides: this is a measurement
    // and not a guess.
    ck("and not absurdly more -- the window asked for is finite",
       freed < limited * 2);
    int by_varbeamen = fetch_with(VARBEAMEN);
    ck("VARBEAMEN removes them too", by_varbeamen > limited);
    int by_varvben = fetch_with(VARVBEN);
    ck("and so does VARVBEN", by_varvben > limited);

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
