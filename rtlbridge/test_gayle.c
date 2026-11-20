/*
 * test_gayle.c - does the Gayle LIBRARY work?
 *
 * The chip is checked in tb/tb_gayle.cpp. This is the host's view, and
 * the four things a host gets wrong, each of which looks from the guest
 * like a machine with no hard disk in it: the byte lane the registers
 * answer on, the inverted clear of the interrupt latch, the fact that
 * the drive's INTRQ is a level the chip latches ON A CLOCK, and that
 * the ID is a sequence rather than a value.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include <stdio.h>
#include "amigachips_gayle.h"

#define GAYLE_STATUS    0xda8000
#define GAYLE_INTREQ    0xda9000
#define GAYLE_INTENA    0xdaa000
#define GAYLE_CFG       0xdab000
#define GAYLE_ID        0xde1000

/* the ATA windows: CS1 and CS2, fast and slow */
#define ATA_CS1         0xda0000
#define ATA_CS2         0xda1000
#define ATA_CS1_SLOW    0xda2000

static int fails;

static void ck(const char *w, int ok)
{
    printf(ok ? "  ok   %s\n" : "  FAIL %s\n", w);
    if (!ok) {
        fails++;
    }
}

/*
 * Gayle's own registers are byte-wide at EVEN addresses, so the byte is
 * on D15..D8 and its bit 7 is the word's bit 15. A host that uses the
 * low lane writes to nothing and reads zeros.
 */
static unsigned rdb(AmigaChipsGayle *g, uint32_t addr)
{
    AmigaChipsGayleCycle c;

    amigachips_gayle_cycle(g, addr, 1, 1, 0, 0, &c);
    return c.dout_oe ? (c.dout >> 8) & 0xff : 0xff;
}

static void wrb(AmigaChipsGayle *g, uint32_t addr, unsigned val)
{
    amigachips_gayle_cycle(g, addr, 0, 1, 0, (val & 0xff) << 8, NULL);
}

static int run(const char *what, AmigaChipsGayle *g)
{
    AmigaChipsGayleCycle c;
    unsigned id = 0;
    int i;
    int before = fails;

    printf("\n==== %s ====\n", what);

    printf("\nthe ID register is a sequence, not a value\n");
    wrb(g, GAYLE_ID, 0);                /* a write restarts it */
    for (i = 0; i < 4; i++) {
        id = (id << 1) | ((rdb(g, GAYLE_ID) & 0x80) ? 1 : 0);
    }
    ck("four reads give 1101", id == 0xd);
    wrb(g, GAYLE_ID, 0);
    ck("and a write starts it again", (rdb(g, GAYLE_ID) & 0x80) != 0);

    printf("\nthe address decode is the chip's, not the host's\n");
    amigachips_gayle_cycle(g, ATA_CS1 + 0x00, 1, 1, 1, 0, &c);
    ck("the data port is CS1 register 0",
       c.ide_cs1 && !c.ide_cs2 && c.ide_reg == 0 && !c.ide_slow);
    amigachips_gayle_cycle(g, ATA_CS1 + 0x1e, 1, 1, 0, 0, &c);
    ck("status/command is CS1 register 7", c.ide_cs1 && c.ide_reg == 7);
    amigachips_gayle_cycle(g, ATA_CS2 + 0x1a, 1, 1, 0, 0, &c);
    ck("alt status is CS2 register 6", c.ide_cs2 && c.ide_reg == 6);
    amigachips_gayle_cycle(g, ATA_CS1_SLOW + 0x1e, 1, 1, 0, 0, &c);
    ck("the second window is the same register, slow",
       c.ide_cs1 && c.ide_reg == 7 && c.ide_slow);
    /*
     * The strobe, not just the select: a drive given /IOR with no chip
     * select ignores it, and a chip select with no strobe is nothing
     * happening at all.
     */
    ck("a read asserts /IOR and not /IOWR", c.iord && !c.iowr);
    amigachips_gayle_cycle(g, ATA_CS1 + 0x1e, 0, 1, 0, 0, &c);
    ck("and a write the other way round", c.iowr && !c.iord);
    amigachips_gayle_cycle(g, GAYLE_INTREQ, 1, 1, 0, 0, &c);
    ck("the chip's own registers are not the drive's",
       !c.ide_cs1 && !c.ide_cs2 && !c.iord);

    printf("\nthe drive's interrupt is a level, and the chip latches it\n");
    ck("nothing yet", !amigachips_gayle_int2(g));
    amigachips_gayle_set_intrq(g, 1);
    ck("latched", (rdb(g, GAYLE_INTREQ) & 0x80) != 0);
    ck("but /INT2 waits for the enable", !amigachips_gayle_int2(g));
    wrb(g, GAYLE_INTENA, 0x80);
    ck("enabled, the chip pulls /INT2", amigachips_gayle_int2(g));

    printf("\nand the clear is inverted: a ZERO clears the bit\n");
    wrb(g, GAYLE_INTREQ, 0x80);         /* a one leaves it alone */
    ck("writing a one changes nothing", (rdb(g, GAYLE_INTREQ) & 0x80) != 0);
    wrb(g, GAYLE_INTREQ, 0x00);
    /*
     * ...and the drive is STILL asserting INTRQ, so it latches straight
     * back. That is the real chip's behaviour and it is why a handler
     * must take the status from the drive before clearing here.
     */
    ck("writing a zero clears it, and the held line re-latches",
       (rdb(g, GAYLE_INTREQ) & 0x80) != 0);
    amigachips_gayle_set_intrq(g, 0);
    wrb(g, GAYLE_INTREQ, 0x00);
    ck("with the drive quiet it stays clear",
       (rdb(g, GAYLE_INTREQ) & 0x80) == 0);
    ck("and /INT2 is released", !amigachips_gayle_int2(g));

    printf("\nthe credit-card slot is empty unless a host says otherwise\n");
    ck("no card present", (rdb(g, GAYLE_STATUS) & 0x40) == 0);
    amigachips_gayle_set_card(g, 0, 0, 1, 1, 1, 1);
    ck("both detects low is a card", (rdb(g, GAYLE_STATUS) & 0x40) != 0);
    amigachips_gayle_set_card(g, 0, 1, 1, 1, 1, 1);
    ck("one detect low is a card going in, not a card",
       (rdb(g, GAYLE_STATUS) & 0x40) == 0);

    printf("\nand the configuration register stores its top nibble\n");
    wrb(g, GAYLE_CFG, 0xa0);
    ck("read back", (rdb(g, GAYLE_CFG) & 0xf0) == 0xa0);

    /*
     * AND THE A600's PART IS A DIFFERENT CHIP. Same windows, same
     * interrupt, same identification -- and a 68000 bus behind it,
     * so it terminates a cycle with /DTACK where the A1200's uses
     * /DSACK. What a host sees of that is the decode, which has to
     * be the same for both or one of the two machines is wrong.
     */
    printf("\nthe A600's part decodes the same windows\n");
    {
        AmigaChipsGayle *a = amigachips_gayle_new(1);
        uint32_t ide = amigachips_gayle_decode(a, 0xda0000, 1);
        uint32_t rom = amigachips_gayle_decode(a, 0xf80000, 1);

        printf("       $DA0000 -> %02x, $F80000 -> %02x\n", ide, rom);
        ck("the IDE window is the IDE window", (ide & AC_GAYLE_IDE) != 0);
        ck("and the ROM is the ROM", (rom & AC_GAYLE_ROM) != 0);
        amigachips_gayle_free(a);
    }

    amigachips_gayle_free(g);
    return fails - before;
}

int main(void)
{
    int core, pads;

    printf("gayle: the gate array that gave the Amiga a hard disk\n");

    /* BOTH WAYS ROUND: the core, and the part in its socket, where
     * the data is a bidirectional bus and /INT2 an open-drain pin. */
    core = run("the core", amigachips_gayle_new(0));     /* an A1200's */
    pads = run("the part, in its socket", amigachips_gayle_new_pins());
    printf("\ncore %d failure(s), pads %d failure(s)\n", core, pads);
    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    return fails ? 1 : 0;
}
