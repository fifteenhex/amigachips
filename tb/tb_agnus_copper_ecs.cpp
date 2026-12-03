// tb_agnus_copper_ecs.cpp - the copper as ECS and AGA build it.
//
//     make check-agnus_copper_ecs        (agnus_copper, -GECS=1)
//
// Only what ECS changes: with CDANG the copper may write EVERY register,
// $000 up, where an OCS one stops at $040 (minimig's agnus_copper.v,
// "CDANG = 1 (ECS): $000-$1FE allowed"). Without CDANG it is $080 up as
// on OCS, and a MOVE below that halts the copper on both.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors
#include "Vagnus_copper.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>
#include <vector>

static Vagnus_copper *top;
static int fails;

enum { A_COP1LCH = 0x080 >> 1, A_COP1LCL = 0x082 >> 1,
       A_COP2LCH = 0x084 >> 1, A_COP2LCL = 0x086 >> 1,
       A_COPJMP1 = 0x088 >> 1, A_COPJMP2 = 0x08A >> 1,
       A_COPCON  = 0x02E >> 1 };

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckx(const char *w, int got, int want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %04x want %04x\n", w, got, want); fails++; }
}

// A little chip RAM, word addressed.
static uint16_t ram[4096];
// What the copper wrote, in order.
static std::vector<std::pair<int, uint16_t>> writes;

static int grants;       // slots granted, for timing checks
static void service_dma() {
    if (top->dma_req && !top->dma_ack) {
        top->dma_data = ram[top->dma_addr & 0xFFF];
        top->dma_ack = 1;
        grants++;
    } else {
        top->dma_ack = 0;
    }
}

// dma_req is a level that drops as soon as the slot is granted, so a
// check after the grant sees nothing. This latches that a fetch was
// asked for at all.
static bool seen_dma_req;

static void clk1() {
    service_dma();
    top->eval();
    if (top->dma_req) seen_dma_req = true;
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
    if (top->cop_we) writes.push_back({top->cop_addr, top->cop_data});
    if (top->dma_req) seen_dma_req = true;
    top->dma_ack = 0; top->eval();
}
static void run(int n) { for (int i = 0; i < n; i++) clk1(); }

static void wr(int a, uint16_t v) {
    top->addr = a; top->we = 1; top->din = v;
    clk1();
    top->we = 0; top->addr = 0; top->eval();
}

static void set_beam(int v, int h) {
    top->vpos = v; top->hpos = h; top->eval();
}

static void reset_chip() {
    top->rst = 1; top->we = 0; top->addr = 0; top->din = 0;
    top->dma_ena = 1; top->vpos = 0; top->hpos = 0;
    top->blitter_busy = 0; top->vblank_start = 0;
    top->dma_data = 0; top->dma_ack = 0;
    writes.clear();
    seen_dma_req = false;
    clk1(); clk1();
    top->rst = 0; clk1();
}

// Build instruction words.
static uint16_t MOVE1(int reg_byte) { return (uint16_t)(reg_byte & 0x1FE); }
static uint16_t WAIT1(int v, int h)  { return (uint16_t)((v << 8) | (h << 1) | 1); }
static uint16_t WAIT2(int vm, int hm, bool bfd) {
    return (uint16_t)((bfd ? 0x8000 : 0) | (vm << 8) | (hm << 1));
}
static uint16_t SKIP2(int vm, int hm, bool bfd) {
    return (uint16_t)(WAIT2(vm, hm, bfd) | 1);
}

// Load a list at word address 0 and start it.
static void load_list(const std::vector<uint16_t> &l) {
    for (size_t i = 0; i < l.size(); i++) ram[i] = l[i];
    wr(A_COP1LCH, 0x0000);
    wr(A_COP1LCL, 0x0000);
    writes.clear();
    wr(A_COPJMP1, 0x0000);
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vagnus_copper;
    auto wrote = [](int reg) {
        for (auto &w : writes) if (w.first == (reg >> 1)) return true;
        return false;
    };

    printf("\nECS CDANG\n");
    reset_chip();
    wr(A_COPCON, 0x0002);               // CDANG set
    load_list({MOVE1(0x040), 0x222,
               MOVE1(0x02A), 0x333,     // VPOS: refused on OCS, not here
               MOVE1(0x180), 0x444,
               WAIT1(255, 0x7F), WAIT2(0x7F, 0x7F, true)});
    run(80);
    ck("with CDANG, $040 is allowed", wrote(0x040));
    ck("and so is $02A, below $040", wrote(0x02A));
    ck("and the list carries on", wrote(0x180));

    printf("\nwithout CDANG\n");
    reset_chip();
    wr(A_COPCON, 0x0000);
    load_list({MOVE1(0x180), 0x111,
               MOVE1(0x040), 0x222,
               MOVE1(0x182), 0x555,
               WAIT1(255, 0x7F), WAIT2(0x7F, 0x7F, true)});
    run(80);
    ck("$180 is allowed", wrote(0x180));
    ck("$040 is refused", !wrote(0x040));
    ck("and the copper halts there", !wrote(0x182));

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
