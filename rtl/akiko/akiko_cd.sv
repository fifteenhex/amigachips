// akiko_cd.sv - the CD32's link to its drive: a serial command
// channel and a subcode receiver.
//
// WHAT CHANGED, AND WHAT DID NOT. For a long time this project
// recorded "Akiko's CD interface" as a gap with a one-line reason: no
// public specification. That was true of the *register map* and it was
// being used to excuse not modelling the *interface*, which is a
// different thing. The pin table (rtl/akiko/akiko_pins.sv) gives
// seven pins on a sheet titled SUBCODE/COMMAND I/F:
//
//   IF_CLK (76), IF_DATA (77), IF_DIR (78)
//   SUB_SCOR (88), SUB_CLK (89), SUB_DATA (90), SUB_WFCLK (91)
//
// A clock, one data wire and a direction is a SHIFT REGISTER. There is
// no other thing it can be: three wires cannot carry a parallel port,
// and a direction pin exists precisely because one wire has to be
// driven from both ends at different times. So the command channel is
// modelled here, and what remains unknown is narrower and is named:
// which register address starts a transfer, and what the bytes MEAN.
//
// The subcode group is not even Commodore's to specify. Subcode is
// part of the Compact Disc standard and every drive of the era
// presents it the same way: a bit clock, a data wire, a word or frame
// clock, and SCOR -- SubCode syncHRONisation -- marking the start of a
// block. Four pins, four jobs, each named after the one it does.
//
// WHAT IS INFERRED, listed so nobody has to guess what was guessed:
//
//   * that Akiko is the command channel's MASTER, because IF_CLK and
//     IF_DIR are Akiko's pins. A slave does not own the direction of
//     a bus it is on.
//   * that a transfer is EIGHT BITS, because everything either end
//     does with it is bytes. Parameterised anyway.
//   * that data is shifted out on the FALLING edge of IF_CLK so that
//     it is stable across the rising one, which is the ordinary
//     convention and the only one that works without a timing
//     specification. Recorded as an open question: the opposite choice
//     is one parameter away but it is not a parameter, because a part
//     cannot be both.
//   * that SUB_DATA is sampled on SUB_CLK's rising edge, that
//     SUB_WFCLK delimits a byte and that SUB_SCOR restarts the bit
//     count. That uses all four pins for what their names say, which
//     is the test a reading of a pin group has to pass.
//
// WHAT IS STILL A GAP, precisely: the register map. Which offset
// starts a command, where status appears, what the command bytes are.
// Every offset below is a PARAMETER with a default, as `akiko.sv`
// already does for the NVRAM's register, and the defaults are marked
// in doc/akiko.md as choices rather than facts. A CD32 build gets a
// working shift engine attached to an address nobody has confirmed.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module akiko_cd #(
    parameter int          BITS       = 8,
    // How many core clocks make half a period of IF_CLK. The drive's
    // rate is not published either; this is the knob.
    parameter int          CLK_DIV    = 4,
    parameter logic [15:0] CD_DATA    = 16'h0040,  // r: received, w: send
    parameter logic [15:0] CD_CTRL    = 16'h0042,  // w: start a receive
    parameter logic [15:0] CD_STATUS  = 16'h0044,  // r: busy, subcode ready
    parameter logic [15:0] CD_SUBCODE = 16'h0046   // r: the subcode byte
) (
    input  var logic         clk,
    input  var logic         rst,

    // ---- the register side ----
    input  var logic [15:0]  addr,
    input  var logic         sel,
    input  var logic         we,
    input  var logic [15:0]  din,
    output var logic [15:0]  dout,
    output var logic         dout_oe,

    // ---- the command channel ----
    output var logic         if_clk,
    output var logic         if_dir,      // 1 = Akiko is driving IF_DATA
    input  var logic         if_data_in,  // THE PIN
    output var logic         if_data_out,
    output var logic         if_data_oe,

    // ---- the subcode channel, every pin an input ----
    input  var logic         sub_clk,
    input  var logic         sub_data,
    input  var logic         sub_wfclk,
    input  var logic         sub_scor,

    // ---- what the rest of the chip is told ----
    output var logic         cmd_busy,
    output var logic         sub_ready    // a byte is waiting; clears on read
);

    // ---- the command channel ----------------------------------------------
    logic [BITS-1:0]      shift;
    logic [$clog2(BITS):0] bitcnt;
    logic                 busy, dir_q, clk_q;
    logic [15:0]          divcnt;

    wire wr_data = sel & we & (addr == CD_DATA);
    wire wr_ctrl = sel & we & (addr == CD_CTRL);

    // Half a period elapsed. Compared against CLK_DIV-1 so that
    // CLK_DIV counts clocks and not clocks-plus-one: an off-by-one here
    // is a clock at the wrong rate, which is the sort of thing that
    // works into a testbench and not into a drive.
    wire tick = (divcnt == 16'(CLK_DIV - 1));

    always_ff @(posedge clk) begin
        if (rst) begin
            shift   <= '0;
            bitcnt  <= '0;
            busy    <= 1'b0;
            dir_q   <= 1'b0;
            clk_q   <= 1'b0;
            divcnt  <= 16'd0;
        end else if (!busy) begin
            // Idle: the divider is held, so a transfer always starts
            // from the same phase. A free-running divider would give
            // the first bit of every command a random width.
            //
            // The clock is NOT parked here, deliberately: the end of a
            // transfer already parks it and reset already clears it, so
            // a third assignment would be dead logic -- and dead logic
            // is exactly what makes a mutation uncatchable. One place
            // decides it.
            divcnt <= 16'd0;
            if (wr_data) begin
                shift  <= din[BITS-1:0];
                dir_q  <= 1'b1;             // Akiko drives: a send
                busy   <= 1'b1;
                bitcnt <= '0;
            end else if (wr_ctrl && din[0]) begin
                dir_q  <= 1'b0;             // the drive drives: a receive
                busy   <= 1'b1;
                bitcnt <= '0;
            end
        end else begin
            divcnt <= tick ? 16'd0 : divcnt + 16'd1;
            if (tick) begin
                clk_q <= ~clk_q;
                if (clk_q) begin
                    // The FALLING edge of IF_CLK: advance. Sending
                    // shifts the next bit out here so it is stable
                    // across the rising edge; receiving has already
                    // sampled, below.
                    shift  <= dir_q ? {shift[BITS-2:0], 1'b0} : shift;
                    bitcnt <= bitcnt + 1'b1;
                    if (bitcnt == ($clog2(BITS)+1)'(BITS - 1)) begin
                        // The clock parks itself: this branch is the
                        // falling edge, so the toggle above has
                        // already put it low. An explicit `clk_q <= 0`
                        // here assigns the value it already has, which
                        // is dead logic -- and the mutation suite is
                        // what proved it, by being unable to break it.
                        busy <= 1'b0;
                    end
                end else begin
                    // The RISING edge: the receiver samples. On a send
                    // this is where the drive reads the wire, so
                    // nothing moves; on a receive it is where the wire
                    // is read, MSB first.
                    if (!dir_q) shift <= {shift[BITS-2:0], if_data_in};
                end
            end
        end
    end

    assign if_clk      = clk_q;
    assign if_dir      = dir_q;
    assign if_data_oe  = busy & dir_q;
    assign if_data_out = shift[BITS-1];
    assign cmd_busy    = busy;

    // ---- the subcode channel ----------------------------------------------
    //
    // Three asynchronous pins from the drive, so each goes through the
    // project's synchroniser rather than straight into logic: see
    // rtl/common/ac_edge.sv. `sample_en` is tied high because this
    // chip samples subcode at its own clock rate -- unlike a CIA,
    // which samples at the 68000's E clock and must not see more edges
    // than the real part could.
    logic sclk_rise, wf_rise, scor_rise;
    logic sdata_level;

    ac_edge u_sclk (
        .clk (clk), .rst (rst), .sample_en (1'b1), .pin (sub_clk),
        .now (), .level (), .rise (sclk_rise), .fall ()
    );
    ac_edge u_wf (
        .clk (clk), .rst (rst), .sample_en (1'b1), .pin (sub_wfclk),
        .now (), .level (), .rise (wf_rise), .fall ()
    );
    ac_edge u_scor (
        .clk (clk), .rst (rst), .sample_en (1'b1), .pin (sub_scor),
        .now (), .level (), .rise (scor_rise), .fall ()
    );
    ac_edge u_sdata (
        .clk (clk), .rst (rst), .sample_en (1'b1), .pin (sub_data),
        .now (), .level (sdata_level), .rise (), .fall ()
    );

    logic [7:0] sub_shift, sub_latch;
    logic [3:0] sub_bits;
    logic       sub_rdy;

    wire rd_subcode = sel & ~we & (addr == CD_SUBCODE);

    // SCOR HAS TO MATTER, and making it matter is the whole reason this
    // counts bits instead of just shifting them. A byte is latched on
    // SUB_WFCLK only if EIGHT bits have arrived since the last block
    // start or byte boundary; a partial group is discarded. Without the
    // count, a core would latch whatever eight bits happened to be in
    // the shift register and SUB_SCOR would be a pin it accepted and
    // ignored -- which is what this block did in its first version, and
    // the testbench could not tell.
    always_ff @(posedge clk) begin
        automatic logic [3:0] n;
        automatic logic [7:0] sh;

        if (rst) begin
            sub_shift <= 8'h00;
            sub_latch <= 8'h00;
            sub_bits  <= 4'd0;
            sub_rdy   <= 1'b0;
        end else begin
            n  = sub_bits;
            sh = sub_shift;

            // SCOR first: it is the synchronisation mark, so a bit
            // arriving in the same clock belongs to the NEW block.
            // The other order loses the first bit of every block,
            // which is the one that says where the block starts.
            if (scor_rise) begin
                n  = 4'd0;
                sh = 8'h00;
            end

            if (sclk_rise) begin
                sh = {sh[6:0], sdata_level};
                n  = (n == 4'd8) ? 4'd8 : n + 4'd1;
            end

            if (wf_rise) begin
                if (n == 4'd8) begin
                    sub_latch <= sh;
                    sub_rdy   <= 1'b1;
                end
                n  = 4'd0;
                sh = 8'h00;
            end else if (rd_subcode) begin
                // Cleared BY THE READ, which is how software knows the
                // next byte is a new one rather than the same one
                // again.
                sub_rdy <= 1'b0;
            end

            sub_bits  <= n;
            sub_shift <= sh;
        end
    end

    assign sub_ready = sub_rdy;

    // ---- reads --------------------------------------------------------------
    wire hit = sel & (addr == CD_DATA   || addr == CD_CTRL
                      || addr == CD_STATUS || addr == CD_SUBCODE);

    always_comb begin
        case (addr)
            CD_DATA:    dout = {{(16-BITS){1'b0}}, shift};
            CD_STATUS:  dout = {14'h0000, sub_rdy, busy};
            CD_SUBCODE: dout = {8'h00, sub_latch};
            default:    dout = 16'h0000;
        endcase
    end

    // "This chip is answering", as everywhere else here: every register
    // above reads zero in some state -- no byte received, nothing busy,
    // no subcode yet -- and zero is what a cycle to somebody else looks
    // like.
    assign dout_oe = hit & ~we;

    // A command byte is BITS wide, so the top of a written word
    // goes nowhere. Named rather than silenced: on a real part
    // those bits would most likely read back as zero, which is
    // what the read path above does.
    wire _unused_din = ^din[15:BITS];

endmodule

`default_nettype wire
