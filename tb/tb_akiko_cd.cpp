// tb_akiko_cd.cpp - the CD32's link to its drive.
//
//     make check-akiko_cd
//
// A serial link's bugs are bit-order, edge and count, and all three
// are tested against a MODEL OF THE OTHER END rather than against the
// core's own outputs: the testbench plays the drive, samples IF_DATA
// on the rising edge of IF_CLK the way a receiver must, and compares
// the byte it reconstructs. A testbench that watched the shift
// register instead would pass with the clock edges swapped.
//
// The subcode half is driven as the drive drives it -- bits on
// SUB_CLK, a byte boundary on SUB_WFCLK, a block start on SUB_SCOR --
// and the case that matters is SCOR arriving mid-byte, because that is
// the one a core gets wrong by ordering two ifs the wrong way round.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

#include "Vakiko_cd.h"
#include "verilated.h"
#include <cstdio>

static Vakiko_cd *top;
static int fails;

enum { CD_DATA = 0x0040, CD_CTRL = 0x0042,
       CD_STATUS = 0x0044, CD_SUBCODE = 0x0046 };

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckx(const char *w, long got, long want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got $%02lx want $%02lx\n", w, got, want); fails++; }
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
    tick();                            // so a read-clears register does
    top->sel = 0; top->eval();         // what it does
    return v;
}

static int peek(int a) {
    top->addr = a; top->sel = 1; top->we = 0; top->eval();
    int v = top->dout;
    top->sel = 0; top->eval();
    return v;
}

// Play the drive: run the link and sample IF_DATA on each RISING edge
// of IF_CLK, MSB first, which is what a receiver on the other end
// does. Returns the byte reconstructed from the wire.
static int drive_receive(int limit = 400) {
    int got = 0, bits = 0, prev = top->if_clk;
    for (int i = 0; i < limit && (top->cmd_busy || bits == 0); i++) {
        tick();
        if (!prev && top->if_clk) {    // a rising edge
            got = (got << 1) | (top->if_data_out & 1);
            bits++;
        }
        prev = top->if_clk;
    }
    return bits == 8 ? got : -bits;
}

// Play the drive sending a byte: present each bit before the rising
// edge the core samples on.
static int drive_send(int byte, int limit = 400) {
    int bits = 0, prev = top->if_clk;
    top->if_data_in = (byte >> 7) & 1; top->eval();
    for (int i = 0; i < limit && top->cmd_busy; i++) {
        tick();
        if (!prev && top->if_clk) {
            bits++;
            if (bits < 8) { top->if_data_in = (byte >> (7 - bits)) & 1;
                            top->eval(); }
        }
        prev = top->if_clk;
    }
    return bits;
}

static void sub_bit(int v) {
    top->sub_data = v; top->sub_clk = 0;
    tick(); tick(); tick();
    top->sub_clk = 1;
    tick(); tick(); tick();
    top->sub_clk = 0;
    tick(); tick();
}

static void sub_word() {
    top->sub_wfclk = 0; tick(); tick(); tick();
    top->sub_wfclk = 1; tick(); tick(); tick();
    top->sub_wfclk = 0; tick(); tick();
}

// SCOR and a bit arriving in the SAME clock, which is the only way to
// test which of the two the core handles first.
static void sub_bit_with_scor(int v) {
    top->sub_data = v; top->sub_clk = 0; top->sub_scor = 0;
    tick(); tick(); tick();
    top->sub_clk = 1; top->sub_scor = 1;
    tick(); tick(); tick();
    top->sub_clk = 0; top->sub_scor = 0;
    tick(); tick();
}

static void sub_scor() {
    top->sub_scor = 0; tick(); tick(); tick();
    top->sub_scor = 1; tick(); tick(); tick();
    top->sub_scor = 0; tick(); tick();
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vakiko_cd;

    top->clk = 0; top->rst = 1;
    top->addr = 0; top->sel = 0; top->we = 0; top->din = 0;
    top->if_data_in = 0;
    top->sub_clk = 0; top->sub_data = 0; top->sub_wfclk = 0;
    top->sub_scor = 0;
    tick(); tick();
    top->rst = 0; top->eval();

    printf("\nidle\n");
    ck("not busy", top->cmd_busy == 0);
    ck("not driving IF_DATA", top->if_data_oe == 0);
    ck("the clock is parked low", top->if_clk == 0);
    ckx("status reads idle", peek(CD_STATUS) & 3, 0);

    printf("\na command byte goes out, as the drive would see it\n");
    wr(CD_DATA, 0xA5);
    ck("busy", top->cmd_busy == 1);
    ck("IF_DIR says Akiko is driving", top->if_dir == 1);
    ck("and it is driving", top->if_data_oe == 1);
    ckx("the drive reconstructs the byte, MSB first", drive_receive(), 0xA5);
    ck("and the link goes idle", top->cmd_busy == 0);
    ck("letting go of IF_DATA", top->if_data_oe == 0);
    ck("with the clock parked low again", top->if_clk == 0);

    printf("\nanother, with a different bit pattern\n");
    // 0x01 and 0x80 between them catch a reversed shift and an
    // off-by-one count, which a symmetrical pattern cannot.
    wr(CD_DATA, 0x01);
    ckx("$01 arrives as $01", drive_receive(), 0x01);
    wr(CD_DATA, 0x80);
    ckx("$80 arrives as $80", drive_receive(), 0x80);

    printf("\nand a byte comes back\n");
    wr(CD_CTRL, 0x01);                 // start a receive
    ck("busy", top->cmd_busy == 1);
    ck("IF_DIR says the DRIVE is driving", top->if_dir == 0);
    ck("so Akiko is not", top->if_data_oe == 0);
    ckx("eight bits were clocked", drive_send(0x3D), 8);
    ck("and the link is idle", top->cmd_busy == 0);
    // $3D rather than something symmetrical: $3C reversed is $3C,
    // so a core that shifted a received byte in backwards would
    // pass. One bit of asymmetry is the whole test.
    ckx("the received byte is readable", peek(CD_DATA) & 0xff, 0x3D);

    printf("\na control write with the bit clear starts nothing\n");
    wr(CD_CTRL, 0x00);
    ck("still idle", top->cmd_busy == 0);
    ck("and the clock is still parked", top->if_clk == 0);

    printf("\nthe status register reports the link\n");
    wr(CD_DATA, 0x55);
    ck("busy while a transfer is running", (peek(CD_STATUS) & 1) == 1);
    drive_receive();
    ck("and not after", (peek(CD_STATUS) & 1) == 0);

    printf("\nIF_CLK runs at the rate CLK_DIV asks for\n");
    // Counted against the core clock, not compared with anything else:
    // a divider one clock out gets the bit order, the count and the
    // edges all right and the rate wrong, and nothing above can see it.
    {
        const int CLK_DIV = 4;         // the parameter's default
        wr(CD_DATA, 0xFF);
        int clocks = 0, edges = 0, prev = top->if_clk;
        while (top->cmd_busy && clocks < 400) {
            tick(); clocks++;
            if (prev != top->if_clk) edges++;
            prev = top->if_clk;
        }
        // Eight bits is sixteen half-periods, each CLK_DIV clocks.
        ckx("sixteen half periods", edges, 16);
        ckx("of CLK_DIV core clocks each", clocks, 16 * CLK_DIV);
    }

    printf("\nsubcode: eight bits and a word clock make a byte\n");
    sub_scor();
    for (int i = 7; i >= 0; i--) sub_bit((0x9B >> i) & 1);
    sub_word();
    ck("a byte is ready", top->sub_ready == 1);
    ckx("and it is the byte sent, MSB first", peek(CD_SUBCODE) & 0xff, 0x9B);
    ckx("the status register says so too", (peek(CD_STATUS) >> 1) & 1, 1);

    printf("\nand reading it clears the ready flag\n");
    rd(CD_SUBCODE);
    ck("cleared", top->sub_ready == 0);
    ckx("so software can tell the next byte from the same one again",
        (peek(CD_STATUS) >> 1) & 1, 0);

    printf("\na second byte, to show the shift register is not sticky\n");
    for (int i = 7; i >= 0; i--) sub_bit((0x24 >> i) & 1);
    sub_word();
    ckx("the new byte", peek(CD_SUBCODE) & 0xff, 0x24);
    rd(CD_SUBCODE);

    printf("\nSCOR mid-byte restarts the bit count\n");
    // Three bits of rubbish, then a block start, then a real byte.
    // A core that let the rubbish stay would report the first byte of
    // every block shifted by three.
    for (int i = 0; i < 3; i++) sub_bit(1);
    sub_scor();
    for (int i = 7; i >= 0; i--) sub_bit((0x5A >> i) & 1);
    sub_word();
    ckx("the byte after SCOR is clean", peek(CD_SUBCODE) & 0xff, 0x5A);
    rd(CD_SUBCODE);

    printf("\nand a PARTIAL group is discarded, not latched\n");
    // This is the check that makes SCOR observable at all. Five bits
    // and a word clock is not a byte, so nothing may be handed to
    // software: a core that latched whatever eight bits were in the
    // shift register would pass every test above and report a byte
    // made of the previous one.
    sub_scor();
    for (int i = 0; i < 5; i++) sub_bit(1);
    sub_word();
    ck("no byte is ready", top->sub_ready == 0);
    ckx("and the status register agrees", (peek(CD_STATUS) >> 1) & 1, 0);

    printf("\nthe count restarts at a byte boundary too\n");
    // Eight more bits after that aborted group make a byte, which they
    // only do if SUB_WFCLK reset the count as well as SCOR.
    for (int i = 7; i >= 0; i--) sub_bit((0xE7 >> i) & 1);
    sub_word();
    ckx("the next full byte arrives", peek(CD_SUBCODE) & 0xff, 0xE7);
    rd(CD_SUBCODE);

    printf("\nand the word boundary is what resets it: three bits is not a byte\n");
    // A core that let the count SATURATE at eight instead of resetting
    // it here would latch a byte for every word clock from now on,
    // whatever arrived. Three bits must not be a byte.
    for (int i = 0; i < 3; i++) sub_bit(1);
    sub_word();
    ck("nothing ready", top->sub_ready == 0);

    printf("\nSCOR DISCARDS what came before it\n");
    // Five bits, then a block start, then three more. Eight bits have
    // arrived but only three belong to this block, so there is no byte.
    // A core that ignored SCOR would count eight and hand one over --
    // and that is the only test in this file which can tell.
    sub_word();                        // a known starting point
    rd(CD_SUBCODE);
    for (int i = 0; i < 5; i++) sub_bit(1);
    sub_scor();
    for (int i = 0; i < 3; i++) sub_bit(0);
    sub_word();
    ck("no byte, because only three bits were in the block",
       top->sub_ready == 0);

    printf("\nseven bits is not a byte either\n");
    sub_scor();
    for (int i = 0; i < 7; i++) sub_bit(1);
    sub_word();
    ck("nothing ready", top->sub_ready == 0);

    printf("\nSCOR is handled BEFORE a bit arriving with it\n");
    // The coincident case. SCOR first means the bit belongs to the new
    // block, so seven more make a byte; the other order loses it and
    // seven is not eight.
    sub_scor();
    sub_bit_with_scor(1);
    for (int i = 0; i < 7; i++) sub_bit(1);
    sub_word();
    ck("eight bits, so a byte", top->sub_ready == 1);
    ckx("all ones", peek(CD_SUBCODE) & 0xff, 0xFF);
    rd(CD_SUBCODE);

    printf("\nnothing is driven for somebody else's address\n");
    top->addr = 0x0100; top->sel = 1; top->we = 0; top->eval();
    ck("not ours: not answering", top->dout_oe == 0);
    top->addr = CD_STATUS; top->eval();
    ck("ours: answering", top->dout_oe == 1);
    ck("even though the value is zero", top->dout == 0);
    top->we = 1; top->eval();
    ck("and not on a write", top->dout_oe == 0);
    top->we = 0; top->sel = 0; top->eval();
    ck("nor without a select", top->dout_oe == 0);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
