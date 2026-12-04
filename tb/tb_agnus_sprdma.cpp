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
// ...and the whole sequence of them, which is what a wide fetch needs:
// one register written several times over is only visible as an order.
static int seq_addr[32], seq_data[32], n_seq;
static void clear_writes() {
    w_pos = w_ctl = w_data = w_datb = -1; n_writes = 0; last_addr = -1;
    n_seq = 0;
}

static void clk1() {
    top->clk = 0; top->eval(); top->clk = 1; top->eval();
    if (top->rga_we) {
        n_writes++;
        last_addr = top->rga_addr;
        if (n_seq < 32) {
            seq_addr[n_seq] = top->rga_addr;
            seq_data[n_seq] = top->rga_data;
            n_seq++;
        }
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
    // One word a DATA fetch, which is every part before AGA.
    top->words_wide = 1;
    top->sscan2 = 0;
    clear_writes();
    clk1(); clk1();
    top->rst = 0; clk1();
}

// A line served WORD BY WORD, following `dma_more`: the allocator holds
// the slot for as long as the engine says the fetch is not finished,
// which is how a wide fetch gets its extra words. Records, per word,
// whether `dma_more` was asserted while that word was being taken.
static int n_words, more_at[32];
// `dma_more` seen while NO sprite is being acked. It must never be
// asserted there: the signal says "the slot that was granted is not
// finished", and with nothing granted there is no slot to hold -- a
// core that asserted it anyway would keep the memory pointed at a
// sprite through somebody else's cycle.
static int more_idle;

// `w1` and `w2` are the first two words returned, for a line whose
// control pair sets up the lines that follow; the rest are counted up
// from $1000 so the ORDER of a wide fetch is visible in the data.
static void wide_line(int vpos, bool vblank, bool vblend,
                      int w1 = -1, int w2 = -1, int which = 0,
                      int w2_at = 1) {
    top->vpos = vpos; top->vblank = vblank; top->vblend = vblend;
    top->line_start = 1; top->eval();
    clk1();
    top->line_start = 0; top->eval();
    clear_writes();
    n_words = 0;
    more_idle = 0;
    while (n_words < 32 && (top->dma_req & (1 << which))) {
        top->dma_ack = (uint8_t)(1 << which);
        top->dma_din = (uint16_t)((n_words == 0 && w1 >= 0) ? w1
                                : (n_words == w2_at && w2 >= 0) ? w2
                                : 0x1000 + n_words);
        top->eval();
        more_at[n_words] = top->dma_more;
        clk1();
        n_words++;
        top->dma_ack = 0; top->eval();
        if (top->dma_more) more_idle++;
        clk1();
        if (top->dma_more) more_idle++;
    }
    for (int i = 0; i < 4; i++) clk1();
}

// The `dma_more` pattern as a bit string, oldest word first.
static int more_pattern() {
    int p = 0;
    for (int i = 0; i < n_words; i++) p |= (more_at[i] ? 1 : 0) << i;
    return p;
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

    // ---- a multiplexed sprite whose VSTART is the last one's VSTOP -----------
    //
    // The VSTOP line fetches the next entry's POS and CTL, so a VSTART of
    // that same line arrives after the line's start was compared. The
    // hardware compares continuously (WinUAE sprstartstop on every POS
    // and CTL write), so the next entry starts on the following line.
    // Comparing only at line start lost it for the whole frame.
    printf("\na multiplexed sprite whose VSTART is the last one's VSTOP\n");
    reset_chip();
    top->dma_ena = 1; top->eval();
    line(25, true, true, (uint16_t)(30 << 8), (uint16_t)(40 << 8));
    line(30, false, false, 0xAAAA, 0x5555);
    // VSTOP 40: the next entry, VSTART 40 and VSTOP 45.
    line(40, false, false, (uint16_t)(40 << 8), (uint16_t)(45 << 8));
    clear_writes();
    line(41, false, false, 0xBBBB, 0x6666);
    ckx("it starts on the next line: two data words", n_writes, 2);
    ck("as data, not position", w_data >= 0 && w_pos < 0);
    // ...and a list entry with VSTART = VSTOP still never starts, even
    // when it arrives this way.
    reset_chip();
    top->dma_ena = 1; top->eval();
    line(25, true, true, (uint16_t)(30 << 8), (uint16_t)(40 << 8));
    line(30, false, false, 0xAAAA, 0x5555);
    line(40, false, false, (uint16_t)(40 << 8), (uint16_t)(40 << 8));
    clear_writes();
    line(41, false, false, 0xBBBB, 0x6666);
    ckx("but one with VSTART = VSTOP = that line does not", n_writes, 0);

    // ---- SSCAN2: sprite scan doubling ----------------------------------------
    //
    // FMODE bit 15 with SPRxPOS bit 7 set: the sprite fetches new data only
    // on the lines of its VSTART's parity, and Lisa shows each line twice
    // from her holding registers (WinUAE skips the fetch on the others).
    // Without bit 7, or without SSCAN2, it fetches every line.
    printf("\nSSCAN2: a scan-doubled sprite fetches every other line\n");
    for (int variant = 0; variant < 3; variant++) {
        reset_chip();
        top->dma_ena = 1;
        top->sscan2 = (variant != 2); top->eval();
        uint16_t pos = (uint16_t)((30 << 8) | (variant == 1 ? 0x0000 : 0x0080));
        line(25, true, true, pos, (uint16_t)(40 << 8));
        int fetched = 0;
        for (int v = 30; v < 34; v++) {
            clear_writes();
            line(v, false, false, 0xAAAA, 0x5555);
            if (n_writes == 2) fetched |= 1 << (v - 30);
        }
        if (variant == 0)
            ckx("with SSCAN2 and POS bit 7: lines 30 and 32 only", fetched, 0x5);
        else if (variant == 1)
            ckx("without POS bit 7: every line", fetched, 0xF);
        else
            ckx("without SSCAN2: every line", fetched, 0xF);
    }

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


    // ---- the WIDE SPRITE FETCH (FMODE 3..2) ----------------------------------
    //
    // An AGA sprite is the same sixteen sprite-pixels wide, but at the
    // super-hires pixel rate each one is a quarter the width -- so
    // covering the same screen distance needs two or four times the
    // data. The extra words belong to the SLOT THAT WAS GRANTED, which
    // is what `dma_more` holds, and they go to the SAME REGISTER, which
    // Denise assembles: see rtl/denise8362/denise_sprites.sv.
    printf("\nthe wide sprite fetch\n");
    reset_chip();
    top->dma_ena = 1; top->eval();
    top->words_wide = 4; top->eval();
    // Pick the list up first, so the following lines are data lines.
    line(25, true, true, (uint16_t)(40 << 8), (uint16_t)(200 << 8));

    wide_line(40, false, false);
    ckx("four words a half: eight words on a data line", n_words, 8);
    // The slot is held through every word but the last of each fetch,
    // so the pattern is three held then released, twice over.
    ckx("the slot is held for all but the last word of each fetch",
        more_pattern(), 0b01110111);
    ckx("the first four words are all SPR0DATA",
        (seq_addr[0] == (0x144 >> 1)) + (seq_addr[1] == (0x144 >> 1))
      + (seq_addr[2] == (0x144 >> 1)) + (seq_addr[3] == (0x144 >> 1)), 4);
    ckx("and the second four all SPR0DATB",
        (seq_addr[4] == (0x146 >> 1)) + (seq_addr[5] == (0x146 >> 1))
      + (seq_addr[6] == (0x146 >> 1)) + (seq_addr[7] == (0x146 >> 1)), 4);
    // Successive words, in the order fetched: Denise assembles them
    // newest-at-the-bottom, so the ORDER is the whole content.
    ckx("the words arrive in the order they were fetched",
        (seq_data[0] == 0x1000) && (seq_data[3] == 0x1003), 1);
    ckx("and the slot is not held when no sprite was granted",
        more_idle, 0);

    // Two words a fetch is the other wide code.
    top->words_wide = 2; top->eval();
    wide_line(41, false, false);
    ckx("two words a half: four words on a data line", n_words, 4);
    ckx("with the slot held once in each fetch", more_pattern(), 0b0101);

    // And one is the width every part before AGA has.
    top->words_wide = 1; top->eval();
    wide_line(42, false, false);
    ckx("one word a half: two words, as it always was", n_words, 2);
    ckx("and the slot is never held", more_pattern(), 0b00);

    // ...and it is THE GRANTED SPRITE's fetch that is counted, not
    // sprite 0's. Eight sprites fetch through one slot allocator, and a
    // core that watched a fixed one would hold the memory for a sprite
    // that was not asking -- or let go in the middle of the one that
    // was.
    reset_chip();
    top->dma_ena = 1; top->eval();
    top->words_wide = 4; top->eval();
    line_for(7, 25, true, true, (uint16_t)(40 << 8), (uint16_t)(200 << 8));
    wide_line(40, false, false, -1, -1, 7);
    ckx("sprite 7 fetches four words a half too", n_words, 8);
    ckx("with the slot held for its own fetch",
        more_pattern(), 0b01110111);
    ckx("and sprite 7's words go to sprite 7's registers",
        seq_addr[0], (0x144 + 8 * 7) >> 1);

    // ---- THE CONTROL WORDS ARE FETCHED AS WIDE AS THE DATA ------------------
    //
    // SPRxPOS and SPRxCTL are 16-bit registers, so each takes the first
    // word of its fetch, but the fetch is as wide as FMODE says: a 64-bit
    // sprite's list is POS,0,0,0,CTL,0,0,0. A core that fetched the
    // control words one each would take CTL from a padding word and the
    // data from the middle of the list.
    // The padding here is 0x1001.. -- VSTOP 16 if it were taken.
    printf("\nthe control words are fetched as wide as the data\n");
    reset_chip();
    top->dma_ena = 1; top->eval();
    top->words_wide = 4; top->eval();
    // The last line of vertical blank, where the list is picked up:
    // VSTART 40, VSTOP 200, CTL at word 4.
    wide_line(25, true, true, 40 << 8, 200 << 8, 0, 4);
    ckx("a control line fetches four words a register", n_words, 8);
    ckx("with the slot held for each fetch", more_pattern(), 0b01110111);
    ckx("but only two of them are written", n_seq, 2);
    ckx("the first is SPR0POS", seq_addr[0], 0x140 >> 1);
    ckx("from the first word", seq_data[0], 40 << 8);
    ckx("and the second SPR0CTL", seq_addr[1], 0x142 >> 1);
    ckx("from the fifth", seq_data[1], 200 << 8);
    // ...and the NEXT line, which is a data line, is wide too.
    wide_line(40, false, false);
    ckx("the data line that follows is wide", n_words, 8);
    // VSTOP came from word 4, not a padding word: line 199 is still data
    // and line 200 is the next control line.
    wide_line(199, false, false);
    ckx("line 199 is still a data line", seq_addr[0], 0x144 >> 1);
    wide_line(200, false, false);
    ckx("and line 200 the next control line", seq_addr[0], 0x140 >> 1);

    // Two words a fetch: CTL is the third word.
    reset_chip();
    top->dma_ena = 1; top->eval();
    top->words_wide = 2; top->eval();
    wide_line(25, true, true, 40 << 8, 200 << 8, 0, 2);
    ckx("two words a fetch: four on a control line", n_words, 4);
    ckx("still two written", n_seq, 2);
    ckx("CTL from the third word", seq_data[1], 200 << 8);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
