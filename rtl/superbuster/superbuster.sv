// superbuster.sv - Super Buster, the A3000/A4000 Zorro III bus
// controller.
//
// Buster's job on a 32-bit backplane. Two things make it a different
// chip rather than a bigger one:
//
//   THE BUS IS MULTIPLEXED. A Zorro III cycle puts the ADDRESS on the
//   data lines first and the data afterwards, which is how 32 bits of
//   address and 32 of data fit a connector built for 24 and 16. So a
//   cycle has phases, and something has to sequence them and latch the
//   address at the right moment. On Zorro II the address and data had
//   their own pins and there was nothing to sequence.
//
//   IT HAS TO DO BOTH. An A3000's slots take Zorro II cards as well,
//   and the same connector carries both protocols. Which one a cycle
//   uses is decided per cycle by the ADDRESS, not per machine, so this
//   chip contains Buster as well as itself.
//
// THE SOURCE IS NOW PRIMARY. This module used to carry a model of the
// cycle with its phase lengths invented, and said so. The *Zorro III
// Bus Specification* revision 1.10 (Dave Haynie, Commodore-Amiga, 20
// March 1991) and the Zorro III chapters of the *A4000/A3000 Hardware
// Developer Notes* v1.11 are now on this machine, and what is below is
// from them -- see doc/zorro.md, which quotes the parts that are
// load-bearing. Section numbers in the comments are that specification.
//
// WHICH SIDE OF A CYCLE THIS CHIP IS ON, because the first version got
// it backwards. §3.3: the MASTER drives /MTCR, the SLAVE answers with
// /MTACK. For the ordinary case -- the CPU reaching an expansion card --
// the bus controller is the master's agent on the backplane: it turns
// the 68030's cycle into a Zorro III cycle, so it drives /FCS, /MTCR,
// the strobes and DOE, and it RECEIVES /SLAVEn, /MTACK and /DTACK. A
// cycle mastered by a card is a pass-through, and this core watches it
// rather than driving it; `cpu_master` says which case it is in.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module superbuster #(
    // Zorro III slots. Seven is the most a backplane can have.
    parameter int SLOTS = 7,

    // How many 7M clocks a cycle may take before the controller calls
    // it dead. UNVERIFIED: the specification says a timeout
    // unregisters the master whose cycle timed out (§3.4) and does not
    // give the period.
    parameter int TIMEOUT = 128
) (
    input  var logic             clk,
    input  var logic             rst,

    // ---- the Zorro II clocks ----
    //
    // A Zorro III cycle has no clock at all (§3.1): "There is no bus
    // clock visible on the expansion bus; the standard Zorro II clocks
    // are still active during Zorro III cycles, but they have no
    // relationship to the Zorro II bus cycle." A Zorro II cycle is
    // another matter -- it is synchronous to 7M, four clocks minimum,
    // one clock per wait state -- so the compatibility sequencer below
    // needs the edges, and takes them as enables in the way every other
    // chip in this project takes `cck`.
    input  var logic             c7m_rise,
    input  var logic             c7m_fall,
    input  var logic             cdac_fall,

    // ---- Zorro II arbitration ----
    input  var logic [SLOTS-1:0] br_n,
    output var logic [SLOTS-1:0] bg_n,
    output var logic             cpu_br_n,
    input  var logic             cpu_bg_n,
    input  var logic             bgack_n,
    input  var logic             as_n,
    input  var logic             dtack_n,

    // ---- the cycle ----
    input  var logic             fcs_n,       // the full cycle strobe
    input  var logic             z3_cycle,    // the address is in Zorro III space
    input  var logic             local_cycle, // ...or on the local bus
    input  var logic             cpu_master,  // the CPU owns this cycle
    input  var logic             rw,          // 1 = read
    input  var logic             xrdy,        // Zorro II: not ready yet

    // ---- /WAIT (pin 22), the cache's hold-off ----------------------------
    //
    // The A4000/A3000 Hardware Developer Notes §11.1: "Asserting this
    // signal will disable address decoding of onboard Fast RAM by the
    // RAMSEY chip and Zorro II/III bus accesses by the BUSTER chip."
    // Ramsey has implemented its half for a while; this is Buster's.
    //
    // DISABLE DECODING, not withhold the acknowledgement. A controller
    // that started the cycle and then held it off would have the
    // backplane driven while the cache was still deciding whether it
    // owned the address -- which is the whole thing /WAIT exists to
    // prevent.
    input  var logic             wait_n,

    // ---- /LOCK (§3.2.1), a master holding the bus across cycles ----------
    //
    // Asserted by the master at ADDRESS TIME and held, and the
    // controller's part is to grant that master consecutive full cycles
    // rather than rotating to the next. A read-modify-write that lost
    // the bus between its halves is not a read-modify-write.
    input  var logic             lock_n,

    // ---- /CINH (§3.2.2) on pin 18, _CIIN -------------------------------
    //
    // A slave saying "do not cache this cycle", asserted at slave time.
    // It is an input to whatever CACHES and not to this controller, so
    // the honest thing is to pass it on rather than act on it: the pin
    // exists, the information is real, and the chip that needs it is
    // the CPU's cache controller.
    input  var logic             ciin_n,
    output var logic             cache_inhibit,

    // Each slot's own /SLAVEn, which is a NON-BUSSED signal (§6.1.4):
    // one per slot, so the controller can tell which card answered --
    // and notice when two did.
    input  var logic [SLOTS-1:0] slave_n,

    // ---- multiple transfer cycles (§3.3) ----
    input  var logic             mt_want,     // the master can take more
    input  var logic             mtack_n,     // the slave can supply more
    output var logic             mtcr_n,      // the master's strobe
    input  var logic             xfer_done,   // this transfer is acknowledged

    // ---- what the backplane needs doing ----
    output var logic             addr_latch,  // latch the address NOW
    output var logic             addr_hold,   // ...and keep A8-A23 driven
    output var logic             doe,         // data buffers enabled
    output var logic             ddir,        // 1 = towards the card
    output var logic             own_n,       // a card owns the bus
    output var logic             ccs_n,       // Zorro II's /AS
    output var logic [3:0]       ds_n,        // Zorro II's /UDS, /LDS
    output var logic             data_latch,  // Zorro II: take the data
    output var logic             auto_dtack_n,// Zorro II: the controller's
    output var logic             berr_n,      // a bus collision, or a timeout

    // ---- Zorro III registration (§3.4) ----
    output var logic [SLOTS-1:0] registered,  // who is in the schedule
    output var logic [2:0]       granted,     // and whose turn it is

    // ---- the quick interrupt cycle (§3.5) ---------------------------------
    //
    // A Zorro III card can supply its own interrupt vector, which the
    // Zorro II chain cannot. The controller starts an interrupt vector
    // cycle -- FC 7, CPU space type 15, the interrupt number on A1-A3 --
    // and runs two phases:
    //
    //   POLLING   every card asserting that interrupt AND holding a
    //             vector asserts /SLAVEn. /MTCR is then negated and
    //             they all release it. The cycle does NOT end.
    //   VECTOR    the controller asserts ONE /SLAVEn back, with /MTCR
    //             and /DS0 and no address. That card drives its 8-bit
    //             vector on AD15-AD8 and /DTACK.
    //
    // SO /SLAVEn IS BIDIRECTIONAL, which nothing else in this chip
    // needs and which is why it is worth saying twice: in every other
    // cycle the cards drive it and the controller counts, and in the
    // vector phase the controller drives one of them back. A core with
    // /SLAVEn as a plain input cannot run this cycle at all.
    //
    // The space decode arrives pre-decoded, as `z3_cycle` and
    // `local_cycle` do -- the pin table's _IOZ2, _MEMZ2, _ADDRZ3 and
    // _BIGZ are the same information on pins this core does not have.
    input  var logic             ivec_cycle,  // FC 7, CPU space type 15
    // A1-A3: which interrupt. Accepted and NOT used, and that is the
    // division of labour the specification describes rather than an
    // omission: "every card asserting that interrupt and holding a
    // vector asserts /SLAVEn" -- the CARD decodes the number. The
    // controller's part is to run the cycle and pick one answer.
    input  var logic [2:0]       int_num,
    output var logic [SLOTS-1:0] slave_out_n, // the controller's turn
    output var logic [SLOTS-1:0] slave_oe,    // ...and when it is
    output var logic             ds0_n,       // the vector phase's strobe

    // ---- the buffer control set ------------------------------------------
    //
    // The real part drives the address and data transceivers
    // SEPARATELY AND IN GROUPS, which is what a multiplexed 32-bit bus
    // needs: the address is on the bus in one phase and the data in
    // another, so one enable cannot serve both. This core decided one
    // `doe` and one `ddir`; these are that decision fanned out onto the
    // pins the package has, the same shape of change as Budgie's /CAS
    // fan-out.
    //
    // THE GROUPING IS A READING OF THE NAMES, and it is the part to
    // check against a board: two data enables for the two halves of a
    // 32-bit path, three address enables for the three groups a Zorro
    // III address is driven in. What is NOT a reading is that they must
    // be separate from each other, which the pin count settles.
    output var logic             dboe0_n,     // D15..D0
    output var logic             dboe1_n,     // D31..D16
    output var logic             aboe0_n,
    output var logic             aboe1_n,
    output var logic             aboe2_n,
    output var logic             d2p_n,       // data towards the processor
    output var logic             db16_n,      // this cycle's path is 16 bits
    output var logic             dblt,        // latch the data

    // ---- for a testbench, and for anyone debugging a backplane ----
    output var logic [3:0]       phase
);

    // ---- the Zorro II arbiter ------------------------------------------------
    //
    // Instantiated rather than copied: the protocol is the CPU's, not
    // the backplane's, and it did not change. Its buffer outputs are
    // unconnected on purpose -- the multiplexed bus has its own rules
    // about when the data buffers may be on, and they are below. /OWN
    // is the same question on both buses, "has a card taken it?", so
    // that one comes from the arbiter.
    // /SLAVEn goes to the arbiter as well as being counted here. The
    // two counts are the same count, and this one is kept because the
    // Zorro III cycle needs it in a state machine the Zorro II arbiter
    // has no business knowing about -- but the arbiter's copy is what
    // reports a collision on a Zorro II cycle, which is the bus this
    // chip inherits.
    buster #(.SLOTS(SLOTS)) u_arb (
        .clk(clk), .rst(rst),
        .br_n(br_n), .bg_n(bg_n),
        .slave_n(slave_n), .any_slave(), .collision(),
        .cpu_br_n(cpu_br_n), .cpu_bg_n(cpu_bg_n),
        .bgack_n(bgack_n), .as_n(as_n), .dtack_n(dtack_n),
        .own_n(own_n), .doe(), .ddir(),
        .rw(rw)
    );

    // ---- edges -----------------------------------------------------------------
    logic fcs_q;
    always_ff @(posedge clk) begin
        if (rst) fcs_q <= 1'b1;
        else     fcs_q <= fcs_n;
    end
    wire fcs_fall = fcs_q & ~fcs_n;
    wire fcs_rise = ~fcs_q & fcs_n;

    // ---- the bus collision (§3.1.2) ------------------------------------------
    //
    // "Only one slave may respond to any given bus address; the bus
    // controller will generate a /BERR signal if more than one slave
    // responds to an address, or if a single slave responds to an
    // address reserved for the local bus (this is called a bus
    // collision, and should never happen in normal operation)."
    //
    // So this is not a wire, it is a count: the controller has each
    // slot's /SLAVEn separately -- they are non-bussed -- and two of
    // them low at once is the fault. A controller that took one bussed
    // /SLAVE signal could not detect it at all, which is why the port
    // above is a vector.
    wire [SLOTS-1:0] answering = ~slave_n;

    logic [3:0] answers;
    always_comb begin
        answers = 4'd0;
        for (int i = 0; i < SLOTS; i++)
            if (answering[i]) answers = answers + 4'd1;
    end

    wire any_answer  = (answers != 4'd0);
    wire collision   = ~fcs_n & ((answers > 4'd1) | (any_answer & local_cycle));

    // ---- the cycle ------------------------------------------------------------
    //
    // P_IDLE    /FCS high, nothing happening
    // P_ADDR    /FCS low, the ADDRESS is on the multiplexed bus
    // P_DATA    the address has been latched; the data phase
    // P_SHORT   a short cycle of a multiple transfer (§3.3)
    // the Z2_* states are the Zorro II cycle inscribed in a Zorro III
    //           one (§3.6), which is synchronous and counts S-states.
    typedef enum logic [3:0] {
        P_IDLE  = 4'd0,
        P_ADDR  = 4'd1,
        P_DATA  = 4'd2,
        P_SHORT = 4'd3,
        Z2_SYNC = 4'd4,   // /FCS seen, waiting for the CDAC edge
        Z2_S3   = 4'd5,   // /CCS out on rising 7M
        Z2_S4   = 4'd6,   // DOE, the write strobes, the automatic /DTACK
        Z2_WAIT = 4'd7,   // sampling /DTACK, one wait state per clock
                          // (and then S6-S7, where the data is taken)
        // ---- the quick interrupt cycle (§3.5) ----
        P_IPOLL = 4'd8,   // every card with a vector answers
        P_IVEC  = 4'd9    // one of them is asked for it
    } phase_t;

    phase_t ph;

    // The quick interrupt cycle's own state: who answered the poll,
    // and a counter for its two short timeouts.
    logic [SLOTS-1:0] ivec_answers;
    logic [3:0]       ivec_cnt;

    logic       latch_q, dlatch_q;
    logic       mtcr_q;
    logic       mt_run;        // a multiple transfer is in progress
    logic       mtack_live;    // ...and the slave can still take more
    logic       ccs_q;
    logic [3:0] ds_q;
    logic       doe_q;
    logic       adtack_q;
    logic       berr_q;
    logic       taking;      // answered; the data comes at S7's edge
    logic [$clog2(TIMEOUT + 1) - 1:0] age;

    // Which strobes a Zorro II access wants. §3.6 names /DS3 and /DS2
    // as "the /UDS and /LDS replacements, respectively", so a 16-bit
    // card sees its two strobes on those two lines and the other two
    // stay high -- a Zorro II card has no use for the upper 16 bits of
    // a 32-bit bus and must not be told about them.
    localparam logic [3:0] DS_Z2 = 4'b0011;   // /DS3 and /DS2 low

    always_ff @(posedge clk) begin
        if (rst) begin
            ph         <= P_IDLE;
            latch_q    <= 1'b0;
            dlatch_q   <= 1'b0;
            mtcr_q     <= 1'b0;
            mt_run     <= 1'b0;
            mtack_live <= 1'b0;
            ccs_q      <= 1'b0;
            ds_q       <= 4'b1111;
            doe_q      <= 1'b0;
            adtack_q   <= 1'b0;
            berr_q     <= 1'b0;
            taking     <= 1'b0;
            age        <= '0;
        end else begin
            latch_q  <= 1'b0;
            dlatch_q <= 1'b0;

            // A collision is reported for as long as it exists; a
            // timeout latches until the cycle ends.
            if (fcs_rise) begin
                berr_q <= 1'b0;
                age    <= '0;
            end else if (~fcs_n && c7m_rise) begin
                if (age == TIMEOUT[$bits(age)-1:0]) berr_q <= 1'b1;
                else                                age    <= age + 1'b1;
            end

            unique case (ph)

            P_IDLE: begin
                taking   <= 1'b0;
                ccs_q    <= 1'b0;
                ds_q     <= 4'b1111;
                doe_q    <= 1'b0;
                adtack_q <= 1'b0;
                mtcr_q   <= 1'b0;
                mt_run   <= 1'b0;
                // /WAIT DISABLES THE DECODE, so a cycle does not start
                // at all while the cache is deciding. Checked here, at
                // the one place a cycle begins, rather than sprinkled
                // through the phases.
                if (fcs_fall && wait_n && ivec_cycle) begin
                    // An interrupt vector cycle, which is neither a
                    // Zorro III nor a Zorro II access: /MTCR goes out
                    // with /FCS and every card with a vector for this
                    // interrupt answers.
                    latch_q      <= 1'b0;   // no address to latch
                    mtcr_q       <= 1'b1;
                    ph           <= P_IPOLL;
                    ivec_cnt     <= '0;
                    ivec_answers <= '0;
                end else if (fcs_fall && wait_n) begin
                    // THE ADDRESS IS LATCHED ON /FCS FALLING (§3.1.2),
                    // whichever kind of cycle this turns out to be --
                    // the decode that decides Zorro II or Zorro III is
                    // asynchronous and is done by the time /FCS
                    // arrives, but the latch pulse is the strobe's own.
                    latch_q <= 1'b1;
                    if (z3_cycle) begin
                        ph <= P_ADDR;
                        // §3.3: the master asserts /MTCR *with* /FCS
                        // when it can take a multiple transfer.
                        mtcr_q <= mt_want & cpu_master;
                        mt_run <= mt_want & cpu_master;
                    end else begin
                        // A Zorro II access: synchronise /FCS on the
                        // falling edge of CDAC (§3.6) and then run the
                        // 68000's S-states.
                        ph <= Z2_SYNC;
                    end
                end
            end

            // ---- a Zorro III cycle ------------------------------------------
            // ---- the polling phase (§3.5) --------------------------------
            //
            // /MTCR is negated and the cards release /SLAVEn, so the
            // answers have to be TAKEN before that -- which is why they
            // are latched here and not read in the next phase. A core
            // that looked after negating /MTCR would find nobody
            // answering and autovector a cycle a card had claimed.
            P_IPOLL: begin
                ivec_cnt <= ivec_cnt + 1'b1;
                if (ivec_cnt < 4'd2) begin
                    // THE POLL IS OPEN: accumulate the answers while
                    // /MTCR is still asserted. ACCUMULATE and not
                    // sample, because a card answers in its own time
                    // and two cards need not answer on the same clock.
                    //
                    // And the answers must be taken BEFORE /MTCR is
                    // negated, because the cards release /SLAVEn when
                    // it is -- a controller that read them afterwards
                    // would find nobody answering and autovector a
                    // cycle a card had claimed. Which is what the first
                    // version of this block did: it latched every
                    // clock, so the release overwrote the answers.
                    ivec_answers <= ivec_answers | answering;
                end else begin
                    // Negated; the cards let go and the answers are
                    // frozen by the condition above.
                    mtcr_q <= 1'b0;
                    if (ivec_cnt >= 4'd3)
                        // Nobody holding a vector means an autovector
                        // interrupt, and the cycle ends. THE TIMEOUT IS
                        // SHORT, which the specification is explicit
                        // about: anything slow here delays the
                        // autovector response for Zorro II interrupts
                        // as well.
                        ph <= (|ivec_answers) ? P_IVEC : P_IDLE;
                end
            end

            // ---- the vector phase ----------------------------------------
            //
            // ONE /SLAVEn back, with /MTCR and /DS0 and no address.
            P_IVEC: begin
                mtcr_q <= 1'b1;
                if (!dtack_n || ivec_cnt >= 4'd12) begin
                    // The card has driven its vector, or has not: the
                    // short timeout again.
                    mtcr_q <= 1'b0;
                    ph     <= P_IDLE;
                end
                ivec_cnt <= ivec_cnt + 1'b1;
            end

            P_ADDR: begin
                // "the bus master will tri-state the addressing
                // information very shortly after /FCS is asserted" --
                // except in Zorro II space, where A8-A23 stay driven.
                // One clock, then the data phase: the length is a
                // timing specification on the real bus rather than a
                // state, and what matters here is the order.
                doe_q <= 1'b1;        // DOE starts the data phase
                ph    <= P_DATA;
            end

            P_DATA: begin
                // The master samples /MTACK on the FALLING EDGE of
                // /MTCR (§3.3), which here is the clock on which the
                // strobe is dropped.
                if (fcs_n) begin
                    ph <= P_IDLE;
                end else if (mt_run && xfer_done) begin
                    mtcr_q <= 1'b0;
                    // "If either /MTCR or /MTACK is negated for a
                    // cycle, that cycle will be a basic full cycle."
                    // The first transfer is the one case where /MTACK
                    // is read live rather than from the sample below:
                    // at /FCS time, when the strobe for this transfer
                    // fell, no slave had answered yet.
                    ph <= (~mtack_n & mt_want) ? P_SHORT : P_DATA;
                end
            end

            P_SHORT: begin
                // A short cycle: /FCS and DOE stay asserted, the master
                // changes A7-A2 and asserts /MTCR again. This is the
                // state the strobe is low in.
                if (fcs_n) begin
                    ph <= P_IDLE;
                end else if (~mtcr_q) begin
                    // The strobe goes low to start the short cycle --
                    // and THIS is the falling edge of /MTCR, which is
                    // where §3.3 says the master samples /MTACK. The
                    // sample is kept, not acted on: a slave that cannot
                    // take another short cycle "negates /MTACK one
                    // short cycle ahead of time", so what it says here
                    // decides whether anything follows the short cycle
                    // that is only now beginning.
                    mtcr_q     <= 1'b1;
                    mtack_live <= ~mtack_n;
                end else if (xfer_done) begin
                    mtcr_q <= 1'b0;
                    // The sample taken at this short cycle's own strobe
                    // decides what comes after it. Reading /MTACK live
                    // here instead would work for a slave that answers
                    // late and fail for one that obeys the
                    // one-cycle-ahead rule -- it would run one short
                    // cycle too many into a card that had already said
                    // no, which is a card driving data into a cycle the
                    // controller has stopped waiting for.
                    if (mtack_live && mt_want)
                        ph <= P_SHORT;
                    else
                        ph <= P_DATA;   // that was the last transfer
                end
            end

            // ---- a Zorro II cycle inside a Zorro III one (§3.6) -------------
            Z2_SYNC: begin
                // "The bus controller synchs the asynchronous /FCS on
                // the falling edge of CDAC, then drives /CCS... out on
                // the rising edge of 7M, based on that synched /FCS."
                if (fcs_n)          ph <= P_IDLE;
                else if (cdac_fall) ph <= Z2_S3;
            end

            Z2_S3: begin
                if (fcs_n) begin
                    ph <= P_IDLE;
                end else if (c7m_rise) begin
                    ccs_q <= 1'b1;
                    // "For a read cycle, /DS3 and/or /DS2... would be
                    // asserted along with /CCS; write cycles see those
                    // lines asserted on the next rising edge of 7M, at
                    // S4 time."
                    if (rw) ds_q <= DS_Z2;
                    ph <= Z2_S4;
                end
            end

            Z2_S4: begin
                if (fcs_n) begin
                    ph <= P_IDLE;
                end else if (c7m_rise) begin
                    if (!rw) ds_q <= DS_Z2;
                    doe_q <= 1'b1;             // "at the start of S4"
                    // "The controller will drive its automatic /DTACK
                    // at the start of S4, leaving plenty of time for
                    // the sampling to come at S5." XRDY is the Zorro II
                    // signal a card delays it with.
                    adtack_q <= xrdy;
                    ph <= Z2_WAIT;
                end
            end

            Z2_WAIT: begin
                // "The bus controller starts to sample /DTACK on the
                // falling edge of 7M between S4 and S5, adding wait
                // states until /DTACK is encountered."
                if (fcs_n) begin
                    ph <= P_IDLE;
                end else begin
                    // A card that is still not ready holds the
                    // controller's own /DTACK off.
                    if (c7m_rise) adtack_q <= adtack_q | xrdy;

                    // The sample and the data latch are a 7M period
                    // apart, and the specification puts them at named
                    // edges: sampling starts "on the falling edge of 7M
                    // between S4 and S5" -- the fall that begins S5 --
                    // and "the controller latches data on the falling
                    // 7M edge between S6 and S7", which is the next
                    // falling edge after that. A controller that
                    // latched at the sampling edge would take the data
                    // a whole bus clock before the card is required to
                    // have it there, which works on the bench with a
                    // fast card and fails on a slow one.
                    if (c7m_fall) begin
                        if (taking) begin
                            dlatch_q <= 1'b1;
                            ccs_q    <= 1'b0;
                            ds_q     <= 4'b1111;
                            // "Shortly thereafter, the controller
                            // negates /DTACK (when controlling it),
                            // DOE, and tri-states the data bus."
                            adtack_q <= 1'b0;
                            doe_q    <= 1'b0;
                            taking   <= 1'b0;
                            ph       <= P_DATA;  // waiting for /FCS
                        end else if (~dtack_n || adtack_q) begin
                            // Answered: this cycle ends at the next
                            // falling edge, S7's.
                            taking <= 1'b1;
                        end
                    end
                end
            end
            endcase
        end
    end

    assign phase      = ph;

    // ---- the vector phase's drive-back ---------------------------------------
    //
    // The LOWEST answering slot. The specification does not say which
    // of several the controller should pick, so this is a choice -- and
    // picking the lowest makes it deterministic, which matters more
    // than which one it is: a controller that picked differently from
    // one cycle to the next would deliver a different card's vector
    // for the same interrupt.
    logic [SLOTS-1:0] ivec_pick;
    always_comb begin
        ivec_pick = '0;
        for (int i = SLOTS - 1; i >= 0; i--)
            if (ivec_answers[i]) ivec_pick = SLOTS'(1) << i;
    end

    assign slave_out_n = ~ivec_pick;
    assign slave_oe    = (ph == P_IVEC) ? ivec_pick : '0;

    // /DS0 is the vector phase's strobe, and nothing else in this chip
    // drives it: Zorro II's four byte strobes are `ds_n`.
    assign ds0_n = ~(ph == P_IVEC);

    // See the port comment: the cards decode it.
    wire _unused_int_num = ^int_num;
    assign addr_latch = latch_q;
    assign data_latch = dlatch_q;

    // §3.6: "A Zorro II space access will cause A8-A23 to remain
    // asserted, rather than being tri-stated along with A24-A31, as the
    // Zorro III cycle normally does." A Zorro II card's address pins
    // are not multiplexed, so if the low address went away with the
    // rest the card would have nothing to decode.
    assign addr_hold = ~fcs_n & ~z3_cycle;

    // ---- the buffer control set, fanned out ---------------------------------
    //
    // A ZORRO II CYCLE IS SIXTEEN BITS, which is where /DB16 comes
    // from: that bus has D15..D0 and nothing above it. So the upper
    // data buffer stays off for one, and a core that enabled both
    // would drive the top half of the backplane from a card that has
    // no pins there.
    assign db16_n  = ~(~fcs_n & ~z3_cycle);

    assign dboe0_n = ~doe;
    assign dboe1_n = ~(doe & z3_cycle);

    // The address buffers follow the address, not the data. On a Zorro
    // III cycle the address is on the bus for its own phase and the
    // buffers are on for that; on a Zorro II cycle the address stays
    // driven for the whole access, which is what `addr_hold` says.
    wire addr_driven = addr_latch | addr_hold;
    assign aboe0_n = ~addr_driven;
    assign aboe1_n = ~addr_driven;
    // The third group is the high address, which only a Zorro III
    // cycle has: a Zorro II card sees A23..A1 and no more.
    assign aboe2_n = ~(addr_driven & z3_cycle);

    // TOWARDS THE PROCESSOR DEPENDS ON WHO IS MASTER, which `ddir`
    // alone does not capture -- it is `rw` and carries the card-master
    // view this core documents at its port. Both cases:
    //
    //   the CPU is master, reading     the card supplies: to processor
    //   the CPU is master, writing     the CPU supplies:  to card
    //   a card is master, reading      Amiga memory supplies: to card
    //   a card is master, writing      the card supplies: to processor
    //
    // So it is `rw` XOR "a card is master", and getting it wrong points
    // a transceiver into another transceiver for the whole data phase.
    wire to_processor = cpu_master ? rw : ~rw;
    assign d2p_n = ~to_processor;

    // The data latch, active high on this pin where Zorro II's own is
    // `data_latch`. Same moment, different name on the package.
    assign dblt = data_latch;

    // ---- /CINH passed on ----------------------------------------------------
    //
    // Latched for the cycle it belongs to: a slave asserts it at slave
    // time and the cache needs it for the whole access, not for the one
    // clock the slave held it.
    logic cinh_q;
    always_ff @(posedge clk) begin
        if (rst)             cinh_q <= 1'b0;
        else if (fcs_rise)   cinh_q <= 1'b0;   // the cycle is over
        else if (~ciin_n)    cinh_q <= 1'b1;
    end
    assign cache_inhibit = cinh_q;

    assign mtcr_n = ~mtcr_q;

    // THE DATA BUFFERS ARE OFF DURING THE ADDRESS PHASE, and this is
    // the one rule here that needed no document: the address is on the
    // same wires, so enabling the data buffers then would have two
    // things driving them.
    //
    // ...and off outside a cycle altogether, which is why /FCS gates
    // the registered enable rather than the state machine clearing it
    // one clock later: a buffer left on after the cycle frame has gone
    // is driving a bus whose next owner has already been granted it.
    assign doe = doe_q & ~fcs_n;

    // Direction follows R/W.
    assign ddir = rw;

    assign ccs_n = ~ccs_q;
    assign ds_n  = ds_q;

    assign auto_dtack_n = ~adtack_q;

    // /BERR for a bus collision while it lasts, and for a timed-out
    // cycle until the cycle ends.
    assign berr_n = ~(collision | berr_q);

    // ---- Zorro III registration (§3.4) ----------------------------------------
    //
    // "In order to register with the bus controller as a bus master, a
    // PIC asserts its private /BRN strobe on the rising edge of the 7M
    // clock, and negates it on the next rising edge."
    //
    // So a Zorro III master's request is a PULSE, where a Zorro II
    // master's is a level -- and that is the only way a backplane can
    // tell the two kinds of card apart. Unregistering is the same
    // pulse: the bit toggles.
    //
    // A grant buys ONE FULL CYCLE, with any number of short cycles
    // inside it, and "/BGN is negated shortly after the master asserts
    // /FCS unless the bus controller is planning to grant multiple full
    // cycles" -- which only a locked bus forces. A bus timeout
    // unregisters the master whose cycle timed out, "this guarantees
    // that an inactive registered master can't drag down the system".
    logic [SLOTS-1:0] br_at_7m, br_prev;
    logic [SLOTS-1:0] reg_q;
    logic [2:0]       grant_q;

    always_ff @(posedge clk) begin
        if (rst) begin
            br_at_7m <= {SLOTS{1'b1}};
            br_prev  <= {SLOTS{1'b1}};
            reg_q    <= '0;
            grant_q  <= 3'd0;
        end else begin
        if (c7m_rise) begin
            br_prev  <= br_at_7m;
            br_at_7m <= br_n;
            for (int i = 0; i < SLOTS; i++) begin
                // A request that was asserted on one rising edge and
                // gone on the next: the registration strobe. Sampled at
                // 7M and not at the core clock, because that is the
                // clock the specification names and a level held for
                // several core clocks is a Zorro II request, not this.
                if (!br_at_7m[i] && br_prev[i])
                    reg_q[i] <= ~reg_q[i];
            end
            // Round robin over the registered masters, one full cycle
            // each. Starting the search above the current holder is
            // what makes it fair: a fixed priority would let slot 1
            // starve slot 7 forever, which the specification is
            // explicit about avoiding.
            // /LOCK HOLDS THE GRANT WHERE IT IS (§3.2.1). A master
            // asserts it at address time and keeps it asserted across
            // cycles; the controller's part is to give that master
            // consecutive full cycles instead of rotating. A
            // read-modify-write that lost the bus between its halves
            // is not a read-modify-write, which is the whole point of
            // the signal.
            //
            // Checked here rather than at the cycle start because the
            // rotation is the thing being suppressed, and this is the
            // only place it happens.
            if (fcs_n && lock_n) begin
                for (int k = SLOTS; k > 0; k--) begin
                    // The slot `k` places after whoever holds the
                    // grant, wrapping; kept the width of the slot
                    // index, as in Buster, so there are no unused top
                    // bits to explain away. Counting down means the
                    // nearest registered slot is the one that sticks.
                    logic [2:0] i;
                    i = 3'((int'({1'b0, grant_q}) + k) % SLOTS);
                    if (reg_q[i]) grant_q <= i;
                end
            end
        end

        // A timed-out cycle unregisters its master, and this is NOT in
        // the 7M branch above: the end of a cycle is asynchronous to
        // 7M, and when the two coincided the registration sampling won
        // and the unregistering was lost -- which is a dead card
        // keeping its place in the schedule forever. Written after the
        // branch so that it wins on a tie, which is the behaviour the
        // specification asks for: the guarantee is that an inactive
        // master CANNOT drag the system down.
        if (berr_q && fcs_rise)
            reg_q[grant_q] <= 1'b0;
        end
    end

    assign registered = reg_q;
    assign granted    = grant_q;

endmodule

`default_nettype wire
