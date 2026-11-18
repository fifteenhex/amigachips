// akiko_io.sv - the CD32's joystick buttons, keyboard and two
// indicators, which are Akiko's.
//
// The pin table (rtl/akiko/akiko_pins.sv) put the console's whole I/O
// on this chip, and nothing in this project had said so:
//
//   in    _FIRE_0 (95), _FIRE_1 (96)   the two joypads' fire buttons
//   both  _KB_CLOCK (97), _KB_DATA (98)
//   out   _LED (92)                    the front-panel light
//         _MUTE (93)                   the audio mute
//         _INT2 (84), _INT3 (85), _INT6 (86)
//
// So a CD32 without Akiko has no joypad buttons and no keyboard, not
// merely no CD. That is what this block is for.
//
// WHAT IS KNOWN AND WHAT IS PARAMETERISED. The pins are known; the
// register map is not, because the CD32's is not published (see
// doc/akiko.md). So every offset here is a PARAMETER with a default,
// exactly as `akiko.sv` does for the NVRAM's register, and the
// defaults are marked in the doc as the arbitrary part. What is NOT
// arbitrary, and is what this block is worth having for, is the
// mechanism: a level read back from a pin rather than from a drive, an
// open-drain keyboard line, and an interrupt that is enabled, pending,
// asserted low and cleared by writing.
//
// THE FIRE BUTTONS ARE READ AS PINS AND ARE ACTIVE LOW, because a
// button is a switch to ground. There is nothing to latch: software
// polls them, and a latch would turn "held" into "pressed once".
//
// THE KEYBOARD IS THE AMIGA'S PROTOCOL ON AKIKO'S PINS, which means it
// is the same two wires as rtl/kbd6570/kbd6570_pins.sv and the same
// rule: **open drain, both ways, read back as pins.** The keyboard
// drives the bits and then the computer pulls KDAT low to acknowledge,
// so the same wire changes hands mid-transaction. A layer that read
// back its own drive would see a handshake it generated itself.
//
// This block is the COMPUTER's end of that -- the end that pulls KDAT
// low for the acknowledgement -- where kbd6570 is the keyboard's.
//
// THE THREE INTERRUPTS ARE OPEN DRAIN and go to Paula, who has every
// other interrupt source in the machine on the same lines. Levels 2, 3
// and 6 are the Amiga's ports/software/external ones, which is
// consistent with what this chip has to interrupt about: I/O, the CD,
// and an external event. WHICH source drives which line is part of the
// register map and so is not known; what is modelled is one
// enable-and-pending pair per line, which is how every interrupt in
// the machine works.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module akiko_io #(
    // Offsets within Akiko's window. Defaults, not facts: see above.
    parameter logic [15:0] IO_STATUS  = 16'h0020,   // read: buttons, keyboard
    parameter logic [15:0] IO_CONTROL = 16'h0022,   // write: LED, MUTE, KDAT
    parameter logic [15:0] IO_INTENA  = 16'h0024,   // write: enables
    parameter logic [15:0] IO_INTREQ  = 16'h0026    // read/write: pending
) (
    input  var logic         clk,
    input  var logic         rst,

    // ---- the chip bus, as the rest of akiko.sv sees it ----
    input  var logic [15:0]  addr,        // the offset within the window
    input  var logic         sel,         // this cycle is Akiko's
    input  var logic         we,
    input  var logic [15:0]  din,
    output var logic [15:0]  dout,
    output var logic         dout_oe,

    // ---- the pins ----
    input  var logic         fire0_n,     // read as a PIN
    input  var logic         fire1_n,
    input  var logic         kb_clk_in,   // the PIN, not the drive
    input  var logic         kb_dat_in,
    output var logic         kb_clk_pull, // open drain
    output var logic         kb_dat_pull,
    output var logic         led_n,
    output var logic         mute_n,

    // ---- to Paula, open drain ----
    output var logic         int2_pull,
    output var logic         int3_pull,
    output var logic         int6_pull,

    // ---- what the unmodelled CD side would assert ----
    //
    // Three request inputs rather than three sources invented here.
    // The sources are in the register map that is not published; the
    // mechanism is not, and this is the join between them.
    input  var logic [2:0]   int_set
);

    logic       led_q, mute_q;
    logic       kdat_drive, kclk_drive;
    logic [2:0] ena, pend;

    wire hit      = sel & (addr == IO_STATUS  || addr == IO_CONTROL
                           || addr == IO_INTENA || addr == IO_INTREQ);
    wire wr_ctrl  = sel & we & (addr == IO_CONTROL);
    wire wr_ena   = sel & we & (addr == IO_INTENA);
    wire wr_req   = sel & we & (addr == IO_INTREQ);

    always_ff @(posedge clk) begin
        if (rst) begin
            // The light off and the audio MUTED out of reset. Muted is
            // the safe state: a console that came up unmuted would put
            // whatever the DAC's inputs happened to be through an
            // amplifier and a television.
            led_q      <= 1'b0;
            mute_q     <= 1'b1;
            kdat_drive <= 1'b0;
            kclk_drive <= 1'b0;
            ena        <= 3'b000;
            pend       <= 3'b000;
        end else begin
            if (wr_ctrl) begin
                led_q      <= din[0];
                mute_q     <= din[1];
                kdat_drive <= din[2];
                kclk_drive <= din[3];
            end
            if (wr_ena) ena <= din[2:0];

            // Set beats clear, which is the rule every interrupt
            // controller needs and the one a naive implementation gets
            // wrong: a request arriving in the same cycle as the write
            // that clears the old one must not be lost, or the machine
            // hangs waiting for an interrupt that already happened.
            pend <= (pend & ~(wr_req ? din[2:0] : 3'b000)) | int_set;
        end
    end

    // Pull low or let go. Never drive high: see doc/pads.md, and
    // rtl/kbd6570/kbd6570_pins.sv for the other end of these two.
    assign kb_dat_pull = kdat_drive;
    assign kb_clk_pull = kclk_drive;

    // Active low on the pins, and the register bit is the sense
    // software sets: writing 1 to the LED bit lights it.
    assign led_n  = ~led_q;
    assign mute_n = ~mute_q;

    // Every register here is four bits wide at most, so the top twelve
    // of a written word go nowhere. Named rather than left for the
    // linter to complain about, because "these bits are ignored" is a
    // claim about the chip and not an oversight: on a real part they
    // would most likely read back as zero, which is what the read path
    // below does.
    wire _unused_din = ^din[15:4];

    wire [2:0] active = pend & ena;
    assign int2_pull = active[0];
    assign int3_pull = active[1];
    assign int6_pull = active[2];

    // ---- reads --------------------------------------------------------------
    //
    // The two keyboard lines are read back AS PINS. That is the whole
    // point: while the keyboard is driving them, what software must see
    // is the keyboard's level and not this chip's idle drive.
    always_comb begin
        case (addr)
            IO_STATUS:  dout = {12'h000, kb_dat_in, kb_clk_in,
                                fire1_n, fire0_n};
            IO_CONTROL: dout = {12'h000, kclk_drive, kdat_drive,
                                mute_q, led_q};
            IO_INTENA:  dout = {13'h0000, ena};
            IO_INTREQ:  dout = {13'h0000, pend};
            default:    dout = 16'h0000;
        endcase
    end

    // "This chip is answering", not "the value is non-zero": every
    // register here reads zero in some state -- no buttons pressed, no
    // interrupt pending, nothing enabled -- and zero is exactly what a
    // cycle to somebody else looks like. Agnus, Denise and Paula all
    // gained this for the same reason; see doc/roadmap.md.
    assign dout_oe = hit & ~we;

endmodule

`default_nettype wire
