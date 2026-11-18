// tb_gayle_pcmcia.cpp - the credit-card slot's pins.
//
//     make check-gayle_pcmcia
//
// Three things here are the point, and all three are about not
// damaging a card.
//
//   * TWO card-detect pins mean a card is present only when BOTH are
//     low. They sit at opposite corners of the connector, so one low
//     is a card going in, coming out, or in crooked -- and a slot that
//     powered up its buffers on one detect would enable a card whose
//     other row of contacts had not met yet.
//   * the buffers need a card AND software's permission, and come up
//     OFF with the card held in reset.
//   * no strobe reaches an empty slot, and the memory and I/O strobes
//     are never both asserted.
//
// The status pins are read AS PINS, which the tests check by moving
// them while the slot is idle and reading the register: a latch would
// report a condition the card had moved on from, and for the battery
// bits that means reporting a dead cell after the user changed it.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

#include "Vgayle_pcmcia.h"
#include "verilated.h"
#include <cstdio>

static Vgayle_pcmcia *top;
static int fails;

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckx(const char *w, long got, long want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got $%04lx want $%04lx\n", w, got, want); fails++; }
}

// The two control bits come from Gayle's configuration register, not
// from a decode in here: Gayle owns the register map, and a second
// decode would have two things answering one address.
static void ctrl(int reset, int ena) {
    top->card_reset = reset; top->card_ena = ena; top->eval();
}

// The status bus this block hands to Gayle to place in $DA8000.
static int status() { return top->status; }

// All six status pins released: no card, nothing asserted.
static void no_card() {
    top->cd1_n = 1; top->cd2_n = 1;
    top->bvd1_n = 1; top->bvd2_n = 1;
    top->wp_n = 1; top->busy_n = 1;
    top->eval();
}

static void seat_card() { top->cd1_n = 0; top->cd2_n = 0; top->eval(); }

// The four strobes as a nibble, active high: {IOWR, IORD, WE, OE}.
static int strobes() {
    return ((top->iowr_n ? 0 : 8) | (top->iord_n ? 0 : 4)
          | (top->we_n   ? 0 : 2) | (top->oe_n   ? 0 : 1));
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vgayle_pcmcia;

    top->a0 = 0; top->as_n = 1; top->ds_n = 1; top->rw = 1;
    top->card_reset = 1; top->card_ena = 0;
    top->mem_window = 0; top->attr_window = 0; top->io_window = 0;
    no_card();
    top->eval();

    printf("\nout of reset, with nothing in the slot\n");
    ck("the card is held in reset", top->cc_reset == 1);
    ck("and its buffers are off", top->cc_ena_n == 1);
    ck("no card is reported", top->present == 0);
    ckx("and no strobe is asserted", strobes(), 0);

    printf("\nONE card detect is not a card\n");
    // Which is the whole reason there are two of them.
    top->cd1_n = 0; top->eval();
    ck("detect 1 alone: not present", top->present == 0);
    ckx("but it is visible in the status bus", status() & 1, 1);
    top->cd1_n = 1; top->cd2_n = 0; top->eval();
    ck("detect 2 alone: not present", top->present == 0);
    ckx("and visible on its own bit", (status() >> 1) & 1, 1);

    printf("\nboth are\n");
    seat_card();
    ck("present", top->present == 1);
    ck("and `present` says so", top->present == 1);
    ckx("with both detect bits set", status() & 3, 3);

    printf("\nthe buffers need the card AND software's permission\n");
    ck("a card alone is not enough", top->cc_ena_n == 1);
    ctrl(1, 1);                          // enable, reset still held
    ck("the bit alone with a card: buffers on", top->cc_ena_n == 0);
    no_card();
    ck("and the card removed turns them off again", top->cc_ena_n == 1);
    seat_card();
    ck("back on when it is replaced", top->cc_ena_n == 0);

    printf("\nand reset is software's to release\n");
    ck("still held", top->cc_reset == 1);
    ctrl(0, 1);                          // released, buffers on
    ck("released", top->cc_reset == 0);
    ck("with the buffers still on", top->cc_ena_n == 0);

    printf("\nthe status pins are read AS PINS\n");
    // Moved while the slot is idle. A latch would hold the old level.
    top->bvd1_n = 0; top->eval();
    ckx("a dead battery shows at once", (status() >> 2) & 1, 1);
    top->bvd1_n = 1; top->eval();
    ckx("and clears when the cell is changed", (status() >> 2) & 1, 0);
    top->wp_n = 0; top->eval();
    ckx("write protect likewise", (status() >> 4) & 1, 1);
    top->wp_n = 1; top->eval();
    top->busy_n = 0; top->eval();
    ckx("and busy", (status() >> 5) & 1, 1);
    top->busy_n = 1; top->eval();
    top->bvd2_n = 0; top->eval();
    ckx("the second battery bit is its own", (status() >> 3) & 1, 1);
    top->bvd2_n = 1; top->eval();

    printf("\nthe memory strobes, on a memory cycle\n");
    top->as_n = 0; top->ds_n = 0; top->mem_window = 1;
    top->rw = 1; top->eval();
    ckx("a read asserts /OE and nothing else", strobes(), 0x1);
    top->rw = 0; top->eval();
    ckx("a write asserts /WE and nothing else", strobes(), 0x2);

    printf("\nand attribute memory is memory: the same strobes reach it\n");
    // A card's identification and configuration live there, and they
    // are read with /OE like any other memory -- what distinguishes
    // them is /REG, not a different strobe.
    top->mem_window = 0; top->attr_window = 1; top->rw = 1; top->eval();
    ckx("a read of attribute memory asserts /OE", strobes(), 0x1);
    top->rw = 0; top->eval();
    ckx("and a write asserts /WE", strobes(), 0x2);
    top->attr_window = 0; top->mem_window = 1; top->rw = 1; top->eval();

    printf("\nthe I/O strobes, on an I/O cycle\n");
    top->mem_window = 0; top->io_window = 1;
    top->rw = 1; top->eval();
    ckx("a read asserts /IORD", strobes(), 0x4);
    top->rw = 0; top->eval();
    ckx("a write asserts /IOWR", strobes(), 0x8);

    printf("\nand /REG picks the card's attribute space\n");
    // Its identification and configuration, as against its common
    // memory -- and an I/O cycle is a cycle to its register space, so
    // that counts too.
    top->io_window = 0; top->mem_window = 1; top->attr_window = 0;
    top->eval();
    ck("common memory: /REG released", top->reg_n == 1);
    top->mem_window = 0; top->attr_window = 1; top->eval();
    ck("attribute memory: asserted", top->reg_n == 0);
    top->attr_window = 0; top->io_window = 1; top->eval();
    ck("and an I/O cycle too", top->reg_n == 0);

    printf("\nno strobe reaches an empty slot\n");
    // A strobe into an empty slot is a strobe into a connector.
    top->mem_window = 1; top->io_window = 0; top->rw = 1; top->eval();
    ckx("with a card, a read strobes", strobes(), 0x1);
    no_card();
    ckx("with none, nothing does", strobes(), 0x0);
    seat_card();

    printf("\nnor one whose buffers are off\n");
    ctrl(1, 0);                          // reset held, buffers off
    top->as_n = 0; top->ds_n = 0; top->mem_window = 1; top->rw = 1;
    top->eval();
    ckx("nothing strobes", strobes(), 0x0);
    ctrl(0, 1);                          // reset released, buffers on
    top->as_n = 0; top->ds_n = 0; top->mem_window = 1; top->rw = 1;
    top->eval();
    ckx("and with them on it does", strobes(), 0x1);

    printf("\nnor outside the data phase\n");
    top->ds_n = 1; top->eval();
    ckx("no /DS, no strobe", strobes(), 0x0);
    top->ds_n = 0; top->as_n = 1; top->eval();
    ckx("no cycle, no strobe", strobes(), 0x0);
    top->as_n = 0; top->eval();

    printf("\nthe slot's A0 follows the address\n");
    // A card's 8-bit cycles need it, and a 16-bit Amiga bus does not
    // carry it.
    top->a0 = 0; top->eval();
    ck("even", top->cc_a0 == 0);
    top->a0 = 1; top->eval();
    ck("odd", top->cc_a0 == 1);

    printf("\nthe status bus reads zero with an empty slot\n");
    // Which is why Gayle places it rather than this block answering:
    // every bit here is zero with no card, and zero is what a cycle to
    // somebody else looks like. The "this chip is answering" decision
    // belongs with the register map, which is Gayle's.
    no_card();
    ckx("all six bits clear", status(), 0);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
