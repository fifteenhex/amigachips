// picasso4.sv - the Village Tronic Picasso IV as a Zorro III card: the
// board's own logic around a CL-GD5446 (retrochips rtl/gd5446).
//
// WHAT THE BOARD IS. A 32-Mbyte Zorro III AutoConfig board (manufacturer
// 2167 = 0877h, product 24 = 18h: Linux zorro_ids.h, which is the only
// list of Amiga board IDs there is) carrying a CL-GD5446 behind a bridge
// of Village Tronic's own that turns Zorro III cycles into the chip's PCI
// target cycles, a flash ROM with the firmware, and the flicker fixer
// (which this model does not have). No document describes the bridge.
// Its windows are taken from two drivers and one emulator, named in
// doc/picasso4.md register by register: Linux cirrusfb puts the VGA
// registers at +600000h and 4 Mbytes of frame buffer at +1000000h
// (+2000000h on a 64-Mbyte board); the rest -- the bank byte at +0, the
// flash below 400000h, the PCI configuration windows at +400000h, the
// memory-mapped I/O window at +200000h, the second frame buffer alias at
// +800000h, the flicker-fixer bytes at +404h..408h -- is what WinUAE's
// board model answers, and is UNVERIFIED here.
//
// THE LANES. Zorro III data is big-endian: D31-D24 is the byte at the
// lowest address. The chip's PCI lanes are little-endian. The bridge is
// byte-preserving in every window but the PCI configuration windows,
// where the 68k reads a configuration dword as a natural long: there a
// 68k byte at A is PCI byte A ^ 3. Picasso96's CirrusGD5446.chip writes
// `move.w #$0612,$3C4(a0)` -- the index in the high byte -- which is
// what a byte-preserving I/O window gives a 16-bit write; the chip's
// own byte-swapping apertures (bits 23:22 of the frame-buffer offset)
// do the rest for 16- and 32-bit pixels.
//
// THE SLOT, simplified: one synchronous slave port, an access held as
// `z_req` until `z_ack`, with `z_cfg` for the configuration space at
// FF000000h (the backplane's business: the board answers it only while
// it is the unconfigured board with /CFGIN). /SLAVE is `z_slave`, /INT2
// is `int2_pull` (open collector). The real cycle -- /FCS, /DS3-0, the
// multiplexed AD bus, /DTACK -- is Super Buster's side and is not here.
//
// SPDX-License-Identifier: GPL-2.0-only

`default_nettype none

module picasso4 #(
    parameter bit HAS_FLASH = 1'b0      // a flash image is fitted: the autoconfig ROM is valid
) (
    input  var logic        clk,
    input  var logic        rst,

    // the flash holds a firmware image: only then is the diag ROM claimed
    // (er_Type 91h, er_InitDiagVec 0200h). Clear, the board says 81h and
    // vector 0, so Kickstart never copies an empty (all FFh) flash. A host
    // that loads the flash at run time sets this after the load; a board
    // with a programmed flash ties it to HAS_FLASH.
    input  var logic        diag_valid,

    // the Zorro III slot
    input  var logic        cfgin,          // /CFGIN: this board's turn to configure
    output var logic        cfgout,         // /CFGOUT: configured or shut up
    input  var logic        z_req,
    input  var logic        z_cfg,          // the access is in the configuration space
    input  var logic        z_we,
    input  var logic [31:0] z_addr,
    input  var logic [3:0]  z_be,           // z_be[3] = D31-D24 = the byte at the lowest address
    input  var logic [31:0] z_wdata,
    output var logic        z_ack,
    output var logic        z_slave,        // this board answered
    output var logic [31:0] z_rdata,
    output var logic        configured,
    output var logic        shutup,
    output var logic [6:0]  base_hi,        // address bits 31:25 of the board
    output var logic        int2_pull,

    // the chip's display memory (the board's DRAM)
    output var logic        m_req,
    output var logic        m_we,
    output var logic [18:0] m_addr,
    output var logic [7:0]  m_be,
    output var logic [63:0] m_wdata,
    input  var logic        m_ack,
    input  var logic [63:0] m_rdata,

    // the flash ROM, 128 Kbytes by 8, answered the clock after the request
    output var logic        fl_req,
    output var logic        fl_we,
    output var logic [16:0] fl_addr,
    output var logic [7:0]  fl_wdata,
    input  var logic        fl_ack,
    input  var logic [7:0]  fl_rdata,

    // the VGA connector
    output var logic        pix_de,
    output var logic        pix_hs,
    output var logic        pix_vs,
    output var logic        pix_blank,
    output var logic [23:0] pix_rgb,
    output var logic        frame,
    output var logic [15:0] fifo_underruns,
    output var logic [6:0]  vclk_num,
    output var logic [6:0]  vclk_den,
    output var logic        vclk_ps,
    output var logic        vclk_mclk,
    output var logic [5:0]  mclk_div,

    // a host that draws the picture itself (smol68k): hold the display
    // fetch, slow the pixel clock to the programmed rate, and look at the
    // registers (retrochips doc/gd5446.md, "The memory port"). All idle
    // at 0: the board as it was, scanning at one pixel a clock.
    input  var logic         pclk_stall,    // 1: no pixel clock this clock
    input  var logic         scan_hold,
    output var logic [511:0] mir_cr,
    output var logic [255:0] mir_sr,
    output var logic [255:0] mir_ar,
    output var logic [127:0] mir_crv,       // CR50-CR5F (CR51[3]: video capture on)
    output var logic [7:0]   mir_misc,
    output var logic [7:0]   mir_hdr,
    output var logic [7:0]   mir_pixmask,
    output var logic [10:0]  mir_cur_x,
    output var logic [10:0]  mir_cur_y,
    input  var logic [8:0]   mir_pal_a,
    output var logic [17:0]  mir_pal_d,

    // the monitor switch, for a host that chooses what to show: +404h bit 0
    // is the flicker fixer control (1 = the Amiga's video passes through)
    // and the chip's CR51[3] is video capture (set for the pass-through).
    // The card's own picture is selected when either says so, as
    // WinUAE's picassoiv_checkswitch decides (unverified on a board; what
    // Picasso96 writes is 09h/01h to pass through and 00h/00h for the card,
    // and cirrusfb writes only CR51 = 0).
    output var logic [7:0]   mon_flifi,
    output var logic         mon_rtg
);

    // ---- AutoConfig (Zorro III Bus Specification; amigachips doc/zorro.md) --

    localparam logic [7:0]  ER_TYPE    = 8'h80 | 8'h01;  // Zorro III, 32 Mbytes (extended); 10h = diag ROM, at run time
    localparam logic [7:0]  ER_PRODUCT = 8'h18;
    localparam logic [7:0]  ER_FLAGS   = 8'h30;         // Zorro III, extended size table, logical = physical
    localparam logic [15:0] ER_MANUF   = 16'h0877;      // Village Tronic
    localparam logic [31:0] ER_SERIAL  = 32'h0;
    localparam logic [15:0] ER_DIAG    = 16'h0200;      // the ROM loader at +200h of the flash (WinUAE), unverified

    logic diag;
    assign diag = HAS_FLASH && diag_valid;

    function automatic logic [7:0] er_byte(input logic [5:0] reg_i, input logic dv);
        case (reg_i)
            6'h00: er_byte = ER_TYPE | (dv ? 8'h10 : 8'h00);
            6'h01: er_byte = ER_PRODUCT;
            6'h02: er_byte = ER_FLAGS;
            6'h04: er_byte = ER_MANUF[15:8];
            6'h05: er_byte = ER_MANUF[7:0];
            6'h06: er_byte = ER_SERIAL[31:24];
            6'h07: er_byte = ER_SERIAL[23:16];
            6'h08: er_byte = ER_SERIAL[15:8];
            6'h09: er_byte = ER_SERIAL[7:0];
            6'h0A: er_byte = dv ? ER_DIAG[15:8] : 8'h00;
            6'h0B: er_byte = dv ? ER_DIAG[7:0] : 8'h00;
            default: er_byte = 8'h00;
        endcase
    endfunction

    // the configuration space as the OS reads it: logical byte N's high
    // nybble at N*4 (bits 7:4), its low nybble at N*4 + 100h; every byte
    // but er_Type inverted
    function automatic logic [7:0] cfg_read_byte(input logic [6:0] a82, input logic dv);   // address bits 8:2
        logic [5:0] reg_i;
        logic [7:0] b, r;
        reg_i = a82[5:0];
        b = er_byte(reg_i, dv);
        r = a82[6] ? {b[3:0], 4'h0} : {b[7:4], 4'h0};
        cfg_read_byte = (reg_i == 6'h00) ? r : ~r;
    endfunction

    logic [7:0] base_latch;         // ec_BaseAddress's first byte (Zorro II style, bits 23:16)

    assign cfgout = configured | shutup;

    // ---- the chip ---------------------------------------------------------------

    logic        h_req, h_we, h_ack;
    logic [2:0]  h_space;
    logic [24:0] h_addr;
    logic [3:0]  h_be;
    logic [31:0] h_wdata, h_rdata;
    logic        intr_pull, ddc_scl_pull, ddc_sda_pull;
    logic [6:0]  pci_bar0;
    logic [19:0] pci_bar1;
    logic        pci_mem_en, pci_io_en;

    gd5446 #(.VRAM_MB(4), .INTR_PIN(1'b1)) u_gd (
        .clk(clk), .rst(rst), .pclk_en(!pclk_stall),
        .h_req(h_req), .h_space(h_space), .h_addr(h_addr), .h_we(h_we), .h_be(h_be),
        .h_wdata(h_wdata), .h_ack(h_ack), .h_rdata(h_rdata),
        .m_req(m_req), .m_we(m_we), .m_addr(m_addr), .m_be(m_be), .m_wdata(m_wdata),
        .m_ack(m_ack), .m_rdata(m_rdata),
        .pix_de(pix_de), .pix_hs(pix_hs), .pix_vs(pix_vs), .pix_blank(pix_blank),
        .pix_rgb(pix_rgb), .frame(frame), .fifo_underruns(fifo_underruns),
        .vclk_num(vclk_num), .vclk_den(vclk_den), .vclk_ps(vclk_ps), .vclk_mclk(vclk_mclk),
        .mclk_div(mclk_div),
        .intr_pull(intr_pull),
        .ddc_scl_in(1'b1), .ddc_sda_in(1'b1),
        .ddc_scl_pull(ddc_scl_pull), .ddc_sda_pull(ddc_sda_pull),
        .pci_bar0(pci_bar0), .pci_bar1(pci_bar1), .pci_mem_en(pci_mem_en), .pci_io_en(pci_io_en),
        .scan_hold(scan_hold), .mir_cr(mir_cr), .mir_sr(mir_sr), .mir_ar(mir_ar), .mir_crv(mir_crv),
        .mir_misc(mir_misc), .mir_hdr(mir_hdr), .mir_pixmask(mir_pixmask),
        .mir_cur_x(mir_cur_x), .mir_cur_y(mir_cur_y), .mir_pal_a(mir_pal_a), .mir_pal_d(mir_pal_d)
    );

    // the chip's INTR# is the board's /INT2 (unverified: no enable found)
    assign int2_pull = intr_pull;

    // ---- the board's own registers ------------------------------------------------

    logic [7:0] bank;               // +0: bit 1 registers instead of flash, bit 2 the MMIO window, bit 7 flash bank
    logic [7:0] flifi;              // +404h
    logic [1:0] i2c;                // +406h, the two outputs
    logic [7:0] bcfg [0:63];        // +400800h: the bridge's own PCI configuration, stored only

    // ---- decode --------------------------------------------------------------------

    logic        hit_body, hit_cfgspace;
    logic [24:0] off;
    assign off = z_addr[24:0];
    assign hit_body     = configured && !shutup && (z_addr[31:25] == base_hi);
    assign hit_cfgspace = z_cfg && cfgin && !configured && !shutup;

    typedef enum logic [2:0] { K_NONE, K_BANK, K_FLASH, K_REGS, K_BCFG, K_CHIP } kind_t;
    kind_t       kind;
    logic [2:0]  k_space;
    logic [24:0] k_addr;
    logic        k_swap;            // byte-preserving: PCI lane = 3 - Zorro lane
    always_comb begin
        kind    = K_NONE;
        k_space = 3'd0;
        k_addr  = 25'd0;
        k_swap  = 1'b1;
        case (off[24:23])
            2'b00: begin
                if (off[22]) begin
                    // 400000h-7FFFFFh: 600000h on is the PCI I/O space, below it the
                    // PCI configuration windows
                    if (off[21]) begin
                        if (off[20:10] == 11'd0) begin
                            kind = K_CHIP; k_space = 3'd0; k_addr = {15'd0, off[9:0]};
                        end
                    end else if (off[15:6] == 10'h020) begin        // 800h-83Fh
                        kind = K_BCFG;
                    end else if (off[15:6] == 10'h040) begin        // 1000h-103Fh
                        kind = K_CHIP; k_space = 3'd3; k_addr = {19'd0, off[5:0]}; k_swap = 1'b0;
                    end
                end else if (bank[2] && off[21:15] == 7'b1000000) begin
                    // 200000h-207FFFh: the chip's B8000h-BFFFFh (MMIO and the BC000h aperture)
                    kind = K_CHIP; k_space = 3'd4; k_addr = {8'd0, 2'b11, off[14:0]};
                end else if (!bank[1]) begin
                    kind = (off == 25'd0 && z_we) ? K_BANK : K_FLASH;
                end else begin
                    kind = (off[21:0] == 22'd0) ? K_BANK : K_REGS;
                end
            end
            2'b01: begin
                // 800000h-FFFFFFh: the frame buffer again, apertures 0 and 1
                kind = K_CHIP; k_space = 3'd1; k_addr = {2'd0, off[22:0]};
            end
            default: begin
                // 1000000h-1FFFFFFh: the chip's BAR0, 16 Mbytes, the four apertures
                kind = K_CHIP; k_space = 3'd1; k_addr = {1'b0, off[23:0]};
            end
        endcase
    end

    function automatic logic [31:0] bswap(input logic [31:0] v);
        bswap = {v[7:0], v[15:8], v[23:16], v[31:24]};
    endfunction
    function automatic logic [3:0] brev(input logic [3:0] v);
        brev = {v[0], v[1], v[2], v[3]};
    endfunction

    // ---- the access state machine ---------------------------------------------------

    typedef enum logic [2:0] { S_IDLE, S_CHIP, S_FLASH, S_ACK } state_t;
    state_t st;
    logic [1:0]  lane;              // Zorro lane 3..0 being served (flash)
    logic [31:0] rd;
    logic        fl_out;            // a flash request is out and its ack not yet in

    always_ff @(posedge clk) begin
        fl_req <= 1'b0;
        if (rst) begin
            fl_out <= 1'b0;
            st <= S_IDLE;
            z_ack <= 1'b0; z_slave <= 1'b0; z_rdata <= 32'h0;
            configured <= 1'b0; shutup <= 1'b0; base_hi <= 7'd0; base_latch <= 8'h0;
            h_req <= 1'b0; h_we <= 1'b0; h_space <= 3'd0; h_addr <= 25'd0; h_be <= 4'd0; h_wdata <= 32'h0;
            bank <= 8'h00; flifi <= 8'h01; i2c <= 2'b11;
            for (int i = 0; i < 64; i++) bcfg[i] <= 8'h00;
            fl_we <= 1'b0; fl_addr <= 17'd0; fl_wdata <= 8'h00;
            lane <= 2'd0; rd <= 32'h0;
        end else begin
            z_ack <= 1'b0;
            case (st)
            S_IDLE: begin
                if (z_req && !z_ack) begin
                    rd <= 32'hFFFF_FFFF;
                    z_slave <= 1'b0;
                    if (hit_cfgspace) begin
                        // the configuration space, this board's turn
                        z_slave <= 1'b1;
                        if (z_we) begin
                            case (z_addr[7:0])
                                8'h44: begin
                                    // the commit: a word carries bits 31:16, a byte
                                    // bits 31:24 above the 48h latch
                                    if (z_be[3] && z_be[2]) base_hi <= z_wdata[31:25];
                                    else if (z_be[3])       base_hi <= z_wdata[31:25];
                                    else                    base_hi <= {z_wdata[23:17]};
                                    configured <= 1'b1;
                                end
                                8'h48: base_latch <= z_be[3] ? z_wdata[31:24] : z_wdata[23:16];
                                8'h4C: shutup <= 1'b1;
                                default: ;
                            endcase
                        end else begin
                            for (int k = 0; k < 4; k++) begin
                                logic [6:0] ca82;
                                ca82 = 7'((z_addr[11:0] + 12'(3 - k)) >> 2);
                                rd[8*k +: 8] <= cfg_read_byte(ca82, diag);
                            end
                        end
                        st <= S_ACK;
                    end else if (hit_body) begin
                        z_slave <= 1'b1;
                        case (kind)
                        K_BANK: begin
                            if (z_we) begin
                                if (z_be[3]) bank <= z_wdata[31:24];
                            end else rd <= {bank, 24'hFFFFFF};
                            st <= S_ACK;
                        end
                        K_REGS: begin
                            // +404h flicker fixer control, +406h its I2C (lane 1 of
                            // the same long), +408h interrupt status
                            if (z_we) begin
                                if (off[21:2] == 20'h101 && z_be[3]) flifi <= z_wdata[31:24];
                                if (off[21:2] == 20'h101 && z_be[1]) i2c <= z_wdata[9:8];
                            end else begin
                                rd <= 32'h0;
                                case (off[21:2])
                                    20'h101: rd <= {8'h7C, 8'h00, i2c_rd(), 8'h00};
                                    20'h102: rd <= {intr_pull, 7'd0, 24'h0};
                                    default: ;
                                endcase
                            end
                            st <= S_ACK;
                        end
                        K_BCFG: begin
                            // the bridge's own configuration dwords, read as longs (A ^ 3)
                            for (int k = 0; k < 4; k++) begin
                                if (z_we) begin
                                    if (z_be[k]) bcfg[{off[5:2], 2'(3 - k)}] <= z_wdata[8*k +: 8];
                                end
                                rd[8*k +: 8] <= bcfg[{off[5:2], 2'(3 - k)}];
                            end
                            st <= S_ACK;
                        end
                        K_FLASH: begin
                            if (HAS_FLASH) begin
                                lane <= 2'd3;
                                st <= S_FLASH;
                            end else begin
                                st <= S_ACK;                        // no flash: reads FFh
                            end
                        end
                        K_CHIP: begin
                            h_req   <= 1'b1;
                            h_we    <= z_we;
                            h_space <= k_space;
                            h_addr  <= {k_addr[24:2], 2'b00};
                            h_be    <= k_swap ? brev(z_be) : z_be;
                            h_wdata <= k_swap ? bswap(z_wdata) : z_wdata;
                            st      <= S_CHIP;
                        end
                        default: st <= S_ACK;                       // not decoded: reads FFh
                        endcase
                    end else begin
                        st <= S_ACK;                                // not ours: no /SLAVE, FFh
                    end
                end
            end

            S_CHIP: begin
                if (h_ack) begin
                    h_req <= 1'b0;
                    rd    <= k_swap ? bswap(h_rdata) : h_rdata;
                    st    <= S_ACK;
                end
            end

            S_FLASH: begin
                // one byte lane a transaction: byte at A+k is flash[(A+k) >> 1], in
                // the upper 64 Kbytes with bank[7] (WinUAE; unverified)
                // fl_req is a ONE-CLOCK pulse and fl_ack may come many clocks
                // later (host DRAM: zp4.sv), so remember the request is out
                // (fl_out): re-pulsing while waiting left a stale request that
                // fetched with the previous lane's address and whose ack was
                // taken for the next lane's.
                if (!fl_out && !fl_req) begin
                    if (z_be[lane]) begin
                        fl_req   <= 1'b1;
                        fl_out   <= 1'b1;
                        fl_we    <= z_we;
                        fl_addr  <= {bank[7], 16'((off[16:0] + 17'(3 - lane)) >> 1)};
                        fl_wdata <= z_wdata[8*lane +: 8];
                    end else begin
                        if (lane == 2'd0) st <= S_ACK;
                        lane <= lane - 2'd1;
                    end
                end else if (fl_out && fl_ack) begin
                    fl_out <= 1'b0;
                    rd[8*lane +: 8] <= fl_rdata;
                    if (lane == 2'd0) st <= S_ACK;
                    lane <= lane - 2'd1;
                end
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

    // the flicker fixer's I2C loops back: clock out in bit 0 reads in bit
    // 2, data out in bit 1 reads in bit 7 (WinUAE; the real device is a
    // gap)
    function automatic logic [7:0] i2c_rd();
        i2c_rd = {i2c[1], 4'd0, i2c[0], i2c[1:0]};
    endfunction

    assign mon_flifi = flifi;
    assign mon_rtg   = !flifi[0] || !mir_crv[8*1 + 3];

    logic _unused;
    assign _unused = &{1'b0, base_latch, pix_blank, ddc_scl_pull, ddc_sda_pull,
                       pci_bar0, pci_bar1, pci_mem_en, pci_io_en, k_addr[1:0]};

endmodule
