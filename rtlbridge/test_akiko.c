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

static int use_pins;

static int run(const char *what)
{
    AmigaChipsAkiko *a = use_pins ? amigachips_akiko_new_pins()
                                  : amigachips_akiko_new();
    int before = fails;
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

    printf("\n---- the rest of the console ----\n");

    printf("\nthe I/O block answers its own offsets\n");
    /*
     * AND THAT IS THE POINT OF ROUTING THEM. akiko.sv decodes the
     * whole window and reads zero for every offset it does not know,
     * so before these blocks were wired an I/O register read back as
     * "a chip with nothing attached" -- which is indistinguishable
     * from a chip that is there and says nothing.
     */
    amigachips_akiko_set_io_pins(a, 0, 1, 1, 1);   /* FIRE0 pressed */
    amigachips_akiko_tick(a, 4);
    ck("FIRE0 reads as pressed", !(amigachips_akiko_read(a, 0xb80020) & 1));
    amigachips_akiko_set_io_pins(a, 1, 1, 1, 1);
    amigachips_akiko_tick(a, 4);
    ck("...and released", (amigachips_akiko_read(a, 0xb80020) & 1) != 0);

    printf("\nthe LED and MUTE are outputs of that block\n");
    ck("the LED is off after reset", amigachips_akiko_led_n(a) == 1);
    amigachips_akiko_write(a, 0xb80022, 0x0001);   /* LED on */
    amigachips_akiko_tick(a, 2);
    ck("and on when written", amigachips_akiko_led_n(a) == 0);

    printf("\nan interrupt is PULLED, not driven\n");
    amigachips_akiko_write(a, 0xb80024, 0x0001);   /* enable /INT2 */
    amigachips_akiko_set_int_req(a, 1);
    amigachips_akiko_tick(a, 4);
    amigachips_akiko_set_int_req(a, 0);
    amigachips_akiko_tick(a, 2);
    ck("/INT2 is pulled low", (amigachips_akiko_int_pull(a) & 1) != 0);
    amigachips_akiko_write(a, 0xb80026, 0x0001);   /* clear it */
    amigachips_akiko_tick(a, 2);
    ck("and released when the request is cleared",
       (amigachips_akiko_int_pull(a) & 1) == 0);

    printf("\na byte goes down the drive's serial link and comes back\n");
    /*
     * BOTH DIRECTIONS, because they are different paths: sending
     * shifts out on the falling edge of a clock Akiko makes, and
     * receiving samples the wire on the rising one. A host that
     * generated the clock itself would be modelling the wrong end.
     */
    ckx("what the drive saw", amigachips_akiko_cd_send(a, 0xa7), 0xa7);
    ck("and the link is idle again", !amigachips_akiko_cd_busy(a));
    ckx("what Akiko received", amigachips_akiko_cd_recv(a, 0x3c), 0x3c);

    printf("\nand a subcode byte is framed by SCOR, not just shifted\n");
    amigachips_akiko_cd_subcode(a, 0x5a, 1);
    ck("a byte is waiting", amigachips_akiko_cd_sub_ready(a));
    ckx("SUBCODE", amigachips_akiko_read(a, 0xb80046) & 0xff, 0x5a);
    ck("and the read cleared the flag", !amigachips_akiko_cd_sub_ready(a));

    printf("\nthe decode says who answers a cycle\n");
    {
        AmigaChipsAkikoSelects sel;

        /* $000000 with the overlay still set: the ROM answers, which
         * is how a machine with no CIA starts at all */
        amigachips_akiko_decode(a, 0x000000, 0, 1, 1, 1, &sel);
        ck("the overlay is set after reset", sel.overlay);
        ck("so address zero is the ROM", !sel.romen_n);
        ck("and not chip RAM", sel.ramen_n);

        amigachips_akiko_write(a, 0xb80028, 0x0000);  /* clear it */
        amigachips_akiko_decode(a, 0x000000, 0, 1, 1, 1, &sel);
        ck("the overlay is cleared by the write", !sel.overlay);
        ck("and now address zero is chip RAM", !sel.ramen_n);

        amigachips_akiko_decode(a, 0xdf0000, 0, 1, 1, 1, &sel);
        ck("the custom chips answer at $dfxxxx", !sel.regen_n);

        /* AN EXPANSION CARD OVERRIDES EVERYTHING, which is what
         * /PUNT is for: a card in the CD32's port answering instead */
        amigachips_akiko_decode(a, 0x000000, 0, 1, 1, 0, &sel);
        ck("/PUNT takes the cycle away", sel.ramen_n && sel.romen_n);
    }

    printf("\nthe memory controller turns SIZ and A1/A0 into byte lanes\n");
    {
        AmigaChipsAkikoMem m;

        /* a longword: all four lanes */
        amigachips_akiko_mem(a, 0, 1, 0, 0, 0, 1, 1, 0, 0, 1, 0, 0,
                             0, 0x12345678u, &m);
        ckx("four CAS lanes for a longword", (~m.cas_lane_n) & 0xf, 0xf);

        /* a byte at A1A0 = 1: the upper-middle lane alone */
        amigachips_akiko_mem(a, 0, 1, 1, 1, 0, 1, 1, 0, 0, 1, 0, 0,
                             0, 0x12345678u, &m);
        ckx("one lane for a byte", (~m.cas_lane_n) & 0xf, 0x4);

        /* ...and with no RAM cycle at all, no lane is struck */
        amigachips_akiko_mem(a, 1, 1, 0, 0, 1, 1, 1, 1, 1, 1, 0, 0,
                             0, 0, &m);
        ckx("and none when the cycle is not ours", (~m.cas_lane_n) & 0xf, 0);
    }

    printf("\nthe DAC gets the samples it was given\n");
    {
        uint16_t l = 0, r = 0;
        int c2 = 0;

        amigachips_akiko_i2s_frame(a, 0x1234, 0x5678, 1, &l, &r, &c2);
        ckx("the left channel", l, 0x1234);
        ckx("the right channel", r, 0x5678);
        ck("and the C2 pointer travelled with them", c2);
    }

    amigachips_akiko_free(a);
    return fails - before;
}

int main(void)
{
    int core, pads;

    /*
     * BOTH WAYS ROUND. The part is all six blocks on one package,
     * which is a different thing from six models wired together by
     * this file: /RAMEN is decoded rather than supplied, and the
     * open-drain lines are levels on pulled-up nets.
     */
    use_pins = 0;
    core = run("the blocks");
    use_pins = 1;
    pads = run("the whole part, in its socket");
    printf("\ncore %d failure(s), pads %d failure(s)\n", core, pads);
    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    return fails ? 1 : 0;
}
