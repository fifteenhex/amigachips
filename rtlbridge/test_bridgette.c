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

int main(void)
{
    AmigaChipsBridgette *b = amigachips_bridgette_new();
    uint32_t pd;
    uint16_t xd;
    int oe;

    printf("bridgette: three buses and no registers at all\n");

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

    amigachips_bridgette_free(b);
    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    return fails ? 1 : 0;
}
