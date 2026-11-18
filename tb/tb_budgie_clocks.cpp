// tb_budgie_clocks.cpp - the A1200's clock tree.
//
//     make check-budgie_clocks
//
// A clock generator's failures are all of the form "the right shape at
// the wrong rate", and a testbench that only looked at transitions
// would miss every one of them. So the rates are counted ABSOLUTELY,
// against the oscillator: 28 MHz in, so in 1024 oscillator clocks
// CPUCLK must have 512 periods, C7MHz 256 and CCK 128. Nothing here
// compares one output against another, because a divider with the
// wrong number of stages gets every ratio right and every rate wrong.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

#include "Vbudgie_clocks.h"
#include "verilated.h"
#include <cstdio>

static Vbudgie_clocks *top;
static int fails;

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

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vbudgie_clocks;

    top->clk = 0; top->rst = 1; top->xclken_n = 1;
    tick(); tick();
    top->rst = 0;

    printf("\nthe rates, counted against the oscillator\n");
    // One oscillator clock of settling, then count rising edges over a
    // known number of oscillator clocks.
    const int N = 1024;
    int r_cpu = 0, r_7m = 0, r_cck = 0, r_cdac = 0, r_cck4 = 0;
    int p_cpu = top->cpuclk, p_7m = top->c7m, p_cck = top->cck;
    int p_cdac = top->cdac_n, p_cck4 = top->cck_4;
    for (int i = 0; i < N; i++) {
        tick();
        if (!p_cpu  && top->cpuclk) r_cpu++;
        if (!p_7m   && top->c7m)    r_7m++;
        if (!p_cck  && top->cck)    r_cck++;
        if (!p_cdac && top->cdac_n) r_cdac++;
        if (!p_cck4 && top->cck_4)  r_cck4++;
        p_cpu = top->cpuclk; p_7m = top->c7m; p_cck = top->cck;
        p_cdac = top->cdac_n; p_cck4 = top->cck_4;
    }
    ckx("CPUCLK is the oscillator halved: 14 MHz", r_cpu, N / 2);
    ckx("C7MHz is a quarter of it: 7 MHz", r_7m, N / 4);
    ckx("CCK is an eighth: 3.5 MHz", r_cck, N / 8);
    // One off is allowed here and nowhere else: CDAC_ is C7MHz delayed
    // by an oscillator clock, so one of its edges can fall outside a
    // window aligned on the undelayed signal. The phase check below is
    // what actually constrains it.
    ck("CDAC_ runs at C7MHz's rate",
       r_cdac >= N / 4 - 1 && r_cdac <= N / 4 + 1);
    ckx("CCK_4 runs at CCK's rate", r_cck4, N / 8);

    printf("\nthe phases\n");
    // Walk one whole CCK period -- eight oscillator clocks -- and
    // record the five outputs at each step. The pattern is the test:
    // the counter's phase is what every consumer depends on.
    //
    // Line up on a CCK rising edge first, so the walk starts at a
    // known phase rather than wherever the rate count left off.
    for (int i = 0; i < 32; i++) {
        int was = top->cck; tick();
        if (!was && top->cck) break;
    }
    int cpu[8], c7[8], cck[8], cdac[8], cck4[8];
    for (int i = 0; i < 8; i++) {
        cpu[i] = top->cpuclk; c7[i] = top->c7m; cck[i] = top->cck;
        cdac[i] = top->cdac_n; cck4[i] = top->cck_4;
        tick();
    }

    // CCK high for the first half of its period and low for the
    // second: a square wave, which is what a /8 counter bit is.
    ck("CCK is high for half its period",
       cck[0] && cck[1] && cck[2] && cck[3] &&
       !cck[4] && !cck[5] && !cck[6] && !cck[7]);
    // Written as a property rather than a literal pattern, because the
    // pattern depends on where in the count the walk started and the
    // property does not: C7MHz holds each level for exactly two
    // oscillator clocks, which is what being the second counter bit
    // means.
    bool runs_of_two = true;
    for (int i = 0; i < 8; i++)
        if ((c7[i] == c7[(i + 1) % 8]) == (c7[i] == c7[(i + 7) % 8]))
            runs_of_two = false;
    ck("C7MHz holds each level for exactly two oscillator clocks", runs_of_two);

    bool alternates = true;
    for (int i = 0; i < 8; i++)
        if (cpu[i] == cpu[(i + 1) % 8]) alternates = false;
    ck("CPUCLK alternates every oscillator clock", alternates);

    // CDAC_ is 7M shifted a quarter of ITS period, which is one
    // oscillator clock, and then inverted. So it must differ from
    // C7MHz at exactly half the sample points -- a shift of a quarter
    // period -- and must not be equal to C7MHz everywhere (no shift)
    // nor its exact complement everywhere (a half-period shift).
    int same = 0;
    for (int i = 0; i < 8; i++) if (cdac[i] == c7[i]) same++;
    ckx("CDAC_ is a QUARTER period from C7MHz, not nothing and not a half",
        same, 4);

    // "Four of eight agree" says the shift is a quarter period and
    // does NOT say which way, because a quarter shift and a
    // three-quarter shift are each other's complement and both agree
    // four times. So the exact relationship is pinned down too:
    // CDAC_ at any sample is the inverse of C7MHz at the previous one.
    // That single line catches the missing inversion, the wrong shift
    // direction and the wrong shift size, none of which the count can
    // see.
    bool cdac_exact = true;
    for (int i = 0; i < 8; i++)
        if (cdac[i] != !c7[(i + 7) % 8]) cdac_exact = false;
    ck("and CDAC_ is exactly the inverse of C7MHz one clock earlier",
       cdac_exact);

    // Same test for CCK_4 against CCK: a quarter of an eight-count
    // period is two counts, so four of the eight samples agree.
    same = 0;
    for (int i = 0; i < 8; i++) if (cck4[i] == cck[i]) same++;
    ckx("CCK_4 is a quarter period from CCK", same, 4);

    printf("\nC28MHz is the oscillator itself, not a division of it\n");
    // The one output that is not a counter bit. A core that wired it to
    // the divider's first stage would halve the chipset's clock -- and
    // a single-point check cannot see that, because the first stage
    // agrees with the oscillator half the time. So this follows it for
    // a whole period of the divider, both phases of each clock.
    bool follows = true;
    for (int i = 0; i < 16; i++) {
        top->clk = 0; top->eval();
        if (top->c28m != 0) follows = false;
        top->clk = 1; top->eval();
        if (top->c28m != 1) follows = false;
    }
    ck("it follows the oscillator on every phase of every clock", follows);

    printf("\nthe external clock is a select, not a mux\n");
    top->xclken_n = 1; top->eval();
    ck("the crystal by default", top->osc_sel == 0);
    top->xclken_n = 0; top->eval();
    ck("XCLK when /XCLKEN says so", top->osc_sel == 1);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
