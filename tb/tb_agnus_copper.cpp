// tb_agnus_copper.cpp - the copper.
//
//     make check-agnus_copper
//
// WHY THIS EXISTS
//
// The copper is three instructions and almost all of its behaviour is in
// the corners:
//
//   * CDANG. The copper may normally write only $080 and up; with CDANG
//     an OCS Agnus may also write $040..$07E, and NEVER below $040 (ECS
//     and AGA: everything, tb_agnus_copper_ecs.cpp). A MOVE it may not
//     make HALTS the copper until COPJMP or vertical blank. That is what
//     stops a stray copper list reprogramming the DMA controller or the
//     interrupt mask, so a core that ignores it will happily run a list
//     that bricks the machine -- and will look more permissive, not
//     broken.
//   * BFD, bit 15 of a WAIT's second word, means "blitter finished
//     DISABLE": with it CLEAR the wait also requires the blitter to be
//     idle. The sense is the opposite of what the name suggests and is a
//     classic source of copper lists that hang.
//   * SKIP skips only if the beam has ALREADY passed, and what it skips
//     is a whole two-word instruction, not one word.
//   * the vertical blank restarts the list from COP1LC, which is why a
//     copper list runs every frame without being told to.
//
// The testbench is a small chip-RAM model that answers the copper's
// fetches, so the lists below are written as real copper lists.
#include "Vagnus_copper.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>
#include <vector>

static Vagnus_copper *top;
static int fails;

enum { A_COP1LCH = 0x080 >> 1, A_COP1LCL = 0x082 >> 1,
       A_COP2LCH = 0x084 >> 1, A_COP2LCL = 0x086 >> 1,
       A_COPJMP1 = 0x088 >> 1, A_COPJMP2 = 0x08A >> 1,
       A_COPCON  = 0x02E >> 1 };

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckx(const char *w, int got, int want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %04x want %04x\n", w, got, want); fails++; }
}

// A little chip RAM, word addressed.
static uint16_t ram[4096];
// What the copper wrote, in order.
static std::vector<std::pair<int, uint16_t>> writes;

static int grants;       // slots granted, for timing checks
static void service_dma() {
    if (top->dma_req && !top->dma_ack) {
        top->dma_data = ram[top->dma_addr & 0xFFF];
        top->dma_ack = 1;
        grants++;
    } else {
        top->dma_ack = 0;
    }
}

// dma_req is a level that drops as soon as the slot is granted, so a
// check after the grant sees nothing. This latches that a fetch was
// asked for at all.
static bool seen_dma_req;

static void clk1() {
    service_dma();
    top->eval();
    if (top->dma_req) seen_dma_req = true;
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
    if (top->cop_we) writes.push_back({top->cop_addr, top->cop_data});
    if (top->dma_req) seen_dma_req = true;
    top->dma_ack = 0; top->eval();
}
static void run(int n) { for (int i = 0; i < n; i++) clk1(); }

static void wr(int a, uint16_t v) {
    top->addr = a; top->we = 1; top->din = v;
    clk1();
    top->we = 0; top->addr = 0; top->eval();
}

static void set_beam(int v, int h) {
    top->vpos = v; top->hpos = h; top->eval();
}

static void reset_chip() {
    top->rst = 1; top->we = 0; top->addr = 0; top->din = 0;
    top->dma_ena = 1; top->vpos = 0; top->hpos = 0;
    top->blitter_busy = 0; top->vblank_start = 0;
    top->dma_data = 0; top->dma_ack = 0;
    writes.clear();
    seen_dma_req = false;
    clk1(); clk1();
    top->rst = 0; clk1();
}

// Build instruction words.
static uint16_t MOVE1(int reg_byte) { return (uint16_t)(reg_byte & 0x1FE); }
static uint16_t WAIT1(int v, int h)  { return (uint16_t)((v << 8) | (h << 1) | 1); }
static uint16_t WAIT2(int vm, int hm, bool bfd) {
    return (uint16_t)((bfd ? 0x8000 : 0) | (vm << 8) | (hm << 1));
}
static uint16_t SKIP2(int vm, int hm, bool bfd) {
    return (uint16_t)(WAIT2(vm, hm, bfd) | 1);
}

// Load a list at word address 0 and start it.
static void load_list(const std::vector<uint16_t> &l) {
    for (size_t i = 0; i < l.size(); i++) ram[i] = l[i];
    wr(A_COP1LCH, 0x0000);
    wr(A_COP1LCL, 0x0000);
    writes.clear();
    wr(A_COPJMP1, 0x0000);
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vagnus_copper;
    reset_chip();

    printf("MOVE\n");
    reset_chip();
    wr(A_COPCON, 0x0002);               // CDANG, so $040+ is allowed too
    load_list({MOVE1(0x180), 0x0F0,     // COLOR00 = $0F0
               MOVE1(0x182), 0xF00,     // COLOR01 = $F00
               WAIT1(255, 0x7F), WAIT2(0x7F, 0x7F, true)});   // park
    run(60);
    ck("two MOVEs were performed", writes.size() >= 2);
    if (writes.size() >= 2) {
        ckx("the first wrote COLOR00", writes[0].first, 0x180 >> 1);
        ckx("with the right value", writes[0].second, 0x0F0);
        ckx("the second wrote COLOR01", writes[1].first, 0x182 >> 1);
        ckx("with its value", writes[1].second, 0xF00);
    } else fails += 4;

    printf("\nCDANG\n");
    //
    // Without CDANG the copper may only write $080 and up.
    reset_chip();
    wr(A_COPCON, 0x0000);               // CDANG clear
    // $096 is DMACON, and it is ABOVE $080 -- so the copper may write
    // it, which is how a list turns bitplane DMA on and off mid-screen.
    load_list({MOVE1(0x180), 0x111,     // allowed
               MOVE1(0x096), 0x8100,    // allowed
               MOVE1(0x040), 0x222,     // BLTCON0 -- needs CDANG
               MOVE1(0x182), 0x555,     // after an illegal move: never
               WAIT1(255, 0x7F), WAIT2(0x7F, 0x7F, true)});
    run(80);
    auto wrote = [](int reg) {
        for (auto &w : writes) if (w.first == (reg >> 1)) return true;
        return false;
    };
    ck("a write to $180 is allowed", wrote(0x180));
    ck("and DMACON at $096", wrote(0x096));
    ck("a write to $040 is refused without CDANG", !wrote(0x040));
    // AN ILLEGAL MOVE HALTS THE COPPER (minimig: "the copper must halt
    // until the next strobe or vertical blank"). Skipping the move and
    // carrying on is what let a list pointing at garbage set ERSY and
    // freeze the beam (Zool 2 AGA).
    ck("and the copper halts there: the next MOVE never happens",
       !wrote(0x182));
    ck("asking for no more slots", !top->dma_req);

    // Halted, it stays halted -- until COPJMP1, which starts the list
    // again from the top.
    writes.clear();
    run(80);
    ck("still halted 80 clocks later", writes.empty());
    wr(A_COPJMP1, 0x0000);
    run(80);
    ck("COPJMP1 restarts a halted copper", wrote(0x180));
    ck("which halts again at the same move", !wrote(0x182));

    // ...and the start of vertical blank restarts it too.
    writes.clear();
    top->vblank_start = 1; clk1(); top->vblank_start = 0;
    run(80);
    ck("vertical blank restarts a halted copper", wrote(0x180));

    // With CDANG an OCS Agnus may write $040 and up, and $02A (VPOS)
    // is still refused -- and halts.
    reset_chip();
    wr(A_COPCON, 0x0002);               // CDANG set
    load_list({MOVE1(0x040), 0x222,
               MOVE1(0x02A), 0x333,
               MOVE1(0x180), 0x444,
               WAIT1(255, 0x7F), WAIT2(0x7F, 0x7F, true)});
    run(80);
    ck("with CDANG, $040 is allowed", wrote(0x040));
    ck("but on OCS $02A is still refused", !wrote(0x02A));
    ck("and halts the copper", !wrote(0x180));

    // A FINISHED WAIT COSTS A SLOT. The copper wakes in its next slot
    // and only then fetches, so from the beam arriving to the next
    // MOVE's write is three grants -- wake, first word, second word --
    // not two. It is what makes WAIT $FFDF / WAIT $2C01 compare the
    // second WAIT on line 256 (Super Stardust's screen bottom).
    printf("\na finished WAIT costs a slot\n");
    reset_chip();
    set_beam(5, 0);
    load_list({WAIT1(10, 0), WAIT2(0x7F, 0x7F, true), MOVE1(0x180), 0x123,
               WAIT1(255, 0x7F), WAIT2(0x7F, 0x7F, true)});
    run(40);
    grants = 0;
    set_beam(10, 0);
    for (int i = 0; i < 60 && writes.empty(); i++) clk1();
    ck("the MOVE after the WAIT happens", !writes.empty());
    ckx("three grants from the beam arriving to the MOVE's write", grants, 3);

    printf("\nWAIT\n");
    reset_chip();
    wr(A_COPCON, 0x0002);
    set_beam(0, 0);
    // Wait for line 100, then write.
    load_list({WAIT1(100, 0), WAIT2(0x7F, 0x7F, true),
               MOVE1(0x180), 0xABC,
               WAIT1(255, 0x7F), WAIT2(0x7F, 0x7F, true)});
    run(40);
    ck("nothing is written while the wait is unsatisfied", writes.empty());
    set_beam(99, 0x40);
    run(20);
    ck("still nothing one line early", writes.empty());
    set_beam(100, 0);
    run(30);
    ck("the MOVE happens once the beam arrives", !writes.empty());
    if (!writes.empty()) ckx("and it is the right write", writes[0].second, 0xABC);

    // The horizontal part of the position matters too.
    reset_chip();
    wr(A_COPCON, 0x0002);
    set_beam(50, 0);
    load_list({WAIT1(50, 0x20), WAIT2(0x7F, 0x7F, true),
               MOVE1(0x180), 0xDEF,
               WAIT1(255, 0x7F), WAIT2(0x7F, 0x7F, true)});
    run(40);
    ck("on the right line but early in it, the wait holds", writes.empty());
    set_beam(50, 0x20 << 1);
    run(30);
    ck("and releases at the horizontal position", !writes.empty());

    // A masked-out position bit is ignored.
    reset_chip();
    wr(A_COPCON, 0x0002);
    set_beam(50, 0);
    // Wait for line 50 but mask the horizontal comparison off entirely.
    load_list({WAIT1(50, 0x7F), WAIT2(0x7F, 0x00, true),
               MOVE1(0x180), 0x123,
               WAIT1(255, 0x7F), WAIT2(0x7F, 0x7F, true)});
    run(40);
    ck("a fully masked horizontal position does not hold the wait",
       !writes.empty());

    // A WAIT ON A LINE ABOVE 127. The vertical mask's top bit is forced
    // to 1, so the whole vertical byte is compared. Without that forcing
    // the comparison would ignore vpos bit 7, and a wait for line 200
    // issued at line 100 would release at once -- 100 & $7F is 100,
    // 200 & $7F is 72, and 100 is already past 72.
    reset_chip();
    wr(A_COPCON, 0x0002);
    set_beam(100, 0);
    load_list({WAIT1(200, 0), WAIT2(0x7F, 0x7F, true),
               MOVE1(0x180), 0x321,
               WAIT1(255, 0x7F), WAIT2(0x7F, 0x7F, true)});
    run(40);
    ck("a wait for line 200 does not release at line 100", writes.empty());
    set_beam(200, 0);
    run(30);
    ck("and does release at line 200", !writes.empty());

    printf("\nBFD: the blitter-finished wait\n");
    reset_chip();
    wr(A_COPCON, 0x0002);
    set_beam(200, 0x40);
    top->blitter_busy = 1;
    // BFD CLEAR means "also wait for the blitter".
    load_list({WAIT1(10, 0), WAIT2(0x7F, 0x7F, false),
               MOVE1(0x180), 0x456,
               WAIT1(255, 0x7F), WAIT2(0x7F, 0x7F, true)});
    run(40);
    ck("with BFD clear the wait also waits for the blitter",
       writes.empty());
    top->blitter_busy = 0;
    run(30);
    ck("and completes when the blitter finishes", !writes.empty());

    // With BFD SET the blitter is ignored.
    reset_chip();
    wr(A_COPCON, 0x0002);
    set_beam(200, 0x40);
    top->blitter_busy = 1;
    load_list({WAIT1(10, 0), WAIT2(0x7F, 0x7F, true),
               MOVE1(0x180), 0x789,
               WAIT1(255, 0x7F), WAIT2(0x7F, 0x7F, true)});
    run(40);
    ck("with BFD set a busy blitter does not hold the wait",
       !writes.empty());

    printf("\nSKIP\n");
    reset_chip();
    wr(A_COPCON, 0x0002);
    set_beam(200, 0x40);                // already past line 10
    load_list({WAIT1(10, 0), SKIP2(0x7F, 0x7F, true),
               MOVE1(0x180), 0x111,     // should be SKIPPED
               MOVE1(0x182), 0x222,     // should run
               WAIT1(255, 0x7F), WAIT2(0x7F, 0x7F, true)});
    run(60);
    bool saw_111 = false, saw_222 = false;
    for (auto &w : writes) {
        if (w.second == 0x111) saw_111 = true;
        if (w.second == 0x222) saw_222 = true;
    }
    ck("the instruction after a taken SKIP does not run", !saw_111);
    ck("and the one after that does", saw_222);

    // Not past yet: the skip is not taken.
    reset_chip();
    wr(A_COPCON, 0x0002);
    set_beam(5, 0);                     // before line 10
    load_list({WAIT1(10, 0), SKIP2(0x7F, 0x7F, true),
               MOVE1(0x180), 0x111,
               WAIT1(255, 0x7F), WAIT2(0x7F, 0x7F, true)});
    run(60);
    saw_111 = false;
    for (auto &w : writes) if (w.second == 0x111) saw_111 = true;
    ck("a SKIP whose position has not been reached does not skip",
       saw_111);

    printf("\nthe second list and the vertical blank\n");
    reset_chip();
    wr(A_COPCON, 0x0002);
    // List 1 at word 0, list 2 at word 16.
    ram[0] = MOVE1(0x180); ram[1] = 0xAAA;
    ram[2] = WAIT1(255, 0x7F); ram[3] = WAIT2(0x7F, 0x7F, true);
    ram[16] = MOVE1(0x182); ram[17] = 0xBBB;
    ram[18] = WAIT1(255, 0x7F); ram[19] = WAIT2(0x7F, 0x7F, true);
    wr(A_COP1LCH, 0x0000); wr(A_COP1LCL, 0x0000);
    wr(A_COP2LCH, 0x0000); wr(A_COP2LCL, 16 << 1);
    writes.clear();
    wr(A_COPJMP2, 0x0000);
    run(40);
    ck("COPJMP2 runs the second list", !writes.empty());
    if (!writes.empty()) ckx("which is list 2's MOVE", writes[0].second, 0xBBB);

    // The vertical blank restarts list 1 regardless.
    writes.clear();
    top->vblank_start = 1; clk1(); top->vblank_start = 0;
    run(40);
    ck("the vertical blank restarts from COP1LC", !writes.empty());
    if (!writes.empty()) ckx("which is list 1's MOVE", writes[0].second, 0xAAA);

    printf("\nDMACON COPEN\n");
    reset_chip();
    wr(A_COPCON, 0x0002);
    top->dma_ena = 0;
    load_list({MOVE1(0x180), 0x999,
               WAIT1(255, 0x7F), WAIT2(0x7F, 0x7F, true)});
    seen_dma_req = false;
    run(60);
    ck("with copper DMA off nothing is fetched", !seen_dma_req);
    ck("and nothing is written", writes.empty());
    top->dma_ena = 1;
    run(40);
    ck("enabling it lets the list run", !writes.empty());

    printf("\nreset\n");
    reset_chip();
    ck("no write immediately after reset", !top->cop_we);
    // With copper DMA ENABLED the copper starts fetching at once, which
    // is correct -- on a real machine DMACON is clear at reset, so it
    // does not. Check both.
    top->dma_ena = 0; clk1(); clk1();
    seen_dma_req = false;
    for (int i = 0; i < 8; i++) clk1();
    ck("with DMA off it asks for nothing", !seen_dma_req);
    top->dma_ena = 1;
    seen_dma_req = false;
    for (int i = 0; i < 8; i++) clk1();
    ck("with DMA on it begins fetching", seen_dma_req);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
