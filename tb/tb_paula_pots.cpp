// tb_paula_pots.cpp - POTGO, the paddle counters, and the extra button
// inputs.
//
//     make check-paula-pots
//
// WHY THIS EXISTS
//
// Almost nothing used paddles, and almost everything uses these pins as
// the extra mouse buttons: on a standard Amiga mouse the RIGHT button
// is port 0's Y pin and the MIDDLE button is port 0's X pin, read
// through POTGOR. So the plain-input path is the one software hits every
// time it looks at the mouse, and the failure mode is a right button
// that never works -- or, with the OUT bits confused with the DAT bits,
// one that reads as permanently pressed.
#include "Vpaula_pots.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>

static Vpaula_pots *top;
static int fails;

enum { A_POT0DAT = 0x012 >> 1, A_POT1DAT = 0x014 >> 1,
       A_POTGOR = 0x016 >> 1, A_POTGO = 0x034 >> 1 };

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ck16(const char *w, uint16_t got, uint16_t want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %04x want %04x\n", w, got, want); fails++; }
}

static void clk1() { top->clk = 0; top->eval(); top->clk = 1; top->eval(); }

static void wr(int a, uint16_t v) {
    top->addr = a; top->we = 1; top->din = v;
    clk1();
    top->we = 0; top->eval();
}
static uint16_t rd(int a) {
    top->addr = a; top->we = 0; top->eval(); return top->dout;
}

// One scanline.
static void line(int n = 1) {
    for (int i = 0; i < n; i++) {
        top->hsync_tick = 1; clk1();
        top->hsync_tick = 0; clk1();
    }
}

static void reset_chip() {
    top->rst = 1; top->we = 0; top->addr = 0; top->din = 0;
    top->hsync_tick = 0; top->pot_in = 0xF;
    clk1(); clk1();
    top->rst = 0; clk1();
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vpaula_pots;
    reset_chip();

    printf("POTGO output enables and data\n");
    reset_chip();
    ck("every pin is an input after reset", top->pot_oe == 0);
    // OUTLX|DATLX = bits 9|8; drive port 0's X pin high.
    wr(A_POTGO, 0x0300);
    ck("OUTLX made port 0 X an output", (top->pot_oe & 0x1) != 0);
    ck("and nothing else", (top->pot_oe & ~0x1) == 0);
    ck("DATLX drove it high", (top->pot_out & 0x1) != 0);
    wr(A_POTGO, 0x0200);                 // OUTLX set, DATLX clear
    ck("clearing DATLX drives it low", (top->pot_out & 0x1) == 0);
    ck("while it stays an output", (top->pot_oe & 0x1) != 0);

    // Each pair must reach its own pin: OUTLY/OUTRX/OUTRY are bits
    // 11, 13, 15.
    for (int i = 0; i < 4; i++) {
        reset_chip();
        wr(A_POTGO, (uint16_t)(1u << (9 + 2 * i)));
        if (top->pot_oe != (1u << i)) {
            printf("  FAIL OUT bit %d drove pot_oe %x, want %x\n",
                   9 + 2 * i, top->pot_oe, 1u << i);
            fails++;
        } else printf("  ok   POTGO bit %d is pin %d's output enable\n",
                      9 + 2 * i, i);
    }

    printf("\nPOTGOR reads the PINS, not the output register\n");
    reset_chip();
    top->pot_in = 0x0;                   // every pin pulled low
    line(1);
    // DAT bits are 14, 12, 10, 8 and must all read 0.
    ck16("all four pins low reads as zeros in the DAT bits",
         (uint16_t)(rd(A_POTGOR) & 0x5500), 0x0000);
    top->pot_in = 0xF;
    line(1);
    ck16("all four high reads as ones",
         (uint16_t)(rd(A_POTGOR) & 0x5500), 0x5500);

    // The mouse-button case: port 0's Y pin is the right button, so
    // POTGOR bit 10 must follow that one pin and no other.
    reset_chip();
    top->pot_in = 0xF & ~0x2;            // only LY (index 1) low
    line(1);
    ck("the right mouse button on port 0 Y reads as pressed",
       (rd(A_POTGOR) & 0x0400) == 0);
    ck("and the middle button on port 0 X does not",
       (rd(A_POTGOR) & 0x0100) != 0);
    top->pot_in = 0xF & ~0x1;            // only LX low
    line(1);
    ck("the middle button reads as pressed on its own pin",
       (rd(A_POTGOR) & 0x0100) == 0);
    ck("and the right button is released again",
       (rd(A_POTGOR) & 0x0400) != 0);

    // The OUT bits read back what was written.
    reset_chip();
    wr(A_POTGO, 0xAA00);                 // all four OUT bits set
    ck16("the OUT bits read back", (uint16_t)(rd(A_POTGOR) & 0xAA00), 0xAA00);
    // START is a strobe and is never stored. POTGOR's DAT bits read the
    // pins, so a stored START would not show up there -- it would show
    // up as DATLX driving the pin, which is what to check.
    reset_chip();
    wr(A_POTGO, 0x0001);
    ck("START does not read back", (rd(A_POTGOR) & 0x0001) == 0);
    ck("and does not leak into the output data bits", top->pot_out == 0);

    printf("\nthe paddle counters\n");
    reset_chip();
    top->pot_in = 0x0;                   // all pins low: charging
    wr(A_POTGO, 0x0001);                 // START
    line(5);
    ck16("port 0 X counted five scanlines",
         (uint16_t)(rd(A_POT0DAT) & 0x00FF), 5);
    ck16("and port 0 Y the same, in the high byte",
         (uint16_t)(rd(A_POT0DAT) >> 8), 5);
    ck16("port 1 counts on its own register",
         (uint16_t)(rd(A_POT1DAT) & 0x00FF), 5);

    // The two ports are two ports. With every pin low both registers
    // read the same, so that check alone cannot tell POT1DAT from
    // POT0DAT -- drive the two ports differently.
    reset_chip();
    top->pot_in = 0xC;                   // port 1 (bits 3:2) high, port 0 low
    wr(A_POTGO, 0x0001);
    line(6);
    ck16("port 0's pins low counted on POT0DAT", rd(A_POT0DAT), 0x0606);
    ck16("port 1's pins high counted nothing on POT1DAT",
         rd(A_POT1DAT), 0x0000);
    top->pot_in = 0x3;                   // and the other way round
    wr(A_POTGO, 0x0001);
    line(4);
    ck16("and the reverse", rd(A_POT1DAT), 0x0404);
    ck16("with POT0DAT now idle", rd(A_POT0DAT), 0x0000);

    // A pin that has gone high stops counting -- that is the measurement.
    // Set up from scratch: the block above resets the chip, and a test
    // that silently inherits another's state stops testing what it says.
    reset_chip();
    top->pot_in = 0x0;
    wr(A_POTGO, 0x0001);
    line(5);
    top->pot_in = 0x1;                   // LX high, the others still low
    line(4);
    ck16("a pin that has charged stops its counter",
         (uint16_t)(rd(A_POT0DAT) & 0x00FF), 5);
    ck16("while the others keep going",
         (uint16_t)(rd(A_POT0DAT) >> 8), 9);

    // START restarts them all.
    wr(A_POTGO, 0x0001);
    ck16("START zeroes the counters", rd(A_POT0DAT), 0x0000);

    // They saturate rather than wrapping: a paddle at one end must not
    // read as the other.
    reset_chip();
    top->pot_in = 0x0;
    wr(A_POTGO, 0x0001);
    line(300);
    ck16("the counter saturates at 255",
         (uint16_t)(rd(A_POT0DAT) & 0x00FF), 255);

    // A pin being driven as an output is not a measurement.
    reset_chip();
    top->pot_in = 0x0;
    wr(A_POTGO, 0x0200);                 // OUTLX: port 0 X is an output
    wr(A_POTGO, 0x0201);                 // and START
    line(6);
    ck16("a pin driven as an output does not count",
         (uint16_t)(rd(A_POT0DAT) & 0x00FF), 0);
    ck16("but an input pin still does",
         (uint16_t)(rd(A_POT0DAT) >> 8), 6);

    printf("\nreset\n");
    reset_chip();
    top->pot_in = 0x0;
    wr(A_POTGO, 0x0001);
    line(7);
    wr(A_POTGO, 0xAA00);
    ck("counters are running before reset", (rd(A_POT0DAT) & 0xFF) != 0);
    top->rst = 1; clk1(); clk1(); top->rst = 0; clk1();
    ck16("reset clears the counters", rd(A_POT0DAT), 0x0000);
    ck("and releases every pin", top->pot_oe == 0);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
