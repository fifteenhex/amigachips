// tb_agnus_blitter.cpp - the blitter.
//
//     make check-agnus_blitter
//
// WHY THIS EXISTS
//
// The blitter's whole behaviour is arithmetic on memory, so the only
// honest test is to run a blit against a RAM model and compare every
// word with a value worked out independently in C. That is what this
// does: the expected result is computed from the minterm table, the
// masks and the shifts in the testbench, not read back from the design.
//
// The things most worth pinning:
//
//   * THE MINTERMS. LF is a truth table over the A, B and C bits, so
//     $F0 is "A", $CC is "B", $AA is "C", $3C is "A XOR B", and the
//     cookie-cut blit is $CA. All 256 are swept, because a core that
//     indexed the table with the bits in the wrong order would get the
//     common ones right by symmetry and the rest wrong.
//   * WRITING BLTSIZE IS THE TRIGGER. There is no go bit.
//   * the modulo is a BYTE offset added to a WORD pointer, so the step
//     is half of it. Getting that wrong moves every line of a blit
//     twice as far down memory as it should.
//   * the first and last word masks apply to channel A only, and only
//     at the ends of a line.
#include "Vagnus_blitter.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>
#include <vector>
#include <utility>
#include <algorithm>

static Vagnus_blitter *top;
static int fails;

enum { A_BLTCON0 = 0x040 >> 1, A_BLTCON1 = 0x042 >> 1,
       A_BLTAFWM = 0x044 >> 1, A_BLTALWM = 0x046 >> 1,
       A_BLTCPTH = 0x048 >> 1, A_BLTCPTL = 0x04A >> 1,
       A_BLTBPTH = 0x04C >> 1, A_BLTBPTL = 0x04E >> 1,
       A_BLTAPTH = 0x050 >> 1, A_BLTAPTL = 0x052 >> 1,
       A_BLTDPTH = 0x054 >> 1, A_BLTDPTL = 0x056 >> 1,
       A_BLTSIZE = 0x058 >> 1,
       A_BLTCON0L = 0x05A >> 1, A_BLTSIZV = 0x05C >> 1,
       A_BLTSIZH = 0x05E >> 1,
       A_BLTCMOD = 0x060 >> 1, A_BLTBMOD = 0x062 >> 1,
       A_BLTAMOD = 0x064 >> 1, A_BLTDMOD = 0x066 >> 1,
       /* C, B, A -- counted out of struct CUSTOM from BLTCON0 at $040,
          which is the order the hardware has and the order this file
          had wrong along with the core it was testing. */
       A_BLTCDAT = 0x070 >> 1, A_BLTBDAT = 0x072 >> 1,
       A_BLTADAT = 0x074 >> 1 };

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckx(const char *w, int got, int want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %04x want %04x\n", w, got, want); fails++; }
}

static uint16_t ram[8192];
static bool seen_irq;

// THE SLOT MODEL. With slot_clks 0 every clock is a memory cycle and a
// request is answered at once, which is what every functional test here
// wants. With slot_clks N a memory cycle is N clocks: `cyc` pulses on the
// first, and a request can only be answered then -- so idle blitter cycles
// and bus cycles are both counted in cycles, as the HRM's table does.
static int slot_clks = 0;
static long tick;
static bool slot_now() { return slot_clks == 0 || (tick % slot_clks) == 0; }

// A MEMORY THAT ANSWERS LATE. The DRAM controller under the ECS Agnus
// answers a cycle on the sixth or seventh clock of its slot of eight, not
// on the first: with ack_lat N a request is granted on the slot's clock
// (the address and data are sampled there) and answered N clocks on.
static int ack_lat = 0;
static int mem_wait = -1;
static void service_dma() {
    if (ack_lat > 0) {
        top->dma_ack = 0;
        if (mem_wait < 0) {
            if (top->dma_req && slot_now()) {
                if (top->dma_wr) ram[top->dma_addr & 0x1FFF] = top->dma_dout;
                else             top->dma_din = ram[top->dma_addr & 0x1FFF];
                mem_wait = ack_lat;
            }
        } else if (--mem_wait == 0) {
            top->dma_ack = 1;
            mem_wait = -1;
        }
        return;
    }
    if (top->dma_req && !top->dma_ack && slot_now()) {
        if (top->dma_wr) ram[top->dma_addr & 0x1FFF] = top->dma_dout;
        else             top->dma_din = ram[top->dma_addr & 0x1FFF];
        top->dma_ack = 1;
    } else {
        top->dma_ack = 0;
    }
}

static void clk1() {
    top->cyc = slot_now();
    service_dma(); top->eval();
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
    if (top->irq) seen_irq = true;
    top->dma_ack = 0; top->eval();
    tick++;
}
static void run(int n) { for (int i = 0; i < n; i++) clk1(); }

static void wr(int a, uint16_t v) {
    top->addr = a; top->we = 1; top->din = v;
    clk1();
    top->we = 0; top->addr = 0; top->din = 0; top->eval();
}

// Set a channel pointer to a WORD address. The register pair holds a
// BYTE address -- the low word's bits 15..1 become the pointer -- so the
// value written is the word address shifted up by one. Writing the word
// address directly addresses half as far up memory, which is what the
// first version of this file did and why 255 of 256 minterms "failed".
static void set_ptr(int reg_hi, int reg_lo, int word_addr) {
    wr(reg_hi, (uint16_t)((word_addr >> 15) & 0x1F));
    wr(reg_lo, (uint16_t)((word_addr << 1) & 0xFFFF));
}

static void reset_chip() {
    top->rst = 1; top->we = 0; top->addr = 0; top->din = 0;
    top->dma_ena = 1; top->dma_din = 0; top->dma_ack = 0;
    mem_wait = -1;
    seen_irq = false;
    clk1(); clk1();
    top->rst = 0; clk1();
}

// Wait for the blit to finish, with a bound so a hang is a failure
// rather than a hang.
static bool finish(int budget = 20000) {
    for (int i = 0; i < budget; i++) {
        clk1();
        if (!top->busy) return true;
    }
    return false;
}

// The minterm function, computed here rather than taken from the design.
static uint16_t mt(uint16_t a, uint16_t b, uint16_t c, uint8_t f) {
    uint16_t r = 0;
    for (int i = 0; i < 16; i++) {
        int sel = (((a >> i) & 1) << 2) | (((b >> i) & 1) << 1) | ((c >> i) & 1);
        if ((f >> sel) & 1) r |= (uint16_t)(1u << i);
    }
    return r;
}

// EVERY FUNCTIONAL TEST RUNS TWICE: against a memory that answers in the
// clock it is asked (the model every block testbench here uses), and with a
// colour clock of eight master clocks and a memory that answers on the
// sixth, which is what Fat Agnus's DRAM controller does. The blitter's
// request for the next cycle is made differently when it has no time to
// lose (agnus_blitter.sv, LATCH), and a data bug there -- a pointer taken a
// clock early, a modulo missed -- shows only against a slow memory.
static int pass_slot = 0, pass_lat = 0;

static void all_tests() {
    slot_clks = pass_slot; ack_lat = pass_lat;
    reset_chip();

    // ---- ALL 256 MINTERMS -------------------------------------------------
    //
    // A one-word blit with all three sources from their data registers
    // (no DMA reads) and the destination in RAM, for every LF value.
    printf("all 256 minterm functions\n");
    const uint16_t AV = 0xF0F0, BV = 0xCCCC, CV = 0xAAAA;
    int bad = 0;
    for (int f = 0; f < 256; f++) {
        reset_chip();
        wr(A_BLTADAT, AV);
        wr(A_BLTBDAT, BV);
        wr(A_BLTCDAT, CV);
        wr(A_BLTCON1, 0x0000);
        wr(A_BLTAFWM, 0xFFFF);
        wr(A_BLTALWM, 0xFFFF);
        // USED only: A, B and C come from their registers.
        wr(A_BLTCON0, (uint16_t)(0x0100 | f));
        set_ptr(A_BLTDPTH, A_BLTDPTL, 0x80);
        ram[0x80] = 0x5555;
        wr(A_BLTSIZE, (1 << 6) | 1);     // one line, one word
        if (!finish()) { printf("  FAIL LF=%02x did not finish\n", f); fails++; break; }
        uint16_t want = mt(AV, BV, CV, (uint8_t)f);
        if (ram[0x80] != want) {
            if (bad < 4)
                printf("  FAIL LF=%02x gave %04x, want %04x\n", f, ram[0x80], want);
            bad++;
        }
    }
    if (bad == 0) printf("  ok   all 256 LF values produce the right word\n");
    else { printf("  FAIL %d of 256 minterms wrong\n", bad); fails++; }

    // The named ones, spelled out so a failure says which.
    printf("\nthe minterms with names\n");
    struct { uint8_t f; const char *name; } named[] = {
        {0xF0, "A"}, {0xCC, "B"}, {0xAA, "C"},
        {0x3C, "A XOR B"}, {0xCA, "cookie cut: B where A, else C"},
        {0x00, "zero"}, {0xFF, "ones"}
    };
    for (auto &n : named) {
        reset_chip();
        wr(A_BLTADAT, AV); wr(A_BLTBDAT, BV); wr(A_BLTCDAT, CV);
        wr(A_BLTCON1, 0x0000);
        wr(A_BLTAFWM, 0xFFFF); wr(A_BLTALWM, 0xFFFF);
        wr(A_BLTCON0, (uint16_t)(0x0100 | n.f));
        set_ptr(A_BLTDPTH, A_BLTDPTL, 0x80);
        wr(A_BLTSIZE, (1 << 6) | 1);
        finish();
        uint16_t want = mt(AV, BV, CV, n.f);
        if (ram[0x80] != want) {
            printf("  FAIL %s gave %04x, want %04x\n", n.name, ram[0x80], want);
            fails++;
        } else printf("  ok   %s\n", n.name);
    }

    // ---- the data registers are where the hardware put them ---------------
    //
    // $070 is BLTCDAT, $072 BLTBDAT, $074 BLTADAT -- C, B, A, counted
    // out of struct CUSTOM in Linux's amigahw.h from BLTCON0 at $040.
    // The names above could be wired to any three addresses and every
    // test that writes through them would still pass, which is how
    // this core and this file came to agree that they ran B, A, C.
    // So this one uses the NUMBERS and asks which channel moved.
    printf("\nthe data registers are at $070 C, $072 B, $074 A\n");
    for (int which = 0; which < 3; which++) {
        reset_chip();
        wr(0x040 >> 1, 0x0100 | (which == 0 ? 0xAA     /* D = C */
                             : which == 1 ? 0xCC        /* D = B */
                                          : 0xF0));     /* D = A */
        wr(0x042 >> 1, 0x0000);
        wr(0x044 >> 1, 0xFFFF); wr(0x046 >> 1, 0xFFFF);
        // Three different values, one per register, by ADDRESS.
        wr(0x070 >> 1, 0x00C0);
        wr(0x072 >> 1, 0x00B0);
        wr(0x074 >> 1, 0x00A0);
        set_ptr(0x054 >> 1, 0x056 >> 1, 0x80);
        wr(0x066 >> 1, 0);
        wr(0x058 >> 1, (1 << 6) | 1);
        finish();
        uint16_t want = which == 0 ? 0x00C0 : which == 1 ? 0x00B0 : 0x00A0;
        const char *name = which == 0 ? "$070 is C" :
                           which == 1 ? "$072 is B" : "$074 is A";
        if (ram[0x80] != want) {
            printf("  FAIL %s: blit gave %04x, want %04x\n", name,
                   ram[0x80], want);
            fails++;
        } else {
            printf("  ok   %s\n", name);
        }
    }

    // ---- writing BLTSIZE is the trigger ------------------------------------
    printf("\nwriting BLTSIZE starts the blit\n");
    reset_chip();
    wr(A_BLTADAT, 0xFFFF);
    wr(A_BLTCON1, 0x0000);
    wr(A_BLTAFWM, 0xFFFF); wr(A_BLTALWM, 0xFFFF);
    wr(A_BLTCON0, 0x01F0);               // USED | LF = A
    set_ptr(A_BLTDPTH, A_BLTDPTL, 0x100);
    ram[0x100] = 0x1234;
    run(40);
    ck("nothing happens before BLTSIZE is written", ram[0x100] == 0x1234);
    ck("and the blitter is not busy", !top->busy);
    wr(A_BLTSIZE, (1 << 6) | 1);
    clk1();                              // `start` is registered
    ck("writing BLTSIZE makes it busy", top->busy);
    ck("and it finishes", finish());
    ckx("having written the word", ram[0x100], 0xFFFF);
    ck("and raised the blit interrupt", seen_irq);

    // ---- THE ECS BLITTER: BLTSIZV, BLTSIZH and BLTCON0L ---------------------
    //
    // Kickstart 3.1 uses all three on an ECS or AGA machine -- the A4000
    // build's insert-disk picture was drawn with every one of those blits
    // silently not run -- so each is checked by what it does to memory.
    printf("\nthe ECS registers: BLTSIZV, BLTSIZH, BLTCON0L\n");
    reset_chip();
    for (int i = 0; i < 0x100; i++) ram[0xA00 + i] = 0;
    wr(A_BLTADAT, 0xFFFF);
    wr(A_BLTCON1, 0x0000);
    wr(A_BLTAFWM, 0xFFFF); wr(A_BLTALWM, 0xFFFF);
    wr(A_BLTCON0, 0x01F0);               // USED | LF = A
    set_ptr(A_BLTDPTH, A_BLTDPTL, 0xA00);
    wr(A_BLTDMOD, 2);                    // skip a word between lines
    wr(A_BLTSIZV, 3);                    // three lines...
    run(20);
    ck("BLTSIZV alone does not start a blit", !top->busy && ram[0xA00] == 0);
    wr(A_BLTSIZH, 2);                    // ...of two words: go
    clk1();
    ck("writing BLTSIZH starts it", top->busy);
    ck("and it finishes", finish());
    bool ecs_ok = true;
    for (int y = 0; y < 3; y++)
        for (int x = 0; x < 3; x++)
            if (ram[0xA00 + y * 3 + x] != (x < 2 ? 0xFFFF : 0)) ecs_ok = false;
    ck("three lines of two words, from BLTSIZV and BLTSIZH", ecs_ok);
    ck("and nothing after the third line",
       ram[0xA09] == 0 && ram[0xA0A] == 0);

    // BLTCON0L writes the minterms and nothing else: the channel
    // enables set through BLTCON0 stay.
    reset_chip();
    ram[0xB00] = 0x1234;
    wr(A_BLTADAT, 0xF0F0);
    wr(A_BLTCON1, 0x0000);
    wr(A_BLTAFWM, 0xFFFF); wr(A_BLTALWM, 0xFFFF);
    wr(A_BLTCON0, 0x01F0);               // USED | LF = A
    wr(A_BLTCON0L, 0x000F);              // LF = NOT A, enables kept
    set_ptr(A_BLTDPTH, A_BLTDPTL, 0xB00);
    wr(A_BLTSIZE, (1 << 6) | 1);
    finish();
    ckx("BLTCON0L replaces the minterms", ram[0xB00], 0x0F0F);
    reset_chip();
    ram[0xB01] = 0x1234;
    wr(A_BLTADAT, 0xF0F0);
    wr(A_BLTCON1, 0x0000);
    wr(A_BLTAFWM, 0xFFFF); wr(A_BLTALWM, 0xFFFF);
    wr(A_BLTCON0, 0x01F0);
    wr(A_BLTCON0L, 0xFF0F);              // the high byte must be ignored
    set_ptr(A_BLTDPTH, A_BLTDPTL, 0xB01);
    wr(A_BLTSIZE, (1 << 6) | 1);
    ck("and leaves USED alone (the write still happens)", finish() && ram[0xB01] == 0x0F0F);

    // A field of zero is the LARGEST count. BLTSIZE width 0 is 64 words.
    reset_chip();
    for (int i = 0; i < 0x80; i++) ram[0xC00 + i] = 0;
    wr(A_BLTADAT, 0xFFFF);
    wr(A_BLTCON1, 0x0000);
    wr(A_BLTAFWM, 0xFFFF); wr(A_BLTALWM, 0xFFFF);
    wr(A_BLTCON0, 0x01F0);
    set_ptr(A_BLTDPTH, A_BLTDPTL, 0xC00);
    wr(A_BLTSIZE, (1 << 6) | 0);         // one line, width "0"
    finish();
    ck("BLTSIZE width 0 is 64 words",
       ram[0xC00] == 0xFFFF && ram[0xC3F] == 0xFFFF && ram[0xC40] == 0);
    // ...and BLTSIZE height 0 is 1024 lines, of one word each.
    reset_chip();
    for (int i = 0; i < 0x500; i++) ram[0x1000 + i] = 0;
    wr(A_BLTADAT, 0xFFFF);
    wr(A_BLTCON1, 0x0000);
    wr(A_BLTAFWM, 0xFFFF); wr(A_BLTALWM, 0xFFFF);
    wr(A_BLTCON0, 0x01F0);
    wr(A_BLTDMOD, 0);
    set_ptr(A_BLTDPTH, A_BLTDPTL, 0x1000);
    wr(A_BLTSIZE, (0 << 6) | 1);         // height "0", one word
    finish(200000);
    ck("BLTSIZE height 0 is 1024 lines",
       ram[0x1000] == 0xFFFF && ram[0x13FF] == 0xFFFF && ram[0x1400] == 0);
    // ...and BLTSIZH width 0 is 2048 words (one line from BLTSIZV = 1).
    reset_chip();
    for (int i = 0; i < 0x900; i++) ram[0x1000 + i] = 0;
    wr(A_BLTADAT, 0xFFFF);
    wr(A_BLTCON1, 0x0000);
    wr(A_BLTAFWM, 0xFFFF); wr(A_BLTALWM, 0xFFFF);
    wr(A_BLTCON0, 0x01F0);
    set_ptr(A_BLTDPTH, A_BLTDPTL, 0x1000);
    wr(A_BLTSIZV, 1);
    wr(A_BLTSIZH, 0);
    finish(200000);
    ck("BLTSIZH width 0 is 2048 words",
       ram[0x1000] == 0xFFFF && ram[0x17FF] == 0xFFFF && ram[0x1800] == 0);

    // ---- a real multi-word, multi-line blit --------------------------------
    //
    // Copy a 4x3 block from one place to another through channel A, with
    // modulos, and check every word.
    printf("\na 4-word by 3-line copy with modulos\n");
    reset_chip();
    const int SRC = 0x400, DST = 0x600;
    const int W = 4, H = 3, SRC_STRIDE = 6, DST_STRIDE = 5;
    for (int i = 0; i < 0x200; i++) { ram[SRC + i] = (uint16_t)(0x1000 + i); }
    for (int i = 0; i < 0x200; i++) { ram[DST + i] = 0; }
    wr(A_BLTCON1, 0x0000);
    wr(A_BLTAFWM, 0xFFFF); wr(A_BLTALWM, 0xFFFF);
    wr(A_BLTCON0, 0x09F0);               // USEA | USED | LF = A
    set_ptr(A_BLTAPTH, A_BLTAPTL, SRC);
    set_ptr(A_BLTDPTH, A_BLTDPTL, DST);
    // Modulos are BYTE offsets: (stride - width) words, times two.
    wr(A_BLTAMOD, (uint16_t)((SRC_STRIDE - W) * 2));
    wr(A_BLTDMOD, (uint16_t)((DST_STRIDE - W) * 2));
    wr(A_BLTSIZE, (uint16_t)((H << 6) | W));
    ck("the blit finished", finish());
    bool copy_ok = true;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            uint16_t want = ram[SRC + y * SRC_STRIDE + x];
            uint16_t got  = ram[DST + y * DST_STRIDE + x];
            if (got != want) {
                if (copy_ok)
                    printf("  FAIL at (%d,%d): got %04x want %04x\n",
                           x, y, got, want);
                copy_ok = false;
            }
        }
    ck("every word of the block arrived, with the modulos applied",
       copy_ok);
    // And nothing outside the destination block was touched.
    bool clean = true;
    for (int y = 0; y < H; y++)
        if (ram[DST + y * DST_STRIDE + W] != 0) clean = false;
    ck("and nothing past the right edge was written", clean);

    // ---- the first and last word masks -------------------------------------
    //
    // They apply to channel A only, and only at the ends of a line.
    printf("\nBLTAFWM and BLTALWM\n");
    reset_chip();
    for (int i = 0; i < 16; i++) { ram[0x800 + i] = 0xFFFF; ram[0x900 + i] = 0; }
    wr(A_BLTCON1, 0x0000);
    wr(A_BLTAFWM, 0x00FF);               // first word: low byte only
    wr(A_BLTALWM, 0xFF00);               // last word: high byte only
    wr(A_BLTCON0, 0x09F0);               // USEA | USED | LF = A
    set_ptr(A_BLTAPTH, A_BLTAPTL, 0x800);
    set_ptr(A_BLTDPTH, A_BLTDPTL, 0x900);
    wr(A_BLTAMOD, 0); wr(A_BLTDMOD, 0);
    wr(A_BLTSIZE, (1 << 6) | 3);         // one line, three words
    finish();
    ckx("the first word is masked by BLTAFWM", ram[0x900], 0x00FF);
    ckx("the middle word is not masked", ram[0x901], 0xFFFF);
    ckx("and the last word by BLTALWM", ram[0x902], 0xFF00);

    // ---- the A shift --------------------------------------------------------
    printf("\nthe channel A barrel shift\n");
    //
    // The source pattern must have LOW bits set, or nothing ever carries
    // from one word into the next and a shifter with no carry at all
    // passes. $F000 was the first choice here and was exactly that
    // mistake: shifted right by four it leaves its own word and arrives
    // nowhere.
    for (int sh = 0; sh <= 8; sh++) {
        reset_chip();
        const uint16_t W0 = 0xF00F, W1 = 0x0000;
        ram[0xA00] = W0; ram[0xA01] = W1;
        ram[0xB00] = 0xDEAD; ram[0xB01] = 0xDEAD;
        wr(A_BLTCON1, 0x0000);
        wr(A_BLTAFWM, 0xFFFF); wr(A_BLTALWM, 0xFFFF);
        wr(A_BLTCON0, (uint16_t)((sh << 12) | 0x09F0));
        set_ptr(A_BLTAPTH, A_BLTAPTL, 0xA00);
        set_ptr(A_BLTDPTH, A_BLTDPTL, 0xB00);
        wr(A_BLTAMOD, 0); wr(A_BLTDMOD, 0);
        wr(A_BLTSIZE, (1 << 6) | 2);
        finish();
        // At the start of a line the carry-in is zero.
        uint16_t o0 = (uint16_t)((((uint32_t)0 << 16) | W0) >> sh);
        uint16_t o1 = (uint16_t)((((uint32_t)W0 << 16) | W1) >> sh);
        if (ram[0xB00] != o0 || ram[0xB01] != o1) {
            printf("  FAIL shift %d gave %04x %04x, want %04x %04x\n",
                   sh, ram[0xB00], ram[0xB01], o0, o1);
            fails++;
        } else printf("  ok   a shift of %d carries low bits into the next word\n",
                      sh);
    }

    // THE CARRY RUNS ACROSS LINES, for the whole blit: the bits shifted
    // out of line one's last word come in at the start of line two
    // (WinUAE and minimig both; only the start of a blit clears it). This
    // is why a shifted bob is blitted one word wider with BLTALWM/BLTAFWM
    // masking the spare word -- the masks, not the hardware, keep the
    // right edge off the next row. This test used to require the
    // opposite.
    {
        reset_chip();
        const int SH = 4;
        ram[0xE00] = 0xF00F;             // line 1
        ram[0xE01] = 0x00F0;             // line 2
        ram[0xF00] = 0xDEAD; ram[0xF01] = 0xDEAD;
        wr(A_BLTCON1, 0x0000);
        wr(A_BLTAFWM, 0xFFFF); wr(A_BLTALWM, 0xFFFF);
        wr(A_BLTCON0, (uint16_t)((SH << 12) | 0x09F0));
        set_ptr(A_BLTAPTH, A_BLTAPTL, 0xE00);
        set_ptr(A_BLTDPTH, A_BLTDPTL, 0xF00);
        wr(A_BLTAMOD, 0); wr(A_BLTDMOD, 0);
        wr(A_BLTSIZE, (2 << 6) | 1);     // two lines, one word each
        finish();
        uint16_t l1 = (uint16_t)((((uint32_t)0 << 16) | 0xF00F) >> SH);
        uint16_t l2 = (uint16_t)((((uint32_t)0xF00F << 16) | 0x00F0) >> SH);
        ckx("line one is shifted with no carry in", ram[0xF00], l1);
        ckx("and line two takes line one's shifted-out bits",
            ram[0xF01], l2);
    }

    // ...but a NEW blit starts with the carry clear: the next blit's
    // first word must not take the last blit's shifted-out bits.
    {
        reset_chip();
        const int SH = 4;
        ram[0xE00] = 0xF00F;
        ram[0xE01] = 0x0000;
        ram[0xF02] = 0xDEAD;
        wr(A_BLTCON1, 0x0000);
        wr(A_BLTAFWM, 0xFFFF); wr(A_BLTALWM, 0xFFFF);
        wr(A_BLTCON0, (uint16_t)((SH << 12) | 0x09F0));
        set_ptr(A_BLTAPTH, A_BLTAPTL, 0xE00);
        set_ptr(A_BLTDPTH, A_BLTDPTL, 0xF00);
        wr(A_BLTAMOD, 0); wr(A_BLTDMOD, 0);
        wr(A_BLTSIZE, (1 << 6) | 1);     // one word: leaves $F00F's low bits
        finish();
        set_ptr(A_BLTAPTH, A_BLTAPTL, 0xE01);
        set_ptr(A_BLTDPTH, A_BLTDPTL, 0xF02);
        wr(A_BLTSIZE, (1 << 6) | 1);     // a zero word, a fresh blit
        finish();
        ckx("a new blit starts with the shift carry clear", ram[0xF02], 0x0000);
    }

    // ---- BZERO --------------------------------------------------------------
    //
    // Set when every word the blit produced was zero. Software uses it
    // as a collision test: AND two shapes and see whether anything was
    // left.
    printf("\nBZERO, the collision answer\n");
    reset_chip();
    wr(A_BLTADAT, 0xFFFF); wr(A_BLTBDAT, 0x0000);
    wr(A_BLTCON1, 0x0000);
    wr(A_BLTAFWM, 0xFFFF); wr(A_BLTALWM, 0xFFFF);
    wr(A_BLTCON0, 0x0100 | 0xC0);        // USED, LF = A AND B
    set_ptr(A_BLTDPTH, A_BLTDPTL, 0xC00);
    wr(A_BLTSIZE, (1 << 6) | 1);
    finish();
    ck("two shapes that do not overlap leave BZERO set", top->zero);
    reset_chip();
    wr(A_BLTADAT, 0xFFFF); wr(A_BLTBDAT, 0x0001);
    wr(A_BLTCON1, 0x0000);
    wr(A_BLTAFWM, 0xFFFF); wr(A_BLTALWM, 0xFFFF);
    wr(A_BLTCON0, 0x0100 | 0xC0);
    set_ptr(A_BLTDPTH, A_BLTDPTL, 0xC00);
    wr(A_BLTSIZE, (1 << 6) | 1);
    finish();
    ck("one bit of overlap clears it", !top->zero);

    // ---- a LINE blit is a LINE blit -----------------------------------------
    //
    // It used to be refused here, because line mode was not built: a
    // LINE blit run as a block blit scribbles over memory. Now it draws
    // a line, and what must still be true is that it does NOT behave
    // like a block blit -- the width field is ignored and the height is
    // a pixel count.
    printf("\na LINE blit is not a block blit\n");
    reset_chip();
    for (int i = 0; i < 8; i++) ram[0xD00 + i] = 0x0000;
    wr(A_BLTAPTL, 0x0000);
    wr(A_BLTAMOD, 0x0000);
    wr(A_BLTBMOD, 0x0000);
    wr(A_BLTCMOD, 0x0000);
    wr(A_BLTDMOD, 0x0000);
    wr(A_BLTADAT, 0x8000);
    wr(A_BLTBDAT, 0xFFFF);
    set_ptr(A_BLTCPTH, A_BLTCPTL, 0xD00);
    set_ptr(A_BLTDPTH, A_BLTDPTL, 0xD00);
    wr(A_BLTCON0, 0x0F00 | 0xCA);        // ASH 0, all channels, cookie cut
    wr(A_BLTCON1, 0x0001 | 0x0010);      // LINE | SUD: X-major, rightwards
    wr(A_BLTSIZE, (4 << 6) | 2);         // FOUR pixels, width "2"
    ck("the line blit finished", finish());
    ck("it drew four pixels in the first word",
       (ram[0xD00] & 0xF000) == 0xF000);
    ckx("and nothing beyond them", ram[0xD00] & 0x0FFF, 0x0000);
    ckx("and nothing in the next word at all -- the width is ignored",
        ram[0xD01], 0x0000);

    printf("\nreset\n");
    reset_chip();
    ck("not busy after reset", !top->busy);
    ck("and no DMA request", !top->dma_req);

    // ---- BZERO is about what was written -------------------------------------
    //
    // Software uses BZERO as a collision test: AND two shapes together
    // and see whether anything was left. A fill can turn an all-zero
    // minterm result into a solid word, so BZERO has to be taken AFTER
    // the fill -- a core that took it before would report "nothing
    // there" about a word it had just filled.
    printf("\nBZERO counts the filled word, not the minterm\n");
    reset_chip();
    ram[0x100] = 0x0000;                 // nothing in the source
    ram[0x200] = 0x0000;
    set_ptr(A_BLTCPTH, A_BLTCPTL, 0x100);
    set_ptr(A_BLTDPTH, A_BLTDPTL, 0x200);
    wr(A_BLTCON0, 0x0300 | 0xAA);
    wr(A_BLTCON1, 0x0008 | 0x0004);      // IFE | FCI
    wr(A_BLTSIZE, (1 << 6) | 1);
    ck("the blit finished", finish());
    ckx("an empty source filled from FCI is a solid word",
        ram[0x200], 0xFFFF);
    ck("so BZERO is clear", top->zero == 0);

    // ...and with nothing to fill it is set, which is the other half of
    // the same statement.
    reset_chip();
    ram[0x100] = 0x0000;
    ram[0x200] = 0xFFFF;
    set_ptr(A_BLTCPTH, A_BLTCPTL, 0x100);
    set_ptr(A_BLTDPTH, A_BLTDPTL, 0x200);
    wr(A_BLTCON0, 0x0300 | 0xAA);
    wr(A_BLTCON1, 0x0008);               // IFE, no FCI
    wr(A_BLTSIZE, (1 << 6) | 1);
    ck("the empty blit finished", finish());
    ckx("nothing was written", ram[0x200], 0x0000);
    ck("and BZERO is set", top->zero == 1);

    // ---- fill mode -----------------------------------------------------------
    //
    // FILL turns outlines into solid shapes, and it is the feature every
    // Amiga drawing program used. One XOR chain: each bit of the result
    // is XORed with everything to its right, so a set bit toggles the
    // fill state and the state is what comes out.
    //
    // The chain runs bit 0 upwards and word to word, which is why a
    // fill blit has to be DESCENDING -- descending walks the words
    // right to left, the same way the bits go. These checks are single
    // words first, where ascending and descending agree, and then a
    // two-word line where they do not.
    printf("\nfill mode\n");

    // INCLUSIVE fill: the outline stays set and everything between the
    // first set bit and the next is filled.
    //
    //   in  0010 0000 0001 0000
    //           ^            ^
    // The span between the two set bits fills, and both ends stay.
    reset_chip();
    ram[0x100] = 0x2010;
    ram[0x200] = 0x0000;
    set_ptr(A_BLTCPTH, A_BLTCPTL, 0x100);
    set_ptr(A_BLTDPTH, A_BLTDPTL, 0x200);
    // USEC and USED are BITS 9 AND 8 -- $0300, not $0A00, which is
    // USEA and USEC. LF $AA is "C": pass the source through the minterm
    // and let the fill do the work.
    wr(A_BLTCON0, 0x0300 | 0xAA);
    wr(A_BLTCON1, 0x0008);               // IFE
    wr(A_BLTSIZE, (1 << 6) | 1);         // one line, one word
    ck("the fill blit finished", finish());
    ckx("an inclusive fill fills from one set bit to the next",
        ram[0x200], 0x3FF0);

    // EXCLUSIVE fill: the same, but the right-hand end of each span is
    // left clear -- the carry is what comes out, without the original
    // bits ORed back in.
    reset_chip();
    ram[0x100] = 0x2010;
    ram[0x200] = 0x0000;
    set_ptr(A_BLTCPTH, A_BLTCPTL, 0x100);
    set_ptr(A_BLTDPTH, A_BLTDPTL, 0x200);
    wr(A_BLTCON0, 0x0300 | 0xAA);
    wr(A_BLTCON1, 0x0010);               // EFE
    wr(A_BLTSIZE, (1 << 6) | 1);
    ck("the exclusive fill blit finished", finish());
    // The span runs from the right-hand bit (4) up to just below the
    // left-hand one (13): exclusive fill is the carry chain itself, so
    // the bit that CLOSES the span is not set. Inclusive fill ORs both
    // ends back in, which is the $3FF0 above.
    ckx("an exclusive fill leaves the closing edge clear",
        ram[0x200], 0x1FF0);

    // With NEITHER bit set the data goes through untouched, which is
    // every other blit in this file and is checked here so that "fill
    // did something" has a baseline.
    reset_chip();
    ram[0x100] = 0x2010;
    ram[0x200] = 0xFFFF;
    set_ptr(A_BLTCPTH, A_BLTCPTL, 0x100);
    set_ptr(A_BLTDPTH, A_BLTDPTL, 0x200);
    wr(A_BLTCON0, 0x0300 | 0xAA);
    wr(A_BLTCON1, 0x0000);
    wr(A_BLTSIZE, (1 << 6) | 1);
    ck("the plain blit finished", finish());
    ckx("with no fill bits the data passes through", ram[0x200], 0x2010);

    // FCI, the carry into the first word of a line: a shape that starts
    // already inside itself.
    reset_chip();
    ram[0x100] = 0x0010;
    ram[0x200] = 0x0000;
    set_ptr(A_BLTCPTH, A_BLTCPTL, 0x100);
    set_ptr(A_BLTDPTH, A_BLTDPTL, 0x200);
    wr(A_BLTCON0, 0x0300 | 0xAA);
    wr(A_BLTCON1, 0x0008 | 0x0004);      // IFE | FCI
    wr(A_BLTSIZE, (1 << 6) | 1);
    ck("the FCI blit finished", finish());
    // The carry starts SET, so the word begins inside the shape: the
    // fill runs from bit 0 up to the set bit, which closes it. Without
    // FCI the same word fills the other way -- from the set bit up to
    // bit 15 -- which is the $FFF0 in the two-word check below.
    ckx("FCI starts the line already inside the shape",
        ram[0x200], 0x001F);

    // THE CARRY CROSSES WORDS. Two words, descending, with the span
    // opening in the right-hand word and closing in the left-hand one:
    // the fill has to carry from one to the other, and a core that
    // reset the carry per word would fill neither.
    reset_chip();
    ram[0x100] = 0x0100;                 // left word: the closing bit
    ram[0x101] = 0x0010;                 // right word: the opening bit
    ram[0x200] = 0x0000;
    ram[0x201] = 0x0000;
    // Descending means the pointers start at the END of the line and
    // walk backwards, so they point at the right-hand word.
    set_ptr(A_BLTCPTH, A_BLTCPTL, 0x101);
    set_ptr(A_BLTDPTH, A_BLTDPTL, 0x201);
    wr(A_BLTCON0, 0x0300 | 0xAA);
    wr(A_BLTCON1, 0x0008 | 0x0002);      // IFE | DESC
    wr(A_BLTSIZE, (1 << 6) | 2);         // one line, TWO words
    ck("the two-word fill finished", finish());
    ckx("the right-hand word fills from its set bit upwards",
        ram[0x201], 0xFFF0);
    ckx("and the carry crosses into the left-hand word",
        ram[0x200], 0x01FF);

    // AND THE CARRY IS RELOADED FROM FCI AT EACH LINE. Two lines, each
    // one word: the second line must not inherit the first's carry, or
    // a shape bleeds downwards into the rest of the bitmap.
    reset_chip();
    ram[0x100] = 0x0010;                 // line 1: opens a span
    ram[0x101] = 0x0000;                 // line 2: nothing at all
    ram[0x200] = 0x0000;
    ram[0x201] = 0x0000;
    set_ptr(A_BLTCPTH, A_BLTCPTL, 0x100);
    set_ptr(A_BLTDPTH, A_BLTDPTL, 0x200);
    wr(A_BLTCON0, 0x0300 | 0xAA);
    wr(A_BLTCON1, 0x0008);               // IFE, ascending, FCI clear
    wr(A_BLTSIZE, (2 << 6) | 1);         // TWO lines, one word
    ck("the two-line fill finished", finish());
    ckx("the first line fills from its set bit", ram[0x200], 0xFFF0);
    ckx("and the second line does not inherit the carry",
        ram[0x201], 0x0000);

    // ---- line mode -----------------------------------------------------------
    //
    // The blitter draws lines, and the arrangement is the thing worth
    // understanding: CHANNEL A'S POINTER IS THE ERROR ACCUMULATOR.
    // Nothing else in the chip has a spare adder, so the one that walks
    // a pointer through memory walks an error term instead and its sign
    // -- bit 15 of the pointer -- decides each pixel's move.
    //
    // The checks below do two different things, and both are needed:
    //
    //   * they model the hardware's own arithmetic in C and compare
    //     every pixel, which catches an off-by-one in the accumulator;
    //
    //   * and they check the GEOMETRY independently -- the first and
    //     last pixels are where the line was asked to start and end,
    //     and there is exactly one pixel per column of an X-major line.
    //     That part is true of any correct line whatever the
    //     arithmetic, so it does not share a misunderstanding with the
    //     model.
    printf("\nline mode\n");

    // The bitmap: 4 words (64 pixels) per row, 32 rows, at word $400.
    const int BM = 0x400, WPR = 4, BPR = WPR * 2;

    struct LineSpec { int x1, y1, dx, dy, sud, sul, aul; const char *what; };

    // Draw a line and return the pixels the hardware set, in order.
    // The octant bits say which axis moves every pixel (SUD) and which
    // way each goes (AUL for the always axis, SUL for the other).
    auto draw_line = [&](const LineSpec &L, uint16_t texture, bool sing)
                     -> std::vector<std::pair<int,int>> {
        for (int i = 0; i < 32 * WPR; i++) ram[BM + i] = 0;
        reset_chip();

        const int len = (L.sud ? L.dx : L.dy) + 1;   // pixels
        const int major = L.sud ? L.dx : L.dy;
        const int minor = L.sud ? L.dy : L.dx;
        const int16_t acc0 = (int16_t)(4 * minor - 2 * major);

        set_ptr(A_BLTAPTH, A_BLTAPTL, 0);            // clear the high bits
        wr(A_BLTAPTL, (uint16_t)acc0);               // the accumulator
        wr(A_BLTAMOD, (uint16_t)(4 * (minor - major)));
        wr(A_BLTBMOD, (uint16_t)(4 * minor));
        // LINE MODE USES CHANNEL C'S MODULO FOR THE ROWS, and channel
        // D's not at all -- one of the oddities of this mode. So D's is
        // set to something wrong on purpose: if it were used, the line
        // would wander off down the bitmap and every check below would
        // fail. The same trick pins the pointer question lower down.
        wr(A_BLTCMOD, (uint16_t)BPR);
        wr(A_BLTDMOD, 0x0100);
        wr(A_BLTADAT, 0x8000);
        wr(A_BLTBDAT, texture);
        wr(A_BLTAFWM, 0xFFFF);
        wr(A_BLTALWM, 0xFFFF);
        const int start_word = BM + L.y1 * WPR + (L.x1 >> 4);
        // THE FIRST PIXEL GOES THROUGH CHANNEL D'S POINTER and every
        // one after it through C's, which the real blitter does and
        // which is why software sets both to the same word. Here C's is
        // set WRONG, so a core that used it for the first pixel would
        // start the line in the wrong place -- and since the running
        // pointer is loaded from where the first pixel went, the whole
        // line would be somewhere else.
        set_ptr(A_BLTCPTH, A_BLTCPTL, start_word + 0x40);
        set_ptr(A_BLTDPTH, A_BLTDPTL, start_word);
        // LF $CA is "(A AND B) OR (NOT A AND C)": put the texture where
        // the pixel is and leave the rest of the word alone.
        wr(A_BLTCON0, (uint16_t)(((L.x1 & 15) << 12) | 0x0F00 | 0xCA));
        wr(A_BLTCON1, (uint16_t)(0x0001                       // LINE
                               | (L.sud ? 0x0010 : 0)         // SUD
                               | (L.sul ? 0x0008 : 0)         // SUL
                               | (L.aul ? 0x0004 : 0)         // AUL
                               | (sing  ? 0x0002 : 0)         // SING
                               | ((acc0 < 0) ? 0x0040 : 0))); // SIGN
        wr(A_BLTSIZE, (uint16_t)((len << 6) | 2));
        if (!finish()) printf("       the line blit did not finish\n");

        std::vector<std::pair<int,int>> px;
        for (int y = 0; y < 32; y++)
            for (int x = 0; x < 64; x++)
                if (ram[BM + y * WPR + (x >> 4)] & (0x8000 >> (x & 15)))
                    px.push_back({x, y});
        return px;
    };

    // The same algorithm in C, written from the hardware's own terms:
    // the accumulator is a POINTER, so what is stored is the value
    // shifted down one (bit 0 of a byte address is not kept) and the
    // sign is bit 14 of what is stored.
    auto model_line = [&](const LineSpec &L)
                      -> std::vector<std::pair<int,int>> {
        const int len = (L.sud ? L.dx : L.dy) + 1;
        const int major = L.sud ? L.dx : L.dy;
        const int minor = L.sud ? L.dy : L.dx;
        const int16_t acc0 = (int16_t)(4 * minor - 2 * major);
        uint32_t P = ((uint16_t)acc0) >> 1;
        bool sign = (acc0 < 0);
        int x = L.x1, y = L.y1;
        std::vector<std::pair<int,int>> px;
        for (int k = 0; k < len; k++) {
            px.push_back({x, y});
            bool s = sign;
            int16_t m = (int16_t)(s ? 4 * minor : 4 * (minor - major));
            P = (P + (uint32_t)(int32_t)(m >> 1)) & 0xFFFFF;
            sign = (P >> 14) & 1;
            if (L.sud) {
                x += L.aul ? -1 : +1;
                if (!s) y += L.sul ? -1 : +1;
            } else {
                y += L.aul ? -1 : +1;
                if (!s) x += L.sul ? -1 : +1;
            }
        }
        return px;
    };

    LineSpec lines[] = {
        { 3,  4, 20,  7, 1, 0, 0, "X-major, right and down" },
        { 3,  4,  7, 20, 0, 0, 0, "Y-major, down and right" },
        { 40, 4, 20,  7, 1, 0, 1, "X-major, LEFT and down" },
        { 40, 20, 7, 15, 0, 1, 1, "Y-major, up and left" },
        { 0,  0, 31, 31, 1, 0, 0, "a diagonal, right and down" },
        { 5, 10, 30,  0, 1, 0, 0, "flat: no minor-axis move at all" },
    };

    for (auto &L : lines) {
        auto got = draw_line(L, 0xFFFF, false);
        auto want = model_line(L);
        // BOTH sorted. The hardware's pixels come out of the bitmap in
        // row order and the model's in drawing order, and for a line
        // that goes leftwards as it goes down those are not the same
        // order at all -- which is what the first version of this
        // comparison got wrong, and it looked like a hardware fault.
        auto g2 = got, w2 = want;
        std::sort(g2.begin(), g2.end());
        g2.erase(std::unique(g2.begin(), g2.end()), g2.end());
        std::sort(w2.begin(), w2.end());
        w2.erase(std::unique(w2.begin(), w2.end()), w2.end());
        bool same = g2 == w2;
        printf("       %-32s %zu pixels drawn, %zu expected%s\n",
               L.what, g2.size(), w2.size(), same ? "" : "  <-- differs");
        ck(L.what, same);
        if (!same && g2.size() && w2.size()) {
            printf("         first drawn (%d,%d), first expected (%d,%d)\n",
                   g2[0].first, g2[0].second, w2[0].first, w2[0].second);
            printf("         last drawn  (%d,%d), last expected  (%d,%d)\n",
                   g2.back().first, g2.back().second,
                   w2.back().first, w2.back().second);
        }
    }

    // ---- a line is never filled ----------------------------------------------
    //
    // BLTCON1's bits 4 and 3 are EFE and IFE in a block blit and SUD
    // and SUL in a line blit, and most lines have at least one of them
    // set. A core that read them as fill bits in line mode would fill
    // along the line -- every pixel from the line to the edge of the
    // word -- which is a solid wedge instead of a line.
    printf("\nthe fill bits are not fill bits in line mode\n");
    {
        // Y-major, up and left: SUL and AUL set, so a core that read
        // bit 3 as IFE would fill.
        LineSpec L = { 40, 20, 7, 15, 0, 1, 1, "" };
        auto px = draw_line(L, 0xFFFF, false);
        ckx("a line with SUL set draws its pixels and no more",
            (int)px.size(), L.dy + 1);
        // X-major with SUD set, which is bit 4 -- EFE in a block blit.
        LineSpec L2 = { 3, 4, 20, 7, 1, 0, 0, "" };
        auto px2 = draw_line(L2, 0xFFFF, false);
        ckx("and one with SUD set likewise", (int)px2.size(), L2.dx + 1);
    }

    // ---- the geometry, independently of the arithmetic -----------------------
    //
    // An X-major line of dx + 1 pixels has exactly one pixel in each of
    // dx + 1 columns, starts where it was told to and ends where the
    // slope says. None of that depends on how the accumulator works.
    printf("\nand the geometry, without reference to the model\n");
    {
        LineSpec L = { 3, 4, 20, 7, 1, 0, 0, "" };
        auto px = draw_line(L, 0xFFFF, false);
        ckx("one pixel per column of an X-major line",
            (int)px.size(), L.dx + 1);
        // The pixels are in bitmap order, so the first is the topmost;
        // for a line going down and right that is the start.
        ck("it starts where it was told to",
           px.front() == std::make_pair(L.x1, L.y1));
        ck("and ends at the far end of the major axis",
           px.back().first == L.x1 + L.dx);
        // Monotone: x increases by one each pixel and y never goes back.
        bool mono = true;
        for (size_t i = 1; i < px.size(); i++)
            if (px[i].first != px[i-1].first + 1 ||
                px[i].second < px[i-1].second) mono = false;
        ck("and every step is one column across and never back up",
           mono);
        // The minor axis gets within one of where it should be, which
        // is what Bresenham promises.
        int y_end = px.back().second;
        printf("       the line ended at y = %d, asked for %d\n",
               y_end, L.y1 + L.dy);
        ck("the slope is right to within a pixel",
           y_end >= L.y1 + L.dy - 1 && y_end <= L.y1 + L.dy + 1);
    }

    // ---- the texture ---------------------------------------------------------
    //
    // BLTBDAT is the line's pattern, rotated one bit per pixel -- so a
    // dotted line is dotted along its length and not along the X axis,
    // which is what makes a dotted diagonal look right.
    printf("\nthe texture pattern\n");
    {
        LineSpec L = { 3, 4, 20, 7, 1, 0, 0, "" };
        auto solid = draw_line(L, 0xFFFF, false);
        auto dots  = draw_line(L, 0xAAAA, false);
        printf("       solid: %zu pixels, alternating pattern: %zu\n",
               solid.size(), dots.size());
        ck("a solid texture draws every pixel", solid.size() == 21);
        ck("and an alternating one draws about half",
           dots.size() >= 9 && dots.size() <= 12);
        auto none = draw_line(L, 0x0000, false);
        ckx("an empty texture draws nothing", (int)none.size(), 0);
    }

    // ---- one dot mode --------------------------------------------------------
    //
    // SING draws one pixel per horizontal row, which is what a line
    // needs if it is going to be filled afterwards: two pixels on the
    // same row would give the fill two edges to toggle on and the shape
    // would come out hollow.
    printf("\none dot mode\n");
    {
        LineSpec L = { 3, 4, 20, 7, 1, 0, 0, "" };
        auto all = draw_line(L, 0xFFFF, false);
        auto one = draw_line(L, 0xFFFF, true);
        int rows_all = 0, rows_one = 0;
        int seen[64] = {0};
        for (auto &p2 : all) if (!seen[p2.second]++) rows_all++;
        int seen2[64] = {0};
        for (auto &p2 : one) if (!seen2[p2.second]++) rows_one++;
        printf("       %zu pixels over %d rows normally, %zu over %d with SING\n",
               all.size(), rows_all, one.size(), rows_one);
        ck("without SING a row can have several pixels",
           all.size() > (size_t)rows_all);
        ckx("with SING there is exactly one pixel per row",
            (int)one.size(), rows_one);
        ck("and the rows are the same rows", rows_one == rows_all);
    }

    // ---- THE PIPELINE: an overlapping blit shifted right in place ----------
    //
    // The HRM's "Pipeline Register": word n's destination is written after
    // word n+1's sources are read, so an ascending blit may shift a line
    // right by up to a word IN PLACE -- the word under the destination has
    // already been read when the destination is written. Writing D(n)
    // before reading A(n+1) corrupted it: the source word it needed had
    // just been overwritten.
    printf("\nthe pipeline: an in-place shift right\n");
    {
        reset_chip();
        for (int i = 0; i < 4; i++) ram[0x1200 + i] = (uint16_t)(0x1111 * (i + 1));
        ram[0x1204] = 0;
        // A -> D, shift 8, ascending, with D ONE WORD AHEAD of A: the line
        // moves a word and a half right. D(n) lands on A(n+1)'s address, so
        // without the pipeline A(n+1) is read after it has been overwritten.
        wr(A_BLTCON1, 0x0000);
        wr(A_BLTAFWM, 0xFFFF); wr(A_BLTALWM, 0xFFFF);
        wr(A_BLTCON0, (uint16_t)((8 << 12) | 0x09F0));
        set_ptr(A_BLTAPTH, A_BLTAPTL, 0x1200);
        set_ptr(A_BLTDPTH, A_BLTDPTL, 0x1201);
        wr(A_BLTAMOD, 0); wr(A_BLTDMOD, 0);
        wr(A_BLTSIZE, (1 << 6) | 5);
        finish();
        // The original words were 1111 2222 3333 4444 0000: shifted right 8
        // and a word on they are 1111 | 0011 1122 2233 3344 4400.
        static const uint16_t want[6] = {0x1111, 0x0011, 0x1122, 0x2233, 0x3344, 0x4400};
        bool ok = true;
        for (int i = 0; i < 6; i++) if (ram[0x1200 + i] != want[i]) ok = false;
        if (!ok) printf("       got %04x %04x %04x %04x %04x %04x\n", ram[0x1200], ram[0x1201],
                        ram[0x1202], ram[0x1203], ram[0x1204], ram[0x1205]);
        ck("the line moved right over itself, nothing lost", ok);
    }

    // ---- IDLE CYCLES: the HRM's count of cycles a word --------------------
    printf("\nidle cycles: a blit takes the HRM's time\n");
    {
        auto cycles = [](uint16_t con0, int words, uint16_t con1 = 0x0000) {
            reset_chip();
            slot_clks = 8;     // a colour clock is eight master clocks
            wr(A_BLTCON1, con1);
            wr(A_BLTAFWM, 0xFFFF); wr(A_BLTALWM, 0xFFFF);
            wr(A_BLTCON0, con0);
            set_ptr(A_BLTAPTH, A_BLTAPTL, 0x1400);
            set_ptr(A_BLTBPTH, A_BLTBPTL, 0x1500);
            set_ptr(A_BLTCPTH, A_BLTCPTL, 0x1600);
            set_ptr(A_BLTDPTH, A_BLTDPTL, 0x1700);
            wr(A_BLTSIZE, (uint16_t)((1 << 6) | words));
            long t0 = tick;
            seen_irq = false;
            for (int i = 0; i < 40000 && !seen_irq; i++) clk1();
            int c = (int)((tick - t0) / slot_clks);
            slot_clks = pass_slot; ack_lat = pass_lat;
            return c;
        };
        // 20 words. D only and A D: 2 cycles a word; A B C D: 4.
        int d = cycles(0x01F0, 20), ad = cycles(0x09F0, 20), abcd = cycles(0x0FF0, 20);
        printf("       D: %d cycles, AD: %d, ABCD: %d (for 20 words)\n", d, ad, abcd);
        ck("D only takes two cycles a word, one of them idle", d >= 40 && d <= 44);
        ck("A D takes two", ad >= 40 && ad <= 44);
        ck("A B C D takes four", abcd >= 80 && abcd <= 84);

        // FILL MODE ADDS AN IDLE CYCLE TO A BLIT WITH D AND NO C (WinUAE's
        // blitter, "fill mode idle cycle needed"; a real A4000 measured
        // 3.14 colour clocks a word for A to D descending inclusive fill
        // against 2.51 without). The four combinations are -D, -BD, AD and
        // ABD; any with C, and any without D, take their usual time.
        const uint16_t IFE = 0x000A, EFE = 0x0012;   // DESC with IFE / EFE
        int fd = cycles(0x01F0, 20, IFE), fad = cycles(0x09F0, 20, IFE);
        int fade = cycles(0x09F0, 20, EFE), fabd = cycles(0x0DF0, 20, IFE);
        int abd = cycles(0x0DF0, 20, 0x0002);
        int facd = cycles(0x0BF0, 20, IFE), fabcd = cycles(0x0FF0, 20, IFE);
        int fa = cycles(0x08F0, 20, IFE), fa0 = cycles(0x08F0, 20);
        printf("       A only without fill %d\n", fa0);   // A only
        printf("       fill: D %d, AD %d (EFE %d), ABD %d (plain %d), ACD %d, ABCD %d, A %d\n",
               fd, fad, fade, fabd, abd, facd, fabcd, fa);
        ck("fill, D only: three cycles a word", fd >= 60 && fd <= 64);
        ck("fill, A D: three cycles a word", fad >= 60 && fad <= 64);
        ck("exclusive fill, A D: three cycles a word", fade >= 60 && fade <= 64);
        ck("fill, A B D: four cycles a word (three without fill)", fabd >= 80 && fabd <= 84 && abd >= 60 && abd <= 64);
        ck("fill with C in use adds nothing (A C D three, A B C D four)",
           facd >= 60 && facd <= 64 && fabcd >= 80 && fabcd <= 84);
        ck("fill without D adds nothing (A only: the same with and without)", fa == fa0);
    }

    // ---- NO SLOT LOST BETWEEN TWO CYCLES OF A WORD -------------------------
    //
    // The request for the next cycle used to go up three clocks after the
    // memory answered the last one of a word, so with a memory that
    // answers on the sixth clock of eight it missed the next colour clock:
    // an A to D blit took three colour clocks a word, not two, and the
    // slot it did not ask for went to the CPU even with BLTPRI set (found
    // by Elfmania, whose A to D bobs were drawn from half-written
    // registers on the A3000). `want` is what the allocator keeps the CPU
    // out with: it is high wherever the sequence is between two bus cycles
    // and low where the sequence has an idle one of its own.
    printf("\nno colour clock lost inside a blit, with a memory that answers late\n");
    {
        auto run_blit = [](uint16_t con0, int words, int lat, int *silent, int *want_only) {
            reset_chip();
            slot_clks = 8; ack_lat = lat;
            wr(A_BLTCON1, 0x0000);
            wr(A_BLTAFWM, 0xFFFF); wr(A_BLTALWM, 0xFFFF);
            wr(A_BLTCON0, con0);
            set_ptr(A_BLTAPTH, A_BLTAPTL, 0x1400);
            set_ptr(A_BLTBPTH, A_BLTBPTL, 0x1500);
            set_ptr(A_BLTCPTH, A_BLTCPTL, 0x1600);
            set_ptr(A_BLTDPTH, A_BLTDPTL, 0x1700);
            wr(A_BLTSIZE, (uint16_t)((1 << 6) | words));
            long t0 = tick;
            seen_irq = false;
            int sil = 0, wo = 0, slots = 0;
            for (int i = 0; i < 40000 && !seen_irq; i++) {
                // the colour clock's first clock, before the request is answered
                if (slot_now() && (tick - t0) > 0 && top->busy) {
                    slots++;
                    if (!top->dma_req && !top->want) sil++;
                    if (!top->dma_req && top->want) wo++;
                }
                clk1();
            }
            int c = (int)((tick - t0) / slot_clks);
            slot_clks = pass_slot; ack_lat = pass_lat;
            *silent = sil; *want_only = wo;
            return c;
        };
        int sil, wo;
        for (int lat = 5; lat <= 6; lat++) {
            int ad = run_blit(0x09F0, 20, lat, &sil, &wo);
            char w[160];
            snprintf(w, sizeof w, "A D, 20 words, answered on clock %d: %d cycles, two a word", lat, ad);
            ck(w, ad >= 40 && ad <= 44);
            snprintf(w, sizeof w, "and the sequence is never silent on a slot (%d silent)", sil);
            ck(w, sil <= 2);
            int abcd = run_blit(0x0FF0, 20, lat, &sil, &wo);
            snprintf(w, sizeof w, "A B C D, 20 words, answered on clock %d: %d cycles, four a word", lat, abcd);
            ck(w, abcd >= 80 && abcd <= 84);
            int acd = run_blit(0x0BF0, 20, lat, &sil, &wo);
            snprintf(w, sizeof w, "A C D, 20 words, answered on clock %d: %d cycles, three a word", lat, acd);
            ck(w, acd >= 60 && acd <= 64);
        }
        // On the seventh clock the request for the next word cannot be up by
        // the next colour clock whatever the sequencer does, and the blit
        // loses that slot -- but it is the blitter's, and `want` says so.
        {
            int ad7 = run_blit(0x09F0, 20, 7, &sil, &wo);
            char w[200];
            snprintf(w, sizeof w, "A D, answered on clock 7: %d cycles; no slot is silent (%d), %d are held by want", ad7, sil, wo);
            ck(w, sil <= 2 && wo >= 15 && ad7 <= 84);
        }
        // D only is one bus cycle and one idle cycle: the idle ones are the
        // CPU's, and `want` must not claim them.
        int d = run_blit(0x01F0, 20, 6, &sil, &wo);
        printf("       D only: %d cycles, %d silent slots, %d held by want\n", d, sil, wo);
        ck("D only: its idle cycles (the first word's D slot and the padding) are not claimed by want", sil >= 21);
        ck("D only takes two cycles a word", d >= 40 && d <= 44);
        // And with the memory answering at once nothing changes.
        int ad0 = run_blit(0x09F0, 20, 0, &sil, &wo);
        ck("A D with a memory that answers at once is still two a word", ad0 >= 40 && ad0 <= 44);
    }

}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vagnus_blitter;
    for (int pass = 0; pass < 2; pass++) {
        pass_slot = pass ? 8 : 0;
        pass_lat  = pass ? 6 : 0;
        if (pass) printf("\n==== the same again: a colour clock of eight clocks, a memory that answers on the sixth ====\n\n");
        all_tests();
    }
    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
