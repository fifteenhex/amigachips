/*
 * test_blitter.c - does the blitter LIBRARY work?
 *
 * The chip is checked in tb/tb_agnus_blitter.cpp. This is the host's
 * view: a blitter is a bus master with a boolean function in it, so
 * what has to work here is a host that plays chip RAM and gets the
 * words back in the right places -- the minterms, the masks, the
 * shifts and the modulos, through the DMA handshake rather than
 * through a function call.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include <stdio.h>
#include <string.h>
#include "amigachips_blitter.h"

#define R_BLTCON0   0x040
#define R_BLTCON1   0x042
#define R_BLTAFWM   0x044
#define R_BLTALWM   0x046
#define R_BLTCPTH   0x048
#define R_BLTBPTH   0x04c
#define R_BLTAPTH   0x050
#define R_BLTDPTH   0x054
#define R_BLTSIZE   0x058
#define R_BLTSIZV   0x05c
#define R_BLTSIZH   0x05e
#define R_BLTCMOD   0x060
#define R_BLTBMOD   0x062
#define R_BLTAMOD   0x064
#define R_BLTDMOD   0x066
#define R_BLTCDAT   0x070
#define R_BLTBDAT   0x072
#define R_BLTADAT   0x074

#define USEA        (1 << 11)
#define USEB        (1 << 10)
#define USEC        (1 << 9)
#define USED        (1 << 8)

#define MEM_WORDS   512

static int fails;

static void ck(const char *w, int ok)
{
    printf(ok ? "  ok   %s\n" : "  FAIL %s\n", w);
    if (!ok) {
        fails++;
    }
}

static uint16_t mem[MEM_WORDS];
static unsigned reads, writes;

static uint16_t mem_read(void *o, uint32_t addr)
{
    reads++;
    return (addr >> 1) < MEM_WORDS ? mem[addr >> 1] : 0xdead;
}

static void mem_write(void *o, uint32_t addr, uint16_t v)
{
    writes++;
    if ((addr >> 1) < MEM_WORDS) {
        mem[addr >> 1] = v;
    }
}

static void ptr(AmigaChipsBlitter *b, unsigned reg, uint32_t addr)
{
    amigachips_blitter_write(b, reg, addr >> 16);
    amigachips_blitter_write(b, reg + 2, addr & 0xffff);
}

/* Start a blit and let it finish; returns the clocks it took. */
static unsigned blit(AmigaChipsBlitter *b, int w, int h)
{
    unsigned used;

    amigachips_blitter_write(b, R_BLTSIZE, (h << 6) | (w & 0x3f));
    used = amigachips_blitter_run(b, 100000);
    if (amigachips_blitter_busy(b)) {
        printf("  FAIL the blit never finished\n");
        fails++;
    }
    return used;
}

int main(void)
{
    AmigaChipsBlitterOps ops = { mem_read, mem_write, NULL };
    AmigaChipsBlitter *b = amigachips_blitter_new(&ops, 1);   /* ECS */
    unsigned i;
    int ok;

    printf("the blitter: a boolean function with a bus behind it\n");

    printf("\nnothing moves without DMACON\n");
    memset(mem, 0, sizeof(mem));
    amigachips_blitter_set_dma(b, 0);
    amigachips_blitter_write(b, R_BLTCON0, USED | 0xf0);
    amigachips_blitter_write(b, R_BLTADAT, 0x1234);
    ptr(b, R_BLTDPTH, 0x100);
    amigachips_blitter_write(b, R_BLTSIZE, (1 << 6) | 1);
    amigachips_blitter_run(b, 1000);
    ck("with the enable off, nothing was written", mem[0x80] == 0);

    printf("\nD = A, straight out of the data register\n");
    amigachips_blitter_set_dma(b, 1);
    amigachips_blitter_write(b, R_BLTCON0, USED | 0xf0);
    amigachips_blitter_write(b, R_BLTCON1, 0);
    amigachips_blitter_write(b, R_BLTAFWM, 0xffff);
    amigachips_blitter_write(b, R_BLTALWM, 0xffff);
    amigachips_blitter_write(b, R_BLTADAT, 0x1234);
    ptr(b, R_BLTDPTH, 0x100);
    amigachips_blitter_write(b, R_BLTDMOD, 0);
    blit(b, 2, 3);
    ok = 1;
    for (i = 0; i < 6; i++) {
        if (mem[0x80 + i] != 0x1234) {
            ok = 0;
        }
    }
    ck("six words of it, two wide and three high", ok);
    if (!ok) {
        printf("       mem:");
        for (i = 0; i < 10; i++) printf(" %04x", mem[0x80 + i]);
        printf("  reads=%u writes=%u\n", reads, writes);
    }
    ck("and BZERO is clear, because they are not", !amigachips_blitter_zero(b));
    ck("the interrupt fired", amigachips_blitter_take_irq(b));

    printf("\na copy: D = A from memory, with the shifts and the masks\n");
    memset(mem, 0, sizeof(mem));
    for (i = 0; i < 8; i++) {
        mem[i] = 0x1111 * (i + 1);
    }
    amigachips_blitter_write(b, R_BLTCON0, USEA | USED | 0xf0);
    amigachips_blitter_write(b, R_BLTCON1, 0);
    ptr(b, R_BLTAPTH, 0x000);
    ptr(b, R_BLTDPTH, 0x100);
    amigachips_blitter_write(b, R_BLTAMOD, 0);
    amigachips_blitter_write(b, R_BLTDMOD, 0);
    blit(b, 4, 1);
    ok = mem[0x80] == 0x1111 && mem[0x81] == 0x2222 &&
         mem[0x82] == 0x3333 && mem[0x83] == 0x4444;
    ck("four words copied through the chip's own DMA", ok);

    printf("\nthe minterms are a truth table, not a list of operations\n");
    /*
     * $CA is the cookie cut -- B where A is set, C where it is not --
     * and it is not a mode: it is bit (A<<2|B<<1|C) of the function
     * byte, which is any function of three inputs a program likes.
     */
    memset(mem, 0, sizeof(mem));
    amigachips_blitter_write(b, R_BLTCON0, USED | 0xca);
    amigachips_blitter_write(b, R_BLTCON1, 0);
    amigachips_blitter_write(b, R_BLTADAT, 0xff00);  /* the mask */
    amigachips_blitter_write(b, R_BLTBDAT, 0xaaaa);  /* the stencil */
    amigachips_blitter_write(b, R_BLTCDAT, 0x5555);  /* the background */
    ptr(b, R_BLTDPTH, 0x100);
    blit(b, 1, 1);
    ck("B where A is set and C where it is not",
       mem[0x80] == ((0xaaaa & 0xff00) | (0x5555 & 0x00ff)));

    printf("\nand BZERO says the whole blit came out zero\n");
    amigachips_blitter_write(b, R_BLTCON0, USED | 0x00);
    ptr(b, R_BLTDPTH, 0x100);
    blit(b, 2, 2);
    ck("it did", amigachips_blitter_zero(b));

    printf("\nthe modulo is added at the end of every line\n");
    memset(mem, 0, sizeof(mem));
    amigachips_blitter_write(b, R_BLTCON0, USED | 0xf0);
    amigachips_blitter_write(b, R_BLTADAT, 0xbeef);
    ptr(b, R_BLTDPTH, 0x100);
    amigachips_blitter_write(b, R_BLTDMOD, 4);      /* two words skipped */
    blit(b, 1, 3);
    ck("line 0", mem[0x80] == 0xbeef);
    ck("line 1, three words along", mem[0x83] == 0xbeef);
    ck("line 2, three more", mem[0x86] == 0xbeef);
    ck("and nothing in between", mem[0x81] == 0 && mem[0x82] == 0);

    printf("\nand a blit costs memory cycles, which is where the time goes\n");
    memset(mem, 0, sizeof(mem));
    reads = writes = 0;
    amigachips_blitter_write(b, R_BLTCON0, USEA | USED | 0xf0);
    ptr(b, R_BLTAPTH, 0x000);
    ptr(b, R_BLTDPTH, 0x200);
    amigachips_blitter_write(b, R_BLTAMOD, 0);
    amigachips_blitter_write(b, R_BLTDMOD, 0);
    blit(b, 8, 4);
    ck("one read per word of A", reads == 32);
    ck("and one write per word of D", writes == 32);
    printf("       reads=%u writes=%u\n", reads, writes);

    /* ---- A LINE BLIT ------------------------------------------------- */
    //
    // BLTCON1's bit 0 turns the blitter into a Bresenham line drawer,
    // and almost every field means something else while it is set:
    // the width in BLTSIZE is ignored, the height is a PIXEL COUNT,
    // BLTAPT is the error accumulator and the fill bits are the
    // octant. An emulator that ran a line blit as a block blit
    // scribbles over memory -- which is why qemu-amiga kept its own C
    // line drawer until this was checked here.
    printf("\na LINE blit draws a line, and ignores the width\n");
    memset(mem, 0, sizeof(mem));
    amigachips_blitter_write(b, R_BLTADAT, 0x8000);   /* the pixel */
    amigachips_blitter_write(b, R_BLTBDAT, 0xffff);   /* the pattern */
    amigachips_blitter_write(b, R_BLTAFWM, 0xffff);
    amigachips_blitter_write(b, R_BLTALWM, 0xffff);
    amigachips_blitter_write(b, R_BLTAMOD, 0);
    amigachips_blitter_write(b, R_BLTBMOD, 0);
    amigachips_blitter_write(b, R_BLTCMOD, 0);
    amigachips_blitter_write(b, R_BLTDMOD, 0);
    amigachips_blitter_write(b, R_BLTAPTH, 0);
    amigachips_blitter_write(b, R_BLTAPTH + 2, 0);
    ptr(b, R_BLTCPTH, 0x100);
    ptr(b, R_BLTDPTH, 0x100);
    amigachips_blitter_write(b, R_BLTCON0, 0x0f00 | 0xca);  /* cookie cut */
    amigachips_blitter_write(b, R_BLTCON1, 0x0001 | 0x0010); /* LINE|SUD */
    amigachips_blitter_write(b, R_BLTSIZE, (4 << 6) | 2);
    amigachips_blitter_run(b, 100000);
    ck("the line blit finished", !amigachips_blitter_busy(b));
    printf("       the first word is %04x\n", mem[0x80]);
    ck("four pixels, left to right", (mem[0x80] & 0xf000) == 0xf000);
    ck("and nothing past them", (mem[0x80] & 0x0fff) == 0);
    ck("and nothing in the next word -- the width is ignored",
       mem[0x81] == 0);

    /*
     * BLTSIZV AND BLTSIZH ARE ECS. The block's default is the ECS
     * blitter and the bridge used to build every machine's with it,
     * so an A1000 had registers its Agnus has not. The same blit is
     * asked of both builds, and the OCS one has to do NOTHING: a check
     * only the ECS build passes is the one that says the part is set.
     */
    printf("\nBLTSIZV/BLTSIZH: an ECS blitter has them, an OCS one has not\n");
    for (int ecs = 0; ecs < 2; ecs++) {
        AmigaChipsBlitter *p = amigachips_blitter_new(&ops, ecs);
        unsigned n = 0;

        memset(mem, 0, sizeof(mem));
        amigachips_blitter_set_dma(p, 1);
        amigachips_blitter_write(p, R_BLTCON0, USED | 0xf0);
        amigachips_blitter_write(p, R_BLTCON1, 0);
        amigachips_blitter_write(p, R_BLTAFWM, 0xffff);
        amigachips_blitter_write(p, R_BLTALWM, 0xffff);
        amigachips_blitter_write(p, R_BLTADAT, 0x5a5a);
        ptr(p, R_BLTDPTH, 0x100);
        amigachips_blitter_write(p, R_BLTDMOD, 0);
        amigachips_blitter_write(p, R_BLTSIZV, 3);
        amigachips_blitter_write(p, R_BLTSIZH, 2);   /* the trigger */
        amigachips_blitter_run(p, 100000);
        for (i = 0; i < 8; i++) {
            n += mem[0x80 + i] == 0x5a5a;
        }
        printf("       %s: %u words written\n", ecs ? "ECS" : "OCS", n);
        if (ecs) {
            ck("ECS: a 2x3 blit through BLTSIZV/BLTSIZH", n == 6 &&
               amigachips_blitter_take_irq(p));
        } else {
            ck("OCS: BLTSIZH starts nothing", n == 0 &&
               !amigachips_blitter_busy(p) &&
               !amigachips_blitter_take_irq(p));
        }
        amigachips_blitter_free(p);
    }

    amigachips_blitter_free(b);
    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    return fails ? 1 : 0;
}
