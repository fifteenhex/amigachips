// budgie.sv - Budgie, the A1200's bus controller.
//
// The A1200 has a 32-bit CPU (a 68EC020) and a 16-bit chipset, no Zorro
// bus, and Gayle for its IDE and PCMCIA. What is left for Budgie is the
// job Fat Gary does on an A3000 -- decode the address, say how wide the
// thing being addressed is, and end the cycle -- plus the one thing Fat
// Gary does not have to do, because an A3000's CPU has Ramsey and a
// 32-bit memory of its own:
//
//   HOLDING THE CPU OFF THE CHIP BUS WHILE ALICE HAS IT.
//
// In an A1200 the chip RAM is the only RAM there is unless somebody has
// fitted a trapdoor card, so every CPU access goes through a bus that
// the chipset is also using. Alice asserts /DBR -- "data bus request" --
// while it is using the bus for DMA, and for as long as that is true a
// CPU access to anything on the chip bus must WAIT. That is what makes
// an A1200 slow down when the display gets wide, and it is the one
// behaviour in this chip that software can feel.
//
// An access to ROM, or to a trapdoor card's fast RAM, does NOT wait:
// those are not on the chip bus. A core that held every cycle off would
// make a machine with fast RAM no faster than one without, which is the
// kind of fault that gets blamed on the expansion.
//
// PORT SIZES. As on an A3000 -- see doc/fatgary.md for the encoding and
// for why getting a width wrong does not fail cleanly.
//
// UNVERIFIED: almost every boundary. The A1200's memory map is the
// published Amiga one in its 24-bit part, and that part is solid; where
// the trapdoor RAM and the clock port sit, and how wide the ROM is, are
// parameters with the commonly cited defaults. doc/budgie.md says so
// register by register. Note also that this chip is sometimes said to
// be in the A4000 as well, which is not reflected here.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module budgie #(
    // The trapdoor expansion's window. UNVERIFIED: $08000000 is the
    // usual figure for an A1200 accelerator's fast RAM.
    parameter logic [31:24] FAST_RAM_BASE = 8'h08,
    parameter logic [31:24] FAST_RAM_TOP  = 8'h0F,

    // The ROM's width. The A1200's Kickstart is usually described as
    // 32 bits wide, which is why it is faster than an A600's; set this
    // to 0 for a 16-bit ROM.
    parameter int ROM_32BIT = 1
) (
    // NO CLOCK. There is no state in this chip: every output is a
    // function of the address, the strobes and /DBR. Adding a clock
    // "because the others have one" would mean an input with nothing
    // to do and a reset with nothing to reset. If a bus timeout turns
    // out to belong here -- see doc/budgie.md -- it will need one, and
    // that is the right time to add it.

    // ---- the 68EC020's bus ----
    input  var logic [31:0] a,
    input  var logic        as_n,
    input  var logic        bgack_n,

    // ---- the chipset ----
    input  var logic        dbr_n,        // Alice is using the chip bus
    input  var logic        ovl,          // ROM over address 0

    // ---- selects ----
    output var logic        chipram_n,
    output var logic        fastram_n,
    output var logic        rom_n,
    output var logic        extrom_n,
    output var logic        rga_n,        // the custom chips
    output var logic        ciaa_n,
    output var logic        ciab_n,
    output var logic        gayle_n,      // $DAxxxx: IDE and the card
    output var logic        gayle_id_n,   // $DE1000: the ID register
    output var logic        pcmcia_mem_n,
    output var logic        pcmcia_io_n,
    output var logic        clockport_n,

    // ---- cycle termination ----
    output var logic [1:0]  dsack_n,      // {DSACK1, DSACK0}

    // ---- and what the CPU is told while it waits ----
    output var logic        waiting       // this cycle is held off
);

    wire [7:0] a31_24 = a[31:24];
    wire [7:0] a23_16 = a[23:16];

    wire in_24bit = (a31_24 == 8'h00);

    // The 24-bit part of the map, which every Amiga shares.
    wire page_chip   = in_24bit & (a23_16 <= 8'h1F);              // 2 MB
    wire page_pcm_m  = in_24bit & (a23_16 >= 8'h60) & (a23_16 <= 8'h9F);
    wire page_pcm_io = in_24bit & (a23_16 >= 8'hA0) & (a23_16 <= 8'hA7);
    wire page_cia    = in_24bit & (a23_16 == 8'hBF);
    wire page_clock  = in_24bit & (a23_16 == 8'hD8);
    wire page_gayle  = in_24bit & (a23_16 == 8'hDA);
    wire page_gid    = in_24bit & (a23_16 == 8'hDE) & (a[15:12] == 4'h1);
    wire page_rga    = in_24bit & (a23_16 == 8'hDF);
    wire page_extrom = in_24bit & (a23_16 >= 8'hF0) & (a23_16 <= 8'hF7);
    wire page_rom    = in_24bit & (a23_16 >= 8'hF8);

    wire page_fast = (a31_24 >= FAST_RAM_BASE) & (a31_24 <= FAST_RAM_TOP);

    // The overlay, as on every other Amiga: after reset the ROM appears
    // over the bottom of memory so the CPU can fetch its vectors, and
    // the bit lives in CIA-A.
    wire overlay = ovl & in_24bit & (a23_16 <= 8'h07);

    wire cycle = ~as_n & bgack_n;

    // ---- the chip bus, and who has it ---------------------------------------
    //
    // These are the selects that go through the chip bus and therefore
    // have to wait for Alice.
    wire on_chip_bus = page_chip | page_rga | page_cia;

    // /DBR is Alice saying it is using the bus. A CPU access to the
    // chip bus waits for as long as that is true -- and "waits" means
    // the selects are NOT asserted and the cycle is NOT acknowledged.
    // Asserting the selects and merely withholding the acknowledgement
    // would put the custom chips' addresses on the bus while Alice is
    // using it.
    wire held = cycle & on_chip_bus & ~dbr_n;

    assign waiting = held;

    wire go = cycle & ~held;

    assign chipram_n    = ~(go & page_chip & ~overlay);
    assign fastram_n    = ~(go & page_fast);
    assign rom_n        = ~(go & (page_rom | overlay));
    assign extrom_n     = ~(go & page_extrom);
    assign rga_n        = ~(go & page_rga);
    assign gayle_n      = ~(go & page_gayle);
    assign gayle_id_n   = ~(go & page_gid);
    assign pcmcia_mem_n = ~(go & page_pcm_m);
    assign pcmcia_io_n  = ~(go & page_pcm_io);
    assign clockport_n  = ~(go & page_clock);

    // The two CIAs share a page and are told apart by A12 and A13,
    // which is a 74LS32 on an A500 and is in the chip here.
    assign ciaa_n = ~(go & page_cia & ~a[12]);
    assign ciab_n = ~(go & page_cia & ~a[13]);

    // ---- port sizes ---------------------------------------------------------
    localparam logic [1:0] SZ_8    = 2'b10;   // {DSACK1, DSACK0}
    localparam logic [1:0] SZ_16   = 2'b01;
    localparam logic [1:0] SZ_32   = 2'b00;
    localparam logic [1:0] SZ_NONE = 2'b11;

    // The clock port and the PCMCIA I/O space are 8 bits: both are
    // there for peripherals that were 8-bit parts.
    wire answers_8  = page_cia | page_clock | page_pcm_io | page_gid;

    // Chip RAM and the custom chips are 16 bits because Alice's bus is;
    // Gayle's IDE window is 16 bits because ATA is; PCMCIA memory space
    // is 16 bits.
    wire answers_16 = (page_chip & ~overlay) | page_rga | page_gayle
                    | page_pcm_m
                    | ((ROM_32BIT == 0) & (page_rom | page_extrom | overlay));

    // The ROM is 32 bits wide on an A1200, which is why it is faster
    // than an A600's. A trapdoor card's RAM answers for itself.
    wire answers_32 = (ROM_32BIT != 0)
                    & (page_rom | page_extrom | overlay);

    always_comb begin
        if (!cycle || held)      dsack_n = SZ_NONE;
        else if (answers_8)      dsack_n = SZ_8;
        else if (answers_16)     dsack_n = SZ_16;
        else if (answers_32)     dsack_n = SZ_32;
        else                     dsack_n = SZ_NONE;
    end

endmodule

`default_nettype wire
