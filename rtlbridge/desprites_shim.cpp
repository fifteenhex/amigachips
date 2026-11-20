/*
 * desprites_shim.cpp - amigachips_desprites.h over Denise's sprite
 * shifters and the priority resolver behind them.
 *
 * TWO BLOCKS, AND FOUR WIRES THAT ARE NEITHER'S. BPLCON3 and BPLCON4
 * are decoded at Denise's TOP level rather than inside either block
 * (denise8362.sv), so a bridge over the two blocks has to supply what
 * that level supplies. The four lines below are quoted from it rather
 * than worked out again -- they are the chip's wiring, and the only
 * reason they are here is that the top level is not.
 *
 * THE COST IS WHAT A SPRITE COVERS. Both blocks are per pixel, and a
 * frame of pixels through them is eleven milliseconds; a frame of
 * SPRITE pixels is a fraction of one, because a sprite is sixteen
 * pixels wide. The host walks the span and nothing else.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include "amigachips_desprites.h"

#include "Vdenise_sprites.h"
#include "Vdenise_priority.h"
#include "verilated.h"

#include <cstdlib>

#define A_BPLCON3   0x106
#define A_BPLCON4   0x10c

struct AmigaChipsDeSprites {
    Vdenise_sprites *spr;
    Vdenise_priority *pri;
    uint16_t bplcon3;
    uint16_t bplcon4;
    uint8_t armed;              /* which sprites a DATA write has armed */
};

static void step(AmigaChipsDeSprites *d)
{
    d->spr->eval();
    d->pri->eval();
    d->spr->clk = 0;
    d->pri->clk = 0;
    d->spr->eval();
    d->pri->eval();
    d->spr->clk = 1;
    d->pri->clk = 1;
    d->spr->eval();
    d->pri->eval();
}

/*
 * denise8362.sv, lines 265-276: PF2OF out of BPLCON3 and BPLAM,
 * ESPRM and OSPRM out of BPLCON4 -- and the two sprite offsets
 * default to ONE and not zero, because a sprite's colours are 16..31
 * on every part before AGA and the nibble is the high half of the
 * index.
 */
static void deconf(AmigaChipsDeSprites *d)
{
    d->pri->pf2of = (d->bplcon3 >> 10) & 7;
    d->pri->bplam = (d->bplcon4 >> 8) & 0xff;
    d->pri->esprm = (d->bplcon4 >> 4) & 0xf;
    d->pri->osprm = d->bplcon4 & 0xf;
    d->pri->eval();
}

extern "C" {

AmigaChipsDeSprites *amigachips_desprites_new(void)
{
    AmigaChipsDeSprites *d =
        (AmigaChipsDeSprites *)calloc(1, sizeof(*d));

    if (!d) {
        return NULL;
    }
    d->spr = new Vdenise_sprites;
    d->pri = new Vdenise_priority;

    d->spr->clk = 0;
    d->spr->rst = 1;
    d->spr->we = 0;
    d->spr->addr = 0;
    d->spr->din = 0;
    d->spr->pix_en = 0;
    d->spr->hpos = 0;

    d->pri->clk = 0;
    d->pri->rst = 1;
    d->pri->we = 0;
    d->pri->addr = 0;
    d->pri->din = 0;
    d->pri->planes = 0;
    d->pri->pf1 = 0;
    d->pri->pf2 = 0;
    /*
     * SINGLE PLAYFIELD. A host that drew dual playfields would have
     * to split the planes itself -- which is denise_bitplanes.sv's
     * job and not this bridge's -- so `dblpf` is tied off and `pf1`
     * and `pf2` with it. The index then comes from `planes`.
     */
    d->pri->dblpf = 0;
    d->pri->pf_ena = 1;
    d->pri->spr_ena = 1;
    /*
     * BPLCON4's RESET VALUE IS $0011, which is what makes a sprite's
     * colours 16..31 before anybody writes it -- the nibble is the
     * high half of the index. A guest that never writes the register
     * at all, which is every OCS and ECS guest, gets exactly what
     * those parts do.
     */
    d->bplcon4 = 0x0011;
    deconf(d);

    amigachips_desprites_reset(d);
    return d;
}

void amigachips_desprites_free(AmigaChipsDeSprites *d)
{
    if (!d) {
        return;
    }
    delete d->spr;
    delete d->pri;
    free(d);
}

void amigachips_desprites_reset(AmigaChipsDeSprites *d)
{
    d->spr->rst = 1;
    d->pri->rst = 1;
    step(d);
    step(d);
    d->spr->rst = 0;
    d->pri->rst = 0;
    d->spr->eval();
    d->pri->eval();
    d->armed = 0;
}

void amigachips_desprites_write(AmigaChipsDeSprites *d, unsigned addr,
                                uint16_t val)
{
    unsigned r = (addr >> 1) & 0xff;

    d->spr->addr = r;
    d->spr->we = 1;
    d->spr->din = val;
    d->pri->addr = r;
    d->pri->we = 1;
    d->pri->din = val;
    step(d);
    d->spr->we = 0;
    d->pri->we = 0;
    d->spr->eval();
    d->pri->eval();

    if (addr == A_BPLCON3) {
        d->bplcon3 = val;
        deconf(d);
    } else if (addr == A_BPLCON4) {
        d->bplcon4 = val;
        deconf(d);
    }
    /*
     * ARMING is the chip's -- a DATA write arms a sprite and a CTL
     * write disarms it -- and this is a note of it for the host, so
     * that a line with nothing on it can skip the walk. It is not a
     * second copy of the rule: the chip still decides what a pixel
     * is, and a host that walked anyway would get the same answer.
     */
    if (addr >= 0x140 && addr <= 0x17f) {
        unsigned n = (addr >> 3) & 7;
        unsigned which = (addr >> 1) & 3;

        if (which == 2) {
            d->armed |= 1u << n;
        } else if (which == 1) {
            d->armed &= ~(1u << n);
        }
    }
}

void amigachips_desprites_span(AmigaChipsDeSprites *d, unsigned hpos,
                               unsigned npix, unsigned ppc,
                               const uint8_t *pf, uint8_t *out)
{
    Vdenise_sprites *s = d->spr;
    Vdenise_priority *p = d->pri;
    unsigned i;

    if (!ppc) {
        ppc = 2;
    }

    /*
     * THE COMPARISON FIRST. A sprite starts when the beam reaches
     * HSTART, and the chip loads its counter on the clock that sees
     * it -- so the span begins with one clock at the starting colour
     * clock and no pixel, and the pixels follow.
     */
    s->hpos = hpos & 0x1ff;
    s->pix_en = 0;
    step(d);

    for (i = 0; i < npix; i++) {
        s->hpos = (hpos + i / ppc) & 0x1ff;
        s->pix_en = 0;
        s->eval();
        p->sprdat = s->sprdat;
        p->attach = s->attach;
        p->planes = pf ? pf[i] : 0;
        p->eval();
        if (out) {
            out[i] = p->index;
        }
        /* ...and the pixel moves on */
        s->pix_en = 1;
        step(d);
        s->pix_en = 0;
    }
}

int amigachips_desprites_any(const AmigaChipsDeSprites *d)
{
    return d->armed != 0;
}

}
