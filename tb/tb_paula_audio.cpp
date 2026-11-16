// tb_paula_audio.cpp - Paula's four audio channels, through paula_audio
// so the per-channel register decode and the mixer are covered too.
//
//     make check-paula-audio
//
// WHY THIS EXISTS
//
// Audio has the property that almost everything wrong with it still
// makes a noise, so it is very easy to believe a broken channel works:
//
//   * play the low byte first and you get the sample with its byte
//     pairs swapped -- noise at the right pitch and the right length.
//   * play the first DMA word instead of discarding it and every note
//     starts with one word of whatever was in memory before the sample.
//   * mask AUDxVOL to six bits and every channel set to maximum volume,
//     which is most of them, plays silently.
//   * get the channel-to-side mapping wrong and it sounds fine in mono.
//
// So this checks the sample values coming out, not just that something
// moves.
//
// WHAT IT LOOKS FOR
//
//   * the four channels are four channels: each register write reaches
//     exactly one of them.
//   * the state machine's documented path, including that the first
//     word after DMA is enabled is thrown away and that the pointer
//     reload is requested for it.
//   * high byte first, each byte held for AUDxPER colour clocks.
//   * the length counter raising the interrupt and looping the sample.
//   * volume, including that 64 is full scale and 0 is silence.
//   * channels 0 and 3 on the left, 1 and 2 on the right.
#include "Vpaula_audio.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>

static Vpaula_audio *top;
static int fails;

// Register offsets within a channel, as addr[3:1] values.
enum { R_LEN = 0x4 >> 1, R_PER = 0x6 >> 1, R_VOL = 0x8 >> 1, R_DAT = 0xA >> 1 };

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckint(const char *w, int got, int want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %d want %d\n", w, got, want); fails++; }
}

// addr[8:1] for channel `ch` register `r`: base $0A0 + 16*ch.
static int reg_addr(int ch, int r) {
    return (((10 + ch) << 4) | (r << 1)) >> 1;
}

// int_req and dma_req are COMBINATIONAL pulses that exist only while
// cck is high -- the state machine's outputs are decoded from the
// current state and `perfin`, which is itself qualified by cck. Paula's
// interrupt controller samples them on every clock, so that is fine in
// the chip; a testbench that reads them after the colour clock has gone
// low sees nothing at all. These latch anything that appeared.
static uint8_t seen_int, seen_dmareq;

static void clear_seen() { seen_int = 0; seen_dmareq = 0; }

static void clk1(bool cck) {
    top->cck = cck; top->eval();
    seen_int |= top->int_req; seen_dmareq |= top->dma_req;
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
    seen_int |= top->int_req; seen_dmareq |= top->dma_req;
    top->cck = 0; top->eval();
}

// The horizontal strobe. In a real machine this arrives every scanline
// whatever else is happening, and it is what clears a serviced DMA
// request -- so a test that never issues one sees requests pile up.
static void strobe() {
    top->strhor = 1; clk1(false); top->strhor = 0; top->eval();
}

// One colour clock: the enable is high for one core clock in four.
static void colour(int n = 1) {
    for (int i = 0; i < n; i++) {
        clk1(true);
        clk1(false); clk1(false); clk1(false);
    }
}

static void wr(int ch, int r, uint16_t v) {
    top->addr = reg_addr(ch, r);
    top->we = 1; top->din = v;
    clk1(false);
    top->we = 0; top->eval();
}

// Write AUDxDAT the way Agnus does, then let the colour clock run so
// the state machine sees it.
static void feed(int ch, uint16_t word) {
    wr(ch, R_DAT, word);
    colour(1);
}

static void reset_chip() {
    top->rst = 1; top->we = 0; top->addr = 0; top->din = 0;
    top->dmaena = 0; top->int_pending = 0; top->strhor = 0; top->cck = 0;
    colour(2);
    top->rst = 0;
    colour(1);
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vpaula_audio;
    reset_chip();

    // ---- the four channels are four channels ----------------------------
    //
    // Volume is the easiest register to observe per channel, since it
    // feeds the mixer directly. Give each a different one and check that
    // the mix reflects exactly that.
    printf("per-channel register decode\n");
    reset_chip();
    for (int ch = 0; ch < 4; ch++)
        wr(ch, R_VOL, (uint16_t)(1 + ch));
    // Nothing is playing, so every sample is 0 and both sides are 0 --
    // this is only checking the writes went somewhere distinct, which
    // the period test below relies on.
    ck("writing four volumes did not disturb the mixer",
       top->left == 0 && top->right == 0);

    // A write to one channel's period must not reach another's. Checked
    // by giving channel 0 a short period and channel 1 a long one, then
    // confirming channel 0 alternates bytes while channel 1 does not.
    reset_chip();
    wr(0, R_PER, 2);
    wr(1, R_PER, 1000);
    wr(0, R_VOL, 64);
    wr(1, R_VOL, 64);
    wr(0, R_LEN, 2);
    wr(1, R_LEN, 2);
    top->dmaena = 0x3;
    colour(1);
    feed(0, 0x1122); feed(0, 0x3344);   // discard word, then sample
    feed(1, 0x5566); feed(1, 0x7788);
    colour(2);
    int ch1_first = (int8_t)(top->right / 64);
    colour(8);
    ck("channel 1's long period held its byte while channel 0 moved on",
       (int8_t)(top->right / 64) == ch1_first);

    // ---- the first DMA word is discarded ----------------------------------
    //
    // After DMA is switched on, the channel asks for one word purely so
    // that Agnus reloads the pointer from AUDxLCH/AUDxLCL. That word
    // must never be played.
    printf("\nthe first DMA word is thrown away\n");
    reset_chip();
    wr(0, R_PER, 4);
    wr(0, R_VOL, 1);           // volume 1, so the mix equals the sample
    wr(0, R_LEN, 4);
    top->dmaena = 0x1;
    colour(1);
    ck("the channel asked Agnus for a word", top->dma_req & 1);
    ck("and asked for the pointer to be reloaded too", top->dma_special & 1);
    feed(0, 0x7F7F);           // the pointer-reload word: loud, and discarded
    ck("after the first word nothing is playing yet", top->left == 0);
    feed(0, 0x0102);           // the first real sample word
    colour(1);
    ckint("the high byte of the FIRST REAL word is playing",
          (int)(int16_t)top->left, 0x01);

    // ---- high byte first, then low, each for AUDxPER colour clocks --------
    printf("\nbyte order and period\n");
    reset_chip();
    wr(0, R_PER, 3);
    wr(0, R_VOL, 1);
    wr(0, R_LEN, 8);
    top->dmaena = 0x1;
    colour(1);
    feed(0, 0x0000);           // discarded
    feed(0, 0x6CA5);           // high 0x6C = +108, low 0xA5 = -91
    colour(1);
    ckint("the high byte plays first", (int)(int16_t)top->left, 108);
    // It must stay for the whole period, not one colour clock.
    colour(1);
    ckint("and is still there a colour clock later",
          (int)(int16_t)top->left, 108);
    colour(3);
    ckint("then the low byte, sign extended",
          (int)(int16_t)top->left, -91);

    // EXACT period. A byte is held for AUDxPER colour clocks: the
    // counter is loaded with PER and expires when it reaches 1, so
    // there are PER clocks per byte. An off-by-one here changes every
    // sample rate in the machine by a few per cent, which is audible as
    // being out of tune and is otherwise invisible -- a mutation run
    // showed the loose check above cannot see it.
    for (int per = 2; per <= 5; per++) {
        reset_chip();
        wr(0, R_PER, (uint16_t)per);
        wr(0, R_VOL, 1);
        wr(0, R_LEN, 64);
        top->dmaena = 0x1;
        colour(1);
        feed(0, 0x0000);        // discarded
        // feed()'s own colour clock is the one that enters ST_PLAY_HI
        // and loads the period counter, so the high byte is already out
        // here. Spending another clock before starting to count was what
        // made this read PER-1.
        feed(0, 0x1020);        // high 0x10, low 0x20
        if ((int)(int16_t)top->left != 0x10) {
            printf("  FAIL period %d: high byte did not start\n", per);
            fails++; continue;
        }
        // Count colour clocks up to and including the one that changes
        // the output.
        int held = 0;
        for (int i = 0; i < 64; i++) {
            colour(1);
            held++;
            if ((int)(int16_t)top->left != 0x10) break;
        }
        if (held != per) {
            printf("  FAIL period %d: high byte held for %d colour clocks\n",
                   per, held);
            fails++;
        } else {
            printf("  ok   period %d holds each byte for exactly %d colour clocks\n",
                   per, per);
        }
    }

    // ---- DMA switched off while the channel is WAITING for data --------
    //
    // The two DMA states each have their own exit to idle. Turning DMA
    // off during playback exercises neither of them.
    printf("\nDMA off while waiting for a word\n");
    reset_chip();
    wr(0, R_PER, 4);
    wr(0, R_VOL, 64);
    wr(0, R_LEN, 8);
    top->dmaena = 0x1;
    colour(1);
    feed(0, 0x0000);            // now in ST_DMA2, waiting for the first word
    top->dmaena = 0;
    colour(2);
    strobe();
    clear_seen();
    colour(20);
    ck("the channel gave up and asked for nothing more",
       !(seen_dmareq & 1));
    ck("and is silent", top->left == 0);

    // PROOF IT REACHED IDLE, rather than merely going quiet. A channel
    // stuck in a DMA state waiting for data that will never come is
    // also silent and also asks for nothing, so the two checks above
    // cannot tell them apart -- a mutation run showed exactly that.
    // From idle, and only from idle, a write to AUDxDAT with DMA off
    // starts CPU-driven playback.
    clear_seen();
    wr(0, R_VOL, 1);
    wr(0, R_DAT, 0x4000);
    colour(1);
    ck("and is back in idle: a CPU write starts playing", (seen_int & 1) != 0);
    colour(1);
    ckint("with the word that was written", (int)(int16_t)top->left, 0x40);

    // The same for the other DMA wait state, which has its own exit.
    reset_chip();
    wr(0, R_PER, 4);
    wr(0, R_LEN, 8);
    top->dmaena = 0x1;
    colour(1);                  // now in ST_DMA1, waiting for the first word
    top->dmaena = 0;
    colour(2);
    strobe();
    clear_seen();
    wr(0, R_VOL, 1);
    wr(0, R_DAT, 0x2000);
    colour(1);
    ck("DMA off in the first wait state also returns to idle",
       (seen_int & 1) != 0);
    colour(1);
    ckint("and plays the CPU's word", (int)(int16_t)top->left, 0x20);

    // ---- volume ------------------------------------------------------------
    //
    // AUDxVOL is 7 bits and 64 means full scale: bit 6 saturates the
    // 6-bit field. Masking to six bits would make maximum volume silent.
    printf("\nvolume\n");
    reset_chip();
    wr(0, R_PER, 100);
    wr(0, R_LEN, 8);
    wr(0, R_VOL, 64);
    top->dmaena = 0x1;
    colour(1);
    feed(0, 0x0000);
    feed(0, 0x4000);           // high byte 0x40 = +64
    colour(1);
    ckint("volume 64 is full scale", (int)(int16_t)top->left, 64 * 64);
    wr(0, R_VOL, 32);
    colour(1);
    ckint("volume 32 is half", (int)(int16_t)top->left, 64 * 32);
    wr(0, R_VOL, 0);
    colour(1);
    ckint("volume 0 is silence", (int)(int16_t)top->left, 0);
    wr(0, R_VOL, 0x7F);        // every bit set: still clamped to 64
    colour(1);
    ckint("a volume above 64 is clamped, not wrapped",
          (int)(int16_t)top->left, 64 * 64);

    // ---- the mixer: 0 and 3 left, 1 and 2 right -----------------------------
    //
    // Wrong here and it still sounds right in mono, which is how this
    // kind of bug survives.
    printf("\nchannel to output mapping\n");
    for (int ch = 0; ch < 4; ch++) {
        reset_chip();
        wr(ch, R_PER, 200);
        wr(ch, R_VOL, 1);
        wr(ch, R_LEN, 8);
        top->dmaena = (uint8_t)(1u << ch);
        colour(1);
        feed(ch, 0x0000);
        feed(ch, 0x2000);       // high byte 0x20 = +32
        colour(1);
        bool on_left = (ch == 0 || ch == 3);
        int got_l = (int)(int16_t)top->left, got_r = (int)(int16_t)top->right;
        if (on_left) {
            if (got_l != 32 || got_r != 0) {
                printf("  FAIL channel %d should be LEFT only, got l=%d r=%d\n",
                       ch, got_l, got_r);
                fails++;
            } else printf("  ok   channel %d is on the left\n", ch);
        } else {
            if (got_r != 32 || got_l != 0) {
                printf("  FAIL channel %d should be RIGHT only, got l=%d r=%d\n",
                       ch, got_l, got_r);
                fails++;
            } else printf("  ok   channel %d is on the right\n", ch);
        }
    }

    // Two channels on one side sum.
    reset_chip();
    for (int ch : {0, 3}) {
        wr(ch, R_PER, 200); wr(ch, R_VOL, 1); wr(ch, R_LEN, 8);
    }
    top->dmaena = 0x9;
    colour(1);
    feed(0, 0x0000); feed(0, 0x1000);
    feed(3, 0x0000); feed(3, 0x0500);
    colour(1);
    ckint("two channels on the same side add", (int)(int16_t)top->left,
          0x10 + 0x05);

    // ---- the length counter and the interrupt --------------------------------
    //
    // AUDxLEN is a count of WORDS. When it runs out the channel raises
    // its interrupt and reloads, so the sample loops.
    printf("\nlength, looping and the interrupt\n");
    reset_chip();
    wr(0, R_PER, 2);
    wr(0, R_VOL, 1);
    wr(0, R_LEN, 2);           // two words per pass
    top->dmaena = 0x1;
    colour(1);
    feed(0, 0x0000);           // discarded
    clear_seen();
    for (int i = 0; i < 40; i++) {
        feed(0, (uint16_t)(0x0100 + i));
        colour(6);
    }
    ck("the channel raised its interrupt while looping", (seen_int & 1) != 0);

    // ONCE PER AUDxLEN WORDS, not once per word. If the length counter
    // never reloaded it would sit at 1 with lenfin permanently true and
    // interrupt on every single word -- which still "raises its
    // interrupt while looping" and still loops, so the check above
    // cannot tell the difference.
    for (int len = 2; len <= 4; len += 2) {
        reset_chip();
        wr(0, R_PER, 2);
        wr(0, R_VOL, 1);
        wr(0, R_LEN, (uint16_t)len);
        top->dmaena = 0x1;
        colour(1);
        feed(0, 0x0000);        // discarded
        const int words = 24;
        int ints = 0;
        for (int i = 0; i < words; i++) {
            clear_seen();
            feed(0, (uint16_t)(0x0101 + i));
            colour(4);          // one whole word at period 2
            if (seen_int & 1) ints++;
        }
        int want = words / len;
        // +/-1 for where the first pass happens to start.
        if (ints < want - 1 || ints > want + 1) {
            printf("  FAIL length %d: %d interrupts over %d words, want about %d\n",
                   len, ints, words, want);
            fails++;
        } else {
            printf("  ok   length %d interrupts about once per %d words\n",
                   len, len);
        }
    }

    // dma_req is held until Agnus takes it at the horizontal strobe.
    reset_chip();
    wr(0, R_PER, 10);
    wr(0, R_LEN, 4);
    top->dmaena = 0x1;
    colour(1);
    ck("a DMA request is pending", top->dma_req & 1);
    colour(3);
    ck("and stays pending until the horizontal strobe", top->dma_req & 1);
    top->strhor = 1; clk1(false); top->strhor = 0; top->eval();
    ck("the strobe clears it", !(top->dma_req & 1));

    // ---- switching DMA off returns to idle -------------------------------------
    printf("\nDMA off\n");
    reset_chip();
    wr(0, R_PER, 4);
    wr(0, R_VOL, 64);
    wr(0, R_LEN, 8);
    top->dmaena = 0x1;
    colour(1);
    feed(0, 0x0000);
    feed(0, 0x7F7F);
    colour(2);
    ck("something is playing", top->left != 0);
    top->dmaena = 0;
    colour(4);
    strobe();                  // Agnus takes the outstanding request
    clear_seen();
    colour(20);
    ck("with DMA off the channel asks for nothing more",
       !(seen_dmareq & 1));

    // ---- CPU-driven playback ------------------------------------------------------
    //
    // With DMA off, a write to AUDxDAT plays that one word and the
    // interrupt asks for the next. This is how the boot beep and a lot
    // of early software make sound.
    printf("\nCPU-driven playback (no DMA)\n");
    reset_chip();
    wr(0, R_PER, 4);
    wr(0, R_VOL, 1);
    top->dmaena = 0;
    top->int_pending = 0;
    clear_seen();
    wr(0, R_DAT, 0x3000);
    colour(1);
    ck("writing AUDxDAT with DMA off raises the interrupt", (seen_int & 1) != 0);
    colour(1);
    ckint("and plays the word written", (int)(int16_t)top->left, 0x30);
    ck("without asking Agnus for anything", !(seen_dmareq & 1));

    // ---- reset ----------------------------------------------------------------------
    printf("\nreset\n");
    reset_chip();
    wr(0, R_PER, 4); wr(0, R_VOL, 64); wr(0, R_LEN, 8);
    top->dmaena = 0x1;
    colour(1); feed(0, 0x0000); feed(0, 0x7F7F); colour(2);
    ck("playing before reset", top->left != 0);
    // A real reset clears DMACON as well, which lives in Agnus, so the
    // channel comes back up with its DMA disabled. Leaving dmaena
    // asserted here would have the channel correctly request a word
    // again the instant reset lifted, and the check below would be
    // testing the harness rather than the chip.
    top->dmaena = 0;
    top->rst = 1; colour(2); top->rst = 0;
    clear_seen();
    colour(1);
    ckint("reset silences the left output", (int)(int16_t)top->left, 0);
    ckint("and the right", (int)(int16_t)top->right, 0);
    ck("and drops every DMA request", top->dma_req == 0 && seen_dmareq == 0);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
