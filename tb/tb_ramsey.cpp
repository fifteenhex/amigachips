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

static int ras_falls, refreshes, acks;
static bool prev_ras_low;

static void clk1() {
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
    bool ras_low = !top->ras_n;
    if (ras_low && !prev_ras_low) ras_falls++;
    prev_ras_low = ras_low;
    if (top->refresh_cyc) refreshes++;
    if (top->mem_ack) acks++;
}
static void run(int n) { for (int i = 0; i < n; i++) clk1(); }
static void clear_counts() { ras_falls = refreshes = acks = 0; }

static void wr_reg(uint32_t byte_addr, uint8_t v) {
    top->addr = byte_addr >> 1; top->rw = 0; top->as_n = 0; top->din = v;
    top->eval();
    clk1();
    top->as_n = 1; top->rw = 1; top->eval();
}
static uint8_t rd_reg(uint32_t byte_addr) {
    top->addr = byte_addr >> 1; top->rw = 1; top->as_n = 0;
    top->eval();
    uint8_t v = top->dout_oe ? top->dout : 0xFF;
    clk1();
    top->as_n = 1; top->eval();
    return v;
}

static void reset_chip() {
    top->rst = 1; top->as_n = 1; top->rw = 1; top->addr = 0; top->din = 0;
    top->mem_req = 0; top->mem_wr = 0; top->mem_addr = 0;
    clear_counts(); prev_ras_low = false;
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

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
