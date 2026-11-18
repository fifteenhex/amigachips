// tb_paula_precomp.cpp - MFM write precompensation.
//
//     make check-paula_precomp
//
// What is measured is WHERE IN THE CELL the pulse lands, counted in
// core clocks from the cell boundary, for each of the four amounts and
// each of the four neighbour patterns. That is the whole of the
// behaviour: a precompensator that produced the right pulses in the
// wrong places would pass any test that only counted them.
//
// The case that matters most is the one where nothing should happen.
// A transition with close neighbours on BOTH sides, or on neither, is
// already where it belongs -- the two pulls cancel -- and most of a
// track looks like that. A core that shifted it anyway would make the
// common case worse while fixing the rare one, which is the kind of
// bug that shows up as "disks written on this drive read badly
// everywhere".
//
// SPDX-License-Identifier: GPL-2.0-only
// Copyright (C) 2026 amigachips contributors

#include "Vpaula_precomp.h"
#include "verilated.h"
#include <cstdio>
#include <vector>

static Vpaula_precomp *top;
static int fails;

enum { NOMINAL = 8, CELL = 28, S1 = 1, S2 = 2, S3 = 4 };

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckx(const char *w, long got, long want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %ld want %ld\n", w, got, want); fails++; }
}

static void tick() {
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
}

// Feed a sequence of cells and report, for each cell, the core-clock
// offset within the cell at which a pulse appeared -- or -1.
//
// The window needs one cell of look-ahead, so a pulse belonging to
// cell n comes out while cell n+1 is being fed. The offsets are
// recorded against the cell being WRITTEN, which is what the caller
// cares about.
static std::vector<int> run_cells(const std::vector<int> &bits, int precomp) {
    top->precomp = precomp;
    top->writing = 1;
    std::vector<int> where;

    for (size_t i = 0; i < bits.size(); i++) {
        top->cell_en = 1; top->bit_in = bits[i]; top->eval();
        tick();
        top->cell_en = 0; top->eval();
        int found = -1;
        // The pulse for the cell now current appears somewhere in this
        // cell's worth of clocks. Offset 0 is the cell_en tick itself.
        for (int p = 1; p < CELL; p++) {
            if (top->wr_data && found < 0) found = p;
            tick();
        }
        if (top->wr_data && found < 0) found = CELL;
        where.push_back(found);
    }
    return where;
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vpaula_precomp;

    top->clk = 0; top->rst = 1;
    top->cell_en = 0; top->bit_in = 0; top->precomp = 0; top->writing = 0;
    tick(); tick();
    top->rst = 0; top->eval();

    // THE NOMINAL POSITION IS MEASURED, NOT ASSUMED. Where in the cell
    // an uncompensated pulse lands depends on the core's pipeline as
    // well as on NOMINAL, and the pipeline is not the behaviour under
    // test -- what matters physically is the DISPLACEMENT between a
    // compensated pulse and an uncompensated one. So one isolated
    // transition sets the reference and everything below is measured
    // against it.
    printf("\nwith no compensation, every pulse is in the same place\n");
    int nom = -1;
    {
        auto w = run_cells({0,1,0,1,0,1,0,0}, 0);
        int pulses = 0, offnom = 0;
        for (int p : w) if (p >= 0) {
            if (nom < 0) nom = p;
            pulses++;
            if (p != nom) offnom++;
        }
        ck("pulses came out", pulses >= 3);
        ckx("all at the same offset", offnom, 0);
        ck("and that offset is inside the cell", nom > 0 && nom < CELL);
    }

    printf("\nand with ADKCON 00 an adjacent PAIR is not shifted either\n");
    // The pattern above has no close neighbours, so it cannot tell a
    // zero amount from a non-zero one. This one can: two adjacent
    // transitions are exactly what compensation acts on, so with it
    // switched off they must both still be at the nominal place.
    {
        auto w = run_cells({0,0,1,1,0,0,0,0}, 0);
        int first = -1, second = -1;
        for (size_t i = 1; i < w.size(); i++)
            if (w[i-1] >= 0 && w[i] >= 0) { first = w[i-1]; second = w[i]; break; }
        ckx("the first of the pair is unmoved", first, nom);
        ckx("and so is the second", second, nom);
    }

    printf("\na close neighbour AFTER a transition writes it EARLY\n");
    // Two adjacent cells: the first has a neighbour after and none
    // before, so it goes early; the second has one before and none
    // after, so it goes late. One pattern, both rules.
    for (int code = 1; code <= 3; code++) {
        int amt = (code == 1) ? S1 : (code == 2) ? S2 : S3;
        auto w = run_cells({0,0,1,1,0,0,0,0}, code);
        // Find the two consecutive pulses.
        int first = -1, second = -1;
        for (size_t i = 1; i < w.size(); i++)
            if (w[i-1] >= 0 && w[i] >= 0) { first = w[i-1]; second = w[i]; break; }
        char msg[96];
        snprintf(msg, sizeof msg,
                 "ADKCON %d: the first of a pair is %d clocks early", code, amt);
        ckx(msg, first, nom - amt);
        snprintf(msg, sizeof msg,
                 "ADKCON %d: and the second is %d clocks late", code, amt);
        ckx(msg, second, nom + amt);
    }

    printf("\nneighbours on BOTH sides cancel: no shift\n");
    // 1 1 1: the middle transition is pulled both ways equally.
    {
        auto w = run_cells({0,0,1,1,1,0,0,0}, 3);
        // Three consecutive pulses; the middle one must be nominal.
        int idx = -1;
        for (size_t i = 2; i < w.size(); i++)
            if (w[i-2] >= 0 && w[i-1] >= 0 && w[i] >= 0) { idx = (int)i - 1; break; }
        ck("three in a row were found", idx > 0);
        if (idx > 0) {
            ckx("the middle one is not shifted", w[idx], nom);
            ckx("the first is early", w[idx-1], nom - S3);
            ckx("the last is late", w[idx+1], nom + S3);
        }
    }

    printf("\nand neither neighbour is the same: no shift\n");
    {
        auto w = run_cells({0,0,0,1,0,0,0,0}, 3);
        int only = -1;
        for (int p : w) if (p >= 0) only = p;
        ckx("an isolated transition stays put", only, nom);
    }

    printf("\nno transition, no pulse\n");
    {
        auto w = run_cells({0,0,0,0,0,0}, 3);
        int pulses = 0;
        for (int p : w) if (p >= 0) pulses++;
        ckx("nothing at all", pulses, 0);
    }

    printf("\nand nothing is written unless the drive is being written to\n");
    // The write pin must be quiet when the controller is not writing,
    // whatever the shifter happens to hold: a stray pulse on /WRDATA
    // with the head energised is how a track gets destroyed.
    top->writing = 0;
    {
        int pulses = 0;
        for (int i = 0; i < 6; i++) {
            top->cell_en = 1; top->bit_in = 1; top->eval(); tick();
            top->cell_en = 0; top->eval();
            for (int p = 1; p < CELL; p++) { if (top->wr_data) pulses++; tick(); }
        }
        ckx("the write pin stays low", pulses, 0);
    }
    top->writing = 1;

    printf("\nthe pulse is one core clock wide\n");
    // Narrower than a cell by construction: the drive's write
    // amplifier latches on the edge, and a pulse that lasted a whole
    // cell would merge with its neighbour.
    {
        top->precomp = 0;
        int width = 0, seen = 0;
        for (int i = 0; i < 4; i++) {
            top->cell_en = 1; top->bit_in = (i == 1); top->eval(); tick();
            top->cell_en = 0; top->eval();
            int w = 0;
            for (int p = 1; p < CELL; p++) {
                if (top->wr_data) { w++; seen = 1; }
                tick();
            }
            if (w > width) width = w;
        }
        ck("a pulse was seen", seen == 1);
        ckx("and it lasted one clock", width, 1);
    }

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
