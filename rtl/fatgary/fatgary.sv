// fatgary.sv - Fat Gary, the A3000 and A4000 bus controller.
//
// Gary's job on a 32-bit machine, which turns out to be a different job.
// On a 68000 every cycle is 16 bits wide and ends with /DTACK; on a
// 68030 the CPU asks for up to 32 bits and the slave has to say how wide
// it actually is, cycle by cycle, with /DSACK1 and /DSACK0. Fat Gary is
// what answers for everything on the motherboard: it decodes the
// address, says how wide the thing being addressed is, and -- if nothing
// answers at all -- ends the cycle with /BERR instead of letting the CPU
// hang.
//
// THE PORT SIZE IS THE INTERESTING PART. The 68030 encodes it on the two
// /DSACK pins at the end of each cycle:
//
//   DSACK1 DSACK0   meaning
//     1      1      not ready -- insert wait states
//     1      0      8-bit port    (the CIAs, the RTC)
//     0      1      16-bit port   (the custom chips, chip RAM)
//     0      0      32-bit port   (ROM and motherboard RAM on an A3000)
//
// Get this wrong and the machine does not fail cleanly: the CPU takes
// the first 8 or 16 bits of a 32-bit read as the whole thing and runs on
// with three quarters of a longword made up. A core that answered
// 32-bit for the CIAs would read four CIA registers at once and get the
// value of one.
//
// WHAT IS DOCUMENTED, AND WHAT IS NOT. Two registers are certain
// because software uses them:
//
//   $00DE0001  TOENB      bus timeout enable
//   $00DE0002  bit 7      the A3000's "hard rekick" flag -- Linux sets
//                         it in arch/m68k/amiga/config.c for
//                         AMIGAHW_MAGIC_REKICK, which is the one place
//                         any of this is written down in a source that
//                         can be read today
//
// Everything else here is the published Amiga memory map plus the
// 68030's own bus protocol. The decode BOUNDARIES are parameters, with
// the commonly cited values as defaults, because an A3000 and an A4000
// put their motherboard RAM in different places and nothing on hand
// states either address authoritatively. See doc/fatgary.md.
//
// NOT HERE: DMA arbitration. On an A3000 the Zorro III bus is Super
// Buster's and the chip bus is Agnus's; what Fat Gary contributes is
// ending the cycle, which is this. And the data bus buffers are
// Bridgette's.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module fatgary #(
    // The motherboard RAM window. UNVERIFIED: $07000000 is the usual
    // figure for an A3000 and $08000000 for an A4000; set it to the
    // machine being built.
    parameter logic [31:24] MB_RAM_BASE = 8'h07,
    parameter logic [31:24] MB_RAM_TOP  = 8'h07,

    // Zorro III space begins here and runs to the top of the 32-bit
    // address space. UNVERIFIED, as above.
    parameter logic [31:24] ZORRO3_BASE = 8'h10,

    // Bus cycles are given this many clocks to be answered before the
    // timeout fires. UNVERIFIED: the real figure is in microseconds and
    // nothing on hand states it. What matters is that it is long enough
    // not to cut a slow Zorro card short and short enough that the
    // machine does not appear to hang.
    parameter int TIMEOUT = 64
) (
    input  var logic        clk,
    input  var logic        rst,

    // ---- the 68030's bus ----
    input  var logic [31:0] a,
    input  var logic        as_n,         // address strobe
    input  var logic        rw,           // 1 = read
    input  var logic        bgack_n,      // someone else has the bus

    // The 68030 says how many bytes it wants (SIZ) and where they
    // start (A1, A0); the four byte strobes below follow from the
    // pair. /DS is the data phase, which is when a strobe is real.
    input  var logic [1:0]  siz,
    input  var logic        ds_n,

    // The 68030's function codes. FC = 7 is CPU space, which is where
    // a coprocessor access lives, and Fat Gary decodes the FPU out of
    // it -- see /FPUCS below.
    input  var logic [2:0]  fc,

    // ---- what software can reach ----
    //
    // No separate write strobe: a write is a cycle with R/W low, which
    // is all the chip has to go on. SIZ0/SIZ1 take no part -- the port
    // size is a property of what is being addressed, not of the access,
    // and the 68030 splits a wide access across a narrow port itself.
    input  var logic [7:0]  din,
    output var logic [7:0]  dout,
    // THIS CHIP IS ANSWERING. The register byte cannot say it on its
    // own -- TOENB clear and the rekick flag clear both read $00, which
    // is also what every address this chip does not own reads -- and
    // the page is shared with Ramsey, whose two registers are three
    // and sixty-seven bytes away. So the answer and the fact of
    // answering are two outputs, as they are on Agnus, Denise and
    // Paula for the same reason.
    output var logic        dout_oe,

    // ---- the overlay ----
    //
    // As on an A500: after reset the ROM appears at address 0 so the
    // CPU can fetch its vectors, and the first thing Kickstart does is
    // turn it off. The bit lives in CIA-A, and the signal comes from
    // there.
    input  var logic        ovl,

    // ---- selects ----
    output var logic        chipram_n,    // chip RAM, through Ramsey
    output var logic        slowram_n,    // $00C00000 "ranger" RAM
    output var logic        mbram_n,      // 32-bit motherboard RAM
    output var logic        rom_n,        // Kickstart
    output var logic        extrom_n,     // the extended ROM window
    output var logic        rga_n,        // the custom chips
    output var logic        ciaa_n,
    output var logic        ciab_n,
    output var logic        rtc_n,
    output var logic        scsi_n,       // $00DD0000: the A3000's DMAC
    output var logic        gary_n,       // $00DE0000: Gary and Ramsey
    output var logic        zorro2_n,
    output var logic        zorro3_n,
    output var logic        autoconf_n,   // $00E80000 autoconfig space

    // The LOCAL BUS SLOT's memory window, $08000000-$0FFFFFFF. From the
    // A4000/A3000 Hardware Developer Notes §11.1: "Local Bus Slot
    // slaves are not autoconfigured like a Zorro III bus device, but
    // instead are fixed in the address range from $08000000 to
    // $0FFFFFFF. The Local Bus Slot Controller, the Fat Gary chip,
    // provides a decode of this space on the signal /RAMSLOT which is
    // valid at address time."
    //
    // "Valid at address time" is why it is not gated on /AS below: a
    // local bus card is allowed to use it as a chip select before the
    // cycle is qualified, which is the whole point of having it rather
    // than decoding the address on the card.
    // ---- the four byte strobes, pins 76 to 79 ----------------------------
    //
    // LLDS, LMDS, UMDS, UUDS: how a 32-bit bus addresses bytes, and
    // the 68030 does not emit them -- it emits a SIZE and an offset,
    // and the memory controller works out which lanes those mean.
    // Same rule as rtl/budgie/budgie.sv and rtl/akiko/akiko_mem.sv,
    // and the derivation is in doc/budgie.md. Written out a third
    // time rather than shared, for the same reason: three different
    // chips contain it.
    //
    // UUDS is the byte at the LOWEST address, because a 68k is big
    // endian -- so the strobe order runs the other way from the lane
    // numbering, and getting that backwards writes every byte of
    // every structure to the wrong offset.
    output var logic [3:0]  byte_ds_n,    // {UUDS, UMDS, LMDS, LLDS}

    output var logic        ramslot_n,

    // The FPU's chip select, §12.5: "This is a decode for the
    // Coprocessor Device 1, the FPU, generated by the Gary chip." A
    // 68030 coprocessor access is CPU space with the CPU space type
    // field saying coprocessor and the coprocessor ID in A15-A13; ID 1
    // is the FPU by Motorola's convention, which is why an FPU answers
    // F-line instructions without any configuration.
    output var logic        fpucs_n,

    // ---- cycle termination ----
    output var logic [1:0]  dsack_n,      // {DSACK1, DSACK0}
    output var logic        berr_n,

    // ---- the clocks ----
    //
    // THE PIN TABLE SAYS THIS CHIP IS A CLOCK DISTRIBUTOR, and that is
    // not a detail: the A3000 Rev 9 schematic's U110 has CPUCLK (43),
    // CLKOUT (80), CLK90 (70), XCLK (82), XCLKEN (81), 28M (68), 7M
    // (67), CCK (65), CCKQ (75), CDAC (66) and ECLK (64). A machine
    // whose Fat Gary has died has no timing at all, which is why it
    // looks dead rather than merely confused.
    //
    // The divisions are the Amiga's, and they are the same ones Fat
    // Agnus makes on a 16-bit machine (see
    // rtl/agnus8367/agnus_fat.sv): 28 MHz in, 7 MHz and the colour
    // clock out, with CCKQ and CDAC the quarter-cycle-shifted copies
    // the chipset needs for its two phases. `clk` stands in for the
    // crystal here, as it does there.
    //
    // E IS DIFFERENT and is the one worth care: the 68000's E clock is
    // "four 7M clocks high, six clocks low" (the A4000/A3000 Hardware
    // Developer Notes §4.2) -- a ten-clock period that is NOT
    // symmetrical, because 6800 peripherals want a long low phase to
    // settle in. A divide-by-ten with a 50% duty cycle would run the
    // CIAs at the right rate and violate their timing.
    output var logic        c7m,
    output var logic        cck,
    output var logic        cckq,
    output var logic        cdac,
    output var logic        eclk,

    // XCLK replaces the crystal when a genlock supplies a line-locked
    // one; XCLKEN is its enable, active low. This core reports the
    // selection rather than switching a clock -- an FPGA does that in a
    // clock manager, not in logic -- so `xclk_sel` says which source
    // the board should be using.
    input  var logic        xclken_n,
    output var logic        xclk_sel,

    // ---- the A3000's rekick flag, for whatever reads it ----
    output var logic        coldstart
);

    // ---- the address decode -------------------------------------------------
    //
    // The 24-bit part of the map is the one every Amiga shares, and it
    // is published: chip RAM at the bottom, the custom chips at $DFxxxx,
    // Kickstart at the top. The 32-bit part is machine specific.
    wire [7:0] a31_24 = a[31:24];
    wire [7:0] a23_16 = a[23:16];

    wire in_24bit = (a31_24 == 8'h00);

    // Within the first 16 MB, by 64 KB page.
    wire page_chip     = in_24bit & (a23_16 <= 8'h1F);              // 2 MB
    wire page_zorro2   = in_24bit & (a23_16 >= 8'h20) & (a23_16 <= 8'h9F);
    wire page_cia      = in_24bit & (a23_16 == 8'hBF);
    wire page_slow     = in_24bit & (a23_16 >= 8'hC0) & (a23_16 <= 8'hD7);
    wire page_rtc      = in_24bit & (a23_16 == 8'hDC);
    wire page_scsi     = in_24bit & (a23_16 == 8'hDD);
    wire page_gary     = in_24bit & (a23_16 == 8'hDE);
    wire page_rga      = in_24bit & (a23_16 == 8'hDF);
    wire page_autoconf = in_24bit & (a23_16 >= 8'hE8) & (a23_16 <= 8'hEF);
    wire page_extrom   = in_24bit & (a23_16 >= 8'hF0) & (a23_16 <= 8'hF7);
    wire page_rom      = in_24bit & (a23_16 >= 8'hF8);

    // Above the first 16 MB.
    wire page_mbram  = (a31_24 >= MB_RAM_BASE) & (a31_24 <= MB_RAM_TOP);
    wire page_zorro3 = (a31_24 >= ZORRO3_BASE);

    // The local bus slot's window: $08000000-$0FFFFFFF, which is the
    // top nibble-and-a-bit of the address and nothing else.
    wire page_ramslot = (a31_24 >= 8'h08) & (a31_24 <= 8'h0F);

    // THE OVERLAY. With OVL set, the bottom of memory reads the ROM --
    // which is the only reason a cold machine can fetch a reset vector
    // at all. It covers the first 512 KB, so a chip RAM access there
    // goes to the ROM instead and chip RAM is NOT selected.
    wire overlay = ovl & in_24bit & (a23_16 <= 8'h07);

    // A cycle only exists while /AS is low, and only when the CPU has
    // the bus: during DMA the addresses on the pins belong to someone
    // else and Fat Gary must keep its hands off.
    wire cycle = ~as_n & bgack_n;

    assign chipram_n  = ~(cycle & page_chip & ~overlay);
    assign slowram_n  = ~(cycle & page_slow);
    assign mbram_n    = ~(cycle & page_mbram);
    assign rom_n      = ~(cycle & (page_rom | overlay));
    assign extrom_n   = ~(cycle & page_extrom);
    assign rga_n      = ~(cycle & page_rga);
    assign rtc_n      = ~(cycle & page_rtc);
    assign scsi_n     = ~(cycle & page_scsi);
    assign gary_n     = ~(cycle & page_gary);
    assign zorro2_n   = ~(cycle & page_zorro2);
    assign zorro3_n   = ~(cycle & page_zorro3);
    assign autoconf_n = ~(cycle & page_autoconf);

    // NOT gated on the cycle: the document says "valid at address
    // time", and a local bus card uses it to start its own decode
    // before /AS. It IS gated on /BGACK, because during DMA the address
    // on the pins is somebody else's.
    assign ramslot_n = ~(page_ramslot & bgack_n);

    // ---- the FPU ---------------------------------------------------------------
    //
    // A 68030 coprocessor access is CPU space (FC = 7) with the CPU
    // space type in A19-A16 and the coprocessor ID in A15-A13. Type
    // $2 is a coprocessor access and ID 1 is the FPU.
    //
    // The type field matters: CPU space is also where the interrupt
    // acknowledge cycles live (type $F) and where a breakpoint
    // acknowledge lives (type $0), and an FPU select that ignored the
    // type would answer an interrupt acknowledge -- which is a machine
    // that hangs on its first interrupt with an FPU fitted and works
    // without one.
    localparam logic [3:0] CPU_SPACE_COPRO = 4'h2;
    localparam logic [2:0] CPID_FPU        = 3'd1;

    wire cpu_space = (fc == 3'b111);

    assign fpucs_n = ~(cycle & cpu_space
                       & (a[19:16] == CPU_SPACE_COPRO)
                       & (a[15:13] == CPID_FPU));

    // The two CIAs share a 64 KB page and are told apart by A12 and
    // A13, exactly as on an A500 -- except that there it was a 74LS32
    // on the board and here it is in the chip, because a 68030 has the
    // address lines to spare.
    assign ciaa_n = ~(cycle & page_cia & ~a[12]);
    assign ciab_n = ~(cycle & page_cia & ~a[13]);

    // ---- the registers -------------------------------------------------------
    //
    // Two bytes, inside the page Fat Gary decodes for itself. Ramsey's
    // registers are in the same page at $DE0003 and $DE0043 and are
    // Ramsey's business, not this chip's -- which is why the decode
    // below is by exact address and not by page.
    wire sel_toenb     = cycle & page_gary & (a[15:0] == 16'h0001);
    wire sel_coldstart = cycle & page_gary & (a[15:0] == 16'h0002);

    logic toenb;
    logic coldstart_q;

    always_ff @(posedge clk) begin
        if (rst) begin
            // UNVERIFIED: the reset state of TOENB. Enabled here,
            // because a machine whose bus timeout is off by default
            // hangs on the first access to an empty address instead of
            // reporting it, and Kickstart's expansion scan does exactly
            // that on purpose.
            toenb       <= 1'b1;
            coldstart_q <= 1'b0;
        end else begin
            if (~rw && sel_toenb)     toenb       <= din[7];
            if (~rw && sel_coldstart) coldstart_q <= din[7];
        end
    end

    assign coldstart = coldstart_q;

    // ---- clock generation -------------------------------------------------------
    //
    // A two-bit divider gives 7M and the colour clock; the shifted
    // copies are the same counter read half a step later, which is what
    // "trails by 90 degrees" means at this resolution.
    logic [1:0] clkdiv;

    always_ff @(posedge clk) begin
        if (rst) clkdiv <= 2'd0;
        else     clkdiv <= clkdiv + 2'd1;
    end

    assign c7m  = clkdiv[0];
    assign cck  = clkdiv[1];
    assign cdac = ~clkdiv[0];            // 7M shifted by half its period
    assign cckq = clkdiv[1] ^ clkdiv[0]; // the colour clock, quarter late

    assign xclk_sel = ~xclken_n;

    // E: ten 7M clocks, FOUR HIGH AND SIX LOW. Counted on the rising
    // edge of 7M, which is the only edge the 68000 specifies it
    // against.
    logic [3:0] ecount;
    logic       eclk_q;
    logic       c7m_q;

    always_ff @(posedge clk) begin
        if (rst) begin
            ecount <= 4'd0;
            eclk_q <= 1'b0;
            c7m_q  <= 1'b0;
        end else begin
            c7m_q <= c7m;
            if (c7m & ~c7m_q) begin      // a rising edge of 7M
                ecount <= (ecount == 4'd9) ? 4'd0 : ecount + 4'd1;
                // High for FOUR of the ten and low for six: the count
                // is the phase, and the threshold is six rather than
                // five because the low phase is the long one.
                eclk_q <= (ecount >= 4'd6);
            end
        end
    end

    assign eclk = eclk_q;

    always_comb begin
        // Only D7 is driven. The other seven lines are undriven and read
        // as the pulled-up bus, so a register byte reads $7F or $FF, not
        // $00 or $80 (the real A4000, acct a7584bc: a word read of
        // $DE0000 is $FF7F -- $DE0000 undriven, $DE0001 with bit 7
        // clear, which Kickstart had written).
        if (sel_toenb)          dout = {toenb, 7'b1111111};
        else if (sel_coldstart) dout = {coldstart_q, 7'b1111111};
        else                    dout = 8'h00;
    end

    assign dout_oe = rw & (sel_toenb | sel_coldstart);

    // ---- the four byte strobes -------------------------------------------------
    //
    // SIZ = 00 is a LONG WORD, which is the encoding trap: zero is the
    // biggest size and not the smallest.
    wire [2:0] siz_bytes = (siz == 2'b00) ? 3'd4 : 3'(siz);
    wire [1:0] a1a0      = a[1:0];

    logic [3:0] lanes;
    always_comb begin
        lanes = 4'b0000;
        for (int b = 0; b < 4; b++)
            // Wanted when at or after the first byte and before the
            // end. Widened deliberately: the sum reaches seven, and a
            // two-bit add wraps an offset-3 longword round to the
            // first lane.
            if (3'(b) >= 3'({1'b0, a1a0}) && 3'(b) < 3'({1'b0, a1a0}) + siz_bytes)
                lanes[b] = 1'b1;
    end

    // Gated on the DATA phase, not merely on a cycle: a byte strobe is
    // what tells a device its byte is on the bus, and asserting one
    // during the address phase would have memory answering before the
    // data existed.
    wire ds_active = cycle & ~ds_n;

    for (genvar b = 0; b < 4; b++) begin : g_byte_ds
        assign byte_ds_n[b] = ~(ds_active & lanes[3 - b]);
    end

    // ---- port sizes and cycle termination -------------------------------------
    //
    // Fat Gary answers for the things on the motherboard that cannot
    // answer for themselves. The custom chips and the CIAs have no
    // /DSACK pins at all -- they were designed for a 68000 -- so
    // something has to say how wide they are, and this is it.
    //
    // Chip RAM is 16 bits wide because Agnus's bus is; the CIAs and the
    // clock are 8; ROM and motherboard RAM are 32 on these machines.
    // Zorro cards answer for themselves and Fat Gary stays quiet, which
    // is why they get the timeout and the motherboard does not.
    localparam logic [1:0] SZ_8  = 2'b10;   // {DSACK1, DSACK0}
    localparam logic [1:0] SZ_16 = 2'b01;
    localparam logic [1:0] SZ_32 = 2'b00;
    localparam logic [1:0] SZ_NONE = 2'b11;

    wire answers_8  = page_cia | page_rtc | page_scsi | page_gary;
    wire answers_16 = (page_chip & ~overlay) | page_slow | page_rga;
    wire answers_32 = page_rom | overlay | page_extrom | page_mbram;

    // ---- the bus timeout ------------------------------------------------------
    //
    // Nothing answered, so end the cycle with /BERR rather than let the
    // CPU wait for ever. This is what makes Kickstart's expansion scan
    // possible: it reads an address, and either a card answers or Gary
    // says there is nothing there. With TOENB clear the timeout is off
    // and such an access hangs the machine, which is why the default
    // here is on.
    localparam int CW = $clog2(TIMEOUT + 1);

    logic [CW-1:0] timer;
    logic          timed_out;

    always_ff @(posedge clk) begin
        if (rst) begin
            timer     <= '0;
            timed_out <= 1'b0;
        end else if (~cycle) begin
            // Between cycles. Both the counter and the result clear
            // here, so /BERR is asserted for one cycle and not for the
            // rest of time.
            timer     <= '0;
            timed_out <= 1'b0;
        end else if (!timed_out) begin
            if (timer >= CW'(TIMEOUT))
                timed_out <= 1'b1;
            else
                timer <= timer + 1'b1;
        end
    end

    assign berr_n = ~(timed_out & toenb);

    always_comb begin
        if (!cycle)        dsack_n = SZ_NONE;
        else if (answers_8)  dsack_n = SZ_8;
        else if (answers_16) dsack_n = SZ_16;
        else if (answers_32) dsack_n = SZ_32;
        else                 dsack_n = SZ_NONE;
    end

endmodule

`default_nettype wire
