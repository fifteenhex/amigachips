/*
 * test_desprites.c - does Denise's sprite LIBRARY work, and what does
 * a sprite cost?
 *
 * The chips are checked in tb/tb_denise_sprites.cpp and
 * tb/tb_denise_priority.cpp. This is the host's view: a renderer that
 * knows where a sprite starts -- it has SPRxPOS, which Agnus wrote --
 * and wants the sixteen pixels, in front of or behind its playfield
 * as BPLCON2 says.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "amigachips_desprites.h"

#define R_BPLCON2   0x104
#define R_SPR0POS   0x140
#define R_SPR0CTL   0x142
#define R_SPR0DATA  0x144
#define R_SPR0DATB  0x146
#define SPR(n, r)   (R_SPR0POS + (n) * 8 + (r) * 2)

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
        printf("  FAIL %s: got %x want %x\n", w, got, want);
        fails++;
    }
}

/* A sprite at colour clock `cck`, with two words of data. */
static void put_sprite(AmigaChipsDeSprites *d, int n, unsigned cck,
                       uint16_t a, uint16_t b)
{
    amigachips_desprites_write(d, SPR(n, 0), (uint16_t)(cck & 0xff) |
                               0x2c00);
    amigachips_desprites_write(d, SPR(n, 1), 0x0000);   /* disarms it */
    amigachips_desprites_write(d, SPR(n, 3), b);
    amigachips_desprites_write(d, SPR(n, 2), a);        /* ...and arms */
}

int main(void)
{
    AmigaChipsDeSprites *d = amigachips_desprites_new(1);   /* a Lisa */
    AmigaChipsDeSprites *o = amigachips_desprites_new(0);   /* a Denise */
    struct timespec t0, t1;
    double ms;
    uint8_t pf[64], out[64];
    unsigned i, n;

    printf("denise's sprites: sixteen pixels, and who is in front\n");

    memset(pf, 0, sizeof(pf));

    printf("\na sprite is sixteen pixels where SPRxPOS says, less one\n");
    ck("nothing is armed to begin with", !amigachips_desprites_any(d));
    put_sprite(d, 0, 0x40, 0xff00, 0x0ff0);
    ck("and a DATA write arms one", amigachips_desprites_any(d));
    amigachips_desprites_span(d, 0x40, 32, 2, pf, out);
    {
        /*
         * $FF00 in DATA and $0FF0 in DATB: the first four pixels have
         * bit 0 only (colour 17), the next four both (19), then four
         * with bit 1 only (18), then eight of nothing.
         *
         * AND THEY START ONE LORES PIXEL RIGHT OF HSTART, as every
         * Denise shows them (denise8362.sv's HDELAY; a real A4000 put
         * a sprite level with the window's first pixel at DIWSTRT's
         * HSTART less one). The library is the emulator's sprite path,
         * so it must be built as the chip is: this span starts AT
         * HSTART ($80), and pixel 0 of it is the playfield's.
         */
        int shape = out[0] == 0;

        printf("       the sixteen pixels:");
        for (i = 0; i < 21; i++) {
            printf(" %u", out[i]);
        }
        printf("\n");
        ck("nothing at HSTART itself: the first pixel is one to the right",
           out[0] == 0 && out[1] == 17);
        for (i = 1; i < 5; i++) {
            shape = shape && out[i] == 17;
        }
        for (i = 5; i < 9; i++) {
            shape = shape && out[i] == 19;
        }
        for (i = 9; i < 13; i++) {
            shape = shape && out[i] == 18;
        }
        for (i = 13; i < 21; i++) {
            shape = shape && out[i] == 0;
        }
        ck("colours 17, 19, 18 and then nothing, four pixels each",
           shape);
    }

    printf("\nand it is in front of the playfield, or behind it\n");
    //
    // A SPRITE SHOWS ITS DATA ONCE. The shifter empties as the pixels
    // come out, which is why every span below is preceded by another
    // DATA write -- on a real machine that write is Agnus's, once a
    // line, and it is the same mechanism.
    for (i = 0; i < 32; i++) {
        pf[i] = 5;                      /* a playfield of colour 5 */
    }
    put_sprite(d, 0, 0x40, 0xffff, 0x0000);
    amigachips_desprites_span(d, 0x40, 16, 2, pf, out);
    /*
     * BPLCON2's PF1P field (bits 2..0) is where the playfield sits
     * among the sprite PAIRS: a pair is in front when its number is
     * BELOW that value, so ZERO puts the playfield in front of every
     * sprite -- which is the reset state, and is why software that
     * wants a pointer over its screen writes BPLCON2 before drawing.
     */
    ckx("with BPLCON2 clear the playfield is in front", out[1], 5);
    amigachips_desprites_write(d, R_BPLCON2, 0x0024);
    put_sprite(d, 0, 0x40, 0xffff, 0x0000);
    amigachips_desprites_span(d, 0x40, 16, 2, pf, out);
    ckx("...and with it at 4 the sprite is", out[1], 17);

    printf("\nATTACH joins a pair into one sixteen-colour sprite\n");
    /* sprite 0 gives the low two bits, sprite 1 the high two */
    put_sprite(d, 0, 0x40, 0xffff, 0x0000);
    put_sprite(d, 1, 0x40, 0x0000, 0xffff);
    memset(pf, 0, sizeof(pf));
    amigachips_desprites_span(d, 0x40, 16, 2, pf, out);
    ckx("unattached, the lower-numbered sprite is in front", out[1], 17);
    /* the ATT bit is on the ODD sprite of the pair, and a CTL write
     * disarms, so the data goes in afterwards -- and BOTH sprites are
     * loaded again, because the span above emptied them */
    put_sprite(d, 0, 0x40, 0xffff, 0x0000);
    amigachips_desprites_write(d, SPR(1, 0), 0x2c40);
    amigachips_desprites_write(d, SPR(1, 1), 0x0080);
    amigachips_desprites_write(d, SPR(1, 3), 0xffff);
    amigachips_desprites_write(d, SPR(1, 2), 0x0000);
    amigachips_desprites_span(d, 0x40, 16, 2, pf, out);
    printf("       attached, the first pixel is colour %u\n", out[1]);
    ck("attached, the four bitplanes make one index", out[1] == 25);

    printf("\nwhat a line of sprites costs\n");
    for (n = 0; n < 8; n++) {
        put_sprite(d, n, 0x40 + n * 8, 0xffff, 0xffff);
    }
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (i = 0; i < 312; i++) {
        amigachips_desprites_span(d, 0x40, 64, 2, pf, out);
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    ms = (t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
    printf("       312 lines of eight sprites: %.2f ms a frame, "
           "%.1f%% of a core\n", ms, ms / 20.0 * 100.0);
    ck("a frame of sprites costs less than a frame is worth", ms < 20.0);

    /*
     * AND AN OCS DENISE IS A DIFFERENT PART: sixteen-bit shifters,
     * so FMODE's wide sprite is not something it can be asked for.
     * The same registers, the same sixteen pixels.
     */
    printf("\nan OCS Denise has sixteen-bit shifters and no FMODE\n");
    memset(pf, 0, sizeof(pf));
    amigachips_desprites_write(o, R_BPLCON2, 0x0024);
    amigachips_desprites_write(o, 0x1fc, 0x000c);   /* wide, if it had it */
    put_sprite(o, 0, 0x40, 0xffff, 0x0000);
    amigachips_desprites_span(o, 0x40, 32, 2, pf, out);
    {
        int ok = out[0] == 0;

        for (i = 1; i < 17; i++) {
            ok = ok && out[i] == 17;
        }
        for (i = 17; i < 32; i++) {
            ok = ok && out[i] == 0;
        }
        ck("sixteen pixels and no more, whatever FMODE says", ok);
        ck("...and one lores pixel right of HSTART, as on every Denise",
           out[0] == 0 && out[1] == 17);
    }

    amigachips_desprites_free(d);
    amigachips_desprites_free(o);
    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    return fails ? 1 : 0;
}
