// cia8520.sv - MOS 8520 Complex Interface Adapter, functional core.
//
// One module serves both CIAs in an Amiga; they are the same part, and
// everything that differs between CIA-A and CIA-B is board wiring:
//
//              CIA-A ($BFE001, odd bytes)   CIA-B ($BFD000, even bytes)
//   /CS        /VMA & A12                   /VMA & A13
//   D0..D7     D0..D7  (low byte)           D8..D15 (high byte)
//   PA0..7     OVL, /LED, /CHNG, /WPROT,    BUSY, POUT, SEL, /DSR,
//              /TRK0, /RDY, /FIRE0,         /CTS, /CD, /RTS, /DTR
//              /FIRE1
//   PB0..7     parallel port data           /STEP, DIR, /SIDE, /SEL0..3,
//                                           /MTR   (the floppy control
//                                           latch)
//   TOD        /VSYNC                       /HSYNC
//   FLAG       /ACK (parallel port)         /INDEX (floppy index pulse)
//   SP, CNT    KDAT, KCLK (keyboard)        BUSY, POUT
//   /IRQ       /INT2                        /INT6
//   /PC        /STROBE (parallel port)      unused
//
// Register map, selected by RS3..RS0 = A11..A8 (the registers are 256
// bytes apart in the Amiga's address space, not adjacent):
//
//   $0 PRA     $4 TALO   $8 TODLO    $C SDR
//   $1 PRB     $5 TAHI   $9 TODMID   $D ICR
//   $2 DDRA    $6 TBLO   $A TODHI    $E CRA
//   $3 DDRB    $7 TBHI   $B unused   $F CRB
//
// BUS INTERFACE
//
// The core is clocked by `clk` -- whatever the FPGA runs at -- and all
// chip state advances on `phi2_en`, one pulse per PHI2 period. In a real
// Amiga PHI2 is the 68000's E clock at 709379 Hz (PAL), so the ratio is
// large; in a from-scratch FPGA design it can be anything.
//
// A bus access is one `bus_en` pulse with `cs` high. Reads with side
// effects (ICR, TOD) act on that pulse, so it must be asserted exactly
// once per access -- see cia8520_pins.sv, which derives it from a real
// 6800-style E-clock cycle.
//
// Pins leave as out/oe pairs rather than SystemVerilog tristates so the
// core stays synthesisable and testable on its own; cia8520_pins.sv
// turns them into real bidirectional pads with the drive types the die
// actually has.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module cia8520 #(
    parameter bit TOD_LATCH = 1'b1     // see cia8520_tod.sv
) (
    input  var logic       clk,
    input  var logic       rst,       // synchronous, active high

    input  var logic       phi2_en,   // one pulse per PHI2 period
    input  var logic       bus_en,    // one pulse per bus access
    input  var logic       cs,        // chip selected (active high)
    input  var logic       rw,        // 1 = read, 0 = write
    input  var logic [3:0] rs,        // register select
    input  var logic [7:0] din,
    output var logic [7:0] dout,

    // Port A / Port B
    input  var logic [7:0] pa_in,
    output var logic [7:0] pa_out,
    output var logic [7:0] pa_oe,
    input  var logic [7:0] pb_in,
    output var logic [7:0] pb_out,
    output var logic [7:0] pb_oe,

    // Single-bit pins
    input  var logic       tod_pin,   // counted on its rising edge
    input  var logic       flag_n,    // FLG set on a falling edge
    input  var logic       sp_in,
    output var logic       sp_pull,   // 1 = pull SP low (open collector)
    input  var logic       cnt_in,
    output var logic       cnt_out,
    output var logic       cnt_oe,
    output var logic       pc_pull,   // 1 = pull /PC low (open collector)
    output var logic       irq_pull   // 1 = pull /IRQ low (open drain)
);

    // ---- bus decode ---------------------------------------------------
    wire acc = bus_en & cs;
    wire wr  = acc & ~rw;
    wire rd  = acc &  rw;

    wire wr_pra = wr & (rs == 4'h0);
    wire wr_prb = wr & (rs == 4'h1);
    wire wr_ddra= wr & (rs == 4'h2);
    wire wr_ddrb= wr & (rs == 4'h3);
    wire wr_talo= wr & (rs == 4'h4);
    wire wr_tahi= wr & (rs == 4'h5);
    wire wr_tblo= wr & (rs == 4'h6);
    wire wr_tbhi= wr & (rs == 4'h7);
    wire wr_tdlo= wr & (rs == 4'h8);
    wire wr_tdmid=wr & (rs == 4'h9);
    wire wr_tdhi= wr & (rs == 4'hA);
    wire wr_sdr = wr & (rs == 4'hC);
    wire wr_icr = wr & (rs == 4'hD);
    wire wr_cra = wr & (rs == 4'hE);
    wire wr_crb = wr & (rs == 4'hF);

    wire rd_tdlo = rd & (rs == 4'h8);
    wire rd_tdhi = rd & (rs == 4'hA);
    wire rd_icr  = rd & (rs == 4'hD);

    // Combinational read select: true for the whole access, not just the
    // strobe at its end. Read data must be valid while the bus is
    // looking at it, so anything that affects dout uses this.
    wire rd_tdhi_sel = cs & rw & (rs == 4'hA);

    // ---- pin synchronisers --------------------------------------------
    //
    // Sampled at phi2_en, so the core sees each pin at the rate the real
    // chip did and cannot count a bouncing line more than once per
    // period.
    logic tod_rise, flag_fall, cnt_rise, cnt_level, sp_level;
    logic [7:0] pa_now, pb_now;

    ac_edge u_tod (
        .clk(clk), .rst(rst), .sample_en(phi2_en), .pin(tod_pin),
        .now(), .level(), .rise(tod_rise), .fall()
    );

    ac_edge u_flag (
        .clk(clk), .rst(rst), .sample_en(phi2_en), .pin(flag_n),
        .now(), .level(), .rise(), .fall(flag_fall)
    );

    ac_edge u_cnt (
        .clk(clk), .rst(rst), .sample_en(phi2_en), .pin(cnt_in),
        .now(), .level(cnt_level), .rise(cnt_rise), .fall()
    );

    ac_edge u_sp (
        .clk(clk), .rst(rst), .sample_en(phi2_en), .pin(sp_in),
        .now(), .level(sp_level), .rise(), .fall()
    );

    for (genvar i = 0; i < 8; i++) begin : g_pa_sync
        ac_edge u_pa (
            .clk(clk), .rst(rst), .sample_en(phi2_en), .pin(pa_in[i]),
            .level(), .now(pa_now[i]), .rise(), .fall()
        );
    end

    for (genvar i = 0; i < 8; i++) begin : g_pb_sync
        ac_edge u_pb (
            .clk(clk), .rst(rst), .sample_en(phi2_en), .pin(pb_in[i]),
            .level(), .now(pb_now[i]), .rise(), .fall()
        );
    end

    // ---- timers -------------------------------------------------------
    logic [15:0] ta_q, tb_q;
    logic [7:0]  cra, crb;
    logic        ta_uf, tb_uf, ta_pb, tb_pb;

    cia8520_timer #(.IS_TIMER_B(1'b0)) u_ta (
        .clk(clk), .rst(rst),
        .wr_lo(wr_talo), .wr_hi(wr_tahi), .wr_cr(wr_cra), .din(din),
        .phi2_en(phi2_en), .cnt_rise(cnt_rise), .cnt_level(cnt_level),
        .ta_underflow(1'b0),
        .count_q(ta_q), .cr(cra),
        .underflow(ta_uf), .pb_out(ta_pb)
    );

    cia8520_timer #(.IS_TIMER_B(1'b1)) u_tb (
        .clk(clk), .rst(rst),
        .wr_lo(wr_tblo), .wr_hi(wr_tbhi), .wr_cr(wr_crb), .din(din),
        .phi2_en(phi2_en), .cnt_rise(cnt_rise), .cnt_level(cnt_level),
        .ta_underflow(ta_uf),
        .count_q(tb_q), .cr(crb),
        .underflow(tb_uf), .pb_out(tb_pb)
    );

    // ---- TOD counter --------------------------------------------------
    logic [23:0] tod_read;
    logic        alrm_irq;

    cia8520_tod #(.TOD_LATCH(TOD_LATCH)) u_tod_cnt (
        .clk(clk), .rst(rst),
        .wr_lo(wr_tdlo), .wr_mid(wr_tdmid), .wr_hi(wr_tdhi),
        .rd_lo(rd_tdlo), .rd_hi(rd_tdhi), .rd_hi_sel(rd_tdhi_sel),
        .din(din), .alarm_sel(crb[7]),
        .tod_rise(tod_rise),
        .read_value(tod_read), .irq(alrm_irq)
    );

    // ---- serial port --------------------------------------------------
    logic [7:0] sdr_read;
    logic       sp_irq;

    cia8520_sp u_sp_shift (
        .clk(clk), .rst(rst),
        .wr_sdr(wr_sdr), .din(din),
        .spmode(cra[6]), .ta_underflow(ta_uf),
        .sp_in(sp_level), .cnt_rise(cnt_rise),
        .sdr_read(sdr_read),
        .sp_pull(sp_pull), .cnt_out(cnt_out), .cnt_oe(cnt_oe),
        .irq(sp_irq)
    );

    // ---- interrupts ---------------------------------------------------
    logic [7:0] icr_read;
    logic       irq;

    cia8520_int u_int (
        .clk(clk), .rst(rst), .phi2_en(phi2_en),
        .rd_icr(rd_icr), .wr_icr(wr_icr), .din(din),
        .src_ta(ta_uf), .src_tb(tb_uf), .src_alrm(alrm_irq),
        .src_sp(sp_irq), .src_flag(flag_fall),
        .icr_read(icr_read), .irq(irq)
    );

    assign irq_pull = irq;

    // ---- ports --------------------------------------------------------
    logic [7:0] pra_reg, prb_reg, ddra_reg, ddrb_reg;

    always_ff @(posedge clk) begin
        if (rst) begin
            pra_reg  <= 8'h00;
            prb_reg  <= 8'h00;
            ddra_reg <= 8'h00;   // reset leaves every pin an input
            ddrb_reg <= 8'h00;
        end else begin
            if (wr_pra)  pra_reg  <= din;
            if (wr_prb)  prb_reg  <= din;
            if (wr_ddra) ddra_reg <= din;
            if (wr_ddrb) ddrb_reg <= din;
        end
    end

    // PBON (CRA/CRB bit 1) puts a timer's output on PB6/PB7, overriding
    // that bit's port register AND its direction -- the pin becomes an
    // output whatever DDRB says.
    wire ta_pbon = cra[1];
    wire tb_pbon = crb[1];

    assign pa_out = pra_reg;
    assign pa_oe  = ddra_reg;

    always_comb begin
        pb_out       = prb_reg;
        pb_oe        = ddrb_reg;
        if (ta_pbon) begin
            pb_out[6] = ta_pb;
            pb_oe[6]  = 1'b1;
        end
        if (tb_pbon) begin
            pb_out[7] = tb_pb;
            pb_oe[7]  = 1'b1;
        end
    end

    // A port read returns the driven value on bits the chip is driving
    // and the pin on bits it is not. Feeding the resolved pin back into
    // pa_in/pb_in (as cia8520_pins.sv does) makes this exact; leaving
    // them unconnected still gives sane reads, which keeps the core
    // usable on its own in an FPGA design.
    //
    // THE PIN AS IT IS NOW, not as it was at the last PHI2 tick: the real
    // chip latches a port read from the pins during that read cycle. The
    // tick-sampled level is one E cycle old by the time a read arrives,
    // and that was enough to break the drive ID read -- disk.resource
    // selects a drive with a CIA-B write and reads /RDY with the very
    // next CIA-A access, so every ID bit came back as the previous
    // one's (DF1..DF3 read \$FFFFFFFF, "no drive", on the card). Edges
    // (CNT, FLAG, SP, TOD) still use the tick, as they must.
    wire [7:0] pra_read = (pa_oe & pa_out) | (~pa_oe & pa_now);
    wire [7:0] prb_read = (pb_oe & pb_out) | (~pb_oe & pb_now);

    // ---- /PC handshake ------------------------------------------------
    //
    // /PC pulses low for one PHI2 period after any read or write of PRB.
    // The Amiga wires it to the parallel port's /STROBE, so a printer
    // driver gets its strobe for free by writing the data register.
    logic pc_q;
    wire  acc_prb = acc & (rs == 4'h1);

    always_ff @(posedge clk) begin
        if (rst)
            pc_q <= 1'b0;
        else if (acc_prb)
            pc_q <= 1'b1;
        else if (phi2_en)
            pc_q <= 1'b0;
    end

    assign pc_pull = pc_q;

    // ---- read mux -----------------------------------------------------
    always_comb begin
        unique case (rs)
            4'h0: dout = pra_read;
            4'h1: dout = prb_read;
            4'h2: dout = ddra_reg;
            4'h3: dout = ddrb_reg;
            4'h4: dout = ta_q[7:0];
            4'h5: dout = ta_q[15:8];
            4'h6: dout = tb_q[7:0];
            4'h7: dout = tb_q[15:8];
            4'h8: dout = tod_read[7:0];
            4'h9: dout = tod_read[15:8];
            4'hA: dout = tod_read[23:16];
            4'hB: dout = 8'h00;     // no register here on an 8520
            4'hC: dout = sdr_read;
            4'hD: dout = icr_read;
            4'hE: dout = cra;
            4'hF: dout = crb;
        endcase
    end

endmodule

`default_nettype wire
