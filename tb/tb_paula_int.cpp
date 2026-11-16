// tb_paula_int.cpp - Paula's interrupt controller.
//
//     make check-paula-int
//
// WHY THIS EXISTS
//
// This block is the whole Amiga's interrupt system: fourteen sources in,
// three pins to the 68000 out. Everything about it is load-bearing, and
// most of its failure modes are the kind that make a machine unstable
// rather than dead:
//
//   * a priority group off by one gives the wrong 68000 level, so the
//     CPU runs the wrong autovector and a handler services a device
//     that did not interrupt.
//   * a master enable that gates the REQUEST register instead of the
//     output loses every interrupt that arrives while interrupts are
//     disabled -- which is most of them, since that is what Disable()
//     is for.
//   * a level-held source latched on an edge lets software clear PORTS
//     in INTREQ while CIA-A still has its /IRQ asserted, which works in
//     a core and hangs a real machine.
//
// WHAT IT LOOKS FOR
//
//   * each of the fifteen bits produces its documented level, tested one
//     bit at a time across the whole register.
//   * the highest pending level wins, tested against every pair.
//   * SET/CLR semantics on both registers, including that a bit written
//     as 0 is left alone.
//   * INTEN gates the pins and not the latching.
//   * level-held sources cannot be cleared while asserted; pulsed ones
//     can.
//   * a write that would clear a bit in the same cycle a source raises
//     it does not lose the source.
#include "Vpaula_int.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>

static Vpaula_int *top;
static int fails;

enum { A_INTENAR = 0x01C >> 1, A_INTREQR = 0x01E >> 1,
       A_INTENA = 0x09A >> 1, A_INTREQ = 0x09C >> 1 };

static const uint16_t SET = 0x8000;
static const uint16_t INTEN = 0x4000;

// bit -> documented 68000 level
static const int LEVEL_OF[15] = {
    1, 1, 1,        //  0 TBE, 1 DSKBLK, 2 SOFT
    2,              //  3 PORTS
    3, 3, 3,        //  4 COPER, 5 VERTB, 6 BLIT
    4, 4, 4, 4,     //  7..10 AUD0..AUD3
    5, 5,           // 11 RBF, 12 DSKSYN
    6,              // 13 EXTER
    6               // 14 (undocumented request bit)
};
static const char *NAME_OF[15] = {
    "TBE", "DSKBLK", "SOFT", "PORTS", "COPER", "VERTB", "BLIT",
    "AUD0", "AUD1", "AUD2", "AUD3", "RBF", "DSKSYN", "EXTER", "bit14"
};

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ck16(const char *w, uint16_t got, uint16_t want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %04x want %04x\n", w, got, want); fails++; }
}

static void clk1() {
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
}

static void sources_off() {
    top->int2 = 0; top->int3 = 0; top->int6 = 0;
    top->vbl = 0; top->tbe = 0; top->rbf = 0;
    top->dskblk = 0; top->dsksyn = 0; top->aud = 0;
}

static void wr(int a, uint16_t v) {
    top->addr = a; top->we = 1; top->din = v;
    clk1();
    top->we = 0; top->eval();
}

static uint16_t rd(int a) {
    top->addr = a; top->we = 0; top->eval();
    return top->dout;
}

// The level the CPU sees, derived from the three pins.
static int ipl_level() {
    top->eval();
    return (~top->ipl_n) & 7;
}

static void reset_chip() {
    top->rst = 1; top->we = 0; top->addr = 0; top->din = 0;
    sources_off();
    clk1(); clk1();
    top->rst = 0;
    clk1();
}

// Raise one request bit through the register, with interrupts enabled.
static void raise_bit(int bit) {
    wr(A_INTENA, SET | INTEN | (uint16_t)(1u << bit));
    wr(A_INTREQ, SET | (uint16_t)(1u << bit));
    clk1();
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vpaula_int;
    reset_chip();

    // ---- reset state -----------------------------------------------------
    printf("reset state\n");
    ck16("INTENAR is clear", rd(A_INTENAR), 0x0000);
    ck16("INTREQR is clear", rd(A_INTREQR), 0x0000);
    ck("no interrupt is requested", ipl_level() == 0);

    // ---- SET/CLR ---------------------------------------------------------
    printf("\nSET/CLR on both registers\n");
    reset_chip();
    wr(A_INTENA, SET | 0x0005);
    ck16("writing with bit 15 set sets those bits", rd(A_INTENAR), 0x0005);
    wr(A_INTENA, SET | 0x0010);
    ck16("and leaves the others alone", rd(A_INTENAR), 0x0015);
    wr(A_INTENA, 0x0004);                 // bit 15 clear = clear
    ck16("writing with bit 15 clear clears them", rd(A_INTENAR), 0x0011);
    wr(A_INTENA, 0x0000);
    ck16("a write of zero changes nothing", rd(A_INTENAR), 0x0011);
    ck("bit 15 itself never reads back", (rd(A_INTENAR) & 0x8000) == 0);

    reset_chip();
    wr(A_INTREQ, SET | 0x0820);
    ck16("INTREQ sets the same way", rd(A_INTREQR), 0x0820);
    wr(A_INTREQ, 0x0020);
    ck16("and clears the same way", rd(A_INTREQR), 0x0800);

    // The two registers are different registers.
    reset_chip();
    wr(A_INTENA, SET | 0x0001);
    wr(A_INTREQ, SET | 0x0002);
    ck16("INTENA kept its own value", rd(A_INTENAR), 0x0001);
    ck16("INTREQ kept its own value", rd(A_INTREQR), 0x0002);

    // Only the two read addresses answer.
    ck16("a write-only address reads as zero", rd(A_INTENA), 0x0000);

    // ---- every bit produces its documented level --------------------------
    printf("\nevery bit maps to its documented 68000 level\n");
    bool all_levels_ok = true;
    for (int bit = 0; bit <= 14; bit++) {
        reset_chip();
        raise_bit(bit);
        int got = ipl_level();
        int want = LEVEL_OF[bit];
        if (got != want) {
            printf("  FAIL bit %d (%s) gave level %d, want %d\n",
                   bit, NAME_OF[bit], got, want);
            fails++;
            all_levels_ok = false;
        }
    }
    if (all_levels_ok)
        printf("  ok   all 15 bits give levels 1,1,1,2,3,3,3,4,4,4,4,5,5,6,6\n");

    // ---- the highest pending level wins ------------------------------------
    //
    // Every pair of bits, which is 105 combinations. A priority encoder
    // that got one group's precedence backwards would pass a
    // one-bit-at-a-time test and fail here.
    printf("\nthe highest pending level wins\n");
    int bad_pairs = 0;
    for (int a = 0; a <= 14; a++) {
        for (int b = a + 1; b <= 14; b++) {
            reset_chip();
            wr(A_INTENA, SET | INTEN | (uint16_t)((1u << a) | (1u << b)));
            wr(A_INTREQ, SET | (uint16_t)((1u << a) | (1u << b)));
            clk1();
            int want = LEVEL_OF[a] > LEVEL_OF[b] ? LEVEL_OF[a] : LEVEL_OF[b];
            if (ipl_level() != want) {
                if (bad_pairs < 4)
                    printf("  FAIL %s + %s gave level %d, want %d\n",
                           NAME_OF[a], NAME_OF[b], ipl_level(), want);
                bad_pairs++;
            }
        }
    }
    if (bad_pairs == 0) printf("  ok   all 105 pairs take the higher level\n");
    else { printf("  FAIL %d pairs wrong\n", bad_pairs); fails++; }

    // ---- the mask ----------------------------------------------------------
    printf("\nthe per-bit mask\n");
    reset_chip();
    wr(A_INTENA, SET | INTEN);            // master on, no individual bits
    wr(A_INTREQ, SET | 0x0020);           // VERTB pending
    clk1();
    ck("a request with its mask bit clear does not reach the CPU",
       ipl_level() == 0);
    ck16("but it is latched in INTREQ", rd(A_INTREQR), 0x0020);
    wr(A_INTENA, SET | 0x0020);
    clk1();
    ck("enabling the mask bit lets it through", ipl_level() == 3);
    wr(A_INTENA, 0x0020);                 // mask it again
    clk1();
    ck("and masking it again withdraws it", ipl_level() == 0);
    ck16("without disturbing the request", rd(A_INTREQR), 0x0020);

    // ---- INTEN gates the pins, not the latching -----------------------------
    //
    // This is what Disable() relies on. If the master enable stopped
    // requests being latched, every interrupt that happened while
    // interrupts were off would be lost, instead of being serviced the
    // moment they are switched back on.
    printf("\nINTEN gates the output, not the request register\n");
    reset_chip();
    wr(A_INTENA, SET | 0x0020);           // VERTB enabled, master OFF
    top->vbl = 1; clk1(); top->vbl = 0; clk1();
    ck("with INTEN clear nothing reaches the CPU", ipl_level() == 0);
    ck16("but the request latched anyway", rd(A_INTREQR), 0x0020);
    wr(A_INTENA, SET | INTEN);
    clk1();
    ck("switching INTEN on delivers it immediately", ipl_level() == 3);

    // ---- level-held versus pulsed sources ------------------------------------
    //
    // PORTS, BLIT and EXTER follow a level: the CIA holds its /IRQ low
    // until its ICR is read. Those bits cannot be cleared in INTREQ
    // while the source is still asserted, and an Amiga handler must
    // therefore clear the CIA first and INTREQ second.
    printf("\nlevel-held sources cannot be cleared while asserted\n");
    reset_chip();
    wr(A_INTENA, SET | INTEN | 0x0008);   // PORTS
    top->int2 = 1;                        // CIA-A holds its /IRQ
    clk1(); clk1();
    ck("PORTS is set by the level", (rd(A_INTREQR) & 0x0008) != 0);
    ck("and reaches the CPU at level 2", ipl_level() == 2);
    wr(A_INTREQ, 0x0008);                 // try to clear it
    clk1();
    ck("clearing INTREQ does not clear it while /IRQ is low",
       (rd(A_INTREQR) & 0x0008) != 0);
    top->int2 = 0;                        // the handler read the CIA's ICR
    clk1(); clk1();
    ck("the bit stays set after the source lets go, as a latch should",
       (rd(A_INTREQR) & 0x0008) != 0);
    wr(A_INTREQ, 0x0008);                 // now clear it
    clk1();
    ck("and now it can be cleared", (rd(A_INTREQR) & 0x0008) == 0);
    ck("and the CPU sees nothing", ipl_level() == 0);

    // The same for the other two level sources.
    reset_chip();
    wr(A_INTENA, SET | INTEN | 0x2040);   // EXTER and BLIT
    top->int6 = 1; top->int3 = 1;
    clk1(); clk1();
    ck("EXTER follows CIA-B's level", (rd(A_INTREQR) & 0x2000) != 0);
    ck("BLIT follows the blitter's", (rd(A_INTREQR) & 0x0040) != 0);
    ck("and EXTER wins at level 6", ipl_level() == 6);
    wr(A_INTREQ, 0x2040);
    clk1();
    ck("neither can be cleared while asserted",
       (rd(A_INTREQR) & 0x2040) == 0x2040);

    // A pulsed source behaves the other way: once the pulse is over the
    // latch is all there is, and clearing it works.
    printf("\npulsed sources latch and clear\n");
    reset_chip();
    wr(A_INTENA, SET | INTEN | 0x0020);
    top->vbl = 1; clk1(); top->vbl = 0; clk1();
    ck("VERTB latched from a one-cycle pulse",
       (rd(A_INTREQR) & 0x0020) != 0);
    wr(A_INTREQ, 0x0020);
    clk1();
    ck("and clears", (rd(A_INTREQR) & 0x0020) == 0);
    ck("and stays clear", ipl_level() == 0);

    // Each audio channel is its own bit. Driven ONE AT A TIME and
    // checked for exactly its own bit: pulsing all four and then
    // checking the total cannot tell whether two channels share a bit,
    // which a mutation run demonstrated.
    bool aud_ok = true;
    for (int ch = 0; ch < 4; ch++) {
        reset_chip();
        wr(A_INTENA, SET | INTEN | 0x0780);
        top->aud = (uint8_t)(1u << ch); clk1();
        top->aud = 0; clk1();
        uint16_t want = (uint16_t)(0x0080u << ch);
        uint16_t got = (uint16_t)(rd(A_INTREQR) & 0x0780);
        if (got != want) {
            printf("  FAIL audio channel %d set %04x, want only %04x\n",
                   ch, got, want);
            fails++; aud_ok = false;
        }
        if (ipl_level() != 4) {
            printf("  FAIL audio channel %d gave level %d, want 4\n",
                   ch, ipl_level());
            fails++; aud_ok = false;
        }
    }
    if (aud_ok)
        printf("  ok   each audio channel sets only its own bit, at level 4\n");

    // ---- a source arriving as software clears it -------------------------------
    //
    // The write is applied first and the sources are OR'd in after, so a
    // source that lands in the same cycle as a clearing write survives.
    // Losing it would be an interrupt nobody can discover went missing.
    printf("\na source arriving in the same cycle as a clearing write\n");
    reset_chip();
    wr(A_INTENA, SET | INTEN | 0x0020);
    wr(A_INTREQ, SET | 0x0020);
    clk1();
    ck("VERTB pending", (rd(A_INTREQR) & 0x0020) != 0);
    top->vbl = 1;                         // the next frame starts...
    wr(A_INTREQ, 0x0020);                 // ...as the handler clears it
    top->vbl = 0;
    clk1();
    ck("the arriving pulse is not lost", (rd(A_INTREQR) & 0x0020) != 0);

    // ---- the audio pending export -------------------------------------------------
    //
    // The audio channels read their own pending bit to tell whether the
    // CPU has kept up with a non-DMA sample. It must be INTREQ bits
    // 10..7, AUD3..AUD0, in that order -- a channel reading another
    // channel's bit would stall on the wrong condition.
    printf("\nthe audio pending bits exported to the channels\n");
    reset_chip();
    ck("nothing pending after reset", top->aud_pending == 0);
    bool ap_ok = true;
    for (int ch = 0; ch < 4; ch++) {
        reset_chip();
        wr(A_INTREQ, SET | (uint16_t)(0x0080u << ch));
        clk1();
        if (top->aud_pending != (1u << ch)) {
            printf("  FAIL AUD%d pending gave %x, want %x\n",
                   ch, top->aud_pending, 1u << ch);
            fails++; ap_ok = false;
        }
    }
    if (ap_ok) printf("  ok   each channel's pending bit is its own\n");
    // A neighbouring bit must not show up as audio.
    reset_chip();
    wr(A_INTREQ, SET | 0x0800);          // RBF, just above AUD3
    clk1();
    ck("RBF does not appear as an audio channel", top->aud_pending == 0);
    reset_chip();
    wr(A_INTREQ, SET | 0x0040);          // BLIT, just below AUD0
    clk1();
    ck("BLIT does not either", top->aud_pending == 0);

    // ---- the RBF mirror ---------------------------------------------------------
    //
    // SERDATR bit 14 reports RBF, so the UART can tell whether its
    // receive buffer has been read without a second register.
    printf("\nthe RBF mirror for SERDATR\n");
    reset_chip();
    ck("the mirror is clear", !top->rbf_mirror);
    top->rbf = 1; clk1(); top->rbf = 0; clk1();
    ck("and follows RBF", top->rbf_mirror);
    wr(A_INTREQ, 0x0800);
    clk1();
    ck("and clears with it", !top->rbf_mirror);

    // ---- reset ------------------------------------------------------------------
    //
    // A Paula that came out of reset asserting /IPL would put the 68000
    // into an interrupt before the vector table existed.
    printf("\nreset\n");
    reset_chip();
    wr(A_INTENA, SET | INTEN | 0x2000);
    top->int6 = 1; clk1(); clk1();
    ck("an interrupt is pending before reset", ipl_level() == 6);
    top->int6 = 0;
    top->rst = 1; clk1(); clk1(); top->rst = 0; clk1();
    ck("reset releases /IPL", ipl_level() == 0);
    ck16("and clears INTENA", rd(A_INTENAR), 0x0000);
    ck16("and INTREQ", rd(A_INTREQR), 0x0000);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
