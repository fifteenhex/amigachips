/*
 * test_paulafloppy.c - does the disk LIBRARY work?
 *
 * The chip is checked in tb/tb_paula_floppy.cpp. This is the host's
 * view, and the host's job here is a DRIVE: a bit stream going past a
 * head. The thing to prove is the thing an emulator usually gets
 * wrong -- that the sync search is BIT-aligned, so a sync word that
 * does not sit on a word boundary of the host's buffer is still
 * found, and the words that follow are framed from THERE.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include <stdio.h>
#include <string.h>
#include "amigachips_paulafloppy.h"

#define A_DSKBYTR   0x01a
#define A_DSKLEN    0x024
#define A_DSKDAT    0x026
#define A_DSKSYNC   0x07e
#define A_ADKCON    0x09e
#define A_ADKCONR   0x010

#define SET         0x8000
#define ADK_FAST    0x0100
#define ADK_WORDSYNC 0x0400

#define DSKLEN_DMAEN 0x8000
#define DSKLEN_WRITE 0x4000

static int fails;

static void ck(const char *w, int ok)
{
    printf(ok ? "  ok   %s\n" : "  FAIL %s\n", w);
    if (!ok) {
        fails++;
    }
}

/* ---- the drive -------------------------------------------------------- */

#define TRACK_BITS 4096

struct Drive {
    uint8_t  bits[TRACK_BITS];
    unsigned pos;
    uint16_t to_mem[64];
    unsigned to_mem_n;
    uint16_t from_mem[64];
    unsigned from_mem_n, from_mem_pos;
    int      written[256];
    unsigned written_n;
};

static int rd_bit(void *o)
{
    struct Drive *d = o;
    int b = d->bits[d->pos % TRACK_BITS];

    d->pos++;
    return b;
}

static void wr_bit(void *o, int bit, int gate)
{
    struct Drive *d = o;

    if (gate && d->written_n < 256) {
        d->written[d->written_n++] = bit;
    }
}

static void dma_write(void *o, uint16_t w)
{
    struct Drive *d = o;

    if (d->to_mem_n < 64) {
        d->to_mem[d->to_mem_n++] = w;
    }
}

static uint16_t dma_read(void *o)
{
    struct Drive *d = o;

    return d->from_mem_pos < d->from_mem_n ? d->from_mem[d->from_mem_pos++]
                                           : 0;
}

/* Lay a word into the track at a bit position, MSB first. */
static void lay_word(struct Drive *d, unsigned bitpos, uint16_t w)
{
    int i;

    for (i = 15; i >= 0; i--) {
        d->bits[(bitpos + (15 - i)) % TRACK_BITS] = (w >> i) & 1;
    }
}

int main(void)
{
    struct Drive drive;
    AmigaChipsPaulaFloppyOps ops = { rd_bit, wr_bit, dma_write, dma_read,
                                     &drive };
    AmigaChipsPaulaFloppy *f;
    unsigned i;
    int ok;

    memset(&drive, 0, sizeof(drive));
    f = amigachips_paulafloppy_new(&ops);

    printf("paula's disk block: raw bits, and a sync nobody aligned\n");

    printf("\nADKCON is this block's, set/clear and all\n");
    amigachips_paulafloppy_write(f, A_ADKCON, SET | ADK_FAST);
    ck("FAST reads back",
       (amigachips_paulafloppy_read(f, A_ADKCONR) & ADK_FAST) != 0);
    amigachips_paulafloppy_write(f, A_ADKCON, ADK_FAST);    /* clear */
    ck("and clears",
       (amigachips_paulafloppy_read(f, A_ADKCONR) & ADK_FAST) == 0);
    amigachips_paulafloppy_write(f, A_ADKCON, SET | ADK_FAST);

    printf("\nDSKLEN MUST BE WRITTEN TWICE, which is a safety interlock\n");
    /*
     * No sync wanted for this one: with WORDSYNC clear the chip stores
     * words as they are framed, so what is being tested is the
     * interlock and nothing else. The two writes are BACK TO BACK, as
     * the ROM does them -- the sync comparator runs whether or not DMA
     * is on, so a host that turns the disk between the two writes is
     * testing something a real machine never does.
     */
    memset(drive.bits, 0, sizeof(drive.bits));
    drive.pos = 0;
    drive.to_mem_n = 0;
    amigachips_paulafloppy_write(f, A_ADKCON, ADK_WORDSYNC);    /* clear */
    amigachips_paulafloppy_write(f, A_DSKLEN, DSKLEN_DMAEN | 4);
    amigachips_paulafloppy_run(f, 100);
    ck("one write starts nothing", drive.to_mem_n == 0);
    amigachips_paulafloppy_write(f, A_DSKLEN, DSKLEN_DMAEN | 4);
    amigachips_paulafloppy_run(f, 200);
    ck("the second one starts it", drive.to_mem_n == 4);
    ck("and DSKBLK said so", amigachips_paulafloppy_take_dskblk(f));

    printf("\nand the sync search is BIT-aligned\n");
    /*
     * A sync word three bits off a word boundary, which is the case a
     * host scanning its track buffer two bytes at a time cannot find
     * -- and the words after it are framed from THERE, not from the
     * host's idea of where words start.
     */
    amigachips_paulafloppy_reset(f);
    amigachips_paulafloppy_write(f, A_ADKCON, SET | ADK_FAST);
    memset(drive.bits, 0, sizeof(drive.bits));
    lay_word(&drive, 3, 0x4489);
    lay_word(&drive, 3 + 16, 0x1122);
    lay_word(&drive, 3 + 32, 0x3344);
    lay_word(&drive, 3 + 48, 0x5566);
    lay_word(&drive, 3 + 64, 0x7788);
    drive.pos = 0;
    drive.to_mem_n = 0;
    amigachips_paulafloppy_write(f, A_DSKSYNC, 0x4489);
    amigachips_paulafloppy_write(f, A_ADKCON, SET | ADK_WORDSYNC);
    amigachips_paulafloppy_write(f, A_DSKLEN, DSKLEN_DMAEN | 4);
    amigachips_paulafloppy_write(f, A_DSKLEN, DSKLEN_DMAEN | 4);
    amigachips_paulafloppy_run(f, 400);
    ok = drive.to_mem_n == 4 && drive.to_mem[0] == 0x1122 &&
         drive.to_mem[1] == 0x3344 && drive.to_mem[2] == 0x5566 &&
         drive.to_mem[3] == 0x7788;
    if (!ok) {
        printf("       got");
        for (i = 0; i < drive.to_mem_n; i++) {
            printf(" %04x", drive.to_mem[i]);
        }
        printf("\n");
    }
    ck("the four words after a sync three bits off a boundary", ok);
    ck("DSKSYNC raised its interrupt",
       amigachips_paulafloppy_take_dsksyn(f));
    ck("and DSKBLK said the block was done",
       amigachips_paulafloppy_take_dskblk(f));

    printf("\na write puts the words back on the wire\n");
    /*
     * Where the stream STARTS is the chip's business -- the first word
     * comes from memory over the DMA handshake, so the head is
     * energised a cell or two before the data -- which is why this
     * looks for the pattern rather than demanding it at bit zero.
     */
    amigachips_paulafloppy_reset(f);
    amigachips_paulafloppy_write(f, A_ADKCON, SET | ADK_FAST);
    drive.from_mem_n = 2;
    drive.from_mem[0] = 0xAAAA;
    drive.from_mem[1] = 0x5555;
    drive.from_mem_pos = 0;
    drive.written_n = 0;
    amigachips_paulafloppy_write(f, A_DSKLEN,
                                 DSKLEN_DMAEN | DSKLEN_WRITE | 2);
    amigachips_paulafloppy_write(f, A_DSKLEN,
                                 DSKLEN_DMAEN | DSKLEN_WRITE | 2);
    amigachips_paulafloppy_run(f, 200);
    ok = 0;
    for (i = 0; !ok && i + 32 <= drive.written_n; i++) {
        unsigned j;

        ok = 1;
        for (j = 0; j < 32; j++) {
            int want = (j < 16) ? ((0xAAAA >> (15 - j)) & 1)
                                : ((0x5555 >> (15 - (j - 16))) & 1);

            if (drive.written[i + j] != want) {
                ok = 0;
                break;
            }
        }
    }
    if (!ok) {
        printf("       %u bits written and the pattern is not among them\n",
               drive.written_n);
    }
    ck("thirty-two bits, MSB of each word first", ok);
    ck("and DSKBLK again", amigachips_paulafloppy_take_dskblk(f));

    printf("\na read that finds no sync never finishes\n");
    amigachips_paulafloppy_reset(f);
    amigachips_paulafloppy_write(f, A_ADKCON, SET | ADK_FAST);
    for (i = 0; i < TRACK_BITS; i++) {
        drive.bits[i] = (i & 3) == 0;       /* nothing like $4489 */
    }
    drive.pos = 0;
    drive.to_mem_n = 0;
    amigachips_paulafloppy_write(f, A_DSKSYNC, 0x4489);
    amigachips_paulafloppy_write(f, A_ADKCON, SET | ADK_WORDSYNC);
    amigachips_paulafloppy_write(f, A_DSKLEN, DSKLEN_DMAEN | 4);
    amigachips_paulafloppy_write(f, A_DSKLEN, DSKLEN_DMAEN | 4);
    ck("the budget runs out instead of the host spinning",
       amigachips_paulafloppy_run(f, 500) == 500);
    ck("and nothing reached memory", drive.to_mem_n == 0);
    ck("nor did DSKBLK", !amigachips_paulafloppy_take_dskblk(f));

    amigachips_paulafloppy_free(f);
    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    return fails ? 1 : 0;
}
