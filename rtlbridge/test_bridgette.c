/*
 * test_bridgette.c - the A3000's bus transceiver, with a word put
 * through it.
 *
 * The chip is checked in tb/tb_bridgette_8242.cpp. This is the
 * host's view, and a host has exactly one use for a transceiver:
 * send a word across it and see what comes out the other side.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include <stdio.h>
#include "amigachips_bridgette.h"

static int fails;

static void ck(const char *w, int ok)
{
    printf(ok ? "  ok   %s\n" : "  FAIL %s\n", w);
    if (!ok) {
        fails++;
    }
}

static int run(const char *what, AmigaChipsBridgette *b)
{
    uint32_t pd;
    uint16_t xd;
    int oe;
    int before = fails;

    printf("\n==== %s ====\n", what);

    printf("\na word from the expansion bus to the processor's\n");
    pd = amigachips_bridgette_xd_to_pd(b, 0xbeef, 0, &oe);
    printf("       PD %08x, drive %x\n", pd, oe);
    ck("it comes out on the LOW half", (pd & 0xffff) == 0xbeef);
    ck("and that half is driven", oe & 1);
    pd = amigachips_bridgette_xd_to_pd(b, 0xbeef, 1, &oe);
    printf("       PD %08x, drive %x\n", pd, oe);
    ck("the enables choose the HIGH half instead",
       (pd >> 16) == 0xbeef);
    ck("and that half is driven", oe & 2);

    printf("\nand back the other way, which is a write\n");
    xd = amigachips_bridgette_pd_to_xd(b, 0x12345678, 0, &oe);
    printf("       XD %04x, drive %d\n", xd, oe);
    ck("the low half goes out", xd == 0x5678);
    ck("and the expansion bus is driven", oe);
    xd = amigachips_bridgette_pd_to_xd(b, 0x12345678, 1, &oe);
    ck("the high half, with the other enable", xd == 0x1234);

    printf("\nand the chip bus is the other transceiver\n");
    {
        uint32_t out;
        int pd_oe = 0, cd_oe = 0;

        out = amigachips_bridgette_chip(b, 0, 0xcafebabe, 1,
                                        &pd_oe, &cd_oe);
        printf("       PD %08x, pd_oe %x cd_oe %x\n", out, pd_oe, cd_oe);
        ck("a chip-RAM read reaches the processor whole",
           out == 0xcafebabe);
        ck("with both halves driven", pd_oe == 3);
        out = amigachips_bridgette_chip(b, 0xdeadbeef, 0, 0,
                                        &pd_oe, &cd_oe);
        printf("       CD %08x, pd_oe %x cd_oe %x\n", out, pd_oe, cd_oe);
        ck("and a write goes the other way", out == 0xdeadbeef);
        ck("with the chip bus driven instead", cd_oe == 3 && pd_oe == 0);
    }

    /*
     * AND THE OTHER HALF: the strobes a 68030 does not have. A
     * 16-bit port is wired to D31..D16, so a BYTE at an even address
     * is /UDS and the top byte of the word, and a byte at an odd one
     * is /LDS and the bottom. Getting that backwards gives a
     * register that reads the other half of the bus.
     */
    printf("\nand the strobes a 68030 has not got\n");
    {
        AmigaChipsBridgeCycle c;

        amigachips_bridgette_cycle(b, 0, 1, 0, 0x12345678u, 0, 1, &c);
        printf("       byte at an even address: /UDS %d /LDS %d, "
               "chip %04x\n", c.uds, c.lds, c.chip_dout);
        ck("an even byte is /UDS alone", c.uds && !c.lds);
        amigachips_bridgette_cycle(b, 0, 1, 1, 0x12345678u, 0, 1, &c);
        printf("       byte at an odd address:  /UDS %d /LDS %d\n",
               c.uds, c.lds);
        ck("an odd byte is /LDS alone", !c.uds && c.lds);
        amigachips_bridgette_cycle(b, 0, 2, 0, 0x12345678u, 0, 1, &c);
        ck("a word is both", c.uds && c.lds);
        amigachips_bridgette_cycle(b, 1, 2, 0, 0, 0xbeef, 1, &c);
        printf("       a read of $beef gives the CPU %08x\n", c.cpu_dout);
        ck("and a read puts the chipset on the top half",
           (c.cpu_dout >> 16) == 0xbeef);
        ck("with the buffers pointing at the CPU", c.buf_en && c.buf_dir);
    }

    amigachips_bridgette_free(b);
    return fails - before;
}

int main(void)
{
    int core, pads;

    printf("bridgette: three buses and no registers at all\n");

    /*
     * BOTH WAYS ROUND. On the part the three buses are three
     * bidirectional ports rather than nine, so the host drives the
     * SOURCE and reads the destination -- which is all a board can
     * do, and is why the drive-enable answers below are about which
     * half the chip was told to drive rather than about a signal.
     */
    core = run("the cores", amigachips_bridgette_new());
    pads = run("the parts, in their sockets",
               amigachips_bridgette_new_pins());
    printf("\ncore %d failure(s), pads %d failure(s)\n", core, pads);
    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    return fails ? 1 : 0;
}
