// tb_denise8362.cpp - Denise as a whole chip.
//
//     make check-denise8362
//
// WHY THIS EXISTS
//
// Each block is tested on its own. This is the integration test, for
// the things that only exist once they are joined up:
//
//   * THE MODE DECODE. EHB and HAM both need six bitplanes, and EHB is
//     what six planes mean when HAM and dual playfield are both off --
//     it has no enable bit of its own. Get that wrong and a 6-plane
//     screen either loses its half-brite colours or turns into garbled
//     HAM, depending on which way.
//   * the pipeline actually connects: a bitplane write has to reach the
//     colour table through the shifters and the priority resolver, and
//     come out as the right RGB.
//   * sprites reach both the priority resolver AND the collision
//     detector, which are different consumers of the same signal.
//   * only collision and the mouse answer reads, at disjoint addresses.
#include "Vdenise8362.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>

static Vdenise8362 *top;
static int fails;

enum { A_BPLCON0 = 0x100 >> 1, A_BPLCON1 = 0x102 >> 1, A_BPLCON2 = 0x104 >> 1,
       A_CLXCON = 0x098 >> 1, A_CLXDAT = 0x00E >> 1,
       A_JOY0DAT = 0x00A >> 1, A_JOY1DAT = 0x00C >> 1,
       A_JOYTEST = 0x036 >> 1 };

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ck16(const char *w, uint16_t got, uint16_t want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %04x want %04x\n", w, got, want); fails++; }
}

static void clk1() { top->clk = 0; top->eval(); top->clk = 1; top->eval(); }

// Two write helpers, because mixing them is a trap: the A_* constants
// above are already RGA addresses (byte offset >> 1), while registers
// written by number -- colours, bitplanes, sprites -- are easier to name
// by byte offset. Having one helper that shifted meant every A_*
// write went to half its intended address, and the symptoms turned up
// as five apparently unrelated failures.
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
    top->wide = 0; top->din_hi = 0;
    top->rst = 1; top->we = 0; top->addr = 0; top->din = 0;
    top->pix_en = 0; top->hpos = 0x1FF; top->line_start = 0;
    top->vsync = 0;                      // for the colour burst gate
    top->quad_a = 0; top->quad_b = 0; top->ext_blank = 0;
    // Inside the display window: outside it there is no playfield at
    // all, and every check here is about what the pipeline makes of
    // one. The border has its own section.
    top->window = 1; top->ext_blank = 0;
    clk1(); clk1();
    top->rst = 0; clk1();
    line_start();
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vdenise8362;
    reset_chip();

    // ---- the pipeline connects end to end --------------------------------
    printf("a bitplane write comes out as a colour\n");
    reset_chip();
    wr(A_BPLCON0, 0x1000);              // one bitplane
    wr(A_BPLCON2, 0x0000);
    wr_color(0, 0x111);
    wr_color(1, 0xF00);
    wr_plane(0, 0x8000);                // one pixel set, then clear
    ck16("the set pixel picks colour 1", pixel(), 0xF00);
    ck16("and the next picks colour 0", pixel(), 0x111);

    // Five planes reach all 32 colours.
    reset_chip();
    wr(A_BPLCON0, 0x5000);              // five bitplanes
    wr(A_BPLCON2, 0x0000);
    for (int n = 0; n < 32; n++) wr_color(n, (uint16_t)(0x100 + n));
    // Index 21 = planes 1,3,5 set (binary 10101).
    for (int p = 4; p >= 1; p--) wr_plane(p, (21 & (1 << p)) ? 0x8000 : 0);
    wr_plane(0, (21 & 1) ? 0x8000 : 0);
    ck16("a five-plane index reaches colour 21", pixel(), 0x100 + 21);

    // ---- the mode decode --------------------------------------------------
    printf("\nEHB needs six planes and no HAM or dual playfield\n");
    reset_chip();
    for (int n = 0; n < 32; n++) wr_color(n, 0xFFF);
    wr(A_BPLCON2, 0x0000);
    // Six planes, index 32+0 -> half brightness of colour 0.
    wr(A_BPLCON0, 0x6000);
    for (int p = 5; p >= 1; p--) wr_plane(p, (p == 5) ? 0x8000 : 0);
    wr_plane(0, 0x0000);
    ck16("six planes with index bit 5 gives half brightness",
         pixel(), 0x777);

    // FIVE planes: EHB must not apply, so bit 5 is simply ignored.
    reset_chip();
    for (int n = 0; n < 32; n++) wr_color(n, 0xFFF);
    wr(A_BPLCON2, 0x0000);
    wr(A_BPLCON0, 0x5000);              // five planes
    for (int p = 5; p >= 1; p--) wr_plane(p, (p == 5) ? 0x8000 : 0);
    wr_plane(0, 0x0000);
    ck16("with five planes there is no half brightness", pixel(), 0xFFF);

    // DUAL PLAYFIELD with six planes: EHB must not apply either.
    reset_chip();
    for (int n = 0; n < 32; n++) wr_color(n, 0xFFF);
    wr(A_BPLCON0, 0x6400);              // six planes | DBLPF
    wr(A_BPLCON2, 0x003F);
    for (int p = 5; p >= 1; p--) wr_plane(p, 0x8000);
    wr_plane(0, 0x8000);
    // Dual playfield indices are 1..7 and 9..15, never 32+, so this is
    // only checking that nothing is halved.
    ck16("dual playfield with six planes is not half-brite", pixel(), 0xFFF);

    printf("\nHAM needs six planes and HOMOD\n");
    reset_chip();
    for (int n = 0; n < 16; n++) wr_color(n, (uint16_t)(n * 0x111));
    wr(A_BPLCON2, 0x0000);
    wr(A_BPLCON0, 0x6800);              // six planes | HOMOD
    line_start();
    // Index 0x0F -> HAM code 00, set colour 15 = $FFF.
    for (int p = 5; p >= 1; p--) wr_plane(p, (0x0F & (1 << p)) ? 0x8000 : 0);
    wr_plane(0, (0x0F & 1) ? 0x8000 : 0);
    ck16("a HAM set pixel takes colour 15", pixel(), 0xFFF);

    // HOMOD with only FIVE planes is not HAM. Use index 31, whose HAM
    // code would be 01 (modify blue) -- index 15 would be HAM code 00,
    // which picks the same colour register as the plain indexed path
    // and so cannot tell the two apart.
    reset_chip();
    for (int n = 0; n < 32; n++) wr_color(n, (uint16_t)(0x100 + n));
    wr(A_BPLCON2, 0x0000);
    wr(A_BPLCON0, 0x5800);              // five planes | HOMOD
    line_start();
    for (int p = 4; p >= 1; p--) wr_plane(p, 0x8000);   // index 31
    wr_plane(0, 0x8000);
    ck16("HOMOD with five planes is an ordinary indexed pixel",
         pixel(), 0x100 + 31);

    // HAM's hold register must be reset by line_start, which only the
    // chip level wires up.
    reset_chip();
    for (int n = 0; n < 16; n++) wr_color(n, (uint16_t)(n * 0x111));
    wr(A_BPLCON2, 0x0000);
    wr(A_BPLCON0, 0x6800);              // six planes | HOMOD: HAM
    line_start();
    for (int p = 5; p >= 1; p--) wr_plane(p, 0x8000);   // index 63
    wr_plane(0, 0x8000);
    (void)pixel();                      // code 11, green = 15
    // Set white, so the hold is $FFF at the end of the line.
    for (int p = 5; p >= 1; p--) wr_plane(p, (0x0F & (1 << p)) ? 0x8000 : 0);
    wr_plane(0, 0x8000);
    ck16("the line ends holding white", pixel(), 0xFFF);
    line_start();
    // First pixel of the next line modifies BLUE only: red and green
    // must come from black, not from the white above.
    for (int p = 5; p >= 1; p--) wr_plane(p, (0x18 & (1 << p)) ? 0x8000 : 0);
    wr_plane(0, 0x0000);                // index $18 = code 01, blue = 8
    ck16("and the next line starts from black", pixel(), 0x008);

    // ---- sprites reach both priority and collision ------------------------
    printf("\nsprites reach the priority resolver and the collision detector\n");
    reset_chip();
    wr(A_BPLCON0, 0x1000);
    wr(A_BPLCON2, 0x0007);              // sprites in front
    wr_color(0, 0x000);
    wr_color(17, 0x0F0);                // sprite pair 0, value 1
    // Arm sprite 0 to SHOW at LORES PIXEL 40, which is colour clock 20:
    // HSTART is in lores pixels and `hpos` counts colour clocks, and the
    // chip shows a sprite one lores pixel right of its HSTART (a real
    // A4000; denise_sprites.sv HDELAY), so HSTART is 39.
    wrb(0x110, 0x0000);                  // BPL1DAT: the line shows nothing before one
    wrb(0x140, 39 >> 1);
    wrb(0x142, 39 & 1);
    wrb(0x146, 0x0000);                  // DATB
    wrb(0x144, 0x8000);                  // DATA: arms it
    top->hpos = 20; top->eval(); clk1();
    ck16("the sprite's colour comes out of the pipeline", top->rgb, 0x0F0);

    // And the same sprite registers a collision.
    reset_chip();
    wr(A_CLXCON, 0x0000);               // sprites only, no planes
    wrb(0x110, 0x0000);                  // BPL1DAT: the line shows nothing before one
    wrb(0x140, 39 >> 1); wrb(0x142, 39 & 1);
    wrb(0x146, 0x0000); wrb(0x144, 0x8000);
    wrb(0x150, 39 >> 1); wrb(0x152, 39 & 1);   // sprite 2
    wrb(0x156, 0x0000); wrb(0x154, 0x8000);
    top->hpos = 20; top->eval(); clk1();
    (void)pixel();
    // Sprite 0 is pair 0 and sprite 2 is pair ONE -- pairs are
    // (0,1), (2,3), (4,5), (6,7) -- so this is CLXDAT bit 9, not 10.
    ck16("and pairs 0 and 1 collided", (uint16_t)(rd(A_CLXDAT) & 0x0200),
         0x0200);

    // NOTHING IS SHOWN ON A LINE BEFORE ITS FIRST BPL1DAT (WinUAE, minimig):
    // a sprite on a line with no bitplane DMA stays hidden, and does not
    // collide either. The line's start takes the permission away again.
    printf("\nsprites wait for the line's first BPL1DAT\n");
    for (int variant = 0; variant < 2; variant++) {
        reset_chip();
        wr(A_BPLCON0, 0x1000);
        wr(A_BPLCON2, 0x0024);
        wr_color(0, 0x000);
        wr_color(17, 0x0F0);
        wr(A_CLXCON, 0x0000);
        if (variant == 1) { wrb(0x110, 0x0000); line_start(); }
        wrb(0x140, 39 >> 1); wrb(0x142, 39 & 1);
        wrb(0x146, 0x0000); wrb(0x144, 0x8000);
        wrb(0x150, 39 >> 1); wrb(0x152, 39 & 1);
        wrb(0x156, 0x0000); wrb(0x154, 0x8000);
        top->hpos = 20; top->eval(); clk1();
        ck16(variant ? "a BPL1DAT on the previous line does not count"
                     : "with no BPL1DAT on the line the sprite is hidden",
             top->rgb, 0x000);
        (void)pixel();
        ck16(variant ? "nor for collisions" : "and collides with nothing",
             (uint16_t)(rd(A_CLXDAT) & 0x0200), 0x0000);
    }

    // ---- the readable registers ------------------------------------------
    printf("\nonly collision and the mouse answer reads\n");
    reset_chip();
    wr(A_JOYTEST, 0x1234);
    // JOYTEST loads bits 7..2 and 15..10; the low two of each byte are the
    // quadrature lines (all 0 here)
    ck16("JOY0DAT answers with its own value", rd(A_JOY0DAT), 0x1034);
    ck("CLXDAT is not polluted by the mouse counters",
       (rd(A_CLXDAT) & 0x1234) != 0x1234);
    // A write-only address reads as zero.
    ck16("BPLCON0 is write-only and reads zero", rd(A_BPLCON0), 0x0000);
    ck16("so is a colour register", rd(0x180 >> 1), 0x0000);
    // Count how many addresses answer at all.
    int answered = 0;
    for (int a = 0; a < 256; a++) if (rd(a) != 0) answered++;
    printf("       %d of 256 addresses answer non-zero\n", answered);
    ck("only a handful answer", answered > 0 && answered < 6);

    // ---- and which addresses it DRIVES the bus for ---------------------------
    //
    // Stronger than the count above, in both directions. `dout_oe` is
    // what the pad layer turns into a bus driver, so this set is the
    // set of registers this chip owns a readable copy of -- and CLXDAT
    // reads zero whenever nothing has collided, which is most of the
    // time, so the count cannot see it. An address driven that should
    // not be is a collision with Agnus or Paula on a real chip bus; an
    // address not driven that should be is a register software reads as
    // a floating bus.
    static const int readable[] = {
        0x00A >> 1,   // JOY0DAT
        0x00C >> 1,   // JOY1DAT
        0x00E >> 1,   // CLXDAT
    };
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
    ck("it drives the bus for no address it does not own", extra == 0);
    ck("and for all three it does", missing == 0);

    // The colour registers in particular: an OCS part has no read-back
    // path, so all 32 of them must leave the bus alone. AGA's Lisa is
    // the chip that answers there, and a core built as OCS that
    // answered anyway would break the detection AGA software does.
    // With BPLCON2's bit 8 -- AGA's RDRAM -- set as well: on this part
    // it is nothing.
    wr(0x104 >> 1, 0x0100);
    int colour_driven = 0;
    for (int n = 0; n < 32; n++) {
        top->addr = (0x180 + 2 * n) >> 1; top->we = 0; top->eval();
        if (top->dout_oe) colour_driven++;
    }
    ck("and never for a colour register, RDRAM or not", colour_driven == 0);
    wr(0x104 >> 1, 0x0000);

    // AND THE CASE THAT SEPARATES THE DECODE FROM THE VALUE: a register
    // of this chip's own that reads zero. After reset the mouse
    // counters are zero, so JOY1DAT answers $0000 -- and the bus must
    // still be driven, because the CPU is reading a register that
    // exists. A core that derived its drive from `dout != 0` would
    // leave the bus floating there and software would read whatever
    // Agnus last put on it, which is a mouse that jumps rather than a
    // mouse that does not move.
    reset_chip();
    top->addr = A_JOY1DAT; top->we = 0; top->eval();
    ck16("JOY1DAT reads zero after reset", top->dout, 0x0000);
    ck("and the bus is driven anyway", top->dout_oe != 0);

    // ---- what the rest of the machine is told ------------------------------
    // ---- the wide bus is Lisa's, not this part's ----------------------------
    //
    // An 8362 has sixteen data pins. The core takes `din_hi` and
    // `wide` because Lisa shares this module, and an OCS build must
    // ignore both: a part that took the wide path would assemble two
    // words from a bus that only ever carries one, and every other
    // pixel would be whatever was left on the upper half.
    printf("\nthe wide bus is Lisa's, not an 8362's\n");
    reset_chip();
    wr(A_BPLCON0, 0x1000);               // one plane
    wr(A_BPLCON2, 0x0000);
    wr_color(0, 0x111);
    wr_color(1, 0xF00);
    top->wide = 1; top->din_hi = 0xFFFF; top->eval();
    wr_plane(0, 0x8000);                 // one pixel, at the left
    ck16("the first pixel is the word's MSB, as always", pixel(), 0xF00);
    bool rest_blank = true;
    for (int i = 1; i < 16; i++) if (pixel() != 0x111) rest_blank = false;
    ck("and the upper half of the bus is ignored", rest_blank);
    top->wide = 0; top->din_hi = 0; top->eval();

    printf("\nexported state\n");
    reset_chip();
    wr(A_BPLCON0, 0x800C);              // HIRES | LPEN | LACE
    ck("HIRES is exported", top->hires);
    ck16("and BPLCON0 whole, for LACE and LPEN",
         (uint16_t)(top->bplcon0_out & 0x800C), 0x800C);

    printf("\nreset\n");
    reset_chip();
    wr(A_BPLCON0, 0x6000);
    wr_color(0, 0xFFF);
    ck("a colour is programmed before reset", pixel() == 0xFFF);
    top->rst = 1; clk1(); clk1(); top->rst = 0; clk1();
    ck16("reset blacks the palette", pixel(), 0x000);
    ck16("and clears BPLCON0", top->bplcon0_out, 0x0000);

    // ---- there is no identification register on an 8362 -----------------------
    //
    // $07C is Super Denise's DENISEID. On an OCS part there is no
    // register there at all: a read gets whatever the bus is holding,
    // which on a real machine is $FFFF, and this core answers zero and
    // leaves the floating value to the pad layer -- the only place that
    // can honestly produce one. What matters is that it does not answer
    // an ECS identification, because that is how software decides the
    // ECS features exist.
    printf("\nno identification register\n");
    reset_chip();
    ck16("$07C reads zero, not an ECS identification", rd(0x07C >> 1), 0x0000);

    // ---- KILLEHB is not there on OCS -----------------------------------------
    //
    // Six bitplanes with HAM and dual playfield off ALWAYS means
    // extra-half-brite on an 8362: there is no off switch. BPLCON2 bit
    // 9 is Super Denise's KILLEHB, and writing it here must change
    // nothing -- a core that implements it unconditionally gives a
    // 6-plane screen on an OCS machine colours it cannot have.
    printf("\nsix planes always mean extra-half-brite\n");
    reset_chip();
    wr_color(0, 0x0000);
    wr_color(1, 0x0456);
    wr(A_BPLCON2, 0x0024);               // PF1P = PF2P = 4
    wr(A_BPLCON0, 0x6000);               // BPU = 6
    wr_plane(5, 0xFFFF);
    wr_plane(0, 0xFFFF);                 // BPL1DAT last: loads them all
    ck16("index 33 is colour 1 at half brightness", pixel(), 0x0223);
    wr(A_BPLCON2, 0x0004 | 0x0200);      // KILLEHB, if it existed
    ck16("and BPLCON2 bit 9 does nothing on an 8362", pixel(), 0x0223);

    // ---- the border ----------------------------------------------------------
    //
    // Outside the display window Denise shows COLOR00 whatever the
    // shifters hold -- which is why an Amiga's border is the background
    // colour and not black, and why a program that changes COLOR00
    // changes the border too.
    printf("\nthe border is colour 0\n");
    reset_chip();
    wr_color(0, 0x0123);
    wr_color(1, 0x0456);
    wr(A_BPLCON2, 0x0024);               // PF1P = PF2P = 4
    wr(A_BPLCON0, 0x1000);               // one bitplane
    wr_plane(0, 0xFFFF);                 // every pixel set
    ck16("inside the window a set pixel is colour 1", pixel(), 0x456);
    top->window = 0; top->eval();
    ck16("in the border the same pixel is colour 0", pixel(), 0x123);
    ck("and an OCS part never blanks it", top->blank == 0);

    // ---- the window's edges, at pixel resolution ----------------------------
    //
    // DIWSTRT and DIWSTOP are in LORES PIXELS and `hpos` counts colour
    // clocks, two pixels each. Agnus says a clock is in the window if
    // either of its pixels is, so an odd edge -- the standard $81 and
    // $1C1 are both odd -- is half a clock that Denise must decide, with
    // her own copy of the registers. Rounded to whole clocks, every
    // window sat one pixel right, and a sprite parked at HSTART =
    // DIWSTOP showed as a column at the right edge (Pinball Illusions).
    printf("\nthe window's odd edges are pixels, not clocks\n");
    {
        // The colour is registered, so each pixel() reads the pixel
        // BEFORE the one it clocks: the two reads of a colour clock are
        // the previous clock's second pixel and this clock's first. (A
        // sprite at HSTART $1C0 below is first seen on the second read
        // of clock $E0, which is what pins this.) Agnus's window is held
        // at 1 throughout, so only Denise's own decision can make a
        // border pixel here.
        auto clock_px = [](int h, int &a, int &b) {
            top->hpos = h; top->eval();
            a = pixel(); b = pixel();
        };
        auto setup = [](uint16_t strt, uint16_t stop) {
            reset_chip();
            wr_color(0, 0x0123);
            wr_color(1, 0x0456);
            wr(A_BPLCON2, 0x0004);
            wr(A_BPLCON0, 0x1000);
            wr(0x08E >> 1, strt);            // DIWSTRT
            wr(0x090 >> 1, stop);            // DIWSTOP
        };
        int a, b;
        setup(0x2C81, 0x2CC1);               // the standard, odd window
        wr_plane(0, 0xFFFF); clock_px(0x3F, a, b);
        wr_plane(0, 0xFFFF); clock_px(0x40, a, b);   // reads $7F, $80
        // Agnus already says "in" for this clock, while $7F shows.
        ck16("$7F, showing as the opening clock begins, is border", a, 0x123);
        ck16("$80 is left of the window", b, 0x123);
        wr_plane(0, 0xFFFF); clock_px(0x41, a, b);   // reads $81, $82
        ck16("$81 is its first pixel", a, 0x456);
        wr_plane(0, 0xFFFF); clock_px(0xE0, a, b);   // reads $1BF, $1C0
        ck16("$1C0 is its last", b, 0x456);
        wr_plane(0, 0xFFFF); clock_px(0xE1, a, b);   // reads $1C1, $1C2
        ck16("$1C1 is past the stop", a, 0x123);

        // EVEN edges are clock edges, and Agnus has them exactly.
        setup(0x2C80, 0x2CC2);
        wr_plane(0, 0xFFFF); clock_px(0x3F, a, b);
        wr_plane(0, 0xFFFF); clock_px(0x40, a, b);
        ck16("an even start: $7F is not", a, 0x123);
        ck16("and $80 is in", b, 0x456);
        wr_plane(0, 0xFFFF); clock_px(0xE0, a, b);
        wr_plane(0, 0xFFFF); clock_px(0xE1, a, b);
        ck16("an even stop: $1C1 is in", a, 0x456);
        ck16("and so is $1C2, which Agnus closes", b, 0x456);

        // A SPRITE PARKED AT HSTART = DIWSTOP - 1 IS NEVER SEEN -- it
        // shows one lores pixel right of its number, so its first pixel
        // is DIWSTOP's, the border -- and one a pixel earlier shows
        // exactly one pixel (a real A4000: the last sprite position that
        // collides is DIWSTOP's less two).
        for (int hs = 0x1C0; hs >= 0x1BF; hs--) {
            reset_chip();
            wr_color(0, 0x0123);
            wr_color(17, 0x00F0);
            wr(A_BPLCON2, 0x0024);           // sprites in front
            wr(A_BPLCON0, 0x0000);
            wr(0x08E >> 1, 0x2C81);
            wr(0x090 >> 1, 0x2CC1);
            wrb(0x110, 0x0000);                  // BPL1DAT: the line shows nothing before one
            wrb(0x140, hs >> 1);
            wrb(0x142, hs & 1);
            wrb(0x146, 0x0000);
            wrb(0x144, 0xFFFF);              // DATA: arms it
            clock_px(0xDF, a, b);
            clock_px(0xE0, a, b);            // reads $1BF, $1C0
            int c, d;
            clock_px(0xE1, c, d);            // reads $1C1, $1C2
            if (hs == 0x1C0) {
                ck16("a sprite at HSTART $1C0 is not yet shown at $1C0", b, 0x123);
                ck16("and at HSTART = DIWSTOP - 1: $1C1 is border", c, 0x123);
            }
            else {
                ck16("one at DIWSTOP - 2 shows at $1C0", b, 0x0F0);
                ck16("and not at $1C1", c, 0x123);
            }
        }
    }

    // ---- the colour burst --------------------------------------------------
    //
    // BURST* is pin 18 and every Denise has it: the reference a
    // composite receiver phase-locks its subcarrier oscillator to, on
    // the back porch of every line. The window itself is checked in
    // tb_denise_burst.cpp; what is checked HERE is that this chip
    // drives it at all and that its own `vsync` reaches the gate --
    // a wrapper that tied that input off would put a burst in the
    // middle of the vertical sync pulses, where there must not be one.
    printf("\nthe colour burst is driven, and vertical sync stops it\n");
    reset_chip();
    {
        int first_at = -1;
        auto burst_clocks = [&](int vs) {
            top->vsync = vs; top->eval();
            line_start();
            int n = 0;
            first_at = -1;
            for (int h = 0; h < 227; h++) {
                if (top->burst) { if (first_at < 0) first_at = h; n++; }
                top->pix_en = 1; top->eval(); clk1();
                top->pix_en = 0; top->eval();
            }
            return n;
        };
        int open_clocks = burst_clocks(0);
        int open_at     = first_at;
        printf("       the gate was open for %d colour clocks, from %d\n",
               open_clocks, open_at);
        ck("there is a burst window on a normal line", open_clocks > 0);
        ck("and it is a window, not the whole line", open_clocks < 227);
        ck("none at all through vertical sync", burst_clocks(1) == 0);
        ck("and it comes back after it",
           burst_clocks(0) == open_clocks);
        // AND IT IS IN THE SAME PLACE, which is what the line strobe
        // is for: the window is measured from the start of the line,
        // so a gate that never saw a line start would put its burst
        // somewhere different on every line -- and a receiver would
        // have nothing to lock to.
        ck("in the same place as the line before", first_at == open_at);
        int third = burst_clocks(0);
        ck("and on the line after that", third == open_clocks
                                         && first_at == open_at);
    }

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
