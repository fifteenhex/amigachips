// tb_agnus_ptrdma.cpp - the sprite, audio and disk DMA pointers.
//
//     make check-agnus_ptrdma
//
// WHY THIS EXISTS
//
// Audio is the interesting one. AUDxLC is a LOCATION register, not a
// pointer: Agnus keeps a working pointer per channel and copies AUDxLC
// into it when the channel asks -- which is what Paula's dma_special
// means. That indirection is why a sample loops seamlessly with the CPU
// doing nothing, and why writing AUDxLC mid-sample does not jump
// immediately but takes effect at the next loop.
//
// A core that made AUDxLC the pointer itself would work for one pass of
// a sample and then run off the end of it, because there would be
// nothing left holding the start address.
#include "Vagnus_ptrdma.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>

static Vagnus_ptrdma *top;
static int fails;

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
// The pointer outputs are packed vectors, 20 bits per client, because
// yosys cannot parse an unpacked array PORT -- so a channel or sprite is
// extracted rather than indexed. Verilator declares a port wider than
// 64 bits as an array of 32-bit words, and a 20-bit field can straddle
// two of them.
// Verilator declares a port wider than 64 bits as a VlWide of 32-bit
// words. A 20-bit field can straddle two of them -- but the LAST field
// may sit entirely in the final word, so reading a second word
// unconditionally would run off the end.
template <int NW, typename W>
static uint32_t slice20(const W &v, int n) {
    int lo = 20 * n;
    int w  = lo / 32;
    uint64_t pair = (uint64_t)v[w];
    if (w + 1 < NW) pair |= ((uint64_t)v[w + 1] << 32);
    return (uint32_t)((pair >> (lo % 32)) & 0xFFFFFu);
}
static uint32_t aud_at(int n) { return slice20<3>(top->aud_addr, n); }
static uint32_t spr_at(int n) { return slice20<5>(top->spr_addr, n); }

static void ckx(const char *w, uint32_t got, uint32_t want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %05x want %05x\n", w, got, want); fails++; }
}

static void clk1() { top->clk = 0; top->eval(); top->clk = 1; top->eval(); }

static void wr(int byte_off, uint16_t v) {
    top->addr = byte_off >> 1; top->we = 1; top->din = v;
    clk1();
    top->we = 0; top->addr = 0; top->din = 0; top->eval();
}

// Set a pointer pair to a WORD address.
static void set_ptr(int byte_off, int word_addr) {
    wr(byte_off,     (uint16_t)((word_addr >> 15) & 0x1F));
    wr(byte_off + 2, (uint16_t)((word_addr << 1) & 0xFFFF));
}

static void grant_dsk() { top->dsk_ack = 1; clk1(); top->dsk_ack = 0; top->eval(); }
static void grant_aud(int n) {
    top->aud_ack = (uint8_t)(1u << n); clk1();
    top->aud_ack = 0; top->eval();
}
// A SPECIAL grant: the slot with Paula's reload bit set. It fetches from
// the pointer as it stands and then reloads it. *fetched gets the address
// presented in the slot.
static void reload_aud(int n, uint32_t *fetched = nullptr) {
    top->aud_reload = (uint8_t)(1u << n); top->aud_ack = (uint8_t)(1u << n);
    top->eval();
    if (fetched) *fetched = slice20<3>(top->aud_addr, n);
    clk1();
    top->aud_reload = 0; top->aud_ack = 0; top->eval();
}
static void grant_spr(int n) {
    top->spr_ack = (uint8_t)(1u << n); clk1();
    top->spr_ack = 0; top->eval();
}

static void reset_chip() {
    top->rst = 1; top->we = 0; top->addr = 0; top->din = 0;
    top->dsk_ack = 0; top->aud_ack = 0; top->aud_reload = 0; top->spr_ack = 0;
    top->aud_on = 0;
    clk1(); clk1();
    top->rst = 0; clk1();
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vagnus_ptrdma;
    reset_chip();

    printf("the disk pointer\n");
    set_ptr(0x020, 0x12345);
    ckx("takes the written address", top->dsk_addr, 0x12345);
    grant_dsk();
    ckx("and advances one word per grant", top->dsk_addr, 0x12346);
    grant_dsk(); grant_dsk();
    ckx("and again", top->dsk_addr, 0x12348);
    grant_spr(0); grant_aud(0);
    ckx("another client's grant does not move it", top->dsk_addr, 0x12348);

    printf("\nthe eight sprite pointers\n");
    reset_chip();
    for (int n = 0; n < 8; n++) set_ptr(0x120 + 4 * n, 0x1000 + 0x10 * n);
    bool each_own = true;
    for (int n = 0; n < 8; n++)
        if (spr_at(n) != (uint32_t)(0x1000 + 0x10 * n)) each_own = false;
    ck("each sprite has its own pointer", each_own);
    grant_spr(3);
    ckx("a grant advances only that sprite", spr_at(3),
        0x1000 + 0x30 + 1);
    ckx("and leaves its neighbour alone", spr_at(2), 0x1000 + 0x20);
    ckx("and the other one", spr_at(4), 0x1000 + 0x40);
    grant_spr(7); grant_spr(7);
    ckx("sprite 7 advances twice", spr_at(7), 0x1000 + 0x70 + 2);

    printf("\nthe audio location registers and working pointers\n");
    reset_chip();
    for (int n = 0; n < 4; n++) set_ptr(0x0A0 + 0x10 * n, 0x2000 + 0x100 * n);
    // The working pointer starts at zero: AUDxLC is not the pointer.
    // Paula asks for a reload at the start of every sample, and that is
    // what loads it.
    ckx("the working pointer is not AUDxLC until a reload is asked for",
        aud_at(0), 0x00000);
    top->aud_reload = 1; clk1(); clk1(); top->aud_reload = 0; top->eval();
    ckx("the reload bit without a slot does nothing", aud_at(0), 0x00000);
    uint32_t f;
    reload_aud(0, &f);
    ckx("a special slot fetches from the pointer as it was", f, 0x00000);
    ckx("and then copies AUDxLC into the pointer", aud_at(0),
        0x2000);
    grant_aud(0);
    ckx("and a grant advances the pointer", aud_at(0), 0x2001);
    grant_aud(0); grant_aud(0);
    ckx("twice more", aud_at(0), 0x2003);

    // THE LOOP. Another reload puts it back to the start, which is how
    // a sample repeats without the CPU touching anything -- and the slot
    // that does it still fetches the sample's LAST word.
    reload_aud(0, &f);
    ckx("the loop's special slot fetches the sample's last word", f, 0x2003);
    ckx("and then the sample starts again", aud_at(0),
        0x2000);

    // Writing AUDxLC does NOT move the working pointer: it takes effect
    // at the next loop. That is how software queues the next sample.
    grant_aud(0); grant_aud(0);
    ckx("the pointer is partway through", aud_at(0), 0x2002);
    set_ptr(0x0A0, 0x5000);
    ckx("writing AUDxLC leaves the pointer where it was",
        aud_at(0), 0x2002);
    reload_aud(0);
    ckx("and the next loop picks up the new address", aud_at(0),
        0x5000);

    // The four channels are independent.
    reset_chip();
    for (int n = 0; n < 4; n++) set_ptr(0x0A0 + 0x10 * n, 0x3000 + 0x100 * n);
    for (int n = 0; n < 4; n++) reload_aud(n);
    bool aud_own = true;
    for (int n = 0; n < 4; n++)
        if (aud_at(n) != (uint32_t)(0x3000 + 0x100 * n)) aud_own = false;
    ck("each channel reloaded from its own AUDxLC", aud_own);
    grant_aud(2);
    ckx("a grant advances only that channel", aud_at(2),
        0x3000 + 0x200 + 1);
    ckx("and not its neighbour", aud_at(1), 0x3000 + 0x100);
    reload_aud(1);
    ckx("a reload reloads only that channel", aud_at(1),
        0x3000 + 0x100);
    ckx("and leaves the advanced one alone", aud_at(2),
        0x3000 + 0x200 + 1);
    // Paula's special bits are held for the line (a4k_chipset), so one
    // channel's can be up while another channel's ordinary slot runs.
    top->aud_reload = 0x2; top->aud_ack = 0x4; clk1();
    top->aud_reload = 0; top->aud_ack = 0; top->eval();
    ckx("another channel's reload bit does not reload this one", aud_at(2),
        0x3000 + 0x200 + 2);

    // DMA ON, THEN AUDxLC WRITTEN BEFORE THE FIRST SLOT -- a replay
    // written for a 68000 writing the loop start, on a fast CPU. The chip
    // reloads from AUDxLC as it is at the slot: the note starts at the
    // loop. Built with AUD_LC_AT_ON (the A4000's fast-CPU setting), the
    // first reload takes AUDxLC as it was when the channel came on, and
    // the reload after that the loop start.
    printf("\nAUDxLC written between DMA on and the first slot\n");
    reset_chip();
    set_ptr(0x0A0, 0x4000);                // the note
    top->aud_on = 1; clk1();
    set_ptr(0x0A0, 0x4800);                // its loop, written at once
    clk1(); clk1();                        // and the slot a little later
    reload_aud(0);
#ifdef AGNUS_PTRDMA_FAST
    ckx("the note starts at AUDxLC as it was when DMA came on", aud_at(0), 0x4000);
#else
    ckx("the chip starts it at AUDxLC as it is at the slot", aud_at(0), 0x4800);
#endif
    grant_aud(0);
    reload_aud(0);
    ckx("and the loop's reload takes the new AUDxLC", aud_at(0), 0x4800);
    top->aud_on = 0; clk1();
    set_ptr(0x0A0, 0x6000);
    top->aud_on = 1; clk1();
    reload_aud(0);
    ckx("off and on again: the next note's AUDxLC", aud_at(0), 0x6000);
    top->aud_on = 0; clk1();

    printf("\nthe high word carries the top address bits\n");
    reset_chip();
    wr(0x020, 0x001F);                   // DSKPTH: bits 20..16 all set
    wr(0x022, 0xFFFE);                   // DSKPTL
    ckx("a full 20-bit address", top->dsk_addr, 0xFFFFF);

    printf("\nreset\n");
    reset_chip();
    set_ptr(0x020, 0x12345);
    reload_aud(0);
    ck("pointers are set before reset", top->dsk_addr != 0);
    top->rst = 1; clk1(); clk1(); top->rst = 0; clk1();
    ckx("reset zeroes the disk pointer", top->dsk_addr, 0);
    ckx("and the audio pointers", aud_at(0), 0);
    ckx("and the sprite pointers", spr_at(0), 0);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
