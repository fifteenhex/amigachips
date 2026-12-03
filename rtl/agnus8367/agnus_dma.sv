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
// The layout used puts every dedicated slot on an EVEN colour clock,
// which leaves the odd ones for the 68000 -- the behaviour that makes a
// 4-bitplane lores display run the CPU at full speed and a 6-bitplane
// one halve it.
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
    parameter int SLOT_REFRESH = 0,    // 4 slots: 0, 2, 4, 6
    parameter int SLOT_DISK    = 8,    // 3 slots: 8, 10, 12
    parameter int SLOT_AUDIO   = 14,   // 4 slots: 14, 16, 18, 20
    parameter int SLOT_SPRITE  = 22    // 16 slots: 22..52 even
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
    input  var logic         cpu_req,

    // Grants. At most one is asserted in any colour clock.
    output var logic         dsk_ack,
    output var logic [3:0]   aud_ack,
    output var logic [7:0]   spr_ack,
    output var logic         bpl_ack,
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
    // Every dedicated slot is on an even colour clock, so the odd ones
    // are always available to the 68000.
    wire even_slot = ~hpos[0];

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
    // SAME slot on every colour clock -- and count 00 is a refresh slot
    // in this layout, so the CPU would never be granted a cycle again.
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

    wire is_refresh = fixed & even_slot & (ref_off < 9'd8);
    wire is_disk    = fixed & even_slot & (dsk_off < 9'd6);
    wire is_audio   = fixed & even_slot & (aud_off < 9'd8);
    wire is_sprite  = fixed & even_slot & (spr_off < 9'd32);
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
    // The COUNTS are the manual's, in text: four bitplanes in lores
    // cost the CPU nothing (they fit in the four even slots of each
    // eight) and six halve it (two spill onto odd slots). So the rank
    // below takes the even slots of a group first and the odd ones
    // after, and a display gets `bpu` of them.
    //
    // The POSITIONS within the group remain Figure 6-9's, which is an
    // image this project has not got -- the same open question as
    // every other slot group here, and recorded in doc/agnus8367.md.
    //
    // AND THE GROUP IS AS WIDE AS THE FETCH IS. With FMODE a fetch is
    // two or four words, which is two or four word periods of screen
    // in one slot, so the group stretches by the same factor: 4, 8 or
    // 16 colour clocks in hires and 8, 16 or 32 in lores. An AGA
    // Workbench is a 64-bit hires screen, and with the group left at
    // four this granted a slot four times too often -- a hundred and
    // twenty-eight words a line where the screen wanted forty-four.
    wire [5:0] grp_span = {2'b00, bpl_words, 1'b0} << (hires ? 1 : 2);
    wire [5:0] grp_pos  = ({1'b0, hpos[4:0]} - {1'b0, bpl_start})
                        & (grp_span - 6'd1);
    wire [5:0] grp_half = grp_span >> 1;
    //
    // AND A WIDE FETCH TAKES CONSECUTIVE CLOCKS, not every other one.
    // The even-first order above is what keeps a 68000 alive through
    // a four-plane lores display, and it only makes sense for a fetch
    // that is ONE memory cycle: a wide fetch is two or four, so its
    // clocks are consecutive by construction and the planes pack
    // against the start of the unit.
    //
    // THE EVIDENCE IS TWO GUESTS' MODULOS. A CD32's animation is
    // eight planes of 64-bit hires with DDF $28 to $D8 and a modulo
    // that expects 48 words a plane; an AGA Workbench is two planes
    // of the same with DDF $38 to $D8 and expects 44. Spread every
    // other clock, the last unit of the CD32's line would want colour
    // clocks $E4 and $E6, which a 227-clock line has not got, and
    // three of its eight planes come out four words short -- which is
    // a picture with coloured streaks through it. Packed, both counts
    // come out and both screens are right. The positions WITHIN a
    // unit are the open question of this block (see doc/agnus8367.md,
    // Figure 6-9); this is the arrangement that two real screens
    // agree with.
    wire [5:0] grp_rank = (bpl_words == 3'd1)
                        ? (grp_pos[0] ? grp_half + (grp_pos >> 1)
                                      : (grp_pos >> 1))
                        : grp_pos;
    wire is_bpl     = display_window & (grp_rank < {2'b00, bpu});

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
    // refresh, disk, audio and sprites one parity and the copper only the
    // other, so a copper fetch takes at least two colour clocks a word.
    // Granting it every free clock ran copper lists twice as fast as the
    // chip, and -- with WAIT's wake-up cycle -- compared the second half
    // of the PAL idiom WAIT $FFDF / WAIT $2C01 on line 255.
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
        end else if (copen && cop_req && !even_slot) begin
            cop_ack = 1'b1;
        end else if (blten && blt_req && !blitter_yields) begin
            blt_ack = 1'b1;
        end else begin
            cpu_ack = cpu_req;
        end
    end

endmodule

`default_nettype wire
