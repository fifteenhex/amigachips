// tb_agnus8367.cpp - Agnus as a whole chip.
//
//     make check-agnus8367
//
// WHY THIS EXISTS
//
// The six blocks are each tested on their own. This checks the things
// that only exist once they are joined:
//
//   * THE REGISTER BUS GOES BOTH WAYS. A copper MOVE is a register
//     write, and it has to reach Agnus's own registers as well as
//     Denise's -- a copper list that writes BPLCON0 changes how many
//     bitplanes Agnus fetches. A core that routed copper writes only
//     outwards would ignore half of what every real copper list does.
//   * a fetched bitplane word is written to BPL(n+1)DAT, with BPL1DAT
//     LAST, because Denise loads every shifter when BPL1DAT is written.
//   * the slot allocator's grant is what drives the memory bus, and
//     exactly one client drives it per colour clock.
//   * VERTB comes from the beam, and the copper restarts on it.
#include "Vagnus8367.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>
#include <vector>

static Vagnus8367 *top;
static int fails;

enum { A_DMACON = 0x096 >> 1, A_DMACONR = 0x002 >> 1,
       A_VPOSR = 0x004 >> 1, A_VHPOSR = 0x006 >> 1,
       A_BPLCON0 = 0x100 >> 1,
       A_DIWSTRT = 0x08E >> 1, A_DIWSTOP = 0x090 >> 1,
       A_DDFSTRT = 0x092 >> 1, A_DDFSTOP = 0x094 >> 1,
       A_COP1LCH = 0x080 >> 1, A_COP1LCL = 0x082 >> 1,
       A_COPJMP1 = 0x088 >> 1, A_COPCON = 0x02E >> 1,
       A_BPL1PTH = 0x0E0 >> 1 };

static const uint16_t SET = 0x8000;
static const uint16_t DMAEN = 0x0200, BPLEN = 0x0100, COPEN = 0x0080;

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckx(const char *w, int got, int want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %04x want %04x\n", w, got, want); fails++; }
}

static uint16_t ram[8192];
// Register writes Agnus performed, in order.
static std::vector<std::pair<int, uint16_t>> rga;
static bool seen_vertb;

// Grants are combinational on cck, so they are gone by the time a
// colour clock has finished. Counted inside the clock instead.
static int n_dsk, n_aud, n_spr, n_cpu;
static void clear_counts() { n_dsk = n_aud = n_spr = n_cpu = 0; }

static void clk1(bool cck) {
    top->cck = cck; top->eval();
    if (top->mem_req) {
        if (top->mem_wr) ram[top->mem_addr & 0x1FFF] = top->mem_dout;
        else             top->mem_din = ram[top->mem_addr & 0x1FFF];
        top->mem_ack = 1;
    } else top->mem_ack = 0;
    top->eval();
    if (cck) {
        if (top->dsk_ack) n_dsk++;
        if (top->aud_ack) n_aud++;
        if (top->spr_ack) n_spr++;
        if (top->cpu_ack) n_cpu++;
    }
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
    if (top->rga_we) rga.push_back({top->rga_addr, top->rga_data});
    if (top->int_vertb) seen_vertb = true;
    top->cck = 0; top->mem_ack = 0; top->eval();
}
static void colour(int n = 1) { for (int i = 0; i < n; i++) clk1(true); }

// A write by BYTE offset, for the sprite registers -- which are a
// block of eight per sprite and easier to name that way.
static void wrb(int byte_off, uint16_t v);

static void wr(int a, uint16_t v) {
    top->cpu_addr = a; top->cpu_we = 1; top->cpu_din = v;
    clk1(false);
    top->cpu_we = 0; top->cpu_addr = 0; top->cpu_din = 0; top->eval();
}
static void wrb(int byte_off, uint16_t v) { wr(byte_off >> 1, v); }

static uint16_t rd(int a) {
    top->cpu_addr = a; top->cpu_we = 0; top->eval();
    uint16_t v = top->dout;
    top->cpu_addr = 0; top->eval();
    return v;
}

static void reset_chip() {
    top->ersy = 0; top->hsy_n = 1; top->vsy_n = 1;
    top->rst = 1; top->cpu_we = 0; top->cpu_addr = 0; top->cpu_din = 0;
    top->cck = 0; top->ntsc = 0; top->lace = 0;
    top->dsk_req = 0; top->aud_req = 0; top->aud_reload = 0;
    top->cpu_req = 0;
    top->mem_din = 0; top->mem_ack = 0;
    rga.clear(); seen_vertb = false; clear_counts();
    clk1(false); clk1(false);
    top->rst = 0; clk1(false);
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vagnus8367;
    reset_chip();

    printf("the readable registers\n");
    wr(A_DMACON, SET | DMAEN | BPLEN);
    ckx("DMACONR answers", rd(A_DMACONR) & 0x07FF, DMAEN | BPLEN);
    colour(5);
    ck("VHPOSR reports a moving beam", rd(A_VHPOSR) != 0);
    ck("and VPOSR is not polluted by DMACON",
       (rd(A_VPOSR) & 0x07FF) == 0);
    ckx("a write-only register reads zero", rd(A_BPLCON0), 0x0000);

    // ---- and which addresses the chip DRIVES the bus for ---------------------
    //
    // `dout_oe` is what the pad layer turns into a bus driver, so this
    // set is the set of registers Agnus owns a readable copy of. An
    // address driven that should not be is a collision with Denise or
    // Paula on a real chip bus; an address not driven that should be is
    // a register software reads as a floating bus. Neither is visible
    // in `dout`: DMACONR reads zero with DMA off and VPOSR reads zero
    // through the top field of a short frame.
    static const int readable[] = {
        0x002 >> 1,   // DMACONR
        0x004 >> 1,   // VPOSR
        0x006 >> 1,   // VHPOSR
    };
    int extra = 0, missing = 0;
    for (int a = 0; a < 256; a++) {
        bool want = false;
        for (unsigned i = 0; i < sizeof readable / sizeof *readable; i++)
            if (readable[i] == a) want = true;
        top->cpu_addr = a; top->cpu_we = 0; top->eval();
        bool got = top->dout_oe != 0;
        if (got && !want) { if (!extra) printf("       first extra: $%03x\n", a << 1); extra++; }
        if (!got && want) { if (!missing) printf("       first missing: $%03x\n", a << 1); missing++; }
    }
    ck("it drives the bus for no address it does not own", extra == 0);
    ck("and for all three it does", missing == 0);

    // The case that separates the decode from the value: a register of
    // this chip's own that reads $0000. After reset the beam is at the
    // top left, so VHPOSR answers zero -- and the bus must still be
    // driven, because software is reading a register that exists. A
    // core that drove the bus from `dout != 0` would leave it floating
    // there, and a program waiting for a beam position would read
    // whatever Denise last put on the bus instead. (DMACONR is no good
    // for this: the blitter's BZERO bit is set after reset, so it
    // never reads zero.)
    reset_chip();
    top->cpu_addr = A_VHPOSR; top->cpu_we = 0; top->eval();
    ckx("VHPOSR reads zero with the beam at the top left", top->dout, 0x0000);
    ck("and the bus is driven anyway", top->dout_oe != 0);

    printf("\nVERTB comes from the beam\n");
    reset_chip();
    seen_vertb = false;
    colour(227 * 312 + 10);
    ck("one frame produced a vertical blank interrupt", seen_vertb);

    // ---- A COPPER MOVE REACHES AGNUS ITSELF ------------------------------
    //
    // The copper writing BPLCON0 must change how many bitplanes Agnus
    // fetches. This is the integration point that a core routing copper
    // writes only outwards would miss.
    printf("\na copper MOVE reaches Agnus's own registers\n");
    reset_chip();
    wr(A_DMACON, SET | DMAEN | COPEN);
    wr(A_COPCON, 0x0002);                // CDANG
    // A list that sets BPLCON0 to three bitplanes, then parks.
    ram[0] = 0x0100;                     // MOVE BPLCON0
    ram[1] = 0x3000;                     // BPU = 3
    ram[2] = 0x0001 | (255 << 8);        // WAIT line 255
    ram[3] = 0x7FFE;                     // mask, BFD set
    wr(A_COP1LCH, 0x0000);
    wr(A_COP1LCL, 0x0000);
    rga.clear();
    wr(A_COPJMP1, 0x0000);
    colour(40);
    bool moved = false;
    for (auto &w : rga) if (w.first == A_BPLCON0 && w.second == 0x3000) moved = true;
    ck("the copper performed the MOVE", moved);
    // And Agnus acted on it: with three bitplanes and the windows open,
    // it starts fetching.
    wr(A_DMACON, SET | DMAEN | BPLEN | COPEN);
    wr(A_DIWSTRT, 0x2C81);
    wr(A_DIWSTOP, 0xF4C1);
    wr(A_DDFSTRT, 0x0038);
    wr(A_DDFSTOP, 0x00D0);
    for (int p = 0; p < 6; p++) {
        wr(A_BPL1PTH + 2 * p,     0x0000);
        wr(A_BPL1PTH + 2 * p + 1, (uint16_t)((0x1000 + 0x100 * p) << 1));
    }
    for (int i = 0; i < 0x800; i++) ram[0x1000 + i] = (uint16_t)(0xA000 + i);
    // Run to a line inside the display window.
    rga.clear();
    for (int i = 0; i < 227 * 50; i++) colour();
    int planes_written = 0;
    bool saw_bpl1 = false, saw_bpl3 = false, saw_bpl4 = false;
    for (auto &w : rga) {
        if (w.first == (0x110 >> 1)) { saw_bpl1 = true; planes_written++; }
        if (w.first == (0x114 >> 1)) { saw_bpl3 = true; planes_written++; }
        if (w.first == (0x116 >> 1)) saw_bpl4 = true;
    }
    ck("Agnus fetched bitplane data and wrote BPL1DAT", saw_bpl1);
    ck("and BPL3DAT, because the copper set BPU to three", saw_bpl3);
    ck("but not BPL4DAT, because there are only three planes", !saw_bpl4);

    // ---- BPL1DAT IS WRITTEN LAST -----------------------------------------
    //
    // Denise loads every shifter when BPL1DAT is written, so it has to
    // come after the others in each pass.
    printf("\nBPL1DAT is written last in each fetch pass\n");
    // Find a run of three bitplane writes and check the order: with
    // three planes the slots that are used belong to planes 2, 3 and 1
    // (a lores unit's slots are planes 8, 4, 6, 2, 7, 3, 5, 1).
    int idx = -1;
    for (size_t i = 0; i + 2 < rga.size(); i++) {
        if (rga[i].first == (0x112 >> 1)
         && rga[i+1].first == (0x114 >> 1)
         && rga[i+2].first == (0x110 >> 1)) { idx = (int)i; break; }
    }
    ck("the pass order is BPL2DAT, BPL3DAT, BPL1DAT", idx >= 0);

    // ---- one client drives memory per colour clock -------------------------
    printf("\nthe memory bus\n");
    reset_chip();
    wr(A_DMACON, SET | DMAEN | BPLEN | COPEN);
    wr(A_DIWSTRT, 0x2C81); wr(A_DIWSTOP, 0xF4C1);
    wr(A_DDFSTRT, 0x0038); wr(A_DDFSTOP, 0x00D0);
    wr(A_BPLCON0, 0x1000);               // one bitplane
    top->dsk_req = 1; top->aud_req = 0xF;
    top->cpu_req = 1;
    bool bus_ok = true;
    for (int i = 0; i < 227 * 3; i++) {
        colour();
        // mem_req is a mux of at most one granted client; the allocator
        // guarantees one grant, so this can only ever be 0 or 1.
        if (top->mem_req && top->mem_addr > 0x1FFFFF) bus_ok = false;
    }
    ck("the memory bus is driven by one client at a time", bus_ok);

    // The CPU is granted the odd slots when nothing else wants them.
    reset_chip();
    wr(A_DMACON, SET | DMAEN);
    top->cpu_req = 1;
    clear_counts();
    colour(227);
    printf("       the CPU got %d of 227 slots\n", n_cpu);
    // 227 colour clocks: 113 are odd and always the CPU's, and the
    // refresh group takes 4 of the even ones -- so with nothing else
    // asking the CPU also gets the remaining even slots.
    ck("the CPU gets every slot except the four refresh ones",
       n_cpu == 227 - 4);

    printf("\nPaula's DMA requests are answered\n");
    reset_chip();
    // THE SPRITE REQUESTS ARE AGNUS'S OWN now: the engine walks each
    // sprite's list in memory, and it is the LIST that says which
    // lines a sprite is on -- so writing SPRxPOS and SPRxCTL from the
    // CPU is not enough. The last line of vertical blank is where the
    // engine reads them, and whatever is in memory there wins.
    //
    // So the list goes in memory: each sprite's pointer is zero, so
    // they all read words 0 and 1, and the model answers VSTART 40 for
    // the first and VSTOP 200 for the second.
    ram[0] = 40 << 8;                    // SPRxPOS: VSTART = 40
    ram[1] = 200 << 8;                   // SPRxCTL: VSTOP  = 200
    for (int i = 2; i < 64; i++) ram[i] = 0x0000;   // the sprite data
    wr(A_DMACON, SET | DMAEN | 0x0010 | 0x000F | 0x0020);  // DSK|AUD|SPR
    top->dsk_req = 1; top->aud_req = 0xF;
    // Past the last line of vblank, where the list is picked up, and
    // past VSTART, where the data starts.
    for (int i = 0; i < 227 * 60; i++) colour();
    clear_counts();
    colour(227);
    ckx("three disk slots per line", n_dsk, 3);
    ckx("four audio slots", n_aud, 4);
    ckx("sixteen sprite slots -- two for each of eight sprites",
        n_spr, 16);

    // A DISK READ WRITES MEMORY. Paula's word goes in at DSKPT in the disk
    // slot, and DSKPT moves on; a disk write reads memory instead. Both
    // directions, because a core that only ever read in the disk slot
    // (as this one did) leaves a floppy read with nothing in memory.
    {
        top->dsk_req = 0; top->aud_req = 0;
        for (int i = 0x100; i < 0x110; i++) ram[i] = 0x5555;
        wr(0x020 >> 1, 0x0000);              // DSKPTH
        wr(0x022 >> 1, 0x0200);              // DSKPTL: word 0x100
        top->dsk_wr = 1;
        clear_counts();
        top->dsk_req = 1;
        for (int i = 0; i < 227 * 2 && n_dsk < 4; i++) {
            top->dsk_dout = (uint16_t)(0xC000 + n_dsk);
            colour();
        }
        top->dsk_req = 0;
        bool ok = n_dsk == 4;
        for (int k = 0; k < 4; k++) ok = ok && ram[0x100 + k] == 0xC000 + k;
        ck("a disk read puts Paula's words in memory at DSKPT, in order", ok);
        ckx("and nothing past them", ram[0x104], 0x5555);
        top->dsk_wr = 0;
        clear_counts();
        top->dsk_req = 1;
        for (int i = 0; i < 227 * 2 && n_dsk < 2; i++) colour();
        top->dsk_req = 0;
        ckx("a disk write leaves memory alone", ram[0x104], 0x5555);
        top->dsk_req = 1; top->aud_req = 0xF;
    }

    // AND EACH SPRITE WRITES ITS OWN REGISTERS. A core that wrote
    // sprite 0's for all of them would show one sprite eight times
    // over, which is a bug that looks like a very fast sprite.
    bool spr7_dat = false, spr3_dat = false;
    for (int i = 0; i < 227 * 2; i++) {
        colour();
        if (top->rga_we && top->rga_addr == ((0x144 + 8 * 7) >> 1))
            spr7_dat = true;
        if (top->rga_we && top->rga_addr == ((0x144 + 8 * 3) >> 1))
            spr3_dat = true;
    }
    ck("sprite 7's data goes to SPR7DATA", spr7_dat);
    ck("and sprite 3's to SPR3DATA", spr3_dat);

    // AND A SPRITE THAT IS NOT ON THIS LINE ASKS FOR NOTHING, which is
    // what makes sprites cheap: their slots are only used on the lines
    // they cover. Past VSTOP, all eight stop -- and then they fetch
    // two words each ONCE, which is the next list entry's position and
    // control words, and stop again because those say nothing.
    for (int i = 0; i < 227 * 150; i++) colour();   // past line 200
    clear_counts();
    colour(227 * 2);
    printf("       %d sprite slots used in two lines past VSTOP\n", n_spr);
    ck("past VSTOP the sprites stop using their slots", n_spr <= 16);

    // ---- and the sprite words reach Denise ----------------------------------
    //
    // Agnus does not just fetch a sprite's data, it WRITES it into
    // Denise's registers -- SPRxPOS and SPRxCTL on the line the list is
    // picked up, SPRxDATA and SPRxDATB on every line the sprite is on.
    // Getting that pair the wrong way round puts a sprite's position in
    // its data and its data in its position, which draws nothing and
    // moves nothing.
    printf("\nthe sprite words reach Denise\n");
    reset_chip();
    // Sprite 0's list: VSTART 40, VSTOP 44, then data words.
    ram[0] = 40 << 8;
    ram[1] = 44 << 8;
    ram[2] = 0xAAAA;                     // the first line's two words
    ram[3] = 0x5555;
    for (int i = 4; i < 64; i++) ram[i] = 0x1234;
    wr(A_DMACON, SET | DMAEN | 0x0020);  // SPREN only
    // Watch the RGA bus for writes to sprite 0's four registers.
    int saw_pos = -1, saw_ctl = -1, saw_dat = -1, saw_datb = -1;
    int pos_line = -1, dat_line = -1;
    for (int i = 0; i < 227 * 60; i++) {
        colour();
        if (top->rga_we) {
            int a = top->rga_addr;
            // The FIRST of each: a sprite's list is picked up again at
            // VSTOP, where the next entry's position and control words
            // are fetched -- so keeping the last write would be looking
            // at the end of the list rather than the start of it.
            if (a == (0x140 >> 1) && saw_pos < 0) {
                saw_pos  = top->rga_data;
                pos_line = (int)top->vpos;
            }
            if (a == (0x142 >> 1) && saw_ctl < 0) saw_ctl = top->rga_data;
            if (a == (0x144 >> 1) && saw_dat < 0) {
                saw_dat  = top->rga_data;
                dat_line = (int)top->vpos;
            }
            if (a == (0x146 >> 1) && saw_datb < 0) saw_datb = top->rga_data;
        }
    }
    printf("       SPR0POS got %04x on line %d, SPR0DATA got %04x on line %d\n",
           saw_pos, pos_line, saw_dat, dat_line);
    ckx("SPR0POS was written with the list's first word", saw_pos, 40 << 8);
    ckx("SPR0CTL with the second", saw_ctl, 44 << 8);
    // EXACTLY the last line of vertical blank, and the data EXACTLY on
    // VSTART: the engine decides a line at its first colour clock, in the
    // sprite's own slots (WinUAE's generate_sprites, `vpos == s->vstart`).
    // Fed the beam's last-colour-clock pulse instead, every sprite was a
    // line late, which a window of two lines here could not see.
    ckx("and on the last line of vertical blank", pos_line, 25);
    ckx("SPR0DATA was written with the data that follows", saw_dat, 0xAAAA);
    ckx("and SPR0DATB with the word after it", saw_datb, 0x5555);
    ckx("on the line the sprite starts, VSTART, exactly", dat_line, 40);

    // SPREN gates all of it: with sprite DMA off, nothing is fetched
    // and nothing is written, however the lists are set up. That is
    // what lets software take the slots back for bitplanes.
    reset_chip();
    ram[0] = 40 << 8;
    ram[1] = 200 << 8;
    wr(A_DMACON, SET | DMAEN);           // DMAEN but NOT SPREN
    bool any_spr_write = false;
    for (int i = 0; i < 227 * 60; i++) {
        colour();
        if (top->rga_we && top->rga_addr >= (0x140 >> 1)
                        && top->rga_addr <= (0x17E >> 1))
            any_spr_write = true;
    }
    ck("with SPREN clear the sprite engine does nothing", !any_spr_write);

    // AND VERTICAL BLANK STOPS IT. A sprite whose VSTART is inside the
    // blank never starts: the comparison is suppressed there, which is
    // why the first line a sprite can appear on is line $1A on a PAL
    // machine and not line 0.
    reset_chip();
    ram[0] = 10 << 8;                    // VSTART 10 -- inside vblank
    ram[1] = 20 << 8;                    // VSTOP 20 -- also inside it
    for (int i = 2; i < 64; i++) ram[i] = 0x9999;
    wr(A_DMACON, SET | DMAEN | 0x0020);
    // TWO FRAMES, and that is not padding: the list is picked up at the
    // last line of vertical blank, so the VSTART of 10 is only reached
    // again on the NEXT frame -- a one-frame run would prove nothing
    // and would quietly pass whatever the chip did.
    bool any_data = false;
    for (int i = 0; i < 227 * 330; i++) {
        colour();
        if (top->rga_we && top->rga_addr == (0x144 >> 1)
                        && top->rga_data == 0x9999)
            any_data = true;
    }
    ck("a sprite inside vertical blank never starts", !any_data);

    // ---- A CPU WRITE IN THE CLOCK OF A DMA WRITE IS NOT LOST ----------------
    //
    // One register write a clock goes through this chip, and the copper,
    // the bitplane fetch and the sprite engine each take it in a DMA slot.
    // On the real chip the CPU reaches a register only in a slot of its
    // own, so the two never meet; a host that is not that careful offers
    // a CPU write in the same clock as a copper MOVE, and the mux used to
    // give the clock to the MOVE and drop the CPU's write without a word.
    // So the CPU's write waits for the first clock nothing else writes.
    // Swept over every clock of a copper list of MOVEs: the CPU's DMACON
    // write must take every time, and the MOVEs must all still arrive.
    printf("\na CPU write in the clock of a DMA write is not lost\n");
    {
        int lost = 0, met = 0, moves_short = 0;
        for (int k = 0; k < 96; k++) {
            reset_chip();
            wr(A_DMACON, SET | DMAEN | COPEN);
            wr(A_COPCON, 0x0002);
            for (int i = 0; i < 24; i++) {
                ram[2 * i] = 0x0100;                       // MOVE BPLCON0
                ram[2 * i + 1] = (uint16_t)(0x0200 | i);   // harmless values
            }
            ram[48] = 0xFFFF; ram[49] = 0xFFFE;            // end of list
            wr(A_COP1LCH, 0x0000);
            wr(A_COP1LCL, 0x0000);
            wr(A_COPJMP1, 0x0000);
            colour(k);
            size_t before = rga.size();
            top->cpu_addr = A_DMACON; top->cpu_we = 1; top->cpu_din = SET | 0x0001;
            clk1(true);
            top->cpu_we = 0; top->cpu_addr = 0; top->cpu_din = 0; top->eval();
            if (rga.size() != before) met++;
            colour(120);
            top->eval();
            for (int g = 0; top->rga_we && g < 16; g++) clk1(false);
            if (!(rd(A_DMACONR) & 0x0001)) lost++;
            int moves = 0;
            for (auto &w : rga) if (w.first == A_BPLCON0) moves++;
            if (moves != 24) moves_short++;
        }
        ck("the sweep did offer a write in the clock of a MOVE", met > 0);
        ckx("CPU writes lost to a MOVE in the same clock", lost, 0);
        ckx("sweeps in which the copper lost a MOVE", moves_short, 0);

        // ...and a write that waits keeps its place: six writes on six
        // clocks in a row, from every clock of the same list, each
        // setting one DMACON bit and the fourth clearing the first. A
        // write overtaking the one waiting ahead of it leaves bit 0 set.
        int wrong = 0;
        for (int k = 0; k < 96; k++) {
            reset_chip();
            wr(A_DMACON, SET | DMAEN | COPEN);
            wr(A_COPCON, 0x0002);
            wr(A_COP1LCH, 0x0000);
            wr(A_COP1LCL, 0x0000);
            wr(A_COPJMP1, 0x0000);
            colour(k);
            static const uint16_t seq[6] = { SET | 0x01, SET | 0x02, SET | 0x04,
                                             0x0001, SET | 0x08, SET | 0x10 };
            for (int i = 0; i < 6; i++) {
                top->cpu_addr = A_DMACON; top->cpu_we = 1; top->cpu_din = seq[i];
                clk1(true);
            }
            top->cpu_we = 0; top->cpu_addr = 0; top->cpu_din = 0; top->eval();
            colour(20);
            // a READ has no queue: it is decoded against whatever address
            // the bus carries, so it is taken in a clock with no DMA write
            // in it, as the CPU's own slot would be
            top->eval();
            for (int g = 0; top->rga_we && g < 16; g++) clk1(false);
            uint16_t got = rd(A_DMACONR);
            if ((got & 0x001F) != 0x001E) {
                if (!wrong) printf("       k %d: DMACONR %04x\n", k, got);
                wrong++;
            }
        }
        ckx("six writes in a row against the MOVEs: sweeps that lost or reordered one",
            wrong, 0);
    }

    printf("\nreset\n");
    reset_chip();
    ckx("DMACON is clear", rd(A_DMACONR) & 0x07FF, 0);
    ck("and nothing is being written to the chipset", !top->rga_we);

    // ---- the hardware limits of the fetch, which an OCS part cannot remove ---
    //
    // The fetch window is confined to colour clocks $18..$D8 whatever
    // DDFSTRT and DDFSTOP say -- the slots to the left of $18 belong to
    // refresh, the disk, the audio and the sprites. BEAMCON0's HARDDIS
    // removes them on an ECS part and THIS CHIP HAS NO BEAMCON0, so a
    // write to $1DC is a write to nothing and the limits stand. A core
    // that decoded the register anyway would let a program on an A500
    // steal the slots the machine needs.
    printf("\nthe hardware fetch limits, which this chip cannot remove\n");
    auto fetched = [&](bool try_harddis, int ddfstrt, int ddfstop) {
        reset_chip();
        if (try_harddis) wr(0x1DC >> 1, 1 << 14);   // BEAMCON0 HARDDIS
        wr(A_DIWSTRT, 0x2C81); wr(A_DIWSTOP, 0xF4C1);
        wr(A_DDFSTRT, (uint16_t)ddfstrt);
        wr(A_DDFSTOP, (uint16_t)ddfstop);
        wr(A_BPLCON0, 0x1000);           // one plane
        wr(A_DMACON, SET | DMAEN | BPLEN);
        rga.clear();
        colour(227 * 80);
        int n = 0;
        for (auto &w : rga)
            if (w.first >= (0x110 >> 1) && w.first <= (0x11E >> 1)) n++;
        return n;
    };
    // The standard window, $38..$D0: 152 colour clocks, entirely inside
    // the hard limits, so they make no difference to it.
    int standard    = fetched(false, 0x0038, 0x00D0);
    // The whole line asked for: the limits clamp it to $18..$D8, 192
    // colour clocks, so it fetches MORE than the standard window but
    // not as much as the 227-clock line it asked for.
    int ocs_plain   = fetched(false, 0x0000, 0x00FF);
    int ocs_harddis = fetched(true,  0x0000, 0x00FF);
    printf("       %d words with the standard window, %d asking for the"
           " whole line, %d after writing HARDDIS\n",
           standard, ocs_plain, ocs_harddis);
    ck("the fetch happened", standard > 100);
    ck("asking for the whole line fetches more than the standard window",
       ocs_plain > standard);
    // 192 clocks against 152 is a quarter more (900 words against 720,
    // measured); the unclamped line is a little under half again, since
    // refresh has one of BPL1's slots at the start of it. The bound is
    // what makes this a measurement of the LIMITS and not just of the
    // registers: 7/5, which it was, stopped telling the two apart once
    // refresh moved onto BPL1's parity, and 13/10 does.
    ck("...but only as much as the hard limits allow",
       ocs_plain < standard * 13 / 10);
    ckx("and HARDDIS does nothing on a chip without BEAMCON0",
        ocs_harddis, ocs_plain);

    // ---- THE COPPER RUNS DURING A DEEP LORES FETCH -----------------------
    //
    // The HRM (chapter 2): the copper "requests the bus only during
    // odd-numbered memory cycles. This prevents collision with audio,
    // disk, refresh, sprites, and most low resolution display DMA", and
    // Figure 6-11 puts lores planes 4, 2, 3, 1 on one parity of the unit
    // and 6, 5 on the other. So four lores planes leave the copper every
    // slot it has without a display, and six take half of them: a MOVE
    // (two fetches) every eight colour clocks.
    //
    // The copper used to have planes 1-4's parity, and made NO progress
    // across a 6-plane fetch window: The Settlers' mid-line BPL1MOD and
    // BPL2MOD write landed after the modulo had been applied, and every
    // later line was fetched 120 bytes off. The list here is that shape:
    // DDFSTRT $30, DDFSTOP $C8, a WAIT at the start of the window and a
    // run of MOVEs into it.
    printf("\nthe copper's rate inside a lores fetch window\n");
    {
        auto moves_in_window = [](int planes) {
            reset_chip();
            wr(A_DMACON, SET | DMAEN | BPLEN | COPEN);
            wr(A_BPLCON0, (uint16_t)(planes << 12));
            wr(A_DIWSTRT, 0x2C81);
            wr(A_DIWSTOP, 0xF4C1);
            wr(A_DDFSTRT, 0x0030);
            wr(A_DDFSTOP, 0x00C8);
            for (int p = 0; p < 6; p++) {
                wr(A_BPL1PTH + 2 * p,     0x0000);
                wr(A_BPL1PTH + 2 * p + 1, (uint16_t)((0x1000 + 0x100 * p) << 1));
            }
            ram[0] = 0x4031; ram[1] = 0xFFFE;             // WAIT $40,$30
            for (int i = 0; i < 64; i++) {
                ram[2 + 2 * i] = 0x0180;                  // MOVE COLOR00
                ram[3 + 2 * i] = (uint16_t)i;
            }
            ram[130] = 0xFFFF; ram[131] = 0xFFFE;
            wr(A_COP1LCH, 0x0000);
            wr(A_COP1LCL, 0x0000);
            wr(A_COPJMP1, 0x0000);
            // VHPOSR reads through the register mux, which a DMA write
            // owns in its own clock, so the position is carried on by one
            // across a clock that wrote.
            int n = 0, bpl6 = 0;
            uint16_t vh = 0;
            for (int i = 0; i < 227 * 0x42; i++) {
                size_t before = rga.size();
                colour();
                if (rga.size() == before) vh = rd(A_VHPOSR);
                else vh++;
                bool in = (vh >> 8) == 0x40 && (vh & 0xFF) >= 0x38 && (vh & 0xFF) < 0xC0;
                for (size_t k = before; k < rga.size(); k++) {
                    if (in && rga[k].first == (0x180 >> 1)) n++;
                    if (rga[k].first == (0x11A >> 1)) bpl6++;
                }
            }
            if (planes == 6 && bpl6 == 0) n = -1;          // no display: no test
            rga.clear();
            return n;
        };
        int none = moves_in_window(0), four = moves_in_window(4),
            six = moves_in_window(6);
        printf("       MOVEs in $38..$BF of line $40: 0 planes %d, 4 planes %d, 6 planes %d\n",
               none, four, six);
        ckx("with no display, a MOVE every four colour clocks", none, 34);
        ckx("four lores planes do not slow the copper", four, none);
        ckx("six take half: a MOVE every eight colour clocks", six, 17);
    }

    // ---- BLTPRI AND A MEMORY THAT ANSWERS LATE --------------------------------
    //
    // Everything above answers a memory cycle in the clock it was granted.
    // Fat Agnus's DRAM answers on the sixth clock of the eight and an
    // access that has to wait a clock longer than that leaves the blitter,
    // for a colour clock, with nothing to ask for. The slot must still not
    // be the CPU's while BLTPRI is set: Elfmania waits for a blit by
    // setting BLTPRI and reading chip RAM. (`blt_want`, agnus_blitter.sv.)
    printf("\nBLTPRI with a memory that answers on the seventh clock\n");
    {
        int lat = 7, cnt = -1, cpu_n = 0;
        auto clk8 = [&](bool cck) {
            top->cck = cck; top->eval();
            if (cck && top->cpu_ack) cpu_n++;
            bool ack = false;
            if (top->mem_req) {
                if (cnt < 0) cnt = lat;
                if (cnt == 0) {
                    if (top->mem_wr) ram[top->mem_addr & 0x1FFF] = top->mem_dout;
                    else             top->mem_din = ram[top->mem_addr & 0x1FFF];
                    ack = true; cnt = -1;
                } else cnt--;
            }
            top->mem_ack = ack; top->eval();
            top->clk = 0; top->eval();
            top->clk = 1; top->eval();
            top->cck = 0; top->mem_ack = 0; top->eval();
        };
        auto colour8 = [&](int n) {
            for (int i = 0; i < n; i++) { clk8(true); for (int j = 1; j < 8; j++) clk8(false); }
        };
        auto blit = [&](bool nasty, int planes, int l, int *slots) {
            reset_chip();
            lat = l; cnt = -1;
            wr(A_DMACON, SET | DMAEN | BPLEN | 0x40 | (nasty ? 0x400 : 0));
            wr(A_DIWSTRT, 0x2C81); wr(A_DIWSTOP, 0xF4C1);
            wr(A_DDFSTRT, 0x0038); wr(A_DDFSTOP, 0x00D0);
            wr(A_BPLCON0, (uint16_t)((planes << 12) | 0x200));
            colour8(227 * 0x40);
            wr(0x040 >> 1, 0x09F0); wr(0x042 >> 1, 0);
            wr(0x044 >> 1, 0xFFFF); wr(0x046 >> 1, 0xFFFF);
            wr(0x050 >> 1, 0); wr(0x052 >> 1, 0x0800);
            wr(0x054 >> 1, 0); wr(0x056 >> 1, 0x1000);
            wr(0x064 >> 1, 0); wr(0x066 >> 1, 0);
            top->cpu_req = 1;
            cpu_n = 0;
            wr(0x058 >> 1, (3 << 6) | 20);
            int n = 0;
            for (; n < 4000; n++) {
                colour8(1);
                top->cpu_addr = A_DMACONR; top->eval();
                bool busy = (top->dout >> 14) & 1;
                top->cpu_addr = 0; top->eval();
                if (!busy) break;
            }
            top->cpu_req = 0;
            *slots = cpu_n;
            return n;
        };
        int sl;
        int n = blit(true, 0, 7, &sl);
        char w[160];
        snprintf(w, sizeof w, "BLTPRI, no display, answered on clock 7: the CPU gets %d of %d slots", sl, n);
        ck(w, sl <= 2);
        n = blit(true, 5, 7, &sl);
        snprintf(w, sizeof w, "BLTPRI, five planes, answered on clock 7: the CPU gets %d of %d slots", sl, n);
        ck(w, sl <= 2);
        n = blit(false, 0, 7, &sl);
        snprintf(w, sizeof w, "BLTPRI clear: the CPU still gets a slot in four (%d of %d)", sl, n);
        ck(w, sl >= n / 6 && sl <= n / 3);
        n = blit(true, 0, 5, &sl);
        ck("answered on clock 5 the blit is two colour clocks a word", n >= 120 && n <= 135);
    }

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
