// tb_denise_collision.cpp - collision detection.
//
//     make check-denise_collision
//
// WHY THIS EXISTS
//
// CLXDAT is cleared by reading it, and collisions accumulate until then
// -- so a core that cleared it on the wrong edge, or dropped the
// collisions of the pixel being drawn as it was read, loses hits that
// the game has no way of discovering went missing.
//
// It also checks the UNDOCUMENTED behaviour: in single-playfield mode
// the odd-plane match additionally requires the even-plane match. That
// is not in any documentation; it was worked out from the game Rotor,
// and a chip that behaves "as documented" breaks that game.
#include "Vdenise_collision.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>

static Vdenise_collision *top;
static int fails;

enum { A_CLXCON = 0x098 >> 1, A_CLXDAT = 0x00E >> 1 };

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ck16(const char *w, uint16_t got, uint16_t want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %04x want %04x\n", w, got, want); fails++; }
}

static void clk1() { top->clk = 0; top->eval(); top->clk = 1; top->eval(); }

static void wr(int a, uint16_t v) {
    top->addr = a; top->we = 1; top->din = v;
    clk1();
    top->we = 0; top->addr = 0; top->eval();
}

// Read CLXDAT, which also clears it.
static uint16_t rd_clxdat() {
    top->addr = A_CLXDAT; top->we = 0; top->eval();
    uint16_t v = top->dout;
    clk1();
    top->addr = 0; top->eval();
    return v;
}

// Draw one pixel with the given planes and sprite coverage.
static void pixel(uint8_t planes, uint8_t spr) {
    top->planes = planes; top->spr_active = spr;
    top->pix_en = 1; top->eval();
    clk1();
    top->pix_en = 0; top->planes = 0; top->spr_active = 0; top->eval();
}

static void reset_chip() {
    top->rst = 1; top->we = 0; top->addr = 0; top->din = 0;
    top->pix_en = 0; top->planes = 0; top->spr_active = 0; top->dblpf = 0;
    clk1(); clk1();
    top->rst = 0; clk1();
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vdenise_collision;
    reset_chip();

    printf("CLXDAT bit 15 always reads 1\n");
    ck("bit 15 is set", (rd_clxdat() & 0x8000) != 0);
    ck16("and nothing has collided yet", (uint16_t)(rd_clxdat() & 0x7FFF), 0);

    printf("\nsprite pair against sprite pair\n");
    reset_chip();
    wr(A_CLXCON, 0x0000);               // no planes enabled, no odd sprites
    // Pairs are bits 9..14: 0-1, 0-2, 0-3, 1-2, 1-3, 2-3.
    struct { int a, b, bit; } pairs[] = {
        {0,1,9}, {0,2,10}, {0,3,11}, {1,2,12}, {1,3,13}, {2,3,14}
    };
    bool pairs_ok = true;
    for (auto &p : pairs) {
        reset_chip();
        wr(A_CLXCON, 0x0000);
        // Even sprite of each pair: sprites 0, 2, 4, 6.
        pixel(0x00, (uint8_t)((1 << (2 * p.a)) | (1 << (2 * p.b))));
        uint16_t got = rd_clxdat() & 0x7FFF;
        if (!(got & (1 << p.bit))) {
            printf("  FAIL pairs %d and %d did not set bit %d (got %04x)\n",
                   p.a, p.b, p.bit, got);
            fails++; pairs_ok = false;
        }
    }
    if (pairs_ok) printf("  ok   all six pair combinations set their own bit\n");

    // One pair alone is not a collision.
    reset_chip();
    wr(A_CLXCON, 0x0000);
    pixel(0x00, 0x01);                  // sprite 0 only
    ck16("a single sprite pair collides with nothing",
         (uint16_t)(rd_clxdat() & 0x7E00), 0x0000);

    printf("\nENSP: the odd sprite of a pair takes part only when enabled\n");
    reset_chip();
    wr(A_CLXCON, 0x0000);               // ENSP1 clear
    pixel(0x00, 0x02 | 0x04);           // sprite 1 (odd) and sprite 2
    ck16("with ENSP1 clear, sprite 1 does not collide",
         (uint16_t)(rd_clxdat() & 0x0200), 0x0000);
    reset_chip();
    wr(A_CLXCON, 0x1000);               // ENSP1 set
    pixel(0x00, 0x02 | 0x04);
    ck16("with ENSP1 set, it does", (uint16_t)(rd_clxdat() & 0x0200), 0x0200);
    // And each pair has its own enable bit.
    reset_chip();
    wr(A_CLXCON, 0x8000);               // ENSP7 only
    pixel(0x00, 0x80 | 0x01);           // sprite 7 (odd of pair 3) and sprite 0
    ck16("ENSP7 enables sprite 7", (uint16_t)(rd_clxdat() & 0x0800), 0x0800);

    printf("\nplayfield against sprite\n");
    reset_chip();
    top->dblpf = 1;                     // so the odd match is not gated
    // Enable plane 1 (bit 6) with match value 1 (bit 0).
    wr(A_CLXCON, (1 << 6) | (1 << 0));
    pixel(0x01, 0x01);                  // plane 1 set, sprite 0 present
    uint16_t got = rd_clxdat() & 0x7FFF;
    ck16("odd planes against sprite pair 0 is bit 1",
         (uint16_t)(got & 0x0002), 0x0002);
    // Enable plane 2 (bit 7) with match 1 (bit 1) for the even playfield.
    reset_chip();
    top->dblpf = 1;
    wr(A_CLXCON, (1 << 7) | (1 << 1));
    pixel(0x02, 0x01);
    ck16("even planes against sprite pair 0 is bit 5",
         (uint16_t)(rd_clxdat() & 0x0020), 0x0020);

    printf("\nMVBP: a plane must have the value it is told to\n");
    reset_chip();
    top->dblpf = 1;
    wr(A_CLXCON, (1 << 6) | (1 << 0));  // plane 1 enabled, must be 1
    pixel(0x00, 0x01);                  // plane 1 is 0 -- no match
    ck16("a plane with the wrong value does not collide",
         (uint16_t)(rd_clxdat() & 0x0002), 0x0000);
    wr(A_CLXCON, (1 << 6) | (0 << 0));  // plane 1 enabled, must be 0
    pixel(0x00, 0x01);
    ck16("and with the right value it does",
         (uint16_t)(rd_clxdat() & 0x0002), 0x0002);

    printf("\nthe undocumented single-playfield gating\n");
    //
    // In single-playfield mode the odd match requires the even match
    // too. Enable plane 1 to match 1 and plane 2 to match 1, then
    // present plane 1 set and plane 2 clear.
    reset_chip();
    top->dblpf = 0;                     // SINGLE playfield
    wr(A_CLXCON, (1 << 6) | (1 << 7) | (1 << 0) | (1 << 1));
    pixel(0x01, 0x01);                  // plane 1 matches, plane 2 does not
    ck16("single playfield: the odd match needs the even match too",
         (uint16_t)(rd_clxdat() & 0x0002), 0x0000);
    top->dblpf = 1;                     // DUAL playfield
    pixel(0x01, 0x01);
    ck16("dual playfield: the odd match stands alone",
         (uint16_t)(rd_clxdat() & 0x0002), 0x0002);

    printf("\nplayfield against playfield\n");
    reset_chip();
    top->dblpf = 1;
    wr(A_CLXCON, (1 << 6) | (1 << 7) | (1 << 0) | (1 << 1));
    pixel(0x03, 0x00);                  // both planes match
    ck16("both playfields matching is bit 0",
         (uint16_t)(rd_clxdat() & 0x0001), 0x0001);

    printf("\ncollisions accumulate, and reading clears them\n");
    reset_chip();
    wr(A_CLXCON, 0x0000);
    pixel(0x00, 0x01 | 0x04);           // pairs 0 and 1
    pixel(0x00, 0x10 | 0x40);           // pairs 2 and 3
    got = rd_clxdat() & 0x7FFF;
    ck("both collisions are reported from one read",
       (got & 0x0200) && (got & 0x4000));
    ck16("and the read cleared the register",
         (uint16_t)(rd_clxdat() & 0x7FFF), 0x0000);

    // A collision on the very pixel being drawn as the register is read
    // must not be lost.
    reset_chip();
    wr(A_CLXCON, 0x0000);
    top->planes = 0; top->spr_active = 0x01 | 0x04;
    top->addr = A_CLXDAT; top->we = 0; top->pix_en = 1;
    top->eval();
    clk1();                             // read and collision in one clock
    top->pix_en = 0; top->addr = 0; top->eval();
    ck16("a collision arriving during the read is kept",
         (uint16_t)(rd_clxdat() & 0x0200), 0x0200);

    printf("\nreset\n");
    reset_chip();
    wr(A_CLXCON, 0x0000);
    pixel(0x00, 0x01 | 0x04);
    top->rst = 1; clk1(); clk1(); top->rst = 0; clk1();
    ck16("reset clears CLXDAT", (uint16_t)(rd_clxdat() & 0x7FFF), 0x0000);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
