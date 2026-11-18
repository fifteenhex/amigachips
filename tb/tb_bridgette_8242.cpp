// tb_bridgette_8242.cpp - Bridgette as the package says it is.
//
//     make check-bridgette_8242
//
// The chip is a switch matrix and nothing else, so what has to be
// tested is the matrix: four 16-bit paths, which half each enable
// selects, which side is driven in each direction, and -- the part
// that is not symmetrical -- that nothing drives the processor's bus
// while Alice owns the chip bus.
//
// The two latches are tested for the thing a latch is for: that the
// value SURVIVES its source changing. A core that wired the output
// straight through would pass every routing check here and fail only
// that one, which is why it is here.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

#include "Vbridgette_8242.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>

static Vbridgette_8242 *top;
static int fails;

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckx(const char *w, uint64_t got, uint64_t want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %08llx want %08llx\n", w,
                  (unsigned long long)got, (unsigned long long)want); fails++; }
}

// Everything deasserted: no enable, no request, both latches open.
static void idle() {
    top->cdir = 0; top->clatch_n = 0;
    top->coel_n = 1; top->coeh_n = 1;
    top->cbr_n = 1; top->cbr_dir = 0;
    top->xdir = 0; top->xoel_n = 1; top->xoeh_n = 1;
    top->xclk = 0;
    top->pd_in = 0; top->cd_in = 0; top->xd_in = 0;
    top->eval();
}

// Close the chip-side latch over a value, then change the source: what
// comes out afterwards is what the latch is holding.
static void latch_c(uint32_t v) {
    top->clatch_n = 0; top->cd_in = v; top->eval();   // open: transparent
    top->clatch_n = 1; top->eval();                   // rising edge: capture
}

// One rising edge of XCLK with xd_in presented.
static void latch_x(uint16_t v) {
    top->xclk = 0; top->xd_in = v; top->eval();
    top->xclk = 1; top->eval();
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vbridgette_8242;
    idle();

    printf("\nnothing is driven when nothing is enabled\n");
    ckx("the processor's bus", top->pd_oe, 0);
    ckx("the chip bus", top->cd_oe, 0);
    ck("the expansion bus", top->xd_oe == 0);

    printf("\nthe chip bus is the source: PD is driven, per half\n");
    idle();
    latch_c(0xdeadbeefu);
    top->cdir = 1;
    top->coel_n = 0; top->coeh_n = 1; top->eval();
    ckx("only the low half is driven", top->pd_oe, 0x1);
    ckx("with the low half of the word", top->pd_out & 0xffffu, 0xbeefu);
    ckx("and the chip bus is not driven back", top->cd_oe, 0);

    top->coel_n = 1; top->coeh_n = 0; top->eval();
    ckx("only the high half is driven", top->pd_oe, 0x2);
    ckx("with the high half of the word", (top->pd_out >> 16) & 0xffffu, 0xdeadu);

    top->coel_n = 0; top->coeh_n = 0; top->eval();
    ckx("both enables, both halves", top->pd_oe, 0x3);
    ckx("the whole longword", top->pd_out, 0xdeadbeefu);

    printf("\nthe latch holds: the chip bus may change underneath it\n");
    top->cd_in = 0x00000000u; top->eval();
    ckx("the held word is still there", top->pd_out, 0xdeadbeefu);
    top->clatch_n = 0; top->eval();
    ckx("and opening the latch lets the new value through", top->pd_out, 0x00000000u);

    printf("\nthe processor is the source: the chip bus is driven\n");
    idle();
    top->pd_in = 0x12345678u;
    top->cdir = 0;                       // the chip bus is the destination
    top->coel_n = 0; top->coeh_n = 0; top->eval();
    ckx("both halves of the chip bus", top->cd_oe, 0x3);
    ckx("with the processor's word", top->cd_out, 0x12345678u);
    ckx("and PD is not driven back", top->pd_oe, 0);

    top->coeh_n = 1; top->eval();
    ckx("one enable, one half", top->cd_oe, 0x1);

    printf("\nthe expansion bus takes one half of the word at a time\n");
    idle();
    top->pd_in = 0xaabbccddu;
    top->xdir = 0;                       // the expansion bus is the destination
    top->xoel_n = 0; top->xoeh_n = 1; top->eval();
    ck("driven", top->xd_oe == 1);
    ckx("the LOW half, selected by /XOEL", top->xd_out, 0xccddu);

    top->xoel_n = 1; top->xoeh_n = 0; top->eval();
    ck("still driven", top->xd_oe == 1);
    ckx("the HIGH half, selected by /XOEH", top->xd_out, 0xaabbu);

    top->xoel_n = 1; top->xoeh_n = 1; top->eval();
    ck("neither enable, not driven", top->xd_oe == 0);

    top->xoel_n = 0; top->xoeh_n = 0; top->eval();
    ckx("both at once is not legal; the high half is defined to win",
        top->xd_out, 0xaabbu);

    printf("\nthe expansion bus is the source: its 16 bits land on the chosen half\n");
    idle();
    latch_c(0x11112222u);                // something else on the chip side
    // XSTORED records the direction the capture happened in, so XDIR
    // has to be right AT the edge and not merely afterwards.
    top->xdir = 1;
    latch_x(0x5a5au);
    top->xoel_n = 0; top->xoeh_n = 1; top->eval();
    ckx("the low half of PD is driven", top->pd_oe, 0x1);
    ckx("with the expansion bus's word", top->pd_out & 0xffffu, 0x5a5au);
    ckx("and the high half comes from the chip side", (top->pd_out >> 16) & 0xffffu,
        0x1111u);
    ck("the expansion bus is not driven back", top->xd_oe == 0);

    top->xoel_n = 1; top->xoeh_n = 0; top->eval();
    ckx("or the high half of PD", top->pd_oe, 0x2);
    ckx("with the same 16 bits", (top->pd_out >> 16) & 0xffffu, 0x5a5au);

    printf("\nthe expansion latch holds too\n");
    top->xd_in = 0x0000u; top->eval();
    ckx("the captured half survives its source changing",
        (top->pd_out >> 16) & 0xffffu, 0x5a5au);
    ck("and XSTORED says a half was taken in", top->xstored == 1);
    top->xdir = 0; latch_x(0x0000u);
    ck("a capture in the other direction clears it", top->xstored == 0);

    printf("\nwhile Alice owns the chip bus the processor is out of it\n");
    idle();
    latch_c(0x87654321u);
    top->cbr_n = 0; top->cbr_dir = 1;    // the chip bus is the source
    top->coel_n = 0; top->coeh_n = 0;
    top->xoeh_n = 0; top->xdir = 0; top->eval();
    ckx("PD is not driven at all", top->pd_oe, 0);
    ck("the expansion bus is", top->xd_oe == 1);
    ckx("with a half of the CHIP bus, not of PD", top->xd_out, 0x8765u);
    ckx("and the chip bus is not driven: she is the source", top->cd_oe, 0);

    printf("\nand her direction is CBR_DIR, not CDIR\n");
    idle();
    latch_x(0x1234u);
    top->cbr_n = 0; top->cbr_dir = 0;    // the chip bus is the destination
    top->cdir = 1;                       // which CDIR would disagree with
    top->coel_n = 0; top->coeh_n = 1;
    top->xdir = 1; top->xoel_n = 0; top->eval();
    ckx("the chip bus is driven, on the enabled half", top->cd_oe, 0x1);
    ckx("with the expansion bus's 16 bits", top->cd_out & 0xffffu, 0x1234u);
    ckx("PD is still out of it", top->pd_oe, 0);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
