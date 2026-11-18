// tb_superbuster.cpp - the A3000/A4000 Zorro III bus controller.
//
//     make check-superbuster
//
// The arbitration is Buster's and is tested there; what is tested here
// is what makes this a different chip. Every expectation below is from
// the *Zorro III Bus Specification* rev 1.10, quoted in doc/zorro.md,
// and the section numbers are that document's:
//
//   * THE MULTIPLEXED CYCLE (§3.1.2). The address goes out on the data
//     lines and is latched on /FCS FALLING, so the data buffers must be
//     off while it is there -- two things driving the same wires
//     otherwise.
//
//   * THE BUS COLLISION (§3.1.2). "Only one slave may respond to any
//     given bus address; the bus controller will generate a /BERR
//     signal if more than one slave responds." Which means the
//     controller has to see each slot's /SLAVEn separately: a bussed
//     /SLAVE cannot be counted.
//
//   * MULTIPLE TRANSFER CYCLES (§3.3), and the one rule in them that a
//     model would get wrong: /MTACK is sampled on the FALLING EDGE of
//     /MTCR, and a slave that cannot take another short cycle drops
//     /MTACK *one short cycle ahead of time*.
//
//   * ZORRO II INSIDE ZORRO III (§3.6), which is synchronous where the
//     rest is not: /FCS synched on falling CDAC, /CCS on rising 7M,
//     the write strobes at S4, /DTACK sampled from the falling 7M
//     between S4 and S5, the data latched between S6 and S7.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

#include "Vsuperbuster.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>

static Vsuperbuster *top;
static int fails;

enum { P_IDLE = 0, P_ADDR = 1, P_DATA = 2, P_SHORT = 3,
       Z2_SYNC = 4, Z2_S3 = 5, Z2_S4 = 6, Z2_WAIT = 7 };

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckx(const char *w, long got, long want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %ld want %ld\n", w, got, want); fails++; }
}

// What happened during a cycle, collected from inside the clock: the
// latch pulses and the buffer enable are single-clock things and are
// gone by the time a loop body looks at them.
static int latches, dlatches, doe_during_addr, mtcrs, shorts;
// NOT cleared by reset_chip: these are totals across the whole run,
// because the Zorro II exercise that drives the data latch happens
// long before the section that checks DBLT against it.
static int dblt_mismatch, dlatches_total;
static int ccs_lows, berrs;

static void clk1() {
    top->clk = 0; top->eval(); top->clk = 1; top->eval();
    if (top->addr_latch) latches++;
    if (top->data_latch) dlatches++;
    // DBLT is the same moment under the package's name, so it must
    // agree on every clock -- checked here rather than in a cycle of
    // its own, because the full Zorro II exercise below already
    // drives the latch and this observer sees all of it.
    if (top->dblt != top->data_latch) dblt_mismatch++;
    if (top->data_latch) dlatches_total++;
    if (top->phase == P_ADDR && top->doe) doe_during_addr++;
    if (!top->mtcr_n) mtcrs++;
    if (top->phase == P_SHORT) shorts++;
    if (!top->ccs_n) ccs_lows++;
    if (!top->berr_n) berrs++;
}

static void clear() {
    latches = dlatches = doe_during_addr = mtcrs = shorts = 0;
    ccs_lows = berrs = 0;
}

// The Zorro II clocks. 7M is two core clocks here -- one rise, one fall
// -- and CDAC trails 7M by 90 degrees, which lands its falling edge
// between them. That is the relationship from §4.2 and it is all the
// compatibility sequencer needs: the ORDER of the edges, not their
// absolute times.
static int clkphase;
static void bus_clk(int n = 1) {
    for (int i = 0; i < n; i++) {
        top->c7m_rise = (clkphase == 0);
        top->cdac_fall = (clkphase == 1);
        top->c7m_fall = (clkphase == 2);
        top->eval();
        clk1();
        top->c7m_rise = top->c7m_fall = top->cdac_fall = 0; top->eval();
        clkphase = (clkphase + 1) % 4;
    }
}
// A whole 7M period.
static void bus_cycle(int n = 1) { bus_clk(4 * n); }

static void reset_chip() {
    top->rst = 1;
    top->br_n = 0x7F; top->cpu_bg_n = 1; top->bgack_n = 1;
    top->as_n = 1; top->dtack_n = 1; top->rw = 1;
    top->fcs_n = 1; top->z3_cycle = 0; top->local_cycle = 0;
    top->cpu_master = 1; top->slave_n = 0x7F;
    top->mt_want = 0; top->mtack_n = 1; top->xfer_done = 0;
    top->xrdy = 1;
    // Released, all three: these are wired-OR lines a card pulls
    // low. /WAIT in particular disables this chip's decoding, so
    // leaving it asserted stops every cycle before it starts.
    top->wait_n = 1; top->lock_n = 1; top->ciin_n = 1;
    top->c7m_rise = top->c7m_fall = top->cdac_fall = 0;
    clkphase = 0;
    clear();
    clk1(); clk1();
    top->rst = 0; clk1();
    clear();
}

// One slot answers the cycle.
static void slave(int n) { top->slave_n = 0x7F & ~(1 << n); top->eval(); }
static void no_slave()   { top->slave_n = 0x7F; top->eval(); }

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vsuperbuster;
    reset_chip();

    // ---- a Zorro III cycle ----------------------------------------------------
    printf("a Zorro III cycle has an address phase\n");
    ckx("idle to start with", top->phase, P_IDLE);
    ck("and the data buffers are off", top->doe == 0);

    top->z3_cycle = 1; top->fcs_n = 0; top->eval();
    clk1();
    ckx("/FCS falling starts the address phase", top->phase, P_ADDR);
    ckx("and the address is latched, once", latches, 1);
    ck("the data buffers are OFF while the address is on the bus",
       top->doe == 0);

    clk1();
    ckx("then comes the data phase", top->phase, P_DATA);
    ck("and now the buffers are on", top->doe == 1);
    ckx("the address was latched once and not again", latches, 1);

    for (int i = 0; i < 5; i++) clk1();
    ckx("the cycle lasts as long as /FCS is low", top->phase, P_DATA);
    ckx("and the address is still latched only once", latches, 1);
    ckx("the buffers were never on during the address phase",
        doe_during_addr, 0);

    top->fcs_n = 1; top->eval();
    clk1();
    ckx("/FCS rising ends it", top->phase, P_IDLE);
    ck("and the buffers go off", top->doe == 0);

    // §3.6: "A Zorro II space access will cause A8-A23 to remain
    // asserted, rather than being tri-stated along with A24-A31."
    printf("\nthe low address is held for a Zorro II access only\n");
    reset_chip();
    top->z3_cycle = 1; top->fcs_n = 0; top->eval();
    ck("a Zorro III cycle lets the whole address go", top->addr_hold == 0);
    top->z3_cycle = 0; top->eval();
    ck("a Zorro II access holds A8-A23", top->addr_hold == 1);
    top->fcs_n = 1; top->eval();
    ck("and not outside a cycle", top->addr_hold == 0);

    // ---- the bus collision ----------------------------------------------------
    printf("\nonly one slave may answer\n");
    reset_chip();
    top->z3_cycle = 1; top->fcs_n = 0; top->eval();
    clk1(); clk1();
    slave(3);
    ck("one slave answering is fine", top->berr_n == 1);
    top->slave_n = 0x7F & ~((1 << 3) | (1 << 5)); top->eval();
    ck("two is a bus collision, and /BERR says so", top->berr_n == 0);
    slave(3);
    ck("and it clears when the second one lets go", top->berr_n == 1);

    // "...or if a single slave responds to an address reserved for the
    // local bus". One card answering an address that is not the
    // expansion bus's is the same fault.
    top->local_cycle = 1; top->eval();
    ck("one slave answering a local bus address is also a collision",
       top->berr_n == 0);
    top->local_cycle = 0; top->eval();
    no_slave();
    ck("and no slave at all is not a collision -- that is a timeout",
       top->berr_n == 1);

    // Outside a cycle there is nothing to collide over. A card can
    // leave /SLAVEn asserted for a moment after /FCS goes away -- the
    // spec has it released *on* /FCS rising -- and a controller that
    // reported that as a collision would /BERR the machine between
    // cycles.
    top->fcs_n = 1; top->eval(); clk1();
    top->slave_n = 0x7F & ~((1 << 3) | (1 << 5)); top->eval();
    ck("two slaves asserted between cycles is not a collision",
       top->berr_n == 1);
    no_slave();

    // ---- multiple transfer cycles ---------------------------------------------
    //
    // §3.3: the master asserts /MTCR with /FCS; the slave answers with
    // /SLAVEn and, if it can do this, /MTACK. "If either /MTCR or
    // /MTACK is negated for a cycle, that cycle will be a basic full
    // cycle."
    printf("\nmultiple transfer cycles need both sides to agree\n");
    reset_chip();
    top->z3_cycle = 1; top->mt_want = 0; top->fcs_n = 0; top->eval();
    clk1();
    ck("no /MTCR when the master cannot take more than one transfer",
       top->mtcr_n == 1);
    top->fcs_n = 1; top->eval(); clk1(); clk1();

    top->z3_cycle = 1; top->mt_want = 1; top->fcs_n = 0; top->eval();
    clk1();
    ck("/MTCR goes out with /FCS when the master can take more",
       top->mtcr_n == 0);
    clk1();
    slave(2);
    // The slave cannot: no /MTACK.
    top->mtack_n = 1; top->xfer_done = 1; top->eval();
    clk1();
    top->xfer_done = 0; top->eval();
    ckx("a slave that cannot do it leaves the cycle a full cycle",
        top->phase, P_DATA);
    top->fcs_n = 1; top->eval(); clk1();

    // Now a slave that can.
    reset_chip();
    top->z3_cycle = 1; top->mt_want = 1; top->fcs_n = 0; top->eval();
    clk1(); clk1();
    slave(2);
    top->mtack_n = 0; top->eval();
    clear();
    top->xfer_done = 1; top->eval(); clk1();
    top->xfer_done = 0; top->eval(); clk1();
    ckx("with /MTACK, the cycle goes into a short cycle",
        top->phase, P_SHORT);
    ckx("and no second address phase happens", latches, 0);
    ck("the buffers stay on", top->doe == 1);
    ck("and /FCS is still the master's to hold", top->fcs_n == 0);

    // Each short cycle is a /MTCR pulse and a transfer.
    clear();
    for (int t = 0; t < 3; t++) {
        clk1();                       // /MTCR falls: /MTACK sampled here
        top->xfer_done = 1; top->eval(); clk1();
        top->xfer_done = 0; top->eval();
    }
    ck("each short cycle strobes /MTCR again", mtcrs >= 3);
    ckx("still no address phase", latches, 0);

    // THE ONE-AHEAD RULE. "If a slave can't support additional short
    // cycles, it negates /MTACK one short cycle ahead of time. On the
    // following short cycle, the bus master will see that no more short
    // cycles can be handled by the slave, and fully terminate the
    // multiple transfer cycle once this last short cycle is done."
    //
    // So: drop /MTACK while a short cycle's strobe is already low, and
    // ONE more short cycle must run -- the one whose strobe sampled
    // /MTACK while it was still asserted -- and then no more. A
    // controller that read /MTACK live at the end of a transfer would
    // stop one short cycle early, leaving a card driving data into a
    // cycle nobody is waiting for.
    printf("\nthe slave drops /MTACK one short cycle ahead\n");
    reset_chip();
    top->z3_cycle = 1; top->mt_want = 1; top->fcs_n = 0; top->eval();
    clk1(); clk1();
    slave(2);
    top->mtack_n = 0; top->eval();
    top->xfer_done = 1; top->eval(); clk1();
    top->xfer_done = 0; top->eval(); clk1();
    ckx("a short cycle is running", top->phase, P_SHORT);
    clk1();                            // the strobe falls, /MTACK sampled
    ck("its strobe is out", top->mtcr_n == 0);
    top->mtack_n = 1; top->eval();     // the slave says: no more after this
    top->xfer_done = 1; top->eval(); clk1();
    top->xfer_done = 0; top->eval();
    ckx("the short cycle whose strobe saw /MTACK still runs",
        top->phase, P_SHORT);
    clk1();                            // this one's strobe samples: gone
    top->xfer_done = 1; top->eval(); clk1();
    top->xfer_done = 0; top->eval();
    ckx("and then the multiple transfer ends", top->phase, P_DATA);
    top->fcs_n = 1; top->eval(); clk1();
    ckx("the full cycle ends with /FCS", top->phase, P_IDLE);

    // The master can stop too.
    reset_chip();
    top->z3_cycle = 1; top->mt_want = 1; top->fcs_n = 0; top->eval();
    clk1(); clk1();
    slave(2); top->mtack_n = 0; top->eval();
    top->xfer_done = 1; top->eval(); clk1();
    top->xfer_done = 0; top->eval(); clk1();
    ckx("a short cycle is running", top->phase, P_SHORT);
    clk1();
    top->mt_want = 0; top->eval();     // the master has had enough
    top->xfer_done = 1; top->eval(); clk1();
    top->xfer_done = 0; top->eval();
    ckx("a master that cannot take more ends it as well",
        top->phase, P_DATA);
    top->fcs_n = 1; top->eval(); clk1();

    // A cycle mastered by a CARD is a pass-through: this controller
    // does not drive /MTCR for somebody else's cycle.
    reset_chip();
    top->z3_cycle = 1; top->mt_want = 1; top->cpu_master = 0;
    top->fcs_n = 0; top->eval();
    clear();
    clk1(); clk1();
    ckx("the controller drives no strobe for a card's own cycle", mtcrs, 0);
    top->fcs_n = 1; top->eval(); clk1();

    // ---- a Zorro II cycle inside a Zorro III one ------------------------------
    //
    // §3.6, and this is the synchronous part of an asynchronous bus.
    // Checked as an ORDER of events against the 7M rising edges, which
    // is how the specification states it -- "/CCS... on the rising edge
    // of 7M", "at S4 time", "the falling 7M edge between S6 and S7" --
    // rather than as absolute clock counts, which would be this
    // testbench's arithmetic rather than the chip's behaviour.
    printf("\na Zorro II cycle keeps 68000 timing\n");

    // Run a whole Zorro II cycle, recording which 7M rising edge each
    // event landed on. Edge 0 is the one that drove /CCS out.
    struct Z2 { int ccs, ds, doe, adtack, dlatch, ccs_off, ds_off;
                bool ccs_on_rise; };
    auto run_z2 = [&](bool read) {
        Z2 r = {-1, -1, -1, -1, -1, -1, -1, false};
        int edge = -1;
        reset_chip();
        top->z3_cycle = 0; top->rw = read; top->fcs_n = 0; top->eval();
        for (int i = 0; i < 80; i++) {
            bool rise = (clkphase == 0);
            bus_clk(1);
            if (rise) edge++;
            if (r.ccs < 0 && !top->ccs_n) {
                r.ccs = edge; edge = 0;
                // §3.6 puts /CCS on the RISING edge of 7M. Which edge
                // it actually came out on is not visible in an edge
                // count, so it is recorded separately -- a controller
                // driving it half a bus clock early is still "one edge
                // after /FCS" by any counting.
                r.ccs_on_rise = rise;
            }
            if (r.ds  < 0 && (top->ds_n & 0xF) != 0xF) r.ds = edge;
            if (r.doe < 0 && top->doe)                 r.doe = edge;
            if (r.adtack < 0 && !top->auto_dtack_n)    r.adtack = edge;
            if (r.dlatch < 0 && top->data_latch)       r.dlatch = edge;
            if (r.dlatch >= 0) {
                if (r.ccs_off < 0 && top->ccs_n) r.ccs_off = edge;
                if (r.ds_off  < 0 && (top->ds_n & 0xF) == 0xF) r.ds_off = edge;
                break;
            }
        }
        top->fcs_n = 1; top->eval(); bus_clk(4);
        return r;
    };

    Z2 rd = run_z2(true);
    printf("       read: /CCS at edge 0, /DSn at %d, DOE at %d, "
           "auto /DTACK at %d, latch at %d\n",
           rd.ds, rd.doe, rd.adtack, rd.dlatch);
    ck("/CCS comes out at all", rd.ccs >= 0);
    ck("on a RISING edge of 7M", rd.ccs_on_rise);
    ckx("a read asserts its strobes on the same edge as /CCS", rd.ds, 0);
    ckx("DOE arrives one 7M edge later, at S4", rd.doe, 1);
    ckx("and the controller's own /DTACK with it", rd.adtack, 1);
    // "The controller latches data on the falling 7M edge between S6
    // and S7" -- one 7M period after the sampling edge between S4 and
    // S5, so two rising edges after /CCS went out.
    ckx("the data is latched two 7M edges after /CCS", rd.dlatch, 2);
    ck("which is after DOE, not with it", rd.dlatch > rd.doe);
    ckx("/CCS is negated at the same edge as the latch",
        rd.ccs_off, rd.dlatch);
    ckx("and the strobes with it", rd.ds_off, rd.dlatch);

    Z2 wr = run_z2(false);
    printf("       write: /DSn at %d, DOE at %d\n", wr.ds, wr.doe);
    ckx("a write asserts its strobes at S4, a 7M edge after /CCS",
        wr.ds, 1);
    ckx("which is the same edge as DOE", wr.doe, 1);
    ck("so a write's strobes are later than a read's", wr.ds > rd.ds);

    // The strobes themselves: §3.6 names /DS3 and /DS2 as the /UDS and
    // /LDS replacements, so the upper two must stay high -- a Zorro II
    // card has no use for the top half of a 32-bit bus and must not be
    // told it is being addressed.
    reset_chip();
    top->z3_cycle = 0; top->rw = 1; top->fcs_n = 0; top->eval();
    for (int i = 0; i < 20 && (top->ds_n & 0xF) == 0xF; i++) bus_clk(1);
    ckx("the strobes are /DS3 and /DS2 and no others", top->ds_n & 0xF, 0x3);
    top->fcs_n = 1; top->eval(); bus_clk(4);

    // And the whole thing takes at least the 68000's four bus clocks
    // (§3.1.1: "The minimum Zorro II cycle is four bus clocks long").
    ck("a Zorro II cycle is at least four 7M clocks long",
       rd.dlatch >= 2);

    // THE CDAC SYNCHRONISATION, which only shows up when /FCS falls at
    // the wrong moment: "The bus controller synchs the asynchronous
    // /FCS on the falling edge of CDAC, then drives /CCS... out on the
    // rising edge of 7M, based on that synched /FCS." So a /FCS that
    // arrives just after a CDAC edge must wait for the next one, and
    // the rising 7M edge in between must pass without /CCS. A
    // controller that skipped the synchroniser would answer that edge
    // -- which is the asynchronous-input bug the synchroniser is there
    // to prevent, and it is invisible if /FCS always arrives early.
    printf("\nand synchronises /FCS before it starts\n");
    reset_chip();
    // Step to just after a CDAC falling edge.
    while (clkphase != 2) bus_clk(1);
    top->z3_cycle = 0; top->rw = 1; top->fcs_n = 0; top->eval();
    bus_clk(1);                         // c7m_fall
    ckx("/FCS is seen but not yet synchronised", top->phase, Z2_SYNC);
    bus_clk(2);                         // the gap, then c7m_rise
    ck("the rising 7M edge before the CDAC edge produces no /CCS",
       top->ccs_n == 1);
    ckx("and the cycle is still waiting for the CDAC edge",
        top->phase, Z2_SYNC);
    bus_clk(1);                         // cdac_fall
    ckx("the CDAC edge synchronises it", top->phase, Z2_S3);
    bus_clk(3);                         // c7m_fall, the gap, c7m_rise
    ck("and then /CCS comes out", top->ccs_n == 0);
    top->fcs_n = 1; top->eval(); bus_cycle(2);

    // XRDY delays the controller's automatic /DTACK, which is how a
    // slow Zorro II card gets its wait states without driving /DTACK
    // itself.
    printf("\nXRDY delays the controller's own /DTACK\n");
    reset_chip();
    top->z3_cycle = 0; top->rw = 1; top->xrdy = 0; top->fcs_n = 0;
    top->eval();
    bus_cycle(2);
    ck("a card holding XRDY low gets no automatic /DTACK",
       top->auto_dtack_n == 1);
    clear();
    bus_cycle(3);
    ckx("and the cycle does not finish", dlatches, 0);
    ckx("it is still waiting", top->phase, Z2_WAIT);
    top->xrdy = 1; top->eval();
    bus_cycle(2);
    ckx("releasing XRDY lets the controller answer", dlatches, 1);
    top->fcs_n = 1; top->eval(); bus_cycle(1);

    // A card driving its own /DTACK ends the cycle whatever XRDY says:
    // the spec's "there are Zorro II signals to delay the
    // controller-generated /DTACK, or take it over when necessary".
    reset_chip();
    top->z3_cycle = 0; top->rw = 1; top->xrdy = 0; top->fcs_n = 0;
    top->eval();
    bus_cycle(2);
    clear();
    top->dtack_n = 0; top->eval();
    bus_cycle(2);
    ckx("a card's own /DTACK ends the cycle even with XRDY low",
        dlatches, 1);
    top->dtack_n = 1; top->fcs_n = 1; top->eval(); bus_cycle(1);

    // ---- the bus timeout ------------------------------------------------------
    //
    // §3.4: "Bus timeout causes an automatic unregistering of the
    // registered master that was granted that timed-out cycle; this
    // guarantees that an inactive registered master can't drag down the
    // system."
    printf("\na cycle that nobody answers times out\n");
    reset_chip();
    top->z3_cycle = 1; top->fcs_n = 0; top->eval();
    clear();
    bus_cycle(200);
    ck("/BERR is asserted for a cycle nothing answered", berrs > 0);
    top->fcs_n = 1; top->eval(); bus_cycle(1);
    ck("and released when the cycle ends", top->berr_n == 1);

    // ---- Zorro III registration ------------------------------------------------
    //
    // §3.4: "a PIC asserts its private /BRN strobe on the rising edge
    // of the 7M clock, and negates it on the next rising edge". A
    // PULSE, where a Zorro II card's request is a level -- and the
    // specification says that is the only way a backplane can tell the
    // two kinds of card apart.
    printf("\nZorro III masters register with a pulse\n");
    reset_chip();
    ckx("nobody is registered after reset", top->registered, 0);
    // Hold the request for exactly one 7M period.
    top->br_n = 0x7F & ~(1 << 4); top->eval();
    bus_cycle(1);
    top->br_n = 0x7F; top->eval();
    bus_cycle(2);
    ckx("a one-clock strobe registers that slot", (top->registered >> 4) & 1, 1);
    ckx("and nobody else", top->registered, 1 << 4);
    ckx("the grant goes to the registered master", top->granted, 4);

    // A LEVEL IS NOT A REGISTRATION. A Zorro II master holds /BRn low
    // for as long as it wants the bus, and the specification says the
    // request mechanism is the only way a backplane can tell the two
    // kinds of card apart -- so a held request must register once and
    // stay registered, not toggle on every 7M edge.
    reset_chip();
    top->br_n = 0x7F & ~(1 << 3); top->eval();
    bus_cycle(2);                        // held low for two 7M periods
    ckx("a held request registers once", (top->registered >> 3) & 1, 1);
    bus_cycle(2);
    ckx("and stays registered while it is held",
        (top->registered >> 3) & 1, 1);
    top->br_n = 0x7F; top->eval();
    bus_cycle(2);
    ckx("and after it is released", (top->registered >> 3) & 1, 1);

    reset_chip();
    top->br_n = 0x7F & ~(1 << 4); top->eval();
    bus_cycle(1);
    top->br_n = 0x7F; top->eval();
    bus_cycle(2);
    ckx("a strobe registers its slot", (top->registered >> 4) & 1, 1);

    // The same pulse again unregisters.
    top->br_n = 0x7F & ~(1 << 4); top->eval();
    bus_cycle(1);
    top->br_n = 0x7F; top->eval();
    bus_cycle(2);
    ckx("the same strobe again unregisters it", top->registered, 0);

    // Two masters, and the grant moves between them rather than
    // sticking: "the bus controller does, however, make sure that all
    // masters are fairly scheduled so that no starvation occurs".
    printf("\nand are scheduled fairly\n");
    reset_chip();
    for (int s = 1; s <= 2; s++) {
        top->br_n = 0x7F & ~(1 << s); top->eval();
        bus_cycle(1);
        top->br_n = 0x7F; top->eval();
        bus_cycle(1);
    }
    ckx("both are registered", top->registered, (1 << 1) | (1 << 2));
    bool seen1 = false, seen2 = false;
    for (int i = 0; i < 40; i++) {
        bus_cycle(1);
        if (top->granted == 1) seen1 = true;
        if (top->granted == 2) seen2 = true;
    }
    ck("and the grant visits both", seen1 && seen2);

    // ...but not in the middle of a cycle. "/BGN is negated shortly
    // after the master asserts /FCS": the grant buys ONE FULL CYCLE,
    // so moving it while /FCS is low would hand the bus to a second
    // master mid-transfer.
    top->fcs_n = 0; top->z3_cycle = 1; top->eval();
    bus_cycle(1);
    int held = top->granted;
    bool moved = false;
    for (int i = 0; i < 20; i++) {
        bus_cycle(1);
        if (top->granted != held) moved = true;
    }
    ck("and holds still for the length of a cycle", !moved);
    top->fcs_n = 1; top->eval(); bus_cycle(2);

    // A timed-out cycle unregisters whoever was granted it.
    printf("\na timed-out cycle unregisters its master\n");
    reset_chip();
    top->br_n = 0x7F & ~(1 << 6); top->eval();
    bus_cycle(1);
    top->br_n = 0x7F; top->eval();
    bus_cycle(2);
    ckx("the master is registered", (top->registered >> 6) & 1, 1);
    ckx("and granted", top->granted, 6);
    top->z3_cycle = 1; top->fcs_n = 0; top->eval();
    bus_cycle(200);
    ck("its cycle times out", top->berr_n == 0);
    top->fcs_n = 1; top->eval();
    bus_cycle(2);
    ckx("and it is unregistered -- a dead card cannot hold the bus",
        (top->registered >> 6) & 1, 0);

    // ---- the buffers and /OWN --------------------------------------------------
    printf("\nthe buffers and who owns the bus\n");
    reset_chip();
    top->z3_cycle = 1; top->fcs_n = 0; top->rw = 1; top->eval();
    clk1(); clk1();
    ck("a read points the buffers towards the card", top->ddir == 1);
    top->rw = 0; top->eval();
    ck("a write points them the other way", top->ddir == 0);
    top->fcs_n = 1; top->eval(); clk1();

    ck("/OWN is released while the CPU has the bus", top->own_n == 1);
    top->bgack_n = 0; top->eval();
    ck("and asserted when a card takes it", top->own_n == 0);
    top->bgack_n = 1; top->eval();
    ck("released when it gives it back", top->own_n == 1);

    // ---- the arbiter is still in there -----------------------------------------
    //
    // One check only: it is Buster, instantiated rather than copied,
    // and tb_buster tests it properly.
    printf("\nthe arbiter inside\n");
    reset_chip();
    top->br_n = 0x7F & ~(1 << 2); top->eval();
    ck("a card's request reaches the CPU", top->cpu_br_n == 0);
    for (int i = 0; i < 10; i++) {
        top->cpu_bg_n = top->cpu_br_n; top->eval();
        clk1();
    }
    ckx("and it is granted", (top->bg_n >> 2) & 1, 0);

    printf("\nthe buffer control set follows the phases\n");
    // The real part drives the address and data transceivers separately
    // because a multiplexed bus has the address on it in one phase and
    // the data in another -- one enable cannot serve both.
    reset_chip();
    ck("nothing is enabled when nothing is happening",
       top->dboe0_n && top->dboe1_n && top->aboe0_n && top->aboe2_n);
    // /DB16 says "this CYCLE's path is sixteen bits", so with no cycle
    // it says nothing. Asserting it idle would tell the transceivers a
    // width for an access that is not happening.
    ck("and /DB16 says nothing with no cycle", top->db16_n == 1);
    ck("nor does DBLT latch anything", top->dblt == 0);

    // A ZORRO III cycle: the address phase drives all three address
    // groups, and the data phase both data halves.
    top->z3_cycle = 1; top->cpu_master = 1; top->rw = 1;
    top->fcs_n = 0; top->eval(); clk1();
    ck("the address buffers come on for the address phase",
       top->aboe0_n == 0 && top->aboe1_n == 0);
    // /DS0 belongs to the quick interrupt cycle's vector phase and to
    // nothing else -- Zorro II's four byte strobes are `ds_n`. A
    // controller that asserted it for an ordinary cycle would be
    // telling a card to drive a vector in the middle of a data phase.
    ck("but /DS0 is not asserted: this is not a vector phase",
       top->ds0_n == 1);
    ck("including the high group, which is Zorro III's",
       top->aboe2_n == 0);
    ck("and the path is not sixteen bits", top->db16_n == 1);
    for (int i = 0; i < 4; i++) clk1();
    if (!top->doe) for (int i = 0; i < 8 && !top->doe; i++) clk1();
    ck("the data buffers come on for the data phase", top->dboe0_n == 0);
    ck("both halves, on a 32-bit cycle", top->dboe1_n == 0);
    // The CPU is master and reading, so the card supplies the data and
    // it goes to the processor.
    ck("and /D2P points at the processor on a CPU read", top->d2p_n == 0);
    top->rw = 0; top->eval();
    ck("but at the card on a CPU write", top->d2p_n == 1);
    // A card master is the other way round: its read takes data FROM
    // Amiga memory, so that goes to the card.
    top->cpu_master = 0; top->rw = 1; top->eval();
    ck("a card master reading points at the card", top->d2p_n == 1);
    top->rw = 0; top->eval();
    ck("and writing points at the processor", top->d2p_n == 0);
    top->cpu_master = 1; top->rw = 1; top->eval();
    top->fcs_n = 1; top->eval(); clk1(); clk1();

    printf("\nand a Zorro II cycle is sixteen bits\n");
    // That bus has D15..D0 and nothing above it, so the upper data
    // buffer must stay off: enabling it would drive the top half of the
    // backplane from a card that has no pins there.
    reset_chip();
    top->z3_cycle = 0; top->cpu_master = 1; top->rw = 1;
    top->fcs_n = 0; top->eval();
    // A Zorro II cycle runs on 7M and CDAC, which `bus_cycle`
    // generates -- plain clocks never reach its S-states.
    for (int i = 0; i < 8 && !top->doe; i++) bus_cycle(i);
    ck("the path is reported as sixteen bits", top->db16_n == 0);
    ck("the low data buffer is on", top->dboe0_n == 0);
    ck("and the high one is NOT", top->dboe1_n == 1);
    ck("nor is the high address group", top->aboe2_n == 1);

    // THE ADDRESS STAYS DRIVEN FOR THE WHOLE ZORRO II ACCESS, which is
    // what `addr_hold` is for: that bus is not multiplexed, so the
    // address has to be there when the data is. A core that drove the
    // address buffers from the latch pulse alone would release them
    // after one clock and the card would see its address vanish.
    ck("the address buffers are still on in the data phase",
       top->aboe0_n == 0 && top->aboe1_n == 0);

    top->fcs_n = 1; top->eval(); clk1();

    printf("\n/WAIT disables the decoding, it does not hold the cycle off\n");
    // The Developer Notes §11.1: asserting it "will disable address
    // decoding ... by the BUSTER chip". A controller that started the
    // cycle and then withheld the acknowledgement would have the
    // backplane driven while the cache was still deciding whether it
    // owned the address, which is the thing /WAIT exists to prevent.
    reset_chip();
    top->wait_n = 0;
    top->z3_cycle = 1; top->cpu_master = 1; top->rw = 1;
    top->fcs_n = 0; top->eval();
    for (int i = 0; i < 8; i++) clk1();
    ckx("no cycle started at all", top->phase, 0);
    ck("and nothing was latched", top->addr_latch == 0);
    ck("nor are the buffers on", top->doe == 0);

    top->fcs_n = 1; top->eval(); clk1();
    top->wait_n = 1;
    top->fcs_n = 0; top->eval();
    for (int i = 0; i < 4; i++) clk1();
    ck("and released, the same cycle runs", top->phase != 0);

    printf("\n/LOCK holds the grant where it is\n");
    // A master asserts it at address time and keeps it across cycles.
    // A read-modify-write that lost the bus between its halves is not a
    // read-modify-write, which is the whole point of the signal.
    reset_chip();
    // Register two masters so there is somewhere to rotate to.
    // Register two masters, so there is somewhere to rotate to. A
    // registration is a one-7M-period strobe, not a level -- see the
    // section above.
    for (int slot : {1, 2}) {
        top->br_n = 0x7F & ~(1 << slot); top->eval();
        bus_cycle(1);
        top->br_n = 0x7F; top->eval();
        bus_cycle(2);
    }
    int first = top->granted;
    // The rotation happens on a 7M edge, which is what `bus_cycle`
    // generates -- a plain clock does not reach it.
    // Checked at EVERY step, not only at the end: with two masters the
    // grant alternates, so an even number of rotations lands back where
    // it started and a final-state check cannot tell that from not
    // having moved at all.
    top->lock_n = 0; top->fcs_n = 1; top->eval();
    int moves = 0;
    for (int i = 0; i < 8; i++) {
        bus_cycle(3 + i);
        if (top->granted != first) moves++;
    }
    ckx("the grant did not move, at any point", moves, 0);
    top->lock_n = 1; top->eval();
    bool rotated = false;
    for (int i = 0; i < 8 && !rotated; i++) {
        bus_cycle(20 + i);
        if (top->granted != first) rotated = true;
    }
    ck("and released, it rotates again", rotated);

    printf("\n/CINH is passed on, not acted on\n");
    // A slave says "do not cache this cycle" at slave time; the chip
    // that needs to know is the CPU's cache controller, not this one.
    // Latched for the whole cycle, because a cache needs it for the
    // access and not for the one clock the slave held it.
    reset_chip();
    ck("nothing inhibited to begin with", top->cache_inhibit == 0);
    top->z3_cycle = 1; top->cpu_master = 1; top->fcs_n = 0; top->eval();
    clk1(); clk1();
    top->ciin_n = 0; top->eval(); clk1();
    top->ciin_n = 1; top->eval(); clk1();
    ck("asserted once, it stays asserted for the cycle",
       top->cache_inhibit == 1);
    top->fcs_n = 1; top->eval(); clk1(); clk1();
    ck("and clears when the cycle ends", top->cache_inhibit == 0);

    printf("\nthe quick interrupt cycle: the polling phase\n");
    // A Zorro III card supplies its own vector, which the Zorro II
    // chain cannot. The controller runs two phases, and this testbench
    // plays the CARDS: they answer the poll with /SLAVEn and the
    // controller asserts one of them back.
    reset_chip();
    top->ivec_cycle = 1; top->int_num = 2; top->cpu_master = 1;
    top->fcs_n = 0; top->eval(); clk1();
    ckx("the cycle goes to the polling phase", top->phase, 8);
    ck("with /MTCR asserted, as it goes out with /FCS",
       top->mtcr_n == 0);
    ck("and nothing is latched: there is no address",
       top->addr_latch == 0);

    // Two cards answer, and /MTCR is negated so they let go. The
    // answers have to be TAKEN before that -- a controller that looked
    // afterwards would find nobody answering and autovector a cycle a
    // card had claimed.
    top->slave_n = 0x7F & ~((1 << 2) | (1 << 5)); top->eval();
    clk1(); clk1();
    // /MTCR is negated once the poll has been taken, and the cards let
    // go when it is.
    for (int i = 0; i < 4 && top->mtcr_n == 0; i++) clk1();
    ck("/MTCR is negated so the cards release /SLAVEn", top->mtcr_n == 1);
    top->slave_n = 0x7F; top->eval();
    for (int i = 0; i < 4 && top->phase != 9; i++) clk1();

    printf("\nand the vector phase asks ONE of them\n");
    ckx("the cycle is in the vector phase", top->phase, 9);
    // /MTCR is asserted by the phase's own body, so it is there a clock
    // after the phase is entered rather than on the same one.
    clk1();
    ck("/MTCR is asserted again", top->mtcr_n == 0);
    ck("and /DS0 with it", top->ds0_n == 0);
    // THE LOWEST answering slot, which is a choice -- the
    // specification does not say which of several to pick -- but a
    // deterministic one. A controller that picked differently from one
    // cycle to the next would deliver a different card's vector for
    // the same interrupt.
    ckx("the lowest answering slot is driven, and only it",
        top->slave_oe & 0x7F, 1 << 2);

    printf("\nthe card drives its vector and acknowledges\n");
    top->dtack_n = 0; top->eval(); clk1(); clk1();
    ckx("which ends the cycle", top->phase, 0);
    ck("and releases /MTCR", top->mtcr_n == 1);
    ckx("and /SLAVEn", top->slave_oe & 0x7F, 0);
    ck("and /DS0", top->ds0_n == 1);
    top->dtack_n = 1; top->fcs_n = 1; top->ivec_cycle = 0; top->eval();
    clk1();

    printf("\nnobody answering is an autovector interrupt\n");
    // The cycle ends without a vector phase, and the timeout is SHORT
    // because anything slow here delays the autovector response for
    // Zorro II interrupts too.
    reset_chip();
    top->ivec_cycle = 1; top->int_num = 6; top->cpu_master = 1;
    top->fcs_n = 0; top->eval();
    int clocks = 0;
    for (int i = 0; i < 40; i++) {
        clk1(); clocks++;
        if (top->phase == 0) break;
    }
    ckx("the cycle ended", top->phase, 0);
    ck("and quickly: no vector phase was entered", clocks < 10);
    ckx("nothing was driven back", top->slave_oe & 0x7F, 0);
    top->fcs_n = 1; top->ivec_cycle = 0; top->eval();

    printf("\nand an interrupt cycle is not a memory cycle\n");
    // It has no address, so nothing may be latched and no buffer may
    // come on: a controller that ran its ordinary address phase would
    // drive the backplane's address buffers at a cycle that has none.
    reset_chip();
    top->ivec_cycle = 1; top->cpu_master = 1; top->fcs_n = 0;
    top->eval();
    int latched = 0, buffers = 0;
    for (int i = 0; i < 8; i++) {
        clk1();
        if (top->addr_latch) latched++;
        if (top->doe) buffers++;
    }
    ckx("no address was latched", latched, 0);
    ckx("and no data buffer came on", buffers, 0);
    top->fcs_n = 1; top->ivec_cycle = 0; top->eval();

    printf("\nDBLT is the data latch under the package's name\n");
    // Checked across everything this testbench has run: the two must
    // agree on every clock of every cycle, and the Zorro II exercise
    // above is what actually drives the latch.
    ck("the data latch fired at some point", dlatches_total > 0);
    ckx("and DBLT agreed with it on every clock", dblt_mismatch, 0);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
