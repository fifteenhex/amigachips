// tb_gary5719.cpp - Gary's address decode, cycle termination and the
// signals it buffers.
//
//     make check-gary5719
//
// WHY THIS EXISTS
//
// Gary decides whether a machine comes up at all, and almost all of its
// failure modes are quiet. A decode boundary wrong by one address bit
// gives a machine that boots and then corrupts one region of memory. A
// /DTACK that asserts for an address nothing answers gives reads of
// $FFFF that look like dead RAM. A /ROME that asserts on writes drives
// the ROM's outputs against the CPU's. None of these announce
// themselves.
//
// WHAT IT LOOKS FOR
//
//   * the decode map, address by address, INCLUDING the gaps -- an
//     address in no device's range must select nothing.
//   * mutual exclusivity. Two selects asserted at once means two
//     devices driving the data bus. This is checked across a sweep of
//     every 128 KB page in the whole 16 MB space, which is the entire
//     decode space Gary can distinguish, so the check is exhaustive
//     rather than a sample.
//   * the overlay, which is what makes an Amiga able to start: ROM at
//     address 0 until Kickstart clears OVL, chip RAM there afterwards.
//   * that ROM is read-only and /VPA cycles are not acknowledged.
//   * the three things that hold /DTACK off -- /OVR, /DBR and XRDY --
//     each of which exists so that something outside Gary can take over
//     a cycle.
//
// The decode boundaries this checks are the ones in doc/gary5719.md,
// several of which are marked UNVERIFIED there because the Commodore
// specification states them inconsistently. The testbench and the doc
// agree by construction; neither is evidence about the real die. When a
// boundary is corrected, this file moves with it.
#include "Vgary5719.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>

static Vgary5719 *top;
static int fails;

// OVL is a board input that stays put across bus cycles -- it comes
// from CIA-A PA0, which the CPU writes once at boot. idle() used to
// clear it along with the cycle signals, which silently undid every
// overlay test: the test set OVL, then the helper cleared it before the
// access. Keeping it here makes idle() mean "no cycle in progress"
// rather than "no inputs at all".
static int g_ovl = 0;

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}

static void clk1() {
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
}

// C1 and C3 are 3.57 MHz in quadrature, so together they name one of
// four quadrants per 280 ns colour clock. Phase 0 is the C1 rising edge
// with C3 low, which is the quadrant gary5719.sv guesses /DTACK is
// taken in.
static void colour_clock(int n = 1) {
    for (int i = 0; i < n; i++) {
        top->c1 = 1; top->c3 = 0; for (int j = 0; j < 3; j++) clk1();
        top->c1 = 1; top->c3 = 1; for (int j = 0; j < 3; j++) clk1();
        top->c1 = 0; top->c3 = 1; for (int j = 0; j < 3; j++) clk1();
        top->c1 = 0; top->c3 = 0; for (int j = 0; j < 3; j++) clk1();
    }
}

// Put Gary in a quiet, idle state: no cycle, nothing overridden.
static void idle() {
    top->as_n = 1; top->uds_n = 1; top->lds_n = 1; top->prw = 1;
    top->bgack_n = 1; top->dbr_n = 1; top->ovr_n = 1; top->ovl = g_ovl;
    top->xrdy = 1; top->exp_n = 1; top->kres_n = 1;
    top->mtr_n = 1; top->dkwd_n = 1; top->dkwe = 0; top->sel0_n = 1;
    top->cdac_n = 1;
    top->a = 0;
    top->eval();
}

// Present a CPU bus cycle and settle the combinational decode.
static void access(uint32_t addr, bool is_read, bool word = true) {
    top->a = (addr >> 17) & 0x7F;
    top->prw = is_read ? 1 : 0;
    top->as_n = 0;
    top->uds_n = word ? 0 : 1;
    top->lds_n = 0;
    top->eval();
}

static void end_access() {
    top->as_n = 1; top->uds_n = 1; top->lds_n = 1;
    top->eval();
}

// Run a full cycle and report whether Gary acknowledged it.
static bool dtack_for(uint32_t addr, bool is_read) {
    idle();
    colour_clock(1);
    access(addr, is_read);
    colour_clock(2);               // several C1 edges to take it
    bool got = top->dtack_pull;
    end_access();
    return got;
}

// The select lines, as a bitmask, for an address in a settled access.
enum { S_RAM = 1, S_ROM = 2, S_REG = 4, S_RTCR = 8, S_RTCW = 16 };

static int selects() {
    int m = 0;
    if (!top->rame_n) m |= S_RAM;
    if (!top->rome_n) m |= S_ROM;
    if (!top->rgae_n) m |= S_REG;
    if (!top->rtcr_n) m |= S_RTCR;
    if (!top->rtcw_n) m |= S_RTCW;
    return m;
}

static int selects_at(uint32_t addr, bool is_read) {
    idle();
    access(addr, is_read);
    int m = selects();
    end_access();
    return m;
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vgary5719;
    idle();
    colour_clock(2);

    // ---- the decode map -------------------------------------------------
    printf("address decode\n");
    ck("$000000 chip RAM selects RAM", selects_at(0x000000, true) == S_RAM);
    ck("$1FFFFF, the top of chip RAM, still does",
       selects_at(0x1FFFFF, true) == S_RAM);
    ck("$200000 is past chip RAM and selects nothing",
       selects_at(0x200000, true) == 0);
    ck("$F80000 Kickstart selects ROM", selects_at(0xF80000, true) == S_ROM);
    ck("$FFFFFF, the top of ROM, still does",
       selects_at(0xFFFFFF, true) == S_ROM);
    ck("$E00000 extended ROM selects ROM", selects_at(0xE00000, true) == S_ROM);
    ck("$E80000 is past it and selects nothing",
       selects_at(0xE80000, true) == 0);
    // The gap below Kickstart. Testing only $F80000 and $FFFFFF leaves a
    // ROM window one address bit too wide indistinguishable from a
    // correct one -- a mutation run found exactly that.
    ck("$F00000, below Kickstart, selects nothing",
       selects_at(0xF00000, true) == 0);
    ck("$F60000 too", selects_at(0xF60000, true) == 0);
    ck("$DFF000 custom registers select the register space",
       selects_at(0xDFF000, true) == S_REG);
    ck("$DC0000 selects the RTC for a read",
       selects_at(0xDC0000, true) == S_RTCR);
    ck("and the write enable for a write",
       selects_at(0xDC0000, false) == S_RTCW);
    ck("$BFE001, CIA-A, selects no memory device",
       selects_at(0xBFE001, true) == 0);

    // ---- nothing is ever selected twice ---------------------------------
    //
    // Every 128 KB page in the 16 MB space -- all 128 of them, which is
    // the whole decode space Gary can tell apart -- for both read and
    // write. Two selects at once is two devices on the data bus.
    printf("\nmutual exclusivity across the whole address space\n");
    int worst_addr = -1, worst_mask = 0;
    for (int page = 0; page < 128 && worst_addr < 0; page++) {
        uint32_t addr = (uint32_t)page << 17;
        for (int rd = 0; rd < 2; rd++) {
            int m = selects_at(addr, rd != 0);
            // RTCR and RTCW are the same device and are mutually
            // exclusive by PRW, so they count as one.
            int devices = ((m & S_RAM) ? 1 : 0) + ((m & S_ROM) ? 1 : 0)
                        + ((m & S_REG) ? 1 : 0)
                        + ((m & (S_RTCR | S_RTCW)) ? 1 : 0);
            if (devices > 1) { worst_addr = addr; worst_mask = m; break; }
        }
    }
    if (worst_addr < 0) printf("  ok   all 128 pages select at most one device\n");
    else { printf("  FAIL $%06X selects %d devices (mask %02x)\n",
                  worst_addr, 2, worst_mask); fails++; }

    // RTCR and RTCW must never both be low -- that would be a
    // simultaneous read and write of the clock.
    bool both_rtc = false;
    for (int page = 0; page < 128; page++) {
        for (int rd = 0; rd < 2; rd++) {
            int m = selects_at((uint32_t)page << 17, rd != 0);
            if ((m & S_RTCR) && (m & S_RTCW)) both_rtc = true;
        }
    }
    ck("the RTC is never read and written at once", !both_rtc);

    // ---- the overlay ----------------------------------------------------
    //
    // This is the mechanism that lets an Amiga start. OVL comes from
    // CIA-A PA0 and is set at reset, so the CPU's first fetch -- the
    // reset vector at address 0 -- comes from ROM. Kickstart clears it
    // early, and address 0 becomes chip RAM.
    printf("\nthe ROM overlay\n");
    g_ovl = 1;
    ck("with OVL set, address 0 reads from ROM",
       selects_at(0x000000, true) == S_ROM);
    ck("and chip RAM is not selected there",
       (selects_at(0x000000, true) & S_RAM) == 0);
    ck("while $200000 is unaffected", selects_at(0x200000, true) == 0);
    ck("and ROM is still at $F80000", selects_at(0xF80000, true) == S_ROM);
    g_ovl = 0;
    ck("with OVL clear, address 0 is chip RAM again",
       selects_at(0x000000, true) == S_RAM);

    // ---- ROM is read-only -------------------------------------------------
    //
    // A write into ROM space must not enable the ROM, or its outputs
    // drive against the CPU's.
    printf("\nROM is read-only\n");
    ck("a write to $F80000 does not select ROM",
       (selects_at(0xF80000, false) & S_ROM) == 0);
    g_ovl = 1;
    ck("nor does a write to address 0 with OVL set",
       (selects_at(0x000000, false) & S_ROM) == 0);
    g_ovl = 0;

    // ---- QUAL ------------------------------------------------------------
    //
    // "QUAL is true only when NAS is asserted and both NDTACK and NOVR
    //  are deasserted."
    printf("\nselects are qualified\n");
    idle();
    top->a = (0x000000 >> 17) & 0x7F;
    top->prw = 1;
    top->as_n = 1;                     // no cycle in progress
    top->eval();
    ck("nothing is selected while /AS is high", selects() == 0);

    idle();
    top->ovr_n = 0;                    // external override
    access(0x000000, true);
    ck("/OVR suppresses every internal select", selects() == 0);
    end_access();
    top->ovr_n = 1;

    // ---- /VPA and the CIAs -------------------------------------------------
    //
    // Gary asks for a 6800-style cycle in the CIA range. The 68000
    // terminates those itself, so Gary must NOT also acknowledge them --
    // a /DTACK there would end the cycle before E had come round.
    printf("\n/VPA for the CIA range\n");
    idle();
    access(0xBFE001, true);
    ck("/VPA is asserted for CIA-A's address", !top->vpa_n);
    end_access();
    idle();
    access(0xBFD000, false);
    ck("and for CIA-B's", !top->vpa_n);
    end_access();
    idle();
    access(0x000000, true);
    ck("but not for chip RAM", top->vpa_n);
    end_access();
    idle();
    access(0xDFF000, true);
    ck("nor for the custom registers", top->vpa_n);
    end_access();
    // The rest of bank 5. /VPA over the whole bank would make the CPU
    // run slow synchronous cycles against $A00000-$BDFFFF as well, and
    // testing only the two CIA addresses cannot tell the difference.
    idle();
    access(0xA00000, true);
    ck("and not for the rest of bank 5", top->vpa_n);
    end_access();
    idle();
    access(0xB00000, true);
    ck("nor $B00000", top->vpa_n);
    end_access();

    ck("a CIA cycle is not acknowledged by Gary", !dtack_for(0xBFE001, true));

    // ---- /DTACK ------------------------------------------------------------
    printf("\ncycle termination\n");
    ck("chip RAM is acknowledged", dtack_for(0x000000, true));
    ck("ROM is acknowledged", dtack_for(0xF80000, true));
    ck("the custom registers are acknowledged", dtack_for(0xDFF000, false));
    ck("so is the rest of bank 6", dtack_for(0xC00000, true));
    ck("unmapped space is not", !dtack_for(0x400000, true));

    // The three ways something else takes over a cycle.
    idle(); colour_clock(1);
    top->ovr_n = 0;
    access(0x000000, true); colour_clock(2);
    ck("/OVR holds /DTACK off, so an external device can answer",
       !top->dtack_pull);
    end_access(); top->ovr_n = 1;

    idle(); colour_clock(1);
    top->dbr_n = 0;                    // the chipset has the video bus
    access(0x000000, true); colour_clock(2);
    ck("/DBR holds it off while the chipset uses the bus",
       !top->dtack_pull);
    top->dbr_n = 1;                    // slot freed
    colour_clock(2);
    ck("and it is acknowledged once the bus is free", top->dtack_pull);
    end_access();

    idle(); colour_clock(1);
    top->xrdy = 0;                     // an expansion card asks to wait
    access(0x000000, true); colour_clock(2);
    ck("XRDY low adds wait states", !top->dtack_pull);
    top->xrdy = 1;
    colour_clock(2);
    ck("and releasing it completes the cycle", top->dtack_pull);
    end_access();

    idle(); colour_clock(1);
    top->bgack_n = 0;                  // another master owns the bus
    access(0x000000, true); colour_clock(2);
    ck("/BGACK stops Gary acknowledging another master's cycle",
       !top->dtack_pull);
    end_access(); top->bgack_n = 1;

    // /DTACK must let go when the cycle ends, or the next cycle is
    // acknowledged before Gary has even decoded it.
    idle(); colour_clock(1);
    access(0x000000, true); colour_clock(2);
    ck("acknowledged", top->dtack_pull);
    end_access();
    top->eval();
    ck("and released as soon as /AS goes away", !top->dtack_pull);

    // A cycle with neither data strobe is not a data transfer.
    idle(); colour_clock(1);
    top->a = (0x000000 >> 17) & 0x7F; top->prw = 1;
    top->as_n = 0; top->uds_n = 1; top->lds_n = 1;
    colour_clock(2);
    ck("a cycle with no data strobe is not acknowledged", !top->dtack_pull);
    end_access();

    // ---- blitter slowdown ---------------------------------------------------
    printf("\nblitter slowdown\n");
    idle();
    access(0xC00000, true);
    ck("/BLS is asserted in bank 6", !top->bls_n);
    end_access();
    idle();
    access(0x000000, true);
    ck("and not in chip RAM", top->bls_n);
    end_access();

    // ---- video bus buffers --------------------------------------------------
    printf("\nvideo bus buffers\n");
    idle();
    access(0x000000, true);
    ck("a CPU read of chip RAM enables the read buffers", !top->cdr_n);
    ck("and not the write buffers", top->cdw_n);
    end_access();
    idle();
    access(0x000000, false);
    ck("a write enables the write buffers", !top->cdw_n);
    ck("and not the read buffers", top->cdr_n);
    end_access();
    idle();
    top->dbr_n = 0;
    access(0x000000, true);
    ck("neither is enabled while the chipset has the bus",
       top->cdr_n && top->cdw_n);
    end_access();
    top->dbr_n = 1;

    // ---- reset and halt ------------------------------------------------------
    printf("\nreset and halt\n");
    idle();
    ck("/RESET is released when /KRES is high", !top->reset_pull);
    ck("/HALT too", !top->halt_pull);
    top->kres_n = 0; top->eval();
    ck("/KRES pulls /RESET", top->reset_pull);
    ck("and /HALT", top->halt_pull);
    top->kres_n = 1; top->eval();
    ck("and both are released again", !top->reset_pull && !top->halt_pull);

    // ---- the floppy signals ---------------------------------------------------
    //
    // Gary is only a buffer here. /DKWE is listed active-HIGH in the
    // specification despite its N prefix; getting that backwards would
    // write to a disk when the drive meant not to.
    printf("\nbuffered floppy signals\n");
    idle();
    top->mtr_n = 0; top->dkwd_n = 0; top->dkwe = 1; top->eval();
    ck("/MTR is buffered to MTRXD", top->mtrxd);
    ck("/DKWD is buffered to DKWDB", top->dkwdb);
    ck("DKWE is buffered to DKWEB", top->dkweb);
    top->mtr_n = 1; top->dkwd_n = 1; top->dkwe = 0; top->eval();
    ck("and all three follow their inputs back",
       !top->mtrxd && !top->dkwdb && !top->dkweb);

    // MTR0D latches the motor line when drive 0 is selected, which is
    // how several drives keep their own motor state from one shared
    // signal.
    printf("\nMTR0D latches the motor state on /SEL0\n");
    idle(); clk1();
    top->mtr_n = 0;                    // motor on
    top->sel0_n = 0; for (int i = 0; i < 4; i++) clk1();
    ck("selecting drive 0 latched motor-on", top->mtr0d);
    top->sel0_n = 1; for (int i = 0; i < 4; i++) clk1();
    top->mtr_n = 1;                    // motor line changes, drive 0 not selected
    for (int i = 0; i < 4; i++) clk1();
    ck("and it holds after the line changes", top->mtr0d);
    top->sel0_n = 0; for (int i = 0; i < 4; i++) clk1();
    ck("selecting it again latches the new state", !top->mtr0d);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
