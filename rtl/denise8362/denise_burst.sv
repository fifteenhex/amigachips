// denise_burst.sv - Lisa's colour burst gate, and the serial read of
// the board's option straps.
//
// TWO PINS THAT WERE READ WRONG, and the A4000 schematic is what
// corrected both. `rtl/denise8362/denise_lisa_pins.sv` recorded
// _BURST (58), MDAT (20) and _MLD (21) as "a burst request ... and
// what look like a data/load pair for the external colour RAM or the
// genlock path". Neither guess was right.
//
// _BURST IS THE COLOUR BURST, not a memory burst. On A4000 sheet 10
// the net sits in a group with BLANK, ZD, _HSYNC, _XCLKEN, ABLUE and
// _BCSYNC -- every one of them a video signal, going to the encoder
// side of the board. "Burst" in a video context is the COLOUR BURST:
// the reference the receiver phase-locks its subcarrier oscillator to,
// sent on the back porch of every line. Without it a composite
// receiver has nothing to measure chroma against and shows a
// monochrome picture, which is a fault worth being able to produce.
//
// MDAT AND _MLD ARE A SERIAL READ OF THE BOARD'S OPTION STRAPS. On
// sheet 16 the net MDAT comes from the QH output of **U976, a
// 74HCT166** -- a parallel-in, serial-out shift register -- whose
// parallel inputs are **SOPT(7:0)** from **J975, a jumper block
// labelled OPTIONS**. SCLK clocks it and _MLD is its shift/load
// control. So Lisa reads eight board straps one bit at a time, and
// MDAT is an INPUT, _MLD and SCLK outputs.
//
// That is as good as evidence gets without a datasheet: the part
// number, the jumper block's label and the net names all agree, and a
// 74HCT166 can only be used one way round.
//
// WHAT IS INFERRED, and it is only the timing:
//
//   * that the straps are read once after reset. They are jumpers --
//     nobody moves them while the machine runs -- so a continuous poll
//     would be a waste of a clock. Re-reading on demand would need a
//     register in a map that is not published.
//   * that the burst window is a fixed number of colour clocks after
//     the line starts. Its POSITION is standardised in microseconds
//     (the back porch, after sync, before active video) and its length
//     is about ten subcarrier cycles, but the Amiga's own numbers in
//     colour clocks are not in any document here. So both ends are
//     PARAMETERS, with defaults worked out from the standard, and the
//     open question is recorded in doc/denise_lisa.md.
//
//   * that the burst is suppressed through vertical sync, which it is
//     in both PAL and NTSC: the broad pulses carry no burst.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module denise_burst #(
    // The back porch, in colour clocks from the start of a line. A PAL
    // line is 227 colour clocks and sync is about 4.7 us of its 64,
    // which is 17; the burst follows it after a short breezeway.
    parameter int BURST_START = 20,
    // About 2.25 us, which is ten cycles of a 4.43 MHz subcarrier and
    // eight colour clocks.
    parameter int BURST_LEN   = 8,

    // How many straps, and how many core clocks a shift clock takes.
    parameter int OPTS        = 8,
    parameter int SCLK_DIV    = 4
) (
    input  var logic           clk,
    input  var logic           rst,

    // ---- the beam ----
    input  var logic           pix_en,      // one tick per colour clock
    input  var logic           line_start,
    input  var logic           vsync,

    // ---- the colour burst gate ----
    output var logic           burst,

    // ---- the option straps ----
    output var logic           mld,         // 1 = loading; the PIN is _MLD
    output var logic           sclk,
    input  var logic           mdat,        // THE PIN, from the 74HCT166
    output var logic [OPTS-1:0] opts,
    output var logic           opts_valid
);

    // ---- the burst gate ------------------------------------------------------
    //
    // Counted in colour clocks from the start of the line, which is the
    // only timebase this chip has. A counter rather than a comparison
    // against `hpos`, because the window is defined relative to the
    // line's own start and not to an absolute beam position -- those
    // differ the moment HTOTAL is reprogrammed, which an ECS or AGA
    // part allows.
    logic [8:0] hcount;

    always_ff @(posedge clk) begin
        if (rst)             hcount <= 9'd0;
        else if (line_start) hcount <= 9'd0;
        else if (pix_en)     hcount <= hcount + 9'd1;
    end

    // Suppressed through vertical sync: the broad pulses carry no
    // burst, in both standards. A receiver that saw burst there would
    // be phase-locking to a signal that is not on the back porch.
    assign burst = ~vsync
                 & (hcount >= 9'(BURST_START))
                 & (hcount <  9'(BURST_START + BURST_LEN));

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
