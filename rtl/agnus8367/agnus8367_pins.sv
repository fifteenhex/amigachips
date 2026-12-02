// agnus8367_pins.sv - Agnus's pads: the chip bus, the RGA bus, and the
// three-wire arbitration.
//
// Read doc/pads.md first.
//
// PIN TABLE (DIP-48). Source: the *Amiga Hardware Reference Manual*,
// Appendix J, "Custom Chip Pin Allocation List" -- the Original Agnus
// table. Fetched with Daniel's permission; a copy is in
// /workspace/files/amigachips-refs/pinouts/.
//
//   01-09  D8-D0      data bus 8..0         I/O  <- `d[8:0]`
//   10     VCC        +5 V
//   11     RES*       system reset          I    <- `rst`
//   12     INT3*      interrupt level 3     O    <- `int_blit`
//   13     DMAL       DMA request line      I    <- Paula's requests
//   14     BLS*       blitter slowdown      I
//   15     DBR*       data bus request      O    <- the CPU handshake
//   16     ARW*       Agnus RAM write       O    <- `mem_wr`
//   17-24  RGA8-RGA1  register address bus  I/O  <- `rga_addr`, `addr`
//   25     CCK        colour clock          I    <- `cck`
//   26     CCKQ       colour clock delay    I
//   27     VSS        ground
//   28-36  DRA0-DRA8  DRAM address bus      O    RECORDED GAP, below
//   37     LP*        light pen input       I    <- `lp_n`
//   38     VSY*       vertical sync         I/O  <- `vsync` / `vsy_n`
//   39     CSY*       composite sync        O    <- `csy_n`
//   40     HSY*       horizontal sync       I/O  <- `hsync` / `hsy_n`
//   41     VSS        ground
//   42-48  D15-D9     data bus 15..9        I/O  <- `d[15:9]`
//
// THE RGA BUS IS I/O ON THIS PART, which is worth stopping at: on Fat
// Agnus it is an output (pins 26-33, "O"). An 8367 can be a SLAVE on
// the register bus -- the CPU writes Agnus's own registers through it --
// where a Fat Agnus has the processor address bus on its own pins and
// decodes internally. So this wrapper's `addr` input and `rga_addr`
// output are the same eight pins, and a replacement has to turn them
// round.
//
// /HSY AND /VSY ARE BIDIRECTIONAL, and that is what ERSY is for: Agnus
// drives them normally and a genlock drives them when BPLCON0's ERSY
// bit hands the counters over. The pad layer below does exactly that --
// the output enable is `~ersy` -- which is the only place in this
// project where a pin's DIRECTION is decided by a register bit. See
// doc/agnus8367.md#ersy-letting-a-genlock-drive-the-counters.
//
// THE DRAM ADDRESS IS A RECORDED GAP. The real 8367 drives a 9-bit
// multiplexed DRAM address (DRA0-DRA8) and an ARW* write strobe, and
// the board's logic makes /RAS and /CAS from the colour clock phases.
// This core has a 20-bit word address and a request/acknowledge pair
// instead, which is the right interface for an FPGA and is not the
// chip's. Fat Agnus is the part that absorbed the whole controller --
// see rtl/agnus8367/agnus_fat_pins.sv, where /RAS and /CAS are real
// pins -- so the multiplexing exists in this project, just not on this
// part. doc/agnus8367.md says so.
//
// Package: 48-pin DIP.
//
// AGNUS IS THE HARD ONE, because it drives TWO buses and shares a third
// with the CPU:
//
//   D[15:0]   tri-state, three ways. Agnus answers reads of DMACONR,
//             VPOSR and VHPOSR; it drives data into chip RAM on a
//             blitter or disk write; and it reads the fetched word on
//             every other DMA cycle. DMACONR reads zero with DMA off
//             and VPOSR reads zero through the top field of a short
//             frame, so the value cannot say whether this chip is
//             answering -- which is what the core's `dout_oe` is for.
//
//   RGA[8:1]  push-pull, and this is the bus that makes the Amiga an
//             Amiga: Agnus puts a register address on it and Denise and
//             Paula decode it. Agnus is its only driver -- the chips at
//             the other end never answer on it -- so this is a plain
//             output, and the register WRITE strobe with it.
//
//             The data for those writes goes out on D[15:0] above,
//             which is why the two cannot be separated in a pad layer
//             and why `rga_data` and the memory data path are the same
//             sixteen pins on the real part.
//
//   /DBR      push-pull, pin 15: Agnus telling Gary the chipset wants
//             the bus. /BLS (pin 14) is the blitter slowdown coming
//             back the other way. Here they are the core's
//             `cpu_req`/`cpu_ack` pair, which is the same handshake one
//             level up.
//
//   /HSY,     BIDIRECTIONAL, pins 40 and 38, and the direction is
//   /VSY      ERSY's: driven by Agnus unless software has handed the
//             counters to a genlock. Open drain would not do -- the
//             video slot has them 47 ohm terminated (the A4000/A3000
//             Hardware Developer Notes §14.2.3), so they are driven
//             both ways, by one end at a time.
//
// WHAT THIS LAYER CANNOT SUPPLY. DMAL is ONE pin (13), an input, where
// this core has `dsk_req`, `aud_req[3:0]` and the acknowledgements as
// separate lines -- the real interface multiplexes them and the slot
// decides whose turn it is. Paula's side of the same gap is in
// rtl/paula8364/paula8364_pins.sv.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module agnus8367_pins #(
    parameter int ECS = 0,
    parameter int AGA = 0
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
    // BPLCON0's LPEN bit, as `ersy` and `lace` arrive: Denise owns the
    // register and this chip is given the bits it acts on.
    input  var   logic        lpen,
    input  var  logic         ersy,

    // ---- the chip bus ----
    input  var  logic         cpu_we,
    input  var  logic [8:1]   cpu_addr,
    inout  tri   logic [15:0] d,          // tri-state, three ways

    // ---- the RGA bus, push-pull ----
    output wire logic         rga_we,
    output wire logic [8:1]   rga_addr,

    // ---- chip RAM ----
    output wire logic         mem_req,
    output wire logic         mem_wr,
    output wire logic [20:1]  mem_addr,
    input  var  logic [15:0]  mem_din,
    input  var  logic         mem_ack,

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

    // ---- the beam, to Denise and the video output ----
    //
    // /HSY and /VSY are ONE PIN EACH, bidirectional: driven by Agnus
    // normally and by a genlock under ERSY. `hsync`/`vsync` are the
    // core's generated sync and are brought out as well, because an
    // FPGA design wants them without the tri-state.
    inout  tri   logic        hsy_n,
    inout  tri   logic        vsy_n,

    // /LP (37), the light pen. An INPUT: the pen pulses it when the
    // beam passes under it and this chip latches where that was. The
    // board has a pull-up, so an empty port reads high.
    input  var   logic        lp_n,

    // /CSY (39) is COMPOSITE SYNC and an output only -- the package has
    // no reason to read it back, and a genlock drives the two separate
    // syncs. The core builds it from the other two with the serration a
    // colour encoder needs; see agnus_beam.sv.
    output wire logic         csy_n,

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
    output wire logic         int_blit
);

    logic [15:0] dout, rga_data, mem_dout;
    logic        dout_oe;
    logic        hsync_core, vsync_core, csync_core;
    // BEAMCON0's 2..0: CSYNCTRUE, VSYNCTRUE, HSYNCTRUE.
    logic [2:0]  sync_true;

    agnus8367 #(.ECS(ECS), .AGA(AGA)) u_agnus (
        .clk         (clk),
        .rst         (rst),
        .cck         (cck),
        .ntsc        (ntsc),
        .lace        (lace),
        .ersy        (ersy),
        // THE PINS, not the core's own sync: under ERSY the genlock
        // drives them and Agnus reads them.
        .hsy_n       (hsy_n),
        .vsy_n       (vsy_n),
        .lpen        (lpen),
        .lp_n        (lp_n),
        .cpu_we      (cpu_we),
        .cpu_addr    (cpu_addr),
        .cpu_din     (d),
        .dout        (dout),
        .dout_oe     (dout_oe),
        .rga_we      (rga_we),
        .rga_addr    (rga_addr),
        .rga_data    (rga_data),
        // An 8367 has no DRAM controller of its own -- the memory is
        // Gary's and the board's -- so BPAGEM has nowhere to go here.
        // It is Fat Agnus and Alice that act on it.
        .mem_page    (),
        .mem_req     (mem_req),
        .mem_wr      (mem_wr),
        .mem_addr    (mem_addr),
        .mem_dout    (mem_dout),
        .mem_din     (mem_din),
        .mem_ack     (mem_ack),
        .mem_more    (),
        .dsk_req     (dsk_req),
        // A disk read's word reaches memory over D in the disk slot
        // (DSKDATR); the pad layer does not model that bus turn-round.
        .dsk_wr      (1'b0),
        .dsk_dout    (16'd0),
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
        .hsync       (hsync_core),
        .vsync       (vsync_core),
        .csync       (csync_core),
        .sync_true   (sync_true),
        .hblank      (hblank),
        .vblank      (vblank),
        .lof         (lof),
        .lol         (lol),
        .pal_mode    (pal_mode),
        .diw_line    (diw_line),
        .refresh     (refresh),
        .mem_overrun (mem_overrun),
        .int_vertb   (int_vertb),
        .int_blit    (int_blit)
    );

    // The sync pins: an output unless software has handed the counters
    // to a genlock, which is ERSY. Note that this is the chip's own
    // sync inverted onto an active-low pin, and that releasing the pin
    // is not the same as driving it high -- the board has a 47 ohm
    // terminator, and two drivers on it would be two 47 ohm sources
    // fighting.
    //
    // AND THE POLARITY IS A REGISTER BIT. BEAMCON0's HSYNCTRUE,
    // VSYNCTRUE and CSYNCTRUE make the respective pulse active HIGH
    // instead, which is what a monitor that wants positive sync needs
    // and is the whole reason an A3000 can drive one. The bits belong
    // here and not in the counters: what changes is the pin, not when
    // the pulse happens. An OCS part has no BEAMCON0, so all three read
    // zero there and every pin is active low -- which is what the
    // asterisk in the pin table means.
    wire hsy_level = sync_true[0] ?  hsync_core : ~hsync_core;
    wire vsy_level = sync_true[1] ?  vsync_core : ~vsync_core;
    wire csy_level = sync_true[2] ?  csync_core : ~csync_core;

    assign hsy_n = ersy ? 1'bz : hsy_level;
    assign vsy_n = ersy ? 1'bz : vsy_level;
    // /CSY is not shared with a genlock, so it is driven always.
    assign csy_n = csy_level;

    assign hsync = hsync_core;
    assign vsync = vsync_core;

    // THE THREE WAYS THIS CHIP DRIVES THE DATA BUS, in priority order:
    //
    //   1. a register write to Denise or Paula over the RGA bus, which
    //      carries its data on these same pins;
    //   2. a write into chip RAM -- the blitter's output, or a disk
    //      write;
    //   3. a read of one of its own three readable registers.
    //
    // Getting the order wrong matters in only one case, and it is a
    // case that happens: an RGA write in the same slot as a CPU read of
    // VHPOSR. The RGA write is the one with a deadline -- Denise is
    // latching it this slot -- so it wins, and the CPU's cycle is held
    // off by the arbitration rather than answered with the wrong value.
    assign d = rga_we               ? rga_data
             : (mem_req & mem_wr)   ? mem_dout
             : (dout_oe & ~cpu_we)  ? dout
                                    : 16'bz;

endmodule

`default_nettype wire
