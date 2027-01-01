// tb_denise_lisa.cpp - Lisa, the AGA display chip.
//
//     make check-denise_lisa
//
// Only what AGA adds is tested here. OCS Denise and Super Denise have
// their own testbenches and still pass unaltered, which is the point of
// the parameter. What is new:
//
//   * 256 COLOUR REGISTERS through 32 addresses, picked by BPLCON3's
//     BANK field. Two banks are written with different values and both
//     are read back, because a core that ignored BANK would have the
//     second write land on the first's registers and every check that
//     only used one bank would pass.
//
//   * 24-BIT COLOUR in two halves, and the compatibility rule that
//     makes it work: with LOCT clear a write sets BOTH nibbles of each
//     component, so a 4-bit $F becomes $FF and not $F0. White has to
//     stay white.
//
//   * HAM8, whose instruction is the other way up from HAM6.
//
//   * BPLAM, XORed into the bitplane index -- and NOT into a sprite's.
//
//   * PF2OF, where playfield 2's colours start.
//
//   * THE IDENTIFICATION, $00F8 rather than Super Denise's $FFFC.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

#include "Vdenise_lisa.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>
#include <string>
#include <vector>

// THE CHIP SHOWS A SPRITE ONE LORES PIXEL RIGHT OF ITS HSTART (a real
// A4000; denise_sprites.sv HDELAY), so a test that means "shown at X"
// writes X - SPR_HDELAY -- which is the same position the block's
// comparator sees as before.
#define SPR_HDELAY 1

static Vdenise_lisa *top;
static int fails;

enum { A_BPLCON0 = 0x100 >> 1, A_BPLCON1 = 0x102 >> 1,
       A_BPLCON2 = 0x104 >> 1, A_BPLCON3 = 0x106 >> 1,
       A_BPLCON4 = 0x10C >> 1, A_DENISEID = 0x07C >> 1 };

static const uint16_t ECSENA = 1 << 0;
static const uint16_t LOCT = 1 << 9;

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ck16(const char *w, uint16_t got, uint16_t want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %04x want %04x\n", w, got, want); fails++; }
}
static void ckx(const char *w, int got, int want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %d want %d\n", w, got, want); fails++; }
}
static void ck24(const char *w, uint32_t got, uint32_t want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %06x want %06x\n", w, got, want); fails++; }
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
static void wr_color(int n, uint16_t rgb) { wrb(0x180 + 2 * (n & 31), rgb); }
static void wr_plane(int n, uint16_t v)   { wrb(0x110 + 2 * n, v); }

// A pixel: returns the 24-bit colour.
static uint32_t pixel24() {
    top->pix_en = 1; top->eval();
    uint32_t v = top->rgb24;
    clk1();
    top->pix_en = 0; top->eval();
    return v;
}
static uint16_t pixel12() {
    top->pix_en = 1; top->eval();
    uint16_t v = top->rgb;
    clk1();
    top->pix_en = 0; top->eval();
    return v;
}

static void line_start() {
    top->line_start = 1; clk1(); top->line_start = 0; top->eval();
}

static void reset_chip() {
    top->rst = 1; top->we = 0; top->addr = 0; top->din = 0;
    top->din_hi = 0; top->wide = 0;
    // hpos $80 (colour clocks, lores pixel $100): on the wide-fetch grid
    // (a multiple of every fetch unit), so a wide load is shown at once
    // unless a test moves it.
    top->pix_en = 0; top->hpos = 0x080; top->line_start = 0;
    top->quad_a = 0; top->quad_b = 0; top->window = 1;
    clk1(); clk1();
    top->rst = 0; clk1();
}

// Select a colour bank, keeping ECSENA out of it: BANK is in BPLCON3,
// which needs no ECSENA (it is not one of the border bits).
static void set_bank(int bank, bool loct = false) {
    wr(A_BPLCON3, (uint16_t)((bank << 13) | (loct ? LOCT : 0)));
}

// Eight bitplanes, playfield in front, with a given index showing.
static void show_index(int index) {
    wr(A_BPLCON2, 0x0024);               // PF1P = PF2P = 4
    // BPU = 8: bits 14..12 are the low three bits and bit 4 the fourth.
    wr(A_BPLCON0, (uint16_t)(((8 & 7) << 12) | ((8 >> 3) << 4)));
    for (int p = 7; p >= 1; p--)
        wr_plane(p, (index & (1 << p)) ? 0xFFFF : 0x0000);
    wr_plane(0, (index & 1) ? 0xFFFF : 0x0000);
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vdenise_lisa;
    reset_chip();

    // ---- the identification ---------------------------------------------------
    printf("the identification says AGA\n");
    ck16("Lisa answers $00F8 at $07C", rd(A_DENISEID), 0x00F8);
    ck("which is not Super Denise's $FFFC", rd(A_DENISEID) != 0xFFFC);

    // ---- and which addresses Lisa drives the bus for -------------------------
    //
    // AGA adds 32: the colour registers are READABLE here, which is how
    // a screen-grabber or a palette-saving tool works at all. That is
    // the one address range where an AGA part drives the bus and an ECS
    // part must not, so it is checked in both suites from opposite
    // sides.
    static const int readable[] = { 0x00A >> 1, 0x00C >> 1,
                                    0x00E >> 1, 0x07C >> 1 };
    // The colour registers read back only with BPLCON2's RDRAM set.
    // Without it they leave the bus alone like every other write-only
    // register.
    {
        int col = 0;
        for (int a = 0x180 >> 1; a <= (0x1BE >> 1); a++) {
            top->addr = a; top->we = 0; top->eval();
            col += top->dout_oe != 0;
        }
        ck("without RDRAM no colour register drives the bus", col == 0);
    }
    wr(A_BPLCON2, 0x0100);               // RDRAM
    int extra = 0, missing = 0;
    for (int a = 0; a < 256; a++) {
        bool want = (a >= (0x180 >> 1)) && (a <= (0x1BE >> 1));
        for (unsigned i = 0; i < sizeof readable / sizeof *readable; i++)
            if (readable[i] == a) want = true;
        top->addr = a; top->we = 0; top->eval();
        bool got = top->dout_oe != 0;
        if (got && !want) { if (!extra) printf("       first extra: $%03x\n", a << 1); extra++; }
        if (!got && want) { if (!missing) printf("       first missing: $%03x\n", a << 1); missing++; }
    }
    ck("it drives the bus for no address it does not own", extra == 0);
    ck("and for all 32 colour registers as well as the other four",
       missing == 0);

    // A write to a colour register must NOT drive the bus -- the CPU is
    // driving it then. The read-back path is gated on the strobe for
    // that reason and this is the check that says so.
    top->addr = 0x180 >> 1; top->we = 1; top->eval();
    ck("and not while the CPU is writing one", top->dout_oe == 0);
    top->we = 0; top->eval();
    wr(A_BPLCON2, 0x0000);

    // ---- 24-bit colour, and the compatibility rule ----------------------------
    printf("\n24-bit colour, written in two halves\n");
    reset_chip();
    set_bank(0);
    wr_color(1, 0x0FFF);                 // white, OCS style
    show_index(1);
    ck24("an OCS-style write of $FFF gives $FFFFFF, not $F0F0F0",
         pixel24(), 0xFFFFFF);
    ck16("and the 12-bit output is still $FFF", pixel12(), 0x0FFF);

    // Now the low nibbles, which only AGA software writes.
    set_bank(0, true);                   // LOCT
    wr_color(1, 0x0000);
    ck24("writing the low half with LOCT clears the low nibbles",
         pixel24(), 0xF0F0F0);
    ck16("and the 12-bit output is unchanged by it", pixel12(), 0x0FFF);
    set_bank(0, true);
    wr_color(1, 0x0123);
    ck24("and sets them to what was written", pixel24(), 0xF1F2F3);

    // A full 24-bit colour, written the way AGA software does it: the
    // high nibbles first, then the low.
    set_bank(0);
    wr_color(2, 0x0123);
    set_bank(0, true);
    wr_color(2, 0x0456);
    show_index(2);
    ck24("two writes make an arbitrary 24-bit colour",
         pixel24(), 0x142536);

    // ---- EXTRA HALF-BRITE, WHICH AGA ALSO HAS ---------------------------------
    //
    // Six planes, not HAM, not dual playfield: index bit 5 means "the
    // colour in register index[4:0] at half brightness". Bit 5 is NOT
    // part of the register number -- and on this part, where the
    // index is eight bits and reaches all 256 registers, it has to be
    // masked off or the lookup lands 32 registers further up and the
    // half-bright half of the screen shows whatever is in the second
    // bank. The OCS part's table is 32 entries, so the mask happens
    // by itself there and no test of it could see this.
    printf("\nEHB on AGA: bit 5 is not part of the register number\n");
    reset_chip();
    set_bank(0);
    wr_color(7, 0x0FFF);
    wr_color(3, 0x08A6);
    set_bank(1);
    wr_color(7, 0x0F00);             // register 39: must NOT be used
    set_bank(0);
    /*
     * SIX planes, no HAM, no dual playfield -- which is what EHB IS;
     * the chip decides it from BPLCON0 and has no pin for it.
     */
    wr(A_BPLCON2, 0x0004);
    wr(A_BPLCON0, (uint16_t)((6 & 7) << 12));
    for (int p = 7; p >= 0; p--) {
        wr_plane(p, (7 & (1 << p)) ? 0xFFFF : 0x0000);
    }
    ck24("index 7 is the register itself", pixel24(), 0xFFFFFF);
    for (int p = 7; p >= 0; p--) {
        wr_plane(p, ((7 + 32) & (1 << p)) ? 0xFFFF : 0x0000);
    }
    ck24("index 39 is register 7 at half brightness, not register 39",
         pixel24(), 0x7F7F7F);
    for (int p = 7; p >= 0; p--) {
        wr_plane(p, ((3 + 32) & (1 << p)) ? 0xFFFF : 0x0000);
    }
    /* $8A6 written OCS-style is $88AA66; halved, $445533. */
    ck24("and 35 is register 3 halved", pixel24(), 0x445533);

    // ---- 256 registers through 32 addresses -----------------------------------
    printf("\n256 registers, through BPLCON3's BANK field\n");
    reset_chip();
    // The same address in two banks, with different colours.
    set_bank(0);
    wr_color(5, 0x0F00);                 // bank 0, register 5: red
    set_bank(3);
    wr_color(5, 0x000F);                 // bank 3, register 5: blue
    // Bank 3's register 5 is index 3*32 + 5 = 101.
    show_index(5);
    ck24("index 5 is bank 0's colour", pixel24(), 0xFF0000);
    show_index(3 * 32 + 5);
    ck24("index 101 is bank 3's", pixel24(), 0x0000FF);
    ck("so the two writes did not land on each other",
       pixel24() != 0xFF0000);

    // And every bank is reachable: the top one, 7.
    set_bank(7);
    wr_color(31, 0x00F0);                // index 255: green
    show_index(255);
    ck24("index 255 is bank 7's last register", pixel24(), 0x00FF00);

    // ---- reading the registers back -------------------------------------------
    //
    // AGA can, and a screen-grabber or a palette-saving tool needs it.
    printf("\nthe registers read back\n");
    reset_chip();
    set_bank(2);
    wr_color(7, 0x0ABC);
    wr(A_BPLCON2, 0x0100);               // RDRAM: reads on, writes off
    set_bank(2);
    ck16("a colour register reads back", rd((0x180 + 2 * 7) >> 1), 0x0ABC);
    set_bank(2, true);
    ck16("and its low half with LOCT set",
         rd((0x180 + 2 * 7) >> 1), 0x0ABC);
    wr(A_BPLCON2, 0x0000);
    set_bank(2, true);
    wr_color(7, 0x0123);
    wr(A_BPLCON2, 0x0100);
    set_bank(2, true);
    ck16("which changes on its own", rd((0x180 + 2 * 7) >> 1), 0x0123);
    set_bank(2);
    ck16("while the high half does not", rd((0x180 + 2 * 7) >> 1), 0x0ABC);
    // The bank applies to reads too, or a palette dump reads one bank
    // eight times.
    set_bank(5);
    ck16("a different bank reads a different register",
         rd((0x180 + 2 * 7) >> 1), 0x0000);
    // With RDRAM set a write is ignored: a palette reader's stray write
    // must not land in the palette it is reading.
    set_bank(2);
    wr_color(7, 0x0F0F);
    ck16("with RDRAM set a write changes nothing", rd((0x180 + 2 * 7) >> 1), 0x0ABC);
    wr(A_BPLCON2, 0x0000);
    wr_color(7, 0x0F0F);
    wr(A_BPLCON2, 0x0100);
    ck16("and with it clear the write lands", rd((0x180 + 2 * 7) >> 1), 0x0F0F);
    wr(A_BPLCON2, 0x0000);

    // ---- eight bitplanes ------------------------------------------------------
    printf("\neight bitplanes, and 256 colours in one screen\n");
    reset_chip();
    // A colour in each bank, then an index in each.
    for (int b = 0; b < 8; b++) {
        set_bank(b);
        wr_color(1, (uint16_t)(0x0100 * (b + 1)));
    }
    bool all_right = true;
    for (int b = 0; b < 8; b++) {
        show_index(b * 32 + 1);
        uint32_t want = (uint32_t)((b + 1) * 0x11) << 16;
        uint32_t got = pixel24();
        if (got != want) {
            if (all_right)
                printf("       bank %d: got %06x want %06x\n", b, got, want);
            all_right = false;
        }
    }
    ck("an 8-plane index reaches all eight banks", all_right);

    // The fourth BPU bit is BPLCON0 bit 4. Without it, eight planes
    // look like zero planes and nothing shows at all.
    reset_chip();
    set_bank(0);
    wr_color(0, 0x0000);
    wr_color(1, 0x0F00);
    wr(A_BPLCON2, 0x0004);
    wr(A_BPLCON0, 0x0010);               // BPU = 8, and nothing else
    for (int p = 7; p >= 1; p--) wr_plane(p, 0x0000);
    wr_plane(0, 0xFFFF);
    ck24("BPLCON0 bit 4 is the fourth BPU bit", pixel24(), 0xFF0000);

    // ---- HAM8 -----------------------------------------------------------------
    //
    // The instruction is the other way up from HAM6: the code is the
    // index's bottom two bits and the value its top six.
    printf("\nHAM8\n");
    reset_chip();
    set_bank(0);
    for (int n = 0; n < 32; n++) wr_color(n, (uint16_t)(n * 0x111));
    wr(A_BPLCON2, 0x0004);
    // Eight planes and HOMOD.
    wr(A_BPLCON0, (uint16_t)(((8 & 7) << 12) | ((8 >> 3) << 4) | 0x0800));
    line_start();                        // clears the hold register
    // Code 00 with value 1: the palette entry at index 1.
    for (int p = 7; p >= 1; p--) wr_plane(p, (((1 << 2) & (1 << p)) ? 0xFFFF : 0));
    wr_plane(0, 0x0000);
    ck24("code 00 takes a colour from the first 64 registers",
         pixel24(), 0x111111);
    // Code 01 with value $3F: hold red and green, replace blue's top
    // six bits. The hold register is the previous pixel, $111111.
    for (int p = 7; p >= 1; p--) wr_plane(p, 0xFFFF);
    wr_plane(0, 0xFFFF);                 // index $FF: value $3F, code 11
    // ...that is code 11, green. Blue first, with index $FD.
    for (int p = 7; p >= 1; p--) wr_plane(p, (((0xFD) & (1 << p)) ? 0xFFFF : 0));
    wr_plane(0, (0xFD & 1) ? 0xFFFF : 0);
    ck24("code 01 replaces blue's top six bits and holds the rest",
         pixel24(), 0x1111FD);
    // ...where $FD's top six bits are $3F, so blue becomes $FD: the
    // six bits in the top and the previous pixel's bottom two.

    // ---- BPLAM ----------------------------------------------------------------
    //
    // XORed into the bitplane index on its way out, which is how a
    // whole screen's colours move without rewriting the palette.
    printf("\nBPLAM moves a screen's colours\n");
    reset_chip();
    set_bank(0);
    wr_color(1, 0x0F00);                 // index 1: red
    set_bank(1);
    wr_color(1, 0x000F);                 // index 33: blue
    wr(A_BPLCON4, 0x0000);
    show_index(1);
    ck24("with BPLAM zero, index 1 is index 1", pixel24(), 0xFF0000);
    wr(A_BPLCON4, 0x2000);               // BPLAM = $20
    ck24("with BPLAM $20, index 1 becomes index 33", pixel24(), 0x0000FF);
    wr(A_BPLCON4, 0x0000);
    ck24("and back again", pixel24(), 0xFF0000);
    // XOR, not addition. With index 1 and BPLAM $20 the two agree --
    // which is why this check uses index 33, where XOR gives 1 and
    // addition gives 65.
    show_index(33);
    wr(A_BPLCON4, 0x2000);
    ck24("BPLAM is XORed, so index 33 becomes index 1", pixel24(), 0xFF0000);
    // Index 0 is a playfield index like any other: inside the window
    // BPLAM moves it too, and only the border stays COLOR00.
    set_bank(0);
    wr_color(0, 0x0444);
    set_bank(1);
    wr_color(0, 0x0F0F);                 // index 32: magenta
    show_index(0);
    wr(A_BPLCON4, 0x2000);
    ck24("and index 0 inside the window becomes index 32", pixel24(), 0xFF00FF);
    top->window = 0; top->eval();
    ck24("while the border stays COLOR00", pixel24(), 0x444444);
    top->window = 1; top->eval();

    // It must NOT move a sprite's colours: a sprite is not part of the
    // playfield whose colours are being moved.
    reset_chip();
    set_bank(0);
    wr_color(17, 0x0F0F);                // sprite pair 0's first colour
    set_bank(1);
    wr_color(17, 0x00F0);                // index 49, if BPLAM applied
    wr(A_BPLCON2, 0x0024);               // PF1P = PF2P = 4: sprites in front
    wr(A_BPLCON0, (uint16_t)(((8 & 7) << 12) | ((8 >> 3) << 4)));
    // BPLAM is BPLCON4's HIGH byte and the sprites' palette offsets are
    // its low one, so a write has to carry both: $2011 is BPLAM $20
    // with the sprites left where they were. Writing $2000 moves the
    // sprites to colours 0..15 as well, which is a real thing software
    // must not do by accident -- and is checked below.
    wr(A_BPLCON4, 0x2011);
    // SPR0POS $20 is HSTART lores pixel $40, and `hpos` is in COLOUR
    // CLOCKS -- two lores pixels each -- so the beam is at $20. See the
    // comparison in denise_sprites.sv.
    top->hpos = 0x020; top->eval();
    wrb(0x110, 0x0000);                  // BPL1DAT: the line shows nothing before one
    wrb(0x140, (0x040 - SPR_HDELAY) >> 1);                  // SPR0POS
    wrb(0x142, (0x040 - SPR_HDELAY) & 1);                  // SPR0CTL
    wrb(0x144, 0xFFFF);                  // SPR0DATA: arms it
    wrb(0x146, 0x0000);
    ck24("BPLAM does not move a sprite's colours", pixel24(), 0xFF00FF);

    // ---- the sprites' palette offsets ----------------------------------------
    //
    // ESPRM and OSPRM are the HIGH NIBBLE of a sprite's colour index,
    // so AGA's sprites can use any block of sixteen colours instead of
    // 16..31. A value of 1 IS 16..31, which is why BPLCON4 resets to
    // $0011 and why every part before AGA behaves as though it were.
    printf("\nthe sprites' palette offsets\n");
    set_bank(0);
    wr_color(1, 0x00F0);                 // colour 1: green
    wr(A_BPLCON4, 0x2000);               // BPLAM $20, ESPRM/OSPRM = 0
    ck24("with the offsets at zero the sprite uses colours 0..15",
         pixel24(), 0x00FF00);
    set_bank(0);
    wr_color(17, 0x0F0F);
    wr(A_BPLCON4, 0x0011);               // back to 16..31
    ck24("and at one it is back in 16..31", pixel24(), 0xFF00FF);
    // Any block: offset 5 puts the sprite at colour 81.
    set_bank(2);
    wr_color(81 & 31, 0x000F);           // index 81 is bank 2, register 17
    wr(A_BPLCON4, 0x0055);
    ck24("an offset of 5 puts it at colour 81", pixel24(), 0x0000FF);

    // The EVEN and ODD sprites of a pair have their own offsets, which
    // is the point of there being two nibbles. Sprite 0 is the even one
    // of pair 0, so ESPRM is the one it uses.
    set_bank(0);
    wr_color(17, 0x0F00);                // red at 16+1
    wr_color(1, 0x00F0);                 // green at 0+1
    wr(A_BPLCON4, 0x0010);               // ESPRM = 1, OSPRM = 0
    ck24("an even sprite takes ESPRM", pixel24(), 0xFF0000);
    wr(A_BPLCON4, 0x0001);               // ESPRM = 0, OSPRM = 1
    ck24("...and not OSPRM", pixel24(), 0x00FF00);

    // ---- SPRES ----------------------------------------------------------------
    //
    // The sprite resolution, reported for the clock generator in the
    // same way as SHRES: what a sprite's pixel rate is cannot be
    // decided inside a chip that takes its pixel rate from outside.
    printf("\nSPRES is reported\n");
    ckx("SPRES is zero to start with", top->spres, 0);
    wr(A_BPLCON3, 0x00C0);               // SPRES = 3
    ckx("BPLCON3 bits 7..6 are the sprite resolution", top->spres, 3);
    wr(A_BPLCON3, 0x0040);
    ckx("and it follows the register", top->spres, 1);
    wr(A_BPLCON3, 0x0000);
    ckx("back to zero", top->spres, 0);

    // ---- PF2OF ----------------------------------------------------------------
    //
    // Where playfield 2's colours start in a dual-playfield screen. On
    // OCS that is fixed at 8; here it is chosen.
    printf("\nPF2OF: where playfield 2's colours start\n");
    reset_chip();
    set_bank(0);
    for (int n = 0; n < 32; n++) wr_color(n, (uint16_t)(0x0100 + n));
    wr(A_BPLCON2, 0x0044);               // dual playfield, PF2PRI, PF1P=4
    wr(A_BPLCON0, (uint16_t)(((8 & 7) << 12) | ((8 >> 3) << 4) | 0x0400));
    // Playfield 2 is the even planes: plane 2 set means PF2 = 1.
    for (int p = 7; p >= 2; p--) wr_plane(p, 0x0000);
    wr_plane(1, 0xFFFF);                 // plane 2
    wr_plane(0, 0x0000);
    wr(A_BPLCON3, 0x0C00);               // PF2OF = 3, which is 8
    ck16("PF2OF 3 puts playfield 2 at colour 9", pixel12(), 0x0109);
    wr(A_BPLCON3, 0x1000);               // PF2OF = 4, which is 16
    ck16("PF2OF 4 puts it at colour 17", pixel12(), 0x0111);
    wr(A_BPLCON3, 0x0000);               // PF2OF = 0, no offset
    ck16("PF2OF 0 puts it at colour 1", pixel12(), 0x0101);

    // The two extra planes belong to the two playfields like the rest:
    // plane 7 to playfield 1 and plane 8 to playfield 2, each as the
    // TOP bit of its four-bit index. Swap them and a dual-playfield
    // screen's two halves exchange their deepest colours.
    printf("\nthe extra planes join the right playfields\n");
    reset_chip();
    set_bank(0);
    for (int n = 0; n < 32; n++) wr_color(n, (uint16_t)(0x0100 + n));
    wr(A_BPLCON2, 0x0004);               // PF1 in front
    wr(A_BPLCON0, (uint16_t)(((8 & 7) << 12) | ((8 >> 3) << 4) | 0x0400));
    wr(A_BPLCON3, 0x0000);               // PF2OF = 0
    // Plane 7 only: playfield 1's top bit, so PF1 = 8.
    for (int p = 7; p >= 0; p--) wr_plane(p, (p == 6) ? 0xFFFF : 0x0000);
    wr_plane(0, 0x0000);
    ck16("plane 7 is playfield 1's top bit -- colour 8", pixel12(), 0x0108);
    // Plane 8 only: playfield 2's top bit. With PF2OF 0 and PF1 in
    // front but empty, playfield 2 shows colour 8 as well -- so the
    // offset is set to 16 to tell them apart.
    wr(A_BPLCON3, 0x1000);               // PF2OF = 4, which is 16
    for (int p = 7; p >= 0; p--) wr_plane(p, (p == 7) ? 0xFFFF : 0x0000);
    wr_plane(0, 0x0000);
    ck16("plane 8 is playfield 2's top bit -- colour 16 + 8",
         pixel12(), 0x0118);

    // ---- the wide fetch ------------------------------------------------------
    //
    // FMODE is where AGA's bandwidth comes from: Alice fetches 16, 32
    // or 64 bits of each plane per slot and writes them to BPLxDAT as
    // consecutive words, and Lisa assembles them into one shifter load.
    // So a load is 16, 32 or 64 pixels deep, and the FIRST word written
    // is the leftmost pixels -- which means a single-word fetch belongs
    // at the TOP of a 64-bit shifter and not the bottom.
    printf("\nFMODE: 16, 32 or 64 bits of each plane per fetch\n");
    reset_chip();
    set_bank(0);
    wr_color(0, 0x0000);
    wr_color(1, 0x0F00);                 // index 1: red
    wr(A_BPLCON2, 0x0004);
    wr(A_BPLCON0, 0x1000);               // ONE plane, so index = plane 1
    wrb(0x1FC, 0x0000);                  // FMODE 0: one word
    wr_plane(0, 0x8000);                 // one pixel set, at the left
    ck24("with FMODE 0 the first pixel is set", pixel24(), 0xFF0000);
    ck24("and the second is not", pixel24(), 0x000000);
    for (int i = 0; i < 14; i++) (void)pixel24();
    // ...and after sixteen pixels the shifter is empty: a single word
    // is sixteen pixels however wide the shifter is.
    wr_plane(0, 0x8000);
    ck24("a new word starts again at the left", pixel24(), 0xFF0000);

    // FMODE 3: four words, 64 pixels. The first word's top bit is the
    // first pixel and the fourth word's bottom bit is the 64th.
    reset_chip();
    set_bank(0);
    wr_color(0, 0x0000);
    wr_color(1, 0x0F00);
    wr(A_BPLCON2, 0x0004);
    wr(A_BPLCON0, 0x1000);
    wrb(0x1FC, 0x0003);                  // FMODE 3: four words
    // Four words for plane 1, in the order Alice writes them. Only the
    // LAST one loads the shifters, which is what has to be true: a load
    // on the first word would show three words of the previous fetch.
    wr_plane(0, 0x8000);                 // word 0: pixel 0 set
    wr_plane(0, 0x0000);                 // word 1
    wr_plane(0, 0x0001);                 // word 2: pixel 47 set
    wr_plane(0, 0x0000);                 // word 3
    ck24("pixel 0 of a 64-bit fetch is the first word's MSB",
         pixel24(), 0xFF0000);
    for (int i = 1; i < 47; i++) {
        uint32_t v = pixel24();
        if (v != 0x000000) {
            printf("       pixel %d was not blank: %06x\n", i, v);
            break;
        }
    }
    ck24("pixel 47 is the third word's LSB", pixel24(), 0xFF0000);
    for (int i = 48; i < 64; i++) (void)pixel24();
    // The fetch is 64 pixels long: a fifth word would be the next
    // fetch, and until it arrives there is nothing left to show.
    ck24("and the fetch is 64 pixels, not 16", pixel24(), 0x000000);

    // ---- a wide load is shown on a fetch boundary -----------------------------
    //
    // With FMODE 1..3 the real Lisa starts showing a load on a fixed grid
    // of the beam, one fetch unit apart, wherever in the unit the load
    // fell -- which is what graphics.library counts on for an AGA
    // Workbench (DDFSTRT $38, BPLCON1 0, window $81). The unit is what one
    // load covers: 64 lores pixels for a lores FMODE 3 fetch, 32 for a
    // hires one or a lores FMODE 1. FMODE 0 is shown at once, as it
    // always was.
    printf("\na wide load is shown on a fetch boundary\n");
    auto first_lit = [&](uint16_t bplcon0, uint16_t fmode, int load_hpos) {
        reset_chip();
        set_bank(0);
        wr_color(0, 0x0000);
        wr_color(1, 0x0F00);
        wr(A_BPLCON2, 0x0004);
        wr(A_BPLCON0, bplcon0);
        wrb(0x1FC, fmode);
        int words = (fmode & 3) == 3 ? 4 : (fmode & 3) ? 2 : 1;
        top->hpos = load_hpos / 2; top->eval();      // lores pixels -> colour clocks
        for (int w = 0; w < words; w++) wr_plane(0, w == 0 ? 0x8000 : 0x0000);
        // ...and the beam moves on while it is shown, as it does: a
        // colour clock is two lores pixels, four hires ones
        for (int i = 0; i < 200; i++) {
            if (pixel24() == 0xFF0000) return i;
            if ((i & ((bplcon0 & 0x8000) ? 3 : 1)) == 1) { top->hpos = (top->hpos + 1) & 0x1FF; top->eval(); }
        }
        return -1;
    };
    ckx("lores FMODE 3 loaded on the grid: shown at once",
        first_lit(0x1000, 0x0003, 0x100), 0);
    ckx("loaded 20 lores pixels into the unit: shown 44 later, on the next point",
        first_lit(0x1000, 0x0003, 0x100 + 20), 44);
    ckx("loaded 40 in: shown 24 later",
        first_lit(0x1000, 0x0003, 0x100 + 40), 24);
    // hires: the unit is 32 lores pixels, and the delay counts hires ones
    ckx("hires FMODE 3, 20 lores pixels in: 24 hires pixels later",
        first_lit(0x9000, 0x0003, 0x100 + 20), 24);
    ckx("lores FMODE 1: a 32-pixel unit, 20 in: 12 later",
        first_lit(0x1000, 0x0001, 0x100 + 20), 12);
    ckx("FMODE 0 is shown at once wherever it is loaded",
        first_lit(0x1000, 0x0000, 0x100 + 20), 0);
    // ...and BPLCON1 still adds to it
    reset_chip();
    wr(A_BPLCON1, 0x0003);
    {
        set_bank(0);
        wr_color(0, 0x0000);
        wr_color(1, 0x0F00);
        wr(A_BPLCON2, 0x0004);
        wr(A_BPLCON0, 0x1000);
        wrb(0x1FC, 0x0003);
        top->hpos = (0x100 + 40) / 2; top->eval();
        for (int w = 0; w < 4; w++) wr_plane(0, w == 0 ? 0x8000 : 0x0000);
        int i = 0;
        for (; i < 200; i++) if (pixel24() == 0xFF0000) break;
        ckx("with BPLCON1 3 on top: 27 later", i, 27);
    }
    // ...but MODULO THE UNIT: the scroll is the grid's phase (WinUAE
    // copies the load when the count masked to the unit equals BPLCON1),
    // not a delay added after it. Loaded 20 lores pixels into a 64-pixel
    // unit with a scroll of 32 (BPLCON1 bit 11): 44 + 32 = 76 is past
    // the next grid point, so it is shown 12 later, not 76. Banshee's
    // playfield sat a whole unit late without this.
    reset_chip();
    wr(A_BPLCON1, 0x0800);
    {
        set_bank(0);
        wr_color(0, 0x0000);
        wr_color(1, 0x0F00);
        wr(A_BPLCON2, 0x0004);
        wr(A_BPLCON0, 0x1000);
        wrb(0x1FC, 0x0003);
        top->hpos = (0x100 + 20) / 2; top->eval();
        for (int w = 0; w < 4; w++) wr_plane(0, w == 0 ? 0x8000 : 0x0000);
        int i = 0;
        for (; i < 200; i++) {
            if (pixel24() == 0xFF0000) break;
            if ((i & 1) == 1) { top->hpos = (top->hpos + 1) & 0x1FF; top->eval(); }
        }
        ckx("a 32-pixel scroll 20 into the unit: 12 later, modulo the unit", i, 12);
    }

    // ---- a load that arrives between two pixel strobes ----------------------
    //
    // A lores pixel is four master clocks and a load comes when BPL1DAT's
    // last word is written, which need not be on a strobe: in the A4000
    // build a lores FMODE 1 fetch's last word lands two clocks after one.
    // The shifter has shifted its 32 pixels out by then, and with no
    // delay to take the pixel from the scroller (BPLCON1 0, loaded on the
    // grid) those two clocks showed an empty shifter -- colour 0, one
    // hires pixel wide, every 32 lores pixels. Oscar's AGA title (eight
    // planes, dual playfield, DDFSTRT $28) had a black line every 64
    // hires pixels down the sky and holes in the logo. The pixel before
    // stays up until the load.
    printf("\na load between two pixel strobes leaves no gap\n");
    {
        reset_chip();
        set_bank(0);
        wr_color(0, 0x0000);
        wr_color(1, 0x0F00);
        wr(A_BPLCON2, 0x0004);
        wr(A_BPLCON0, 0x1000);
        wrb(0x1FC, 0x0001);                  // FMODE 1: two words, 32 pixels
        wr_plane(0, 0xFFFF); wr_plane(0, 0xFFFF);
        int dark = 0, lit = 0;
        // a lores line: one strobe every four clocks, the next load two
        // clocks after a strobe
        for (int u = 0; u < 3; u++) {
            for (int px = 0; px < 32; px++) {
                for (int c = 0; c < 3; c++) {
                    top->eval();
                    if (top->rgb24 == 0xFF0000) lit++; else dark++;
                    clk1();
                }
                if (pixel24() == 0xFF0000) lit++; else dark++;
            }
            top->eval();
            if (top->rgb24 == 0xFF0000) lit++; else dark++;
            clk1();
            wr_plane(0, 0xFFFF);
            if (top->rgb24 == 0xFF0000) lit++; else dark++;
            wr_plane(0, 0xFFFF);             // the load
            for (int c = 0; c < 1; c++) { top->eval(); if (top->rgb24 == 0xFF0000) lit++; else dark++; clk1(); }
        }
        ckx("three units of an all-ones plane: no clock shows colour 0", dark, 0);
        // ...and the hold does not outlive the data: with no load the
        // shifter runs out at the next strobe
        for (int c = 0; c < 3; c++) clk1();
        int after = 0;
        for (int px = 0; px < 34; px++) if (pixel24() != 0xFF0000) after++;
        ckx("then no further load: dark from the 33rd strobe", after, 2);
    }

    // ---- a wide load on a strobe is a load a clock earlier --------------------
    //
    // Agnus writes a fetch's words one a clock just after a strobe, so a
    // lores FMODE 3 fetch -- four 16-bit writes where the real Lisa's
    // 32-bit bus takes two -- lands its last word ON the next strobe,
    // and every FMODE 3 screen sat a lores pixel right of FMODE 0 and 1
    // (a real A4000 has them level: acct collide.fm3). Words at S..S+3
    // (the load between strobes) and at S+1..S+4 (the load on the strobe
    // at S+4) must show the same pixel at every strobe -- including the
    // new unit's first, on the load's own strobe.
    printf("\na wide load on a strobe is a load a clock earlier\n");
    {
        auto run = [&](bool on_strobe) {
            reset_chip();
            set_bank(0);
            wr_color(0, 0x0000);
            wr_color(1, 0x0F00);
            wr(A_BPLCON2, 0x0004);
            wr(A_BPLCON0, 0x1000);
            wrb(0x1FC, 0x0003);              // FMODE 3: four words, 64 pixels
            top->hpos = 0x80; top->eval();   // on the grid: no alignment delay
            static const uint16_t unit[4] = { 0xC000, 0x0000, 0x0000, 0x0001 };
            for (int w = 0; w < 4; w++) wr_plane(0, unit[w]);
            std::string seen;
            auto clock = [&](bool strobe, int word) {
                top->pix_en = strobe;
                if (word >= 0) { top->addr = 0x110 >> 1; top->we = 1; top->din = unit[word]; }
                top->eval();
                if (strobe) seen += top->rgb24 == 0xFF0000 ? '1' : '0';
                clk1();
                top->we = 0; top->addr = 0; top->pix_en = 0; top->eval();
            };
            for (int u = 0; u < 3; u++) {
                // 63 strobes of the unit, three quiet clocks before each
                for (int px = 0; px < 63; px++) {
                    for (int c = 0; c < 3; c++) clock(false, -1);
                    clock(true, -1);
                }
                // the 64th strobe S and the next load around it
                if (on_strobe) {
                    clock(true, -1);         // S
                    clock(false, 0); clock(false, 1); clock(false, 2);
                    clock(true, 3);          // S+4: the last word and a strobe
                } else {
                    clock(true, 0);          // S, with the first word
                    clock(false, 1); clock(false, 2); clock(false, 3);
                    clock(true, -1);         // S+4
                }
            }
            for (int px = 0; px < 8; px++) {
                for (int c = 0; c < 3; c++) clock(false, -1);
                clock(true, -1);
            }
            return seen;
        };
        std::string a = run(false), b = run(true);
        if (a != b) printf("       between: %s\n       on:      %s\n", a.c_str(), b.c_str());
        ck("a load on a strobe shows what a load a clock before it does", a == b);
        ck("and the unit's first pixels are shown", a.find("11") != std::string::npos);
    }

    // ...AND ON A SUPER-HIRES SCREEN EVERY CLOCK IS A STROBE, so even a
    // one-word load lands on one: the playfield sat a super-hires pixel
    // late (a real A4000's sprite at $0D8 meets pixel 400 and not 399).
    printf("\na super-hires load on a strobe is a load a clock earlier\n");
    {
        auto run = [&](bool on_strobe) {
            reset_chip();
            set_bank(0);
            wr_color(0, 0x0000);
            wr_color(1, 0x0F00);
            wr(A_BPLCON2, 0x0004);
            wr(A_BPLCON0, 0x1040);           // super-hires, one plane
            wrb(0x1FC, 0x0000);              // FMODE 0: one word, 16 pixels
            top->hpos = 0x80; top->eval();
            const uint16_t word = 0xC001;
            wr_plane(0, word);
            std::string seen;
            auto clock = [&](bool strobe, bool write) {
                top->pix_en = strobe;
                if (write) { top->addr = 0x110 >> 1; top->we = 1; top->din = word; }
                top->eval();
                if (strobe) seen += top->rgb24 == 0xFF0000 ? '1' : '0';
                clk1();
                top->we = 0; top->addr = 0; top->pix_en = 0; top->eval();
            };
            for (int u = 0; u < 3; u++) {
                for (int px = 0; px < 15; px++) clock(true, false);
                if (on_strobe) { clock(false, false); clock(true, true); }
                else           { clock(false, true);  clock(true, false); }
            }
            for (int px = 0; px < 8; px++) clock(true, false);
            return seen;
        };
        std::string a = run(false), b = run(true);
        if (a != b) printf("       between: %s\n       on:      %s\n", a.c_str(), b.c_str());
        ck("a super-hires load on a strobe shows what one a clock before does", a == b);
    }

    // ...AND A SUPER-HIRES WIDE UNIT STARTS ON ITS FIRST WORD. The grid a
    // wide load is shown on is in colour clocks and BPLCON1 0 is no
    // delay, so a unit's pixel 0 is on a lores boundary and pixel 4n on
    // lores pixel n: a real A4000 shows super-hires FMODE 3 pixel 400 on
    // the sprite's $0E4 and 399 on $0E3 (acct collide.shres.fm3.first400).
    // Its four words come one a clock and every clock is a pixel, so a
    // unit loaded on the fourth sat three super-hires pixels late. With
    // the first word on the grid, the unit's 64 pixels must come out from
    // that clock on, in order, every unit.
    printf("\na super-hires wide unit starts on its first word\n");
    {
        static const uint16_t unit[4] = { 0xC000, 0x8001, 0x0180, 0x0003 };
        auto run = [&](uint16_t fmode, int words, bool wide32 = false) {
            reset_chip();
            set_bank(0);
            wr_color(0, 0x0000);
            wr_color(1, 0x0F00);
            wr(A_BPLCON2, 0x0004);
            wr(A_BPLCON0, 0x1040);           // super-hires, one plane
            wrb(0x1FC, fmode);
            top->hpos = 0x80; top->eval();   // on the grid: no alignment delay
            // a blank unit first: the playfield is shown from the line's
            // first BPL1DAT write on, which is not what this is about
            for (int w = 0; w < words; w++) wr_plane(0, 0x0000);
            // on Lisa's 32-bit bus (WIDE) two words a write
            top->wide = wide32;
            int writes = wide32 ? words / 2 : words;
            std::string seen;
            for (int u = 0; u < 3; u++)
                for (int c = 0; c < 16 * words; c++) {
                    top->pix_en = 1;
                    if (c < writes) {
                        top->addr = 0x110 >> 1; top->we = 1;
                        if (wide32) { top->din_hi = unit[2 * c]; top->din = unit[2 * c + 1]; }
                        else top->din = unit[c];
                    }
                    top->eval();
                    seen += top->rgb24 == 0xFF0000 ? '1' : '0';
                    clk1();
                    top->we = 0; top->addr = 0; top->pix_en = 0; top->eval();
                }
            return seen;
        };
        auto want = [&](int words) {
            std::string w;
            for (int i = 0; i < 16 * words; i++)
                w += (unit[i / 16] >> (15 - i % 16)) & 1 ? '1' : '0';
            return w + w + w;
        };
        std::string a = run(0x0003, 4), b = run(0x0001, 2);
        if (a != want(4)) printf("       got:  %s\n       want: %s\n", a.c_str(), want(4).c_str());
        ck("FMODE 3: every unit's pixel 0 on its first word's clock, the rest in order",
           a == want(4));
        if (b != want(2)) printf("       got:  %s\n       want: %s\n", b.c_str(), want(2).c_str());
        ck("FMODE 1: the same with two words", b == want(2));
        std::string c = run(0x0003, 4, true);
        top->wide = 0;
        if (c != want(4)) printf("       got:  %s\n       want: %s\n", c.c_str(), want(4).c_str());
        ck("FMODE 3 over the 32-bit bus: two writes, the same pixels", c == want(4));
    }

    // ...AND SO DOES A HIRES ONE. A hires pixel is two clocks, and a
    // four-word unit written a word a clock lands its last word three
    // clocks after its first: loaded on the last, the unit sat a hires
    // pixel late against the sprites -- a real A4000 has plane 1's first
    // solid byte of a hires FMODE 3 screen under the same four sprite
    // positions as at FMODE 0 and 1 (acct lisa.hires8.fm3.lane0, and
    // lisa.hires*.phase: a lores pixel covers hires pixels 2k and 2k+1 at
    // every FMODE). With the unit loaded on its first word, its pixels
    // come out from the strobe that follows it whatever clock the words
    // land on.
    printf("\na hires wide unit starts on its first word\n");
    {
        static const uint16_t unit[4] = { 0xC000, 0x8001, 0x0180, 0x0003 };
        auto run = [&](uint16_t fmode, int words, int first, bool wide32) {
            reset_chip();
            set_bank(0);
            wr_color(0, 0x0000);
            wr_color(1, 0x0F00);
            wr(A_BPLCON2, 0x0004);
            wr(A_BPLCON0, 0x9000);           // hires, one plane
            wrb(0x1FC, fmode);
            top->hpos = 0x80; top->eval();   // on the grid: no alignment delay
            for (int w = 0; w < words; w++) wr_plane(0, 0x0000);
            top->wide = wide32;
            int writes = wide32 ? words / 2 : words;
            std::string seen;
            for (int u = 0; u < 3; u++)
                for (int c = 0; c < 32 * words; c++) {
                    bool strobe = !(c & 1);      // a hires pixel is two clocks
                    top->pix_en = strobe;
                    if (c >= first && c < first + writes) {
                        int k = c - first;
                        top->addr = 0x110 >> 1; top->we = 1;
                        if (wide32) { top->din_hi = unit[2 * k]; top->din = unit[2 * k + 1]; }
                        else top->din = unit[k];
                    }
                    top->eval();
                    if (strobe) seen += top->rgb24 == 0xFF0000 ? '1' : '0';
                    clk1();
                    top->we = 0; top->addr = 0; top->pix_en = 0; top->eval();
                }
            top->wide = 0;
            return seen;
        };
        auto want = [&](int words) {
            std::string w;
            for (int i = 0; i < 16 * words; i++)
                w += (unit[i / 16] >> (15 - i % 16)) & 1 ? '1' : '0';
            return w + w + w;
        };
        // First word on a strobe's clock (0), or the clock after it (1),
        // when the strobe before has nothing of the unit to show: the
        // pixels are the same, one strobe later.
        auto shown = [&](std::string a, int first) {
            std::string w = want(4);
            if (first) { a = a.substr(1); w = w.substr(0, w.size() - 1); }
            if (a != w) printf("       got:  %s\n       want: %s\n", a.c_str(), w.c_str());
            return a == w;
        };
        for (int first = 0; first < 2; first++) {
            char w[96];
            snprintf(w, sizeof w, "hires FMODE 3, four words from clock %d: pixel 0 on the first word's strobe", first);
            ck(w, shown(run(0x0003, 4, first, false), first));
            snprintf(w, sizeof w, "hires FMODE 3 over the 32-bit bus, from clock %d: the same pixels", first);
            ck(w, shown(run(0x0003, 4, first, true), first));
        }
        std::string b = run(0x0001, 2, 0, false);
        if (b != want(2)) printf("       got:  %s\n       want: %s\n", b.c_str(), want(2).c_str());
        ck("hires FMODE 1: the same with two words", b == want(2));
    }

    // ---- a hires window opens on a lores pixel ------------------------------
    //
    // DIWSTRT is in lores pixels, and on a hires screen the odd edge $81 is
    // the second half of a colour clock: two hires pixels of border, then
    // the window. With the beam stepping a master clock after the colour
    // clock (the A4000 build's timing; see "a sprite is busy for exactly
    // as long as its data" below) the window's lores enable has to count
    // the clock's own pixels and not step on the clock hpos changes, or
    // the edge falls between two hires pixels of one lores pixel.
    printf("\na hires window opens on a lores pixel\n");
    {
        reset_chip();
        set_bank(0);
        wr_color(0, 0x0000);
        wr_color(1, 0x0F00);
        wr(A_BPLCON2, 0x0004);
        wr(A_BPLCON0, 0x9000);               // hires, one plane
        wrb(0x08E, 0x2C81);
        wrb(0x090, 0x2CC1);
        std::string seen;
        for (int h = 0x3E; h <= 0x42; h++) {
            top->hpos = h; top->eval();
            wr_plane(0, 0xFFFF);             // a clock with no pixel: the new hpos
            for (int i = 0; i < 4; i++) seen += pixel24() == 0xFF0000 ? '1' : '0';
        }
        // Agnus's window is held open here, so the only border is the one
        // Denise decides at the edge: lores pixel $80, two hires pixels.
        size_t z = seen.find('0');
        size_t run = z == std::string::npos ? 0 : seen.find('1', z) - z;
        printf("       %s\n", seen.c_str());
        ck("the border before $81 is one lores pixel: two hires pixels", run == 2);
        ck("and starts on a lores pixel, an even hires pixel", z != std::string::npos && z % 2 == 0);
    }

    // ---- AGA's eight-bit scroll -------------------------------------------
    //
    // BPLCON1's fields are eight bits on Lisa, in super-hires pixels: PF1H
    // is {bits 11..10, 3..0, 9..8}. Bit 10 alone is 64 super-hires pixels,
    // sixteen lores ones; bit 9 is two, one hires pixel.
    printf("\nAGA's eight-bit scroll\n");
    auto scrolled = [&](uint16_t bplcon0, uint16_t bplcon1) {
        reset_chip();
        set_bank(0);
        wr_color(0, 0x0000);
        wr_color(1, 0x0F00);
        wr(A_BPLCON2, 0x0004);
        wr(A_BPLCON0, bplcon0);
        wr(A_BPLCON1, bplcon1);
        wrb(0x1FC, 0x0000);
        wr_plane(0, 0x8000);
        for (int i = 0; i < 200; i++) if (pixel24() == 0xFF0000) return i;
        return -1;
    };
    ckx("lores, PF1H bit 6 (BPLCON1 bit 10): sixteen pixels later",
        scrolled(0x1000, 0x0400), 16);
    ckx("lores, PF1H bits 7 and 6 with the old field at 3: 51 later",
        scrolled(0x1000, 0x0C03), 51);
    ckx("hires, PF1H bit 1 (BPLCON1 bit 9): one hires pixel",
        scrolled(0x9000, 0x0200), 1);
    ckx("hires, PF1H bit 0 is finer than a hires pixel: nothing",
        scrolled(0x9000, 0x0100), 0);
    ckx("the PF2 field does not move plane 1",
        scrolled(0x1000, 0xC0F0), 0);

    // ---- the 32-bit data bus -----------------------------------------------
    //
    // Lisa's data bus is D0-D31 (the A4000 Rev B schematic's sheet 10),
    // so AGA's wide fetch is a wider PATH and not only more cycles per
    // slot: a 64-bit fetch is TWO writes to BPLxDAT on the real part
    // where a 16-bit bus needs four. `wide` is pin 11, WIDE.
    //
    // The check is an EQUIVALENCE: the same 64 pixels, fetched both
    // ways, must come out identically. That is stronger than checking
    // the wide path alone, because it pins the half-order -- the high
    // half of a long word is the EARLIER sixteen pixels, as the 68000
    // sees memory -- and a swap would still produce 64 plausible
    // pixels.
    printf("\nthe 32-bit bus: two writes where sixteen bits needs four\n");

    auto fetch64 = [&](bool wide, uint16_t w0, uint16_t w1,
                       uint16_t w2, uint16_t w3) {
        reset_chip();
        set_bank(0);
        wr_color(0, 0x0000);
        wr_color(1, 0x0F00);
        wr(A_BPLCON2, 0x0004);
        wr(A_BPLCON0, 0x1000);               // one plane
        wrb(0x1FC, 0x0003);                  // FMODE 3: 64 bits
        top->wide = wide ? 1 : 0; top->eval();
        if (wide) {
            // Two long words: the high half is the earlier pixels.
            top->din_hi = w0; wr_plane(0, w1);
            top->din_hi = w2; wr_plane(0, w3);
            top->din_hi = 0; top->eval();
        } else {
            wr_plane(0, w0); wr_plane(0, w1);
            wr_plane(0, w2); wr_plane(0, w3);
        }
        std::vector<uint32_t> px;
        for (int i = 0; i < 64; i++) px.push_back(pixel24());
        top->wide = 0; top->eval();
        return px;
    };

    auto narrow = fetch64(false, 0x8001, 0x4002, 0x2004, 0x1008);
    auto wide   = fetch64(true,  0x8001, 0x4002, 0x2004, 0x1008);
    int differ = 0, lit = 0;
    for (int i = 0; i < 64; i++) {
        if (narrow[i] != wide[i]) differ++;
        if (narrow[i] != 0) lit++;
    }
    printf("       %d of 64 pixels lit, %d differ between the two buses\n",
           lit, differ);
    ck("the pattern has pixels in it at all", lit == 8);
    ck("and 32 bits at a time gives exactly the same 64 pixels",
       differ == 0);

    // ...and the halves are not interchangeable: swapping them changes
    // the picture, which is what makes the equivalence above a real
    // check rather than a tautology.
    auto swapped = fetch64(true, 0x4002, 0x8001, 0x1008, 0x2004);
    int swap_differ = 0;
    for (int i = 0; i < 64; i++) if (narrow[i] != swapped[i]) swap_differ++;
    printf("       with the halves swapped, %d pixels differ\n", swap_differ);
    ck("swapping the halves of each long word changes the picture",
       swap_differ > 0);

    // FMODE 1 and 2 are both 32-bit as far as the bitplanes go.
    reset_chip();
    set_bank(0);
    wr_color(0, 0x0000);
    wr_color(1, 0x0F00);
    wr(A_BPLCON2, 0x0004);
    wr(A_BPLCON0, 0x1000);
    wrb(0x1FC, 0x0001);
    wr_plane(0, 0x0000);                 // word 0: blank
    wr_plane(0, 0x0001);                 // word 1: pixel 31 set
    for (int i = 0; i < 31; i++) (void)pixel24();
    ck24("FMODE 1 is a 32-bit fetch, so pixel 31 is the second word",
         pixel24(), 0xFF0000);

    // All eight planes, four words each, in Alice's order: plane 8
    // first and plane 1 last, four words apiece. Only the last word of
    // PLANE 1 may load the shifters.
    reset_chip();
    set_bank(0);
    for (int n = 0; n < 32; n++) wr_color(n, (uint16_t)(0x0100 + n));
    wr(A_BPLCON2, 0x0004);
    wr(A_BPLCON0, (uint16_t)(((8 & 7) << 12) | ((8 >> 3) << 4)));
    wrb(0x1FC, 0x0003);
    for (int pl = 7; pl >= 0; pl--)
        for (int w = 0; w < 4; w++)
            wr_plane(pl, (w == 0 && pl == 0) ? 0x8000 : 0x0000);
    ck16("eight planes of four words give index 1 at the first pixel",
         pixel12(), 0x0101);
    ck16("and nothing at the second", pixel12(), 0x0100);

    // ---- a slipped word count is framed again by the line ---------------------
    //
    // Nothing in a BPLxDAT write says which word of a unit it is, so one
    // stray plane-1 write used to put every later load on the wrong word
    // for good: Worms Director's Cut's AGA title (hires, eight planes,
    // FMODE 3, four 16-bit writes a unit) showed plane 1 two words late on
    // every row. The count restarts with the line and with a write to
    // FMODE. Each plane gets its own non-flat pattern, so a plane shown a
    // word out of place cannot agree by accident.
    printf("\nA stray plane-1 write: the next line is whole again\n");
    {
        auto pat = [](int pl, int w) {
            return (uint16_t)((0x9E37u * (unsigned)(pl * 4 + w + 1))
                              ^ (0x1111u * (unsigned)pl) ^ 0x5A00u);
        };
        auto slip_then_unit = [&](bool by_line) {
            reset_chip();
            // Index i in bank i>>5: red is its high nibble, green its low.
            for (int i = 0; i < 256; i++) {
                set_bank(i >> 5);
                wr_color(i, (uint16_t)(((i >> 4) << 8) | ((i & 15) << 4)));
            }
            set_bank(0);
            wr(A_BPLCON2, 0x0024);
            wr(A_BPLCON0, 0x8010);       // hires, eight planes
            wrb(0x1FC, 0x0003);          // FMODE 3: four words a unit
            wr_plane(0, 0x1234);         // the stray word
            if (by_line) line_start();
            else wrb(0x1FC, 0x0003);     // FMODE written again
            for (int pl = 7; pl >= 0; pl--)
                for (int w = 0; w < 4; w++)
                    wr_plane(pl, pat(pl, w));
            int bad[8] = {0};
            for (int x = 0; x < 64; x++) {
                uint32_t c = pixel24();
                int got = (int)(((c >> 20) & 15) << 4 | ((c >> 12) & 15));
                int want = 0;
                for (int pl = 0; pl < 8; pl++)
                    if (pat(pl, x >> 4) & (0x8000 >> (x & 15))) want |= 1 << pl;
                for (int pl = 0; pl < 8; pl++)
                    if ((got ^ want) & (1 << pl)) bad[pl]++;
            }
            int total = 0;
            for (int pl = 0; pl < 8; pl++) {
                if (bad[pl]) printf("       plane %d: %d of 64 pixels wrong\n",
                                    pl + 1, bad[pl]);
                total += bad[pl];
            }
            return total;
        };
        ckx("after a stray word, line_start: all 64 pixels of 8 planes right",
            slip_then_unit(true), 0);
        ckx("after a stray word, an FMODE write: all 64 pixels right",
            slip_then_unit(false), 0);
    }

    // ---- CLXCON2: collisions over eight planes --------------------------------
    //
    // CLXCON has six enable bits and six match bits and no room for
    // more, so AGA's two extra planes got a register of their own at
    // $10E: bits 7..6 are ENBP8 and ENBP7 and bits 1..0 are MVBP8 and
    // MVBP7.
    //
    // AND A WRITE TO CLXCON CLEARS IT, the same compatibility trick
    // DIWHIGH uses -- software written before AGA sets CLXCON and gets
    // what it expects, whatever the program before it left in CLXCON2.
    printf("\nCLXCON2: collisions over eight planes\n");
    reset_chip();
    wr(A_BPLCON0, (uint16_t)(((8 & 7) << 12) | ((8 >> 3) << 4)));
    // Plane 7 (bit 6) set, everything else clear. Enable planes 7 and 8
    // with match values 1 and 0 -- which is what is on the screen -- and
    // enable nothing else.
    wr(0x098 >> 1, 0x0000);              // CLXCON: no planes enabled
    wr(0x10E >> 1, 0x00C1);              // CLXCON2: ENBP7|ENBP8, MVBP7=1
    for (int p = 7; p >= 1; p--) wr_plane(p, (p == 6) ? 0xFFFF : 0x0000);
    wr_plane(0, 0x0000);
    (void)rd(0x00E >> 1);                // clear CLXDAT
    (void)pixel24();
    uint16_t clx = rd(0x00E >> 1);
    ck("planes 7 and 8 take part in collisions", (clx & 1) != 0);

    // The match value matters: asking for plane 7 to be 0 when it is 1
    // is not a match.
    reset_chip();
    wr(A_BPLCON0, (uint16_t)(((8 & 7) << 12) | ((8 >> 3) << 4)));
    wr(0x098 >> 1, 0x0000);
    wr(0x10E >> 1, 0x00C0);              // MVBP7 = 0, and the plane is 1
    for (int p = 7; p >= 1; p--) wr_plane(p, (p == 6) ? 0xFFFF : 0x0000);
    wr_plane(0, 0x0000);
    (void)rd(0x00E >> 1);
    (void)pixel24();
    clx = rd(0x00E >> 1);
    ck("and a mismatched plane 7 blocks the collision", (clx & 1) == 0);

    // Writing CLXCON afterwards clears CLXCON2, so the two extra planes
    // stop taking part -- which is how a program that knows nothing
    // about CLXCON2 is unaffected by one that does.
    wr(0x098 >> 1, 0x0000);              // the old way: no planes enabled
    (void)rd(0x00E >> 1);
    (void)pixel24();
    clx = rd(0x00E >> 1);
    ck("writing CLXCON clears CLXCON2, so nothing is required of them",
       (clx & 1) != 0);

    // WHICH PLAYFIELD each extra plane belongs to: plane 7 is odd and
    // plane 8 is even, like every plane before them. Checked with one
    // of them MATCHING and the other NOT, and against a sprite -- so
    // the odd-plane and even-plane collision bits say which is which.
    // With both planes matching, swapping them changes nothing, which
    // is why the check above cannot see it.
    //
    // IN DUAL PLAYFIELD MODE, and that is not a detail: in SINGLE
    // playfield mode the odd-plane match additionally requires the
    // even-plane match -- the undocumented behaviour the game Rotor
    // needs, see denise8362.md -- so a deliberately mismatched even
    // plane would suppress the odd match too and there would be no
    // collision to look at.
    reset_chip();
    wr(A_BPLCON0, (uint16_t)(((8 & 7) << 12) | ((8 >> 3) << 4) | 0x0400));
    set_bank(0);
    wr_color(17, 0x0F0F);                // so a visible sprite is obvious
    wr(A_BPLCON2, 0x0024);               // PF1P = PF2P = 4: the sprite in front
    wr(0x098 >> 1, 0x0000);              // CLXCON: no planes required
    // Both extra planes enabled and both asked to be 1; plane 7 IS and
    // plane 8 is not, so the odd playfield matches and the even one
    // does not.
    wr(0x10E >> 1, 0x00C3);              // ENBP7|ENBP8, MVBP7=1, MVBP8=1
    for (int p = 7; p >= 1; p--) wr_plane(p, (p == 6) ? 0xFFFF : 0x0000);
    wr_plane(0, 0x0000);
    // The sprite LAST: it is armed for sixteen pixels from the moment
    // the beam reaches it, and every register write in between is a
    // clock. Arming it first and then setting up eight bitplanes is
    // fine for the pixels but makes the test harder to read than it
    // needs to be.
    top->hpos = 0x020; top->eval();
    wrb(0x110, 0x0000);                  // BPL1DAT: the line shows nothing before one
    wrb(0x140, (0x040 - SPR_HDELAY) >> 1);                  // SPR0POS
    wrb(0x142, (0x040 - SPR_HDELAY) & 1);                  // SPR0CTL
    wrb(0x144, 0xFFFF);                  // SPR0DATA: arms sprite 0
    wrb(0x146, 0x0000);
    (void)rd(0x00E >> 1);
    uint32_t spr_px = pixel24();
    clx = rd(0x00E >> 1);
    printf("       the sprite pixel was %06x, CLXDAT = %04x\n",
           spr_px, clx);
    ck("plane 7 is an ODD plane: it collides with the sprite",
       (clx & 0x0002) != 0);
    ck("and plane 8 is an EVEN one, which does not match here",
       (clx & 0x0020) == 0);

    // ---- the ECS features are still here --------------------------------------
    printf("\nLisa is a Super Denise too\n");
    reset_chip();
    set_bank(0);
    wr_color(0, 0x0123);
    wr_color(1, 0x0456);
    wr(A_BPLCON2, 0x0004);
    wr(A_BPLCON0, 0x1000 | ECSENA);
    wr_plane(0, 0xFFFF);
    wr(A_BPLCON3, 1 << 5);               // BRDRBLNK, with ECSENA set
    top->window = 0; top->eval();
    ck("BRDRBLNK still blanks the border", top->blank == 1);
    top->window = 1; top->ext_blank = 0; top->eval();
    ck("and not inside the window", top->blank == 0);
    wr(A_BPLCON0, 0x1000 | ECSENA | (1 << 6));
    ck("SHRES is still reported", top->shres == 1);

    // ---- the WIDE SPRITE FETCH -----------------------------------------------
    //
    // FMODE bits 3..2 widen a SPRITE's data fetch the way bits 1..0
    // widen a bitplane's. An AGA sprite is still sixteen sprite-pixels
    // wide, but at the super-hires rate each one is a quarter the
    // width -- so covering the same screen distance takes four times
    // the data, and Alice sends it as successive writes to the same
    // register. This is the build where the width is observable at all:
    // the shifters are 64 bits only when AGA is set, and on a 16-bit
    // build FMODE does nothing (which tb_denise_sprites.cpp checks).
    //
    // Counted in PIXELS SHOWN, because that is the only thing that can
    // tell the widths apart.
    printf("\nthe WIDE SPRITE FETCH\n");
    {
        auto sprite_pixels = [&](uint16_t fmode, int words) {
            reset_chip();
            set_bank(0);
            wr_color(0, 0x0000);             // background: black
            wr_color(17, 0x0F00);            // the sprite: red
            wr(A_BPLCON4, 0x0011);           // ESPRM/OSPRM at their reset value
            wr(A_BPLCON2, 0x0024);           // PF1P = PF2P = 4: sprites in front
            wr(A_BPLCON0, 0x0000);           // no bitplanes at all
            wrb(0x1FC, fmode);
            top->hpos = 0x1FF; top->eval();  // nowhere near HSTART yet
            wrb(0x110, 0x0000);                  // BPL1DAT: the line shows nothing before one
            wrb(0x140, (0x040 - SPR_HDELAY) >> 1);              // SPR0POS: HSTART $040
            wrb(0x142, (0x040 - SPR_HDELAY) & 1);              // SPR0CTL: disarm, and HSTART bit 0
            // The fetch: `words` writes to each half, DATA last so the
            // arming write is the last thing that happens.
            for (int w = 0; w < words; w++) {
                wrb(0x146, 0x0000);          // SPR0DATB: the high plane, clear
                wrb(0x144, 0xFFFF);          // SPR0DATA: every pixel visible
            }
            top->hpos = 0x020; top->eval();
            clk1();                          // the beam arrives
            top->hpos = 0x1FF; top->eval();  // and moves on, so it cannot retrigger
            int on = 0;
            while (on < 200 && pixel24() == 0xFF0000) on++;
            return on;
        };
        ckx("FMODE 0: one word, sixteen pixels",
            sprite_pixels(0x0000, 1), 16);
        ckx("FMODE $4: two words, thirty-two",
            sprite_pixels(0x0004, 2), 32);
        ckx("FMODE $8 is two words as well",
            sprite_pixels(0x0008, 2), 32);
        ckx("FMODE $C: four words, sixty-four",
            sprite_pixels(0x000C, 4), 64);
        // A BITPLANE width must not widen a sprite: the two halves of
        // FMODE are separate fields, and software sets bitplane bursts
        // without wanting wide sprites.
        ckx("FMODE 3 in the BITPLANE bits leaves a sprite at sixteen",
            sprite_pixels(0x0003, 1), 16);
    }

    // A SPRITE IS BUSY FOR EXACTLY AS LONG AS ITS DATA, and no longer.
    // The count loaded when the beam arrives is the width FETCHED, not
    // the width of the register: a core that loaded 64 either way would
    // look identical while the data lasts -- the pixels past the
    // sixteenth are zeros -- and then show the NEXT word written,
    // without the beam having returned to HSTART. Which is the whole
    // arming mechanism, undone.
    printf("\na sprite is busy for exactly as long as its data\n");
    {
        reset_chip();
        set_bank(0);
        wr_color(0, 0x0000);
        wr_color(17, 0x0F00);
        wr(A_BPLCON4, 0x0011);
        wr(A_BPLCON2, 0x0004);
        wr(A_BPLCON0, 0x0000);
        wrb(0x1FC, 0x0000);                  // FMODE 0: one word
        top->hpos = 0x1FF; top->eval();
        wrb(0x110, 0x0000);                  // BPL1DAT: the line shows nothing before one
        wrb(0x140, (0x040 - SPR_HDELAY) >> 1);                  // SPR0POS: HSTART $040
        wrb(0x142, (0x040 - SPR_HDELAY) & 1);
        wrb(0x146, 0x0000);
        wrb(0x144, 0xFFFF);                  // arms it
        top->hpos = 0x020; top->eval();
        clk1();
        top->hpos = 0x1FF; top->eval();
        int on = 0;
        while (on < 100 && pixel24() == 0xFF0000) on++;
        ckx("sixteen pixels and then it stops", on, 16);

        // A SPRITE IS LORES ON A HIRES SCREEN: with SPRES 00 its sixteen
        // pixels are 140 ns each whatever the playfield is, so on a hires
        // playfield the same sprite covers THIRTY-TWO pixels. Shifting
        // it at the playfield's rate drew it half as wide (Lemmings).
        // The beam moves on as it would -- a clock every four hires
        // pixels -- because a sprite pixel is half a clock.
        auto hires_run = [&](uint16_t con3) {
            wr(A_BPLCON3, con3);
            wr(A_BPLCON0, 0x8000);           // hires, no planes
            top->hpos = 0x1FF; top->eval();
            wrb(0x142, (0x040 - SPR_HDELAY) & 1);
            wrb(0x146, 0x0000);
            wrb(0x144, 0xFFFF);              // arms it
            // THE BEAM MOVES ON ONE MASTER CLOCK AFTER A COLOUR CLOCK'S
            // LAST PIXEL, as it does in a chipset: Agnus's counter steps
            // on the colour clock and Lisa sees the new value a clock
            // later, while the pixel enables fall on the colour clock
            // itself (the A4000 build's a4k_chipset.sv). So a clock with
            // no pixel in it carries the new hpos, then four pixels.
            int h = 0x01F, n = 0;
            for (int k = 0; k < 400; k++) {
                if (k % 4 == 0) { top->hpos = ++h; top->eval(); clk1(); }
                if (pixel24() == 0xFF0000) n++; else if (n) break;
            }
            return n;
        };
        ckx("on a hires screen it covers thirty-two pixels", hires_run(0x0C00), 32);
        ckx("with SPRES = hires it is sixteen", hires_run(0x0C80), 16);
        // AN ODD HSTART IS HALF A COLOUR CLOCK -- a lores pixel -- on
        // every screen. On a super-hires one a sprite pixel is hires, so
        // that is four playfield pixels and not the two that starting on
        // the next sprite pixel gave (acct's collide.shres found the
        // playfield at no sprite position for that).
        auto shres_start = [&](int hstart) {
            wr(A_BPLCON3, 0x0C00);
            wr(A_BPLCON0, 0x0040);           // super-hires, no planes
            top->hpos = 0x1FF; top->eval();
            wrb(0x140, (uint16_t)((hstart - SPR_HDELAY) >> 1));
            wrb(0x142, (uint16_t)((hstart - SPR_HDELAY) & 1));
            wrb(0x146, 0x0000);
            wrb(0x144, 0xFFFF);              // arms it
            int h = 0x01F, first = -1;
            for (int k = 0; k < 400; k++) {
                if (k % 8 == 0) { top->hpos = ++h; top->eval(); clk1(); }
                bool on = pixel24() == 0xFF0000;
                if (on && first < 0) first = k;
                if (!on && first >= 0) break;     // let it finish
            }
            return first;
        };
        {
            int e = shres_start(0x48), o = shres_start(0x49);
            ckx("on super-hires an odd HSTART starts four pixels after the even one",
                o - e, 4);
            ckx("and the next even one eight", shres_start(0x4A) - e, 8);
        }
        // AND WHERE EVERY MASTER CLOCK IS A PIXEL, as on the A4000 build's
        // super-hires screen, the new hpos arrives ON a pixel: the eighth
        // pulse of a clock is the lores boundary and the beam's step
        // lands on the first pulse of the next. An even HSTART starts at
        // that boundary, so its first pixel is two pulses wide like the
        // rest. Started when hpos arrived, it was one.
        auto shres_dense = [&](int hstart, uint16_t data, int *width,
                               uint16_t con3 = 0x0C00) {
            wr(A_BPLCON3, con3);
            wr(A_BPLCON0, 0x0040);
            top->hpos = 0x1FF; top->eval();
            wrb(0x140, (uint16_t)((hstart - SPR_HDELAY) >> 1));
            wrb(0x142, (uint16_t)((hstart - SPR_HDELAY) & 1));
            wrb(0x146, 0x0000);
            wrb(0x144, data);
            int h = 0x01F, first = -1, n = 0;
            for (int k = 0; k < 400; k++) {
                if (k % 8 == 0) top->hpos = ++h;     // no clock without a pixel
                bool on = pixel24() == 0xFF0000;
                if (on) { if (first < 0) first = k; n++; }
                else if (first >= 0) break;
            }
            *width = n;
            return first;
        };
        {
            int w0, w1, w2;
            int e = shres_dense(0x48, 0x8000, &w0);
            int o = shres_dense(0x49, 0x8000, &w1);
            shres_dense(0x48, 0x4000, &w2);
            ckx("pixel every clock: an even HSTART's first sprite pixel is two wide", w0, 2);
            ckx("and so is the second", w2, 2);
            ckx("and an odd HSTART's", w1, 2);
            ckx("and the odd one starts four pixels after the even one", o - e, 4);
            int wf;
            shres_dense(0x48, 0xFFFF, &wf);
            ckx("sixteen sprite pixels are thirty-two", wf, 32);
            // SPRES super-hires: a sprite pixel is a playfield pixel, and
            // one started at the boundary must not start again when hpos
            // arrives a pixel later.
            shres_dense(0x48, 0x8000, &wf, 0x0CC0);
            ckx("a super-hires sprite's first pixel is one wide", wf, 1);
            shres_dense(0x48, 0xFFFF, &wf, 0x0CC0);
            ckx("and its sixteen are sixteen", wf, 16);
            wr(A_BPLCON0, 0x0000);
            wr(A_BPLCON3, 0x0C00);
            wrb(0x140, (0x040 - SPR_HDELAY) >> 1);              // back to HSTART $040
        }
        // A SPRITE FASTER THAN THE PLAYFIELD: SPRES hires on a LORES
        // screen. Its sixteen pixels are 70 ns each, so it is half the
        // width of a lores one -- counted here in super-hires clocks of
        // fast_en, 32 against 64. It used to be clamped to the playfield's
        // rate, which drew AGA Intuition's hires pointer twice as wide.
        // `step` is the master clock of each colour clock on which hpos
        // changes: 0 here, 1 on the A4000 build, where it is the clock
        // after the lores boundary.
        auto fast_run = [&](uint16_t con3, int step = 0) {
            wr(A_BPLCON3, con3);
            wr(A_BPLCON0, 0x0000);           // lores, no planes
            top->hpos = 0x1FF; top->eval();
            wrb(0x142, (0x040 - SPR_HDELAY) & 1);
            wrb(0x146, 0x0000);
            wrb(0x144, 0xFFFF);              // arms it
            int h = 0x01E, n = 0;              // a whole clock before HSTART
            for (int k = 0; k < 800; k++) {
                if (k % 8 == step) { top->hpos = ++h; }
                top->fast_en = 1;
                top->pix_en = (k % 4 == 0);
                top->eval();
                bool on = (top->rgb24 == 0xFF0000);
                clk1();
                if (on) n++; else if (n) break;
            }
            top->fast_en = 0; top->pix_en = 0; top->eval();
            return n;
        };
        ckx("a lores sprite on a lores screen: 64 super-hires clocks", fast_run(0x0C00), 64);
        ckx("SPRES hires on a lores screen: 32, half as wide", fast_run(0x0C80), 32);
        ckx("SPRES super-hires: 16", fast_run(0x0CC0), 16);
        // With the A4000's timing a lores sprite starts at the boundary
        // a clock before hpos changes, and a fast one -- whose pixels are
        // counted from the clock hpos changes on -- when it changes. The
        // other way round, the first pixel of each is a clock short.
        ckx("A4000 timing: a lores sprite on a lores screen is still 64", fast_run(0x0C00, 1), 64);
        ckx("and SPRES hires still 32", fast_run(0x0C80, 1), 32);

        wr(A_BPLCON3, 0x0C00);
        wr(A_BPLCON0, 0x0000);
        // Fresh data, with the beam nowhere near HSTART. The sprite is
        // armed and loaded and must still show nothing.
        wrb(0x144, 0xFFFF);
        ck("a write to SPRxDATA alone puts no pixel on the screen",
           pixel24() != 0xFF0000);
        // ...and it shows again as soon as the beam does arrive.
        top->hpos = 0x020; top->eval();
        clk1();
        top->hpos = 0x1FF; top->eval();
        ck24("and when the beam comes back, there it is",
             pixel24(), 0xFF0000);
    }

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
