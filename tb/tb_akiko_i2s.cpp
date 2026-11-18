// tb_akiko_i2s.cpp - the CD32's audio output.
//
//     make check-akiko_i2s
//
// Tested against a MODEL OF THE DAC, not against the core's own
// registers: the testbench samples DA_DATA on the rising edge of
// DA_BCLK, MSB first, splits the stream on DA_LRCLK, and compares the
// words it reconstructs. That is the only way to catch a clock edge
// the wrong way round, which is the bug this interface actually gets.
//
// Two things beyond "the bits come out":
//
//   * the two channels of ONE sample pair must stay together. A core
//     that re-read its right input when the left word finished would
//     put the channels one sample apart -- inaudible, and every
//     measurement catches it.
//   * DA_C2PO must travel WITH its sample. The C2 pointer says this
//     sample is unrecoverable so the player should interpolate; a
//     pointer that arrived a word late would mark the wrong sample and
//     turn a scratch's faint tick into a full-scale click.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

#include "Vakiko_i2s.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>

static Vakiko_i2s *top;
static int fails;

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckx(const char *w, long got, long want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got $%04lx want $%04lx\n", w, got, want);
           fails++; }
}

static void tick() {
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
}

// The DAC's end of the wire. Collects complete 16-bit words, each
// tagged with the LRCLK level it arrived under and the C2 pointer seen
// with its last bit.
struct Word { int value; int chan; int c2; };
static Word words[64];
static int nwords;

static void run(int clocks) {
    static int bits = 0, acc = 0, chan = -1, c2 = 0;
    int prev = top->da_bclk;
    for (int i = 0; i < clocks; i++) {
        tick();
        if (!prev && top->da_bclk) {           // the DAC samples here
            if (chan < 0) chan = top->da_lrclk;
            acc = (acc << 1) | (top->da_data & 1);
            c2 |= top->da_c2po & 1;
            if (++bits == 16) {
                if (nwords < 64) words[nwords++] = { acc & 0xffff, chan, c2 };
                bits = 0; acc = 0; c2 = 0; chan = -1;
            }
        }
        prev = top->da_bclk;
    }
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vakiko_i2s;

    top->clk = 0; top->rst = 1;
    top->left = 0; top->right = 0; top->c2 = 0; top->valid = 0;
    tick(); tick();
    top->rst = 0; top->eval();

    printf("\nthe link asks for a sample pair\n");
    // Run until the first request, which is what says the engine is
    // turning over rather than stalled.
    int saw_req = 0;
    for (int i = 0; i < 400 && !saw_req; i++) {
        tick();
        if (top->sample_req) saw_req = 1;
    }
    ck("sample_req arrives", saw_req == 1);


    printf("\na pair goes out, as the DAC would see it\n");
    top->left = 0x1234; top->right = 0x5678; top->c2 = 0; top->valid = 1;
    top->eval();
    nwords = 0;
    run(600);
    ck("at least two words arrived", nwords >= 2);
    {
        // Look for THIS pair rather than the first left word there is:
        // the word already in flight when the inputs were set belongs
        // to the silence before it, and skipping that is bookkeeping,
        // not leniency -- the value and the channel are both still
        // checked below.
        int i = 0;
        while (i + 1 < nwords && !(words[i].chan == 0 &&
                                   words[i].value == 0x1234)) i++;
        ck("the pair was found", i + 1 < nwords);
        if (i + 1 < nwords) {
            ckx("the left channel", words[i].value, 0x1234);
            ckx("LRCLK is LOW for it", words[i].chan, 0);
            ckx("the right channel follows", words[i+1].value, 0x5678);
            ckx("with LRCLK HIGH", words[i+1].chan, 1);
            ckx("and no C2 pointer on either", words[i].c2 | words[i+1].c2, 0);
        }
    }

    printf("\nthe two channels of ONE pair stay together\n");
    // Change the right input the instant the left word starts going
    // out. The right word that follows must be the one that came with
    // this pair, not the new value: a core that re-read its input here
    // would put the channels one sample apart.
    top->left = 0x0F0F; top->right = 0xAAAA; top->eval();
    nwords = 0;
    run(80);                              // part-way into a word
    top->right = 0x5555; top->eval();     // the input moves underneath
    run(600);
    {
        int i = 0;
        while (i + 1 < nwords && !(words[i].chan == 0 &&
                                   words[i].value == 0x0F0F)) i++;
        ck("the pair was found", i + 1 < nwords);
        if (i + 1 < nwords)
            ckx("its right channel is the one it arrived with",
                words[i+1].value, 0xAAAA);
    }

    printf("\nthe C2 pointer travels with its own sample\n");
    // One flagged pair between two clean ones. The flag must appear on
    // the flagged pair's words and on no others.
    top->left = 0x0001; top->right = 0x0002; top->c2 = 0; top->valid = 1;
    top->eval();
    nwords = 0;
    run(1200);
    top->left = 0x0003; top->right = 0x0004; top->c2 = 1; top->eval();
    run(1200);
    top->left = 0x0005; top->right = 0x0006; top->c2 = 0; top->eval();
    run(1200);
    {
        int flagged = 0, clean = 0, flagged_clean = 0, clean_flagged = 0;
        for (int i = 0; i < nwords; i++) {
            bool is_flagged_pair = (words[i].value == 0x0003 ||
                                    words[i].value == 0x0004);
            bool is_clean_pair   = (words[i].value == 0x0001 ||
                                    words[i].value == 0x0002 ||
                                    words[i].value == 0x0005 ||
                                    words[i].value == 0x0006);
            if (is_flagged_pair) {
                flagged++;
                if (!words[i].c2) flagged_clean++;
            }
            if (is_clean_pair) {
                clean++;
                if (words[i].c2) clean_flagged++;
            }
        }
        ck("the flagged pair went out", flagged >= 2);
        ck("clean pairs went out", clean >= 2);
        ckx("every word of the flagged pair carries C2PO", flagged_clean, 0);
        ckx("and no clean word carries it", clean_flagged, 0);
    }

    printf("\nnothing but zero goes out when there is no sample\n");
    // A DAC fed a held stale sample makes a constant tone; fed zero it
    // is silent, which is the right failure.
    top->valid = 0; top->left = 0x7FFF; top->right = 0x7FFF;
    top->c2 = 0; top->eval();
    nwords = 0;
    run(1500);
    {
        // The pair in flight when `valid` dropped still goes out, so
        // the test is about where it ENDS UP: the last four words must
        // all be zero. A core that held its last sample would make a
        // constant tone, and every one of those words would be 0x7FFF.
        int tail_nonzero = 0;
        for (int i = (nwords > 4 ? nwords - 4 : 0); i < nwords; i++)
            if (words[i].value != 0) tail_nonzero++;
        ck("enough words to judge", nwords >= 6);
        ckx("it settles to zero rather than holding the last sample",
            tail_nonzero, 0);
    }

    printf("\nsample_req is a PULSE, not a level\n");
    // Last, because it ticks the clock without the word model above
    // following along -- and a held request is a thing the word model
    // cannot see anyway. A request stuck high would be read as a new
    // one on every core clock by whatever feeds this block, which for
    // a FIFO means draining it at the core clock rate instead of the
    // sample rate.
    {
        int high = 0, back_to_back = 0, prev = 0;
        for (int i = 0; i < 700; i++) {
            tick();
            if (top->sample_req) {
                high++;
                if (prev) back_to_back++;
            }
            prev = top->sample_req;
        }
        ck("more than one request in the window", high >= 2);
        ckx("and never two clocks in a row", back_to_back, 0);
    }

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
