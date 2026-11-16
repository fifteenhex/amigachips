// agnus_blitter.sv - the blitter.
//
// Three source channels, one destination, an arbitrary boolean function
// of the three, barrel shifters on two of them, and a fill mode. It is
// what made the Amiga's windows move and its games scroll, and it is the
// single most-used piece of the chipset after the display itself.
//
//   BLTCON0  $040  15..12 ASH (A shift), 11 USEA, 10 USEB, 9 USEC,
//                  8 USED, 7..0 LF (the minterms)
//   BLTCON1  $042  15..12 BSH (B shift), 4 EFE, 3 IFE, 2 FCI, 1 DESC,
//                  0 LINE
//   BLTAFWM  $044  first-word mask for channel A
//   BLTALWM  $046  last-word mask for channel A
//   BLTxPTH/L      $048..$056  the four channel pointers
//   BLTSIZE  $058  15..6 height in lines, 5..0 width in words
//   BLTxMOD        $060..$066  the four modulos
//   BLTxDAT        $070..$074  the data registers
//
// THE MINTERMS are the whole point. LF is a truth table: for each of the
// eight combinations of the A, B and C bits, bit (A<<2 | B<<1 | C) of LF
// says what the destination bit should be. So LF = $F0 is "A", $CC is
// "B", $AA is "C", $3C is "A XOR B", and the familiar cookie-cut blit
// is $CA -- "B where A is set, C where it is not". There is no fixed set
// of operations; any function of three inputs is one register write.
//
// THE SHIFTS let a blit move data that is not word-aligned: channel A
// and channel B each pass through a barrel shifter that carries bits
// from the previous word into the next. That is how a window can be
// dragged to any pixel column rather than every sixteen.
//
// FIRST AND LAST WORD MASKS apply to channel A only, and only on the
// first and last word of each line. They are how a blit's left and
// right edges land inside a word.
//
// DESCENDING MODE (BLTCON1 DESC) runs the whole blit backwards, from the
// last word to the first, with the shifts going the other way. It exists
// so that a copy whose source and destination overlap can be done in
// whichever direction does not eat its own tail.
//
// WHAT IS NOT IMPLEMENTED HERE: line mode (BLTCON1 LINE), which
// repurposes the blitter as a Bresenham line drawer, and fill mode
// (EFE/IFE/FCI). Both are recorded as gaps in doc/agnus8367.md. The
// registers are stored and read back; the modes do nothing.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module agnus_blitter (
    input  var logic         clk,
    input  var logic         rst,

    input  var logic         we,
    input  var logic [8:1]   addr,
    input  var logic [15:0]  din,

    input  var logic         dma_ena,     // DMACON BLTEN and DMAEN

    // One word per grant. `wr` says whether this is the destination
    // write rather than a source read.
    output var logic         dma_req,
    output var logic         dma_wr,
    output var logic [20:1]  dma_addr,
    output var logic [15:0]  dma_dout,
    input  var logic [15:0]  dma_din,
    input  var logic         dma_ack,

    output var logic         busy,        // DMACONR BBUSY
    output var logic         zero,        // DMACONR BZERO
    output var logic         irq          // the BLIT interrupt
);

    localparam logic [8:0] A_BLTCON0 = 9'h040;
    localparam logic [8:0] A_BLTCON1 = 9'h042;
    localparam logic [8:0] A_BLTAFWM = 9'h044;
    localparam logic [8:0] A_BLTALWM = 9'h046;
    localparam logic [8:0] A_BLTCPTH = 9'h048;
    localparam logic [8:0] A_BLTSIZE = 9'h058;
    localparam logic [8:0] A_BLTCMOD = 9'h060;
    localparam logic [8:0] A_BLTBDAT = 9'h070;

    logic [15:0] bltcon0, bltcon1, afwm, alwm;
    logic [15:0] bdat, adat, cdat;
    // Pointers and modulos, indexed C, B, A, D -- the order they appear
    // in the register map at $048 and $060.
    logic [20:1] ptr  [4];
    logic [15:0] modl [4];
    logic [9:0]  height;
    logic [5:0]  width;

    wire [3:0] ash  = bltcon0[15:12];
    wire       usea = bltcon0[11];
    wire       useb = bltcon0[10];
    wire       usec = bltcon0[9];
    wire       used = bltcon0[8];
    wire [7:0] lf   = bltcon0[7:0];
    wire [3:0] bsh  = bltcon1[15:12];
    wire       desc = bltcon1[1];
    wire       line = bltcon1[0];

    // ---- registers ---------------------------------------------------------
    // Pointers live at $048..$056 as high word then low word per
    // channel, in the order C, B, A, D -- so the channel is the offset
    // from $048 divided by two, and its low bit says which half. The
    // modulos at $060..$066 are one word each, in the same order.
    wire [7:0] ptr_off = addr - A_BLTCPTH[8:1];
    wire [7:0] mod_off = addr - A_BLTCMOD[8:1];
    wire       in_ptr  = (ptr_off < 8'd8);
    wire       in_mod  = (mod_off < 8'd4);
    wire [1:0] ptr_ch  = ptr_off[2:1];
    wire       ptr_low = ptr_off[0];

    logic start;

    always_ff @(posedge clk) begin
        if (rst) begin
            bltcon0 <= 16'd0;
            bltcon1 <= 16'd0;
            afwm    <= 16'hFFFF;
            alwm    <= 16'hFFFF;
            height  <= 10'd0;
            width   <= 6'd0;
            start   <= 1'b0;
            for (int i = 0; i < 4; i++) begin
                ptr[i]  <= '0;
                modl[i] <= 16'd0;
            end
        end else begin
            start <= 1'b0;

            if (we) begin
                if (addr == A_BLTCON0[8:1]) bltcon0 <= din;
                if (addr == A_BLTCON1[8:1]) bltcon1 <= din;
                if (addr == A_BLTAFWM[8:1]) afwm    <= din;
                if (addr == A_BLTALWM[8:1]) alwm    <= din;

                // Pointers: $048..$056, high word then low word per
                // channel, in the order C, B, A, D.
                if (in_ptr) begin
                    if (!ptr_low)
                        ptr[ptr_ch][20:16] <= din[4:0];
                    else
                        ptr[ptr_ch][15:1]  <= din[15:1];
                end

                if (in_mod)
                    modl[mod_off[1:0]] <= din;

                // $070 BLTBDAT, $072 BLTADAT, $074 BLTCDAT.
                if (addr == A_BLTBDAT[8:1])        bdat <= din;
                if (addr == A_BLTBDAT[8:1] + 8'd1) adat <= din;
                if (addr == A_BLTBDAT[8:1] + 8'd2) cdat <= din;

                // Writing BLTSIZE starts the blit. That is the whole
                // trigger -- there is no "go" bit.
                if (addr == A_BLTSIZE[8:1]) begin
                    height <= din[15:6];
                    width  <= din[5:0];
                    start  <= 1'b1;
                end
            end
        end
    end

    // ---- the minterm function ----------------------------------------------
    //
    // Bit by bit: the three inputs select which bit of LF is the answer.
    function automatic logic [15:0] minterm(logic [15:0] a,
                                            logic [15:0] b,
                                            logic [15:0] c,
                                            logic [7:0]  f);
        logic [15:0] r;
        begin
            for (int i = 0; i < 16; i++)
                r[i] = f[{a[i], b[i], c[i]}];
            minterm = r;
        end
    endfunction

    // ---- the barrel shifters -------------------------------------------------
    //
    // Each of A and B carries bits from the previous word into this one,
    // the other way round in descending mode.
    logic [15:0] a_prev, b_prev;

    function automatic logic [15:0] bshift(logic [15:0] cur,
                                            logic [15:0] prev,
                                            logic [3:0]  sh,
                                            logic        down);
        begin
            // Ascending: the previous word sits above this one and the
            // 16-bit window slides DOWN by sh, so bits leaving the top
            // of cur are replaced by bits from the bottom of prev.
            // Descending runs the other way, pulling from the top of
            // prev instead.
            bshift = down ? 16'(({cur, prev} << sh) >> 16)
                          : 16'( {prev, cur} >> sh);
        end
    endfunction

    // A modulo in words, sign extended to a pointer's width.
    function automatic logic [20:1] mod_words(logic [15:0] m);
        mod_words = {{5{m[15]}}, m[15:1]};
    endfunction

    // ---- the sequencer --------------------------------------------------------
    typedef enum logic [2:0] {
        ST_IDLE,
        ST_RD_A, ST_RD_B, ST_RD_C,
        ST_WR_D
    } state_t;

    state_t      state;
    logic [9:0]  line_left;
    logic [5:0]  word_left;
    logic [15:0] a_in, b_in, c_in;
    logic        any_nonzero;

    wire first_word = (word_left == width);
    wire last_word  = (word_left == 6'd1);

    // Channel A's masks apply only at the ends of a line.
    wire [15:0] a_masked = a_in
                         & (first_word ? afwm : 16'hFFFF)
                         & (last_word  ? alwm : 16'hFFFF);

    wire [15:0] a_sh = bshift(a_masked, a_prev, ash, desc);
    wire [15:0] b_sh = bshift(b_in,     b_prev, bsh, desc);
    wire [15:0] result = minterm(a_sh, b_sh, c_in, lf);

    always_ff @(posedge clk) begin
        if (rst) begin
            state       <= ST_IDLE;
            line_left   <= 10'd0;
            word_left   <= 6'd0;
            dma_req     <= 1'b0;
            dma_wr      <= 1'b0;
            dma_addr    <= '0;
            dma_dout    <= 16'd0;
            busy        <= 1'b0;
            irq         <= 1'b0;
            any_nonzero <= 1'b0;
            a_in <= 16'd0; b_in <= 16'd0; c_in <= 16'd0;
            a_prev <= 16'd0; b_prev <= 16'd0;
        end else begin
            irq <= 1'b0;

            if (start && !line) begin
                // Line mode is not implemented; a LINE blit is ignored
                // rather than run as a block blit, which would scribble
                // over memory. See doc/agnus8367.md.
                //
                // The STORED height and width, not din: `start` is
                // registered, so by the time it fires the bus has moved
                // on to whatever the CPU wrote next.
                line_left   <= height;
                word_left   <= width;
                busy        <= 1'b1;
                any_nonzero <= 1'b0;
                a_prev      <= 16'd0;
                b_prev      <= 16'd0;
                state       <= ST_RD_A;
            end else if (!dma_ena && state != ST_IDLE) begin
                dma_req <= 1'b0;
            end else begin
                unique case (state)

                ST_IDLE: dma_req <= 1'b0;

                ST_RD_A: begin
                    if (usea) begin
                        dma_wr   <= 1'b0;
                        dma_addr <= ptr[2];
                        dma_req  <= 1'b1;
                        if (dma_ack) begin
                            a_in    <= dma_din;
                            ptr[2]  <= desc ? ptr[2] - 20'd1 : ptr[2] + 20'd1;
                            dma_req <= 1'b0;
                            state   <= ST_RD_B;
                        end
                    end else begin
                        a_in  <= adat;
                        state <= ST_RD_B;
                    end
                end

                ST_RD_B: begin
                    if (useb) begin
                        dma_wr   <= 1'b0;
                        dma_addr <= ptr[1];
                        dma_req  <= 1'b1;
                        if (dma_ack) begin
                            b_in    <= dma_din;
                            ptr[1]  <= desc ? ptr[1] - 20'd1 : ptr[1] + 20'd1;
                            dma_req <= 1'b0;
                            state   <= ST_RD_C;
                        end
                    end else begin
                        b_in  <= bdat;
                        state <= ST_RD_C;
                    end
                end

                ST_RD_C: begin
                    if (usec) begin
                        dma_wr   <= 1'b0;
                        dma_addr <= ptr[0];
                        dma_req  <= 1'b1;
                        if (dma_ack) begin
                            c_in    <= dma_din;
                            ptr[0]  <= desc ? ptr[0] - 20'd1 : ptr[0] + 20'd1;
                            dma_req <= 1'b0;
                            state   <= ST_WR_D;
                        end
                    end else begin
                        c_in  <= cdat;
                        state <= ST_WR_D;
                    end
                end

                ST_WR_D: begin
                    if (used) begin
                        dma_wr   <= 1'b1;
                        dma_addr <= ptr[3];
                        dma_dout <= result;
                        dma_req  <= 1'b1;
                    end
                    if (!used || dma_ack) begin
                        dma_req <= 1'b0;
                        dma_wr  <= 1'b0;
                        if (result != 16'd0)
                            any_nonzero <= 1'b1;

                        // The destination pointer's step and its
                        // end-of-line modulo are applied in ONE
                        // assignment. Written as two -- an increment
                        // here and a modulo add in the end-of-line
                        // branch below -- the later one silently wins
                        // and the pointer advances by the modulo alone,
                        // so every line of a blit lands one word short
                        // of where it should. The other three channels
                        // increment in their own read states, so they
                        // are not affected.
                        if (used) begin
                            if (word_left <= 6'd1)
                                ptr[3] <= desc
                                        ? ptr[3] - 20'd1 - mod_words(modl[3])
                                        : ptr[3] + 20'd1 + mod_words(modl[3]);
                            else
                                ptr[3] <= desc ? ptr[3] - 20'd1
                                               : ptr[3] + 20'd1;
                        end

                        // Carry this word into the next one's shift.
                        a_prev <= a_masked;
                        b_prev <= b_in;

                        if (word_left <= 6'd1) begin
                            // End of a line: add the modulos and start
                            // the next, or finish.
                            // BLTxMOD is a BYTE offset and a pointer is a
                            // WORD address, so the step is mod/2 words,
                            // sign extended. Adding the byte count
                            // directly would advance twice as far.
                            if (usea) ptr[2] <= desc ? ptr[2] - mod_words(modl[2])
                                                     : ptr[2] + mod_words(modl[2]);
                            if (useb) ptr[1] <= desc ? ptr[1] - mod_words(modl[1])
                                                     : ptr[1] + mod_words(modl[1]);
                            if (usec) ptr[0] <= desc ? ptr[0] - mod_words(modl[0])
                                                     : ptr[0] + mod_words(modl[0]);
                            a_prev <= 16'd0;
                            b_prev <= 16'd0;

                            if (line_left <= 10'd1) begin
                                busy  <= 1'b0;
                                irq   <= 1'b1;
                                state <= ST_IDLE;
                            end else begin
                                line_left <= line_left - 10'd1;
                                word_left <= width;
                                state     <= ST_RD_A;
                            end
                        end else begin
                            word_left <= word_left - 6'd1;
                            state     <= ST_RD_A;
                        end
                    end
                end

                default: state <= ST_IDLE;

                endcase
            end
        end
    end

    // BZERO: set while every word the blit produced was zero. Software
    // uses it as a collision test -- an AND of two shapes that comes out
    // all zero means they did not touch.
    assign zero = ~any_nonzero;

endmodule

`default_nettype wire
