// agnus_dma.sv - DMACON and the DMA time-slot allocator.
//
// Agnus owns the chip RAM bus and hands out one cycle at a time. A
// horizontal line is about 227.5 colour clocks of roughly 280 ns each,
// and the Hardware Reference Manual allocates them like this:
//
//   memory refresh   4 cycles
//   disk DMA         3 cycles
//   audio DMA        4 cycles   (one per channel)
//   sprite DMA      16 cycles   (two per sprite)
//   bitplane DMA    80 cycles   in the display window
//
// Those five counts are quoted directly from the manual. The PRIORITY
// order is quoted too:
//
//   "Disk, audio, display, and sprite DMA share the highest priority.
//    Display DMA outranks sprite DMA in certain conditions. The Copper
//    comes next. The blitter is below the Copper. The 68000 has the
//    lowest priority."
//
// which is why a wide or deep display slows the CPU down: the bitplanes
// take their slots first and the 68000 gets what is left.
//
// UNVERIFIED: WHICH colour clock each group sits on. The manual gives
// the counts in text and the actual positions only in Figure 6-9, which
// is an image; published slot numbers differ between sources because
// they disagree about where the horizontal counter starts (minimig's is
// offset by four colour clocks from the manual's). So the positions
// below are PARAMETERS with a self-consistent layout that matches the
// documented counts, and the absolute numbering needs Figure 6-9 or a
// logic analyser to pin down. Software never sees these numbers
// directly; what it sees is the copper's beam comparison, which is
// handled in agnus_beam and agnus_copper.
//
// THE PARITY IS DOCUMENTED, even though the absolute positions are not.
// The HRM (2, "The Copper is a two-cycle processor"): "the Copper ...
// requests the bus only during odd-numbered memory cycles. This prevents
// collision with audio, disk, refresh, sprites, and most low resolution
// display DMA access, all of which use only the even-numbered memory
// cycles." Its Figure 6-11 puts lores planes 4, 2, 3, 1 on offsets 1, 3,
// 5, 7 of the eight-clock unit and 6, 5 on 2, 6. minimig (agnus.v: fixed
// DMA in slot 3, the copper in slot 1; agnus_bitplanedma.v: the unit
// starts on the copper's parity, planes 4, 2, 3, 1 on its odd steps)
// agrees, and so does WinUAE's cycle_sequences. So: the fixed slots and
// lores planes 1-4 share ONE parity; the copper, and planes 5-8, the
// other. The HRM's own absolute labels contradict each other (chapter 6
// gives the 68000 the even cycles), so only the relation is taken.
//
// In THIS core's numbering DDFSTRT is even, so a unit starts on an even
// colour clock and lores planes 1-4 are on ODD ones. The fixed slots are
// therefore on ODD colour clocks and the copper gets the EVEN ones. Until
// 25 Dec 2026 both were the other way round -- fixed even, copper odd --
// which put the copper on planes 1-4's parity: with four or more lores
// planes the copper got no slot at all in the fetch window, and a
// 6-plane screen's mid-line BPLxMOD write landed a line late.
//
// A 4-bitplane lores display still leaves the copper and the CPU every
// other clock; a 6-bitplane one takes half of those.
//
// BLITHOG, DMACON bit 10, is the "blitter nasty" bit:
//
//   "If set, the blitter keeps the bus for every available Chip memory
//    cycle. If clear, the blitter monitors 68000 requests and releases
//    one cycle if the CPU is denied three consecutive memory cycles."
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module agnus_dma #(
    // The first colour clock of each group. See the UNVERIFIED note.
    parameter int SLOT_REFRESH = 1,    // 4 slots: 1, 3, 5, 7
    parameter int SLOT_DISK    = 9,    // 3 slots: 9, 11, 13
    parameter int SLOT_AUDIO   = 15,   // 4 slots: 15, 17, 19, 21
    parameter int SLOT_SPRITE  = 23    // 16 slots: 23..53 odd
) (
    input  var logic         clk,
    input  var logic         rst,
    input  var logic         cck,

    input  var logic         we,
    input  var logic [8:1]   addr,
    input  var logic [15:0]  din,
    output var logic [15:0]  dout,
    output var logic         dout_oe,    // this block is answering

    input  var logic [8:0]   hpos,
    // The beam counter is HELD (agnus_beam.sv: ERSY set and no HSY*), so
    // hpos is not moving. See "a held beam" below.
    input  var logic         beam_held,
    input  var logic         display_window,  // bitplane fetch is allowed

    // The display's shape, which decides how many slots of each group
    // the bitplanes take. Agnus has both from BPLCON0; this block
    // cannot see it.
    input  var logic [3:0]   bpu,
    input  var logic         hires,
    input  var logic         shres,      // ECS/AGA SHRES; low on OCS

    // ...and how WIDE each of those fetches is, which is FMODE on an
    // AGA part: one, two or four words. A wide fetch covers two or
    // four word periods' worth of screen in one slot, so the slots
    // are that much further apart -- a plane needs one slot every 16
    // colour clocks for a 64-bit hires fetch where a 16-bit one wants
    // one every four. The fetch engine decodes FMODE and hands the
    // number over (agnus_bpldma.sv); a part without FMODE ties it to
    // one and gets what it always got.
    input  var logic [2:0]   bpl_words,

    // ...and where those fetch units START, which is the fetch
    // window's own start: see agnus_bpldma.sv, which works it out.
    input  var logic [4:0]   bpl_start,

    // Requests, one per client.
    input  var logic         dsk_req,
    input  var logic [3:0]   aud_req,
    input  var logic [7:0]   spr_req,
    input  var logic         bpl_req,
    input  var logic         cop_req,
    input  var logic         blt_req,
    input  var logic         blt_want,   // the blitter is between two cycles of its sequence
    input  var logic         cpu_req,

    // Grants. At most one is asserted in any colour clock.
    output var logic         dsk_ack,
    output var logic [3:0]   aud_ack,
    output var logic [7:0]   spr_ack,
    output var logic         bpl_ack,
    // Which plane this colour clock's bitplane slot belongs to (0 is
    // BPL1). The slot decides the plane, not the fetch engine: see
    // "WHICH PLANE A SLOT FETCHES" below.
    output var logic [2:0]   bpl_slot_plane,
    output var logic         cop_ack,
    output var logic         blt_ack,
    output var logic         cpu_ack,
    output var logic         refresh,         // this slot is DRAM refresh

    input  var logic         blt_busy,
    input  var logic         blt_zero,

    output var logic [15:0]  dmacon_out
);

    localparam logic [8:0] A_DMACONR = 9'h002;
    localparam logic [8:0] A_DMACON  = 9'h096;

    wire sel_conr = (addr == A_DMACONR[8:1]);
    wire wr_con   = we & (addr == A_DMACON[8:1]);

    // DMACON's writable bits: 10 BLTPRI, 9 DMAEN, 8 BPLEN, 7 COPEN,
    // 6 BLTEN, 5 SPREN, 4 DSKEN, 3..0 AUD3EN..AUD0EN.
    logic [10:0] dmacon;

    always_ff @(posedge clk) begin
        if (rst)
            dmacon <= 11'd0;
        else if (wr_con) begin
            if (din[15])
                dmacon <= dmacon |  din[10:0];
            else
                dmacon <= dmacon & ~din[10:0];
        end
    end

    wire       bltpri = dmacon[10];
    wire       dmaen  = dmacon[9];
    wire       bplen  = dmacon[8];
    wire       copen  = dmacon[7];
    wire       blten  = dmacon[6];
    wire       spren  = dmacon[5];
    wire       dsken  = dmacon[4];
    wire [3:0] auden  = dmacon[3:0];

    assign dmacon_out = {5'b00000, dmacon};

    // DMACONR also reports the blitter's two status bits.
    always_comb begin
        if (sel_conr)
            dout = {1'b0, blt_busy, blt_zero, 2'b00, dmacon};
        else
            dout = 16'h0000;
    end

    assign dout_oe = sel_conr;

    // ---- which slot is this? ------------------------------------------------
    //
    // Every dedicated slot is on an ODD colour clock, the parity of lores
    // planes 1-4 (see the note at the top), so the even ones are the
    // copper's.
    wire fixed_par = hpos[0];

    // Range tested as an OFFSET from each group's base, not as a pair
    // of comparisons against hpos. An offset wraps when hpos is below
    // the base, so a single unsigned "< size" covers both ends -- and
    // it stays correct for a base of zero, where "hpos >= 0" would be
    // an always-true comparison that only works by accident.
    wire [8:0] ref_off = hpos - 9'(SLOT_REFRESH);
    wire [8:0] dsk_off = hpos - 9'(SLOT_DISK);
    wire [8:0] aud_off = hpos - 9'(SLOT_AUDIO);
    wire [8:0] spr_off = hpos - 9'(SLOT_SPRITE);

    // ---- A HELD BEAM ----------------------------------------------------
    //
    // With ERSY set and no HSY* arriving, the horizontal counter rolls
    // over and is held at count 00 (agnus_beam.sv, from §15.1). Every
    // fixed slot is decoded from hpos, so a held counter would decode the
    // SAME slot on every colour clock -- and count 00 was a refresh slot
    // in this layout until the fixed slots moved to the odd clocks, so
    // the CPU would never be granted a cycle again. Count 00 has no slot
    // now; the gate stays, because a held count is not a slot whatever
    // count it is held at.
    //
    // A real machine does not do that, and Kickstart is the evidence:
    // Kickstart 3.1's graphics.library probes for a genlock by writing
    // BPLCON0 = $0102 (ERSY) and then reading VHPOSR 373 times to see
    // whether the beam still moves (A4000 ROM, $FAF9F2-$FAFA18). Every
    // Amiga without a genlock runs that probe and comes back from it,
    // so the CPU keeps getting cycles while the counter is held. With
    // the slots decoded from a stuck count it did not: the 68040 waited
    // for a CPU slot on its first VHPOSR read and the machine stopped
    // (seen running the whole chipset under smol68k).
    //
    // So no fixed slot is decoded while the beam is held. That is the
    // least this evidence requires, not a claim about the silicon: the
    // DMA SLOT POSITIONS are this block's oldest unverified fact (see
    // the note at the top), and minimig, whose internal counter runs
    // four colour clocks AHEAD of the slot numbering, holds at a count
    // with no slot on it by construction -- a held refresh slot cannot
    // arise there. Which of the two is the die's is for Figure 6-9 or
    // a logic analyser.
    wire fixed = ~beam_held;

    wire is_refresh = fixed & fixed_par & (ref_off < 9'd8);
    wire is_disk    = fixed & fixed_par & (dsk_off < 9'd6);
    wire is_audio   = fixed & fixed_par & (aud_off < 9'd8);
    wire is_sprite  = fixed & fixed_par & (spr_off < 9'd32);
    // The bitplane slots are wherever the DATA FETCH WINDOW says, with
    // no base of their own. That is not a simplification -- it is why
    // the manual says display DMA outranks sprite DMA "in certain
    // conditions": with DDFSTRT early enough the fetch window overlaps
    // the sprite slots, the bitplanes take them, and the sprites lose
    // their data. A wide display costs you sprites, and this is the
    // mechanism.
    //
    // An earlier version bounded the bitplane region below by a
    // parameter, which made that overlap impossible and the documented
    // priority unreachable by any test.
    // ---- HOW MANY BITPLANE SLOTS A DISPLAY TAKES -------------------------
    //
    // Not "every even slot in the fetch window", which is what this
    // was: a display fetches ONE WORD PER PLANE per word period --
    // eight colour clocks in lores, four in hires -- so a one-plane
    // lores line takes twenty words across the standard window and
    // not seventy-six. Granting every spare slot fetches four times
    // the data a real machine does, which is only invisible as long
    // as nothing counts the words. An emulator's renderer counts
    // them.
    //
    // WHICH PLANE A SLOT FETCHES. Within a fetch unit the planes have
    // fixed slots, and a plane that is not enabled leaves its slot free
    // -- the planes do not close up. In lores the eight slots of a unit
    // fetch planes 8, 4, 6, 2, 7, 3, 5, 1 and in hires the four fetch
    // 4, 2, 3, 1: the Hardware Reference Manual's slot chart, and
    // WinUAE's cycle_sequences (custom.cpp) for the AGA planes. So
    // BPL1, whose write loads Denise's shifters, is in the LAST slot of
    // the unit however many planes there are.
    //
    // This took the first free slots in order until 9 Dec 2026, counting
    // the planes down. That put BPL1 -- and so the whole playfield --
    // one colour clock early for every plane short of the full set: a
    // one-plane lores screen at the standard DDFSTRT $38 showed its data
    // from pixel 14 at the window's left edge, with a sprite at HSTART
    // $81 + 100 landing fourteen pixels right of playfield column 100.
    // Found by the chipset compliance test's sprite-over-a-column screen
    // on the A4000 build, and in its simulation.
    //
    // The counts come out as before. Four lores planes still leave the
    // CPU every other slot (planes 1-4 are on offsets 7, 3, 5, 1); six
    // take two of the other four (offsets 2 and 6).
    //
    // AND A WIDE FETCH IS A WIDER UNIT. With FMODE a fetch is two or four
    // words -- two or four word periods of screen in one slot -- so the
    // unit stretches by the same factor: 4, 8 or 16 colour clocks in
    // hires and 8, 16 or 32 in lores. The planes' slots are the unit's
    // FIRST eight (four for a 16-bit hires fetch), in the same order;
    // the rest of the unit is free. An AGA Workbench is a 64-bit hires
    // screen; with the unit left at four this granted a slot four times
    // too often, a hundred and twenty-eight words a line where the
    // screen wanted forty-four. The CD32's animation (eight planes of
    // 64-bit hires, DDF $28 to $D8) needs its planes' slots at the
    // start of the unit to fit the line; spread out, its last unit
    // would want colour clocks a 227-clock line has not got.
    //
    // A display with more planes than its mode has slots for fetches
    // nothing, which is WinUAE's real_bitplane_number (a hires screen
    // with five or six planes on a 16-bit fetch).
    // The unit: a plane's fetch comes round every 8, 4 or 2 colour clocks
    // for a 16-bit fetch (lores, hires, super-hires), times the width.
    wire [5:0] grp_span = {2'b00, bpl_words, 1'b0} << (shres ? 0 : hires ? 1 : 2);
    wire [5:0] grp_pos  = ({1'b0, hpos[4:0]} - {1'b0, bpl_start})
                        & (grp_span - 6'd1);
    // The slots a unit has for planes: eight, but four for a 16-bit hires
    // fetch, and for super-hires two at 16 bits and four at 32 (WinUAE's
    // fm_maxplanes); the order of four is 4, 2, 3, 1 and of two 2, 1.
    wire       seq2     = shres && bpl_words == 3'd1;
    wire       seq4     = (hires && !shres && bpl_words == 3'd1) || (shres && bpl_words == 3'd2);
    logic [3:0] slot_n;                      // the slot's plane, 1-based; 0 none
    always_comb begin
        slot_n = 4'd0;
        if (seq2) begin
            slot_n = grp_pos[0] ? 4'd1 : 4'd2;
        end else if (seq4) begin
            unique case (grp_pos[1:0])
                2'd0: slot_n = 4'd4;
                2'd1: slot_n = 4'd2;
                2'd2: slot_n = 4'd3;
                2'd3: slot_n = 4'd1;
            endcase
        end else if (grp_pos < 6'd8) begin
            unique case (grp_pos[2:0])
                3'd0: slot_n = 4'd8;
                3'd1: slot_n = 4'd4;
                3'd2: slot_n = 4'd6;
                3'd3: slot_n = 4'd2;
                3'd4: slot_n = 4'd7;
                3'd5: slot_n = 4'd3;
                3'd6: slot_n = 4'd5;
                3'd7: slot_n = 4'd1;
            endcase
        end
    end
    wire fits   = seq2 ? (bpu <= 4'd2) : seq4 ? (bpu <= 4'd4) : 1'b1;
    wire is_bpl = display_window & fits & (slot_n != 4'd0) & (slot_n <= bpu);
    assign bpl_slot_plane = 3'(slot_n - 4'd1);

    // Which audio channel and which sprite this slot belongs to.
    wire [1:0] aud_n = aud_off[2:1];
    wire [2:0] spr_n = spr_off[4:2];

    // ---- the CPU starvation counter ------------------------------------------
    //
    // BLITHOG clear means the blitter gives up a cycle once the CPU has
    // been refused three in a row. Counted here because the arbiter is
    // the only thing that knows whether the CPU got its cycle.
    logic [1:0] cpu_denied;

    always_ff @(posedge clk) begin
        if (rst)
            cpu_denied <= 2'd0;
        else if (cck) begin
            if (cpu_ack)
                cpu_denied <= 2'd0;
            else if (cpu_req && cpu_denied != 2'd3)
                cpu_denied <= cpu_denied + 2'd1;
        end
    end

    wire blitter_yields = ~bltpri & (cpu_denied == 2'd3) & cpu_req;

    // ---- arbitration ----------------------------------------------------------
    //
    // One grant per colour clock, in the manual's order: refresh first
    // because DRAM cannot wait, then the fixed-slot devices, then the
    // copper, then the blitter, then the CPU with whatever is left.
    // THE COPPER ONLY GETS THE OTHER PARITY: the HRM's slot chart gives
    // refresh, disk, audio, sprites AND lores planes 1-4 one parity and
    // the copper only the other, so a copper fetch takes at least two
    // colour clocks a word. Granting it every free clock ran copper lists
    // twice as fast as the chip, and -- with WAIT's wake-up cycle --
    // compared the second half of the PAL idiom WAIT $FFDF / WAIT $2C01 on
    // line 255. Granting it planes 1-4's parity starved it for the whole
    // fetch window of any display of four or more lores planes.
    always_comb begin
        dsk_ack = 1'b0;
        aud_ack = 4'b0000;
        spr_ack = 8'b00000000;
        bpl_ack = 1'b0;
        cop_ack = 1'b0;
        blt_ack = 1'b0;
        cpu_ack = 1'b0;
        refresh = 1'b0;

        if (!cck) begin
            // Nothing is granted between colour clocks.
        end else if (is_refresh) begin
            // Refresh takes its slots whatever DMACON says: the DRAM
            // needs them even with every DMA channel disabled.
            refresh = 1'b1;
        end else if (!dmaen) begin
            // Master DMA off: every channel is dead and the CPU gets
            // everything that is not refresh.
            cpu_ack = cpu_req;
        end else if (is_disk && dsken && dsk_req) begin
            dsk_ack = 1'b1;
        end else if (is_audio && auden[aud_n] && aud_req[aud_n]) begin
            aud_ack[aud_n] = 1'b1;
        end else if (is_bpl && bplen && bpl_req) begin
            // Display DMA outranks sprite DMA, which is why a wide
            // display costs you sprites.
            bpl_ack = 1'b1;
        end else if (is_sprite && spren && spr_req[spr_n]) begin
            spr_ack[spr_n] = 1'b1;
        end else if (copen && cop_req && !fixed_par) begin
            cop_ack = 1'b1;
        end else if (blten && blt_req && !blitter_yields) begin
            blt_ack = 1'b1;
        end else if (blten && blt_want && !blitter_yields) begin
            // The blitter is in the middle of its sequence and is only
            // not asking THIS colour clock because the memory answered its
            // last cycle late in the slot (agnus_blitter.sv, "want"). The
            // real chip asks on every colour clock of a blit, so the slot
            // is the blitter's and nobody else's: it is simply not used.
            // Only a CPU refused three in a row with BLTPRI clear gets in
            // (blitter_yields), as it does for a slot the blitter asked for.
        end else begin
            cpu_ack = cpu_req;
        end
    end

endmodule

`default_nettype wire
