// tb_agnus_beam.cpp - Agnus's beam counters.
//
//     make check-agnus_beam
//
// WHY THIS EXISTS
//
// These two counters are the clock the whole display runs on, and the
// numbers are not arbitrary: a PAL frame is 227 colour clocks by 312
// lines, which at 3.546895 MHz is 50.08 Hz, and an NTSC frame is 227.5
// by 262, which at 3.579545 MHz is 60.06 Hz. So the test counts colour
// clocks per frame and checks the total, which pins both dimensions at
// once and is derived from the frame rate rather than from the
// implementation.
//
// Getting a line length wrong by one makes every copper WAIT in the
// machine land in the wrong place, and the picture drifts sideways by a
// pixel per line -- a visible shear that looks like a monitor fault.
#include "Vagnus_beam.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>

static Vagnus_beam *top;
static int fails;

enum { A_VPOSR = 0x004 >> 1, A_VHPOSR = 0x006 >> 1,
       A_VPOS = 0x02A >> 1, A_VHPOS = 0x02C >> 1 };

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckint(const char *w, int got, int want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %d want %d\n", w, got, want); fails++; }
}

static int line_starts, frame_starts;

static void clk1(bool cck) {
    top->cck = cck; top->eval();
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
    if (cck && top->line_start) line_starts++;
    if (cck && top->frame_start) frame_starts++;
    top->cck = 0; top->eval();
}
// One colour clock.
static void colour(int n = 1) { for (int i = 0; i < n; i++) clk1(true); }

static void wr(int a, uint16_t v) {
    top->addr = a; top->we = 1; top->din = v;
    clk1(false);
    top->we = 0; top->addr = 0; top->eval();
}
static uint16_t rd(int a) {
    top->addr = a; top->we = 0; top->eval();
    uint16_t v = top->dout;
    top->addr = 0; top->eval();
    return v;
}

static void reset_chip(bool ntsc, bool lace) {
    top->rst = 1; top->we = 0; top->addr = 0; top->din = 0; top->cck = 0;
    top->ntsc = ntsc; top->lace = lace;
    line_starts = frame_starts = 0;
    clk1(false); clk1(false);
    top->rst = 0; clk1(false);
}

// Advance until the counters wrap to 0,0 and count the colour clocks of
// exactly one frame after that.
static int measure_frame() {
    // Get to the start of a frame.
    for (int i = 0; i < 200000; i++) {
        if (top->vpos == 0 && top->hpos == 0) break;
        colour();
    }
    int n = 0;
    do { colour(); n++; } while (!(top->vpos == 0 && top->hpos == 0)
                                 && n < 200000);
    return n;
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vagnus_beam;

    printf("PAL: 227 colour clocks by 312 lines\n");
    reset_chip(false, false);
    // One line.
    int n = 0;
    while (top->hpos != 0) { colour(); n++; }        // get to hpos 0
    n = 0;
    do { colour(); n++; } while (top->hpos != 0);
    ckint("a PAL line is 227 colour clocks", n, 227);

    reset_chip(false, false);
    ckint("a PAL frame is 227 x 312 colour clocks", measure_frame(),
          227 * 312);

    // The vertical counter must reach 311 and no further.
    reset_chip(false, false);
    int vmax = 0;
    for (int i = 0; i < 227 * 320; i++) {
        colour();
        if (top->vpos > vmax) vmax = top->vpos;
    }
    ckint("the last PAL line is 311", vmax, 311);

    printf("\nNTSC: 227.5 by 262\n");
    reset_chip(true, false);
    ckint("an NTSC frame is 227.5 x 262 colour clocks", measure_frame(),
          (227 * 262) + 131);        // 262 lines, 131 of them one longer
    reset_chip(true, false);
    // The lines alternate 227 and 228.
    while (top->hpos != 0) colour();
    int l1 = 0; do { colour(); l1++; } while (top->hpos != 0);
    int l2 = 0; do { colour(); l2++; } while (top->hpos != 0);
    ck("NTSC lines alternate between two lengths", l1 != l2);
    ck("and the two lengths are 227 and 228",
       (l1 == 227 && l2 == 228) || (l1 == 228 && l2 == 227));

    reset_chip(true, false);
    vmax = 0;
    for (int i = 0; i < 228 * 270; i++) {
        colour();
        if (top->vpos > vmax) vmax = top->vpos;
    }
    ckint("the last NTSC line is 261", vmax, 261);

    printf("\nthe line and frame strobes\n");
    reset_chip(false, false);
    line_starts = frame_starts = 0;
    for (int i = 0; i < 227 * 312; i++) colour();
    ckint("one line strobe per line", line_starts, 312);
    ckint("and one frame strobe per frame", frame_starts, 1);

    printf("\ninterlace and the long frame bit\n");
    reset_chip(false, false);
    ck("LOF is clear and stays clear when not interlaced", !top->lof);
    for (int i = 0; i < 227 * 320; i++) colour();
    ck("still clear after a frame", !top->lof);
    // Non-interlaced frames are all the same length.
    reset_chip(false, false);
    int f1 = measure_frame(), f2 = measure_frame();
    ckint("non-interlaced frames are all the same length", f1, f2);

    // LOF can be SET BY SOFTWARE through VPOS. When not interlaced it
    // must still make no difference to the frame length -- otherwise a
    // program that forces a field changes the frame rate.
    reset_chip(false, false);
    wr(A_VPOS, 0x8000);                // LOF set, not interlaced
    ck("software can set LOF", (rd(A_VPOSR) >> 15) & 1);
    int fl = measure_frame();
    ckint("but a non-interlaced frame is still the short one", fl,
          227 * 312);

    reset_chip(false, true);           // interlaced
    f1 = measure_frame();
    f2 = measure_frame();
    ck("interlaced frames alternate in length", f1 != f2);
    ck("and differ by exactly one line",
       (f1 - f2 == 227) || (f2 - f1 == 227));

    printf("\nVPOSR and VHPOSR\n");
    reset_chip(false, false);
    // Place the beam somewhere known.
    wr(A_VPOS, 0x0001);                // V8 set, LOF clear
    wr(A_VHPOS, 0x5A3C);               // V7..V0 = $5A, H8..H1 = $3C
    ckint("the vertical counter took the written value",
          top->vpos, 0x15A);
    ckint("and the horizontal counter too", top->hpos, 0x3C);

    {
        uint16_t vh = rd(A_VHPOSR);
        if (vh != 0x5A3C) {
            printf("  FAIL VHPOSR read %04x, want 5a3c\n", vh);
            fails++;
        } else printf("  ok   VHPOSR reads back V7..V0 and H8..H1\n");
    }
    ckint("VPOSR reports V8", rd(A_VPOSR) & 1, 1);
    ckint("and LOF in bit 15", (rd(A_VPOSR) >> 15) & 1, 0);
    wr(A_VPOS, 0x8000);
    ckint("which follows what was written", (rd(A_VPOSR) >> 15) & 1, 1);
    // OCS Agnus has no chip ID: bits 14..8 read zero.
    ckint("VPOSR bits 14..8 read zero on OCS", (rd(A_VPOSR) >> 8) & 0x7F, 0);

    printf("\nsync and blanking are windows, not edges\n");
    reset_chip(false, false);
    int hsync_len = 0, vsync_lines = 0;
    while (top->hpos != 0) colour();
    for (int i = 0; i < 227; i++) { if (top->hsync) hsync_len++; colour(); }
    ck("HSYNC is asserted for part of each line",
       hsync_len > 0 && hsync_len < 227);
    reset_chip(false, false);
    for (int i = 0; i < 227 * 312; i++) {
        if (top->hpos == 0 && top->vsync) vsync_lines++;
        colour();
    }
    ck("VSYNC covers some lines of each frame",
       vsync_lines > 0 && vsync_lines < 312);

    printf("\nreset\n");
    reset_chip(false, false);
    for (int i = 0; i < 1000; i++) colour();
    ck("the beam has moved before reset", top->hpos != 0 || top->vpos != 0);
    top->rst = 1; clk1(false); clk1(false); top->rst = 0; clk1(false);
    ckint("reset puts the beam at the top left (h)", top->hpos, 0);
    ckint("and (v)", top->vpos, 0);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
