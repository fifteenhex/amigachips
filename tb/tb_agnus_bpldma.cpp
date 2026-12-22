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

// The slot allocator's part (agnus_dma.sv): a lores fetch unit's slots
// belong to planes 8, 4, 6, 2, 7, 3, 5, 1, and a plane that is not
// enabled leaves its slot free. slot() grants the next enabled plane's
// slot, so the planes come in the order the allocator hands them out.
static const int unit_seq[8] = { 8, 4, 6, 2, 7, 3, 5, 1 };
static int seq_i;

static int next_slot_plane() {
    for (int n = 0; n < 8; n++) {
        int p = unit_seq[seq_i];
        seq_i = (seq_i + 1) & 7;
        if (p <= top->bpu) return p - 1;
    }
    return 0;
}

// Grant one slot if the block is asking.
static void slot() {
    if (top->dma_req) {
        top->slot_plane = next_slot_plane();
        top->dma_grant = 1;
        top->eval();
        fetches.push_back({top->fetch_plane, top->dma_addr});
        top->dma_ack = 1;
    }
    clk1();
    top->dma_ack = 0; top->dma_grant = 0; top->eval();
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
    seq_i = 0;
}

static void reset_chip() {
    top->rst = 1; top->we = 0; top->addr = 0; top->din = 0;
    top->hpos = 0; top->vpos = 0; top->line_end = 0; top->bpu = 0;
    top->dma_ack = 0; top->dma_grant = 0; top->slot_plane = 0; seq_i = 0;
    top->hard_disable = 0;              // BEAMCON0 HARDDIS: the limits apply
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

    // Horizontally, diw_active needs both axes -- AND THE TWO WINDOWS
    // ARE IN DIFFERENT UNITS, which is the thing to keep straight here:
    // the beam counter and DDFSTRT/DDFSTOP are in COLOUR CLOCKS,
    // DIWSTRT/DIWSTOP are in LORES PIXELS, and there are two lores
    // pixels to a colour clock. See the note in agnus_bpldma.sv.
    //
    // So the standard window, $81..$1C1 = 129..449 lores pixels, is
    // colour clocks 64.5 to 224.5. A whole colour clock is sent as in
    // the window if either of its pixels is -- 64 to 224 inclusive --
    // and Denise resolves the pixel with her own copy of the registers.
    at(0x80, 0x3F);                      // lores 126, 127
    ck("inside vertically but left of the window is not active",
       !top->diw_active);
    at(0x80, 0x40);                      // lores 128, 129: 129 is in
    ck("the clock holding the first pixel is", top->diw_active);
    at(0x80, 0x41);                      // lores 130
    ck("and the next", top->diw_active);
    at(0x80, 0xE0);                      // lores 448, just inside $1C1
    ck("and still inside near the right edge", top->diw_active);
    at(0x80, 0xE1);                      // lores 450
    ck("and past the stop it is not", !top->diw_active);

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

    // THE MODULO IS PAID WHEN THE FETCH IS DONE, AND ONLY IF THERE WAS ONE
    // (WinUAE, minimig). A line inside the window with no fetch -- bitplane
    // DMA off, here simply no slot -- leaves the pointer alone; and a
    // pointer the copper reloads after the window has closed (WAIT $xxE1,
    // MOVE BPLxPT, the usual split) is not given the modulo on top.
    printf("\nthe modulo is paid at the end of the fetch, if there was one\n");
    reset_chip();
    wr(A_DIWSTRT, 0x2C81); wr(A_DIWSTOP, 0xF4C1);
    wr(A_DDFSTRT, 0x0038); wr(A_DDFSTOP, 0x00D0);
    set_bpl_ptr(0, 0x5000);
    wr(A_BPL1MOD, 0x0010);
    top->bpu = 1;
    at(0x80, 0x80); settle();
    end_line();                          // a displayed line, nothing fetched
    at(0x81, 0x80); settle();
    fetches.clear(); slot();
    if (!fetches.empty())
        ckx("a displayed line with no fetch pays no modulo", (int)fetches[0].second, 0x5000);
    else fails++;
    // ...that word was fetched on line $81; now past the window and a
    // copper reload of the pointer, then the line ends.
    at(0x81, 0xE1); clk1(); clk1();
    set_bpl_ptr(0, 0x6000);
    end_line();
    at(0x82, 0x80); settle();
    fetches.clear(); slot();
    if (!fetches.empty())
        ckx("a pointer reloaded after the fetch is not given the modulo",
            (int)fetches[0].second, 0x6000);
    else fails++;

    // ---- the data fetch window ----------------------------------------------
    printf("\nthe data fetch window is not the display window\n");
    reset_chip();
    wr(A_DIWSTRT, 0x2C81);
    wr(A_DIWSTOP, 0xF4C1);
    wr(A_DDFSTRT, 0x0038);
    wr(A_DDFSTOP, 0x00D0);
    top->bpu = 1;
    // The fetch window opens before the display window: DDFSTRT $38 is
    // colour clock 56, which is lores pixel 112 -- seventeen pixels
    // before the display window opens at 129. That seventeen is the
    // lead the shifters need, and it is where the rule every Amiga
    // programming book gives comes from: DDFSTRT = (DIWSTRT - 17) / 2.
    at(0x80, 0x38);                      // DDFSTRT, in colour clocks
    ck("the fetch window has opened", top->display_window);
    ck("while the display window has not", !top->diw_active);
    at(0x80, 0x37);
    ck("and just before it, nothing is fetched", !top->display_window);
    at(0x80, 0xD0);                      // DDFSTOP
    ck("the fetch window is still open at DDFSTOP", top->display_window);
    /*
     * AND TO THE END OF THAT GROUP. DDFSTOP names the group the fetch
     * ends IN: a word period is eight colour clocks and every plane
     * takes a slot in each, so a window that shut on DDFSTOP itself
     * would give the first plane its last word and leave the others
     * short. The published arithmetic for a 320-pixel screen --
     * ($D0 - $38) / 8 + 1 = 20 words a plane -- is the count that
     * needs the group to finish.
     */
    at(0x80, 0xD7);
    ck("and to the end of that group", top->display_window);
    at(0x80, 0xD8);
    ck("and shut after it", !top->display_window);
    // ...and the width of it is what makes a standard display: $38 to
    // $D0 is 152 colour clocks, and a lores word is 8 of them, so
    // twenty words a plane -- 320 lores pixels, the display window's
    // own width.
    ckx("the fetch window is 152 colour clocks wide", 0xD0 - 0x38, 152);
    ckx("which is twenty lores words", (0xD0 - 0x38) / 8 + 1, 20);

    // ---- THE HARDWARE LIMITS, and HARDDIS ------------------------------------
    //
    // The fetch window has hardware stops as well as the software ones,
    // $18 to $D8 in colour clocks: a fetch cannot begin before $18 and
    // cannot continue past $D8 whatever DDFSTRT and DDFSTOP say. They
    // are why a program that sets DDFSTRT to zero gets a display that
    // starts at $18 anyway, and they protect the slots to the left of
    // $18, which belong to refresh, the disk, the audio and the
    // sprites.
    //
    // BEAMCON0's HARDDIS removes them -- and so does either
    // programmable enable, which agnus_beam.sv resolves before handing
    // the answer down. An OCS part has no BEAMCON0, so this input is
    // tied off there and the limits always apply.
    printf("\nthe hardware limits of the fetch window, $18 to $D8\n");
    reset_chip();
    wr(A_DIWSTRT, 0x2C81);
    wr(A_DIWSTOP, 0xF4C1);
    wr(A_DDFSTRT, 0x0000);               // ask for the whole line
    wr(A_DDFSTOP, 0x00FF);
    top->bpu = 1;
    at(0x80, 0x10);
    ck("before $18 nothing is fetched, whatever DDFSTRT says",
       !top->display_window);
    at(0x80, 0x17);
    ck("nor one clock before it", !top->display_window);
    at(0x80, 0x18);
    ck("at $18 the fetch window is open", top->display_window);
    at(0x80, 0xD7);
    ck("and still open one clock before $D8", top->display_window);
    /*
     * AND AT $D8 ITSELF, because $D8 is a DDFSTOP a real machine
     * uses: it is the standard value for a 640-pixel hires screen,
     * and that screen fetches ($D8 - $38) / 4 + 1 = 41 words a plane.
     * A limit that shut ON $D8 would lose that last group -- forty
     * words, and a picture that slides a word sideways on every line
     * down the screen, which is exactly what Workbench did when this
     * chip was first asked to fetch for an emulator.
     *
     * The limit ends where the GROUP does, as DDFSTOP's own does.
     */
    at(0x80, 0xD8);
    ck("at $D8 it is open, because $D8 is a DDFSTOP a machine uses",
       top->display_window);
    at(0x80, 0xDF);
    ck("and to the end of that group", top->display_window);
    at(0x80, 0xE0);
    ck("and shut after it", !top->display_window);

    /*
     * A DDFSTOP IN THE MIDDLE OF A BLOCK: THE BLOCK FINISHES AND ONE MORE
     * RUNS. Fetch blocks are eight colour clocks for a 16-bit fetch,
     * counted from DDFSTRT, and the last is the first block starting at or
     * after DDFSTOP (WinUAE's sequencer, custom.cpp: ddf_stopping 1 at the
     * DDFSTOP match, 2 at the end of that block, off at the end of the
     * next). With DDFSTRT $38 and DDFSTOP $C4 the block holding $C4 is
     * $C0..$C7 and the last is $C8..$CF, in lores and hires alike. The
     * published "(DDFSTOP - DDFSTRT) / 8 + 1" (lores) and "/ 4 + 2"
     * (hires) are this rule for an aligned DDFSTOP; applied to an
     * unaligned one they gave a hires word too few, and the Team 17 boot
     * menus ($38..$CC, an 80-byte row) were sheared.
     */
    wr(A_DDFSTRT, 0x0038);
    wr(A_DDFSTOP, 0x00C4);
    top->hires = 1; top->eval();
    at(0x80, 0xC4);
    ck("hires: the window is open at DDFSTOP", top->display_window);
    at(0x80, 0xC7);
    ck("and to the end of that block", top->display_window);
    at(0x80, 0xCF);
    ck("and through the block after it", top->display_window);
    at(0x80, 0xD0);
    ck("and no further", !top->display_window);
    top->hires = 0; top->eval();
    at(0x80, 0xCF);
    ck("lores the same: through the block after DDFSTOP's", top->display_window);
    at(0x80, 0xD0);
    ck("and no further", !top->display_window);
    // an ALIGNED DDFSTOP is the last block itself: lores $38..$D0 is the
    // standard twenty words
    wr(A_DDFSTOP, 0x00D0);
    at(0x80, 0xD7);
    ck("an aligned DDFSTOP ($D0): its own block is the last", top->display_window);
    at(0x80, 0xD8);
    ck("and the window shuts after it", !top->display_window);
    wr(A_DDFSTOP, 0x00C4);

    /* ...and back to the whole line, for the limits that follow. */
    wr(A_DDFSTRT, 0x0000);
    wr(A_DDFSTOP, 0x00FF);

    top->hard_disable = 1; top->eval();
    at(0x80, 0x10);
    ck("HARDDIS: the fetch starts where DDFSTRT says", top->display_window);
    at(0x80, 0xD8);
    ck("...and runs past the hard stop", top->display_window);
    at(0x80, 0xF0);
    ck("...to DDFSTOP", top->display_window);
    // The SOFTWARE window still applies with HARDDIS set: the bit
    // removes the hardware limits, not the registers.
    wr(A_DDFSTRT, 0x0040);
    at(0x80, 0x30);
    ck("but DDFSTRT is still obeyed", !top->display_window);
    at(0x80, 0x40);
    ck("and the fetch starts there", top->display_window);
    top->hard_disable = 0; top->eval();
    // ...and back to the standard window for what follows.
    wr(A_DDFSTRT, 0x0038);
    wr(A_DDFSTOP, 0x00D0);

    /*
     * WHAT AGA CHANGED IS AGA'S ONLY. A real A4000 showed super-hires
     * not clamped at $D8 and a DDFSTOP no line reaches carrying the fetch
     * into the next line from $18 (tb_agnus_bpldma_aga). Neither was
     * measured on OCS or ECS, and this build -- six planes -- keeps the
     * limits as they were: SHRES does not open the stop, and a line
     * after one that never reached DDFSTOP opens at DDFSTRT.
     */
    printf("\nwithout AGA: no SHRES opening, no carried DDF\n");
    wr(A_DDFSTRT, 0x0038);
    wr(A_DDFSTOP, 0x00E0);
    top->shres = 1; top->eval();
    at(0x80, 0xDF);
    ck("shres: open to the end of the $D8 unit", top->display_window);
    at(0x80, 0xE0);
    ck("shres: shut after it, DDFSTOP $E0 or not", !top->display_window);
    top->shres = 0; top->eval();
    wr(A_DDFSTOP, 0x00E8);
    for (int h = 0; h <= 0xE2; h++) { at(0x7F, h); clk1(); }
    end_line();
    at(0x80, 0x18);
    ck("DDFSTOP $E8: the next line does not open at $18",
       !top->display_window);
    at(0x80, 0x38);
    ck("...but at DDFSTRT", top->display_window);
    wr(A_DDFSTRT, 0x0038);
    wr(A_DDFSTOP, 0x00D0);

    // Outside the vertical window nothing is fetched at all.
    at(0x20, 0x100);
    ck("no fetch outside the vertical display window",
       !top->display_window);

    // With no bitplanes there is nothing to fetch -- tested INSIDE both
    // windows and inside the hardware limits, so that the answer can
    // only be about BPU. At a position outside any of them it would be
    // zero whatever BPU said, which is a test that passes for the wrong
    // reason.
    top->bpu = 0;
    at(0x80, 0x80);
    ck("no fetch with BPU of zero", !top->display_window);
    top->bpu = 1;
    at(0x80, 0x80);
    ck("and one with a plane, at the same position", top->display_window);

    // ---- THE SLOT'S PLANE IS FETCHED -----------------------------------------
    //
    // Which plane a slot fetches is the allocator's (agnus_dma.sv); the
    // engine fetches it from that plane's pointer and says which it was.
    // With three planes the lores slots that are used belong to planes
    // 2, 3 and 1 in that order -- BPL1 last in every unit.
    printf("\nthe plane fetched is the slot's, BPL1 last\n");
    reset_chip();
    wr(A_DIWSTRT, 0x2C81);
    wr(A_DIWSTOP, 0xF4C1);
    wr(A_DDFSTRT, 0x0038);
    wr(A_DDFSTOP, 0x00D0);
    for (int p = 0; p < 6; p++) set_bpl_ptr(p, 0x1000 + 0x100 * p);
    top->bpu = 3;                        // three bitplanes
    at(0x80, 0x80);
    end_line();
    at(0x80, 0x80);
    settle();
    fetches.clear();
    for (int i = 0; i < 6; i++) slot();
    ck("six slots gave six fetches", fetches.size() == 6);
    if (fetches.size() >= 3) {
        ckx("the first slot of three planes is plane 2's", fetches[0].first, 1);
        ckx("then plane 3's", fetches[1].first, 2);
        ckx("and plane 1 is fetched last", fetches[2].first, 0);
    } else fails += 3;
    if (fetches.size() >= 6) {
        ckx("then the next unit starts with plane 2 again", fetches[3].first, 1);
    } else fails++;

    // Each plane fetches from its own pointer, and each advances.
    if (fetches.size() >= 6) {
        ckx("plane 2 read from its own pointer", (int)fetches[0].second,
            0x1100);
        ckx("plane 3 from its own", (int)fetches[1].second, 0x1200);
        ckx("plane 1 from its own", (int)fetches[2].second, 0x1000);
        ckx("and plane 2's pointer advanced by one word",
            (int)fetches[3].second, 0x1101);
    } else fails += 4;

    // THE PLANE IS THE GRANT'S, held until the memory answers: on a
    // memory that answers a clock later the beam has moved on and the
    // allocator is offering the next slot's plane by then.
    printf("\nthe plane is held from the grant to the data\n");
    reset_chip();
    wr(A_DIWSTRT, 0x2C81); wr(A_DIWSTOP, 0xF4C1);
    wr(A_DDFSTRT, 0x0038); wr(A_DDFSTOP, 0x00D0);
    for (int p = 0; p < 6; p++) set_bpl_ptr(p, 0x1000 + 0x100 * p);
    top->bpu = 3;
    at(0x80, 0x80); end_line(); at(0x80, 0x80); settle();
    top->slot_plane = 2; top->dma_grant = 1; top->eval();
    ckx("at the grant the address is the slot's plane's", (int)top->dma_addr, 0x1200);
    clk1();
    top->dma_grant = 0; top->slot_plane = 0; top->eval();
    ckx("a clock later, the slot offered has changed and the plane has not",
        top->fetch_plane, 2);
    ckx("nor the address", (int)top->dma_addr, 0x1200);
    top->dma_ack = 1; clk1(); top->dma_ack = 0; top->eval();
    top->slot_plane = 2; top->dma_grant = 1; top->eval();
    ckx("and the acknowledgement advanced that plane's pointer", (int)top->dma_addr, 0x1201);
    top->dma_grant = 0; top->eval();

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
    // displayed does not advance the pointers. (A displayed line pays
    // it once its fetch is done: one word fetched here, then 8 words.)
    reset_chip();
    wr(A_DIWSTRT, 0x2C81); wr(A_DIWSTOP, 0xF4C1);
    wr(A_DDFSTRT, 0x0038); wr(A_DDFSTOP, 0x00D0);
    set_bpl_ptr(0, 0x5000);
    wr(A_BPL1MOD, 0x0010);
    top->bpu = 1;
    at(0x20, 0x80);                      // ABOVE the display window
    end_line();
    at(0x80, 0x80);                      // now inside it
    fetches.clear(); slot();             // one word
    end_line();
    at(0x80, 0x80);
    settle();
    fetches.clear(); slot();
    if (!fetches.empty())
        ckx("a line outside the window did not apply a modulo",
            (int)fetches[0].second, 0x5000 + 1 + 8);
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
