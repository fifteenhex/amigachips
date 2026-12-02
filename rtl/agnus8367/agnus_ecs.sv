// agnus_ecs.sv - Fat(ter) Agnus: the 8372A and the 8375.
//
// The ECS Agnus. Physically the same DIP-84 as a Fat Agnus in the
// 8372A, and a PLCC-120 in the 8375 -- which is why an A500 can take
// one and an A3000 cannot take anything else. What it adds over an
// 8370/8371 is in three parts, and this module is the tie-off that
// selects them:
//
//   1 MB or 2 MB OF CHIP RAM. Agnus generates every DMA address in the
//   machine, so the size it believes in is the size the machine has.
//   An 8372A reaches 1 MB and an 8375 2 MB; both are the same die as
//   far as this recreation is concerned, differing in the mask.
//
//   A PROGRAMMABLE BEAM. BEAMCON0 at $1DC and eleven registers that
//   give the line length, the frame length and the sync and blanking
//   positions outright, instead of the fixed PAL and NTSC ones. This is
//   what the productivity and super-hires modes are built on and how an
//   A3000 drives a VGA monitor at all; it lives in agnus_beam.sv behind
//   its ECS parameter.
//
//   DIWHIGH at $1E4, which turns the display window's made-up high bits
//   into real register bits -- see agnus_bpldma.sv. Note that writing
//   DIWSTRT or DIWSTOP puts the made-up values back, which is exactly
//   why OCS software keeps working on an ECS machine.
//
// AND THE IDENTIFICATION. VPOSR bits 14..8 read zero on an OCS Agnus
// and non-zero here, which is how every Amiga program that cares tells
// the two apart -- including Kickstart, which decides how much chip RAM
// to add to the free list on the strength of it.
//
// UNVERIFIED: the identification value. $20 (bit 13 of the word) for an
// ECS Agnus is what minimig uses and what WinUAE ORs in, and bit 12 is
// NTSC mode; AGA Alice adds bit 9. Nothing found so far distinguishes
// an 8372A from an 8375 in that field, which fits -- software asks the
// memory how big it is, not the chip.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module agnus_ecs #(
    // 2 = 8372A (1 MB), 4 = 8375 (2 MB).
    parameter int CHIP_RAM_512K = 2,

    // VPOSR bits 14..8, less the NTSC bit, which is live.
    parameter logic [6:0] CHIP_ID = 7'h20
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

    agnus_fat #(
        .CHIP_RAM_512K(CHIP_RAM_512K),
        .ECS(1),
        .CHIP_ID(CHIP_ID)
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
        .dout(dout),
        .dout_oe(dout_oe),
        .rga_we(rga_we),
        .rga_addr(rga_addr),
        .rga_data(rga_data),
        .ras_n(ras_n),
        .cas_n(cas_n),
        .dram_we_n(dram_we_n),
        .dram_addr(dram_addr),
        .mem_din(mem_din),
        .mem_din_w(64'd0),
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
