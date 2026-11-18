// tb_budgie_xbus.cpp - the A1200's 32-to-16 bridge.
//
//     make check-budgie_xbus
//
// Two jobs and both are enumerated rather than sampled.
//
// The strobes: four sizes times two address parities is eight cases,
// and the interesting one -- a misaligned word -- is the one a machine
// only meets when somebody runs a C compiler's output. Same rule as
// rtl/bridgette/bridgette.sv, worked out in doc/bridgette.md.
//
// The thing Bridgette has no equivalent of: /DBR. Alice using the chip
// bus must suppress the strobes and the buffers both, because the
// chipset is already being driven by somebody else. That is the case
// this file exists for over and above the strobe rule.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

#include "Vbudgie_xbus.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>

static Vbudgie_xbus *top;
static int fails;

// SIZE_1, SIZE_0
enum { SZ_LONG = 0, SZ_BYTE = 1, SZ_WORD = 2, SZ_THREE = 3 };
enum { NONE = 0, LDS = 1, UDS = 2, BOTH = 3 };

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckx(const char *w, long got, long want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %ld want %ld\n", w, got, want); fails++; }
}

// Set up a cycle and report the two strobes as {uds, lds}, active high
// for legibility.
static int strobes(int siz, int a0, bool rga = true, bool as = true,
                   bool dbr = true) {
    top->siz = siz; top->a0 = a0;
    top->rga_n = rga ? 0 : 1;
    top->as_n = as ? 0 : 1;
    top->dbr_n = dbr ? 1 : 0;          // dbr=true means the bus is FREE
    top->eval();
    return ((top->uds_n ? 0 : 2) | (top->lds_n ? 0 : 1));
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vbudgie_xbus;

    top->as_n = 1; top->ds_n = 1; top->rw = 1;
    top->siz = SZ_WORD; top->a0 = 0;
    top->rga_n = 1; top->dbr_n = 1;
    top->cpu_din = 0; top->x_din = 0;
    top->eval();

    printf("\nall eight size-and-parity cases\n");
    ckx("a byte at an even address: /UDS", strobes(SZ_BYTE, 0), UDS);
    ckx("a byte at an odd address: /LDS", strobes(SZ_BYTE, 1), LDS);
    ckx("a word at an even address: both", strobes(SZ_WORD, 0), BOTH);
    ckx("a MISALIGNED word: /LDS, and the CPU comes back",
        strobes(SZ_WORD, 1), LDS);
    ckx("a long word at an even address: both", strobes(SZ_LONG, 0), BOTH);
    ckx("a long word at an odd address: /LDS", strobes(SZ_LONG, 1), LDS);
    ckx("three bytes at an even address: both", strobes(SZ_THREE, 0), BOTH);
    ckx("three bytes at an odd address: /LDS", strobes(SZ_THREE, 1), LDS);

    printf("\nSIZE = 00 is a LONG WORD, not nothing\n");
    ck("so it is not treated as the small case",
       strobes(SZ_LONG, 0) == strobes(SZ_WORD, 0));
    ck("and it differs from a byte", strobes(SZ_LONG, 0) != strobes(SZ_BYTE, 0));

    printf("\nthe strobes need a cycle, and a cycle to the chipset\n");
    ckx("no /AS: nothing", strobes(SZ_WORD, 0, true, false), NONE);
    ckx("not a chipset cycle: nothing", strobes(SZ_WORD, 0, false, true), NONE);

    printf("\nand Alice must not be using the chip bus\n");
    ckx("/DBR asserted: no strobes at all",
        strobes(SZ_WORD, 0, true, true, false), NONE);
    ck("nor the chipset-side buffers", top->xen_n == 1);
    // And with the data phase actually under way, which is the only
    // state in which "driven" and "not driven" differ: /DS low, a real
    // cycle, and Alice holding the bus.
    top->ds_n = 0; top->rw = 1; top->eval();
    ck("no read data driven while /DBR is asserted", top->cpu_doe == 0);
    top->rw = 0; top->eval();
    ck("nor write data", top->x_doe == 0);
    top->ds_n = 1; top->rw = 1; top->eval();

    printf("\nthe buffers follow the access, the strobes follow the bytes\n");
    strobes(SZ_BYTE, 1);               // one strobe only
    ck("/XEN is asserted for a one-byte access too", top->xen_n == 0);
    ck("even though only /LDS is", top->uds_n == 1 && top->lds_n == 0);

    printf("\nthe data path: the chipset is the CPU's top 16 bits\n");
    top->as_n = 0; top->rga_n = 0; top->dbr_n = 1; top->siz = SZ_WORD;
    top->a0 = 0; top->rw = 0; top->ds_n = 0;
    top->cpu_din = 0x1234abcdu; top->eval();
    ck("a write drives the chipset's bus", top->x_doe == 1);
    ckx("with D31..D16 and not D15..D0", top->x_dout, 0x1234u);
    ck("and not the CPU's", top->cpu_doe == 0);

    top->rw = 1; top->x_din = 0xbeefu; top->eval();
    ck("a read drives the CPU's bus", top->cpu_doe == 1);
    ckx("onto its top half", top->cpu_dout, 0xbeef0000u);
    ck("and not the chipset's", top->x_doe == 0);

    printf("\nnothing is driven outside the data phase\n");
    top->ds_n = 1; top->eval();
    ckx("no /DS, no data", (top->cpu_doe << 1) | top->x_doe, 0);
    ck("but the buffers are still enabled: the access is happening",
       top->xen_n == 0);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
