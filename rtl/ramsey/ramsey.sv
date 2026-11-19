// ramsey.sv - Ramsey: the A3000/A4000 DRAM controller.
//
// Ramsey drives up to 16 MB of 32-bit Fast RAM on the motherboard. It
// multiplexes addresses into row and column halves, generates /RAS and
// /CAS, refreshes the DRAM on a timer, and optionally runs page-mode and
// burst cycles for a 68030's cache line fills.
//
//   $DE0003  control register
//   $DE0043  version register -- $0D on a RAMSEY-04, $0F on a -07
//
// CONTROL REGISTER
//   0  PAGE     page mode
//   1  BURST    respond to /CBREQ and run 68030 burst cycles
//   2  WRAP     during a burst, allow all four longwords to occur; with
//               it clear the burst continues only while A3,A2 increase
//   3  RAMWIDTH 4-megabit (1M x 4) parts
//   7..6 refresh rate
//
// THE VERSION REGISTER IS LOAD-BEARING, not decoration. Page mode is
// broken on the original A3000's RAMSEY-04 ($0D) and crashes an A4000,
// so software is expected to read the version and refuse to enable it.
// A recreation that reported the wrong version would have configuration
// tools turn on a mode the silicon cannot do -- which is why the
// version is a parameter here rather than a constant, and why the
// control register stores PAGE even on a revision that cannot honour
// it: refusing the write would hide the problem from the tool whose job
// is to notice it.
//
// REFRESH IS NOT OPTIONAL and the rate is not a performance knob in the
// usual sense: DRAM forgets. The rate field trades memory bandwidth
// against margin, and the reported default on real machines is 238
// clocks between refreshes.
//
// UNVERIFIED: the control register's bit 3 and the refresh-rate field's
// position. The A3000+ specification documents PAGE, BURST and WRAP as
// bits 0, 1 and 2 and names a RAM-width bit and refresh-rate bits
// without this project having a copy that pins their positions down.
// They are parameters of the decode below, and the refresh divisor
// values (154, 238, 380, disabled) are the figures configuration tools
// report.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module ramsey #(
    // $0D is a RAMSEY-04, $0F a -07. See the note above: software reads
    // this to decide whether page mode is safe.
    parameter logic [7:0] VERSION = 8'h0F,

    // WHICH WAY ROUND RSPEED (pin 73) READS. The A3000's J851 jumper
    // block is on the same schematic sheet as the RAM size jumper and
    // nothing found says which position means which, so the sense is a
    // parameter rather than a guess dressed as a fact. Default:
    // asserted low means slow, which is the usual convention for a
    // strap named with a bar on a Commodore schematic.
    parameter int RSPEED_ACTIVE_LOW = 1,

    // Clocks between refreshes, selected by the rate field.
    parameter int REFRESH_0 = 154,
    parameter int REFRESH_1 = 238,
    parameter int REFRESH_2 = 380,

    // WHICH ADDRESS BITS PICK THE BANK. With the 1M x 4 parts an A3000
    // is fitted with, a bank is 1M long words -- 4 MB -- so the two
    // bits above a bank's worth of address are A23 and A22. With 4M x 4
    // parts a bank is 16 MB and the bits move up, which is what the
    // board's RAM size jumper (J852 on the Rev 9 schematic) is about.
    // UNVERIFIED: that the real part takes them from the address at all
    // rather than from a decode somewhere else.
    parameter int BANK_BIT = 22
) (
    input  var logic         clk,
    input  var logic         rst,

    // ---- register access ----
    //
    // A0 IS A PIN OF THIS PART -- number 19, in its own pin table --
    // and both of its registers are at ODD addresses, $DE0003 and
    // $DE0043. A decode that stopped at A1 would answer for $DE0002 as
    // well, which is Fat Gary's hard-rekick flag, and two chips would
    // drive the bus at once. So the address here is the whole 24 bits.
    input  var logic [23:0]  addr,
    input  var logic         as_n,
    input  var logic         rw,
    input  var logic [7:0]   din,
    output var logic [7:0]   dout,
    output var logic         dout_oe,

    // ---- the memory request ----
    input  var logic         mem_req,
    input  var logic         mem_wr,
    input  var logic [23:2]  mem_addr,
    // WHICH BYTES OF THE LONG WORD, from the CPU's SIZ and A1-A0. The
    // real part has four /CAS pins for them -- see the four byte lanes
    // below -- and a controller without this input cannot do a byte
    // write at all: it would strobe all four lanes and write three
    // bytes of whatever the bus happened to be holding.
    input  var logic [3:0]   mem_be,
    output var logic         mem_ack,

    // ---- the 68030's burst handshake ----
    //
    // A 68030 fills its cache a LINE at a time -- four long words from
    // one address with A3 and A2 counting -- and asks for it by
    // asserting /CBREQ. Memory that can supply them says so with
    // /CBACK and then answers four times; memory that cannot leaves
    // /CBACK high and the CPU does four separate reads instead.
    //
    // The protocol is the CPU's (MC68030 User's Manual, "Burst
    // Operation"), and the reason it is worth having is that a burst
    // after the first long word costs a /CAS strobe each: the four are
    // in the same DRAM row by construction.
    // THE CONTRACT: `mem_req` starts the access and the burst carries on
    // while /CBREQ is asserted, so the requester drops `mem_req` when
    // it sees the first acknowledgement. Holding it through a burst
    // asks for another one as soon as the first finishes, which is
    // right -- and is what a testbench that waits for four
    // acknowledgements with the request still up will see.
    input  var logic         cbreq_n,
    output var logic         cback_n,

    // ---- the synchronous termination, and the cache's hold-off ----
    //
    // /STERM is the 68030's SYNCHRONOUS termination: data is latched on
    // the next rising clock edge and the cycle is two clocks instead of
    // three. It is what makes motherboard RAM faster than anything on
    // the expansion bus, and it is the pin form of this module's
    // `mem_ack`.
    //
    // /WAIT is a cache's hold-off, and the A4000/A3000 Hardware
    // Developer Notes §11.1 is explicit about what it does: "Asserting
    // this signal will disable address decoding of onboard Fast RAM by
    // the RAMSEY chip and Zorro II/III bus accesses by the BUSTER
    // chip... Assertion of /WAIT will keep /STERM, /CBACK, etc.
    // tristated by BUSTER or RAMSEY".
    //
    // The reason it exists is a timing one, and the document gives the
    // number: a 68030 allows only 18 ns to decide a cache hit, so a
    // cache asserts /STERM before it knows, and reruns the cycle with
    // /HALT and /BERR if it was a miss. For that to work this chip must
    // not also be driving /STERM -- hence an output ENABLE and not just
    // a value, and hence the decode being disabled rather than merely
    // the answer withheld.
    input  var logic         wait_n,
    output var logic         sterm_n,
    // Both terminations share one enable, because /WAIT disables both
    // and nothing else does.
    output var logic         term_oe,

    // ---- the DRAM ----
    // ---- the DRAM ----
    //
    // FOUR /RAS AND FOUR /CAS, which is what the A3000 Rev 9 schematic
    // shows on the real part: _RAS0.._RAS3 are four banks and
    // _CASLL/_CASLH/_CASHL/_CASHH are the four byte lanes of a 32-bit
    // word. The single `ras_n` and `cas_n` below are the TIMING -- the
    // state machine's decision about when a strobe falls -- and the
    // four of each are that timing fanned out to the bank and the lanes
    // the access wants. Keeping the two apart is deliberate: there is
    // one sequencer and the fan-out is a decode, so a mutation in
    // either is visible on its own.
    output var logic         ras_n,       // the timing, for a 1-bank build
    output var logic         cas_n,
    output var logic [3:0]   ras_bank_n,  // _RAS0.._RAS3
    output var logic [3:0]   cas_lane_n,  // _CASLL.._CASHH
    output var logic         we_n,
    output var logic [10:0]  dram_addr,   // the multiplexed half
    output var logic         refresh_cyc, // this is a refresh, not an access

    // ---- three more pins the table turned up -------------------------------
    //
    // /BUFEN (pin 1): the memory data buffers' enable. The array's data
    // pins are buffered from the CPU bus, and the buffers may only be
    // on while this chip is driving a memory cycle -- including a
    // refresh, which drives no data but does drive the address, and
    // excluding everything else. Push-pull, one load.
    output var logic         bufen_n,

    // CPUCLK (pin 10) in, CLK90 (pin 63) out: the CPU clock and a copy
    // of it a quarter period late. A DRAM controller needs a clock edge
    // inside the CPU's cycle to place /RAS and /CAS against, which is
    // what a quadrature copy is for.
    //
    // DERIVED FROM CPUCLK AND NOT FROM AN INTERNAL COUNTER, which took
    // a mutation to get right. A free-running divider produces a
    // waveform of the correct RATE whose phase relative to the CPU's
    // clock is whatever reset left it at -- and nothing at the pins can
    // measure it, because phase is only meaningful against another
    // signal. The whole point of the pin is its relationship to CPUCLK,
    // so CPUCLK is what it has to come from.
    input  var logic         cpuclk,
    output var logic         clk90,

    // RSPEED (pin 73): the RAM SPEED strap, an input, and the companion
    // to RAMWIDTH -- the A3000's J851 jumper block is on the same
    // schematic sheet. Fast RAM gets the short cycle, slow RAM an extra
    // clock in the row phase. Which jumper position means which is not
    // in any document found, so the SENSE is a parameter and the pin is
    // honoured either way.
    input  var logic         rspeed
);

    localparam logic [23:0] A_CTRL = 24'hDE0003;
    localparam logic [23:0] A_VERS = 24'hDE0043;

    wire acc      = ~as_n;
    wire sel_ctrl = acc & (addr == A_CTRL);
    wire sel_vers = acc & (addr == A_VERS);

    logic [7:0] ctrl;

    always_ff @(posedge clk) begin
        if (rst)
            ctrl <= 8'h00;
        else if (sel_ctrl && !rw)
            ctrl <= din;
    end

    wire       page_mode = ctrl[0];
    wire       burst     = ctrl[1];
    // WRAP decides whether the column comes round inside the line; see
    // the burst section below.
    wire       wrap      = ctrl[2];
    wire       ramwidth  = ctrl[3];
    wire [1:0] refrate   = ctrl[7:6];

    always_comb begin
        dout    = 8'h00;
        dout_oe = 1'b0;
        if (rw && sel_ctrl) begin
            dout    = ctrl;
            dout_oe = 1'b1;
        end else if (rw && sel_vers) begin
            dout    = VERSION;
            dout_oe = 1'b1;
        end
    end

    // ---- the refresh timer -------------------------------------------------
    //
    // A rate field of 3 disables refresh entirely, which is a thing the
    // register can express and a thing that destroys the contents of
    // memory. It is honoured rather than clamped: a recreation that
    // quietly kept refreshing would hide a configuration mistake that
    // on real hardware corrupts RAM.
    localparam int RW_ = 10;

    logic [RW_-1:0] ref_cnt;
    logic           ref_pending;

    wire [RW_-1:0] ref_top =
        (refrate == 2'd0) ? RW_'(REFRESH_0) :
        (refrate == 2'd1) ? RW_'(REFRESH_1) :
        (refrate == 2'd2) ? RW_'(REFRESH_2) : RW_'(0);

    wire refresh_off = (refrate == 2'd3);

    always_ff @(posedge clk) begin
        if (rst) begin
            ref_cnt     <= '0;
            ref_pending <= 1'b0;
        end else if (refresh_off) begin
            ref_cnt <= '0;
        end else if (ref_cnt >= ref_top) begin
            ref_cnt     <= '0;
            ref_pending <= 1'b1;
        end else begin
            ref_cnt <= ref_cnt + 1'b1;
            if (refresh_cyc)
                ref_pending <= 1'b0;
        end
    end

    // ---- the cycle ------------------------------------------------------------
    //
    // A DRAM access is: row address out, /RAS low, switch to the column
    // address, /CAS low, data, both high. A refresh is a /RAS-only cycle
    // -- the DRAM's internal counter supplies the row -- and it takes
    // priority over an access, because the alternative is losing memory.
    typedef enum logic [3:0] {
        ST_IDLE,
        ST_ROW,       // /RAS goes low with the ROW still presented
        ST_COL,       // the column replaces it
        ST_CAS,       // /CAS goes low with the column presented
        ST_DATA,      // the access completes
        ST_BURST,     // the next long word of a burst, same row
        ST_PAGE_OPEN, // page mode: row still open, waiting for the next
        ST_PRECHARGE, // both high again; DRAM needs this before the next
        ST_REFRESH
    } state_t;

    state_t state;

    // Which half of the address is on the pins. THE ROW IS THE HIGH
    // BITS and the column the low ones, and that way round is the whole
    // reason page mode exists: consecutive addresses then share a row,
    // so a run of them costs one row time and a /CAS strobe each. With
    // the halves swapped -- which is how this was first written -- every
    // sequential access lands in a different row and page mode cannot
    // help at all, which is a performance bug that nothing else notices.
    //
    // With 4-megabit parts both halves are one bit wider, so a narrower
    // part leaves the top pin at zero.
    wire [10:0] col_addr = ramwidth ? mem_addr[12:2]
                                    : {1'b0, mem_addr[11:2]};
    wire [10:0] row_addr = ramwidth ? mem_addr[23:13]
                                    : {1'b0, mem_addr[21:12]};

    // ---- the burst ----------------------------------------------------------
    //
    // Within a burst the column walks: A3 and A2 count up, which is
    // the bottom two bits of the column address. WRAP says what happens
    // when they carry out of the line -- with it set the count wraps
    // round inside the four, and with it clear the burst stops there,
    // which is what a 68030 expects when the line it wants straddles a
    // boundary.
    logic [1:0] burst_cnt;
    logic [2:0] burst_left;    // transfers still to come in this burst
    logic       bursting;

    // One extra row clock has been taken for slow RAM.
    logic       row_held;

    // ---- the four banks and the four byte lanes ------------------------------
    //
    // A refresh must reach EVERY BANK. The DRAM's internal counter
    // supplies the row and each chip refreshes the row it is told to,
    // so a refresh that strobed one bank's /RAS would leave three
    // quarters of memory decaying -- which is a machine that works for
    // a few seconds after a cold boot and then corrupts whatever it is
    // not actively touching. That is the one bug in this file worth
    // being frightened of, and it is a mutation.
    wire [1:0] bank = mem_addr[BANK_BIT+1 -: 2];

    // ---- /BUFEN and CLK90 ----------------------------------------------------
    //
    // The buffers are on whenever this chip is running a memory cycle
    // and off otherwise, which is every state but idle and precharge.
    // A refresh counts: it drives the array, and leaving the buffers
    // off through one would be a bus that floats for four states a
    // line. Precharge does NOT count -- the strobes are high and the
    // array is not driving, so holding the buffers on there would
    // leave the memory's data on the CPU bus into the next access.
    assign bufen_n = ~(state != ST_IDLE && state != ST_PRECHARGE);

    // CPUCLK delayed by a quarter of its period. The CPU clock is a
    // quarter of the core clock here -- four core clocks to its period
    // -- so a quarter period is one core clock, and the delay is one
    // flip-flop.
    //
    // A shift register and not a counter: the delay has to be of THIS
    // clock, whatever phase it arrives in, and a counter would be
    // right only if it happened to start in step.
    logic cpuclk_q;
    always_ff @(posedge clk) begin
        if (rst) cpuclk_q <= 1'b0;
        else     cpuclk_q <= cpuclk;
    end
    assign clk90 = cpuclk_q;

    // RSPEED is honoured by the sequencer: slow RAM gets an extra
    // clock in the row phase, which is where a slower array needs it --
    // the row address has to be stable for longer before /RAS falls.
    // Which jumper position means "slow" is not documented, so the
    // sense is a parameter.
    wire slow_ram = rspeed ^ (RSPEED_ACTIVE_LOW != 0);

    for (genvar b = 0; b < 4; b++) begin : g_bank
        assign ras_bank_n[b] = ras_n | ~(refresh_cyc | (bank == 2'(b)));
    end

    // The byte lanes: on a WRITE only the bytes the CPU asked for, and
    // on a READ all four, because a DRAM read is harmless and the
    // 68030 takes the bytes it wants off the bus. A refresh strobes no
    // /CAS at all -- it is a /RAS-only cycle.
    wire [3:0] lanes = mem_wr ? mem_be : 4'b1111;

    for (genvar l = 0; l < 4; l++) begin : g_lane
        assign cas_lane_n[l] = cas_n | ~lanes[l];
    end

    assign cback_n = ~(burst & ~cbreq_n);

    // /STERM is `mem_ack` at a pin: the acknowledgement IS the
    // synchronous termination, and a separate generator for it would be
    // a second copy of the same decision -- which is the kind of
    // duplication a mutation cannot tell apart from the real thing.
    assign sterm_n = ~mem_ack;

    // ...and both terminations are released while a cache holds the
    // cycle off. This is an enable rather than a value because the
    // cache drives /STERM itself in that window; two drivers on a
    // 68030's termination input is not a race, it is a short.
    assign term_oe = wait_n;

    // The column for this transfer: the request's own, with the burst
    // counter replacing its bottom two bits once a burst is running.
    wire [10:0] burst_col = {col_addr[10:2], burst_cnt};

    // The row currently open, for page mode's same-row test, and how
    // long it has been open -- DRAM limits /RAS low time.
    logic [10:0] open_row;
    logic [7:0]  page_cnt;
    localparam logic [7:0] PAGE_MAX = 8'd64;

    always_ff @(posedge clk) begin
        if (rst) begin
            state       <= ST_IDLE;
            burst_cnt   <= 2'd0;
            burst_left  <= 3'd0;
            bursting    <= 1'b0;
            ras_n       <= 1'b1;
            cas_n       <= 1'b1;
            we_n        <= 1'b1;
            dram_addr   <= '0;
            open_row    <= '0;
            page_cnt    <= '0;
            mem_ack     <= 1'b0;
            refresh_cyc <= 1'b0;
            row_held    <= 1'b0;
        end else begin
            mem_ack <= 1'b0;

            unique case (state)

            ST_IDLE: begin
                ras_n       <= 1'b1;
                cas_n       <= 1'b1;
                we_n        <= 1'b1;
                refresh_cyc <= 1'b0;
                if (ref_pending && !refresh_off) begin
                    // Refresh first. Memory contents beat latency.
                    state       <= ST_REFRESH;
                    refresh_cyc <= 1'b1;
                    ras_n       <= 1'b0;
                end else if (mem_req && wait_n) begin
                    // /WAIT DISABLES THE DECODE, not just the answer: a
                    // cache asserting it is about to claim this address
                    // itself, so the access must not start at all. A
                    // version that started the access and withheld the
                    // acknowledgement would strobe /RAS on a row the
                    // cache was about to supply from its own copy, and
                    // the rerun would then find the page open on the
                    // wrong row.
                    dram_addr <= row_addr;
                    open_row  <= row_addr;
                    page_cnt  <= '0;
                    state     <= ST_ROW;
                end
            end

            ST_ROW: begin
                // /RAS falling LATCHES the row, so the row must still be
                // on the pins here. Switching to the column on this same
                // edge would give the DRAM a changing address at the
                // instant it samples.
                ras_n <= 1'b0;
                // SLOW RAM GETS AN EXTRA CLOCK HERE, which is what
                // RSPEED is for: a slower array needs the row address
                // stable for longer before the column replaces it. One
                // state, taken once per access and not once per word of
                // a burst, because the row is addressed once.
                state <= (slow_ram && !row_held) ? ST_ROW : ST_COL;
                row_held <= slow_ram ? ~row_held : 1'b0;
            end

            ST_COL: begin
                dram_addr <= col_addr;
                we_n      <= ~mem_wr;
                // A burst starts at the requested long word and counts
                // from there, which is what the CPU asks for: the line
                // is filled starting with the word it actually wants.
                burst_cnt  <= col_addr[1:0];
                // A CACHE LINE IS FOUR LONG WORDS and a burst is
                // exactly that many, whatever WRAP says: WRAP decides
                // whether the count comes round inside the line, not
                // how long the burst is. Counting only the low address
                // bits and stopping when they reach three gives a
                // burst that never ends when WRAP is set.
                burst_left <= 3'd3;
                bursting   <= burst & ~cbreq_n;
                state     <= ST_CAS;
            end

            ST_CAS: begin
                cas_n <= 1'b0;
                state <= ST_DATA;
            end

            ST_DATA: begin
                mem_ack <= 1'b1;
                cas_n   <= 1'b1;

                if (bursting) begin
                    // Another long word of the same line, in the same
                    // row: /RAS stays low and only /CAS strobes again,
                    // which is where a burst's speed comes from.
                    if (burst_left == 3'd0) begin
                        // Four long words: the line is full.
                        bursting <= 1'b0;
                        state    <= ST_PRECHARGE;
                    end else if (burst_cnt == 2'd3 && !wrap) begin
                        // The line ends at the boundary unless WRAP
                        // says to come round inside it.
                        bursting <= 1'b0;
                        state    <= ST_PRECHARGE;
                    end else if (cbreq_n) begin
                        // The CPU has had enough: it drops /CBREQ when
                        // it does not want the rest of the line.
                        bursting <= 1'b0;
                        state    <= page_mode ? ST_PAGE_OPEN
                                              : ST_PRECHARGE;
                    end else begin
                        burst_cnt  <= burst_cnt + 2'd1;
                        burst_left <= burst_left - 3'd1;
                        state      <= ST_BURST;
                    end
                end else if (page_mode) begin
                    // PAGE MODE leaves the row open and waits for the
                    // NEXT request. It must be a new one: testing
                    // mem_req here sees the access being acknowledged
                    // still asserted, and would re-run the same access
                    // for ever.
                    state <= ST_PAGE_OPEN;
                end else begin
                    state <= ST_PRECHARGE;
                end
            end

            ST_BURST: begin
                // The next long word of the line: the row is still
                // open, so this is a column and a strobe.
                ras_n     <= 1'b0;
                cas_n     <= 1'b1;
                dram_addr <= burst_col;
                state     <= ST_CAS;
            end

            ST_PAGE_OPEN: begin
                page_cnt <= page_cnt + 8'd1;
                // /RAS still low, /CAS high: the row is open and a
                // further access in it costs only a /CAS strobe, which
                // is where page mode's speed comes from.
                ras_n <= 1'b0;
                cas_n <= 1'b1;
                if (ref_pending && !refresh_off) begin
                    // Refresh ends the page. Memory contents first.
                    state <= ST_PRECHARGE;
                end else if (page_cnt >= PAGE_MAX) begin
                    // DRAM has a maximum /RAS low time, so a page
                    // cannot be held open indefinitely waiting for work.
                    state <= ST_PRECHARGE;
                end else if (mem_req && !mem_ack && wait_n) begin
                    if (row_addr == open_row) begin
                        // The row is already open and latched, so a
                        // further access starts at the column.
                        dram_addr <= col_addr;
                        we_n      <= ~mem_wr;
                        state     <= ST_CAS;
                    end else begin
                        // A different row: the page has to close first.
                        state <= ST_PRECHARGE;
                    end
                end
            end

            ST_PRECHARGE: begin
                ras_n <= 1'b1;
                cas_n <= 1'b1;
                state <= ST_IDLE;
            end

            ST_REFRESH: begin
                // /RAS-only refresh: the DRAM counts the rows itself.
                ras_n       <= 1'b1;
                refresh_cyc <= 1'b0;
                state       <= ST_PRECHARGE;
            end

            endcase
        end
    end

endmodule

`default_nettype wire
