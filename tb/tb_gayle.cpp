// tb_gayle.cpp - Gayle: Gary's job plus IDE and PCMCIA.
//
//     make check-gayle
//
// WHY THIS EXISTS
//
// Two of Gayle's registers behave unlike anything else in the machine,
// and both are the kind of thing a recreation gets wrong silently:
//
//   * THE ID REGISTER IS READ SERIALLY. Four reads give 1, 1, 0, 1 out
//     of bit 7, and a WRITE restarts the sequence. Software identifies
//     Gayle that way, so a register returning a constant is identified
//     as some other chip -- or as none, and the machine finds no hard
//     disk.
//   * THE INTERRUPT REGISTER'S CLEAR IS INVERTED. Writing a ZERO to a
//     bit clears it; writing a ONE leaves it alone. Done the usual way
//     round, a handler either never clears the interrupt or clears bits
//     it did not mean to.
//
// It also checks that Gayle is NOT an IDE controller: it decodes onto
// the connector and latches the drive's interrupt, and the ATA task
// file is the drive's business.
#include "Vgayle.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>

static Vgayle *top;
static int fails;

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckx(const char *w, int got, int want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %04x want %04x\n", w, got, want); fails++; }
}

static void clk1() { top->clk = 0; top->eval(); top->clk = 1; top->eval(); }

static void idle() {
    top->as_n = 1; top->uds_n = 1; top->lds_n = 1; top->rw = 1;
    top->addr = 0; top->din = 0;
    top->eval();
}

// A read cycle at a byte address; returns the data Gayle drove.
static uint16_t rd(uint32_t byte_addr) {
    top->addr = byte_addr >> 1;
    top->rw = 1; top->as_n = 0; top->uds_n = 0; top->lds_n = 0;
    top->eval();
    uint16_t v = top->dout_oe ? top->dout : 0xFFFF;
    clk1();
    idle();
    return v;
}
// A write cycle.
static void wr(uint32_t byte_addr, uint16_t v) {
    top->addr = byte_addr >> 1;
    top->rw = 0; top->as_n = 0; top->uds_n = 0; top->lds_n = 0;
    top->din = v;
    top->eval();
    clk1();
    idle();
}
// Present an access without clocking, to look at the combinational
// selects.
static void at(uint32_t byte_addr, bool is_read) {
    top->addr = byte_addr >> 1;
    top->rw = is_read ? 1 : 0;
    top->as_n = 0; top->uds_n = 0; top->lds_n = 0;
    top->eval();
}

static void reset_chip() {
    top->rst = 1;
    idle();
    top->ovl = 0; top->ide_intrq = 0; top->cc_present = 0;
    clk1(); clk1();
    top->rst = 0; clk1();
    idle();
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vgayle;
    reset_chip();

    // ---- Gary's job ---------------------------------------------------------
    printf("the memory decode Gayle inherits from Gary\n");
    at(0x000000, true);
    ck("chip RAM is selected at address 0", !top->rame_n);
    ck("and ROM is not", top->rome_n);
    at(0x1FFFFF, true);
    ck("an A1200's chip RAM runs to $1FFFFF", !top->rame_n);
    at(0xF80000, true);
    ck("the Kickstart is at $F80000", !top->rome_n);
    at(0xF80000, false);
    ck("and a write to it is refused", top->rome_n);
    at(0xDFF000, true);
    ck("the custom registers are decoded", !top->rgae_n);
    at(0xBFE001, true);
    ck("and the CIAs get a 6800 cycle", !top->vpa_n);
    ck("which Gayle does not acknowledge itself", !top->dtack_pull);

    printf("\nthe ROM overlay\n");
    reset_chip();
    top->ovl = 1;
    at(0x000000, true);
    ck("with OVL set, address 0 is ROM", !top->rome_n);
    ck("and not chip RAM", top->rame_n);
    top->ovl = 0;
    at(0x000000, true);
    ck("with OVL clear it is chip RAM again", !top->rame_n);

    // ---- the IDE regions ------------------------------------------------------
    printf("\nthe four IDE windows\n");
    reset_chip();
    at(0xDA0000, true);
    ck("$DA0000 selects CS1", !top->ide_cs1_n);
    ck("and not CS2", top->ide_cs2_n);
    ck("at 16-bit speed", !top->ide_slow);
    at(0xDA1000, true);
    ck("$DA1000 selects CS2", !top->ide_cs2_n && top->ide_cs1_n);
    ck("also at 16-bit speed", !top->ide_slow);
    at(0xDA2000, true);
    ck("$DA2000 is CS1 at 8-bit speed", !top->ide_cs1_n && top->ide_slow);
    at(0xDA3000, true);
    ck("$DA3000 is CS2 at 8-bit speed", !top->ide_cs2_n && top->ide_slow);
    at(0xDA4000, true);
    ck("$DA4000 is reserved and selects neither",
       top->ide_cs1_n && top->ide_cs2_n);

    // The ATA register comes from address bits 4..2.
    printf("\nthe ATA register select\n");
    bool reg_ok = true;
    for (int r = 0; r < 8; r++) {
        at(0xDA0000 + 4 * r, true);
        if (top->ide_reg != r) {
            printf("  FAIL offset %d gave ide_reg %d\n", 4 * r, top->ide_reg);
            fails++; reg_ok = false;
        }
    }
    if (reg_ok)
        printf("  ok   the eight ATA registers map to address bits 4..2\n");
    // $DA0000 is the data port and $DA001C the status/command register.
    at(0xDA001C, true);
    ckx("the status register is ATA register 7", top->ide_reg, 7);
    at(0xDA0000, true);
    ckx("and the data port is register 0", top->ide_reg, 0);

    // ---- THE ID REGISTER -------------------------------------------------------
    printf("\nthe Gayle ID register, read serially\n");
    reset_chip();
    wr(0xDE1000, 0x0000);                // a write restarts the sequence
    int bits[6];
    for (int i = 0; i < 6; i++) bits[i] = (rd(0xDE1000) >> 15) & 1;
    ck("the first bit is 1", bits[0] == 1);
    ck("the second is 1", bits[1] == 1);
    ck("the third is 0", bits[2] == 0);
    ck("the fourth is 1", bits[3] == 1);
    // Four bits of 1101 is $D, so the ID is $D0.
    int id = (bits[0] << 3) | (bits[1] << 2) | (bits[2] << 1) | bits[3];
    ckx("which makes the identification nibble $D", id, 0xD);
    // A write restarts it, which is how software reads it twice.
    wr(0xDE1000, 0x0000);
    ck("a write restarts the sequence", ((rd(0xDE1000) >> 15) & 1) == 1);
    ck("and the second bit is 1 again", ((rd(0xDE1000) >> 15) & 1) == 1);
    ck("and the third 0 again", ((rd(0xDE1000) >> 15) & 1) == 0);
    // Without the write it just keeps going round.
    reset_chip();
    int seq[8];
    for (int i = 0; i < 8; i++) seq[i] = (rd(0xDE1000) >> 15) & 1;
    ck("left alone, the sequence repeats every four reads",
       seq[0] == seq[4] && seq[1] == seq[5]
    && seq[2] == seq[6] && seq[3] == seq[7]);
    ck("and it is not a constant", !(seq[0] == seq[2]));

    // ---- THE INTERRUPT REGISTER -------------------------------------------------
    printf("\nthe IDE interrupt, and its inverted clear\n");
    reset_chip();
    ckx("no interrupt pending after reset", rd(0xDA9000) >> 15, 0);
    ck("and the CPU is not interrupted", !top->int2_pull);
    // The drive raises its interrupt.
    top->ide_intrq = 1; clk1(); top->ide_intrq = 0; clk1();
    ckx("the drive's interrupt is latched", rd(0xDA9000) >> 15, 1);
    ck("but masked until enabled", !top->int2_pull);
    wr(0xDAA000, 0x8000);                // enable
    ckx("the enable reads back", rd(0xDAA000) >> 15, 1);
    ck("and now the CPU is interrupted", top->int2_pull);

    // WRITING A ONE LEAVES IT ALONE.
    wr(0xDA9000, 0x8000);
    ckx("writing a ONE does not clear it", rd(0xDA9000) >> 15, 1);
    ck("so the interrupt is still asserted", top->int2_pull);
    // WRITING A ZERO CLEARS IT.
    wr(0xDA9000, 0x0000);
    ckx("writing a ZERO clears it", rd(0xDA9000) >> 15, 0);
    ck("and the interrupt is released", !top->int2_pull);

    // Disabling the enable withdraws the interrupt without clearing it.
    top->ide_intrq = 1; clk1(); top->ide_intrq = 0; clk1();
    ck("a new interrupt is asserted", top->int2_pull);
    wr(0xDAA000, 0x0000);
    ck("clearing the enable withdraws it", !top->int2_pull);
    ckx("without clearing the request", rd(0xDA9000) >> 15, 1);

    // ---- the credit card slot -----------------------------------------------------
    printf("\nthe PCMCIA slot status\n");
    reset_chip();
    top->cc_present = 0;
    ckx("no card reports absent", (rd(0xDA8000) >> 14) & 1, 0);
    top->cc_present = 1;
    ckx("a card inserted reports present", (rd(0xDA8000) >> 14) & 1, 1);
    // The status register also carries the IDE interrupt state.
    top->ide_intrq = 1; clk1(); top->ide_intrq = 0; clk1();
    ckx("and the status register shows the IDE interrupt too",
        rd(0xDA8000) >> 15, 1);

    // ---- cycle termination ---------------------------------------------------------
    printf("\ncycle termination\n");
    reset_chip();
    at(0x000000, true);
    ck("chip RAM is acknowledged", top->dtack_pull);
    at(0xF80000, true);
    ck("ROM is acknowledged", top->dtack_pull);
    at(0xDA0000, true);
    ck("an IDE access is acknowledged, so no wait states are needed",
       top->dtack_pull);
    at(0xDE1000, true);
    ck("and so is the ID register", top->dtack_pull);
    at(0xBFE001, true);
    ck("but a CIA cycle is left to the 68000", !top->dtack_pull);
    at(0x400000, true);
    ck("and nothing answers for unmapped space", !top->dtack_pull);
    idle();
    ck("nothing is acknowledged with no cycle in progress",
       !top->dtack_pull);

    printf("\nreset\n");
    reset_chip();
    ckx("the interrupt enable is clear", rd(0xDAA000) >> 15, 0);
    ckx("and no interrupt is pending", rd(0xDA9000) >> 15, 0);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
