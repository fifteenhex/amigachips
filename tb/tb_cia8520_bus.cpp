// tb_cia8520_bus.cpp - the 8520's 6800-style bus, driven the way a
// 68000 drives it.
//
//     make check-cia8520-bus
//
// WHY THIS EXISTS
//
// tb_cia8520.cpp drives the core through an idealised strobe. That
// proves the registers behave, and proves nothing about the thing a
// replacement chip has to get right: that an E-clock cycle with /VMA
// and R/W turns into exactly one access, and that the chip's internal
// time advances exactly once per E period.
//
// Both halves of that have a failure mode which boots an Amiga and then
// behaves strangely:
//
//   * more than one access strobe per E period makes every write happen
//     twice. Harmless for PRA, wrong for the TOD read freeze and the
//     /PC strobe, and fatal for an ICR read, which would clear
//     interrupts that arrived between the two strobes.
//   * more than one internal tick per E period makes every timer run
//     fast by that factor. The Amiga's timer.device calibrates itself
//     against this, so the machine would run with every delay wrong --
//     including the floppy step rate, which is how you destroy a drive.
//
// So the central test here counts E periods against a programmed timer
// and requires the ratio to be exactly one.
//
// THE E CLOCK. The 68000 divides its clock by ten and produces E with a
// 6-low, 4-high duty cycle. /VMA -- and so /CS -- is asserted during the
// high phase. Data is transferred while E is high and a write is taken
// as it falls.
#include "Vcia8520_bus.h"
#include "verilated.h"
#include <cstdio>
#include <cstdint>

static Vcia8520_bus *top;
static int fails;

enum { PRA = 0x0, PRB = 0x1, DDRA = 0x2, DDRB = 0x3,
       TALO = 0x4, TAHI = 0x5, TODLO = 0x8, TODHI = 0xA,
       SDR = 0xC, ICR = 0xD, CRA = 0xE, CRB = 0xF };
enum { I_TA = 0x01, I_IR = 0x80, I_SET = 0x80 };

// Core clocks per E phase. The real ratio is ~40 core clocks per E
// period; these are smaller to keep the run quick but still leave the
// two-flop synchronisers several clocks in each phase.
static const int E_LOW = 12, E_HIGH = 8;

static uint8_t ext_pa = 0xFF, ext_pb = 0xFF;
static bool ext_sp = true, ext_cnt = true, ext_tod = false, ext_flag = true;

// Data-bus observations, sampled on EVERY clock so a one-clock glitch
// cannot hide. The chip is allowed a few clocks to let go after E falls
// -- the bus signals come in through two-flop synchronisers, so the
// release cannot be instantaneous -- but it must be bounded, because
// anything still driving when Agnus takes the bus is a collision.
static bool oe_in_write, oe_unselected, oe_in_read;
static int  oe_after_fall;      // clocks d_oe stayed up after E fell
static bool watch_after_fall;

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

static void resolve() {
    top->pa_in = (top->pa_out & top->pa_oe) | (ext_pa & ~top->pa_oe);
    top->pb_in = (top->pb_out & top->pb_oe) | (ext_pb & ~top->pb_oe);
    top->sp_in = top->sp_pull ? 0 : (ext_sp ? 1 : 0);
    top->cnt_in = top->cnt_oe ? top->cnt_out : (ext_cnt ? 1 : 0);
    top->tod_pin = ext_tod ? 1 : 0;
    top->flag_n = ext_flag ? 1 : 0;
}

static bool in_read_phase, in_write_access, in_unselected;

static void clk1() {
    resolve();
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
    resolve(); top->eval();
    if (top->d_oe) {
        if (in_read_phase)   oe_in_read = true;
        if (in_write_access) oe_in_write = true;
        if (in_unselected)   oe_unselected = true;
        if (watch_after_fall) oe_after_fall++;
    } else if (watch_after_fall) {
        watch_after_fall = false;   // released; stop counting
    }
}

// One E period. `access` drives /CS low during the high phase.
// Returns the data the chip put on the bus, sampled mid-high-phase.
static uint8_t e_period(bool access, bool is_read, int rs, uint8_t wdata) {
    uint8_t got = 0;

    // ---- E low: the CPU sets up address and R/W, /CS is not yet valid
    top->e_clk = 0;
    top->cs_n = 1;
    top->rw = is_read ? 1 : 0;
    top->rs = rs;
    top->d_in = wdata;
    for (int i = 0; i < E_LOW; i++) clk1();

    // ---- E high: /VMA, and so /CS, is asserted
    top->e_clk = 1;
    if (access) top->cs_n = 0;
    in_read_phase   = (access && is_read);
    in_write_access = (access && !is_read);
    for (int i = 0; i < E_HIGH; i++) {
        clk1();
        if (i == E_HIGH / 2) got = top->d_out;   // the CPU latches here
    }
    in_read_phase = false;

    // ---- E falls: the write is taken, and the chip lets go of the bus
    top->e_clk = 0;
    if (access && is_read) { oe_after_fall = 0; watch_after_fall = true; }
    clk1();
    top->cs_n = 1;
    // Enough trailing clocks for the falling edge to get through both
    // synchroniser flops AND for the resulting tick to be applied. With
    // only two the period returned before the chip had ticked at all,
    // which made every timing check here read one period early.
    for (int i = 0; i < 5; i++) clk1();
    watch_after_fall = false;
    in_write_access = false;
    return got;
}

static void e_idle(int n = 1) {
    for (int i = 0; i < n; i++) {
        in_unselected = true;
        e_period(false, true, 0, 0);
        in_unselected = false;
    }
}
static void wr(int rs, uint8_t v) { e_period(true, false, rs, v); }
static uint8_t rd(int rs) { return e_period(true, true, rs, 0); }

static void reset_chip() {
    top->res_n = 0;
    top->e_clk = 0; top->cs_n = 1; top->rw = 1; top->rs = 0; top->d_in = 0;
    ext_pa = 0xFF; ext_pb = 0xFF;
    ext_sp = true; ext_cnt = true; ext_tod = false; ext_flag = true;
    e_idle(2);
    top->res_n = 1;
    e_idle(3);          // let the reset filter run out
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vcia8520_bus;
    reset_chip();

    // ---- an access actually works ---------------------------------------
    printf("6800-style accesses\n");
    wr(DDRA, 0xFF);
    wr(PRA, 0x96);
    ck8("a write then a read returns the value", rd(PRA), 0x96);
    wr(DDRB, 0xFF);
    wr(PRB, 0x69);
    ck8("and the other port is independent", rd(PRB), 0x69);
    ck8("PRA is unchanged by it", rd(PRA), 0x96);

    // ---- /CS gates the access -------------------------------------------
    //
    // An E period with /CS high is some other chip's cycle. Taking it
    // would make the CIA answer accesses meant for Paula or Gary.
    printf("\n/CS gates the access\n");
    uint8_t before = rd(PRA);
    e_period(false, false, PRA, 0x00);   // a write cycle, but not selected
    ck8("a write with /CS high does not land", rd(PRA), before);

    // ---- the data bus is driven only during a read -----------------------
    printf("\ndata bus direction\n");
    oe_in_read = oe_in_write = oe_unselected = false;
    (void)rd(PRA);
    ck("the bus is driven during a selected read", oe_in_read);
    // Two synchroniser flops plus the clock the release lands on; 4 is
    // the bound, and at 100 MHz that is 40 ns against a 1.4 us E phase.
    ck("and released within 4 clocks of E falling", oe_after_fall <= 4);

    wr(PRA, 0x96);
    ck("a write never drives the bus", !oe_in_write);
    in_unselected = true;
    e_period(false, true, PRA, 0);        // a read cycle, /CS high
    in_unselected = false;
    e_idle(2);
    ck("an unselected read never drives the bus", !oe_unselected);

    // ---- exactly one internal tick per E period --------------------------
    //
    // THE IMPORTANT ONE. A timer loaded with N underflows on the (N+1)'th
    // E period after START, and the ICR shows it one period after that.
    // If the chip ticked twice per E period every timer in the machine
    // would run at double speed.
    printf("\none internal tick per E period\n");
    reset_chip();
    wr(ICR, I_SET | I_TA);
    wr(TALO, 3); wr(TAHI, 0);
    wr(CRA, 0x01);                        // START, continuous, PHI2 mode
    bool irq_after[8];
    for (int i = 0; i < 8; i++) { e_idle(1); irq_after[i] = top->irq_pull; }
    // irq_after[i] is /IRQ requested after the (i+1)'th E period.
    ck("quiet for the first three E periods",
       !irq_after[0] && !irq_after[1] && !irq_after[2]);
    ck("the underflow is on the 4th E period, not before", !irq_after[3]);
    ck("and reaches the ICR on the 5th", irq_after[4]);

    // ---- one access strobe per E period -----------------------------------
    //
    // Checked through the /PC strobe, which is one PHI2 period long: it
    // must be asserted after the access and gone one period later. A
    // second strobe inside the same period would stretch or repeat it.
    printf("\none access strobe per E period\n");
    reset_chip();
    wr(DDRB, 0xFF);
    wr(PRB, 0x00);
    ck("/PC is pulled after an access to PRB", top->pc_pull);
    e_idle(1);
    ck("and released one E period later", !top->pc_pull);

    // Checked again through the TOD read freeze, which is a toggle: a
    // doubled strobe on a read of TODLO would release and re-take it.
    reset_chip();
    for (int i = 0; i < 3; i++) {         // three TOD edges
        ext_tod = true;  e_idle(2);
        ext_tod = false; e_idle(2);
    }
    ck8("TOD counted three edges", rd(TODLO), 0x03);
    (void)rd(TODHI);                      // freeze
    ext_tod = true; e_idle(2); ext_tod = false; e_idle(2);
    ck8("the frozen value held across another edge", rd(TODLO), 0x03);
    ck8("and the live value is back afterwards", rd(TODLO), 0x04);

    // ---- the reset filter --------------------------------------------------
    //
    // /RES on an A500 comes through glue logic from the keyboard and
    // bounces. A glitch shorter than the filter must not reset the chip,
    // or a machine would lose its CIA state at random.
    printf("\nreset filter\n");
    reset_chip();
    wr(DDRA, 0xFF);
    wr(PRA, 0x5A);
    top->res_n = 0;
    clk1(); clk1();                       // two clocks: well under the filter
    top->res_n = 1;
    e_idle(2);
    ck8("a two-clock glitch on /RES is ignored", rd(PRA), 0x5A);

    ext_pa = 0x3C;                        // something unlike the 0x5A above
    top->res_n = 0;
    e_idle(2);                            // a real reset, many clocks long
    top->res_n = 1;
    e_idle(3);
    // Reset clears DDRA, so the port stops driving 0x5A and goes back to
    // reading its pins. Reading 0x5A here would mean the reset had left
    // the port register and direction in place.
    ck8("a real reset stops the port driving and reads the pins", rd(PRA), 0x3C);
    ckint("and makes every pin an input", top->pa_oe | top->pb_oe, 0);

    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    delete top;
    return fails ? 1 : 0;
}
