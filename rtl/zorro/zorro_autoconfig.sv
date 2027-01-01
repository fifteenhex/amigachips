// zorro_autoconfig.sv - a Zorro II or Zorro III card's AutoConfig
// registers (the "PIC" of the Zorro III Bus Specification, chapter 8):
// the read-only ExpansionRom, the base address registers, the shut-up
// register and /CFGOUT.
//
// Shared by the cards in rtl/zorro (zvirtio, a2065, a4091). The card
// gives it the cycle on the slot port its core uses (z_req held until
// the card's own z_ack, z_addr the longword address, z_be[3] the byte at
// the lowest address) and asks two things: is this cycle the
// configuration space and mine (cfg_hit), and what do I answer (cfg_rd,
// all four lanes). The card ends the cycle itself, so this module has no
// handshake of its own: a write lands on the one clock the card says it
// takes the cycle (`take`), so a write held across several clocks is
// written once.
//
// FROM THE SPECIFICATION (zorro3.pdf section 8.1, 8.2), and nothing else:
//
//   * Every register is logically 8 bits, as two nybbles. Zorro II: the
//     high nybble at $E8_0000 + R, the low at + R + 2, on D15-D12.
//     Zorro III: the high nybble at $FF00_0000 + R, the low at + R +
//     $100, on D31-D28. So in either bus the nybble is the top four bits
//     of the byte AT that address, and that is what this module drives
//     on whichever lane carries the byte; the other four bits read 0
//     (logically -- so 1 after the inversion, as an undriven line).
//   * All read registers but 00 (er_Type) are physically complemented.
//   * The base address: Zorro II, register 48 takes A23-A16 as a byte
//     and WRITING 48 CONFIGURES (4A, written before it, is the same
//     A19-A16 as a nybble, for nybble-wide registers). Zorro III, register 48 takes A23-A16 as a byte, and 44
//     takes A31-A24 as a byte or A31-A16 as a word; WRITING 44
//     CONFIGURES.
//   * Anything written to 4C shuts the board up until the next reset.
//   * Configuring or shutting up asserts /CFGOUT, which is the next
//     board's /CFGIN.
//   * The configuration space is answered only while this board's
//     /CFGIN is asserted and it is neither configured nor shut up.
//
// SPDX-License-Identifier: GPL-2.0-only

`default_nettype none

module zorro_autoconfig #(
    parameter bit          ZORRO3     = 1'b1,
    parameter logic [7:0]  ER_TYPE    = 8'h81,
    parameter logic [7:0]  ER_PRODUCT = 8'h00,
    parameter logic [7:0]  ER_FLAGS   = 8'h10,
    parameter logic [15:0] ER_MANUF   = 16'h0000,
    parameter logic [31:0] ER_SERIAL  = 32'h0,
    parameter bit          SERIAL_DYN = 1'b0,     // the serial number is the `serial_dyn` input, not ER_SERIAL
    parameter logic [15:0] ER_DIAG    = 16'h0000
) (
    input  var logic        clk,
    input  var logic        rst,
    input  var logic        cfgin,          // /CFGIN, as a level: this board's turn
    input  var logic [31:0] serial_dyn,     // the serial number when SERIAL_DYN (ignored otherwise)
    output var logic        cfgout,         // /CFGOUT, as a level: the next board's turn

    input  var logic        z_req,
    input  var logic        take,           // the card starts this access now (one clock)
    input  var logic        z_we,
    input  var logic [31:0] z_addr,
    input  var logic [3:0]  z_be,
    input  var logic [31:0] z_wdata,

    output var logic        cfg_hit,        // the configuration space, this board's turn
    output var logic [31:0] cfg_rd,         // what it reads, every lane
    output var logic        configured,
    output var logic        shutup,
    output var logic [15:0] base            // address bits 31:16 (Zorro II: 23:16 in [7:0])
);
    wire [31:0] ser = SERIAL_DYN ? serial_dyn : ER_SERIAL;

    function automatic logic [7:0] er_byte(input logic [5:0] r, input logic [31:0] sn);
        case (r)
            6'h00: er_byte = ER_TYPE;
            6'h01: er_byte = ER_PRODUCT;
            6'h02: er_byte = ER_FLAGS;
            6'h04: er_byte = ER_MANUF[15:8];
            6'h05: er_byte = ER_MANUF[7:0];
            6'h06: er_byte = sn[31:24];
            6'h07: er_byte = sn[23:16];
            6'h08: er_byte = sn[15:8];
            6'h09: er_byte = sn[7:0];
            6'h0A: er_byte = ER_DIAG[15:8];
            6'h0B: er_byte = ER_DIAG[7:0];
            default: er_byte = 8'h00;
        endcase
    endfunction

    // the byte at configuration offset `a` (address bits 8:0) as the bus
    // carries it: the register's nybble in bits 7:4, complemented but for
    // register 00
    function automatic logic [7:0] cfg_byte(input logic [8:1] a, input logic [31:0] sn);
        logic [5:0] r;
        logic       lo;
        logic [7:0] b, v;
        r  = a[7:2];
        lo = ZORRO3 ? a[8] : a[1];
        b  = er_byte(r, sn);
        v  = lo ? {b[3:0], 4'h0} : {b[7:4], 4'h0};
        if (!ZORRO3 && a[8]) v = 8'h00;           // Zorro II registers end at $7F
        cfg_byte = (r == 6'h00 && !(!ZORRO3 && a[8])) ? v : ~v;
    endfunction

    wire in_space = ZORRO3 ? (z_addr[31:16] == 16'hFF00)
                           : (z_addr[31:16] == 16'h00E8);
    assign cfg_hit = z_req && in_space && cfgin && !configured && !shutup;

    always_comb
        for (int k = 0; k < 4; k++)
            cfg_rd[8*k +: 8] = cfg_byte({z_addr[8:2], 1'((3 - k) >> 1)}, ser);

    assign cfgout = configured | shutup;

    // the byte the bus carries at configuration offset `off` in a write
    // (offset even; the byte at the lowest address is lane 3)
    function automatic logic [7:0] wbyte(input logic [1:0] o);
        wbyte = z_wdata[8 * (3 - int'(o)) +: 8];
    endfunction
    function automatic logic wlane(input logic [1:0] o);
        wlane = z_be[3 - int'(o)];
    endfunction

    logic [7:0] lat_hi;         // Zorro III register 48: A23-A16, until 44 is written

    always_ff @(posedge clk) begin
        if (rst) begin
            configured <= 1'b0;
            shutup     <= 1'b0;
            base       <= 16'h0;
            lat_hi     <= 8'h0;
        end else if (cfg_hit && z_we && take) begin
            // the register is the one at the longword's lowest written byte
            for (int k = 3; k >= 0; k--) begin
                automatic logic [1:0] o  = 2'(3 - k);
                automatic logic [7:0] ra = {z_addr[7:2], o};
                if (wlane(o)) begin
                    if (ZORRO3) begin
                        if (!z_addr[8] && ra == 8'h44) begin
                            // a word carries A31-A16, a byte A31-A24 above 48's latch
                            if (o == 2'd0 && wlane(2'd1))
                                base <= {wbyte(2'd0), wbyte(2'd1)};
                            else
                                base <= {wbyte(o), lat_hi};
                            configured <= 1'b1;
                        end
                        if (!z_addr[8] && ra == 8'h48) lat_hi <= wbyte(o);
                    end else begin
                        // Zorro II: 48 takes A23-A16 as a byte and configures. (4A,
                        // the nybble-wide copy of A19-A16, is written first by the
                        // OS and carries nothing the byte does not.)
                        if (ra == 8'h48) begin
                            base <= {8'h00, wbyte(o)};
                            configured <= 1'b1;
                        end
                    end
                    if (!z_addr[8] && ra == 8'h4C) shutup <= 1'b1;
                end
            end
        end
    end
endmodule

`default_nettype wire
