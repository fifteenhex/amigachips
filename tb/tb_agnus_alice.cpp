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
//   * FMODE, which is STORED AND NOT ACTED ON -- see
//     doc/agnus_alice.md. Tested as such, deliberately: a register that
//     reads back is what software checks, and the gap is recorded
//     rather than disguised.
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

enum { A_VPOSR = 0x004 >> 1, A_DMACON = 0x096 >> 1, A_BPLCON0 = 0x100 >> 1,
       A_DIWSTRT = 0x08E >> 1, A_DIWSTOP = 0x090 >> 1,
       A_DDFSTRT = 0x092 >> 1, A_DDFSTOP = 0x094 >> 1,
       A_BPL1PTH = 0x0E0 >> 1, A_FMODE = 0x1FC >> 1 };

static const uint16_t SET = 0x8000, DMAEN = 0x0200, BPLEN = 0x0100;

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
static int line_no;

static void clk1(bool cck) {
    top->cck = cck; top->eval();
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
    if (top->mem_overrun) overruns++;
    if (prev_ras && !top->ras_n) {
        if (first_row < 0) first_row = top->dram_addr;
        rows_seen.insert(top->dram_addr);
        row_queue.push_back(top->dram_addr);
    }
    prev_ras = top->ras_n;
    if (top->line_start) { line_starts++; line_no++; }
    if (top->rga_we) {
        int a = top->rga_addr;
        if (a >= (0x110 >> 1) && a <= (0x11E >> 1)) {
            planes_written.insert(a - (0x110 >> 1));
            write_order.push_back(a - (0x110 >> 1));
            int row = -1;
            if (!row_queue.empty()) { row = row_queue.front(); row_queue.pop_front(); }
            row_of_plane.push_back({row, a - (0x110 >> 1)});
            line_of_fetch.push_back(line_no);
            last_write_addr = a;
            writes++;
        }
    }
    top->cck = 0; top->eval();
}
// A COLOUR CLOCK IS EIGHT MASTER CLOCKS: Alice has a DRAM controller
// under it and a memory cycle takes several clocks, so a slot has to be
// long enough to contain one. See tb_agnus_fat.cpp.
static const int CLKS_PER_CCK = 8;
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
    top->rst = 1; top->cpu_we = 0; top->cpu_addr = 0; top->cpu_din = 0;
    top->cck = 0; top->ntsc = 0; top->lace = 0;
    top->dsk_req = 0; top->aud_req = 0; top->aud_reload = 0;
    top->spr_req = 0; top->cpu_req = 0; top->mem_din = 0;
    planes_written.clear(); write_order.clear(); rows_seen.clear();
    row_of_plane.clear(); line_of_fetch.clear(); row_queue.clear(); line_no = 0;
    last_write_addr = -1; writes = 0; overruns = 0; line_starts = 0;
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
        // line starts a fresh one. What must hold is that the FIRST
        // write is plane 8, and that each write after it is the next
        // plane down or else plane 8 again. A core that counted upwards
        // and wrapped produces a descending run too -- just starting in
        // the wrong place -- so both halves are needed.
        bool strict = write_order.size() >= 16 && write_order[0] == 7;
        for (size_t i = 1; i < write_order.size() && strict; i++)
            strict = (write_order[i] == write_order[i - 1] - 1)
                  || (write_order[i] == 7);
        printf("       the first eight writes went to planes");
        for (size_t i = 0; i < 8 && i < write_order.size(); i++)
            printf(" %d", write_order[i] + 1);
        printf("\n");
        ck("every pass writes the planes 8 down to 1, so BPL1DAT is last",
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
    for (int p = 0; p < 8; p++) {
        wr(A_BPL1PTH + 2 * p, 0x0000);
        wr(A_BPL1PTH + 2 * p + 1, (uint16_t)(0x4000 * p + 0x1000));
    }
    wr(A_DMACON, SET | DMAEN | BPLEN);
    for (int i = 0; i < 227 * 60; i++) colour();
    {
        std::vector<int> r0, r7;
        for (auto &pr : row_of_plane) {
            if (pr.second == 0) r0.push_back(pr.first);
            if (pr.second == 7) r7.push_back(pr.first);
        }
        ck("both planes were fetched many times",
           r0.size() > 4 && r7.size() > 4);

        // The modulo here is $800 bytes, which is $400 words, which is
        // exactly one DRAM row -- so a plane whose modulo is applied
        // starts each line one row further on, and a plane whose modulo
        // is skipped starts every line in the same row (its pointer
        // only moves by the handful of words it fetched).
        for (int pl : {0, 7}) {
            std::vector<int> firsts;
            int prev_line = -1;
            for (size_t i = 0; i < row_of_plane.size(); i++) {
                if (row_of_plane[i].second != pl) continue;
                if (line_of_fetch[i] == prev_line) continue;
                prev_line = line_of_fetch[i];
                firsts.push_back(row_of_plane[i].first);
            }
            printf("       plane %d starts lines in rows", pl + 1);
            for (size_t i = 0; i < firsts.size() && i < 6; i++)
                printf(" %d", firsts[i]);
            printf("\n");
            // The first line is skipped: the pointer was written by
            // hand and the first fetch of the frame is the only one
            // whose row was not produced by the modulo.
            bool steps = firsts.size() >= 5;
            for (size_t i = 2; i < firsts.size() && steps; i++)
                steps = (firsts[i] == firsts[i - 1] + 1);
            char msg[80];
            snprintf(msg, sizeof msg,
                     "plane %d's pointer gains a row -- its modulo -- every line",
                     pl + 1);
            ck(msg, steps);
        }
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
    // A RECORDED GAP, tested as one. FMODE is the wide fetch and the
    // wide fetch needs a 32-bit chip RAM bus, which this core does not
    // have; so the register is stored and read back and the machine
    // behaves as though it were zero. Software's first act is to read
    // it, so that much must work.
    printf("\nFMODE: stored, read back, and not acted on\n");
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

    // With FMODE set, the fetch is unchanged -- which is the gap, said
    // out loud. One word per plane per pass, as in FMODE 0.
    reset_chip();
    set_up_display(2);
    for (int i = 0; i < 227 * 60; i++) colour();
    int writes_fmode0 = writes;
    reset_chip();
    wr(A_FMODE, 0x0003);                 // ask for 64-bit fetches
    set_up_display(2);
    for (int i = 0; i < 227 * 60; i++) colour();
    ckx("a 64-bit FMODE fetches the same as FMODE 0 here -- the gap",
        writes, writes_fmode0);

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
    wr(A_BPLCON0, 0x1000);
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
