/*
 * test_deniseio.c - Denise's mouse counters and her collision
 * detector, from C.
 *
 * The chips are checked in tb/tb_denise_mouse.cpp and
 * tb/tb_denise_collision.cpp. This is the host's view: a pointing
 * device that moves in steps, and the pixels a renderer is already
 * drawing.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include <stdio.h>
#include "amigachips_deniseio.h"

#define R_JOY0DAT   0x00a
#define R_JOY1DAT   0x00c
#define R_CLXDAT    0x00e
#define R_CLXCON    0x098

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
        printf("  FAIL %s: got %04x want %04x\n", w, got, want);
        fails++;
    }
}

int main(void)
{
    AmigaChipsDeniseIo *d = amigachips_deniseio_new(0);
    uint16_t v;
    int i;

    printf("denise's mouse and her collisions\n");

    printf("\nthe mouse is a quadrature encoder and the chip counts it\n");
    ckx("nothing has moved", amigachips_deniseio_read(d, R_JOY0DAT), 0);
    for (i = 0; i < 5; i++) {
        amigachips_deniseio_mouse_step(d, 0, 1, 0);
    }
    v = amigachips_deniseio_read(d, R_JOY0DAT);
    printf("       JOY0DAT %04x after five steps right\n", v);
    ckx("five to the right is five in the horizontal counter",
        v & 0xff, 5);
    ckx("and the vertical counter has not moved", v >> 8, 0);
    for (i = 0; i < 2; i++) {
        amigachips_deniseio_mouse_step(d, 0, -1, 0);
    }
    v = amigachips_deniseio_read(d, R_JOY0DAT);
    ckx("and back two is three", v & 0xff, 3);
    for (i = 0; i < 4; i++) {
        amigachips_deniseio_mouse_step(d, 0, 0, 1);
    }
    v = amigachips_deniseio_read(d, R_JOY0DAT);
    ckx("the vertical counter is the high byte", v >> 8, 4);
    /* the other port is a different pair of pins */
    amigachips_deniseio_mouse_step(d, 1, 1, 0);
    ckx("port 1 counts separately",
        amigachips_deniseio_read(d, R_JOY1DAT) & 0xff, 1);

    printf("\nand a collision is two things in one pixel\n");
    /*
     * CLXCON: plane 1 takes part (ENBP1, bit 6) and must be SET
     * (MVBP1, bit 0). Enabling every plane and requiring every one
     * of them to be 1 is a collision that cannot happen, which is
     * what the first version of this test asked for.
     */
    amigachips_deniseio_write(d, R_CLXCON, (1 << 6) | (1 << 0));
    amigachips_deniseio_read(d, R_CLXDAT);        /* clear it */
    /* a pixel with playfield 1 set and sprite 0 over it */
    amigachips_deniseio_pixel(d, 0x01, 0x01, 0);
    v = amigachips_deniseio_read(d, R_CLXDAT);
    printf("       CLXDAT %04x\n", v);
    /* bit 15 always reads 1 on this register, and is not a collision */
    ck("something collided", (v & 0x7fff) != 0);
    ckx("and reading it cleared it",
        amigachips_deniseio_read(d, R_CLXDAT) & 0x7fff, 0);
    /*
     * A PIXEL WITH NO SPRITE OVER IT collides with no sprite -- bits
     * 1 to 8 are the playfield-against-sprite ones. Bit 0 is the two
     * playfields against each other, and with only plane 1 enabled
     * the even-plane group has nothing to match, which the chip
     * reads as "matched": a disabled plane is ignored rather than
     * required to be zero, and that is in its own header.
     */
    amigachips_deniseio_pixel(d, 0x01, 0x00, 0);
    ckx("a lone playfield pixel hits no sprite",
        amigachips_deniseio_read(d, R_CLXDAT) & 0x01fe, 0);

    amigachips_deniseio_free(d);
    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    return fails ? 1 : 0;
}
