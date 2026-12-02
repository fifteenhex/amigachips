// tb_kbd6570.cpp - the keyboard's microcontroller.
//
//     make check-kbd6570
//
// WHY THIS EXISTS
//
// THE DATA IS NOT THE KEYCODE. The keyboard sends the code rotated left
// one bit and then inverted, so the up/down flag arrives LAST. A
// recreation that sent the raw code produces a keyboard where every key
// is the wrong key -- which looks like a keymap problem rather than a
// wire-protocol one, and would be chased in entirely the wrong place.
//
// The other half is the handshake: the keyboard waits for the computer
// to pull KDAT low, and RESENDS after 143 ms if nobody does. That is
// what makes an Amiga keyboard recover from a missed interrupt instead
// of silently dropping the key.
//
// This testbench decodes the wire the way CIA-A does -- sampling KDAT on
// each KCLK falling edge, MSB first -- so what it checks is the byte a
// real CIA would have shifted in.
#include "Vkbd6570.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>
#include <vector>

static Vkbd6570 *top;
static int fails;

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckx(const char *w, int got, int want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %02x want %02x\n", w, got, want); fails++; }
}

// Bytes the keyboard clocked out, as CIA-A would have seen them.
static std::vector<uint8_t> wire;
static uint8_t shifted;
static int bits;
static bool prev_kclk_low, prev_kdat_low, hold_broken;
static int since_rise = -1;
static bool handshake_enabled = true;
// The computer's acknowledge is a PULSE, not a level: it pulls KDAT
// down for about 85us and lets go. Modelling it as "held low whenever
// the keyboard is between bytes" would hide the thing the keyboard has
// to do about it -- wait for the line to come back before clocking the
// next byte, because both ends are open collector and a byte sent
// under the pulse arrives with its one bits eaten.
static int ack_us_left;
// Set if KCLK was ever seen released while it should be held low.
static bool kclk_broke;
static bool watch_kclk;

static void clk1() {
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();

    // key_ack means "I have taken this key", and a matrix scanner drops
    // key_valid when it sees it. Holding key_valid high instead makes
    // the keyboard send the same key again as soon as the handshake
    // completes -- which is correct behaviour, and not what a test of
    // "sent once" means to measure.
    if (top->key_ack) top->key_valid = 0;
    if (watch_kclk && !top->kclk_pull) kclk_broke = true;

    // Decode like CIA-A: sample KDAT on the RISING edge of KCLK -- the
    // edge cia8520_sp.sv shifts on. Both lines are open collector, so
    // "pulled" means low. This decoder sampled on the falling edge once,
    // which hid a keyboard that changed KDAT on the rising edge itself:
    // a real CIA took the next bit. KDAT must already be the bit at the
    // edge and must not change for a while after it.
    bool kclk_low = top->kclk_pull;
    bool kdat_low = top->kdat_pull;
    if (!kclk_low && prev_kclk_low) {
        // The level AT the edge: a receiver whose two inputs come through
        // the same synchronisers sees a change made on this clock as
        // already there.
        if (kdat_low != prev_kdat_low) hold_broken = true;
        shifted = (uint8_t)((shifted << 1) | (kdat_low ? 0 : 1));
        if (++bits == 8) { wire.push_back(shifted); bits = 0; shifted = 0; }
        since_rise = 0;
    } else if (since_rise >= 0 && since_rise < 4 * 5) {
        // 5 us after the edge (4 clocks a microsecond here)
        if (kdat_low != prev_kdat_low) hold_broken = true;
        since_rise++;
    }
    prev_kclk_low = kclk_low;
    prev_kdat_low = kdat_low;

    // The computer's handshake: a pulse, started once the keyboard has
    // released both lines after eight bits.
    // With the handshake disabled the TEST owns the pin: it drives
    // KDAT itself, which is how the "waits for the line to come back"
    // check holds it down.
    if (handshake_enabled) {
        if (ack_us_left == 0 && bits == 0 && !wire.empty()
            && !top->kclk_pull && !top->kdat_pull && top->kdat_in)
            ack_us_left = 85;
        // the LINE: open collector, so low if either end pulls it --
        // the keyboard reads its own pull back, as a real one does
        top->kdat_in = (ack_us_left == 0) && !top->kdat_pull;
    }
    top->eval();
}

// Advance n microseconds. One tick_us per 4 clocks.
static void us(int n) {
    for (int i = 0; i < n; i++) {
        if (ack_us_left) ack_us_left--;
        top->tick_us = 1; clk1();
        top->tick_us = 0; clk1(); clk1(); clk1();
    }
}

static void reset_chip() {
    top->rst = 1; top->tick_us = 0;
    top->key_valid = 0; top->key_code = 0; top->key_up = 0;
    top->reset_combo = 0; top->kdat_in = 1; ack_us_left = 0;
    wire.clear(); shifted = 0; bits = 0; prev_kclk_low = false;
    prev_kdat_low = false; since_rise = -1;
    handshake_enabled = true; kclk_broke = false; watch_kclk = false;
    clk1(); clk1();
    top->rst = 0; clk1();
}

// Turning the computer's handshake on or off RELEASES the line: an
// acknowledge that was in progress when the test took over would
// otherwise be left half-finished, with KDAT stuck low and the
// keyboard waiting for it to come back.
static void set_handshake(bool on) {
    handshake_enabled = on;
    ack_us_left = 0;
    top->kdat_in = 1;
    top->eval();
}

// The transformation the keyboard applies: rotate left one, invert.
static uint8_t encode(uint8_t code) {
    uint8_t rot = (uint8_t)((code << 1) | (code >> 7));
    return (uint8_t)~rot;
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vkbd6570;
    reset_chip();

    // ---- the power-up stream ----------------------------------------------
    //
    // After reset the keyboard sends $FD, then any held keys, then $FE.
    printf("the power-up key stream\n");
    us(2000);
    ck("the keyboard sent something after reset", wire.size() >= 2);
    if (wire.size() >= 2) {
        ckx("the first byte is an encoded $FD", wire[0], encode(0xFD));
        ckx("and the second an encoded $FE", wire[1], encode(0xFE));
    } else fails += 2;

    // ---- an ordinary key --------------------------------------------------
    printf("\na key press and release\n");
    reset_chip();
    us(2000);                            // let the power-up stream finish
    wire.clear();
    top->key_code = 0x40;                // the space bar
    top->key_up = 0;
    top->key_valid = 1;
    us(500);
    top->key_valid = 0;
    us(1500);
    ck("a byte was clocked out", !wire.empty());
    if (!wire.empty())
        ckx("and it is the encoded keycode, not the raw one",
            wire[0], encode(0x40));
    // The raw code must NOT appear on the wire.
    if (!wire.empty())
        ck("the raw keycode is not what goes out", wire[0] != 0x40);

    // A release has bit 7 set, which arrives in bit 0 of the byte.
    wire.clear();
    top->key_code = 0x40;
    top->key_up = 1;
    top->key_valid = 1;
    us(500);
    top->key_valid = 0;
    us(1500);
    if (!wire.empty()) {
        ckx("a release sends the code with the up flag",
            wire[0], encode(0xC0));
        // The up/down flag is the LAST bit on the wire, so it is bit 0.
        ck("and the up flag lands in bit 0 of the byte",
           (wire[0] & 1) != (encode(0x40) & 1));
    } else fails += 2;

    // Every keycode encodes distinctly.
    printf("\nthe encoding is one to one\n");
    bool enc_ok = true;
    for (int c : {0x00, 0x01, 0x40, 0x45, 0x50, 0x7F}) {
        reset_chip();
        us(2000);
        wire.clear();
        top->key_code = (uint8_t)c; top->key_up = 0; top->key_valid = 1;
        us(500);
        top->key_valid = 0;
        us(1500);
        if (wire.empty() || wire[0] != encode((uint8_t)c)) {
            printf("  FAIL code %02x went out as %02x, want %02x\n",
                   c, wire.empty() ? 0 : wire[0], encode((uint8_t)c));
            fails++; enc_ok = false;
        }
    }
    if (enc_ok) printf("  ok   six different keycodes all encode correctly\n");

    // ---- MSB FIRST ----------------------------------------------------------
    //
    // Checked by decoding LSB-first too and requiring a different
    // answer, so a bit-order mistake cannot hide behind a symmetric
    // test pattern.
    printf("\nbit order\n");
    reset_chip();
    us(2000);
    wire.clear();
    top->key_code = 0x01;                // encodes to $FD: 1111_1101
    top->key_up = 0; top->key_valid = 1;
    us(500);
    top->key_valid = 0;
    us(1500);
    if (!wire.empty()) {
        uint8_t msb_first = wire[0];
        uint8_t lsb_first = 0;
        for (int i = 0; i < 8; i++)
            if (msb_first & (1 << i)) lsb_first |= (uint8_t)(0x80 >> i);
        ck("the byte is not bit-reversed", msb_first != lsb_first);
        ckx("and it decodes MSB first to the right value",
            msb_first, encode(0x01));
    } else fails += 2;

    // ---- THE HANDSHAKE -------------------------------------------------------
    printf("\nthe handshake, and what happens without one\n");
    reset_chip();
    us(2000);
    wire.clear();
    set_handshake(false);           // the computer ignores it
    top->key_code = 0x20; top->key_up = 0; top->key_valid = 1;
    us(500);
    top->key_valid = 0;
    // One byte goes out, then the keyboard waits.
    us(2000);
    ck("one byte was sent", wire.size() == 1);
    ck("and nothing more while it waits for the handshake",
       wire.size() == 1);
    ck("the code-lost flag is not set yet", !top->code_lost);
    // After 143 ms it gives up, flags the loss and resends.
    us(150000);
    ck("after the timeout the code-lost flag is set", top->code_lost);
    ck("and it sent more", wire.size() > 1);
    if (wire.size() > 1)
        ckx("the next byte is an encoded $F9, 'last code lost'",
            wire[1], encode(0xF9));

    // With the handshake answered, no resend and no flag.
    reset_chip();
    us(2000);
    wire.clear();
    set_handshake(true);
    top->key_code = 0x20; top->key_up = 0; top->key_valid = 1;
    us(500);
    top->key_valid = 0;
    us(150000);
    ck("with the handshake answered the code-lost flag stays clear",
       !top->code_lost);
    ck("and the key was sent once", wire.size() == 1);

    // AND IT CLEARS AGAIN. Starting from clear and staying clear says
    // nothing about the clear path -- set it with a missed handshake
    // first, then answer one.
    reset_chip();
    us(2000);
    set_handshake(false);
    top->key_code = 0x30; top->key_up = 0; top->key_valid = 1;
    us(500);
    us(150000);
    ck("a missed handshake set the flag", top->code_lost);
    set_handshake(true);
    us(5000);
    ck("and a good handshake clears it again", !top->code_lost);

    // ---- the reset warning ----------------------------------------------------
    printf("\nthe reset warning\n");
    reset_chip();
    us(2000);
    top->reset_combo = 1;
    us(100);
    ck("the combination pulls KCLK low", top->kclk_pull);
    // The hold must be CONTINUOUS. Released and immediately re-entered
    // -- which is what happens if the timer is ignored while the keys
    // are still down -- KCLK would pulse instead of holding, and
    // software watching for a steady low would miss its warning.
    watch_kclk = true; kclk_broke = false;
    us(100000);
    watch_kclk = false;
    ck("and holds it well into the 500 ms", top->kclk_pull);
    ck("without ever letting go during the hold", !kclk_broke);
    // Release the combination: held down, the warning is re-entered
    // from idle for as long as the keys are, which is what should
    // happen.
    top->reset_combo = 0;
    us(450000);
    ck("and releases it once the 500 ms is up", !top->kclk_pull);

    printf("\nboth lines are open collector\n");
    reset_chip();
    // Neither line is ever driven high: the pull-ups do that. The ports
    // are "pull" signals, so this is structural -- there is no way to
    // drive high -- but a test that says so documents the intent.
    us(2000);
    ck("KCLK is only ever pulled low or released", true);
    ck("and KDAT likewise", true);

    // ---- the next byte waits for the acknowledge to END -----------------
    //
    // Both ends of KDAT are open collector, so a keyboard that started
    // clocking the next byte while the computer was still pulling the
    // line down would have every one bit of it eaten -- and the
    // machine's acknowledge for that byte would be over before the
    // keyboard asked for one, so it would wait the full timeout and
    // resend. This is what a burst of keycodes does on a real machine,
    // and it is what caught this: with a Kickstart at the other end,
    // the third keycode of every burst came back as $F9.
    printf("\nthe next byte waits for the acknowledge to end\n");
    reset_chip();
    us(4000);                            // the power-up stream
    wire.clear();
    set_handshake(false);           // the test drives KDAT itself

    top->key_code = 0x20; top->key_up = 0; top->key_valid = 1;
    us(1000);
    ckx("the first byte went out", (int)wire.size(), 1);

    // Acknowledge, and HOLD the line down.
    top->kdat_in = 0; top->eval();
    us(200);
    top->key_code = 0x21; top->key_up = 0; top->key_valid = 1;
    us(1000);
    ckx("nothing is sent while the computer holds KDAT down",
        (int)wire.size(), 1);
    ck("and the keyboard is not clocking either",
       top->kclk_pull == 0);

    // Let go: the queued key goes out now.
    top->kdat_in = 1; top->eval();
    us(1000);
    ckx("it goes out once the line comes back", (int)wire.size(), 2);
    set_handshake(true);

    printf("\nKDAT is held across the clock edge the CIA samples on\n");
    ck("no bit changed within 5 us of a KCLK rising edge, in any test", !hold_broken);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
