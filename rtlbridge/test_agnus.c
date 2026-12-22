/*
 * test_agnus.c - the WHOLE of Alice, driven through her pins, and
 * what that costs against driving the blocks.
 *
 * This is the other way to bridge a chip and the reason both ways
 * are here: everything else in this directory asks a BLOCK for a
 * transaction, and this asks the CHIP for nothing at all -- it
 * clocks her, answers the DRAM strobes and reads what comes out of
 * the RGA bus, which is what a motherboard does.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "amigachips_agnus.h"

#define R_DIWSTRT   0x08e
#define R_DIWSTOP   0x090
#define R_DDFSTRT   0x092
#define R_DDFSTOP   0x094
#define R_BPL1PTH   0x0e0
#define R_BPLCON0   0x100
#define R_DMACON    0x096
#define R_COP1LCH   0x080
#define R_COPJMP1   0x088
#define R_VPOSR     0x004
#define R_VHPOSR    0x006
#define R_COLOR00   0x180

#define CCKS        227
#define LINES       312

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

static uint16_t *ram;
static unsigned bpl_words, color_writes;
static uint16_t last_colour;

static uint16_t mem_read(void *o, uint32_t w)
{
    return ram[w & 0xfffff];
}

static void mem_write(void *o, uint32_t w, uint16_t v)
{
    ram[w & 0xfffff] = v;
}

static int first_bpl = -1;

static void rga_write(void *o, unsigned reg, uint16_t val)
{
    if (reg >= 0x110 && reg <= 0x11e) {
        bpl_words++;
    }
    if (reg == 0x110 && first_bpl < 0) {
        first_bpl = val;
    }
    if (reg == R_COLOR00) {
        color_writes++;
        last_colour = val;
    }
}

static int use_pins;

static AmigaChipsAgnus *make_as(const AmigaChipsAgnusOps *ops, int part,
                                unsigned id, unsigned ram_512k)
{
    return use_pins ? amigachips_agnus_new_pins(ops, part, id, ram_512k)
                    : amigachips_agnus_new(ops, part, id, ram_512k);
}

/* each part as the core's own defaults build it */
static AmigaChipsAgnus *make(const AmigaChipsAgnusOps *ops, int part)
{
    return part == AC_AGNUS_ALICE ? make_as(ops, part, 0x22, 4)
         : part == AC_AGNUS_ECS ? make_as(ops, part, 0x20, 2)
         : make_as(ops, part, 0x00, 1);
}

static int run(const char *what)
{
    AmigaChipsAgnusOps ops = { mem_read, mem_write, rga_write, NULL };
    AmigaChipsAgnus *a;
    struct timespec t0, t1;
    double ms;
    int p, oe;
    int before = fails;

    if (!ram) {
        ram = (uint16_t *)calloc(1u << 20, sizeof(uint16_t));
    }
    a = make(&ops, AC_AGNUS_ALICE);
    if (!a || !ram) {
        printf("FAILED: no model\n");
        return 1;
    }

    printf("\n==== %s ====\n", what);

    printf("\nthe beam counts, and VHPOSR says so\n");
    amigachips_agnus_run(a, 100);
    ckx("a hundred colour clocks is colour clock 100",
        amigachips_agnus_hpos(a), 100);
    {
        uint16_t v = amigachips_agnus_read(a, R_VHPOSR, &oe);

        ck("VHPOSR answers", oe);
        ckx("...with the beam's position", v & 0xff, 100);
    }

    printf("\nand a display fetches itself, with no help at all\n");
    amigachips_agnus_write(a, R_DIWSTRT, 0x2c81);
    amigachips_agnus_write(a, R_DIWSTOP, 0xf4c1);
    amigachips_agnus_write(a, R_DDFSTRT, 0x0038);
    amigachips_agnus_write(a, R_DDFSTOP, 0x00d0);
    amigachips_agnus_write(a, R_BPLCON0, 0x3000);      /* three planes */
    for (p = 0; p < 3; p++) {
        amigachips_agnus_write(a, R_BPL1PTH + p * 4, 0x0000);
        amigachips_agnus_write(a, R_BPL1PTH + p * 4 + 2,
                               (uint16_t)(0x1000 + 0x2000 * p));
    }
    amigachips_agnus_write(a, R_DMACON, 0x8300);       /* DMAEN | BPLEN */

    bpl_words = 0;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    amigachips_agnus_run(a, LINES * CCKS);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    ms = (t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6;

    printf("       %u words into BPLxDAT, %u memory reads\n",
           bpl_words, amigachips_agnus_reads(a));
    /*
     * 200 displayed lines of 20 words a plane, three planes: the
     * same count the block bridge gives for the same registers, and
     * the same count the published arithmetic gives.
     */
    ckx("twelve thousand words, which is 20 a plane a line",
        bpl_words, 12000);
    ck("and the beam came back round", amigachips_agnus_vpos(a) == 0);

    printf("\nand the copper runs inside her too\n");
    /*
     * A two-instruction list: MOVE $0F0 to COLOR00, then WAIT for a
     * line that never comes. The chip fetches it, decodes it and
     * writes the register out of the RGA bus -- the host does not
     * walk the list, because it is not the host's list.
     */
    ram[0x4000] = R_COLOR00;
    ram[0x4001] = 0x0f0;
    ram[0x4002] = 0xffff;       /* WAIT for line 255, column 254 */
    ram[0x4003] = 0xfffe;
    amigachips_agnus_write(a, R_COP1LCH, 0x0000);
    amigachips_agnus_write(a, R_COP1LCH + 2, 0x8000);   /* $8000 bytes */
    amigachips_agnus_write(a, R_DMACON, 0x8080);        /* COPEN */
    amigachips_agnus_write(a, R_COPJMP1, 0x0000);
    color_writes = 0;
    amigachips_agnus_run(a, 200);
    printf("       COLOR00 written %u times, last value %03x\n",
           color_writes, last_colour);
    ck("the copper wrote COLOR00", color_writes > 0);
    ckx("...with the value from the list", last_colour, 0x0f0);

    printf("\nwhat a frame of the whole chip costs\n");
    printf("       %d colour clocks at eight master clocks each: "
           "%.1f ms a frame, %.0f%% of a core\n",
           LINES * CCKS, ms, ms / 20.0 * 100.0);
    /*
     * AND THAT IS THE POINT OF THE NUMBER. The same fetches through
     * amigachips_agnusdma.h cost about 10 ms, because a block is
     * asked for a transaction and evaluated once a colour clock,
     * where the chip is driven through its DRAM strobes and needs
     * eight. Both are the same RTL; what differs is where the
     * interface is cut, and this is what the cut costs. qemu-amiga
     * uses the blocks for exactly this reason.
     */
    ck("the whole chip works, whatever it costs", bpl_words == 12000);

    /*
     * AND THE SAME PINS DRIVE THE TWO PARTS BEFORE HER. A Fat Agnus
     * and a Fatter one are the same package with different silicon,
     * so the host's side of this bridge does not change at all --
     * what changes is what the chip does with BEAMCON0 and with an
     * eighth bitplane, which is the whole point of building three.
     */
    printf("\nand a Fat Agnus fetches the same screen\n");
    {
        AmigaChipsAgnus *f = amigachips_agnus_new(&ops, AC_AGNUS_FAT, 0, 1);

        amigachips_agnus_write(f, R_DIWSTRT, 0x2c81);
        amigachips_agnus_write(f, R_DIWSTOP, 0xf4c1);
        amigachips_agnus_write(f, R_DDFSTRT, 0x0038);
        amigachips_agnus_write(f, R_DDFSTOP, 0x00d0);
        amigachips_agnus_write(f, R_BPLCON0, 0x3000);
        for (p = 0; p < 3; p++) {
            amigachips_agnus_write(f, R_BPL1PTH + p * 4, 0x0000);
            amigachips_agnus_write(f, R_BPL1PTH + p * 4 + 2,
                                   (uint16_t)(0x1000 + 0x2000 * p));
        }
        amigachips_agnus_write(f, R_DMACON, 0x8300);
        bpl_words = 0;
        amigachips_agnus_run(f, LINES * CCKS);
        printf("       %u words into BPLxDAT\n", bpl_words);
        ckx("the same twelve thousand", bpl_words, 12000);
        {
            uint16_t v = amigachips_agnus_read(f, R_VPOSR, &oe);

            printf("       VPOSR reads %04x\n", v);
            ck("and an OCS part has no identification in VPOSR",
               (v & 0x7f00) == 0);
        }
        amigachips_agnus_free(f);
    }

    printf("\nand an ECS one says so in VPOSR\n");
    {
        AmigaChipsAgnus *e = make(&ops, AC_AGNUS_ECS);
        uint16_t v = amigachips_agnus_read(e, R_VPOSR, &oe);

        printf("       VPOSR reads %04x\n", v);
        ck("the identification is there", (v & 0x7f00) != 0);
        amigachips_agnus_free(e);
    }

    printf("\nand each part is the part it was asked for\n");
    {
        static const struct {
            int part;
            unsigned id, ram;
        } want[] = {
            { AC_AGNUS_FAT, 0x00, 1 }, { AC_AGNUS_ECS, 0x20, 2 },
            { AC_AGNUS_ECS, 0x22, 4 }, { AC_AGNUS_ALICE, 0x22, 4 },
            { AC_AGNUS_ALICE, 0x23, 4 },
        };
        unsigned k;
        int ok = 1, wrap_ok = 1;

        for (k = 0; k < sizeof(want) / sizeof(want[0]); k++) {
            AmigaChipsAgnus *e = make_as(&ops, want[k].part, want[k].id,
                                         want[k].ram);
            uint16_t v;
            uint32_t base = 0x180000;   /* 1.5 MB: past a 1 MB part */
            unsigned got;

            if (!e) {
                printf("       part %d $%02x %u: not built\n", want[k].part,
                       want[k].id, want[k].ram);
                ok = 0;
                continue;
            }
            v = amigachips_agnus_read(e, R_VPOSR, &oe);
            if (((v >> 8) & 0x6f) != want[k].id) {
                printf("       part %d $%02x: VPOSR reads %04x\n",
                       want[k].part, want[k].id, v);
                ok = 0;
            }
            /*
             * AND THE RAM: one plane at 1.5 MB, with a marker there
             * and a different one at 0.5 MB, where a 1 MB part's
             * address wraps to. The word Denise is handed says which.
             */
            if (want[k].ram >= 2) {
                ram[(base >> 1) & 0xfffff] = 0x1234;
                ram[(base & 0xfffff) >> 1] = 0x5678;   /* 1.5 MB mod 1 MB */
                amigachips_agnus_write(e, R_DIWSTRT, 0x2c81);
                amigachips_agnus_write(e, R_DIWSTOP, 0xf4c1);
                amigachips_agnus_write(e, R_DDFSTRT, 0x0038);
                amigachips_agnus_write(e, R_DDFSTOP, 0x00d0);
                amigachips_agnus_write(e, R_BPLCON0, 0x1000);
                amigachips_agnus_write(e, R_BPL1PTH, base >> 16);
                amigachips_agnus_write(e, R_BPL1PTH + 2, base & 0xffff);
                amigachips_agnus_write(e, R_DMACON, 0x8300);
                first_bpl = -1;
                amigachips_agnus_run(e, 0x2d * CCKS);
                got = (unsigned)first_bpl;
                if (got != (want[k].ram >= 4 ? 0x1234u : 0x5678u)) {
                    printf("       part %d $%02x, %u x 512 KB: the first "
                           "word from 1.5 MB is %04x\n", want[k].part,
                           want[k].id, want[k].ram, got);
                    wrap_ok = 0;
                }
            }
            amigachips_agnus_free(e);
        }
        ck("VPOSR reports the identification each build was asked for", ok);
        ck("and a 2 MB part fetches from 1.5 MB, a 1 MB one wraps to 0.5",
           wrap_ok);
        ck("a part the library does not have is refused",
           !make_as(&ops, AC_AGNUS_ECS, 0x23, 4) &&
           !make_as(&ops, AC_AGNUS_ALICE, 0x22, 2));
    }

    amigachips_agnus_free(a);
    return fails - before;
}

int main(void)
{
    int core, pads;

    printf("the whole of Alice, through her pins\n");

    /*
     * BOTH WAYS ROUND, and for this chip the second really is through
     * the pins: ONE data bus carries the register writes, the DRAM
     * words and what Agnus hands to Denise, so the host has to know
     * from the strobes which it is looking at.
     */
    use_pins = 0;
    core = run("the cores");
    use_pins = 1;
    pads = run("the parts, in their sockets");
    free(ram);
    printf("\ncore %d failure(s), pads %d failure(s)\n", core, pads);
    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    return fails ? 1 : 0;
}
