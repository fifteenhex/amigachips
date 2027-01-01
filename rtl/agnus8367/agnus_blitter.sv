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
//   BLTCON0L $05A  ECS: BLTCON0's minterms (7..0) alone
//   BLTSIZV  $05C  ECS: 14..0 height in lines
//   BLTSIZH  $05E  ECS: 10..0 width in words, and the trigger
//   BLTxMOD        $060..$066  the four modulos
//   BLTCDAT  $070  BLTBDAT  $072  BLTADAT  $074   the data registers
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
// LINE MODE AND FILL MODE ARE BOTH HERE. They were not, once, and
// this comment said so for longer than it was true -- long enough
// that an emulator wiring this core in read it and kept its own C
// line drawer. Line mode is BLTCON1 bit 0 and repurposes almost every
// other field (see the notes on SING, SUL and SUD below); fill is
// EFE, IFE and FCI, and runs after the minterm. Both have their own
// sections in doc/agnus8367.md and their own checks in
// tb/tb_agnus_blitter.cpp.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module agnus_blitter #(
    // 1 = the ECS blitter (8372A, 8375, Alice): BLTCON0L, BLTSIZV and
    // BLTSIZH, and blits up to 32768 lines by 2048 words. 0 = the OCS
    // part, which has none of the three.
    parameter int ECS = 1
) (
    input  var logic         clk,
    input  var logic         rst,

    input  var logic         we,
    input  var logic [8:1]   addr,
    input  var logic [15:0]  din,

    input  var logic         dma_ena,     // DMACON BLTEN and DMAEN
    // One pulse per memory cycle (a colour clock): what an IDLE blitter
    // cycle lasts. The blitter takes no slot in one, so the CPU may.
    input  var logic         cyc,

    // One word per grant. `wr` says whether this is the destination
    // write rather than a source read.
    output var logic         dma_req,
    output var logic         dma_wr,
    output var logic [20:1]  dma_addr,
    output var logic [15:0]  dma_dout,
    input  var logic [15:0]  dma_din,
    input  var logic         dma_ack,

    // This clock the sequencer is BETWEEN two bus cycles of a block blit
    // and will ask for the next at once: a slot now is the blitter's. The
    // allocator keeps the CPU out of a slot the blitter wants but has not
    // asked for yet (agnus_dma.sv, "blt_want"; the WANT note below).
    output var logic         want,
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
    localparam logic [8:0] A_BLTCON0L = 9'h05A;
    localparam logic [8:0] A_BLTSIZV = 9'h05C;
    localparam logic [8:0] A_BLTSIZH = 9'h05E;
    localparam logic [8:0] A_BLTCMOD = 9'h060;
    // THE DATA REGISTERS RUN C, B, A -- counted out of struct
    // CUSTOM in Linux's arch/m68k/include/asm/amigahw.h from BLTCON0
    // at $040, not transcribed from memory: bltcdat $070, bltbdat
    // $072, bltadat $074. They used to be B, A, C here, which
    // permutes all three channels' data registers and makes the
    // commonest blit of all -- a rectangle filled from BLTADAT --
    // fill with whatever was in another register.
    localparam logic [8:0] A_BLTCDAT = 9'h070;

    logic [15:0] bltcon0, bltcon1, afwm, alwm;
    logic [15:0] bdat, adat, cdat;
    // Pointers and modulos, indexed C, B, A, D -- the order they appear
    // in the register map at $048 and $060.
    logic [20:1] ptr  [4];
    logic [15:0] modl [4];
    // In lines and in words, as COUNTS: BLTSIZE's 0 means 1024 lines or
    // 64 words, and BLTSIZV's and BLTSIZH's 0 mean 32768 and 2048, so
    // the fields are decoded here once rather than at every compare.
    logic [15:0] height;
    logic [11:0] width;
    logic [14:0] sizv;

    // ASH and BSH are REGISTERS and not just fields of BLTCON0 and
    // BLTCON1: line mode walks them, one step per pixel, and reading
    // them back out of the control register would walk nothing.
    logic [3:0] ash;
    wire       usea = bltcon0[11];
    wire       useb = bltcon0[10];
    wire       usec = bltcon0[9];
    wire       used = bltcon0[8];
    wire [7:0] lf   = bltcon0[7:0];
    logic [3:0] bsh;
    wire       line = bltcon1[0];

    // In LINE mode the same BLTCON1 bits mean something else entirely:
    //
    //   bit 6  SIGN  the Bresenham accumulator's initial sign
    //   bit 4  SUD   "sometimes up or down" -- the major axis is Y
    //   bit 3  SUL   which way the sometimes-axis goes
    //   bit 2  AUL   which way the always-axis goes
    //   bit 1  SING  one dot per horizontal row
    //
    // Those five decide the octant between them, and the arrangement is
    // not a coincidence: SUD, SUL and AUL are the three bits of the
    // octant number, and the always/sometimes split is why the blitter
    // can draw a line in any direction with one adder.
    wire       sud  = bltcon1[4];
    wire       sul  = bltcon1[3];
    wire       aul  = bltcon1[2];
    wire       sing = bltcon1[1];
    // DESC and the two fill-mode bits are only themselves in a block
    // blit: in line mode the same bits are SING, SUL and SUD, which are
    // about which way the line goes. A core that read them as fill in
    // line mode would fill along a line.
    wire       desc = bltcon1[1] & ~line;
    wire       efe  = bltcon1[4] & ~line;   // exclusive fill
    wire       ife  = bltcon1[3] & ~line;   // inclusive fill
    wire       fci  = bltcon1[2];           // fill carry in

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
            height  <= 16'd1;
            width   <= 12'd1;
            sizv    <= 15'd0;
            start   <= 1'b0;
            for (int i = 0; i < 4; i++)
                modl[i] <= 16'd0;
        end else begin
            start <= 1'b0;

            if (we) begin
                if (addr == A_BLTCON0[8:1]) bltcon0 <= din;
                if (addr == A_BLTCON1[8:1]) bltcon1 <= din;
                if (addr == A_BLTAFWM[8:1]) afwm    <= din;
                if (addr == A_BLTALWM[8:1]) alwm    <= din;

                // (The pointers and the two shifts are written in the
                // engine's block below: the blit moves them too, and a
                // register driven from two always blocks is two flops
                // on one net -- Vivado's DRC refuses it, MDRV-1.)

                if (in_mod)
                    modl[mod_off[1:0]] <= din;

                // $070 BLTCDAT, $072 BLTBDAT, $074 BLTADAT.
                if (addr == A_BLTCDAT[8:1])        cdat <= din;
                if (addr == A_BLTCDAT[8:1] + 8'd1) bdat <= din;
                if (addr == A_BLTCDAT[8:1] + 8'd2) adat <= din;

                // Writing BLTSIZE starts the blit. That is the whole
                // trigger -- there is no "go" bit. A field of zero is
                // the largest count, not none: 1024 lines, 64 words.
                if (addr == A_BLTSIZE[8:1]) begin
                    height <= (din[15:6] == 10'd0) ? 16'd1024 : {6'd0, din[15:6]};
                    width  <= (din[5:0] == 6'd0)   ? 12'd64   : {6'd0, din[5:0]};
                    start  <= 1'b1;
                end

                // ---- THE ECS BLITTER: three more registers --------------
                //
                // BLTSIZV holds a 15-bit height and BLTSIZH an 11-bit
                // width, and writing BLTSIZH is the trigger, as BLTSIZE
                // is. BLTCON0L writes BLTCON0's low byte -- the minterms
                // -- and leaves the shift and the channel enables alone.
                // An OCS Agnus has none of them, and Kickstart 3.1 uses
                // all three on an ECS or AGA machine: graphics.library's
                // area fill and its line drawing go through BLTSIZV/H
                // and BLTCON0L, which is how the A4000 build found that
                // they were missing (its insert-disk picture was drawn
                // with every one of those blits silently not run).
                if (ECS != 0) begin
                    if (addr == A_BLTCON0L[8:1])
                        bltcon0[7:0] <= din[7:0];
                    if (addr == A_BLTSIZV[8:1])
                        sizv <= din[14:0];
                    if (addr == A_BLTSIZH[8:1]) begin
                        height <= (sizv == 15'd0)        ? 16'd32768 : {1'b0, sizv};
                        width  <= (din[10:0] == 11'd0)   ? 12'd2048  : {1'b0, din[10:0]};
                        start  <= 1'b1;
                    end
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

    // ---- fill mode ----------------------------------------------------------
    //
    // FILL turns outlines into solid shapes, and it is one XOR chain:
    // each bit of the result is XORed with everything to its right, so
    // a bit toggles the fill state and the state is what comes out.
    // Inclusive fill ORs the original bits back in, so the outline
    // itself stays set; exclusive fill does not, so the right-hand edge
    // of each span is left clear.
    //
    // The chain runs bit 0 upwards and word to word through the line,
    // which is why a fill blit has to be DESCENDING: descending is what
    // walks the words right to left, and the carry then flows the same
    // way as the bits. Nothing here enforces that -- the real chip does
    // not either, and a fill in ascending mode produces the streaks
    // every Amiga programmer has seen once.
    //
    // FCI is the carry into the first word of each LINE, so a shape
    // that starts already inside itself can be filled; after that the
    // carry comes from the word before.
    function automatic logic [16:0] fill_chain(logic [15:0] in, logic ci);
        logic [15:0] c;
        c[0] = ci ^ in[0];
        for (int j = 1; j < 16; j++)
            c[j] = c[j-1] ^ in[j];
        fill_chain = {c[15], c};        // {carry out, the chain}
    endfunction

    // A modulo in words, sign extended to a pointer's width.
    function automatic logic [20:1] mod_words(logic [15:0] m);
        mod_words = {{5{m[15]}}, m[15:1]};
    endfunction

    // ---- the sequencer --------------------------------------------------------
    typedef enum logic [3:0] {
        ST_IDLE,
        ST_RD_A, ST_RD_B, ST_RD_C,
        ST_DSLOT,      // the D cycle: the PREVIOUS word's write (pipeline)
        ST_LATCH,      // this word's result becomes the pending write
        ST_PAD,        // idle cycles, to the HRM's count for the channels
        ST_FINAL,      // the last word's write, after the last reads
        // Line mode's four cycles per pixel: the accumulator, the read,
        // a free cycle while the data propagates, and the write.
        ST_L1, ST_L2, ST_L3, ST_L4
    } state_t;

    state_t      state;
    // The pipeline's pending destination write, and the idle cycles left.
    logic [15:0] d_pend;
    logic [20:1] d_pend_addr;
    logic        d_pend_v, blit_done;
    logic [1:0]  pad_left;

    // CYCLES A WORD, by the channels in use (HRM, "Blitter Timing"): idle
    // cycles fill each word out to the count, so a blit takes the time the
    // chip takes, and the slots it leaves free are the CPU's. Without them
    // a D-only clear ran at one cycle a word against the HRM's two, and a
    // program racing the blitter without WaitBlit lost.
    //   ABCD:  -    D   C   CD  B   BD  BC  BCD A   AD  AC  ACD AB  ABD ABC ABCD
    //   W   :  2    2   2   3   3   3   3   4   2   2   2   3   3   3   3   4
    // A word's bus cycles are its reads and, with D, one D cycle (the
    // previous word's write); the rest are idle.
    // The first state of a word: the first channel in use, so that an
    // unused one costs no clock (it would eat into the memory cycle).
    state_t rd_first, after_a, after_b;
    always_comb begin
        rd_first = usea ? ST_RD_A : useb ? ST_RD_B : usec ? ST_RD_C : ST_DSLOT;
        after_a  = useb ? ST_RD_B : usec ? ST_RD_C : ST_DSLOT;
        after_b  = usec ? ST_RD_C : ST_DSLOT;
    end
    // FILL MODE ADDS ONE IDLE CYCLE to a blit that writes D and does not
    // read C (-D, -BD, AD and ABD): WinUAE's blitter, "fill mode idle
    // cycle needed", and measured on a real A4000 (A to D descending with
    // inclusive fill 3.14 colour clocks a word against 2.51 without).
    wire fill_idle = (efe | ife) & used & ~usec;
    logic [2:0] w_cycles, n_bus;
    logic [1:0] pad_cycles;
    always_comb begin
        unique case ({usea, useb, usec, used})
            4'b0000, 4'b0001, 4'b0010, 4'b1000,
            4'b1001, 4'b1010:                    w_cycles = 3'd2;
            4'b0111, 4'b1111:                    w_cycles = 3'd4;
            default:                             w_cycles = 3'd3;
        endcase
        if (fill_idle) w_cycles = w_cycles + 3'd1;
        n_bus      = 3'(usea) + 3'(useb) + 3'(usec) + 3'(used);
        pad_cycles = 2'(w_cycles - n_bus);
    end
    logic [15:0] line_left;
    logic [11:0] word_left;
    // The pointers as the LATCH state leaves them for the next word: the
    // end-of-line modulo added on the last word of a line.
    logic [20:1] a_next, b_next, c_next;
    always_comb begin
        a_next = ptr[2]; b_next = ptr[1]; c_next = ptr[0];
        if (word_left <= 12'd1) begin
            a_next = desc ? ptr[2] - mod_words(modl[2]) : ptr[2] + mod_words(modl[2]);
            b_next = desc ? ptr[1] - mod_words(modl[1]) : ptr[1] + mod_words(modl[1]);
            c_next = desc ? ptr[0] - mod_words(modl[0]) : ptr[0] + mod_words(modl[0]);
        end
    end
    logic [15:0] a_in, b_in, c_in;
    logic        any_nonzero;

    wire first_word = (word_left == width);
    wire last_word  = (word_left == 12'd1);

    // A channel that is not in use takes its data register, BLTxDAT --
    // decided here rather than by loading it in a state, because an unused
    // channel's state is skipped and costs no clock.
    wire [15:0] a_cur = usea ? a_in : adat;
    wire [15:0] b_cur = useb ? b_in : bdat;
    wire [15:0] c_cur = usec ? c_in : cdat;

    // Channel A's masks apply only at the ends of a line.
    wire [15:0] a_masked = a_cur
                         & (first_word ? afwm : 16'hFFFF)
                         & (last_word  ? alwm : 16'hFFFF);

    wire [15:0] a_sh = line ? line_a : bshift(a_masked, a_prev, ash, desc);
    wire [15:0] b_sh = line ? line_b : bshift(b_cur, b_prev, bsh, desc);
    wire [15:0] result = minterm(a_sh, b_sh, c_cur, lf);

    // ---- line mode -----------------------------------------------------------
    //
    // The blitter draws lines with Bresenham's algorithm, and the
    // arrangement is the thing worth understanding: CHANNEL A'S
    // POINTER IS THE ERROR ACCUMULATOR. Nothing else in the chip has a
    // spare adder, so the one that walks a pointer through memory is
    // made to walk an error term instead, and its SIGN -- bit 15 of
    // the pointer -- is the decision for the next pixel.
    //
    // So software sets BLTAPT to 4*dy - 2*dx, BLTAMOD to 4*(dy - dx)
    // and BLTBMOD to 4*dy, and each pixel adds one of the two modulos
    // to the "pointer" depending on the sign. Those are the figures
    // from the Hardware Reference Manual and they are why line mode
    // uses three registers that have nothing to do with their names.
    //
    // THE ALWAYS AXIS AND THE SOMETIMES AXIS. One coordinate changes
    // on every pixel and the other only when the error term says so.
    // SUD picks which is which, and SUL and AUL say which direction
    // each goes; between them they name one of eight octants. What this
    // means in the logic below is that a move happens either
    // unconditionally or only when the sign is clear.
    //
    // Taken from minimig's blitter, which is in turn the manual's
    // algorithm: the four decisions are its lineinc/linedec/lineadd/
    // linesub and its incash/decash, and they are quoted rather than
    // re-derived because the octant assignment is a convention and not
    // something that follows from anything.
    logic sign;          // the accumulator's sign, for the next pixel
    logic sign_del;      // ...and the one this pixel moves by
    logic first_lpix;    // the first pixel of the line
    logic first_pixel;   // the first pixel of a horizontal row

    // Along the always-axis: one step of ASH every pixel in a
    // Y-major line, or only when the sign is clear in an X-major one.
    wire x_fwd = (sud & ~aul) | (~sud & ~sul & ~sign_del);
    wire x_rev = (sud &  aul) | (~sud &  sul & ~sign_del);

    // ...and the word pointer follows ASH when it wraps out of the
    // word, which is the only time a line crosses into another word.
    wire w_fwd = x_fwd & (ash == 4'hF);
    wire w_rev = x_rev & (ash == 4'h0);

    // Along the other axis: a whole bitmap row, which is the C modulo.
    wire y_fwd = (~sud & ~aul) | (sud & ~sul & ~sign_del);
    wire y_rev = (~sud &  aul) | (sud &  sul & ~sign_del);

    // ONE DOT MODE draws a single pixel per horizontal row, which is
    // what a line needs if it is going to be filled afterwards: two
    // pixels on the same row would give the fill two edges to toggle on
    // and the shape would come out hollow.
    wire line_write = ~sing | first_pixel;

    // The accumulator's value after this pixel's add, so the sign can
    // be taken from it without waiting a cycle. Only the SIGN is
    // wanted: the rest of it is the value stored in the pointer by the
    // state machine, and "bit 15 of pointer A" is where the real chip
    // takes it from too -- not bit 20, which is the pointer's own top
    // bit and was minimig's bug before it was anyone else's.
    wire [20:1] acc_next = ptr[2] + mod_words(sign ? modl[1] : modl[2]);
    wire        acc_sign = acc_next[15];

    // What the running pointer moves by: a word along, a word back, and
    // a bitmap row either way. The C modulo is the row, on both axes --
    // line mode uses channel C's modulo for everything, which is one of
    // the oddities worth stating.
    wire [20:1] line_step = (w_fwd ? 20'd1 : 20'd0)
                          - (w_rev ? 20'd1 : 20'd0)
                          + (y_fwd ? mod_words(modl[0]) : 20'd0)
                          - (y_rev ? mod_words(modl[0]) : 20'd0);

    // Line mode's data path. A is BLTADAT -- software puts $8000 there
    // -- shifted down to the pixel's bit position; B is BLTBDAT rotated
    // by BSH with its bottom bit replicated, which is the line's
    // texture pattern; C is the word already in memory.
    wire [15:0] line_a = bshift(adat, 16'd0, ash, 1'b0);
    // Written as a named intermediate rather than a bit select of a
    // function call: yosys will not parse `f(...)[0]`, and `make area`
    // reports an unsynthesisable module as zero cells -- which looks
    // like a very small chip rather than a broken one.
    wire [15:0] line_b_rot = bshift(bdat, bdat, bsh, 1'b0);
    wire [15:0] line_b     = {16{line_b_rot[0]}};

    // ---- and then the fill --------------------------------------------------
    logic       fill_cy;        // the carry out of the previous word

    wire [15:0] fill_in = result;
    wire        fill_ci = first_word ? fci : fill_cy;
    wire [16:0] fchain  = fill_chain(fill_in, fill_ci);

    wire [15:0] filled  = efe ? fchain[15:0]
                        : ife ? (fchain[15:0] | fill_in)
                              : fill_in;

    always_ff @(posedge clk) begin
        if (rst) begin
            state       <= ST_IDLE;
            line_left   <= 16'd0;
            word_left   <= 12'd0;
            dma_req     <= 1'b0;
            dma_wr      <= 1'b0;
            dma_addr    <= '0;
            dma_dout    <= 16'd0;
            busy        <= 1'b0;
            irq         <= 1'b0;
            any_nonzero <= 1'b0;
            a_in <= 16'd0; b_in <= 16'd0; c_in <= 16'd0;
            a_prev <= 16'd0; b_prev <= 16'd0;
            fill_cy <= 1'b0;
            d_pend <= 16'd0; d_pend_addr <= '0; d_pend_v <= 1'b0;
            blit_done <= 1'b0; pad_left <= 2'd0;
            ash <= 4'd0; bsh <= 4'd0;
            for (int i = 0; i < 4; i++) ptr[i] <= '0;
        end else begin
            irq <= 1'b0;

            if (start) begin
                // The STORED height and width, not din: `start` is
                // registered, so by the time it fires the bus has moved
                // on to whatever the CPU wrote next.
                line_left   <= height;
                word_left   <= width;
                busy        <= 1'b1;
                any_nonzero <= 1'b0;
                a_prev      <= 16'd0;
                b_prev      <= 16'd0;
                d_pend_v    <= 1'b0;
                blit_done   <= 1'b0;
                // In line mode the height is the number of PIXELS and
                // the width is ignored -- software writes 2 because the
                // chip wants a width of at least one word, and the
                // blitter never uses it.
                state       <= line ? ST_L1 : rd_first;
                first_lpix  <= 1'b1;
                first_pixel <= 1'b1;
                sign        <= bltcon1[6];
                sign_del    <= bltcon1[6];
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
                            state   <= after_a;
                        end
                    end else begin
                        a_in  <= adat;
                        state <= after_a;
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
                            state   <= after_b;
                        end
                    end else begin
                        b_in  <= bdat;
                        state <= after_b;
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
                            state   <= ST_DSLOT;
                        end
                    end else begin
                        c_in  <= cdat;
                        state <= ST_DSLOT;
                    end
                end

                // THE PIPELINE. Word n's destination write happens in word
                // n+1's cycles, AFTER that word's source reads -- the
                // HRM's "Pipeline Register": A0 B0 C0 - A1 B1 C1 D0 ...
                // That is what lets an ascending blit shift right by up
                // to a word in place: the source word under the
                // destination has been read before the destination is
                // written. Writing D(n) before reading A(n+1), as this
                // did, corrupted overlapping blits.
                ST_DSLOT: begin
                    if (used && d_pend_v) begin
                        dma_wr   <= 1'b1;
                        dma_addr <= d_pend_addr;
                        dma_dout <= d_pend;
                        dma_req  <= 1'b1;
                        if (dma_ack) begin
                            dma_req <= 1'b0;
                            dma_wr  <= 1'b0;
                            state   <= ST_LATCH;
                        end
                    end else if (used) begin
                        // The first word has nothing to write yet: the D
                        // cycle is idle.
                        if (cyc) state <= ST_LATCH;
                    end else begin
                        state <= ST_LATCH;
                    end
                end

                ST_LATCH: begin
                    // This word's result is the pending write, at the
                    // destination pointer as it is now.
                    d_pend      <= filled;
                    d_pend_addr <= ptr[3];
                    d_pend_v    <= used;
                    // BZERO is about what was WRITTEN, so it is the
                    // filled word and not the minterm's output. A fill
                    // can turn an all-zero minterm result into a solid
                    // word.
                    if (filled != 16'd0)
                        any_nonzero <= 1'b1;

                    // The carry crosses into the next word. It does NOT
                    // need clearing at the end of a line: the selector
                    // above takes FCI for the first word of each line and
                    // only looks at this register afterwards, which is
                    // what makes each line fill independently.
                    fill_cy <= fchain[16];

                    // The destination pointer's step and its end-of-line
                    // modulo are applied in ONE assignment, so the later
                    // of two cannot silently win.
                    if (used) begin
                        if (word_left <= 12'd1)
                            ptr[3] <= desc
                                    ? ptr[3] - 20'd1 - mod_words(modl[3])
                                    : ptr[3] + 20'd1 + mod_words(modl[3]);
                        else
                            ptr[3] <= desc ? ptr[3] - 20'd1
                                           : ptr[3] + 20'd1;
                    end

                    // Carry this word into the next one's shift.
                    a_prev <= a_masked;
                    b_prev <= b_cur;

                    // The idle cycles that make up the HRM's count.
                    pad_left <= pad_cycles;

                    if (word_left <= 12'd1) begin
                        // End of a line: add the modulos. BLTxMOD is a
                        // BYTE offset and a pointer is a WORD address, so
                        // the step is mod/2 words, sign extended.
                        if (usea) ptr[2] <= desc ? ptr[2] - mod_words(modl[2])
                                                 : ptr[2] + mod_words(modl[2]);
                        if (useb) ptr[1] <= desc ? ptr[1] - mod_words(modl[1])
                                                 : ptr[1] + mod_words(modl[1]);
                        if (usec) ptr[0] <= desc ? ptr[0] - mod_words(modl[0])
                                                 : ptr[0] + mod_words(modl[0]);
                        // The shift carry is NOT cleared here: the bits
                        // shifted out of a line's last word come in at the
                        // start of the next, for the whole blit (WinUAE,
                        // minimig). Only the start of a blit clears them.
                        if (line_left <= 16'd1) begin
                            blit_done <= 1'b1;
                        end else begin
                            line_left <= line_left - 16'd1;
                            word_left <= width;
                        end
                    end else begin
                        word_left <= word_left - 12'd1;
                    end
                    // NO IDLE CYCLE TO PAD AND ANOTHER WORD TO FETCH: the
                    // first read of the next word is asked for on THIS
                    // edge, not three clocks on (PAD, then the state, then
                    // the request). The memory under the ECS Agnus
                    // answers a cycle on the sixth clock of the eight, so
                    // a request three clocks later misses the next colour
                    // clock and the blitter lost every third slot: an A to
                    // D blit ran at three colour clocks a word against the
                    // chip's two (D only, with its own idle cycle, was
                    // right at two). See `want` below for the rest.
                    if (pad_cycles == 2'd0 && !(word_left <= 12'd1 && line_left <= 16'd1)) begin
                        state    <= rd_first;
                        dma_wr   <= 1'b0;
                        dma_req  <= 1'b1;
                        dma_addr <= usea ? a_next : useb ? b_next : c_next;
                    end else
                        state <= ST_PAD;
                end

                ST_PAD: begin
                    if (pad_left == 2'd0 || (pad_left == 2'd1 && cyc)) begin
                        pad_left <= 2'd0;
                        state    <= blit_done ? ST_FINAL : rd_first;
                    end else if (cyc)
                        pad_left <= pad_left - 2'd1;
                end

                ST_FINAL: begin
                    if (d_pend_v) begin
                        dma_wr   <= 1'b1;
                        dma_addr <= d_pend_addr;
                        dma_dout <= d_pend;
                        dma_req  <= 1'b1;
                    end
                    if (!d_pend_v || dma_ack) begin
                        dma_req   <= 1'b0;
                        dma_wr    <= 1'b0;
                        d_pend_v  <= 1'b0;
                        blit_done <= 1'b0;
                        busy      <= 1'b0;
                        irq       <= 1'b1;
                        state     <= ST_IDLE;
                    end
                end

                // ---- line mode, four cycles a pixel --------------------
                ST_L1: begin
                    // The accumulator. Channel A's pointer is the error
                    // term and one of the two modulos is added to it,
                    // chosen by the sign it had -- which is Bresenham,
                    // with the subtraction folded into the modulo
                    // software put there.
                    ptr[2]   <= ptr[2] + mod_words(sign ? modl[1] : modl[2]);
                    // The sign AFTER the add decides the next pixel;
                    // the one before it decides this pixel's move,
                    // which is why both are kept.
                    sign     <= acc_sign;
                    sign_del <= sign;
                    state    <= ST_L2;
                end

                ST_L2: begin
                    // Read the word the pixel goes in. Channel C is the
                    // source AND the destination in line mode -- a line
                    // is drawn into what is already there.
                    if (usec) begin
                        dma_wr   <= 1'b0;
                        dma_addr <= first_lpix ? ptr[3] : ptr[0];
                        dma_req  <= 1'b1;
                    end
                    if (!usec || dma_ack) begin
                        dma_req <= 1'b0;
                        c_in    <= usec ? dma_din : cdat;
                        state   <= ST_L3;
                    end
                end

                ST_L3: begin
                    // A free cycle. The real chip needs it for the data
                    // to get through the holding registers, and leaving
                    // it out would make this core faster than the chip
                    // in a way that changes the DMA pattern.
                    state <= ST_L4;
                end

                ST_L4: begin
                    // Write it back -- to channel D's pointer for the
                    // first pixel and channel C's afterwards, which is
                    // what the real blitter does and why software sets
                    // both to the same word.
                    if (usec && line_write) begin
                        dma_wr   <= 1'b1;
                        dma_addr <= first_lpix ? ptr[3] : ptr[0];
                        // The MINTERM's output and not the fill stage's:
                        // a line is never filled. The fill enables are
                        // gated by ~line as well, which says the same
                        // thing twice -- deliberately, because EFE and
                        // IFE are SUD and SUL in line mode and most
                        // lines have one of them set.
                        dma_dout <= result;
                        dma_req  <= 1'b1;
                    end
                    if (!(usec && line_write) || dma_ack) begin
                        dma_req <= 1'b0;
                        dma_wr  <= 1'b0;
                        if (result != 16'd0)
                            any_nonzero <= 1'b1;

                        // The moves, all in ONE assignment per
                        // register: a word step when ASH wraps out of
                        // the word, and a bitmap row when the other
                        // axis moves.
                        ptr[0] <= first_lpix
                                ? ptr[3] + line_step
                                : ptr[0] + line_step;

                        ash <= x_fwd ? ash + 4'd1
                             : x_rev ? ash - 4'd1
                                     : ash;
                        // The texture rotates one bit per pixel, so a
                        // dotted line is dotted along its length and
                        // not along the X axis.
                        bsh <= bsh - 4'd1;

                        // One dot mode draws the first pixel of each
                        // horizontal row only, so the row changes when
                        // the other axis moves.
                        first_pixel <= y_fwd | y_rev;
                        first_lpix  <= 1'b0;

                        if (line_left <= 16'd1) begin
                            state <= ST_IDLE;
                            busy  <= 1'b0;
                            irq   <= 1'b1;
                        end else begin
                            line_left <= line_left - 16'd1;
                            state     <= ST_L1;
                        end
                    end
                end

                default: state <= ST_IDLE;

                endcase
            end

            // ---- the CPU's (and the copper's) writes ------------------
            // Last in the block, so a write wins over the blit's own
            // update in the same cycle. BLTCON0/1 load the shifts; the
            // pointers are $048..$056, high word then low word per
            // channel, in the order C, B, A, D.
            if (we) begin
                if (addr == A_BLTCON0[8:1]) ash <= din[15:12];
                if (addr == A_BLTCON1[8:1]) bsh <= din[15:12];
                if (in_ptr) begin
                    if (!ptr_low)
                        ptr[ptr_ch][20:16] <= din[4:0];
                    else
                        ptr[ptr_ch][15:1]  <= din[15:1];
                end
            end
        end
    end

    // ---- WANT: the slots between two bus cycles of a blit -------------------
    //
    // A cycle is requested, granted on a colour clock, and answered some
    // master clocks later by the memory; the next one is requested after
    // that answer. With a memory that answers late in the slot (the DRAM
    // controller under the ECS Agnus does: its data comes back on the last
    // or last but one clock of the eight) the request for the NEXT cycle
    // is not up when the next colour clock arrives, and for that clock the
    // blitter is silent -- which the allocator gives to the CPU, BLTPRI or
    // not. The real blitter asks for a slot on every colour clock of its
    // sequence. `want` says "I am in my sequence and will ask at once", so
    // the allocator can keep that slot from the CPU (agnus_dma.sv).
    // It is NOT set where the sequence itself has an idle cycle -- the
    // first word's D slot, the HRM's padding, line mode's free cycles --
    // which stay the CPU's.
    always_comb begin
        want = 1'b0;
        if (busy && !line) begin
            unique case (state)
                ST_RD_A, ST_RD_B, ST_RD_C: want = 1'b1;
                ST_DSLOT:  want = used ? d_pend_v : 1'b1;
                ST_LATCH:  want = (pad_cycles == 2'd0);
                ST_PAD:    want = (pad_left == 2'd0);
                ST_FINAL:  want = d_pend_v;
                default:   want = 1'b0;
            endcase
        end
    end

    // BZERO: set while every word the blit produced was zero. Software
    // uses it as a collision test -- an AND of two shapes that comes out
    // all zero means they did not touch.
    assign zero = ~any_nonzero;

endmodule

`default_nettype wire
