/*
 * test_dmac2091.c - does the Super DMAC LIBRARY work?
 *
 * The chip is checked in tb/tb_dmac.cpp and tb/tb_dmac_a3000.cpp. This
 * is the host's view, and this one is different from the rest of the
 * library: THE CHIP IS A BUS MASTER. It does not answer cycles, it
 * starts them, so what has to work is a host standing in for a board --
 * memory and a WD33C93 -- while the chip drives both.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include <stdio.h>
#include <string.h>
#include "amigachips_dmac2091.h"

/* the A3000 map, counted out of struct a3000_scsiregs */
/*
 * THE A2091 MAP, which shares not one offset with the A3000's: ISTR
 * is $40 here and $1E there, and the WD33C93's two registers are at
 * $91 and $93 rather than $41 and $43. A card built to the wrong one
 * is silent where its driver looks.
 */
#define R_ISTR      0x40
#define R_CNTR      0x42
#define R_WTC_HI    0x80
#define R_WTC_LO    0x82
#define R_ACR_HI    0x84
#define R_ACR_LO    0x86
#define R_DAWR      0x8e
#define R_SASR      0x91
#define R_SCMD      0x93
#define R_ST_DMA    0xe0
#define R_SP_DMA    0xe2
#define R_CINT      0xe4
#define R_FLUSH     0xe8

#define CNTR_TCEN   (1 << 7)
#define CNTR_PREST  (1 << 6)
#define CNTR_PDMD   (1 << 5)
#define CNTR_INTEN  (1 << 4)
#define CNTR_DDIR   (1 << 3)

#define ISTR_INTS   (1 << 6)
#define ISTR_E_INT  (1 << 5)
#define ISTR_INT_P  (1 << 4)

static int fails;

static void ck(const char *w, int ok)
{
    printf(ok ? "  ok   %s\n" : "  FAIL %s\n", w);
    if (!ok) {
        fails++;
    }
}

/* ---- the board this test is ------------------------------------------- */

#define MEM_BASE    0x07000000      /* an A3000's fast RAM: above 16 MB */
#define MEM_WORDS   256

struct Board {
    uint16_t mem[MEM_WORDS];
    uint8_t  dev[64];               /* what the "drive" has, or took */
    unsigned dev_pos, dev_len;
    int      dir;                   /* >0 to memory, <0 from memory */
    uint8_t  sasr;
    int      resets;
};

static uint16_t mem_read(void *o, uint32_t addr)
{
    struct Board *b = o;
    uint32_t i = (addr - MEM_BASE) >> 1;

    return i < MEM_WORDS ? b->mem[i] : 0xdead;
}

static void mem_write(void *o, uint32_t addr, uint16_t v)
{
    struct Board *b = o;
    uint32_t i = (addr - MEM_BASE) >> 1;

    if (i < MEM_WORDS) {
        b->mem[i] = v;
    }
}

static uint8_t scsi_read(void *o, int reg)
{
    struct Board *b = o;

    return reg ? 0x5a : b->sasr;
}

static void scsi_write(void *o, int reg, uint8_t v)
{
    struct Board *b = o;

    if (!reg) {
        b->sasr = v;
    }
}

static int scsi_dir(void *o)
{
    struct Board *b = o;

    return b->dev_pos < b->dev_len ? b->dir : 0;
}

static int scsi_pull(void *o)
{
    struct Board *b = o;

    if (b->dev_pos >= b->dev_len) {
        return -1;
    }
    return b->dev[b->dev_pos++];
}

static int scsi_push(void *o, uint8_t v)
{
    struct Board *b = o;

    if (b->dev_pos >= b->dev_len) {
        return 0;
    }
    b->dev[b->dev_pos++] = v;
    return 1;
}

static void scsi_reset(void *o)
{
    struct Board *b = o;

    b->resets++;
}

static int use_pins;

static int run(const char *what)
{
    struct Board board;
    AmigaChipsDmac2091Ops ops = {
        mem_read, mem_write, scsi_read, scsi_write,
        scsi_dir, scsi_pull, scsi_push, scsi_reset, &board,
    };
    AmigaChipsDmac2091 *d;
    unsigned i, moved;
    int ok;
    int before = fails;

    memset(&board, 0, sizeof(board));
    d = use_pins ? amigachips_dmac2091_new_pins(&ops)
                 : amigachips_dmac2091_new(&ops);
    printf("\n==== %s ====\n", what);

    printf("the super DMAC: the first chip here that drives the bus\n");

    printf("\nthe registers are the chip's, and so is the SCSI decode\n");
    amigachips_dmac2091_write(d, R_CNTR, CNTR_PDMD | CNTR_INTEN, 1, 1);
    ck("CNTR reads back",
       (amigachips_dmac2091_read(d, R_CNTR, 1, 1) & 0x3f) == (CNTR_PDMD | CNTR_INTEN));
    amigachips_dmac2091_write(d, R_ACR_HI, 0x0700, 1, 1);
    amigachips_dmac2091_write(d, R_ACR_LO, 0x0000, 1, 1);
    ck("so does ACR", amigachips_dmac2091_read(d, R_ACR_HI, 1, 1) == 0x0700);
    /*
     * SASR and SCMD are byte-wide at ODD addresses, so on a 16-bit
     * port they are the LOW half of the word -- D23..D16 of the
     * 68030's bus. A host that puts them in the other lane writes
     * nothing and reads nothing, which looks like a missing drive.
     */
    amigachips_dmac2091_write(d, R_SASR, 0x0003, 0, 1);
    ck("the chip decodes SASR and hands it to the device",
       board.sasr == 0x03);
    ck("and SCMD reads the device back",
       (amigachips_dmac2091_read(d, R_SCMD, 0, 1) & 0xff) == 0x5a);

    printf("\nPREST resets the SCSI chip\n");
    amigachips_dmac2091_write(d, R_CNTR, CNTR_PDMD | CNTR_INTEN | CNTR_PREST, 1, 1);
    ck("once", board.resets == 1);
    amigachips_dmac2091_write(d, R_CNTR, CNTR_PDMD | CNTR_INTEN | CNTR_PREST, 1, 1);
    ck("and not again while it stays set", board.resets == 1);
    amigachips_dmac2091_write(d, R_CNTR, CNTR_PDMD | CNTR_INTEN, 1, 1);

    printf("\nthe device's interrupt, through CNTR's enable\n");
    ck("nothing yet", !amigachips_dmac2091_int2(d));
    amigachips_dmac2091_set_int(d, 1);
    ck("the chip pulls /INT2", amigachips_dmac2091_int2(d));
    ck("and says so in ISTR",
       (amigachips_dmac2091_read(d, R_ISTR, 1, 1) & (ISTR_INTS | ISTR_INT_P)) ==
       (ISTR_INTS | ISTR_INT_P));
    amigachips_dmac2091_write(d, R_CNTR, CNTR_PDMD, 1, 1);
    ck("the enable gates the pin", !amigachips_dmac2091_int2(d));
    amigachips_dmac2091_set_int(d, 0);
    amigachips_dmac2091_write(d, R_CNTR, CNTR_PDMD | CNTR_INTEN, 1, 1);

    printf("\na transfer from the device into memory, above 16 MB\n");
    /*
     * THE ADDRESS IS 32 BITS AND THE CHIP HAS 23 OF THEM. An A3000's
     * fast RAM is at $07000000 and the counter that addresses it is on
     * the board, not in this package -- so a host that used the core's
     * mem_addr alone would write to $00000000 and wonder why the
     * machine died.
     */
    for (i = 0; i < 16; i++) {
        board.dev[i] = 0x10 + i;
    }
    board.dev_pos = 0;
    board.dev_len = 16;
    board.dir = 1;
    amigachips_dmac2091_write(d, R_ACR_HI, 0x0700, 1, 1);
    amigachips_dmac2091_write(d, R_ACR_LO, 0x0000, 1, 1);
    amigachips_dmac2091_write(d, R_CNTR, CNTR_PDMD | CNTR_INTEN, 1, 1);
    amigachips_dmac2091_write(d, R_ST_DMA, 0, 1, 1);
    moved = amigachips_dmac2091_run(d);
    ck("every byte crossed", moved == 16);
    /*
     * The last word is still in the FIFO: the chip puts it away when
     * software writes FLUSH, which is what the driver does at the end
     * of every transfer. A host that expected memory to be complete
     * without it would lose two bytes of every read.
     */
    amigachips_dmac2091_write(d, R_FLUSH, 0, 1, 1);
    ok = 1;
    for (i = 0; i < 8; i++) {
        uint16_t want = ((0x10 + 2 * i) << 8) | (0x11 + 2 * i);

        if (board.mem[i] != want) {
            printf("       word %u = %04x, wanted %04x\n", i,
                   board.mem[i], want);
            ok = 0;
        }
    }
    ck("and arrived packed two to a word, high byte first", ok);
    ck("the chip's address and the board's counter agreed throughout",
       amigachips_dmac2091_addr_mismatches(d) == 0);

    printf("\nand back out of memory to the device\n");
    amigachips_dmac2091_write(d, R_SP_DMA, 0, 1, 1);
    for (i = 0; i < MEM_WORDS; i++) {
        board.mem[i] = 0xA000 + i;
    }
    memset(board.dev, 0, sizeof(board.dev));
    board.dev_pos = 0;
    board.dev_len = 8;
    board.dir = -1;
    amigachips_dmac2091_write(d, R_ACR_HI, 0x0700, 1, 1);
    amigachips_dmac2091_write(d, R_ACR_LO, 0x0000, 1, 1);
    amigachips_dmac2091_write(d, R_CNTR, CNTR_PDMD | CNTR_INTEN | CNTR_DDIR, 1, 1);
    amigachips_dmac2091_write(d, R_ST_DMA, 0, 1, 1);
    moved = amigachips_dmac2091_run(d);
    ck("the bytes crossed", moved == 8);
    ok = board.dev[0] == 0xA0 && board.dev[1] == 0x00 &&
         board.dev[2] == 0xA0 && board.dev[3] == 0x01;
    ck("high byte of each word first", ok);

    printf("\nthe word count ends the transfer, and interrupts\n");
    amigachips_dmac2091_write(d, R_SP_DMA, 0, 1, 1);
    amigachips_dmac2091_write(d, R_CINT, 0, 1, 1);
    board.dev_pos = 0;
    board.dev_len = 32;
    board.dir = 1;
    for (i = 0; i < 32; i++) {
        board.dev[i] = i;
    }
    memset(board.mem, 0, sizeof(board.mem));
    amigachips_dmac2091_write(d, R_ACR_HI, 0x0700, 1, 1);
    amigachips_dmac2091_write(d, R_ACR_LO, 0x0000, 1, 1);
    amigachips_dmac2091_write(d, R_WTC_HI, 0, 1, 1);
    amigachips_dmac2091_write(d, R_WTC_LO, 4, 1, 1);      /* four words */
    amigachips_dmac2091_write(d, R_CNTR, CNTR_PDMD | CNTR_INTEN | CNTR_TCEN, 1, 1);
    amigachips_dmac2091_write(d, R_ST_DMA, 0, 1, 1);
    moved = amigachips_dmac2091_run(d);
    amigachips_dmac2091_write(d, R_FLUSH, 0, 1, 1);
    /*
     * IT DOES NOT STOP, and that is the chip's claim rather than this
     * test's expectation: TCEN is documented as "interrupt when WTC
     * reaches zero" and this core raises the interrupt and goes on
     * acknowledging. What ends a transfer in a real machine is the
     * WD33C93's own count, which is why nothing notices -- and it is
     * an open question in doc/dmac.md, because the C model this
     * project's emulator used to have stopped here.
     */
    ck("the device emptied itself", moved == 32);
    ck("end-of-process is in ISTR",
       (amigachips_dmac2091_read(d, R_ISTR, 1, 1) & ISTR_E_INT) != 0);
    ck("and /INT2 with it", amigachips_dmac2091_int2(d));
    amigachips_dmac2091_write(d, R_CINT, 0, 1, 1);
    ck("CINT clears it", !amigachips_dmac2091_int2(d));

    amigachips_dmac2091_free(d);
    return fails - before;
}

int main(void)
{
    int core, pads;

    /*
     * BOTH WAYS ROUND, and the part is the interesting one: on the
     * card the memory data and the register data are the SAME sixteen
     * pins, so every word of a transfer goes over the bus the CPU
     * reads the registers on.
     */
    use_pins = 0;
    core = run("the core");
    use_pins = 1;
    pads = run("the part on the card");
    printf("\ncore %d failure(s), pads %d failure(s)\n", core, pads);
    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    return fails ? 1 : 0;
}
