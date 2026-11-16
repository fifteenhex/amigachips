// cia8520_int.sv - interrupt control register and the /IRQ request.
//
// ICR ($D) read:  bit 7 IR (any enabled interrupt pending)
//                 bits 6..5 always 0
//                 bit 4 FLG   (falling edge on the FLAG pin)
//                 bit 3 SP    (serial shift register full/empty)
//                 bit 2 ALRM  (TOD counter matched the alarm)
//                 bit 1 TB    (timer B underflow)
//                 bit 0 TA    (timer A underflow)
//
//                 Reading clears every flag and releases /IRQ.
//
// ICR write:      bit 7 = 1 sets the mask bits given in bits 4..0,
//                 bit 7 = 0 clears them. Bits written 0 are untouched.
//
// THE ONE-CYCLE DELAY
//
// The 8520 is not the 6526 here:
//
//   8520: "interrupt source is delayed by one PHI2 cycle before it
//          enters ICR0..4."
//   8521: "interrupt source is not delayed before it enters ICR0..4."
//      -- 6502.org forum, 8520 die dissection
//
// So a timer underflow on PHI2 cycle N is visible in the ICR on cycle
// N+1, and an ICR read on cycle N does not see it. Software that reads
// the ICR immediately after starting a short timer depends on which
// side of that line it lands, which is exactly the sort of thing that
// separates a chip that works in a real machine from one that nearly
// does. minimig's cia_int.v has no delay.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module cia8520_int (
    input  var logic       clk,
    input  var logic       rst,      // synchronous, active high
    input  var logic       phi2_en,

    input  var logic       rd_icr,   // single-clk pulse, read of ICR
    input  var logic       wr_icr,   // single-clk pulse, write of ICR
    input  var logic [7:0] din,

    // Interrupt sources. Each is a single-clk pulse landing on a PHI2
    // tick.
    input  var logic       src_ta,
    input  var logic       src_tb,
    input  var logic       src_alrm,
    input  var logic       src_sp,
    input  var logic       src_flag,

    output var logic [7:0] icr_read,
    output var logic       irq       // level: 1 = requesting
);

    logic [4:0] icr;    // latched flags
    logic [4:0] mask;
    logic [4:0] src_q;  // sources, delayed by one PHI2 period

    // ---- the one-PHI2 delay -------------------------------------------
    //
    // Every source pulse coincides with a PHI2 tick, so sampling on the
    // tick captures it; src_q then presents it to the ICR during the
    // following period.
    always_ff @(posedge clk) begin
        if (rst)
            src_q <= 5'd0;
        else if (phi2_en)
            src_q <= {src_flag, src_sp, src_alrm, src_tb, src_ta};
    end

    // ---- flags --------------------------------------------------------
    //
    // A read clears the register, but must not swallow a source that is
    // entering on the very same cycle -- that would be an interrupt the
    // sender has no way to discover was lost. So the arriving set is
    // admitted even on a clearing read.
    wire [4:0] arriving = phi2_en ? src_q : 5'd0;

    always_ff @(posedge clk) begin
        if (rst)
            icr <= 5'd0;
        else if (rd_icr)
            icr <= arriving;
        else
            icr <= icr | arriving;
    end

    // ---- mask ---------------------------------------------------------
    always_ff @(posedge clk) begin
        if (rst)
            mask <= 5'd0;
        else if (wr_icr) begin
            if (din[7])
                mask <= mask | din[4:0];
            else
                mask <= mask & ~din[4:0];
        end
    end

    assign irq      = |(icr & mask);
    assign icr_read = {irq, 2'b00, icr};

endmodule

`default_nettype wire
