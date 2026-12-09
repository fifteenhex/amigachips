// agnus_fat.sv - Fat Agnus and its ECS successors.
//
// The same Agnus with three things bolted on, which is why this is a
// wrapper rather than a separate chip:
//
//   8370 / 8371  "Fat Agnus"      DIP-84, 512 KB chip RAM
//   8372A        "Fatter Agnus"   ECS, 1 MB chip RAM
//   8375         ECS              2 MB chip RAM, PLCC-120 (A600/A1200)
//
// WHAT WAS BOLTED ON
//
//   1. THE DRAM CONTROLLER. An OCS machine needs external logic to turn
//      Agnus's addresses into /RAS, /CAS and a multiplexed row/column
//      address for the chip RAM. Fat Agnus does it itself, which is
//      most of why the A500 fits on one board.
//   2. CLOCK GENERATION. Fat Agnus takes the 28 MHz crystal and
//      produces the colour clock, the CPU clock and the 7 MHz E-clock
//      feed, so the rest of the machine has no separate clock chain.
//   3. THE CHIP IDENTIFICATION in VPOSR bits 14..8, which is zero on
//      OCS and non-zero from the ECS parts onwards. Software reads it
//      to find out how much chip RAM it may address and whether the
//      ECS display modes exist.
//
// THE CHIP RAM SIZE IS NOT COSMETIC. Agnus generates DMA addresses, so
// the size it believes in decides which addresses wrap: on a 512 KB
// Agnus, address $080000 is $000000 again, and a program that assumes
// 1 MB silently overwrites its own screen. The wrap is implemented here
// rather than left to the memory, because that is where it happens in a
// real machine.
//
// UNVERIFIED: the chip identification values. $00 for OCS is certain --
// software tests for non-zero to detect ECS. The ECS and AGA values
// quoted in various places disagree on the low bits, so CHIP_ID is a
// parameter with the commonly cited defaults rather than a constant.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module agnus_fat #(
    // Chip RAM in 512 KB units: 1 = 8370/8371, 2 = 8372A, 4 = 8375.
    parameter int CHIP_RAM_512K = 1,

    // 0 = OCS (8370/8371), 1 = ECS (8372A/8375): the programmable beam
    // and DIWHIGH. See agnus_ecs.sv, which is those parts.
    parameter int ECS = 0,

    // 0 = six bitplanes, 1 = AGA's eight. See agnus_alice.sv.
    parameter int AGA = 0,

    // VPOSR bits 14..8. Zero on OCS; software tests for non-zero to
    // detect an ECS Agnus. See the note above.
    parameter logic [6:0] CHIP_ID = 7'h00,

    // 1: the memory returns the whole aligned 64-bit block a word is in
    // (mem_din_w), and the words after the first of a wide fetch are
    // answered from it, one a clock. See WIDE MEMORY below. 0 is the
    // chip as it is, a 16-bit DRAM bus.
    parameter int WIDE_MEM = 0,

    // See agnus_ptrdma.sv. Off is the chip.
    parameter bit AUD_LC_AT_ON = 1'b0
) (
    input  var logic         clk,
    input  var logic         rst,
    input  var logic         cck,
    input  var logic         ntsc,
    input  var logic         lace,
    input  var logic         ersy,
    input  var logic         hsy_n,
    input  var logic         vsy_n,

    // The light pen: BPLCON0's LPEN bit and the /LP pin.
    input  var logic         lpen,
    input  var logic         lp_n,


    // ---- the CPU's register accesses ----
    input  var logic         cpu_we,
    input  var logic [8:1]   cpu_addr,
    input  var logic [15:0]  cpu_din,
    output var logic [15:0]  dout,
    output var logic         dout_oe,    // this chip is answering

    // ---- what Agnus writes to the rest of the chipset ----
    output var logic         rga_we,
    output var logic [8:1]   rga_addr,
    output var logic [15:0]  rga_data,

    // ---- chip RAM, through the on-chip DRAM controller ----
    output var logic         ras_n,
    output var logic         cas_n,
    output var logic         dram_we_n,
    output var logic [9:0]   dram_addr,
    input  var logic [15:0]  mem_din,
    output var logic [15:0]  mem_dout,
    // WIDE_MEM only: the four words of the 64-bit block the strobed word
    // is in, lowest address in [63:48], with mem_din's timing.
    input  var logic [63:0]  mem_din_w,

    // ---- Paula's DMA requests ----
    input  var logic         dsk_req,
    input  var logic         dsk_wr,      // 1: a disk read, to memory
    input  var logic [15:0]  dsk_dout,
    input  var logic [3:0]   aud_req,
    input  var logic [3:0]   aud_reload,
    output var logic         dsk_ack,
    output var logic [3:0]   aud_ack,
    output var logic [7:0]   spr_ack,

    input  var logic         cpu_req,
    output var logic         cpu_ack,

    // ---- timing out ----
    output var logic [8:0]   hpos,
    output var logic [10:0]  vpos,
    output var logic         line_start,
    output var logic         diw_active,
    output var logic         hsync,
    output var logic         vsync,
    // Composite sync and BEAMCON0's three polarity bits -- see
    // agnus_beam.sv; the pad layer applies the polarities.
    output var logic         csync,
    output var logic [2:0]   sync_true,
    output var logic         hblank,
    output var logic         vblank,
    output var logic         lof,
    output var logic         lol,
    output var logic         pal_mode,
    output var logic         int_vertb,
    output var logic         int_blit,
    output var logic         diw_line,    // this LINE is a display line
    output var logic         refresh,     // this slot is a DRAM refresh
    output var logic         mem_overrun, // see agnus8367.sv

    // ---- generated clocks ----
    output var logic         clk_cck,     // the colour clock
    output var logic         clk_cpu      // 7 MHz, the CPU's clock
);

    // ---- the Agnus inside ---------------------------------------------------
    logic        mem_req, mem_wr, mem_page, mem_more;
    logic [20:1] mem_addr;
    logic [15:0] agnus_dout;
    logic        mem_ack;
    logic [15:0] mem_rd;            // the word Agnus is given

    agnus8367 #(.ECS(ECS), .AGA(AGA), .AUD_LC_AT_ON(AUD_LC_AT_ON)) u_agnus (
        .clk(clk), .rst(rst), .cck(cck),
        .ntsc(ntsc), .lace(lace),
        .ersy(ersy), .hsy_n(hsy_n), .vsy_n(vsy_n),
        .lpen(lpen), .lp_n(lp_n),
        .cpu_we(cpu_we), .cpu_addr(cpu_addr), .cpu_din(cpu_din),
        .dout(agnus_dout),
        .dout_oe(dout_oe),
        .rga_we(rga_we), .rga_addr(rga_addr), .rga_data(rga_data),
        .mem_req(mem_req), .mem_wr(mem_wr), .mem_addr(mem_addr),
        .mem_page(mem_page),
        .mem_dout(mem_dout), .mem_din(mem_rd), .mem_ack(mem_ack),
        .mem_more(mem_more),
        .dsk_req(dsk_req), .dsk_wr(dsk_wr), .dsk_dout(dsk_dout),
        .aud_req(aud_req), .aud_reload(aud_reload),
        .dsk_ack(dsk_ack), .aud_ack(aud_ack), .spr_ack(spr_ack),
        .cpu_req(cpu_req), .cpu_ack(cpu_ack),
        .hpos(hpos), .vpos(vpos), .line_start(line_start),
        .diw_active(diw_active),
        .hsync(hsync), .vsync(vsync), .csync(csync),
        .sync_true(sync_true), .hblank(hblank), .vblank(vblank),
        .lof(lof), .lol(lol), .pal_mode(pal_mode),
        .diw_line(diw_line), .refresh(refresh),
        .mem_overrun(mem_overrun),
        .int_vertb(int_vertb), .int_blit(int_blit)
    );

    // ---- the chip identification ---------------------------------------------
    //
    // VPOSR is Agnus's register, and the inner Agnus reads zero in bits
    // 14..8 as an OCS part does. The identification is merged in here,
    // which is exactly what the ECS die did to the same register.
    localparam logic [8:0] A_VPOSR = 9'h004;

    wire sel_vposr = ~cpu_we & (cpu_addr == A_VPOSR[8:1]);

    // The identification is part tie-off plus ONE live bit: bit 12 of
    // the word says the chip is in NTSC mode, and on an ECS part that
    // follows BEAMCON0's PAL bit rather than the pin, because software
    // can change it. Bit 12 of the word is bit 4 of this field.
    wire [6:0] ident = CHIP_ID
                     | ((ECS != 0 && !pal_mode) ? 7'b0010000 : 7'b0000000);

    always_comb begin
        dout = agnus_dout;
        if (sel_vposr)
            dout = {agnus_dout[15], ident, agnus_dout[7:0]};
    end

    // ---- the chip RAM wrap ----------------------------------------------------
    //
    // Agnus generates 21-bit word addresses, and the part decides how
    // many of them exist. Anything above the fitted size wraps, which is
    // what happens on a real machine and is why a program written for
    // 1 MB corrupts its own display on a 512 KB Agnus.
    localparam int RAM_WORDS_LOG2 =
        (CHIP_RAM_512K >= 4) ? 20 :      // 2 MB  = 1M words
        (CHIP_RAM_512K >= 2) ? 19 :      // 1 MB
                               18;       // 512 KB
    localparam logic [20:1] RAM_MASK =
        20'((32'h1 << RAM_WORDS_LOG2) - 32'h1);

    wire [20:1] wrapped_addr = mem_addr & RAM_MASK;

    // ---- the DRAM controller --------------------------------------------------
    //
    // The row is the HIGH half of the address and the column the low
    // one, so consecutive accesses share a row -- the same reasoning as
    // Ramsey's, and the reason Agnus can fetch a bitplane line without
    // paying a row time per word.
    // Five states, not four. /RAS falling is what LATCHES the row, so
    // the row has to be stable on the pins across that edge -- asserting
    // /RAS and switching to the column on the same edge gives the DRAM a
    // changing address at the instant it samples, which is a race no
    // real part will tolerate. D_ROW asserts /RAS with the row still
    // presented; only then does D_COL switch the pins.
    typedef enum logic [2:0] {
        D_IDLE,    // latch the address
        D_ROWSET,  // present the row from the latch
        D_ROW,     // /RAS low, row still presented
        D_COL,     // present the column
        D_CAS,     // /CAS low, column still presented
        D_PRE,     // both high again
        D_HELD,    // /CAS high, THE ROW STILL OPEN: page mode
        D_BURST    // WIDE_MEM: the rest of a wide fetch, from the block
    } dstate_t;

    dstate_t dstate;

    // THE ADDRESS IS LATCHED for the whole cycle.
    //
    // It had to be: the bitplane pointer used to advance when Agnus was
    // GRANTED its slot rather than when the DRAM cycle finished, so the
    // address on the wire changed part way through, and a controller
    // reading it live presented the row of one word and the column of
    // the next -- reading a word nobody asked for, once per fetch.
    //
    // A client now advances its pointer when the MEMORY answers, which
    // is the end of the cycle, so the address is stable throughout it
    // and this latch is no longer load-bearing. It stays because it is
    // what makes this controller independent of whether its client
    // holds the address still, which is a contract worth not relying
    // on; the mutation suite records that the mutation removing it can
    // no longer be made to fail, and why.
    logic [20:1] addr_q;

    // Ten bits each covers 1M words -- the 2 MB an 8375 can address --
    // so the two halves together use the whole word address. An earlier
    // split was one bit short and could not reach the top of a 2 MB
    // Agnus at all.
    //
    // BOTH halves come from the latch, so they are certainly the same
    // word. Taking the row from the live address and the column from
    // the latch would be right today and wrong the moment the address
    // changes a cycle earlier.
    wire [9:0] row_half = addr_q[20:11];
    wire [9:0] col_half = addr_q[10:1];

    // ---- PAGE MODE, which is what FMODE's BPAGEM asks for -------------------
    //
    // A DRAM access is a row and then a column. Successive words of one
    // wide bitplane fetch are consecutive addresses, so they are in the
    // SAME ROW -- and a row that is already open does not have to be
    // addressed again. Skipping it is what makes a 64-bit fetch fit in
    // the slot a 16-bit one used to take, which is where AGA's
    // bandwidth comes from.
    //
    // Two conditions, and both are necessary. BPAGEM, because page mode
    // is a mode the programmer chooses -- and it costs something, in
    // that a row held open cannot be refreshed. And THE SAME ROW,
    // because the hardware cannot help: strobing a column against the
    // wrong open row reads the wrong word, silently, and only when a
    // fetch happens to straddle a row boundary. That is the bug this
    // comparison exists to make impossible.
    wire [9:0] next_row  = wrapped_addr[20:11];
    wire       same_row  = (next_row == row_half);

    // AND A DIFFERENT WORD, which is the condition that took a
    // testbench to find. `mem_req` is still asserted for one cycle
    // after the access that satisfied it -- the client drops it the
    // cycle after its acknowledgement -- and the precharge state is
    // exactly one cycle after /CAS. So without this test the
    // controller sees the finished request again and pages a SECOND
    // strobe to the same column: five column strobes for a four-word
    // fetch, one of them spurious.
    //
    // The unpaged path never noticed because it reaches D_IDLE two
    // cycles later, by which time the request has gone. Measured, not
    // reasoned: the testbench counted 4640 column strobes where 3712
    // words were fetched, and the difference was exactly the number of
    // fetches.
    // AND THE ROW IS HELD THROUGH IDLE, not closed in precharge, which
    // is the structure a testbench had to find. `mem_req` is still
    // asserted for one cycle after the access that satisfied it -- the
    // client drops it the cycle after its acknowledgement -- and the
    // precharge state is exactly one cycle after /CAS. A controller
    // that decided there would see the FINISHED request again and page
    // a second strobe to the same column: five strobes for a four-word
    // fetch, one of them spurious. Measured, not reasoned -- 4640
    // column strobes where 3712 words were fetched, the difference
    // being exactly the number of fetches.
    //
    // Deciding one cycle later instead, with the row still open, is
    // both correct and what a real controller does: a row stays open
    // until something wants a different one. D_HELD is that state.
    wire       page_now = mem_page & mem_req & same_row;

    // ---- WIDE MEMORY (WIDE_MEM = 1) ----------------------------------------
    //
    // A 64-bit wide fetch is four words in ONE slot, eight master clocks.
    // On this 16-bit bus even page mode takes four clocks a word, so the
    // fetch overran its slot -- the next grant arrived while the memory
    // was still answering the last (mem_overrun) -- and every wide-fetch
    // display came out wrong. The real chip has DRAM fast enough to page
    // four columns into a slot; a memory that is BLOCK RAM can do better
    // still and hand over the whole 64-bit block a word is in.
    //
    // So with WIDE_MEM the first word of a fetch is a normal cycle (with
    // the row set up in D_IDLE rather than a clock later, which is what
    // makes the arithmetic close), the block is latched as that word is
    // answered, and each further word Agnus asks for (mem_more) is
    // answered on the very next clock from the latch: four words in
    // clocks 4..7 of an eight-clock slot. A burst never wraps: a fetch
    // that runs past the end of its block (a pointer not aligned to the
    // fetch width) carries on with an ordinary cycle, so the words are
    // right whatever the alignment, and only an aligned fetch is fast.
    logic [63:0] w_blk;
    logic [1:0]  w_ix;
    logic        w_on;
    // w_ix is the word being answered in this D_BURST clock.
    assign mem_rd = (WIDE_MEM != 0 && w_on && dstate == D_BURST)
                  ? w_blk[16 * (32'd3 - 32'(w_ix)) +: 16] : mem_din;

    always_ff @(posedge clk) begin
        if (rst) begin
            dstate    <= D_IDLE;
            ras_n     <= 1'b1;
            cas_n     <= 1'b1;
            dram_we_n <= 1'b1;
            dram_addr <= '0;
            addr_q    <= '0;
            mem_ack   <= 1'b0;
            w_on      <= 1'b0;
            w_ix      <= '0;
            w_blk     <= '0;
        end else begin
            mem_ack <= 1'b0;
            unique case (dstate)
            D_IDLE: begin
                ras_n <= 1'b1;
                cas_n <= 1'b1;
                if (mem_req) begin
                    addr_q <= wrapped_addr;
                    if (WIDE_MEM != 0) begin
                        // The row goes on the pins now and /RAS falls a
                        // clock later, which keeps a wide fetch inside
                        // its slot (see WIDE MEMORY).
                        dram_addr <= wrapped_addr[20:11];
                        dstate    <= D_ROW;
                    end else begin
                        dstate <= D_ROWSET;
                    end
                end
            end
            D_ROWSET: begin
                dram_addr <= row_half;
                dstate    <= D_ROW;
            end
            D_ROW: begin
                // /RAS low with the ROW still on the pins.
                ras_n  <= 1'b0;
                dstate <= D_COL;
            end
            D_COL: begin
                dram_addr <= col_half;
                dram_we_n <= ~mem_wr;
                dstate    <= D_CAS;
            end
            D_CAS: begin
                cas_n   <= 1'b0;
                mem_ack <= 1'b1;
                dstate  <= D_PRE;
            end
            D_PRE: begin
                // /CAS always rises here: one column strobe per word,
                // whatever happens to the row.
                cas_n     <= 1'b1;
                dram_we_n <= 1'b1;
                if (WIDE_MEM != 0 && mem_more && addr_q[2:1] != 2'd3) begin
                    // The fetch wants the next word, and it is in the
                    // block that has just been read.
                    w_blk   <= mem_din_w;
                    w_ix    <= addr_q[2:1] + 2'd1;
                    w_on    <= 1'b1;
                    mem_ack <= 1'b1;
                    dstate  <= D_BURST;
                end else if (mem_page) begin
                    // Hold the row and decide next cycle, when the
                    // client's next request is real. /RAS stays LOW.
                    dstate <= D_HELD;
                end else begin
                    ras_n  <= 1'b1;
                    dstate <= D_IDLE;
                end
            end
            D_HELD: begin
                // The row is open and nothing is being strobed. Three
                // ways out:
                if (page_now) begin
                    // Another word in the same row: straight to its
                    // column, which is three states saved out of six.
                    addr_q <= wrapped_addr;
                    dstate <= D_COL;
                end else if (mem_req || !mem_page) begin
                    // A different row, or a client that may not page,
                    // or page mode switched off. Close the row and let
                    // D_IDLE start a full cycle -- which also gives the
                    // array its precharge time, so this costs a cycle
                    // on a row change and is meant to.
                    //
                    // Refresh arrives this way: it is not a paging
                    // client, so it closes any row being held, which is
                    // what stops a row being held open indefinitely.
                    ras_n  <= 1'b1;
                    dstate <= D_IDLE;
                end
            end
            D_BURST: begin
                // A word is being answered from the block this clock.
                // Another if the fetch still wants one; else the row
                // closes and the controller is idle for the next slot.
                if (mem_more && w_ix != 2'd3) begin
                    w_ix    <= w_ix + 2'd1;
                    mem_ack <= 1'b1;
                end else begin
                    // Done -- or the next word is in the NEXT block, in
                    // which case the client is still asking and gets an
                    // ordinary cycle from D_IDLE.
                    w_on   <= 1'b0;
                    ras_n  <= 1'b1;
                    dstate <= D_IDLE;
                end
            end
            endcase
        end
    end

    // ---- clock generation -------------------------------------------------------
    //
    // Fat Agnus divides the 28 MHz crystal down. Here `clk` stands in
    // for that crystal and the two outputs are its divisions: the
    // colour clock at a quarter of it, and the CPU clock at a half. On
    // a real part these are pins, and they are why an A500 has no
    // separate clock chain.
    logic [1:0] clkdiv;

    always_ff @(posedge clk) begin
        if (rst)
            clkdiv <= 2'd0;
        else
            clkdiv <= clkdiv + 2'd1;
    end

    assign clk_cpu = clkdiv[0];
    assign clk_cck = clkdiv[1];

endmodule

`default_nettype wire
