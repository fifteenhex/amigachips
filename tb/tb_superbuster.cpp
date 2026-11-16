// tb_superbuster.cpp - the A3000/A4000 Zorro III bus controller.
//
//     make check-superbuster
//
// The arbitration is Buster's and is tested there; what is tested here
// is what makes this a different chip:
//
//   * THE MULTIPLEXED CYCLE. The address goes out on the data lines
//     first, so the data buffers MUST be off while it is there -- two
//     things driving the same wires otherwise -- and the address has to
//     be latched exactly once, at the start.
//
//   * ZORRO II COMPATIBILITY. The same connector carries both
//     protocols and the choice is made per cycle. A Zorro II cycle has
//     no address phase at all: the address has its own pins.
//
//   * MULTIPLE TRANSFER CYCLES, which are the reason a Zorro III card
//     can move a block faster than a Zorro II one: more data without
//     another address phase.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

#include "Vsuperbuster.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>

static Vsuperbuster *top;
static int fails;

enum { P_IDLE = 0, P_ADDR = 1, P_DATA = 2, P_MULTI = 3 };

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckx(const char *w, long got, long want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %ld want %ld\n", w, got, want); fails++; }
}

// What happened during a cycle, collected from inside the clock: the
// latch pulse and the buffer enable are single-clock things and are
// gone by the time a loop body looks at them.
static int latches, doe_during_addr, doe_during_data, mtacks;

static void clk1() {
    top->clk = 0; top->eval(); top->clk = 1; top->eval();
    if (top->addr_latch) latches++;
    if (top->phase == P_ADDR && top->doe) doe_during_addr++;
    if ((top->phase == P_DATA || top->phase == P_MULTI) && top->doe)
        doe_during_data++;
    if (!top->mtack_n) mtacks++;
}

static void clear() {
    latches = doe_during_addr = doe_during_data = mtacks = 0;
}

static void reset_chip() {
    top->rst = 1;
    top->br_n = 0x7F; top->cpu_bg_n = 1; top->bgack_n = 1;
    top->as_n = 1; top->dtack_n = 1; top->rw = 1;
    top->fcs_n = 1; top->z3_cycle = 0; top->slave_n = 1; top->mtcr_n = 1;
    clear();
    clk1(); clk1();
    top->rst = 0; clk1();
    clear();
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vsuperbuster;
    reset_chip();

    // ---- a Zorro III cycle ----------------------------------------------------
    printf("a Zorro III cycle has an address phase\n");
    ckx("idle to start with", top->phase, P_IDLE);
    ck("and the data buffers are off", top->doe == 0);

    top->z3_cycle = 1; top->fcs_n = 0; top->eval();
    clk1();
    ckx("/FCS falling starts the address phase", top->phase, P_ADDR);
    ckx("and the address is latched, once", latches, 1);
    ck("the data buffers are OFF while the address is on the bus",
       top->doe == 0);

    clk1();
    ckx("then comes the data phase", top->phase, P_DATA);
    ck("and now the buffers are on", top->doe == 1);
    ckx("the address was latched once and not again", latches, 1);

    // The cycle runs until /FCS goes away.
    for (int i = 0; i < 5; i++) clk1();
    ckx("the cycle lasts as long as /FCS is low", top->phase, P_DATA);
    ckx("and the address is still latched only once", latches, 1);
    ckx("the buffers were never on during the address phase",
        doe_during_addr, 0);

    top->fcs_n = 1; top->eval();
    clk1();
    ckx("/FCS rising ends it", top->phase, P_IDLE);
    ck("and the buffers go off", top->doe == 0);

    // ---- a Zorro II cycle -----------------------------------------------------
    //
    // The same connector, the other protocol, decided per cycle. A
    // Zorro II card's address has its own pins, so there is nothing to
    // multiplex and no address phase to sequence.
    printf("\na Zorro II cycle has none\n");
    reset_chip();
    top->z3_cycle = 0; top->fcs_n = 0; top->eval();
    clk1();
    ckx("it goes straight to the data phase", top->phase, P_DATA);
    ckx("nothing is latched", latches, 0);
    ck("and the buffers are on immediately", top->doe == 1);
    top->fcs_n = 1; top->eval();
    clk1();
    ckx("and it ends with /FCS", top->phase, P_IDLE);

    // The Zorro II strobe is passed through, because a Zorro II card in
    // an A3000 slot still expects /AS to arrive.
    reset_chip();
    top->z3_cycle = 0; top->as_n = 0; top->eval();
    ck("/CCS follows /AS on a Zorro II cycle", top->ccs_n == 0);
    top->as_n = 1; top->eval();
    ck("and releases with it", top->ccs_n == 1);
    top->z3_cycle = 1; top->as_n = 0; top->eval();
    ck("but not on a Zorro III cycle, which does not use it",
       top->ccs_n == 1);
    top->as_n = 1; top->eval();

    // ---- multiple transfer cycles ---------------------------------------------
    //
    // The reason a Zorro III card can move a block faster: more data
    // without another address phase. Only for a card that has CLAIMED
    // the cycle -- /SLAVE -- because otherwise there is nobody to
    // transfer with.
    printf("\nmultiple transfer cycles\n");
    reset_chip();
    top->z3_cycle = 1; top->fcs_n = 0; top->eval();
    clk1();                              // address phase
    clk1();                              // data phase
    ckx("in the data phase", top->phase, P_DATA);
    clear();
    top->mtcr_n = 0; top->eval();        // ...but no /SLAVE
    for (int i = 0; i < 4; i++) clk1();
    ckx("a request without /SLAVE is not acknowledged", mtacks, 0);
    ckx("and the cycle stays in its data phase", top->phase, P_DATA);

    top->slave_n = 0; top->eval();
    clk1();
    ckx("with /SLAVE, the transfer is granted", top->phase, P_MULTI);
    ck("and acknowledged", mtacks > 0);
    ckx("without another address phase", latches, 0);
    ck("the buffers stay on", top->doe == 1);

    clear();
    for (int i = 0; i < 4; i++) clk1();
    ck("more requests, more transfers", mtacks >= 4);
    ckx("and still no second address phase", latches, 0);

    top->mtcr_n = 1; top->eval();
    clk1();
    ckx("when the card stops asking, the cycle returns to data",
        top->phase, P_DATA);
    top->fcs_n = 1; top->eval();
    clk1();
    ckx("and ends normally", top->phase, P_IDLE);

    // A ZORRO II CYCLE CANNOT BURST. Multiple transfers are a Zorro
    // III feature; a Zorro II card has no /MTCR pin at all, so the
    // signal on it means nothing and acting on it would put the
    // controller in a state the card knows nothing about.
    reset_chip();
    top->z3_cycle = 0; top->fcs_n = 0; top->slave_n = 0; top->eval();
    clk1();
    ckx("a Zorro II cycle is in its data phase", top->phase, P_DATA);
    clear();
    top->mtcr_n = 0; top->eval();
    for (int i = 0; i < 5; i++) clk1();
    ckx("and /MTCR does nothing there", top->phase, P_DATA);
    ckx("nothing is acknowledged", mtacks, 0);
    top->mtcr_n = 1; top->fcs_n = 1; top->slave_n = 1; top->eval();
    clk1();

    // A multiple-transfer cycle still ends when /FCS does: the cycle
    // frame is what owns the bus, not the burst.
    reset_chip();
    top->z3_cycle = 1; top->fcs_n = 0; top->slave_n = 0; top->eval();
    clk1(); clk1();
    top->mtcr_n = 0; top->eval();
    clk1();
    ckx("in a burst", top->phase, P_MULTI);
    top->fcs_n = 1; top->eval();
    clk1();
    ckx("/FCS rising ends the burst too", top->phase, P_IDLE);
    ck("and the buffers go off", top->doe == 0);

    // ---- the buffers and /OWN --------------------------------------------------
    printf("\nthe buffers and who owns the bus\n");
    reset_chip();
    top->z3_cycle = 1; top->fcs_n = 0; top->rw = 1; top->eval();
    clk1(); clk1();
    ck("a read points the buffers towards the card", top->ddir == 1);
    top->rw = 0; top->eval();
    ck("a write points them the other way", top->ddir == 0);
    top->fcs_n = 1; top->eval(); clk1();

    ck("/OWN is released while the CPU has the bus", top->own_n == 1);
    top->bgack_n = 0; top->eval();
    ck("and asserted when a card takes it", top->own_n == 0);
    top->bgack_n = 1; top->eval();
    ck("released when it gives it back", top->own_n == 1);

    // ---- the arbiter is still in there -----------------------------------------
    //
    // One check only: it is Buster, instantiated rather than copied,
    // and tb_buster tests it properly.
    printf("\nthe arbiter inside\n");
    reset_chip();
    top->br_n = 0x7F & ~(1 << 2); top->eval();
    ck("a card's request reaches the CPU", top->cpu_br_n == 0);
    for (int i = 0; i < 10; i++) {
        top->cpu_bg_n = top->cpu_br_n; top->eval();
        clk1();
    }
    ckx("and it is granted", (top->bg_n >> 2) & 1, 0);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
