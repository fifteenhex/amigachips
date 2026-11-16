// tb_agnus_sprdma.cpp - the sprite DMA engine.
//
//     make check-agnus_sprdma
//
// Denise draws the sprites; AGNUS RUNS THEM. This walks each sprite's
// list in memory -- a position word, a control word, then two words per
// line -- and writes what it fetches into Denise's registers. The
// checks here drive it directly, which is the only way to see the
// vertical comparison in isolation:
//
//   * VSTOP takes precedence over VSTART, so a sprite whose VSTART is
//     already behind the beam never starts. That is how software
//     disables a sprite without turning DMA off.
//   * the list is picked up on the LAST line of vertical blank, and
//     after that only on a VSTOP line -- which is what lets one sprite
//     channel show several sprites down the screen.
//   * vertical blank stops the data.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

#include "Vagnus_sprdma.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>

static Vagnus_sprdma *top;
static int fails;

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckx(const char *w, int got, int want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %04x want %04x\n", w, got, want); fails++; }
}

// What the engine wrote, by register, for sprite 0 -- and the address
// of the last write, so the other seven can be told apart from it.
static int w_pos, w_ctl, w_data, w_datb, n_writes, last_addr;
static void clear_writes() {
    w_pos = w_ctl = w_data = w_datb = -1; n_writes = 0; last_addr = -1;
}

static void clk1() {
    top->clk = 0; top->eval(); top->clk = 1; top->eval();
    if (top->rga_we) {
        n_writes++;
        last_addr = top->rga_addr;
        switch (top->rga_addr - (0x140 >> 1)) {
            case 0: w_pos  = top->rga_data; break;
            case 1: w_ctl  = top->rga_data; break;
            case 2: w_data = top->rga_data; break;
            case 3: w_datb = top->rga_data; break;
            default: break;
        }
    }
}

static void wr(int byte_off, uint16_t v) {
    top->we = 1; top->addr = byte_off >> 1; top->din = v;
    clk1();
    top->we = 0; top->eval();
}

// One line: the line strobe, then serve whatever slots are asked for.
// The two words a sprite asks for are answered with `w1` and `w2`.
// The same for any sprite: `which` is the slot bit the allocator
// answers, so a check can see that sprite 7's words go to sprite 7's
// registers.
static void line_for(int which, int vpos, bool vblank, bool vblend,
                     uint16_t w1, uint16_t w2) {
    top->vpos = vpos; top->vblank = vblank; top->vblend = vblend;
    top->line_start = 1; top->eval();
    clk1();
    top->line_start = 0; top->eval();
    for (int slot = 0; slot < 2; slot++) {
        if (!(top->dma_req & (1 << which))) break;
        top->dma_ack = (uint8_t)(1 << which);
        top->dma_din = slot ? w2 : w1;
        top->eval();
        clk1();
        top->dma_ack = 0; top->eval();
        clk1();
    }
    for (int i = 0; i < 4; i++) clk1();
}

static void line(int vpos, bool vblank, bool vblend,
                 uint16_t w1, uint16_t w2) {
    top->vpos = vpos; top->vblank = vblank; top->vblend = vblend;
    top->line_start = 1; top->eval();
    clk1();
    top->line_start = 0; top->eval();

    // The slot allocator's two sprite slots, answered in order.
    for (int slot = 0; slot < 2; slot++) {
        if (!(top->dma_req & 1)) break;
        top->dma_ack = 0x01;
        top->dma_din = slot ? w2 : w1;
        top->eval();
        clk1();
        top->dma_ack = 0; top->eval();
        clk1();
    }
    // ...and a few clocks of line with nothing happening.
    for (int i = 0; i < 4; i++) clk1();
}

static void reset_chip() {
    top->rst = 1; top->we = 0; top->addr = 0; top->din = 0;
    top->vpos = 0; top->line_start = 0; top->vblank = 1; top->vblend = 0;
    top->dma_ena = 0; top->dma_ack = 0; top->dma_din = 0;
    clear_writes();
    clk1(); clk1();
    top->rst = 0; clk1();
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vagnus_sprdma;
    reset_chip();

    // ---- the list is picked up at the end of vertical blank ------------------
    printf("the list is picked up on the last line of vertical blank\n");
    top->dma_ena = 1; top->eval();
    clear_writes();
    // A line inside the blank, which is not the last: nothing happens.
    line(10, true, false, 0x1111, 0x2222);
    ckx("a line inside vertical blank fetches nothing", n_writes, 0);

    // The last line of the blank: two words, into SPRxPOS and SPRxCTL.
    clear_writes();
    line(25, true, true, (uint16_t)(40 << 8), (uint16_t)(44 << 8));
    ckx("the last line fetches two words", n_writes, 2);
    ckx("the first goes to SPRxPOS", w_pos, 40 << 8);
    ckx("and the second to SPRxCTL", w_ctl, 44 << 8);
    ck("and neither to the data registers", w_data < 0 && w_datb < 0);

    // ---- then the data, from VSTART to VSTOP --------------------------------
    printf("\nthen the data, from VSTART to VSTOP\n");
    clear_writes();
    line(30, false, false, 0xAAAA, 0x5555);
    ckx("a line before VSTART fetches nothing", n_writes, 0);

    clear_writes();
    line(40, false, false, 0xAAAA, 0x5555);
    ckx("the VSTART line fetches two words", n_writes, 2);
    ckx("the first goes to SPRxDATA", w_data, 0xAAAA);
    ckx("and the second to SPRxDATB", w_datb, 0x5555);

    clear_writes();
    line(41, false, false, 0xBBBB, 0x6666);
    ckx("and so does every line after it", n_writes, 2);
    ckx("with that line's data", w_data, 0xBBBB);

    // VSTOP: the next list entry's position and control words, not data.
    clear_writes();
    line(44, false, false, (uint16_t)(60 << 8), (uint16_t)(70 << 8));
    ckx("the VSTOP line fetches two words", n_writes, 2);
    ckx("into SPRxPOS", w_pos, 60 << 8);
    ckx("and SPRxCTL -- the next entry in the list", w_ctl, 70 << 8);
    ck("and not into the data registers", w_data < 0 && w_datb < 0);

    clear_writes();
    line(45, false, false, 0xCCCC, 0x7777);
    ckx("the line after VSTOP fetches nothing", n_writes, 0);

    // ...and the new entry works: VSTART 60, VSTOP 70.
    clear_writes();
    line(60, false, false, 0xDDDD, 0x8888);
    ckx("the new entry's VSTART starts the data again", n_writes, 2);
    ckx("with its data", w_data, 0xDDDD);

    // ---- VSTOP takes precedence ----------------------------------------------
    //
    // A sprite whose VSTART is at or behind the beam never starts: the
    // engine waits for VSTOP instead. That is how software disables a
    // sprite without turning DMA off -- point it at a list whose
    // positions are already past.
    printf("\nVSTOP takes precedence over VSTART\n");
    reset_chip();
    top->dma_ena = 1; top->eval();
    // A list whose VSTART and VSTOP are the same line.
    line(25, true, true, (uint16_t)(50 << 8), (uint16_t)(50 << 8));
    clear_writes();
    // The words fetched on that line are the next entry either way --
    // it is a VSTOP line, so they are position and control words.
    line(50, false, false, (uint16_t)(90 << 8), (uint16_t)(99 << 8));
    ckx("VSTART and VSTOP on the same line fetches the next entry",
        n_writes, 2);
    ck("as position and control words, not data",
       w_pos >= 0 && w_data < 0);
    // THE LINE AFTER is what tells the two apart: with VSTOP taking
    // precedence the sprite never started, so nothing is fetched. A
    // core that let VSTART win would be running, and software's way of
    // disabling a sprite -- a list whose positions are already past --
    // would stop working.
    clear_writes();
    line(51, false, false, 0xAAAA, 0x5555);
    ckx("and the sprite did not start: VSTOP won", n_writes, 0);

    // ---- the ninth bits ------------------------------------------------------
    //
    // A sprite's vertical position is nine bits and SPRxPOS holds eight
    // of them: bit 2 of SPRxCTL is VSTART's ninth and bit 1 is VSTOP's.
    // Without them a sprite could not be placed below line 255, and
    // swapping them puts it hundreds of lines from where it belongs.
    printf("\nthe ninth bits of VSTART and VSTOP\n");
    reset_chip();
    top->dma_ena = 1; top->eval();
    // VSTART 300 and VSTOP 44: the start needs its ninth bit and the
    // stop does not, so a swap is visible in both directions.
    line(25, true, true, (uint16_t)((300 & 0xFF) << 8),
                         (uint16_t)((44 << 8) | 0x0004));
    clear_writes();
    line(44, false, false, 0xAAAA, 0x5555);
    // Line 44 is VSTOP, so the next entry is fetched and no data.
    ck("line 44 is VSTOP, not VSTART", w_pos >= 0 && w_data < 0);
    // Set the list up again and look at line 300 itself.
    line(25, true, true, (uint16_t)((300 & 0xFF) << 8),
                         (uint16_t)((44 << 8) | 0x0004));
    clear_writes();
    line(300, false, false, 0xBBBB, 0x6666);
    ckx("and line 300 is VSTART, which needs the ninth bit",
        w_data, 0xBBBB);

    // ---- vertical blank stops the data ---------------------------------------
    printf("\nvertical blank stops the data\n");
    reset_chip();
    top->dma_ena = 1; top->eval();
    line(25, true, true, (uint16_t)(40 << 8), (uint16_t)(200 << 8));
    line(40, false, false, 0xAAAA, 0x5555);   // running
    clear_writes();
    line(300, true, false, 0xBBBB, 0x6666);   // the blank, mid-sprite
    ckx("a sprite still running is stopped by the blank", n_writes, 0);

    // ---- SPREN ---------------------------------------------------------------
    printf("\nand SPREN gates all of it\n");
    reset_chip();
    top->dma_ena = 0; top->eval();
    clear_writes();
    line(25, true, true, (uint16_t)(40 << 8), (uint16_t)(200 << 8));
    line(40, false, false, 0xAAAA, 0x5555);
    ckx("with sprite DMA off, nothing is fetched", n_writes, 0);

    // ---- a CPU write sets the comparison too ---------------------------------
    //
    // The engine watches writes to SPRxPOS and SPRxCTL, because
    // software and the copper write them as well -- a write to SPRxCTL
    // while a sprite is running changes its VSTOP.
    printf("\nthe engine watches the registers as well as its fetches\n");
    reset_chip();
    top->dma_ena = 1; top->eval();
    wr(0x140, (uint16_t)(80 << 8));      // SPR0POS: VSTART = 80
    wr(0x142, (uint16_t)(90 << 8));      // SPR0CTL: VSTOP  = 90
    clear_writes();
    line(80, false, false, 0xAAAA, 0x5555);
    ckx("a CPU write to SPRxPOS and SPRxCTL sets the range",
        n_writes, 2);
    ckx("and the data flows from there", w_data, 0xAAAA);

    // ...but a write to SPRxDATA is DATA. It is in the same block of
    // registers and a decode that looked at one address bit too few
    // would take it as a position -- and then a program writing sprite
    // data would move its own sprite up the screen.
    reset_chip();
    top->dma_ena = 1; top->eval();
    wr(0x140, (uint16_t)(80 << 8));      // VSTART = 80
    wr(0x142, (uint16_t)(90 << 8));      // VSTOP  = 90
    wr(0x144, (uint16_t)(40 << 8));      // SPR0DATA: not a position
    wr(0x146, (uint16_t)(50 << 8));      // SPR0DATB: nor this
    clear_writes();
    line(40, false, false, 0xAAAA, 0x5555);
    ckx("a write to SPRxDATA does not move the sprite", n_writes, 0);
    clear_writes();
    line(80, false, false, 0xBBBB, 0x6666);
    ckx("and the range is still the one that was asked for",
        w_data, 0xBBBB);

    // ---- each sprite writes its own registers ---------------------------------
    //
    // Eight sprites, eight sets of four registers. A core that wrote
    // sprite 0's for all of them would show one sprite eight times
    // over.
    printf("\neach sprite writes its own registers\n");
    reset_chip();
    top->dma_ena = 1; top->eval();
    line_for(7, 25, true, true, (uint16_t)(40 << 8), (uint16_t)(200 << 8));
    clear_writes();
    line_for(7, 40, false, false, 0xABCD, 0x1234);
    printf("       the last write went to RGA address $%03x\n",
           last_addr * 2);
    ckx("sprite 7's second word goes to SPR7DATB",
        last_addr, (0x146 + 8 * 7) >> 1);
    ck("and not to sprite 0's", last_addr != ((0x146) >> 1));

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
