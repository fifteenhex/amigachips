// gary5719.sv - Gary, the A500/A2000 address decoder and bus controller.
//
// Gary is the smallest useful chip in an Amiga and the one that decides
// whether the machine comes up at all. It turns the 68000's address and
// strobes into chip selects, terminates every bus cycle with /DTACK so
// the CPU cannot hang on empty address space, asks for a 6800-style
// cycle when the CPU touches the CIAs, drives the video-bus buffers,
// and buffers three floppy signals on its way past.
//
// SOURCE. Everything here is from the Commodore *A500/A2000 Gary
// Specification* (the gary.txt mirrored in Dave Haynie's document
// archive), cross-checked against minimig's gary.v for the ranges the
// specification states inconsistently. Where the two disagree, or where
// the specification contradicts itself, the choice is marked UNVERIFIED
// below and in doc/gary5719.md. This matters more for Gary than for
// most chips: a decode boundary that is wrong by one address bit
// produces a machine that boots and then corrupts one region of memory.
//
// WHAT IT CANNOT SEE. Gary only receives A17..A23 -- seven address
// lines. So its finest decode granularity is 128 KB, and every select
// it produces is a 128 KB window. Finer selection is done elsewhere:
// the CIAs' own /CS pins are made externally from /VMA AND A12 (CIA-A)
// or A13 (CIA-B) by a 74LS32, and the custom chips decode the low
// address bits themselves. A recreation that decoded $BFE001 exactly
// would be wrong, not better.
//
// QUAL. The specification defines a qualifier used by the RAM, register
// and ROM selects:
//
//     "QUAL is true only when NAS is asserted and both NDTACK and NOVR
//      are deasserted."
//
// The /DTACK term makes QUAL self-clearing: once Gary has acknowledged
// the cycle, the selects drop. That is reproduced here, and it is the
// reason `dtack_n` is read back into the decode rather than simply
// driven out.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module gary5719 (
    input  var logic        clk,        // the FPGA's clock

    // ---- 68000 bus ----
    input  var logic [23:17] a,         // pins 39..33: A23..A17
    input  var logic        as_n,       // pin 13: /AS
    input  var logic        uds_n,      // pin 11: /UDS
    input  var logic        lds_n,      // pin 10: /LDS
    input  var logic        prw,        // pin 12: 0 = CPU write
    input  var logic        bgack_n,    // pin 14: /BGACK
    input  var logic        dbr_n,      // pin 15: /DBR, chipset has the bus
    input  var logic        ovr_n,      // pin 29: /OVR, external override
    input  var logic        ovl,        // pin 30: ROM over address 0
    input  var logic        xrdy,       // pin 31: external ready
    input  var logic        exp_n,      // pin 32: expansion RAM present

    // ---- clocks, as inputs (C1 and C3 are 3.57 MHz in quadrature) ----
    input  var logic        c1,         // pin 28
    input  var logic        c3,         // pin 27
    input  var logic        cdac_n,     // pin 26: 7.14 MHz

    // ---- selects ----
    output var logic        rame_n,     // pin 20: video RAM (incl. expansion)
    output var logic        rome_n,     // pin 21: on-board ROM
    output var logic        rgae_n,     // pin 18: custom chip registers
    output var logic        bls_n,      // pin 19: blitter slowdown
    output var logic        vpa_n,      // pin 2:  6800-style cycle wanted
    output var logic        rtcr_n,     // pin 22: RTC read
    output var logic        rtcw_n,     // pin 23: RTC write

    // ---- video bus buffers ----
    output var logic        cdr_n,      // pin 3:  enable read buffers
    output var logic        cdw_n,      // pin 4:  enable output buffers
    output var logic        c4,         // pin 25: read latch enable

    // ---- cycle termination ----
    output var logic        dtack_pull, // pin 43: /DTACK, open drain
    output var logic        reset_pull, // pin 41: /RESET, open drain
    output var logic        halt_pull,  // pin 42: /HALT, tri-state
    input  var logic        kres_n,     // pin 5:  power-up / keyboard reset

    // ---- floppy signals, buffered straight through ----
    input  var logic        mtr_n,      // pin 7:  disk motor enable
    input  var logic        dkwd_n,     // pin 8:  disk write data
    input  var logic        dkwe,       // pin 9:  disk write enable (active HIGH)
    input  var logic        sel0_n,     // pin 16: undefined in the spec
    output var logic        mtrxd,      // pin 47: buffered /MTR
    output var logic        dkwdb,      // pin 45: buffered write data
    output var logic        dkweb,      // pin 44: buffered write enable
    output var logic        mtr0d       // pin 46: latched drive 0 motor
);

    // ---- bank decode ---------------------------------------------------
    //
    // Straight from the specification's table. These are 2 MB banks, so
    // only A23..A21 are involved.
    //
    //   000000-1FFFFF  BANK0   chip RAM
    //   200000-9FFFFF  BANK1-4
    //   A00000-BFFFFF  BANK5   (the CIAs live in here)
    //   C00000-DFFFFF  BANK6   (slow RAM, RTC, custom registers)
    //   E00000-FFFFFF  BANK7   (ROM)
    wire bank0 = (a[23:21] == 3'b000);
    wire bank5 = (a[23:21] == 3'b101);
    wire bank6 = (a[23:21] == 3'b110);

    // ---- ROM -----------------------------------------------------------
    //
    // UNVERIFIED BOUNDARY. The specification's table gives the ROM as
    // "E00000-E7FFFF" and "FB0000-FFFFFF". The second cannot be right as
    // written: $FB0000 is not on a 128 KB boundary, and Gary has no
    // address line below A17 to decode it with. The A500's Kickstart is
    // a 512 KB part at $F80000-$FFFFFF, and minimig decodes exactly that
    // (`cpu_address_in[23:19]==5'b1111_1`), so that is what is used here.
    wire rom_lo = (a[23:19] == 5'b11100);   // $E00000-$E7FFFF, extended ROM
    wire rom_hi = (a[23:19] == 5'b11111);   // $F80000-$FFFFFF, Kickstart

    // The overlay. OVL comes from CIA-A PA0 and is set at reset so the
    // CPU fetches its reset vector from ROM at address 0; Kickstart
    // clears it early in the boot, after which address 0 is chip RAM.
    // Without this an Amiga cannot start, and with it stuck the machine
    // has no chip RAM.
    //
    // The specification is self-contradictory here -- its decode table
    // credits the 000000-1FFFFF-to-ROM switch to OVR while section 2.4
    // credits it to OVL, and it uses both spellings for the override
    // pin. OVL is the one wired to a port line and the one that does
    // this in a real machine, which the CIA-A PA0 wiring and minimig
    // both confirm.
    wire rom_overlay = ovl & bank0;

    wire rom_range = rom_lo | rom_hi | rom_overlay;

    // ---- the qualifier -------------------------------------------------
    //
    // "QUAL is true only when NAS is asserted and both NDTACK and NOVR
    //  are deasserted."
    wire qual = ~as_n & dtack_n_int & ovr_n;

    // ---- selects -------------------------------------------------------
    //
    // Chip RAM, unless the overlay has put ROM there. The specification
    // has /RAME cover expansion RAM too; /EXP is pulled up on the board
    // and grounded by an expansion card.
    //
    // UNVERIFIED: the exact expansion-RAM window. The specification
    // gives "C00000-C7FFFF ERAM (expansion RAM, qualified by GO)" and
    // never defines GO, so only the $C00000-$C7FFFF range is decoded and
    // the undefined qualifier is ignored.
    wire eram_range = (a[23:19] == 5'b11000) & ~exp_n;
    wire ram_range  = (bank0 & ~ovl) | eram_range;

    assign rame_n = ~(ram_range & qual);

    // ROM is read-only: "NROME is asserted when NROM is decoded, the
    // cycle is a read, NAS is asserted, and override is not active." A
    // write into ROM space must not assert it, or a stray write would
    // drive the ROM's outputs against the CPU's.
    assign rome_n = ~(rom_range & qual & prw);

    // Custom chip registers.
    //
    // UNVERIFIED BOUNDARY. The specification names /RGAE but its table
    // does not give the range. The custom chips answer at $DFF000-$DFFFFF
    // with mirrors below; at Gary's 128 KB granularity the narrowest
    // window containing that is $DE0000-$DFFFFF.
    wire reg_range = (a[23:17] == 7'b1101111);
    assign rgae_n = ~(reg_range & qual);

    // "NBLS is asserted when the CPU is in the BANK6 area and drives the
    // blitter slowdown input." Note it is NOT qualified by QUAL in the
    // specification's wording, and is not qualified here.
    assign bls_n = ~bank6;

    // The RTC read and write enables.
    //
    // UNVERIFIED BOUNDARY. The specification's table gives
    // "D80000-DB0000 NNAC (non-auto-config, for the RTC)" -- a range
    // whose end is not a boundary Gary can decode and which does not
    // contain $DC0000, where an A500's clock actually is. minimig puts
    // the RTC at $DC0000-$DCFFFF; at 128 KB granularity that is
    // $DC0000-$DDFFFF.
    wire rtc_range = (a[23:17] == 7'b1101110);
    assign rtcr_n = ~(rtc_range & qual &  prw);
    assign rtcw_n = ~(rtc_range & qual & ~prw);

    // ---- /VPA: the CIAs -------------------------------------------------
    //
    // "Valid peripheral address: requests a 6800-style cycle for
    //  peripherals such as the 8520." Asserting this makes the 68000 run
    //  a synchronous cycle against its E clock and produce /VMA, which
    //  external gates turn into each CIA's /CS. Gary does not generate
    //  /DTACK for these cycles -- the 68000 terminates them itself when
    //  it sees /VPA -- so a /VPA cycle must not also be acknowledged.
    //
    // UNVERIFIED BOUNDARY: the CIAs are at $BFD000 and $BFE001, inside
    // BANK5. At 128 KB granularity the window is $BE0000-$BFFFFF.
    wire cia_range = bank5 & (a[20:17] == 4'b1111);
    assign vpa_n = ~(cia_range & ~as_n & ovr_n);

    // ---- /DTACK ---------------------------------------------------------
    //
    // "Gary generates NDTACK for all onboard devices and for expansion
    //  space, so the system cannot hang on access."
    //
    // Three things hold it off:
    //   * /OVR, so an external device can replace an onboard one and
    //     supply its own /DTACK.
    //   * /DBR -- "NDBR delays NDTACK while the custom chips are doing
    //     video-bus DMA, so a CPU access to that range waits." The
    //     chipset has priority on the video bus and the CPU waits for a
    //     free slot.
    //   * XRDY low, which is how an expansion card adds wait states.
    //     "XRDY can only deassert NDTACK, so nonexistent memory cannot
    //     hang the bus."
    //
    // A /VPA cycle is excluded: the 68000 terminates those itself. That
    // term is belt-and-braces rather than load-bearing -- the CIA range
    // is in bank 5, which `dtack_device` does not cover anyway -- so it
    // is deliberately not mutation-tested. It is kept for whoever later
    // widens dtack_device. See tb/mutants-gary5719.sh.
    //
    // UNVERIFIED TIMING. The specification says "RAM, ROM, and
    // custom-chip register accesses must synchronize to a specific phase
    // of C1 and C3" and the phase diagram it refers to is not in the
    // text. The structure here is right; WHICH phase is a guess.
    //
    // C1 and C3 are both 3.57 MHz with C3 lagging C1 by 90 degrees, so
    // the pair names one of four quadrants per 280 ns colour clock. The
    // guess made here is the C1 rising edge while C3 is low -- i.e. the
    // start of the colour clock. Changing the guess means changing the
    // c3_level term below and nothing else.
    //
    // This is the single biggest thing to check against hardware before
    // trusting this chip in a real machine: acknowledge in the wrong
    // quadrant and the CPU's data is sampled while the video bus still
    // has the cycle. See doc/gary5719.md.
    logic c1_meta1, c1_meta2, c1_prev;
    logic c3_meta1, c3_meta2;

    always_ff @(posedge clk) begin
        c1_meta1 <= c1;
        c1_meta2 <= c1_meta1;
        c1_prev  <= c1_meta2;
        c3_meta1 <= c3;
        c3_meta2 <= c3_meta1;
    end

    wire c1_rise  = c1_meta2 & ~c1_prev;
    wire c3_level = c3_meta2;
    wire dtack_phase = c1_rise & ~c3_level;

    // Which accesses Gary is responsible for acknowledging.
    wire dtack_device = ram_range | rom_range | reg_range | rtc_range
                      | (a[23:21] == 3'b110);   // the rest of BANK6

    // /BGACK says another master -- a Zorro card, or the CPU's own DMA
    // grant -- owns the bus. That master terminates its own cycles, so
    // Gary must not acknowledge them: two devices driving /DTACK at
    // different times gives the master a cycle that ends early.
    //
    // UNVERIFIED: the specification lists /BGACK as an input and never
    // says what it gates. Gating only the acknowledge, and not the
    // selects, is the conservative reading -- a bus master still needs
    // chip RAM decoded to reach it.
    wire dtack_want = ~as_n & ovr_n & dbr_n & xrdy & bgack_n
                    & dtack_device & vpa_n
                    & (~uds_n | ~lds_n);

    logic dtack_q;

    always_ff @(posedge clk) begin
        if (as_n)
            dtack_q <= 1'b0;            // the cycle ended; let go
        else if (dtack_phase)
            dtack_q <= dtack_want;
    end

    // Held until the end of the cycle once taken, so the CPU cannot miss
    // it between C1 edges.
    wire dtack_n_int = ~(dtack_q & ~as_n);

    assign dtack_pull = ~dtack_n_int;

    // ---- video bus buffers ----------------------------------------------
    //
    // "NCDR drives the data bus from the video latch during reads, and
    //  NCDW drives the video bus during writes." C4 latches data from the
    //  video bus.
    //
    // These are about the CPU's accesses to the video bus (chip RAM and
    // the custom registers), and only when the chipset is not using it.
    wire video_cycle = (ram_range | reg_range) & ~as_n & dbr_n;

    assign cdr_n = ~(video_cycle &  prw);
    assign cdw_n = ~(video_cycle & ~prw);
    assign c4    = ~cdac_n;

    // ---- reset and halt --------------------------------------------------
    //
    // Both are open drain / tri-state so the keyboard, an expansion card
    // and the CPU itself can all pull them without fighting. /KRES comes
    // from the power-up circuit and the keyboard's reset-warning line.
    assign reset_pull = ~kres_n;
    assign halt_pull  = ~kres_n;

    // ---- floppy signals ---------------------------------------------------
    //
    // Gary is just a buffer in this path. Note /DKWE is listed
    // active-HIGH in the specification despite its N prefix, which looks
    // like an error in the document but is reproduced as written --
    // getting it backwards would write to a disk when the drive meant
    // not to.
    assign mtrxd = ~mtr_n;
    assign dkwdb = ~dkwd_n;
    assign dkweb =  dkwe;

    // MTR0D is "latched disk 0 motor on", and the specification marks it
    // uncertain. The Amiga's motor-on protocol is that the drive latches
    // the state of /MTR when its /SELn goes active, so each drive keeps
    // its own motor state from one shared line. That is what this
    // implements for drive 0.
    //
    // UNVERIFIED: whether the real Gary latches on the falling edge of
    // /SEL0 as here, and whether it is /SEL0 at all -- pin 16 is "not
    // defined" in the specification, marked "(??)".
    logic sel0_meta1, sel0_meta2, sel0_prev, mtr0_q;

    always_ff @(posedge clk) begin
        sel0_meta1 <= sel0_n;
        sel0_meta2 <= sel0_meta1;
        sel0_prev  <= sel0_meta2;
        if (sel0_prev & ~sel0_meta2)    // /SEL0 falling: drive 0 selected
            mtr0_q <= ~mtr_n;
    end

    assign mtr0d = mtr0_q;

endmodule

`default_nettype wire
