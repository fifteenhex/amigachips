// tb_denise_sprites.cpp - the eight sprites.
//
//     make check-denise_sprites
//
// WHY THIS EXISTS
//
// The arming rule is the thing to get right: a sprite is ARMED by a
// write to SPRnDATA and DISARMED by a write to SPRnCTL, and that is the
// only mechanism. Software turns a sprite off by writing its control
// register, so a core that armed on any write, or that never disarmed,
// shows a stuck sprite that nothing can remove -- and the usual way
// software "removes" a sprite is exactly the write that is being
// ignored.
//
// The other one is ATTACH: the bit lives on the ODD sprite of a pair.
// Reading it from the even sprite gives 16-colour sprites that only
// work if software sets the bit on the wrong register, which no
// software does.
#include "Vdenise_sprites.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>

static Vdenise_sprites *top;
static int fails;

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckx(const char *w, int got, int want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %x want %x\n", w, got, want); fails++; }
}

static void clk1() { top->clk = 0; top->eval(); top->clk = 1; top->eval(); }

static void wr(int byte_off, uint16_t v) {
    top->addr = byte_off >> 1; top->we = 1; top->din = v;
    clk1();
    top->we = 0; top->eval();
}
// Sprite n's registers: POS +0, CTL +2, DATA +4, DATB +6.
static void wr_pos (int n, uint16_t v) { wr(0x140 + 8 * n + 0, v); }
static void wr_ctl (int n, uint16_t v) { wr(0x140 + 8 * n + 2, v); }
static void wr_data(int n, uint16_t v) { wr(0x140 + 8 * n + 4, v); }
static void wr_datb(int n, uint16_t v) { wr(0x140 + 8 * n + 6, v); }

// THE BEAM, NAMED IN LORES PIXELS -- which is what SPRxPOS/SPRxCTL hold
// -- while `hpos` is in COLOUR CLOCKS, two lores pixels each. See the
// comparison in denise_sprites.sv. An ODD position is half a clock into
// the clock it names, and a sprite there starts on the NEXT pixel, so
// this consumes one.
static void set_hpos(int lores_h) {
    top->hpos = lores_h >> 1; top->eval(); clk1();
    if (lores_h & 1) {
        top->pix_en = top->lo_en = 1; top->eval(); clk1();
        top->pix_en = top->lo_en = 0; top->eval();
    }
}

static int next_pixel() {
    top->pix_en = top->lo_en = 1; top->eval();
    int d = top->sprdat;
    clk1();
    top->pix_en = top->lo_en = 0; top->eval();
    return d;
}

static void reset_chip() {
    top->rst = 1; top->we = 0; top->addr = 0; top->din = 0;
    top->pix_en = top->lo_en = 0; top->lo_end = 0; top->hpos = 0x1FF;
    clk1(); clk1();
    top->rst = 0; clk1();
}

// Arm sprite n at horizontal position h with the given bitplanes.
static void arm(int n, int h, uint16_t a, uint16_t b) {
    wr_pos(n, (uint16_t)((h >> 1) & 0xFF));
    wr_ctl(n, (uint16_t)(h & 1));
    wr_datb(n, b);
    wr_data(n, a);                      // DATA last: this is the arm
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vdenise_sprites;
    reset_chip();

    printf("nothing is displayed until the beam arrives\n");
    arm(0, 100, 0xFFFF, 0x0000);
    ckx("no sprite data away from HSTART", top->sprdat, 0);
    set_hpos(99);
    ckx("nor one position early", top->sprdat, 0);
    set_hpos(100);
    ckx("and at HSTART the sprite starts", top->sprdat & 0x3, 0x1);

    printf("\nsixteen pixels, then nothing\n");
    reset_chip();
    arm(0, 50, 0xFFFF, 0xFFFF);
    set_hpos(50);
    int on = 0;
    for (int i = 0; i < 24; i++) {
        if ((top->sprdat & 0x3) != 0) on++;
        (void)next_pixel();
    }
    ckx("a sprite is exactly 16 pixels wide", on, 16);

    printf("\ntwo bitplanes give four colours\n");
    reset_chip();
    // DATA bit set, DATB clear -> 01; both -> 11; DATB only -> 10.
    // DATA $C000 = 1100.., DATB $A000 = 1010.., so the first four
    // pixels are {B,A} = 11, 01, 10, 00 -- one of each colour.
    arm(0, 10, 0xC000, 0xA000);
    set_hpos(10);
    ckx("pixel 1: both planes set, colour 3", top->sprdat & 0x3, 0x3);
    (void)next_pixel();
    ckx("pixel 2: low plane only, colour 1", top->sprdat & 0x3, 0x1);
    (void)next_pixel();
    ckx("pixel 3: high plane only, colour 2", top->sprdat & 0x3, 0x2);
    (void)next_pixel();
    ckx("pixel 4: neither, transparent", top->sprdat & 0x3, 0x0);
    ck("and transparent means not active", (top->active & 1) == 0);

    printf("\narming and disarming\n");
    reset_chip();
    arm(0, 20, 0xFFFF, 0x0000);
    set_hpos(20);
    ck("the sprite is displayed once armed", (top->sprdat & 0x3) != 0);
    // Now disarm by writing CTL and move the beam back to HSTART.
    reset_chip();
    arm(0, 20, 0xFFFF, 0x0000);
    wr_ctl(0, 0x0000);                   // DISARM
    set_hpos(19);
    set_hpos(20);
    ckx("a write to SPRnCTL disarms it", top->sprdat & 0x3, 0x0);
    // Re-arming works.
    wr_data(0, 0xFFFF);
    set_hpos(19);
    set_hpos(20);
    ck("and writing SPRnDATA arms it again", (top->sprdat & 0x3) != 0);

    // Writing POS or DATB must NOT arm it.
    reset_chip();
    wr_pos(0, 20 >> 1);
    wr_ctl(0, 0x0000);                   // sets HSTART bit 0 and disarms
    wr_datb(0, 0xFFFF);
    set_hpos(20);
    ckx("writing POS and DATB does not arm a sprite", top->sprdat, 0);

    printf("\nthe eight sprites are independent\n");
    bool indep = true;
    for (int n = 0; n < 8; n++) {
        reset_chip();
        arm(n, 40, 0xFFFF, 0x0000);
        set_hpos(40);
        int want = 1 << (2 * n);
        if (top->sprdat != want) {
            printf("  FAIL sprite %d gave sprdat %04x, want %04x\n",
                   n, top->sprdat, want);
            fails++; indep = false;
        }
    }
    if (indep) printf("  ok   each sprite drives its own two bits, and only those\n");

    // Two sprites at different positions.
    reset_chip();
    arm(2, 60, 0xFFFF, 0x0000);
    arm(5, 80, 0x0000, 0xFFFF);
    set_hpos(60);
    ckx("sprite 2 appears at its own HSTART", top->sprdat, 1 << 4);
    for (int i = 0; i < 16; i++) (void)next_pixel();
    set_hpos(80);
    ckx("and sprite 5 at its own", top->sprdat, 1 << 11);

    printf("\nHSTART's low bit comes from SPRnCTL\n");
    reset_chip();
    // HSTART 101 = odd, so bit 0 must come from CTL bit 0.
    arm(0, 101, 0xFFFF, 0x0000);
    set_hpos(100);
    ckx("not at 100", top->sprdat, 0);
    set_hpos(101);
    ck("but at 101", (top->sprdat & 0x3) != 0);

    printf("\nATTACH is the odd sprite's bit\n");
    reset_chip();
    ckx("no pair is attached after reset", top->attach, 0);
    wr_ctl(1, 0x0080);                   // ATT on sprite 1, the ODD one
    ckx("setting ATT on sprite 1 attaches pair 0", top->attach, 0x1);
    reset_chip();
    wr_ctl(0, 0x0080);                   // ATT on sprite 0, the EVEN one
    ckx("setting it on sprite 0 does nothing", top->attach, 0x0);
    reset_chip();
    wr_ctl(7, 0x0080);
    ckx("sprite 7 attaches pair 3", top->attach, 0x8);
    wr_ctl(3, 0x0080);
    ckx("and sprite 3 attaches pair 1", top->attach, 0xA);

    printf("\nthe active flag marks a non-transparent pixel\n");
    reset_chip();
    arm(0, 30, 0x8000, 0x0000);          // one pixel set, then nothing
    set_hpos(30);
    ck("active while the pixel is set", (top->active & 1) != 0);
    (void)next_pixel();
    ck("and clear when the sprite's pixel is transparent",
       (top->active & 1) == 0);

    printf("\nreset\n");
    reset_chip();
    arm(0, 70, 0xFFFF, 0xFFFF);
    set_hpos(70);
    ck("a sprite is displaying before reset", top->sprdat != 0);
    top->rst = 1; clk1(); clk1(); top->rst = 0; clk1();
    ckx("reset stops every sprite", top->sprdat, 0);
    ckx("and detaches every pair", top->attach, 0);

    printf("\nthe wide sprite fetch: FMODE 3..2\n");
    // An AGA sprite is still sixteen sprite-pixels wide, but at the
    // super-hires rate each is a quarter the width -- so covering the
    // same screen distance takes four times the data. Alice sends the
    // extra words as SUCCESSIVE writes to the same register and this
    // module assembles them.
    //
    // This build has 16-bit shifters (WIDTH defaults to 16), so FMODE
    // must do NOTHING here: a sprite is sixteen pixels however the
    // register is set. That is the check -- an ECS part has no FMODE
    // and must not grow sprites because software wrote one.
    reset_chip();
    wr(0x1FC, 0x000C);                   // FMODE: ask for four words
    arm(0, 50, 0xFFFF, 0xFFFF);
    set_hpos(50);
    {
        int on = 0;
        for (int i = 0; i < 80; i++) {
            if ((top->sprdat & 0x3) != 0) on++;
            (void)next_pixel();
        }
        ckx("sixteen pixels, whatever FMODE says on a 16-bit build",
            on, 16);
    }

    // ---- THE HOLDING REGISTERS ---------------------------------------------
    //
    // DATA and DATB are holding registers: an HSTART match COPIES them to
    // the shifters. So a second match on the same line -- the copper
    // moving HSTART on -- shows the same data again, and a sprite whose
    // DATA was written once by the CPU shows at every match.
    printf("\nthe holding registers\n");
    reset_chip();
    arm(0, 50, 0x8001, 0x0000);
    set_hpos(50);
    ckx("the first match shows the data", top->sprdat & 0x3, 0x1);
    for (int i = 0; i < 16; i++) (void)next_pixel();
    ckx("and the sprite has finished", top->sprdat & 0x3, 0x0);
    wr_pos(0, (uint16_t)(120 >> 1));    // the copper moves HSTART on
    set_hpos(120);
    ckx("a second match on the line shows it again", top->sprdat & 0x3, 0x1);
    int last = 0;
    for (int i = 0; i < 16; i++) last = next_pixel();
    ckx("all sixteen pixels of it", last & 0x3, 0x1);
    // A DATA write while the sprite is showing goes to the holding
    // register and leaves the pixels on the way out alone.
    reset_chip();
    arm(0, 50, 0xFFFF, 0x0000);
    set_hpos(50);
    (void)next_pixel();
    wr_data(0, 0x0000);
    ckx("a DATA write mid-sprite does not change what is showing",
        top->sprdat & 0x3, 0x1);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
