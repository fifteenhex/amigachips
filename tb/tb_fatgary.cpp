// tb_fatgary.cpp - the A3000/A4000 bus controller.
//
//     make check-fatgary
//
// Two things are worth testing in an address decoder, and they are not
// the same thing:
//
//   * that every region selects what it should. A sweep, not samples:
//     the whole 24-bit map a page at a time, with every select checked
//     at every page, because a decode boundary that is wrong by one
//     page gives a machine that boots and then corrupts one region of
//     memory.
//
//   * that EXACTLY ONE select is active at a time. Two chips driving
//     the data bus at once is not a subtle fault on real hardware, and
//     a decoder with overlapping ranges passes every per-region check
//     ever written.
//
// And then the port size, which is this chip's real job: a 68030 asks
// for 32 bits and the slave says how wide it actually is. Answering
// 32-bit for an 8-bit CIA reads four registers at once and gets the
// value of one.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

#include "Vfatgary.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>

static Vfatgary *top;
static int fails;

// {DSACK1, DSACK0}
enum { SZ_8 = 2, SZ_16 = 1, SZ_32 = 0, SZ_NONE = 3 };

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckx(const char *w, long got, long want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %ld want %ld\n", w, got, want); fails++; }
}

static void clk1() { top->clk = 0; top->eval(); top->clk = 1; top->eval(); }

// Start a cycle at an address and let the decode settle.
static void cycle(uint32_t addr, bool read = true) {
    top->a = addr; top->rw = read; top->as_n = 0; top->bgack_n = 1;
    top->eval();
}
static void no_cycle() { top->as_n = 1; top->eval(); }

static void wr8(uint32_t addr, uint8_t v) {
    top->a = addr; top->rw = 0; top->din = v; top->as_n = 0; top->bgack_n = 1;
    clk1();
    top->as_n = 1; top->rw = 1; top->din = 0; top->eval();
}
// A read is a whole cycle, clock and all -- which is the only way to
// find out whether the chip writes its registers on a read. It should
// not: R/W is the only thing that says which a cycle is.
static bool rd8_oe;             // did the chip say it was answering?

static uint8_t rd8(uint32_t addr) {
    top->a = addr; top->rw = 1; top->din = 0x00;
    top->as_n = 0; top->bgack_n = 1;
    top->eval();
    uint8_t v = top->dout;
    rd8_oe = top->dout_oe;
    clk1();
    top->as_n = 1; top->eval();
    return v;
}

// Every select, as a bit, so "exactly one" is a popcount.
static int selects() {
    int n = 0;
    n |= (!top->chipram_n)  << 0;
    n |= (!top->slowram_n)  << 1;
    n |= (!top->mbram_n)    << 2;
    n |= (!top->rom_n)      << 3;
    n |= (!top->extrom_n)   << 4;
    n |= (!top->rga_n)      << 5;
    n |= (!top->ciaa_n)     << 6;
    n |= (!top->ciab_n)     << 7;
    n |= (!top->rtc_n)      << 8;
    n |= (!top->scsi_n)     << 9;
    n |= (!top->gary_n)     << 10;
    n |= (!top->zorro2_n)   << 11;
    n |= (!top->zorro3_n)   << 12;
    n |= (!top->autoconf_n) << 13;
    return n;
}
static int popcount(int v) {
    int n = 0;
    while (v) { n += v & 1; v >>= 1; }
    return n;
}

enum { S_CHIP = 1 << 0, S_SLOW = 1 << 1, S_MBRAM = 1 << 2, S_ROM = 1 << 3,
       S_EXTROM = 1 << 4, S_RGA = 1 << 5, S_CIAA = 1 << 6, S_CIAB = 1 << 7,
       S_RTC = 1 << 8, S_SCSI = 1 << 9, S_GARY = 1 << 10,
       S_ZORRO2 = 1 << 11, S_ZORRO3 = 1 << 12, S_AUTOCONF = 1 << 13 };

static void reset_chip() {
    top->rst = 1;
    top->a = 0; top->as_n = 1; top->rw = 1; top->bgack_n = 1;
    top->din = 0; top->ovl = 0; top->fc = 1;   // user data space
    top->xclken_n = 1;
    clk1(); clk1();
    top->rst = 0; clk1();
}

// What should be selected at a 64 KB page in the first 16 MB, with the
// overlay off. Written out rather than derived from the RTL, so it is a
// statement of the memory map and not a copy of the decoder.
static int expect_page(unsigned p) {
    if (p <= 0x1F) return S_CHIP;
    if (p >= 0x20 && p <= 0x9F) return S_ZORRO2;
    if (p == 0xBF) return 0;             // the CIAs need A12/A13 as well
    if (p >= 0xC0 && p <= 0xD7) return S_SLOW;
    if (p == 0xDC) return S_RTC;
    if (p == 0xDD) return S_SCSI;
    if (p == 0xDE) return S_GARY;
    if (p == 0xDF) return S_RGA;
    if (p >= 0xE8 && p <= 0xEF) return S_AUTOCONF;
    if (p >= 0xF0 && p <= 0xF7) return S_EXTROM;
    if (p >= 0xF8) return S_ROM;
    return 0;                            // a hole: nothing answers
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vfatgary;
    reset_chip();

    // ---- the whole 24-bit map, a page at a time -------------------------------
    printf("the 24-bit memory map, swept\n");
    int bad_page = -1, bad_got = 0, bad_want = 0;
    int multi_page = -1;
    for (unsigned p = 0; p < 256; p++) {
        // $BFxxxx is the CIAs and needs the low address lines, so it is
        // checked separately; address $xx0000 has A12 and A13 low,
        // which selects BOTH CIAs and is a real thing a 68030 can do.
        if (p == 0xBF) continue;
        cycle(((uint32_t)p) << 16);
        int got = selects(), want = expect_page(p);
        if (got != want && bad_page < 0) {
            bad_page = (int)p; bad_got = got; bad_want = want;
        }
        if (popcount(got) > 1 && multi_page < 0) multi_page = (int)p;
    }
    no_cycle();
    if (bad_page >= 0)
        printf("       first disagreement at page $%02X: got %04x want %04x\n",
               bad_page, bad_got, bad_want);
    ck("every page in the first 16 MB selects what the map says",
       bad_page < 0);
    ck("and no page selects two things at once", multi_page < 0);

    // The holes are real: $A0..$BE and $D8..$DB and $E0..$E7 answer
    // nothing, which is what the bus timeout is for.
    cycle(0x00A00000);
    ckx("$00A00000 selects nothing", selects(), 0);
    cycle(0x00D80000);
    ckx("$00D80000 selects nothing -- it is Gayle's window on an A600",
        selects(), 0);
    cycle(0x00E00000);
    ckx("$00E00000 selects nothing", selects(), 0);
    no_cycle();

    // ---- the CIAs ------------------------------------------------------------
    //
    // They share a page and are told apart by A12 and A13, which is a
    // 74LS32 on an A500 and is in the chip here.
    printf("\nthe two CIAs in one page\n");
    cycle(0x00BFE001);                   // A12 low, A13 high: CIA-A
    ckx("$BFE001 is CIA-A alone", selects(), S_CIAA);
    cycle(0x00BFD000);                   // A12 high, A13 low: CIA-B
    ckx("$BFD000 is CIA-B alone", selects(), S_CIAB);
    cycle(0x00BFF000);                   // both high
    ckx("$BFF000 is neither", selects(), 0);
    cycle(0x00BF0000);                   // both low
    ckx("$BF0000 is both at once, as on the real machine",
        selects(), S_CIAA | S_CIAB);
    no_cycle();

    // ---- the 32-bit map ------------------------------------------------------
    printf("\nabove the first 16 MB\n");
    cycle(0x07000000);
    ckx("the motherboard RAM window is selected", selects(), S_MBRAM);
    cycle(0x07FFFFFC);
    ckx("to the top of its 16 MB", selects(), S_MBRAM);
    cycle(0x08000000);
    ckx("and not above it", selects(), 0);
    cycle(0x10000000);
    ckx("Zorro III space starts at $10000000", selects(), S_ZORRO3);
    cycle(0xFF000000);
    ckx("and runs to the top of the address space", selects(), S_ZORRO3);
    cycle(0x01000000);
    ckx("$01000000 is in neither window", selects(), 0);
    no_cycle();

    // ---- the overlay ---------------------------------------------------------
    //
    // After reset the ROM appears at address 0, which is the only way a
    // cold machine can fetch a reset vector; Kickstart clears it. The
    // bit is in CIA-A, so it arrives as a pin.
    printf("\nthe ROM overlay\n");
    top->ovl = 1; top->eval();
    cycle(0x00000000);
    ckx("with OVL set, address 0 is the ROM", selects(), S_ROM);
    ck("and chip RAM is NOT selected", top->chipram_n == 1);
    ckx("it is a 32-bit port there, as the ROM is", top->dsack_n, SZ_32);
    cycle(0x00080000);
    ckx("the overlay covers 512 KB and no more", selects(), S_CHIP);
    top->ovl = 0; top->eval();
    cycle(0x00000000);
    ckx("with OVL clear, address 0 is chip RAM again", selects(), S_CHIP);
    no_cycle();

    // ---- port sizes ----------------------------------------------------------
    //
    // This chip's real job. The custom chips and the CIAs have no
    // /DSACK pins at all -- they were designed for a 68000 -- so
    // something has to say how wide they are.
    printf("\nthe port size, which is what /DSACK says\n");
    struct { uint32_t addr; int sz; const char *what; } sizes[] = {
        { 0x00000000, SZ_16,   "chip RAM is 16 bits, because Agnus's bus is" },
        { 0x00C00000, SZ_16,   "slow RAM is 16 bits" },
        { 0x00DF0000, SZ_16,   "the custom chips are 16 bits" },
        { 0x00BFE001, SZ_8,    "a CIA is 8 bits" },
        { 0x00DC0000, SZ_8,    "the clock is 8 bits" },
        { 0x00DD0000, SZ_8,    "the SCSI board is 8 bits" },
        { 0x00DE0001, SZ_8,    "Fat Gary's own registers are 8 bits" },
        { 0x00F80000, SZ_32,   "the ROM is 32 bits on these machines" },
        { 0x00F00000, SZ_32,   "and so is the extended ROM window" },
        { 0x07000000, SZ_32,   "motherboard RAM is 32 bits" },
    };
    for (auto &s : sizes) {
        cycle(s.addr);
        ckx(s.what, top->dsack_n, s.sz);
    }
    // A Zorro card answers for itself, so Fat Gary must stay quiet --
    // and that is exactly why a Zorro access can time out and a
    // motherboard access cannot.
    cycle(0x00200000);
    ckx("Fat Gary does not answer for a Zorro II card",
        top->dsack_n, SZ_NONE);
    cycle(0x10000000);
    ckx("nor for a Zorro III one", top->dsack_n, SZ_NONE);
    cycle(0x00A00000);
    ckx("nor for empty space", top->dsack_n, SZ_NONE);
    no_cycle();
    ckx("and nothing is acknowledged between cycles",
        top->dsack_n, SZ_NONE);

    // ---- the bus timeout -----------------------------------------------------
    //
    // What makes Kickstart's expansion scan possible: it reads an
    // address, and either a card answers or Gary says there is nothing
    // there. With the timeout off, such an access hangs the machine.
    printf("\nthe bus timeout\n");
    reset_chip();
    ck("/BERR is released to start with", top->berr_n == 1);
    cycle(0x00A00000);                   // nothing there
    ck("and at the start of a cycle", top->berr_n == 1);
    int n = 0;
    while (top->berr_n && n < 1000) { clk1(); n++; }
    ck("an unanswered cycle eventually gets /BERR", top->berr_n == 0);
    printf("       after %d clocks\n", n);
    ck("and it took more than a couple of clocks", n > 2);
    no_cycle();
    clk1();
    ck("/BERR is released when the cycle ends", top->berr_n == 1);

    // A cycle that someone DOES answer still times out here, because
    // Fat Gary cannot see a Zorro card's /DSACK -- the real chip gets
    // its own /DSACK pins back as inputs, which this core does not
    // model. Recorded in doc/fatgary.md rather than pretended away.

    // TOENB turns it off.
    reset_chip();
    ckx("TOENB comes up enabled", rd8(0x00DE0001) >> 7, 1);
    wr8(0x00DE0001, 0x00);
    ckx("and software can turn it off", rd8(0x00DE0001) >> 7, 0);
    cycle(0x00A00000);
    for (int i = 0; i < 500; i++) clk1();
    ck("with TOENB clear, an unanswered cycle never gets /BERR",
       top->berr_n == 1);
    no_cycle();
    wr8(0x00DE0001, 0x80);
    cycle(0x00A00000);
    n = 0;
    while (top->berr_n && n < 1000) { clk1(); n++; }
    ck("turning it back on restores the timeout", top->berr_n == 0);
    no_cycle();

    // ---- the rekick flag -----------------------------------------------------
    //
    // $DE0002 bit 7. Linux sets it on an A3000 to force a hard reboot,
    // which is the one place any of this is written down in a source
    // that can be read today.
    printf("\nthe A3000's rekick flag\n");
    reset_chip();
    ck("it is clear after reset", top->coldstart == 0);
    wr8(0x00DE0002, 0x80);
    ck("writing bit 7 of $DE0002 sets it", top->coldstart == 1);
    ckx("and it reads back", rd8(0x00DE0002) >> 7, 1);
    wr8(0x00DE0002, 0x00);
    ck("and clears", top->coldstart == 0);
    // A READ must not write. The data lines during a read carry
    // whatever the slave is driving, not what software wants stored,
    // so a chip that latched on every cycle would clear its own
    // registers the first time anything read them.
    wr8(0x00DE0002, 0x80);
    wr8(0x00DE0001, 0x80);
    (void)rd8(0x00DE0001);               // with the data lines at zero
    (void)rd8(0x00DE0002);
    ckx("reading TOENB does not clear it", rd8(0x00DE0001) >> 7, 1);
    ck("nor does reading the rekick flag clear that", top->coldstart == 1);

    // It is NOT the same register as TOENB, which is the mistake a
    // one-address decode would make.
    wr8(0x00DE0002, 0x80);
    ckx("setting it does not touch TOENB", rd8(0x00DE0001) >> 7, 1);
    wr8(0x00DE0001, 0x00);
    ck("and clearing TOENB does not touch it", top->coldstart == 1);
    // Ramsey's registers are in the same page and are not Fat Gary's.
    wr8(0x00DE0003, 0x80);
    ck("writing Ramsey's register does not change Gary's",
       top->coldstart == 1);
    ckx("Fat Gary answers nothing at Ramsey's address",
        rd8(0x00DE0003), 0x00);
    ckx("nor at Ramsey's version register", rd8(0x00DE0043), 0x00);

    // AND IT SAYS SO, which the byte cannot. TOENB clear and the rekick
    // flag clear both read $00, and so does every address this chip
    // does not own -- so a host, or the pad layer, cannot tell "I am
    // answering nought" from "that is not mine" without a separate
    // output. The $DE page is shared with Ramsey, so the difference is
    // the difference between answering and driving the bus over
    // somebody else's register.
    rd8(0x00DE0001);
    ck("reading TOENB asserts the output enable", rd8_oe);
    rd8(0x00DE0002);
    ck("so does reading the rekick flag", rd8_oe);
    rd8(0x00DE0003);
    ck("reading Ramsey's control register does not", !rd8_oe);
    rd8(0x00DE0043);
    ck("nor its version register", !rd8_oe);
    rd8(0x00DE0000);
    ck("nor the byte below TOENB", !rd8_oe);
    // ONLY D7 IS DRIVEN. The register bytes read $7F/$FF, not $00/$80: the
    // real A4000 reads a word at $DE0000 as $FF7F (acct a7584bc).
    wr8(0x00DE0001, 0x00);
    ckx("TOENB clear reads $7F, not $00", rd8(0x00DE0001), 0x7F);
    wr8(0x00DE0001, 0x80);
    ckx("TOENB set reads $FF, not $80", rd8(0x00DE0001), 0xFF);
    wr8(0x00DE0002, 0x00);
    ckx("the rekick flag clear reads $7F", rd8(0x00DE0002), 0x7F);
    wr8(0x00DE0002, 0x80);
    ckx("the rekick flag set reads $FF", rd8(0x00DE0002), 0xFF);
    wr8(0x00DE0002, 0x00);
    wr8(0x00DE0001, 0x80);
    // A WRITE is not an answer: the data lines are the CPU's.
    top->a = 0x00DE0001; top->rw = 0; top->as_n = 0; top->bgack_n = 1;
    top->eval();
    ck("and a write to TOENB does not drive the bus", !top->dout_oe);
    top->as_n = 1; top->rw = 1; top->eval();

    // ---- during DMA ----------------------------------------------------------
    //
    // While someone else has the bus the address on the pins is theirs,
    // and a decoder that answered would select a chip for an access it
    // knows nothing about.
    printf("\nduring DMA, Fat Gary keeps its hands off\n");
    reset_chip();
    top->bgack_n = 0; top->as_n = 0; top->a = 0x00DF0000; top->eval();
    ckx("nothing is selected while /BGACK is low", selects(), 0);
    ckx("and nothing is acknowledged", top->dsack_n, SZ_NONE);
    for (int i = 0; i < 500; i++) clk1();
    ck("and the timeout does not fire either", top->berr_n == 1);
    top->bgack_n = 1; top->eval();
    ckx("when the CPU has it back, the decode works again",
        selects(), S_RGA);

    // ---- /RAMSLOT and /FPUCS ----------------------------------------------------
    //
    // Both are from the A4000/A3000 Hardware Developer Notes: /RAMSLOT
    // is the local bus slot's window, $08000000-$0FFFFFFF, "valid at
    // address time", and /FPUCS is the decode for coprocessor device 1.
    printf("\nthe local bus slot's window\n");
    reset_chip();
    cycle(0x08000000);
    ck("/RAMSLOT at the bottom of the window", !top->ramslot_n);
    cycle(0x0FFFFFFE);
    ck("and at the top", !top->ramslot_n);
    cycle(0x07FFFFFE);
    ck("not one byte below it", top->ramslot_n);
    cycle(0x10000000);
    ck("not at Zorro III space", top->ramslot_n);

    // "Valid at address time": not gated on /AS, because a local bus
    // card uses it to begin its own decode before the cycle is
    // qualified. That is the opposite of every other select here, so it
    // is checked explicitly in both directions.
    top->a = 0x08000000; top->as_n = 1; top->bgack_n = 1; top->eval();
    ck("it is valid before /AS, unlike every other select",
       !top->ramslot_n);
    ck("...and the ordinary selects are not", selects() == 0);
    // But not during somebody else's DMA: the address is theirs.
    top->bgack_n = 0; top->eval();
    ck("and it is not driven while another master owns the bus",
       top->ramslot_n);
    top->bgack_n = 1; top->eval();

    printf("\nthe FPU's chip select\n");
    reset_chip();
    // CPU space, coprocessor access, coprocessor ID 1.
    top->fc = 7;
    cycle(0x00022000);               // type $2, CpID 1
    ck("/FPUCS for a coprocessor 1 access", !top->fpucs_n);
    // The type field is what separates an FPU access from an interrupt
    // acknowledge, which is also CPU space.
    cycle(0x000F2000);               // type $F: interrupt acknowledge
    ck("but not for an interrupt acknowledge cycle", top->fpucs_n);
    cycle(0x00024000);               // type $2, CpID 2
    ck("nor for coprocessor 2, whatever that would be", top->fpucs_n);
    top->fc = 1;                     // user data space
    cycle(0x00022000);
    ck("nor outside CPU space, at the same address", top->fpucs_n);
    top->fc = 7;
    no_cycle();
    ck("and not while no cycle is happening", top->fpucs_n);

    // ---- the clocks ---------------------------------------------------------
    //
    // The A3000 Rev 9 schematic's U110 has eleven clock pins, which is
    // the fact that makes this chip load-bearing: a machine whose Fat
    // Gary has died has no timing at all. `clk` stands in for the
    // 28 MHz crystal, as it does in Fat Agnus.
    printf("\nthe clocks this chip distributes\n");
    reset_chip();

    // Count edges over a long run: 7M is the crystal over two and the
    // colour clock is the crystal over four.
    int c7m_edges = 0, cck_edges = 0, cdac_edges = 0, cckq_edges = 0;
    int prev7 = top->c7m, prevc = top->cck, prevd = top->cdac, prevq = top->cckq;
    for (int i = 0; i < 400; i++) {
        clk1();
        if (top->c7m && !prev7) c7m_edges++;
        if (top->cck && !prevc) cck_edges++;
        if (top->cdac && !prevd) cdac_edges++;
        if (top->cckq && !prevq) cckq_edges++;
        prev7 = top->c7m; prevc = top->cck;
        prevd = top->cdac; prevq = top->cckq;
    }
    printf("       in 400 crystal clocks: 7M %d, CCK %d, CDAC %d, CCKQ %d\n",
           c7m_edges, cck_edges, cdac_edges, cckq_edges);
    ckx("7M is the crystal divided by two", c7m_edges, 200);
    ckx("the colour clock is the crystal divided by four", cck_edges, 100);
    ckx("CDAC runs at 7M's rate", cdac_edges, 200);
    ckx("and CCKQ at the colour clock's", cckq_edges, 100);

    // CDAC is 7M inverted -- a half-period shift at this resolution --
    // so the two are never high together on the same crystal clock.
    bool ever_same = false;
    for (int i = 0; i < 64; i++) {
        clk1();
        if (top->c7m == top->cdac) ever_same = true;
    }
    ck("CDAC is 7M shifted, never in phase with it", !ever_same);

    // E: FOUR 7M CLOCKS HIGH AND SIX LOW, which is the 68000's spec and
    // not a symmetrical divide by ten. A 50% duty cycle would clock the
    // CIAs at the right RATE and violate their timing, which is the
    // kind of fault that works on the bench and fails on a cold
    // morning.
    printf("\nE is four clocks high and six low, not five and five\n");
    reset_chip();
    // Find an edge of E to start from.
    int prev_e = top->eclk, prev_7 = top->c7m;
    int highs = 0, lows = 0, counted = 0;
    bool started = false;
    for (int i = 0; i < 4000 && counted < 40; i++) {
        clk1();
        bool rise7 = top->c7m && !prev_7;
        if (rise7) {
            if (!started && top->eclk && !prev_e) started = true;
            if (started) {
                if (top->eclk) highs++; else lows++;
                counted++;
            }
            prev_e = top->eclk;
        }
        prev_7 = top->c7m;
    }
    printf("       over %d E phases: %d high, %d low\n", counted, highs, lows);
    ckx("four 7M clocks in ten are high", highs, counted * 4 / 10);
    ckx("and six are low", lows, counted * 6 / 10);

    // AND THE RATE, which the shape alone does not pin: a counter that
    // advanced on every crystal clock instead of every 7M edge would
    // still be high for four tenths of the time and would run E at
    // twice the frequency -- a CIA clocked at 1.4 MHz instead of
    // 709 kHz, which is every timer in the machine running fast.
    reset_chip();
    int e_edges = 0, prev_eclk = top->eclk;
    for (int i = 0; i < 800; i++) {
        clk1();
        if (top->eclk && !prev_eclk) e_edges++;
        prev_eclk = top->eclk;
    }
    printf("       %d E periods in 800 crystal clocks\n", e_edges);
    ckx("E's period is ten 7M clocks -- twenty of the crystal's",
        e_edges, 800 / 20);

    // XCLKEN picks the genlock's clock instead of the crystal. This
    // core reports the selection rather than switching a clock -- an
    // FPGA does that in a clock manager -- and the report is what a
    // board needs to drive its multiplexer.
    printf("\nthe four byte strobes, every size at every offset\n");
    // The 68030 emits a SIZE and an offset and the memory controller
    // works out which bytes those mean. Sixteen combinations, all
    // enumerated: a wrong strobe writes a byte to the wrong address,
    // which is the most destructive thing this chip can get wrong.
    //
    // UUDS is the byte at the LOWEST address -- a 68k is big endian --
    // so in pin order {UUDS, UMDS, LMDS, LLDS} an offset-0 byte is
    // 0b1000.
    top->bgack_n = 1; top->rw = 1; top->ds_n = 0;
    top->a = 0x00000000; top->as_n = 0; top->eval();
    for (int siz = 0; siz < 4; siz++) {
        static const char *nm[4] = { "a longword", "one byte",
                                     "two bytes", "three bytes" };
        for (int off = 0; off < 4; off++) {
            int bytes = (siz == 0) ? 4 : siz;
            int want = 0;
            for (int b = 0; b < 4; b++)
                if (b >= off && b < off + bytes) want |= 1 << (3 - b);
            top->siz = siz;
            top->a = (uint32_t)off;
            top->eval();
            int got = (~top->byte_ds_n) & 0xf;
            char msg[80];
            snprintf(msg, sizeof msg, "%s at offset %d", nm[siz], off);
            ckx(msg, got, want);
        }
    }

    printf("\nand a strobe needs the data phase\n");
    // A byte strobe tells a device its byte is on the bus. Asserting
    // one in the address phase would have memory answering before the
    // data existed.
    top->siz = 0; top->a = 0x00000000; top->ds_n = 1; top->eval();
    ckx("no /DS, no strobes", (~top->byte_ds_n) & 0xf, 0x0);
    top->ds_n = 0; top->eval();
    ckx("and with it, all four for a longword", (~top->byte_ds_n) & 0xf, 0xf);
    top->as_n = 1; top->eval();
    ckx("no cycle, no strobes", (~top->byte_ds_n) & 0xf, 0x0);
    top->as_n = 0; top->bgack_n = 0; top->eval();
    ckx("and none while another master has the bus",
        (~top->byte_ds_n) & 0xf, 0x0);
    top->bgack_n = 1; top->as_n = 1; top->ds_n = 1; top->eval();

    printf("\nXCLKEN reports which clock the board should use\n");
    top->xclken_n = 1; top->eval();
    ck("the crystal, with XCLKEN released", !top->xclk_sel);
    top->xclken_n = 0; top->eval();
    ck("and the external one when it is asserted", top->xclk_sel);
    top->xclken_n = 1; top->eval();

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
