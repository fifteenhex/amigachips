// tb_buster.cpp - the A2000's Zorro II bus arbiter.
//
//     make check-buster
//
// Bus arbitration is one of those things where a wrong implementation
// works on a quiet machine and fails on a busy one, so the checks here
// are about the cases that only happen under load:
//
//   * a grant must not be issued while a cycle is still running. Two
//     devices driving the address bus at once is not a subtle fault.
//   * /BG must come down once the card has taken the bus, or a second
//     card thinks it was granted too.
//   * round robin, not fixed priority. A busy card in a low slot must
//     not be able to starve a high one -- which a fixed-priority
//     arbiter does, and which gets blamed on the card.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

#include "Vbuster.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>

static Vbuster *top;
static int fails;

// The default, which is the most a backplane can have. An A2000's
// Buster has five; see rtl/buster/buster_pins.sv.
enum { SLOTS = 7 };

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckx(const char *w, long got, long want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %ld want %ld\n", w, got, want); fails++; }
}

static void clk1() { top->clk = 0; top->eval(); top->clk = 1; top->eval(); }

// Which slot is being granted, or -1.
static int granted_slot() {
    for (int i = 0; i < 7; i++)
        if (!((top->bg_n >> i) & 1)) return i;
    return -1;
}
static int grant_count() {
    int n = 0;
    for (int i = 0; i < 7; i++) if (!((top->bg_n >> i) & 1)) n++;
    return n;
}

static void request(int slot, bool on) {
    if (on) top->br_n &= ~(1 << slot);
    else    top->br_n |= (1 << slot);
    top->eval();
}

// The CPU, as a card sees it: it answers /BR with /BG.
static void cpu_answers() { top->cpu_bg_n = top->cpu_br_n; top->eval(); }

static void reset_chip() {
    top->rst = 1;
    top->br_n = 0x7F; top->cpu_bg_n = 1; top->bgack_n = 1;
    top->as_n = 1; top->dtack_n = 1; top->rw = 1;
    top->slave_n = (1u << SLOTS) - 1;   // nobody answering
    clk1(); clk1();
    top->rst = 0; clk1();
}

// Run a whole handover for one slot, the way the bus does it, and
// return the number of clocks it took.
static int handover(int slot) {
    request(slot, true);
    int n = 0;
    while (granted_slot() != slot && n < 100) { cpu_answers(); clk1(); n++; }
    if (granted_slot() != slot) return -1;
    // The card sees its grant and takes the bus.
    top->bgack_n = 0; top->eval();
    clk1();
    // ...does something...
    top->as_n = 0; top->eval(); clk1();
    top->as_n = 1; top->eval(); clk1();
    // ...and gives it back.
    request(slot, false);
    top->bgack_n = 1; top->eval();
    clk1();
    return n;
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vbuster;
    reset_chip();

    // ---- asking for the bus ---------------------------------------------------
    printf("asking the CPU for the bus\n");
    ck("/BR to the CPU is released when nobody wants the bus",
       top->cpu_br_n == 1);
    request(3, true);
    ck("a card's request reaches the CPU", top->cpu_br_n == 0);
    request(3, false);
    ck("and goes away with it", top->cpu_br_n == 1);
    // Several cards asking is still one request: /BR is open collector
    // on the real bus and the CPU only knows that somebody wants it.
    request(0, true); request(5, true);
    ck("two cards asking is still one request", top->cpu_br_n == 0);
    request(0, false);
    ck("and it stays while either is asking", top->cpu_br_n == 0);
    request(5, false);
    ck("until they both stop", top->cpu_br_n == 1);

    // ---- the grant waits for the bus to be free --------------------------------
    //
    // /BG from the CPU is a promise, not a handover: it may still be in
    // the middle of a cycle. The three conditions are /AS negated,
    // /DTACK negated and /BGACK negated, and an arbiter that checks
    // fewer of them works until the machine is busy.
    printf("\na grant waits for the bus to actually be free\n");
    reset_chip();
    request(2, true);
    top->as_n = 0;                       // a cycle is running
    cpu_answers();
    for (int i = 0; i < 10; i++) clk1();
    ckx("with /AS asserted, no grant is issued", granted_slot(), -1);
    top->as_n = 1; top->dtack_n = 0; top->eval();
    for (int i = 0; i < 10; i++) clk1();
    ckx("nor with /DTACK still asserted", granted_slot(), -1);
    top->dtack_n = 1; top->bgack_n = 0; top->eval();
    for (int i = 0; i < 10; i++) clk1();
    ckx("nor while somebody else has the bus", granted_slot(), -1);
    top->bgack_n = 1; top->eval();
    for (int i = 0; i < 10; i++) { cpu_answers(); clk1(); }
    ckx("with all three released, the grant is issued", granted_slot(), 2);

    // And not without /BG: the CPU has not promised anything yet.
    reset_chip();
    request(2, true);
    top->cpu_bg_n = 1; top->eval();      // the CPU has not answered
    for (int i = 0; i < 10; i++) clk1();
    ckx("a grant is not issued before the CPU's /BG", granted_slot(), -1);

    // ---- one at a time --------------------------------------------------------
    printf("\nonly one card is granted at a time\n");
    reset_chip();
    request(1, true); request(4, true); request(6, true);
    for (int i = 0; i < 10; i++) { cpu_answers(); clk1(); }
    ckx("with three cards asking, exactly one grant is out",
        grant_count(), 1);
    int first = granted_slot();
    ck("and it is one of the three asking",
       first == 1 || first == 4 || first == 6);

    // The grant comes DOWN when the card takes the bus. Holding it
    // afterwards lets the next card think it was granted too.
    top->bgack_n = 0; top->eval();
    clk1();
    ckx("once the card takes the bus, the grant is released",
        grant_count(), 0);
    ck("and the CPU is still being asked, by the others",
       top->cpu_br_n == 0);
    // ...and no NEW grant while /BGACK is asserted, AT ANY POINT. A
    // state that is checked only after a loop of clocks is a state
    // that can oscillate unseen -- an arbiter that grants and
    // immediately withdraws, over and over, happens to look idle at
    // the end of an even number of clocks.
    int grants_during = 0;
    for (int i = 0; i < 11; i++) {
        cpu_answers(); clk1();
        grants_during += grant_count();
    }
    ckx("no grant at any point while the first card has the bus",
        grants_during, 0);
    top->bgack_n = 1; request(first, false); top->eval();
    for (int i = 0; i < 10; i++) { cpu_answers(); clk1(); }
    ckx("when it gives the bus back, the next card is granted",
        grant_count(), 1);
    ck("and it is a different card", granted_slot() != first);

    // ---- round robin ----------------------------------------------------------
    //
    // THE POINT OF THE WHOLE CHIP, as far as a user is concerned. With
    // a low slot asking continuously, a fixed-priority arbiter grants
    // it every time and the high slot never transfers at all.
    printf("\nround robin, so a busy card cannot starve another\n");
    reset_chip();
    // Slot 1 asks for ever; slot 5 asks for ever. Both should get the
    // bus, alternately.
    int seen[7] = {0};
    int last_winner = -1, alternations = 0;
    for (int round = 0; round < 8; round++) {
        request(1, true); request(5, true);
        int n = 0;
        while (granted_slot() < 0 && n < 100) { cpu_answers(); clk1(); n++; }
        int w = granted_slot();
        if (w >= 0) {
            seen[w]++;
            if (last_winner >= 0 && w != last_winner) alternations++;
            last_winner = w;
            // The card takes the bus, uses it and gives it back.
            top->bgack_n = 0; top->eval(); clk1();
            request(w, false);           // it is satisfied for now
            top->bgack_n = 1; top->eval(); clk1();
        }
    }
    printf("       slot 1 granted %d times, slot 5 granted %d times\n",
           seen[1], seen[5]);
    ck("both cards got the bus", seen[1] > 0 && seen[5] > 0);
    ck("and they took turns", alternations >= 4);
    ck("neither was starved", seen[1] >= 3 && seen[5] >= 3);

    // AND WITH THE REQUESTS LEFT ASSERTED. A card may hold /BR up
    // while it uses the bus and keep it up afterwards -- a DMA
    // controller with a queue of work does exactly that -- so the
    // previous winner is still asking when the next decision is made.
    // An arbiter whose round robin starts AT the last winner rather
    // than after it grants the same card for ever, and nothing above
    // notices because each winner there withdrew.
    reset_chip();
    int held[7] = {0};
    request(1, true); request(5, true);  // and never withdrawn
    for (int round = 0; round < 8; round++) {
        int n = 0;
        while (granted_slot() < 0 && n < 100) { cpu_answers(); clk1(); n++; }
        int w = granted_slot();
        if (w >= 0) {
            held[w]++;
            top->bgack_n = 0; top->eval(); clk1();
            top->bgack_n = 1; top->eval(); clk1();
        }
    }
    printf("       with requests held: slot 1 %d times, slot 5 %d times\n",
           held[1], held[5]);
    ck("a card that keeps asking does not get the bus every time",
       held[1] > 0 && held[5] > 0);
    ck("and the two shares are close", (held[1] - held[5] <= 1) &&
                                       (held[5] - held[1] <= 1));
    request(1, false); request(5, false);

    // Three cards, same question.
    reset_chip();
    int seen3[7] = {0};
    for (int round = 0; round < 9; round++) {
        request(0, true); request(2, true); request(6, true);
        int n = 0;
        while (granted_slot() < 0 && n < 100) { cpu_answers(); clk1(); n++; }
        int w = granted_slot();
        if (w >= 0) {
            seen3[w]++;
            top->bgack_n = 0; top->eval(); clk1();
            request(w, false);
            top->bgack_n = 1; top->eval(); clk1();
        }
    }
    printf("       slots 0/2/6 granted %d/%d/%d times\n",
           seen3[0], seen3[2], seen3[6]);
    ck("all three cards got the bus",
       seen3[0] > 0 && seen3[2] > 0 && seen3[6] > 0);
    ck("and roughly equally",
       seen3[0] >= 2 && seen3[2] >= 2 && seen3[6] >= 2);

    // ---- a card that changes its mind ----------------------------------------
    //
    // A card is allowed to withdraw /BR before taking the bus. An
    // arbiter that waited for /BGACK for ever would hang the machine,
    // and it would hang it in a way that looks like the card's fault.
    printf("\na card may withdraw its request\n");
    reset_chip();
    request(3, true);
    for (int i = 0; i < 10; i++) { cpu_answers(); clk1(); }
    ckx("slot 3 is granted", granted_slot(), 3);
    request(3, false);                   // never takes the bus
    for (int i = 0; i < 5; i++) { cpu_answers(); clk1(); }
    ckx("withdrawing the request releases the grant", granted_slot(), -1);
    ck("and the CPU is no longer being asked", top->cpu_br_n == 1);
    // ...and the next card can still be served.
    request(6, true);
    for (int i = 0; i < 10; i++) { cpu_answers(); clk1(); }
    ckx("another card is granted afterwards", granted_slot(), 6);

    // ---- the buffers ---------------------------------------------------------
    printf("\nthe bus buffers\n");
    reset_chip();
    ck("/OWN is released while the CPU has the bus", top->own_n == 1);
    top->bgack_n = 0; top->eval();
    ck("and asserted while a card has it", top->own_n == 0);
    top->bgack_n = 1; top->eval();
    ck("released again when it gives it back", top->own_n == 1);

    // The data buffers are on during a cycle and off between cycles, so
    // two drivers can never meet in the middle of a handover.
    ck("the data buffers are off between cycles", top->doe == 0);
    top->as_n = 0; top->eval();
    ck("and on during one", top->doe == 1);
    top->rw = 1; top->eval();
    ck("a read points them towards the card", top->ddir == 1);
    top->rw = 0; top->eval();
    ck("a write points them the other way", top->ddir == 0);
    top->as_n = 1; top->eval();
    ck("and they are off again afterwards", top->doe == 0);

    // ---- a whole handover ----------------------------------------------------
    printf("\na handover from end to end\n");
    reset_chip();
    int clocks = handover(4);
    ck("slot 4 asked, was granted, took the bus and gave it back",
       clocks >= 0);
    ckx("and nothing is granted afterwards", granted_slot(), -1);
    ck("/BR is released", top->cpu_br_n == 1);
    ck("/OWN is released", top->own_n == 1);
    clocks = handover(0);
    ck("and the next card can do the same", clocks >= 0);

    printf("\nwhich card is answering, from its own /SLAVEn\n");
    // Non-bussed, one per slot, which is the whole reason a collision
    // is detectable at all: a controller with one bussed /SLAVE could
    // not tell one card from two.
    top->as_n = 0; top->slave_n = (1u << SLOTS) - 1; top->eval();
    ck("nobody answering", top->any_slave == 0);
    ck("and no collision", top->collision == 0);

    top->slave_n = ((1u << SLOTS) - 1) & ~1u;      // slot 0 answers
    top->eval();
    ck("one card answering", top->any_slave == 1);
    ck("still no collision", top->collision == 0);

    top->slave_n = ((1u << SLOTS) - 1) & ~2u;      // slot 1 instead
    top->eval();
    ck("a different card, same answer", top->any_slave == 1);
    ck("and no collision", top->collision == 0);

    top->slave_n = ((1u << SLOTS) - 1) & ~3u;      // both at once
    top->eval();
    ck("two cards answering is a COLLISION", top->collision == 1);
    ck("and still reads as answering", top->any_slave == 1);

    // Which the specification says should never happen in normal
    // operation -- it is what two cards configured to the same address
    // look like, i.e. a broken autoconfig chain.
    top->slave_n = ((1u << SLOTS) - 1) & ~7u;      // three
    top->eval();
    ck("three likewise", top->collision == 1);

    printf("\nand a collision needs a cycle to collide in\n");
    // Two /SLAVEn lines low between cycles is two cards that have not
    // released yet, not a fault. Reporting it would fault a machine
    // for a timing detail of the previous access.
    top->as_n = 1; top->eval();
    ck("no /AS, no collision", top->collision == 0);
    ck("though the lines are still low", top->any_slave == 1);
    top->slave_n = (1u << SLOTS) - 1; top->as_n = 1; top->eval();

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
