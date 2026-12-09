// tb_denise_mouse.cpp - the four quadrature counters behind JOY0DAT and
// JOY1DAT.
//
//     make check-denise_mouse
//
// WHY THIS EXISTS
//
// There is no "mouse moved" flag and no interrupt: the whole mouse
// driver is a periodic read of two registers and a subtraction. So the
// only things that can be wrong are the direction, the register layout,
// and the counting rate -- and all three produce a mouse that moves,
// just not correctly.
//
// The counting rate matters for a reason beyond sensitivity: a DIGITAL
// JOYSTICK uses the same pins, with each switch driving ONE of an axis's
// two lines, and software reads bit 1 and bit 1 XOR bit 0. That works
// only if every transition of either line counts and the low two bits are
// the lines' state; a counter that counted one line's edges lost one
// direction per axis in every joystick game, and the mouse looked fine.
#include "Vdenise_mouse.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>

static Vdenise_mouse *top;
static int fails;

enum { A_JOY0DAT = 0x00A >> 1, A_JOY1DAT = 0x00C >> 1, A_JOYTEST = 0x036 >> 1 };

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ck16(const char *w, uint16_t got, uint16_t want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %04x want %04x\n", w, got, want); fails++; }
}

static void clk1() { top->clk = 0; top->eval(); top->clk = 1; top->eval(); }
static void settle() { for (int i = 0; i < 4; i++) clk1(); }

static void wr(int a, uint16_t v) {
    top->addr = a; top->we = 1; top->din = v;
    clk1();
    top->we = 0; top->eval();
}
static uint16_t rd(int a) {
    top->addr = a; top->we = 0; top->eval(); return top->dout;
}

// Set one axis's quadrature pair and let it propagate.
static void set_quad(int axis, int a, int b) {
    if (a) top->quad_a |= (1 << axis); else top->quad_a &= ~(1 << axis);
    if (b) top->quad_b |= (1 << axis); else top->quad_b &= ~(1 << axis);
    settle();
}

// One full quadrature cycle forwards: 00 -> 10 -> 11 -> 01 -> 00.
// Two A edges, so two counts.
static void step_fwd(int axis) {
    set_quad(axis, 1, 0);
    set_quad(axis, 1, 1);
    set_quad(axis, 0, 1);
    set_quad(axis, 0, 0);
}
// And backwards: 00 -> 01 -> 11 -> 10 -> 00.
static void step_rev(int axis) {
    set_quad(axis, 0, 1);
    set_quad(axis, 1, 1);
    set_quad(axis, 1, 0);
    set_quad(axis, 0, 0);
}

static void reset_chip() {
    top->rst = 1; top->we = 0; top->addr = 0; top->din = 0;
    top->quad_a = 0; top->quad_b = 0;
    clk1(); clk1();
    top->rst = 0; settle();
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vdenise_mouse;
    reset_chip();

    printf("the counters start at zero\n");
    ck16("JOY0DAT is zero", rd(A_JOY0DAT), 0x0000);
    ck16("JOY1DAT is zero", rd(A_JOY1DAT), 0x0000);

    printf("\nmovement in each direction\n");
    reset_chip();
    step_fwd(0);
    ck16("one quadrature cycle forward counts four, a transition each",
         (uint16_t)(rd(A_JOY0DAT) & 0xFF), 4);
    step_fwd(0);
    ck16("and another four", (uint16_t)(rd(A_JOY0DAT) & 0xFF), 8);
    step_rev(0);
    ck16("a cycle backward counts four the other way",
         (uint16_t)(rd(A_JOY0DAT) & 0xFF), 4);
    step_rev(0); step_rev(0);
    ck16("and past zero it wraps", (uint16_t)(rd(A_JOY0DAT) & 0xFF), 0xFC);

    printf("\nthe register layout\n");
    reset_chip();
    for (int i = 0; i < 3; i++) step_fwd(0);     // port 0 X: +12
    for (int i = 0; i < 2; i++) step_fwd(1);     // port 0 Y: +8
    ck16("port 0 X is the low byte", (uint16_t)(rd(A_JOY0DAT) & 0xFF), 12);
    ck16("port 0 Y is the high byte", (uint16_t)(rd(A_JOY0DAT) >> 8), 8);
    ck16("and port 1 is untouched", rd(A_JOY1DAT), 0x0000);

    reset_chip();
    for (int i = 0; i < 5; i++) step_fwd(2);     // port 1 X
    step_fwd(3);                                 // port 1 Y
    ck16("port 1 X is its own low byte", (uint16_t)(rd(A_JOY1DAT) & 0xFF), 20);
    ck16("port 1 Y is its own high byte", (uint16_t)(rd(A_JOY1DAT) >> 8), 4);
    ck16("and port 0 is untouched", rd(A_JOY0DAT), 0x0000);

    printf("\nthe four axes are independent\n");
    bool indep = true;
    for (int axis = 0; axis < 4; axis++) {
        reset_chip();
        step_fwd(axis);
        uint32_t both = ((uint32_t)rd(A_JOY1DAT) << 16) | rd(A_JOY0DAT);
        uint32_t want = 4u << (8 * axis);
        if (both != want) {
            printf("  FAIL axis %d gave %08x, want %08x\n", axis, both, want);
            fails++; indep = false;
        }
    }
    if (indep) printf("  ok   each axis moves only its own counter\n");

    printf("\nthe low bits are the lines: a joystick\n");
    //
    // Each of a joystick's switches is on one line of an axis; software
    // reads bit 1 and bit 1 ^ bit 0. So each line ALONE must change the
    // reading: bit 1 follows B and bit 1 ^ bit 0 follows A.
    reset_chip();
    bool joy_ok = true;
    for (int st = 0; st < 4; st++) {
        int a = st & 1, b = st >> 1;
        set_quad(2, a, b);
        int v = rd(A_JOY1DAT) & 3;
        int bit1 = v >> 1, x = (v >> 1) ^ (v & 1);
        if (bit1 != b || x != a) {
            printf("  FAIL A=%d B=%d read %d%d\n", a, b, v >> 1, v & 1);
            fails++; joy_ok = false;
        }
    }
    if (joy_ok)
        printf("  ok   bit 1 follows line B and bit 1 ^ bit 0 follows line A\n");
    // and a switch closing and opening again leaves the counter as it was
    reset_chip();
    set_quad(2, 0, 1); set_quad(2, 0, 0);
    set_quad(2, 1, 0); set_quad(2, 0, 0);
    ck16("a switch on either line and off again leaves it where it was",
         rd(A_JOY1DAT), 0x0000);

    printf("\nJOYTEST loads the counters\n");
    reset_chip();
    wr(A_JOYTEST, 0x5B3F);
    // bits 7..2 and 15..10 only: the low two of each are the lines (0 here)
    ck16("port 0 takes the written upper six bits of each byte", rd(A_JOY0DAT), 0x583C);
    ck16("and so does port 1", rd(A_JOY1DAT), 0x583C);
    // And counting continues from there.
    step_fwd(0);
    ck16("counting continues from the loaded value",
         (uint16_t)(rd(A_JOY0DAT) & 0xFF), 0x40);

    printf("\nreset\n");
    reset_chip();
    for (int i = 0; i < 4; i++) step_fwd(0);
    ck("the counter has moved before reset", (rd(A_JOY0DAT) & 0xFF) != 0);
    top->rst = 1; clk1(); clk1(); top->rst = 0; settle();
    ck16("reset zeroes every counter", rd(A_JOY0DAT), 0x0000);
    ck16("including port 1", rd(A_JOY1DAT), 0x0000);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
