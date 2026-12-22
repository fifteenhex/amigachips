/*
 * test_copper.c - does the copper LIBRARY work, and what does it cost?
 *
 * The chip is checked in tb/tb_agnus_copper.cpp. This is the host's
 * view, and the host's job here is unusual: the copper's pacing is
 * THE BEAM, so the host walks vpos and hpos past it and collects the
 * MOVEs that fall out, each with the position it happened at. That is
 * exactly what a renderer needs in order to replay a list that
 * changes the palette half way down the screen.
 *
 * AND IT PRINTS WHAT A FRAME COSTS, because "that would be too slow"
 * is a claim, and this is the measurement. A frame is 312 lines of
 * 113 steps at the chip's own two-colour-clock resolution.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "amigachips_copper.h"

#define R_COPCON    0x02e
#define R_COP1LCH   0x080
#define R_COP1LCL   0x082
#define R_COPJMP1   0x088

#define LINES       312
#define CCKS        227

static int fails;

static void ck(const char *w, int ok)
{
    printf(ok ? "  ok   %s\n" : "  FAIL %s\n", w);
    if (!ok) {
        fails++;
    }
}

static uint16_t list[1024];
static unsigned list_words;

struct Move {
    unsigned reg, vpos, hpos;
    uint16_t val;
};
static struct Move moves[64];
static unsigned nmoves;

static uint16_t mem_read(void *o, uint32_t addr)
{
    unsigned w = addr >> 1;

    return w < 1024 ? list[w] : 0xffff;
}

static void reg_write(void *o, unsigned reg, uint16_t val,
                      unsigned vpos, unsigned hpos)
{
    if (nmoves < 64) {
        moves[nmoves].reg = reg;
        moves[nmoves].val = val;
        moves[nmoves].vpos = vpos;
        moves[nmoves].hpos = hpos;
        nmoves++;
    }
}

static void ins(uint16_t a, uint16_t b)
{
    list[list_words++] = a;
    list[list_words++] = b;
}

int main(void)
{
    AmigaChipsCopperOps ops = { mem_read, reg_write, NULL };
    AmigaChipsCopper *c = amigachips_copper_new(&ops, 1);   /* ECS */
    struct timespec t0, t1;
    unsigned steps;
    double ms;

    printf("the copper: a processor whose clock is the beam\n");

    printf("\na list of MOVEs, run by walking a frame past it\n");
    list_words = nmoves = 0;
    memset(list, 0, sizeof(list));
    ins(0x0180, 0x0123);                /* MOVE #$0123, COLOR00 */
    ins(0x0182, 0x0456);                /* MOVE #$0456, COLOR01 */
    ins(0xffff, 0xfffe);                /* the end-of-list wait */
    amigachips_copper_write(c, R_COP1LCH, 0);
    amigachips_copper_write(c, R_COP1LCL, 0);
    amigachips_copper_set_dma(c, 1);
    amigachips_copper_run_frame(c, LINES, CCKS, 0);
    ck("both MOVEs happened", nmoves == 2);
    if (nmoves >= 2) {
        ck("COLOR00 first", moves[0].reg == 0x180 && moves[0].val == 0x0123);
        ck("then COLOR01", moves[1].reg == 0x182 && moves[1].val == 0x0456);
        ck("and both at the top of the frame", moves[0].vpos < 2);
    } else {
        fails += 3;
    }

    printf("\nand a WAIT really waits for the beam\n");
    list_words = nmoves = 0;
    memset(list, 0, sizeof(list));
    ins(0x6401, 0xff00);                /* WAIT line $64, any h */
    ins(0x0180, 0x0f00);                /* MOVE #$0F00, COLOR00 */
    ins(0xc801, 0xff00);                /* WAIT line $C8 */
    ins(0x0180, 0x000f);                /* MOVE #$000F, COLOR00 */
    ins(0xffff, 0xfffe);
    amigachips_copper_write(c, R_COP1LCH, 0);
    amigachips_copper_write(c, R_COP1LCL, 0);
    amigachips_copper_run_frame(c, LINES, CCKS, 0);
    ck("two MOVEs", nmoves == 2);
    if (nmoves >= 2) {
        ck("the first on line $64", moves[0].vpos == 0x64);
        ck("the second on line $C8", moves[1].vpos == 0xc8);
        ck("which is a mid-screen palette change, the copper's whole job",
           moves[0].val == 0x0f00 && moves[1].val == 0x000f);
    } else {
        fails += 3;
    }

    printf("\nCDANG: the copper may not write the DMA controller\n");
    list_words = nmoves = 0;
    memset(list, 0, sizeof(list));
    ins(0x0096, 0x8200);                /* MOVE to DMACON -- forbidden */
    ins(0x0180, 0x0abc);
    ins(0xffff, 0xfffe);
    amigachips_copper_write(c, R_COPCON, 0);        /* CDANG off */
    amigachips_copper_write(c, R_COP1LCH, 0);
    amigachips_copper_write(c, R_COP1LCL, 0);
    amigachips_copper_run_frame(c, LINES, CCKS, 0);
    ck("DMACON is above $080, so that one is allowed", nmoves == 2);
    list_words = nmoves = 0;
    memset(list, 0, sizeof(list));
    ins(0x0040, 0x1234);                /* MOVE to BLTCON0 */
    ins(0xffff, 0xfffe);
    amigachips_copper_write(c, R_COP1LCH, 0);
    amigachips_copper_write(c, R_COP1LCL, 0);
    amigachips_copper_run_frame(c, LINES, CCKS, 0);
    ck("but the blitter is not, without CDANG", nmoves == 0);
    amigachips_copper_write(c, R_COPCON, 0x0002);   /* CDANG on */
    nmoves = 0;
    amigachips_copper_write(c, R_COPJMP1, 0);
    amigachips_copper_run_frame(c, LINES, CCKS, 0);
    ck("with CDANG it is", nmoves == 1);

    /*
     * CDANG IS WHERE THE PARTS DIFFER, and the bridge used to build
     * every machine's copper as the OCS one (the block's default):
     * with CDANG an OCS copper may write $040 and up, an ECS or AGA one
     * every register (HRM; minimig agnus_copper.v; WinUAE custom.cpp,
     * `(copcon & 2) ? (ecs_agnus ? 0 : 0x40) : 0x80`). So the same
     * list is run on both builds, and the OCS one has to REFUSE the
     * write below $040: a check that only the ECS build passes is the
     * one that says the parameter is set.
     */
    printf("\nCDANG below $040: an ECS copper may, an OCS one may not\n");
    for (int ecs = 0; ecs < 2; ecs++) {
        AmigaChipsCopper *p = amigachips_copper_new(&ops, ecs);

        amigachips_copper_set_dma(p, 1);
        list_words = nmoves = 0;
        memset(list, 0, sizeof(list));
        ins(0x0020, 0x0001);            /* MOVE to DSKPTH, below $040 */
        ins(0x0040, 0x09f0);            /* MOVE to BLTCON0 */
        ins(0x0180, 0x0abc);
        ins(0xffff, 0xfffe);
        amigachips_copper_write(p, R_COPCON, 0x0002);   /* CDANG on */
        amigachips_copper_write(p, R_COP1LCH, 0);
        amigachips_copper_write(p, R_COP1LCL, 0);
        amigachips_copper_run_frame(p, LINES, CCKS, 0);
        printf("       %s: %u MOVEs, the first to $%03x\n",
               ecs ? "ECS" : "OCS", nmoves, nmoves ? moves[0].reg : 0);
        if (ecs) {
            ck("ECS with CDANG writes $020, and goes on",
               nmoves == 3 && moves[0].reg == 0x020 &&
               moves[1].reg == 0x040 && moves[2].reg == 0x180);
        } else {
            ck("OCS with CDANG refuses $020 and stops there", nmoves == 0);
        }
        /* and with CDANG off both stop below $080 */
        list_words = nmoves = 0;
        memset(list, 0, sizeof(list));
        ins(0x0040, 0x09f0);
        ins(0xffff, 0xfffe);
        amigachips_copper_write(p, R_COPCON, 0);
        amigachips_copper_write(p, R_COPJMP1, 0);
        amigachips_copper_run_frame(p, LINES, CCKS, 0);
        ck("without CDANG neither part writes $040", nmoves == 0);
        amigachips_copper_free(p);
    }

    printf("\na frame run a few lines at a time is the same frame\n");
    {
        struct Move whole[64];
        unsigned nwhole, v, n, i, same;
        static const unsigned piece[] = { 1, 3, 7, 2, 16, 5 };

        list_words = nmoves = 0;
        memset(list, 0, sizeof(list));
        ins(0x0180, 0x0111);                /* at the top */
        ins(0x2c07, 0xfffe);                /* WAIT $2C,$06 */
        ins(0x0180, 0x0222);
        ins(0x2c41, 0xfffe);                /* WAIT $2C,$40: the same line */
        ins(0x0180, 0x0333);
        ins(0x9001, 0xff00);                /* WAIT $90 */
        ins(0x0180, 0x0444);
        ins(0xffff, 0xfffe);
        amigachips_copper_write(c, R_COP1LCH, 0);
        amigachips_copper_write(c, R_COP1LCL, 0);
        amigachips_copper_run_frame(c, LINES, CCKS, 0);
        nwhole = nmoves;
        memcpy(whole, moves, sizeof(whole));
        nmoves = 0;
        for (v = 0, i = 0; v < LINES; v += n, i++) {
            n = piece[i % 6];
            if (v + n > LINES) {
                n = LINES - v;
            }
            amigachips_copper_run_lines(c, v, n, CCKS, 0);
        }
        same = nmoves == nwhole && nwhole == 4;
        for (i = 0; same && i < nwhole; i++) {
            same = moves[i].reg == whole[i].reg &&
                   moves[i].val == whole[i].val &&
                   moves[i].vpos == whole[i].vpos &&
                   moves[i].hpos == whole[i].hpos;
        }
        ck("four MOVEs, each at the same beam position both ways", same);

        /* ...and the same frame in pieces of lines */
        nmoves = 0;
        for (v = 0; v < LINES; v++) {
            amigachips_copper_run_part(c, v, 0, 7, 0);
            amigachips_copper_run_part(c, v, 7, 0x41, 0);
            amigachips_copper_run_part(c, v, 0x41, 0x42, 0);
            amigachips_copper_run_part(c, v, 0x42, CCKS, 0);
        }
        same = nmoves == nwhole && nwhole == 4;
        for (i = 0; same && i < nwhole; i++) {
            same = moves[i].reg == whole[i].reg &&
                   moves[i].val == whole[i].val &&
                   moves[i].vpos == whole[i].vpos &&
                   moves[i].hpos == whole[i].hpos;
        }
        ck("and in pieces of lines, cut at odd colour clocks", same);
    }

    printf("\nthe copper stops when its DMA does\n");
    amigachips_copper_set_dma(c, 0);
    nmoves = 0;
    amigachips_copper_run_frame(c, LINES, CCKS, 0);
    ck("nothing moved", nmoves == 0);
    amigachips_copper_set_dma(c, 1);

    printf("\nwhat a frame costs\n");
    list_words = nmoves = 0;
    memset(list, 0, sizeof(list));
    /* A list with a wait on every line, which is the expensive shape. */
    for (unsigned i = 0; i < 100; i++) {
        ins((uint16_t)((i + 1) << 8 | 1), 0xff00);
        ins(0x0180, (uint16_t)i);
    }
    ins(0xffff, 0xfffe);
    amigachips_copper_write(c, R_COP1LCH, 0);
    amigachips_copper_write(c, R_COP1LCL, 0);
    clock_gettime(CLOCK_MONOTONIC, &t0);
    steps = 0;
    for (unsigned f = 0; f < 50; f++) {
        nmoves = 0;
        steps += amigachips_copper_run_frame(c, LINES, CCKS, 0);
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    ms = (t1.tv_sec - t0.tv_sec) * 1000.0 +
         (t1.tv_nsec - t0.tv_nsec) / 1e6;
    printf("       %u steps a frame, %.2f ms a frame, %.1f%% of a core\n",
           steps / 50, ms / 50, ms / (50 * 20.0) * 100.0);
    ck("a second of frames takes less than a second",
       ms < 1000.0);

    amigachips_copper_free(c);
    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    return fails ? 1 : 0;
}
