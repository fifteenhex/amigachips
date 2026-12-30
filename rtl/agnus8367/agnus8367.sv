// agnus8367.sv - Agnus: the address generator.
//
// Agnus owns the chip RAM bus and the machine's sense of time. It counts
// the beam, hands out one memory cycle at a time, holds every DMA
// pointer, runs the copper and the blitter, and feeds Denise its
// bitplane data. The CPU gets what is left over, which is why an Amiga
// slows down when the display gets wide.
//
//   agnus_beam     the beam counters, sync, VPOSR/VHPOSR
//   agnus_dma      DMACON and the time-slot allocator
//   agnus_bpldma   bitplane pointers, modulos, the two windows
//   agnus_ptrdma   sprite, audio and disk pointers
//   agnus_copper   the display coprocessor
//   agnus_blitter  three sources, one destination, any boolean function
//
// THE REGISTER BUS GOES BOTH WAYS. Agnus does not just receive register
// writes, it PERFORMS them: a copper MOVE is a register write, and so is
// every bitplane word it fetches, which it writes to BPL1DAT..BPL6DAT
// for Denise to shift. So the `rga_*` outputs are Agnus writing to the
// rest of the chipset, and they are fed back into Agnus's own register
// input as well -- a copper MOVE to BPLCON0 has to reach Agnus too,
// because BPU lives there.
//
// BPL1DAT IS WRITTEN LAST on each fetch pass, because Denise loads every
// bitplane shifter when BPL1DAT is written: each plane has a fixed slot in
// a fetch unit and BPL1's is the last (agnus_dma.sv).
//
// NOT IMPLEMENTED: DRAM refresh does nothing beyond consuming its four
// slots per line -- there is no RAS/CAS generation here, because an FPGA
// recreation is talking to a memory controller rather than to DRAM
// directly. The slots are still reserved so the arbitration matches.
// Also missing: the ECS Agnus features (bigger chip RAM, the extra
// modes) and the blitter's line and fill modes. See doc/agnus8367.md.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module agnus8367 #(
    // 0 = OCS (8361/8367/8370/8371), 1 = ECS (8372A/8375): the
    // programmable beam and the ECS display window.
    parameter int ECS = 0,

    // 0 = six bitplanes, 1 = AGA's eight (Alice). BPLCON0 grows a
    // fourth BPU bit and there are two more bitplane pointers.
    parameter int AGA = 0,

    // See agnus_ptrdma.sv: a fast CPU's loop pointer. Off is the chip.
    parameter bit AUD_LC_AT_ON = 1'b0
) (
    input  var logic         clk,
    input  var logic         rst,
    input  var logic         cck,          // colour clock enable

    input  var logic         ntsc,
    input  var logic         lace,

    // External sync for a genlock: BPLCON0's ERSY bit and the two
    // reset pins. What the counters do with them is documented -- see
    // rtl/agnus8367/agnus_beam.sv and doc/agnus8367.md.
    input  var logic         ersy,
    input  var logic         hsy_n,
    input  var logic         vsy_n,

    // The light pen: BPLCON0's LPEN bit and the /LP pin. Agnus latches
    // the beam position when the pen fires and reports it through VPOSR
    // and VHPOSR -- see rtl/agnus8367/agnus_beam.sv.
    input  var logic         lpen,
    input  var logic         lp_n,

    // ---- the CPU's register accesses ----
    input  var logic         cpu_we,
    input  var logic [8:1]   cpu_addr,
    input  var logic [15:0]  cpu_din,
    output var logic [15:0]  dout,
    // WHETHER THIS CHIP IS ANSWERING. DMACONR reads zero with DMA off
    // and VPOSR reads zero in the top field of a short frame, so
    // `dout` cannot tell "my register, reading zero" from "not my
    // register" -- and only the first may drive the chip bus. The pad
    // layer needs the difference; see doc/pads.md.
    output var logic         dout_oe,

    // ---- what Agnus writes to the rest of the chipset ----
    output var logic         rga_we,
    output var logic [8:1]   rga_addr,
    output var logic [15:0]  rga_data,

    // ---- chip RAM ----
    output var logic         mem_req,
    // FMODE's page-mode bits, resolved against WHICH client was granted
    // this slot. The memory controller uses it to skip the row address
    // when the next word of a fetch is in the row already open -- see
    // rtl/agnus8367/agnus_fat.sv. A chip without a DRAM controller of
    // its own ignores it.
    output var logic         mem_page,
    output var logic         mem_wr,
    output var logic [20:1]  mem_addr,
    output var logic [15:0]  mem_dout,
    input  var logic [15:0]  mem_din,
    input  var logic         mem_ack,
    // With mem_ack: the client that word was for wants the NEXT word of
    // the same fetch straight away -- an AGA wide fetch, bitplane or
    // sprite. A memory that has the whole block at hand (agnus_fat's
    // WIDE_MEM) answers it on the next clock.
    output var logic         mem_more,

    // ---- Paula's DMA requests ----
    input  var logic         dsk_req,
    // A disk READ writes memory: Paula's word, and which way the disk
    // DMA is going (1 = to memory). On the real chip the word comes over
    // the data bus from DSKDATR in the disk slot; here it is a port.
    input  var logic         dsk_wr,
    input  var logic [15:0]  dsk_dout,
    input  var logic [3:0]   aud_req,
    input  var logic [3:0]   aud_reload,

    output var logic         dsk_ack,
    output var logic [3:0]   aud_ack,
    output var logic [7:0]   spr_ack,

    // ---- the CPU's bid for a memory cycle ----
    input  var logic         cpu_req,
    output var logic         cpu_ack,

    // ---- timing out, for Denise ----
    output var logic [8:0]   hpos,
    output var logic [10:0]  vpos,
    output var logic         line_start,
    output var logic         diw_active,
    output var logic         hsync,
    output var logic         vsync,
    // Composite sync, for the /CSY pin -- the two syncs on one wire,
    // with the serration a colour encoder needs. See agnus_beam.sv.
    output var logic         csync,
    // BEAMCON0's polarity bits, 2..0 = CSYNCTRUE, VSYNCTRUE, HSYNCTRUE.
    // The pad layer applies them: whether a pulse is active high is a
    // property of the pin, not of the counters.
    output var logic [2:0]   sync_true,
    output var logic         hblank,
    output var logic         vblank,
    output var logic         lof,          // this is a long frame
    output var logic         lol,          // this LINE is the long one
    output var logic         pal_mode,     // BEAMCON0 PAL, or ~ntsc
    output var logic         diw_line,     // this LINE is a display line
    output var logic         refresh,      // this slot is a DRAM refresh

    // A slot was granted while the memory was still busy with the
    // previous one, which loses a fetch. Impossible on hardware -- a
    // slot is longer than a memory cycle -- and possible in a
    // simulation whose colour clock is faster than its memory, so it is
    // reported rather than ignored.
    output var logic         mem_overrun,

    // ---- interrupts out, for Paula ----
    output var logic         int_vertb,
    output var logic         int_blit
);

    // ---- the register bus ---------------------------------------------------
    //
    // Every block sees the CPU's writes AND the copper's, because a
    // copper MOVE must reach the same registers a CPU write would.
    logic        cop_we;
    logic [8:1]  cop_addr;
    logic [15:0] cop_data;

    // Bitplane data writes, which Agnus performs after each fetch.
    logic        bpl_we;
    logic [8:1]  bpl_addr;
    logic [15:0] bpl_data;

    // One write a clock goes through the register bus. A bitplane fetch,
    // a copper MOVE and a sprite fetch cannot meet -- each writes on the
    // strength of a DMA slot and the allocator grants one at a time.
    //
    // A CPU WRITE IS NEVER LOST TO ONE OF THEM. On the real chip the CPU
    // reaches a register only in a slot of its own, so it cannot meet a
    // DMA write either; a host that offers its write in any clock can,
    // and the mux used to give that clock to the DMA write and drop the
    // CPU's without a trace -- a lost DMACON, BLTSIZE or colour write,
    // which looks like a random hang. So a CPU write offered in the clock
    // of a DMA write waits in a short queue and goes in the first clock
    // nobody else writes, in order, ahead of any later CPU write. Four
    // entries cover the longest run of DMA writes (an FMODE 3 fetch's
    // four words) against a host that writes every clock through it;
    // a host that keeps writing every clock for longer than that has to
    // look at rga_we, as the A4000 build's does. A read is not queued:
    // it sees the CPU's address unless a write is going through.
    wire        dma_we = cop_we | bpl_we | spr_rga_we;

    logic [2:0]  hq_n;                    // writes waiting, 0..4
    logic [8:1]  hq_addr [4];
    logic [15:0] hq_din  [4];
    // The CPU's write this clock: the oldest waiting, else the one offered.
    wire        cpu_wr   = ~dma_we & ((hq_n != 3'd0) | cpu_we);
    wire [8:1]  cpu_wa   = (hq_n != 3'd0) ? hq_addr[0] : cpu_addr;
    wire [15:0] cpu_wd   = (hq_n != 3'd0) ? hq_din[0]  : cpu_din;
    // An offered write that does not go in this clock joins the queue --
    // a full one too, when its oldest entry leaves in the same clock.
    wire        hq_pop   = cpu_wr & (hq_n != 3'd0);
    wire        hq_push  = cpu_we & (dma_we | (hq_n != 3'd0))
                         & ((hq_n != 3'd4) | hq_pop);
    wire [2:0]  hq_tail  = hq_n - 3'(hq_pop);

    always_ff @(posedge clk) begin
        if (rst)
            hq_n <= 3'd0;
        else begin
            if (hq_pop)
                for (int i = 0; i < 3; i++) begin
                    hq_addr[i] <= hq_addr[i + 1];
                    hq_din[i]  <= hq_din[i + 1];
                end
            if (hq_push) begin
                hq_addr[2'(hq_tail)] <= cpu_addr;
                hq_din[2'(hq_tail)]  <= cpu_din;
            end
            hq_n <= hq_tail + 3'(hq_push);
        end
    end

    wire        reg_we   = cpu_wr | dma_we;
    // The address DEFAULTS to the CPU's, because a READ needs it too --
    // and on a read cpu_we is low. Selecting the CPU's address only
    // when it is writing left every read looking at whatever Agnus
    // happened to be writing, so DMACONR, VPOSR and VHPOSR all returned
    // zero. Agnus's own writes take priority when they happen, and they
    // happen in DMA slots rather than in the CPU's.
    wire [8:1]  reg_addr = cop_we     ? cop_addr
                         : bpl_we     ? bpl_addr
                         : spr_rga_we ? spr_rga_addr
                         : cpu_wr     ? cpu_wa : cpu_addr;
    wire [15:0] reg_din  = cop_we     ? cop_data
                         : bpl_we     ? bpl_data
                         : spr_rga_we ? spr_rga_data : cpu_wd;

    // Three things write to the rest of the chipset: the copper, the
    // bitplane fetch and the sprite engine. They cannot collide --
    // each writes on the strength of a DMA slot and the allocator
    // grants one at a time -- so this is a mux and not an arbiter.
    assign rga_we   = cop_we | bpl_we | spr_rga_we;
    assign rga_addr = cop_we ? cop_addr
                    : bpl_we ? bpl_addr : spr_rga_addr;
    assign rga_data = cop_we ? cop_data
                    : bpl_we ? bpl_data : spr_rga_data;

    // ---- BPU, which Agnus needs and Denise owns ----------------------------
    //
    // BPLCON0 is Denise's register, but Agnus has to know how many
    // bitplanes to fetch, so it watches the writes go past and keeps
    // just that field. Storing the whole register here would duplicate
    // state that Denise is the owner of.
    // AGA has a FOURTH BPU bit, and it is not next to the other three:
    // it is BPLCON0 bit 4, because bits 11..8 were already taken when
    // eight bitplanes were added. A core that read bits 15..12 as the
    // field would see 8 planes as 0 and fetch nothing at all.
    logic [3:0] bpu_q;
    // ...and HIRES with it, which the slot allocator needs for the
    // same reason: a hires word period is four colour clocks where a
    // lores one is eight.
    logic       hires_q;
    // ...and SHRES (bit 6), ECS and AGA only: a super-hires word period is
    // two colour clocks.
    logic       shres_q;

    always_ff @(posedge clk) begin
        if (rst) begin
            bpu_q   <= 4'd0;
            hires_q <= 1'b0;
            shres_q <= 1'b0;
        end else if (reg_we && reg_addr == 8'(9'h100 >> 1)) begin
            bpu_q   <= {(AGA != 0) ? reg_din[4] : 1'b0, reg_din[14:12]};
            hires_q <= reg_din[15];
            shres_q <= (ECS != 0) && reg_din[6];
        end
    end

    wire [3:0] bpu = bpu_q;

    // ---- the beam ------------------------------------------------------------
    logic [15:0] dout_beam;
    logic        oe_beam;
    logic        frame_start;
    // BEAMCON0's HARDDIS, resolved in the beam block: the bitplane
    // fetch's HARDWARE limits are off.
    logic        harddis;
    // The horizontal counter held at 00 by ERSY with no HSY*.
    logic        beam_held;

    agnus_beam #(.ECS(ECS)) u_beam (
        .clk(clk), .rst(rst), .cck(cck),
        .ntsc(ntsc), .lace(lace),
        .ersy(ersy), .hsy_n(hsy_n), .vsy_n(vsy_n),
        .lpen(lpen), .lp_n(lp_n),
        .we(reg_we), .addr(reg_addr), .din(reg_din), .dout(dout_beam),
        .dout_oe(oe_beam),
        .hpos(hpos), .vpos(vpos), .lof(lof), .lol(lol), .pal_mode(pal_mode),
        .line_start(line_start), .frame_start(frame_start),
        .hsync(hsync), .vsync(vsync), .csync(csync),
        .sync_true(sync_true), .harddis(harddis),
        .hblank(hblank), .vblank(vblank),
        .vblend(vblend), .held(beam_held)
    );

    // VERTB is raised at the start of each frame, which is what makes
    // every Amiga program's main loop run at 50 or 60 Hz.
    assign int_vertb = frame_start;

    // ---- bitplane DMA --------------------------------------------------------
    logic        bpl_dma_req;
    logic [20:1] bpl_dma_addr;
    wire         bpl_dma_ack;
    logic        bpl_dma_more;
    logic [2:0]  fetch_plane;
    logic [2:0]  bpl_slot_plane;
    logic        g_bpl;              // the allocator's bitplane grant, below
    logic        bpagem, sscan2;
    logic [2:0]  spr_words;
    logic [2:0]  bpl_words;
    logic [4:0]  bpl_start;
    logic        spr_dma_more;
    logic        display_window;

    agnus_bpldma #(.ECS(ECS), .PLANES((AGA != 0) ? 8 : 6)) u_bpldma (
        .clk(clk), .rst(rst),
        .we(reg_we), .addr(reg_addr), .din(reg_din),
        .hpos(hpos), .vpos(vpos), .line_end(line_start), .bpu(bpu),
        .hires(hires_q), .shres(shres_q),
        .dma_req(bpl_dma_req), .dma_more(bpl_dma_more),
        .dma_addr(bpl_dma_addr),
        .dma_ack(bpl_dma_ack),
        .dma_grant(g_bpl), .slot_plane(bpl_slot_plane),
        .fetch_plane(fetch_plane),
        .bpagem(bpagem), .sscan2(sscan2), .spr_words(spr_words),
        .bpl_words(bpl_words), .bpl_start(bpl_start),
        .hard_disable(harddis),
        .display_window(display_window),
        .diw_active(diw_active), .diw_line(diw_line)
    );

    // ---- the slot allocator ---------------------------------------------------
    //
    // THE ALLOCATOR GRANTS A SLOT; THE MEMORY FINISHES THE CYCLE. Those
    // are two different moments, and a client has to be told about the
    // second one, because that is when its data exists.
    //
    // With a memory that answers in the same cycle -- which is what a
    // memory controller in an FPGA does, and what agnus8367's own
    // testbench provides -- the two coincide and this costs nothing.
    // With a real DRAM controller under it, as Fat Agnus has, the
    // answer comes several clocks later: the grant pulse is long gone,
    // and a client that captured its data at the grant captures
    // nothing. That is exactly what happened here -- Fat Agnus fetched
    // bitplane data for a whole frame and wrote not one word of it to
    // Denise -- and it was found by Alice's testbench counting the
    // BPLxDAT writes, which nothing before it had done.
    //
    // So: the grant is LATCHED, the address stays presented until the
    // memory answers, and each client's acknowledgement is its latched
    // grant AND the memory's answer.
    logic [15:0] dout_dma;
    logic        oe_dma;
    // Only two bits of DMACON are wanted here -- DMAEN and SPREN, for
    // the sprite engine. The allocator owns the register and acts on
    // the rest of it itself; this is a tap, not a second copy.
    logic [15:0] dmacon;
    wire spr_dma_ena = dmacon[9] & dmacon[5];
    logic        cop_dma_req;
    wire         cop_dma_ack;
    logic        blt_dma_req, blt_busy, blt_zero, blt_want;
    wire         blt_dma_ack;

    // What the allocator granted this colour clock.
    logic       g_cop, g_blt, g_dsk;
    logic [3:0] g_aud;
    logic [7:0] g_spr;

    // What the memory is working on.
    logic       c_bpl, c_cop, c_blt, c_dsk;
    logic [3:0] c_aud;
    logic [7:0] c_spr;

    wire grant_any = g_bpl | g_cop | g_blt | g_dsk | (|g_aud) | (|g_spr);
    wire cur_any   = c_bpl | c_cop | c_blt | c_dsk | (|c_aud) | (|c_spr);

    // A fresh grant is served immediately -- so a zero-latency memory
    // behaves exactly as it did before this stage existed -- and the
    // latched one carries it on afterwards.
    wire       s_bpl = grant_any ? g_bpl : c_bpl;
    wire       s_cop = grant_any ? g_cop : c_cop;
    wire       s_blt = grant_any ? g_blt : c_blt;
    wire       s_dsk = grant_any ? g_dsk : c_dsk;
    wire [3:0] s_aud = grant_any ? g_aud : c_aud;
    wire [7:0] s_spr = grant_any ? g_spr : c_spr;

    always_ff @(posedge clk) begin
        if (rst) begin
            c_bpl <= 1'b0; c_cop <= 1'b0; c_blt <= 1'b0; c_dsk <= 1'b0;
            c_aud <= 4'd0; c_spr <= 8'd0;
        end else if (grant_any) begin
            // A new slot. If the memory answers in the same cycle there
            // is nothing to carry.
            c_bpl <= g_bpl & (~mem_ack | bpl_dma_more);
            c_cop <= g_cop & ~mem_ack;
            c_blt <= g_blt & ~mem_ack; c_dsk <= g_dsk & ~mem_ack;
            c_aud <= mem_ack ? 4'd0 : g_aud;
            c_spr <= (mem_ack && !spr_dma_more) ? 8'd0 : g_spr;
        end else if (mem_ack) begin
            // A bitplane fetch can be more than one word on AGA, and
            // all of its words belong to the slot that was granted --
            // so the memory stays selected until the last of them. The
            // other clients fetch one word and are done.
            c_bpl <= c_bpl & bpl_dma_more;
            c_cop <= 1'b0; c_blt <= 1'b0; c_dsk <= 1'b0;
            c_aud <= 4'd0;
            // A sprite DATA fetch can be more than one word on AGA for
            // the same reason a bitplane fetch can, so its slot is held
            // the same way.
            c_spr <= spr_dma_more ? c_spr : 8'd0;
        end
    end

    // A slot is longer than a memory cycle on every real Amiga -- 280 ns
    // against a DRAM access -- so a grant arriving while the memory is
    // still busy cannot happen on hardware. It CAN happen in a
    // simulation that drives the colour clock faster than the memory,
    // and it loses a fetch silently, so it is reported rather than
    // ignored.
    assign mem_overrun = grant_any & cur_any;

    assign mem_more = (s_bpl & bpl_dma_more) | ((|s_spr) & spr_dma_more);

    // The acknowledgement a client sees: its slot, and its data.
    assign bpl_dma_ack = s_bpl & mem_ack;
    assign cop_dma_ack = s_cop & mem_ack;
    assign blt_dma_ack = s_blt & mem_ack;
    assign dsk_ack     = s_dsk & mem_ack;
    assign aud_ack     = s_aud & {4{mem_ack}};
    assign spr_ack     = s_spr & {8{mem_ack}};

    agnus_dma u_dma (
        .clk(clk), .rst(rst), .cck(cck),
        .we(reg_we), .addr(reg_addr), .din(reg_din), .dout(dout_dma),
        .dout_oe(oe_dma),
        .hpos(hpos), .beam_held(beam_held),
        .display_window(display_window),
        /* the display's shape, which decides how many slots of each
           group the bitplanes take */
        .bpu(bpu), .hires(hires_q), .shres(shres_q), .bpl_words(bpl_words),
        .bpl_start(bpl_start),
        .dsk_req(dsk_req), .aud_req(aud_req), .spr_req(spr_dma_req),
        .bpl_req(bpl_dma_req), .cop_req(cop_dma_req), .blt_req(blt_dma_req), .blt_want(blt_want),
        .cpu_req(cpu_req),
        .dsk_ack(g_dsk), .aud_ack(g_aud), .spr_ack(g_spr),
        .bpl_ack(g_bpl), .bpl_slot_plane(bpl_slot_plane),
        .cop_ack(g_cop), .blt_ack(g_blt),
        .cpu_ack(cpu_ack), .refresh(refresh),
        .blt_busy(blt_busy), .blt_zero(blt_zero),
        .dmacon_out(dmacon)
    );

    // ---- the sprites ----------------------------------------------------------
    //
    // Denise draws them; Agnus runs them. This walks each sprite's list
    // in memory and writes the words it fetches into Denise's SPRxPOS,
    // SPRxCTL, SPRxDATA and SPRxDATB -- so the sprite requests are
    // Agnus's own and not something handed to it from outside.
    logic [7:0] spr_dma_req;

    logic       spr_rga_we;
    logic [8:1] spr_rga_addr;
    logic [15:0] spr_rga_data;
    logic       vblend;

    // THE SPRITE ENGINE DECIDES A LINE AT ITS FIRST COLOUR CLOCK, with the
    // beam already on it (agnus_sprdma's line_start: "the first colour clock
    // of a line"). agnus_beam's line_start is the LAST colour clock of the
    // line before, when vpos, vblank and vblend still describe that line --
    // fed that, every sprite started, stopped and picked up its control
    // words one line late: a sprite at VSTART $4F met a pixel fetched on
    // line $50 (acct's sprite.vstart.beam, on the AS02 A4000 build).
    // WinUAE decides in the sprite's own slot of the line (custom.cpp,
    // generate_sprites: `vpos == s->vstart`). So the pulse is moved to the
    // next colour clock.
    logic spr_line_pend;
    always_ff @(posedge clk) begin
        if (rst)
            spr_line_pend <= 1'b0;
        else if (line_start)
            spr_line_pend <= 1'b1;
        else if (cck)
            spr_line_pend <= 1'b0;
    end
    wire spr_line_first = spr_line_pend & cck;

    agnus_sprdma u_spr (
        .clk(clk), .rst(rst),
        .we(reg_we), .addr(reg_addr), .din(reg_din),
        .vpos(vpos[8:0]), .line_start(spr_line_first),
        .vblank(vblank), .vblend(vblend),
        .dma_ena(spr_dma_ena),
        .words_wide(spr_words), .sscan2(sscan2),
        .dma_req(spr_dma_req), .dma_more(spr_dma_more),
        .dma_ack(spr_ack), .dma_din(mem_din),
        .rga_we(spr_rga_we), .rga_addr(spr_rga_addr),
        .rga_data(spr_rga_data)
    );

    // ---- the pointers ---------------------------------------------------------
    logic [20:1]     dsk_addr;
    logic [4*20-1:0] aud_addr;    // channel n at [20*n +: 20]
    logic [8*20-1:0] spr_addr;    // sprite  n at [20*n +: 20]

    agnus_ptrdma #(.AUD_LC_AT_ON(AUD_LC_AT_ON)) u_ptr (
        .clk(clk), .rst(rst),
        .we(reg_we), .addr(reg_addr), .din(reg_din),
        .dsk_ack(dsk_ack), .aud_ack(aud_ack), .aud_reload(aud_reload),
        .aud_on(dmacon[3:0] & {4{dmacon[9]}}),
        .spr_ack(spr_ack),
        .dsk_addr(dsk_addr), .aud_addr(aud_addr), .spr_addr(spr_addr)
    );

    // ---- the copper ------------------------------------------------------------
    logic [20:1] cop_dma_addr;

    agnus_copper #(.ECS(ECS)) u_copper (
        .clk(clk), .rst(rst),
        .we(reg_we), .addr(reg_addr), .din(reg_din),
        .dma_ena(1'b1),           // gated by the allocator's COPEN
        // The copper's comparison is 9 bits of vertical position on
        // every Agnus, ECS included: a wait cannot name a line above
        // 511 whatever VTOTAL says.
        .vpos(vpos[8:0]), .hpos(hpos),
        .blitter_busy(blt_busy),
        .vblank_start(frame_start),
        .dma_req(cop_dma_req), .dma_addr(cop_dma_addr),
        .dma_data(mem_din), .dma_ack(cop_dma_ack),
        .cop_we(cop_we), .cop_addr(cop_addr), .cop_data(cop_data)
    );

    // ---- the blitter -------------------------------------------------------------
    logic        blt_dma_wr;
    logic [20:1] blt_dma_addr;
    logic [15:0] blt_dma_dout;

    agnus_blitter #(.ECS(ECS)) u_blitter (
        .clk(clk), .rst(rst),
        .we(reg_we), .addr(reg_addr), .din(reg_din),
        .dma_ena(1'b1),           // gated by the allocator's BLTEN
        .cyc(cck),                // an idle blitter cycle is a colour clock
        .dma_req(blt_dma_req), .dma_wr(blt_dma_wr), .want(blt_want),
        .dma_addr(blt_dma_addr), .dma_dout(blt_dma_dout),
        .dma_din(mem_din), .dma_ack(blt_dma_ack),
        .busy(blt_busy), .zero(blt_zero), .irq(int_blit)
    );

    // ---- the memory interface ------------------------------------------------------
    //
    // Whoever the allocator granted this colour clock drives the bus.
    // Exactly one grant is possible, so this is a mux rather than an
    // arbiter -- the arbitration already happened.
    always_comb begin
        mem_req  = 1'b0;
        mem_wr   = 1'b0;
        mem_addr = '0;
        mem_dout = 16'd0;
        // BPAGEM applies to the WIDE FETCHES and to nothing else: a
        // copper MOVE or a blitter word is one word at a time, so there
        // is no row to keep open between them. The allocator knows
        // which client was granted, so this is the one place that
        // distinction can be made -- and making it here rather than in
        // the memory controller is why the controller needs no idea
        // what a bitplane is.
        mem_page = 1'b0;

        if (s_bpl) begin
            mem_req  = 1'b1;
            mem_addr = bpl_dma_addr;
            mem_page = bpagem;
        end else if (s_cop) begin
            mem_req  = 1'b1;
            mem_addr = cop_dma_addr;
        end else if (s_blt) begin
            mem_req  = 1'b1;
            mem_wr   = blt_dma_wr;
            mem_addr = blt_dma_addr;
            mem_dout = blt_dma_dout;
        end else if (s_dsk) begin
            mem_req  = 1'b1;
            mem_wr   = dsk_wr;
            mem_addr = dsk_addr;
            mem_dout = dsk_dout;
        end else if (|s_aud) begin
            mem_req  = 1'b1;
            mem_addr = aud_addr[20*aud_sel +: 20];
        end else if (|s_spr) begin
            mem_req  = 1'b1;
            mem_addr = spr_addr[20*spr_sel +: 20];
            mem_page = bpagem;
        end
    end

    // Which audio channel and which sprite was granted.
    logic [1:0] aud_sel;
    logic [2:0] spr_sel;

    always_comb begin
        aud_sel = 2'd0;
        for (int i = 0; i < 4; i++) if (s_aud[i]) aud_sel = 2'(i);
        spr_sel = 3'd0;
        for (int i = 0; i < 8; i++) if (s_spr[i]) spr_sel = 3'(i);
    end

    // ---- bitplane data to Denise ----------------------------------------------------
    //
    // A fetched word is written to BPL(n+1)DAT at $110 + 2n; BPL1's
    // slot is the last of each fetch unit (agnus_dma.sv), so BPL1DAT
    // comes last.
    always_ff @(posedge clk) begin
        if (rst) begin
            bpl_we   <= 1'b0;
            bpl_addr <= 8'd0;
            bpl_data <= 16'd0;
        end else begin
            bpl_we <= 1'b0;
            if (bpl_dma_ack) begin
                bpl_we   <= 1'b1;
                bpl_addr <= 8'(9'h110 >> 1) + 8'({5'b0, fetch_plane});
                bpl_data <= mem_din;
            end
        end
    end

    // ---- the read bus -----------------------------------------------------------------
    //
    // Only the beam counters and DMACONR are readable in Agnus; the
    // rest of its registers are write-only. They answer disjoint
    // addresses, so the OR is a mux.
    assign dout = dout_beam | dout_dma;

    // Three readable registers in the whole chip -- VPOSR, VHPOSR and
    // DMACONR -- and the enable comes from the same `sel_` wires that
    // produce their values, one block along.
    assign dout_oe = oe_beam | oe_dma;

endmodule

`default_nettype wire
