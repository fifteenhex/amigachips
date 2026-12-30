// cia8520_tod.sv - the 8520's 24-bit event counter and alarm.
//
// This is the biggest difference between an 8520 and a 6526. On the
// 6526 these three registers are a BCD time-of-day clock (tenths,
// seconds, minutes, hours+AM/PM) fed through a /5 or /6 prescaler so a
// 50 Hz or 60 Hz mains tick keeps real time. The 8520 die has none of
// that:
//
//   "TOD (time of day) is a 24 Bit binary counter, counting rising
//    edges on the TOD pad without a prescaler."
//      -- 6502.org forum, 8520 die dissection
//
// so the name in the datasheet is misleading. In an Amiga the pin is
// wired to a video sync signal, which is what the counter counts:
//
//   CIA-A  TOD pin = _VSYNC   (one tick per frame, 50 or 60 Hz)
//   CIA-B  TOD pin = _HSYNC   (one tick per scanline, ~15.6 kHz)
//
// Registers: TODLO ($8), TODMID ($9), TODHI ($A). CRB bit 7 selects
// whether a write lands in the counter (0) or the alarm (1). The alarm
// raises the ALRM interrupt when the counter matches it.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module cia8520_tod #(
    // THE READ LATCH. The datasheet freezes TODMID and TODLO when TODHI is
    // read, until TODLO is. A real A4000's CIA-B does not: TODHI, ten
    // lines, TODLO reads the live count (acct cia.b.todlatch, three runs
    // of three variants, 11 counts on from the TODHI read, never 0 or 1).
    // 1 is the datasheet (and every unit test of the core); the A3000 and
    // A4000 builds set 0.
    parameter bit TOD_LATCH = 1'b1
) (
    input  var logic        clk,
    input  var logic        rst,        // synchronous, active high

    // Bus side; sel_* are single-clk pulses from the parent.
    input  var logic        wr_lo,
    input  var logic        wr_mid,
    input  var logic        wr_hi,
    input  var logic        rd_lo,      // end-of-access strobes
    input  var logic        rd_hi,
    input  var logic        rd_hi_sel,  // combinational: HI selected now
    input  var logic [7:0]  din,
    input  var logic        alarm_sel,  // CRB bit 7

    input  var logic        tod_rise,   // rising edge on the TOD pin

    output var logic [23:0] read_value, // what TODLO/MID/HI read back
    output var logic        irq         // ALRM, single-clk pulse
);

    logic [23:0] counter;
    logic [23:0] alarm;
    logic [23:0] latched;
    logic        hold;        // reads are frozen
    logic        running;     // counter is counting

    // ---- read latch ---------------------------------------------------
    //
    // Reading the high byte freezes all three so the 24-bit value cannot
    // tear between reads; reading the low byte releases it. Without this
    // a read of HI then LO that straddles a carry returns a value the
    // counter never held.
    always_ff @(posedge clk) begin
        if (rst) begin
            hold <= 1'b0;
        end else if (rd_hi && TOD_LATCH) begin
            hold <= 1'b1;
        end else if (rd_lo) begin
            hold <= 1'b0;
        end
    end

    // While not frozen the latch tracks the counter. A read of HI also
    // re-captures, so the three bytes a reader gets are all from the
    // same counter value even if the freeze was left set by an earlier
    // read that never got as far as the low byte.
    always_ff @(posedge clk) begin
        if (rst)
            latched <= 24'd0;
        else if (!hold || rd_hi_sel)
            latched <= counter;
    end

    // The bypass is driven by the combinational select, not the
    // end-of-access strobe: the data has to be right for the whole
    // access, and the strobe only exists at the end of it.
    assign read_value = (hold && !rd_hi_sel) ? latched : counter;

    // ---- counter ------------------------------------------------------
    //
    // Writing the counter stops it, and it starts again when the low
    // byte is written. That is how software loads all three bytes
    // without the counter carrying between the writes.
    //
    // OPEN QUESTION: the 6526 datasheet has the write to the HIGH byte
    // stop the clock and the write to the LOW byte start it, which is
    // what this implements. A secondary source claims the 8520 also
    // stops on a MID write and on a LOW write aimed at the alarm; the
    // die dissection that documents everything else here does not cover
    // it either way, so it is not implemented. See doc/cia8520.md.
    always_ff @(posedge clk) begin
        if (rst) begin
            running <= 1'b1;
        end else if (!alarm_sel && wr_hi) begin
            running <= 1'b0;
        end else if (!alarm_sel && wr_lo) begin
            running <= 1'b1;
        end
    end

    always_ff @(posedge clk) begin
        if (rst) begin
            counter <= 24'd0;
        end else if (!alarm_sel && (wr_lo || wr_mid || wr_hi)) begin
            if (wr_lo)  counter[7:0]   <= din;
            if (wr_mid) counter[15:8]  <= din;
            if (wr_hi)  counter[23:16] <= din;
        end else if (running && tod_rise) begin
            counter <= counter + 24'd1;
        end
    end

    // ---- alarm --------------------------------------------------------
    always_ff @(posedge clk) begin
        if (rst) begin
            alarm <= 24'hFFFFFF;
        end else if (alarm_sel) begin
            if (wr_lo)  alarm[7:0]   <= din;
            if (wr_mid) alarm[15:8]  <= din;
            if (wr_hi)  alarm[23:16] <= din;
        end
    end

    // The interrupt fires on the tick that makes the counter equal the
    // alarm, not on every clock they happen to be equal -- otherwise a
    // stopped counter sitting on its alarm value would hold the
    // interrupt asserted forever.
    wire [23:0] next = counter + 24'd1;

    assign irq = running & tod_rise & (next == alarm);

endmodule

`default_nettype wire
