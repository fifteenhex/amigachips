// tb_akiko_io.cpp - the CD32's joypad buttons, keyboard and indicators.
//
//     make check-akiko_io
//
// Three things here are worth a testbench and one of them is the whole
// reason this block exists separately.
//
//   * the fire buttons and the keyboard lines are read back AS PINS.
//     The test that matters is the one where the chip is driving a
//     keyboard line and the pin says something else: a layer that read
//     back its own drive would pass every other check here.
//   * reset leaves the audio MUTED. A console that came up unmuted
//     would put whatever the DAC's inputs happened to be through an
//     amplifier and a television.
//   * an interrupt arriving in the same cycle as the write that clears
//     the previous one must not be lost. That is a one-line rule and
//     the machine hangs if it is wrong, waiting for an interrupt that
//     already happened.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

#include "Vakiko_io.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>

static Vakiko_io *top;
static int fails;

enum { STATUS = 0x0020, CONTROL = 0x0022, INTENA = 0x0024, INTREQ = 0x0026 };

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckx(const char *w, long got, long want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %ld want %ld\n", w, got, want); fails++; }
}

static void tick() {
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
}

static void wr(int a, int v) {
    top->addr = a; top->sel = 1; top->we = 1; top->din = v;
    tick();
    top->sel = 0; top->we = 0; top->eval();
}

static int rd(int a) {
    top->addr = a; top->sel = 1; top->we = 0; top->eval();
    int v = top->dout;
    top->sel = 0; top->eval();
    return v;
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vakiko_io;

    top->clk = 0; top->rst = 1;
    top->addr = 0; top->sel = 0; top->we = 0; top->din = 0;
    top->fire0_n = 1; top->fire1_n = 1;
    top->kb_clk_in = 1; top->kb_dat_in = 1;
    top->int_set = 0;
    tick(); tick();
    top->rst = 0; top->eval();

    printf("\nout of reset\n");
    ck("the audio is MUTED", top->mute_n == 0);
    ck("the light is off", top->led_n == 1);
    ck("neither keyboard line is pulled", top->kb_clk_pull == 0 &&
                                          top->kb_dat_pull == 0);
    ckx("no interrupt is asserted",
        (top->int6_pull << 2) | (top->int3_pull << 1) | top->int2_pull, 0);

    printf("\nthe fire buttons are pins, and active low\n");
    ckx("nothing pressed: both bits high", rd(STATUS) & 3, 3);
    top->fire0_n = 0; top->eval();
    ckx("pad 0 pressed", rd(STATUS) & 3, 2);
    top->fire1_n = 0; top->eval();
    ckx("both pressed", rd(STATUS) & 3, 0);
    top->fire0_n = 1; top->eval();
    ckx("pad 0 released -- no latch, so it reads released",
        rd(STATUS) & 3, 1);
    top->fire1_n = 1; top->eval();

    printf("\nthe keyboard lines are read back AS PINS\n");
    // Pull both low, and present the OPPOSITE level on the pins. A
    // layer that read back its own drive would report low here; the
    // pins are high, and the pins are what software must see.
    wr(CONTROL, 0x0c);                 // drive KDAT and KCLK
    ck("the chip is pulling both", top->kb_clk_pull == 1 &&
                                   top->kb_dat_pull == 1);
    top->kb_clk_in = 1; top->kb_dat_in = 1; top->eval();
    ckx("and the status register reports the PINS, not the drive",
        (rd(STATUS) >> 2) & 3, 3);
    top->kb_clk_in = 0; top->kb_dat_in = 0; top->eval();
    ckx("the pins low: now it reports low", (rd(STATUS) >> 2) & 3, 0);
    // One bit at a time, so that the two drives are told apart: with
    // both set or both clear a swap of them is invisible.
    wr(CONTROL, 0x04);
    ck("the KDAT bit pulls KDAT and not KCLK",
       top->kb_dat_pull == 1 && top->kb_clk_pull == 0);
    wr(CONTROL, 0x08);
    ck("the KCLK bit pulls KCLK and not KDAT",
       top->kb_clk_pull == 1 && top->kb_dat_pull == 0);

    // The keyboard holding a line down while the chip is not pulling
    // it is the other half of the same property.
    wr(CONTROL, 0x00);
    ck("the chip has let go", top->kb_clk_pull == 0 && top->kb_dat_pull == 0);
    ckx("and still reports what the keyboard is doing",
        (rd(STATUS) >> 2) & 3, 0);
    top->kb_clk_in = 1; top->kb_dat_in = 1; top->eval();

    printf("\nthe light and the mute are register bits\n");
    // Each bit is 1 for "the function named on the pin is ACTIVE", so
    // the mute bit set means muted and the pin, being _MUTE, goes low.
    wr(CONTROL, 0x03);
    ck("the LED bit lights it", top->led_n == 0);
    ck("the mute bit mutes", top->mute_n == 0);
    wr(CONTROL, 0x01);
    ck("clearing the mute bit unmutes", top->mute_n == 1);
    ck("and the light stays on", top->led_n == 0);
    ckx("the control register reads back", rd(CONTROL) & 0xf, 0x1);
    wr(CONTROL, 0x02);
    ck("the light off and muted again", top->led_n == 1 && top->mute_n == 0);
    wr(CONTROL, 0x00);

    printf("\nthe interrupts: enabled, pending, asserted low\n");
    top->int_set = 0x1; tick(); top->int_set = 0; top->eval();
    ckx("a request is pending", rd(INTREQ) & 7, 1);
    ck("but not asserted, because it is not enabled", top->int2_pull == 0);
    wr(INTENA, 0x1);
    ck("enabling it asserts /INT2", top->int2_pull == 1);
    ck("and not the other two", top->int3_pull == 0 && top->int6_pull == 0);

    wr(INTREQ, 0x1);
    ckx("writing the bit clears it", rd(INTREQ) & 7, 0);
    ck("and releases the line", top->int2_pull == 0);

    printf("\neach line is its own\n");
    wr(INTENA, 0x7);
    top->int_set = 0x2; tick(); top->int_set = 0; top->eval();
    ck("/INT3 only", top->int3_pull == 1 && top->int2_pull == 0 &&
                     top->int6_pull == 0);
    top->int_set = 0x4; tick(); top->int_set = 0; top->eval();
    ck("/INT6 as well now", top->int6_pull == 1 && top->int3_pull == 1);
    wr(INTREQ, 0x7);
    ckx("all cleared", (top->int6_pull << 2) | (top->int3_pull << 1) |
                       top->int2_pull, 0);

    printf("\na request arriving as the clear is written is NOT lost\n");
    // Set and clear in the same cycle: the rule is that set wins, and
    // the failure if it does not is a machine waiting forever for an
    // interrupt that already happened.
    top->int_set = 0x1;
    top->addr = INTREQ; top->sel = 1; top->we = 1; top->din = 0x1;
    tick();
    top->sel = 0; top->we = 0; top->int_set = 0; top->eval();
    ckx("still pending", rd(INTREQ) & 7, 1);
    ck("and still asserted", top->int2_pull == 1);

    printf("\nand a write without the select is not a write\n");
    wr(CONTROL, 0x01);                 // the light on, as a starting state
    top->addr = CONTROL; top->sel = 0; top->we = 1; top->din = 0x02;
    tick();
    top->we = 0; top->eval();
    // 0x01 is the light on and the mute bit clear, so unmuted.
    ck("the register did not change", top->led_n == 0 && top->mute_n == 1);
    wr(CONTROL, 0x00);

    printf("\nthis chip answers only for its own registers\n");
    top->addr = 0x0100; top->sel = 1; top->we = 0; top->eval();
    ck("an address that is not ours: not driving", top->dout_oe == 0);
    top->addr = STATUS; top->eval();
    ck("one that is: driving", top->dout_oe == 1);
    top->we = 1; top->eval();
    ck("and not on a write", top->dout_oe == 0);
    top->we = 0; top->sel = 0; top->eval();
    ck("nor without a select", top->dout_oe == 0);

    printf("\nand it answers even when the value is zero\n");
    // Which is the whole reason dout_oe exists: every register here
    // reads zero in some state, and zero is what a cycle to somebody
    // else looks like.
    wr(INTENA, 0x0);
    wr(INTREQ, 0x7);
    top->addr = INTREQ; top->sel = 1; top->we = 0; top->eval();
    ckx("the value is zero", top->dout & 7, 0);
    ck("and it is still answering", top->dout_oe == 1);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
