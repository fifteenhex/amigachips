// zvirtio.sv - virtio-mmio as a Zorro III card: a 64-Kbyte AutoConfig
// I/O board whose first 4 Kbytes are eight virtio-mmio transports and
// whose interrupt is /INT2 (or /INT6).
//
// WHAT IT IS FOR. smol68k's Amiga builds used to put four virtio-mmio
// transports at a fixed address outside the Amiga's map, which Linux
// could only be told about on its 256-byte command line. As a Zorro card
// they are found the way an Amiga finds everything else: expansion.library
// (or a bootloader acting for it) configures the board, the kernel gets
// it in its ConfigDev list, and a Zorro driver matching the IDs below
// registers the transports as virtio-mmio platform devices. There is no
// such board in the real world; doc/zvirtio.md says what is invented.
//
// THE BOARD, all of it (doc/zvirtio.md):
//
//   $0000-$0FFF  transport n at $200 n, n = 0..7, virtio-mmio version 2,
//                LITTLE-endian registers, carried byte for byte: the
//                byte at board offset A is the transport's byte A, on the
//                lane the Zorro III bus gives address A (D31-D24 for the
//                lowest), so a 68k long read sees the register
//                byte-reversed and Linux's readl() swaps it back -- the
//                same contract as QEMU's virtio-mmio on a big-endian
//                machine and as macchips' NuBus virtio card
//   $1000        ID, 'ZVIO' (5A56494Fh), big-endian, read only
//   $1004        the number of transports fitted (N_DEV), read only
//   $1008        bit 0: the transports' interrupt, live; read only
//   the rest     reads 0, writes ignored
//
// The transports themselves are not in this module: the board offers
// them on the t_* port (one access at a time, held until t_ack, lanes
// as on the bus) and takes their interrupt as `irq`. zvirtio_card.sv is
// the board with fpgaslop's transports in it.
//
// AUTOCONFIG: Zorro III, 64 Kbytes, an I/O board that can be shut up, no
// ROM. Manufacturer 07DBh, product 56h. 07DBh is "Hacker Test Board"
// in Linux's zorro_ids.h -- the number the Amiga community has always
// used for boards nobody assigned an ID to -- and 56h ('V') is not
// listed under it. INVENTED, not assigned; doc/zvirtio.md.
//
// THE SLOT, as picasso4.sv takes it: one synchronous slave port, the
// access held as z_req until z_ack, z_be[3] the byte at the lowest
// address; z_slave says this board answered. The backplane's own cycle
// (/FCS, /DSn, /DTACK) is not here.
//
// SPDX-License-Identifier: GPL-2.0-only

`default_nettype none

module zvirtio #(
    parameter int unsigned N_DEV = 4,       // transports fitted, 1..8
    parameter bit          INT6  = 1'b0     // the interrupt on /INT6 instead of /INT2
) (
    input  var logic        clk,
    input  var logic        rst,

    // the Zorro III slot
    input  var logic        cfgin,
    output var logic        cfgout,
    input  var logic        z_req,
    input  var logic        z_we,
    input  var logic [31:0] z_addr,
    input  var logic [3:0]  z_be,
    input  var logic [31:0] z_wdata,
    output var logic        z_ack,
    output var logic        z_slave,
    output var logic [31:0] z_rdata,
    output var logic        configured,
    output var logic [15:0] base,           // A31-A16 of the board, valid once configured
    output var logic        int2_pull,
    output var logic        int6_pull,

    // the transports
    output var logic        t_req,
    output var logic        t_we,
    output var logic [11:0] t_addr,         // the longword's offset in the 4 Kbytes
    output var logic [3:0]  t_be,
    output var logic [31:0] t_wdata,
    input  var logic        t_ack,
    input  var logic [31:0] t_rdata,
    input  var logic        irq
);
    localparam logic [31:0] ID = 32'h5A56_494F;        // 'ZVIO'

    typedef enum logic [1:0] { S_IDLE, S_T, S_ACK } state_t;
    state_t st;
    logic [31:0] rd;
    logic        cfg_hit, shutup;
    logic        take;
    assign take = (st == S_IDLE) && z_req && !z_ack;
    logic [31:0] cfg_rd;

    zorro_autoconfig #(
        .ZORRO3(1'b1),
        .ER_TYPE(8'h81),            // Zorro III, 64 Kbytes, no ROM, not memory
        .ER_PRODUCT(8'h56),
        .ER_FLAGS(8'h10),           // I/O board, can be shut up, unextended size, bit 4 set (Zorro III)
        .ER_MANUF(16'h07DB)
    ) u_ac (
        .clk(clk), .rst(rst), .cfgin(cfgin), .cfgout(cfgout), .serial_dyn(32'h0),
        .z_req(z_req), .take(take), .z_we(z_we), .z_addr(z_addr), .z_be(z_be),
        .z_wdata(z_wdata),
        .cfg_hit(cfg_hit), .cfg_rd(cfg_rd), .configured(configured), .shutup(shutup),
        .base(base)
    );

    wire hit_body = z_req && configured && !shutup && z_addr[31:16] == base;
    wire [15:2] off = z_addr[15:2];


    always_ff @(posedge clk) begin
        if (rst) begin
            st <= S_IDLE;
            z_ack <= 1'b0; z_slave <= 1'b0; z_rdata <= 32'h0;
            t_req <= 1'b0; t_we <= 1'b0; t_addr <= 12'h0; t_be <= 4'h0; t_wdata <= 32'h0;
            rd <= 32'h0;
        end else begin
            z_ack <= 1'b0;
            case (st)
            S_IDLE: if (z_req && !z_ack) begin
                z_slave <= 1'b0;
                rd      <= 32'hFFFF_FFFF;       // not ours: the undriven bus
                st      <= S_ACK;
                if (cfg_hit) begin
                    z_slave <= 1'b1;
                    rd      <= cfg_rd;
                end else if (hit_body) begin
                    z_slave <= 1'b1;
                    rd      <= 32'h0;
                    if (off[15:12] == 4'h0) begin
                        if (off[11:9] < 3'(N_DEV) || N_DEV >= 8) begin
                            t_req   <= 1'b1;
                            t_we    <= z_we;
                            t_addr  <= {off[11:2], 2'b00};
                            t_be    <= z_be;
                            t_wdata <= z_wdata;
                            st      <= S_T;
                        end
                        // a transport not fitted reads 0: MagicValue 0, which
                        // virtio-mmio takes as "no device"
                    end else if (off[15:4] == 12'h100 && !z_we) begin
                        case (off[3:2])
                            2'd0: rd <= ID;
                            2'd1: rd <= 32'(N_DEV);
                            2'd2: rd <= {31'd0, irq};
                            default: rd <= 32'h0;
                        endcase
                    end
                end
            end
            S_T: if (t_ack) begin
                t_req <= 1'b0;
                rd    <= t_rdata;
                st    <= S_ACK;
            end
            S_ACK: begin
                z_ack   <= 1'b1;
                z_rdata <= rd;
                st      <= S_IDLE;
            end
            default: st <= S_IDLE;
            endcase
        end
    end

    wire live = configured && !shutup && irq;
    assign int2_pull = live && !INT6;
    assign int6_pull = live && INT6;
endmodule

`default_nettype wire
