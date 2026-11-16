// akiko.sv - Akiko: the CD32's chunky-to-planar converter.
//
// The CD32 is an A1200 with a CD drive and this chip. Akiko does three
// jobs: it converts chunky pixels to Amiga bitplanes in hardware, it
// runs the CD-ROM drive, and it talks I2C to a serial EEPROM for saved
// games.
//
// THE CHUNKY-TO-PLANAR CONVERTER is the part worth recreating, and the
// reason Akiko exists at all. Every other machine of the era drew into
// a chunky framebuffer -- one byte per pixel, the obvious layout that
// every 3D renderer and every port from a PC wants. The Amiga's display
// hardware reads BITPLANES: eight separate bit arrays, one per bit of
// the colour index. Converting between them is a 32x8 bit transpose,
// and in software on a 68020 it cost more time than the rendering did.
// Akiko does it in registers.
//
//   $B80038  the C2P data port. Write EIGHT longwords -- 32 chunky
//            pixels, one byte each -- then read EIGHT longwords, one
//            per bitplane.
//
// So: output plane p, bit n, is bit p of chunky pixel n. The leftmost
// pixel lands in the MSB, which is the Amiga's bitplane convention.
//
//   $B80000  the identification register, which reads $C0FFEE00. Yes,
//            really; it is how software detects a CD32.
//
// NOT IMPLEMENTED: the CD-ROM interface and the I2C port. Neither has a
// public specification -- the CD side was reverse engineered from the
// CD32's own firmware and is not documented anywhere this project can
// cite. The address ranges are decoded and read as zero, so software
// probing them sees a chip with no drive attached rather than a hang.
// See doc/akiko.md.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module akiko (
    input  var logic         clk,
    input  var logic         rst,

    input  var logic [23:1]  addr,
    input  var logic         as_n,
    input  var logic         rw,          // 1 = read
    input  var logic [15:0]  din,
    output var logic [15:0]  dout,
    output var logic         dout_oe,
    output var logic         dtack_pull
);

    wire acc = ~as_n;
    wire in_akiko = (addr[23:16] == 8'hB8);

    // $B80000: the identification register. A 32-bit value read as two
    // words, so the word address's bit 1 picks the half.
    wire sel_id  = in_akiko & (addr[15:2] == 14'd0);
    // $B80038: the C2P data port.
    wire sel_c2p = in_akiko & (addr[15:2] == 14'(9'h038 >> 2));

    // ---- the chunky-to-planar transpose ------------------------------------
    //
    // 32 pixels of 8 bits each, written as eight longwords. A longword
    // is two bus cycles, so sixteen word writes fill the buffer.
    logic [7:0] pixel [32];
    logic [4:0] wr_idx;    // which pixel pair the next write fills
    logic [2:0] rd_idx;    // which plane the next read returns

    wire wr_c2p = sel_c2p & acc & ~rw;
    wire rd_c2p = sel_c2p & acc &  rw;

    always_ff @(posedge clk) begin
        if (rst) begin
            wr_idx <= 5'd0;
            rd_idx <= 3'd0;
            for (int i = 0; i < 32; i++) pixel[i] <= 8'd0;
        end else begin
            if (wr_c2p) begin
                // A word is two chunky pixels, the first in the high
                // byte -- big-endian, as the 68000 sees memory.
                pixel[{wr_idx[3:0], 1'b0}] <= din[15:8];
                pixel[{wr_idx[3:0], 1'b1}] <= din[7:0];
                wr_idx <= wr_idx + 5'd1;
                rd_idx <= 3'd0;        // a write restarts the read order
            end else if (rd_c2p && addr[1]) begin
                // A plane is a LONGWORD, which the 68000 fetches as two
                // word cycles -- high half first. The plane must advance
                // on the SECOND of them only. Advancing on both reads
                // every other plane and returns the first four twice,
                // which looks like a transpose bug and is not.
                rd_idx <= rd_idx + 3'd1;
            end
        end
    end

    // Plane p of the 32 pixels: bit n is bit p of pixel n, with pixel 0
    // in the MSB.
    function automatic logic [31:0] plane(logic [2:0] p);
        logic [31:0] r;
        begin
            for (int n = 0; n < 32; n++)
                r[31 - n] = pixel[n][p];
            plane = r;
        end
    endfunction

    // Which half of the plane longword this read wants. A longword read
    // is two word cycles: the high word first.
    wire        c2p_half  = addr[1];
    wire [31:0] c2p_long  = plane(rd_idx);
    wire [15:0] c2p_word  = c2p_half ? c2p_long[15:0] : c2p_long[31:16];

    // ---- the identification register ------------------------------------------
    //
    // $C0FFEE00. It is a joke, and it is also the documented way to
    // detect a CD32.
    localparam logic [31:0] AKIKO_ID = 32'hC0FFEE00;

    wire [15:0] id_word = addr[1] ? AKIKO_ID[15:0] : AKIKO_ID[31:16];

    // ---- reads -----------------------------------------------------------------
    always_comb begin
        dout    = 16'h0000;
        dout_oe = 1'b0;

        if (acc && rw && sel_id) begin
            dout    = id_word;
            dout_oe = 1'b1;
        end else if (acc && rw && sel_c2p) begin
            dout    = c2p_word;
            dout_oe = 1'b1;
        end else if (acc && rw && in_akiko) begin
            // The CD and I2C ranges are decoded and read as zero, so a
            // probe sees a chip with nothing attached rather than a
            // bus timeout.
            dout    = 16'h0000;
            dout_oe = 1'b1;
        end
    end

    assign dtack_pull = acc & in_akiko;

endmodule

`default_nettype wire
