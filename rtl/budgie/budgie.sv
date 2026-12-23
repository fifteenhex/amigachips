// budgie.sv - Budgie, the A1200's bus controller.
//
// The A1200 has a 32-bit CPU (a 68EC020) and a 16-bit chipset, no Zorro
// bus, and Gayle for its IDE and PCMCIA. What is left for Budgie is the
// job Fat Gary does on an A3000 -- decode the address, say how wide the
// thing being addressed is, and end the cycle -- plus the one thing Fat
// Gary does not have to do, because an A3000's CPU has Ramsey and a
// 32-bit memory of its own:
//
//   HOLDING THE CPU OFF THE CHIP BUS WHILE ALICE HAS IT, and
//   FANNING ALICE'S CHIP RAM STROBES OUT INTO BYTE LANES AND BANKS.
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
// THE PIN TABLE IS WHAT SAYS THE SECOND JOB EXISTS. The A1200 Rev 2
// schematic's U20 has D(0:31) AND DRD(0:31) -- the CPU's bus and the
// chip RAM's, both 32 bits -- with CAS_LL_, CAS_LM_, CAS_UM_, CAS_UU_,
// RAS_0_, RAS_1_, BWE_ and OEB_ going out, and _CAS, _RAS and _DWE
// coming IN from Alice. So the memory is Alice's, as it is on every
// Amiga: what Budgie does is split her single /CAS into the four byte
// lanes of a 32-bit word and her single /RAS into two banks, and turn
// the data buffers round.
//
// That is also the answer to a question this file used to get wrong.
// It called itself "a decoder: no registers, no data bus", which the
// 64 data pins contradict -- and the reason AGA's chip RAM can feed
// Lisa's 32-bit bus (see doc/denise_lisa.md) is that the memory itself
// is 32 bits wide. A 68EC020 writing one byte of it needs exactly one
// /CAS, which is what these four pins are for.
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
    parameter int ROM_32BIT = 1,

    // Which address bit picks the chip RAM bank. 2 MB in two banks of
    // 1 MB puts it at A20; a 1 MB machine has one bank and the bit does
    // not matter. UNVERIFIED, as Ramsey's is.
    parameter int BANK_BIT = 20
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

    // ---- the chip RAM, whose strobes come from Alice ----
    //
    // Alice runs the memory; these arrive from her and go out again
    // per lane and per bank. A refresh is hers too -- two refreshers
    // on one array would be two row counters disagreeing -- so there
    // is no refresh timer here.
    input  var logic        ras_in_n,
    // DRA(0) (pin 29), ALICE'S LOWEST WORD-ADDRESS BIT, and the whole
    // reason this chip has one DRAM address pin where Alice has ten.
    // See the note on the halves further down: a 32-bit array does not
    // need it as an address, and the chip in the middle needs it to
    // know WHICH HALF of the 32-bit word Alice is talking to.
    input  var logic        dra0,
    input  var logic        cas_in_n,
    input  var logic        we_in_n,

    // The 68EC020's transfer size and the two low address bits, which
    // between them say WHICH BYTES of the long word this cycle wants.
    input  var logic [1:0]  siz,          // SIZ1, SIZ0; 00 means four
    input  var logic [1:0]  a1a0,
    input  var logic        rw,           // 1 = read, as the CPU drives it

    output var logic [3:0]  cas_lane_n,   // CAS_UU_, UM_, LM_, LL_
    output var logic        cas_xx_n,     // the fifth one; see below
    output var logic [1:0]  ras_bank_n,   // RAS_1_, RAS_0_
    output var logic        bwe_n,        // the byte write strobe
    output var logic        oeb_n,        // the data buffers' enable

    // ---- the two 32-bit data buses ----
    //
    // D(0:31) to the CPU and DRD(0:31) to the chip RAM, which the pin
    // table has as separate pins -- so the chip is a buffer between
    // them as well as a decoder, and the buffer has a direction.
    //
    // As everywhere else in this project the two halves of each
    // bidirectional bus are separate ports and the pad layer joins
    // them: `*_in` is what the pins carry and `*_out` what this chip
    // drives, with an enable each.
    input  var logic [31:0] cpu_din,
    output var logic [31:0] cpu_dout,
    output var logic        cpu_doe,
    input  var logic [31:0] ram_din,
    output var logic [31:0] ram_dout,
    // ONE ENABLE PER HALF, because the two halves of this bus are not
    // always driven together: an Alice cycle to the upper half joins
    // them, one driving the other. [1] is DRD(31:16) and [0] is
    // DRD(15:0).
    output var logic [1:0]  ram_doe,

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

    // The custom chips are 16 bits because Alice's bus is; Gayle's IDE
    // window is 16 bits because ATA is; PCMCIA memory space is 16 bits.
    wire answers_16 = page_rga | page_gayle
                    | page_pcm_m
                    | ((ROM_32BIT == 0) & (page_rom | page_extrom | overlay));

    // CHIP RAM IS A 32-BIT PORT TO THE CPU, and this chip's own data path
    // is what says so: D(0:31) and DRD(0:31) are joined straight through
    // (cpu_dout = ram_din below, no swap), and the memory holds the odd
    // word of a long on DRD(15:0). A 68020 told "16 bits" takes every
    // word from D(31:16), so a CPU read of the odd word would get the
    // even one. Alice's bus being sixteen bits is about HER cycles, which
    // DRA(0) steers into a half (below); the CPU's cycle is the whole
    // long. (This answered 16 until the A1200 board in smol68k ran
    // Kickstart through it: doc/budgie.md, "The CPU's port into chip RAM".)
    //
    // The ROM is 32 bits wide on an A1200, which is why it is faster
    // than an A600's. A trapdoor card's RAM answers for itself.
    wire answers_32 = (page_chip & ~overlay)
                    | ((ROM_32BIT != 0) & (page_rom | page_extrom | overlay));

    always_comb begin
        if (!cycle || held)      dsack_n = SZ_NONE;
        else if (answers_8)      dsack_n = SZ_8;
        else if (answers_16)     dsack_n = SZ_16;
        else if (answers_32)     dsack_n = SZ_32;
        else                     dsack_n = SZ_NONE;
    end


    // ---- the byte lanes -------------------------------------------------------
    //
    // A 68020-family cycle says how many bytes it wants (SIZ) and where
    // they start (A1, A0), and the four lanes of a 32-bit memory follow
    // from the pair. SIZ = 00 means four bytes, which is the encoding
    // that catches people out.
    //
    //   offset 0, four bytes -> all four lanes
    //   offset 1, one byte   -> the second lane only
    //   offset 3, two bytes  -> the last lane, and the transfer is
    //                           finished by a second cycle at offset 0
    //
    // The CPU does the splitting of an unaligned access itself; what
    // this has to get right is the lanes of the cycle in front of it.
    wire [2:0] bytes = (siz == 2'b00) ? 3'd4 : 3'(siz);

    logic [3:0] lanes;
    always_comb begin
        lanes = 4'b0000;
        for (int b = 0; b < 4; b++)
            // Lane b is wanted when it is at or after the first byte
            // and before the end of the transfer. Written as a window
            // rather than a table because a table of sixteen cases is
            // sixteen chances to mistype one.
            if (3'(b) >= 3'({1'b0, a1a0}) && 3'(b) < 3'({1'b0, a1a0}) + bytes)
                lanes[b] = 1'b1;
    end

    // ---- ALICE'S CYCLES TAKE TWO LANES, AND DRA(0) SAYS WHICH TWO ---------
    //
    // This is what the one DRA pin is for, and the A1200 Rev 2
    // schematic settles it by pin count alone:
    //
    //   * ALICE'S CHIP RAM DATA BUS IS SIXTEEN BITS. Its DRD15..DRD0
    //     are pins 83, 84 and 1..14 of the 84-pin package, and there
    //     are no DRD16..DRD31 on it.
    //   * THIS CHIP'S IS THIRTY-TWO -- DRD(31:0), pins 37..71 -- and it
    //     has four /CAS byte lanes and two /RAS banks. The array is
    //     four 512Kx8 DRAMs: 2 MB, 32 bits wide.
    //   * ALICE SUPPLIES TEN ADDRESS BITS, DRA0-DRA9, and a 32-bit
    //     array of that size needs nine columns and ten rows -- NINETEEN
    //     of Alice's twenty word-address bits. The twentieth, the
    //     LOWEST, is not an address to that array at all.
    //   * AND THIS CHIP HAS EXACTLY ONE DRA PIN: DRA(0), pin 29.
    //
    // So every Alice access is SIXTEEN BITS to a thirty-two bit memory,
    // and DRA(0) is which half. (That it is sixteen bits also settles
    // what an AGA wide fetch is on this machine: several 16-bit
    // accesses inside one slot, which is how agnus_bpldma.sv and
    // agnus_sprdma.sv already fetch -- see doc/agnus_alice.md.)
    //
    // THE LANES MATTER MOST ON A WRITE. A read that strobed all four
    // lanes would be harmless -- the other half's data goes nowhere --
    // but a WRITE that strobed all four would write Alice's word into
    // the half she addressed AND the neighbouring word, so every blit,
    // every disk sector and every copper MOVE into chip RAM would
    // destroy the word next to it. That is the bug this closes.
    //
    // WHICH two lanes. The 68000 family is BIG-ENDIAN, so the word at
    // the LOWER address is the one in D31-D16: Alice's lowest
    // word-address bit CLEAR means the upper half of the long word.
    // And `active` is indexed by BYTE OFFSET, not by bit position --
    // offset 0 is the top byte, which is the 68020's convention and the
    // reason CAS_UU is `cas_lane_n[3]` below -- so the upper half is
    // offsets 0 and 1 and the lower half offsets 2 and 3.
    wire alice = ~dbr_n;
    wire [3:0] alice_lanes = dra0 ? 4'b1100   // D15-D0:  offsets 2, 3
                                  : 4'b0011;  // D31-D16: offsets 0, 1
    wire [3:0] active = alice ? alice_lanes : lanes;

    // Lane 3 is the TOP byte, D31-D24, which is the one a byte access
    // at offset 0 uses: a 68020 puts the first byte of a transfer on
    // the high lanes. CAS_UU is therefore lane 3 and CAS_LL is lane 0,
    // which is the order the pin names are in.
    for (genvar b = 0; b < 4; b++) begin : g_lane
        assign cas_lane_n[b] = cas_in_n | ~active[3 - b];
    end

    // ---- the banks ------------------------------------------------------------
    //
    // Two /RAS pins, so two banks, selected by one address bit. WHICH
    // bit depends on how much chip RAM is fitted -- 2 MB in two banks
    // of 1 MB puts it at A20 -- and it is a parameter for the same
    // reason Ramsey's is.
    wire bank = a[BANK_BIT];

    assign ras_bank_n[0] = ras_in_n | bank;
    assign ras_bank_n[1] = ras_in_n | ~bank;

    // The write strobe passes through: it is Alice's, and what this
    // chip contributes to a write is which lanes it lands in.
    assign bwe_n = we_in_n;

    // CAS_XX_ (pin 19), the FIFTH /CAS where a 32-bit word needs four,
    // and the reading is in the name. The others are byte positions --
    // LL, LM, UM, UU, lower and upper -- and XX is not a position: it
    // is the don't-care. So this is Alice's /CAS with NO LANE GATING,
    // which is what an access whose lanes do not matter needs, and the
    // access that does not care about lanes is a REFRESH. Alice does
    // refresh DMA; CAS-before-RAS refresh strobes every column and
    // addresses none.
    //
    // That is an inference from one pin name against four others, and
    // it is in doc/budgie.md's open questions as such. What is not an
    // inference is that the pin must be DRIVEN: an undriven /CAS on a
    // DRAM array floats, and a floating strobe is worse than a wrong
    // one because it is intermittent.
    assign cas_xx_n = cas_in_n;

    // The data buffers face the CPU while it has the bus and are off
    // while Alice has it -- she talks to the memory directly. This one
    // is not the select's condition: OEB is on for every CPU cycle on
    // the chip bus, not only the chip RAM's.
    assign oeb_n = ~(bgack_n & dbr_n & ~as_n);


    // ---- the data path --------------------------------------------------------
    //
    // A buffer with a direction, and the direction is R/W: on a read
    // the memory drives and the CPU listens, on a write the other way
    // round. Only ONE side is ever driven, which is the whole of the
    // safety requirement -- two drivers on one bus is a short circuit
    // through two output stages, not a wrong answer.
    //
    // CHIP RAM ONLY, and `chipram_n` carries the rest of the
    // conditions already: it is deasserted while another master has
    // the bus, while there is no cycle, and -- through `held` -- while
    // Alice is using the chip bus. Testing /DBR again here would be
    // the same condition twice, which is a statement no mutation can
    // contradict; the select is where that decision is made and this
    // follows it.
    //
    // The direction matters more than the gate: a buffer that turned
    // on for a ROM cycle would drive the chip RAM's bus during an
    // access that has nothing to do with it.
    wire ram_cycle = ~chipram_n;

    // ---- AND THE TWO HALVES OF THE CHIP RAM BUS ---------------------------
    //
    // WHICH HALF ALICE'S OWN PINS ARE ON is a separate question from
    // which half she is addressing, and the A1200 schematic answers it
    // in the same way it answered Fat Gary's one data pin: with the
    // BUS INDEX COLUMN. Her DRD15..DRD0 (pins 83, 84 and 1..14) tap the
    // DRD(31:0) bus at indices 31 down to 16, so **Alice is wired to
    // the HIGH half** -- the same half big-endian puts the EVEN word
    // in. Rendered with tools/pdf_crop.py, because the text layer gives
    // the symbol's own pin names and not the nets they land on; see
    // tools/README.md on when a symbol has to be looked at.
    //
    // So her cycle to the EVEN word needs nothing from this chip: she
    // and the memory are already connected. The ODD word is the one
    // that needs work, and what it needs is this chip joining the two
    // halves of its own DRD bus in the direction the cycle has:
    //
    //   Alice reads the odd word    DRD(15:0)  -> DRD(31:16)
    //   Alice writes the odd word   DRD(31:16) -> DRD(15:0)
    //
    // The direction comes from Alice's own write strobe, since she
    // drives no SIZ or R/W to this chip -- WE_ in, BWE_ out.
    wire alice_odd       = alice & dra0;
    wire alice_odd_read  = alice_odd &  we_in_n;   // memory -> Alice
    wire alice_odd_write = alice_odd & ~we_in_n;   // Alice  -> memory

    assign cpu_doe  = ram_cycle &  rw;      // a read: memory to CPU

    // A CPU write drives both halves; an Alice cycle to the odd word
    // drives ONE of them, from the other.
    assign ram_doe[1] = (ram_cycle & ~rw) | alice_odd_read;
    assign ram_doe[0] = (ram_cycle & ~rw) | alice_odd_write;

    assign cpu_dout = ram_din;
    assign ram_dout = alice_odd_read  ? {ram_din[15:0], 16'h0000}
                    : alice_odd_write ? {16'h0000, ram_din[31:16]}
                                      : cpu_din;

endmodule

`default_nettype wire
