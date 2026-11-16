// tb_bridgette.cpp - the A3000's bus buffer.
//
//     make check-bridgette
//
// One job worth testing: turning a 68030's SIZ1/SIZ0/A0 into the chip
// bus's /UDS and /LDS. Four sizes times two address parities is eight
// cases and they are all enumerated here, because the interesting one
// -- a misaligned word -- is the one a machine only meets when
// somebody runs a C compiler's output.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

#include "Vbridgette.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>

static Vbridgette *top;
static int fails;

// SIZ1, SIZ0
enum { SZ_LONG = 0, SZ_BYTE = 1, SZ_WORD = 2, SZ_THREE = 3 };

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckx(const char *w, long got, long want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %ld want %ld\n", w, got, want); fails++; }
}

// Set up a cycle and report the two strobes as a two-bit number,
// {uds, lds}, active high for legibility.
static int strobes(int siz, int a0, bool chip = true, bool as = true) {
    top->siz = siz; top->a0 = a0;
    top->chip_sel = chip; top->as_n = as ? 0 : 1;
    top->eval();
    return ((top->uds_n ? 0 : 2) | (top->lds_n ? 0 : 1));
}

enum { NONE = 0, LDS = 1, UDS = 2, BOTH = 3 };

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vbridgette;
    top->as_n = 1; top->rw = 1; top->siz = 0; top->a0 = 0;
    top->cpu_din = 0; top->chip_sel = 0; top->chip_din = 0;
    top->eval();

    // ---- all eight cases ------------------------------------------------------
    printf("the data strobes, every size and parity\n");
    ckx("a byte at an even address is /UDS alone",
        strobes(SZ_BYTE, 0), UDS);
    ckx("a byte at an odd address is /LDS alone",
        strobes(SZ_BYTE, 1), LDS);
    ckx("a word at an even address is both", strobes(SZ_WORD, 0), BOTH);
    // The case that matters. A misaligned word is legal on a 68030 and
    // becomes two cycles: one byte here, and the rest at the next even
    // address -- which is the /UDS case above.
    ckx("a word at an ODD address is /LDS alone, and the CPU comes back",
        strobes(SZ_WORD, 1), LDS);
    ckx("a long word at an even address is both",
        strobes(SZ_LONG, 0), BOTH);
    ckx("a long word at an odd address is /LDS alone",
        strobes(SZ_LONG, 1), LDS);
    ckx("a three-byte transfer at an even address is both",
        strobes(SZ_THREE, 0), BOTH);
    ckx("and at an odd address, /LDS alone",
        strobes(SZ_THREE, 1), LDS);

    // SIZ = 00 is a LONG WORD, not "nothing". A core that read zero as
    // the small case gets three sizes right and this one wrong.
    ck("SIZ zero is the biggest transfer, not the smallest",
       strobes(SZ_LONG, 0) == BOTH && strobes(SZ_BYTE, 0) == UDS);

    // ---- when the strobes may happen at all -----------------------------------
    //
    // They are what tell a custom chip to look at the bus, so a cycle
    // to fast RAM must not produce them -- two things would answer.
    printf("\nand when they may happen\n");
    ckx("no strobes without a cycle",
        strobes(SZ_WORD, 0, true, false), NONE);
    ckx("no strobes for a cycle that is not to the chipset",
        strobes(SZ_WORD, 0, false, true), NONE);
    ckx("and none when neither", strobes(SZ_WORD, 0, false, false), NONE);
    ckx("but yes when both", strobes(SZ_WORD, 0, true, true), BOTH);

    // ---- the data path --------------------------------------------------------
    //
    // A 16-bit port is the CPU's D31..D16 and nothing else. No shifting
    // and no byte swapping: a core that mirrored the data onto both
    // halves would work for reads and corrupt writes.
    printf("\nthe data path is the upper half word\n");
    top->chip_din = 0x1234; top->eval();
    ckx("a read puts the chipset's word in D31..D16",
        (long)(top->cpu_dout >> 16), 0x1234);
    ckx("and nothing in D15..D0", (long)(top->cpu_dout & 0xFFFF), 0);
    top->cpu_din = 0xABCD0000; top->eval();
    ckx("a write takes D31..D16", top->chip_dout, 0xABCD);
    top->cpu_din = 0x0000FFFF; top->eval();
    ckx("and not D15..D0", top->chip_dout, 0x0000);

    // A byte at an odd address is on D23..D16, which is the low byte of
    // the port -- the same wires, which is why no steering is needed.
    top->cpu_din = 0x00550000; top->eval();
    ckx("a byte at an odd address lands in the port's low half",
        top->chip_dout & 0xFF, 0x55);

    // ---- the buffers ----------------------------------------------------------
    printf("\nthe transceivers\n");
    top->as_n = 1; top->chip_sel = 1; top->eval();
    ck("the buffers are off between cycles", top->buf_en == 0);
    top->as_n = 0; top->eval();
    ck("and on during a chipset cycle", top->buf_en == 1);
    top->chip_sel = 0; top->eval();
    ck("but not during a cycle to something else", top->buf_en == 0);
    top->chip_sel = 1; top->rw = 1; top->eval();
    ck("a read points them towards the CPU", top->buf_dir == 1);
    top->rw = 0; top->eval();
    ck("a write points them towards the chipset", top->buf_dir == 0);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
