/*
 * test_cia.c - does the LIBRARY work?
 *
 * Not where the chip is tested: that is tb/tb_cia8520.cpp, 106 checks
 * and 16 mutations against the core itself. This is the three things a
 * HOST gets wrong, each of which looks like "the chip is dead" from
 * inside an emulator and costs a day to find there:
 *
 *   * a register written through the C interface does not read back,
 *     because the access did not land on a PHI2 tick;
 *   * a timer does not count, because the host never gave the chip any
 *     clocks and only ticked it when software looked;
 *   * the interrupt line never comes back, because the host read it as
 *     a level when it is open collector.
 *
 * EVERY CHECK RUNS TWICE, over the core and over the DIP-40 part: the
 * same library calls, one driving cia8520.sv with an enable and the
 * other driving cia8520_pins.sv with an E clock and a chip select
 * through its pads. A difference between the two columns is a fault in
 * the pad layer, the bus interface or the host's idea of either -- and
 * there is nowhere else in this project where those three are checked
 * at all.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include <stdio.h>
#include "amigachips_cia.h"

static int fails;

static void ck(const char *what, int ok)
{
    printf(ok ? "  ok   %s\n" : "  FAIL %s\n", what);
    if (!ok) {
        fails++;
    }
}

static void ckx(const char *what, unsigned got, unsigned want)
{
    if (got == want) {
        printf("  ok   %s\n", what);
    } else {
        printf("  FAIL %s: got %02x want %02x\n", what, got, want);
        fails++;
    }
}

static int run(const char *what, AmigaChipsCia *c)
{
    unsigned ta;
    int i;
    int before = fails;

    printf("\n==== %s ====\n", what);

    printf("\na register written through C reads back\n");
    amigachips_cia_write(c, 0x2, 0xff);          /* DDRA: all outputs */
    amigachips_cia_write(c, 0x0, 0x5a);          /* PRA */
    ckx("DDRA", amigachips_cia_read(c, 0x2), 0xff);
    ckx("PRA", amigachips_cia_read(c, 0x0), 0x5a);
    ckx("and the pins follow it", amigachips_cia_pa(c), 0x5a);

    printf("\nan input pin reads as the board drives it\n");
    amigachips_cia_write(c, 0x2, 0x00);          /* DDRA: all inputs */
    amigachips_cia_set_pa_in(c, 0xc3);
    amigachips_cia_tick(c, 2);                   /* pins are SAMPLED */
    ckx("the pin level, not the register", amigachips_cia_read(c, 0x0), 0xc3);

    printf("\na timer counts PHI2 ticks, and only PHI2 ticks\n");
    /*
     * MEASURED AS A DIFFERENCE, because a 16-bit counter read as two
     * bytes tears: the counter moves between the two accesses, and on
     * a real 8520 so it does -- reading TALO does not latch anything,
     * which is why software stops a timer before reading it. Two reads
     * taken the same way subtract the tear out.
     *
     * AND AN ACCESS COSTS A TICK. Each read and write here is one PHI2
     * period, so the difference is the ticks asked for PLUS the two
     * reads -- which is the fact a host most needs to know, because it
     * is what keeps the chip's idea of time and the host's the same.
     */
    amigachips_cia_write(c, 0x4, 0x00);          /* TALO */
    amigachips_cia_write(c, 0x5, 0x10);          /* TAHI: 0x1000 */
    amigachips_cia_write(c, 0xe, 0x11);          /* CRA: LOAD | START */
    amigachips_cia_tick(c, 100);
    ta = amigachips_cia_read(c, 0x4) | (amigachips_cia_read(c, 0x5) << 8);
    amigachips_cia_tick(c, 100);
    ta -= amigachips_cia_read(c, 0x4) | (amigachips_cia_read(c, 0x5) << 8);
    printf("       100 ticks and two reads moved it by %u\n", ta);
    ckx("one count per PHI2 tick, accesses included", ta, 102);

    printf("\nand its underflow pulls /IRQ, once armed\n");
    amigachips_cia_write(c, 0xd, 0x81);          /* ICR: set TA */
    amigachips_cia_write(c, 0x4, 0x10);
    amigachips_cia_write(c, 0x5, 0x00);          /* a short one */
    amigachips_cia_write(c, 0xe, 0x11);
    ck("not pulling yet", !amigachips_cia_irq_pull(c));
    amigachips_cia_tick(c, 0x40);
    ck("pulling after the underflow", amigachips_cia_irq_pull(c) == 1);
    ckx("and ICR says why", amigachips_cia_read(c, 0xd) & 0x81, 0x81);
    ck("reading it releases the line", !amigachips_cia_irq_pull(c));

    printf("\nthe TOD counts its pin, not the host's clock\n");
    amigachips_cia_write(c, 0xf, 0x00);          /* CRB: TOD writes set TOD */
    amigachips_cia_write(c, 0xa, 0x00);
    amigachips_cia_write(c, 0x9, 0x00);
    amigachips_cia_write(c, 0x8, 0x00);          /* writing TODLO starts it */
    for (i = 0; i < 5; i++) {
        amigachips_cia_set_tod(c, 1);
        amigachips_cia_tick(c, 2);
        amigachips_cia_set_tod(c, 0);
        amigachips_cia_tick(c, 2);
    }
    (void)amigachips_cia_read(c, 0xa);           /* TODHI latches */
    ckx("five pin edges, five counts", amigachips_cia_read(c, 0x8), 5);

    printf("\na byte clocked in on SP/CNT arrives in SDR\n");
    amigachips_cia_write(c, 0xe, 0x00);          /* CRA: SP is an input */
    amigachips_cia_sp_byte(c, 0xa7);
    ckx("SDR", amigachips_cia_read(c, 0xc), 0xa7);

    printf("\nwho is pulling SP is a fact about the CHIP, not the wire\n");
    /*
     * THE WIRED AND IS THE HOST'S TO COMPUTE, so the chip has to say
     * what IT is doing to the line and not what the line reads -- the
     * host is on the other end of it. A pad-layer model that answered
     * about the wire sent qemu-amiga into infinite recursion on KDAT:
     * the keyboard's end of the AND fed CIA-A's SP input, which
     * changed the answer, which changed the keyboard's end, 167,000
     * stack frames deep.
     *
     * So: with the chip sending zero bits, the answer must be the same
     * whether the host is pulling the line low or has let go of it.
     */
    amigachips_cia_write(c, 0x4, 0x08);          /* a fast timer A */
    amigachips_cia_write(c, 0x5, 0x00);
    amigachips_cia_write(c, 0xe, 0x51);          /* CRA: SP out, LOAD|START */
    amigachips_cia_write(c, 0xc, 0x00);          /* SDR: every bit a low */
    {
        int differed = 0, pulled = 0, k;

        for (k = 0; k < 64; k++) {
            int released, held;

            amigachips_cia_set_sp(c, 1);
            released = amigachips_cia_sp_pull(c);
            amigachips_cia_set_sp(c, 0);         /* the host pulls it low */
            held = amigachips_cia_sp_pull(c);
            amigachips_cia_set_sp(c, 1);
            if (released != held) {
                differed++;
            }
            if (released) {
                pulled++;
            }
            amigachips_cia_tick(c, 1);
        }
        /* NOT A VACUOUS CHECK: if the chip never pulled, the two
         * answers agree for the wrong reason and the test says
         * nothing. */
        ck("the chip was seen pulling SP at all", pulled > 0);
        ck("and the host's own pull did not change the answer",
           differed == 0);
    }
    amigachips_cia_write(c, 0xe, 0x00);

    amigachips_cia_free(c);
    return fails - before;
}

int main(void)
{
    int core, pads;

    printf("the library, not the chip: three things a host gets wrong\n");

    core = run("the core, driven by an enable", amigachips_cia_new());
    pads = run("the DIP-40 part, driven through its pads",
               amigachips_cia_new_pins());
    printf("\ncore %d failure(s), pads %d failure(s)\n", core, pads);
    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    return fails ? 1 : 0;
}
