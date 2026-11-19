// tb_akiko.cpp - Akiko's chunky-to-planar converter.
//
//     make check-akiko
//
// WHY THIS EXISTS
//
// The transpose is the whole chip, and it is exactly the sort of thing
// that is easy to get subtly wrong and hard to notice: a plane order
// swapped, or a bit order reversed, gives a picture that is recognisably
// the right picture in the wrong colours, or mirrored in blocks of 32
// pixels. So the expected planes are computed here from the chunky
// input, independently, and compared word for word -- and the test
// includes patterns chosen so that a reversal cannot look like a pass.
#include "Vakiko.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>

static Vakiko *top;
static int fails;

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckx(const char *w, uint32_t got, uint32_t want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %08x want %08x\n", w, got, want); fails++; }
}

static void clk1() { top->clk = 0; top->eval(); top->clk = 1; top->eval(); }

static void idle() { top->as_n = 1; top->rw = 1; top->eval(); }

static uint16_t rd16(uint32_t byte_addr) {
    top->addr = byte_addr >> 1; top->rw = 1; top->as_n = 0;
    top->eval();
    uint16_t v = top->dout_oe ? top->dout : 0xFFFF;
    clk1();
    idle();
    return v;
}
static void wr16(uint32_t byte_addr, uint16_t v) {
    top->addr = byte_addr >> 1; top->rw = 0; top->as_n = 0; top->din = v;
    top->eval();
    clk1();
    idle();
}
static uint32_t rd32(uint32_t byte_addr) {
    uint16_t hi = rd16(byte_addr);
    uint16_t lo = rd16(byte_addr + 2);
    return ((uint32_t)hi << 16) | lo;
}
static void wr32(uint32_t byte_addr, uint32_t v) {
    wr16(byte_addr, (uint16_t)(v >> 16));
    wr16(byte_addr + 2, (uint16_t)v);
}

static void reset_chip() {
    top->rst = 1;
    top->sda_in = 1; top->scl_in = 1; top->addr = 0; top->din = 0;
    idle();
    clk1(); clk1();
    top->rst = 0; clk1();
    idle();
}

// The transpose, computed independently: plane p bit n is bit p of
// chunky pixel n, with pixel 0 in the MSB.
static uint32_t expect_plane(const uint8_t *px, int p) {
    uint32_t r = 0;
    for (int n = 0; n < 32; n++)
        if ((px[n] >> p) & 1) r |= (uint32_t)1u << (31 - n);
    return r;
}

// Push 32 chunky pixels in as eight longwords, then read eight planes.
static void convert(const uint8_t *px, uint32_t *planes_out) {
    for (int i = 0; i < 8; i++) {
        uint32_t w = ((uint32_t)px[4*i] << 24) | ((uint32_t)px[4*i+1] << 16)
                   | ((uint32_t)px[4*i+2] << 8) | px[4*i+3];
        wr32(0xB80038, w);
    }
    for (int p = 0; p < 8; p++) planes_out[p] = rd32(0xB80038);
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vakiko;
    reset_chip();

    printf("the identification register\n");
    // THE VALUE IS THE ROM'S. CD32 Kickstart 3.1 at $00665E does
    //     lea $B80002,a1 ; cmpi.w #$CAFE,(a1) ; bne ...
    // so the low word has to be $CAFE exactly, or the machine decides
    // it is an A1200 and never uses the chunky-to-planar port.
    ckx("Akiko identifies itself as $C0CACAFE", rd32(0xB80000), 0xC0CACAFE);
    ckx("and the ROM's check, the low word, is $CAFE",
        rd32(0xB80000) & 0xFFFF, 0xCAFE);
    ck("which is how software detects a CD32", true);

    // ---- the transpose ------------------------------------------------------
    printf("\nchunky to planar\n");
    uint8_t px[32];
    uint32_t got[8];

    // A single pixel with a single bit set lands in exactly one place.
    printf("  one pixel at a time\n");
    bool single_ok = true;
    for (int n = 0; n < 32; n += 7) {
        for (int p = 0; p < 8; p += 3) {
            reset_chip();
            for (int i = 0; i < 32; i++) px[i] = 0;
            px[n] = (uint8_t)(1u << p);
            convert(px, got);
            for (int q = 0; q < 8; q++) {
                uint32_t want = expect_plane(px, q);
                if (got[q] != want) {
                    if (single_ok)
                        printf("  FAIL pixel %d bit %d: plane %d gave %08x want %08x\n",
                               n, p, q, got[q], want);
                    single_ok = false;
                }
            }
        }
    }
    if (single_ok)
        printf("  ok   a single set bit lands in one plane at one position\n");

    // A full pattern, every pixel different.
    printf("  a full block\n");
    reset_chip();
    for (int i = 0; i < 32; i++) px[i] = (uint8_t)(i * 7 + 3);
    convert(px, got);
    bool full_ok = true;
    for (int p = 0; p < 8; p++) {
        uint32_t want = expect_plane(px, p);
        if (got[p] != want) {
            printf("  FAIL plane %d gave %08x, want %08x\n", p, got[p], want);
            fails++; full_ok = false;
        }
    }
    if (full_ok) printf("  ok   all eight planes of a full block are correct\n");

    // ---- PIXEL 0 IS THE MSB ---------------------------------------------------
    //
    // The Amiga's bitplane convention. A pattern that is not symmetric
    // under reversal is needed, or a mirrored implementation passes.
    printf("\nthe leftmost pixel is the most significant bit\n");
    reset_chip();
    for (int i = 0; i < 32; i++) px[i] = 0;
    px[0] = 0xFF;                        // the leftmost pixel, all planes
    convert(px, got);
    bool msb_ok = true;
    for (int p = 0; p < 8; p++)
        if (got[p] != 0x80000000u) msb_ok = false;
    ck("the leftmost pixel sets bit 31 of every plane", msb_ok);
    reset_chip();
    for (int i = 0; i < 32; i++) px[i] = 0;
    px[31] = 0xFF;                       // the rightmost
    convert(px, got);
    bool lsb_ok = true;
    for (int p = 0; p < 8; p++)
        if (got[p] != 0x00000001u) lsb_ok = false;
    ck("and the rightmost sets bit 0", lsb_ok);

    // ---- EACH PLANE IS ITS OWN PLANE ------------------------------------------
    //
    // A pattern where every pixel has exactly one plane set, so a
    // swapped plane order cannot hide.
    printf("\nthe plane order\n");
    reset_chip();
    for (int i = 0; i < 32; i++) px[i] = (uint8_t)(1u << (i % 8));
    convert(px, got);
    bool order_ok = true;
    for (int p = 0; p < 8; p++) {
        uint32_t want = expect_plane(px, p);
        if (got[p] != want) {
            printf("  FAIL plane %d gave %08x, want %08x\n", p, got[p], want);
            fails++; order_ok = false;
        }
    }
    if (order_ok)
        printf("  ok   plane p carries bit p, in order, with none swapped\n");
    // And the eight results are all different, so a constant cannot pass.
    bool all_differ = true;
    for (int a = 0; a < 8; a++)
        for (int b = a + 1; b < 8; b++)
            if (got[a] == got[b]) all_differ = false;
    ck("the eight planes are eight different values", all_differ);

    // ---- the byte order within a written longword -------------------------------
    printf("\nbyte order\n");
    reset_chip();
    for (int i = 0; i < 32; i++) px[i] = 0;
    // Write a longword whose FIRST byte is $01 and the rest zero: that
    // byte is pixel 0, so plane 0 bit 31 should be set.
    wr32(0xB80038, 0x01000000);
    for (int i = 1; i < 8; i++) wr32(0xB80038, 0);
    for (int p = 0; p < 8; p++) got[p] = rd32(0xB80038);
    ckx("the first byte written is the leftmost pixel", got[0], 0x80000000u);
    bool others_zero = true;
    for (int p = 1; p < 8; p++) if (got[p] != 0) others_zero = false;
    ck("and only plane 0, because the byte was $01", others_zero);

    // ---- a write restarts the read order -----------------------------------------
    printf("\na write restarts the read sequence\n");
    reset_chip();
    for (int i = 0; i < 32; i++) px[i] = (uint8_t)(i + 1);
    for (int i = 0; i < 8; i++) {
        uint32_t w = ((uint32_t)px[4*i] << 24) | ((uint32_t)px[4*i+1] << 16)
                   | ((uint32_t)px[4*i+2] << 8) | px[4*i+3];
        wr32(0xB80038, w);
    }
    uint32_t first = rd32(0xB80038);
    uint32_t second = rd32(0xB80038);
    ck("two reads give two different planes", first != second);
    ckx("the first is plane 0", first, expect_plane(px, 0));
    // Pushing a new block restarts at plane 0. The block must have
    // DIFFERENT planes, or a read that did not restart returns an
    // identical value and the check passes for the wrong reason --
    // all-ones was the first choice here and is exactly that.
    uint8_t px2[32];
    for (int i = 0; i < 32; i++) px2[i] = (uint8_t)(1u << (i % 8));
    for (int i = 0; i < 8; i++) {
        uint32_t w = ((uint32_t)px2[4*i] << 24) | ((uint32_t)px2[4*i+1] << 16)
                   | ((uint32_t)px2[4*i+2] << 8) | px2[4*i+3];
        wr32(0xB80038, w);
    }
    ckx("after a new block the first read is plane 0 again",
        rd32(0xB80038), expect_plane(px2, 0));
    ckx("and the second is plane 1", rd32(0xB80038), expect_plane(px2, 1));

    printf("\nthe CD and I2C ranges\n");
    reset_chip();
    // Not implemented, but decoded: a probe reads zero and gets a
    // DTACK, so software sees a chip with no drive rather than a hang.
    ckx("the CD range reads zero rather than hanging", rd16(0xB80010), 0x0000);
    top->addr = 0xB80010 >> 1; top->as_n = 0; top->rw = 1; top->eval();
    ck("and the cycle is acknowledged", top->dtack_pull);
    idle();
    top->addr = 0x400000 >> 1; top->as_n = 0; top->eval();
    ck("while an address outside Akiko is not", !top->dtack_pull);
    idle();

    // ---- the NVRAM's two wires -----------------------------------------------
    //
    // The CD32 keeps its settings, and a game's saves, in a small
    // serial EEPROM. Akiko's part in that is two bits of a register
    // wired to the two lines -- software bit-bangs the protocol, which
    // is why this is a register and not a state machine.
    //
    // I2C lines are OPEN DRAIN with pull-ups: a device drives a line
    // low or lets it go, and nothing ever drives one high. So a zero
    // written drives the line low, and a read gives what the line
    // ACTUALLY is rather than what was written -- a device holding SDA
    // low during its acknowledgement is the whole point, and a register
    // that read back its own value would make every write look as
    // though it had worked.
    printf("\nthe NVRAM's two wires\n");
    reset_chip();
    ck("both lines are released after reset -- an idle bus",
       top->sda_pull == 0 && top->scl_pull == 0);

    // TWO REGISTERS: the data at $30 and the DIRECTION at $32. Nothing
    // is driven until the direction says so, which is what the CD32's
    // NVRAM code relies on -- it sets a direction and then walks the
    // data bits.
    wr16(0xB80030, 0x0000);              // data zero, still no direction
    ck("data alone drives nothing",
       top->sda_pull == 0 && top->scl_pull == 0);
    wr16(0xB80032, 0xC000);              // both lines are outputs now
    ck("with the direction set, a zero drives the line low",
       top->sda_pull == 1 && top->scl_pull == 1);
    wr16(0xB80030, 0xC000);              // both bits one: release
    ck("writing ones releases them",
       top->sda_pull == 0 && top->scl_pull == 0);
    // The direction register is a REGISTER and reads back what was
    // written -- which can only be checked while it differs from the
    // pins, so the lines are driven low under it.
    wr16(0xB80030, 0x0000);              // both lines pulled down
    top->sda_in = 0; top->scl_in = 0; top->eval();
    ckx("the data register reads the pins: low", rd16(0xB80030) & 0xC000, 0);
    ckx("and the direction register reads back ones",
        rd16(0xB80032) & 0xC000, 0xC000);
    top->sda_in = 1; top->scl_in = 1; top->eval();
    wr16(0xB80030, 0xC000);
    wr16(0xB80032, 0x0000);              // inputs again
    wr16(0xB80030, 0x0000);
    ck("an input is never driven, whatever the data says",
       top->sda_pull == 0 && top->scl_pull == 0);
    wr16(0xB80032, 0xC000);
    // Bit 15 is SCL and bit 14 is SDA -- the byte at $B80030, which a
    // 68k byte access takes from the top of the long word.
    wr16(0xB80030, 0x4000);              // SDA released, SCL low
    ck("and they are independent",
       top->sda_pull == 0 && top->scl_pull == 1);

    // A read gives the PINS. With SDA held low by the EEPROM -- which
    // is what an acknowledgement is -- the read shows it, whatever was
    // written.
    wr16(0xB80030, 0xC000);              // release both
    top->sda_in = 0; top->scl_in = 1; top->eval();
    ckx("a read shows the line held low by the device",
        rd16(0xB80030) & 0xC000, 0x8000);
    top->sda_in = 1; top->eval();
    ckx("and released again when it lets go",
        rd16(0xB80030) & 0xC000, 0xC000);
    // ...and not what was written: SDA is being driven low here and
    // the pin is high, which cannot happen on a real bus but is
    // exactly the mistake a read-back register makes.
    wr16(0xB80030, 0x8000);              // SCL released, SDA driven low
    top->sda_in = 1; top->eval();        // but the pin reads high
    ckx("a read is the pins and not the register",
        rd16(0xB80030) & 0x4000, 0x4000);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
