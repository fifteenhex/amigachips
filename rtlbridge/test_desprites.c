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

    printf("\nwhich sprites show a pixel, for the collision detector\n");
    {
        uint8_t act[32];
        int ok = 1;

        memset(pf, 0, sizeof(pf));
        /* from reset: the spans above leave shifters half emptied */
        amigachips_desprites_reset(d);
        put_sprite(d, 0, 0x40, 0xff00, 0x0000);     /* pixels 1..8 */
        put_sprite(d, 2, 0x42, 0xff00, 0x0000);     /* pixels 5..12 */
        amigachips_desprites_span_active(d, 0x40, 24, 2, pf, out, act);
        for (i = 0; i < 24; i++) {
            unsigned want = ((i >= 1 && i <= 8) ? 0x01 : 0) |
                            ((i >= 5 && i <= 12) ? 0x04 : 0);

            ok = ok && act[i] == want;
        }
        printf("       active:");
        for (i = 0; i < 24; i++) {
            printf(" %x", act[i]);
        }
        printf("\n");
        ck("sprite 0 on 1..8, sprite 2 on 5..12, both on 5..8", ok);
        ck("where both show, the colour is only the winner's",
           out[6] == 17 && act[6] == 0x05);
    }

    printf("\na sprite the walk reaches is where one it starts at is\n");
    {
        int ok = 1;
        unsigned hs;

        /*
         * HSTART $080..$087 with the span starting well left of all of
         * them, at colour clock $3E (lores pixel $07C): the first pixel
         * shown must be HSTART + 1 whatever the parity -- which is
         * where a span STARTED at the sprite puts it, and where the
         * whole of Denise does (hpos counted as the colour clock a
         * pixel ends in). It was HSTART + 2 for every sprite the walk
         * reached, before the walk clocked the beam a pixel ahead.
         */
        for (hs = 0x80; hs < 0x88; hs++) {
            uint8_t act[40];
            int first = -1;

            amigachips_desprites_reset(o);
            amigachips_desprites_write(o, SPR(0, 0), (hs >> 1) | 0x2c00);
            amigachips_desprites_write(o, SPR(0, 1), hs & 1);
            amigachips_desprites_write(o, SPR(0, 2), 0x8000);
            amigachips_desprites_span_active(o, 0x3e, 40, 2, NULL, NULL,
                                             act);
            for (i = 0; i < 40; i++) {
                if (act[i] && first < 0) {
                    first = (int)i;
                }
            }
            if (0x7c + first != (int)hs + 1) {
                printf("       HSTART $%03x shows at $%03x\n", hs,
                       0x7c + first);
                ok = 0;
            }
        }
        ck("HSTART $080..$087 each show at HSTART + 1", ok);
        amigachips_desprites_reset(o);
    }

    printf("\na faster sprite (AGA SPRES) starts at the same place\n");
    {
        int ok = 1;
        unsigned ppc, hs;

        /*
         * Walked at two, four and eight pixels a colour clock (a lores,
         * hires and super-hires sprite): the first pixel is at lores
         * HSTART + 1 for both parities, and sixteen sprite pixels are
         * 16, 8 and 4 lores pixels wide. The odd HSTART is the one
         * that needs the lores boundary rather than every pixel.
         */
        for (ppc = 2; ppc <= 8; ppc *= 2) {
            for (hs = 0x84; hs < 0x86; hs++) {
                uint8_t act[320];
                int first = -1, cnt = 0;

                amigachips_desprites_reset(d);
                amigachips_desprites_write(d, SPR(0, 0), (hs >> 1) | 0x2c00);
                amigachips_desprites_write(d, SPR(0, 1), hs & 1);
                amigachips_desprites_write(d, SPR(0, 2), 0xffff);
                amigachips_desprites_span_active(d, 0x3e, 40 * ppc, ppc,
                                                 NULL, NULL, act);
                for (i = 0; i < 40 * ppc; i++) {
                    if (act[i]) {
                        cnt++;
                        if (first < 0) {
                            first = (int)i;
                        }
                    }
                }
                if (first < 0 || (first * 2) % (int)ppc ||
                    0x7c + first * 2 / (int)ppc != (int)hs + 1 || cnt != 16) {
                    printf("       %u a colour clock, HSTART $%03x: first "
                           "pixel %d, %d pixels\n", ppc, hs, first, cnt);
                    ok = 0;
                }
            }
        }
        ck("at HSTART + 1, sixteen pixels, at every rate and parity", ok);
        amigachips_desprites_reset(d);
    }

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
