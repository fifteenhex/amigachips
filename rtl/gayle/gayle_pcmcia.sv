// gayle_pcmcia.sv - the credit-card slot's pins.
//
// WHY THIS IS BUILDABLE WHERE THE REGISTER MAP IS NOT. Gayle's own
// specification is a scanned PDF with no OCR on this machine, so
// doc/gayle.md takes the register map from minimig's region table and
// the Linux driver's constants. But these pins are not Commodore's to
// define: they are the **PC Card standard's**, and what each one means
// is the same on every machine that has a slot. A card does not know
// what an Amiga is.
//
// THE PINS, from the A1200 Rev 2 table in rtl/gayle/gayle_pins.sv:
//
//   in   _CC_CD(1) (75), _CC_CD(2) (76)   card detect
//        _CC_BVD(1) (77), _CC_BVD(2) (78) battery voltage detect
//        _CC_WP (79)                      write protect
//        _CC_BUSY (80)                    the card is busy
//   out  _CC_ENA (6)                      the slot's buffers
//        CC_RESET (5)                     reset the card
//        CC_A0 (27)                       the slot's A0
//        _REG (7)                         attribute memory, not common
//        _OE (9), _WE (8)                 the memory strobes
//        _IORD (19), _IOWR (18)           the I/O strobes
//
// TWO CARD-DETECT PINS ARE THE WHOLE POINT, and a core with one
// `cc_present` input -- which is what this chip had -- throws away
// exactly the thing they are for. They sit at OPPOSITE CORNERS of the
// connector and are both grounded by the card, so:
//
//   neither low   no card
//   BOTH low      a card, seated square
//   ONE low       a card going in, coming out, or in crooked
//
// A slot that powered up the buffers on one detect would enable a card
// whose other row of contacts had not met yet, which is how a hot-swap
// slot destroys a card. "Present" therefore means both, and the two
// bits are also readable separately so software can tell a partial
// insertion from an empty slot.
//
// THE STATUS PINS ARE READ AS PINS, not latched. They are levels a card
// holds: write protect is a switch on its case, battery voltage detect
// is its own measurement of its own cell, busy is its current state.
// Latching any of them would report a condition the card had moved on
// from -- and for BVD that means reporting a dead battery after the
// user changed it.
//
// MEMORY STROBES AND I/O STROBES ARE NEVER BOTH. The standard has two
// pairs because a card has two address spaces, and a cycle belongs to
// one of them: /OE and /WE for memory, /IORD and /IOWR for I/O. A card
// given both would have two internal decoders answering.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

// THIS BLOCK IS THE SLOT'S PINS AND NOT ITS REGISTERS. Gayle already
// owns the register map -- $DA8000 packs the card's state alongside the
// IDE interrupt, with six bits of zeros where these status bits belong
// -- so putting a second decode here would have two things answering
// one address. The status comes out as a bus for Gayle to place, and
// the two control bits come in from Gayle's configuration register.
module gayle_pcmcia (
    // ---- the cycle ----
    // Only A0: the slot's own A0 pin, which a 16-bit Amiga bus does
    // not carry and a card's 8-bit cycles need. The windows come in
    // decoded, so the rest of the address is Gayle's business.
    input  var logic         a0,
    input  var logic         as_n,
    input  var logic         ds_n,       // the data phase
    input  var logic         rw,         // 1 = read

    // ---- which window this cycle is in, from the decode ----
    input  var logic         mem_window, // common memory
    input  var logic         attr_window,// attribute memory
    input  var logic         io_window,

    // ---- the card's status pins, every one an input ----
    input  var logic         cd1_n,
    input  var logic         cd2_n,
    input  var logic         bvd1_n,
    input  var logic         bvd2_n,
    input  var logic         wp_n,
    input  var logic         busy_n,

    // ---- what Gayle drives into the slot ----
    output var logic         cc_ena_n,
    output var logic         cc_reset,
    output var logic         cc_a0,
    output var logic         reg_n,
    output var logic         oe_n,
    output var logic         we_n,
    output var logic         iord_n,
    output var logic         iowr_n,

    // ---- from Gayle's configuration register ----
    input  var logic         card_reset, // hold the card in reset
    input  var logic         card_ena,   // its buffers may come on

    // ---- and what the rest of the chip is told ----
    output var logic         present,    // a card, seated square
    output var logic [5:0]   status      // the five pins and `present`
);

    // ---- a card, and whether it is in properly --------------------------------
    //
    // BOTH detects. See the note at the top: one is a card that is not
    // all the way in.
    assign present = ~cd1_n & ~cd2_n;

    // The buffers need a card AND software's permission. Either alone
    // is not enough: enabling them with no card leaves the slot's pins
    // floating into the machine, and a card with the bit clear is one
    // software has not finished configuring.
    assign cc_ena_n = ~(present & card_ena);
    assign cc_reset = card_reset;

    // ---- the strobes ----------------------------------------------------------
    //
    // Only with a card, only with its buffers on, and only in the data
    // phase. A strobe into an empty slot is a strobe into a connector.
    wire active = present & card_ena & ~as_n & ~ds_n;

    // /REG picks the card's ATTRIBUTE memory -- its identification and
    // configuration -- over its common memory. The I/O window uses it
    // too, which is what the standard says: an I/O cycle is a cycle to
    // the card's register space.
    assign reg_n = ~(attr_window | io_window);

    // Memory for the memory windows, I/O for the I/O window, and the
    // two pairs are mutually exclusive by construction.
    wire mem_cycle = active & (mem_window | attr_window);
    wire io_cycle  = active & io_window;

    assign oe_n   = ~(mem_cycle &  rw);
    assign we_n   = ~(mem_cycle & ~rw);
    assign iord_n = ~(io_cycle  &  rw);
    assign iowr_n = ~(io_cycle  & ~rw);

    // The slot's A0, passed through.
    assign cc_a0 = a0;

    // ---- the status, for Gayle to place in its register -----------------------
    //
    // THE PINS, not a latch of them. They are levels a card holds:
    // write protect is a switch on its case, battery voltage detect is
    // its own measurement of its own cell, busy is its current state.
    // Latching any of them reports a condition the card has moved on
    // from -- and for the battery bits that means reporting a dead
    // cell after the user has changed it.
    //
    // Active low on the connector, reported as the standard names them,
    // so a bit SET means the condition is true.
    assign status = {~busy_n,     // busy
                     ~wp_n,       // write protected
                     ~bvd2_n,     // battery warning
                     ~bvd1_n,     // battery dead
                     ~cd2_n,      // detect 2
                     ~cd1_n};     // detect 1

endmodule

`default_nettype wire
