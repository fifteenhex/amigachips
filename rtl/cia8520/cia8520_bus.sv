// cia8520_bus.sv - the 8520's bus interface: a 6800-style synchronous
// peripheral port, driven by the 68000's E clock.
//
// This is the part a whole-machine FPGA core never needs and a
// replacement chip cannot do without. An Amiga does not talk to its
// CIAs with a chip-select and a write strobe; it talks to them the way
// a 6800 talks to a 6821, because that is the bus the 6526 family was
// built for and the 68000 has hardware for it:
//
//   * the CIA's O2 pin (pin 25) is wired to the 68000's E output,
//     709379 Hz on a PAL machine -- the CPU clock divided by ten, with
//     a 6-low/4-high duty cycle.
//   * /CS is _VMA AND an address line (A12 for CIA-A, A13 for CIA-B).
//     _VMA is the 68000's answer to _VPA: Gary asserts _VPA for the
//     $BFxxxx range, the CPU runs a synchronous cycle and asserts _VMA
//     when the access is aligned to E.
//   * data is transferred while E is high, and a write is taken at the
//     END of that phase.
//
// So everything in the chip advances once per E period, and a bus
// access is one E period with /CS low. That is what this module turns
// into the core's phi2_en and bus_en.
//
// The consequence for anyone building a replacement: the FPGA's clock
// has no fixed relationship to E -- E comes in as a signal and is
// treated as data. Nothing here is clocked by E directly, because a
// 709 kHz clock arriving on a general-purpose pin is not something to
// put on a clock network.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module cia8520_bus #(
    // How many core clocks /RES must be seen low for before it counts.
    // At 100 MHz, 16 is 160 ns -- long enough to reject a glitch, short
    // enough that the chip is in reset well before the CPU's first
    // access.
    parameter int RESET_FILTER = 16,
    parameter bit TOD_LATCH = 1'b1     // see cia8520_tod.sv
) (
    input  var logic       clk,       // the FPGA's clock, any frequency
                                      // well above E

    // ---- pins, as synchronous inputs (the pad layer is in
    // cia8520_pins.sv) ----
    input  var logic       e_clk,     // pin 25, O2: the 68000's E clock
    input  var logic       cs_n,      // pin 23: _VMA & A12 (or A13)
    input  var logic       rw,        // pin 22: 1 = read, 0 = write
    input  var logic [3:0] rs,        // pins 38..35: A8..A11
    input  var logic       res_n,     // pin 34: _RESET
    input  var logic [7:0] d_in,      // pins 33..26: D0..D7
    output var logic [7:0] d_out,
    output var logic       d_oe,      // drive the data bus

    // ---- everything else straight through to the core ----
    input  var logic [7:0] pa_in,
    output var logic [7:0] pa_out,
    output var logic [7:0] pa_oe,
    input  var logic [7:0] pb_in,
    output var logic [7:0] pb_out,
    output var logic [7:0] pb_oe,
    input  var logic       tod_pin,
    input  var logic       flag_n,
    input  var logic       sp_in,
    output var logic       sp_pull,
    input  var logic       cnt_in,
    output var logic       cnt_out,
    output var logic       cnt_oe,
    output var logic       pc_pull,
    output var logic       irq_pull
);

    // ---- reset ---------------------------------------------------------
    //
    // /RES arrives asynchronously and bounces: in an A500 it comes from
    // the keyboard's reset line through glue logic. Filter it, then hold
    // the core in reset for a few more clocks after release so every
    // block leaves reset on the same edge.
    localparam int CW = (RESET_FILTER <= 1) ? 1 : $clog2(RESET_FILTER + 1);

    logic          res_meta1, res_meta2;
    logic [CW-1:0] res_cnt;

    // A symmetric debouncer: the input has to hold a new value for
    // RESET_FILTER consecutive clocks before it is adopted. Both edges
    // are filtered, so neither a glitch low nor a bounce on release gets
    // through.
    //
    // `res_stable` powers up at 0 -- asserted -- so the chip is in reset
    // from the first clock. An earlier version only stretched reset
    // AFTER release and filtered nothing, which left the chip resettable
    // by a two-clock glitch while still being called a filter.
    logic res_stable = 1'b0;

    always_ff @(posedge clk) begin
        res_meta1 <= res_n;
        res_meta2 <= res_meta1;

        if (res_meta2 == res_stable) begin
            res_cnt <= '0;
        end else if (res_cnt >= CW'(RESET_FILTER - 1)) begin
            res_stable <= res_meta2;
            res_cnt    <= '0;
        end else begin
            res_cnt <= res_cnt + 1'b1;
        end
    end

    wire rst = ~res_stable;

    // ---- the E clock ---------------------------------------------------
    //
    // E is a signal, not a clock: synchronised with two flops and edge
    // detected. The chip ticks on the FALLING edge, which is both when a
    // 6800-bus write is taken and when the real part's internal state
    // advances -- so a write and the counter tick it races are ordered
    // the same way they are in silicon.
    logic e_meta1, e_meta2, e_prev;

    always_ff @(posedge clk) begin
        if (rst) begin
            e_meta1 <= 1'b0;
            e_meta2 <= 1'b0;
            e_prev  <= 1'b0;
        end else begin
            e_meta1 <= e_clk;
            e_meta2 <= e_meta1;
            e_prev  <= e_meta2;
        end
    end

    wire e_high = e_meta2;
    wire e_fall = e_prev & ~e_meta2;

    // ---- the bus access -------------------------------------------------
    //
    // /CS, R/W and RS are held valid by the CPU across the whole E high
    // phase, so they are used live -- read data has to be on the bus
    // while E is high, which is before any strobe at the end of it.
    //
    // Write data is sampled on the falling edge, where the 68000
    // guarantees it and where the real chip takes it.
    logic cs_meta1, cs_meta2, rw_meta1, rw_meta2;
    logic [3:0] rs_meta1, rs_meta2;
    logic [7:0] d_meta1, d_meta2;

    always_ff @(posedge clk) begin
        if (rst) begin
            cs_meta1 <= 1'b1; cs_meta2 <= 1'b1;
            rw_meta1 <= 1'b1; rw_meta2 <= 1'b1;
            rs_meta1 <= '0;   rs_meta2 <= '0;
            d_meta1  <= '0;   d_meta2  <= '0;
        end else begin
            cs_meta1 <= cs_n;  cs_meta2 <= cs_meta1;
            rw_meta1 <= rw;    rw_meta2 <= rw_meta1;
            rs_meta1 <= rs;    rs_meta2 <= rs_meta1;
            d_meta1  <= d_in;  d_meta2  <= d_meta1;
        end
    end

    wire cs  = ~cs_meta2;
    wire sel = cs & e_high;

    // One bus strobe per E period. NOT gated by /CS here: the core
    // qualifies it with `cs` itself (`acc = bus_en & cs`), and gating it
    // in both places is one condition written twice -- which made the
    // gate here dead logic that no test could reach.
    wire bus_en = e_fall;

    // Read data is driven for as long as the CPU is looking at it. It is
    // released the moment E falls or /CS goes away, so the chip is off
    // the bus before anything else drives it -- a replacement that held
    // the bus a cycle too long would fight Agnus.
    assign d_oe = sel & rw_meta2;

    cia8520 #(.TOD_LATCH(TOD_LATCH)) u_cia (
        .clk      (clk),
        .rst      (rst),
        .phi2_en  (e_fall),     // the chip advances once per E period
        .bus_en   (bus_en),
        .cs       (cs),
        .rw       (rw_meta2),
        .rs       (rs_meta2),
        .din      (d_meta2),
        .dout     (d_out),

        .pa_in    (pa_in),
        .pa_out   (pa_out),
        .pa_oe    (pa_oe),
        .pb_in    (pb_in),
        .pb_out   (pb_out),
        .pb_oe    (pb_oe),

        .tod_pin  (tod_pin),
        .flag_n   (flag_n),
        .sp_in    (sp_in),
        .sp_pull  (sp_pull),
        .cnt_in   (cnt_in),
        .cnt_out  (cnt_out),
        .cnt_oe   (cnt_oe),
        .pc_pull  (pc_pull),
        .irq_pull (irq_pull)
    );

endmodule

`default_nettype wire
