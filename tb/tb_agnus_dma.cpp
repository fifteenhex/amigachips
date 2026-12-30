// tb_agnus_dma.cpp - DMACON and the DMA time-slot allocator.
//
//     make check-agnus_dma
//
// WHY THIS EXISTS
//
// This is the arbiter for the whole machine's memory, and the thing it
// has to get right is an order quoted from the Hardware Reference
// Manual: disk, audio, display and sprite DMA share the highest
// priority, display outranks sprite, then the Copper, then the blitter,
// then the 68000 last. That order is why a wide display slows the CPU
// down and why a deep one costs you sprites.
//
// The counts are from the manual too -- 4 refresh, 3 disk, 4 audio, 16
// sprite, 80 bitplane cycles per line -- and this counts them.
//
// What it does NOT check is which colour clock each group sits on: the
// manual gives that only in Figure 6-9, which is an image, and published
// slot numbers differ between sources because they disagree about where
// the horizontal counter starts. The positions are parameters, and this
// testbench verifies the counts and the priority order, which are the
// documented parts.
#include "Vagnus_dma.h"
#include "verilated.h"
#include <vector>
#include <string>
#include <cstdio>
#include <cstring>
#include <cstdint>

static Vagnus_dma *top;
static int fails;

enum { A_DMACONR = 0x002 >> 1, A_DMACON = 0x096 >> 1 };
static const uint16_t SET = 0x8000;
// DMACON bits.
static const uint16_t BLTPRI = 0x0400, DMAEN = 0x0200, BPLEN = 0x0100,
                      COPEN = 0x0080, BLTEN = 0x0040, SPREN = 0x0020,
                      DSKEN = 0x0010, AUDEN = 0x000F;

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckint(const char *w, int got, int want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %d want %d\n", w, got, want); fails++; }
}

static void clk1(bool cck) {
    top->cck = cck; top->eval();
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
    top->cck = 0; top->eval();
}

static void wr(int a, uint16_t v) {
    top->addr = a; top->we = 1; top->din = v;
    clk1(false);
    top->we = 0; top->addr = 0; top->eval();
}
static uint16_t rd(int a) {
    top->addr = a; top->we = 0; top->eval();
    uint16_t v = top->dout;
    top->addr = 0; top->eval();
    return v;
}

static void reset_chip() {
    top->rst = 1; top->we = 0; top->addr = 0; top->din = 0; top->cck = 0;
    top->hpos = 0; top->display_window = 0;
    top->dsk_req = 0; top->aud_req = 0; top->spr_req = 0;
    top->bpl_req = 0; top->cop_req = 0; top->blt_req = 0; top->cpu_req = 0;
    // HOW MANY PLANES THE DISPLAY HAS, which is what decides how many
    // slots of each group the bitplanes take: four in lores fit in the
    // four odd slots of each eight (the fixed slots' parity) and cost
    // the copper and the CPU nothing, six spill onto two even ones and
    // halve it.
    top->bpu = 4; top->hires = 0; top->shres = 0;
    // ...AND HOW WIDE EACH FETCH IS, which stretches the group by the
    // same factor: a 64-bit fetch covers four word periods of screen
    // in one slot, so a plane needs a slot a quarter as often. One
    // word is what every OCS and ECS part does and what an AGA part
    // does until FMODE says otherwise.
    top->bpl_words = 1; top->bpl_start = 0;
    top->blt_busy = 0; top->blt_zero = 0; top->blt_want = 0;
    clk1(false); clk1(false);
    top->rst = 0; clk1(false);
}

// Evaluate the arbiter at one position with cck high.
static void at(int hpos) {
    top->hpos = hpos; top->cck = 1; top->eval();
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vagnus_dma;
    reset_chip();

    printf("DMACON\n");
    ckint("DMACON is clear after reset", rd(A_DMACONR) & 0x07FF, 0);
    wr(A_DMACON, SET | DMAEN | BPLEN);
    ckint("SET/CLR sets the bits given", rd(A_DMACONR) & 0x07FF,
          DMAEN | BPLEN);
    wr(A_DMACON, BPLEN);
    ckint("and clears them", rd(A_DMACONR) & 0x07FF, DMAEN);
    ck("bit 15 never reads back", (rd(A_DMACONR) & 0x8000) == 0);
    // DMACONR reports the blitter's status bits, which are not writable.
    top->blt_busy = 1; top->blt_zero = 1; top->eval();
    ckint("DMACONR reports BBUSY", (rd(A_DMACONR) >> 14) & 1, 1);
    ckint("and BZERO", (rd(A_DMACONR) >> 13) & 1, 1);
    wr(A_DMACON, SET | 0x6000);          // try to write them
    ckint("writing BBUSY and BZERO changes nothing",
          rd(A_DMACONR) & 0x07FF, DMAEN);
    top->blt_busy = 0; top->blt_zero = 0; top->eval();

    // ---- THE COUNTS -----------------------------------------------------
    //
    // Sweep a whole line with every channel requesting and count the
    // slots each one is granted. These five numbers are quoted from the
    // Hardware Reference Manual.
    printf("\nslots per line, against the manual's counts\n");
    reset_chip();
    wr(A_DMACON, SET | DMAEN | BPLEN | COPEN | BLTEN | SPREN | DSKEN | AUDEN);
    // A REALISTIC fetch window. The bitplane slots are wherever the
    // fetch window is, so holding it open across the whole line lets
    // the bitplanes take the sprite slots as well -- which is correct,
    // and is what a very wide display does. A normal DDFSTRT of $38
    // puts the window at colour clock 112, well past the sprites.
    // Driven per position below.
    top->display_window = 0;
    // The copper and blitter are NOT requesting here. With them asking
    // too they take every slot the fixed-slot devices leave -- which is
    // correct, and makes the CPU's share zero, so it would say nothing
    // about the per-line allocation.
    top->dsk_req = 1; top->aud_req = 0xF; top->spr_req = 0xFF;
    top->bpl_req = 1; top->cop_req = 0; top->blt_req = 0; top->cpu_req = 1;
    int n_ref = 0, n_dsk = 0, n_aud = 0, n_spr = 0, n_bpl = 0;
    int n_cop = 0, n_blt = 0, n_cpu = 0;
    for (int h = 0; h < 227; h++) {
        top->display_window = (h >= 54);
        at(h);
        if (top->refresh) n_ref++;
        if (top->dsk_ack) n_dsk++;
        if (top->aud_ack) n_aud++;
        if (top->spr_ack) n_spr++;
        if (top->bpl_ack) n_bpl++;
        if (top->cop_ack) n_cop++;
        if (top->blt_ack) n_blt++;
        if (top->cpu_ack) n_cpu++;
        clk1(true);
    }
    ckint("4 memory refresh cycles", n_ref, 4);
    ckint("3 disk DMA cycles", n_dsk, 3);
    ckint("4 audio DMA cycles, one per channel", n_aud, 4);
    ckint("16 sprite DMA cycles, two per sprite", n_spr, 16);
    printf("       bitplane %d, copper %d, blitter %d, CPU %d\n",
           n_bpl, n_cop, n_blt, n_cpu);
    // The manual's 80 bitplane cycles are for a normal display; here
    // display_window is held open from colour clock 54, so the
    // bitplanes get their slots of every unit from there on. What
    // bounds it to 80 in a real machine is DDFSTRT/DDFSTOP.
    /*
     * FOUR PLANES IN LORES TAKE THE FOUR ODD SLOTS of each group of
     * eight, and that is the whole of their appetite: one word per
     * plane per word period. A display that took every slot in
     * the fetch window would fetch four times the data it needs,
     * which is invisible until something counts the words.
     */
    ck("four lores planes take four slots of every eight", n_bpl > 50);
    // Four lores planes take the odd offsets of every group of eight
    // (planes 4, 2, 3, 1 at 1, 3, 5, 7), so the CPU keeps every other
    // slot of the window: the bitplanes take the 86 odd colour clocks
    // from 55 to 225, and 227 - (4 + 3 + 4 + 16 + 86) = 114 are left.
    ckint("and the 68000 gets every other slot", n_cpu, 114);

    /*
     * ONE PLANE TAKES ONE SLOT IN EIGHT, which is the count that
     * makes a line twenty words wide rather than seventy-six, and SIX
     * take six -- two of them even, which is what halves the CPU's
     * share. Both counts are the manual's, in text; where in the
     * group they sit is Figure 6-9's and is an open question.
     */
    for (int planes = 1; planes <= 6; planes++) {
        char what[80];
        int got = 0, cpu = 0;

        reset_chip();
        wr(A_DMACON, SET | DMAEN | BPLEN);
        top->bpu = planes;
        top->display_window = 1;
        top->bpl_req = 1; top->cpu_req = 1;
        /*
         * FOUR GROUPS OF EIGHT, past the fixed slots: refresh, the
         * disk, the audio and the sprites own the start of a line and
         * outrank a display, so a window that started at colour clock
         * zero would count their slots as missing bitplane ones. A
         * real DDFSTRT of $38 is colour clock 56, which is past them.
         */
        for (int h = 64; h < 96; h++) {
            at(h);
            if (top->bpl_ack) got++;
            if (top->cpu_ack) cpu++;
        }
        snprintf(what, sizeof(what),
                 "%d plane%s: %d slots in thirty-two colour clocks",
                 planes, planes == 1 ? "" : "s", planes * 4);
        ckint(what, got, planes * 4);
        if (planes == 4) {
            ckint("and with four, the CPU still has every other slot",
                  cpu, 16);
        }
        if (planes == 6) {
            ckint("with six, half as many", cpu, 8);
        }
        top->bpl_req = 0; top->cpu_req = 0;
    }
    top->bpu = 4;

    /*
     * ---- WHICH PLANE EACH SLOT FETCHES ----------------------------------
     *
     * Each plane has its own slot in a unit and a plane that is not
     * enabled leaves its slot free: lores 8, 4, 6, 2, 7, 3, 5, 1, hires
     * 4, 2, 3, 1 (the HRM's slot chart; WinUAE's cycle_sequences for the
     * AGA planes). BPL1 is the last slot whatever the plane count --
     * taking the first free slots instead put a one-plane screen
     * fourteen pixels left of its window.
     */
    printf("\nwhich plane each slot fetches\n");
    {
        auto order = [&](int planes, int hires, int words, int span, int shres = 0) {
            std::string o;
            reset_chip();
            wr(A_DMACON, SET | DMAEN | BPLEN);
            top->bpu = planes; top->hires = hires; top->shres = shres; top->bpl_words = words;
            top->bpl_start = 0; top->display_window = 1; top->bpl_req = 1;
            for (int h = 64; h < 64 + span; h++) {
                at(h);
                o += top->bpl_ack ? (char)('1' + top->bpl_slot_plane) : '-';
            }
            top->bpl_req = 0;
            return o;
        };
        std::string o;
        o = order(8, 0, 1, 8);
        printf("       lores, eight planes: %s\n", o.c_str());
        ck("lores: 8 4 6 2 7 3 5 1", o == "84627351");
        o = order(1, 0, 1, 8);
        ck("one lores plane: the last slot of the eight", o == "-------1");
        o = order(4, 0, 1, 8);
        ck("four lores planes: the odd offsets", o == "-4-2-3-1");
        o = order(6, 0, 1, 8);
        ck("six: and offsets 2 and 6", o == "-462-351");
        o = order(4, 1, 1, 4);
        ck("hires: 4 2 3 1", o == "4231");
        o = order(2, 1, 1, 4);
        ck("two hires planes: the last two of the four's slots", o == "-2-1");
        o = order(5, 1, 1, 4);
        ck("five hires planes on a 16-bit fetch fetch nothing", o == "----");
        o = order(3, 0, 2, 16);
        ck("lores 32-bit: the unit's first eight slots, the rest free",
           o == "---2-3-1--------");
        o = order(8, 1, 4, 16);
        ck("hires 64-bit, eight planes: the eight-plane order", o == "84627351--------");
        // super-hires: a 16-bit unit of two clocks with planes 2, 1; a
        // 32-bit one of four with 4, 2, 3, 1; a 64-bit one of eight
        o = order(2, 0, 1, 4, 1);
        ck("super-hires 16-bit: 2 1, every two clocks", o == "2121");
        o = order(1, 0, 1, 2, 1);
        ck("one super-hires plane: the second of the two", o == "-1");
        o = order(3, 0, 1, 2, 1);
        ck("three super-hires planes on a 16-bit fetch fetch nothing", o == "--");
        o = order(4, 0, 2, 8, 1);
        ck("super-hires 32-bit: 4 2 3 1, every four clocks", o == "42314231");
        o = order(8, 0, 4, 16, 1);
        ck("super-hires 64-bit: the eight-plane order, every eight clocks", o == "8462735184627351");
    }

    /*
     * ---- AND A WIDE FETCH IS A WIDE GROUP -------------------------------
     *
     * FMODE makes a bitplane fetch two or four words, and the point of
     * it is not more data but FEWER SLOTS: a 64-bit fetch covers four
     * word periods of screen at once, so a plane needs a slot a
     * quarter as often. The group stretches with it -- 16 colour
     * clocks in hires rather than four -- and the planes PACK against
     * the start of the group instead of taking every other clock,
     * because a wide fetch is two or four memory cycles and they are
     * consecutive.
     *
     * The counts here are two real screens': an AGA Workbench is two
     * planes of 64-bit hires and a CD32's animation is eight, and
     * tb_agnus_alice.cpp checks the words each of them comes to.
     */
    printf("\nthe group is as wide as the fetch is\n");
    {
        reset_chip();
        wr(A_DMACON, SET | DMAEN | BPLEN);
        top->bpu = 2;
        top->hires = 1;
        top->bpl_words = 4;              // FMODE 3: 64 bits
        top->bpl_start = 8;              // DDFSTRT $28, which is where
        top->display_window = 1;         // the CD32's window starts
        top->bpl_req = 1;

        int got = 0;
        std::vector<int> where;
        for (int h = 64; h < 96; h++) {  // two groups of sixteen
            at(h);
            if (top->bpl_ack) { got++; where.push_back(h); }
            clk1(true);
        }
        ckint("two planes take four slots in thirty-two colour clocks",
              got, 4);
        // planes 2 and 1 in their slots, offsets 3 and 7 of each
        // sixteen-clock unit (WinUAE's cycle diagram for 64-bit hires)
        bool packed = where.size() == 4 && where[0] == 75 && where[1] == 79
                   && where[2] == 91 && where[3] == 95;
        if (!packed) {
            printf("       slots at");
            for (size_t i = 0; i < where.size(); i++)
                printf(" %d", where[i]);
            printf("\n");
        }
        ck("...in planes 2's and 1's slots of the units DDFSTRT starts", packed);

        /*
         * EIGHT PLANES FILL THE GROUP, which is the CD32 screen: eight
         * consecutive colour clocks of every sixteen, and the eight
         * after them free. Spread every other clock as a 16-bit fetch
         * is, the last group of that screen's line would want colour
         * clocks the line has not got.
         */
        reset_chip();
        wr(A_DMACON, SET | DMAEN | BPLEN);
        top->bpu = 8; top->hires = 1; top->bpl_words = 4; top->bpl_start = 8;
        top->display_window = 1; top->bpl_req = 1; top->cpu_req = 1;
        got = 0;
        int cpu8 = 0;
        bool contiguous = true;
        for (int h = 72; h < 88; h++) {
            at(h);
            if (top->bpl_ack) {
                got++;
                if (h >= 80) contiguous = false;   // past the eighth
            }
            if (top->cpu_ack) cpu8++;
            clk1(true);
        }
        ckint("eight planes take eight slots of the sixteen", got, 8);
        ck("and they are the first eight", contiguous);
        ckint("the other eight are the 68000's", cpu8, 8);
        top->bpl_words = 1; top->bpl_start = 0; top->hires = 0;
        top->bpl_req = 0; top->cpu_req = 0;
    }
    top->bpu = 4;

    // With the copper asking as well, it takes the even slots instead --
    // it outranks the 68000 -- but ONLY the even ones: the HRM's slot
    // chart gives the copper one parity, the one the fixed-slot devices
    // and lores planes 1-4 do not use, so the CPU keeps every free odd
    // clock.
    reset_chip();
    wr(A_DMACON, SET | DMAEN | COPEN);
    top->cop_req = 1; top->cpu_req = 1;
    int cop2 = 0, cpu2 = 0, cop_odd = 0, cpu_even = 0;
    for (int h = 0; h < 227; h++) {
        at(h);
        if (top->cop_ack) { cop2++; if (h & 1) cop_odd++; }
        if (top->cpu_ack) { cpu2++; if (!(h & 1)) cpu_even++; }
        clk1(true);
    }
    ck("a busy copper takes the even slots from the CPU",
       cop2 > 100 && cpu_even == 0);
    ckint("and never an odd one", cop_odd, 0);
    ck("so the CPU keeps the free odd clocks", cpu2 > 80);

    // AND THE COPPER IS NOT ON LORES PLANES 1-4's PARITY. With a deep
    // lores display fetching, four planes must leave the copper every
    // slot it has without one, and six take half: a MOVE (two fetches)
    // every eight colour clocks. On planes 1-4's parity the copper got
    // nothing in a fetch window of four planes or more.
    for (int planes = 0; planes <= 6; planes++) {
        char what[96];
        int cop = 0;
        reset_chip();
        wr(A_DMACON, SET | DMAEN | BPLEN | COPEN);
        top->bpu = planes; top->display_window = 1;
        top->bpl_req = 1; top->cop_req = 1;
        for (int h = 64; h < 96; h++) {
            at(h);
            if (top->cop_ack) cop++;
            clk1(true);
        }
        int want = planes <= 4 ? 16 : planes == 5 ? 12 : 8;
        snprintf(what, sizeof(what),
                 "%d lores plane%s: the copper has %d slots in thirty-two",
                 planes, planes == 1 ? "" : "s", want);
        ckint(what, cop, want);
        top->bpl_req = 0; top->cop_req = 0; top->display_window = 0;
    }
    top->bpu = 4;
    // Hires the same way: planes 2 and 1 are on the fixed parity (offsets
    // 1 and 3 of a four-clock unit), 4 and 3 on the copper's, so two
    // hires planes cost the copper nothing, three take half and four
    // take everything (the HRM: four hires planes lock out "the 68000
    // (as well as the blitter or Copper)").
    for (int planes = 2; planes <= 4; planes++) {
        char what[96];
        int cop = 0;
        reset_chip();
        wr(A_DMACON, SET | DMAEN | BPLEN | COPEN);
        top->bpu = planes; top->hires = 1; top->display_window = 1;
        top->bpl_req = 1; top->cop_req = 1;
        for (int h = 64; h < 96; h++) {
            at(h);
            if (top->cop_ack) cop++;
            clk1(true);
        }
        int want = planes == 2 ? 16 : planes == 3 ? 8 : 0;
        snprintf(what, sizeof(what),
                 "%d hires planes: the copper has %d slots in thirty-two", planes, want);
        ckint(what, cop, want);
        top->bpl_req = 0; top->cop_req = 0; top->display_window = 0; top->hires = 0;
    }
    top->bpu = 4;

    // Exactly one client is granted per colour clock.
    reset_chip();
    wr(A_DMACON, SET | DMAEN | BPLEN | COPEN | BLTEN | SPREN | DSKEN | AUDEN);
    top->dsk_req = 1; top->aud_req = 0xF; top->spr_req = 0xFF;
    top->bpl_req = 1; top->cop_req = 1; top->blt_req = 1; top->cpu_req = 1;
    bool one_each = true;
    for (int h = 0; h < 227; h++) {
        top->display_window = (h >= 54);
        at(h);
        int grants = (top->refresh ? 1 : 0) + (top->dsk_ack ? 1 : 0)
                   + __builtin_popcount(top->aud_ack)
                   + __builtin_popcount(top->spr_ack)
                   + (top->bpl_ack ? 1 : 0) + (top->cop_ack ? 1 : 0)
                   + (top->blt_ack ? 1 : 0) + (top->cpu_ack ? 1 : 0);
        if (grants != 1) { one_each = false; break; }
        clk1(true);
    }
    ck("exactly one client is granted in every colour clock", one_each);

    // ---- THE PRIORITY ORDER ------------------------------------------------
    printf("\nthe priority order from the manual\n");
    //
    // Display outranks sprite. Put the bitplane and a sprite in
    // contention by asking for both in a sprite slot and a bitplane
    // slot, and check which wins where.
    reset_chip();
    wr(A_DMACON, SET | DMAEN | BPLEN | SPREN);
    top->display_window = 1;
    top->bpu = 6;                        // 23 is plane 1's slot, 54 plane 5's
    top->bpl_req = 1; top->spr_req = 0xFF;
    // With the fetch window open across the sprite slots -- a wide
    // display -- the bitplanes take them and the sprites lose out. That
    // is the manual's "display DMA outranks sprite DMA in certain
    // conditions", and it is why a wide display costs you sprites.
    at(23);
    ck("with the fetch window open, the bitplane takes a sprite slot",
       top->bpl_ack && top->spr_ack == 0);
    at(54);
    ck("and the slots past the sprites too", top->bpl_ack);
    // Close the fetch window and the sprite gets its slot back.
    top->display_window = 0;
    at(23);
    ck("with the window shut the sprite has its slot",
       top->spr_ack != 0 && !top->bpl_ack);

    // The copper comes below all of them and above the blitter.
    reset_chip();
    wr(A_DMACON, SET | DMAEN | COPEN | BLTEN);
    top->cop_req = 1; top->blt_req = 1; top->cpu_req = 1;
    at(2);                               // an even slot: no fixed owner
    ck("the copper beats the blitter", top->cop_ack && !top->blt_ack);
    top->cop_req = 0; top->eval();
    ck("and the blitter beats the CPU", top->blt_ack && !top->cpu_ack);
    top->blt_req = 0; top->eval();
    ck("and the CPU gets what is left", top->cpu_ack);

    // Disk and audio beat the copper.
    reset_chip();
    wr(A_DMACON, SET | DMAEN | COPEN | DSKEN | AUDEN);
    top->dsk_req = 1; top->aud_req = 0xF; top->cop_req = 1;
    at(9);  ck("disk DMA beats the copper", top->dsk_ack && !top->cop_ack);
    at(15); ck("audio DMA beats the copper", top->aud_ack && !top->cop_ack);

    // ---- the enables -------------------------------------------------------
    printf("\nDMACON's per-channel enables\n");
    reset_chip();
    wr(A_DMACON, SET | DMAEN);           // master on, no channels
    top->dsk_req = 1; top->aud_req = 0xF; top->spr_req = 0xFF;
    top->bpl_req = 1; top->cop_req = 1; top->blt_req = 1; top->cpu_req = 1;
    top->display_window = 1;
    at(9);  ck("disk DMA is refused without DSKEN", !top->dsk_ack);
    at(15); ck("audio without AUDxEN", top->aud_ack == 0);
    at(23); ck("sprites without SPREN", top->spr_ack == 0);
    at(54); ck("bitplanes without BPLEN", !top->bpl_ack);
    at(2);  ck("the copper without COPEN", !top->cop_ack);
    ck("and the blitter without BLTEN", !top->blt_ack);
    ck("so the CPU gets the slot", top->cpu_ack);

    // Each audio channel has its own enable.
    reset_chip();
    wr(A_DMACON, SET | DMAEN | 0x0004);  // AUD2EN only
    top->aud_req = 0xF;
    int aud_granted = 0;
    for (int h = 15; h < 23; h += 2) { at(h); aud_granted |= top->aud_ack; clk1(true); }
    ckint("only the enabled audio channel is granted", aud_granted, 0x4);

    // ---- the master enable ---------------------------------------------------
    printf("\nthe master DMA enable\n");
    reset_chip();
    wr(A_DMACON, SET | BPLEN | COPEN | SPREN | DSKEN | AUDEN);  // no DMAEN
    top->display_window = 1;
    top->dsk_req = 1; top->aud_req = 0xF; top->spr_req = 0xFF;
    top->bpl_req = 1; top->cop_req = 1; top->cpu_req = 1;
    at(9);  ck("with DMAEN clear the disk gets nothing", !top->dsk_ack);
    at(54); ck("nor the bitplanes", !top->bpl_ack);
    ck("and the CPU gets the slot instead", top->cpu_ack);
    // But refresh still happens: the DRAM needs it regardless.
    at(1);
    ck("memory refresh happens even with DMA disabled", top->refresh);
    ck("and the CPU does not get a refresh slot", !top->cpu_ack);

    // ---- a held beam ----------------------------------------------------------
    //
    // ERSY with no HSY* holds the horizontal counter at 00 (agnus_beam.sv).
    // Count 00 was a refresh slot here before the fixed slots moved to the
    // odd clocks, and decoding slots from a stuck count that IS one would
    // refresh on every colour clock and never grant the CPU again. So the
    // check holds the count at 01, a refresh slot now, as well as at 00 -- and Kickstart 3.1's genlock probe (BPLCON0 = $0102, then
    // 373 VHPOSR reads) comes back on every Amiga without a genlock.
    printf("\na held beam\n");
    reset_chip();
    wr(A_DMACON, SET | DMAEN | DSKEN | AUDEN | SPREN);
    top->dsk_req = 1; top->aud_req = 0xF; top->spr_req = 0xFF;
    top->cpu_req = 1;
    top->beam_held = 1;
    int held_cpu = 0, held_fixed = 0;
    for (int i = 0; i < 16; i++) {
        at(i & 1);
        if (top->cpu_ack) held_cpu++;
        if (top->refresh || top->dsk_ack || top->aud_ack || top->spr_ack) held_fixed++;
        clk1(true);
    }
    ckint("held at 00 or 01, the CPU gets every colour clock", held_cpu, 16);
    ckint("and no fixed slot is decoded from the stuck count", held_fixed, 0);
    // The same counts with the counter moving are fixed slots again.
    top->beam_held = 0;
    at(1);  ck("released, count 01 is refresh again", top->refresh);
    at(9);  ck("and count 09 is the disk's", top->dsk_ack);
    top->dsk_req = 0; top->aud_req = 0; top->spr_req = 0; top->cpu_req = 0;

    // ---- BLITHOG ------------------------------------------------------------
    //
    // With BLTPRI clear the blitter yields a cycle once the CPU has been
    // denied three in a row.
    printf("\nBLITHOG, the blitter-nasty bit\n");
    reset_chip();
    wr(A_DMACON, SET | DMAEN | BLTEN | BLTPRI);
    top->blt_req = 1; top->cpu_req = 1;
    int cpu_got = 0;
    for (int h = 0; h < 60; h += 2) { at(h); if (top->cpu_ack) cpu_got++; clk1(true); }
    ckint("with BLTPRI set the blitter never yields", cpu_got, 0);

    reset_chip();
    wr(A_DMACON, SET | DMAEN | BLTEN);   // BLTPRI clear
    top->blt_req = 1; top->cpu_req = 1;
    cpu_got = 0;
    for (int h = 0; h < 60; h += 2) { at(h); if (top->cpu_ack) cpu_got++; clk1(true); }
    ck("with BLTPRI clear the CPU gets some cycles", cpu_got > 0);
    ck("but the blitter still gets most of them", cpu_got < 30 / 2);

    // ---- THE BLITTER'S OWN SLOT --------------------------------------------
    //
    // `blt_want` says the blitter is in the middle of its sequence and will
    // ask for the next cycle at once, but is not asking THIS colour clock:
    // its memory answered the last cycle late in the slot. The slot is the
    // blitter's and not the CPU's, BLTPRI or not -- the real chip asks on
    // every colour clock of a blit -- except that a CPU refused three in a
    // row with BLTPRI clear still gets one. Elfmania set BLTPRI to make its
    // CPU wait for a blit and then wrote the next blit's registers into the
    // middle of this one.
    printf("\nthe blitter's own slot\n");
    reset_chip();
    wr(A_DMACON, SET | DMAEN | BLTEN | BLTPRI);
    top->blt_req = 0; top->blt_want = 1; top->cpu_req = 1;
    cpu_got = 0;
    for (int h = 0; h < 60; h += 2) { at(h); if (top->cpu_ack) cpu_got++; clk1(true); }
    ckint("BLTPRI set: a slot the blitter wants but has not asked for is not the CPU's", cpu_got, 0);
    cpu_got = 0;
    for (int h = 0; h < 60; h += 2) { at(h); if (top->blt_ack || top->cop_ack || top->bpl_ack) cpu_got++; clk1(true); }
    ckint("and it is not granted to anyone else either", cpu_got, 0);

    reset_chip();
    wr(A_DMACON, SET | DMAEN | BLTEN);   // BLTPRI clear
    top->blt_req = 0; top->blt_want = 1; top->cpu_req = 1;
    cpu_got = 0;
    for (int h = 0; h < 60; h += 2) { at(h); if (top->cpu_ack) cpu_got++; clk1(true); }
    ck("BLTPRI clear: the CPU still gets one slot in four", cpu_got >= 6 && cpu_got <= 9);

    reset_chip();
    wr(A_DMACON, SET | DMAEN | BLTPRI);  // BLTEN clear: the blitter is off
    top->blt_req = 0; top->blt_want = 1; top->cpu_req = 1;
    cpu_got = 0;
    for (int h = 0; h < 60; h += 2) { at(h); if (top->cpu_ack) cpu_got++; clk1(true); }
    ckint("a blitter that is switched off holds nothing", cpu_got, 30);

    reset_chip();
    wr(A_DMACON, SET | DMAEN | BLTEN | BLTPRI);
    top->blt_req = 0; top->blt_want = 0; top->cpu_req = 1;
    cpu_got = 0;
    for (int h = 0; h < 60; h += 2) { at(h); if (top->cpu_ack) cpu_got++; clk1(true); }
    ckint("a blitter that is idle in its sequence (not wanting) leaves the slots to the CPU", cpu_got, 30);
    top->blt_want = 0; top->cpu_req = 0;

    printf("\nreset\n");
    reset_chip();
    ckint("DMACON is clear", rd(A_DMACONR) & 0x07FF, 0);
    top->cpu_req = 1;
    at(2);
    ck("and the CPU gets a free slot", top->cpu_ack);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
