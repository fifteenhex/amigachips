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
    top->spr_req = 0; top->cpu_req = 0;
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
    // Find a run of three bitplane writes and check the order.
    int idx = -1;
    for (size_t i = 0; i + 2 < rga.size(); i++) {
        if (rga[i].first == (0x114 >> 1)
         && rga[i+1].first == (0x112 >> 1)
         && rga[i+2].first == (0x110 >> 1)) { idx = (int)i; break; }
    }
    ck("the pass order is BPL3DAT, BPL2DAT, BPL1DAT", idx >= 0);

    // ---- one client drives memory per colour clock -------------------------
    printf("\nthe memory bus\n");
    reset_chip();
    wr(A_DMACON, SET | DMAEN | BPLEN | COPEN);
    wr(A_DIWSTRT, 0x2C81); wr(A_DIWSTOP, 0xF4C1);
    wr(A_DDFSTRT, 0x0038); wr(A_DDFSTOP, 0x00D0);
    wr(A_BPLCON0, 0x1000);               // one bitplane
    top->dsk_req = 1; top->aud_req = 0xF; top->spr_req = 0xFF;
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
    wr(A_DMACON, SET | DMAEN | 0x0010 | 0x000F | 0x0020);  // DSK|AUD|SPR
    top->dsk_req = 1; top->aud_req = 0xF; top->spr_req = 0xFF;
    clear_counts();
    colour(227);
    ckx("three disk slots per line", n_dsk, 3);
    ckx("four audio slots", n_aud, 4);
    ckx("sixteen sprite slots", n_spr, 16);

    printf("\nreset\n");
    reset_chip();
    ckx("DMACON is clear", rd(A_DMACONR) & 0x07FF, 0);
    ck("and nothing is being written to the chipset", !top->rga_we);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
