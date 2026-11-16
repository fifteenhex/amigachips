// tb_agnus_bpldma.cpp - bitplane DMA, the two windows, the modulos.
//
//     make check-agnus_bpldma
//
// WHY THIS EXISTS
//
// The display window and the data fetch window are different things,
// and confusing them gives a display that is the right size in the
// wrong place or the wrong size in the right place -- which looks like
// a monitor problem. DIWSTRT/DIWSTOP say where Denise may put pixels;
// DDFSTRT/DDFSTOP say where Agnus fetches the words, and the fetch has
// to start EARLIER because the shifters need loading first.
//
// The +256 rule on DIWSTOP is the other thing worth pinning: the stop
// register holds eight bits per axis and the hardware supplies the
// ninth -- always 1 horizontally, and the COMPLEMENT of bit 7
// vertically. That is why a window can stop at line 312 with an 8-bit
// register, and why DIWSTOP values look arbitrary.
//
// And BPL1DAT IS FETCHED LAST, because Denise loads every shifter when
// BPL1DAT is written. A core that fetched plane 1 first would have
// Denise load the shifters from the previous line's planes 2..6.
#include "Vagnus_bpldma.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>
#include <vector>

static Vagnus_bpldma *top;
static int fails;

enum { A_DIWSTRT = 0x08E >> 1, A_DIWSTOP = 0x090 >> 1,
       A_DDFSTRT = 0x092 >> 1, A_DDFSTOP = 0x094 >> 1,
       A_BPL1PTH = 0x0E0 >> 1, A_BPL1MOD = 0x108 >> 1,
       A_BPL2MOD = 0x10A >> 1 };

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckx(const char *w, int got, int want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %x want %x\n", w, got, want); fails++; }
}

// Every fetch: which plane and from where.
static std::vector<std::pair<int, uint32_t>> fetches;

static void clk1() {
    top->eval();
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
    top->eval();
}

// Grant one slot if the block is asking.
static void slot() {
    if (top->dma_req) {
        fetches.push_back({top->fetch_plane, top->dma_addr});
        top->dma_ack = 1;
    }
    clk1();
    top->dma_ack = 0; top->eval();
}

static void wr(int a, uint16_t v) {
    top->addr = a; top->we = 1; top->din = v;
    clk1();
    top->we = 0; top->addr = 0; top->din = 0; top->eval();
}

// Set bitplane n's pointer to a WORD address.
static void set_bpl_ptr(int n, int word_addr) {
    wr(A_BPL1PTH + 2 * n,     (uint16_t)((word_addr >> 15) & 0x1F));
    wr(A_BPL1PTH + 2 * n + 1, (uint16_t)((word_addr << 1) & 0xFFFF));
}

static void at(int v, int h) {
    top->vpos = v; top->hpos = h; top->eval();
}

// dma_req is registered, so after a line end -- which clears it -- the
// block needs one clock inside the fetch window before it is asking
// again. A slot granted before that is simply an idle slot.
static void settle() { clk1(); }

static void end_line() {
    top->line_end = 1; clk1(); top->line_end = 0; top->eval();
}

static void reset_chip() {
    top->rst = 1; top->we = 0; top->addr = 0; top->din = 0;
    top->hpos = 0; top->vpos = 0; top->line_end = 0; top->bpu = 0;
    top->dma_ack = 0;
    fetches.clear();
    clk1(); clk1();
    top->rst = 0; clk1();
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vagnus_bpldma;
    reset_chip();

    // ---- the display window -----------------------------------------------
    printf("the display window, DIWSTRT and DIWSTOP\n");
    reset_chip();
    // The usual values: start at line $2C column $81, stop at line $F4
    // column $C1 -- which with the +256 rule is line 244 and column 449.
    wr(A_DIWSTRT, 0x2C81);
    wr(A_DIWSTOP, 0xF4C1);
    at(0x2B, 0x90);
    ck("one line above the window is not displayed", !top->diw_line);
    at(0x2C, 0x90);
    ck("the first line of the window is", top->diw_line);
    at(0xF3, 0x90);
    ck("and the last line is too", top->diw_line);
    at(0xF4, 0x90);
    ck("one line past it is not", !top->diw_line);

    // Horizontally, diw_active needs both axes.
    at(0x80, 0x80);
    ck("inside vertically but left of the window is not active",
       !top->diw_active);
    at(0x80, 0x81);
    ck("at the horizontal start it is", top->diw_active);
    at(0x80, 0x1C0);
    ck("and still inside near the right edge", top->diw_active);

    // THE +256 RULE. DIWSTOP's vertical bit 8 is the complement of bit
    // 7, so a stop value of $F4 means line 244 while $2C would mean
    // line 300.
    printf("\nthe +256 rule on DIWSTOP\n");
    reset_chip();
    wr(A_DIWSTRT, 0x2C81);
    wr(A_DIWSTOP, 0x2CC1);              // vertical stop byte $2C
    // $2C has bit 7 clear, so bit 8 is set: the stop is line $12C = 300.
    at(0x100, 0x90);
    ck("a stop byte with bit 7 clear means a line above 255",
       top->diw_line);
    at(0x12C, 0x90);
    ck("and the window ends at that line", !top->diw_line);
    reset_chip();
    wr(A_DIWSTRT, 0x2C81);
    wr(A_DIWSTOP, 0xF4C1);              // stop byte $F4: bit 7 set
    at(0x100, 0x90);
    ck("a stop byte with bit 7 set means a line below 256",
       !top->diw_line);

    // ---- the data fetch window ----------------------------------------------
    printf("\nthe data fetch window is not the display window\n");
    reset_chip();
    wr(A_DIWSTRT, 0x2C81);
    wr(A_DIWSTOP, 0xF4C1);
    wr(A_DDFSTRT, 0x0038);
    wr(A_DDFSTOP, 0x00D0);
    top->bpu = 1;
    // The fetch window opens well to the LEFT of the display window.
    at(0x80, 0x70);                      // $38 * 2 = $70
    ck("the fetch window has opened", top->display_window);
    ck("while the display window has not", !top->diw_active);
    at(0x80, 0x6E);
    ck("and just before it, nothing is fetched", !top->display_window);
    at(0x80, 0x1A0);                     // $D0 * 2 = $1A0
    ck("the fetch window is still open at DDFSTOP", top->display_window);
    at(0x80, 0x1A2);
    ck("and shut past it", !top->display_window);

    // Outside the vertical window nothing is fetched at all.
    at(0x20, 0x100);
    ck("no fetch outside the vertical display window",
       !top->display_window);

    // With no bitplanes there is nothing to fetch.
    top->bpu = 0;
    at(0x80, 0x100);
    ck("no fetch with BPU of zero", !top->display_window);

    // ---- BPL1DAT IS FETCHED LAST ---------------------------------------------
    printf("\nthe planes are fetched with plane 1 LAST\n");
    reset_chip();
    wr(A_DIWSTRT, 0x2C81);
    wr(A_DIWSTOP, 0xF4C1);
    wr(A_DDFSTRT, 0x0038);
    wr(A_DDFSTOP, 0x00D0);
    for (int p = 0; p < 6; p++) set_bpl_ptr(p, 0x1000 + 0x100 * p);
    top->bpu = 3;                        // three bitplanes
    at(0x80, 0x80);
    end_line();                          // sets up the plane sequence
    at(0x80, 0x80);
    settle();
    fetches.clear();
    for (int i = 0; i < 6; i++) slot();
    ck("six slots gave six fetches", fetches.size() == 6);
    if (fetches.size() >= 3) {
        // With three planes the order is 2, 1, 0 (plane 3, 2, 1).
        ckx("the first fetch is the highest plane", fetches[0].first, 2);
        ckx("then the next one down", fetches[1].first, 1);
        ckx("and plane 1 is fetched last", fetches[2].first, 0);
    } else fails += 3;
    if (fetches.size() >= 6) {
        ckx("then it starts again at the top", fetches[3].first, 2);
    } else fails++;

    // Each plane fetches from its own pointer, and each advances.
    if (fetches.size() >= 6) {
        ckx("plane 3 read from its own pointer", (int)fetches[0].second,
            0x1200);
        ckx("plane 2 from its own", (int)fetches[1].second, 0x1100);
        ckx("plane 1 from its own", (int)fetches[2].second, 0x1000);
        ckx("and plane 3's pointer advanced by one word",
            (int)fetches[3].second, 0x1201);
    } else fails += 4;

    // ---- the modulos ----------------------------------------------------------
    printf("\nthe modulos, odd planes and even planes\n");
    reset_chip();
    wr(A_DIWSTRT, 0x2C81);
    wr(A_DIWSTOP, 0xF4C1);
    wr(A_DDFSTRT, 0x0038);
    wr(A_DDFSTOP, 0x00D0);
    set_bpl_ptr(0, 0x2000);              // plane 1, odd  -> BPL1MOD
    set_bpl_ptr(1, 0x3000);              // plane 2, even -> BPL2MOD
    wr(A_BPL1MOD, 0x0010);               // +8 words
    wr(A_BPL2MOD, 0x0020);               // +16 words
    top->bpu = 2;
    // Set the plane sequence up from OUTSIDE the vertical window, so
    // this line end does not itself apply a modulo. Doing it inside
    // added one before the first fetch had even happened, which is
    // correct behaviour and made the expected values below look wrong.
    at(0x20, 0x80);
    end_line();
    at(0x80, 0x80);
    settle();
    fetches.clear();
    for (int i = 0; i < 2; i++) slot();  // one word from each plane
    at(0x80, 0x1C0);                     // past the fetch window
    end_line();                          // end of a displayed line
    at(0x80, 0x80);
    settle();
    fetches.clear();
    for (int i = 0; i < 2; i++) slot();
    if (fetches.size() >= 2) {
        // Plane 2 is fetched first. It read 0x3000, advanced to 0x3001,
        // then took BPL2MOD's +16 words.
        ckx("plane 2 took BPL2MOD", (int)fetches[0].second, 0x3001 + 16);
        ckx("and plane 1 took BPL1MOD", (int)fetches[1].second, 0x2001 + 8);
    } else fails += 2;

    // A modulo is in BYTES and a pointer is a WORD address, so the step
    // is half of it.
    reset_chip();
    wr(A_DIWSTRT, 0x2C81); wr(A_DIWSTOP, 0xF4C1);
    wr(A_DDFSTRT, 0x0038); wr(A_DDFSTOP, 0x00D0);
    set_bpl_ptr(0, 0x4000);
    wr(A_BPL1MOD, 0x0064);               // 100 bytes = 50 words
    top->bpu = 1;
    at(0x20, 0x80); end_line(); at(0x80, 0x80); settle();
    fetches.clear(); slot();
    at(0x80, 0x1C0); end_line(); at(0x80, 0x80); settle();
    fetches.clear(); slot();
    if (!fetches.empty())
        ckx("a modulo of 100 bytes advances the pointer 50 words",
            (int)fetches[0].second, 0x4001 + 50);
    else fails++;

    // No modulo outside the display window: a line that was not
    // displayed does not advance the pointers.
    reset_chip();
    wr(A_DIWSTRT, 0x2C81); wr(A_DIWSTOP, 0xF4C1);
    wr(A_DDFSTRT, 0x0038); wr(A_DDFSTOP, 0x00D0);
    set_bpl_ptr(0, 0x5000);
    wr(A_BPL1MOD, 0x0010);
    top->bpu = 1;
    at(0x20, 0x80);                      // ABOVE the display window
    end_line();
    at(0x80, 0x80);                      // now inside it
    end_line();
    at(0x80, 0x80);
    settle();
    fetches.clear(); slot();
    if (!fetches.empty())
        ckx("a line outside the window did not apply a modulo",
            (int)fetches[0].second, 0x5000 + 8);
    else fails++;

    printf("\nreset\n");
    reset_chip();
    ck("no fetch requested after reset", !top->dma_req);
    // With DIWSTRT and DIWSTOP both zero the +256 rule makes the stop
    // $100, so the window is lines 0..255 and columns 0..255 -- which is
    // exactly what those register values mean, not a bug. Kickstart
    // programmes them before enabling bitplane DMA.
    at(0, 0);
    ck("the window those register values describe is active",
       top->diw_active);
    at(0x100, 0x100);
    ck("and it ends at 256 on both axes", !top->diw_active);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
