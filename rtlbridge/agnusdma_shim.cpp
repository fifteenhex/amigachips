/*
 * agnusdma_shim.cpp - amigachips_agnusdma.h over Agnus's display DMA.
 *
 * FOUR MODELS, WIRED TOGETHER AS THE CHIP LEVEL WIRES THEM:
 * agnus_bpldma asks for bitplane words, agnus_sprdma asks for sprite
 * words and says where they go in Denise, agnus_ptrdma holds the
 * sprite pointers and advances them, and agnus_dma decides whose slot
 * each colour clock is.
 *
 * THE ALLOCATOR IS NOT OPTIONAL and the first version of this shim
 * found out why: granting every request as it arrived fetched a word
 * every colour clock and read a hundred and fifty words where a line
 * has twenty. It is also where the sprites and the display meet --
 * the manual's "display DMA outranks sprite DMA in certain
 * conditions" is one `else if` in agnus_dma.sv, and it is the reason
 * a wide display costs you sprites on a real machine.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include "amigachips_agnusdma.h"
#include "amigachips_models.h"

#include "Vagnus_bpldma.h"
#include "Vagnus_bpldma_ocs.h"
#include "Vagnus_bpldma_ecs.h"
#include "Vagnus_dma.h"
#include "Vagnus_sprdma.h"
#include "Vagnus_ptrdma.h"
#include "verilated.h"

#include <cstdlib>

/*
 * THE FETCH ENGINE IS THE PART THE MACHINE HAS. Eight bitplane
 * pointers, FMODE and chip RAM page mode are ALICE's; an Agnus before
 * her has six pointers and none of the rest, so the six-plane build
 * is what an OCS or ECS machine gets and an AGA register write there
 * lands on a chip that has not got the register.
 *
 * ...AND ECS IS A THIRD PART, not a flavour of either: an ECS Agnus
 * has six pointers like the OCS one and DIWHIGH ($1E4) like Alice --
 * the display window's high bits as real registers. The chip sets
 * the block's ECS from the part (agnus8367.sv); this bridge used to
 * leave it at its default, OCS, for all three, so DIWHIGH was a write
 * to nothing even on an Alice.
 */
struct AmigaChipsAgnusDma {
    Vagnus_bpldma *top;         /* Alice: eight planes, ECS */
    Vagnus_bpldma_ocs *top6;    /* OCS: six planes */
    Vagnus_bpldma_ecs *top6e;   /* ECS: six planes, DIWHIGH */
    Vagnus_dma *slots;
    Vagnus_sprdma *spr;
    Vagnus_ptrdma *ptr;
    AmigaChipsAgnusDmaOps ops;
    int clock_every;            /* the slow path: see the header */
    /* DDFSTRT and DDFSTOP as written, for the colour clocks on which
     * the fetch engine's DDF flip-flop can change (see run_line) */
    unsigned ddfstrt, ddfstop;
    /* the mode, for the width of a fetch unit in colour clocks */
    int hires, shres;
    /* where this line's first bitplane fetch unit began, or -1 */
    int first_unit;
};

/*
 * CLOCKING A MODEL THAT CANNOT CHANGE IS WORK FOR NOTHING, and on
 * this bridge it is most of the work: four models times 227 colour
 * clocks times 312 lines is three hundred thousand evaluations a
 * frame. Two of them do not need it.
 *
 * The fetch engine's registers move on three things only -- a
 * register write, a granted fetch, and the end of a line, where the
 * modulo is added (rtl/agnus8367/agnus_bpldma.sv, the two always_ff
 * blocks). The sprite engine's move on the start of a line, where
 * the vertical comparison is made, and on a granted fetch
 * (agnus_sprdma.sv), and the pointer block's on a grant. Everything
 * else in both is combinational. So the clock is skipped when none
 * of those can happen, which is not an approximation but a property
 * of the RTL -- and amigachips_agnusdma_clock_every() turns the
 * skipping off so that a host can check the two against each other.
 * test_agnusdma.c does exactly that, and prints both costs.
 *
 * The ALLOCATOR is clocked every colour clock regardless: it holds
 * DMACON and the blitter's fairness counter, and it is one model
 * rather than three.
 */

template <typename T> static void clk_one(T *m)
{
    m->eval();
    m->clk = 0;
    m->eval();
    m->clk = 1;
    m->eval();
}

/*
 * The same edge in two evaluations rather than three: settling the
 * inputs and taking the clock low are one evaluation, because every
 * flop in these blocks is on the rising edge. The line walk does this
 * a thousand times a line.
 */
template <typename T> static void tick(T *m)
{
    m->clk = 0;
    m->eval();
    m->clk = 1;
    m->eval();
}

#define T(a, expr) ((a)->top6 ? ((a)->top6->expr) :                    \
                    (a)->top6e ? ((a)->top6e->expr) : ((a)->top->expr))

static void step(AmigaChipsAgnusDma *a)
{
    if (a->top6) {
        clk_one(a->top6);
    } else if (a->top6e) {
        clk_one(a->top6e);
    } else {
        clk_one(a->top);
    }
    clk_one(a->slots);
    clk_one(a->spr);
    clk_one(a->ptr);
}

/* One sprite's pointer out of the packed vector: sprite n is at
 * bit 20*n, and the pointer is a WORD address. */
static uint32_t spr_ptr(AmigaChipsAgnusDma *a, unsigned n)
{
    unsigned lsb = 20 * n;
    unsigned i = lsb / 32, o = lsb % 32;
    uint64_t v = (uint64_t)a->ptr->spr_addr[i] >> o;

    if (o + 20 > 32) {
        v |= (uint64_t)a->ptr->spr_addr[i + 1] << (32 - o);
    }
    return (uint32_t)(v & 0xfffff);
}

/* The sprite engine's writes into Denise, taken after the edge they
 * are made on. */
static void take_rga(AmigaChipsAgnusDma *a)
{
    if (a->spr->rga_we) {
        a->ops.rga_write(a->ops.opaque, (unsigned)a->spr->rga_addr << 1,
                         a->spr->rga_data);
    }
}

template <typename BPL>
static unsigned run_line(AmigaChipsAgnusDma *a, BPL *t, unsigned vpos,
                         unsigned h0, unsigned h1,
                         unsigned ccks, int vblank, int vblend)
{
    Vagnus_dma *d = a->slots;
    Vagnus_sprdma *sp = a->spr;
    Vagnus_ptrdma *pt = a->ptr;
    unsigned h, got = 0;
    /*
     * THE SPRITE ENGINE HAS NO BEAM INPUT but the line's, so it is
     * evaluated when one of its inputs has changed and not on every
     * colour clock: its outputs cannot move otherwise.
     */
    int sp_dirty = 1;

    if (h0 == 0) {
        a->first_unit = -1;
    }
    t->vpos = vpos & 0x7ff;
    sp->vpos = vpos & 0x1ff;
    sp->vblank = vblank ? 1 : 0;
    sp->vblend = vblend ? 1 : 0;

    for (h = h0; h < h1 && h < ccks; h++) {
        unsigned ack, n;

        t->hpos = h & 0x1ff;
        d->hpos = h & 0x1ff;
        t->line_end = (h == ccks - 1);
        /*
         * THE SPRITE ENGINE'S LINE BEGINS WHERE THE BEAM'S DOES: the
         * vertical comparison is made once, on the first colour clock,
         * because the two slots that follow have to know where their
         * words are going before the first of them is granted.
         */
        if (sp->line_start != (h == 0)) {
            sp->line_start = (h == 0);
            sp_dirty = 1;
        }
        t->clk = 0;
        t->eval();
        if (sp_dirty) {
            sp->eval();
            sp_dirty = 0;
        }

        /*
         * NOBODY ASKING, NOTHING TO DECIDE: the allocator's only clocked
         * state besides DMACON (which changes on a register write, not
         * here) is the count of refused CPU cycles, and this bridge
         * never asks for the CPU -- so on a colour clock with no
         * request it neither grants nor changes, and is not evaluated.
         * Most colour clocks of most lines are like that.
         */
        ack = 0;
        if (t->dma_req || sp->dma_req || a->clock_every) {
            /* the engines ask, the allocator decides whose slot this is */
            d->display_window = t->display_window;
            /* ...and the fetch width and where its units start, which
               only the fetch engine knows: both come out of FMODE and
               DDFSTRT. */
            d->bpl_words = t->bpl_words;
            d->bpl_start = t->bpl_start;
            d->bpl_req = t->dma_req;
            d->spr_req = sp->dma_req;
            d->clk = 0;
            d->eval();

            if (t->dma_req && d->bpl_ack) {
                /*
                 * ONE SLOT, AND EVERY WORD OF THE FETCH IN IT. On AGA a
                 * bitplane fetch is one, two or four words wide, and all
                 * of them belong to the slot that was granted -- the chip
                 * level holds the memory selected while the engine says
                 * there are words to come (`c_bpl & bpl_dma_more` in
                 * agnus8367.sv). A host that answered one word per grant
                 * instead spends four slots on a four-word fetch, and the
                 * planes come out of the window with different numbers of
                 * words: 44 for the first and 40 for the second, which
                 * drifts them apart by four words a line. That is what an
                 * AGA Workbench looked like before this loop was here.
                 */
                int w;

                /* which plane is the slot's, the allocator's to say: the
                   engine fetches it and holds it to the fetch's last word */
                t->slot_plane = d->bpl_slot_plane;
                t->dma_grant = 1;
                t->eval();
                if (a->first_unit < 0) {
                    /*
                     * The unit this first fetch belongs to: units are
                     * fetch-width colour clocks long and aligned to the
                     * engine's window start, of which `bpl_start` is
                     * the low five bits -- enough, as no unit is longer
                     * than 32.
                     */
                    unsigned unit = (unsigned)t->bpl_words <<
                                    (a->shres ? 1 : a->hires ? 2 : 3);

                    a->first_unit = (int)(h - ((h - t->bpl_start) &
                                               (unit - 1)));
                }
                for (w = 0; w < 8; w++) {
                    a->ops.bpl_fetch(a->ops.opaque, t->fetch_plane,
                                     (uint32_t)t->dma_addr << 1);
                    got++;
                    if (!t->dma_more) {
                        break;
                    }
                    /* the memory answers again inside the same slot */
                    t->dma_ack = 1;
                    clk_one(t);
                    t->dma_ack = 0;
                    t->dma_grant = 0;
                    t->eval();
                }
                t->dma_ack = 1;
            }

            ack = d->spr_ack & sp->dma_req;
            if (ack) {
                int w;

                for (n = 0; n < 8 && !(ack & (1u << n)); n++) {
                }
                /*
                 * ONE SLOT, AND EVERY WORD OF THE FETCH IN IT -- the same
                 * as a wide bitplane fetch, and for the same reason: the
                 * engine holds the slot while it says there are words to
                 * come (`dma_more`; agnus8367.sv keeps c_spr granted). An
                 * AGA sprite fetches two or four words for each of POS,
                 * CTL, DATA and DATB, and answering one word a slot read
                 * the second word of POS as CTL and the CTL word as data:
                 * a 32-pixel sprite showed three pixels and a 64-pixel one
                 * none.
                 */
                for (w = 0; w < 8; w++) {
                    /*
                     * The POINTER is the pointer block's, and the word
                     * goes back to the engine because the engine reads
                     * it: a control word tells it where the sprite is
                     * and when it stops.
                     */
                    sp->dma_din = a->ops.read16(a->ops.opaque,
                                                spr_ptr(a, n) << 1);
                    sp->dma_ack = ack;
                    pt->spr_ack = ack;
                    sp->eval();
                    if (!sp->dma_more) {
                        break;      /* the last word: clocked below */
                    }
                    tick(sp);
                    tick(pt);
                    take_rga(a);
                }
            }

            /* the allocator's inputs have not changed since it settled */
            d->clk = 1;
            d->eval();
        }
        /*
         * ...AND ON THE TWO COLOUR CLOCKS ITS DDF FLIP-FLOP CAN CHANGE:
         * agnus_bpldma.sv (39984e6) sets it where hpos meets DDFSTRT and
         * clears it where it meets DDFSTOP, whether or not anything is
         * fetched, and carries it over the line end. Skipping those two
         * clocks lost the carry, so a DDFSTOP the line never reaches
         * ($E8) fetched 21 lores words where the chip and a real A4000
         * fetch 25.
         */
        if (a->clock_every || t->dma_ack || t->line_end ||
            h == a->ddfstrt || h == a->ddfstop) {
            tick(t);
        }
        if (a->clock_every || sp->line_start || ack) {
            tick(sp);
            tick(pt);
            take_rga(a);
            sp_dirty = 1;
        }
        t->dma_ack = 0;
        t->dma_grant = 0;
        if (sp->dma_ack || sp->line_start) {
            sp_dirty = 1;
        }
        sp->dma_ack = 0;
        pt->spr_ack = 0;
        sp->line_start = 0;
    }
    t->line_end = 0;
    t->eval();
    return got;
}

extern "C" {

AmigaChipsAgnusDma *amigachips_agnusdma_new(const AmigaChipsAgnusDmaOps *ops,
                                            int ecs, int aga)
{
    AmigaChipsAgnusDma *a = (AmigaChipsAgnusDma *)calloc(1, sizeof(*a));

    if (!a || !ops || !ops->bpl_fetch || !ops->read16 || !ops->rga_write) {
        free(a);
        return NULL;
    }
    a->ops = *ops;
    if (aga) {
        a->top = AC_NEW(Vagnus_bpldma);
    } else if (ecs) {
        a->top6e = AC_NEW(Vagnus_bpldma_ecs);
    } else {
        a->top6 = AC_NEW(Vagnus_bpldma_ocs);
    }
    a->slots = AC_NEW(Vagnus_dma);
    a->spr = AC_NEW(Vagnus_sprdma);
    a->ptr = AC_NEW(Vagnus_ptrdma);

    a->slots->clk = 0;
    a->slots->rst = 1;
    a->slots->cck = 1;          /* every clock here is a colour clock */
    a->slots->we = 0;
    a->slots->addr = 0;
    a->slots->din = 0;
    a->slots->hpos = 0;
    a->slots->display_window = 0;
    a->slots->bpl_words = 1;
    a->slots->bpl_start = 0;
    a->slots->dsk_req = 0;
    a->slots->aud_req = 0;
    a->slots->spr_req = 0;
    a->slots->bpl_req = 0;
    a->slots->cop_req = 0;
    a->slots->blt_req = 0;
    a->slots->blt_want = 0;   // the host drives the blitter through its own C model
    a->slots->cpu_req = 0;
    a->slots->blt_busy = 0;
    a->slots->blt_zero = 0;

    T(a, clk) = 0;
    T(a, rst) = 1;
    T(a, we) = 0;
    T(a, addr) = 0;
    T(a, din) = 0;
    T(a, hpos) = 0;
    T(a, vpos) = 0;
    T(a, line_end) = 0;
    T(a, bpu) = 0;
    T(a, dma_ack) = 0;
    T(a, dma_grant) = 0;
    T(a, hard_disable) = 0;
    T(a, hires) = 0;

    a->spr->clk = 0;
    a->spr->rst = 1;
    a->spr->we = 0;
    a->spr->addr = 0;
    a->spr->din = 0;
    a->spr->vpos = 0;
    a->spr->line_start = 0;
    a->spr->vblank = 0;
    a->spr->vblend = 0;
    a->spr->dma_ena = 0;
    a->spr->words_wide = 1;
    a->spr->dma_ack = 0;
    a->spr->dma_din = 0;

    a->ptr->clk = 0;
    a->ptr->rst = 1;
    a->ptr->we = 0;
    a->ptr->addr = 0;
    a->ptr->din = 0;
    a->ptr->dsk_ack = 0;
    a->ptr->aud_ack = 0;
    a->ptr->aud_reload = 0;
    a->ptr->spr_ack = 0;

    amigachips_agnusdma_reset(a);
    return a;
}

void amigachips_agnusdma_free(AmigaChipsAgnusDma *a)
{
    if (!a) {
        return;
    }
    delete a->top;
    delete a->top6;
    delete a->top6e;
    delete a->slots;
    delete a->spr;
    delete a->ptr;
    free(a);
}

void amigachips_agnusdma_reset(AmigaChipsAgnusDma *a)
{
    a->ddfstrt = a->ddfstop = 0;
    T(a, rst) = 1;
    a->slots->rst = 1;
    a->spr->rst = 1;
    a->ptr->rst = 1;
    step(a);
    step(a);
    T(a, rst) = 0;
    a->slots->rst = 0;
    a->spr->rst = 0;
    a->ptr->rst = 0;
    T(a, eval());
    a->slots->eval();
    a->spr->eval();
    a->ptr->eval();
    /* bitplane and sprite DMA on: DMACON's DMAEN, BPLEN and SPREN */
    amigachips_agnusdma_write(a, 0x096, 0x8320);
}

void amigachips_agnusdma_write(AmigaChipsAgnusDma *a, unsigned addr,
                               uint16_t val)
{
    unsigned r = (addr >> 1) & 0xff;

    /*
     * EVERY BLOCK SEES EVERY WRITE, which is what the RGA bus does:
     * each one decodes the addresses it owns and ignores the rest.
     * DMACON is the allocator's and the sprite engine's -- the engine
     * needs SPREN as an enable, so it is handed on below.
     */
    T(a, addr) = r;
    T(a, we) = 1;
    T(a, din) = val;
    a->slots->addr = r;
    a->slots->we = 1;
    a->slots->din = val;
    a->spr->addr = r;
    a->spr->we = 1;
    a->spr->din = val;
    a->ptr->addr = r;
    a->ptr->we = 1;
    a->ptr->din = val;
    step(a);
    T(a, we) = 0;
    a->slots->we = 0;
    a->spr->we = 0;
    a->ptr->we = 0;
    T(a, eval());
    a->slots->eval();
    a->spr->eval();
    a->ptr->eval();

    /*
     * DMACON SPREN with DMAEN is the sprite engine's `dma_ena`, which
     * is what the chip level makes of it too
     * (`dmacon[9] & dmacon[5]` in agnus8367.sv). The register itself
     * is the allocator's and is read back from it rather than kept
     * here, so there is one copy of DMACON in this bridge.
     */
    a->spr->dma_ena = (a->slots->dmacon_out >> 9) & (a->slots->dmacon_out >> 5)
                      & 1;
    a->spr->words_wide = T(a, spr_words);
    a->spr->eval();

    if (r == (0x092 >> 1)) {
        a->ddfstrt = val & 0xff;
    } else if (r == (0x094 >> 1)) {
        a->ddfstop = val & 0xff;
    }
}

void amigachips_agnusdma_set_mode(AmigaChipsAgnusDma *a, unsigned bpu,
                                  int hires)
{
    T(a, bpu) = bpu & 0xf;
    T(a, hires) = hires ? 1 : 0;
    a->hires = hires ? 1 : 0;
    a->slots->bpu = bpu & 0xf;
    a->slots->hires = hires ? 1 : 0;
    T(a, eval());
    a->slots->eval();
}

void amigachips_agnusdma_set_shres(AmigaChipsAgnusDma *a, int shres)
{
    /* an OCS fetch engine has the input and the chip ties it low */
    T(a, shres) = (shres && !a->top6) ? 1 : 0;
    a->shres = (shres && !a->top6) ? 1 : 0;
    a->slots->shres = (shres && !a->top6) ? 1 : 0;
    T(a, eval());
    a->slots->eval();
}

unsigned amigachips_agnusdma_line(AmigaChipsAgnusDma *a, unsigned vpos,
                                  unsigned ccks, int vblank, int vblend)
{
    return amigachips_agnusdma_line_part(a, vpos, 0, ccks, ccks, vblank,
                                         vblend);
}

unsigned amigachips_agnusdma_line_part(AmigaChipsAgnusDma *a, unsigned vpos,
                                       unsigned h0, unsigned h1,
                                       unsigned ccks, int vblank, int vblend)
{
    if (a->top6) {
        return run_line(a, a->top6, vpos, h0, h1, ccks, vblank, vblend);
    }
    if (a->top6e) {
        return run_line(a, a->top6e, vpos, h0, h1, ccks, vblank, vblend);
    }
    return run_line(a, a->top, vpos, h0, h1, ccks, vblank, vblend);
}

void amigachips_agnusdma_set_harddis(AmigaChipsAgnusDma *a, int on)
{
    T(a, hard_disable) = on ? 1 : 0;
    T(a, eval());
}

void amigachips_agnusdma_clock_every(AmigaChipsAgnusDma *a, int on)
{
    a->clock_every = on ? 1 : 0;
}

int amigachips_agnusdma_fetch_start(const AmigaChipsAgnusDma *a)
{
    return a->first_unit;
}

int amigachips_agnusdma_diw_line(const AmigaChipsAgnusDma *a)
{
    return T(a, diw_line);
}

}
