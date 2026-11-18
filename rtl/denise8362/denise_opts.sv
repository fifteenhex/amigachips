// denise_opts.sv - Lisa's serial read of the board's option straps.
//
// MDAT AND _MLD ARE A SERIAL READ OF THE BOARD'S OPTION STRAPS, and
// the A4000 schematic settled it -- denise_lisa_pins.sv had recorded
// them as "what look like a data/load pair for the external colour RAM
// or the genlock path", which was wrong in both halves. On sheet 16
// the net MDAT comes from the QH output of **U976, a 74HCT166** -- a
// parallel-in, serial-out shift register -- whose parallel inputs are
// **SOPT(7:0)** from **J975, a jumper block labelled OPTIONS**. SCLK
// clocks it and _MLD is its shift/load control. So Lisa reads eight
// board straps one bit at a time, and MDAT is an INPUT, _MLD and SCLK
// outputs.
//
// That is as good as evidence gets without a datasheet: the part
// number, the jumper block's label and the net names all agree, and a
// 74HCT166 can only be used one way round.
//
// THIS IS LISA'S ALONE -- the 8362 has no such pins -- which is why it
// is its own module and not part of denise_burst.sv, where it used to
// live.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module denise_opts #(
    // How many straps, and how many core clocks a shift clock takes.
    parameter int OPTS        = 8,
    parameter int SCLK_DIV    = 4
) (
    input  var logic           clk,
    input  var logic           rst,

    output var logic            mld,        // 1 = loading; the PIN is _MLD
    output var logic            sclk,
    input  var logic            mdat,       // THE PIN, from the 74HCT166
    output var logic [OPTS-1:0] opts,
    output var logic            opts_valid
);

    // ---- the option straps ---------------------------------------------------
    //
    // Load, then shift OPTS bits in. The 74HCT166 presents QH as soon
    // as it is loaded, so the FIRST bit is there before the first shift
    // clock -- which is why the data is sampled before the clock is
    // raised and not after.
    typedef enum logic [1:0] { S_LOAD, S_SHIFT, S_DONE } state_t;
    state_t state;

    logic [15:0]      divcnt;
    logic [3:0]       bitcnt;
    logic             sclk_q;
    logic [OPTS-1:0]  sh;

    wire tick = (divcnt == 16'(SCLK_DIV - 1));

    always_ff @(posedge clk) begin
        if (rst) begin
            state      <= S_LOAD;
            divcnt     <= 16'd0;
            bitcnt     <= 4'd0;
            sclk_q     <= 1'b0;
            sh         <= '0;
            opts       <= '0;
            opts_valid <= 1'b0;
        end else begin
            unique case (state)
            S_LOAD: begin
                // /MLD low LOADS the register. Held for one full shift
                // period so the part has a clock edge to load on, which
                // is what a 166 wants: it loads on the clock while
                // shift/load is low.
                divcnt <= tick ? 16'd0 : divcnt + 16'd1;
                if (tick) begin
                    sclk_q <= ~sclk_q;
                    if (sclk_q) begin
                        state  <= S_SHIFT;
                        bitcnt <= 4'd0;
                    end
                end
            end
            S_SHIFT: begin
                divcnt <= tick ? 16'd0 : divcnt + 16'd1;
                if (tick) begin
                    sclk_q <= ~sclk_q;
                    if (!sclk_q) begin
                        // About to raise the clock: take the bit that
                        // is on the wire now, MSB first, because QH is
                        // the last of the parallel inputs.
                        sh <= {sh[OPTS-2:0], mdat};
                    end else begin
                        bitcnt <= bitcnt + 4'd1;
                        if (bitcnt == 4'(OPTS - 1)) begin
                            // Eight samples are in `sh` by now: one was
                            // taken at each rising edge and this is the
                            // eighth falling one.
                            state      <= S_DONE;
                            opts       <= sh;
                            opts_valid <= 1'b1;
                        end
                    end
                end
            end
            S_DONE: begin
                // Jumpers do not move. Read once and stop: the clock
                // parks low and /MLD stays released.
                sclk_q <= 1'b0;
                divcnt <= 16'd0;
            end
            endcase
        end
    end

    // ACTIVE HIGH here: 1 means "loading". The pin is _MLD and the pad
    // layer inverts it, which is the division of labour everywhere in
    // this project -- a core that spoke the pin's polarity would have
    // every condition in it written backwards.
    assign mld  = (state == S_LOAD);
    assign sclk = sclk_q;

endmodule

`default_nettype wire
