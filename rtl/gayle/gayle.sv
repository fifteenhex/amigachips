// gayle.sv - Gayle: Gary's job on an A600/A1200, plus IDE and PCMCIA.
//
// Gayle replaces Gary in the A600 and A1200 and adds the two things
// those machines have that an A500 does not: an IDE interface and a
// PCMCIA (credit card) slot. It is the chip that made an Amiga able to
// boot from a hard disk without an expansion card.
//
// WHAT GAYLE IS NOT. It is not an IDE controller: there is no ATA task
// file in here. Gayle decodes addresses onto an IDE connector and
// latches the drive's interrupt -- the task file lives in the drive. A
// recreation with a task file in it is emulating a disk, not recreating
// a chip. (minimig's gayle.v does exactly that, deliberately: it
// presents a host file as a drive.)
//
// MEMORY MAP, from the region layout minimig records and the Linux
// Amiga IDE driver's constants agree with:
//
//   $DA0000  CS1, 16-bit speed   the task file, fast timing
//   $DA1000  CS2, 16-bit speed
//   $DA2000  CS1, 8-bit speed    the same registers, slow timing
//   $DA3000  CS2, 8-bit speed
//   $DA8000  credit card / IDE interrupt STATE
//   $DA9000  IDE interrupt CHANGE -- writing a zero clears that bit,
//            writing a one leaves it alone
//   $DAA000  IDE interrupt ENABLE (only the top bit matters)
//   $DAB000  configuration
//   $DE1000  the Gayle ID register
//
// Within a chip-select region, address bits 4..2 pick the ATA register:
// 000 data, 001 error/feature, 010 sector count, 011 sector number,
// 100 cylinder low, 101 cylinder high, 110 device/head, 111
// status/command.
//
// THE ID REGISTER IS READ SERIALLY, one bit at a time out of bit 7, and
// a WRITE resets the sequence. Four reads give 1, 1, 0, 1 -- so the ID
// is $D0, and software identifies Gayle by writing the register and
// then reading it four times. Anything that returned a constant would
// be identified as some other chip, or as none.
//
// THE INTERRUPT REGISTER'S CLEAR IS INVERTED. Writing a ZERO to a bit
// clears it and writing a ONE leaves it alone, which is the opposite of
// every other register in the machine. Get it the usual way round and
// an interrupt handler either never clears the interrupt or clears bits
// it did not mean to.
//
// UNVERIFIED: the Commodore Gayle specification exists but the only
// copy found is a scanned PDF with no OCR available on this machine, so
// the register layout here comes from minimig's region table and the
// Linux driver's constants rather than from the document. The IDE
// interrupt is taken to /INT2 (PORTS), which is where the Linux driver
// expects it.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

`default_nettype none

module gayle #(
    // WHICH CPU THIS GAYLE IS TERMINATING FOR. An A600 has a 68000 and
    // ends a cycle with /DTACK; an A1200 has a 68EC020 and ends one
    // with /DSACK0 and /DSACK1, which say the PORT SIZE as well as
    // "done". The A1200 Rev 2 schematic settles that the pins are
    // there -- _DSACK0 and _DSACK1 on 37 and 35, with no /DTACK
    // anywhere on the part -- so an A1200 Gayle cannot be the A600's
    // with a different decode.
    //
    // 0 = the A600's /DTACK, 1 = the A1200's /DSACK pair.
    parameter int CPU32 = 1
) (
    input  var logic         clk,
    input  var logic         rst,

    // ---- 68000 bus ----
    input  var logic [23:1]  addr,
    input  var logic         as_n,
    input  var logic         uds_n,
    input  var logic         lds_n,
    input  var logic         rw,          // 1 = read
    input  var logic [15:0]  din,
    output var logic [15:0]  dout,
    output var logic         dout_oe,

    input  var logic         ovl,         // ROM over address 0
    input  var logic         ide_intrq,   // the drive's interrupt
    // ---- the credit-card slot's pins ----
    //
    // SIX STATUS PINS, not one `cc_present` input -- which is what this
    // chip had, and which threw away exactly what the two card-detect
    // pins are for. They sit at opposite corners of the connector, so
    // one low is a card going in, coming out, or in crooked, and a slot
    // that powered up on one detect would enable a card whose other row
    // of contacts had not met yet. See rtl/gayle/gayle_pcmcia.sv.
    input  var logic         cc_cd1_n,
    input  var logic         cc_cd2_n,
    input  var logic         cc_bvd1_n,
    input  var logic         cc_bvd2_n,
    input  var logic         cc_wp_n,
    input  var logic         cc_busy_n,
    input  var logic         ds_n,        // the data phase, for the strobes
    // The slot's A0. Gayle's pin table is 78 of 84 and the low
    // address bits are among the six not drawn, so where this chip
    // gets A0 from is not settled -- it is taken as an input rather
    // than synthesised from something it may not have. CC_A0 is pin
    // 27, so the slot's A0 is certainly Gayle's to drive.
    input  var logic         a0,

    output var logic         cc_ena_n,
    output var logic         cc_reset,
    output var logic         cc_a0,
    output var logic         cc_reg_n,
    output var logic         cc_oe_n,
    output var logic         cc_we_n,

    // ---- memory selects, as Gary's ----
    output var logic         rame_n,
    output var logic         rome_n,
    output var logic         rgae_n,      // custom chip registers
    output var logic         vpa_n,       // the CIAs
    output var logic         dtack_pull,

    // The 68EC020's pair, {DSACK1, DSACK0}, active low and wired-OR
    // like /DTACK. Both high is "not ready"; the two low bits are the
    // port size.
    output var logic [1:0]   dsack_n,

    // ---- the IDE connector ----
    output var logic         ide_cs1_n,
    output var logic         ide_cs2_n,

    // ---- the I/O strobes, pins 19 and 18 ----------------------------------
    //
    // ONE PAIR FOR THE WHOLE CHIP, which is what the pin table says:
    // there is a single _IORD/_IOWR and they sit immediately after the
    // chip selects -- _IDE_CS(1), _ID_CS(2), _SPARE_CS, _NET_CS,
    // _RTC_CS. So the SELECT says who answers and the STROBE says read
    // or write, which is the economical arrangement a glue chip with
    // one strobe pair is built around. The PC Card slot uses the same
    // pair, the standard giving its I/O strobes the same two names.
    //
    // A drive given /IOR when its chip select is not asserted ignores
    // it, which is why sharing them is safe; what is NOT safe is
    // asserting one outside the data phase, because then the strobe
    // arrives before the data on a write.
    output var logic         iord_n,
    output var logic         iowr_n,
    output var logic [2:0]   ide_reg,     // ATA register select
    output var logic         ide_slow,    // 8-bit speed region
    output var logic         int2_pull    // IDE interrupt to the CPU
);

    wire acc = ~as_n & (~uds_n | ~lds_n);

    // ---- memory decode, as Gary ---------------------------------------------
    //
    // An A1200 has up to 2 MB of chip RAM, so bank 0 is wider than an
    // A500's, and the Kickstart is 512 KB at $F80000.
    wire bank0   = (addr[23:21] == 3'b000);
    wire rom_hi  = (addr[23:19] == 5'b11111);   // $F80000-$FFFFFF
    wire rom_lo  = (addr[23:19] == 5'b11100);   // $E00000-$E7FFFF
    wire rom_ovl = ovl & bank0;

    wire rom_range = rom_hi | rom_lo | rom_ovl;
    wire ram_range = bank0 & ~ovl;
    wire reg_range = (addr[23:17] == 7'b1101111);   // $DE0000-$DFFFFF
    wire cia_range = (addr[23:17] == 7'b1011111);   // $BE0000-$BFFFFF

    assign rame_n = ~(ram_range & acc);
    assign rome_n = ~(rom_range & acc & rw);        // ROM is read-only
    assign rgae_n = ~(reg_range & acc);
    assign vpa_n  = ~(cia_range & ~as_n);

    // ---- the IDE regions -----------------------------------------------------
    //
    // $DA0000..$DA3FFF, four 4 KB windows: CS1/CS2 crossed with fast and
    // slow timing. Address bits 4..2 pick the ATA register within each.
    wire in_da     = (addr[23:16] == 8'hDA);
    wire [3:0] da_page = addr[15:12];

    wire ide_region = in_da & (da_page < 4'd4);
    wire ide_cs2    = ide_region & da_page[0];      // pages 1 and 3
    wire ide_cs1    = ide_region & ~da_page[0];     // pages 0 and 2

    assign ide_cs1_n = ~(ide_cs1 & acc);
    assign ide_cs2_n = ~(ide_cs2 & acc);
    assign ide_reg   = addr[4:2];

    // The IDE register file and the card's I/O space between them are
    // every I/O cycle this chip has. Both need the data phase: see the
    // note by the ports.
    wire io_cycle = acc & ~ds_n & (ide_region | cc_io);

    assign iord_n = ~(io_cycle &  rw);
    assign iowr_n = ~(io_cycle & ~rw);
    assign ide_slow  = da_page[1];                  // pages 2 and 3

    // ---- Gayle's own registers ------------------------------------------------
    // ---- the credit-card slot ------------------------------------------------
    //
    // The windows are this chip's decode; the slot's pins are
    // rtl/gayle/gayle_pcmcia.sv, which owns no registers because this
    // chip already does -- $DA8000 packs the card's state alongside the
    // IDE interrupt, and a second decode would have two things
    // answering one address.
    //
    // UNVERIFIED, as the rest of this map is: which of the two PCMCIA
    // memory windows is COMMON memory and which is ATTRIBUTE memory.
    // The standard says a card has both and /REG picks between them;
    // which window an A1200 puts where comes from minimig's region
    // table, like everything else here. See doc/gayle.md.
    wire cc_mem   = (addr[23:20] >= 4'h6) & (addr[23:20] <= 4'h9);
    wire cc_attr  = (addr[23:20] == 4'hA) & ~addr[19];
    wire cc_io    = (addr[23:20] == 4'hA) &  addr[19];

    logic [5:0] cc_status;
    logic       cc_present;

    gayle_pcmcia u_cc (
        .a0          (a0),
        .as_n        (as_n),
        .ds_n        (ds_n),
        .rw          (rw),
        .mem_window  (cc_mem),
        .attr_window (cc_attr),
        .io_window   (cc_io),
        // THE PINS, not a latch of them: a card holds these levels and
        // software must see the current one.
        .cd1_n       (cc_cd1_n),
        .cd2_n       (cc_cd2_n),
        .bvd1_n      (cc_bvd1_n),
        .bvd2_n      (cc_bvd2_n),
        .wp_n        (cc_wp_n),
        .busy_n      (cc_busy_n),
        // The two control bits live in the configuration register.
        .card_reset  (cfg[1]),
        .card_ena    (cfg[0]),
        .cc_ena_n    (cc_ena_n),
        .cc_reset    (cc_reset),
        .cc_a0       (cc_a0),
        .reg_n       (cc_reg_n),
        .oe_n        (cc_oe_n),
        .we_n        (cc_we_n),
        // The slot shares the chip's one pair of I/O strobes, which
        // this chip drives above -- so the block's own copies are left
        // unconnected rather than driving a second pair that the
        // package does not have.
        .iord_n      (),
        .iowr_n      (),
        .present     (cc_present),
        .status      (cc_status)
    );

    wire sel_cs     = in_da & (da_page == 4'h8) & acc;   // $DA8000
    wire sel_intreq = in_da & (da_page == 4'h9) & acc;   // $DA9000
    wire sel_intena = in_da & (da_page == 4'hA) & acc;   // $DAA000
    wire sel_cfg    = in_da & (da_page == 4'hB) & acc;   // $DAB000
    wire sel_id     = (addr[23:16] == 8'hDE) & (addr[15:12] == 4'h1) & acc;

    logic       intena;
    logic       intreq;
    logic [3:0] cfg;

    // The drive's interrupt is latched, and cleared by writing a ZERO
    // to its bit. See the note above: this register's clear is
    // inverted compared with everything else in the machine.
    always_ff @(posedge clk) begin
        if (rst)
            intreq <= 1'b0;
        else if (sel_intreq && !rw && !din[15])
            intreq <= 1'b0;
        else if (ide_intrq)
            intreq <= 1'b1;
    end

    always_ff @(posedge clk) begin
        if (rst)
            intena <= 1'b0;
        else if (sel_intena && !rw)
            intena <= din[15];
    end

    always_ff @(posedge clk) begin
        if (rst)
            cfg <= 4'd0;
        else if (sel_cfg && !rw)
            cfg <= din[15:12];
    end

    assign int2_pull = intreq & intena;

    // ---- the ID register ------------------------------------------------------
    //
    // Serial: four reads give 1, 1, 0, 1 out of bit 7, and a write
    // restarts the sequence. That is how software tells a Gayle from
    // anything else.
    logic [1:0] id_cnt;

    always_ff @(posedge clk) begin
        if (rst)
            id_cnt <= 2'd0;
        else if (sel_id) begin
            if (!rw)
                id_cnt <= 2'd0;          // a write restarts it
            else
                id_cnt <= id_cnt + 2'd1;
        end
    end

    wire id_bit = ~id_cnt[1] | id_cnt[0];   // 1, 1, 0, 1

    // ---- reads -----------------------------------------------------------------
    //
    // Gayle's registers are a single bit in the top of the word, except
    // the credit-card status, which packs the slot's state alongside.
    always_comb begin
        dout    = 16'h0000;
        dout_oe = 1'b0;

        if (rw && sel_cs) begin
            // The card's state alongside the IDE interrupt, which is
            // what this register is for -- and the six bits that used
            // to be zeros are the status pins the slot actually has.
            dout    = {intreq, cc_present, cc_status, 8'h00};
            dout_oe = 1'b1;
        end else if (rw && sel_intreq) begin
            dout    = {intreq, 15'd0};
            dout_oe = 1'b1;
        end else if (rw && sel_intena) begin
            dout    = {intena, 15'd0};
            dout_oe = 1'b1;
        end else if (rw && sel_cfg) begin
            dout    = {cfg, 12'd0};
            dout_oe = 1'b1;
        end else if (rw && sel_id) begin
            dout    = {id_bit, 15'd0};
            dout_oe = 1'b1;
        end
    end

    // ---- cycle termination ------------------------------------------------------
    //
    // Gayle acknowledges everything it decodes, as Gary does, and the
    // IDE regions too -- "it automatically generates the 68000
    // cycle-termination signal DTACK", which is why an A1200 needs no
    // wait-state logic for its hard disk.
    // The CIA range is deliberately NOT in `mine`: a /VPA cycle is
    // terminated by the 68000 itself, and a /DTACK there would end it
    // before E had come round. There is no separate vpa_n term here
    // because excluding the range IS the exclusion -- a second guard
    // would be a condition written twice, and unreachable.
    wire mine = ram_range | rom_range | reg_range | ide_region
              | sel_cs | sel_intreq | sel_intena | sel_cfg | sel_id;

    assign dtack_pull = (CPU32 == 0) & acc & mine;

    // ---- the port size, for a 68EC020 -------------------------------------------
    //
    // The sizes are the machine's, not this chip's invention:
    //
    //   chip RAM and the ROM are 16-bit, because the chipset and the
    //   Kickstart ROMs are -- an A1200's 68EC020 fetches a long word
    //   from ROM as two cycles and that is why it is no faster than an
    //   A600 at it;
    //
    //   the IDE interface is 16-bit at its data port and 8-bit at the
    //   rest, which is what the "slow" regions are about -- but the
    //   port SIZE is 16 either way, since an ATA register is reached
    //   on D15-D8;
    //
    //   Gayle's own registers are 8-bit, one byte at an odd address;
    //
    //   the custom chips at $DFxxxx are 16-bit -- they are the same
    //   chipset an A500 has;
    //
    //   Gayle's own registers (the IDE status and interrupt bytes, the
    //   configuration byte and the ID register) are 8-bit.
    //
    // The PCMCIA windows are not decoded by this core -- on an A1200
    // they are Budgie's -- so nothing here answers for them.
    //
    // A cycle this chip does not own is left alone: both bits high,
    // which is "not ready", and some other decoder answers.
    localparam logic [1:0] SZ_8  = 2'b10;   // {DSACK1, DSACK0}
    localparam logic [1:0] SZ_16 = 2'b01;
    localparam logic [1:0] SZ_NONE = 2'b11;

    logic [1:0] size;
    always_comb begin
        // THE SPECIFIC REGISTERS FIRST. Gayle's ID register is at
        // $DE1000, which is inside the $DE0000-$DFFFFF range the custom
        // chips answer in -- so a decode that asked "is this the
        // register range?" before "is this the ID register?" would call
        // a byte-wide register 16 bits wide and the CPU would take two
        // bytes where one exists.
        if (sel_cs || sel_intreq || sel_intena || sel_cfg || sel_id)
            size = SZ_8;
        else if (ram_range || rom_range || ide_region || reg_range)
            size = SZ_16;
        else
            size = SZ_NONE;
    end

    // NOT gated on `mine` as well: the size decode above already
    // answers SZ_NONE for every address that is not this chip's, so a
    // second test of the same set would be a condition no mutation
    // could contradict -- and the suite would report it as uncovered,
    // rightly. `mine` stays where it is needed, in the /DTACK path,
    // where there is no size to speak for it.
    assign dsack_n = (CPU32 != 0) && acc ? size : SZ_NONE;

endmodule

`default_nettype wire
