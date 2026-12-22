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
#include "amigachips_models.h"

#include "Vdenise_sprites.h"
#include "Vdenise_priority.h"
#include "Vdenise_sprites_ocs.h"
#include "Vdenise_priority_ocs.h"
#include "verilated.h"

#include <cstdlib>

#define A_BPLCON3   0x106
#define A_BPLCON4   0x10c

/*
 * TWO PARTS AGAIN. A Lisa's sprite shifters are 64 bits and its
 * priority resolver has eight planes to compare; a Denise's are 16
 * and six. Which a machine has is the machine's business, and an OCS
 * guest cannot reach the AGA widths because they are not built.
 */
struct AmigaChipsDeSprites {
    Vdenise_sprites *spr;
    Vdenise_priority *pri;
    Vdenise_sprites_ocs *spr6;
    Vdenise_priority_ocs *pri6;
    uint16_t bplcon3;
    uint16_t bplcon4;
    uint8_t armed;              /* which sprites a DATA write has armed */
};

#define S(d, expr) ((d)->spr6 ? ((d)->spr6->expr) : ((d)->spr->expr))
#define P(d, expr) ((d)->pri6 ? ((d)->pri6->expr) : ((d)->pri->expr))

template <typename A, typename B> static void step2(A *a, B *b)
{
    a->eval();
    b->eval();
    a->clk = 0;
    b->clk = 0;
    a->eval();
    b->eval();
    a->clk = 1;
    b->clk = 1;
    a->eval();
    b->eval();
}

static void step(AmigaChipsDeSprites *d)
{
    if (d->spr6) {
        step2(d->spr6, d->pri6);
    } else {
        step2(d->spr, d->pri);
    }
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
    P(d, pf2of) = (d->bplcon3 >> 10) & 7;
    P(d, bplam) = (d->bplcon4 >> 8) & 0xff;
    P(d, esprm) = (d->bplcon4 >> 4) & 0xf;
    P(d, osprm) = d->bplcon4 & 0xf;
    P(d, eval());
}

template <typename A> static void init_spr(A *a)
{
    a->clk = 0;
    a->rst = 1;
    a->we = 0;
    a->addr = 0;
    a->din = 0;
    a->pix_en = a->lo_en = 0;
    a->lo_end = 0;
    a->hpos = 0;
    a->eval();
}

template <typename B> static void init_pri(B *b)
{
    b->clk = 0;
    b->rst = 1;
    b->we = 0;
    b->addr = 0;
    b->din = 0;
    b->planes = 0;
    b->pf1 = 0;
    b->pf2 = 0;
    b->eval();
}

template <typename A, typename B>
static void span(A *s, B *p, unsigned hpos, unsigned npix, unsigned ppc,
                 const uint8_t *pf, uint8_t *out, uint8_t *active)
{
    unsigned i;

    /*
     * THE COMPARISON FIRST. A sprite starts when the beam reaches
     * HSTART, and the chip loads its counter on the clock that sees
     * it -- so the span begins with one clock at the starting colour
     * clock and no pixel, and the pixels follow.
     */
    s->hpos = hpos & 0x1ff;
    s->pix_en = s->lo_en = 0;
    step2(s, p);

    for (i = 0; i < npix; i++) {
        /*
         * THE BEAM A PIXEL AHEAD: each pixel is clocked with the colour
         * clock it ENDS in, which is where the chip's hpos has got to by
         * the edge that shows it (the whole of Denise is driven the
         * same way). Clocked with the one it starts in, a sprite whose
         * HSTART the walk reached -- rather than one the span started
         * at -- showed a lores pixel right of where it belongs, and two
         * sprites at the same parity sixteen pixels apart came out
         * seventeen apart.
         */
        s->hpos = (hpos + (i + 1) / ppc) & 0x1ff;
        s->pix_en = s->lo_en = 0;
        s->eval();
        p->sprdat = s->sprdat;
        p->attach = s->attach;
        p->planes = pf ? pf[i] : 0;
        p->eval();
        if (out) {
            out[i] = p->index;
        }
        if (active) {
            active[i] = s->active;
        }
        /*
         * ...and the pixel moves on. `lo_en` is the LORES boundary,
         * which is every pixel at the lores rate and every second or
         * fourth for a sprite faster than that (AGA's SPRES): an odd
         * HSTART starts half a colour clock in whatever the sprite's
         * own rate, which is the clock BEFORE the second half of the
         * colour clock begins -- `ppc/2 - 1` pixels after the one
         * hpos arrived on, counted as the walk counts it.
         */
        s->pix_en = 1;
        s->lo_en = (i % (ppc / 2 ? ppc / 2 : 1)) == (ppc / 2 ? ppc / 2 - 1 : 0);
        step2(s, p);
        s->pix_en = s->lo_en = 0;
    }
}

extern "C" {

AmigaChipsDeSprites *amigachips_desprites_new(int aga)
{
    AmigaChipsDeSprites *d =
        (AmigaChipsDeSprites *)calloc(1, sizeof(*d));

    if (!d) {
        return NULL;
    }
    if (aga) {
        d->spr = AC_NEW(Vdenise_sprites);
        d->pri = AC_NEW(Vdenise_priority);
        init_spr(d->spr);
        init_pri(d->pri);
    } else {
        d->spr6 = AC_NEW(Vdenise_sprites_ocs);
        d->pri6 = AC_NEW(Vdenise_priority_ocs);
        init_spr(d->spr6);
        init_pri(d->pri6);
    }
    /*
     * SINGLE PLAYFIELD. A host that drew dual playfields would have
     * to split the planes itself -- which is denise_bitplanes.sv's
     * job and not this bridge's -- so `dblpf` is tied off and `pf1`
     * and `pf2` with it. The index then comes from `planes`.
     */
    P(d, dblpf) = 0;
    P(d, pf_ena) = 1;
    P(d, spr_ena) = 1;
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
    delete d->spr6;
    delete d->pri6;
    free(d);
}

void amigachips_desprites_reset(AmigaChipsDeSprites *d)
{
    S(d, rst) = 1;
    P(d, rst) = 1;
    step(d);
    step(d);
    S(d, rst) = 0;
    P(d, rst) = 0;
    S(d, eval());
    P(d, eval());
    d->armed = 0;
}

void amigachips_desprites_write(AmigaChipsDeSprites *d, unsigned addr,
                                uint16_t val)
{
    unsigned r = (addr >> 1) & 0xff;

    S(d, addr) = r;
    S(d, we) = 1;
    S(d, din) = val;
    P(d, addr) = r;
    P(d, we) = 1;
    P(d, din) = val;
    step(d);
    S(d, we) = 0;
    P(d, we) = 0;
    S(d, eval());
    P(d, eval());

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
    if (!ppc) {
        ppc = 2;
    }
    amigachips_desprites_span_active(d, hpos, npix, ppc, pf, out, NULL);
}

void amigachips_desprites_span_active(AmigaChipsDeSprites *d, unsigned hpos,
                                      unsigned npix, unsigned ppc,
                                      const uint8_t *pf, uint8_t *out,
                                      uint8_t *active)
{
    if (!ppc) {
        ppc = 2;
    }
    if (d->spr6) {
        span(d->spr6, d->pri6, hpos, npix, ppc, pf, out, active);
    } else {
        span(d->spr, d->pri, hpos, npix, ppc, pf, out, active);
    }
}

int amigachips_desprites_any(const AmigaChipsDeSprites *d)
{
    return d->armed != 0;
}

}
