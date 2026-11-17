// tb_paula_dmal.cpp - the five DMA requests on one pin.
//
//     make check-paula_dmal
//
// WHY THIS EXISTS
//
// Appendix J of the Hardware Reference Manual gives Paula ONE DMA
// request pin, and Paula has five things that ask for DMA. The
// multiplexing has to be by SLOT, because Agnus samples one wire during
// the slot that belongs to a particular channel -- so the failure this
// block exists to prevent is one channel being served another's
// request, which with four different audio periods is one channel
// playing another's samples at the wrong rate.
//
// Driven exhaustively here and not from the chip level: at the chip
// level an audio channel asks once per line and the disk once per word,
// so a chip-level test can reach one case of each.
#include "Vpaula_dmal.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>
#include <vector>

static Vpaula_dmal *top;
static int fails;

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckint(const char *w, int got, int want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %d want %d\n", w, got, want); fails++; }
}

// One colour clock, sampling DMAL where Agnus samples it: with the
// colour clock high and before the edge.
static bool dmal_this_clock;
static int  hcount_this_clock;

// How many idle clocks follow each colour clock. The real chip gets a
// colour clock ENABLE at 3.58 MHz off a much faster clock, so a line
// counter that advanced on every clock instead of every enabled one
// would be nonsense in a machine and identical in a testbench that only
// ever clocks once per colour clock. `idle_clocks` is what tells them
// apart.
static int idle_clocks = 0;

static void colour() {
    top->cck = 1; top->eval();
    dmal_this_clock = top->dmal;
    hcount_this_clock = top->hcount;
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
    top->cck = 0; top->eval();
    for (int i = 0; i < idle_clocks; i++) {
        top->clk = 0; top->eval();
        top->clk = 1; top->eval();
    }
}

static void reset_chip() {
    top->rst = 1; top->cck = 0; top->strhor = 0;
    top->aud_req = 0; top->dsk_req = 0;
    top->clk = 0; top->eval(); top->clk = 1; top->eval();
    top->rst = 0; top->eval();
}

// Walk one line and return the slots DMAL was asserted in, by the
// block's own count.
static std::vector<int> line() {
    std::vector<int> slots;
    top->strhor = 1; colour(); top->strhor = 0; top->eval();
    for (int i = 0; i < 64; i++) {
        colour();
        if (dmal_this_clock) slots.push_back(hcount_this_clock);
    }
    return slots;
}

static void show(const char *w, const std::vector<int> &s) {
    printf("       %s:", w);
    for (int c : s) printf(" %d", c);
    printf("\n");
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vpaula_dmal;
    reset_chip();

    printf("the line counter\n");
    top->strhor = 1; colour(); top->strhor = 0;
    colour();
    ckint("STRHOR puts the counter at colour clock 0", hcount_this_clock, 0);
    colour();
    ckint("and it counts from there", hcount_this_clock, 1);

    printf("\nnothing asking, nothing asked\n");
    reset_chip();
    auto none = line();
    ck("an idle Paula never asserts DMAL", none.empty());

    printf("\neach audio channel asks in its own slot\n");
    for (int ch = 0; ch < 4; ch++) {
        reset_chip();
        top->aud_req = 1 << ch; top->eval();
        auto s = line();
        char buf[64];
        snprintf(buf, sizeof buf, "channel %d", ch);
        show(buf, s);
        snprintf(buf, sizeof buf, "channel %d asks exactly once in a line", ch);
        ckint(buf, (int)s.size(), 1);
        snprintf(buf, sizeof buf, "...in slot %d", 14 + 2 * ch);
        ckint(buf, s.empty() ? -1 : s[0], 14 + 2 * ch);
    }

    // ALL FOUR AT ONCE is the case an OR would pass and this must not:
    // four requests, four slots, each in its own.
    printf("\nand four at once are four separate slots\n");
    reset_chip();
    top->aud_req = 0xF; top->eval();
    auto all4 = line();
    show("all four", all4);
    ckint("four channels ask four times", (int)all4.size(), 4);
    bool right = all4.size() == 4;
    for (size_t i = 0; i < all4.size() && right; i++)
        if (all4[i] != 14 + 2 * (int)i) right = false;
    ck("in slots 14, 16, 18 and 20", right);

    printf("\nthe disk has three slots and asks in all of them\n");
    reset_chip();
    top->dsk_req = 1; top->eval();
    auto dsk = line();
    show("the disk", dsk);
    ckint("three slots", (int)dsk.size(), 3);
    bool dsk_right = dsk.size() == 3;
    for (size_t i = 0; i < dsk.size() && dsk_right; i++)
        if (dsk[i] != 8 + 2 * (int)i) dsk_right = false;
    ck("8, 10 and 12", dsk_right);

    // The disk's request in an audio slot, and an audio request in a
    // disk slot, must do nothing: that is what "by slot" means.
    printf("\nand neither trespasses on the other\n");
    reset_chip();
    top->dsk_req = 1; top->aud_req = 0; top->eval();
    auto d_only = line();
    bool no_audio_slots = true;
    for (int c : d_only) if (c >= 14) no_audio_slots = false;
    ck("a disk request never lands in an audio slot", no_audio_slots);
    reset_chip();
    top->dsk_req = 0; top->aud_req = 0xF; top->eval();
    auto a_only = line();
    bool no_disk_slots = true;
    for (int c : a_only) if (c < 14) no_disk_slots = false;
    ck("an audio request never lands in a disk slot", no_disk_slots);

    // THE ODD CLOCKS ARE THE CPU'S. Every dedicated slot is on an even
    // colour clock, which is what makes a lores display run the 68000
    // at full speed -- so DMAL on an odd clock would be Paula asking
    // for a cycle that is not hers.
    printf("\nevery slot is on an even colour clock\n");
    reset_chip();
    top->aud_req = 0xF; top->dsk_req = 1; top->eval();
    auto both = line();
    show("all five", both);
    bool all_even = true;
    for (int c : both) if (c & 1) all_even = false;
    ck("no request lands on an odd clock", all_even);
    ckint("and there are seven slots in all", (int)both.size(), 7);

    // A request that goes away mid-line is not remembered: DMAL is a
    // level, and the slot either finds it asserted or it does not.
    printf("\nDMAL is a level, not a latch\n");
    reset_chip();
    top->aud_req = 0x1; top->eval();          // channel 0, slot 14
    top->strhor = 1; colour(); top->strhor = 0;
    bool seen = false;
    for (int i = 0; i < 64; i++) {
        if (hcount_this_clock == 10) { top->aud_req = 0; top->eval(); }
        colour();
        if (dmal_this_clock) seen = true;
    }
    ck("a request withdrawn before its slot is not served", !seen);

    // ---- and all of it at a faster clock ---------------------------------------
    //
    // The same line with three idle clocks per colour clock, which is
    // what an FPGA build looks like: the slots must not move. A counter
    // that advanced on every clock rather than every colour clock would
    // put the audio slots a quarter of the way into the line.
    printf("\nthe slots do not move with the clock rate\n");
    idle_clocks = 3;
    reset_chip();
    top->aud_req = 0xF; top->dsk_req = 1; top->eval();
    auto fast = line();
    show("all five, three idle clocks each", fast);
    bool same = fast.size() == both.size();
    for (size_t i = 0; i < fast.size() && same; i++)
        if (fast[i] != both[i]) same = false;
    ck("the same seven slots as at one clock per colour clock", same);
    idle_clocks = 0;

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
