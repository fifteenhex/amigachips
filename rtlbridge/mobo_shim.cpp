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
#include "amigachips_models.h"

#include "Vfatgary.h"
#include "Vramsey.h"
#include "Vfatgary_pins_wrap.h"
#include "Vramsey_pins_wrap.h"
#include "verilated.h"

#include <cstdlib>

/*
 * ...OR BOTH PARTS IN THEIR SOCKETS: fatgary_pins.sv and
 * ramsey_pins.sv. These two are where a pad layer changes what a host
 * can KNOW, not just how it asks:
 *
 *   * the register data is on a PIN, so there is no dout_oe to read.
 *     On the board nobody can tell who drove the bus either -- that
 *     is the whole reason the cores have an enable -- so the answer
 *     here is got by probing: release the pin and see what it reads,
 *     then pull it low and see whether it still reads high. Verilator
 *     resolves two enabled drivers as a wired OR (measured, not
 *     assumed; see rtlbridge/README.md), so a 1 that survives a pull
 *     is a chip driving a 1 and a 0 on a pulled-up net is a chip
 *     driving a 0.
 *   * FAT GARY'S REGISTER IS ONE PIN WIDE. D31 is the only data pin
 *     on the package -- the byte is the top bit and seven zeroes --
 *     which the core hides behind an 8-bit bus and the pad layer does
 *     not.
 */
struct AmigaChipsMobo {
    Vfatgary *gary;
    Vramsey *ramsey;
    Vfatgary_pins_wrap *garyp;
    Vramsey_pins_wrap *ramseyp;
};

#define MOBO_GARY(m, f, ...)                                    \
    ((m)->gary ? f((m)->gary, ##__VA_ARGS__) : f((m)->garyp, ##__VA_ARGS__))
#define MOBO_RAMSEY(m, f, ...)                                  \
    ((m)->ramsey ? f((m)->ramsey, ##__VA_ARGS__)                \
                 : f((m)->ramseyp, ##__VA_ARGS__))

/* What the chip alone is doing to a pin: -1 if it is not driving. */
template <typename T> static int pin_drive(T *t, unsigned bit)
{
    unsigned oe = t->host_oe, drv = t->host_drv;
    int released, pulled;

    t->host_oe = 0;
    t->eval();
    released = (t->pin_val >> bit) & 1;
    t->host_oe = 1u << bit;
    t->host_drv = 0;
    t->eval();
    pulled = (t->pin_val >> bit) & 1;
    t->host_oe = oe;
    t->host_drv = drv;
    t->eval();
    if (!released) {
        return 0;               /* a low on a pulled-up net */
    }
    return pulled ? 1 : -1;     /* a high that survives being pulled */
}

static void step(AmigaChipsMobo *m)
{
    if (m->gary) {
        m->gary->clk = 0;
        m->gary->eval();
        m->gary->clk = 1;
        m->gary->eval();
    } else {
        m->garyp->clk = 0;
        m->garyp->eval();
        m->garyp->clk = 1;
        m->garyp->eval();
    }
    if (m->ramsey) {
        m->ramsey->clk = 0;
        m->ramsey->cpuclk = 0;
        m->ramsey->eval();
        m->ramsey->clk = 1;
        m->ramsey->eval();
    } else {
        m->ramseyp->clk = 0;
        m->ramseyp->cpuclk = 0;
        m->ramseyp->eval();
        m->ramseyp->clk = 1;
        m->ramseyp->eval();
    }
}

template <typename T> static void gary_idle1(T *t)
{
    t->as_n = 1;
    t->ds_n = 1;
    t->rw = 1;
    t->eval();
}

template <typename T> static void ramsey_idle1(T *t)
{
    t->as_n = 1;
    t->rw = 1;
    t->eval();
}

template <typename T> static void gary_init1(T *t)
{
    t->clk = 0;
    t->rst = 1;
    t->a = 0;
    t->siz = 1;
    t->fc = 1;
    t->bgack_n = 1;
    t->ovl = 0;
    t->xclken_n = 1;
    t->eval();
}

template <typename T> static void ramsey_init1(T *t)
{
    t->clk = 0;
    t->rst = 1;
    t->addr = 0;
    t->mem_req = 0;
    t->mem_wr = 0;
    t->mem_addr = 0;
    t->mem_be = 0xf;
    t->cbreq_n = 1;
    t->wait_n = 1;
    t->cpuclk = 0;
    t->rspeed = 1;
    t->eval();
}

template <typename T> static void mobo_rst(T *t, int level)
{
    t->rst = level;
    t->eval();
}

/* a cycle on each chip; the data is a pin on the parts and a port on
 * the cores, which is the only thing that is written twice */
template <typename T> static void gary_drive1(T *t, uint32_t addr, int rw,
                                              uint8_t din)
{
    t->a = addr;
    t->rw = rw;
    t->siz = 1;                 /* one byte */
    t->ds_n = 0;
    t->as_n = 0;
    t->bgack_n = 1;             /* the CPU has the bus */
    t->fc = 1;                  /* user data space */
    (void)din;
    t->eval();
}

template <typename T> static void ramsey_drive1(T *t, uint32_t addr, int rw,
                                                uint8_t din)
{
    t->addr = addr & 0xffffff;
    t->rw = rw;
    t->as_n = 0;
    (void)din;
    t->eval();
}

/*
 * The idle bus. Both chips take /AS high as "no cycle", and Fat Gary
 * wants the rest of a 68030's cycle description even when nothing is
 * happening: SIZ, /DS and the function codes.
 */
static void idle(AmigaChipsMobo *m)
{
    MOBO_GARY(m, gary_idle1);
    MOBO_RAMSEY(m, ramsey_idle1);
    if (m->garyp) {
        m->garyp->host_oe = 0;          /* off the bus between cycles */
        m->garyp->eval();
    }
    if (m->ramseyp) {
        m->ramseyp->host_oe = 0;
        m->ramseyp->eval();
    }
}

static void drive(AmigaChipsMobo *m, uint32_t addr, int rw, uint8_t din)
{
    MOBO_GARY(m, gary_drive1, addr, rw, din);
    MOBO_RAMSEY(m, ramsey_drive1, addr, rw, din);
    if (m->gary) {
        m->gary->din = din;
        m->gary->eval();
    } else {
        /* D31 is the only data pin on the package: the register is
         * the top bit of the byte and nothing else */
        m->garyp->host_drv = rw ? 0 : ((din >> 7) & 1);
        m->garyp->host_oe = rw ? 0 : 1;
        m->garyp->eval();
    }
    if (m->ramsey) {
        m->ramsey->din = din;
        m->ramsey->eval();
    } else {
        m->ramseyp->host_drv = rw ? 0 : din;
        m->ramseyp->host_oe = rw ? 0 : 0xff;
        m->ramseyp->eval();
    }
}

extern "C" {

AmigaChipsMobo *amigachips_mobo_new(void)
{
    AmigaChipsMobo *m = (AmigaChipsMobo *)calloc(1, sizeof(*m));

    if (!m) {
        return NULL;
    }
    m->gary = AC_NEW(Vfatgary);
    m->ramsey = AC_NEW(Vramsey);
    gary_init1(m->gary);
    m->gary->din = 0;
    ramsey_init1(m->ramsey);
    m->ramsey->din = 0;
    idle(m);
    amigachips_mobo_reset(m);
    return m;
}

AmigaChipsMobo *amigachips_mobo_new_pins(void)
{
    AmigaChipsMobo *m = (AmigaChipsMobo *)calloc(1, sizeof(*m));

    if (!m) {
        return NULL;
    }
    m->garyp = AC_NEW(Vfatgary_pins_wrap);
    m->ramseyp = AC_NEW(Vramsey_pins_wrap);
    m->garyp->host_drv = 0;
    m->garyp->host_oe = 0;
    m->ramseyp->host_drv = 0;
    m->ramseyp->host_oe = 0;
    gary_init1(m->garyp);
    ramsey_init1(m->ramseyp);
    idle(m);
    amigachips_mobo_reset(m);
    return m;
}

int amigachips_mobo_is_pins(const AmigaChipsMobo *m)
{
    return m->garyp != NULL;
}

void amigachips_mobo_free(AmigaChipsMobo *m)
{
    if (!m) {
        return;
    }
    delete m->gary;
    delete m->ramsey;
    delete m->garyp;
    delete m->ramseyp;
    free(m);
}

void amigachips_mobo_reset(AmigaChipsMobo *m)
{
    int i;

    MOBO_GARY(m, mobo_rst, 1);
    MOBO_RAMSEY(m, mobo_rst, 1);
    idle(m);
    for (i = 0; i < 2; i++) {
        step(m);
    }
    MOBO_GARY(m, mobo_rst, 0);
    MOBO_RAMSEY(m, mobo_rst, 0);
}

unsigned amigachips_mobo_read(AmigaChipsMobo *m, uint32_t addr,
                              uint8_t *val)
{
    unsigned who = 0;
    uint8_t v = 0;

    drive(m, addr, 1, 0);
    if (m->gary) {
        if (m->gary->dout_oe) {
            who |= AC_MOBO_GARY;
            v = m->gary->dout;
        }
        if (m->ramsey->dout_oe) {
            who |= AC_MOBO_RAMSEY;
            v = m->ramsey->dout;
        }
    } else {
        int bit = pin_drive(m->garyp, 0);
        unsigned i;
        int any = 0;

        /* Fat Gary: one pin, and it is the top bit of the byte */
        if (bit >= 0) {
            who |= AC_MOBO_GARY;
            v = (uint8_t)(bit << 7);
        }
        for (i = 0; i < 8; i++) {
            int b = pin_drive(m->ramseyp, i);

            if (b >= 0) {
                any = 1;
                v = (uint8_t)((v & ~(1u << i)) | ((unsigned)b << i));
            }
        }
        if (any) {
            who |= AC_MOBO_RAMSEY;
        }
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

#define PIN(bit, pin) do {                                      \
        int lvl = m->gary ? m->gary->pin : m->garyp->pin;        \
        if (!lvl) {                                              \
            sel |= (bit);                                        \
        }                                                        \
    } while (0)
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
    if (m->gary) {
        m->gary->ovl = ovl ? 1 : 0;
        m->gary->eval();
        return;
    }
    m->garyp->ovl = ovl ? 1 : 0;
    m->garyp->eval();
}

void amigachips_mobo_tick(AmigaChipsMobo *m, unsigned clocks)
{
    while (clocks--) {
        step(m);
    }
}

}
