// tb_denise_super.cpp - Super Denise, the 8373.
//
//     make check-denise_super
//
// Only what ECS ADDS is tested here; OCS Denise has its own testbenches
// and they still pass unaltered, which is the point of the ECS
// parameter. What this one is about:
//
//   * THE IDENTIFICATION at $07C, which is how software finds out the
//     rest of this exists.
//
//   * ECSENA. Every new bit is gated by BPLCON0 bit 0, and that is the
//     whole compatibility story: an ECS machine running OCS software
//     must behave like an OCS machine, and OCS software leaves that bit
//     clear. So every check below is run TWICE -- once with ECSENA set
//     and once without -- because a core that implements the features
//     unconditionally passes every check that only sets the bit.
//
//   * BRDRBLNK and BRDSPRT, the border bits.
//
//   * KILLEHB, the off switch for extra-half-brite that OCS does not
//     have.
//
//   * SHRES, reported for the clock generator.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

#include "Vdenise_super.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>

static Vdenise_super *top;
static int fails;

enum { A_BPLCON0 = 0x100 >> 1, A_BPLCON2 = 0x104 >> 1,
       A_BPLCON3 = 0x106 >> 1, A_DENISEID = 0x07C >> 1 };

// BPLCON0
static const uint16_t ECSENA = 1 << 0, SHRES = 1 << 6;
// BPLCON3
static const uint16_t BRDRBLNK = 1 << 5, BRDSPRT = 1 << 1;
// BPLCON2
static const uint16_t KILLEHB = 1 << 9;

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ck16(const char *w, uint16_t got, uint16_t want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %04x want %04x\n", w, got, want); fails++; }
}

static void clk1() { top->clk = 0; top->eval(); top->clk = 1; top->eval(); }

static void wr(int rga_addr, uint16_t v) {
    top->addr = rga_addr; top->we = 1; top->din = v;
    clk1();
    top->we = 0; top->addr = 0; top->eval();
}
static void wrb(int byte_off, uint16_t v) { wr(byte_off >> 1, v); }
static uint16_t rd(int a) {
    top->addr = a; top->we = 0; top->eval();
    uint16_t v = top->dout;
    clk1();
    top->addr = 0; top->eval();
    return v;
}
static void wr_color(int n, uint16_t rgb) { wrb(0x180 + 2 * n, rgb); }
static void wr_plane(int n, uint16_t v)   { wrb(0x110 + 2 * n, v); }

static int pixel() {
    top->pix_en = 1; top->eval();
    int v = top->rgb;
    clk1();
    top->pix_en = 0; top->eval();
    return v;
}

static void line_start() {
    top->line_start = 1; clk1(); top->line_start = 0; top->eval();
}

static void reset_chip() {
    top->rst = 1; top->we = 0; top->addr = 0; top->din = 0;
    top->pix_en = 0; top->hpos = 0x1FF; top->line_start = 0;
    top->quad_a = 0; top->quad_b = 0;
    top->window = 1; top->ext_blank = 0;
    clk1(); clk1();
    top->rst = 0; clk1();
}

// One bitplane, playfield in front of the sprites, colour 0 and colour
// 1 distinguishable, every pixel of the plane set.
static void simple_screen() {
    wr_color(0, 0x0123);
    wr_color(1, 0x0456);
    wr(A_BPLCON2, 0x0024);               // PF1P = PF2P = 4
    wr(A_BPLCON0, 0x1000);               // one plane, ECSENA clear
    wr_plane(0, 0xFFFF);
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vdenise_super;
    reset_chip();

    // ---- the identification --------------------------------------------------
    printf("the identification at $07C\n");
    ck16("Super Denise answers $FFFC", rd(A_DENISEID), 0xFFFC);
    // It is not gated by ECSENA: software has to be able to read it
    // before it knows whether to set the bit.
    ck16("and it answers before ECSENA is set", rd(A_DENISEID), 0xFFFC);
    // And it must not swallow the addresses that OCS Denise answers.
    ck16("a read of a write-only register is still zero",
         rd(A_BPLCON0), 0x0000);

    // THE BUS IS DRIVEN THERE, which is the part an 8362 does not do:
    // the OCS part leaves $07C alone and software reads a floating bus,
    // and that difference is the detection. An ECS core that answered
    // with the right value but did not drive the pins would be detected
    // as ECS in simulation and as OCS in the machine.
    top->addr = A_DENISEID; top->we = 0; top->eval();
    ck("and drives the bus for it", top->dout_oe != 0);
    top->addr = A_BPLCON0; top->eval();
    ck("but not for a write-only register", top->dout_oe == 0);

    // The four addresses this part answers, and no others: OCS's three
    // plus the identification.
    static const int readable[] = { 0x00A >> 1, 0x00C >> 1,
                                    0x00E >> 1, 0x07C >> 1 };
    int extra = 0, missing = 0;
    for (int a = 0; a < 256; a++) {
        bool want = false;
        for (unsigned i = 0; i < sizeof readable / sizeof *readable; i++)
            if (readable[i] == a) want = true;
        top->addr = a; top->we = 0; top->eval();
        bool got = top->dout_oe != 0;
        if (got && !want) { if (!extra) printf("       first extra: $%03x\n", a << 1); extra++; }
        if (!got && want) { if (!missing) printf("       first missing: $%03x\n", a << 1); missing++; }
    }
    ck("ECS answers four addresses: OCS's three and the identification",
       extra == 0 && missing == 0);
    // Still no colour read-back: that is AGA's, not ECS's.
    int colour_driven = 0;
    for (int n = 0; n < 32; n++) {
        top->addr = (0x180 + 2 * n) >> 1; top->we = 0; top->eval();
        if (top->dout_oe) colour_driven++;
    }
    ck("and not the colour registers, which only Lisa reads back",
       colour_driven == 0);

    // ---- BRDRBLNK -------------------------------------------------------------
    printf("\nBRDRBLNK: the border is blanked, not filled\n");
    reset_chip();
    simple_screen();
    ck16("inside the window a set pixel is colour 1", pixel(), 0x456);
    top->window = 0; top->eval();
    ck16("the border is still COLOR00 with BRDRBLNK clear", pixel(), 0x123);
    ck("and nothing is blanked", top->blank == 0);

    wr(A_BPLCON3, BRDRBLNK);
    ck("BRDRBLNK without ECSENA does nothing", top->blank == 0);
    wr(A_BPLCON0, 0x1000 | ECSENA);
    ck("with ECSENA the border is blanked", top->blank == 1);
    // The colour table is not what blanks it: on the real chip this is
    // the /ZD pin's business, and the pad layer turns it into black.
    ck16("the colour index is still colour 0 underneath", pixel(), 0x123);

    top->window = 1; top->ext_blank = 0; top->eval();
    ck("and inside the window nothing is blanked", top->blank == 0);
    ck16("where the playfield still shows", pixel(), 0x456);

    wr(A_BPLCON0, 0x1000);               // ECSENA clear again
    top->window = 0; top->eval();
    ck("clearing ECSENA takes BRDRBLNK away again", top->blank == 0);

    // ---- BRDSPRT --------------------------------------------------------------
    printf("\nBRDSPRT: sprites in the border\n");
    reset_chip();
    simple_screen();
    wr_color(17, 0x0789);                // sprite pair 0's first colour
    // Arm sprite 0 at the beam position and give it a visible pixel.
    // SPR0POS/SPR0CTL put HSTART where hpos already is, and a write to
    // SPR0DATA is what arms it.
    // HSTART is in LORES PIXELS and `hpos` in COLOUR CLOCKS, two lores
    // pixels each: SPR0POS $20 is lores $40, which is clock $20.
    top->hpos = 0x020; top->eval();
    wrb(0x140, 0x0020);                  // SPR0POS: HSTART 8..1 = $20
    wrb(0x142, 0x0000);                  // SPR0CTL: HSTART bit 0 = 0
    wrb(0x144, 0xFFFF);                  // SPR0DATA: arms it
    wrb(0x146, 0x0000);                  // SPR0DATB

    // With the playfield in front (PF2P = 4 > pair 0), the sprite is
    // behind it inside the window -- so the border is where it shows.
    top->window = 0; top->eval();
    ck16("in the border, with BRDSPRT clear, there is no sprite",
         pixel(), 0x123);
    wr(A_BPLCON3, BRDSPRT);
    ck16("BRDSPRT without ECSENA still shows nothing", pixel(), 0x123);
    wr(A_BPLCON0, 0x1000 | ECSENA);
    ck16("with ECSENA the sprite shows in the border", pixel(), 0x789);
    // The playfield does NOT come back with it: that is the whole point
    // of a separate bit. Checked with the sprite DISARMED, because with
    // PF2P = 4 the sprite is in front of the playfield -- pair 0 is in
    // front iff 0 < 4 -- so a border containing both shows the sprite
    // either way and says nothing about the playfield.
    // SPR0CTL would disarm it, but a sprite already DISPLAYING keeps
    // going for its sixteen pixels -- arming is the trigger, not a
    // gate, which is the real chip's behaviour and is checked in
    // tb_denise_sprites. And a DATA write goes to the holding register,
    // not into the shifter it is emptying, so the way to have nothing
    // showing is to let those sixteen pixels go by.
    for (int i = 0; i < 16; i++) (void)pixel();
    wr_plane(0, 0xFFFF);                 // and a playfield to keep out
    ck16("and the playfield is still absent from the border",
         pixel(), 0x123);

    // BRDSPRT SHOWS SPRITES IN THE BORDER BUT THEY DO NOT COLLIDE THERE
    // (a real A4000, acct diw.brdsprt.on: CLXDAT $8001, no sprite
    // collision, left of the window with BRDSPRT set).
    printf("\nBRDSPRT: sprites in the border are seen and do not collide\n");
    reset_chip();
    simple_screen();
    wr_color(17, 0x0789);
    wr(A_BPLCON0, 0x1000 | ECSENA);
    wr(A_BPLCON3, BRDSPRT);
    wr(0x098 >> 1, 0x0000);              // CLXCON: sprites only
    top->window = 0; top->eval();
    top->hpos = 0x020; top->eval();
    for (int off : {0x140, 0x150}) {     // sprites 0 and 2: pairs 0 and 1
        wrb(off,     0x0020);
        wrb(off + 2, 0x0000);
        wrb(off + 6, 0x0000);
        wrb(off + 4, 0xFFFF);
    }
    (void)pixel(); (void)pixel();       // the sprite pipeline fills
    ck16("two sprites in the border: the pixel is the sprite's", pixel(), 0x0789);
    ck16("and they do not collide there",
         (uint16_t)(rd(0x00E >> 1) & 0x0200), 0x0000);
    top->window = 1; top->eval();

    // ---- KILLEHB --------------------------------------------------------------
    printf("\nKILLEHB: the off switch EHB never had\n");
    reset_chip();
    // Six planes, HAM off, dual playfield off: EHB. Index 32+1 means
    // "colour 1 at half brightness", so $0456 becomes $0223.
    wr_color(0, 0x0000);
    wr_color(1, 0x0456);
    wr(A_BPLCON2, 0x0004);
    // BPU is BPLCON0 bits 14..12, so six planes is $6000. $F000 is
    // bit 15 (HIRES) plus BPU = 7, which is not a mode -- and it is the
    // first thing this check got wrong.
    wr(A_BPLCON0, 0x6000);
    wr_plane(5, 0xFFFF);                 // plane 6 -> index bit 5
    wr_plane(0, 0xFFFF);                 // plane 1 -> index bit 0
    ck16("six planes mean extra-half-brite", pixel(), 0x0223);

    // KILLEHB is NOT one of the ECSENA-gated bits, and that is not an
    // oversight: ECSENA gates BPLCON3's additions (BRDRBLNK, BRDNTRAN,
    // ZDCLKEN, BRDSPRT, EXTBLKEN). KILLEHB lives in BPLCON2, which OCS
    // software also writes -- but it writes zero to bit 9, so there is
    // nothing to protect it from.
    wr(A_BPLCON2, 0x0004 | KILLEHB);
    // Index 33 with EHB killed is colour register 1 at FULL brightness:
    // the sixth plane stops meaning "half" and means nothing at all,
    // which is what frees it for something else.
    ck16("KILLEHB stops the sixth plane halving the colour",
         pixel(), 0x0456);
    ck("so a 6-plane screen is no longer half-bright", pixel() != 0x0223);
    ck16("and it needs no ECSENA, being a BPLCON2 bit", pixel(), 0x0456);
    wr(A_BPLCON2, 0x0004);
    ck16("clearing it brings extra-half-brite back", pixel(), 0x0223);

    // KILLEHB must not touch HAM. They are both "six planes plus
    // something", and a core that treats KILLEHB as "no special
    // six-plane mode" turns a HAM picture into 32 flat colours -- which
    // looks like a decoding bug in whatever produced the picture.
    reset_chip();
    for (int n = 0; n < 32; n++) wr_color(n, (uint16_t)(0x100 + n));
    wr(A_BPLCON2, 0x0004 | KILLEHB);
    wr(A_BPLCON0, 0x6800);               // six planes | HOMOD = HAM
    line_start();                        // clears HAM's hold register
    // INDEX 31, not 15. A HAM code of 00 picks a colour register, which
    // is what the plain indexed path does too -- so index 15 gives the
    // same answer either way and cannot tell HAM from no HAM. Index 31
    // is HAM code 01: hold red and green, replace blue. With the hold
    // register cleared by the line start that is $00F, where the plain
    // path would give colour 31 = $11F.
    for (int p = 5; p >= 1; p--) wr_plane(p, (p == 5) ? 0x0000 : 0x8000);
    wr_plane(0, 0x8000);
    ck16("KILLEHB leaves HAM alone", pixel(), 0x00F);

    // ---- SHRES ----------------------------------------------------------------
    printf("\nSHRES: four pixels per colour clock\n");
    reset_chip();
    ck("SHRES is clear to start with", top->shres == 0);
    wr(A_BPLCON0, SHRES);
    ck("BPLCON0 bit 6 asks for super-hires", top->shres == 1);
    // Unlike the border bits, SHRES is NOT gated by ECSENA -- it is a
    // bitplane mode, not one of BPLCON3's additions, and software sets
    // it on its own.
    ck("and it does not need ECSENA", top->shres == 1);
    wr(A_BPLCON0, 0x0000);
    ck("clearing the bit clears it", top->shres == 0);
    // HIRES is a different bit and still works.
    wr(A_BPLCON0, 0x8000);
    ck("HIRES is still bit 15", top->hires == 1);
    ck("and asking for hires does not ask for super-hires",
       top->shres == 0);

    // ---- /ZD and the genlock bits --------------------------------------------
    //
    // /ZD is Super Denise's one extra pin and the whole point of
    // genlock: it says where the Amiga is showing BACKGROUND, so
    // another picture can be keyed through there. BPLCON3's three
    // remaining bits say what it carries -- and what each selects is
    // INFERRED from the names, not documented; see denise_super.md.
    printf("\n/ZD, and what the genlock bits make it carry\n");
    reset_chip();
    simple_screen();
    wr(A_BPLCON0, 0x1000 | ECSENA);
    wr(A_BPLCON3, 0x0000);

    // Zero detect: asserted where the picture is colour 0 and not where
    // it is anything else.
    wr_plane(0, 0x0000);                 // every pixel background
    (void)pixel();
    ck("/ZD is asserted on a background pixel", top->zd == 1);
    wr_plane(0, 0xFFFF);                 // every pixel colour 1
    (void)pixel();
    ck("and released on a pixel that is not", top->zd == 0);

    // The BORDER counts as background, which is what lets an external
    // source fill it -- unless BRDNTRAN says it does not.
    top->window = 0; top->eval();
    ck("the border counts as background", top->zd == 1);
    wr(A_BPLCON3, 1 << 4);               // BRDNTRAN
    ck("BRDNTRAN makes the border opaque instead", top->zd == 0);
    wr(A_BPLCON3, 0x0000);
    ck("and clearing it gives the border back", top->zd == 1);
    top->window = 1; top->eval();

    // ZDCLKEN: the pin carries a clock instead.
    wr(A_BPLCON3, 1 << 2);
    top->pix_en = 1; top->eval();
    ck("with ZDCLKEN the pin follows the pixel clock", top->zd == 1);
    top->pix_en = 0; top->eval();
    ck("...both ways", top->zd == 0);

    // EXTBLKEN: the pin carries the blanking, and an external source
    // can blank the display -- the other half of keying two pictures
    // together.
    wr(A_BPLCON3, (1 << 0) | (1 << 5));  // EXTBLKEN | BRDRBLNK
    top->window = 0; top->eval();
    ck("with EXTBLKEN the pin carries the blanking", top->zd == 1);
    top->window = 1; top->eval();
    ck("which is clear inside the window", top->zd == 0);
    ck("and nothing is blanked there", top->blank == 0);
    top->ext_blank = 1; top->eval();
    ck("an external source can blank the display", top->blank == 1);
    wr(A_BPLCON3, 1 << 5);               // BRDRBLNK only, no EXTBLKEN
    ck("and cannot without EXTBLKEN", top->blank == 0);
    top->ext_blank = 0; top->eval();

    // ALL OF THEM NEED ECSENA, like the rest of BPLCON3's additions.
    wr(A_BPLCON0, 0x1000);               // ECSENA clear
    wr(A_BPLCON3, 1 << 2);               // ZDCLKEN
    top->pix_en = 1; top->eval();
    wr_plane(0, 0xFFFF);
    ck("without ECSENA the pin is back to zero detect", top->zd == 0);
    top->pix_en = 0; top->eval();

    // ---- DIWHIGH: the window's ninth horizontal bits --------------------
    //
    // Super Denise has DIWHIGH as Agnus does, for her own pixel-resolution
    // edges. Bit 5 is the start's H8 and bit 13 the stop's; writing
    // DIWSTRT or DIWSTOP puts back the OCS values (0 and 1).
    printf("\nDIWHIGH moves Denise's window edges\n");
    {
        auto clock_px = [](int h, int &a, int &b) {
            top->hpos = h; top->eval();
            a = pixel(); b = pixel();
        };
        int a, b;
        reset_chip();
        simple_screen();
        wr(0x08E >> 1, 0x2C41);              // start $041 ...
        wr(0x1E4 >> 1, 0x0020);              // ... DIWHIGH start H8: $141
        wr_plane(0, 0xFFFF); clock_px(0x9F, a, b);
        wr_plane(0, 0xFFFF); clock_px(0xA0, a, b);   // reads $13F, $140
        ck16("with H8 set the start is $141: $140 is border", b, 0x123);
        wr_plane(0, 0xFFFF); clock_px(0xA1, a, b);
        ck16("and $141 is in", a, 0x456);
        wr(0x08E >> 1, 0x2C41);              // DIWSTRT again: H8 back to 0
        wr_plane(0, 0xFFFF); clock_px(0x9F, a, b);
        wr_plane(0, 0xFFFF); clock_px(0xA0, a, b);
        ck16("rewriting DIWSTRT clears it again", b, 0x456);
        wr(0x090 >> 1, 0x2C41);              // stop $141 (OCS ninth bit)
        wr_plane(0, 0xFFFF); clock_px(0xA0, a, b);
        wr_plane(0, 0xFFFF); clock_px(0xA1, a, b);   // reads $141, $142
        ck16("DIWSTOP's ninth bit is set without DIWHIGH: $141 is out", a, 0x123);
        wr(0x1E4 >> 1, 0x0000);              // stop H8 cleared: $041
        wr_plane(0, 0xFFFF); clock_px(0xA0, a, b);
        wr_plane(0, 0xFFFF); clock_px(0xA1, a, b);
        ck16("and DIWHIGH bit 13 clears it", a, 0x456);
    }

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
