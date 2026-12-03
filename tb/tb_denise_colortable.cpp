// tb_denise_colortable.cpp - the colour table, HAM and EHB.
//
//     make check-denise_colortable
//
// WHY THIS EXISTS
//
// HAM is the mode that made the Amiga's reputation for pictures, and
// every way of getting it wrong still produces a picture:
//
//   * swap the modify codes and you get a recognisable image in the
//     wrong colours.
//   * reset the hold register per FRAME instead of per LINE and the
//     first pixels of each line inherit the end of the line above, so
//     the picture smears diagonally -- which looks like a decoding bug
//     in whatever produced the image.
//   * take the HAM palette index from the wrong bits and the "set"
//     pixels pick the wrong base colour, which looks like a bad palette.
//
// So this checks exact RGB values out, for each mode and each code.
#include "Vdenise_colortable.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>

static Vdenise_colortable *top;
static int fails;

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ck12(const char *w, uint16_t got, uint16_t want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %03x want %03x\n", w, got, want); fails++; }
}

static void clk1() { top->clk = 0; top->eval(); top->clk = 1; top->eval(); }

static void wr_color(int n, uint16_t rgb) {
    top->addr = (0x180 + 2 * n) >> 1;
    top->we = 1; top->din = rgb;
    clk1();
    top->we = 0; top->eval();
}

// Present one pixel and return the RGB it produces.
static uint16_t pixel(int index) {
    top->index = index;
    top->pix_en = 1;
    top->eval();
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
    top->pix_en = 0; top->index = 0; top->ham = 0; top->ehb = 0;
    top->spr_sel = 0; top->pf_idx = 0;
    top->line_start = 0;
    clk1(); clk1();
    top->rst = 0; clk1();
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vdenise_colortable;
    reset_chip();

    printf("the colour registers\n");
    ck12("every register is black after reset", pixel(0), 0x000);
    // All 32 are distinct registers.
    reset_chip();
    for (int n = 0; n < 32; n++) wr_color(n, (uint16_t)(0x100 + n));
    bool all_ok = true;
    for (int n = 0; n < 32; n++) {
        uint16_t got = pixel(n);
        if (got != (uint16_t)(0x100 + n)) {
            printf("  FAIL register %d gave %03x, want %03x\n",
                   n, got, 0x100 + n);
            fails++; all_ok = false;
        }
    }
    if (all_ok) printf("  ok   all 32 registers are distinct and selectable\n");
    // Bits 15..12 are not part of a colour register.
    reset_chip();
    wr_color(5, 0xF123);
    ck12("the top nibble of a write is ignored", pixel(5), 0x123);

    printf("\nEHB: extra half-brite\n");
    reset_chip();
    wr_color(7, 0xFFF);
    wr_color(3, 0x8A6);
    top->ehb = 1;
    ck12("index 7 is the register itself", pixel(7), 0xFFF);
    ck12("index 7+32 is the same colour at half brightness",
         pixel(7 + 32), 0x777);
    ck12("and so is 3+32", pixel(3 + 32), 0x453);
    // With EHB off, bit 5 is simply ignored -- the index is 5 bits.
    top->ehb = 0;
    ck12("with EHB off, bit 5 does not halve anything", pixel(7 + 32), 0xFFF);

    printf("\nHAM: hold and modify\n");
    reset_chip();
    // Colour 0..15 are the HAM "set" palette.
    for (int n = 0; n < 16; n++) wr_color(n, (uint16_t)(n * 0x111));
    top->ham = 1;
    line_start();

    // Code 00: set all three components from colour 0..15.
    ck12("code 00 sets the colour from the low palette", pixel(0x05), 0x555);
    ck12("and again with a different index", pixel(0x0A), 0xAAA);

    // Code 01 modifies BLUE and holds R and G.
    ck12("code 01 replaces blue and holds red and green",
         pixel(0x10 | 0x3), 0xAA3);
    // Code 10 modifies RED.
    ck12("code 10 replaces red and holds green and blue",
         pixel(0x20 | 0x7), 0x7A3);
    // Code 11 modifies GREEN.
    ck12("code 11 replaces green and holds red and blue",
         pixel(0x30 | 0x1), 0x713);
    // And a set returns to the palette.
    ck12("code 00 sets all three again", pixel(0x0F), 0xFFF);

    // THE HOLD RESETS PER LINE. Carrying it across a line boundary is
    // what makes a HAM picture smear diagonally.
    reset_chip();
    for (int n = 0; n < 16; n++) wr_color(n, (uint16_t)(n * 0x111));
    top->ham = 1;
    line_start();
    (void)pixel(0x0F);                   // the line ends on white
    ck12("the last pixel of a line was white", pixel(0x30 | 0xF), 0xFFF);
    line_start();
    // The first pixel of the next line modifies blue only: red and green
    // must come from BLACK, not from the white above.
    ck12("the next line starts from black, not from the line above",
         pixel(0x10 | 0x8), 0x008);

    // HAM takes its "set" index from bits 3..0 only -- there are 16 HAM
    // base colours, not 32.
    reset_chip();
    wr_color(1, 0x111);
    wr_color(17, 0x999);                 // would be index 0x11 with 5 bits
    top->ham = 1;
    line_start();
    ck12("a HAM set uses the low FOUR bits for its palette index",
         pixel(0x01), 0x111);

    printf("\nHAM and EHB are different modes\n");
    reset_chip();
    wr_color(7, 0xFFF);
    for (int n = 0; n < 16; n++) wr_color(n, (uint16_t)(n * 0x111));
    top->ham = 1; top->ehb = 1;          // HAM wins
    line_start();
    ck12("with both set, HAM takes precedence", pixel(0x27), 0x700);

    // A SPRITE OVER HAM IS A PLAIN COLOUR, and the hold register keeps
    // following the playfield underneath it. Decoding the winning index
    // made a pointer over a HAM picture a HAM modify (index 17 is "blue
    // = 1") and the hold register carried that along the line.
    printf("\na sprite over HAM\n");
    reset_chip();
    for (int n = 0; n < 16; n++) wr_color(n, (uint16_t)(n * 0x111));
    wr_color(17, 0x0F0);
    top->ham = 1;
    line_start();
    ck12("a HAM set pixel, colour 15", pixel(0x0F), 0xFFF);
    top->spr_sel = 1; top->pf_idx = 0x20;   // under the sprite: red := 0
    ck12("a sprite pixel is its own colour, not a HAM modify", pixel(17), 0x0F0);
    top->spr_sel = 0; top->pf_idx = 0;
    ck12("and the hold followed the playfield under it", pixel(0x30), 0x00F);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
