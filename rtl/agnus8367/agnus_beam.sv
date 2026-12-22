// agnus_beam.sv - the beam counters: where the electron beam is.
//
// Everything in an Amiga's display is timed from these two counters, and
// nothing else in the machine has them. Agnus counts colour clocks
// across a line and lines down a frame, generates the sync pulses, and
// publishes the position so the copper can wait on it and software can
// read it.
//
//   VPOSR   $004  read   bit 15 LOF, bit 0 V8
//   VHPOSR  $006  read   15..8 V7..V0, 7..0 H8..H1
//   VPOS    $02A  write  bit 15 LOF, bit 0 V8
//   VHPOS   $02C  write  the rest
//
// THE NUMBERS. A PAL line is 227 colour clocks and a PAL frame 312 of
// them; 227 x 312 x (1/3.546895 MHz) is 50.08 Hz, which is where the
// Amiga's famous 50 Hz comes from. NTSC is 227.5 colour clocks and 262
// lines: 227.5 x 262 / 3.579545 MHz = 60.06 Hz. The half is real -- NTSC
// lines alternate between 227 and 228 -- and it is why NTSC Amigas have
// a slightly wobbly left edge that PAL ones do not.
//
// LOF, the long frame bit, is how interlace works: in an interlaced
// display alternate frames have one extra line, so the second field's
// scanlines fall between the first's. LOF says which kind of frame this
// is, and it is both readable and writable -- software can force a
// field, which is how some demos get a stable interlaced picture.
//
// ECS. An 8372A or 8375 adds a PROGRAMMABLE beam: BEAMCON0 at $1DC and
// eleven registers that give the line length, the frame length and the
// sync and blanking positions outright. That is how an A3000 drives a
// VGA monitor and how the productivity modes exist at all. Set ECS = 0
// and none of it is there, which is the OCS part: writes to those
// addresses do nothing, exactly as on an 8367.
//
// The vertical counter is ELEVEN bits on ECS, because VTOTAL is -- a
// programmable mode may have more than 512 lines. OCS parts never get
// past 313, so the top two bits read zero there and nothing else
// changes.
//
// UNVERIFIED: the sync pulse positions below. The line and frame lengths
// are solid -- they fall out of the frame rates -- but exactly which
// colour clock HSYNC starts on, and which lines carry VSYNC, are
// parameters here with approximate defaults rather than figures taken
// from a document. They affect where the picture sits on a monitor, not
// whether the machine works, and a scope will settle them.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module agnus_beam #(
    // 0 = OCS (8361/8367/8370/8371), 1 = ECS (8372A/8375). ECS adds
    // BEAMCON0 and the programmable beam registers.
    parameter int ECS = 0,

    // Colour clocks per line. PAL is always 227; NTSC alternates 227
    // and 228 to make 227.5 on average.
    parameter int H_LEN_PAL   = 227,
    parameter int H_LEN_NTSC  = 227,
    parameter bit NTSC_HALFLINE = 1'b1,

    // Lines per frame, short frame. A long frame has one more.
    parameter int V_LEN_PAL   = 312,
    parameter int V_LEN_NTSC  = 262,

    // Sync pulses. UNVERIFIED -- see the note above.
    parameter int HSYNC_START = 18,
    parameter int HSYNC_END   = 28,
    parameter int VSYNC_START = 2,
    parameter int VSYNC_END   = 5,
    parameter int HBLANK_END  = 54,     // display can start after this
    // The first line after vertical blank: 26 on PAL and 21 on NTSC
    // (WinUAE include/custom.h, minimig agnus_beamcounter.v). One value
    // for both lost NTSC's lines 21..25 to the blank -- sprites there and
    // a late sprite list reload, for every game that switches to 60 Hz.
    parameter int VBLANK_END  = 26,
    parameter int VBLANK_END_NTSC = 21
) (
    input  var logic        clk,
    input  var logic        rst,
    input  var logic        cck,         // colour clock enable

    input  var logic        ntsc,        // 0 = PAL, 1 = NTSC
    input  var logic        lace,        // BPLCON0 LACE: interlaced

    // ---- external sync, for a genlock ----
    //
    // BPLCON0's ERSY bit hands the beam counters to an external source,
    // and what the counters then do is NOT guessable -- it is in the
    // A4000/A3000 Hardware Developer Notes chapter 15, "Genlock
    // Interface Guidelines", which is the Commodore-recommended way to
    // interface a genlock and describes "the reset mechanism of the
    // Video Beam Counters on the current version of the Agnus chip".
    // See doc/agnus8367.md; the rules are quoted at the point they are
    // implemented below.
    input  var logic        ersy,
    input  var logic        hsy_n,       // the external horizontal reset
    input  var logic        vsy_n,       // and the vertical one

    // ---- the light pen ----
    //
    // /LP is a PIN (37 on an 8367, 78 on a Fat Agnus) and an input: a
    // light pen held against the screen pulses it when the beam passes
    // under the pen, and what Agnus does is LATCH THE BEAM POSITION so
    // software can read where that was. The position is read through
    // VPOSR and VHPOSR, the same two registers as the live beam, and
    // BPLCON0's LPEN bit is what makes them report the latch instead.
    //
    // `lpen` arrives as a signal rather than being decoded here, which
    // is the same arrangement as LACE and ERSY: BPLCON0 is Denise's
    // register and this chip is given the bits it needs from it.
    input  var logic        lpen,        // BPLCON0 bit 3
    input  var logic        lp_n,        // THE PIN, active low

    input  var logic        we,
    input  var logic [8:1]  addr,
    input  var logic [15:0] din,
    output var logic [15:0] dout,
    // Whether this block is answering, for the pad layer. VPOSR reads
    // zero on an OCS part whenever the beam is in a short frame's top
    // field, which is indistinguishable from an address that is not
    // ours -- and only one of those may drive the chip bus.
    output var logic        dout_oe,

    output var logic [8:0]  hpos,
    output var logic [10:0] vpos,        // eleven bits: ECS VTOTAL is
    output var logic        lof,         // this is a long frame
    output var logic        lol,         // this LINE is the long one
    output var logic        pal_mode,    // BEAMCON0 PAL, or ~ntsc
    output var logic        line_start,  // first colour clock of a line
    output var logic        frame_start, // first colour clock of a frame
    output var logic        hsync,
    output var logic        vsync,
    // COMPOSITE SYNC, for the /CSY pin: the two syncs on one wire, with
    // the serration a colour encoder needs. See below.
    output var logic        csync,
    output var logic        hblank,
    output var logic        vblank,

    // BEAMCON0's three polarity bits, 2..0 = CSYNCTRUE, VSYNCTRUE,
    // HSYNCTRUE. They decide whether a pulse is active HIGH on the pin,
    // which is a property of the pad and not of the counters -- so they
    // come out of here and the pad layer applies them. See
    // doc/agnus_ecs.md and rtl/agnus8367/agnus8367_pins.sv.
    output var logic [2:0]  sync_true,

    // HARDDIS (bit 14), resolved: the bitplane fetch's HARDWARE limits
    // are off. minimig's agnus_beamcounter.v makes this the bit OR the
    // two programmable enables -- a programmable mode is exactly the
    // case where a display wider than the hardware window is wanted --
    // and agnus_bpldma.sv acts on it.
    output var logic        harddis,
    // The LAST line of vertical blank, which is where a sprite list is
    // picked up from the start -- the only line on which the sprite
    // engine fetches SPRxPOS and SPRxCTL without a VSTOP match. It has
    // to come from here because only the beam counter knows where the
    // blank ends, programmable or not.
    output var logic        vblend,
    // The horizontal counter is HELD at 00 by ERSY with no HSY* (see
    // h_held). The slot allocator needs to know: see agnus_dma.sv.
    output var logic        held
);

    localparam logic [8:0] A_VPOSR  = 9'h004;
    localparam logic [8:0] A_VHPOSR = 9'h006;
    localparam logic [8:0] A_VPOS   = 9'h02A;
    localparam logic [8:0] A_VHPOS  = 9'h02C;

    // ECS only. The addresses are contiguous from $1C0 apart from the
    // three that were added last and had to go above BEAMCON0.
    localparam logic [8:0] A_HTOTAL   = 9'h1C0;
    localparam logic [8:0] A_HSSTOP   = 9'h1C2;
    localparam logic [8:0] A_HBSTRT   = 9'h1C4;
    localparam logic [8:0] A_HBSTOP   = 9'h1C6;
    localparam logic [8:0] A_VTOTAL   = 9'h1C8;
    localparam logic [8:0] A_VSSTOP   = 9'h1CA;
    localparam logic [8:0] A_VBSTRT   = 9'h1CC;
    localparam logic [8:0] A_VBSTOP   = 9'h1CE;
    localparam logic [8:0] A_BEAMCON0 = 9'h1DC;
    localparam logic [8:0] A_HSSTRT   = 9'h1DE;
    localparam logic [8:0] A_VSSTRT   = 9'h1E0;
    localparam logic [8:0] A_HCENTER  = 9'h1E2;

    wire sel_vposr  = (addr == A_VPOSR[8:1]);
    wire sel_vhposr = (addr == A_VHPOSR[8:1]);
    wire wr_vpos    = we & (addr == A_VPOS[8:1]);
    wire wr_vhpos   = we & (addr == A_VHPOS[8:1]);

    logic [8:0]  h;
    logic [10:0] v;
    logic        lof_q;
    logic        lol_q;     // NTSC: this line is the long one

    // ---- BEAMCON0 and the programmable beam -------------------------------
    //
    // ECS only: on an OCS part these flops are never written, every
    // selector below is constant, and synthesis removes the lot.
    //
    // BEAMCON0's reset value has the PAL bit following the chip's own
    // PAL/NTSC wiring, so a machine comes up in its own standard even
    // before software touches the register.
    logic [15:0] beamcon0;

    wire varvben   = beamcon0[12];   // use VBSTRT/VBSTOP
    wire loldis    = beamcon0[11];   // no long lines at all
    wire varvsyen  = beamcon0[9];    // use VSSTRT/VSSTOP
    wire varhsyen  = beamcon0[8];    // use HSSTRT/HSSTOP
    wire varbeamen = beamcon0[7];    // use HTOTAL/VTOTAL -- the master
    wire pal_bit   = beamcon0[5];
    wire harddis_b = beamcon0[14];   // ignore the hard fetch limits

    // The polarity bits go out as they are: on an OCS part there is no
    // BEAMCON0, so all three are zero and every pin is active low --
    // which is what the asterisk in the pin table means.
    assign sync_true = (ECS != 0) ? beamcon0[2:0] : 3'b000;

    // HARDDIS, or either programmable enable. From minimig
    // (`harddis_out = harddis || varbeamen || varvben`): software that
    // has taken the beam over has already said what its display window
    // is, and the hardware limits exist to protect a FIXED one.
    //
    // NOT THE WHOLE TERM ON AGA: a real A4000 showed SUPER-HIRES opening
    // the hard STOP as well (WinUAE's check_harddis has SHRES and UHRES in
    // its horizontal term). That part lives in agnus_bpldma.sv, which has
    // BPLCON0's SHRES and knows whether it is an eight-plane build. UHRES
    // is not modelled, and VARVBEN here is minimig's: WinUAE puts it in
    // the vertical limit only. Both unverified.
    assign harddis = (ECS != 0) & (harddis_b | varbeamen | varvben);

    logic [8:0]  htotal, hsstrt, hsstop, hbstrt, hbstop, hcenter;
    logic [10:0] vtotal, vsstrt, vsstop, vbstrt, vbstop;

    always_ff @(posedge clk) begin
        if (rst) begin
            beamcon0 <= {10'b0, ~ntsc, 5'b0};
            htotal   <= 9'(H_LEN_PAL - 1);
            hsstrt   <= 9'(HSYNC_START);
            hsstop   <= 9'(HSYNC_END);
            hbstrt   <= 9'd0;
            hbstop   <= 9'(HBLANK_END);
            hcenter  <= 9'(H_LEN_PAL / 2);
            vtotal   <= 11'(V_LEN_PAL - 1);
            vsstrt   <= 11'(VSYNC_START);
            vsstop   <= 11'(VSYNC_END);
            vbstrt   <= 11'd0;
            vbstop   <= 11'(VBLANK_END);
        end else if (we && ECS != 0) begin
            // HTOTAL and the horizontal positions are EIGHT bits in the
            // register and nine in the counter: the registers name a
            // colour clock, which is what this counter counts. (minimig
            // shifts them left by one because its counter runs at twice
            // the colour clock; ours does not, and a shift here would
            // put every programmable mode out by a factor of two.)
            case (addr)
            A_HTOTAL[8:1]   : htotal   <= {1'b0, din[7:0]};
            A_HSSTRT[8:1]   : hsstrt   <= {1'b0, din[7:0]};
            A_HSSTOP[8:1]   : hsstop   <= {1'b0, din[7:0]};
            A_HBSTRT[8:1]   : hbstrt   <= {1'b0, din[7:0]};
            A_HBSTOP[8:1]   : hbstop   <= {1'b0, din[7:0]};
            A_HCENTER[8:1]  : hcenter  <= {1'b0, din[7:0]};
            A_VTOTAL[8:1]   : vtotal   <= din[10:0];
            A_VSSTRT[8:1]   : vsstrt   <= din[10:0];
            A_VSSTOP[8:1]   : vsstop   <= din[10:0];
            A_VBSTRT[8:1]   : vbstrt   <= din[10:0];
            A_VBSTOP[8:1]   : vbstop   <= din[10:0];
            A_BEAMCON0[8:1] : beamcon0 <= din;
            default         : ;
            endcase
        end
    end

    // The PAL/NTSC pin decides until software says otherwise, and on an
    // OCS part it decides for good.
    assign pal_mode = (ECS != 0) ? pal_bit : ~ntsc;

    // ---- line and frame lengths ------------------------------------------
    //
    // HTOTAL and VTOTAL name the HIGHEST count, so the length is one
    // more. VARBEAMEN is the master switch: with it clear the
    // programmable registers are ignored however they are set, which is
    // what lets software write them before switching over.
    wire [8:0] h_len_fixed = pal_mode
                           ? 9'(H_LEN_PAL)
                           : 9'(H_LEN_NTSC + (NTSC_HALFLINE && lol_q ? 1 : 0));

    wire [8:0] h_len = varbeamen ? (htotal + 9'd1) : h_len_fixed;

    // A long frame has one extra line. Without LACE the field does not
    // alternate and LOF stays as it was -- set, after any reset or
    // Kickstart -- so a non-interlaced display is every frame LONG: 313
    // lines PAL (the 49.92 Hz every PAL Amiga shows), 263 NTSC, measured
    // on a real A4000 by acct (beam.lines), and VTOTAL + 2 under
    // VARBEAMEN (beam.varbeam: 201 for VTOTAL 199). WinUAE agrees:
    // maxvpos + lof_store, whatever LACE says.
    wire [10:0] v_len = (varbeamen ? (vtotal + 11'd1)
                                   : (pal_mode ? 11'(V_LEN_PAL)
                                               : 11'(V_LEN_NTSC)))
                      + 11'(lof_q ? 1 : 0);

    wire h_last = (h >= h_len - 9'd1);
    wire v_last = (v >= v_len - 11'd1);

    assign line_start  = cck & h_last;
    assign frame_start = cck & h_last & v_last;

    // ---- THE LIGHT PEN -----------------------------------------------------
    //
    // A light pen is a photodiode in a stick: held against the screen,
    // it sees the beam go past and pulses /LP. Agnus latches where the
    // beam WAS at that moment, and software reads the latch through
    // VPOSR and VHPOSR -- the live beam position is no use for this,
    // because by the time an interrupt handler reads it the beam has
    // moved on by hundreds of pixels.
    //
    // THE PIN IS WATCHED ON EVERY MASTER CLOCK, not on colour clocks: a
    // photodiode's pulse is not synchronised to anything in here, and a
    // sampler that looked once a colour clock would miss a short one.
    //
    // THE FIRST PULSE OF EACH FRAME is the one kept, and the latch is
    // re-armed at the start of the next frame. A pen fires once a frame
    // by nature -- it sees the beam once per scan -- so a second pulse
    // in the same frame is noise, and re-arming each frame is what lets
    // software read the position for the frame it has just had an
    // interrupt about.
    //
    // UNVERIFIED: the re-arming rule. That the position is latched on
    // the pin and read through VPOSR/VHPOSR is what the registers are
    // for; exactly when the real chip clears the latch is not in any
    // document found here, and "at the start of each frame" is this
    // core's reading. See doc/agnus8367.md.
    //
    // LPENDIS (BEAMCON0 bit 13) disables the whole thing on an ECS
    // part, which is what a machine with no pen wants: the pin is an
    // input with a pull-up on the board, and noise on it would
    // otherwise freeze what software reads from VPOSR.
    logic        lp_q;        // the pin, one clock ago
    logic [10:0] lp_v;
    // EIGHT bits of horizontal, because that is what VHPOSR has: the
    // register's byte is H8..H1, the colour clock count, and a line is
    // 227 of them. Keeping nine would be keeping a bit no read can
    // return.
    logic [7:0]  lp_h;
    logic        lp_valid;    // a position has been latched this frame

    wire lpendis = (ECS != 0) & beamcon0[13];

    always_ff @(posedge clk) begin
        if (rst) begin
            lp_q     <= 1'b1;
            lp_v     <= 11'd0;
            lp_h     <= 8'd0;
            lp_valid <= 1'b0;
        end else begin
            lp_q <= lp_n;
            // The FALLING edge, and only if nothing has been latched
            // yet this frame. The latch wins over the frame clear: a
            // pulse on the frame's first clock is a position, and
            // throwing it away would lose the one the pen just saw.
            if (lp_q && !lp_n && !lpendis && !lp_valid) begin
                lp_v     <= v;
                lp_h     <= h[7:0];
                lp_valid <= 1'b1;
            end else if (frame_start) begin
                lp_valid <= 1'b0;
            end
        end
    end

    // WHAT VPOSR AND VHPOSR REPORT. The latch only when software has
    // asked for it AND there is one: with LPEN clear, or before the pen
    // has fired, the registers are the live beam, which is what every
    // other program in the machine is reading them for.
    wire        lp_show = lpen & lp_valid;
    wire [10:0] v_rd    = lp_show ? lp_v : v;
    wire [7:0]  h_rd    = lp_show ? lp_h : h[7:0];

    // ---- the external sync pulses --------------------------------------------
    //
    // Both are active low, both are RESETS rather than timing -- the
    // counter does its own thing until one arrives -- and both are
    // sampled as LEVELS at a line boundary, not as edges. The document
    // is specific about that, and about why:
    //
    //   §15.1: "If the counter reaches the end of a 'long line' WHEN
    //   THE EXTERNAL HSY* IS ASSERTED, the next line is a 'short line'
    //   and will start at count 01".
    //
    //   §15.2: the horizontal pulse "should be greater than or equal to
    //   eight hi-res pixels (0.558 uS for NTSC)" -- four colour clocks
    //   or more -- and the vertical one is between half a line and a
    //   whole line wide, "asserted during the beginning of a horizontal
    //   line, at which time the vertical logic is triggered and the
    //   first line is started".
    //
    // So a pulse is WIDER than the moment it acts on, and the counter
    // asks "is it asserted now?" at the boundary. An edge-triggered
    // implementation looks more careful and is wrong: a pulse that
    // began four colour clocks before the end of the line has no edge
    // left at the boundary, so the reset would be missed and the
    // counter held instead -- which is a display that locks for one
    // line in a few and tears for the rest.
    wire hsy_act = ersy & ~hsy_n;
    wire vsy_act = ersy & ~vsy_n;

    // The horizontal counter can be HELD at zero: "If no HSY* is
    // applied at the end of a 'long line', the horizontal counter will
    // roll-over and is held reset at count 00. The counter will resume
    // counting once the external HSY* pulse is applied."
    logic h_held;
    assign held = h_held;

    always_ff @(posedge clk) begin
        if (rst) begin
            h      <= 9'd0;
            v      <= 11'd0;
            lof_q  <= 1'b0;
            lol_q  <= 1'b0;
            h_held <= 1'b0;
        end else begin
            // Software can place the beam. This is what VPOS/VHPOS are
            // for, and some copper tricks rely on it.
            if (wr_vpos) begin
                // ECS writes three bits of vertical position here, OCS
                // one. The top two are V10 and V9, which only a
                // programmable mode can reach.
                v[10:8] <= (ECS != 0) ? din[2:0] : {2'b00, din[0]};
                lof_q   <= din[15];
            end
            if (wr_vhpos) begin
                v[7:0] <= din[15:8];
                h[7:0] <= din[7:0];
            end

            if (cck) begin
                if (h_held) begin
                    // Held at count 00 by a missing external reset.
                    // "The counter will resume counting once the
                    // external HSY* pulse is applied" -- so the pulse
                    // starts the line and count 00 has already been
                    // spent being held.
                    if (hsy_act || ~ersy) begin
                        h      <= 9'd1;
                        h_held <= 1'b0;
                    end
                end else if (h_last) begin
                    h <= 9'd0;
                    // Long lines are an NTSC thing -- they are what
                    // makes 227.5 the average -- so PAL never has one,
                    // and ECS software can switch them off outright
                    // with LOLDIS, which is how a programmable mode
                    // gets every line exactly the same length.
                    if (pal_mode || (loldis && varbeamen))
                        lol_q <= 1'b0;
                    else
                        lol_q <= ~lol_q;

                    // ---- ERSY: the external horizontal reset ----------
                    //
                    // From §15.1, and each branch is a sentence of it:
                    //
                    //   NTSC, end of a SHORT line, reset applied: "the
                    //   following line is forced to be another short
                    //   line".
                    //
                    //   NTSC, end of a LONG line, reset applied: "the
                    //   next line is a short line and will start at
                    //   count 01 (as opposed to count 00)".
                    //
                    //   NTSC, end of a LONG line, no reset: roll over
                    //   and hold at 00.
                    //
                    //   PAL: "the counter will operate with short lines
                    //   at all times"; a reset at the end of a line
                    //   starts the next at count 01, and no reset holds
                    //   it at 00.
                    //
                    // The asymmetry is the whole locking mechanism.
                    // Skipping count 00 makes an externally-reset line
                    // ONE COLOUR CLOCK SHORTER than a free-running one
                    // (226 rather than 227 in PAL), so a source whose
                    // line is shorter than the Amiga's own is tracked;
                    // the hold at 00 covers the other direction, where
                    // the source's line is longer and the counter
                    // simply waits. Between them the counter follows
                    // any source within a clock of its own rate.
                    //
                    // A core that started every reset line at 00 would
                    // have neither: it would free-run at its own rate
                    // with the pulses doing nothing but round off, and
                    // the picture would creep against the source.
                    //
                    // ERSY is tested ONCE per decision and not twice:
                    // `hsy_act` already carries it, so an enclosing
                    // `if (ersy)` around this would be the same gate a
                    // second time -- and a mutation that removed either
                    // copy would be invisible, which is how this was
                    // found. The hold needs its own test because the
                    // condition is otherwise true on every line of a
                    // free-running NTSC frame.
                    if (hsy_act) begin
                        h     <= 9'd1;
                        lol_q <= 1'b0;
                    end else if (ersy && (pal_mode || lol_q)) begin
                        h_held <= 1'b1;
                    end

                    if (v_last) begin
                        v <= 11'd0;
                        // The field alternates only when interlaced.
                        if (lace)
                            lof_q <= ~lof_q;
                    end else begin
                        v <= v + 11'd1;
                    end

                    // ---- ERSY: the external vertical reset ------------
                    //
                    // "if an external VSY* pulse is applied, the
                    // vertical counter will be reset to count 000
                    // (first line) and the long-field condition is set
                    // at the beginning of the next horizontal line".
                    // In non-interlaced mode the counter is reset the
                    // same way and the field length follows whatever
                    // software last wrote to FRAME -- so LOF is only
                    // forced when interlaced.
                    //
                    // It lands on a LINE boundary and not where the
                    // pulse arrived, which is what the level sample
                    // above gives: the pulse is up to a line wide and
                    // covers exactly one boundary, so asking "is it
                    // asserted?" there applies it once.
                    if (vsy_act) begin
                        v <= 11'd0;
                        if (lace)
                            lof_q <= 1'b1;
                    end
                end else begin
                    h <= h + 9'd1;
                end
            end
        end
    end

    assign hpos = h;
    assign vpos = v;
    assign lof  = lof_q;
    assign lol  = lol_q;

    // ---- sync and blanking -------------------------------------------------
    //
    // Each has its own enable, and every one of them needs VARBEAMEN as
    // well: software sets up the registers, then throws the master
    // switch. The fixed positions are the OCS ones and are what an OCS
    // part always uses.
    //
    // Blanking is a FLIP-FLOP set at the start position and cleared at
    // the stop position, not a comparison -- which matters because the
    // horizontal blank wraps around the end of a line (it starts late
    // and ends early in the next one) and because the default VBSTRT is
    // line 0, where a comparison "v >= vbstrt" would be true for the
    // whole frame and blank the entire display.
    logic hblank_prog, vblank_prog;

    always_ff @(posedge clk) begin
        if (rst) begin
            hblank_prog <= 1'b0;
            vblank_prog <= 1'b0;
        end else if (cck) begin
            if (h == hbstop)      hblank_prog <= 1'b0;
            else if (h == hbstrt) hblank_prog <= 1'b1;

            if (line_start) begin
                if (v == vbstop)      vblank_prog <= 1'b0;
                else if (v == vbstrt) vblank_prog <= 1'b1;
            end
        end
    end

    // The positions in force: the registers when software has taken the
    // beam over, the parameters otherwise. Named once, because the
    // composite sync and the serration below need them too.
    wire [8:0]  hs_start = (varbeamen && varhsyen) ? hsstrt : 9'(HSYNC_START);
    wire [8:0]  hs_stop  = (varbeamen && varhsyen) ? hsstop : 9'(HSYNC_END);
    wire [10:0] vs_start = (varbeamen && varvsyen) ? vsstrt : 11'(VSYNC_START);
    wire [10:0] vs_stop  = (varbeamen && varvsyen) ? vsstop : 11'(VSYNC_END);

    assign hsync  = (h >= hs_start) & (h < hs_stop);

    // ---- VERTICAL SYNC, AND HCENTER ----------------------------------------
    //
    // An interlaced display's two fields are HALF A LINE apart, and that
    // half line lives in the vertical sync: one field's pulse starts
    // where horizontal sync starts, the other's starts halfway along the
    // line -- at HCENTER. A receiver measures the displacement and puts
    // the field between the other's scanlines. Without it both fields
    // land on top of each other and an interlaced picture is just a
    // flickering non-interlaced one.
    //
    // So vertical sync is NOT a line comparison: it is a flip-flop set
    // and cleared at (line, position) pairs. The four positions are
    // minimig's agnus_beamcounter.v, which is the only place found that
    // writes them down:
    //
    //   short frame   set at (VSSTRT, HSSTRT)    clear at (VSSTOP,   HCENTER)
    //   long frame    set at (VSSTRT, HCENTER)   clear at (VSSTOP+1, HSSTRT)
    //
    // Note the asymmetry: the long frame's pulse starts half a line late
    // and so must end half a line late, which is the NEXT line's
    // HSSTRT -- hence VSSTOP+1. A core that used VSSTOP there would make
    // the long field's pulse half a line short.
    //
    // HCENTER is a programmable-beam register, so on a fixed display the
    // position used is the parameter's own HSYNC_START and the pulse is
    // a whole number of lines -- which is what a fixed interlaced Amiga
    // display does here, and is the one place this core is known to
    // differ from the chip. See doc/agnus_ecs.md.
    wire [8:0] hcenter_eff = (varbeamen && varhsyen) ? hcenter
                                                     : 9'(HSYNC_START);

    wire vs_set   = lof_q ? ((v == vs_start) & (h == hcenter_eff))
                          : ((v == vs_start) & (h == hs_start));
    wire vs_clear = lof_q ? ((v == vs_stop + 11'd1) & (h == hs_start))
                          : ((v == vs_stop)         & (h == hcenter_eff));

    logic vsync_q;
    always_ff @(posedge clk) begin
        if (rst)
            vsync_q <= 1'b0;
        else if (cck) begin
            // Clear first: a one-line pulse would otherwise never end.
            if (vs_clear)    vsync_q <= 1'b0;
            else if (vs_set) vsync_q <= 1'b1;
        end
    end

    assign vsync = vsync_q;

    // ---- COMPOSITE SYNC ----------------------------------------------------
    //
    // The two syncs on one wire, which is what a composite or S-video
    // encoder is given: /CSY (pin 39 on an 8367) carries horizontal sync
    // on every line and vertical sync where it falls.
    //
    // SERRATION. A vertical sync pulse that simply swallowed the
    // horizontal ones would leave a receiver with nothing to lock its
    // line oscillator to for three lines. So the pulse is broken --
    // serrated -- just before each horizontal sync position, and
    // minimig's agnus_beamcounter.v records why it matters in practice:
    // "apparently generating csync from vsync alligned with leading edge
    // of hsync results in malfunction of the AD724 CVBS/S-Video encoder
    // (no colour in interlaced mode)". The window is one sync pulse
    // width, immediately before HSSTRT.
    wire [8:0] hs_width = hs_stop - hs_start;
    wire       vser     = (h >= (hs_start - hs_width)) & (h < hs_start);

    assign csync = (hsync | vsync) & ~vser;
    wire [10:0] vbl_end_fixed = pal_mode ? 11'(VBLANK_END) : 11'(VBLANK_END_NTSC);
    wire [10:0] vbl_last = (varbeamen && varvben) ? (vbstop - 11'd1)
                                                 : (vbl_end_fixed - 11'd1);

    assign vblend = (v == vbl_last);

    assign hblank = varbeamen             ? hblank_prog : (h < 9'(HBLANK_END));
    assign vblank = (varbeamen && varvben) ? vblank_prog : (v < vbl_end_fixed);

    // ---- reads ---------------------------------------------------------------
    //
    // VPOSR carries only the long-frame bit and the top bit of the
    // vertical counter; everything else is in VHPOSR. Bits 14..8 are the
    // chip identification on ECS Agnus and read zero on OCS.
    //
    // ECS reports more: LOL in bit 7, so software can tell which kind of
    // line it is looking at, and three bits of vertical position
    // instead of one, because the counter is eleven bits wide.
    always_comb begin
        if (sel_vposr)
            // LOF and LOL are NOT latched: they say what kind of frame
            // and line the machine is on, not where the beam is, and
            // software reading them is asking about now.
            dout = (ECS != 0)
                 ? {lof_q, 7'b0000000, lol_q, 4'b0000, v_rd[10:8]}
                 : {lof_q, 7'b0000000, 7'b0000000, v_rd[8]};
        else if (sel_vhposr)
            // The horizontal counter IS in colour clocks (0..226), so
            // the byte the datasheet calls H8..H1 is that count. An
            // earlier version reported h[8:1] here, dividing by two a
            // second time, and the copper's position comparison
            // disagreed with the counter by a factor of two.
            dout = {v_rd[7:0], h_rd};
        else
            dout = 16'h0000;
    end

    assign dout_oe = sel_vposr | sel_vhposr;

endmodule

`default_nettype wire
