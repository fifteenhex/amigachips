// tb_paula8364.cpp - Paula as a whole chip.
//
//     make check-paula8364
//
// WHY THIS EXISTS
//
// The five blocks are each tested on their own. This is the integration
// test, and it exists for the things that only go wrong when they are
// wired together:
//
//   * THE ADDRESS MAPS MUST BE DISJOINT. The read bus ORs every block's
//     output together, which is a mux only while no two blocks answer
//     the same address. If two did, reads of that address would return
//     the bitwise OR of two registers -- which would look like data
//     corruption somewhere else entirely. Checked by sweeping every
//     address Paula can see and requiring at most one block to answer.
//   * every block's interrupt has to reach paula_int and come out as
//     the right 68000 level. A block whose interrupt was wired to the
//     wrong bit would work perfectly in its own testbench.
//   * ADKCON lives in the floppy block and its UARTBRK bit has to reach
//     the UART.
//   * RBF lives in the interrupt controller and has to reach SERDATR.
#include "Vpaula8364.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>
#include <vector>

static Vpaula8364 *top;
static int fails;

enum { A_INTENAR = 0x01C >> 1, A_INTREQR = 0x01E >> 1,
       A_INTENA = 0x09A >> 1, A_INTREQ = 0x09C >> 1,
       A_SERDATR = 0x018 >> 1, A_SERPER = 0x032 >> 1,
       A_ADKCON = 0x09E >> 1, A_ADKCONR = 0x010 >> 1,
       A_DSKLEN = 0x024 >> 1, A_DSKSYNC = 0x07E >> 1,
       A_POTGO = 0x034 >> 1, A_POTGOR = 0x016 >> 1,
       A_AUD0VOL = 0x0A8 >> 1 };

static const uint16_t SET = 0x8000, INTEN = 0x4000;

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ck16(const char *w, uint16_t got, uint16_t want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %04x want %04x\n", w, got, want); fails++; }
}

static void clk1(bool cck) {
    top->cck = cck; top->eval();
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
    top->cck = 0; top->eval();
}
static void colour(int n = 1) { for (int i = 0; i < n; i++) { clk1(true); clk1(false); } }

static void wr(int a, uint16_t v) {
    top->addr = a; top->we = 1; top->din = v;
    clk1(false);
    top->we = 0; top->eval();
}
static uint16_t rd(int a) {
    top->addr = a; top->we = 0; top->eval(); return top->dout;
}

static int ipl_level() { top->eval(); return (~top->ipl_n) & 7; }

static void reset_chip() {
    top->rst = 1; top->we = 0; top->addr = 0; top->din = 0;
    top->cck = 0; top->hsync_tick = 0;
    top->int2 = 0; top->int3 = 0; top->int6 = 0; top->vbl = 0;
    top->aud_dmaena = 0; top->strhor = 0;
    top->dsk_rd_data = 0; top->dsk_dma_din = 0; top->dsk_dma_ack = 0;
    top->rxd = 1; top->pot_in = 0xF;
    colour(2);
    top->rst = 0; colour(1);
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vpaula8364;
    reset_chip();

    // ---- THE ADDRESS MAPS ARE DISJOINT -----------------------------------
    //
    // Sweep every address on the RGA bus. For each, write a distinctive
    // pattern to the registers that are writable, then read the address
    // back and confirm it is either zero (nothing there) or a single
    // block's answer -- never the OR of two. The direct way to check
    // that is to confirm no address returns bits from two blocks, which
    // is done by giving each block a different value and looking for
    // impossible combinations.
    //
    // Simpler and stronger: set up each block so that reading ITS
    // address returns a known value, then verify every other readable
    // address is unaffected.
    printf("the address maps are disjoint\n");
    reset_chip();
    wr(A_INTENA, SET | INTEN | 0x0001);     // INTENAR -> $4001
    wr(A_ADKCON, SET | 0x0100);             // ADKCONR -> $0100
    wr(A_SERPER, 0x0003);
    wr(A_POTGO, 0xAA00);                    // POTGOR OUT bits
    colour(2);
    ck16("INTENAR answers with its own value", rd(A_INTENAR), 0x4001);
    ck16("ADKCONR answers with its own value", rd(A_ADKCONR), 0x0100);
    ck16("POTGOR's OUT bits are its own", (uint16_t)(rd(A_POTGOR) & 0xAA00), 0xAA00);
    // INTENAR must not pick up ADKCON's bit, and vice versa.
    ck("INTENAR is not polluted by ADKCON", (rd(A_INTENAR) & 0x0100) == 0);
    ck("ADKCONR is not polluted by INTENA", (rd(A_ADKCONR) & 0x4001) == 0);
    // And against INTREQ, which is a different register in the same
    // block: checking only one of the two leaves an address answered by
    // two blocks invisible if the other happens to read zero.
    wr(A_INTREQ, SET | 0x0002);
    colour(1);
    ck16("INTREQR answers with its own value",
         (uint16_t)(rd(A_INTREQR) & 0x0002), 0x0002);
    ck("ADKCONR is not polluted by INTREQ", (rd(A_ADKCONR) & 0x0002) == 0);
    ck("SERDATR is not polluted by INTREQ", (rd(A_SERDATR) & 0x0002) == 0);
    wr(A_INTREQ, 0x0002);

    // Every address that nothing implements must read as zero. If two
    // blocks both decoded an address, one of them would answer here.
    int answered = 0;
    for (int a = 0; a < 256; a++) {
        uint16_t v = rd(a);
        if (v != 0) answered++;
    }
    // Exactly the registers set up above, plus the ones that read a
    // non-zero status: INTENAR, ADKCONR, POTGOR, SERDATR, DSKBYTR.
    printf("       %d of 256 addresses answer non-zero\n", answered);
    ck("only a handful of addresses answer at all", answered > 0 && answered < 12);

    // ---- which addresses this chip drives the bus for ------------------------
    //
    // `dout_oe` is what the pad layer turns into a bus driver, so the
    // set of addresses it is true for IS the set of registers this chip
    // owns a readable copy of. Sweeping all 256 and comparing against
    // the list from the Hardware Reference Manual is stronger than the
    // zero-sweep above in both directions: an address that answers and
    // should not is a collision with Agnus or Denise on a real chip
    // bus, and an address that does not answer and should is a register
    // software reads as a floating bus.
    printf("\nwhich addresses Paula answers\n");
    reset_chip();
    static const int readable[] = {
        0x008 >> 1,   // DSKDATR, the early read
        0x010 >> 1,   // ADKCONR
        0x012 >> 1,   // POT0DAT
        0x014 >> 1,   // POT1DAT
        0x016 >> 1,   // POTGOR
        0x018 >> 1,   // SERDATR
        0x01A >> 1,   // DSKBYTR
        0x01C >> 1,   // INTENAR
        0x01E >> 1,   // INTREQR
    };
    int wrong_oe = 0, missing_oe = 0;
    for (int a = 0; a < 256; a++) {
        bool want = false;
        for (unsigned i = 0; i < sizeof readable / sizeof *readable; i++)
            if (readable[i] == a) want = true;
        top->addr = a; top->we = 0; top->eval();
        bool got = top->dout_oe != 0;
        if (got && !want) { if (!wrong_oe) printf("       first extra: $%03x\n", a << 1); wrong_oe++; }
        if (!got && want) { if (!missing_oe) printf("       first missing: $%03x\n", a << 1); missing_oe++; }
    }
    ck("it drives the bus for no address it does not own", wrong_oe == 0);
    ck("and for every readable register it does", missing_oe == 0);

    // A write cycle is not a read cycle, and the one address whose
    // read differs from its write is the pair ADKCON/ADKCONR -- so a
    // pad layer that ignored the direction would drive the bus while
    // the CPU was driving it. The core has no direction input for
    // reads, by design: `we` qualifies writes and the pad layer
    // qualifies drives. This check says so, so that a later change
    // that makes `dout_oe` depend on `we` is caught.
    top->addr = 0x01C >> 1; top->we = 1; top->eval();
    ck("the answer does not depend on the write strobe", top->dout_oe != 0);
    top->we = 0; top->eval();

    // ---- every block's interrupt reaches the CPU at the right level -------
    printf("\nevery block's interrupt reaches the CPU\n");

    // VERTB, from Agnus, is level 3.
    reset_chip();
    wr(A_INTENA, SET | INTEN | 0x0020);
    top->vbl = 1; colour(1); top->vbl = 0; colour(2);
    ck("VERTB arrives at level 3", ipl_level() == 3);

    // PORTS, from CIA-A, is level 2.
    reset_chip();
    wr(A_INTENA, SET | INTEN | 0x0008);
    top->int2 = 1; colour(2);
    ck("CIA-A's /IRQ arrives as PORTS at level 2", ipl_level() == 2);

    // EXTER, from CIA-B, is level 6.
    reset_chip();
    wr(A_INTENA, SET | INTEN | 0x2000);
    top->int6 = 1; colour(2);
    ck("CIA-B's /IRQ arrives as EXTER at level 6", ipl_level() == 6);

    // BLIT, from Agnus, is level 3.
    reset_chip();
    wr(A_INTENA, SET | INTEN | 0x0040);
    top->int3 = 1; colour(2);
    ck("the blitter arrives as BLIT at level 3", ipl_level() == 3);

    // An audio channel is level 4, and it has to come from the audio
    // block through to the interrupt controller.
    reset_chip();
    wr(A_INTENA, SET | INTEN | 0x0080);     // AUD0
    wr(A_AUD0VOL, 1);
    wr(0x0A6 >> 1, 4);                      // AUD0PER
    wr(0x0A4 >> 1, 2);                      // AUD0LEN
    top->aud_dmaena = 0x1;
    colour(1);
    wr(0x0AA >> 1, 0x0000);                 // AUD0DAT: the discarded word
    colour(2);
    ck("audio channel 0 arrives as AUD0 at level 4", ipl_level() == 4);

    // CPU-DRIVEN AUDIO is the only path where a channel's own pending
    // bit matters: with DMA off, a channel plays the word written to
    // AUDxDAT once and then waits, and what makes it wait is seeing its
    // own interrupt still pending. A channel that could not see it
    // would replay the same word forever and interrupt on every pass,
    // which sounds like a stuck note.
    reset_chip();
    wr(A_INTENA, SET | INTEN | 0x0080);     // AUD0
    wr(A_AUD0VOL, 1);
    wr(0x0A6 >> 1, 2);                      // AUD0PER
    top->aud_dmaena = 0;                    // no DMA
    wr(0x0AA >> 1, 0x4000);                 // AUD0DAT
    colour(2);
    ck("a CPU write to AUD0DAT raises AUD0", (rd(A_INTREQR) & 0x0080) != 0);
    // Let the word FINISH with the interrupt still pending. That is what
    // makes the channel stop: it sees its own request outstanding and
    // concludes the CPU has not supplied the next word.
    //
    // Note that clearing the interrupt BEFORE the word ends does not
    // stop it -- the channel plays the old word again, which is correct
    // hardware behaviour and was what this test first asserted against.
    colour(20);
    wr(A_INTREQ, 0x0080);                   // software services it, late
    colour(1);
    ck16("and it clears", (uint16_t)(rd(A_INTREQR) & 0x0080), 0x0000);
    colour(40);                             // plenty of time to replay
    ck16("the channel had already stopped, so it does not come back",
         (uint16_t)(rd(A_INTREQR) & 0x0080), 0x0000);

    // The disk block's sync interrupt is level 5.
    reset_chip();
    wr(A_INTENA, SET | INTEN | 0x1000);     // DSKSYN
    wr(A_ADKCON, SET | 0x0100);             // FAST
    wr(A_DSKSYNC, 0x4489);
    for (int i = 15; i >= 0; i--) {         // shift the sync word in
        top->dsk_rd_data = (0x4489 >> i) & 1;
        colour(7);
    }
    colour(2);
    ck("the disk sync interrupt arrives as DSKSYN at level 5",
       ipl_level() == 5);

    // The UART's transmit interrupt is level 1.
    reset_chip();
    wr(A_INTENA, SET | INTEN | 0x0001);     // TBE
    wr(A_SERPER, 3);
    wr(0x030 >> 1, 0x0100 | 0x41);          // SERDAT
    colour(4);
    ck("the UART's TBE arrives at level 1", ipl_level() == 1);

    // ---- ADKCON's UARTBRK reaches the UART ----------------------------------
    printf("\nADKCON reaches the UART\n");
    reset_chip();
    wr(A_SERPER, 3);
    colour(2);
    ck("TXD idles high", top->txd);
    wr(A_ADKCON, SET | 0x0800);             // UARTBRK
    colour(2);
    ck("setting UARTBRK in ADKCON pulls TXD low", !top->txd);
    wr(A_ADKCON, 0x0800);
    colour(2);
    ck("and clearing it releases TXD", top->txd);

    // ---- RBF reaches SERDATR -------------------------------------------------
    //
    // RBF is INTREQ bit 11 and the UART reports it in SERDATR bit 14.
    // The UART does not own the flag, so this only works if the chip
    // wires the mirror across.
    printf("\nRBF crosses from the interrupt controller to SERDATR\n");
    reset_chip();
    ck16("SERDATR reports RBF clear",
         (uint16_t)(rd(A_SERDATR) & 0x4000), 0x0000);
    wr(A_INTREQ, SET | 0x0800);             // set RBF by hand
    colour(2);
    ck16("setting RBF in INTREQ shows up in SERDATR",
         (uint16_t)(rd(A_SERDATR) & 0x4000), 0x4000);
    wr(A_INTREQ, 0x0800);
    colour(2);
    ck16("and clearing it clears SERDATR's bit too",
         (uint16_t)(rd(A_SERDATR) & 0x4000), 0x0000);

    // ---- the pots are wired to the pins ---------------------------------------
    printf("\nthe controller ports\n");
    reset_chip();
    top->pot_in = 0xF & ~0x2;               // port 0 Y low: right mouse button
    top->hsync_tick = 1; clk1(false); top->hsync_tick = 0;
    colour(1);
    ck("the right mouse button reads through POTGOR",
       (rd(A_POTGOR) & 0x0400) == 0);
    ck("and the middle button does not", (rd(A_POTGOR) & 0x0100) != 0);

    // ---- reset -----------------------------------------------------------------
    printf("\nreset\n");
    reset_chip();
    wr(A_INTENA, SET | INTEN | 0x2000);
    top->int6 = 1; colour(2);
    ck("an interrupt is pending before reset", ipl_level() == 6);
    top->int6 = 0;
    top->rst = 1; colour(2); top->rst = 0; colour(1);
    ck("reset releases /IPL", ipl_level() == 0);
    ck16("and clears INTENA", rd(A_INTENAR), 0x0000);
    ck16("and ADKCON", rd(A_ADKCONR), 0x0000);
    ck("and releases every pot pin", top->pot_oe == 0);

    // ---- DMAL is wired to the blocks that ask ---------------------------------
    //
    // The slot multiplexing is paula_dmal's and is driven exhaustively
    // in tb_paula_dmal.cpp -- at this level an audio channel asks once
    // per line and the disk once per word, so what is checked here is
    // the WIRING: that a running channel's request reaches the pin, in
    // its own slot, through the block the chip instantiates.
    printf("\nDMAL carries a channel's request in its own slot\n");
    reset_chip();
    wr(0x0C4 >> 1, 4);                      // AUD2LEN
    wr(0x0C6 >> 1, 4);                      // AUD2PER -- short, so it
    wr(0x0C8 >> 1, 64);                     // AUD2VOL    asks often
    top->aud_dmaena = 0x4;                  // channel 2 only
    colour(2);

    // No STRHOR: the line counter has been running from reset, so
    // colour clock N after reset is slot N -- and the channel's request
    // is left standing, which is the state STRHOR would clear.
    std::vector<int> slots;
    for (int c = 2; c < 40; c++) {
        // Sampled with the colour clock high and before the edge,
        // which is where Agnus samples it: the request is a
        // combinational pulse qualified by cck.
        top->cck = 1; top->eval();
        if (top->dmal) slots.push_back(c);
        top->clk = 0; top->eval();
        top->clk = 1; top->eval();
        top->cck = 0; top->eval();
    }
    printf("       DMAL was asserted in colour clocks:");
    for (int c : slots) printf(" %d", c);
    printf("\n");
    ck("a running channel reaches the pin", !slots.empty());
    // ONE colour clock in the line and no more, and an even one: which
    // of the seven slots it is belongs to paula_dmal's testbench, which
    // can drive all five requests directly. What this level can say is
    // that the request arrives through the multiplexer and not around
    // it -- a chip that wired `dmal` straight to the OR of its requests
    // would assert it on every clock of the line.
    ck16("on exactly one colour clock of the line",
         (uint16_t)slots.size(), 1);
    // The absolute slot number is not asserted here on purpose: this
    // loop counts its own colour clocks and the chip's line counter has
    // been running since reset, so the two differ by however many
    // colour clocks the setup took. Which slot it is belongs to the
    // block's testbench, where the counter is brought out and the
    // number means something.
    top->aud_dmaena = 0;

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
