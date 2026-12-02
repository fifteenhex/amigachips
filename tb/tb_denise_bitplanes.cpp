// tb_denise_bitplanes.cpp - the six bitplane shifters, scroll and
// playfield assembly.
//
//     make check-denise_bitplanes
//
// WHY THIS EXISTS
//
// Everything this module can get wrong produces a picture, just not the
// right one, and each failure looks like a problem somewhere else:
//
//   * load each shifter as its own register is written, instead of all
//     of them when BPL1DAT is written, and the planes shear apart by a
//     few pixels each -- which looks like colour fringing on vertical
//     edges.
//   * shift LSB first and every 16-pixel group comes out mirrored.
//   * apply PF1's scroll to the even planes and a dual-playfield screen
//     scrolls its two halves against each other.
//   * assemble the index from the planes in the wrong order and the
//     palette appears scrambled -- which looks like a palette bug.
#include "Vdenise_bitplanes.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>

static Vdenise_bitplanes *top;
static int fails;

enum { A_BPLCON0 = 0x100 >> 1, A_BPLCON1 = 0x102 >> 1, A_BPL1DAT = 0x110 >> 1 };

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckx(const char *w, int got, int want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %02x want %02x\n", w, got, want); fails++; }
}

static void clk1() { top->clk = 0; top->eval(); top->clk = 1; top->eval(); }

static void wr(int a, uint16_t v) {
    top->addr = a; top->we = 1; top->din = v;
    clk1();
    top->we = 0; top->eval();
}

// Write plane n's data register. Plane 1 is $110, plane 6 is $11A.
static void wr_plane(int n, uint16_t v) { wr((0x110 + 2 * n) >> 1, v); }

static int next_pixel() {
    top->pix_en = 1; top->eval();
    int p = top->planes;
    clk1();
    top->pix_en = 0; top->eval();
    return p;
}

static void reset_chip() {
    top->rst = 1; top->we = 0; top->addr = 0; top->din = 0; top->pix_en = 0;
    top->din_hi = 0; top->wide = 0;
    clk1(); clk1();
    top->rst = 0; clk1();
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vdenise_bitplanes;
    reset_chip();

    printf("BPLCON0 fields\n");
    // HIRES(15) | BPU=6 (bits 14..12 = 110) | HOMOD(11) = $E800.
    // $F800 would be BPU=7, which is what this first said.
    wr(A_BPLCON0, 0xE800);
    ck("HIRES is bit 15", top->hires);
    ckx("BPU is bits 14..12", top->bpu, 6);
    ck("HOMOD is bit 11", top->homod);
    ck("DBLPF is not set", !top->dblpf);
    wr(A_BPLCON0, 0x0400);
    ck("DBLPF is bit 10", top->dblpf);
    ck("and HIRES is clear again", !top->hires);
    // One flag at a time, so a field read from the wrong bit cannot
    // hide behind another flag that happens to be set too.
    wr(A_BPLCON0, 0x8000);
    ck("HIRES alone sets only HIRES", top->hires && !top->homod && !top->dblpf);
    wr(A_BPLCON0, 0x0800);
    ck("HOMOD alone sets only HOMOD", top->homod && !top->hires && !top->dblpf);
    wr(A_BPLCON0, 0x0400);
    ck("DBLPF alone sets only DBLPF", top->dblpf && !top->hires && !top->homod);
    wr(A_BPLCON0, 0x000C);               // LPEN | LACE
    ckx("BPLCON0 is exported whole for the bits others need",
        top->bplcon0_out & 0x000C, 0x000C);

    // ---- one plane shifts MSB first ---------------------------------------
    printf("\nshifting\n");
    reset_chip();
    wr(A_BPLCON0, 0x1000);               // one bitplane
    wr_plane(0, 0xA000);                 // 1010 ...
    // The write to BPL1DAT is the load, so the first pixel is available
    // immediately.
    ckx("the first pixel is the MSB", next_pixel() & 1, 1);
    ckx("then the next bit", next_pixel() & 1, 0);
    ckx("and the next", next_pixel() & 1, 1);
    ckx("and the next", next_pixel() & 1, 0);
    for (int i = 0; i < 4; i++) ckx("then zeros", next_pixel() & 1, 0);

    // A whole word, bit for bit.
    reset_chip();
    wr(A_BPLCON0, 0x1000);               // one bitplane
    const uint16_t pat = 0xC37A;
    wr_plane(0, pat);
    bool word_ok = true;
    for (int i = 0; i < 16; i++) {
        int want = (pat >> (15 - i)) & 1;
        if ((next_pixel() & 1) != want) word_ok = false;
    }
    ck("a whole word shifts out MSB first, bit for bit", word_ok);

    // ---- BPL1DAT loads EVERY shifter --------------------------------------
    //
    // Agnus writes the planes in order with BPL1DAT last. That write is
    // the trigger, so all six shifters start aligned however the writes
    // were ordered.
    printf("\nBPL1DAT loads every shifter at once\n");
    reset_chip();
    wr(A_BPLCON0, 0x6000);               // six planes
    // Write planes 6..2 first, as Agnus does, then plane 1 last.
    for (int p = 5; p >= 1; p--) wr_plane(p, 0xFFFF);
    // Nothing has shifted yet: the load has not happened.
    ck("the planes have not started before BPL1DAT is written",
       (top->planes & 0x3E) == 0);
    wr_plane(0, 0xFFFF);
    ckx("writing BPL1DAT starts all six together", top->planes, 0x3F);

    // And they stay aligned: shift a pattern that differs per plane.
    reset_chip();
    wr(A_BPLCON0, 0x6000);
    for (int p = 5; p >= 1; p--) wr_plane(p, 0x8000);
    wr_plane(0, 0x8000);
    ckx("all six planes present their MSB on the same pixel",
        top->planes, 0x3F);
    int second = next_pixel();           // consumes the first pixel
    ckx("and all six move on together", next_pixel(), 0x00);
    (void)second;

    // ---- the index is assembled in plane order -----------------------------
    printf("\nplane to index mapping\n");
    reset_chip();
    wr(A_BPLCON0, 0x6000);
    // Give each plane a single 1 in the first pixel only, one plane at a
    // time, and check it lands in its own bit of the index.
    bool map_ok = true;
    for (int p = 0; p < 6; p++) {
        reset_chip();
        wr(A_BPLCON0, 0x6000);
        for (int q = 5; q >= 1; q--) wr_plane(q, (q == p) ? 0x8000 : 0x0000);
        wr_plane(0, (p == 0) ? 0x8000 : 0x0000);
        int got = top->planes;
        if (got != (1 << p)) {
            printf("  FAIL plane %d set index bits %02x, want %02x\n",
                   p + 1, got, 1 << p);
            fails++; map_ok = false;
        }
    }
    if (map_ok) printf("  ok   plane n drives index bit n-1, and only that\n");

    // ---- a plane BPLCON0 does not enable shows nothing ------------------
    //
    // Its latch keeps whatever the last screen that used it put there,
    // and a load copies every latch -- so a six-plane screen followed by
    // a four-plane one would show the old planes 5 and 6 unless the
    // disabled planes are gated off. Kickstart into Lemmings did exactly
    // that on smol68k's A4000.
    printf("\na plane BPLCON0 does not enable shows nothing\n");
    reset_chip();
    wr(A_BPLCON0, 0x6000);               // six planes, all ones
    for (int p = 5; p >= 0; p--) wr_plane(p, 0xFFFF);
    ckx("six planes enabled: all six show", top->planes, 0x3F);
    wr(A_BPLCON0, 0x4000);               // now four
    for (int p = 3; p >= 0; p--) wr_plane(p, 0xFFFF);
    ckx("four enabled: planes 5 and 6 show nothing, whatever they held",
        top->planes, 0x0F);
    wr(A_BPLCON0, 0x1000);
    wr_plane(0, 0xFFFF);
    ckx("one enabled: only plane 1", top->planes, 0x01);

    // ---- dual playfield ----------------------------------------------------
    //
    // Odd planes (1, 3, 5) are playfield 1; even planes (2, 4, 6) are
    // playfield 2.
    printf("\ndual playfield split\n");
    reset_chip();
    wr(A_BPLCON0, 0x6400);               // six planes | DBLPF
    for (int q = 5; q >= 1; q--) wr_plane(q, (q % 2 == 0) ? 0xFFFF : 0x0000);
    wr_plane(0, 0xFFFF);
    // Planes 1, 3, 5 are indices 0, 2, 4 -> all ones; planes 2, 4, 6 are
    // indices 1, 3, 5 -> all zeros.
    ckx("playfield 1 takes the odd planes", top->pf1, 0x7);
    ckx("playfield 2 takes the even planes", top->pf2, 0x0);
    reset_chip();
    wr(A_BPLCON0, 0x6400);
    for (int q = 5; q >= 1; q--) wr_plane(q, (q % 2 == 1) ? 0xFFFF : 0x0000);
    wr_plane(0, 0x0000);
    ckx("and the other way round, playfield 1 is empty", top->pf1, 0x0);
    ckx("while playfield 2 is full", top->pf2, 0x7);

    // ---- scroll ------------------------------------------------------------
    //
    // BPLCON1 delays each playfield by 0..15 pixels. PF1's delay applies
    // to the ODD planes and PF2's to the EVEN ones.
    printf("\nBPLCON1 scroll\n");
    for (int dly = 0; dly <= 4; dly++) {
        reset_chip();
        wr(A_BPLCON0, 0x1000);
        wr(A_BPLCON1, (uint16_t)dly);    // PF1 delay, odd planes
        wr_plane(0, 0x8000);             // a single 1 in the MSB
        // With a delay of n, the 1 should appear n pixels later.
        int at = -1;
        for (int i = 0; i < 20; i++) {
            if ((top->planes & 1) && at < 0) at = i;
            (void)next_pixel();
        }
        if (at != dly) {
            printf("  FAIL PF1 delay %d: the bit appeared at pixel %d\n",
                   dly, at);
            fails++;
        } else printf("  ok   PF1 delay %d shifts plane 1 by %d pixels\n",
                      dly, dly);
    }

    // The delay is in LORES pixels whatever the resolution: a hires
    // pixel is half a lores one, so a step is two of them, and a
    // super-hires step four. The pixel clock here is the mode's own.
    struct { uint16_t con0; int mul; const char *name; } modes[] = {
        { 0x9000, 2, "hires" }, { 0x1040, 4, "super-hires" } };
    for (auto &m : modes) {
        for (int dly = 1; dly <= 15; dly += 7) {
            reset_chip();
            wr(A_BPLCON0, m.con0);
            wr(A_BPLCON1, (uint16_t)dly);
            wr_plane(0, 0x8000);
            int at = -1;
            for (int i = 0; i < 70; i++) {
                if ((top->planes & 1) && at < 0) at = i;
                (void)next_pixel();
            }
            char w[96];
            snprintf(w, sizeof w, "%s: PF1 delay %d is %d pixels",
                     m.name, dly, dly * m.mul);
            if (at != dly * m.mul) {
                printf("  FAIL %s (the bit appeared at pixel %d)\n", w, at);
                fails++;
            } else printf("  ok   %s\n", w);
        }
    }

    // The two playfields are delayed independently.
    reset_chip();
    wr(A_BPLCON0, 0x6000);
    wr(A_BPLCON1, 0x0030);               // PF2 delay 3, PF1 delay 0
    for (int q = 5; q >= 1; q--) wr_plane(q, 0x8000);
    wr_plane(0, 0x8000);
    ckx("with PF2 delayed, only the odd planes show their bit first",
        top->planes, 0x15);              // planes 1, 3, 5
    (void)next_pixel(); (void)next_pixel(); (void)next_pixel();
    ckx("and the even planes arrive three pixels later", top->planes, 0x2A);

    printf("\nreset\n");
    reset_chip();
    wr(A_BPLCON0, 0xE400);
    wr_plane(0, 0xFFFF);
    ck("something is set before reset", top->planes != 0);
    top->rst = 1; clk1(); clk1(); top->rst = 0; clk1();
    ckx("reset clears the shifters", top->planes, 0);
    ckx("and BPLCON0", top->bplcon0_out, 0);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
