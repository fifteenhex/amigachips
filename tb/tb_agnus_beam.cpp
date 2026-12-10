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
    top->ersy = 0; top->hsy_n = 1; top->vsy_n = 1;
    // The light pen: no pen (the pin has a pull-up on the board) and
    // software not asking for it.
    top->lp_n = 1; top->lpen = 0;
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

    // VERTICAL BLANK ENDS AT LINE 26 ON PAL AND 21 ON NTSC (WinUAE
    // include/custom.h, minimig agnus_beamcounter.v). One value for both
    // kept NTSC's lines 21..25 blank, sprites included.
    printf("vertical blank: 26 lines on PAL, 21 on NTSC\n");
    for (int ntsc = 0; ntsc <= 1; ntsc++) {
        reset_chip(ntsc, false);
        int first_open = -1, vblend_line = -1;
        for (int i = 0; i < 227 * 40 && first_open < 0; i++) {
            colour();
            if (top->vblend && vblend_line < 0) vblend_line = top->vpos;
            if (top->vpos < 40 && !top->vblank) first_open = top->vpos;
        }
        ckint(ntsc ? "NTSC: the first line out of vertical blank is 21"
                   : "PAL: the first line out of vertical blank is 26",
              first_open, ntsc ? 21 : 26);
        ckint(ntsc ? "and vblend marks line 20" : "and vblend marks line 25",
              vblend_line, ntsc ? 20 : 25);
    }

    printf("\nPAL: 227 colour clocks by 312 lines\n");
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

    // LOF can be SET BY SOFTWARE through VPOS, and Kickstart does: a
    // non-interlaced frame with LOF set is the LONG one. A real A4000
    // counts 263 lines NTSC (acct beam.lines), a PAL Amiga's 49.92 Hz is
    // 313 lines, and WinUAE ends the frame at maxvpos + lof_store
    // whatever LACE says. Only the alternation needs LACE.
    reset_chip(false, false);
    wr(A_VPOS, 0x8000);                // LOF set, not interlaced
    ck("software can set LOF", (rd(A_VPOSR) >> 15) & 1);
    int fl = measure_frame();
    ckint("and a non-interlaced frame with LOF set is the long one", fl, 227 * 313);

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

    // ---- ERSY: the external sync a genlock drives --------------------------
    //
    // Every expectation here is a sentence of the A4000/A3000 Hardware
    // Developer Notes chapter 15, "Genlock Interface Guidelines", which
    // is the one document found that says what Agnus's counters do when
    // an external source drives them. Quoted in doc/agnus8367.md.
    //
    // Note what the counters do with ERSY set and NO pulses arriving:
    // they stop. That is the documented behaviour -- "the horizontal
    // counter will roll-over and is held reset at count 00" -- and it
    // is why these checks run with a model genlock attached rather than
    // with the pins idle. §15.3 says what that genlock must send: a
    // pulse every line for PAL, every TWO lines for NTSC, which is
    // exactly one per long line.
    printf("\nERSY: an external source drives the counters\n");

    // The model genlock. §15.2 wants the horizontal pulse "greater than
    // or equal to eight hi-res pixels" -- four colour clocks -- so that
    // is what this sends, ending at the line boundary. A one-clock
    // pulse would be a convenience for the testbench and would let an
    // edge-triggered implementation pass.
    bool pal_tb = true;
    auto glk = [&](int n) {
        for (int i = 0; i < n; i++) {
            int last  = pal_tb ? 226 : (top->lol ? 227 : 226);
            bool in_pulse = pal_tb ? (top->hpos >= last - 3)
                                   : (top->lol && top->hpos >= last - 3);
            top->hsy_n = in_pulse ? 0 : 1; top->eval();
            colour();
        }
        top->hsy_n = 1; top->eval();
    };

    // PAL, where "the counter will operate with short lines at all
    // times" and the rules are simplest.
    reset_chip(false, false);
    pal_tb = true;
    top->ersy = 1; top->eval();
    glk(500);
    ck("a genlocked counter keeps running", top->vpos > 0);
    int lol_seen = 0;
    for (int i = 0; i < 500; i++) { glk(1); if (top->lol) lol_seen++; }
    ckint("and PAL has no long lines at all", lol_seen, 0);

    // THE SKIPPED COUNT 00 IS THE LOCKING MECHANISM, and measuring the
    // line is what shows it: a reset line is 226 colour clocks where a
    // free-running PAL line is 227. The counter loses a clock per line
    // when the external source's line is shorter than its own, and the
    // hold at 00 covers the other direction -- a source whose line is
    // longer parks the counter until the pulse arrives. Between them
    // the two rules track any source within a clock of the Amiga's own
    // rate, which is what "genlock" means here.
    int line_len = 0;
    for (int i = 0; i < 400; i++) { glk(1); if (top->hpos == 1) break; }
    for (int i = 0; i < 400; i++) { glk(1); line_len++; if (top->hpos == 1) break; }
    printf("       a genlocked PAL line is %d colour clocks\n", line_len);
    ckint("a reset line is one colour clock shorter than a free one",
          line_len, 226);

    // No external reset at the end of a line: "the horizontal counter
    // will roll-over to the beginning of the next line and is held at
    // count 00, until the next HSY* pulse occurs."
    for (int i = 0; i < 400; i++) { colour(); if (top->hpos == 0) break; }
    ckint("without a pulse the counter rolls over to 00", top->hpos, 0);
    colour(20);
    ckint("and is HELD there", top->hpos, 0);
    // ...and says so, because the slot allocator must not keep decoding
    // count 00's slot from a counter that is not moving (agnus_dma.sv).
    ck("the hold is reported", top->held);
    top->hsy_n = 0; top->eval(); colour();
    top->hsy_n = 1; top->eval();
    ckint("the pulse starts it counting again, from 01", top->hpos, 1);
    ck("and the hold is no longer reported", !top->held);
    // And a pulse of the documented width, which is what a real genlock
    // sends: it must act the same way, because the counter samples the
    // LEVEL at the boundary and not an edge. A pulse that began before
    // the line ended has no edge left there.
    for (int i = 0; i < 400; i++) { colour(); if (top->hpos == 223) break; }
    top->hsy_n = 0; top->eval(); colour(4);
    top->hsy_n = 1; top->eval();
    ckint("a four-clock pulse ending at the boundary works the same",
          top->hpos, 1);
    colour(3);
    ck("and it keeps counting", top->hpos > 1);

    // NTSC, where the long-line alternation is in play.
    printf("\nNTSC: the long line, and what a reset does to it\n");
    reset_chip(true, false);
    pal_tb = false;
    top->ersy = 1; top->eval();
    glk(600);
    ck("a genlocked NTSC counter keeps running too", top->vpos > 0);

    // "If the external HSY* reset is not applied at the end of a
    // 'short line', the next line will be a 'long line', as normal."
    for (int i = 0; i < 600; i++) { glk(1); if (!top->lol && top->hpos == 1) break; }
    ck("a short line is running", top->lol == 0);
    for (int i = 0; i < 400; i++) { glk(1); if (top->hpos <= 1) break; }
    ck("and without a reset at its end the next line is long",
       top->lol == 1);

    // "If the external HSY* reset is applied at the end of a short
    // line, the following line is forced to be another short line."
    reset_chip(true, false);
    top->ersy = 1; top->eval();
    glk(300);
    for (int i = 0; i < 600; i++) { glk(1); if (!top->lol && top->hpos == 100) break; }
    ck("a short line is running", top->lol == 0);
    for (int i = 0; i < 400; i++) {
        if (top->hpos == 223) break;
        colour();
    }
    top->hsy_n = 0; top->eval(); colour(4);   // the documented width
    top->hsy_n = 1; top->eval();
    ck("a reset at the end of a short line forces another short line",
       top->lol == 0);
    ckint("which starts at count 01", top->hpos, 1);

    // "If the counter reaches the end of a 'long line' when the
    // external HSY* is asserted, the next line is a 'short line' and
    // will start at count 01."
    reset_chip(true, false);
    top->ersy = 1; top->eval();
    glk(300);
    for (int i = 0; i < 600; i++) { glk(1); if (top->lol && top->hpos == 100) break; }
    ck("a long line is running", top->lol == 1);
    for (int i = 0; i < 400; i++) {
        if (top->hpos == 224) break;
        colour();
    }
    top->hsy_n = 0; top->eval(); colour(4);   // the documented width
    top->hsy_n = 1; top->eval();
    ck("a reset at the end of a long line gives a short one",
       top->lol == 0);
    ckint("starting at count 01, not 00", top->hpos, 1);

    // The vertical reset. "if an external VSY* pulse is applied, the
    // vertical counter will be reset to count 000 (first line) and the
    // long-field condition is set at the beginning of the next
    // horizontal line".
    printf("\nand the vertical reset lands on a line boundary\n");
    // The pulse is "less than or equal to one line duration... but
    // greater than one-half line duration" and is asserted around the
    // beginning of a line, so it covers exactly one line boundary --
    // which is where the counter acts on it.
    auto vsy_across_boundary = [&]() {
        for (int i = 0; i < 400; i++) { glk(1); if (top->hpos == 180) break; }
        top->vsy_n = 0; top->eval();
        int v_mid = top->vpos;
        glk(20);
        ckint("the counter keeps counting while the pulse is asserted",
              top->vpos, v_mid);
        glk(60);                            // across the boundary
        top->vsy_n = 1; top->eval();
    };

    reset_chip(false, true);
    pal_tb = true;
    top->ersy = 1; top->eval();
    glk(2000);
    ck("the beam is somewhere down the frame", top->vpos > 2);
    vsy_across_boundary();
    ckint("the boundary inside the pulse starts the frame again",
          top->vpos, 0);
    ck("and interlaced, the long-field condition is set", top->lof == 1);

    // In non-interlaced mode the counter is reset the same way and the
    // field length follows the FRAME bit software wrote -- so LOF must
    // NOT be forced.
    reset_chip(false, false);
    top->ersy = 1; top->eval();
    wr(A_VPOS, 0x0000);                     // FRAME (LOF) clear
    glk(2000);
    vsy_across_boundary();
    ckint("non-interlaced, the counter is still reset", top->vpos, 0);
    ck("but the field length is left to software's FRAME bit",
       top->lof == 0);

    // A VSY PULSE IS A LINE WIDE. §15.2: "The width of the active-low
    // vertical (VSY*) pulse should be less than or equal to one line
    // duration... but greater than one-half line duration". So the
    // pulse spans a line boundary by design, and the counter must act
    // on it ONCE: a core that treated the pin as a level rather than an
    // edge would set the reset pending again behind the first
    // application and hold the display on line 0 for as long as the
    // pulse lasted -- a frame that starts twice.
    printf("\nand a line-wide pulse resets the frame once\n");
    reset_chip(false, false);
    pal_tb = true;
    top->ersy = 1; top->eval();
    glk(2000);
    for (int i = 0; i < 400; i++) { glk(1); if (top->hpos == 10) break; }
    top->vsy_n = 0; top->eval();
    glk(220);                               // just under a line, as specified
    top->vsy_n = 1; top->eval();
    ckint("the frame restarts", top->vpos, 0);
    int zero_lines = 0;
    for (int i = 0; i < 800; i++) {
        glk(1);
        if (top->hpos == 1 && top->vpos == 0) zero_lines++;
        if (top->vpos > 0) break;
    }
    printf("       line 0 was started %d time(s) after the pulse\n",
           zero_lines);
    ck("and line 0 is not started twice", zero_lines <= 1);
    ck("the counter moves on to line 1", top->vpos == 1);

    // And with ERSY clear, the pins do nothing at all: an Amiga with a
    // genlock card fitted and the bit unset must run on its own
    // crystal.
    printf("\nwith ERSY clear the pins are ignored\n");
    reset_chip(false, false);
    colour(300);
    int h_free = top->hpos;
    top->hsy_n = 0; top->vsy_n = 0; top->eval();
    colour(1);
    ckint("a reset pulse does not move the counter",
          top->hpos, (h_free + 1) % 227);

    // The horizontal reset at the end of a line, which is where it
    // would act if ERSY were set: the next line must start at 00.
    top->hsy_n = 1; top->vsy_n = 1; top->eval();
    for (int i = 0; i < 400; i++) { if (top->hpos == 223) break; colour(); }
    top->hsy_n = 0; top->eval(); colour(4);
    top->hsy_n = 1; top->eval();
    ckint("a line still starts at 00 without ERSY", top->hpos, 0);

    // ...and the vertical one must not restart the frame. Checked by
    // watching the counter climb past where it was: a frame that
    // restarted would go back to 0.
    int v_mark = top->vpos;
    top->vsy_n = 0; top->eval(); colour(220);
    top->vsy_n = 1; top->eval();
    bool went_back = false;
    for (int i = 0; i < 2000; i++) {
        colour();
        if (top->vpos < v_mark) went_back = true;
    }
    ck("and the frame is not restarted either", !went_back);
    ck("the counters keep their own time", top->vpos > v_mark);

    // ---- THE LIGHT PEN -------------------------------------------------------
    //
    // A photodiode in a stick, held against the screen: it sees the
    // beam go past and pulses /LP, and Agnus latches WHERE THE BEAM WAS
    // at that moment. Software reads the latch through VPOSR and
    // VHPOSR, which are the same two registers as the live beam -- and
    // that is the whole point: by the time an interrupt handler reads
    // the live position the beam has moved on by hundreds of pixels, so
    // only a latch can say where the pen is.
    printf("\nthe light pen latches where the beam was\n");
    reset_chip(false, false);

    // Run to a known position and pulse the pin there.
    while (!(top->vpos == 100 && top->hpos == 50)) colour();
    int pen_v = top->vpos, pen_h = top->hpos;
    top->lp_n = 0; top->eval(); clk1(false); clk1(false);
    top->lp_n = 1; top->eval();

    // ...and let the beam move well away.
    for (int i = 0; i < 40; i++) colour();
    ck("the beam has moved on", top->hpos != pen_h);

    // WITH LPEN CLEAR the registers are the live beam: every other
    // program in the machine reads them for that.
    ckint("with LPEN clear, VHPOSR is the live beam",
        rd(A_VHPOSR), (uint16_t)((top->vpos << 8) | (top->hpos & 0xFF)));

    // WITH LPEN SET they are the latch.
    top->lpen = 1; top->eval();
    ckint("with LPEN set, VHPOSR is where the pen fired",
        rd(A_VHPOSR), (uint16_t)((pen_v << 8) | (pen_h & 0xFF)));
    ckint("and it does not follow the beam", rd(A_VHPOSR),
        (uint16_t)((pen_v << 8) | (pen_h & 0xFF)));
    for (int i = 0; i < 17; i++) colour();
    ckint("...however far the beam gets",
        rd(A_VHPOSR), (uint16_t)((pen_v << 8) | (pen_h & 0xFF)));

    // IT IS THE FALLING EDGE that latches, and the pulse is as long as
    // the pen's photodiode makes it -- which can be several colour
    // clocks. A core that latched on the RISING edge, or on the level,
    // would report where the beam was when the pulse ENDED, which is
    // the wrong end of it; and the difference only shows with a pulse
    // long enough to cross a colour clock, which is why this is tested
    // with a long one.
    {
        int n0 = frame_starts;
        for (int i = 0; i < 200000 && frame_starts == n0; i++) colour();
    }
    while (!(top->vpos == 150 && top->hpos == 60)) colour();
    int long_v = top->vpos, long_h = top->hpos;
    top->lp_n = 0; top->eval();
    for (int i = 0; i < 6; i++) colour();     // held low, beam moving
    ck("the beam moved while the pin was low", top->hpos != long_h);
    top->lp_n = 1; top->eval();
    for (int i = 0; i < 10; i++) colour();
    ckint("a long pulse latches where it STARTED",
          rd(A_VHPOSR), (uint16_t)((long_v << 8) | (long_h & 0xFF)));

    // ...AND THE LATCH SURVIVES A LINE. It is re-armed once a frame,
    // not once a line: a pen fires on one line of the frame and the
    // interrupt that reads it comes at the end of the frame, so a latch
    // cleared every line would be empty by the time anything looked.
    {
        int n0 = line_starts;
        for (int i = 0; i < 2000 && line_starts == n0; i++) colour();
        for (int i = 0; i < 5; i++) colour();
    }
    ck("a line has passed", line_starts > 0);
    ckint("and the latch is still the position from the line before",
          rd(A_VHPOSR), (uint16_t)((long_v << 8) | (long_h & 0xFF)));

    // Back to the first position for the checks that follow.
    pen_v = long_v; pen_h = long_h;

    // A SECOND PULSE IN THE SAME FRAME IS NOISE. A pen sees the beam
    // once per scan, so the first pulse of a frame is the one that
    // means something and a later one is a reflection or a glitch.
    top->lp_n = 0; top->eval(); clk1(false); clk1(false);
    top->lp_n = 1; top->eval();
    ckint("a second pulse in the same frame does not move the latch",
        rd(A_VHPOSR), (uint16_t)((pen_v << 8) | (pen_h & 0xFF)));

    // AND IT IS RE-ARMED EACH FRAME, which is what lets software read
    // the position for the frame it has just been interrupted about.
    // With no pulse in the new frame the registers are live again.
    {
        int n0 = frame_starts;
        for (int i = 0; i < 200000 && frame_starts == n0; i++) colour();
    }
    for (int i = 0; i < 30; i++) colour();
    ckint("after a frame with no pulse, the registers are live again",
        rd(A_VHPOSR), (uint16_t)((top->vpos << 8) | (top->hpos & 0xFF)));

    // ...and a pulse in the new frame latches the new position.
    while (!(top->vpos == 200 && top->hpos == 30)) colour();
    int pen2_v = top->vpos, pen2_h = top->hpos;
    top->lp_n = 0; top->eval(); clk1(false); clk1(false);
    top->lp_n = 1; top->eval();
    for (int i = 0; i < 25; i++) colour();
    ckint("a pulse in the next frame latches the new position",
        rd(A_VHPOSR), (uint16_t)((pen2_v << 8) | (pen2_h & 0xFF)));

    // VPOSR carries the latch's high bit too -- a pen can be below line
    // 255 and the ninth bit is the only thing that says so.
    ckint("VPOSR reports the latch's V8", rd(A_VPOSR) & 1,
        (pen2_v >> 8) & 1);
    // ...but NOT LOF: that says what kind of frame the machine is on
    // now, not where the beam was, and software reading it is asking
    // about the present.
    ck("and LOF is still the live one",
       ((rd(A_VPOSR) >> 15) & 1) == (int)top->lof);

    top->lpen = 0; top->eval();

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
