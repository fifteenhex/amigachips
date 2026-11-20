// akiko_pins.sv - Akiko's pads: the chip bus, /DTACK, and the two
// open-drain wires to the NVRAM.
//
// Read doc/pads.md first.
//
// PIN TABLE: **COMPLETE, 160 of 160 pins.** Source: the CD32 Rev 4
// schematic, U5 ("AKIKO", part 391563), whose symbol is drawn across
// four sheets -- 3 (the bus and the selects), 4 ("BRIDGE / DRAM
// INTERFACE"), 7 ("SUBCODE/COMMAND I/F") and 11 ("POWER") -- located
// with tools/sym_find.py, read off with tools/sym_pins.py and merged
// with tools/sym_merge.py. No conflicts, and the nineteen supply pins
// land exactly in the gaps the signal fragments left, which is the
// extraction checking itself. Fetched with Daniel's permission; the
// schematic is in
// /workspace/files/amigachips-refs/schematics/CD32_R4.pdf and the
// fragment spec that reproduces this table is in
// ~/amigachips-pins/akiko.specs.
//
//      1 Vcc1             2 D(16)            3 D(17)
//      4 D(18)            5 D(19)            6 D(20)
//      7 D(21)            8 D(22)            9 D(23)
//     10 Vss4            11 D(24)           12 D(25)
//     13 D(26)           14 D(27)           15 D(28)
//     16 D(29)           17 D(30)           18 D(31)
//     19 Vcc3            20 DRD(0)          21 DRD(16)
//     22 DRD(1)          23 DRD(17)         24 DRD(2)
//     25 DRD(18)         26 DRD(3)          27 DRD(19)
//     28 DRD(4)          29 DRD(20)         30 Vss5
//     31 DRD(5)          32 DRD(21)         33 DRD(6)
//     34 DRD(22)         35 DRD(7)          36 DRD(23)
//     37 DRD(8)          38 DRD(24)         39 DRD(9)
//     40 DRD(25)         41 IVss1           42 DRD(10)
//     43 DRD(26)         44 Vss1            45 DRD(11)
//     46 DRD(27)         47 DRD(12)         48 DRD(28)
//     49 DRD(13)         50 DRD(29)         51 DRD(14)
//     52 DRD(30)         53 DRD(15)         54 DRD(31)
//     55 IVcc3           56 RAS_            57 WE_
//     58 _SCANEN         59 DA_BCLK         60 Vss3
//     61 CPUCLK          62 IVss3           63 CAS_LL_
//     64 CAS_LM_         65 CAS_            66 CAS_UM_
//     67 CAS_UU_         68 DRA(0)          69 DRA(1)
//     70 BDRA(1)         71 _RAMEN          72 _REGEN
//     73 _ROMEN          74 _DBR            75 BWE_
//     76 IF_CLK          77 IF_DATA         78 IF_DIR
//     79 DA_LRCLK        80 IVcc2           81 Vcc2
//     82 DA_DATA         83 DA_C2PO         84 _INT2
//     85 _INT3           86 _INT6           87 _BLS
//     88 SUB_SCOR        89 SUB_CLK         90 SUB_DATA
//     91 SUB_WFCLK       92 _LED            93 _MUTE
//     94 Vss8            95 _FIRE_0         96 _FIRE_1
//     97 _KB_CLOCK       98 _KB_DATA        99 IOP_0
//    100 IOP_1          101 _BR            102 _BG
//    103 Vcc5           104 _BEER          105 _AS
//    106 _DS            107 R_W            108 SIZE_0
//    109 SIZE_1         110 _DSACK0        111 _DSACK1
//    112 Vss2           113 A(23)          114 A(22)
//    115 A(21)          116 A(20)          117 A(19)
//    118 A(18)          119 A(17)          120 A(16)
//    121 IVss2          122 _PUNT          123 A(15)
//    124 A(14)          125 A(13)          126 A(12)
//    127 A(11)          128 A(10)          129 A(9)
//    130 A(8)           131 Vss7           132 A(7)
//    133 A(6)           134 A(5)           135 A(4)
//    136 A(3)           137 A(2)           138 A(1)
//    139 A(0)           140 Vcc4           141 D(0)
//    142 D(1)           143 D(2)           144 D(3)
//    145 D(4)           146 D(5)           147 D(6)
//    148 D(7)           149 Vss6           150 D(8)
//    151 D(9)           152 D(10)          153 D(11)
//    154 D(12)          155 D(13)          156 D(14)
//    157 D(15)          158 _CPU           159 _RESET
//    160 IVcc1
//
// AKIKO IS MOST OF A CD32, which the table makes plain and nothing
// else here had said. Four jobs are on this package besides the three
// this core models:
//
//   a 32-bit chip RAM controller -- DRD(0:31), RAS_ (56), WE_ (57),
//             BWE_ (75), CAS_ (65) fanned out to CAS_LL_, CAS_LM_,
//             CAS_UM_, CAS_UU_ (63, 64, 66, 67), and DRA(0), DRA(1),
//             BDRA(1) (68-70). Which is Budgie's whole job on an
//             A1200, and is why a CD32 has no Budgie.
//
//   the selects -- _RAMEN (71), _REGEN (72), _BLS (87), _DBR (74),
//             _ROMEN (73), _PUNT (122), _CPU (158), _SCANEN (58).
//
//   I/O -- _FIRE_0, _FIRE_1 (95, 96), _KB_CLOCK, _KB_DATA (97, 98),
//             _LED (92), _MUTE (93), IOP_0, IOP_1 (99, 100) and the
//             three interrupt lines _INT2, _INT3, _INT6 (84-86). So a
//             CD32 without Akiko has no joystick buttons and no
//             keyboard either.
//
//   THE CD INTERFACE -- eleven pins in three groups, all on sheet 7,
//             which is titled SUBCODE/COMMAND I/F:
//
//               IF_CLK, IF_DATA, IF_DIR          (76, 77, 78)
//               SUB_SCOR, SUB_CLK, SUB_DATA, SUB_WFCLK  (88-91)
//               DA_BCLK, DA_LRCLK, DA_DATA, DA_C2PO (59, 79, 82, 83)
//
//             A pinout is not a protocol, but it is not nothing
//             either. Three wires and a direction is a SERIAL command
//             link, not a parallel port; the DA_ group is I2S plus the
//             C2 error pointer, straight out to the LC78835 DAC, so
//             the CD audio never passes through the CPU at all. What
//             is still unpublished is the register map -- see
//             doc/akiko.md.
//
// None of those four is modelled: this core is the C2P converter, the
// two NVRAM wires and the identification. The memory controller, the
// selects and the I/O are work not done rather than work blocked, and
// are recorded as such in doc/roadmap.md; the CD interface's register
// map is the one that is genuinely blocked.
//
// Package: 160 pins, numbered 1 to 160.
//
// DRIVE TYPES.
//
//   D[15:0]   tri-state. Akiko answers in $B8xxxx and shares the bus
//             with the whole machine. The chunky-to-planar port is read
//             in a tight loop -- it is the hot path of every CD32 3D
//             game -- so this is the bus driver that is exercised
//             hardest of any in the project, and one cycle of overlap
//             with the next master is a collision thousands of times a
//             frame rather than once a boot.
//
//   /DTACK    open drain. Akiko acknowledges its own cycles; so does
//             Gayle, so does Budgie, so does any card in the trapdoor.
//
//   SDA, SCL  open drain, BIDIRECTIONAL -- and here that is not a
//             choice this project made, it is what I2C IS. The two
//             lines are pulled up on the board; a device pulls one low
//             or lets it go, and nothing ever drives one high. A
//             push-pull driver on SDA shorts into the EEPROM's output
//             stage every time the EEPROM acknowledges a byte, which is
//             once per byte of every save game.
//
//             Both lines are read back AS PINS, which is what makes the
//             acknowledgement visible to software. See
//             doc/akiko.md#the-two-wires-to-the-nvram -- the core is
//             built around that distinction and this layer is where it
//             becomes physical.
//
// WHAT IS MISSING. The CD-ROM interface has no pads here because it has
// no core: it is a recorded gap for want of a specification, not for
// want of a wrapper. Its address range is decoded and reads zero, so a
// CD32 build sees a chip with no drive attached.
//
// The drive types the missing pins would need are, however, decided by
// the table and worth writing down before anybody builds them:
//
//   IF_DATA   tri-state, because IF_DIR is on the package. A chip with
//             a direction pin for a data wire drives that wire one way
//             at a time, which is the whole reason the pin exists.
//   IF_CLK    push-pull if Akiko is the master, which IF_DIR being an
//             Akiko pin suggests but does not prove.
//   SUB_*     inputs, all four: the drive generates subcode and its
//             clocks.
//   DA_*      push-pull outputs into one DAC, point to point. I2S has
//             no second driver on any of its wires.
//   the memory strobes, push-pull, as Budgie's are: a strobe with two
//             drivers is not a strobe. See rtl/budgie/budgie_pins.sv.
//   _DSACK0,  open drain, documented by the 68EC020 as wired-OR -- the
//   _DSACK1   same lines Gayle and the trapdoor drive.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module akiko_pins #(
    parameter logic [15:0] I2C_OFFSET  = 16'h0030,
    // THESE ARE BIT NUMBERS IN THE WORD, not in the byte, because
    // that is what akiko.sv indexes its 16-bit `din` with. They said
    // 7 and 6 here and were passed straight down, which put the
    // NVRAM's two wires eight bits below where the chip has them --
    // the same place in the BYTE a 68000 reads at $B80030 and the
    // wrong place in the word. Nothing caught it because no pad
    // layer in this repo had ever been compiled into anything; it
    // turned up the first time one was driven from C.
    parameter int          I2C_SCL_BIT = 15,
    parameter int          I2C_SDA_BIT = 14
) (
    input  var  logic         clk,
    input  var  logic         rst,

    // ---- the 68020's bus ----
    input  var  logic [23:1]  addr,
    input  var  logic         as_n,
    input  var  logic         rw,
    inout  tri   logic [15:0] d,          // tri-state

    output wire logic         dtack_n,    // open drain

    // ---- the NVRAM ----
    inout  tri   logic        sda,        // open drain, both ways
    inout  tri   logic        scl,        // open drain, both ways

    // ---- the chip RAM, whose strobes come from Alice ----
    //
    // In on three pins, out on five. One bank, so /RAS passes through:
    // a CD32 has 2 MB and nowhere to put more, which is the one
    // structural difference from Budgie's version of this job. All
    // push-pull -- a strobe with two drivers is not a strobe.
    input  var  logic [1:0]   siz,
    input  var  logic [1:0]   a1a0,
    // /RAMEN is not an input here: this chip DECODES it (see
    // akiko_decode below) and the memory controller consumes its own
    // output. One pin, one driver, and the block that needs to know
    // "this is a chip RAM cycle" is told by the block that decided it.
    input  var  logic         dbr_n,
    input  var  logic         bg_n,
    input  var  logic         ras_in_n,
    input  var  logic         cas_in_n,
    input  var  logic         we_in_n,
    input  var  logic         dra0_in,
    input  var  logic         dra1_in,
    output wire logic [3:0]   cas_lane_n,  // CAS_UU_, UM_, LM_, LL_
    output wire logic         ras_n,
    output wire logic         bwe_n,
    output wire logic         bdra1_out,

    // ---- the two 32-bit buses, D(0:31) and DRD(0:31) ----
    //
    // Tri-state, both, and never both driven: a buffer that drove each
    // way at once is a short circuit through two output stages. The
    // chip bus `d` above is the 16-bit view the registers are read
    // through; these are the 32-bit memory path.
    inout  tri   logic [31:0] d32,        // the CPU's
    inout  tri   logic [31:0] drd,        // the chip RAM's

    // ---- the console's I/O ----
    //
    // The two fire buttons are switches to ground, so they are inputs
    // and active low. The keyboard is the Amiga's two wires and is
    // OPEN DRAIN BOTH WAYS, read back as pins -- this is the
    // computer's end of what rtl/kbd6570/kbd6570_pins.sv is the
    // keyboard's end of. /LED and /MUTE are push-pull, one load each.
    input  var  logic         fire0_n,
    input  var  logic         fire1_n,
    inout  tri   logic        kb_clk,      // open drain, both ways
    inout  tri   logic        kb_dat,      // open drain, both ways
    output wire logic         led_n,
    output wire logic         mute_n,

    // ---- to Paula, open drain ----
    //
    // Three interrupt lines shared with every other source in the
    // machine. A chip that drove one high would fight Paula's pull-up
    // and whatever else was asserting at the time.
    output wire logic         int2_n,
    output wire logic         int3_n,
    output wire logic         int6_n,

    // What the unmodelled CD side would assert. See doc/akiko.md.
    input  var  logic [2:0]   int_set,

    // ---- the selects, push-pull, one load each ----
    //
    // /RAMEN and /REGEN go to Alice, who takes them as inputs (pins 25
    // and 23 of her symbol); /ROMEN to the ROM; /BLS to Alice as the
    // blitter slowdown. /PUNT, /CPU and /SCANEN come IN -- see
    // rtl/akiko/akiko_decode.sv, which has the evidence for each.
    output wire logic         ramen_n,
    output wire logic         regen_n,
    output wire logic         romen_n,
    output wire logic         bls_n,
    input  var  logic         punt_n,
    input  var  logic         cpu_in,
    input  var  logic         scanen_n,
    output wire logic         waiting,

    // ---- the drive's command and subcode channels ----
    //
    // IF_CLK and IF_DIR are push-pull: Akiko is the master of this
    // link, which is what having the direction pin means. IF_DATA is
    // TRI-STATE and that is the pin IF_DIR exists for -- one wire
    // driven from both ends at different times, and the only
    // arrangement in which neither end has to guess.
    output wire logic         if_clk,
    output wire logic         if_dir,
    inout  tri   logic        if_data,     // tri-state, both ways
    // Every subcode pin is an input: the drive generates subcode and
    // both its clocks.
    input  var  logic         sub_clk,
    input  var  logic         sub_data,
    input  var  logic         sub_wfclk,
    input  var  logic         sub_scor,

    // ---- the audio DAC ----
    //
    // Push-pull, all four, point to point into one LC78835. I2S has no
    // second driver on any of its wires, and DA_C2PO is a flag that
    // travels with its sample rather than a bus line.
    output wire logic         da_bclk,
    output wire logic         da_lrclk,
    output wire logic         da_data,
    output wire logic         da_c2po,

    // The samples, from whatever the unpublished register map feeds
    // them in through. See doc/akiko.md.
    input  var  logic [15:0]  cd_left,
    input  var  logic [15:0]  cd_right,
    input  var  logic         cd_c2,
    input  var  logic         cd_valid,
    output wire logic         cd_sample_req
);

    logic [15:0] dout;
    logic        dout_oe;
    logic        dtack_pull;
    logic        sda_pull, scl_pull;
    logic        int2_pull, int3_pull, int6_pull;

    akiko #(
        .I2C_OFFSET  (I2C_OFFSET),
        .I2C_SDA_BIT (I2C_SDA_BIT),
        .I2C_SCL_BIT (I2C_SCL_BIT)
    ) u_akiko (
        .clk        (clk),
        .rst        (rst),
        .addr       (addr),
        .as_n       (as_n),
        .rw         (rw),
        .din        (d),
        .dout       (dout),
        .dout_oe    (dout_oe),
        .dtack_pull (dtack_pull),
        .sda_pull   (sda_pull),
        .scl_pull   (scl_pull),
        // THE PINS, not the drives: a device holding SDA low during its
        // acknowledgement is the whole point of the protocol.
        .sda_in     (sda),
        .scl_in     (scl)
    );

    // ---- the chip RAM ------------------------------------------------
    logic [31:0] mem_cpu_dout, mem_ram_dout;
    logic        mem_cpu_doe;
    // One enable per half of the chip RAM bus: an Alice cycle to the
    // even word drives one half from the other. See akiko_mem.sv.
    logic [1:0]  mem_ram_doe;

    akiko_mem u_mem (
        .as_n       (as_n),
        .rw         (rw),
        .siz        (siz),
        .a1a0       (a1a0),
        .ramen_n    (ramen_n),
        .dbr_n      (dbr_n),
        .bg_n       (bg_n),
        .ras_in_n   (ras_in_n),
        .cas_in_n   (cas_in_n),
        .we_in_n    (we_in_n),
        .dra0_in    (dra0_in),
        .dra1_in    (dra1_in),
        .cas_lane_n (cas_lane_n),
        .ras_n      (ras_n),
        .bwe_n      (bwe_n),
        .bdra1_out  (bdra1_out),
        .cpu_din    (d32),
        .cpu_dout   (mem_cpu_dout),
        .cpu_doe    (mem_cpu_doe),
        .ram_din    (drd),
        .ram_dout   (mem_ram_dout),
        .ram_doe    (mem_ram_doe)
    );

    // ---- the console's I/O -------------------------------------------
    logic [15:0] io_dout;
    logic        io_dout_oe;
    logic        kb_clk_pull, kb_dat_pull;

    // The I/O registers live in Akiko's own window, so the select is
    // the same decode the core uses: $B8xxxx, this cycle, not a DMA
    // cycle of somebody else's.
    wire io_sel = (addr[23:16] == 8'hB8) & ~as_n;

    akiko_io u_io (
        .clk         (clk),
        .rst         (rst),
        .addr        ({7'h00, addr[8:1], 1'b0}),
        .sel         (io_sel),
        .we          (~rw),
        .din         (d),
        .dout        (io_dout),
        .dout_oe     (io_dout_oe),
        .fire0_n     (fire0_n),
        .fire1_n     (fire1_n),
        // THE PINS, not the drives: the keyboard drives these lines
        // and then this chip pulls KDAT low to acknowledge, so the
        // same wire changes hands mid-transaction.
        .kb_clk_in   (kb_clk),
        .kb_dat_in   (kb_dat),
        .kb_clk_pull (kb_clk_pull),
        .kb_dat_pull (kb_dat_pull),
        .led_n       (led_n),
        .mute_n      (mute_n),
        .int2_pull   (int2_pull),
        .int3_pull   (int3_pull),
        .int6_pull   (int6_pull),
        .int_set     (int_set)
    );

    // Two sources on the 16-bit register bus, and they must not
    // overlap: the core answers for the identification, the C2P port
    // and the NVRAM register, and `akiko_io` for its four. The
    // parameters that place them are what keeps them apart, which is
    // why the defaults are stated in doc/akiko.md as choices rather
    // than facts.
    // THE CORE'S CATCH-ALL ANSWERS FOR THE WHOLE WINDOW, so it has to
    // be LAST. akiko.sv decodes every offset in its range and reads
    // zero for the ones it does not implement -- deliberately, so a
    // probe sees a chip with nothing attached rather than a bus
    // timeout -- which means it overlaps both blocks here and wins
    // every priority it is given. With it first, the I/O block's
    // registers read zero for ever: a joypad button that is pressed
    // and a joypad button that is released look the same.
    //
    // Nothing caught this because no pad layer in this repo had ever
    // been compiled into anything. It turned up the first time one
    // was driven from C.
    assign d = io_dout_oe ? io_dout :
               cd_dout_oe ? cd_dout :
               dout_oe    ? dout    : 16'bz;

    assign d32 = mem_cpu_doe ? mem_cpu_dout : 32'bz;
    assign drd[31:16] = mem_ram_doe[1] ? mem_ram_dout[31:16] : 16'bz;
    assign drd[15:0]  = mem_ram_doe[0] ? mem_ram_dout[15:0]  : 16'bz;

    // ---- the decode ---------------------------------------------------
    logic        overlay_out;

    akiko_decode u_decode (
        .clk         (clk),
        .rst         (rst),
        .a           (addr[23:16]),
        .as_n        (as_n),
        .bg_n        (bg_n),
        .dbr_n       (dbr_n),
        .punt_n      (punt_n),
        .scanen_n    (scanen_n),
        .cpu_in      (cpu_in),
        .addr        ({7'h00, addr[8:1], 1'b0}),
        .sel         (io_sel),
        .we          (~rw),
        .din         (d),
        .ramen_n     (ramen_n),
        .regen_n     (regen_n),
        .romen_n     (romen_n),
        .bls_n       (bls_n),
        .waiting     (waiting),
        .overlay_out (overlay_out)
    );

    // ---- the drive ----------------------------------------------------
    logic [15:0] cd_dout;
    logic        cd_dout_oe;
    logic        if_data_out, if_data_oe;

    akiko_cd u_cd (
        .clk         (clk),
        .rst         (rst),
        .addr        ({7'h00, addr[8:1], 1'b0}),
        .sel         (io_sel),
        .we          (~rw),
        .din         (d),
        .dout        (cd_dout),
        .dout_oe     (cd_dout_oe),
        .if_clk      (if_clk),
        .if_dir      (if_dir),
        // THE PIN, not the drive: on a receive the wire belongs to the
        // drive and this chip must read what the drive put there.
        .if_data_in  (if_data),
        .if_data_out (if_data_out),
        .if_data_oe  (if_data_oe),
        .sub_clk     (sub_clk),
        .sub_data    (sub_data),
        .sub_wfclk   (sub_wfclk),
        .sub_scor    (sub_scor),
        .cmd_busy    (),
        .sub_ready   ()
    );

    akiko_i2s u_i2s (
        .clk        (clk),
        .rst        (rst),
        .left       (cd_left),
        .right      (cd_right),
        .c2         (cd_c2),
        .valid      (cd_valid),
        .sample_req (cd_sample_req),
        .da_bclk    (da_bclk),
        .da_lrclk   (da_lrclk),
        .da_data    (da_data),
        .da_c2po    (da_c2po)
    );

    assign if_data = if_data_oe ? if_data_out : 1'bz;

    // The overlay is this chip's because the CD32 has no CIA. It is
    // used inside akiko_decode, which is the only thing that needs it;
    // named here so that "nothing else consumes this" is a statement.
    wire _unused_ovl = overlay_out;

    // Pull low or let go; never drive high. See doc/pads.md.
    assign dtack_n = dtack_pull ? 1'b0 : 1'bz;
    assign sda     = sda_pull   ? 1'b0 : 1'bz;
    assign scl     = scl_pull   ? 1'b0 : 1'bz;
    assign kb_clk  = kb_clk_pull ? 1'b0 : 1'bz;
    assign kb_dat  = kb_dat_pull ? 1'b0 : 1'bz;
    assign int2_n  = int2_pull ? 1'b0 : 1'bz;
    assign int3_n  = int3_pull ? 1'b0 : 1'bz;
    assign int6_n  = int6_pull ? 1'b0 : 1'bz;

endmodule

`default_nettype wire
