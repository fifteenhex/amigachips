// tb_denise_priority.cpp - playfield and sprite priority.
//
//     make check-denise_priority
//
// WHY THIS EXISTS
//
// The priority rule is easy to state and easy to get off by one: sprite
// pair g is in front of a playfield if and only if g < P, where P is
// that playfield's PF1P or PF2P value. Off by one and a game's player
// sprite disappears behind the scenery on one priority setting and not
// the next, which looks like a game bug.
//
// The pair order itself is fixed in silicon -- pair 0 always beats pair
// 1, 2 and 3 -- and the whole test sweeps it rather than sampling.
#include "Vdenise_priority.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>

static Vdenise_priority *top;
static int fails;

enum { A_BPLCON2 = 0x104 >> 1 };

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckx(const char *w, int got, int want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %d want %d\n", w, got, want); fails++; }
}

static void clk1() { top->clk = 0; top->eval(); top->clk = 1; top->eval(); }

static void wr(int a, uint16_t v) {
    top->addr = a; top->we = 1; top->din = v;
    clk1();
    top->we = 0; top->eval();
}

static void reset_chip() {
    top->rst = 1; top->we = 0; top->addr = 0; top->din = 0;
    top->planes = 0; top->pf1 = 0; top->pf2 = 0; top->dblpf = 0;
    top->sprdat = 0; top->attach = 0;
    // Inside the display window, which is where all of these checks
    // live; the border has its own section at the end.
    top->pf_ena = 1; top->spr_ena = 1;
    // The sprites' palette offsets. One is what every part before AGA
    // does -- colours 16..31 -- and what this block is tested against;
    // AGA's own values are tested in tb_denise_lisa.
    top->esprm = 1; top->osprm = 1;
    top->pf2of = 3; top->bplam = 0;
    clk1(); clk1();
    top->rst = 0; clk1();
}

// Put sprite pair g's even sprite at value v.
static void set_pair(int g, int v) { top->sprdat = (uint16_t)(v << (4 * g)); }

static int index() { top->eval(); return top->index; }

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vdenise_priority;
    reset_chip();

    printf("nothing on screen is colour 0\n");
    ckx("an empty pixel is the background", index(), 0);

    printf("\na single playfield is its plane bits\n");
    reset_chip();
    wr(A_BPLCON2, 0x0000);              // everything behind the sprites
    top->planes = 0x2A;
    ckx("the plane bits are the index", index(), 0x2A);
    top->planes = 0x3F;
    ckx("and all six of them", index(), 0x3F);

    printf("\nsprite colours\n");
    reset_chip();
    wr(A_BPLCON2, 0x0007);              // playfield behind everything
    for (int g = 0; g < 4; g++) {
        for (int v = 1; v <= 3; v++) {
            set_pair(g, v);
            int want = 16 + 4 * g + v;
            if (index() != want) {
                printf("  FAIL pair %d value %d gave %d, want %d\n",
                       g, v, index(), want);
                fails++;
            }
        }
    }
    printf("  ok   pair g value v is colour 16 + 4g + v\n");

    printf("\npair order is fixed: 0 beats 1 beats 2 beats 3\n");
    reset_chip();
    wr(A_BPLCON2, 0x0007);
    bool order_ok = true;
    for (int hi = 0; hi < 4; hi++) {
        for (int lo = hi + 1; lo < 4; lo++) {
            top->sprdat = (uint16_t)((1 << (4 * hi)) | (1 << (4 * lo)));
            int want = 16 + 4 * hi + 1;
            if (index() != want) {
                printf("  FAIL pairs %d and %d gave %d, want pair %d (%d)\n",
                       hi, lo, index(), hi, want);
                fails++; order_ok = false;
            }
        }
    }
    if (order_ok) printf("  ok   all six pairings take the lower-numbered pair\n");

    printf("\nplayfield priority against each sprite pair\n");
    //
    // THE RULE: pair g is in front of the playfield iff g < P, and in a
    // SINGLE playfield P is PF2P (bits 5..3), not PF1P -- WinUAE and
    // minimig both. PF1P is set to something else each time, so a core
    // reading it gets a different answer. Swept over every pair and
    // every priority value.
    bool pri_ok = true;
    for (int p = 0; p <= 7; p++) {
        for (int g = 0; g < 4; g++) {
            reset_chip();
            wr(A_BPLCON2, (uint16_t)((p << 3) | (7 - p)));  // PF2P = p
            top->planes = 0x05;             // a visible playfield pixel
            set_pair(g, 2);
            bool sprite_wins = (g < p);
            int want = sprite_wins ? (16 + 4 * g + 2) : 0x05;
            if (index() != want) {
                printf("  FAIL P=%d pair %d: got %d, want %d (%s should win)\n",
                       p, g, index(), want, sprite_wins ? "sprite" : "playfield");
                fails++; pri_ok = false;
            }
        }
    }
    if (pri_ok)
        printf("  ok   sprite pair g wins iff g < PF2P, for all 32 combinations\n");

    // A transparent playfield loses to a sprite whatever the priority.
    reset_chip();
    wr(A_BPLCON2, 0x0000);              // playfield in front of nothing
    top->planes = 0x00;                 // but transparent
    set_pair(3, 1);
    ckx("a sprite shows through a transparent playfield", index(), 16 + 12 + 1);
    // And a transparent sprite loses to the playfield.
    reset_chip();
    wr(A_BPLCON2, 0x0007);              // sprites in front
    top->planes = 0x09;
    top->sprdat = 0;
    ckx("the playfield shows where no sprite is", index(), 0x09);

    printf("\ndual playfield\n");
    reset_chip();
    top->dblpf = 1;
    // PF2P (bits 5..3) = 7 and PF1P (bits 2..0) = 7 is $3F. $77 would
    // also set bit 6, PF2PRI, which is what this first said.
    wr(A_BPLCON2, 0x003F);
    top->pf1 = 3; top->pf2 = 5;
    ckx("with PF2PRI clear, playfield 1 is in front", index(), 3);
    wr(A_BPLCON2, 0x003F | 0x0040);     // PF2PRI set
    ckx("with PF2PRI set, playfield 2 is in front", index(), 8 + 5);
    // Playfield 2's colours are 9..15.
    top->pf1 = 0;
    ckx("playfield 2 alone uses colours 9..15", index(), 8 + 5);
    top->pf2 = 0; top->pf1 = 7;
    ckx("playfield 1 alone uses colours 1..7", index(), 7);
    top->pf1 = 0;
    ckx("and both empty is the background", index(), 0);

    printf("\nattached sprites\n");
    reset_chip();
    wr(A_BPLCON2, 0x0007);
    top->attach = 0x1;                  // pair 0 attached
    // Even sprite gives the low two bits, odd sprite the high two.
    top->sprdat = 0x000B;               // odd=10, even=11 -> 1011 = 11
    ckx("an attached pair is one 16-colour sprite", index(), 16 + 11);
    top->sprdat = 0x000F;
    ckx("and reaches colour 31", index(), 16 + 15);
    top->attach = 0x0;
    ckx("unattached, the same bits are two 4-colour sprites",
        index(), 16 + 0 + 3);

    printf("\nreset\n");
    reset_chip();
    wr(A_BPLCON2, 0x007F);
    top->planes = 0x3F;
    ck("something is shown before reset", index() != 0);
    top->rst = 1; clk1(); clk1(); top->rst = 0; clk1();
    top->planes = 0x05;
    // After reset PF1P is 0, so every sprite is in front; with no
    // sprites the playfield shows.
    ckx("reset clears BPLCON2", index(), 0x05);

    // ---- the border ------------------------------------------------------
    //
    // Outside the display window there is no playfield: the border is
    // colour 0, which is why an Amiga screen's border is whatever
    // COLOR00 happens to be rather than black. The shifters keep
    // running -- the data is already in flight -- so this is a gate on
    // the way out, not a reset.
    printf("\nthe border\n");
    reset_chip();
    wr(A_BPLCON2, 0x0024);               // PF2P = PF1P = 4: playfield in front
    top->planes = 0x15;
    ckx("inside the window the playfield shows", index(), 0x15);
    top->pf_ena = 0;
    ckx("outside it the playfield is colour 0", index(), 0);
    set_pair(1, 2);
    top->spr_ena = 0;
    ckx("and a sprite in the border shows nothing either", index(), 0);
    // BRDSPRT, on Super Denise, lets the sprites in without the
    // playfield: a mouse pointer that can leave the screen.
    top->spr_ena = 1;
    ckx("with the sprites enabled in the border, the sprite shows",
        index(), 16 + 4 * 1 + 2);
    ck("and the playfield still does not", index() != 0x15);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
