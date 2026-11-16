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

static Vagnus_blitter *top;
static int fails;

enum { A_BLTCON0 = 0x040 >> 1, A_BLTCON1 = 0x042 >> 1,
       A_BLTAFWM = 0x044 >> 1, A_BLTALWM = 0x046 >> 1,
       A_BLTCPTH = 0x048 >> 1, A_BLTCPTL = 0x04A >> 1,
       A_BLTBPTH = 0x04C >> 1, A_BLTBPTL = 0x04E >> 1,
       A_BLTAPTH = 0x050 >> 1, A_BLTAPTL = 0x052 >> 1,
       A_BLTDPTH = 0x054 >> 1, A_BLTDPTL = 0x056 >> 1,
       A_BLTSIZE = 0x058 >> 1,
       A_BLTCMOD = 0x060 >> 1, A_BLTBMOD = 0x062 >> 1,
       A_BLTAMOD = 0x064 >> 1, A_BLTDMOD = 0x066 >> 1,
       A_BLTBDAT = 0x070 >> 1, A_BLTADAT = 0x072 >> 1,
       A_BLTCDAT = 0x074 >> 1 };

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

static void service_dma() {
    if (top->dma_req && !top->dma_ack) {
        if (top->dma_wr) ram[top->dma_addr & 0x1FFF] = top->dma_dout;
        else             top->dma_din = ram[top->dma_addr & 0x1FFF];
        top->dma_ack = 1;
    } else {
        top->dma_ack = 0;
    }
}

static void clk1() {
    service_dma(); top->eval();
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
    if (top->irq) seen_irq = true;
    top->dma_ack = 0; top->eval();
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

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vagnus_blitter;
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

    // THE CARRY IS CLEARED BETWEEN LINES. Line two must not inherit the
    // last word of line one, or a shifted blit smears its right edge
    // onto the next row's left edge.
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
        uint16_t l2 = (uint16_t)((((uint32_t)0 << 16) | 0x00F0) >> SH);
        ckx("line one is shifted with no carry in", ram[0xF00], l1);
        ckx("and so is line two -- the carry is cleared between lines",
            ram[0xF01], l2);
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

    // ---- line mode is refused, not run as a block blit ----------------------
    printf("\nline mode\n");
    reset_chip();
    ram[0xD00] = 0x4321;
    wr(A_BLTCON1, 0x0001);               // LINE
    wr(A_BLTCON0, 0x01F0);
    wr(A_BLTADAT, 0xFFFF);
    set_ptr(A_BLTDPTH, A_BLTDPTL, 0xD00);
    wr(A_BLTSIZE, (1 << 6) | 1);
    run(200);
    ck("a LINE blit is refused rather than run as a block blit",
       ram[0xD00] == 0x4321);
    ck("and the blitter does not claim to be busy", !top->busy);

    printf("\nreset\n");
    reset_chip();
    ck("not busy after reset", !top->busy);
    ck("and no DMA request", !top->dma_req);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
