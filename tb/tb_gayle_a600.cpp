// tb_gayle_a600.cpp - Gayle on a 68000 bus, which is the A600's.
//
//     make check-gayle_a600
//
// WHY THIS EXISTS
//
// The A1200's Gayle terminates a cycle with /DSACK0 and /DSACK1 -- a
// port SIZE, because a 68EC020 asks for up to 32 bits and has to be
// told how wide what it reached actually is. The A600 has a 68000,
// which has no such pin and no such question, so the same chip
// terminates with /DTACK.
//
// Both halves are in `gayle.sv` behind one parameter, and this file is
// here so that the 68000 half has a top module and a testbench rather
// than being dead code behind a default. The decode itself is tested
// in tb_gayle.cpp and is not repeated.
#include "Vgayle_a600.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>

static Vgayle_a600 *top;
static int fails;

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}

static void clk1() { top->clk = 0; top->eval(); top->clk = 1; top->eval(); }

static void idle() {
    top->as_n = 1; top->uds_n = 1; top->lds_n = 1; top->eval();
}
static void at(uint32_t byte_addr, bool is_read = true) {
    top->addr = byte_addr >> 1;
    top->rw = is_read ? 1 : 0;
    top->as_n = 0; top->uds_n = 0; top->lds_n = 0;
    top->eval();
}
static void reset_chip() {
    top->rst = 1; top->ovl = 0; top->ide_intrq = 0; top->cc_cd1_n = 1; top->cc_cd2_n = 1;
    top->cc_bvd1_n = 1; top->cc_bvd2_n = 1;
    top->cc_wp_n = 1; top->cc_busy_n = 1;
    top->ds_n = 0; top->a0 = 0;
    top->din = 0;
    idle();
    clk1(); clk1();
    top->rst = 0; clk1();
    idle();
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vgayle_a600;
    reset_chip();

    printf("a 68000 bus is terminated with /DTACK\n");
    at(0x000000);
    ck("chip RAM is acknowledged", top->dtack_pull);
    at(0xF80000);
    ck("ROM is acknowledged", top->dtack_pull);
    at(0xDA0000);
    ck("an IDE access is acknowledged, so no wait states are needed",
       top->dtack_pull);
    at(0xDE1000);
    ck("and so is the ID register", top->dtack_pull);
    at(0xDF0000);
    ck("and the custom chips", top->dtack_pull);

    // THE CIAs ARE THE EXCEPTION, and it is the same exception on both
    // parts: a /VPA cycle is terminated by the 68000 itself, and a
    // /DTACK there would end it before E had come round.
    at(0xBFE001);
    ck("but a CIA cycle is left to the 68000", !top->dtack_pull);
    at(0x400000);
    ck("and nothing answers for unmapped space", !top->dtack_pull);
    idle();
    ck("nothing is acknowledged with no cycle in progress",
       !top->dtack_pull);

    // The decode is the A1200's, which is the point of one chip with a
    // parameter: a few spot checks that it is the same part.
    printf("\nand the decode is the same chip's\n");
    reset_chip();
    at(0x000000);
    ck("chip RAM is selected", !top->rame_n);
    at(0xF80000);
    ck("the ROM is selected", !top->rome_n);
    at(0xDF0000);
    ck("the custom chips are selected", !top->rgae_n);
    at(0xBFE001);
    ck("and the CIAs get /VPA", !top->vpa_n);
    at(0xDA0000);
    ck("the IDE task file is selected", !top->ide_cs1_n);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
