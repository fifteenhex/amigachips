// paula_precomp.sv - MFM write precompensation.
//
// WHY THIS EXISTS AT ALL, having been a recorded gap for a long time
// with a reason that was half right. The reason given was: "it is a
// sub-bit-cell ANALOGUE timing adjustment, so it has no digital
// behaviour to model". The first half is true and the second does not
// follow. A recreation on an FPGA has a core clock far faster than a
// bit cell, and a shift of a fraction of a cell is a whole number of
// core clocks -- so the behaviour is expressible, just quantised.
//
// And it matters for exactly the thing this project is for. In
// simulation, and in an FPGA talking to an emulated drive, precomp
// changes nothing: the same bits come back. On PHYSICAL MEDIA it is
// the difference between a readable inner track and a disk that
// verifies on the drive that wrote it and nowhere else -- which is the
// worst failure mode available, because it looks like success.
//
// WHAT PEAK SHIFT IS. Two magnetic transitions written close together
// repel each other: when the head reads them back, each appears
// slightly further from its neighbour than it was written. The cells
// are closest together on the INNER tracks, where the same number of
// bits goes round a shorter circumference, which is why precomp is
// programmed per zone and why ADKCON has four amounts rather than one.
//
// The compensation is to write each transition displaced the OTHER way
// by the amount the media will displace it: a transition with a close
// neighbour after it is written EARLY, one with a close neighbour
// before it is written LATE, and one with neighbours either side (or
// neither) is written where it belongs.
//
// WHAT IS INFERRED, and it is the whole of the detail:
//
//   * THE RULE ABOVE IS THE GENERAL MFM ONE, from the way peak shift
//     works, and not Commodore's own. A three-cell window is the
//     smallest that can express it and is what disk-controller
//     literature of the era describes. Whether Paula looks at a wider
//     window is not in any document here.
//
//   * THE FOUR AMOUNTS are commonly quoted as 0, 140, 280 and 560
//     nanoseconds for ADKCON bits 14..13. They are PARAMETERS here, in
//     core clocks, because the quoted figures are not from a document
//     this project can cite and because the conversion depends on the
//     clock a recreation runs at. doc/paula8364.md records both facts.
//
//   * ONE BIT CELL OF LATENCY is unavoidable and is not a choice: the
//     rule needs the NEXT cell's transition to decide where to put
//     this one, so the pulse cannot be emitted until the next cell has
//     arrived. A real Paula has the same problem and the same answer;
//     what it cannot have is a different one.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module paula_precomp #(
    // Core clocks of displacement for ADKCON 01, 10 and 11. The
    // defaults suit a core clock around 7 MHz, where one clock is
    // about 140 ns; a faster core wants bigger numbers.
    parameter int SHIFT1 = 1,
    parameter int SHIFT2 = 2,
    parameter int SHIFT3 = 4,

    // Where in the cell an uncompensated pulse goes, in core clocks
    // from the cell's start. Has to leave room for the largest shift
    // in both directions, which is what the assertion below checks.
    parameter int NOMINAL = 8,

    // Core clocks in a bit cell. 4 us at 7 MHz is 28; the FAST bit
    // halves it, which the caller handles by halving this.
    parameter int CELL = 28
) (
    input  var logic       clk,
    input  var logic       rst,

    input  var logic       cell_en,     // one tick at each cell boundary
    input  var logic       bit_in,      // this cell carries a transition
    input  var logic [1:0] precomp,     // ADKCON bits 14..13
    input  var logic       writing,

    output var logic       wr_data
);

    // The three-cell window. `cur` is the cell being written, which is
    // one behind the cell arriving -- see the note about latency.
    logic prev_c, cur_c, next_c;

    // Where in the current cell we are.
    logic [7:0] phase;

    // How far to displace, and which way. Early when the close
    // neighbour is AFTER this transition, late when it is before.
    logic [7:0] amount;
    always_comb begin
        unique case (precomp)
            2'b00:   amount = 8'd0;
            2'b01:   amount = 8'(SHIFT1);
            2'b10:   amount = 8'(SHIFT2);
            2'b11:   amount = 8'(SHIFT3);
        endcase
    end

    wire early = next_c & ~prev_c;
    wire late  = prev_c & ~next_c;

    // Both neighbours, or neither: nothing to compensate for, because
    // the two pulls cancel. A core that shifted here would make the
    // evenly spaced case worse, which is most of a track.
    wire [7:0] target = early ? (8'(NOMINAL) - amount)
                      : late  ? (8'(NOMINAL) + amount)
                              :  8'(NOMINAL);

    always_ff @(posedge clk) begin
        if (rst) begin
            prev_c    <= 1'b0;
            cur_c     <= 1'b0;
            next_c    <= 1'b0;
            phase     <= 8'd0;
            wr_data   <= 1'b0;
        end else begin
            if (cell_en) begin
                // The window slides: what was arriving is now next,
                // what was next is now current.
                prev_c    <= cur_c;
                cur_c     <= next_c;
                next_c    <= bit_in;
                phase     <= 8'd0;
            end else if (phase != 8'hFF) begin
                phase <= phase + 8'd1;
            end

            // The pulse is one core clock wide at its target position.
            // Narrower than the cell by construction, which is what a
            // write pulse is: the drive's write amplifier latches on
            // the edge.
            // No "the window is valid yet" guard, and none is needed:
            // `cur_c` is zero until two cell boundaries have gone by,
            // because it is fed from `next_c` which is fed from the
            // pin. The pipeline guards itself. A separate valid flag
            // would be dead logic, which is the thing that makes a
            // mutation uncatchable -- the suite proved it by being
            // unable to break it.
            wr_data <= writing & cur_c
                     & (phase == target) & (target < 8'(CELL));
        end
    end

    // The nominal position has to leave room for the largest shift in
    // both directions, or a compensated pulse lands outside its cell
    // and the drive writes it in the next one.
    initial begin
        if (NOMINAL <= SHIFT3)
            $error("paula_precomp: NOMINAL must exceed the largest shift");
        if (NOMINAL + SHIFT3 >= CELL)
            $error("paula_precomp: NOMINAL plus the largest shift must fit in CELL");
    end

endmodule

`default_nettype wire
