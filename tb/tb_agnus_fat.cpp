// tb_agnus_fat.cpp - Fat Agnus and its ECS successors.
//
//     make check-agnus_fat
//
// WHY THIS EXISTS
//
// This is a wrapper, so the testbench checks only what the wrapper
// ADDS. Agnus itself is tested by tb_agnus8367 and the six block
// testbenches; repeating that here would be duplication, and a wrapper
// test that passes because the thing inside it works says nothing.
//
// What the wrapper adds is three things, and two of them bite:
//
//   * THE CHIP RAM SIZE IS NOT COSMETIC. Agnus generates the DMA
//     addresses, so the size it believes in decides which ones wrap. On
//     a 512 KB Agnus, address $080000 IS $000000, and a program written
//     for 1 MB silently overwrites its own screen. The wrap belongs
//     here because that is where it happens in a real machine.
//   * THE CHIP IDENTIFICATION. Software reads VPOSR bits 14..8 to find
//     out how much chip RAM it may address and whether the ECS modes
//     exist. Zero means OCS, and it must stay zero on an OCS part or
//     software enables modes the silicon does not have.
#include "Vagnus_fat.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>

static Vagnus_fat *top;
static int fails;

enum { A_VPOSR = 0x004 >> 1, A_VHPOSR = 0x006 >> 1, A_VPOS = 0x02A >> 1,
       A_DMACON = 0x096 >> 1, A_DMACONR = 0x002 >> 1,
       A_BPLCON0 = 0x100 >> 1,
       A_DIWSTRT = 0x08E >> 1, A_DIWSTOP = 0x090 >> 1,
       A_DDFSTRT = 0x092 >> 1, A_DDFSTOP = 0x094 >> 1,
       A_BPL1PTH = 0x0E0 >> 1 };

static const uint16_t SET = 0x8000, DMAEN = 0x0200, BPLEN = 0x0100;

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckx(const char *w, int got, int want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %04x want %04x\n", w, got, want); fails++; }
}

// The row/column halves seen on the DRAM pins, per access.
static int last_row, last_col, dram_cycles, vertb_count;
// Cycles that ended with BOTH strobes high again. A controller that
// leaves /CAS low holds the DRAM's output drivers on, and the next
// access fights it.
static int precharges;
static int ras_low, ras_low_max;
// Slots granted while the memory was still busy: see colour().
static int overruns;
// Lines, counted from inside the clock: line_start is a pulse on a
// colour clock and is gone by the time colour() returns.
static int line_starts;
// BPLxDAT writes, so the fetch can be counted from outside.
static int bpl_writes;
static int dstate_prev_ras;
static int row_at_ras, col_at_cas;
// What was on the address pins on the clock BEFORE /RAS fell. A DRAM
// samples the row on the falling edge of /RAS, so the row has to have
// been stable across that edge -- presenting it on the same edge is a
// race that no amount of simulation sees but real memory does.
static int row_before_ras;
static int prev_addr;
static int prev_ras = 1, prev_cas = 1;
static bool cycle_done;

static int cpu_slots;   // colour clocks the CPU was granted (see the blit test)
static int pre_overruns; // overruns as hardware sees them: before the clock edge
static void clk1(bool cck) {
    top->cck = cck; top->eval();
    if (cck && top->cpu_ack) cpu_slots++;
    if (cck && top->mem_overrun) pre_overruns++;
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
    // The row is on the pins while /RAS is still high; the column once
    // it has fallen.
    // The row and column of the FIRST cycle of a run, captured at the
    // strobes that latch them. "Whatever was on the pins last" is not
    // the same thing: between cycles the pins hold a stale value, and
    // with a colour clock eight master clocks long most clocks are
    // between cycles.
    if (prev_ras && !top->ras_n && last_row < 0) last_row = top->dram_addr;
    if (prev_cas && !top->cas_n && last_col < 0) last_col = top->dram_addr;
    // The FIRST cycle, captured on the strobe edges: /RAS falling
    // latches the row, so the row is whatever was on the pins at that
    // moment; /CAS falling latches the column likewise.
    if (!cycle_done) {
        if (prev_ras && top->ras_n == 0) {
            row_at_ras     = top->dram_addr;
            row_before_ras = prev_addr;
        }
        if (prev_cas && top->cas_n == 0) {
            col_at_cas = top->dram_addr;
            cycle_done = true;
        }
    }
    prev_addr = top->dram_addr;
    if (!top->ras_n && dstate_prev_ras) dram_cycles++;
    if (top->ras_n && !dstate_prev_ras && top->cas_n) precharges++;
    // HOW LONG /RAS stays low, in clocks. A strobe a clock longer
    // than it should be is invisible to a counter of edges and is
    // a real difference on a DRAM array, which has a maximum
    // RAS-low time as well as a minimum.
    if (!top->ras_n) { ras_low++; if (ras_low > ras_low_max) ras_low_max = ras_low; }
    else ras_low = 0;
    dstate_prev_ras = top->ras_n;
    // int_vertb is a pulse on a colour clock, so it has to be counted
    // inside the clock -- it is gone by the time colour() returns.
    if (top->int_vertb) vertb_count++;
    if (top->mem_overrun) overruns++;
    if (top->line_start) line_starts++;
    if (top->rga_we && top->rga_addr >= (0x110 >> 1)
                    && top->rga_addr <= (0x11E >> 1)) bpl_writes++;
    prev_ras = top->ras_n;
    prev_cas = top->cas_n;
    top->cck = 0; top->eval();
}
// A COLOUR CLOCK IS EIGHT MASTER CLOCKS, not one. That matters here and
// nowhere else: Fat Agnus has a real DRAM controller under it, a memory
// cycle takes several clocks, and a slot has to be long enough to
// contain one. On hardware it is -- 280 ns against a DRAM access -- and
// a simulation that asserts the colour clock every master clock grants
// slots faster than the memory can serve them, which loses fetches.
// `mem_overrun` says when that has happened and is checked below.
static const int CLKS_PER_CCK = 8;
static void colour(int n = 1) {
    for (int i = 0; i < n; i++) {
        clk1(true);
        for (int j = 1; j < CLKS_PER_CCK; j++) clk1(false);
    }
}

static void wr(int a, uint16_t v) {
    top->cpu_addr = a; top->cpu_we = 1; top->cpu_din = v;
    clk1(false);
    top->cpu_we = 0; top->cpu_addr = 0; top->cpu_din = 0; top->eval();
}
static uint16_t rd(int a) {
    top->cpu_addr = a; top->cpu_we = 0; top->eval();
    uint16_t v = top->dout;
    top->cpu_addr = 0; top->eval();
    return v;
}

static void reset_chip() {
    top->ersy = 0; top->hsy_n = 1; top->vsy_n = 1;
    top->rst = 1; top->cpu_we = 0; top->cpu_addr = 0; top->cpu_din = 0;
    top->cck = 0; top->ntsc = 0; top->lace = 0;
    top->dsk_req = 0; top->aud_req = 0; top->aud_reload = 0;
    top->cpu_req = 0; top->mem_din = 0;
    last_row = last_col = -1; dram_cycles = 0; vertb_count = 0;
    precharges = 0; line_starts = 0; bpl_writes = 0;
    ras_low = 0; ras_low_max = 0;
    dstate_prev_ras = 1;
    row_at_ras = col_at_cas = row_before_ras = -1;
    prev_addr = 0; prev_ras = 1; prev_cas = 1;
    cycle_done = false;
    clk1(false); clk1(false);
    top->rst = 0; clk1(false);
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vagnus_fat;
    reset_chip();

    // ---- the chip identification --------------------------------------------
    printf("the chip identification in VPOSR\n");
    // The default build is an 8370: OCS, so the identification is zero
    // and software sees a plain Agnus.
    ckx("an OCS part reports identification zero",
        (rd(A_VPOSR) >> 8) & 0x7F, 0x00);

    // THE ANSWER REACHES THE PINS. `dout_oe` is what the pad layer
    // turns into a bus driver, and it comes from the Agnus inside --
    // so a wrapper that forgot to connect it would read every register
    // correctly in simulation and drive nothing in the machine.
    top->cpu_addr = A_VPOSR; top->cpu_we = 0; top->eval();
    ck("the bus is driven for VPOSR", top->dout_oe != 0);
    top->cpu_addr = A_BPLCON0; top->eval();
    ck("and not for a write-only register", top->dout_oe == 0);
    // The rest of VPOSR still works: V8 and LOF. LOF is bit 15, right
    // next to the identification field, and merging the field in with
    // one bit too many silently kills interlace -- software reads LOF
    // to know which field it is drawing.
    wr(A_VPOS, 0x8000);
    ckx("VPOSR still reports LOF in bit 15 through the merge",
        (rd(A_VPOSR) >> 15) & 1, 1);
    wr(A_VPOS, 0x0000);
    ckx("and clearing it is reported too",
        (rd(A_VPOSR) >> 15) & 1, 0);
    colour(20);
    ck("while VHPOSR still reports a moving beam", rd(A_VHPOSR) != 0);
    // And the identification does not leak into other registers.
    wr(A_DMACON, SET | DMAEN);
    // DMACONR also reports BZERO in bit 13 -- the blitter is idle and
    // has produced nothing, so that bit is legitimately set. Check the
    // DMAEN bit itself rather than the whole field.
    ckx("DMACONR reports DMAEN, not the identification",
        (rd(A_DMACONR) >> 9) & 1, 1);
    ckx("and the identification bits are not in it",
        (rd(A_DMACONR) >> 14) & 1, 0);

    // ---- the DRAM controller ------------------------------------------------
    printf("\nthe on-chip DRAM controller\n");
    reset_chip();
    ck("/RAS and /CAS idle high", top->ras_n && top->cas_n);
    // Set up a bitplane fetch so Agnus generates DMA addresses.
    wr(A_DMACON, SET | DMAEN | BPLEN);
    wr(A_DIWSTRT, 0x2C81);
    wr(A_DIWSTOP, 0xF4C1);
    wr(A_DDFSTRT, 0x0038);
    wr(A_DDFSTOP, 0x00D0);
    wr(A_BPLCON0, 0x1000);               // one bitplane
    wr(A_BPL1PTH, 0x0000);
    wr(A_BPL1PTH + 1, 0x2000);           // word address $1000
    dram_cycles = 0; precharges = 0;
    // Run into the display window.
    for (int i = 0; i < 227 * 50; i++) colour();
    // MANY cycles, not just one, and the number matters: the relation
    // below is `precharges >= dram_cycles - 1`, which a single cycle
    // with no precharge at all satisfies (0 >= 0). A controller that
    // never released /RAS would open one row, hold it for the whole
    // display, and pass. Asking for a display's worth of cycles is
    // what closes that.
    ck("Agnus drove a display's worth of DRAM cycles for its fetches",
       dram_cycles > 50);
    ck("and both strobes were released between them",
       precharges >= dram_cycles - 1);
    // Three clocks of the sampled kind: /RAS goes low in D_ROW and comes
    // up in D_IDLE, and the observer samples once a clock. Pinned
    // exactly, because a strobe held a clock longer is invisible to an
    // edge count and is the difference between a part that meets a
    // DRAM's timing and one that does not.
    ckx("and /RAS was low for exactly three sampled clocks a cycle",
        ras_low_max, 3);

    // EXACT row and column, for a known word address with bits in both
    // halves. Checking only that they differ lets a swap, or a column
    // that is really the row again, pass.
    //
    // Word address $12345: the row is bits 20..11 of the pointer, which
    // is the address shifted down ten, and the column is bits 10..1 --
    // the low ten bits.
    // DMACON goes LAST: with bitplane DMA already enabled, a fetch can
    // happen before the pointer is written and the captured cycle is
    // then the second one, whose address has already advanced.
    reset_chip();
    wr(A_DIWSTRT, 0x2C81); wr(A_DIWSTOP, 0xF4C1);
    wr(A_DDFSTRT, 0x0038); wr(A_DDFSTOP, 0x00D0);
    wr(A_BPLCON0, 0x1000);
    wr(A_BPL1PTH, 0x0001);                       // pointer bits 20..16
    wr(A_BPL1PTH + 1, (uint16_t)(0x2345 << 1));  // bits 15..1
    wr(A_DMACON, SET | DMAEN | BPLEN);
    row_at_ras = col_at_cas = row_before_ras = -1; cycle_done = false;
    prev_addr = 0; prev_ras = 1; prev_cas = 1;
    for (int i = 0; i < 227 * 50; i++) colour();
    // The pointer's bit 16 has value 2^15, so a written 1 in BPL1PTH is
    // word $8000 -- the full address is $8000 + $2345.
    const int word_addr = 0x8000 + 0x2345;
    const int want_row = (word_addr >> 10) & 0x3FF;
    const int want_col = word_addr & 0x3FF;
    ckx("the row is the high half of the word address",
        row_at_ras, want_row);
    ckx("and the column is the low half", col_at_cas, want_col);
    ck("so they are different values", want_row != want_col);
    // AND THE ORDER. /RAS falling is what latches the row, so the row
    // has to have been on the pins ALREADY on the clock before the
    // strobe fell -- not driven out on the same edge. Checking only the
    // value at the edge passes a controller that changes both together,
    // which is a setup-time violation on real DRAM and was the first
    // implementation here.
    ckx("the row was already on the pins before /RAS fell",
        row_before_ras, want_row);

    // ---- THE CHIP RAM WRAP ---------------------------------------------------
    //
    // The default build is 512 KB, so word address $40000 and above
    // wrap. $40000 words is $80000 bytes.
    printf("\nthe chip RAM size decides which addresses wrap\n");
    reset_chip();
    wr(A_DMACON, SET | DMAEN | BPLEN);
    wr(A_DIWSTRT, 0x2C81); wr(A_DIWSTOP, 0xF4C1);
    wr(A_DDFSTRT, 0x0038); wr(A_DDFSTOP, 0x00D0);
    wr(A_BPLCON0, 0x1000);
    // Point a bitplane at word $00100 and record the pins.
    wr(A_BPL1PTH, 0x0000);
    wr(A_BPL1PTH + 1, 0x0200);           // word $100
    last_row = last_col = -1;
    for (int i = 0; i < 227 * 50; i++) colour();
    int low_row = last_row, low_col = last_col;

    // Now point it at word $40100 -- the same address plus 512 KB. On a
    // 512 KB Agnus that is the SAME memory.
    reset_chip();
    wr(A_DMACON, SET | DMAEN | BPLEN);
    wr(A_DIWSTRT, 0x2C81); wr(A_DIWSTOP, 0xF4C1);
    wr(A_DDFSTRT, 0x0038); wr(A_DDFSTOP, 0x00D0);
    wr(A_BPLCON0, 0x1000);
    // BPL1PTH's bits 4..0 are the pointer's bits 20..16, and the
    // pointer is a WORD address whose bit n has value 2^(n-1). So a
    // written bit 3 is pointer bit 19, which is word $40000 -- and
    // $40000 words is the 512 KB boundary. A written 1 would be word
    // $10000, which is 128 KB.
    wr(A_BPL1PTH, 0x0008);
    wr(A_BPL1PTH + 1, 0x0200);
    last_row = last_col = -1;
    for (int i = 0; i < 227 * 50; i++) colour();
    ckx("on a 512 KB Agnus, word $40100 is word $100 again (row)",
        last_row, low_row);
    ckx("and the same column", last_col, low_col);

    // ---- the generated clocks -------------------------------------------------
    printf("\nclock generation\n");
    reset_chip();
    int cpu_edges = 0, cck_edges = 0;
    int prev_cpu = top->clk_cpu, prev_cck = top->clk_cck;
    for (int i = 0; i < 64; i++) {
        clk1(false);
        if (top->clk_cpu && !prev_cpu) cpu_edges++;
        if (top->clk_cck && !prev_cck) cck_edges++;
        prev_cpu = top->clk_cpu; prev_cck = top->clk_cck;
    }
    ck("the CPU clock is generated", cpu_edges > 0);
    ck("the colour clock is generated", cck_edges > 0);
    ck("and the colour clock is slower than the CPU clock",
       cck_edges < cpu_edges);
    printf("       %d CPU edges and %d colour-clock edges in 64 clocks\n",
           cpu_edges, cck_edges);

    // ---- FMODE is not there either -------------------------------------------
    //
    // FMODE at $1FC is AGA's wide fetch. On a six-plane part the
    // register is not there, and a write to it must leave the fetch
    // alone: one word per plane per slot. A core that widened the fetch
    // anyway would write BPLxDAT four times per plane and Denise --
    // which has a 16-bit shifter -- would show the LAST of the four and
    // throw away three quarters of the picture.
    printf("\nan OCS part has no wide fetch\n");
    reset_chip();
    wr(A_DMACON, SET | DMAEN | BPLEN);
    wr(A_DIWSTRT, 0x2C81); wr(A_DIWSTOP, 0xF4C1);
    wr(A_DDFSTRT, 0x0038); wr(A_DDFSTOP, 0x00D0);
    wr(A_BPLCON0, 0x2000);               // two bitplanes
    wr(A_BPL1PTH, 0x0000); wr(A_BPL1PTH + 1, 0x1000);
    bpl_writes = 0;
    for (int i = 0; i < 227 * 60; i++) colour();
    int fetch_plain = bpl_writes;
    ck("bitplane data was fetched", fetch_plain > 0);

    reset_chip();
    wr(0x1FC >> 1, 0x0003);              // FMODE, if it existed
    wr(A_DMACON, SET | DMAEN | BPLEN);
    wr(A_DIWSTRT, 0x2C81); wr(A_DIWSTOP, 0xF4C1);
    wr(A_DDFSTRT, 0x0038); wr(A_DDFSTOP, 0x00D0);
    wr(A_BPLCON0, 0x2000);
    wr(A_BPL1PTH, 0x0000); wr(A_BPL1PTH + 1, 0x1000);
    bpl_writes = 0;
    for (int i = 0; i < 227 * 60; i++) colour();
    printf("       %d words fetched without FMODE, %d with it\n",
           fetch_plain, bpl_writes);
    ckx("and asking for a 64-bit fetch changes nothing",
        bpl_writes, fetch_plain);

    // ---- there is no programmable beam on an OCS part ---------------------------
    //
    // BEAMCON0 and the eleven beam registers are ECS. On an 8370 the
    // addresses are not registers at all, and a write to them does
    // nothing -- so a line stays 227 colour clocks however hard
    // software asks for something else. The check is the same shape as
    // the ECS one, and it is the ECS parameter that decides which
    // answer is right.
    printf("\nan OCS part has no programmable beam\n");
    reset_chip();
    wr(0x1C0 >> 1, 39);                  // HTOTAL, if it existed
    wr(0x1C8 >> 1, 19);                  // VTOTAL, if it existed
    wr(0x1DC >> 1, 0x0080 | 0x0020);     // BEAMCON0: VARBEAMEN | PAL
    {
        int n0 = line_starts;
        while (line_starts == n0) colour();          // align
        n0 = line_starts;
        int n = 0;
        for (; n < 8000 && line_starts == n0; n++) colour();
        ckx("a PAL line is still 227 colour clocks", n, 227);
    }

    // ---- the inner Agnus is still there ----------------------------------------
    //
    // One check only, to prove the wrapper did not break it. Agnus
    // itself is tested properly by its own testbenches.
    printf("\nthe Agnus inside still works\n");
    reset_chip();
    vertb_count = 0;
    colour(227 * 313);
    ck("a frame still produces a vertical blank", vertb_count > 0);

    // ---- BLTPRI, THROUGH THE REAL MEMORY ---------------------------------------
    //
    // Fat Agnus's DRAM controller answers a cycle on the sixth clock of the
    // eight, so a blitter that asked for its next cycle only AFTER the
    // answer missed the next colour clock, and the slot went to the CPU
    // whatever BLTPRI said. Elfmania (smol68k's A3000) sets BLTPRI so that
    // the CPU's next chip RAM read waits for the blit it just started, and
    // the CPU went straight through, writing the next blit's registers into
    // the middle of this one: bobs drawn from half-written pointers, and a
    // copper list written over. So: with a blit running and the CPU asking
    // every slot, BLTPRI keeps it out, five planes or none; with BLTPRI
    // clear it still gets a slot in four; and an A to D blit takes two
    // colour clocks a word, not three.
    printf("\nBLTPRI keeps the CPU out of a blit, through the DRAM controller\n");
    {
        // THE OVERRUN COUNT BELOW IS SAMPLED AFTER THE EDGE, which is right
        // for a client whose request is a pulse and wrong for the blitter,
        // whose request stays up until the answer: it sees its own grant
        // and the memory's latch of it together. So the blitter's runs are
        // not counted there, and counted before the edge instead -- which
        // is where the hardware evaluates grant against busy.
        int overruns_before = overruns;
        pre_overruns = 0;
        auto blit = [](bool nasty, int planes, bool cpu, int *slots) {
            reset_chip();
            wr(A_DMACON, SET | DMAEN | BPLEN | 0x40 | (nasty ? 0x400 : 0));
            wr(A_DIWSTRT, 0x2C81); wr(A_DIWSTOP, 0xF4C1);
            wr(A_DDFSTRT, 0x0038); wr(A_DDFSTOP, 0x00D0);
            wr(A_BPLCON0, (uint16_t)((planes << 12) | 0x200));
            colour(227 * 0x40);                       // into the display
            wr(0x040 >> 1, 0x09F0); wr(0x042 >> 1, 0);
            wr(0x044 >> 1, 0xFFFF); wr(0x046 >> 1, 0xFFFF);
            wr(0x050 >> 1, 0); wr(0x052 >> 1, 0x0800);
            wr(0x054 >> 1, 0); wr(0x056 >> 1, 0x1000);
            wr(0x064 >> 1, 0); wr(0x066 >> 1, 0);
            top->cpu_req = cpu ? 1 : 0;
            cpu_slots = 0;
            wr(0x058 >> 1, (3 << 6) | 20);            // 3 lines of 20 words
            int n = 0;
            for (; n < 4000; n++) {
                colour();
                top->cpu_addr = A_DMACONR; top->eval();
                bool busy = (top->dout >> 14) & 1;
                top->cpu_addr = 0; top->eval();
                if (!busy) break;
            }
            top->cpu_req = 0;
            *slots = cpu_slots;
            return n;
        };
        int sl;
        int t0 = blit(true, 0, false, &sl);
        printf("       60 words, no display, BLTPRI: %d colour clocks\n", t0);
        ck("an A to D blit takes two colour clocks a word, not three", t0 >= 120 && t0 <= 135);
        for (int planes = 0; planes <= 5; planes += (planes == 0 ? 3 : 1)) {
            int n = blit(true, planes, true, &sl);
            char w[120];
            snprintf(w, sizeof w, "BLTPRI, %d planes: the CPU is refused every slot of a %d-clock blit (got %d)", planes, n, sl);
            ck(w, sl <= 1);
        }
        int n = blit(false, 3, true, &sl);
        char w[120];
        snprintf(w, sizeof w, "BLTPRI clear, 3 planes: the CPU gets a slot in four, %d of %d", sl, n);
        ck(w, sl >= n / 5 && sl <= n / 3);
        ckx("and no slot was granted while the memory was still busy with the last", pre_overruns, 0);
        overruns = overruns_before;
    }

    // And nothing was lost along the way: a slot granted while the
    // memory was still busy loses a fetch, and the whole run is
    // supposed to be free of them.
    ckx("no DMA slot outran the memory", overruns, 0);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
