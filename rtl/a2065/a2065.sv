// a2065.sv - the Commodore A2065 Ethernet card: a Zorro II AutoConfig
// board with an Am7990 LANCE (retrochips rtl/am7990, the core) and 32
// Kbytes of buffer RAM the LANCE does all its DMA in, and its serial
// interface (a2065_sia.sv).
//
// WHAT THE BOARD IS, from the one driver that says (Linux
// drivers/net/ethernet/amd/a2065.c and a2065.h) and nothing else; doc/
// a2065.md marks what is UNVERIFIED:
//
//   * AutoConfig: Zorro II, manufacturer 0202h (Commodore West Chester),
//     product 70h (Linux's ZORRO_PROD_CBM_A2065_2; 5Ah is _1), 64 Kbytes.
//     The Ethernet address is 00:80:10 (Commodore's) and the low three
//     bytes of er_SerialNumber.
//   * +4000h the LANCE's RDP, +4002h its RAP (struct lance_regs).
//   * +8000h-+FFFFh the RAM, 32 Kbytes, 16 bits wide, the 68k's byte order
//     (the even byte on D15-D8). The driver gives the LANCE the RAM's
//     board offsets as addresses (lance_init_block = A2065_RAM), so the
//     LANCE sees the RAM at 8000h-FFFFh. Which LANCE address bits the
//     board decodes is UNVERIFIED: here A14-A1 select the word and the
//     rest are not looked at.
//   * CSR3 = BSWP: buffer bytes in the 68k's order (descriptors are never
//     swapped). That is the driver's choice and the chip's business.
//   * /INTR on /INT2 (the driver takes IRQ_AMIGA_PORTS).
//
// THE SLOT is the same synchronous port as zvirtio's and the Picasso IV's
// (z_req held until z_ack, z_be[3] the byte at the lowest address of the
// longword); a Zorro II cycle carries a word or a byte. The LANCE's own
// slave cycle (/CS, /DAS, /READY) is the board's glue and is folded into
// that port: one access is one register access.
//
// `tick` for the LANCE and its SIA is TCLK, 10 MHz, made here from the
// board's clock (CLK_HZ) with a phase accumulator.
//
// SPDX-License-Identifier: GPL-2.0-or-later

`default_nettype none

module a2065 #(
    parameter int unsigned CLK_HZ  = 83_333_333,
    parameter int unsigned TCLK_HZ = 10_000_000,
    parameter logic [31:0] SERIAL  = 32'h0000_0001,    // the Ethernet address's low 24 bits
    parameter bit          SERIAL_DYN = 1'b0           // the serial number is the `serial_in` input, not SERIAL
) (
    input  var logic        clk,
    input  var logic        rst,
    input  var logic [31:0] serial_in,      // the serial number when SERIAL_DYN (the host's; ignored otherwise)

    // the Zorro II slot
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
    output var logic [7:0]  base,           // A23-A16 of the board
    output var logic        int2_pull,

    // the far end of the wire (a2065_sia.sv)
    output var logic        tx_valid,
    output var logic [7:0]  tx_byte,
    output var logic        tx_end,
    input  var logic        rx_have,
    input  var logic [7:0]  rx_byte,
    output var logic        rx_take,
    output var logic        rx_busy
);
    // ---- TCLK ----------------------------------------------------------------
    logic [31:0] acc;
    logic        tick;
    always_ff @(posedge clk)
        if (rst) begin acc <= '0; tick <= 1'b0; end
        else if (acc + TCLK_HZ >= CLK_HZ) begin acc <= acc + TCLK_HZ - CLK_HZ; tick <= 1'b1; end
        else begin acc <= acc + TCLK_HZ; tick <= 1'b0; end

    // ---- AutoConfig ------------------------------------------------------------
    wire  [15:0] seed = SERIAL_DYN ? serial_in[15:0] : SERIAL[15:0];   // the LANCE's backoff seed
    logic        cfg_hit, shutup, take;
    logic [31:0] cfg_rd;
    logic [15:0] ac_base;
    zorro_autoconfig #(
        .ZORRO3(1'b0),
        .ER_TYPE(8'hC1),            // Zorro II, 64 Kbytes, no ROM, not memory
        .ER_PRODUCT(8'h70),
        .ER_FLAGS(8'h00),
        .ER_MANUF(16'h0202),
        .ER_SERIAL(SERIAL),
        .SERIAL_DYN(SERIAL_DYN)
    ) u_ac (
        .clk(clk), .rst(rst), .cfgin(cfgin), .cfgout(cfgout), .serial_dyn(serial_in),
        .z_req(z_req), .take(take), .z_we(z_we), .z_addr(z_addr), .z_be(z_be),
        .z_wdata(z_wdata),
        .cfg_hit(cfg_hit), .cfg_rd(cfg_rd), .configured(configured), .shutup(shutup),
        .base(ac_base)
    );
    assign base = ac_base[7:0];

    // ---- the LANCE -------------------------------------------------------------
    logic        reg_cs, reg_stb, reg_adr, reg_read;
    logic [15:0] reg_din, reg_dout;
    logic        intr_pull;
    logic        mem_req, mem_wr, mem_hold, mem_done;
    logic [23:0] mem_addr;
    logic [1:0]  mem_be;
    logic [15:0] mem_wdata, mem_rdata;
    logic        l_tx, l_tena, l_rx, l_rclk_en, l_rena, l_clsn;

    am7990 u_lance (
        .clk(clk), .rst(rst), .tick(tick), .seed(seed),
        .reg_cs(reg_cs), .reg_stb(reg_stb), .reg_adr(reg_adr), .reg_read(reg_read),
        .reg_din(reg_din), .reg_dout(reg_dout), .reg_dout_oe(),
        .intr_pull(intr_pull), .csr3_bswp(), .csr3_acon(), .csr3_bcon(),
        .mem_req(mem_req), .mem_wr(mem_wr), .mem_addr(mem_addr), .mem_be(mem_be),
        .mem_wdata(mem_wdata), .mem_hold(mem_hold), .mem_rdata(mem_rdata),
        .mem_done(mem_done), .mem_err(1'b0),
        .tx(l_tx), .tena(l_tena), .rx(l_rx), .rclk_en(l_rclk_en), .rena(l_rena), .clsn(l_clsn)
    );

    a2065_sia u_sia (
        .clk(clk), .rst(rst), .tick(tick),
        .tx(l_tx), .tena(l_tena), .rx(l_rx), .rclk_en(l_rclk_en), .rena(l_rena), .clsn(l_clsn),
        .tx_valid(tx_valid), .tx_byte(tx_byte), .tx_end(tx_end),
        .rx_have(rx_have), .rx_byte(rx_byte), .rx_take(rx_take), .rx_busy(rx_busy)
    );

    // /INTR straight onto /INT2: the chip cannot be programmed, so cannot
    // interrupt, before the board is configured, and RESET stops it.
    assign int2_pull = intr_pull;

    // ---- the RAM: 16K words, a port for the CPU and one for the LANCE ------
    // D15-D8 is the byte at the even address, as the 68k has it. Two byte
    // RAMs, each with a port per side written in its own process with a
    // registered read: the shape an FPGA's dual-port block RAM is inferred
    // from (32K of anything else is a disaster).
    logic [7:0]  ram_hi [0:16383];
    logic [7:0]  ram_lo [0:16383];
    logic [13:0] a_addr, b_addr;
    logic [1:0]  a_we, b_we;
    logic [15:0] a_wd, a_q, b_q;

    always_ff @(posedge clk) begin
        if (a_we[1]) ram_hi[a_addr] <= a_wd[15:8];
        a_q[15:8] <= ram_hi[a_addr];
    end
    always_ff @(posedge clk) begin
        if (a_we[0]) ram_lo[a_addr] <= a_wd[7:0];
        a_q[7:0] <= ram_lo[a_addr];
    end
    always_ff @(posedge clk) begin
        if (b_we[1]) ram_hi[b_addr] <= mem_wdata[15:8];
        b_q[15:8] <= ram_hi[b_addr];
    end
    always_ff @(posedge clk) begin
        if (b_we[0]) ram_lo[b_addr] <= mem_wdata[7:0];
        b_q[7:0] <= ram_lo[b_addr];
    end

    // the LANCE's side: a request read (or written) on the clock it is
    // seen and answered the clock after, when the registered read holds it
    assign b_addr    = mem_addr[14:1];
    assign b_we      = (mem_req && mem_wr && !mem_done) ? mem_be : 2'b00;
    assign mem_rdata = b_q;
    always_ff @(posedge clk)
        if (rst) mem_done <= 1'b0;
        else     mem_done <= mem_req && !mem_done;

    // ---- the CPU's cycles ----------------------------------------------------------
    // A Zorro II piece is a word or a byte of one longword: the even word
    // on lanes 3,2, the odd one on 1,0.
    wire        hit_body = z_req && configured && !shutup &&
                           z_addr[31:24] == 8'h00 && z_addr[23:16] == base;
    wire [15:2] off      = z_addr[15:2];
    wire        odd      = !(z_be[3] || z_be[2]);       // the word at +2
    wire [1:0]  wbe      = odd ? z_be[1:0] : z_be[3:2]; // [1] the even byte
    wire [15:0] wd       = odd ? z_wdata[15:0] : z_wdata[31:16];
    wire [13:0] widx     = {off[14:2], odd};
    assign a_addr = widx;
    assign a_wd   = wd;

    typedef enum logic [1:0] { S_IDLE, S_RAM, S_ACK } state_t;
    state_t      st;
    logic [31:0] rd;
    assign take = (st == S_IDLE) && z_req && !z_ack;
    assign a_we = (take && !cfg_hit && hit_body && off[15] && z_we) ? wbe : 2'b00;

    always_comb begin
        reg_cs   = 1'b0;
        reg_stb  = 1'b0;
        reg_adr  = odd;                 // +4000h RDP, +4002h RAP
        reg_read = !z_we;
        reg_din  = wd;
        if (take && !cfg_hit && hit_body && off[15:14] == 2'b01) begin
            reg_cs  = 1'b1;
            reg_stb = 1'b1;
        end
    end

    always_ff @(posedge clk) begin
        if (rst) begin
            st <= S_IDLE;
            z_ack <= 1'b0; z_slave <= 1'b0; z_rdata <= 32'h0; rd <= 32'h0;
        end else begin
            z_ack <= 1'b0;
            case (st)
            S_IDLE: if (take) begin
                z_slave <= 1'b0;
                rd      <= 32'hFFFF_FFFF;
                st      <= S_ACK;
                if (cfg_hit) begin
                    z_slave <= 1'b1;
                    rd      <= cfg_rd;
                end else if (hit_body) begin
                    if (off[15]) begin
                        z_slave <= 1'b1;            // written by a_we below
                        st <= S_RAM;
                    end else if (off[14]) begin
                        z_slave <= 1'b1;
                        rd      <= {reg_dout, reg_dout};
                    end
                end
            end
            S_RAM: begin
                rd <= {a_q, a_q};                   // read the clock it was taken
                st <= S_ACK;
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

    logic _unused;
    assign _unused = &{1'b0, mem_hold, mem_addr[23:15], mem_addr[0], ac_base[15:8], z_addr[1:0]};
endmodule

`default_nettype wire
