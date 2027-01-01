// a4091.sv - the Commodore A4091 SCSI card: a Zorro III AutoConfig board
// with an NCR 53C710 (retrochips rtl/ncr53c710, the core) that masters the
// bus, its boot ROM, its DIP switches and its SCSI connector.
//
// WHAT THE BOARD IS, from the two drivers that say (Linux
// drivers/scsi/zorro7xx.c, and the open-source ReA4091 firmware's a4091.h
// and rom.S) and nothing else; doc/a4091.md marks what is UNVERIFIED:
//
//   * A 16-Mbyte Zorro III board, manufacturer 0202h, product 54h. ITS
//     AUTOCONFIG IS THE ROM: on the A4091 the configuration space reads
//     the boot EPROM's first 128 bytes, the high nybbles in bytes 0-3Fh
//     and the low ones in 40h-7Fh, each on D31-D28 at four times its
//     index -- which is where a Zorro III configuration space has them
//     (rom.S, "the AUTOCONFIG ROM information is encoded in nibbles across
//     two 128 byte arrays"). So er_Type, the IDs, the serial number and
//     the diagnostic vector are whatever ROM is fitted; this module only
//     takes the base address and the shut-up.
//   * +000000h the ROM, an 8-bit EPROM read as NYBBLES: byte n is at +4n,
//     its high nybble on D31-D28 and its low nybble on D15-D12 (rom.S:
//     "$80 in the ROM maps to $200 in the system"; reloc.S's RomFetch
//     reads the byte at +4n for the high nybble and the one at +4n+2 for
//     the low; the A4092's flash tool packs a byte the same way). The
//     other bits read 1, an undriven bus (UNVERIFIED). A 64-Kbyte EPROM
//     fills 256 Kbytes and repeats up to +7FFFFFh (UNVERIFIED).
//   * +800000h the 53C710's registers (zorro7xx.c's offset; a4091.h's
//     A4091_OFFSET_REGISTERS), big-endian (BIG_LIT/ high, as the A4000T's),
//     64 bytes repeated to +83FFFFh (UNVERIFIED).
//   * +880003h a byte for quick interrupts (A4091_OFFSET_QUICKINT): stored
//     and read back, nothing else (UNVERIFIED; the firmware leaves quick
//     interrupts off unless built with them).
//   * +8C0003h the DIP switches, one byte on D7-D0
//     (A4091_OFFSET_SWITCHES): host ID in 2-0, then bus mode, spin-up,
//     synchronous, termination, LUNs (bootmenu.c's labels).
//   * the chip's IRQ/ on /INT2 (zorro7xx.c takes IRQ_AMIGA_PORTS; a4091.h
//     A4091_IRQ 3, exec's PORTS).
//   * SCLK 50 MHz (both drivers), BCLK the board's 25 MHz (UNVERIFIED).
//
// AS A BUS MASTER the chip fetches SCRIPTS and moves data across the
// whole Zorro III address space. That is the m_* port: a held request
// with the address, the byte lanes and the data on the bus's lanes
// (D31-D24 the lowest address), answered by m_ack or m_err; a cycle to
// the chip's own register window never leaves the board (MSELF). How a
// master port becomes a Zorro III bus cycle (/BRn, /BGn, /FCS ...) is
// Super Buster's protocol and the machine's business, not the board's.
//
// THE SLOT is the same synchronous port as the other cards'. The ROM is a
// port too (rom_*: an address, the byte ROM_LAT clocks after), so the board
// does not carry any particular firmware: what is in it is the machine's
// choice, and the ReA4091 firmware is BSD-licensed and not this repo's.
//
// SPDX-License-Identifier: GPL-2.0-or-later

`default_nettype none

module a4091 #(
    parameter int unsigned CLK_HZ    = 83_333_333,
    parameter int unsigned SCLK_HZ   = 50_000_000,
    parameter int unsigned BCLK_HZ   = 25_000_000,
    parameter int unsigned STO_TICKS = 6_250_000,
    // clocks from rom_addr to its byte: 1 for a ROM that answers the clock
    // after, 2 for a block RAM behind a registered address
    parameter int unsigned ROM_LAT   = 2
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
    output var logic [7:0]  base,           // A31-A24 of the board
    output var logic        int2_pull,

    // the chip as a bus master
    output var logic        m_req,
    output var logic        m_we,
    output var logic [31:0] m_addr,         // the longword
    output var logic [3:0]  m_be,           // [3] the byte at the lowest address
    output var logic [31:0] m_wdata,
    input  var logic        m_ack,
    input  var logic        m_err,
    input  var logic [31:0] m_rdata,

    // the boot ROM: rom_rdata is the byte at rom_addr, ROM_LAT clocks after
    output var logic [15:0] rom_addr,
    input  var logic [7:0]  rom_rdata,

    input  var logic [7:0]  switches,       // a closed switch reads 0

    // the SCSI connector: the lines as they stand, and what the chip
    // pulls (DB7..0, DBP, BSY, SEL, ATN, REQ, ACK, C/D, I/O, MSG, RST)
    input  var logic [17:0] scsi_line_n,
    output var logic [17:0] scsi_pull,

    // for a testbench: master transfers, and those that were the chip's own
    output var logic [31:0] n_dma,
    output var logic [15:0] n_self
);
    // ---- SCLK and BCLK as enables ---------------------------------------------
    logic [31:0] sacc, bacc;
    logic        sclk_en, bclk_en;
    always_ff @(posedge clk)
        if (rst) begin
            sacc <= '0; bacc <= '0; sclk_en <= 1'b0; bclk_en <= 1'b0;
        end else begin
            if (sacc + SCLK_HZ >= CLK_HZ) begin sacc <= sacc + SCLK_HZ - CLK_HZ; sclk_en <= 1'b1; end
            else                          begin sacc <= sacc + SCLK_HZ;          sclk_en <= 1'b0; end
            if (bacc + BCLK_HZ >= CLK_HZ) begin bacc <= bacc + BCLK_HZ - CLK_HZ; bclk_en <= 1'b1; end
            else                          begin bacc <= bacc + BCLK_HZ;          bclk_en <= 1'b0; end
        end

    // ---- AutoConfig: the ROM reads, this takes the writes ----------------------
    logic        cfg_hit, shutup, take;
    logic [15:0] ac_base;
    zorro_autoconfig #(.ZORRO3(1'b1)) u_ac (
        .clk(clk), .rst(rst), .cfgin(cfgin), .cfgout(cfgout), .serial_dyn(32'h0),
        .z_req(z_req), .take(take), .z_we(z_we), .z_addr(z_addr), .z_be(z_be),
        .z_wdata(z_wdata),
        .cfg_hit(cfg_hit), .cfg_rd(), .configured(configured), .shutup(shutup),
        .base(ac_base)
    );
    assign base = ac_base[15:8];

    // ---- the chip ----------------------------------------------------------------
    logic        r_cs;
    logic [31:0] r_dout;
    logic        mreq, mwr, mack, merr, mself, irq;
    logic [31:0] maddr, mwdata, mrdata;
    logic [1:0]  msiz;

    ncr53c710 #(.STO_TICKS(STO_TICKS)) u_ncr (
        .clk(clk), .rst(rst), .sclk_en(sclk_en), .bclk_en(bclk_en), .big_lit(1'b1),
        .cs(r_cs), .rw(!z_we), .a(z_addr[5:2]), .be(z_be), .din(z_wdata),
        .dout(r_dout), .dout_oe(),
        .mreq(mreq), .mwr(mwr), .maddr(maddr), .msiz(msiz), .mwdata(mwdata), .mfetch(),
        .mrdata(mrdata), .mack(mack), .merr(merr), .mself(mself),
        .irq(irq), .abrt_n(1'b1),
        .fc(), .sc(), .ups0(), .tt1(), .zmode(), .muxmode(), .ea(),
        .db_n(scsi_line_n[17:10]), .dbp_n(scsi_line_n[9]), .bsy_n(scsi_line_n[8]),
        .sel_n(scsi_line_n[7]), .atn_n(scsi_line_n[6]), .req_n(scsi_line_n[5]),
        .ack_n(scsi_line_n[4]), .cd_n(scsi_line_n[3]), .io_n(scsi_line_n[2]),
        .msg_n(scsi_line_n[1]), .rst_n(scsi_line_n[0]),
        .db_pull(scsi_pull[17:10]), .dbp_pull(scsi_pull[9]), .bsy_pull(scsi_pull[8]),
        .sel_pull(scsi_pull[7]), .atn_pull(scsi_pull[6]), .req_pull(scsi_pull[5]),
        .ack_pull(scsi_pull[4]), .cd_pull(scsi_pull[3]), .io_pull(scsi_pull[2]),
        .msg_pull(scsi_pull[1]), .rst_pull(scsi_pull[0]),
        .sdir(), .sdirp(), .bsydir(), .seldir(), .rstdir(), .igs(), .tgs()
    );
    assign int2_pull = irq;

    // ---- the CPU's cycles ----------------------------------------------------------
    wire        hit_body = z_req && configured && !shutup && z_addr[31:24] == base;
    wire [23:2] off      = z_addr[23:2];
    wire        w_rom    = !off[23];
    wire        w_ncr    = off[23] && off[22:18] == 5'b00000;   // +800000h
    wire        w_qint   = off[23] && off[22:18] == 5'b00010;   // +880000h
    wire        w_sw     = off[23] && off[22:18] == 5'b00011;   // +8C0000h

    typedef enum logic [1:0] { S_IDLE, S_ROM, S_ACK } state_t;
    state_t      st;
    logic [31:0] rd;
    logic [1:0]  rom_wait;
    logic [7:0]  qint;
    assign take = (st == S_IDLE) && z_req && !z_ack;
    assign r_cs = take && !cfg_hit && hit_body && w_ncr;

    always_ff @(posedge clk) begin
        if (rst) begin
            st <= S_IDLE;
            z_ack <= 1'b0; z_slave <= 1'b0; z_rdata <= 32'h0; rd <= 32'h0;
            qint <= 8'h00; rom_addr <= 16'h0; rom_wait <= 2'd0;
        end else begin
            z_ack <= 1'b0;
            case (st)
            S_IDLE: if (take) begin
                z_slave <= 1'b0;
                rd      <= 32'hFFFF_FFFF;
                st      <= S_ACK;
                if (cfg_hit) begin
                    // the configuration space is the ROM's first 128 bytes
                    z_slave  <= 1'b1;
                    rom_addr <= {9'd0, z_addr[8:2]};
                    rom_wait <= 2'(ROM_LAT - 1);
                    st       <= z_we ? S_ACK : S_ROM;
                end else if (hit_body) begin
                    z_slave <= w_rom || w_ncr || w_qint || w_sw;
                    if (w_rom) begin
                        rom_addr <= off[17:2];
                        rom_wait <= 2'(ROM_LAT - 1);
                        st       <= z_we ? S_ACK : S_ROM;
                    end else if (w_ncr) begin
                        rd <= r_dout;
                    end else if (w_qint) begin
                        if (z_we && z_be[0]) qint <= z_wdata[7:0];
                        rd <= {24'hFF_FFFF, qint};
                    end else if (w_sw) begin
                        rd <= {24'hFF_FFFF, switches};
                    end
                end
            end
            S_ROM: begin
                // ROM_LAT clocks after the address: the byte's nybbles on
                // D31-D28 and D15-D12
                if (rom_wait != 2'd0) rom_wait <= rom_wait - 2'd1;
                else begin
                    rd <= {rom_rdata[7:4], 12'hFFF, rom_rdata[3:0], 12'hFFF};
                    st <= S_ACK;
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

    // ---- the chip's master cycles ------------------------------------------------------
    // Its own register window (the board's decode on its own cycle) is
    // MSELF; everything else is a cycle on the bus. The core holds mreq
    // until mack; a transfer is IDLE -> BUS (m_req until m_ack or m_err)
    // -> DONE (mack or merr) -> GAP -> IDLE.
    //
    // A LONGWORD AT AN ADDRESS THAT IS NOT A LONGWORD'S is two bus cycles,
    // the bytes up to the boundary and then the rest, put together into
    // the longword at the address (the byte there in 31-24, as an aligned
    // one): what the 68030-style bus the chip is built for does with a
    // misaligned operand. retrochips' core asks for one transfer, and the
    // ReA4091 driver's SCRIPTS are only word aligned (its `scripts` array
    // landed at ...06h in smol68k's simulator), so every fetch is one.
    function automatic logic [2:0] nbytes(input logic [1:0] s);
        return (s == 2'b01) ? 3'd1 : (s == 2'b10) ? 3'd2 : 3'd4;
    endfunction
    function automatic logic [3:0] lanes(input logic [1:0] ad, input logic [2:0] n);
        logic [3:0] m;
        m = 4'b0000;
        for (int k = 0; k < 4; k++)
            if (k >= 32'(ad) && k < 32'(ad) + 32'(n)) m[3 - k] = 1'b1;
        return m;
    endfunction
    wire self_hit = configured && maddr[31:24] == base && maddr[23:18] == 6'b100000;

    typedef enum logic [2:0] { M_IDLE, M_BUS, M_BUS2, M_DONE, M_GAP } mst_e;
    mst_e        ms;
    logic        q_self, q_err;
    logic [31:0] q_rd, q_wv;
    logic [1:0]  q_ad;
    wire         split = nbytes(msiz) == 3'd4 && maddr[1:0] != 2'd0;
    assign mack   = (ms == M_DONE) && !q_err;
    assign merr   = (ms == M_DONE) && q_err;
    assign mself  = (ms == M_DONE) && q_self;
    assign mrdata = q_rd;

    always_ff @(posedge clk) begin
        if (rst) begin
            ms <= M_IDLE; m_req <= 1'b0; m_we <= 1'b0; m_addr <= '0; m_be <= '0; m_wdata <= '0;
            q_self <= 1'b0; q_err <= 1'b0; q_rd <= '0; n_dma <= '0; n_self <= '0;
        end else begin
            unique case (ms)
            M_IDLE: if (mreq) begin
                q_self <= 1'b0;
                q_err  <= 1'b0;
                if (self_hit) begin
                    q_self <= 1'b1;
                    n_self <= n_self + 1'b1;
                    ms     <= M_DONE;
                end else begin
                    m_req   <= 1'b1;
                    m_we    <= mwr;
                    m_addr  <= {maddr[31:2], 2'b00};
                    q_ad    <= maddr[1:0];
                    q_wv    <= mwdata;
                    if (split) begin
                        // the bytes up to the boundary first
                        m_be    <= lanes(maddr[1:0], 3'(4 - 32'(maddr[1:0])));
                        m_wdata <= mwdata >> (8 * 32'(maddr[1:0]));
                    end else begin
                        m_be    <= lanes(maddr[1:0], nbytes(msiz));
                        m_wdata <= mwdata;
                    end
                    ms      <= M_BUS;
                end
            end
            M_BUS: if (m_ack || m_err) begin
                m_req <= 1'b0;
                q_rd  <= m_rdata;
                q_err <= m_err;
                ms    <= (m_err || q_ad == 2'd0 || nbytes(msiz) != 3'd4) ? M_DONE : M_BUS2;
                if (!m_err && q_ad != 2'd0 && nbytes(msiz) == 3'd4) begin
                    // then the rest, from the next longword
                    m_req   <= 1'b1;
                    m_addr  <= m_addr + 32'd4;
                    m_be    <= lanes(2'd0, 3'(q_ad));
                    m_wdata <= q_wv << (8 * (4 - 32'(q_ad)));
                    q_rd    <= m_rdata << (8 * 32'(q_ad));
                end
            end
            M_BUS2: if (m_ack || m_err) begin
                m_req <= 1'b0;
                q_rd  <= q_rd | (m_rdata >> (8 * (4 - 32'(q_ad))));
                q_err <= m_err;
                ms    <= M_DONE;
            end
            M_DONE: begin
                n_dma <= n_dma + 1'b1;
                ms    <= M_GAP;
            end
            M_GAP: ms <= M_IDLE;
            endcase
        end
    end

    logic _unused;
    assign _unused = &{1'b0, ac_base[7:0], z_addr[1:0]};
endmodule

`default_nettype wire
