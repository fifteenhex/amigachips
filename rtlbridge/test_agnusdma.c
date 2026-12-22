/*
 * test_agnusdma.c - does Agnus's display DMA LIBRARY work, and what
 * does a frame of it cost?
 *
 * The chips are checked in tb/tb_agnus_bpldma.cpp, tb/tb_agnus_dma.cpp
 * and tb/tb_agnus_sprdma.cpp. This is the HOST's view: a renderer that
 * wants a line's worth of bitplane words and a line's worth of sprite
 * register writes, and lets the chip decide where they come from --
 * which is the whole point, because the fetch window, the pointers,
 * the modulos and the sprite list are what an emulator usually
 * reimplements and gets subtly wrong.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "amigachips_agnusdma.h"

#define R_DIWSTRT   0x08e
#define R_DIWSTOP   0x090
#define R_DDFSTRT   0x092
#define R_DDFSTOP   0x094
#define R_BPL1MOD   0x108
#define R_BPL2MOD   0x10a
#define R_BPL1PTH   0x0e0
#define R_SPR0PTH   0x120
#define R_SPR0POS   0x140
#define R_SPR0CTL   0x142
#define R_SPR0DATA  0x144
#define R_SPR0DATB  0x146
#define R_FMODE     0x1fc
#define R_DIWHIGH   0x1e4

#define CCKS        227

/* The sprite list lives here, as words. */
#define SPR_BASE    0x002000
#define SPR_WORDS   64

static int fails;

static void ck(const char *w, int ok)
{
    printf(ok ? "  ok   %s\n" : "  FAIL %s\n", w);
    if (!ok) {
        fails++;
    }
}

static struct {
    int plane;
    uint32_t addr;
} got[256];
static unsigned ngot;

static uint16_t sprmem[SPR_WORDS];

static struct {
    unsigned reg;
    uint16_t val;
} rga[64];
static unsigned nrga;

static void fetch(void *o, int plane, uint32_t addr)
{
    if (ngot < 256) {
        got[ngot].plane = plane;
        got[ngot].addr = addr;
        ngot++;
    }
}

static uint16_t read16(void *o, uint32_t addr)
{
    uint32_t w = (addr - SPR_BASE) >> 1;

    return w < SPR_WORDS ? sprmem[w] : 0;
}

static void rga_write(void *o, unsigned reg, uint16_t val)
{
    if (nrga < 64) {
        rga[nrga].reg = reg;
        rga[nrga].val = val;
        nrga++;
    }
}

static void ptr(AmigaChipsAgnusDma *a, int plane, uint32_t addr)
{
    amigachips_agnusdma_write(a, R_BPL1PTH + plane * 4, addr >> 16);
    amigachips_agnusdma_write(a, R_BPL1PTH + plane * 4 + 2, addr & 0xffff);
}

/* One line of beam, outside vertical blanking. */
static unsigned line(AmigaChipsAgnusDma *a, unsigned vpos)
{
    ngot = 0;
    nrga = 0;
    return amigachips_agnusdma_line(a, vpos, CCKS, 0, 0);
}

/* How many writes to one register this line, and the last value. */
static unsigned rga_count(unsigned reg, uint16_t *last)
{
    unsigned i, n = 0;

    for (i = 0; i < nrga; i++) {
        if (rga[i].reg == reg) {
            n++;
            if (last) {
                *last = rga[i].val;
            }
        }
    }
    return n;
}

int main(void)
{
    AmigaChipsAgnusDmaOps ops = { fetch, read16, rga_write, NULL };
    AmigaChipsAgnusDma *a = amigachips_agnusdma_new(&ops, 1, 1);  /* Alice */
    struct timespec t0, t1;
    double ms;
    unsigned n, y, i;
    uint16_t v;
    int ok;

    printf("\na line run in pieces is the same line\n");
    {
        static struct { int plane; uint32_t addr; } one[40000];
        static struct { unsigned reg; uint16_t val; } oner[8000];
        unsigned none = 0, noner = 0, pass;
        int same = 1;

        for (i = 0; i < SPR_WORDS; i++) {
            sprmem[i] = 0;
        }
        sprmem[0] = 0x3050;             /* VSTART $30, HSTART $A0 */
        sprmem[1] = 0x3800;             /* VSTOP $38 */
        for (i = 2; i < 18; i++) {
            sprmem[i] = (uint16_t)(0x1111 * i);
        }
        for (pass = 0; pass < 2; pass++) {
            unsigned k = 0, kr = 0;

            amigachips_agnusdma_reset(a);
            amigachips_agnusdma_write(a, R_SPR0PTH, SPR_BASE >> 16);
            amigachips_agnusdma_write(a, R_SPR0PTH + 2, SPR_BASE & 0xffff);
            amigachips_agnusdma_write(a, R_DDFSTRT, 0x0038);
            amigachips_agnusdma_write(a, R_DDFSTOP, 0x00d0);
            amigachips_agnusdma_write(a, R_DIWSTRT, 0x2c81);
            amigachips_agnusdma_write(a, R_DIWSTOP, 0xf4c1);
            ptr(a, 0, 0x002000);
            ptr(a, 1, 0x003000);
            amigachips_agnusdma_set_mode(a, 2, 0);
            for (y = 0; y < 312; y++) {
                ngot = 0;
                nrga = 0;
                if (pass == 0) {
                    amigachips_agnusdma_line(a, y, CCKS, y < 0x1a,
                                             y == 0x19);
                } else {
                    /* uneven pieces, some of them inside a fetch */
                    static const unsigned cut[] = {
                        0, 1, 0x15, 0x3a, 0x40, 0x41, 0x90, CCKS
                    };
                    for (i = 0; i + 1 < 8; i++) {
                        amigachips_agnusdma_line_part(a, y, cut[i],
                                                      cut[i + 1], CCKS,
                                                      y < 0x1a, y == 0x19);
                    }
                }
                for (i = 0; i < ngot; i++) {
                    if (pass == 0) {
                        if (none < 40000) {
                            one[none].plane = got[i].plane;
                            one[none++].addr = got[i].addr;
                        }
                    } else if (k >= none || one[k].plane != got[i].plane ||
                               one[k++].addr != got[i].addr) {
                        same = 0;
                    }
                }
                for (i = 0; i < nrga; i++) {
                    if (pass == 0) {
                        if (noner < 8000) {
                            oner[noner].reg = rga[i].reg;
                            oner[noner++].val = rga[i].val;
                        }
                    } else if (kr >= noner || oner[kr].reg != rga[i].reg ||
                               oner[kr++].val != rga[i].val) {
                        same = 0;
                    }
                }
            }
            if (pass == 1) {
                same = same && k == none && kr == noner;
            }
        }
        printf("       %u bitplane words and %u sprite writes a frame\n",
               none, noner);
        ck("the same fetches and the same sprite writes, in order",
           same && none > 1000 && noner > 8);
        for (i = 0; i < SPR_WORDS; i++) {
            sprmem[i] = 0;
        }
        amigachips_agnusdma_reset(a);
    }

    printf("\nan AGA sprite fetch is as wide as FMODE says, control "
           "words too\n");
    {
        unsigned pos = 0, ctl = 0, data = 0, datb = 0;
        uint16_t pv = 0, cv = 0, dv = 0;

        amigachips_agnusdma_reset(a);
        for (i = 0; i < SPR_WORDS; i++) {
            sprmem[i] = 0;
        }
        /* four-word units: POS, CTL, then DATA and DATB of one line */
        sprmem[0] = 0x6080;             /* VSTART $60, HSTART $100 */
        sprmem[4] = 0x6100;             /* VSTOP $61 */
        for (i = 0; i < 4; i++) {
            sprmem[8 + i] = (uint16_t)(0xa000 + i);
            sprmem[12 + i] = (uint16_t)(0xb000 + i);
        }
        amigachips_agnusdma_write(a, R_SPR0PTH, SPR_BASE >> 16);
        amigachips_agnusdma_write(a, R_SPR0PTH + 2, SPR_BASE & 0xffff);
        amigachips_agnusdma_write(a, R_FMODE, 0x000c);
        for (y = 0; y < 0x61; y++) {
            ngot = nrga = 0;
            amigachips_agnusdma_line(a, y, CCKS, y < 0x1a, y == 0x19);
            for (i = 0; i < nrga; i++) {
                switch (rga[i].reg) {
                case R_SPR0POS:
                    pos++;
                    pv = rga[i].val;
                    break;
                case R_SPR0CTL:
                    ctl++;
                    cv = rga[i].val;
                    break;
                case R_SPR0DATA:
                    data++;
                    dv = rga[i].val;
                    break;
                case R_SPR0DATB:
                    datb++;
                    break;
                }
            }
        }
        printf("       POS %u x (%04x), CTL %u x (%04x), DATA %u x "
               "(last %04x), DATB %u x\n", pos, pv, ctl, cv, data, dv, datb);
        ck("one POS and one CTL, each the first word of its unit",
           pos == 1 && ctl == 1 && pv == 0x6080 && cv == 0x6100);
        ck("and four DATA and four DATB words on line $60",
           data == 4 && datb == 4 && dv == 0xa003);
        amigachips_agnusdma_write(a, R_FMODE, 0);
        for (i = 0; i < SPR_WORDS; i++) {
            sprmem[i] = 0;
        }
        amigachips_agnusdma_reset(a);
    }

    printf("\na DDFSTOP no line reaches carries the fetch over (Alice)\n");
    {
        unsigned got_slow = 0, got_fast = 0, pass;

        /*
         * DDF $38..$E8, one lores plane: agnus_bpldma.sv's DDF flop is
         * still set when the next line starts, so the fetch begins at
         * the hard start $18 -- 25 words, as the whole chip
         * (tb_agnus_alice) and a real A4000 give. The flop changes on
         * the clocks where hpos meets DDFSTRT and DDFSTOP whether or
         * not anything is fetched, so the bridge has to clock those
         * two: it did not, and gave 21.
         */
        for (pass = 0; pass < 2; pass++) {
            amigachips_agnusdma_reset(a);
            amigachips_agnusdma_clock_every(a, pass == 0);
            amigachips_agnusdma_write(a, R_DDFSTRT, 0x0038);
            amigachips_agnusdma_write(a, R_DDFSTOP, 0x00e8);
            amigachips_agnusdma_write(a, R_DIWSTRT, 0x2c81);
            amigachips_agnusdma_write(a, R_DIWSTOP, 0xf4c1);
            ptr(a, 0, 0x001000);
            amigachips_agnusdma_set_mode(a, 1, 0);
            for (y = 0; y < 0x30; y++) {
                n = line(a, y);
            }
            if (pass == 0) {
                got_slow = n;
            } else {
                got_fast = n;
            }
        }
        amigachips_agnusdma_clock_every(a, 0);
        printf("       every colour clock %u words, skipping %u; the fetch "
               "began at $%02x\n", got_slow, got_fast,
               (unsigned)amigachips_agnusdma_fetch_start(a));
        ck("25 words a line, and the same either way",
           got_slow == 25 && got_fast == 25);
        ck("and the line's fetch began at the hard start, $18",
           amigachips_agnusdma_fetch_start(a) == 0x18);
        amigachips_agnusdma_write(a, R_DDFSTOP, 0x00d0);
        for (y = 0x30; y < 0x33; y++) {
            n = line(a, y);
        }
        ck("$38..$D0: 20 words, from DDFSTRT",
           n == 20 && amigachips_agnusdma_fetch_start(a) == 0x38);
        amigachips_agnusdma_write(a, R_DDFSTRT, 0x003c);
        amigachips_agnusdma_write(a, R_DDFSTOP, 0x00d4);
        amigachips_agnusdma_set_mode(a, 1, 1);
        n = line(a, 0x33);
        n = line(a, 0x34);
        ck("hires $3C..$D4: 40 words, from $3C",
           n == 40 && amigachips_agnusdma_fetch_start(a) == 0x3c);
        amigachips_agnusdma_reset(a);
    }

    printf("\nsuper-hires: a word period of two colour clocks\n");
    {
        unsigned lo, hi, sh;
        AmigaChipsAgnusDma *o = amigachips_agnusdma_new(&ops, 0, 0);

        amigachips_agnusdma_reset(a);
        amigachips_agnusdma_write(a, R_DDFSTRT, 0x0038);
        amigachips_agnusdma_write(a, R_DDFSTOP, 0x00d0);
        amigachips_agnusdma_write(a, R_DIWSTRT, 0x2c81);
        amigachips_agnusdma_write(a, R_DIWSTOP, 0x2cc1);
        ptr(a, 0, 0x001000);
        for (y = 0; y < 0x2c; y++) {
            amigachips_agnusdma_line(a, y, CCKS, y < 0x1a, y == 0x19);
        }
        amigachips_agnusdma_set_mode(a, 1, 0);
        lo = line(a, 0x2c);
        amigachips_agnusdma_set_mode(a, 1, 1);
        hi = line(a, 0x2d);
        amigachips_agnusdma_set_shres(a, 1);
        sh = line(a, 0x2e);
        amigachips_agnusdma_set_shres(a, 0);
        printf("       DDF $38..$D0, one plane: lores %u, hires %u, "
               "super-hires %u words\n", lo, hi, sh);
        ck("each resolution fetches twice the one below it",
           lo == 20 && hi == 2 * lo && sh == 2 * hi);
        /* an OCS part has no SHRES: the same line stays hires */
        amigachips_agnusdma_write(o, R_DDFSTRT, 0x0038);
        amigachips_agnusdma_write(o, R_DDFSTOP, 0x00d0);
        amigachips_agnusdma_write(o, R_DIWSTRT, 0x2c81);
        amigachips_agnusdma_write(o, R_DIWSTOP, 0x2cc1);
        ptr(o, 0, 0x001000);
        for (y = 0; y < 0x2c; y++) {
            amigachips_agnusdma_line(o, y, CCKS, y < 0x1a, y == 0x19);
        }
        amigachips_agnusdma_set_mode(o, 1, 1);
        amigachips_agnusdma_set_shres(o, 1);
        ck("and an OCS Agnus ignores it", line(o, 0x2c) == hi);
        amigachips_agnusdma_free(o);
        amigachips_agnusdma_reset(a);
    }

    printf("agnus's display DMA: two windows, and they differ\n");

    /* A standard lores screen: DDF $38..$D0, DIW $2C81..$2CC1 */
    amigachips_agnusdma_write(a, R_DDFSTRT, 0x0038);
    amigachips_agnusdma_write(a, R_DDFSTOP, 0x00d0);
    amigachips_agnusdma_write(a, R_DIWSTRT, 0x2c81);
    amigachips_agnusdma_write(a, R_DIWSTOP, 0x2cc1);
    amigachips_agnusdma_write(a, R_BPL1MOD, 0);
    amigachips_agnusdma_write(a, R_BPL2MOD, 0);
    ptr(a, 0, 0x001000);
    amigachips_agnusdma_set_mode(a, 1, 0);

    printf("\nnothing is fetched above the display window\n");
    line(a, 0x10);
    ck("line $10 fetches nothing", ngot == 0);
    ck("and the chip says the line is not displayed",
       !amigachips_agnusdma_diw_line(a));

    printf("\nand inside it, a line's worth\n");
    n = line(a, 0x2c);
    printf("       %u words on the first displayed line\n", n);
    ck("twenty words, which is 320 pixels", n == 20);
    ck("the chip says this line is displayed",
       amigachips_agnusdma_diw_line(a));
    ok = 1;
    for (i = 0; i < ngot && i < 20; i++) {
        if (got[i].plane != 0 || got[i].addr != 0x1000 + i * 2) {
            printf("       fetch %u: plane %d at %06x\n", i, got[i].plane,
                   got[i].addr);
            ok = 0;
        }
    }
    ck("consecutive words of plane 1, from its pointer", ok);

    printf("\nand the modulo is added at the end of the line\n");
    amigachips_agnusdma_write(a, R_BPL1MOD, 40);
    line(a, 0x2d);
    /*
     * THE MODULO IS ADDED AT THE END OF A LINE, so a modulo written
     * after a line has run shows up on the line after THAT -- which
     * is why this runs two.
     */
    line(a, 0x2d);
    line(a, 0x2e);
    ck("the line after starts a modulo further on",
       ngot > 0 && got[0].addr == 0x1000 + 3 * 20 * 2 + 2 * 40);
    amigachips_agnusdma_write(a, R_BPL1MOD, 0);

    printf("\nthree planes are fetched in the chip's own order\n");
    ptr(a, 0, 0x002000);
    ptr(a, 1, 0x003000);
    ptr(a, 2, 0x004000);
    amigachips_agnusdma_set_mode(a, 3, 0);
    n = line(a, 0x2e);
    printf("       %u words for three planes\n", n);
    ck("sixty words: twenty of each", n == 60);
    {
        unsigned per[8] = { 0 };

        for (i = 0; i < ngot; i++) {
            if (got[i].plane < 8) {
                per[got[i].plane]++;
            }
        }
        ck("and each plane got twenty",
           per[0] == 20 && per[1] == 20 && per[2] == 20);
    }

    /* ---- THE SPRITES, which are a list the chip walks ---------------- */
    //
    // Sprite 0: four lines from $40 to $43, starting at colour clock
    // $80. The list is POS, CTL, then two words a line, then the next
    // entry -- and the chip is what knows that; the host only answers
    // reads and collects what the engine writes into Denise.
    printf("\na sprite is a list, and the chip walks it\n");
    amigachips_agnusdma_reset(a);
    memset(sprmem, 0, sizeof(sprmem));
    sprmem[0] = 0x4040;                 /* VSTART $40, HSTART $80 */
    sprmem[1] = 0x4400;                 /* VSTOP  $44 */
    for (i = 0; i < 4; i++) {
        sprmem[2 + i * 2] = 0xa000 + i;
        sprmem[3 + i * 2] = 0x5000 + i;
    }
    amigachips_agnusdma_write(a, R_SPR0PTH, SPR_BASE >> 16);
    amigachips_agnusdma_write(a, R_SPR0PTH + 2, SPR_BASE & 0xffff);

    /*
     * THE LIST IS PICKED UP IN VERTICAL BLANK. The engine takes a
     * POS/CTL pair on the LAST line of blanking, which is why a host
     * has to run the blanked lines too: start the frame at the top of
     * the picture and every sprite is silent for a frame.
     */
    ngot = 0; nrga = 0;
    amigachips_agnusdma_line(a, 0x18, CCKS, 1, 0);
    ck("nothing reaches Denise in the middle of blanking", nrga == 0);
    ngot = 0; nrga = 0;
    amigachips_agnusdma_line(a, 0x19, CCKS, 1, 1);
    /*
     * EIGHT channels, two words each: every sprite picks up a control
     * pair here, including the seven pointing at nothing, because the
     * engine does not know a list is empty until it has read it.
     */
    printf("       %u writes into Denise\n", nrga);
    ck("the last line of blanking fetches a control pair per channel",
       nrga == 16);
    ck("SPR0POS is the position word", rga_count(R_SPR0POS, &v) == 1);
    ck("...with the list's value", v == 0x4040);
    ck("SPR0CTL is the control word", rga_count(R_SPR0CTL, &v) == 1);
    ck("...with the list's value", v == 0x4400);

    line(a, 0x3f);
    ck("nothing is written above VSTART",
       rga_count(R_SPR0DATA, NULL) == 0);

    ok = 1;
    for (i = 0; i < 4; i++) {
        uint16_t da = 0, db = 0;

        line(a, 0x40 + i);
        if (rga_count(R_SPR0DATA, &da) != 1 ||
            rga_count(R_SPR0DATB, &db) != 1 ||
            da != 0xa000 + i || db != 0x5000 + i) {
            printf("       line %x: DATA %04x DATB %04x (%u, %u writes)\n",
                   0x40 + i, da, db, rga_count(R_SPR0DATA, NULL),
                   rga_count(R_SPR0DATB, NULL));
            ok = 0;
        }
    }
    ck("four lines of data, two words each, in order", ok);

    /*
     * AND AT VSTOP THE LIST CONTINUES. The two words fetched on the
     * stop line are the NEXT entry's control words, which is how one
     * sprite channel shows several sprites down a screen -- and why
     * eight hardware sprites can draw more than eight things.
     */
    line(a, 0x44);
    ck("VSTOP fetches control words and not data",
       rga_count(R_SPR0POS, NULL) == 1 &&
       rga_count(R_SPR0CTL, NULL) == 1 &&
       rga_count(R_SPR0DATA, NULL) == 0);

    /* ---- AGA's WIDE FETCH ------------------------------------------- */
    //
    // FMODE makes a bitplane fetch two or four words, and the point
    // of it is NOT more data: it is the SAME data in fewer slots, so
    // that a deeper or wider display fits in the time a line has. An
    // AGA Workbench is exactly this -- $38 to $D8 with FMODE 3, which
    // is eleven fetches of four words, 44 words a plane.
    printf("\nAGA fetches four words at a time, in a quarter of the "
           "slots\n");
    {
        unsigned per[8] = { 0 };
        int shape = 1;

        amigachips_agnusdma_reset(a);
        amigachips_agnusdma_write(a, R_DDFSTRT, 0x0038);
        amigachips_agnusdma_write(a, R_DDFSTOP, 0x00d8);
        amigachips_agnusdma_write(a, R_DIWSTRT, 0x2c81);
        amigachips_agnusdma_write(a, R_DIWSTOP, 0x2cc1);
        amigachips_agnusdma_write(a, R_FMODE, 0x0003);
        ptr(a, 0, 0x001000);
        ptr(a, 1, 0x020000);
        amigachips_agnusdma_set_mode(a, 2, 1);
        /*
         * TWO LINES, and the second is the one looked at: the plane
         * counter is set at the END of a line -- which is where the
         * modulo is added too -- so the first line after a reset
         * starts at plane 1 rather than at the top one. In a machine
         * the lines never stop coming.
         */
        line(a, 0x2c);
        n = line(a, 0x2d);
        for (i = 0; i < ngot; i++) {
            if (got[i].plane < 8) {
                per[got[i].plane]++;
            }
        }
        printf("       %u words: %u for plane 1, %u for plane 2\n",
               n, per[0], per[1]);
        ck("forty-four words a plane, which is what that screen's "
           "modulo expects", per[0] == 44 && per[1] == 44);
        /* four consecutive words of one plane, then four of the next */
        for (i = 0; i + 1 < ngot && i < 8; i++) {
            if (got[i].plane == got[i + 1].plane) {
                shape = shape && got[i + 1].addr == got[i].addr + 2;
            }
        }
        ck("and each fetch is four consecutive words of one plane",
           shape && got[0].plane == 1 && got[4].plane == 0 &&
           got[3].addr == got[0].addr + 6 && got[4].addr == 0x001000 + 44 * 2);
    }

    /* ---- THE SKIPPED CLOCKS ARE THE SAME CHIP ----------------------- */
    //
    // The bridge does not clock a model on a colour clock it cannot
    // act on. That is a claim about the RTL, so it is checked rather
    // than asserted: a whole frame each way, and every fetch and
    // every write into Denise compared.
    printf("\nthe clocks it skips change nothing\n");
    {
        static struct { int plane; uint32_t addr; } slow[40000];
        static struct { unsigned reg; uint16_t val; } slowr[8000];
        unsigned nslow = 0, nslowr = 0, pass;
        int same = 1;

        for (pass = 0; pass < 2; pass++) {
            unsigned k = 0, kr = 0;

            amigachips_agnusdma_reset(a);
            amigachips_agnusdma_write(a, R_SPR0PTH, SPR_BASE >> 16);
            amigachips_agnusdma_write(a, R_SPR0PTH + 2, SPR_BASE & 0xffff);
            amigachips_agnusdma_write(a, R_DDFSTRT, 0x0038);
            amigachips_agnusdma_write(a, R_DDFSTOP, 0x00d0);
            amigachips_agnusdma_write(a, R_DIWSTRT, 0x2c81);
            amigachips_agnusdma_write(a, R_DIWSTOP, 0xf4c1);
            ptr(a, 0, 0x002000);
            ptr(a, 1, 0x003000);
            ptr(a, 2, 0x004000);
            amigachips_agnusdma_set_mode(a, 3, 0);
            amigachips_agnusdma_clock_every(a, pass == 0);

            clock_gettime(CLOCK_MONOTONIC, &t0);
            for (y = 0; y < 312; y++) {
                ngot = 0;
                nrga = 0;
                amigachips_agnusdma_line(a, y, CCKS, y < 0x1a, y == 0x19);
                for (i = 0; i < ngot; i++) {
                    if (pass == 0) {
                        if (nslow < 40000) {
                            slow[nslow].plane = got[i].plane;
                            slow[nslow++].addr = got[i].addr;
                        }
                    } else if (k >= nslow || slow[k].plane != got[i].plane ||
                               slow[k++].addr != got[i].addr) {
                        same = 0;
                    }
                }
                for (i = 0; i < nrga; i++) {
                    if (pass == 0) {
                        if (nslowr < 8000) {
                            slowr[nslowr].reg = rga[i].reg;
                            slowr[nslowr++].val = rga[i].val;
                        }
                    } else if (kr >= nslowr || slowr[kr].reg != rga[i].reg ||
                               slowr[kr++].val != rga[i].val) {
                        same = 0;
                    }
                }
            }
            clock_gettime(CLOCK_MONOTONIC, &t1);
            ms = (t1.tv_sec - t0.tv_sec) * 1000.0 +
                 (t1.tv_nsec - t0.tv_nsec) / 1e6;
            printf("       %s: %u fetches, %u writes into Denise, "
                   "%.2f ms a frame, %.0f%% of a core\n",
                   pass == 0 ? "every colour clock " : "only the ones that act",
                   pass == 0 ? nslow : k, pass == 0 ? nslowr : kr,
                   ms, ms / 20.0 * 100.0);
            if (pass == 1) {
                same = same && k == nslow && kr == nslowr;
            }
        }
        ck("the same fetches and the same writes, either way", same);
        ck("and a frame costs less than a frame is worth", ms < 20.0);
    }

    /*
     * AND AN AGNUS BEFORE ALICE IS A DIFFERENT PART: six pointers,
     * no FMODE. Writing FMODE there changes nothing, because the
     * register is not in the chip -- so the same window fetches the
     * same twenty words whatever is written to $1FC.
     */
    printf("\nan Agnus before Alice has no FMODE to widen\n");
    {
        AmigaChipsAgnusDma *o = amigachips_agnusdma_new(&ops, 0, 0);
        unsigned narrow, wide_try;

        amigachips_agnusdma_write(o, R_DDFSTRT, 0x0038);
        amigachips_agnusdma_write(o, R_DDFSTOP, 0x00d0);
        amigachips_agnusdma_write(o, R_DIWSTRT, 0x2c81);
        amigachips_agnusdma_write(o, R_DIWSTOP, 0x2cc1);
        amigachips_agnusdma_write(o, R_BPL1PTH, 0x0000);
        amigachips_agnusdma_write(o, R_BPL1PTH + 2, 0x1000);
        amigachips_agnusdma_set_mode(o, 1, 0);
        ngot = 0; nrga = 0;
        narrow = amigachips_agnusdma_line(o, 0x2c, CCKS, 0, 0);
        amigachips_agnusdma_write(o, R_FMODE, 0x0003);
        ngot = 0; nrga = 0;
        wide_try = amigachips_agnusdma_line(o, 0x2d, CCKS, 0, 0);
        printf("       %u words, and %u after writing FMODE 3\n",
               narrow, wide_try);
        ck("twenty words either way", narrow == 20 && wide_try == 20);
        amigachips_agnusdma_free(o);
    }

    /*
     * DIWHIGH IS ECS, and it is the chip's parameter rather than the
     * block's default: agnus8367.sv builds the fetch engine with the
     * part's ECS, and this bridge used to leave it at 0 for every
     * machine. The test asks each of the three builds the same
     * question -- a window whose stop is $1F4 by DIWHIGH and $0F4
     * without it -- and the OCS part has to say NO: a check that only
     * the ECS build passes is the one that says the parameter is set.
     */
    printf("\nDIWHIGH: an ECS or AGA Agnus has it, an OCS one has not\n");
    {
        static const struct { int ecs, aga; const char *name; } part[] = {
            { 0, 0, "OCS" }, { 1, 0, "ECS" }, { 1, 1, "AGA" },
        };

        for (i = 0; i < 3; i++) {
            AmigaChipsAgnusDma *o = amigachips_agnusdma_new(&ops,
                                                            part[i].ecs,
                                                            part[i].aga);
            unsigned below, beyond, undone;
            int shown;

            amigachips_agnusdma_write(o, R_DDFSTRT, 0x0038);
            amigachips_agnusdma_write(o, R_DDFSTOP, 0x00d0);
            amigachips_agnusdma_write(o, R_DIWSTRT, 0x2c81);
            amigachips_agnusdma_write(o, R_DIWSTOP, 0xf4c1);   /* $0F4 */
            amigachips_agnusdma_write(o, R_BPL1PTH, 0x0000);
            amigachips_agnusdma_write(o, R_BPL1PTH + 2, 0x1000);
            amigachips_agnusdma_set_mode(o, 1, 0);
            ngot = 0; nrga = 0;
            below = amigachips_agnusdma_line(o, 0x80, CCKS, 0, 0);
            /* V10..V8 of the stop = 1, H8 of the stop = 1 (as made up) */
            amigachips_agnusdma_write(o, R_DIWHIGH, 0x2100);
            ngot = 0; nrga = 0;
            beyond = amigachips_agnusdma_line(o, 0x100, CCKS, 0, 0);
            shown = amigachips_agnusdma_diw_line(o);
            /* ...and a DIWSTOP write puts the made-up bits back */
            amigachips_agnusdma_write(o, R_DIWSTOP, 0xf4c1);
            ngot = 0; nrga = 0;
            undone = amigachips_agnusdma_line(o, 0x101, CCKS, 0, 0);
            printf("       %s: %u words on line $80, %u on line $100 "
                   "after DIWHIGH, %u after DIWSTOP again\n",
                   part[i].name, below, beyond, undone);
            ck("line $80 is inside the window on every part", below == 20);
            if (part[i].ecs) {
                ck("DIWHIGH moves the stop to $1F4, so line $100 fetches",
                   beyond == 20 && shown);
                ck("and writing DIWSTOP undoes it", undone == 0);
            } else {
                ck("an OCS Agnus has no DIWHIGH: line $100 fetches nothing",
                   beyond == 0 && !shown);
            }
            amigachips_agnusdma_free(o);
        }
    }

    amigachips_agnusdma_free(a);
    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    return fails ? 1 : 0;
}
