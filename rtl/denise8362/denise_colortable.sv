// denise_colortable.sv - the 32 colour registers, HAM and EHB.
//
// The last stage of Denise's pixel pipeline: a 6-bit colour index in,
// 12-bit RGB out. Three modes share those 32 registers.
//
//   COLOR00..COLOR31   $180..$1BE   4 bits each of R, G, B
//
// NORMAL. Index 0..31 selects a register directly. Up to five bitplanes
// address all 32.
//
// EHB -- extra half-brite. With SIX bitplanes and neither HAM nor dual
// playfield, index bit 5 means "the colour in register index[4:0], at
// half brightness". That is how a 6-plane screen gets 64 colours out of
// 32 registers, and it is why so many Amiga pictures have a dark
// duplicate of their palette.
//
// HAM -- hold and modify. With BPLCON0's HOMOD set and six bitplanes,
// index bits 5..4 say what to do with bits 3..0:
//
//   00  set all three components from colour register 0..15
//   01  hold R and G, replace BLUE  with bits 3..0
//   10  hold G and B, replace RED   with bits 3..0
//   11  hold R and B, replace GREEN with bits 3..0
//
// So a HAM pixel can only change one component at a time, carrying the
// other two from the pixel to its left. That is the whole trick: 4096
// colours on screen at the cost of horizontal colour resolution. The
// "hold" register must therefore reset at the start of every LINE, not
// every frame -- otherwise the first pixels of a line inherit the last
// pixels of the one above and the picture smears diagonally.
//
// The colour registers are WRITE-ONLY on OCS Denise. AGA Lisa can read
// them back, and does here when AGA is set and BPLCON2's RDRAM is.
//
// AGA, with the AGA parameter set, makes three changes and they are all
// in this module:
//
//   256 REGISTERS INSTEAD OF 32, reached through the same 32 addresses:
//   BPLCON3's BANK field picks which block of 32 a write lands in. So
//   software writes a bank number and then 32 colours, eight times
//   over.
//
//   24 BITS INSTEAD OF 12. Each component is 8 bits, written in two
//   halves: with LOCT clear the write sets the HIGH nibble of each
//   component AND the low one with the same value, and with LOCT set it
//   sets only the low nibble. That is what makes OCS software work
//   unchanged on AGA: a 4-bit $F becomes $FF rather than $F0, so white
//   is still white and not slightly grey.
//
//   HAM8. With EIGHT bitplanes and HOMOD, the index's top six bits are
//   the value and the bottom two are the code -- the other way up from
//   HAM6, where the code is at the top. A core that kept HAM6's layout
//   would decode an 8-plane HAM picture as noise.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module denise_colortable #(
    // 0 = OCS/ECS: 32 registers of 12 bits. 1 = AGA (Lisa): 256
    // registers of 24 bits, HAM8, and read-back.
    parameter int AGA = 0
) (
    input  var logic        clk,
    input  var logic        rst,

    input  var logic        we,
    input  var logic [8:1]  addr,
    input  var logic [15:0] din,

    input  var logic        pix_en,      // one pulse per pixel
    input  var logic [7:0]  index,       // the pixel's colour index
    input  var logic        spr_sel,     // ...and it is a sprite's
    input  var logic [7:0]  pf_idx,      // the playfield's index under a sprite
    input  var logic        ham,         // BPLCON0 HOMOD, with 6 or 8 planes
    input  var logic        ham8,        // ...and it is the 8-plane kind
    input  var logic        ehb,         // 6 planes, not HAM, not dual pf
    input  var logic        line_start,  // resets the HAM hold register

    // AGA only, from BPLCON3. Ignored when AGA is 0.
    input  var logic [2:0]  bank,        // which block of 32 a write hits
    input  var logic        loct,        // this write is the low nibbles
    // RDRAM (AGA, BPLCON2 bit 8): the registers read back only while it
    // is set, and while it is set writes are ignored -- so a palette can
    // be read without a stray write landing in it (AGA documentation;
    // WinUAE's COLOR_READ and COLOR_WRITE). Lisa answered every read and
    // took every write, and a palette dump that wrote its scratch values
    // with RDRAM set rewrote the colours it was reading.
    input  var logic        rdram,

    output var logic [11:0] rgb,         // 4 bits each: {R, G, B}
    output var logic [23:0] rgb24,       // 8 bits each, which is what
                                         // Lisa's pins carry
    output var logic [15:0] dout,        // AGA reads the registers back
    output var logic        dout_oe      // ...and only AGA answers
);

    localparam logic [8:0] A_COLOR0 = 9'h180;

    // $180 + 2*n, so addr[8:1] == (A_COLOR0 >> 1) + n and the register
    // number is the low five bits.
    wire        sel   = (addr[8:6] == A_COLOR0[8:6]);
    wire [4:0]  regno = addr[5:1];

    localparam int ENTRIES = (AGA != 0) ? 256 : 32;
    localparam int AW      = (AGA != 0) ? 8 : 5;

    // Stored as 24 bits whatever the part: on OCS the 4-bit components
    // are written into both halves of each 8-bit one, which is exactly
    // what AGA does for an OCS-style write -- so there is one table and
    // not two, and `rgb` is its top nibbles.
    logic [23:0] ctable [ENTRIES];

    // The table's own address width, so there are no bits left over to
    // truncate: an 8-bit index into a 32-entry table is a lint warning
    // that would have to be waived, and a waiver for "I know this is
    // too wide" is how an off-by-a-bank bug gets in.
    wire [AW-1:0] wr_adr = (AGA != 0) ? AW'({bank, regno}) : AW'(regno);

    // The write. With LOCT clear both nibbles of each component take
    // the written value; with LOCT set only the low nibble does.
    wire [23:0] wide = {din[11:8], din[11:8],
                        din[7:4],  din[7:4],
                        din[3:0],  din[3:0]};

    always_ff @(posedge clk) begin
        if (rst) begin
            for (int i = 0; i < ENTRIES; i++)
                ctable[i] <= 24'h000000;
        end else if (we && sel && !((AGA != 0) && rdram)) begin
            if ((AGA != 0) && loct) begin
                ctable[wr_adr][19:16] <= din[11:8];
                ctable[wr_adr][11:8]  <= din[7:4];
                ctable[wr_adr][3:0]   <= din[3:0];
            end else begin
                ctable[wr_adr] <= wide;
            end
        end
    end

    // AGA can read them back, which is how a screen-grabber or a
    // palette-saving tool works at all. The value returned is the half
    // LOCT selects -- the same split the write uses.
    wire [23:0] rd_entry = ctable[wr_adr];

    always_comb begin
        if ((AGA != 0) && ~we && sel && rdram)
            dout = loct
                 ? {4'h0, rd_entry[19:16], rd_entry[11:8], rd_entry[3:0]}
                 : {4'h0, rd_entry[23:20], rd_entry[15:12], rd_entry[7:4]};
        else
            dout = 16'h0000;
    end

    // Only on AGA, and only on a read: an OCS or ECS part has no
    // read-back path at all, so it must leave the bus alone over the
    // whole colour register range -- 32 addresses that software does
    // read, hoping for a floating bus and getting whatever Agnus or
    // Paula put there.
    assign dout_oe = (AGA != 0) & ~we & sel & rdram;

    // ---- the HAM hold register --------------------------------------------
    logic [23:0] hold;

    // One lookup serves both paths. A HAM "set" pixel is code 00, which
    // means index[5:4] == 00 and therefore index[4] == 0, so the 5-bit
    // index and the 4-bit HAM palette index are the SAME VALUE there. A
    // separate 4-bit lookup would be unreachable logic -- and was,
    // until a mutation run showed no test could tell the two apart.
    //
    // On AGA the index is eight bits and reaches all 256 registers; in
    // HAM8 the palette part of it is the top six bits, which select
    // from the FIRST 64 registers.
    //
    // EXTRA HALF-BRITE IS A SIX-PLANE MODE WITH A FIVE-BIT PALETTE.
    // Index bit 5 says "half brightness"; it is not part of the
    // register number, and on AGA -- where the index is eight bits
    // and reaches all 256 registers -- it has to be masked off or the
    // lookup lands 32 registers further up. On OCS the table is 32
    // entries and the mask happens by itself, which is why no test
    // here could see this: the only build with 256 registers is the
    // one inside Lisa.
    // HAM AND EHB ARE THE PLAYFIELD'S: they are decoded from the
    // playfield's index (pf_idx), and a sprite's colour is a plain lookup
    // of its own index. Decoding the winning index instead turned a
    // pointer over a HAM picture into a HAM modify -- the wrong colour,
    // and the hold register smearing it along the line -- and halved AGA
    // sprite colours above 31 in EHB.
    // The index HAM and EHB decode: the winner's, unless a sprite won,
    // and then the playfield's underneath it. (A user with no sprites --
    // the QEMU bridge -- drives `index` alone and gets what it always did.)
    wire [7:0] dix = spr_sel ? pf_idx : index;
    wire [AW-1:0] rd_adr = (AGA != 0)
                         ? (ham8 ? AW'({2'b00, dix[7:2]})
                                 : (ehb ? AW'({3'b000, dix[4:0]})
                                        : AW'(dix)))
                         : AW'(dix[4:0]);
    wire [AW-1:0] sp_adr = (AGA != 0) ? AW'(index) : AW'(index[4:0]);

    wire [23:0] base = ctable[rd_adr];

    logic [23:0] next;

    always_comb begin
        if (ham && ham8 && (AGA != 0)) begin
            // HAM8: the code is at the BOTTOM and the value is the top
            // six bits, which replace the top six of one component.
            unique case (dix[1:0])
                2'b00: next = base;
                // Six bits replace the TOP six of one component and
                // the bottom two are held with the rest -- so a HAM8
                // picture's components creep rather than jumping, which
                // is why HAM8 looks as good as it does.
                2'b01: next = {hold[23:8],  dix[7:2], hold[1:0]};   // blue
                2'b10: next = {dix[7:2],  hold[17:0]};              // red
                2'b11: next = {hold[23:16], dix[7:2], hold[9:0]};   // green
            endcase
        end else if (ham) begin
            // HAM6, as on every earlier part: the code is at the top
            // and the four value bits go into both halves of the
            // component, which is what keeps an OCS HAM picture looking
            // the same on AGA.
            unique case (dix[5:4])
                2'b00: next = base;    // see the note above
                2'b01: next = {hold[23:8], dix[3:0], dix[3:0]};
                2'b10: next = {dix[3:0], dix[3:0], hold[15:0]};
                2'b11: next = {hold[23:16], dix[3:0], dix[3:0],
                               hold[7:0]};
            endcase
        end else if (ehb && dix[5]) begin
            // Half brightness: each component shifted down one.
            next = {1'b0, base[23:17], 1'b0, base[15:9], 1'b0, base[7:1]};
        end else begin
            next = base;
        end
    end

    always_ff @(posedge clk) begin
        if (rst)
            hold <= 24'h000000;
        else if (line_start)
            // Reset per LINE. Carrying the hold across a line boundary
            // smears the picture diagonally.
            hold <= 24'h000000;
        else if (pix_en)
            hold <= next;
    end

    // The twelve-bit output is the top nibble of each component, which
    // is what an OCS or ECS part has on its pins -- and is exactly the
    // value an OCS-style write put there.
    wire [23:0] shown = spr_sel ? ctable[sp_adr] : next;
    assign rgb   = {shown[23:20], shown[15:12], shown[7:4]};
    assign rgb24 = shown;

endmodule

`default_nettype wire
