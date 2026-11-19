/*
 * budgie_shim.cpp - amigachips_budgie.h over the verilated Budgie.
 *
 * The chip is rtl/budgie/budgie.sv and it has NO CLOCK: every output
 * is a function of the address, the strobes and /DBR, so a query is
 * drive-and-evaluate and there is nothing to reset.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include "amigachips_budgie.h"

#include "Vbudgie.h"
#include "verilated.h"

#include <cstdlib>

struct AmigaChipsBudgie {
    Vbudgie *top;
};

extern "C" {

AmigaChipsBudgie *amigachips_budgie_new(void)
{
    AmigaChipsBudgie *b = (AmigaChipsBudgie *)calloc(1, sizeof(*b));

    if (!b) {
        return NULL;
    }
    b->top = new Vbudgie;
    b->top->a = 0;
    b->top->as_n = 1;
    b->top->bgack_n = 1;
    b->top->dbr_n = 1;          /* Alice is not using the chip bus */
    b->top->ovl = 1;            /* the ROM is over address 0 at reset */
    b->top->ras_in_n = 1;
    b->top->dra0 = 0;
    b->top->cas_in_n = 1;
    b->top->we_in_n = 1;
    b->top->siz = 0;
    b->top->a1a0 = 0;
    b->top->rw = 1;
    b->top->cpu_din = 0;
    b->top->ram_din = 0;
    b->top->eval();
    return b;
}

void amigachips_budgie_free(AmigaChipsBudgie *b)
{
    if (!b) {
        return;
    }
    delete b->top;
    free(b);
}

void amigachips_budgie_set_ovl(AmigaChipsBudgie *b, int ovl)
{
    b->top->ovl = ovl ? 1 : 0;
    b->top->eval();
}

uint32_t amigachips_budgie_decode(AmigaChipsBudgie *b, uint32_t addr, int rw)
{
    Vbudgie *t = b->top;
    uint32_t sel = 0;

    t->a = addr;
    t->a1a0 = addr & 3;
    t->siz = 1;                 /* one byte, which asks for one lane */
    t->rw = rw ? 1 : 0;
    t->as_n = 0;
    t->bgack_n = 1;
    t->eval();

#define PIN(bit, pin) do { if (!t->pin) { sel |= (bit); } } while (0)
    PIN(AC_BUDGIE_CHIPRAM,   chipram_n);
    PIN(AC_BUDGIE_FASTRAM,   fastram_n);
    PIN(AC_BUDGIE_ROM,       rom_n);
    PIN(AC_BUDGIE_EXTROM,    extrom_n);
    PIN(AC_BUDGIE_RGA,       rga_n);
    PIN(AC_BUDGIE_CIAA,      ciaa_n);
    PIN(AC_BUDGIE_CIAB,      ciab_n);
    PIN(AC_BUDGIE_GAYLE,     gayle_n);
    PIN(AC_BUDGIE_GAYLE_ID,  gayle_id_n);
    PIN(AC_BUDGIE_CLOCKPORT, clockport_n);
#undef PIN
    if (!t->pcmcia_mem_n || !t->pcmcia_io_n) {
        sel |= AC_BUDGIE_PCMCIA;
    }

    t->as_n = 1;
    t->eval();
    return sel;
}

}
