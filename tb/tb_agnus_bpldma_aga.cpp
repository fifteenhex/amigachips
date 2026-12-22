// tb_agnus_bpldma_aga.cpp - the bitplane engine as Alice builds it:
// the hardware limits of the fetch window, as a real A4000 measured them.
//
//     make check-agnus_bpldma_aga
//
// WHY THIS EXISTS
//
// The fetch window has a hard stop at $D8 (agnus_bpldma.sv, "THE
// HARDWARE LIMITS"). On 22 Dec 2026 a real A4000 (Alice $33 NTSC, Lisa,
// BEAMCON0 0, DDFSTRT $38) was asked what it does with a DDFSTOP past it
// (acct readings/a4000-ntsc-lisa-tf4060-linux-ddfprobe-20261222.log),
// in words a plane a line:
//
//     lores  $D8 21  $E0 21  $E8 25
//     hires  $D8 42  $E0 42  $E8 50
//     shres  $D8 84 (FMODE 0, 1, 3); $DA..$E0 not the $D8 picture
//
// Two things follow, and this testbench pins both at the window itself:
//
//  * SUPER-HIRES IS NOT CLAMPED AT $D8. Lores and hires are. The fetch
//    window stays open past the $D8 unit in super-hires, in every FMODE.
//
//  * A DDFSTOP NO LINE REACHES ($E8; a line ends at $E2 or $E3) leaves
//    the DDF flip-flop set across the line end, so the next line's
//    fetch starts at the HARD START $18 rather than at DDFSTRT, and the
//    hard stop still ends it: $18..$D8 is 25 lores units.
//
// tb_agnus_alice counts the words through the whole chip; this one looks
// at `display_window` colour clock by colour clock, which is where the
// two rules live and where a mutation of either shows.
#include "Vagnus_bpldma.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>

static Vagnus_bpldma *top;
static int fails;

enum { A_DIWSTRT = 0x08E >> 1, A_DIWSTOP = 0x090 >> 1,
       A_DDFSTRT = 0x092 >> 1, A_DDFSTOP = 0x094 >> 1,
       A_FMODE = 0x1FC >> 1 };

// The last colour clock of a short line ($E3 clocks, 0..$E2).
static const int LINE_LAST = 0xE2;

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}

static void clk1() {
    top->eval();
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
    top->eval();
}

static void wr(int a, uint16_t v) {
    top->addr = a; top->we = 1; top->din = v;
    clk1();
    top->we = 0; top->addr = 0; top->din = 0; top->eval();
}

static void at(int v, int h) {
    top->vpos = v; top->hpos = h; top->eval();
}

// One whole line, clocked colour clock by colour clock, ending with the
// line-end clock: what the flip-flop needs to see.
static void run_line(int v) {
    for (int h = 0; h <= LINE_LAST; h++) { at(v, h); clk1(); }
    top->line_end = 1; clk1(); top->line_end = 0; top->eval();
}

// The first and last colour clock of line v at which the window is open.
static void extent(int v, int *first, int *last) {
    *first = -1; *last = -1;
    for (int h = 0; h <= LINE_LAST; h++) {
        at(v, h);
        if (top->display_window) {
            if (*first < 0) *first = h;
            *last = h;
        }
    }
}

static void reset_chip() {
    top->rst = 1; top->we = 0; top->addr = 0; top->din = 0;
    top->hpos = 0; top->vpos = 0; top->line_end = 0; top->bpu = 0;
    top->hires = 0; top->shres = 0;
    top->dma_ack = 0; top->dma_grant = 0; top->slot_plane = 0;
    top->hard_disable = 0;              // BEAMCON0 0: the limits apply
    clk1(); clk1();
    top->rst = 0; clk1();
    wr(A_DIWSTRT, 0x2C81);
    wr(A_DIWSTOP, 0xF4C1);
    top->bpu = 1; top->eval();
}

// A screen: mode, FMODE, DDFSTRT $38 and the DDFSTOP given, then two
// whole lines so that the flop has settled into whatever it does.
static void screen(bool hires, bool shres, uint16_t fmode, uint16_t stop) {
    reset_chip();
    top->hires = hires; top->shres = shres; top->eval();
    wr(A_FMODE, fmode);
    wr(A_DDFSTRT, 0x0038);
    wr(A_DDFSTOP, stop);
    run_line(0x7E);
    run_line(0x7F);
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vagnus_bpldma;
    int f, l;
    char what[120];

    // ---- lores and hires: $E0 is clamped at $D8 --------------------------
    printf("lores and hires: a DDFSTOP past $D8 is clamped there\n");
    screen(false, false, 0, 0x00D8);
    extent(0x80, &f, &l);
    printf("       lores $38..$D8: open $%02x..$%02x\n", f, l);
    ck("lores $D8: open from $38 to the end of the $D8 unit",
       f == 0x38 && l == 0xDF);
    screen(false, false, 0, 0x00E0);
    extent(0x80, &f, &l);
    printf("       lores $38..$E0: open $%02x..$%02x\n", f, l);
    ck("lores $E0: the same window as $D8", f == 0x38 && l == 0xDF);
    screen(true, false, 0, 0x00E0);
    extent(0x80, &f, &l);
    printf("       hires $38..$E0: open $%02x..$%02x\n", f, l);
    ck("hires $E0: the same window as $D8", f == 0x38 && l == 0xDF);

    // ---- super-hires: not clamped ------------------------------------------
    printf("\nsuper-hires: the hard stop does not apply\n");
    const uint16_t fm[3] = { 0, 1, 3 };
    for (int k = 0; k < 3; k++) {
        screen(false, true, fm[k], 0x00D8);
        extent(0x80, &f, &l);
        printf("       shres FMODE %d $38..$D8: open $%02x..$%02x\n",
               fm[k], f, l);
        snprintf(what, sizeof what,
                 "shres FMODE %d $D8: the window ends with the $D8 unit", fm[k]);
        ck(what, f == 0x38 && l == 0xDF);
        screen(false, true, fm[k], 0x00E0);
        extent(0x80, &f, &l);
        printf("       shres FMODE %d $38..$E0: open $%02x..$%02x\n",
               fm[k], f, l);
        snprintf(what, sizeof what,
                 "shres FMODE %d $E0: open past $D8's unit, to the line's end",
                 fm[k]);
        ck(what, f == 0x38 && l == LINE_LAST);
    }
    // DDFSTOP's own rule still ends it: $DA is in the $D8 unit (8 colour
    // clocks from $38), so the last unit is the next one, $E0.
    screen(false, true, 0, 0x00DA);
    extent(0x80, &f, &l);
    printf("       shres $38..$DA: open $%02x..$%02x\n", f, l);
    ck("shres $DA: open into the unit after $D8's", l == LINE_LAST);
    // ...and a DDFSTOP before $D8 is DDFSTOP's business, as ever.
    screen(false, true, 0, 0x00D0);
    extent(0x80, &f, &l);
    printf("       shres $38..$D0: open $%02x..$%02x\n", f, l);
    ck("shres $D0: the window ends with the $D0 unit", l == 0xD7);
    // The hard START is not opened by SHRES: unmeasured, kept as it was.
    reset_chip();
    top->shres = 1; top->eval();
    wr(A_DDFSTRT, 0x0000); wr(A_DDFSTOP, 0x00E0);
    at(0x80, 0x10);
    ck("shres: still nothing before the hard start $18 (unmeasured; as before)",
       !top->display_window);
    at(0x80, 0x18);
    ck("...and open at $18", top->display_window);

    // ---- a DDFSTOP no line reaches ------------------------------------------
    printf("\na DDFSTOP the line never reaches: the flop carries\n");
    screen(false, false, 0, 0x00E8);
    extent(0x80, &f, &l);
    printf("       lores $38..$E8: open $%02x..$%02x\n", f, l);
    ck("lores $E8: the next line opens at the hard start $18", f == 0x18);
    ck("...and closes with the $D8 unit: 25 units", l == 0xDF);
    ck("...which is 25 lores words", (l + 1 - f) / 8 == 25);
    screen(true, false, 0, 0x00E8);
    extent(0x80, &f, &l);
    printf("       hires $38..$E8: open $%02x..$%02x\n", f, l);
    ck("hires $E8: $18 to the $D8 unit as well", f == 0x18 && l == 0xDF);
    // The flop runs on lines outside the vertical window too, so the FIRST
    // displayed line opens at $18 (the probe's line 0 was four lores
    // words early).
    screen(false, false, 0, 0x00E8);
    extent(0x2C, &f, &l);
    ck("the first window line opens at $18 too", f == 0x18);
    // Clocked through a line that does reach DDFSTOP, the flop clears
    // and the next line opens at DDFSTRT again.
    wr(A_DDFSTOP, 0x00E0);
    extent(0x80, &f, &l);
    ck("DDFSTOP moved to $E0: this line still carries in", f == 0x18);
    run_line(0x80);
    extent(0x81, &f, &l);
    printf("       after a line reaching $E0: open $%02x..$%02x\n", f, l);
    ck("...and the line after a line that reached it opens at $38",
       f == 0x38 && l == 0xDF);
    // The flop holds through lines on which neither register matches: it
    // is a flip-flop, not a per-line state. (Not measured; what the flop
    // the measurement implies does with DDFSTRT moved past the line.)
    screen(false, false, 0, 0x00E8);
    wr(A_DDFSTRT, 0x00E4);               // neither $E4 nor $F0 is reached
    wr(A_DDFSTOP, 0x00F0);
    run_line(0x80);
    run_line(0x81);
    extent(0x82, &f, &l);
    printf("       DDF $E4..$F0 after a carried line: open $%02x..$%02x\n", f, l);
    ck("a flop set before is still set two lines later", f == 0x18 && l == 0xDF);
    // A reset clears the flop.
    screen(false, false, 0, 0x00E8);
    reset_chip();
    wr(A_DDFSTRT, 0x0038); wr(A_DDFSTOP, 0x00E8);
    extent(0x80, &f, &l);
    ck("after a reset nothing carries until a line has set the flop",
       f == 0x38);
    // A stop BEFORE the start also leaves the flop set at the line end;
    // what that does was not measured, and it is kept as it was: nothing.
    screen(false, false, 0, 0x0030);
    extent(0x80, &f, &l);
    ck("DDFSTOP before DDFSTRT: nothing fetched (unmeasured; as before)",
       f < 0);
    // With HARDDIS the limits are off; a carried flop opens the window at
    // the line's start (unmeasured; what the flop implies with no limit).
    screen(false, false, 0, 0x00E8);
    top->hard_disable = 1; top->eval();
    extent(0x80, &f, &l);
    printf("       HARDDIS, $38..$E8 carried: open $%02x..$%02x\n", f, l);
    ck("HARDDIS and a carried flop: open from the line's start", f == 0);
    ck("...to the end of the line", l == LINE_LAST);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
