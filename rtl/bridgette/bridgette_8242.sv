// bridgette_8242.sv - Bridgette as the package says it is: a
// three-bus latching switch.
//
// WHY THERE ARE TWO BRIDGETTE CORES. `bridgette.sv` models the
// A3000's *function* -- a 32-bit CPU reaching a 16-bit chipset, with
// /UDS and /LDS synthesised from SIZ1, SIZ0 and A0 -- and it models it
// correctly. An A3000 Rev 9 does that in discrete logic, which is why
// that machine has the function and not the chip.
//
// Then the pin table was read (rtl/bridgette/bridgette_pins.sv, 100 of
// 100 pins from the A4000 Rev B schematic) and said the actual 8242 is
// something else:
//
//   PD(0:31)   the processor's bus
//   CD(0:31)   the CHIP bus, at full 32-bit width
//   XD(0:15)   the EXPANSION bus
//
// and no /UDS, no /LDS, no address pin, no SIZ, no R/W and no /AS
// anywhere on the package.
//
// THE ABSENCE IS THE DESIGN. A chip with no address, no size and no
// strobes cannot decide anything -- there is nothing on its pins to
// decide *from*. So every control pin is an input, the chip is a pure
// slave, and its entire behaviour is the switch matrix below. That is
// not a guess about what the part does; it is what is left when you
// notice what it cannot possibly do.
//
// FOUR 16-BIT PATHS, which is what the two-enables-per-side pattern
// means. Each side has exactly two output enables, and a 16-bit bus
// does not have two halves to enable, so they are not "this side's
// halves": they are *which half of the 32-bit word this side talks
// to*.
//
//   C low    PD(15:0)  <-> CD(15:0)    enable _COEL, direction CDIR
//   C high   PD(31:16) <-> CD(31:16)   enable _COEH, direction CDIR
//   X low    PD(15:0)  <-> XD(15:0)    enable _XOEL, direction XDIR
//   X high   PD(31:16) <-> XD(15:0)    enable _XOEH, direction XDIR
//
// So a longword crosses the 16-bit expansion bus in two transfers,
// each selected by one of _XOEL and _XOEH, which is the whole reason
// the two pins exist. And a 16-bit card writing into 32-bit chip RAM
// lands on the half _COEL or _COEH enables.
//
// THE LATCHES. _CLATCH and XCLK are the two clocks on the package and
// XSTORED is the only control pin that reads like an output. A
// transparent latch is what _CLATCH's name and polarity describe --
// open while asserted, holding on its release -- and that is modelled
// here as a flop on its rising edge with the transparent path in
// parallel, which is the same behaviour and simulates deterministically
// where `always_latch` does not.
//
// WHAT IS INFERRED, named so nobody has to guess what was guessed:
//
//   * that every control pin but XSTORED is an input. From the absence
//     of anything to decide with, above. The strongest inference here.
//   * that the two enables per side select the WORD HALF. From there
//     being two of them on a 16-bit side, which admits no other
//     reading.
//   * that _CLATCH is transparent-low. From the active-low name; the
//     opposite polarity would make the chip hold stale data through
//     every transfer, which is a failure a board would show at once.
//   * that _CBR with CBR_DIR means "Alice owns the chip bus, and the
//     transfer is between the chip bus and the expansion bus in this
//     direction". From the name, which is the weakest evidence this
//     project admits -- doc/bridgette.md records it as an open
//     question rather than as settled.
//   * that XSTORED is an output reporting a captured half. Its
//     direction is genuinely unknown; see the same open question.
//
// WHAT IS NOT MODELLED: the propagation delays, which are the whole
// reason a part like this is a part rather than four 74F646s, and
// which no document on hand gives.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module bridgette_8242 (
    // ---- the processor's bus: the common node of both transceivers ----
    input  var  logic [31:0] pd_in,
    output var  logic [31:0] pd_out,
    output var  logic [1:0]  pd_oe,      // [1] = PD(31:16), [0] = PD(15:0)

    // ---- the chip bus ----
    input  var  logic [31:0] cd_in,
    output var  logic [31:0] cd_out,
    output var  logic [1:0]  cd_oe,      // [1] = CD(31:16), [0] = CD(15:0)
    input  var  logic        cdir,       // 1 = the chip bus is the SOURCE
    input  var  logic        clatch_n,   // low = open, rising edge = capture
    input  var  logic        coel_n,
    input  var  logic        coeh_n,
    input  var  logic        cbr_n,      // low = Alice owns the chip bus
    input  var  logic        cbr_dir,    // her direction: 1 = chip is source

    // ---- the expansion bus ----
    input  var  logic [15:0] xd_in,
    output var  logic [15:0] xd_out,
    output var  logic        xd_oe,
    input  var  logic        xdir,       // 1 = the expansion bus is the SOURCE
    input  var  logic        xoel_n,     // this side talks to the LOW half
    input  var  logic        xoeh_n,     // ... or to the HIGH half
    input  var  logic        xclk,       // the expansion latch's clock
    output var  logic        xstored     // a captured half is being held
);

    // ---- the two latches ---------------------------------------------------
    //
    // A transparent latch, written as a flop on the closing edge plus
    // the open path, because that is the same function and Verilator
    // can schedule it.
    logic [31:0] held_c;
    always_ff @(posedge clatch_n)
        held_c <= cd_in;

    wire [31:0] from_c = clatch_n ? held_c : cd_in;

    // The expansion side's latch is edge triggered -- XCLK is a clock
    // pin, not an enable -- and XSTORED says a half has been taken in
    // and not yet handed on.
    logic [15:0] held_x;
    logic        stored_q;
    always_ff @(posedge xclk) begin
        held_x   <= xd_in;
        stored_q <= xdir;
    end

    wire [15:0] from_x = held_x;
    assign xstored = stored_q;

    // ---- who owns the chip bus --------------------------------------------
    //
    // While /CBR is asserted the processor is not in the transfer at
    // all: the chip bus and the expansion bus talk to each other, and
    // CBR_DIR rather than CDIR says which way. A core that let PD be
    // driven here would put this chip's output stage against the CPU's
    // during somebody else's DMA.
    wire alice    = ~cbr_n;
    wire chip_src = alice ? cbr_dir : cdir;

    // The 32-bit word on the near side of the expansion transceiver:
    // the processor's, or the chip bus's while Alice has it.
    wire [31:0] near = alice ? from_c : pd_in;

    // ---- the expansion side ------------------------------------------------
    //
    // One half of the near-side word at a time. Both enables at once
    // would put two halves on one 16-bit bus inside the chip, which is
    // not a legal combination; the high half wins here so that the
    // behaviour is defined rather than merely undefined, and the
    // testbench pins that down.
    assign xd_oe  = ~xdir & (~xoel_n | ~xoeh_n);
    assign xd_out = ~xoeh_n ? near[31:16] : near[15:0];

    // ---- the chip side ----------------------------------------------------
    assign cd_oe[0] = ~coel_n & ~chip_src;
    assign cd_oe[1] = ~coeh_n & ~chip_src;

    // What reaches the chip bus: the processor's word, or the expansion
    // bus's 16 bits onto whichever half /COEL and /COEH enable.
    assign cd_out = alice ? {from_x, from_x} : pd_in;

    // ---- the processor side -----------------------------------------------
    //
    // Driven per half, because the halves have separate enables on both
    // of the other sides and nothing on this one. Never driven while
    // Alice owns the chip bus.
    assign pd_oe[0] = ~alice & ((~coel_n & chip_src) | (~xoel_n & xdir));
    assign pd_oe[1] = ~alice & ((~coeh_n & chip_src) | (~xoeh_n & xdir));

    assign pd_out[15:0]  = (~xoel_n & xdir) ? from_x : from_c[15:0];
    assign pd_out[31:16] = (~xoeh_n & xdir) ? from_x : from_c[31:16];

endmodule

`default_nettype wire
