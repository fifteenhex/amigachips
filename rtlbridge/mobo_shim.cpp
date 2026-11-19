/*
 * mobo_shim.cpp - amigachips_mobo.h over Fat Gary and Ramsey.
 *
 * The chips are rtl/fatgary/fatgary.sv and rtl/ramsey/ramsey.sv. ONE
 * SHIM FOR TWO CHIPS, which is not tidiness: they share the $00DE0000
 * register page, so "who answers this address" is a question neither
 * can be asked alone. Every cycle goes to both and both say whether
 * they answered -- and when this was first written both of them
 * answered $DE0002, which is Fat Gary's rekick flag and is three bytes
 * below Ramsey's control register. Ramsey had no A0.
 *
 * A CYCLE IS ASSERT, SAMPLE, CLOCK, RELEASE. The read value is
 * combinational and the registers latch on the edge, as everywhere
 * else in this library.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include "amigachips_mobo.h"

#include "Vfatgary.h"
#include "Vramsey.h"
#include "verilated.h"

#include <cstdlib>

struct AmigaChipsMobo {
    Vfatgary *gary;
    Vramsey *ramsey;
};

static void step(AmigaChipsMobo *m)
{
    m->gary->clk = 0;
    m->ramsey->clk = 0;
    m->ramsey->cpuclk = 0;
    m->gary->eval();
    m->ramsey->eval();
    m->gary->clk = 1;
    m->ramsey->clk = 1;
    m->gary->eval();
    m->ramsey->eval();
}

/*
 * The idle bus. Both chips take /AS high as "no cycle", and Fat Gary
 * wants the rest of a 68030's cycle description even when nothing is
 * happening: SIZ, /DS and the function codes.
 */
static void idle(AmigaChipsMobo *m)
{
    m->gary->as_n = 1;
    m->gary->ds_n = 1;
    m->gary->rw = 1;
    m->ramsey->as_n = 1;
    m->ramsey->rw = 1;
    m->gary->eval();
    m->ramsey->eval();
}

static void drive(AmigaChipsMobo *m, uint32_t addr, int rw, uint8_t din)
{
    m->gary->a = addr;
    m->gary->rw = rw;
    m->gary->din = din;
    m->gary->siz = 1;           /* one byte */
    m->gary->ds_n = 0;
    m->gary->as_n = 0;
    m->gary->bgack_n = 1;       /* the CPU has the bus */
    m->gary->fc = 1;            /* user data space */

    m->ramsey->addr = addr & 0xffffff;
    m->ramsey->rw = rw;
    m->ramsey->din = din;
    m->ramsey->as_n = 0;

    m->gary->eval();
    m->ramsey->eval();
}

extern "C" {

AmigaChipsMobo *amigachips_mobo_new(void)
{
    AmigaChipsMobo *m = (AmigaChipsMobo *)calloc(1, sizeof(*m));

    if (!m) {
        return NULL;
    }
    m->gary = new Vfatgary;
    m->ramsey = new Vramsey;

    m->gary->clk = 0;
    m->gary->rst = 1;
    m->gary->a = 0;
    m->gary->din = 0;
    m->gary->siz = 1;
    m->gary->fc = 1;
    m->gary->bgack_n = 1;
    m->gary->ovl = 0;
    m->gary->xclken_n = 1;

    m->ramsey->clk = 0;
    m->ramsey->rst = 1;
    m->ramsey->addr = 0;
    m->ramsey->din = 0;
    m->ramsey->mem_req = 0;
    m->ramsey->mem_wr = 0;
    m->ramsey->mem_addr = 0;
    m->ramsey->mem_be = 0xf;
    m->ramsey->cbreq_n = 1;
    m->ramsey->wait_n = 1;
    m->ramsey->cpuclk = 0;
    m->ramsey->rspeed = 1;

    idle(m);
    amigachips_mobo_reset(m);
    return m;
}

void amigachips_mobo_free(AmigaChipsMobo *m)
{
    if (!m) {
        return;
    }
    delete m->gary;
    delete m->ramsey;
    free(m);
}

void amigachips_mobo_reset(AmigaChipsMobo *m)
{
    int i;

    m->gary->rst = 1;
    m->ramsey->rst = 1;
    idle(m);
    for (i = 0; i < 2; i++) {
        step(m);
    }
    m->gary->rst = 0;
    m->ramsey->rst = 0;
    m->gary->eval();
    m->ramsey->eval();
}

unsigned amigachips_mobo_read(AmigaChipsMobo *m, uint32_t addr,
                              uint8_t *val)
{
    unsigned who = 0;
    uint8_t v = 0;

    drive(m, addr, 1, 0);
    if (m->gary->dout_oe) {
        who |= AC_MOBO_GARY;
        v = m->gary->dout;
    }
    if (m->ramsey->dout_oe) {
        who |= AC_MOBO_RAMSEY;
        v = m->ramsey->dout;
    }
    step(m);
    idle(m);
    if (val) {
        *val = v;
    }
    return who;
}

void amigachips_mobo_write(AmigaChipsMobo *m, uint32_t addr, uint8_t val)
{
    drive(m, addr, 0, val);
    step(m);
    idle(m);
}

uint32_t amigachips_mobo_decode(AmigaChipsMobo *m, uint32_t addr)
{
    uint32_t sel = 0;

    drive(m, addr, 1, 0);

#define PIN(bit, pin) do { if (!m->gary->pin) { sel |= (bit); } } while (0)
    PIN(AC_MOBO_CHIPRAM,  chipram_n);
    PIN(AC_MOBO_SLOWRAM,  slowram_n);
    PIN(AC_MOBO_MBRAM,    mbram_n);
    PIN(AC_MOBO_ROM,      rom_n);
    PIN(AC_MOBO_EXTROM,   extrom_n);
    PIN(AC_MOBO_RGA,      rga_n);
    PIN(AC_MOBO_CIAA,     ciaa_n);
    PIN(AC_MOBO_CIAB,     ciab_n);
    PIN(AC_MOBO_RTC,      rtc_n);
    PIN(AC_MOBO_SCSI,     scsi_n);
    PIN(AC_MOBO_GARYREG,  gary_n);
    PIN(AC_MOBO_ZORRO2,   zorro2_n);
    PIN(AC_MOBO_ZORRO3,   zorro3_n);
    PIN(AC_MOBO_AUTOCONF, autoconf_n);
    PIN(AC_MOBO_RAMSLOT,  ramslot_n);
    PIN(AC_MOBO_FPU,      fpucs_n);
#undef PIN

    idle(m);
    return sel;
}

void amigachips_mobo_set_ovl(AmigaChipsMobo *m, int ovl)
{
    m->gary->ovl = ovl ? 1 : 0;
    m->gary->eval();
}

void amigachips_mobo_tick(AmigaChipsMobo *m, unsigned clocks)
{
    while (clocks--) {
        step(m);
    }
}

}
