// tb_amber.cpp - the A3000's line doubler.
//
//     make check-amber
//
// A scan doubler is easy to test and easy to get subtly wrong, and the
// two facts are related: everything about it is a question of "did the
// same pixels come out, twice, in the right order and at the right
// rate?" -- which is answerable exactly. So this testbench drives lines
// of KNOWN pixels and collects what comes out, pixel by pixel, between
// generated sync pulses.
//
// The traps it is built around:
//
//   * showing the same line twice is the point, so a doubler that shows
//     each line ONCE at double rate (and fills the other half with
//     anything) looks almost right. The collected lines are compared
//     with each other AND with what went in.
//
//   * the second copy needs a sync pulse of its own, or the monitor
//     sees one very wide line instead of two -- and it has to be where
//     the INPUT's sync was, which is where the blanking is. A pulse
//     dropped in the middle of the picture would cut the line in half.
//
//   * the line length has to be MEASURED. A doubler with 227 colour
//     clocks built in works on a PAL machine and shears the picture on
//     an NTSC one, and says nothing at all about ECS's programmable
//     line length. So the lines here are deliberately of different
//     lengths.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

#include "Vamber.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>
#include <vector>

static Vamber *top;
static int fails;

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckx(const char *w, long got, long want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %ld want %ld\n", w, got, want); fails++; }
}

// Everything that came out, as one stream, plus a note of where the
// generated sync pulses and the copy flag were. Splitting the stream
// into "lines" at the sync pulses would beg the question -- the sync is
// in the middle of the blanking, not between the pictures -- so the
// checks look for the input's pixels IN the stream instead.
static std::vector<int> stream;
static std::vector<int> second_of;      // out_second per streamed pixel
static std::vector<int> sync_at;        // stream index of each sync rise
static int hsync_pulses, hsync_len_first;
static int prev_hsync;

static void collect() {
    if (top->out_pix_en) {
        stream.push_back(top->out_rgb);
        second_of.push_back(top->out_second);
    }
    if (top->out_hsync && !prev_hsync) {
        hsync_pulses++;
        sync_at.push_back((int)stream.size() - 1);
    }
    if (top->out_hsync && hsync_pulses == 1) hsync_len_first++;
    prev_hsync = top->out_hsync;
}

// Where in the stream the sequence base..base+n-1 appears, or -1.
static int find_run(int base, int n, int from = 0) {
    for (int i = from; i + n <= (int)stream.size(); i++) {
        bool ok = true;
        for (int j = 0; j < n && ok; j++) ok = stream[i + j] == base + j;
        if (ok) return i;
    }
    return -1;
}

static void watch_buffers();

static void clk1() {
    // BEFORE the edge, which matters for a combinational output: the
    // write enables depend on registers this edge is about to change,
    // so sampling afterwards reads them against the NEXT cycle's state
    // and reports a write to the wrong store. The registered strobes
    // are visible here too, having been set by the previous edge.
    watch_buffers();
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
    collect();
}

// One input pixel. The input rate is half the clock, so each pixel
// takes two clocks -- which is exactly why the output can show the line
// twice in the time one line arrives.
// The external stores' traffic, watched centrally -- the helpers below
// do their own clocking, so a loop outside them cannot see a strobe.
static int buf_c_writes, buf_d_writes, buf_both, buf_bad_data;
static int rstw_c_seen, rstw_d_seen, rstr_seen;

static int buf_we_no_pix, buf_rstw_both, buf_c_first, buf_d_first;

static void watch_buffers() {
    if (top->buf_c_we && top->buf_d_we) buf_both++;
    // A store written with no pixel on the bus writes whatever the
    // bus last held, at an address the counter has not advanced for.
    if ((top->buf_c_we || top->buf_d_we) && !top->in_pix_en) buf_we_no_pix++;
    // Both write addresses reset at once would restart the store that
    // is holding the line still being read out.
    if (!top->rstw_c_n && !top->rstw_d_n) buf_rstw_both++;
    // WHICH store takes the first line. A choice rather than a fact --
    // nothing says which the real chip calls C -- but a choice worth
    // pinning, because the board's two sets of pins are not
    // interchangeable once it is made.
    if (top->buf_c_we && !buf_d_first && !buf_c_first) buf_c_first = 1;
    if (top->buf_d_we && !buf_c_first && !buf_d_first) buf_d_first = 1;
    if (top->buf_c_we) {
        buf_c_writes++;
        if (top->buf_c_out != top->in_rgb) buf_bad_data++;
    }
    if (top->buf_d_we) {
        buf_d_writes++;
        if (top->buf_d_out != top->in_rgb) buf_bad_data++;
    }
    if (!top->rstw_c_n) rstw_c_seen++;
    if (!top->rstw_d_n) rstw_d_seen++;
    if (!top->rstr_l_n) rstr_seen++;
}

static void in_pixel(int rgb) {
    top->in_rgb = rgb; top->in_pix_en = 1; top->eval();
    clk1();
    top->in_pix_en = 0; top->eval();
    clk1();
}

// A line start, with its first pixel.
static void in_line_start(int rgb) {
    top->in_line = 1; top->in_rgb = rgb; top->in_pix_en = 1; top->eval();
    clk1();
    top->in_line = 0; top->in_pix_en = 0; top->eval();
    clk1();
}

// A line start with NO pixel on it: an empty line.
static void in_line_empty() {
    top->in_line = 1; top->in_pix_en = 0; top->eval();
    clk1();
    top->in_line = 0; top->eval();
    clk1();
}

static void reset_chip() {
    top->rst = 1;
    top->in_pix_en = 0; top->in_rgb = 0; top->in_line = 0;
    top->in_vsync = 0; top->in_hsync = 0; top->bypass = 0;
    stream.clear(); second_of.clear(); sync_at.clear();
    hsync_pulses = 0; hsync_len_first = 0; prev_hsync = 0;
    buf_c_writes = buf_d_writes = buf_both = buf_bad_data = 0;
    buf_we_no_pix = buf_rstw_both = buf_c_first = buf_d_first = 0;
    rstw_c_seen = rstw_d_seen = rstr_seen = 0;
    clk1(); clk1();
    top->rst = 0; clk1();
}

// Send a line of `n` pixels whose values are `base + i`.
//
// The sync is `sync_len` pixels, four pixels before the END of the
// line, so there is a back porch after it -- which is what a real line
// looks like, and is not decoration here: a sync pulse that happens to
// run to the end of the line cannot tell a correctly bounded pulse
// from one that is simply "everything from here on".
static const int PORCH = 4;
static void send_line(int base, int n, int sync_len = 4) {
    in_line_start(base);
    for (int i = 1; i < n; i++) {
        top->in_hsync = sync_len && (i >= n - PORCH - sync_len)
                                 && (i <  n - PORCH);
        top->eval();
        in_pixel(base + i);
    }
    top->in_hsync = 0; top->eval();
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vamber;
    reset_chip();

    // ---- a line comes out twice -----------------------------------------------
    //
    // Successive lines are the same length here, and they have to be:
    // the whole arrangement depends on one input line taking exactly as
    // long as two output lines, so a line that is suddenly longer than
    // the one before it has its second copy cut short by the next line
    // arriving. That is a property of a line doubler and not a defect
    // -- a real display's lines are all the same length -- and the
    // length still has to be MEASURED rather than assumed, which is
    // what the second group below is for.
    printf("every line is shown twice\n");
    send_line(0x100, 40);
    send_line(0x140, 40);
    send_line(0x180, 40);
    in_line_start(0x1C0);                // makes the third one show
    for (int i = 0; i < 200; i++) clk1();

    printf("       %zu pixels came out\n", stream.size());
    // 32 picture pixels of a 40-pixel line: four of sync and four of
    // back porch after them.
    int a1 = find_run(0x100, 32);
    int a2 = a1 >= 0 ? find_run(0x100, 32, a1 + 32) : -1;
    ck("the first line is in the output", a1 >= 0);
    ck("and again, after it", a2 > a1);

    int b1 = find_run(0x140, 32);
    int b2 = b1 >= 0 ? find_run(0x140, 32, b1 + 32) : -1;
    ck("so is the second line", b1 >= 0);
    ck("and its copy", b2 > b1);
    ck("after the first line's copies", b1 > a2);

    int c1 = find_run(0x180, 32);
    int c2 = c1 >= 0 ? find_run(0x180, 32, c1 + 32) : -1;
    ck("and the third", c1 >= 0);
    ck("with its copy", c2 > c1);
    ck("after the second line's", c1 > b2);

    // A doubler stuck on one buffer shows the same line for ever and
    // passes every check that only compares a line with its own copy.
    ck("three different lines came out, so the banks do swap",
       a1 >= 0 && b1 >= 0 && c1 >= 0);

    // The copy flag marks which is which.
    ck("the first copy is shown as the first",
       a1 >= 0 && second_of[a1] == 0);
    ck("and the second as the second", a2 > 0 && second_of[a2] == 1);

    // ---- the line length is measured ------------------------------------------
    //
    // A doubler with 227 colour clocks built in works on a PAL machine
    // and shears the picture on an NTSC one, and says nothing at all
    // about ECS's programmable line length. So: longer lines, and both
    // copies must be the longer length.
    printf("\nthe length is whatever the line was\n");
    reset_chip();
    send_line(0x200, 60);
    send_line(0x240, 60);
    send_line(0x280, 60);
    in_line_start(0x2C0);
    for (int i = 0; i < 300; i++) clk1();
    int d1 = find_run(0x200, 52);
    int d2 = d1 >= 0 ? find_run(0x200, 52, d1 + 52) : -1;
    ck("a 60-pixel line comes out 52 picture pixels long", d1 >= 0);
    ck("and so does its copy -- not 32", d2 > d1);
    int e1 = find_run(0x240, 52);
    ck("and the next line too", e1 > d2);

    // ---- the sync pulse ----------------------------------------------------------
    //
    // One per copy, so two per input line, and each at the place in the
    // line where the input's was -- which is where the blanking is. A
    // pulse anywhere else cuts the picture in half.
    printf("\nthe sync pulse that makes the second copy a second line\n");
    reset_chip();
    send_line(0x500, 40, 4);
    send_line(0x540, 40, 4);
    in_line_start(0x580);
    for (int i = 0; i < 200; i++) clk1();
    ckx("two sync pulses per input line", hsync_pulses, 4);
    ckx("each as long as the input's, in pixels", hsync_len_first, 4);

    // Where it is, measured against the line itself rather than
    // against the clock: 32 picture pixels, then the sync.
    int f1 = find_run(0x500, 32);
    ck("the line is there to measure against", f1 >= 0);
    if (f1 >= 0 && !sync_at.empty()) {
        printf("       the line starts at %d and the first sync at %d\n",
               f1, sync_at[0]);
        // EXACTLY where the input's was, not merely somewhere after
        // the picture: a doubler that measured the sync's position from
        // its last pixel rather than its first puts the pulse three
        // pixels late, which is a picture shifted sideways by three.
        ckx("the sync is exactly where the input's was",
            sync_at[0] - f1, 32);
        // ...and it STOPS before the end of the line. A pulse that runs
        // to the end of the line is not a pulse, it is a missing upper
        // bound -- and with the sync at the very end of the line the
        // two are indistinguishable, which is why there is a back
        // porch.
        ckx("and it is the input's length, not everything after it",
            hsync_len_first, 4);
    }

    // ---- an empty line ---------------------------------------------------------
    //
    // A line start with no pixels in it at all is not a line, and
    // showing it would read a buffer whose length is zero -- which
    // walks the counter backwards through the whole buffer.
    printf("\nan empty line is not shown\n");
    reset_chip();
    in_line_empty();
    in_line_empty();
    in_line_empty();
    for (int i = 0; i < 100; i++) clk1();
    bool only_black = true;
    for (int v : stream) if (v != 0) only_black = false;
    ck("nothing but black comes out", only_black);
    ckx("and no sync pulses", hsync_pulses, 0);

    // A line with no sync in it gets none out. Amber has nothing to
    // double, and inventing one would put a pulse in the picture.
    reset_chip();
    send_line(0x900, 40, 0);
    send_line(0x940, 40, 0);
    in_line_start(0x980);
    for (int i = 0; i < 200; i++) clk1();
    ckx("a line with no sync produces none", hsync_pulses, 0);
    int g1 = find_run(0x900, 40);
    ck("but its pixels still come out twice",
       g1 >= 0 && find_run(0x900, 40, g1 + 40) > g1);

    // ---- bypass -----------------------------------------------------------------
    //
    // An ECS productivity mode is already 31 kHz. Doubling it again
    // would ask the monitor for 63 kHz, so there has to be a way round.
    printf("\nbypass passes the video straight through\n");
    reset_chip();
    top->bypass = 1; top->eval();
    top->in_rgb = 0xABC; top->in_hsync = 1; top->in_vsync = 1;
    top->in_pix_en = 1; top->eval();
    ckx("the colour goes straight out", top->out_rgb, 0xABC);
    ck("the horizontal sync goes straight out", top->out_hsync == 1);
    ck("the vertical sync goes straight out", top->out_vsync == 1);
    ck("and the pixel enable is the input's", top->out_pix_en == 1);
    top->in_pix_en = 0; top->eval();
    ck("so a gap in the input is a gap in the output",
       top->out_pix_en == 0);
    top->in_hsync = 0; top->in_vsync = 0; top->eval();
    ck("and nothing is doubled", top->out_second == 0);

    // ---- the vertical sync ------------------------------------------------------
    //
    // Doubling the lines does not change where a field begins, so the
    // vertical sync is passed through -- the monitor needs the frame
    // rate it always had.
    printf("\nthe vertical sync is passed through\n");
    reset_chip();
    top->in_vsync = 1; top->eval();
    clk1(); clk1();
    ck("vsync reaches the output", top->out_vsync == 1);
    top->in_vsync = 0; top->eval();
    clk1(); clk1();
    ck("and goes away with it", top->out_vsync == 0);

    printf("\nthe two external line stores\n");
    // The real chip's stores are outside it, and the pin table says
    // exactly how: twelve bits each, three reset strobes, and NO
    // address pins -- so they are FIFOs whose counters the strobes
    // reset and the pixel clock advances.
    //
    // What is tested is that the right store is written, that each
    // write carries the pixel, and that each strobe fires.
    reset_chip();
    send_line(0x100, 16);
    send_line(0x200, 16);
    ck("buffer C was written", buf_c_writes > 0);
    ck("buffer D was written", buf_d_writes > 0);
    ckx("and never both at once -- one store a line", buf_both, 0);
    ckx("every write carried the pixel", buf_bad_data, 0);
    ck("each store's write address was reset",
       rstw_c_seen > 0 && rstw_d_seen > 0);
    ckx("but never both at once", buf_rstw_both, 0);
    ckx("and no store is written without a pixel on the bus",
        buf_we_no_pix, 0);
    // Store D, because the bank flips on the line start: the pixel
    // arriving with it belongs to the new line and goes into the
    // OTHER bank. A choice rather than a fact -- nothing says which
    // store the real chip calls C -- but one worth pinning, because
    // the board's two sets of pins stop being interchangeable once
    // it is made.
    ckx("the first line goes to store D", buf_d_first, 1);
    ckx("and not to C", buf_c_first, 0);

    // The read address restarts for EACH COPY of a line, which is what
    // doubles it: the same store read twice. Two input lines means four
    // copies, so the strobe fires more often than once a line -- and a
    // core that reset it only at the line start would show the second
    // copy continuing from where the first left off, which is the
    // bottom half of the line twice.
    ck("the read address is reset for every copy, not every line",
       rstr_seen > 2);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
