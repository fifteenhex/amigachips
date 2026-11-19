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
//   $B80000  the identification register, which reads $C0CACAFE. Yes,
//            really; it is how software detects a CD32.
//
// THE I2C PORT is two bits of a register wired to two open-drain lines;
// software bit-bangs the protocol, so the chip's part in it is small and
// is implemented below.
//
// NOT IMPLEMENTED: the CD-ROM interface. It has no public specification
// -- it was reverse engineered from the CD32's own firmware and is not
// documented anywhere this project can cite. Its address range is
// decoded and reads as zero, so software probing it sees a chip with no
// drive attached rather than a hang. See doc/akiko.md.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module akiko #(
    // WHERE THE I2C REGISTER IS. Akiko's two-wire interface to the
    // CD32's NVRAM is at a word address inside its block, and nothing
    // on this machine states which -- so it is a parameter with the
    // commonly cited offset, and the behaviour below is what matters.
    // See doc/akiko.md.
    parameter logic [15:0] I2C_OFFSET = 16'h0030,
    // ...and the direction register is the word above it, $B80032.

    // WHICH BITS CARRY THE TWO WIRES, and these are no longer a guess.
    // The register is a BYTE at $B80030 with SCL in bit 7 and SDA in
    // bit 6, which is what qemu's cd32_akiko.c has from the CD32
    // developer documentation and what UAE has independently. That byte
    // is the HIGH half of the word this core reads -- a 68k byte access
    // to $B80030 takes the top of the long word -- so in the 16-bit
    // cycle they are bits 15 and 14. Still parameters, because the
    // sources are emulators rather than a datasheet.
    parameter int I2C_SCL_BIT = 15,
    parameter int I2C_SDA_BIT = 14
) (
    input  var logic         clk,
    input  var logic         rst,

    input  var logic [23:1]  addr,
    input  var logic         as_n,
    input  var logic         rw,          // 1 = read
    input  var logic [15:0]  din,
    output var logic [15:0]  dout,
    output var logic         dout_oe,
    output var logic         dtack_pull,

    // ---- the NVRAM's two wires ----
    //
    // I2C is a pair of OPEN-DRAIN lines with pull-ups: a device drives
    // a line low or lets it go, and nothing ever drives one high. So
    // these are drive-low enables and not values, and the input is
    // what the line actually is -- which is how a master reads an
    // acknowledgement, and how two masters on one bus notice each
    // other.
    output var logic         sda_pull,    // drive SDA low
    output var logic         scl_pull,    // drive SCL low
    input  var logic         sda_in,      // what SDA actually is
    input  var logic         scl_in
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

    // ---- the NVRAM's two wires -------------------------------------------------
    //
    // The CD32 keeps its settings -- and a game's saves -- in a small
    // serial EEPROM, and Akiko's part in that is two bits of a register
    // wired to the two lines. The protocol is not in the chip: software
    // bit-bangs it, which is why this is a register and not a state
    // machine, and why an implementation can be honest about it without
    // knowing anything about I2C.
    //
    // Writing a ZERO to a bit drives its line low; writing a one lets
    // it go. Reading gives what the lines ACTUALLY are, which is not
    // what was last written: a device holding SDA low during its
    // acknowledgement is the whole point, and a register that read back
    // its own value would make every write appear to succeed.
    // TWO REGISTERS, NOT ONE: the data at $B80030 and the DIRECTION at
    // $B80032, which is the arrangement every other port in the machine
    // has and the one both independent emulator models of this chip
    // implement. A line is driven only where its direction bit says so,
    // and driving a one on an open-drain line is the same as letting go
    // -- so what reaches the wire is `direction AND NOT data`.
    //
    // This core had the data register alone, pulling a line low
    // whenever its bit was written zero. Software that sets the
    // direction first and the data after -- which is what the CD32's
    // NVRAM code does -- then drove both lines low the moment it
    // touched the direction register, because a write anywhere in the
    // longword landed in the one register this had.
    wire sel_i2c     = in_akiko & (addr[15:2] == 14'(I2C_OFFSET >> 2));
    wire sel_i2c_dat = sel_i2c & ~addr[1];
    wire sel_i2c_dir = sel_i2c &  addr[1];

    logic sda_dat, scl_dat;      // what software wants on the line
    logic sda_dir, scl_dir;      // 1 = this chip drives it

    always_ff @(posedge clk) begin
        if (rst) begin
            // Released, which is what an idle I2C bus is: both lines
            // pulled high by the board, and nothing driving.
            sda_dat <= 1'b1;
            scl_dat <= 1'b1;
            sda_dir <= 1'b0;
            scl_dir <= 1'b0;
        end else if (acc && !rw && sel_i2c_dat) begin
            sda_dat <= din[I2C_SDA_BIT];
            scl_dat <= din[I2C_SCL_BIT];
        end else if (acc && !rw && sel_i2c_dir) begin
            sda_dir <= din[I2C_SDA_BIT];
            scl_dir <= din[I2C_SCL_BIT];
        end
    end

    assign sda_pull = sda_dir & ~sda_dat;
    assign scl_pull = scl_dir & ~scl_dat;

    logic [15:0] i2c_word;

    always_comb begin
        i2c_word = 16'h0000;
        if (sel_i2c_dir) begin
            // The direction register reads back what was written: it is
            // a register, not a pin.
            i2c_word[I2C_SDA_BIT] = sda_dir;
            i2c_word[I2C_SCL_BIT] = scl_dir;
        end else begin
            i2c_word[I2C_SDA_BIT] = sda_in;
            i2c_word[I2C_SCL_BIT] = scl_in;
        end
    end

    // ---- the identification register ------------------------------------------
    //
    // $C0CACAFE. It is a joke, and it is also the documented way to
    // detect a CD32 -- software that reads something else decides it is
    // on an A1200 and uses the slow software chunky-to-planar path.
    //
    // THIS VALUE IS THE ROM'S, not a reasonable-looking constant. The
    // CD32's own Kickstart 3.1 settles it at offset $00665E:
    //
    //     43 f9 00 b8 00 02     lea     $B80002,a1
    //     0c 51 ca fe           cmpi.w  #$CAFE,(a1)
    //     66 4a                 bne.s   ...
    //
    // -- it loads the SECOND word of this register and compares it with
    // $CAFE, branching away from the Akiko path if it differs. This
    // core read $C0FFEE00 until that instruction was found, which put
    // $EE00 where the ROM wanted $CAFE: a CD32 that detected itself as
    // an A1200 and never used the chunky-to-planar port it is named
    // for. No testbench here could have caught it -- it asserted the
    // value this project had chosen -- and running the ROM did, in the
    // first minute. See doc/akiko.md.
    localparam logic [31:0] AKIKO_ID = 32'hC0CACAFE;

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
        end else if (acc && rw && sel_i2c) begin
            dout    = i2c_word;
            dout_oe = 1'b1;
        end else if (acc && rw && in_akiko) begin
            // The CD range is decoded and reads as zero, so a probe
            // sees a chip with nothing attached rather than a bus
            // timeout.
            dout    = 16'h0000;
            dout_oe = 1'b1;
        end
    end

    assign dtack_pull = acc & in_akiko;

endmodule

`default_nettype wire
