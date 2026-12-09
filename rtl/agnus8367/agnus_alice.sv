// agnus_alice.sv - Alice: the AGA Agnus, 8374.
//
// Agnus again, with eight bitplanes instead of six and a chip RAM bus
// twice as wide. It is in the A1200, the A4000 and the CD32, and it is
// the half of AGA that fetches; Lisa is the half that displays.
//
// WHAT IS HERE:
//
//   EIGHT BITPLANES. BPU grows a fourth bit -- and not next to the
//   other three: it is BPLCON0 bit 4, because by the time eight planes
//   were added bits 11..8 were taken. A core that read bits 15..12 as
//   the whole field would see "8 planes" as zero and fetch nothing.
//   There are two more bitplane pointers with it, at $0F8 and $0FC.
//
//   2 MB OF CHIP RAM, which is what an AGA machine has.
//
//   THE IDENTIFICATION. VPOSR bits 14..8 read $22 on Alice: the ECS
//   bit (13) and the AGA bits (9). Software reads it to find out
//   whether the AGA modes exist at all, and Kickstart's own graphics
//   library asks before it offers them.
//
//   THE PROGRAMMABLE BEAM and DIWHIGH, inherited from the ECS Agnus --
//   see doc/agnus_ecs.md. AGA did not take anything away.
//
// FMODE ($1FC) IS THE REGISTER THIS CHIP EXISTS FOR, and three of its
// four fields are implemented. This comment used to say none of them
// were, which stopped being true and is worth correcting loudly: the
// wide fetch is where AGA's bandwidth comes from -- eight planes at
// 640 pixels do not fit in 16-bit fetches -- so a chip that stored
// FMODE and ignored it would not be an Alice.
//
//   bits 1..0  the BITPLANE fetch width: 16, 32 or 64 bits in one
//              fetch. Implemented in rtl/agnus8367/agnus_bpldma.sv,
//              with Lisa assembling the words at the other end (see
//              rtl/denise8362/denise_bitplanes.sv).
//   bit 1      BPAGEM, chip RAM page mode for the bitplanes: a DRAM row
//              already open is not addressed again, which is what makes
//              a wide fetch affordable -- so FMODE 2 and 3 page and
//              FMODE 1 (BPL32) does not. agnus_bpldma decodes it,
//              agnus8367 resolves it against WHICH client was granted
//              the slot, and the DRAM controller in agnus_fat.sv acts on
//              it. (It was decoded from bit 15 until the AGA audit: both
//              references put BPAGEM at bit 1 and SSCAN2 at bit 15.)
//   bit 14     BSCAN2, the alternating modulo. Implemented.
//   bit 15     SSCAN2, sprite scan doubling: a sprite whose SPRxPOS
//              bit 7 is set fetches new data only on the lines of its
//              VSTART's parity and shows each line twice (WinUAE).
//              Implemented in agnus_sprdma.sv; Lisa's holding registers
//              do the showing twice.
//
// WHAT IS NOT HERE:
//
//   bits 3..2  the SPRITE fetch width. The same three widths as the
//              bitplanes and the same reason, and it needs the same
//              two halves: the slot allocator to hold the slot and
//              Lisa to have wide sprite shifters. Half of it would be
//              worse than none -- the extra words would arrive and
//              overwrite SPRxDATA -- so it is a recorded gap in
//              doc/agnus_alice.md rather than a partial build.
//
//   What this core gets right is every address Alice generates at
//   every bitplane width, which includes the mode an AGA machine uses
//   for a plain 320-pixel screen.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module agnus_alice #(
    // 4 = 2 MB, which is what an AGA machine has.
    parameter int CHIP_RAM_512K = 4,

    // VPOSR bits 14..8, less the NTSC bit, which is live: $22 is the
    // ECS bit and the AGA bits together.
    parameter logic [6:0] CHIP_ID = 7'h22,

    // 1: a 64-bit memory block per access, see agnus_fat.sv WIDE MEMORY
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
    input  var logic [63:0]  mem_din_w,    // WIDE_MEM only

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
    // Composite sync and BEAMCON0's polarity bits -- see agnus_beam.sv.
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

    // ---- FMODE, stored and not acted on --------------------------------------
    //
    // See the note above: this is the wide fetch, and the wide fetch
    // needs a 32-bit bus that this core does not have. Software can
    // write it and read it back, which is what a chip identification
    // check and a mode-setting library do first; what it must not do is
    // change the fetch, because the data would have nowhere to go.
    logic [15:0] fmode;

    localparam logic [8:0] A_FMODE = 9'h1FC;

    always_ff @(posedge clk) begin
        if (rst)
            fmode <= 16'h0000;
        else if (cpu_we && cpu_addr == A_FMODE[8:1])
            fmode <= cpu_din;
    end

    // FMODE answers reads of its own address; everything else comes
    // from Agnus. The mux is here rather than inside because FMODE is
    // Alice's register and not Agnus's.
    logic [15:0] agnus_dout;
    logic        agnus_oe;

    always_comb begin
        if (~cpu_we && cpu_addr == A_FMODE[8:1])
            dout = fmode;
        else
            dout = agnus_dout;
    end

    // FMODE is one more address this part answers at, and it is Alice's
    // own: a Fat Agnus leaves it alone.
    assign dout_oe = agnus_oe | (~cpu_we & (cpu_addr == A_FMODE[8:1]));

    agnus_fat #(
        .CHIP_RAM_512K(CHIP_RAM_512K),
        .ECS(1),
        .AGA(1),
        .CHIP_ID(CHIP_ID),
        .WIDE_MEM(WIDE_MEM),
        .AUD_LC_AT_ON(AUD_LC_AT_ON)
    ) u_fat (
        .clk(clk),
        .rst(rst),
        .cck(cck),
        .ntsc(ntsc),
        .lace(lace),
        .ersy(ersy),
        .hsy_n(hsy_n),
        .vsy_n(vsy_n),
        .lpen(lpen), .lp_n(lp_n),
        .cpu_we(cpu_we),
        .cpu_addr(cpu_addr),
        .cpu_din(cpu_din),
        .dout(agnus_dout),
        .dout_oe(agnus_oe),
        .rga_we(rga_we),
        .rga_addr(rga_addr),
        .rga_data(rga_data),
        .ras_n(ras_n),
        .cas_n(cas_n),
        .dram_we_n(dram_we_n),
        .dram_addr(dram_addr),
        .mem_din(mem_din),
        .mem_din_w(mem_din_w),
        .mem_dout(mem_dout),
        .dsk_req(dsk_req),
        .dsk_wr(dsk_wr),
        .dsk_dout(dsk_dout),
        .aud_req(aud_req),
        .aud_reload(aud_reload),
        .dsk_ack(dsk_ack),
        .aud_ack(aud_ack),
        .spr_ack(spr_ack),
        .cpu_req(cpu_req),
        .cpu_ack(cpu_ack),
        .hpos(hpos),
        .vpos(vpos),
        .line_start(line_start),
        .diw_active(diw_active),
        .hsync(hsync),
        .vsync(vsync),
        .csync(csync),
        .sync_true(sync_true),
        .hblank(hblank),
        .vblank(vblank),
        .lof(lof),
        .lol(lol),
        .pal_mode(pal_mode),
        .int_vertb(int_vertb),
        .int_blit(int_blit),
        .diw_line(diw_line),
        .refresh(refresh),
        .mem_overrun(mem_overrun),
        .clk_cck(clk_cck),
        .clk_cpu(clk_cpu)
    );

endmodule

`default_nettype wire
