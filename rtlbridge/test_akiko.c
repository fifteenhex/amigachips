/*
 * test_akiko.c - does the Akiko LIBRARY work?
 *
 * The chip is checked in tb/tb_akiko.cpp. This is the host's view, and
 * the two things a host gets wrong:
 *
 *   * a longword is TWO word cycles, high half first -- the C2P port
 *     advances its plane on the second of the pair, so a host that
 *     hands the chip 32 bits at a time reads every other plane;
 *   * the identification register is what the ROM checks before it
 *     will use the chip at all.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include <stdio.h>
#include "amigachips_akiko.h"

static int fails;

static void ck(const char *w, int ok)
{
    printf(ok ? "  ok   %s\n" : "  FAIL %s\n", w);
    if (!ok) {
        fails++;
    }
}
static void ckx(const char *w, unsigned got, unsigned want)
{
    if (got == want) {
        printf("  ok   %s\n", w);
    } else {
        printf("  FAIL %s: got %08x want %08x\n", w, got, want);
        fails++;
    }
}

/* A longword, the way a 68000 fetches one from a 16-bit port. */
static uint32_t rd32(AmigaChipsAkiko *a, uint32_t addr)
{
    uint32_t hi = amigachips_akiko_read(a, addr);
    uint32_t lo = amigachips_akiko_read(a, addr + 2);

    return (hi << 16) | lo;
}

static void wr32(AmigaChipsAkiko *a, uint32_t addr, uint32_t val)
{
    amigachips_akiko_write(a, addr, val >> 16);
    amigachips_akiko_write(a, addr + 2, val & 0xffff);
}

int main(void)
{
    AmigaChipsAkiko *a = amigachips_akiko_new();
    uint32_t planes[8];
    int i, ok;

    printf("the Akiko library: what a host has to get right\n");

    printf("\nthe identification, which is what the ROM checks\n");
    ckx("$B80000 reads $C0CACAFE", rd32(a, 0xB80000), 0xC0CACAFE);
    ckx("and the ROM's half, at +2, is $CAFE",
        amigachips_akiko_read(a, 0xB80002), 0xCAFE);

    printf("\nthe chunky-to-planar port: 32 pixels in, 8 planes out\n");
    /*
     * Pixel n = n: so plane p has bit n set where bit p of n is set.
     * Written as eight longwords of four pixels each.
     */
    for (i = 0; i < 8; i++) {
        uint32_t w = ((uint32_t)(i * 4 + 0) << 24) | ((i * 4 + 1) << 16)
                   | ((i * 4 + 2) << 8) | (i * 4 + 3);
        wr32(a, 0xB80038, w);
    }
    for (i = 0; i < 8; i++) {
        planes[i] = rd32(a, 0xB80038);
    }
    ok = 1;
    for (i = 0; i < 8; i++) {
        uint32_t want = 0;
        int n;

        for (n = 0; n < 32; n++) {
            if ((n >> i) & 1) {
                want |= 1u << (31 - n);
            }
        }
        if (planes[i] != want) {
            printf("       plane %d: got %08x want %08x\n", i, planes[i], want);
            ok = 0;
        }
    }
    ck("every plane is the transpose of the pixels", ok);

    printf("\nthe NVRAM's two wires are open drain\n");
    /*
     * TWO registers: the data at $30 and the direction at $32. Nothing
     * is driven until the direction says so, and driving a one on an
     * open-drain line is letting go -- so the wire sees `direction and
     * not data`.
     */
    amigachips_akiko_write(a, 0xB80030, 0x0000);
    ck("data alone drives nothing", !amigachips_akiko_sda_pull(a)
                                    && !amigachips_akiko_scl_pull(a));
    amigachips_akiko_write(a, 0xB80032, 0xC000);
    ck("with the direction set, both are driven low",
       amigachips_akiko_sda_pull(a) && amigachips_akiko_scl_pull(a));
    amigachips_akiko_write(a, 0xB80030, 0xC000);
    ck("and released", !amigachips_akiko_sda_pull(a)
                       && !amigachips_akiko_scl_pull(a));
    /* A read gives what the wires ARE, not what was written: an EEPROM
     * holding SDA low during its acknowledge is the whole point. */
    amigachips_akiko_set_i2c(a, 0, 1);
    /* bit 15 is SCL and bit 14 SDA: the byte at $30, which is the top
     * of the long word a 68k byte access takes. */
    ck("a read sees the device pulling SDA down",
       (amigachips_akiko_read(a, 0xB80030) & 0x4000) == 0);
    amigachips_akiko_set_i2c(a, 1, 1);
    ck("and sees it let go",
       (amigachips_akiko_read(a, 0xB80030) & 0x4000) != 0);

    amigachips_akiko_free(a);
    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    return fails ? 1 : 0;
}
