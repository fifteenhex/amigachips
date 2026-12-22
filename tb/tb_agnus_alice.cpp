// tb_agnus_alice.cpp - Alice, the AGA Agnus.
//
//     make check-agnus_alice
//
// Only what AGA adds is tested here; Agnus, Fat Agnus and the ECS Agnus
// have their own testbenches and still pass unaltered. What is new:
//
//   * EIGHT BITPLANES, and the fourth BPU bit is BPLCON0 bit 4 -- not
//     next to the other three, because bits 11..8 were taken by the
//     time eight planes were added. A core that read bits 15..12 as the
//     whole field would see "8 planes" as zero and fetch nothing at
//     all, which is the failure this is built to catch.
//
//   * TWO MORE BITPLANE POINTERS, at $0F8 and $0FC.
//
//   * THE IDENTIFICATION, $22: the ECS bit and the AGA bits.
//
//   * 2 MB of chip RAM, so nothing wraps below that.
//
//   * FMODE: the WIDE FETCH, for bitplanes (bits 1..0) and for sprites
//     (bits 3..2), and BPAGEM (bit 1). A 64-bit fetch is four words of
//     one plane in the slot a single word used to take, which is where
//     AGA's bandwidth comes from.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

#include "Vagnus_alice.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>
#include <set>
#include <vector>
#include <utility>
#include <deque>

static Vagnus_alice *top;
static int fails;

enum { A_COP1LCH = 0x080 >> 1, A_COP1LCL = 0x082 >> 1,
       A_COPJMP1 = 0x088 >> 1,
       A_VPOSR = 0x004 >> 1, A_DMACON = 0x096 >> 1, A_BPLCON0 = 0x100 >> 1,
       A_DIWSTRT = 0x08E >> 1, A_DIWSTOP = 0x090 >> 1,
       A_DDFSTRT = 0x092 >> 1, A_DDFSTOP = 0x094 >> 1,
       A_BPL1PTH = 0x0E0 >> 1, A_FMODE = 0x1FC >> 1 };

static const uint16_t SET = 0x8000, DMAEN = 0x0200, BPLEN = 0x0100,
                      COPEN = 0x0080;

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckx(const char *w, long got, long want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %04lx want %04lx\n", w, got, want); fails++; }
}

// Which BPLxDAT addresses Agnus wrote, and in what order.
static std::set<int> planes_written;
static std::vector<int> write_order;
static int last_write_addr;
static int writes, overruns, line_starts;
// The row of the first DRAM cycle, captured at the /RAS falling edge --
// which is what latches it. A sample taken while /RAS is low gets the
// column instead, and one taken later gets wherever the pointer has
// advanced to.
// Writes to sprite 0's DATA and DATB registers: the wide sprite fetch
// is several writes to the SAME register, so counting them is the only
// way to see the width from outside.
static int spr_data_writes, spr_datb_writes, spr_pos_writes, spr_ctl_writes;
static int first_row = -1;
static int prev_ras = 1;
static std::set<int> rows_seen;
// (row, plane) pairs: the row of each fetch, paired with the plane the
// fetched word was written to. The write happens when the memory
// answers, so the row captured at the /RAS edge before it belongs to
// it -- which is how a testbench can tell WHICH plane was fetched from
// WHERE without looking inside the chip.
// The rows are a QUEUE, not a single pending value: a BPLxDAT write is
// registered a clock after the memory answers, and with a slot longer
// than a memory cycle the next fetch's /RAS edge can arrive before the
// write is seen. Pairing against the latest row then labels each row
// with the following plane -- which is a one-plane shear in the
// measurement rather than in the chip, and it took a while to tell the
// two apart. One row in, one row out, in order.
static std::deque<int> row_queue;
static std::vector<std::pair<int,int>> row_of_plane;
static std::vector<int> line_of_fetch;
// ...and the colour clock each was written on, for the fetch window's
// extent (the hard limits).
static std::vector<int> hpos_of_fetch;
static int line_no;
static int ras_falls, cas_falls;
static int prev_cas = 1;
static int last_col = -1, same_col = 0;

static void clk1(bool cck) {
    top->cck = cck; top->eval();
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
    if (top->mem_overrun) overruns++;
    if (prev_ras && !top->ras_n) {
        if (first_row < 0) first_row = top->dram_addr;
        rows_seen.insert(top->dram_addr);
        row_queue.push_back(top->dram_addr);
        ras_falls++;
    }
    if (prev_cas && !top->cas_n) {
        // The COLUMN, which is what is on the address pins when /CAS
        // falls. Recorded so that a paged access can be checked to
        // have moved the column at all -- skipping the column state
        // would strobe the same word again, silently.
        if (cas_falls > 0 && top->dram_addr == last_col) same_col++;
        last_col = top->dram_addr;
    }
    if (prev_cas && !top->cas_n) cas_falls++;   // a FALL: 1 then 0
    prev_cas = top->cas_n;
    prev_ras = top->ras_n;
    if (top->line_start) { line_starts++; line_no++; }
    if (top->rga_we) {
        int a = top->rga_addr;
        if (a == (0x140 >> 1)) spr_pos_writes++;
        if (a == (0x142 >> 1)) spr_ctl_writes++;
        if (a == (0x144 >> 1)) spr_data_writes++;
        if (a == (0x146 >> 1)) spr_datb_writes++;
        if (a >= (0x110 >> 1) && a <= (0x11E >> 1)) {
            planes_written.insert(a - (0x110 >> 1));
            write_order.push_back(a - (0x110 >> 1));
            int row = -1;
            if (!row_queue.empty()) { row = row_queue.front(); row_queue.pop_front(); }
            row_of_plane.push_back({row, a - (0x110 >> 1)});
            line_of_fetch.push_back(line_no);
            hpos_of_fetch.push_back(top->hpos);
            last_write_addr = a;
            writes++;
        }
    }
    top->cck = 0; top->eval();
}
// A COLOUR CLOCK IS EIGHT MASTER CLOCKS: Alice has a DRAM controller
// under it and a memory cycle takes several clocks, so a slot has to be
// long enough to contain one. See tb_agnus_fat.cpp.
// Not a constant: a 64-bit fetch is FOUR accesses on this core's
// 16-bit memory interface, and four DRAM cycles do not fit in the eight
// master clocks a colour clock normally gets here. The real Alice has a
// 32-bit bus and does it in two, and runs its memory faster; the bus
// width is a property of the PINS, which is the layer this project has
// deferred. So the FMODE tests give the slot more clocks -- and REPORT
// the overruns rather than requiring none, because a wide fetch's
// planes take consecutive colour clocks and four 16-bit cycles will
// not fit in one of them however long the clock is made. What the
// FMODE tests check is the SHAPE and the COUNT of the fetches, which
// is the allocator's business; the width is the pins'. See
// doc/agnus_alice.md.
static int CLKS_PER_CCK = 8;
static void colour(int n = 1) {
    for (int i = 0; i < n; i++) {
        clk1(true);
        for (int j = 1; j < CLKS_PER_CCK; j++) clk1(false);
    }
}

static void wr(int a, uint16_t v) {
    top->cpu_addr = a; top->cpu_we = 1; top->cpu_din = v;
    clk1(false);
    top->cpu_we = 0; top->cpu_addr = 0; top->cpu_din = 0; top->eval();
}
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
    top->cpu_req = 0; top->mem_din = 0;
    planes_written.clear(); write_order.clear(); rows_seen.clear();
    row_of_plane.clear(); line_of_fetch.clear(); hpos_of_fetch.clear(); row_queue.clear(); line_no = 0;
    last_write_addr = -1; writes = 0; overruns = 0; line_starts = 0;
    spr_data_writes = spr_datb_writes = 0;
    spr_pos_writes = spr_ctl_writes = 0;
    first_row = -1; prev_ras = 1;
    clk1(false); clk1(false);
    top->rst = 0; clk1(false);
}

// A display, with `bpu` bitplanes. BPLCON0's BPU field is bits 14..12
// and -- on AGA only -- bit 4 as its top bit.
static void set_up_display(int bpu) {
    wr(A_DIWSTRT, 0x2C81);
    wr(A_DIWSTOP, 0xF4C1);
    wr(A_DDFSTRT, 0x0038);
    wr(A_DDFSTOP, 0x00D0);
    uint16_t bplcon0 = (uint16_t)(((bpu & 7) << 12) | ((bpu >> 3) << 4));
    wr(A_BPLCON0, bplcon0);
    for (int p = 0; p < 8; p++) {
        wr(A_BPL1PTH + 2 * p, 0x0000);
        wr(A_BPL1PTH + 2 * p + 1, (uint16_t)(0x1000 + 0x100 * p));
    }
    wr(A_DMACON, SET | DMAEN | BPLEN);
}

// THE RUN LENGTHS of consecutive writes to the same plane, which is how
// a wide fetch is seen from outside: four words of plane 2, then four of
// plane 1.
//
// A run ENDS AT A LINE BOUNDARY as well as at a change of plane. The
// fetch window closes before the end of the line and reopens on the next
// one with the same plane first, so the last run of a line and the first
// of the next are adjacent in the write order and the same plane --
// which a measurement that only looked at the plane number would read as
// one run of eight. That is the measurement being wrong and not the
// chip: the two runs are 70-odd colour clocks apart.
static void run_lengths(int want, int *runs_out, int *bad_out) {
    int runs = 0, bad = 0, len = 1;
    for (size_t i = 1; i < write_order.size(); i++) {
        bool same = (write_order[i] == write_order[i - 1])
                 && (line_of_fetch[i] == line_of_fetch[i - 1]);
        if (same) { len++; continue; }
        if (len != want) bad++;
        runs++;
        len = 1;
    }
    *runs_out = runs; *bad_out = bad;
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vagnus_alice;
    reset_chip();

    // ---- the identification --------------------------------------------------
    printf("the identification says AGA\n");
    ckx("Alice reports $22 in VPOSR bits 14..8",
        (rd(A_VPOSR) >> 8) & 0x7F, 0x22);
    ck("which has the ECS bit set, so ECS software is happy",
       ((rd(A_VPOSR) >> 8) & 0x20) != 0);
    ck("and the AGA bit, which is how AGA is detected",
       ((rd(A_VPOSR) >> 8) & 0x02) != 0);

    // ---- which addresses Alice drives the bus for ----------------------------
    //
    // A Fat Agnus's three, plus FMODE -- Alice's own register, which no
    // earlier part decodes. `dout_oe` is what the pad layer turns into
    // a bus driver, so an address driven that should not be is a
    // collision with Lisa or Paula on a real chip bus.
    static const int readable[] = {
        0x002 >> 1,   // DMACONR
        0x004 >> 1,   // VPOSR
        0x006 >> 1,   // VHPOSR
        0x1FC >> 1,   // FMODE, Alice's own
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
    ck("and for FMODE as well as Agnus's three", missing == 0);

    // ---- eight bitplanes -----------------------------------------------------
    //
    // The fourth BPU bit is BPLCON0 bit 4. With six planes, six
    // BPLxDATs are written; with eight, eight -- and if the fourth bit
    // is ignored, asking for eight gets six.
    printf("\neight bitplanes, and where the fourth BPU bit lives\n");
    reset_chip();
    set_up_display(6);
    for (int i = 0; i < 227 * 60; i++) colour();
    printf("       six planes: wrote BPLxDAT for %zu planes\n",
           planes_written.size());
    ckx("six planes means six BPLxDATs", (long)planes_written.size(), 6);
    ck("and plane 7 is not among them", planes_written.count(6) == 0);

    reset_chip();
    set_up_display(8);
    for (int i = 0; i < 227 * 60; i++) colour();
    printf("       eight planes: wrote BPLxDAT for %zu planes\n",
           planes_written.size());
    ckx("eight planes means eight", (long)planes_written.size(), 8);
    ck("including BPL7DAT at $11C", planes_written.count(6) == 1);
    ck("and BPL8DAT at $11E", planes_written.count(7) == 1);

    // BPL1DAT is written LAST in each pass, because Lisa loads every
    // shifter when it is written -- unchanged from OCS, and with eight
    // planes there is twice as much riding on it. Checked as a
    // DESCENDING RUN in the write order rather than as "the last write
    // of the run", which is whatever the loop happened to stop in the
    // middle of.
    {
        // The invariant, which is not "every eighth write is plane 1":
        // a line's fetch window need not be a whole number of passes,
        // so a pass can be cut short at the end of a line and the next
        // line starts a fresh one. What must hold is that the writes
        // follow the slots of a unit -- planes 8, 4, 6, 2, 7, 3, 5, 1,
        // the HRM's order, BPL1 in the last slot -- starting at the
        // first, and that a pass cut short starts again at plane 8.
        static const int unit_order[8] = { 7, 3, 5, 1, 6, 2, 4, 0 };
        bool strict = write_order.size() >= 16 && write_order[0] == 7;
        size_t k = 0;
        for (size_t i = 1; i < write_order.size() && strict; i++) {
            k = (k + 1) & 7;
            if (write_order[i] == 7) k = 0;
            strict = write_order[i] == unit_order[k];
        }
        printf("       the first eight writes went to planes");
        for (size_t i = 0; i < 8 && i < write_order.size(); i++)
            printf(" %d", write_order[i] + 1);
        printf("\n");
        ck("every pass writes the planes in their slots' order, BPL1DAT last",
           strict);
    }

    // Seven planes: a real mode (BPU = 7), and the one a three-bit
    // field cannot express as anything but "all ones".
    reset_chip();
    set_up_display(7);
    for (int i = 0; i < 227 * 60; i++) colour();
    ckx("seven planes means seven", (long)planes_written.size(), 7);

    // ---- the modulo reaches the top two planes ------------------------------
    //
    // The modulo is added to every active pointer at the end of each
    // displayed line. With eight planes that means eight pointers, and
    // a core whose loop still stops at six leaves planes 7 and 8
    // pointing where the other six have moved on from -- a picture
    // whose top two bitplanes smear sideways, growing down the screen.
    //
    // Checked by comparing how far plane 8's address moves over a frame
    // with how far plane 1's does. They must move the same distance,
    // because they have the same modulo.
    printf("\nthe modulo is added to all eight pointers\n");
    reset_chip();
    wr(A_DIWSTRT, 0x2C81); wr(A_DIWSTOP, 0xF4C1);
    wr(A_DDFSTRT, 0x0038); wr(A_DDFSTOP, 0x00D0);
    wr(A_BPLCON0, (8 & 7) << 12 | (8 >> 3) << 4);
    wr(0x108 >> 1, 0x0800);              // BPL1MOD: the odd planes
    wr(0x10A >> 1, 0x0800);              // BPL2MOD: the even ones
    // THE POINTERS GO IN THE HIGH REGISTER, not the low one. A base of
    // $4000 * p in the low word overflows sixteen bits at plane 5 and
    // wraps, so the planes are no longer in address order and "the
    // highest row" stops being plane 8's -- which is exactly what the
    // mutation that drops the top two planes from the modulo needs it
    // to be. BPL1PTH's bits 4..0 are pointer bits 20..16, and pointer
    // bit 16 is word $8000, so plane p starts at word $8000 * p.
    for (int p = 0; p < 8; p++) {
        wr(A_BPL1PTH + 2 * p, (uint16_t)p);
        wr(A_BPL1PTH + 2 * p + 1, 0x0200);
    }
    wr(A_DMACON, SET | DMAEN | BPLEN);
    for (int i = 0; i < 227 * 60; i++) colour();
    {
        // LABEL-FREE, and it has to be: pairing a DRAM row with the
        // plane whose BPLxDAT write followed it drifts by a plane or
        // two at the start of a frame, so a check that says "plane 8's
        // rows" is really saying "some plane's rows". What the modulo
        // claims is that EVERY active pointer gains a row per line, and
        // that is visible without labels: the lowest and the highest
        // row used in a line both move up by exactly one.
        //
        // A core whose modulo loop stops at six leaves two pointers
        // behind, and since those two are the highest addresses here,
        // the highest row stops moving while the lowest carries on.
        int min_row[64], max_row[64], lines = 0, prev_line = -1;
        for (size_t i = 0; i < row_of_plane.size(); i++) {
            int r = row_of_plane[i].first;
            if (r < 0) continue;
            if (line_of_fetch[i] != prev_line) {
                prev_line = line_of_fetch[i];
                if (lines >= 64) break;
                lines++;
                min_row[lines - 1] = r;
                max_row[lines - 1] = r;
            } else {
                if (r < min_row[lines - 1]) min_row[lines - 1] = r;
                if (r > max_row[lines - 1]) max_row[lines - 1] = r;
            }
        }
        printf("       %d lines; the lowest row per line:", lines);
        for (int i = 0; i < lines; i++) printf(" %d", min_row[i]);
        printf("\n       and the highest:");
        for (int i = 0; i < lines; i++) printf(" %d", max_row[i]);
        printf("\n");
        ck("several lines were measured", lines >= 6);
        // The LAST line of the capture is dropped: it is whatever the
        // loop stopped in the middle of, with one fetch in it and
        // therefore a minimum and a maximum that are the same row.
        bool lo = lines >= 6, hi = lines >= 6;
        for (int i = lines - 5; i < lines - 1 && i > 0; i++) {
            if (min_row[i] != min_row[i - 1] + 1) lo = false;
            if (max_row[i] != max_row[i - 1] + 1) hi = false;
        }
        ck("the lowest pointer gains a row -- its modulo -- every line", lo);
        ck("and so does the highest, which is plane 8's", hi);
    }

    // ---- the two extra pointers ----------------------------------------------
    //
    // At $0F8 and $0FC. They have to be writable AND used: a core with
    // six pointers and eight planes fetches planes 7 and 8 from
    // wherever pointer 1 happens to be.
    printf("\nthe two extra bitplane pointers\n");
    reset_chip();
    wr(A_DIWSTRT, 0x2C81); wr(A_DIWSTOP, 0xF4C1);
    wr(A_DDFSTRT, 0x0038); wr(A_DDFSTOP, 0x00D0);
    wr(A_BPLCON0, (8 & 7) << 12 | (8 >> 3) << 4);
    // Every plane somewhere different, and plane 8 somewhere unmistakable.
    for (int p = 0; p < 8; p++) {
        wr(A_BPL1PTH + 2 * p, 0x0000);
        // $1000 BYTES apart, which is $800 words -- and a DRAM row
        // here is 1024 words, so anything closer than that would put
        // two planes in the same row and the check below would be
        // counting rows rather than planes.
        wr(A_BPL1PTH + 2 * p + 1, (uint16_t)(0x1000 * p + 0x1000));
    }
    wr(A_DMACON, SET | DMAEN | BPLEN);
    for (int i = 0; i < 227 * 60; i++) colour();
    printf("       %zu distinct DRAM rows were addressed\n",
           rows_seen.size());
    ck("the eight planes are fetched from eight different places",
       rows_seen.size() >= 8);

    // ---- the chip RAM is 2 MB ------------------------------------------------
    printf("\ntwo megabytes of chip RAM\n");
    reset_chip();
    wr(A_DIWSTRT, 0x2C81); wr(A_DIWSTOP, 0xF4C1);
    wr(A_DDFSTRT, 0x0038); wr(A_DDFSTOP, 0x00D0);
    wr(A_BPLCON0, 0x1000);
    // Word $C0100 -- past the 1 MB a 8372A can reach.
    wr(A_BPL1PTH, 0x0018);
    wr(A_BPL1PTH + 1, 0x0200);
    wr(A_DMACON, SET | DMAEN | BPLEN);
    for (int i = 0; i < 227 * 60; i++) colour();
    int row = first_row;
    // Word $C0100: the row is bits 20..11, which is the address >> 10.
    ckx("a word past 1 MB is reachable, not wrapped", row, 0xC0100 >> 10);

    // ---- FMODE ---------------------------------------------------------------
    //
    // FMODE is the wide fetch: bits 1..0 for the bitplanes, 3..2 for
    // the sprites, 15 for page mode. It is stored and read back first,
    // because software's first act is to read it, and then each field
    // is measured in the amount actually fetched.
    printf("\nFMODE: stored and read back\n");
    reset_chip();
    ckx("FMODE reads zero after reset", rd(A_FMODE), 0x0000);
    wr(A_FMODE, 0x0003);
    ckx("and reads back what was written", rd(A_FMODE), 0x0003);
    wr(A_FMODE, 0xC00F);
    ckx("all sixteen bits of it", rd(A_FMODE), 0xC00F);
    wr(A_FMODE, 0x0000);
    ckx("and clears", rd(A_FMODE), 0x0000);
    // It must not swallow other registers' reads.
    ck("and VPOSR still answers", (rd(A_VPOSR) >> 8) != 0);

    // The amount fetched, counted. FMODE 0 is the measurement FMODE 3
    // is compared against, so it is taken first and under the same
    // conditions.
    CLKS_PER_CCK = 32;
    reset_chip();
    set_up_display(2);
    for (int i = 0; i < 227 * 60; i++) colour();
    int writes_fmode0 = writes;
    ckx("with FMODE 0 nothing overran the memory", overruns, 0);

    reset_chip();
    wr(A_FMODE, 0x0003);                 // 64-bit fetches
    set_up_display(2);
    for (int i = 0; i < 227 * 60; i++) colour();
    printf("       FMODE 0 fetched %d words, FMODE 3 fetched %d\n",
           writes_fmode0, writes);
    /*
     * THE SAME WORDS IN A QUARTER OF THE SLOTS, which is what FMODE
     * is FOR: a wide fetch covers four word periods of screen in one
     * slot, so the slot allocator gives the display a quarter as many
     * and the line is the same length. The window has to be counted
     * in units of the fetch, and an earlier version of this core did
     * not -- it granted a slot per word period and took four words in
     * each, so a line came out four times too long. It is checked as
     * a RANGE because the window is quantised to the fetch unit: $38
     * to $D8 is 42 words with a 16-bit fetch and 44 with a 64-bit
     * one, the last unit reaching past DDFSTOP.
     */
    ck("a 64-bit FMODE fetches the same screen in wider fetches",
       writes >= writes_fmode0 && writes <= writes_fmode0 * 6 / 5);
    /*
     * AND IT OVERRUNS THE MEMORY, which is the BUS and not the
     * allocator. A wide fetch's planes take CONSECUTIVE colour
     * clocks -- see agnus_dma.sv, and the two real screens below --
     * so a four-word fetch has to finish inside one slot. Alice's
     * bus is 32 bits and does it in two cycles; this core's is 16
     * and takes four, and the model says so rather than losing a
     * fetch silently. The width is a property of the PINS, which
     * this project has deferred.
     */
    printf("       ...and %d overruns, which is the 16-bit bus\n",
           overruns);

    // The shape of it: FOUR consecutive words of one plane, then four
    // of the next. One word of each plane four times over would fetch
    // the same amount and show a quarter of each plane four times --
    // and Lisa, which assembles consecutive words into one shifter
    // load, would get four planes' first words in one plane's shifter.
    {
        // This display has TWO planes, so a pass is 1111 0000 and the
        // wrap goes back to plane 2 (index 1) rather than to index 7.
        const int top = 1;
        bool shape = write_order.size() >= 32 && write_order[0] == top;
        for (size_t i = 1; i < write_order.size() && shape; i++) {
            int prev = write_order[i - 1], now = write_order[i];
            shape = (now == prev) || (now == prev - 1) || (now == top);
        }
        printf("       the first twelve writes went to planes");
        for (size_t i = 0; i < 12 && i < write_order.size(); i++)
            printf(" %d", write_order[i] + 1);
        printf("\n");
        ck("a plane's four words arrive together", shape);
        // ...and exactly four of them, which the run-length says.
        int runs = 0, bad = 0;
        run_lengths(4, &runs, &bad);
        printf("       %d complete runs, %d of them not four long\n",
               runs, bad);

        ck("and each run is four words", runs > 4 && bad <= 1);
    }

    // FMODE 1 and 2 are 32-bit: two words a plane.
    reset_chip();
    wr(A_FMODE, 0x0001);
    set_up_display(2);
    for (int i = 0; i < 227 * 60; i++) colour();
    {
        int runs = 0, bad = 0;
        run_lengths(2, &runs, &bad);
        printf("       FMODE 1: %d runs, %d of them not two long\n",
               runs, bad);
        ck("FMODE 1 gives two words a plane", runs > 4 && bad <= 1);
    }
    reset_chip();
    wr(A_FMODE, 0x0002);
    set_up_display(2);
    for (int i = 0; i < 227 * 60; i++) colour();
    {
        int runs = 0, bad = 0;
        run_lengths(2, &runs, &bad);
        ck("and so does FMODE 2 -- both codes are a 32-bit fetch",
           runs > 4 && bad <= 1);
    }

    // The POINTER advances by a word per word fetched, so a 64-bit
    // fetch leaves it four words on. Checked through the DRAM row of
    // the first fetch of successive lines, with a modulo of zero: four
    // words a plane times the fetches in a line.
    reset_chip();
    wr(A_FMODE, 0x0003);
    wr(A_DIWSTRT, 0x2C81); wr(A_DIWSTOP, 0xF4C1);
    wr(A_DDFSTRT, 0x0038); wr(A_DDFSTOP, 0x00D0);
    wr(A_BPLCON0, 0x1000);               // one plane
    wr(A_BPL1PTH, 0x0000);
    wr(A_BPL1PTH + 1, 0x0000);           // word 0
    wr(A_DMACON, SET | DMAEN | BPLEN);
    /*
     * TWO HUNDRED LINES, because a row is 1024 words and this display
     * is twenty a line: sixty lines of it do not reach the next row.
     * They used to, when the allocator granted a slot per word period
     * and took four words in each -- four times the fetch, and a test
     * that passed on the strength of the fault it was there to catch.
     */
    for (int i = 0; i < 227 * 200; i++) colour();
    {
        // Every word fetched is one word further on, so the addresses
        // are consecutive -- and with the row being bits 20..11, the
        // row changes every 1024 words.
        ck("the pointer advanced over more than one DRAM row",
           rows_seen.size() > 1);
        ckx("and the first fetch of the frame was at word 0", first_row, 0);
    }
    // ---- A FETCH THAT HAS STARTED FINISHES -----------------------------------
    //
    // DDFSTOP is a COLOUR CLOCK (see the units note in
    // agnus_bpldma.sv), so the fetch window now closes INSIDE the line
    // rather than running off the end of it -- and a 64-bit fetch takes
    // four memory cycles, so the close can land in the middle of one.
    // Half a fetch is a plane holding two of its four words and 32
    // pixels of the previous line, once a line, at the right-hand edge
    // of the display.
    //
    // What guarantees it is the SLOT HOLD at the chip level -- the
    // memory stays selected while the engine says the fetch has words
    // to come -- and not anything in the request, which is why this is
    // checked here and not in the fetch engine's own suite.
    //
    // The stop position is deliberately NOT on a fetch boundary here:
    // $D0 happens to fall between fetches with these slots, which is
    // why this check uses $CD and the FMODE tests above did not catch
    // the engine abandoning a fetch at all.
    //
    // WHAT THIS NO LONGER PROVOKES, and the note is here so that a
    // later reader does not assume it does: since the window was
    // corrected to close at the end of DDFSTOP's GROUP, no fetch is
    // still in flight when it closes. A slot is granted by its rank
    // within the group, and with two planes the last one comes five
    // colour clocks before the window shuts. Reaching the other case
    // takes eight lores planes, which this model's 16-bit memory
    // cannot feed without an overrun -- see the note in
    // tb/mutants-agnus_alice.sh. What the check still holds is the
    // slot hold itself: every run is four words long.
    printf("\na fetch that has started finishes\n");
    CLKS_PER_CCK = 32;
    reset_chip();
    wr(A_FMODE, 0x0003);                 // 64-bit fetches
    wr(A_DIWSTRT, 0x2C81); wr(A_DIWSTOP, 0xF4C1);
    wr(A_DDFSTRT, 0x0038);
    wr(A_DDFSTOP, 0x00CD);               // NOT a fetch boundary
    wr(A_BPLCON0, 0x2000);               // two planes
    for (int p = 0; p < 8; p++) {
        wr(A_BPL1PTH + 2 * p, 0x0000);
        wr(A_BPL1PTH + 2 * p + 1, (uint16_t)(0x1000 + 0x100 * p));
    }
    wr(A_DMACON, SET | DMAEN | BPLEN);
    for (int i = 0; i < 227 * 60; i++) colour();
    {
        int runs = 0, bad = 0;
        run_lengths(4, &runs, &bad);
        printf("       %d runs with DDFSTOP off a boundary, %d not four\n",
               runs, bad);
        ck("no fetch was abandoned half way", runs > 4 && bad == 0);
        printf("       ...and %d overruns, which is the 16-bit bus\n",
               overruns);

    }

    // ---- THE WIDE SPRITE FETCH (FMODE 3..2) ----------------------------------
    //
    // The other half of FMODE, and a separate field for a reason: a
    // sprite is the same sixteen sprite-pixels wide however wide the
    // fetch is, but at the super-hires pixel rate each one is a quarter
    // the width, so covering the same screen distance takes four times
    // the data. The extra words go to the SAME REGISTER -- Lisa
    // assembles them, see rtl/denise8362/denise_sprites.sv -- so the
    // only way to see the width from outside is to COUNT THE WRITES.
    //
    // The sprite list comes from memory, and this harness answers every
    // read with one constant: $2802 gives VSTART 40 (POS bits 15..8)
    // and VSTOP 296 (CTL bits 15..8 plus bit 1 as its ninth), so the
    // sprite starts well after the list is picked up and runs to the
    // bottom of the screen.
    // ---- WHAT TWO REAL AGA SCREENS FETCH -------------------------------------
    //
    // The word count a line comes to is not a detail: the guest sets
    // its MODULO to make up the difference between what it expects to
    // be fetched and the stride of its bitmap, so a core that fetches
    // a different number of words leaves the pointer in the wrong
    // place and every line after it is shifted. Both counts below are
    // from screens this project ran in an emulator against the real
    // ROMs -- they are what those screens' modulos expect.
    //
    //   an AGA Workbench: two planes, hires, FMODE 3, DDF $38..$D8
    //                     -> ELEVEN fetches of four words = 44
    //   a CD32's animation: eight planes, hires, FMODE 3, $28..$D8
    //                     -> TWELVE fetches of four words = 48
    //
    // The second is the one with the sharp edges: its last fetch unit
    // starts exactly ON the hard limit, and the eight planes have to
    // pack into consecutive colour clocks to fit inside the line at
    // all. Spread every other clock, as a 16-bit fetch is, three of
    // the eight planes come out four words short.
    printf("\nwhat two real AGA screens fetch\n");
    CLKS_PER_CCK = 64;

    auto words_per_plane = [&](int planes, uint16_t ddfstrt,
                               uint16_t ddfstop, uint16_t bplcon0,
                               int *per) {
        reset_chip();
        wr(A_FMODE, 0x0003);
        wr(A_DIWSTRT, 0x2C81); wr(A_DIWSTOP, 0xF4C1);
        wr(A_DDFSTRT, ddfstrt); wr(A_DDFSTOP, ddfstop);
        wr(A_BPLCON0, bplcon0);
        for (int p = 0; p < 8; p++) {
            wr(A_BPL1PTH + 2 * p, 0x0000);
            wr(A_BPL1PTH + 2 * p + 1, (uint16_t)(0x1000 + 0x400 * p));
        }
        wr(A_DMACON, SET | DMAEN | BPLEN);
        for (int i = 0; i < 227 * 50; i++) colour();
        // A SETTLED line, not the first: the plane counter and the
        // modulo are both set at the END of a line.
        int ln = line_of_fetch.empty() ? -1
               : line_of_fetch[line_of_fetch.size() / 2];
        for (int p = 0; p < 8; p++) per[p] = 0;
        for (size_t i = 0; i < write_order.size(); i++)
            if (line_of_fetch[i] == ln && write_order[i] < planes)
                per[write_order[i]]++;
    };

    {
        int per[8];

        words_per_plane(2, 0x0038, 0x00D8, 0xA000, per);  // HIRES, 2 planes
        printf("       Workbench: %d and %d words\n", per[0], per[1]);
        ckx("an AGA Workbench fetches 44 words of plane 1", per[0], 44);
        ckx("...and 44 of plane 2", per[1], 44);

        words_per_plane(8, 0x0028, 0x00D8, 0x8010, per);  // HIRES, 8 planes
        printf("       CD32:");
        for (int p = 0; p < 8; p++) printf(" %d", per[p]);
        printf("\n");
        bool all48 = true;
        for (int p = 0; p < 8; p++) all48 = all48 && per[p] == 48;
        ck("a CD32's eight planes fetch 48 words each", all48);
        /*
         * AND THIS ONE OVERRUNS THE MEMORY, which is the bus and not
         * the allocator: eight planes of 64-bit fetches in
         * consecutive colour clocks is 32 words in eight slots, and
         * Alice's bus is 32 bits where this core's is 16 -- she does
         * each fetch in two cycles and this does it in four. The
         * width is a property of the PINS, which this project has
         * deferred; the slot pattern is what is being checked here
         * and it is right. See doc/agnus_alice.md.
         */
        printf("       ...and %d overruns, which is the 16-bit bus\n",
               overruns);

        /*
         * AND A NARROWER WINDOW FETCHES FEWER UNITS, which is how a
         * window well inside the line reads: $38 to $A8 is seven
         * units of sixteen and the eighth starts on $A8 itself, so
         * 32 words a plane. It is here because the extra group hires
         * gets with a 16-BIT fetch must NOT be added to a wide one --
         * and with DDFSTOP at $D8 that extra unit falls off the end
         * of a 227-clock line, where nothing can see it.
         */
        words_per_plane(2, 0x0038, 0x00A8, 0xA000, per);
        printf("       a narrower window: %d and %d words\n",
               per[0], per[1]);
        ckx("$38 to $A8 is eight fetches, which is 32 words", per[0], 32);
        ckx("...for both planes", per[1], 32);
    }

    /*
     * THE HARD STOP AT $D8, MEASURED ON A REAL A4000 (Alice $33, Lisa;
     * acct readings/a4000-ntsc-lisa-tf4060-linux-ddfprobe-20261222.log),
     * BEAMCON0 0, DDFSTRT $38, one plane, words a plane a line:
     *
     *   lores  $D8 21, $E0 21, $E8 25
     *   hires  $D8 42, $E0 42, $E8 50
     *   shres  $D8 84 in FMODE 0, 1 and 3; $DA..$E0 NOT the $D8 picture
     *
     * So in lores and hires the hard stop clamps a DDFSTOP past it, and in
     * SUPER-HIRES it does not: the fetch runs on past $D8 (how far could
     * not be counted on the machine; here it runs to the line's end).
     *
     * And a DDFSTOP the line never reaches ($E8; a line is $E3 colour
     * clocks) leaves the DDF flip-flop SET across the line end, so the
     * next line's fetch starts at the hard start $18 instead of at
     * DDFSTRT -- and still ends at $D8: 25 lores words are the units
     * $18..$D8, 50 hires words the same units at two words each. The
     * first window line starts at $18 too (the probe's line 0 was four
     * lores words early), because the flop runs whether or not the line
     * is displayed.
     */
    printf("\nthe hard stop at $D8, as the real A4000 measured it\n");
    CLKS_PER_CCK = 64;
    auto ddf_run = [&](uint16_t bplcon0, uint16_t fmode, uint16_t ddfstop,
                       int *first, int *last) {
        reset_chip();
        wr(A_FMODE, fmode);
        wr(A_DIWSTRT, 0x2C81); wr(A_DIWSTOP, 0xF4C1);
        wr(A_DDFSTRT, 0x0038); wr(A_DDFSTOP, ddfstop);
        wr(A_BPLCON0, bplcon0);
        wr(A_BPL1PTH, 0x0000); wr(A_BPL1PTH + 1, 0x1000);
        wr(A_DMACON, SET | DMAEN | BPLEN);
        for (int i = 0; i < 227 * 50; i++) colour();
        int ln = line_of_fetch.empty() ? -1
               : line_of_fetch[line_of_fetch.size() / 2];
        int n = 0;
        *first = 0x1FF; *last = -1;
        for (size_t i = 0; i < write_order.size(); i++)
            if (line_of_fetch[i] == ln && write_order[i] == 0) {
                n++;
                if (hpos_of_fetch[i] < *first) *first = hpos_of_fetch[i];
                if (hpos_of_fetch[i] > *last)  *last  = hpos_of_fetch[i];
            }
        return n;
    };
    {
        int f, l, n;
        n = ddf_run(0x1200, 0, 0x00D8, &f, &l);
        printf("       lores $D8: %d words, $%02x..$%02x\n", n, f, l);
        ckx("lores $38..$D8 fetches 21 words", n, 21);
        n = ddf_run(0x1200, 0, 0x00E0, &f, &l);
        printf("       lores $E0: %d words, $%02x..$%02x\n", n, f, l);
        ckx("lores $38..$E0 is clamped at $D8: 21 words", n, 21);
        n = ddf_run(0x9200, 0, 0x00D8, &f, &l);
        printf("       hires $D8: %d words, $%02x..$%02x\n", n, f, l);
        ckx("hires $38..$D8 fetches 42 words", n, 42);
        int hires_d8_last = l;
        n = ddf_run(0x9200, 0, 0x00E0, &f, &l);
        printf("       hires $E0: %d words, $%02x..$%02x\n", n, f, l);
        ckx("hires $38..$E0 is clamped at $D8: 42 words", n, 42);
        ckx("...ending where $D8 ends", l, hires_d8_last);

        int shres_d8[3], shres_last[3];
        const uint16_t fm[3] = { 0, 1, 3 };
        for (int k = 0; k < 3; k++) {
            n = ddf_run(0x1240, fm[k], 0x00D8, &f, &l);
            printf("       shres FMODE %d $D8: %d words, $%02x..$%02x\n",
                   fm[k], n, f, l);
            shres_d8[k] = n; shres_last[k] = l;
        }
        ckx("shres $38..$D8 fetches 84 words in FMODE 0", shres_d8[0], 84);
        ckx("...and in FMODE 1", shres_d8[1], 84);
        ckx("...and in FMODE 3", shres_d8[2], 84);
        /*
         * Counted here in FMODE 0 only. In FMODE 1 and 3 the unit after
         * $D8's starts at $E0 and its plane-1 slot falls after the end of
         * a 227-clock line, so this model fetches nothing more there
         * (tb_agnus_bpldma_aga checks that the WINDOW is open). On the
         * machine the fetch seemed to run on into the next line -- the
         * line after the first was shifted -- which is not modelled and
         * not counted.
         */
        n = ddf_run(0x1240, 0, 0x00E0, &f, &l);
        printf("       shres FMODE 0 $E0: %d words, $%02x..$%02x\n", n, f, l);
        ck("shres $38..$E0 is NOT clamped: more words than $D8's",
           n > shres_d8[0]);
        ck("...fetched past the end of $D8's last unit",
           l > shres_last[0] && l > 0xDF);
        for (int k = 1; k < 3; k++) {
            n = ddf_run(0x1240, fm[k], 0x00E0, &f, &l);
            printf("       shres FMODE %d $E0: %d words, $%02x..$%02x"
                   " (the next unit's slot is past the line)\n",
                   fm[k], n, f, l);
        }
        n = ddf_run(0x1240, 0, 0x00DA, &f, &l);
        printf("       shres $DA: %d words\n", n);
        ck("shres $38..$DA is not the $D8 picture either", n != shres_d8[0]);

        n = ddf_run(0x1200, 0, 0x00E8, &f, &l);
        printf("       lores $E8: %d words, $%02x..$%02x\n", n, f, l);
        ckx("lores $38..$E8, a DDFSTOP no line reaches: 25 words", n, 25);
        ck("...starting at the hard start $18, not at DDFSTRT",
           f >= 0x18 && f < 0x38);
        n = ddf_run(0x9200, 0, 0x00E8, &f, &l);
        printf("       hires $E8: %d words, $%02x..$%02x\n", n, f, l);
        ckx("hires $38..$E8: 50 words", n, 50);
        ck("...from $18", f >= 0x18 && f < 0x38);
        ck("...and still no further than the hard stop's unit",
           l == hires_d8_last);
        // the first displayed line as well: the flop ran in the blank
        int first_ln = line_of_fetch.empty() ? -1 : line_of_fetch[0];
        int f0 = 0x1FF;
        for (size_t i = 0; i < write_order.size(); i++)
            if (line_of_fetch[i] == first_ln && hpos_of_fetch[i] < f0)
                f0 = hpos_of_fetch[i];
        printf("       first window line starts at $%02x\n", f0);
        ck("the first window line starts at $18 too", f0 >= 0x18 && f0 < 0x38);
        // ...and a DDFSTOP the line does reach clears it: back to $38
        n = ddf_run(0x1200, 0, 0x00E0, &f, &l);
        ck("a DDFSTOP the line reaches ($E0) starts at DDFSTRT", f >= 0x38);
    }

    printf("\nthe wide sprite fetch\n");
    CLKS_PER_CCK = 40;

    auto sprite_fetch = [&](uint16_t fmode) {
        reset_chip();
        top->mem_din = 0x2802;           // VSTART 40, VSTOP 296
        wr(A_FMODE, fmode);
        wr(A_BPLCON0, 0x0000);           // no bitplanes: only sprites fetch
        wr(A_DMACON, SET | DMAEN | 0x0020);   // SPREN, not BPLEN
        for (int i = 0; i < 227 * 60; i++) colour();
    };

    sprite_fetch(0x0000);
    int narrow_data = spr_data_writes, narrow_datb = spr_datb_writes;
    int narrow_ctl  = spr_ctl_writes;
    printf("       FMODE 0: %d DATA, %d DATB, %d POS, %d CTL\n",
           narrow_data, narrow_datb, spr_pos_writes, spr_ctl_writes);
    ck("with FMODE 0 the sprite fetched its data", narrow_data > 4);
    ckx("one DATA word per line, as it always was",
        narrow_data == narrow_datb, 1);
    ckx("and nothing overran the memory", overruns, 0);

    sprite_fetch(0x000C);                // FMODE 3 in the SPRITE field
    printf("       FMODE $C: %d DATA, %d DATB, %d POS, %d CTL\n",
           spr_data_writes, spr_datb_writes, spr_pos_writes,
           spr_ctl_writes);
    ck("a 64-bit sprite fetch takes four times as much data",
       spr_data_writes >= narrow_data * 7 / 2
       && spr_data_writes <= narrow_data * 9 / 2);
    ckx("both halves of the sprite widen together",
        spr_data_writes == spr_datb_writes, 1);
    // The control words are FETCHED as wide as the data (a 64-bit list
    // is POS,0,0,0,CTL,0,0,0) but SPRxPOS and SPRxCTL are 16-bit
    // registers, so each is still WRITTEN once: the padding words go
    // nowhere. tb_agnus_sprdma checks which word each one takes.
    ckx("and each control register is still written once a fetch",
        spr_ctl_writes, narrow_ctl);
    ckx("with nothing overrunning the memory", overruns, 0);

    sprite_fetch(0x0004);                // a 32-bit sprite fetch
    printf("       FMODE $4: %d DATA words\n", spr_data_writes);
    ck("a 32-bit sprite fetch takes twice as much",
       spr_data_writes >= narrow_data * 3 / 2
       && spr_data_writes <= narrow_data * 5 / 2);

    // ...and the BITPLANE field must not widen a sprite. The two fields
    // are separate, and software sets a bitplane burst without wanting
    // its sprites to change.
    sprite_fetch(0x0003);
    printf("       FMODE 3 in the bitplane bits: %d DATA words\n",
           spr_data_writes);
    ckx("the bitplane width leaves the sprites alone",
        spr_data_writes, narrow_data);

    // ---- BPAGEM: chip RAM page mode -------------------------------------------
    //
    // FMODE bit 1 -- so FMODE 2 and 3 page, and FMODE 1 (BPL32) does
    // not. (It was bit 15 here until the AGA audit: both references put
    // BPAGEM at bit 1, and bit 15 is SSCAN2.) A DRAM access is a row and then a column, and a row
    // that is already open need not be addressed again -- which is what
    // makes a wide fetch fit in the slot a narrow one used to take.
    //
    // The measurement is the pair of strobes, which cannot be faked:
    // one COLUMN strobe per word either way, and the ROW strobes are
    // what page mode saves. And the thing that must NOT change is the
    // data: page mode is a timing optimisation, so the same planes must
    // be written with it as without.
    printf("\nBPAGEM: a row already open is not addressed again\n");
    CLKS_PER_CCK = 40;

    reset_chip();
    wr(A_FMODE, 0x0001);                 // 32-bit fetches, BPAGEM clear
    set_up_display(1);
    ras_falls = 0; cas_falls = 0;
    for (int i = 0; i < 227 * 60; i++) colour();
    int ras_off = ras_falls, cas_off = cas_falls;
    int writes_off = writes;
    ck("words were fetched", cas_off > 0);
    ckx("and without it, every word addresses its row", ras_off, cas_off);

    reset_chip();
    wr(A_FMODE, 0x0002);                 // the same width, BPAGEM set
    set_up_display(1);
    ras_falls = 0; cas_falls = 0;
    for (int i = 0; i < 227 * 60; i++) colour();
    int ras_on = ras_falls, cas_on = cas_falls;
    ck("with it, fewer rows are addressed", ras_on < cas_on);
    ck("but some still are -- a row has to be opened at all",
       ras_on > 0);
    ckx("and the same planes are written: this is timing, not data",
        writes, writes_off);
    ckx("one row addressed per two-word fetch", ras_on * 2, cas_on);
    ckx("exactly as many column strobes as without page mode",
        cas_on, cas_off);

    printf("\nthe column still advances on every paged access\n");
    // Holding the row open is the saving; strobing the same COLUMN
    // twice would read the same word twice and lose half the display.
    // One plane fetching consecutive words means every column differs
    // from the one before it.
    reset_chip();
    wr(A_FMODE, 0x0003);                 // 64-bit, and BPAGEM with it
    set_up_display(1);
    ras_falls = 0; cas_falls = 0; last_col = -1; same_col = 0;
    for (int i = 0; i < 227 * 60; i++) colour();
    ck("columns were strobed", cas_falls > 0);
    ckx("and no two consecutively were the same", same_col, 0);
    // One row strobe per four-word fetch, which is the whole saving.
    ckx("one row addressed per four-word fetch", ras_falls * 4, cas_falls);

    // AND NO EXTRA COLUMN STROBES, which is the check that found a real
    // bug: the controller used to decide about paging one cycle too
    // early, in the precharge state, where the request that had just
    // been satisfied is still asserted. It paged a fifth strobe to the
    // same column of every four-word fetch. The fix was to hold the row
    // through idle and decide a cycle later -- which is also what a real
    // controller does, a row staying open until something wants another.

    printf("\nand a row boundary still forces a row address\n");
    // A DRAM row here is 1024 words, and a four-word fetch that
    // STRADDLES a boundary has to open the second row: a paged access
    // against the wrong open row reads the wrong word, silently, and
    // only when a fetch happens to straddle.
    //
    // The measurement is a comparison, because the effect is small: the
    // same display fetched from an address that straddles must cost
    // MORE row strobes than one that does not. Nothing else about the
    // two runs differs.
    reset_chip();
    wr(A_FMODE, 0x0003);
    wr(A_DIWSTRT, 0x2C81); wr(A_DIWSTOP, 0xF4C1);
    wr(A_DDFSTRT, 0x0038); wr(A_DDFSTOP, 0x00D0);
    wr(A_BPLCON0, 0x1000);               // one plane
    wr(A_BPL1PTH, 0x0000);
    wr(A_BPL1PTH + 1, 0x0400);           // word $200, mid-row: no straddle
    wr(A_DMACON, SET | DMAEN | BPLEN);
    ras_falls = 0; cas_falls = 0;
    for (int i = 0; i < 227 * 60; i++) colour();
    int ras_aligned = ras_falls, cas_aligned = cas_falls;

    reset_chip();
    wr(A_FMODE, 0x0003);
    wr(A_DIWSTRT, 0x2C81); wr(A_DIWSTOP, 0xF4C1);
    wr(A_DDFSTRT, 0x0038); wr(A_DDFSTOP, 0x00D0);
    wr(A_BPLCON0, 0x1000);
    wr(A_BPL1PTH, 0x0000);
    wr(A_BPL1PTH + 1, 0x07FC);           // word $3FE: the first fetch straddles
    wr(A_DMACON, SET | DMAEN | BPLEN);
    ras_falls = 0; cas_falls = 0;
    for (int i = 0; i < 227 * 60; i++) colour();

    ckx("the same number of words either way", cas_falls, cas_aligned);
    ck("but a straddling fetch costs an extra row strobe",
       ras_falls > ras_aligned);
    ck("more than one row was addressed", rows_seen.size() > 1);

    printf("\nthe copper gets no page mode: BPAGEM is not about it\n");
    // A copper MOVE is one word at a time, so there is no row to keep
    // open between them -- and granting it page mode anyway would be a
    // controller holding a row open across unrelated accesses. With
    // only the copper running, every fetch must address its row.
    reset_chip();
    wr(A_FMODE, 0x0003);                 // BPAGEM set, and ignored here
    wr(A_COP1LCH, 0x0000);
    wr(A_COP1LCL, 0x1000);
    wr(A_COPJMP1, 0x0000);
    wr(A_DMACON, SET | DMAEN | COPEN);
    ras_falls = 0; cas_falls = 0;
    for (int i = 0; i < 227 * 20; i++) colour();
    ck("the copper fetched", cas_falls > 0);
    ckx("and every fetch addressed its row", ras_falls, cas_falls);

    printf("\nand a one-word fetch has nothing to save; bit 15 is not page mode\n");
    // With FMODE 0 each fetch is a single word, so there is no second
    // word in the same slot to page to -- and the row does not survive
    // to the NEXT bitplane slot either, because refresh and the CPU
    // take slots in between and neither may page, so each closes the
    // row on its way through. Page mode is therefore a within-fetch
    // saving, which is exactly what makes a 64-bit fetch affordable
    // and is all it claims to be.
    reset_chip();
    wr(A_FMODE, 0x8000);                 // bit 15 is SSCAN2: no page mode
    set_up_display(1);
    ras_falls = 0; cas_falls = 0;
    for (int i = 0; i < 227 * 60; i++) colour();
    ck("words were fetched", cas_falls > 0);
    ckx("and every one addressed its row", ras_falls, cas_falls);

    CLKS_PER_CCK = 8;

    // ---- the ECS features are still there ------------------------------------
    //
    // AGA took nothing away: the programmable beam and DIWHIGH are
    // inherited. One check each, since agnus_ecs tests them properly.
    printf("\nAGA took nothing away\n");
    reset_chip();
    wr(0x1C0 >> 1, 39);                  // HTOTAL
    wr(0x1DC >> 1, 0x0080 | 0x0020);     // BEAMCON0: VARBEAMEN | PAL
    // line_start is a pulse on a colour clock and is gone by the time
    // colour() returns, so it is counted inside the clock.
    line_starts = 0;
    colour(400);
    printf("       %d line starts in 400 colour clocks\n", line_starts);
    ck("the programmable beam still works -- 40-clock lines",
       line_starts >= 8);

    ckx("and no DMA slot outran the memory", overruns, 0);

    // ---- BSCAN2: one modulo per LINE, not per plane ---------------------------
    //
    // Normally the odd-numbered planes take BPL1MOD and the
    // even-numbered ones BPL2MOD. BSCAN2 (FMODE bit 14) changes the
    // question from "which plane?" to "which line?": every plane takes
    // BPL1MOD on one line and BPL2MOD on the next, which is what a
    // scan-doubled display needs -- two interleaved fields in one
    // bitmap, where consecutive displayed lines are far apart in
    // memory.
    //
    // Checked by giving the two modulos very different values and
    // watching where each plane's fetches land: without BSCAN2 the two
    // planes diverge from each other, and with it they move together.
    printf("\nBSCAN2: the modulo alternates by line, not by plane\n");
    CLKS_PER_CCK = 8;
    for (int pass = 0; pass < 2; pass++) {
        reset_chip();
        wr(A_FMODE, (uint16_t)(pass ? 0x4000 : 0x0000));
        wr(A_DIWSTRT, 0x2C81); wr(A_DIWSTOP, 0xF4C1);
        wr(A_DDFSTRT, 0x0038); wr(A_DDFSTOP, 0x00D0);
        wr(A_BPLCON0, 0x2000);           // two planes: one of each parity
        wr(0x108 >> 1, 0x0000);          // BPL1MOD: no extra step
        wr(0x10A >> 1, 0x0400);          // BPL2MOD: a row at a time
        wr(A_BPL1PTH, 0x0002); wr(A_BPL1PTH + 1, 0x0000);
        wr(A_BPL1PTH + 2, 0x0002); wr(A_BPL1PTH + 3, 0x0000);
        wr(A_DMACON, SET | DMAEN | BPLEN);
        for (int i = 0; i < 227 * 60; i++) colour();
        std::set<int> r0, r1;
        for (auto &pr : row_of_plane) {
            if (pr.first < 0) continue;
            if (pr.second == 0) r0.insert(pr.first);
            if (pr.second == 1) r1.insert(pr.first);
        }
        printf("       %s BSCAN2: plane 1 used %zu rows, plane 2 used %zu\n",
               pass ? "with   " : "without", r0.size(), r1.size());
        if (!pass)
            ck("without BSCAN2 the two planes take different modulos",
               r1.size() > r0.size());
        else
            ck("with BSCAN2 both planes take the same modulo each line",
               r0.size() == r1.size());
    }

    // ---- and the overrun report works ----------------------------------------
    //
    // Checked by provoking one. A colour clock every master clock is
    // faster than the memory can answer, which cannot happen on
    // hardware -- a slot is 280 ns -- and loses a fetch when it does.
    // A report that is hardwired to zero would make the check above
    // meaningless, which is the point of this one.
    printf("\nthe overrun report\n");
    reset_chip();
    wr(A_DIWSTRT, 0x2C81); wr(A_DIWSTOP, 0xF4C1);
    wr(A_DDFSTRT, 0x0038); wr(A_DDFSTOP, 0x00D0);
    /*
     * SIX PLANES, because the provocation has to ask for slots as
     * fast as this loop can grant them: the allocator gives a display
     * one slot per plane per word period, so a ONE-plane screen asks
     * for a slot every eight colour clocks and the memory keeps up
     * even at this absurd rate.
     */
    wr(A_BPLCON0, 0x6000);
    wr(A_BPL1PTH, 0x0000); wr(A_BPL1PTH + 1, 0x1000);
    wr(A_DMACON, SET | DMAEN | BPLEN);
    overruns = 0;
    // One colour clock per master clock: grants faster than the memory.
    for (int i = 0; i < 227 * 60; i++) clk1(true);
    printf("       %d overruns reported\n", overruns);
    ck("a colour clock faster than the memory is reported", overruns > 0);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
