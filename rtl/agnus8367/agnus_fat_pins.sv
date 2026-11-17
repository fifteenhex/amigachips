// agnus_fat_pins.sv - Fat Agnus's pads: everything an 8367 has, plus
// the DRAM's own pins and the machine's clocks.
//
// Read doc/pads.md first.
//
// PIN TABLE (PLCC-84). Source: the *Amiga Hardware Reference Manual*,
// Appendix J, "Custom Chip Pin Allocation List" -- the Fat Agnus table.
// Fetched with Daniel's permission; a copy is in
// /workspace/files/amigachips-refs/pinouts/.
//
//   01-14  RD15-RD2   register bus 15..2    I/O  <- `d[15:2]`
//   17     INT3*      blitter ready         O    <- `int_blit`
//   18     DMAL       audio/disk DMA request I   (see the note below)
//   18     RD1        register bus line 1   I/O
//   18     RST*       reset                 I
//   19     BLS*       blitter slowdown      I
//   20     DBR*       data bus request      O
//   21     RRW        DRAM write/read       O    <- `dram_we_n`
//   22     PRW        processor write/read  I
//   23     RGEN*      RG enable             I
//   24     AS*        address strobe        I
//   25     RAMEN*     RAM enable            I
//   26-33  RGA8-RGA1  register address bus  O    <- `rga_addr`
//   34     28MHZ      master clock          I
//   35     XCLK       alternate master clock I
//   36     XCLKEN*    master clock enable   I
//   37     CDAC*      inverted shifted 7 MHz O
//   38     7MHZ       28 MHz divided by four O   <- `clk_cpu`
//   39     CCKQ       colour clock delay    O
//   40     CCK        colour clock          O    <- `clk_cck`
//   41     TEST       access registers      I    (old Fat Agnus)
//          NTSC/PAL   select video environment I (ECS Fat Agnus)
//   43-51  MA0-MA8    multiplexed DRAM addr O    <- `ra`
//   52     LDS*       lower data strobe     I
//   53     UDS*       upper data strobe     I
//   54     CASL*      column strobe, lower  O    <- `cas_n`, low byte
//   55     CASU*      column strobe, upper  O    <- `cas_n`, high byte
//   56     RAS1*      row address strobe 1  O    <- `ras_n`, bank 1
//   57     RAS0*      row address strobe 0  O    <- `ras_n`, bank 0
//   59-77  A19-A1     processor address bus I
//   78     LP*        light pen             O
//   79     VSY*       vertical sync         I/O
//   80     CSY*       composite sync        O
//   81     HSY*       horizontal sync       I/O
//   84     RD0        register bus line 0   I/O
//
// THE APPENDIX IS DAMAGED AT PIN 18, and this is reproduced rather than
// repaired: the table gives DMAL, RD1 and RST* all at pin 18, which
// cannot be right, and pins 15, 16, 42, 58, 82 and 83 are absent (power
// and ground, presumably). A replacement needs a schematic to settle
// those six; the rest of the table is unambiguous. Same treatment as
// Gary's /DKWE, which the Gary Specification lists active-high in spite
// of its name -- see doc/gary5719.md.
//
// FOUR THINGS THE TABLE SETTLES, and each changes what a replacement
// would have to do:
//
//   * **the RGA bus is an OUTPUT here** where the 8367's is I/O. A Fat
//     Agnus has the processor address bus on its own pins (A19-A1,
//     59-77) and decodes register accesses internally, so it never has
//     to listen on RGA. This core takes `cpu_addr` as the register
//     address, which is the 8367's arrangement; the A19-A1 input and
//     the internal decode are a RECORDED GAP.
//
//   * **there are TWO /CAS and TWO /RAS pins.** /CASL and /CASU are the
//     byte strobes -- which is how a 16-bit DRAM array does byte writes
//     -- and /RAS0 and /RAS1 are two banks. This core has one of each,
//     so a build needs the byte strobes derived from the data strobes
//     (pins 52, 53) and the bank from the top address bit. RECORDED
//     GAP.
//
//   * **the clocks are OUTPUTS and the crystal is the input.** 28 MHz
//     in on pin 34, 7 MHz and CCK and CCKQ and CDAC* out. So the whole
//     machine's timing comes from this chip, which is why a dead Fat
//     Agnus takes the machine with it rather than just the video. This
//     core emits ENABLES (`clk_cck`, `clk_cpu`) off a faster clock,
//     which is right for an FPGA and is not what the part does.
//
//   * **XCLK and XCLKEN* exist**, pins 35 and 36: an alternate master
//     clock and its enable. That is the genlock input the A4000/A3000
//     Hardware Developer Notes §15.3 requires -- "the genlock device
//     must also provide the Amiga with a system clock that is
//     synchronized with the external video", 28.63636 MHz for NTSC and
//     28.375156 MHz for PAL. Nothing here generates or selects a clock,
//     so both are a RECORDED GAP.
//
// Package: 84-pin PLCC (8370/8371, and the 8372A/8375 which are
// pin-compatible in the same package; the 8375's 120-pin PQFP in an
// A600 or A1200 has a different numbering that this table does not
// give).
//
// Fat Agnus is an 8367 with the DRAM controller and the clock generator
// absorbed into it, which is what made the A500 possible: one chip
// instead of three and a fistful of discrete logic. Its pads are
// therefore the 8367's plus two groups.
//
// THE DRAM, and this is a group where the drive types are not a
// judgement call -- a DRAM array is point to point and Fat Agnus is its
// only driver:
//
//   /RAS      push-pull, pins 56 and 57 on the real part -- two banks.
//   /CAS      push-pull, pins 54 and 55 -- the two byte strobes.
//   /WE       push-pull, pin 21 (RRW).
//   RA[9:0]   push-pull, pins 43-51 (MA0-MA8, nine of them): THE
//             MULTIPLEXED ADDRESS. The row goes out
//             first and then the column on the same ten pins, which is
//             the whole reason DRAM has half as many address pins as it
//             has address bits -- and the reason the controller has to
//             be a state machine rather than a decoder.
//   D[15:0]   tri-state, shared with the chip bus above, because on
//             this part the chip RAM and the custom chips are on the
//             SAME sixteen pins. That is what "chip RAM" means: the
//             memory is on the chip bus, not on the CPU's.
//
// THE CLOCKS:
//
//   CCK       push-pull, the 3.58 MHz colour clock, which every other
//             custom chip takes its timing from.
//   CPU clock push-pull, 7.16 MHz, which is the 68000's clock on an
//             A500 -- and is generated here, which is why a Fat Agnus
//             that has died takes the whole machine with it rather
//             than just the video.
//
// The core generates both as enables (`clk_cck`, `clk_cpu`) off a
// faster clock, which is right for an FPGA and is NOT what the real
// part does: it divides a 28 MHz crystal and puts out real clocks. A
// drop-in replacement has to produce the clock itself, with the phase
// relationship the board expects -- which is in the pinout document,
// and is the single most timing-critical thing in this project. See
// doc/agnus8367.md.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module agnus_fat_pins #(
    parameter int CHIP_RAM_512K = 1,
    parameter int ECS           = 0,
    parameter int AGA           = 0,
    parameter logic [6:0] CHIP_ID = 7'h00
) (
    input  var  logic         clk,
    input  var  logic         rst,
    input  var  logic         cck,
    input  var  logic         ntsc,
    input  var  logic         lace,

    // ---- external sync, for a genlock ----
    //
    // ERSY is BPLCON0's bit; the two resets are pins, active low, and
    // are INPUTS -- a genlock drives the Amiga's counters, not the
    // other way round. See doc/agnus8367.md.
    input  var  logic         ersy,
    input  var  logic         hsy_n,
    input  var  logic         vsy_n,

    // ---- the chip bus, shared with the DRAM ----
    input  var  logic         cpu_we,
    input  var  logic [8:1]   cpu_addr,
    inout  tri   logic [15:0] d,          // tri-state

    // ---- the RGA bus, push-pull ----
    output wire logic         rga_we,
    output wire logic [8:1]   rga_addr,

    // ---- the DRAM, push-pull ----
    output wire logic         ras_n,
    output wire logic         cas_n,
    output wire logic         dram_we_n,
    output wire logic [9:0]   ra,

    // ---- Paula's DMA ----
    input  var  logic         dsk_req,
    input  var  logic [3:0]   aud_req,
    input  var  logic [3:0]   aud_reload,
    output wire logic         dsk_ack,
    output wire logic [3:0]   aud_ack,
    output wire logic [7:0]   spr_ack,

    // ---- the CPU's share of the bus ----
    input  var  logic         cpu_req,
    output wire logic         cpu_ack,

    // ---- the beam ----
    output wire logic [8:0]   hpos,
    output wire logic [10:0]  vpos,
    output wire logic         line_start,
    output wire logic         diw_active,
    output wire logic         hsync,
    output wire logic         vsync,
    output wire logic         hblank,
    output wire logic         vblank,
    output wire logic         lof,
    output wire logic         lol,
    output wire logic         pal_mode,
    output wire logic         diw_line,
    output wire logic         refresh,
    output wire logic         mem_overrun,

    // ---- to Paula's interrupt controller ----
    output wire logic         int_vertb,
    output wire logic         int_blit,

    // ---- the clocks ----
    output wire logic         clk_cck,
    output wire logic         clk_cpu
);

    logic [15:0] dout, rga_data, mem_dout;
    logic        dout_oe;

    agnus_fat #(
        .CHIP_RAM_512K (CHIP_RAM_512K),
        .ECS           (ECS),
        .AGA           (AGA),
        .CHIP_ID       (CHIP_ID)
    ) u_fat (
        .clk         (clk),
        .rst         (rst),
        .cck         (cck),
        .ntsc        (ntsc),
        .lace        (lace),
        .ersy        (ersy),
        .hsy_n       (hsy_n),
        .vsy_n       (vsy_n),
        .cpu_we      (cpu_we),
        .cpu_addr    (cpu_addr),
        .cpu_din     (d),
        .dout        (dout),
        .dout_oe     (dout_oe),
        .rga_we      (rga_we),
        .rga_addr    (rga_addr),
        .rga_data    (rga_data),
        .ras_n       (ras_n),
        .cas_n       (cas_n),
        .dram_we_n   (dram_we_n),
        .dram_addr   (ra),
        .mem_din     (d),
        .mem_dout    (mem_dout),
        .dsk_req     (dsk_req),
        .aud_req     (aud_req),
        .aud_reload  (aud_reload),
        .dsk_ack     (dsk_ack),
        .aud_ack     (aud_ack),
        .spr_ack     (spr_ack),
        .cpu_req     (cpu_req),
        .cpu_ack     (cpu_ack),
        .hpos        (hpos),
        .vpos        (vpos),
        .line_start  (line_start),
        .diw_active  (diw_active),
        .hsync       (hsync),
        .vsync       (vsync),
        .hblank      (hblank),
        .vblank      (vblank),
        .lof         (lof),
        .lol         (lol),
        .pal_mode    (pal_mode),
        .int_vertb   (int_vertb),
        .int_blit    (int_blit),
        .diw_line    (diw_line),
        .refresh     (refresh),
        .mem_overrun (mem_overrun),
        .clk_cck     (clk_cck),
        .clk_cpu     (clk_cpu)
    );

    // The same three drivers as the 8367, with the DRAM write in place
    // of the generic memory write: the chip RAM is on these pins.
    assign d = rga_we                     ? rga_data
             : (~dram_we_n & ~cas_n)      ? mem_dout
             : (dout_oe & ~cpu_we)        ? dout
                                          : 16'bz;

endmodule

`default_nettype wire
