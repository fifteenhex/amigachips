// cia8520_sp.sv - the 8520's serial port: SDR, the shift register, and
// the SP and CNT pins.
//
// CRA bit 6 (SPMODE) picks the direction.
//
// INPUT (SPMODE=0). CNT is an input. Each rising edge on CNT shifts the
// level on SP into an 8-bit shift register, MSB first. On the eighth
// edge the byte lands in SDR and the SP interrupt fires.
//
// OUTPUT (SPMODE=1). Timer A is the baud generator and CNT becomes an
// output carrying the shift clock. A byte written to SDR is shifted out
// MSB first, one bit per two timer A underflows -- data changes while
// CNT is low, and the CNT rising edge is the one the receiver clocks on.
//
// WHY THIS IS THE PART THAT HAS TO BE RIGHT
//
// On CIA-A these two pins are the Amiga's keyboard interface: SP is
// KDAT and CNT is KCLK. The keyboard is the master -- it clocks a byte
// into CIA-A, which runs in input mode -- and then the CPU acknowledges
// by setting SPMODE to 1 for about 85us. That works because the SP pad
// is an open-collector output with a pullup, so turning the output on
// pulls KDAT low and the keyboard sees its handshake. Hence sp_oe only
// ever pulls low; see the drive-type table in doc/cia8520.md.
//
// minimig does not implement any of this: its ciab.v calls SDR a "fake
// serial port data register" and its CIA has no CNT pin at all, with
// the keyboard handled by a separate PS/2 block instead.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module cia8520_sp (
    input  var logic       clk,
    input  var logic       rst,          // synchronous, active high

    input  var logic       wr_sdr,       // single-clk pulse
    input  var logic [7:0] din,

    input  var logic       spmode,       // CRA bit 6: 0 = in, 1 = out
    input  var logic       ta_underflow, // timer A underflow pulse

    input  var logic       sp_in,        // SP pin level (synchronised)
    input  var logic       cnt_rise,     // CNT rising edge, input mode

    output var logic [7:0] sdr_read,     // SDR as read over the bus
    output var logic       sp_pull,      // 1 = pull SP low (open collector)
    output var logic       cnt_out,      // CNT shift clock, output mode
    output var logic       cnt_oe,       // 1 = CNT is an output
    output var logic       irq           // SP interrupt, single-clk pulse
                                         // on a PHI2 tick
);

    logic [7:0] sdr;        // the register the bus sees
    logic [7:0] shifter;
    logic [2:0] bitcnt;
    logic       tx_active;
    logic       tx_pending; // SDR written, waiting to start
    logic       sclk;       // CNT output state

    assign sdr_read = sdr;

    // ---- SDR write ----------------------------------------------------
    //
    // In output mode a write queues a transmission. In input mode the
    // write still lands in SDR (the register is writable either way) but
    // nothing is sent.
    always_ff @(posedge clk) begin
        if (rst) begin
            sdr <= 8'h00;
        end else if (wr_sdr) begin
            sdr <= din;
        end else if (!spmode && cnt_rise && bitcnt == 3'd7) begin
            // Input mode: the eighth bit completes the byte.
            sdr <= {shifter[6:0], sp_in};
        end
    end

    always_ff @(posedge clk) begin
        if (rst)
            tx_pending <= 1'b0;
        else if (wr_sdr && spmode)
            tx_pending <= 1'b1;
        else if (tx_active && ta_underflow && !sclk && bitcnt == 3'd0)
            tx_pending <= 1'b0;
    end

    // ---- the shift register -------------------------------------------
    always_ff @(posedge clk) begin
        if (rst) begin
            shifter   <= 8'h00;
            bitcnt    <= 3'd0;
            tx_active <= 1'b0;
            sclk      <= 1'b0;
        end else begin
            if (!spmode) begin
                // ---- input: CNT is the clock, the keyboard drives it.
                tx_active <= 1'b0;
                sclk      <= 1'b0;
                if (cnt_rise) begin
                    shifter <= {shifter[6:0], sp_in};
                    bitcnt  <= bitcnt + 3'd1;  // wraps to 0 on its own
                end
            end else begin
                // ---- output: timer A is the baud generator.
                if (!tx_active) begin
                    bitcnt <= 3'd0;
                    sclk   <= 1'b0;
                    if (tx_pending && ta_underflow) begin
                        shifter   <= sdr;
                        tx_active <= 1'b1;
                    end
                end else if (ta_underflow) begin
                    sclk <= ~sclk;
                    // Data advances on the falling edge of CNT so it is
                    // stable before the rising edge the receiver uses.
                    if (sclk) begin
                        shifter <= {shifter[6:0], 1'b0};
                        bitcnt  <= bitcnt + 3'd1;
                        if (bitcnt == 3'd7)
                            tx_active <= 1'b0;
                    end
                end
            end
        end
    end

    // ---- interrupt ----------------------------------------------------
    //
    // Combinational on the event, NOT registered. Every other interrupt
    // source in this chip is a pulse that lands ON a PHI2 tick, because
    // that is the only moment cia8520_int samples them. A registered
    // pulse here would be high on the clock AFTER the tick, which the
    // ICR never looks at -- the serial interrupt simply never arrived,
    // and nothing else in the chip showed it.
    always_comb begin
        if (!spmode)
            irq = cnt_rise & (bitcnt == 3'd7);
        else
            irq = tx_active & ta_underflow & sclk & (bitcnt == 3'd7);
    end

    // ---- pins ---------------------------------------------------------
    //
    // SP is open collector: in output mode the chip either pulls the
    // line down or lets the pullup take it high, and it never sources
    // current into it. The keyboard handshake depends on this.
    //
    // IDLE IN OUTPUT MODE -- no byte going out -- SP is pulled low and CNT
    // stays HIGH. That is the keystroke acknowledge: the CPU sets SPMODE
    // for ~85us right after reading SDR, and the keyboard must see KDAT go
    // low whatever byte it just sent. Driving SP from the shift register's
    // MSB instead left KDAT high after every byte whose first bit was a 1
    // (most keys: the code goes out inverted), and idling CNT low put a
    // rising edge on KCLK when the CPU went back to input mode, which the
    // shift register counted -- every byte after the first arrived one bit
    // out. Both found typing into smol68k's A4000.
    assign sp_pull = spmode & (tx_active ? ~shifter[7] : 1'b1);

    assign cnt_out = tx_active ? sclk : 1'b1;
    assign cnt_oe  = spmode;

endmodule

`default_nettype wire
