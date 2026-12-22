// tb_agnus_alice_wide.cpp - Alice with WIDE_MEM: a wide fetch in one slot.
//
//     make check-agnus_alice_wide        (agnus_alice, -GWIDE_MEM=1)
//
// On a 16-bit DRAM bus a 64-bit FMODE fetch is four memory cycles, and
// they do not fit the eight master clocks of a colour clock: the next
// grant arrives while the memory is still answering (mem_overrun) and a
// word is lost or given to the wrong client. tb_agnus_alice.cpp records
// that and gives its FMODE tests a longer slot. WIDE_MEM is the way out
// for a memory that can hand over a whole 64-bit block at once (block RAM
// on an FPGA): the first word is an ordinary cycle, the rest of the fetch
// comes from the block, one word a clock.
//
// The memory model here is the one an FPGA board puts under Alice: /RAS
// falling latches the row, the store is addressed every clock with {row,
// the address pins} and answers a clock later, both the word and the
// 64-bit block it is in. Every word is different (a function of its
// address), so a word from the wrong place cannot pass.
//
// What is checked, at EIGHT clocks a colour clock, the real slot:
//
//   * no slot overruns, at every fetch width;
//   * each plane's BPLxDAT writes are the memory's words at that plane's
//     pointer, in order, with none missing or repeated;
//   * the writes come in runs of the fetch width (1, 2, 4);
//   * the same with BPAGEM set, and with eight planes.
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

#include <map>
#include "Vagnus_alice.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>
#include <vector>

static Vagnus_alice *top;
static int fails;

enum { A_DMACON = 0x096 >> 1, A_BPLCON0 = 0x100 >> 1,
       A_DIWSTRT = 0x08E >> 1, A_DIWSTOP = 0x090 >> 1,
       A_DDFSTRT = 0x092 >> 1, A_DDFSTOP = 0x094 >> 1,
       A_BPL1PTH = 0x0E0 >> 1, A_FMODE = 0x1FC >> 1 };
static const uint16_t SET = 0x8000, DMAEN = 0x0200, BPLEN = 0x0100;

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}

// ---- the memory -------------------------------------------------------
static const int WORDS = 1 << 20;
static std::vector<uint16_t> mem(WORDS);
static uint16_t pat(uint32_t w) { return (uint16_t)(w * 0x9E37u + (w >> 7) + 0x1234u); }
static int ras_q = 1, cas_q = 1, row_q = 0;
static uint32_t pend = 0;                // the word addressed last clock

// ---- what Alice wrote ---------------------------------------------------
static std::vector<uint16_t> pdata[8];
static std::vector<int> order, order_line;
static std::vector<uint16_t> spr_data, spr_datb;
static int overruns, line_no;

static void clk1(bool cck) {
    top->cck = cck; top->eval();
    top->clk = 0; top->eval();
    // An overrun is what the flops see at the edge: sampled BEFORE it. After
    // the edge, with cck still high, the allocator's new grant and the
    // registers it has just loaded are both visible, which reads as an
    // overrun on every grant and is the measurement's, not the chip's.
    if (top->mem_overrun) overruns++;
    top->clk = 1; top->eval();
    // the store answers what was addressed in the clock before
    top->mem_din = mem[pend];
    uint64_t blk = 0;
    for (int i = 0; i < 4; i++) blk = (blk << 16) | mem[(pend & ~3u) + i];
    top->mem_din_w = blk;
    // and is addressed now
    bool fall = ras_q && !top->ras_n;
    if (fall) row_q = top->dram_addr;
    uint32_t w = ((uint32_t)(fall ? top->dram_addr : row_q) << 10) | top->dram_addr;
    if (cas_q && !top->cas_n && !top->dram_we_n) mem[w] = top->mem_dout;
    pend = w;
    ras_q = top->ras_n; cas_q = top->cas_n;
    top->eval();

    if (top->line_start) line_no++;
    if (top->rga_we && top->rga_addr >= (0x110 >> 1) && top->rga_addr <= (0x11E >> 1)) {
        int p = top->rga_addr - (0x110 >> 1);
        pdata[p].push_back(top->rga_data);
        order.push_back(p);
        order_line.push_back(line_no);
    }
    if (top->rga_we && top->rga_addr == (0x144 >> 1)) spr_data.push_back(top->rga_data);
    if (top->rga_we && top->rga_addr == (0x146 >> 1)) spr_datb.push_back(top->rga_data);
    top->cck = 0; top->eval();
}
static void colour(int n = 1) {
    for (int i = 0; i < n; i++) {
        clk1(true);
        for (int j = 1; j < 8; j++) clk1(false);
    }
}
static void wr(int a, uint16_t v) {
    top->cpu_addr = a; top->cpu_we = 1; top->cpu_din = v;
    clk1(false);
    top->cpu_we = 0; top->cpu_addr = 0; top->cpu_din = 0; top->eval();
}

static void reset_chip() {
    top->ersy = 0; top->hsy_n = 1; top->vsy_n = 1;
    top->rst = 1; top->cpu_we = 0; top->cpu_addr = 0; top->cpu_din = 0;
    top->cck = 0; top->ntsc = 0; top->lace = 0; top->lpen = 0; top->lp_n = 1;
    top->dsk_req = 0; top->aud_req = 0; top->aud_reload = 0; top->cpu_req = 0;
    for (int p = 0; p < 8; p++) pdata[p].clear();
    order.clear(); order_line.clear(); spr_data.clear(); spr_datb.clear();
    overruns = 0; line_no = 0; ras_q = 1; cas_q = 1; pend = 0;
    clk1(false); clk1(false);
    top->rst = 0; clk1(false);
}

// A lores display of `bpu` planes, plane p at byte address 0x10000 +
// 0x4000 p (aligned for every width), FMODE as given.
static const uint32_t PLANE0 = 0x10000, PLANE_STEP = 0x4000;
static void run_display(int bpu, uint16_t fmode, int lines, bool hires = false,
                        uint16_t ddfstrt = 0x0038, uint16_t ddfstop = 0x00D0,
                        uint16_t con0_extra = 0) {
    reset_chip();
    wr(A_FMODE, fmode);
    wr(A_DIWSTRT, 0x2C81);
    wr(A_DIWSTOP, 0xF4C1);
    wr(A_DDFSTRT, ddfstrt);
    wr(A_DDFSTOP, ddfstop);
    wr(A_BPLCON0, (uint16_t)(((bpu & 7) << 12) | ((bpu >> 3) << 4) | (hires ? 0x8000 : 0) |
                             con0_extra));
    for (int p = 0; p < 8; p++) {
        uint32_t a = PLANE0 + PLANE_STEP * p;
        wr(A_BPL1PTH + 2 * p, (uint16_t)(a >> 16));
        wr(A_BPL1PTH + 2 * p + 1, (uint16_t)a);
    }
    wr(A_DMACON, SET | DMAEN | BPLEN);
    colour(227 * lines);
}

// Every word each plane was given is the memory's word at its pointer,
// in order; at least `min_words` of them.
static bool planes_right(int bpu, size_t min_words, char *why) {
    for (int p = 0; p < bpu; p++) {
        if (pdata[p].size() < min_words) {
            sprintf(why, "plane %d got %zu words", p, pdata[p].size());
            return false;
        }
        uint32_t w0 = (PLANE0 + PLANE_STEP * p) >> 1;
        for (size_t k = 0; k < pdata[p].size(); k++)
            if (pdata[p][k] != mem[w0 + k]) {
                sprintf(why, "plane %d word %zu: %04x, memory has %04x",
                        p, k, pdata[p][k], mem[w0 + k]);
                return false;
            }
    }
    return true;
}

// Runs of consecutive writes to one plane, within a line.
static bool runs_are(int want) {
    int len = 1, bad = 0;
    for (size_t i = 1; i < order.size(); i++) {
        if (order[i] == order[i - 1] && order_line[i] == order_line[i - 1]) { len++; continue; }
        if (len != want) bad++;
        len = 1;
    }
    return bad == 0 && order.size() > 0;
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vagnus_alice;
    for (int w = 0; w < WORDS; w++) mem[w] = pat((uint32_t)w);
    char why[160];

    // The last two are the screens tb_agnus_alice.cpp takes from real
    // ROMs: an AGA Workbench, and a CD32's eight hires planes, whose
    // fetches fill CONSECUTIVE colour clocks -- four words in every slot,
    // with no slack at all.
    struct { const char *name; int bpu; uint16_t fmode; int run; bool hires;
             uint16_t ds, de; } cases[] = {
        { "FMODE 0, four planes",            4, 0x0000, 1, false, 0x38, 0xD0 },
        { "FMODE 1 (32 bits), four planes",  4, 0x0001, 2, false, 0x38, 0xD0 },
        { "FMODE 3 (64 bits), four planes",  4, 0x0003, 4, false, 0x38, 0xD0 },
        { "FMODE 3 with BPAGEM",             4, 0x8003, 4, false, 0x38, 0xD0 },
        { "FMODE 3, eight planes",           8, 0x0003, 4, false, 0x38, 0xD0 },
        { "an AGA Workbench: hires, two planes, FMODE 3, $38..$D8",
                                             2, 0x0003, 4, true,  0x38, 0xD8 },
        { "a CD32 screen: hires, eight planes, FMODE 3, $28..$D8",
                                             8, 0x0003, 4, true,  0x28, 0xD8 },
    };
    for (auto &c : cases) {
        printf("%s\n", c.name);
        run_display(c.bpu, c.fmode, 60, c.hires, c.ds, c.de);
        char msg[200];
        snprintf(msg, sizeof msg, "no slot overruns (%d)", overruns);
        ck(msg, overruns == 0);
        why[0] = 0;
        bool ok = planes_right(c.bpu, 40, why);
        snprintf(msg, sizeof msg, "every plane gets the memory's words, in order%s%s",
                 ok ? "" : ": ", why);
        ck(msg, ok);
        snprintf(msg, sizeof msg, "the writes come in runs of %d", c.run);
        ck(msg, runs_are(c.run));
    }

    // ---- a DDFSTOP inside a wide unit --------------------------------------
    // The last unit is the first one starting at or after DDFSTOP. Galaga
    // AGA's game screen: lores, FMODE 3, $38..$C8, six interleaved 40-byte
    // planes and a modulo of 192 -- 48 bytes, 24 words, a plane a line.
    // And FMODE 1 with DDFSTOP half way into a 16-colour-clock unit.
    // The last is the hard limit: hires, FMODE 1, DDFSTOP past $D8 -- the
    // last unit is the one starting ON $D8, 21 of them, 42 words (the
    // 16-bit hires extra group does not apply to a wide fetch). FMODE 1
    // because its eight-clock unit can start at $E0, still on the line --
    // and EIGHT planes, counting plane 8, because a unit's planes have
    // fixed slots: planes 8, 4 and 6 are the first three, $E0 to $E2,
    // and a line that ends at $E2 has no slot in that unit for planes 1
    // or 2 at all, so with two planes a twenty-second unit fetches
    // nothing and could not be seen.
    // DDFSTOP $E0 and not further: a DDFSTOP no line reaches leaves the
    // DDF flip-flop set across the line end, and a real A4000 then starts
    // every line's fetch at the hard start $18 (acct
    // readings/a4000-ntsc-lisa-tf4060-linux-ddfprobe-20261222.log: hires
    // $38..$E8 is 50 words, $18..$D8). That is the last case: 25 units.
    struct { const char *name; uint16_t fmode, de; int bpu; size_t want; bool hires; int plane; } ends[] = {
        { "FMODE 3, $38..$C8 (Galaga AGA)", 0x0003, 0xC8, 6, 24, false, 0 },
        { "FMODE 1, $38..$C0",              0x0001, 0xC0, 4, 20, false, 0 },
        { "FMODE 3, $38..$B8 (on a unit)",  0x0003, 0xB8, 4, 20, false, 0 },
        { "hires FMODE 1, $38..$E0 (the hard limit), plane 8", 0x0001, 0xE0, 8, 42, true, 7 },
        { "hires FMODE 1, $38..$F0 (never reached: from $18), plane 8", 0x0001, 0xF0, 8, 50, true, 7 },
    };
    for (auto &e : ends) {
        printf("a DDFSTOP inside a wide unit: %s\n", e.name);
        run_display(e.bpu, e.fmode, 60, e.hires, 0x38, e.de);
        std::map<int, size_t> per;          // plane 0's words, per line
        for (size_t i = 0; i < order.size(); i++)
            if (order[i] == e.plane) per[order_line[i]]++;
        size_t n = 0, lines = 0;
        for (auto &kv : per) if (kv.second) { n = kv.second; lines++; }
        bool same = true;
        for (auto &kv : per) if (kv.second != n) same = false;
        char msg[200];
        snprintf(msg, sizeof msg, "%zu words a plane a line (%zu on %zu lines)",
                 e.want, n, lines);
        ck(msg, lines > 10 && same && n == e.want);
        ck("with no slot overruns", overruns == 0);
    }

    // ---- super-hires --------------------------------------------------------
    // A word period of two colour clocks and a fetch unit of eight, so a
    // 16-bit super-hires line is (DDFSTOP - DDFSTRT) / 2 + 4 words a plane:
    // the ECS standard, $3C to $D4, is the 80 a 1280-pixel line needs.
    {
        printf("super-hires, two planes, FMODE 0, $3C..$D4\n");
        run_display(2, 0x0000, 60, false, 0x3C, 0xD4, 0x0040);
        std::map<int, size_t> per;
        for (size_t i = 0; i < order.size(); i++)
            if (order[i] == 0) per[order_line[i]]++;
        size_t n = 0, lines = 0;
        for (auto &kv : per) if (kv.second) { n = kv.second; lines++; }
        bool same = true;
        for (auto &kv : per) if (kv.second != n) same = false;
        char msg[200];
        snprintf(msg, sizeof msg, "80 words a plane a line (%zu on %zu lines)", n, lines);
        ck(msg, lines > 10 && same && n == 80);
        ck("with no slot overruns", overruns == 0);
    }
    // ...and a 32-bit one: a fetch every four clocks, the fetch unit still
    // eight, so $38..$C8 is 38 fetches of two words. THIS CORE'S RULE,
    // not a document's: the fetch unit WinUAE gives and the units the
    // 16-bit count confirms. A real machine's DDFSTOP behaviour in this
    // mode would settle it.
    {
        printf("super-hires, two planes, FMODE 1, $38..$C8\n");
        run_display(2, 0x0001, 60, false, 0x38, 0xC8, 0x0040);
        std::map<int, size_t> per;
        for (size_t i = 0; i < order.size(); i++)
            if (order[i] == 0) per[order_line[i]]++;
        size_t n = 0, lines = 0;
        for (auto &kv : per) if (kv.second) { n = kv.second; lines++; }
        char msg[200];
        snprintf(msg, sizeof msg, "76 words a plane a line (%zu on %zu lines)", n, lines);
        ck(msg, lines > 10 && n == 76);
        ck("with no slot overruns", overruns == 0);
    }

    // ---- the wide SPRITE fetch (FMODE 3..2) --------------------------------
    // The sprite's words go to one register four at a time. Its list
    // starts half way into a 64-bit block (below), so every fetch crosses
    // one, and the check is that the words are still the right ones: every
    // run of four is four CONSECUTIVE words of memory.
    printf("the wide sprite fetch, FMODE $C\n");
    // The list starts at word 2, half way into a 64-bit block, so every
    // four-word fetch crosses a block boundary and the burst has to stop
    // at the boundary and carry on in a new access. (A real list is
    // aligned: the control words are fetched as wide as the data, so an
    // aligned list stays aligned and no fetch would cross.) POS is word
    // 2 and CTL word 6.
    for (int w = 0; w < 8; w++) mem[w] = 0x2802;
    reset_chip();
    wr(0x122 >> 1, 0x0004);                    // SPR0PTL: byte 4
    wr(A_FMODE, 0x000C);
    wr(A_BPLCON0, 0x0000);
    wr(A_DMACON, SET | DMAEN | 0x0020);        // SPREN only
    colour(227 * 120);
    {
        char msg[200];
        printf("       %d overruns (the unaligned sprite pointer)\n", overruns);
        snprintf(msg, sizeof msg, "the sprite fetched data in fours (%zu DATA, %zu DATB words)",
                 spr_data.size(), spr_datb.size());
        ck(msg, spr_data.size() >= 8 && spr_data.size() % 4 == 0 &&
                spr_datb.size() == spr_data.size());
        bool ok = true;
        for (auto *v : { &spr_data, &spr_datb })
            for (size_t i = 4; ok && i + 3 < v->size(); i += 4) {
                bool found = false;
                for (uint32_t w = 8; w < 65536 && !found; w++)
                    found = mem[w] == (*v)[i] && mem[w + 1] == (*v)[i + 1] &&
                            mem[w + 2] == (*v)[i + 2] && mem[w + 3] == (*v)[i + 3];
                ok = found;
            }
        ck("each four is four consecutive words of memory, in order", ok);
    }

    // ---- CPU WRITES OFFERED DURING A WIDE FETCH'S WRITES WAIT THEIR TURN ----
    //
    // An FMODE 3 fetch writes its four words to BPL1DAT on four clocks in
    // a row, so a host offering a register write every clock meets all
    // four. None of its writes may be lost and none may overtake another:
    // six DMACON writes from the clock the run starts, the fourth clearing
    // what the first set.
    printf("\nCPU writes offered during a wide fetch's writes wait their turn\n");
    {
        int tried = 0, wrong = 0;
        for (int skip = 0; skip < 4; skip++) {
            run_display(1, 0x0003, 50);
            int ph = 0, runs = 0;
            auto tick = [&]() { clk1(ph == 0); ph = (ph + 1) & 7; };
            // to the start of a run of BPL1DAT writes, skipping `skip` runs
            for (int guard = 0; guard < 227 * 8 * 4; guard++) {
                tick();
                if (top->rga_we && top->rga_addr == (0x110 >> 1)) {
                    if (runs++ == skip) break;
                    while (top->rga_we) tick();
                }
            }
            static const uint16_t seq[6] = { SET | 0x01, SET | 0x02, SET | 0x04,
                                             0x0001, SET | 0x08, SET | 0x10 };
            int met = 0;
            for (int i = 0; i < 6; i++) {
                if (top->rga_we) met++;
                top->cpu_addr = A_DMACON; top->cpu_we = 1; top->cpu_din = seq[i];
                tick();
            }
            top->cpu_we = 0; top->cpu_addr = 0; top->cpu_din = 0; top->eval();
            for (int i = 0; i < 16; i++) tick();
            for (int g = 0; top->rga_we && g < 16; g++) tick();
            top->cpu_addr = 0x002 >> 1; top->eval();
            uint16_t got = top->dout;
            top->cpu_addr = 0; top->eval();
            tried++;
            if (met < 3 || (got & 0x001F) != 0x001E) {
                if (!wrong) printf("       run %d: %d of the writes met a DMA write; DMACONR %04x\n",
                                   skip, met, got);
                wrong++;
            }
        }
        ck("six writes into four-word runs: none lost, none out of order", tried == 4 && wrong == 0);
    }

    printf(fails ? "FAILED: %d\n" : "passed: 0 failure(s)\n", fails);
    delete top;
    return fails ? 1 : 0;
}
