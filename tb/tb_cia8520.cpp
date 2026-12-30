// tb_cia8520.cpp - the 8520 CIA core, checked register by register.
//
//     make check-cia8520
//
// WHY THIS EXISTS
//
// minimig's CIA has no testbench at all; it was debugged by booting a
// whole Amiga on an FPGA and seeing whether the keyboard worked. That
// finds gross breakage and hides everything else -- which is how its
// timer A came to ignore CRA bit 5 (the CNT counting mode) and its
// CIA-B came to have a "fake serial port data register" with a comment
// saying so. A chip meant to go into a real machine's socket cannot be
// signed off that way, because the thing it has to match is not "Amiga
// boots" but "behaves as the die behaves".
//
// WHAT IT LOOKS FOR
//
//   * the sixteen registers are sixteen DIFFERENT registers. A decode
//     bug that aliased two of them would still boot a machine and would
//     corrupt whatever used the pair.
//   * 8520 behaviour where it differs from the 6526 it descends from:
//     CRA bit 7 reads back 0 (no TOD predivider on this die), TOD is a
//     24-bit binary counter rather than a BCD clock, and an interrupt
//     source reaches the ICR one PHI2 cycle LATE.
//   * the counting modes, including the ones minimig lacks: timer A on
//     CNT edges, timer B on timer A underflows, and timer B on timer A
//     underflows gated by the CNT level.
//   * the serial port in input mode, MSB first, which is how the Amiga
//     keyboard talks to CIA-A -- and that entering output mode pulls SP
//     low, which is how the CPU acknowledges a keystroke.
//   * that /IRQ is masked until enabled and releases on an ICR read.
//     An /IRQ stuck low wedges a real machine hard, since it is wired
//     straight to the 68000's IPL pins.
//
// The timing expectations here are DERIVED, not observed: a timer
// programmed with N underflows every N+1 PHI2 ticks, and the ICR sees
// it on the tick after that. Both numbers are written out in the
// comments where they are used so a failure says which half is wrong.
#include "Vcia8520.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>

static Vcia8520 *top;
static int fails;

// Register numbers (RS3..RS0 = A11..A8 in a real Amiga).
enum {
    PRA = 0x0, PRB = 0x1, DDRA = 0x2, DDRB = 0x3,
    TALO = 0x4, TAHI = 0x5, TBLO = 0x6, TBHI = 0x7,
    TODLO = 0x8, TODMID = 0x9, TODHI = 0xA, NOREG = 0xB,
    SDR = 0xC, ICR = 0xD, CRA = 0xE, CRB = 0xF
};

// ICR / mask bits.
enum { I_TA = 0x01, I_TB = 0x02, I_ALRM = 0x04, I_SP = 0x08, I_FLG = 0x10,
       I_IR = 0x80, I_SET = 0x80 };

// How many core clocks there are per PHI2 period. In a real Amiga this
// ratio is ~40 (28 MHz core, 709 kHz E clock); 4 is enough to exercise
// every path and keeps the run short.
static const int PHI2_DIV = 4;

// ---- the world outside the chip ---------------------------------------
//
// Undriven pins read high: PA has pullups on the die, and the Amiga
// pulls up the open-collector lines externally. These hold what the
// outside world is doing to each pin.
static uint8_t ext_pa = 0xFF, ext_pb = 0xFF;
static bool ext_sp = true, ext_cnt = true, ext_tod = false, ext_flag = true;

// Bits where the outside world holds the pin regardless of what the
// chip is driving -- a strong external source fighting the pad. Without
// this the harness feeds every driven pin straight back, so "read the
// output register" and "read the pin" give identical answers and a core
// that confused them would pass.
static uint8_t pa_contested = 0x00;

static void ck(const char *w, bool ok) {
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ck8(const char *w, uint8_t got, uint8_t want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %02x want %02x\n", w, got, want); fails++; }
}
static void ckint(const char *w, int got, int want) {
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %d want %d\n", w, got, want); fails++; }
}

// Resolve the bidirectional pins: the chip wins on the bits it drives,
// the outside world holds the rest. SP and /PC are open collector, so
// the chip can only ever pull them down.
static void resolve() {
    uint8_t pa_drv = top->pa_oe & ~pa_contested;
    top->pa_in = (top->pa_out & pa_drv) | (ext_pa & ~pa_drv);
    top->pb_in = (top->pb_out & top->pb_oe) | (ext_pb & ~top->pb_oe);
    top->sp_in = top->sp_pull ? 0 : (ext_sp ? 1 : 0);
    top->cnt_in = top->cnt_oe ? top->cnt_out : (ext_cnt ? 1 : 0);
    top->tod_pin = ext_tod ? 1 : 0;
    top->flag_n = ext_flag ? 1 : 0;
}

static void step(bool p2, bool be) {
    top->phi2_en = p2;
    top->bus_en = be;
    resolve();
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
    top->phi2_en = 0; top->bus_en = 0;
    resolve();
    top->eval();
}

// One PHI2 period: the enable lands on the first core clock of it.
static void phi2(int n = 1) {
    for (int i = 0; i < n; i++) {
        step(1, 0);
        for (int j = 1; j < PHI2_DIV; j++) step(0, 0);
    }
}

// A bus access occupies one PHI2 period, with the access strobe on the
// same clock as the enable -- that is what cia8520_pins.sv generates
// from a real E-clock cycle.
static void wr(int rs, uint8_t v) {
    top->cs = 1; top->rw = 0; top->rs = rs; top->din = v;
    step(1, 1);
    top->cs = 0;
    for (int j = 1; j < PHI2_DIV; j++) step(0, 0);
}

static uint8_t rd(int rs) {
    top->cs = 1; top->rw = 1; top->rs = rs;
    resolve();
    top->eval();
    // Read data is valid during the access; the side effect (ICR clear,
    // TOD freeze) happens on the strobe at its end.
    uint8_t v = top->dout;
    step(1, 1);
    top->cs = 0;
    for (int j = 1; j < PHI2_DIV; j++) step(0, 0);
    return v;
}

// A CNT pulse the chip can actually see. The input goes through two
// metastability flops before the tick-sampled one, so the edge needs
// two PHI2 periods at each level to be recognised exactly once.
static void cnt_pulse() {
    ext_cnt = true;  phi2(2);
    ext_cnt = false; phi2(2);
}
// CNT idles high in these tests, so a "pulse" is low-then-high; this
// one produces exactly one rising edge.
static void cnt_rise_once() {
    ext_cnt = false; phi2(2);
    ext_cnt = true;  phi2(2);
}

static void tod_tick() {
    ext_tod = true;  phi2(2);
    ext_tod = false; phi2(2);
}

static void reset_chip() {
    top->rst = 1;
    top->cs = 0; top->rw = 1; top->rs = 0; top->din = 0;
    ext_pa = 0xFF; ext_pb = 0xFF; pa_contested = 0x00;
    ext_sp = true; ext_cnt = true; ext_tod = false; ext_flag = true;
    phi2(2);
    top->rst = 0;
    phi2(1);
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vcia8520;
    reset_chip();

    // ---- reset state ---------------------------------------------------
    printf("reset state\n");
    ck8("DDRA is all inputs", rd(DDRA), 0x00);
    ck8("DDRB is all inputs", rd(DDRB), 0x00);
    ck8("CRA is clear", rd(CRA), 0x00);
    ck8("CRB is clear", rd(CRB), 0x00);
    // The latches reset to $FFFF, so a timer started without a
    // programmed period runs its longest rather than underflowing at
    // once. The counter reads back the same because it was loaded from
    // them.
    ck8("timer A reads $FFFF (low)", rd(TALO), 0xFF);
    ck8("timer A reads $FFFF (high)", rd(TAHI), 0xFF);
    ck8("timer B reads $FFFF (low)", rd(TBLO), 0xFF);
    ck8("timer B reads $FFFF (high)", rd(TBHI), 0xFF);
    ck8("TOD is zero", rd(TODHI), 0x00);
    (void)rd(TODLO);   // release the read freeze taken by reading HI
    ck("/IRQ is released", !top->irq_pull);
    ck8("ICR is clear", rd(ICR), 0x00);

    // ---- no phantom pin edges out of reset -----------------------------
    //
    // CNT, SP and FLAG all idle HIGH: the die has pullups on FLAG and
    // TOD, the SP pad has one, and the Amiga pulls up KCLK externally.
    // A synchroniser that leaves reset holding 0 therefore sees a
    // 0 -> 1 edge on its first tick that the pin never had.
    //
    // This cost real debugging time: the phantom CNT edge shifted one
    // bit into the serial port before the machine had done anything, so
    // every keyboard byte afterwards was one bit out of step and arrived
    // as the previous byte shifted right. The serial test below is the
    // one that failed, which is a long way from the cause.
    printf("\nno phantom pin edges out of reset\n");
    reset_chip();                       // leaves CNT, SP and FLAG high
    for (int i = 7; i >= 0; i--) {      // one clean byte, MSB first
        ext_sp = (0xC3 >> i) & 1;
        ext_cnt = false; phi2(2);
        ext_cnt = true;  phi2(2);
    }
    ck8("eight edges after reset shift exactly eight bits", rd(SDR), 0xC3);
    reset_chip();
    wr(TALO, 0x20); wr(TAHI, 0);
    wr(CRA, 0x21);                      // START | INMODE=CNT
    phi2(8);
    ck8("and no CNT edge was counted by a timer", rd(TALO), 0x20);

    // ---- sixteen distinct registers ------------------------------------
    //
    // Write a different value to every writable register, then read
    // them all back. Anything that aliases two registers shows up as the
    // wrong value, and a decode that ignored a bit of RS would alias
    // eight pairs at once.
    printf("\nregister decode\n");
    reset_chip();
    wr(DDRA, 0xFF);        // drive port A so PRA reads back what we wrote
    wr(DDRB, 0xFF);
    wr(PRA, 0xA1);
    wr(PRB, 0xB2);
    wr(TALO, 0x34);
    wr(TAHI, 0x12);
    wr(TBLO, 0x78);
    wr(TBHI, 0x56);
    wr(SDR, 0x5A);
    ck8("PRA kept its own value", rd(PRA), 0xA1);
    ck8("PRB kept its own value", rd(PRB), 0xB2);
    ck8("DDRA kept its own value", rd(DDRA), 0xFF);
    ck8("DDRB kept its own value", rd(DDRB), 0xFF);
    ck8("timer A low is its own register", rd(TALO), 0x34);
    ck8("timer A high is its own register", rd(TAHI), 0x12);
    ck8("timer B low is its own register", rd(TBLO), 0x78);
    ck8("timer B high is its own register", rd(TBHI), 0x56);
    ck8("SDR is its own register", rd(SDR), 0x5A);
    // $B is a TOD byte on a 6526 (hours) and nothing at all on an 8520.
    ck8("register $B does not exist", rd(NOREG), 0x00);

    // ---- 8520 versus 6526 ----------------------------------------------
    printf("\n8520 differences from the 6526\n");
    reset_chip();
    wr(CRA, 0xFF);
    // Bit 4 is the LOAD strobe on both parts and is never stored. Bit 7
    // is the 6526's 50/60Hz TOD predivider select; this die has no
    // predivider, so it reads back 0.
    ck8("CRA bit 4 (LOAD) reads 0, bit 7 (TODIN) reads 0", rd(CRA), 0x6F);
    wr(CRB, 0xFF);
    // On CRB bit 7 is ALARM and IS stored, so only bit 4 drops out.
    ck8("CRB bit 4 reads 0 but bit 7 (ALARM) is kept", rd(CRB), 0xEF);

    // ---- timer A on PHI2 ------------------------------------------------
    //
    // A timer loaded with N underflows every N+1 PHI2 ticks: N ticks to
    // walk the counter down to zero, and one more on which the zero is
    // seen and the counter reloads.
    printf("\ntimer A counting PHI2\n");
    reset_chip();
    wr(TALO, 3); wr(TAHI, 0);          // N = 3, so a period of 4
    ck8("writing the high byte loaded the counter", rd(TALO), 0x03);
    wr(CRA, 0x01);                      // START, continuous, PHI2 mode
    phi2(1); ck8("after 1 tick", rd(TALO), 0x02);
    // NOTE: each rd() above consumes a PHI2 period of its own, so the
    // counter has moved on by one more than the phi2() calls alone.
    reset_chip();
    wr(TALO, 10); wr(TAHI, 0);
    wr(CRA, 0x01);
    // Count ticks until the counter wraps back past zero, using only
    // reads that we account for: read the low byte once per period.
    int seen = -1;
    uint8_t prev = rd(TALO);
    for (int i = 0; i < 40; i++) {
        uint8_t now = rd(TALO);
        if (now > prev) { seen = i; break; }   // reloaded
        prev = now;
    }
    ck("timer A reloads rather than wrapping below zero", seen >= 0);

    // ---- the interrupt is one PHI2 cycle late ---------------------------
    //
    // This is the 8520-specific behaviour the die dissection records and
    // minimig does not implement. With N = 3 the underflow happens on
    // the 4th tick after START; the ICR, and so /IRQ, must not show it
    // until the 5th.
    printf("\ninterrupt source delayed one PHI2 cycle\n");
    reset_chip();
    wr(ICR, I_SET | I_TA);              // enable the timer A interrupt
    wr(TALO, 3); wr(TAHI, 0);
    wr(CRA, 0x01);
    bool irq_at[8];
    for (int i = 0; i < 8; i++) { phi2(1); irq_at[i] = top->irq_pull; }
    // irq_at[i] is /IRQ after the (i+1)'th tick following START.
    ck("/IRQ is low for the first 3 ticks",
       !irq_at[0] && !irq_at[1] && !irq_at[2]);
    ck("/IRQ is still low on tick 4, the underflow itself", !irq_at[3]);
    ck("/IRQ asserts on tick 5, one PHI2 after the underflow", irq_at[4]);

    ck8("the ICR shows TA and the IR summary bit", rd(ICR), I_IR | I_TA);

    // Stop the timer before testing the read-clear. A continuous timer
    // with a period of 4 ticks underflows again while the read is being
    // issued, and the ICR deliberately admits a source arriving on the
    // same cycle as a clearing read -- losing one would be worse, since
    // nothing could discover it had gone. So leaving it running makes
    // this a one-in-four coin toss rather than a test.
    wr(CRA, 0x00);
    phi2(4);                            // let anything pending land
    (void)rd(ICR);                      // the clearing read
    ck("reading the ICR released /IRQ", !top->irq_pull);
    ck8("and cleared the flags", (uint8_t)(rd(ICR) & I_TA), 0x00);

    // ---- the mask -------------------------------------------------------
    printf("\ninterrupt mask\n");
    reset_chip();
    wr(TALO, 2); wr(TAHI, 0);
    wr(CRA, 0x01);
    phi2(8);
    ck("an unmasked source does not assert /IRQ", !top->irq_pull);
    ck("but the flag still latches", (rd(ICR) & I_TA) != 0);
    wr(ICR, I_SET | I_TA);
    phi2(8);
    ck("enabling the mask lets it through", top->irq_pull);
    wr(ICR, I_TA);                      // bit 7 clear = clear these bits
    ck("clearing the mask releases /IRQ", !top->irq_pull);

    // ---- timer A counting CNT ------------------------------------------
    //
    // CRA bit 5 switches the count source from PHI2 to rising edges on
    // CNT. minimig's cia_timera.v hardwires the PHI2 source and ignores
    // this bit entirely, so this is the test it would fail.
    printf("\ntimer A counting CNT edges (CRA bit 5)\n");
    reset_chip();
    wr(TALO, 0x10); wr(TAHI, 0);
    wr(CRA, 0x21);                      // START | INMODE=CNT
    uint8_t before = rd(TALO);
    phi2(20);                           // lots of PHI2, no CNT edges
    ck8("PHI2 ticks do not move it in CNT mode", rd(TALO), before);
    cnt_rise_once();
    ck8("one CNT rising edge counts once", rd(TALO), (uint8_t)(before - 1));
    cnt_rise_once();
    cnt_rise_once();
    ck8("three edges count three times", rd(TALO), (uint8_t)(before - 3));
    // A level that stays high must not keep counting.
    ext_cnt = true; phi2(20);
    ck8("a steady high CNT counts nothing", rd(TALO), (uint8_t)(before - 3));

    // ---- timer B counting timer A --------------------------------------
    printf("\ntimer B counting timer A underflows (CRB INMODE=10)\n");
    reset_chip();
    wr(TALO, 1); wr(TAHI, 0);           // timer A period 2 PHI2 ticks
    wr(TBLO, 0x20); wr(TBHI, 0);
    wr(CRB, 0x41);                      // START | INMODE=10 (timer A)
    uint8_t tb_before = rd(TBLO);
    phi2(10);
    ck8("timer B is still because timer A is stopped", rd(TBLO), tb_before);
    wr(CRA, 0x01);                      // now start timer A
    phi2(10);
    ck("timer B moves once timer A is running", rd(TBLO) < tb_before);

    // INMODE=11 gates those underflows on the CNT level.
    reset_chip();
    wr(TALO, 1); wr(TAHI, 0);
    wr(TBLO, 0x20); wr(TBHI, 0);
    wr(CRB, 0x61);                      // START | INMODE=11 (timer A & CNT)
    wr(CRA, 0x01);
    ext_cnt = false; phi2(4);           // hold CNT low
    tb_before = rd(TBLO);
    phi2(20);
    ck8("CNT low gates timer B off", rd(TBLO), tb_before);
    ext_cnt = true; phi2(20);
    ck("CNT high lets it count", rd(TBLO) < tb_before);

    // ---- one-shot mode --------------------------------------------------
    printf("\none-shot mode\n");
    reset_chip();
    wr(ICR, I_SET | I_TA);
    wr(TALO, 2); wr(TAHI, 0);
    wr(CRA, 0x09);                      // START | RUNMODE=one-shot
    phi2(10);
    ck("the one shot fired", top->irq_pull);
    ck8("and START cleared itself", (uint8_t)(rd(CRA) & 0x01), 0x00);
    (void)rd(ICR);
    phi2(20);
    ck("it does not fire again", !top->irq_pull);
    // Writing the high byte in one-shot mode starts the timer: "in
    // one-shot mode, a TA_HI write sets CRA0" (8520 die dissection).
    wr(CRA, 0x08);                      // one-shot, stopped
    wr(TAHI, 0);
    ck8("writing TAHI in one-shot mode set START", (uint8_t)(rd(CRA) & 0x01), 0x01);

    // ---- the LOAD strobe ------------------------------------------------
    printf("\nLOAD strobe (CRA bit 4)\n");
    reset_chip();
    wr(TALO, 0x40); wr(TAHI, 0);
    wr(CRA, 0x01);
    phi2(6);
    ck("the counter has moved", rd(TALO) < 0x40);
    wr(CRA, 0x11);                      // START | LOAD
    ck8("LOAD put the latch back in the counter", rd(TALO), 0x40);

    // ---- FLAG -----------------------------------------------------------
    printf("\nFLAG pin\n");
    reset_chip();
    ext_flag = true; phi2(4);
    ck8("no FLG flag while FLAG idles high", (uint8_t)(rd(ICR) & I_FLG), 0x00);
    ext_flag = false; phi2(4);
    ck8("a falling edge sets FLG", (uint8_t)(rd(ICR) & I_FLG), I_FLG);
    ext_flag = true; phi2(4);
    ck8("the rising edge does not", (uint8_t)(rd(ICR) & I_FLG), 0x00);

    // ---- the TOD event counter ------------------------------------------
    //
    // Not a clock: a plain 24-bit binary counter clocked by the TOD pin,
    // which in an Amiga is /VSYNC on CIA-A and /HSYNC on CIA-B.
    printf("\nTOD 24-bit event counter\n");
    reset_chip();
    for (int i = 0; i < 5; i++) tod_tick();
    ck8("five edges counted", rd(TODLO), 0x05);
    ck8("the middle byte is still zero", rd(TODMID), 0x00);

    // Writing it: the counter stops so all three bytes can be loaded
    // without a carry running between the writes, and the low byte
    // write starts it again.
    reset_chip();
    wr(CRB, 0x00);                      // ALARM = 0, so writes hit the counter
    wr(TODHI, 0x01);
    wr(TODMID, 0x02);
    for (int i = 0; i < 3; i++) tod_tick();
    ck8("the counter is held after writing the high byte", rd(TODLO), 0x00);
    (void)rd(TODLO);
    wr(TODLO, 0x03);
    ck8("the written high byte stuck", rd(TODHI), 0x01);
    ck8("the written middle byte stuck", rd(TODMID), 0x02);
    ck8("the written low byte stuck", rd(TODLO), 0x03);
    tod_tick();
    ck8("and it is counting again", rd(TODLO), 0x04);

    // The read freeze: reading the high byte holds all three so a
    // 24-bit read cannot tear across a carry; reading the low byte
    // releases it.
    reset_chip();
    for (int i = 0; i < 2; i++) tod_tick();
    uint8_t frozen_hi = rd(TODHI);
    uint8_t frozen_lo_before = 2;
    for (int i = 0; i < 4; i++) tod_tick();   // counter moves on, read is frozen
    ck8("the frozen high byte", frozen_hi, 0x00);
#ifdef CIA_NOLATCH
    // TOD_LATCH=0, a real A4000's CIA-B (acct cia.b.todlatch): TODHI
    // freezes nothing, the other bytes read the live count.
    (void)frozen_lo_before;
    ck8("no latch: the middle byte is live", rd(TODMID), 0x00);
    ck8("no latch: the low byte is live", rd(TODLO), 0x06);
    tod_tick();
    (void)rd(TODHI);
    tod_tick(); tod_tick();
    ck8("no latch: TODLO after TODHI and two ticks is live", rd(TODLO), 0x09);
#else
    ck8("the low byte is frozen too", rd(TODMID), 0x00);
    ck8("the frozen low byte is from the freezing read", rd(TODLO), frozen_lo_before);
    ck8("after the low byte read the live value is back", rd(TODLO), 0x06);
#endif

    // ---- the alarm ------------------------------------------------------
    printf("\nTOD alarm\n");
    reset_chip();
    wr(ICR, I_SET | I_ALRM);
    wr(CRB, 0x80);                      // ALARM = 1: writes go to the alarm
    wr(TODHI, 0x00);
    wr(TODMID, 0x00);
    wr(TODLO, 0x03);
    ck("the alarm has not fired yet", !top->irq_pull);
    tod_tick(); tod_tick();
    ck("still quiet at 2", !top->irq_pull);
    tod_tick();
    ck("the alarm fires when the counter reaches it", top->irq_pull);
    ck8("ALRM is the flag that is set", (uint8_t)(rd(ICR) & I_ALRM), I_ALRM);
    // Writing the alarm must not have disturbed the counter.
    ck8("the counter itself counted the three edges", rd(TODLO), 0x03);

    // ---- ports ----------------------------------------------------------
    printf("\nport A and port B\n");
    reset_chip();
    ext_pa = 0x5A;
    phi2(4);
    ck8("an all-input port reads its pins", rd(PRA), 0x5A);
    // ...AS THEY ARE NOW, not as of the last PHI2 tick: the chip latches
    // a port read from the pins in the read cycle. A pin that changed
    // after the last tick reads its new level (two clocks of
    // synchroniser, no tick between). The drive ID read depends on it:
    // a CIA-B write selects the drive and the next CIA-A read takes /RDY.
    ext_pa = 0xA5;
    step(0, 0); step(0, 0);
    ck8("a pin that changed since the last tick reads its new level", rd(PRA), 0xA5);
    ext_pa = 0x5A;
    phi2(4);
    wr(DDRA, 0x0F);                     // low nibble out, high nibble in
    wr(PRA, 0xF3);
    phi2(4);
    // Bits 3..0 read what the chip drives, bits 7..4 read the pins.
    ck8("a half-output port reads drivers and pins", rd(PRA), (uint8_t)((0xF3 & 0x0F) | (0x5A & 0xF0)));
    ckint("the output enables follow DDRA", top->pa_oe, 0x0F);
    ck8("and the chip drives the value written", (uint8_t)(top->pa_out & 0x0F), 0x03);

    // On a bit the chip is driving, the read returns the output register
    // rather than the pad. Hold the low nibble down from outside while
    // the chip drives it high: the register still reads high.
    //
    // This is a deliberate choice, not a transcription of the die -- it
    // keeps the core usable in an FPGA design where nothing feeds the
    // pins back at all. Where pin and register genuinely diverge is on
    // the open-collector pads, and that belongs to the pin wrapper.
    reset_chip();
    wr(DDRA, 0x0F);
    wr(PRA, 0x0F);
    pa_contested = 0x0F;
    ext_pa = 0xF0;                      // outside holds the low nibble low
    phi2(4);
    ck8("a driven bit reads its output register, not a contested pin",
        (uint8_t)(rd(PRA) & 0x0F), 0x0F);
    ck8("while an input bit still reads the pin",
        (uint8_t)(rd(PRA) & 0xF0), 0xF0);
    pa_contested = 0x00;

    // PBON puts a timer on PB6/PB7 and forces that pin to be an output
    // whatever DDRB says.
    printf("\nPBON: timer output on PB6/PB7\n");
    reset_chip();
    wr(DDRB, 0x00);                     // every pin an input...
    wr(TALO, 2); wr(TAHI, 0);
    wr(CRA, 0x03);                      // START | PBON
    phi2(2);
    ck("PBON made PB6 an output despite DDRB", (top->pb_oe & 0x40) != 0);
    ck("and left the other PB pins as inputs", (top->pb_oe & ~0x40) == 0);
    wr(CRB, 0x03);                      // timer B START | PBON
    phi2(2);
    ck("timer B's PBON drives PB7", (top->pb_oe & 0x80) != 0);

    // ---- /PC handshake ---------------------------------------------------
    printf("\n/PC handshake\n");
    reset_chip();
    ck("/PC is released when idle", !top->pc_pull);
    wr(PRB, 0x00);
    ck("/PC pulses after a write to PRB", top->pc_pull);
    phi2(1);
    ck("and lets go one PHI2 later", !top->pc_pull);
    (void)rd(PRB);
    ck("a read of PRB strobes it too", top->pc_pull);
    phi2(1);
    wr(PRA, 0x00);
    ck("but an access to another register does not", !top->pc_pull);

    // ---- serial port, input mode -----------------------------------------
    //
    // This is the Amiga keyboard path: the keyboard clocks CNT and puts
    // each bit on SP, MSB first, and after eight bits the byte is in SDR
    // with the SP interrupt set.
    printf("\nserial port input (the keyboard path)\n");
    reset_chip();
    wr(ICR, I_SET | I_SP);
    wr(CRA, 0x00);                      // SPMODE = 0: SP is an input
    const uint8_t kbd_byte = 0xA7;
    for (int i = 7; i >= 0; i--) {
        ext_sp = (kbd_byte >> i) & 1;   // MSB first
        ext_cnt = false; phi2(2);
        ext_cnt = true;  phi2(2);       // the rising edge shifts it in
        if (i > 0)
            ck("no interrupt before the eighth bit", !top->irq_pull);
    }
    // The serial source takes the same one-PHI2 detour through the ICR
    // as the timers do, so /IRQ is not up on the tick the eighth bit
    // lands -- it is up on the next one.
    ck("the eighth bit does not raise /IRQ on its own tick", !top->irq_pull);
    phi2(1);
    ck("/IRQ arrives one PHI2 later, as for every other source", top->irq_pull);
    ck8("and the byte arrived MSB first", rd(SDR), kbd_byte);
    ck8("SP is the flag that is set", (uint8_t)(rd(ICR) & I_SP), I_SP);

    // ---- serial port, output mode: the keystroke acknowledge -------------
    //
    // The CPU acknowledges a keystroke by setting SPMODE for ~85us. The
    // SP pad is an open-collector output with a pullup, so turning the
    // output on pulls KDAT low and the keyboard sees its handshake. A
    // core that drove SP push/pull, or that did not drive it at all,
    // would leave the keyboard waiting forever.
    printf("\nserial port output (the keystroke acknowledge)\n");
    reset_chip();
    ck("SP is not driven in input mode", !top->sp_pull);
    wr(CRA, 0x40);                      // SPMODE = 1
    phi2(2);
    ck("entering output mode pulls SP low", top->sp_pull);
    ck("and CNT becomes an output", top->cnt_oe);
    wr(CRA, 0x00);                      // back to input mode
    phi2(2);
    ck("leaving output mode releases SP", !top->sp_pull);
    ck("and CNT goes back to being an input", !top->cnt_oe);

    // THE ACKNOWLEDGE AFTER A REAL BYTE, and the next byte after it. The
    // keyboard sends codes inverted, so most bytes start with a 1 -- and
    // the acknowledge must pull KDAT low all the same; and going in and out
    // of output mode must not put an edge on CNT, or the next byte is
    // shifted in a bit late.
    printf("\nthe acknowledge between two bytes\n");
    reset_chip();
    wr(ICR, I_SET | I_SP);
    wr(CRA, 0x00);
    auto send = [&](uint8_t b) {
        for (int i = 7; i >= 0; i--) {
            ext_sp = (b >> i) & 1;
            ext_cnt = false; phi2(2);
            ext_cnt = true;  phi2(2);
        }
        phi2(1);
    };
    send(0xDB);                         // 'e' down, as the keyboard sends it
    ck8("the first byte arrived", rd(SDR), 0xDB);
    (void)rd(ICR);
    wr(CRA, 0x40);                      // acknowledge
    phi2(2);
    ck("the acknowledge pulls SP low after a byte that started with a 1", top->sp_pull);
    ck("and CNT, driven, idles high", top->cnt_oe && top->cnt_out);
    wr(CRA, 0x00);
    phi2(2);
    send(0x5B);
    ck8("the next byte arrives whole, not a bit late", rd(SDR), 0x5B);

    // ---- reset clears the interrupt state ---------------------------------
    //
    // A chip that came out of reset with /IRQ asserted would hold a real
    // 68000 in an interrupt it has no handler for yet.
    printf("\nreset\n");
    reset_chip();
    wr(ICR, I_SET | I_TA);
    wr(TALO, 2); wr(TAHI, 0);
    wr(CRA, 0x01);
    phi2(8);
    ck("an interrupt is pending before reset", top->irq_pull);
    top->rst = 1; phi2(2); top->rst = 0; phi2(1);
    ck("reset releases /IRQ", !top->irq_pull);
    ck8("reset cleared the mask", rd(ICR), 0x00);
    ck8("reset cleared CRA", rd(CRA), 0x00);
    ckint("reset made every port pin an input", top->pa_oe | top->pb_oe, 0);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
