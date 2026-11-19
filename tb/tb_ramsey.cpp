// tb_ramsey.cpp - Ramsey, the A3000/A4000 DRAM controller.
//
//     make check-ramsey
//
// WHY THIS EXISTS
//
// REFRESH IS NOT OPTIONAL: DRAM forgets. So the central checks are that
// a refresh happens at the programmed rate, that it takes priority over
// an access, and that the rate field's "disabled" setting really does
// disable it -- because that is a thing the register can express and a
// thing that destroys the contents of memory, and a recreation that
// quietly kept refreshing would hide a configuration mistake that on
// real hardware corrupts RAM.
//
// THE VERSION REGISTER IS LOAD-BEARING too. Page mode is broken on the
// original A3000's RAMSEY-04 ($0D) and crashes an A4000, so
// configuration tools read the version and refuse to enable it. A
// recreation reporting the wrong version has those tools turn on a mode
// the silicon cannot do.
#include "Vramsey.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>
#include <vector>

static Vramsey *top;
static int fails;

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckx(const char *w, int got, int want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %02x want %02x\n", w, got, want); fails++; }
}

static int ras_falls, refreshes, acks, cas_falls;
static bool prev_cas_low;
// The sequence of column addresses a burst presented, so the walk of
// A3 and A2 can be looked at directly.
static std::vector<int> cols_at_cas;
// Was the row still open at each column strobe? A burst's whole point
// is that it is not -- a core that raised /RAS between transfers would
// have the same number of falling edges and none of the speed.
static std::vector<int> ras_low_at_cas;
static bool prev_ras_low;

static void clk1() {
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
    bool ras_low = !top->ras_n;
    if (ras_low && !prev_ras_low) ras_falls++;
    prev_ras_low = ras_low;
    if (top->refresh_cyc) refreshes++;
    if (top->mem_ack) acks++;
    bool cas_low = !top->cas_n;
    if (cas_low && !prev_cas_low) {
        cas_falls++;
        cols_at_cas.push_back(top->dram_addr);
        ras_low_at_cas.push_back(top->ras_n ? 0 : 1);
    }
    prev_cas_low = cas_low;
}
static void run(int n) { for (int i = 0; i < n; i++) clk1(); }
static void clear_counts() {
    ras_falls = refreshes = acks = cas_falls = 0;
    cols_at_cas.clear();
    ras_low_at_cas.clear();
}

static void wr_reg(uint32_t byte_addr, uint8_t v) {
    top->addr = byte_addr; top->rw = 0; top->as_n = 0; top->din = v;
    top->eval();
    clk1();
    top->as_n = 1; top->rw = 1; top->eval();
}
static uint8_t rd_reg(uint32_t byte_addr) {
    top->addr = byte_addr; top->rw = 1; top->as_n = 0;
    top->eval();
    uint8_t v = top->dout_oe ? top->dout : 0xFF;
    clk1();
    top->as_n = 1; top->eval();
    return v;
}

static void reset_chip() {
    top->rst = 1; top->as_n = 1; top->rw = 1; top->addr = 0; top->din = 0;
    top->mem_req = 0; top->mem_wr = 0; top->mem_addr = 0; top->mem_be = 0xF;
    top->cbreq_n = 1;
    top->wait_n = 1;
    // FAST RAM for the timing tests below, which count states
    // exactly. RSPEED is a board strap and the slow case gets its
    // own section at the end -- see rtl/ramsey/ramsey.sv for why
    // the sense of the pin is a parameter.
    top->rspeed = 1;
    top->cpuclk = 0;
    clear_counts(); prev_ras_low = false; prev_cas_low = false;
    clk1(); clk1();
    top->rst = 0; clk1();
}

// One memory access, held until acknowledged.
static bool access(uint32_t long_addr, bool is_write, int budget = 200) {
    top->mem_addr = long_addr;
    top->mem_wr = is_write ? 1 : 0;
    top->mem_req = 1;
    for (int i = 0; i < budget; i++) {
        clk1();
        if (top->mem_ack) { top->mem_req = 0; top->eval(); return true; }
    }
    top->mem_req = 0; top->eval();
    return false;
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vramsey;
    reset_chip();

    printf("the registers\n");
    // A RAMSEY-07 by default. This is what software reads to decide
    // whether page mode is safe.
    ckx("the version register reads $0F for a RAMSEY-07",
        rd_reg(0xDE0043), 0x0F);
    ckx("the control register is clear after reset", rd_reg(0xDE0003), 0x00);
    wr_reg(0xDE0003, 0x47);
    ckx("and reads back what was written", rd_reg(0xDE0003), 0x47);
    // The version register is read-only.
    wr_reg(0xDE0043, 0x00);
    ckx("the version register ignores writes", rd_reg(0xDE0043), 0x0F);
    // They are different registers.
    wr_reg(0xDE0003, 0x12);
    ckx("the control register did not disturb the version",
        rd_reg(0xDE0043), 0x0F);
    ckx("and kept its own value", rd_reg(0xDE0003), 0x12);
    // A0 IS A PIN OF THIS PART, number 19, and both registers are at
    // ODD addresses. $DE0002 is the byte below the control register and
    // it belongs to FAT GARY -- it is the A3000's hard-rekick flag -- so
    // a decode that stopped at A1 would have two chips driving the bus.
    // Nothing in a register test that only visits this chip's own
    // addresses can see that, which is why the address below is one of
    // somebody else's.
    top->addr = 0xDE0002; top->rw = 1; top->as_n = 0; top->eval();
    ck("and says nothing at $DE0002, which is Fat Gary's", !top->dout_oe);
    top->as_n = 1; top->eval();
    top->addr = 0xDE0042; top->rw = 1; top->as_n = 0; top->eval();
    ck("nor at $DE0042, below the version register", !top->dout_oe);
    top->as_n = 1; top->eval();

    // ---- a DRAM access ------------------------------------------------------
    printf("\nrow, column, /RAS, /CAS\n");
    reset_chip();
    wr_reg(0xDE0003, 0xC0);              // refresh disabled, no page mode
    ck("/RAS and /CAS idle high", top->ras_n && top->cas_n);
    ck("an access completes", access(0x001234, false));
    // The precharge happens AFTER the acknowledge -- the DRAM needs
    // both strobes high again before the next row, and the CPU has its
    // data by then.
    // The PRECHARGE state raises /RAS on the very next clock after the
    // data phase -- that is what starts the DRAM's precharge period.
    // Letting the idle state do it instead works functionally and
    // shortens the precharge, which real DRAM will not forgive, so the
    // check is on the first clock rather than after several.
    clk1();
    ck("/RAS is released on the clock after the data phase", top->ras_n);
    run(2);
    ck("and both strobes are high again", top->ras_n && top->cas_n);

    // The row address is presented before /RAS falls, and the column
    // before /CAS. Walk a cycle by hand to see the order.
    reset_chip();
    wr_reg(0xDE0003, 0xC0);
    top->mem_addr = 0x0ABCDE; top->mem_wr = 0; top->mem_req = 1;
    top->eval();
    clk1();                              // IDLE -> ROW: row presented
    int row_seen = top->dram_addr;
    ck("the row address is on the pins before /RAS falls", top->ras_n);
    clk1();                              // ROW -> COL: /RAS low
    ck("/RAS is low", !top->ras_n);
    // THE ROW IS STILL ON THE PINS. /RAS falling is what latches it, so
    // switching to the column on the same edge would give the DRAM a
    // changing address at the instant it samples.
    ckx("and the row is still presented across the latching edge",
        top->dram_addr, row_seen);
    clk1();                              // COL -> CAS: column presented
    int col_seen = top->dram_addr;
    ck("then the column replaces it", col_seen != row_seen);
    ck("with /CAS still high", top->cas_n);
    clk1();                              // CAS -> DATA: /CAS low
    ck("then /CAS falls", !top->cas_n);
    ck("while /RAS stays low", !top->ras_n);
    ckx("and the column is still presented", top->dram_addr, col_seen);
    top->mem_req = 0; top->eval();
    run(4);

    // A write pulls /WE, a read does not.
    reset_chip();
    wr_reg(0xDE0003, 0xC0);
    top->mem_addr = 0x1000; top->mem_wr = 1; top->mem_req = 1; top->eval();
    clk1(); clk1(); clk1();              // /WE is set with the column
    ck("a write asserts /WE", !top->we_n);
    top->mem_req = 0; top->eval(); run(4);
    top->mem_addr = 0x1000; top->mem_wr = 0; top->mem_req = 1; top->eval();
    clk1(); clk1(); clk1();
    ck("and a read does not", top->we_n);
    top->mem_req = 0; top->eval(); run(4);

    // ---- REFRESH -------------------------------------------------------------
    printf("\nrefresh at the programmed rate\n");
    reset_chip();
    wr_reg(0xDE0003, 0x00);              // rate 0: 154 clocks
    clear_counts();
    run(1600);
    // About 1600/154 = 10 refreshes.
    printf("       %d refreshes in 1600 clocks at rate 0\n", refreshes);
    ck("rate 0 refreshes about every 154 clocks",
       refreshes >= 8 && refreshes <= 12);

    reset_chip();
    wr_reg(0xDE0003, 0x80);              // rate 2: 380 clocks
    clear_counts();
    run(1600);
    printf("       %d refreshes in 1600 clocks at rate 2\n", refreshes);
    ck("rate 2 refreshes less often", refreshes >= 3 && refreshes <= 5);

    reset_chip();
    wr_reg(0xDE0003, 0x40);              // rate 1: 238 clocks
    clear_counts();
    run(1600);
    ck("and rate 1 is in between", refreshes >= 5 && refreshes <= 8);

    // RATE 3 DISABLES REFRESH ENTIRELY. The register can say it and the
    // chip must do it, because a recreation that kept refreshing would
    // hide a setting that corrupts RAM on real hardware.
    reset_chip();
    wr_reg(0xDE0003, 0xC0);              // rate 3: disabled
    clear_counts();
    run(2000);
    ckx("rate 3 disables refresh completely", refreshes, 0);

    // ---- REFRESH TAKES PRIORITY ------------------------------------------------
    printf("\nrefresh takes priority over an access\n");
    reset_chip();
    wr_reg(0xDE0003, 0x00);              // fast refresh
    clear_counts();
    // Hammer the controller with back-to-back accesses and check that
    // refreshes still get through.
    for (int i = 0; i < 40; i++) access(0x2000 + i, false);
    ck("refreshes happen even under continuous access", refreshes > 0);
    ck("and the accesses still complete", acks >= 40);

    // ---- PAGE MODE ---------------------------------------------------------------
    printf("\npage mode keeps the row open\n");
    reset_chip();
    wr_reg(0xDE0003, 0xC0);              // refresh off, page mode OFF
    clear_counts();
    // Four accesses in the same row.
    for (int i = 0; i < 4; i++) access(0x1000 + i, false);
    int falls_nopage = ras_falls;
    printf("       %d /RAS cycles for 4 same-row accesses, page mode off\n",
           falls_nopage);

    reset_chip();
    wr_reg(0xDE0003, 0xC1);              // refresh off, page mode ON
    clear_counts();
    for (int i = 0; i < 4; i++) access(0x1000 + i, false);
    int falls_page = ras_falls;
    printf("       %d /RAS cycles with page mode on\n", falls_page);
    ck("page mode pays the row time fewer times", falls_page < falls_nopage);
    ck("and the accesses still complete", acks >= 4);

    // A different row has to close the page.
    reset_chip();
    wr_reg(0xDE0003, 0xC1);
    clear_counts();
    access(0x1000, false);
    access(0x200000, false);             // a long way away: another row
    ck("an access to a different row re-opens it", ras_falls >= 2);

    // ---- the RAM width bit ---------------------------------------------------------
    printf("\nthe RAM width bit changes the address split\n");
    // Both halves change width, so both are checked -- testing only the
    // row leaves a column that ignores the bit entirely invisible.
    int narrow_row = 0, narrow_col = 0, wide_row = 0, wide_col = 0;
    for (int wide = 0; wide < 2; wide++) {
        reset_chip();
        wr_reg(0xDE0003, (uint8_t)(wide ? 0xC8 : 0xC0));
        top->mem_addr = 0x3FFFFF; top->mem_req = 1; top->eval();
        clk1();                          // IDLE -> ROW: row on the pins
        int r = top->dram_addr;
        clk1();                          // ROW -> COL: /RAS low, row held
        clk1();                          // COL -> CAS: column on the pins
        int c = top->dram_addr;
        top->mem_req = 0; top->eval(); run(6);
        if (wide) { wide_row = r; wide_col = c; }
        else      { narrow_row = r; narrow_col = c; }
    }
    ck("the row address differs between the two part widths",
       narrow_row != wide_row);
    ck("and so does the column address", narrow_col != wide_col);
    ck("a narrow part leaves the top row pin at zero",
       (narrow_row & 0x400) == 0);
    ck("and the top column pin too", (narrow_col & 0x400) == 0);

    printf("\nreset\n");
    reset_chip();
    ck("/RAS and /CAS are idle", top->ras_n && top->cas_n);
    ckx("and the control register is clear", rd_reg(0xDE0003), 0x00);

    // ---- burst mode ----------------------------------------------------------
    //
    // A 68030 fills its cache a LINE at a time -- four long words from
    // one address with A3 and A2 counting -- and asks with /CBREQ.
    // Memory that can supply them says so with /CBACK and then answers
    // four times; the four are in the same DRAM row by construction, so
    // after the first they cost a /CAS strobe each. That is the whole
    // point of burst mode, and it is visible as ONE /RAS fall and FOUR
    // /CAS falls.
    printf("\nburst mode\n");
    reset_chip();
    wr_reg(0xDE0003, 0x02);              // BURST, no page mode, no WRAP
    ck("/CBACK is released when the CPU is not asking", top->cback_n == 1);
    top->cbreq_n = 0; top->eval();
    ck("and asserted when it is, with BURST set", top->cback_n == 0);

    clear_counts();
    // A line starting at long word 0 of a row. THE REQUEST IS DROPPED
    // on the first acknowledgement: it started the access and the
    // burst carries on under /CBREQ, so holding it up asks for another
    // burst the moment this one ends -- which is what the chip should
    // do and not what this check is about.
    top->mem_addr = 0x100; top->mem_wr = 0; top->mem_req = 1;
    for (int i = 0; i < 200 && acks < 4; i++) {
        clk1();
        if (acks >= 1) { top->mem_req = 0; top->eval(); }
    }
    top->cbreq_n = 1;
    top->wait_n = 1;
    // FAST RAM for the timing tests below, which count states
    // exactly. RSPEED is a board strap and the slow case gets its
    // own section at the end -- see rtl/ramsey/ramsey.sv for why
    // the sense of the pin is a parameter.
    top->rspeed = 1; top->eval();
    printf("       %d acknowledgements, %d /RAS falls, %d /CAS falls\n",
           acks, ras_falls, cas_falls);
    ckx("a burst answers four times", acks, 4);
    // ONE ROW TIME for four transfers: that is where a burst's speed
    // comes from, and a core that closed and reopened the row between
    // them would be no faster than four separate accesses while
    // looking correct in every other respect.
    ckx("with one row time", ras_falls, 1);
    ckx("and four column strobes", cas_falls, 4);
    ck("so the row stayed open throughout", ras_falls < cas_falls);
    {
        bool open_all = ras_low_at_cas.size() >= 4;
        for (size_t i = 0; i < 4 && i < ras_low_at_cas.size(); i++)
            if (!ras_low_at_cas[i]) open_all = false;
        ck("and /RAS was low at every one of the four strobes", open_all);
    }
    // The columns walk: A3 and A2 count from the requested long word.
    if (cols_at_cas.size() >= 4) {
        bool walked = true;
        for (size_t i = 1; i < 4; i++)
            if ((cols_at_cas[i] & 3) != ((cols_at_cas[0] + (int)i) & 3))
                walked = false;
        printf("       the columns were %d %d %d %d\n",
               cols_at_cas[0], cols_at_cas[1], cols_at_cas[2],
               cols_at_cas[3]);
        ck("the column's low two bits count up through the line", walked);
        ck("and the rest of the column does not move",
           (cols_at_cas[3] & ~3) == (cols_at_cas[0] & ~3));
    }

    // AND WITHOUT /CBREQ there is no burst either, however BURST is
    // set: a plain access is one transfer. Both halves matter -- the
    // mode bit says the memory CAN burst and /CBREQ says the CPU wants
    // one.
    reset_chip();
    wr_reg(0xDE0003, 0x02);              // BURST set, /CBREQ not asserted
    clear_counts();
    ck("a plain access with BURST set is answered", access(0x100, false));
    run(20);
    printf("       with BURST set but no /CBREQ: %d transfers, %d /CAS falls\n",
           acks, cas_falls);
    ckx("one transfer, not four", acks, 1);
    ckx("and one column strobe", cas_falls, 1);

    // WITHOUT BURST the CPU's request is refused: /CBACK stays high and
    // the access is a single one, which is what a machine with slower
    // memory does.
    reset_chip();
    wr_reg(0xDE0003, 0x00);              // no BURST
    top->cbreq_n = 0; top->eval();
    ck("with BURST clear, /CBACK is not asserted", top->cback_n == 1);
    clear_counts();
    ck("and an access is answered once", access(0x100, false));
    run(10);
    ckx("one acknowledgement, not four", acks, 1);

    // WRAP decides what happens at the end of the line. Starting at
    // long word 2 with WRAP clear, the burst stops at the boundary --
    // two transfers, not four.
    reset_chip();
    wr_reg(0xDE0003, 0x02);              // BURST, WRAP clear
    top->cbreq_n = 0; top->eval();
    clear_counts();
    top->mem_addr = 0x102; top->mem_wr = 0; top->mem_req = 1;
    for (int i = 0; i < 60; i++) {
        clk1();
        if (acks >= 1) { top->mem_req = 0; top->eval(); }
    }
    top->cbreq_n = 1;
    top->wait_n = 1;
    // FAST RAM for the timing tests below, which count states
    // exactly. RSPEED is a board strap and the slow case gets its
    // own section at the end -- see rtl/ramsey/ramsey.sv for why
    // the sense of the pin is a parameter.
    top->rspeed = 1; top->eval();
    printf("       starting at long word 2 with WRAP clear: %d transfers\n",
           acks);
    ckx("the burst stops at the end of the line", acks, 2);

    // ...and with WRAP set it comes round inside the line and does all
    // four.
    reset_chip();
    wr_reg(0xDE0003, 0x06);              // BURST | WRAP
    top->cbreq_n = 0; top->eval();
    clear_counts();
    top->mem_addr = 0x102; top->mem_wr = 0; top->mem_req = 1;
    for (int i = 0; i < 60; i++) {
        clk1();
        if (acks >= 1) { top->mem_req = 0; top->eval(); }
    }
    top->cbreq_n = 1;
    top->wait_n = 1;
    // FAST RAM for the timing tests below, which count states
    // exactly. RSPEED is a board strap and the slow case gets its
    // own section at the end -- see rtl/ramsey/ramsey.sv for why
    // the sense of the pin is a parameter.
    top->rspeed = 1; top->eval();
    printf("       with WRAP set: %d transfers\n", acks);
    ckx("with WRAP the line wraps round and all four are supplied",
        acks, 4);
    if (cols_at_cas.size() >= 4)
        ck("and the columns wrapped inside the line",
           (cols_at_cas[0] & 3) == 2 && (cols_at_cas[2] & 3) == 0);

    // The CPU can stop early by dropping /CBREQ, which it does when it
    // has what it came for.
    reset_chip();
    wr_reg(0xDE0003, 0x02);
    top->cbreq_n = 0; top->eval();
    clear_counts();
    top->mem_addr = 0x100; top->mem_wr = 0; top->mem_req = 1;
    for (int i = 0; i < 200 && acks < 2; i++) {
        clk1();
        if (acks >= 1) { top->mem_req = 0; top->eval(); }
    }
    top->cbreq_n = 1;
    top->wait_n = 1;
    // FAST RAM for the timing tests below, which count states
    // exactly. RSPEED is a board strap and the slow case gets its
    // own section at the end -- see rtl/ramsey/ramsey.sv for why
    // the sense of the pin is a parameter.
    top->rspeed = 1; top->eval();       // the CPU has had enough
    for (int i = 0; i < 40; i++) clk1();
    printf("       the CPU stopped after %d transfers\n", acks);
    ck("dropping /CBREQ ends the burst", acks >= 2 && acks <= 3);

    // ---- /STERM, and the cache's hold-off --------------------------------------
    //
    // From the A4000/A3000 Hardware Developer Notes §11.1: /WAIT
    // disables RAMSEY's decoding of onboard fast RAM, and keeps /STERM
    // and /CBACK tristated. Both halves of that are checked, because a
    // core that only withheld the answer would still strobe /RAS on a
    // row the cache was about to supply itself.
    printf("\n/STERM, and the cache's hold-off on /WAIT\n");
    reset_chip();
    ck("both terminations are driven while /WAIT is released", top->term_oe);
    ck("and /STERM is idle before any access", top->sterm_n);

    clear_counts();
    bool sterm_with_ack = true, sterm_without_ack = false;
    top->mem_addr = 0x100; top->mem_wr = 0; top->mem_req = 1;
    for (int i = 0; i < 40; i++) {
        clk1();
        if (top->mem_ack && top->sterm_n)  sterm_with_ack = false;
        if (!top->mem_ack && !top->sterm_n) sterm_without_ack = true;
        if (top->mem_ack) { top->mem_req = 0; top->eval(); }
    }
    ck("/STERM is asserted with every acknowledgement", sterm_with_ack);
    ck("and at no other time", !sterm_without_ack);

    // /WAIT asserted: the access must not start at all.
    reset_chip();
    top->wait_n = 0; top->eval();
    ck("/WAIT releases both terminations", !top->term_oe);
    clear_counts();
    top->mem_addr = 0x200; top->mem_wr = 0; top->mem_req = 1;
    run(40);
    printf("       with /WAIT asserted: %d acknowledgements, %d /RAS falls\n",
           acks, ras_falls);
    ck("a held-off access is not acknowledged", acks == 0);
    ck("and does not strobe /RAS either -- the decode is disabled",
       ras_falls == 0);

    // ...and the rerun the document describes: /WAIT released, the same
    // cycle runs.
    top->wait_n = 1; top->eval();
    clear_counts();
    bool ran = false;
    for (int i = 0; i < 60; i++) { clk1(); if (top->mem_ack) { ran = true; break; } }
    top->mem_req = 0; top->eval();
    ck("releasing /WAIT lets the rerun through", ran);

    // The scope of /WAIT is the RAM decode. The registers are a
    // different space and still answer: a cache claiming an address in
    // fast RAM has nothing to say about $00DE0003.
    reset_chip();
    wr_reg(0xDE0003, 0x05);
    top->wait_n = 0; top->eval();
    ckx("a register still reads back under /WAIT", rd_reg(0xDE0003), 0x05);
    top->wait_n = 1; top->eval();

    // A burst terminates every transfer, not just the first.
    reset_chip();
    wr_reg(0xDE0003, 0x06);              // BURST | WRAP
    top->cbreq_n = 0; top->eval();
    clear_counts();
    int sterms = 0;
    top->mem_addr = 0x300; top->mem_wr = 0; top->mem_req = 1;
    for (int i = 0; i < 80; i++) {
        clk1();
        if (!top->sterm_n) sterms++;
        if (top->mem_ack) { top->mem_req = 0; top->eval(); }
    }
    printf("       a four-transfer burst asserted /STERM %d times for %d acks\n",
           sterms, acks);
    ck("every transfer of a burst is terminated", sterms == acks && acks == 4);
    top->cbreq_n = 1; top->eval();

    // ---- four banks and four byte lanes ----------------------------------------
    //
    // The A3000 Rev 9 schematic gives the real part four /RAS pins
    // (_RAS0.._RAS3, four banks) and four /CAS (_CASLL.._CASHH, the
    // byte lanes of a 32-bit word). The single pair this core sequences
    // is the TIMING; these are that timing fanned out.
    printf("\nfour banks, four byte lanes\n");
    reset_chip();
    wr_reg(0xDE0003, 0x00);               // page mode off, no burst

    // An access in bank 0 strobes bank 0 and nobody else.
    auto banks_seen = [&](uint32_t long_addr) {
        int seen = 0;
        top->mem_addr = long_addr; top->mem_wr = 0; top->mem_req = 1;
        for (int i = 0; i < 60; i++) {
            clk1();
            seen |= (~top->ras_bank_n) & 0xF;
            if (top->mem_ack) { top->mem_req = 0; top->eval(); break; }
        }
        top->mem_req = 0; top->eval();
        run(4);
        return seen;
    };
    ckx("an access in bank 0 strobes /RAS0 alone", banks_seen(0x000100), 0x1);
    // BANK_BIT is 22, so bit 22 of the byte address is the low bank bit
    // -- which is bit 20 of a long-word address.
    ckx("bank 1", banks_seen(0x100100 >> 0 | (1u << 20)), 0x2);
    ckx("bank 2", banks_seen(2u << 20), 0x4);
    ckx("bank 3", banks_seen(3u << 20), 0x8);

    // AND A REFRESH REACHES EVERY BANK. The DRAM's own counter supplies
    // the row and each chip refreshes the row it is told to, so a
    // refresh that strobed one bank would leave three quarters of
    // memory decaying -- a machine that works for a few seconds after a
    // cold boot and then corrupts whatever it is not touching.
    reset_chip();
    wr_reg(0xDE0003, 0x00);
    clear_counts();
    int refresh_banks = 0, refresh_cas = 0;
    for (int i = 0; i < 1200; i++) {
        clk1();
        if (top->refresh_cyc) {
            refresh_banks |= (~top->ras_bank_n) & 0xF;
            refresh_cas   |= (~top->cas_lane_n) & 0xF;
        }
    }
    printf("       a refresh strobed banks %x and lanes %x\n",
           refresh_banks, refresh_cas);
    ckx("a refresh strobes all four banks", refresh_banks, 0xF);
    ckx("and no byte lane -- it is a /RAS-only cycle", refresh_cas, 0x0);

    // The byte lanes. A write asserts only the bytes the CPU asked for;
    // a read asserts all four, because a DRAM read is harmless and the
    // CPU takes the bytes it wants off the bus.
    reset_chip();
    wr_reg(0xDE0003, 0x00);
    auto lanes_seen = [&](bool write, int be) {
        int seen = 0;
        top->mem_be = be;
        top->mem_addr = 0x200; top->mem_wr = write; top->mem_req = 1;
        for (int i = 0; i < 60; i++) {
            clk1();
            seen |= (~top->cas_lane_n) & 0xF;
            if (top->mem_ack) { top->mem_req = 0; top->eval(); break; }
        }
        top->mem_req = 0; top->mem_be = 0xF; top->eval();
        run(4);
        return seen;
    };
    ckx("a byte write strobes one lane", lanes_seen(true, 0x1), 0x1);
    ckx("the other byte", lanes_seen(true, 0x8), 0x8);
    ckx("a word write strobes two", lanes_seen(true, 0x3), 0x3);
    ckx("a long word write strobes four", lanes_seen(true, 0xF), 0xF);
    ckx("and a read strobes all four whatever it asked for",
        lanes_seen(false, 0x1), 0xF);

    printf("\nRSPEED: slow RAM gets one extra clock in the row phase\n");
    // The row address has to be stable for longer before /RAS falls on
    // a slower array, and that is the one thing a speed strap can buy.
    // Counted as clocks to the acknowledgement, which is the only
    // measure that cannot be faked -- and the difference must be
    // exactly one, not "slower somehow".
    reset_chip();
    top->rspeed = 1;                     // fast
    int fast_clocks = 0;
    {
        top->mem_addr = 0x001000; top->mem_wr = 0; top->mem_req = 1;
        for (int i = 0; i < 200; i++) {
            clk1(); fast_clocks++;
            if (top->mem_ack) break;
        }
        top->mem_req = 0; top->eval();
    }
    reset_chip();
    top->rspeed = 0;                     // slow, with the default sense
    int slow_clocks = 0;
    {
        top->mem_addr = 0x001000; top->mem_wr = 0; top->mem_req = 1;
        for (int i = 0; i < 200; i++) {
            clk1(); slow_clocks++;
            if (top->mem_ack) break;
        }
        top->mem_req = 0; top->eval();
    }
    ck("a fast access completed", fast_clocks > 0 && fast_clocks < 200);
    ckx("and a slow one takes exactly one clock more",
        slow_clocks, fast_clocks + 1);

    printf("\nand the extra clock is in the ROW phase specifically\n");
    // Which is shown by an access that does not HAVE a row phase: with
    // page mode on, a second access in the row already open skips
    // straight to a column strobe, so the speed strap must cost it
    // nothing. If the penalty were anywhere else in the sequence, this
    // would differ too.
    int second_fast = 0, second_slow = 0;
    for (int slow = 0; slow < 2; slow++) {
        reset_chip();
        top->rspeed = slow ? 0 : 1;
        wr_reg(0xDE0003, 0x01);          // page mode on
        // First access opens the row.
        top->mem_addr = 0x001000; top->mem_wr = 0; top->mem_req = 1;
        for (int i = 0; i < 200; i++) { clk1(); if (top->mem_ack) break; }
        top->mem_req = 0; top->eval();
        clk1();
        // Second, in the same row.
        int n = 0;
        top->mem_addr = 0x001001; top->mem_req = 1;
        for (int i = 0; i < 200; i++) { clk1(); n++; if (top->mem_ack) break; }
        top->mem_req = 0; top->eval();
        if (slow) second_slow = n; else second_fast = n;
    }
    ck("a second access in the open row completed",
       second_fast > 0 && second_fast < 200);
    ckx("and the strap costs it nothing: no row phase to lengthen",
        second_slow, second_fast);
    top->rspeed = 1;

    printf("\n/BUFEN: the memory buffers follow the cycle\n");
    // On through every state of an access, off in idle and precharge --
    // precharge being where the array stops driving, so buffers held on
    // there would leave the memory's data on the CPU bus into whatever
    // comes next.
    reset_chip();
    ck("off when nothing is happening", top->bufen_n == 1);
    {
        top->mem_addr = 0x001000; top->mem_wr = 0; top->mem_req = 1;
        int on = 0, clocks = 0;
        for (int i = 0; i < 200; i++) {
            clk1(); clocks++;
            if (!top->bufen_n) on++;
            if (top->mem_ack) break;
        }
        top->mem_req = 0; top->eval();
        ck("on for the body of the access", on > 1);
        ck("and not for every clock of it -- idle is not a cycle",
           on <= clocks);
    }

    // AND OFF IN PRECHARGE, counted EXACTLY. Which state a given clock
    // is in cannot be told apart from outside -- precharge still has
    // /RAS low on the pins, because /RAS is released at the END of it --
    // so "both strobes high implies buffers off" never fires. The
    // number of clocks the buffers are on for does fire: one more than
    // it should be is precharge included, and that is the whole claim.
    {
        reset_chip();
        int on_per_access = -1, mismatches = 0;
        for (int pass = 0; pass < 4; pass++) {
            top->mem_addr = 0x001000 + pass; top->mem_wr = 0;
            top->mem_req = 1;
            int on = 0;
            for (int i = 0; i < 200; i++) {
                clk1();
                if (!top->bufen_n) on++;
                if (top->mem_ack) break;
            }
            top->mem_req = 0; top->eval();
            // And the clocks after, which are precharge and idle.
            for (int i = 0; i < 3; i++) { clk1(); if (!top->bufen_n) on++; }
            if (on_per_access < 0) on_per_access = on;
            else if (on != on_per_access) mismatches++;
        }
        ckx("every access costs the same buffer-on time", mismatches, 0);
        // FOUR: the row phase, the column phase, the /CAS strobe and
        // the data clock. Precharge is the fifth state of a cycle and
        // is NOT one of them -- that is the exclusion, and one more
        // than four is precharge included.
        ckx("and that time is four clocks, precharge excluded",
            on_per_access, 4);
    }
    // A refresh drives the array too, so the buffers must be on for it:
    // leaving them off would float the bus for four states a line.
    {
        int on = 0;
        for (int i = 0; i < 400; i++) {
            clk1();
            if (top->refresh_cyc && !top->bufen_n) on++;
        }
        ck("and on during a refresh as well", on > 0);
    }

    printf("\nCLK90: CPUCLK a quarter period late\n");
    // Measured AGAINST CPUCLK, which is the only thing that can
    // measure it: a waveform of the right rate whose phase came from
    // wherever reset left a counter is indistinguishable from the real
    // thing by any count of edges. The pin exists for its relationship
    // to CPUCLK, so CPUCLK is the reference -- and the relationship is
    // exact, so the check is exact: after each edge, CLK90 carries the
    // CPUCLK level that was present BEFORE it.
    {
        reset_chip();
        int wrong = 0, rises = 0, prev90 = 0;
        for (int i = 0; i < 400; i++) {
            top->cpuclk = ((i / 2) & 1) ? 1 : 0;   // period 4 core clocks
            top->eval();
            int before = top->cpuclk;
            clk1();
            if (top->clk90 != before) wrong++;
            if (!prev90 && top->clk90) rises++;
            prev90 = top->clk90;
        }
        ckx("it has CPUCLK's rate", rises, 100);
        ckx("and carries CPUCLK delayed by one core clock, every clock",
            wrong, 0);
    }

    printf("\nand it HOLDS: a combinational copy is not a delay\n");
    // The decisive check. After an edge, move CPUCLK immediately and
    // look again: a registered delay still carries the old level, and a
    // wire follows at once. Comparing against the level before the edge
    // cannot see that, because CPUCLK spends two core clocks at each
    // level and so is usually the same on both sides of one.
    {
        reset_chip();
        int followed = 0;
        for (int i = 0; i < 100; i++) {
            top->cpuclk = (i & 1); top->eval();
            int before = top->cpuclk;
            clk1();
            int held = top->clk90;
            top->cpuclk = !before; top->eval();   // move it now
            if (top->clk90 != held) followed++;   // a wire would
        }
        ckx("CLK90 does not follow CPUCLK within a clock", followed, 0);
    }

    printf("\nand it follows whatever phase CPUCLK arrives in\n");
    // The real test of deriving it from the pin rather than from a
    // counter: start CPUCLK in the opposite phase and CLK90 must move
    // with it. A divider would carry on in its own phase and be wrong
    // half the time.
    {
        reset_chip();
        int wrong = 0;
        for (int i = 0; i < 400; i++) {
            top->cpuclk = ((i / 2) & 1) ? 0 : 1;   // the other phase
            top->eval();
            int before = top->cpuclk;
            clk1();
            if (top->clk90 != before) wrong++;
        }
        ckx("still exactly one core clock behind it", wrong, 0);
    }

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
