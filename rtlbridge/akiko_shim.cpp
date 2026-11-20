/*
 * akiko_shim.cpp - amigachips_akiko.h on top of the verilated Akiko.
 *
 * The chip is rtl/akiko/akiko.sv. Two notes:
 *
 * A CYCLE IS A CLOCK. The chip's registers are written on the clock
 * edge while /AS is low, and the C2P transpose counts those edges --
 * one per word -- so a cycle here is "assert the address and /AS, take
 * the read value, clock once, release". Clocking twice would fill the
 * pixel buffer twice from one write.
 *
 * AND THE READ VALUE IS COMBINATIONAL, so it is taken BEFORE the edge:
 * after it, the port has already moved on to the next plane.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include "amigachips_akiko.h"
#include "amigachips_models.h"

#include "Vakiko.h"
#include "Vakiko_io.h"
#include "Vakiko_cd.h"
#include "Vakiko_decode.h"
#include "Vakiko_mem.h"
#include "Vakiko_i2s.h"
#include "Vakiko_pins_wrap.h"
#include "verilated.h"

#include <cstdlib>

/*
 * THE OFFSETS THE BLOCKS ANSWER AT, which are the RTL's defaults and
 * not facts -- Akiko's register map is not published. They are here
 * so the routing below can be read against the parameters in
 * rtl/akiko/akiko_io.sv and akiko_cd.sv; change one and change both.
 */
#define AKIKO_IO_BASE   0x0020u
#define AKIKO_IO_TOP    0x0027u
#define AKIKO_OVL_OFF   0x0028u
#define AKIKO_CD_BASE   0x0040u
#define AKIKO_CD_TOP    0x0047u

#define AKIKO_CD_DATA   0x0040u
#define AKIKO_CD_CTRL   0x0042u

/* the packed pin vector of akiko_pins.sv, in port order */
#define AK_PIN_D        0       /* 16 */
#define AK_PIN_SDA      16
#define AK_PIN_SCL      17
#define AK_PIN_D32      18      /* 32 */
#define AK_PIN_DRD      50      /* 32 */
#define AK_PIN_KBCLK    82
#define AK_PIN_KBDAT    83
#define AK_PIN_IFDATA   84

template <typename V> static uint32_t ak_get(const V &v, unsigned base,
                                             unsigned bits)
{
    uint32_t out = 0;
    unsigned i;

    for (i = 0; i < bits; i++) {
        unsigned b = base + i;

        if ((v[b >> 5] >> (b & 31)) & 1) {
            out |= 1u << i;
        }
    }
    return out;
}

template <typename V> static void ak_put(V &v, unsigned base, unsigned bits,
                                         uint32_t val)
{
    unsigned i;

    for (i = 0; i < bits; i++) {
        unsigned b = base + i;

        if ((val >> i) & 1) {
            v[b >> 5] |= 1u << (b & 31);
        } else {
            v[b >> 5] &= ~(1u << (b & 31));
        }
    }
}

/*
 * ...OR THE WHOLE PART IN ITS SOCKET: akiko_pins.sv, which has all
 * six blocks above on one package. That is not a repackaging either:
 *
 *   * the chip DECODES /RAMEN rather than being told it, so the
 *     address decode and the memory controller are wired to each
 *     other inside the chip and a host supplies only an address;
 *   * the I2C wires, the keyboard's two lines and the CD link's data
 *     line are open-drain INOUTS, so "what is this chip pulling" is a
 *     level on a pulled-up net and not a separate output;
 *   * there are three data buses -- D(0:15) to the chipset, D32 to
 *     the 68020 and DRD to the chip RAM -- which with the rest is
 *     eighty-five pins, so the vector is read word by word.
 */
struct AmigaChipsAkiko {
    Vakiko_pins_wrap *pins;     /* the whole part... */
    Vakiko *top;                /* ...or the blocks, one by one */
    /* the rest of the console: see amigachips_akiko.h */
    Vakiko_io *io;
    Vakiko_cd *cd;
    Vakiko_decode *dec;
    Vakiko_mem *mem;
    Vakiko_i2s *i2s;
};

/* An open-drain line: the host pulls it low or lets go, and what the
 * chip is doing to it is what the pin reads once the host is off. */
static void ak_pull(AmigaChipsAkiko *a, unsigned bit, int low)
{
    ak_put(a->pins->host_drv, bit, 1, 0);
    ak_put(a->pins->host_oe, bit, 1, low ? 1 : 0);
    a->pins->eval();
}

/*
 * WHAT THE CHIP ALONE IS DOING TO A SHARED LINE. The pin reads the
 * whole wire and the host is on it too, so let go for one evaluation
 * and look -- the same method, and the same reason, as the CIA's pad
 * path, which learned it by recursing 167,000 frames into a segfault.
 */
static int ak_level(AmigaChipsAkiko *a, unsigned bit)
{
    uint32_t saved = ak_get(a->pins->host_oe, bit, 1);
    int v;

    ak_put(a->pins->host_oe, bit, 1, 0);
    a->pins->eval();
    v = (int)ak_get(a->pins->pin_val, bit, 1);
    ak_put(a->pins->host_oe, bit, 1, saved);
    a->pins->eval();
    return v;
}


static void step(Vakiko *t)
{
    t->clk = 0;
    t->eval();
    t->clk = 1;
    t->eval();
}

/* The clocked blocks all advance together, because in the chip they
 * are one clock domain. */
template <typename T> static void clk1(T *t)
{
    t->clk = 0;
    t->eval();
    t->clk = 1;
    t->eval();
}

static void tick_blocks(AmigaChipsAkiko *a)
{
    clk1(a->io);
    clk1(a->cd);
    clk1(a->dec);
    clk1(a->i2s);
}

extern "C" {

AmigaChipsAkiko *amigachips_akiko_new(void)
{
    AmigaChipsAkiko *a = (AmigaChipsAkiko *)calloc(1, sizeof(*a));

    if (!a) {
        return NULL;
    }
    a->top = AC_NEW(Vakiko);
    a->top->clk = 0;
    a->top->rst = 1;
    a->top->as_n = 1;
    a->top->rw = 1;
    a->top->addr = 0;
    a->top->din = 0;
    /* an idle I2C bus is both lines pulled up */
    a->top->sda_in = 1;
    a->top->scl_in = 1;
    a->top->eval();

    a->io = AC_NEW(Vakiko_io);
    a->io->clk = 0;
    a->io->rst = 1;
    a->io->addr = 0;
    a->io->sel = 0;
    a->io->we = 0;
    a->io->din = 0;
    /* a pad with nothing plugged in and a keyboard that is not
     * talking: every one of these is pulled up */
    a->io->fire0_n = 1;
    a->io->fire1_n = 1;
    a->io->kb_clk_in = 1;
    a->io->kb_dat_in = 1;
    a->io->int_set = 0;
    a->io->eval();

    a->cd = AC_NEW(Vakiko_cd);
    a->cd->clk = 0;
    a->cd->rst = 1;
    a->cd->addr = 0;
    a->cd->sel = 0;
    a->cd->we = 0;
    a->cd->din = 0;
    a->cd->if_data_in = 1;
    a->cd->sub_clk = 0;
    a->cd->sub_data = 0;
    a->cd->sub_wfclk = 0;
    a->cd->sub_scor = 0;
    a->cd->eval();

    a->dec = AC_NEW(Vakiko_decode);
    a->dec->clk = 0;
    a->dec->rst = 1;
    a->dec->a = 0;
    a->dec->as_n = 1;
    a->dec->bg_n = 1;
    a->dec->dbr_n = 1;
    a->dec->punt_n = 1;
    a->dec->scanen_n = 1;       /* not in manufacturing test */
    a->dec->cpu_in = 1;
    a->dec->addr = 0;
    a->dec->sel = 0;
    a->dec->we = 0;
    a->dec->din = 0;
    a->dec->eval();

    /* the memory controller has no clock at all: it is strobes in and
     * strobes out, which is what a DRAM controller of this generation
     * is */
    a->mem = AC_NEW(Vakiko_mem);
    a->mem->as_n = 1;
    a->mem->rw = 1;
    a->mem->siz = 0;
    a->mem->a1a0 = 0;
    a->mem->ramen_n = 1;
    a->mem->dbr_n = 1;
    a->mem->bg_n = 1;
    a->mem->ras_in_n = 1;
    a->mem->cas_in_n = 1;
    a->mem->we_in_n = 1;
    a->mem->dra0_in = 0;
    a->mem->dra1_in = 0;
    a->mem->cpu_din = 0;
    a->mem->ram_din = 0;
    a->mem->eval();

    a->i2s = AC_NEW(Vakiko_i2s);
    a->i2s->clk = 0;
    a->i2s->rst = 1;
    a->i2s->left = 0;
    a->i2s->right = 0;
    a->i2s->c2 = 0;
    a->i2s->valid = 0;
    a->i2s->eval();

    amigachips_akiko_reset(a);
    return a;
}

AmigaChipsAkiko *amigachips_akiko_new_pins(void)
{
    AmigaChipsAkiko *a = (AmigaChipsAkiko *)calloc(1, sizeof(*a));

    if (!a) {
        return NULL;
    }
    a->pins = AC_NEW(Vakiko_pins_wrap);
    ak_put(a->pins->host_drv, 0, 85, 0);
    ak_put(a->pins->host_oe, 0, 85, 0);
    a->pins->clk = 0;
    a->pins->rst = 1;
    a->pins->addr = 0;
    a->pins->as_n = 1;
    a->pins->rw = 1;
    a->pins->siz = 0;
    a->pins->a1a0 = 0;
    a->pins->dbr_n = 1;
    a->pins->bg_n = 1;
    a->pins->ras_in_n = 1;
    a->pins->cas_in_n = 1;
    a->pins->we_in_n = 1;
    a->pins->dra0_in = 0;
    a->pins->dra1_in = 0;
    a->pins->fire0_n = 1;
    a->pins->fire1_n = 1;
    a->pins->int_set = 0;
    a->pins->punt_n = 1;
    a->pins->cpu_in = 1;
    a->pins->scanen_n = 1;
    a->pins->sub_clk = 0;
    a->pins->sub_data = 0;
    a->pins->sub_wfclk = 0;
    a->pins->sub_scor = 0;
    a->pins->cd_left = 0;
    a->pins->cd_right = 0;
    a->pins->cd_c2 = 0;
    a->pins->cd_valid = 0;
    a->pins->eval();
    amigachips_akiko_reset(a);
    return a;
}

int amigachips_akiko_is_pins(const AmigaChipsAkiko *a)
{
    return a->pins != NULL;
}

void amigachips_akiko_free(AmigaChipsAkiko *a)
{
    if (!a) {
        return;
    }
    delete a->pins;
    delete a->top;
    delete a->io;
    delete a->cd;
    delete a->dec;
    delete a->mem;
    delete a->i2s;
    free(a);
}

void amigachips_akiko_reset(AmigaChipsAkiko *a)
{
    int i;

    if (a->pins) {
        a->pins->rst = 1;
        a->pins->as_n = 1;
        for (i = 0; i < 4; i++) {
            clk1(a->pins);
        }
        a->pins->rst = 0;
        a->pins->eval();
        return;
    }

    Vakiko *t = a->top;

    t->rst = 1;
    t->as_n = 1;
    a->io->rst = 1;
    a->cd->rst = 1;
    a->dec->rst = 1;
    a->i2s->rst = 1;
    for (i = 0; i < 4; i++) {
        step(t);
        tick_blocks(a);
    }
    t->rst = 0;
    a->io->rst = 0;
    a->cd->rst = 0;
    a->dec->rst = 0;
    a->i2s->rst = 0;
    t->eval();
    a->io->eval();
    a->cd->eval();
    a->dec->eval();
    a->i2s->eval();
}

/*
 * WHOSE REGISTER IS THIS? The chip's decode is one window and five
 * blocks behind it, so the offset picks the block -- which is the
 * chip's own arrangement and not a convenience: akiko.sv answers zero
 * for every offset it does not know, so without this routing the I/O
 * and CD registers would read back as "a chip with nothing attached",
 * which is exactly what they did before these blocks were wired.
 */
static Vakiko_io *io_for(AmigaChipsAkiko *a, uint32_t addr)
{
    uint32_t off = addr & 0xffffu;

    return (off >= AKIKO_IO_BASE && off <= AKIKO_IO_TOP) ? a->io : NULL;
}

static Vakiko_cd *cd_for(AmigaChipsAkiko *a, uint32_t addr)
{
    uint32_t off = addr & 0xffffu;

    return (off >= AKIKO_CD_BASE && off <= AKIKO_CD_TOP) ? a->cd : NULL;
}

uint16_t amigachips_akiko_read(AmigaChipsAkiko *a, uint32_t addr)
{
    if (a->pins) {
        Vakiko_pins_wrap *t = a->pins;
        uint16_t v;

        /* a 68020 read cycle: the address, /AS low, and the chip
         * answers on D -- there is no enable to read on a package */
        t->addr = (addr >> 1) & 0x7fffff;
        t->rw = 1;
        t->as_n = 0;
        ak_put(t->host_oe, AK_PIN_D, 16, 0);
        t->eval();
        v = (uint16_t)ak_get(t->pin_val, AK_PIN_D, 16);
        clk1(t);
        t->as_n = 1;
        t->eval();
        return v;
    }

    Vakiko *t = a->top;
    uint16_t val;
    Vakiko_io *io = io_for(a, addr);
    Vakiko_cd *cd = cd_for(a, addr);

    if (io || cd) {
        uint16_t off = (uint16_t)(addr & 0xfffeu);

        if (io) {
            io->addr = off;
            io->sel = 1;
            io->we = 0;
            io->eval();
            val = io->dout_oe ? io->dout : 0x0000;
        } else {
            cd->addr = off;
            cd->sel = 1;
            cd->we = 0;
            cd->eval();
            val = cd->dout_oe ? cd->dout : 0x0000;
        }
        /* the read is taken BEFORE the edge, as everywhere else here:
         * a subcode byte's ready flag clears on the read itself */
        tick_blocks(a);
        a->io->sel = 0;
        a->cd->sel = 0;
        a->io->eval();
        a->cd->eval();
        return val;
    }

    t->addr = (addr >> 1) & 0x7fffff;
    t->rw = 1;
    t->as_n = 0;
    t->eval();
    val = t->dout_oe ? t->dout : 0xffff;
    step(t);
    t->as_n = 1;
    t->eval();
    return val;
}

void amigachips_akiko_write(AmigaChipsAkiko *a, uint32_t addr, uint16_t val)
{
    if (a->pins) {
        Vakiko_pins_wrap *t = a->pins;

        t->addr = (addr >> 1) & 0x7fffff;
        t->rw = 0;
        ak_put(t->host_drv, AK_PIN_D, 16, val);
        ak_put(t->host_oe, AK_PIN_D, 16, 0xffffu);
        t->as_n = 0;
        t->eval();
        clk1(t);
        t->as_n = 1;
        t->rw = 1;
        ak_put(t->host_oe, AK_PIN_D, 16, 0);
        t->eval();
        return;
    }

    Vakiko *t = a->top;
    Vakiko_io *io = io_for(a, addr);
    Vakiko_cd *cd = cd_for(a, addr);
    uint16_t off = (uint16_t)(addr & 0xfffeu);

    /*
     * THE OVERLAY LIVES IN THE DECODE, not in either of them: the
     * write that unmaps the ROM from address zero is the one register
     * akiko_decode.sv has, because the thing it changes is a select
     * and not a value. A CD32 has no CIA to put the bit in, which is
     * how this project concluded the bit is Akiko's at all.
     */
    if ((addr & 0xffffu) == AKIKO_OVL_OFF) {
        a->dec->addr = off;
        a->dec->sel = 1;
        a->dec->we = 1;
        a->dec->din = val;
        a->dec->eval();
        tick_blocks(a);
        a->dec->sel = 0;
        a->dec->we = 0;
        a->dec->eval();
        return;
    }

    if (io || cd) {
        if (io) {
            io->addr = off;
            io->sel = 1;
            io->we = 1;
            io->din = val;
            io->eval();
        } else {
            cd->addr = off;
            cd->sel = 1;
            cd->we = 1;
            cd->din = val;
            cd->eval();
        }
        tick_blocks(a);
        a->io->sel = 0;
        a->io->we = 0;
        a->cd->sel = 0;
        a->cd->we = 0;
        a->io->eval();
        a->cd->eval();
        return;
    }

    t->addr = (addr >> 1) & 0x7fffff;
    t->rw = 0;
    t->din = val;
    t->as_n = 0;
    t->eval();
    step(t);
    t->as_n = 1;
    t->rw = 1;
    t->eval();
}

void amigachips_akiko_set_i2c(AmigaChipsAkiko *a, int sda, int scl)
{
    if (a->pins) {
        /* the EEPROM's end of two open-drain wires: it pulls low or
         * lets go, and never drives either of them high */
        ak_pull(a, AK_PIN_SDA, !sda);
        ak_pull(a, AK_PIN_SCL, !scl);
        return;
    }

    a->top->sda_in = sda ? 1 : 0;
    a->top->scl_in = scl ? 1 : 0;
    a->top->eval();
}

int amigachips_akiko_sda_pull(const AmigaChipsAkiko *a)
{
    if (a->pins) {
        AmigaChipsAkiko *aa = (AmigaChipsAkiko *)a;

        /* what the CHIP is doing: ask with the host off the wire */
        return !ak_level(aa, AK_PIN_SDA);
    }

    return a->top->sda_pull;
}

int amigachips_akiko_scl_pull(const AmigaChipsAkiko *a)
{
    if (a->pins) {
        AmigaChipsAkiko *aa = (AmigaChipsAkiko *)a;

        return !ak_level(aa, AK_PIN_SCL);
    }

    return a->top->scl_pull;
}


/* ---- the rest of the console ---------------------------------------- */

void amigachips_akiko_tick(AmigaChipsAkiko *a, unsigned n)
{
    while (n--) {
        if (a->pins) {
            clk1(a->pins);
        } else {
            tick_blocks(a);
        }
    }
}

void amigachips_akiko_set_io_pins(AmigaChipsAkiko *a, int fire0_n,
                                  int fire1_n, int kb_clk, int kb_dat)
{
    if (a->pins) {
        a->pins->fire0_n = fire0_n ? 1 : 0;
        a->pins->fire1_n = fire1_n ? 1 : 0;
        ak_pull(a, AK_PIN_KBCLK, !kb_clk);
        ak_pull(a, AK_PIN_KBDAT, !kb_dat);
        return;
    }

    a->io->fire0_n = fire0_n ? 1 : 0;
    a->io->fire1_n = fire1_n ? 1 : 0;
    a->io->kb_clk_in = kb_clk ? 1 : 0;
    a->io->kb_dat_in = kb_dat ? 1 : 0;
    a->io->eval();
}

int amigachips_akiko_kb_clk_pull(const AmigaChipsAkiko *a)
{
    if (a->pins) {
        return !ak_level((AmigaChipsAkiko *)a, AK_PIN_KBCLK);
    }

    return a->io->kb_clk_pull;
}

int amigachips_akiko_kb_dat_pull(const AmigaChipsAkiko *a)
{
    if (a->pins) {
        return !ak_level((AmigaChipsAkiko *)a, AK_PIN_KBDAT);
    }

    return a->io->kb_dat_pull;
}

int amigachips_akiko_led_n(const AmigaChipsAkiko *a)
{
    if (a->pins) {
        return a->pins->led_n;
    }

    return a->io->led_n;
}

int amigachips_akiko_mute_n(const AmigaChipsAkiko *a)
{
    if (a->pins) {
        return a->pins->mute_n;
    }

    return a->io->mute_n;
}

unsigned amigachips_akiko_int_pull(const AmigaChipsAkiko *a)
{
    if (a->pins) {
        /* open-drain pins on pulled-up nets: low means pulling */
        return (unsigned)!a->pins->int2_n
             | ((unsigned)!a->pins->int3_n << 1)
             | ((unsigned)!a->pins->int6_n << 2);
    }

    return (unsigned)a->io->int2_pull
         | ((unsigned)a->io->int3_pull << 1)
         | ((unsigned)a->io->int6_pull << 2);
}

void amigachips_akiko_set_int_req(AmigaChipsAkiko *a, unsigned mask)
{
    if (a->pins) {
        a->pins->int_set = mask & 7;
        a->pins->eval();
        return;
    }

    a->io->int_set = mask & 7;
    a->io->eval();
}

/*
 * THE CLOCK IS THE CHIP'S, so a transfer is "start it and follow it":
 * the host watches IF_CLK and puts a bit on the wire or takes one off
 * it at the edge the chip chooses. Driving IF_CLK from here would be
 * modelling the drive's end of a clock the drive does not make.
 *
 * The receiver samples on the RISING edge, so a bit the drive is
 * sending has to be on the wire before it; the sender shifts on the
 * falling edge, so a bit Akiko is sending is read at the rising one.
 * Both loops below are the same walk with the data moving the other
 * way.
 */
static uint8_t cd_transfer(AmigaChipsAkiko *a, int sending, uint8_t byte)
{
    if (a->pins) {
        Vakiko_pins_wrap *t = a->pins;
        int prev = t->if_clk, bit = 7, guard;
        uint8_t got = 0;

        if (!sending) {
            ak_put(t->host_drv, AK_PIN_IFDATA, 1, (byte >> 7) & 1);
            ak_put(t->host_oe, AK_PIN_IFDATA, 1, 1);
            t->eval();
        }
        /*
         * EIGHT RISING EDGES AND THEN THE FALL THAT ENDS IT. The
         * chip clears its busy flag on the LAST falling edge, not on
         * the eighth rising one, so a host that stopped clocking at
         * the eighth bit would leave the link busy for ever -- and
         * the next command would be ignored, which is what the
         * receive test saw before this tail was added.
         */
        int tail = -1;

        for (guard = 0; guard < 4096 && tail != 0; guard++) {
            clk1(t);
            if (t->if_clk && !prev) {
                if (sending) {
                    got = (uint8_t)((got << 1)
                                    | ak_get(t->pin_val, AK_PIN_IFDATA, 1));
                }
                if (bit > 0) {
                    bit--;
                } else if (tail < 0) {
                    tail = 16;  /* enough for the parking fall */
                }
            } else if (!t->if_clk && prev && !sending) {
                ak_put(t->host_drv, AK_PIN_IFDATA, 1, (byte >> bit) & 1);
                t->eval();
            }
            if (tail > 0) {
                tail--;
            }
            prev = t->if_clk;
        }
        ak_put(t->host_oe, AK_PIN_IFDATA, 1, 0);
        t->eval();
        return got;
    }

    int prev = a->cd->if_clk, bit = 7, guard;
    uint8_t got = 0;

    if (!sending) {
        a->cd->if_data_in = (byte >> 7) & 1;
        a->cd->eval();
    }
    /* A GUARD, not a while(busy): a model that never finished would
     * hang the emulator rather than fail, and this is called from
     * inside a register access. */
    for (guard = 0; guard < 4096 && a->cd->cmd_busy; guard++) {
        tick_blocks(a);
        if (a->cd->if_clk && !prev) {
            /* the rising edge: the receiving end reads the wire */
            if (sending) {
                got = (uint8_t)((got << 1) | a->cd->if_data_out);
            }
            if (bit > 0) {
                bit--;
            }
        } else if (!a->cd->if_clk && prev && !sending) {
            /* the falling edge: put the next bit up for the one after */
            a->cd->if_data_in = (byte >> bit) & 1;
            a->cd->eval();
        }
        prev = a->cd->if_clk;
    }
    a->cd->if_data_in = 1;
    a->cd->eval();
    return got;
}

uint8_t amigachips_akiko_cd_send(AmigaChipsAkiko *a, uint8_t byte)
{
    /* THE WHOLE ADDRESS, not the offset: the part decodes its own
     * window off A23..A1 and the blocks are given the offset. */
    amigachips_akiko_write(a, 0xb80000 + AKIKO_CD_DATA, byte);
    return cd_transfer(a, 1, byte);
}

uint8_t amigachips_akiko_cd_recv(AmigaChipsAkiko *a, uint8_t from_drive)
{
    amigachips_akiko_write(a, 0xb80000 + AKIKO_CD_CTRL, 1);
    cd_transfer(a, 0, from_drive);
    return (uint8_t)amigachips_akiko_read(a, 0xb80000 + AKIKO_CD_DATA);
}

/*
 * A SUBCODE BYTE, framed. SCOR first if this is the start of a block
 * -- it is the mark that says where a block begins, and the chip
 * counts bits from it -- then eight bits on SUB_CLK, then SUB_WFCLK,
 * which is the byte boundary and the only place a byte is latched.
 * Each pin goes through the project's synchroniser, so each level is
 * held for several clocks rather than one.
 */
void amigachips_akiko_cd_subcode(AmigaChipsAkiko *a, uint8_t byte, int scor)
{
    if (a->pins) {
        Vakiko_pins_wrap *t = a->pins;
        int b, k;

        if (scor) {
            t->sub_scor = 1;
            t->eval();
            amigachips_akiko_tick(a, 4);
            t->sub_scor = 0;
            t->eval();
            amigachips_akiko_tick(a, 4);
        }
        for (b = 7; b >= 0; b--) {
            t->sub_data = (byte >> b) & 1;
            t->sub_clk = 0;
            t->eval();
            amigachips_akiko_tick(a, 4);
            t->sub_clk = 1;
            t->eval();
            amigachips_akiko_tick(a, 4);
        }
        t->sub_clk = 0;
        t->sub_wfclk = 1;
        t->eval();
        amigachips_akiko_tick(a, 4);
        t->sub_wfclk = 0;
        t->eval();
        for (k = 0; k < 4; k++) {
            amigachips_akiko_tick(a, 1);
        }
        return;
    }

    int i, k;

    if (scor) {
        a->cd->sub_scor = 1;
        a->cd->eval();
        amigachips_akiko_tick(a, 4);
        a->cd->sub_scor = 0;
        a->cd->eval();
        amigachips_akiko_tick(a, 4);
    }
    for (i = 7; i >= 0; i--) {
        a->cd->sub_data = (byte >> i) & 1;
        a->cd->sub_clk = 0;
        a->cd->eval();
        amigachips_akiko_tick(a, 4);
        a->cd->sub_clk = 1;
        a->cd->eval();
        amigachips_akiko_tick(a, 4);
    }
    a->cd->sub_clk = 0;
    a->cd->sub_wfclk = 1;
    a->cd->eval();
    amigachips_akiko_tick(a, 4);
    a->cd->sub_wfclk = 0;
    a->cd->eval();
    for (k = 0; k < 4; k++) {
        tick_blocks(a);
    }
}

int amigachips_akiko_cd_busy(const AmigaChipsAkiko *a)
{
    if (a->pins) {
        /* the busy flag is a register on the package, not a pin */
        AmigaChipsAkiko *aa = (AmigaChipsAkiko *)a;

        return amigachips_akiko_read(aa, 0xb80044) & 1;
    }

    return a->cd->cmd_busy;
}

int amigachips_akiko_cd_sub_ready(const AmigaChipsAkiko *a)
{
    if (a->pins) {
        /* the flag is a register on the package, not a pin: read it */
        AmigaChipsAkiko *aa = (AmigaChipsAkiko *)a;

        return amigachips_akiko_read(aa, 0xb80044) & 2;
    }

    return a->cd->sub_ready;
}

void amigachips_akiko_decode(AmigaChipsAkiko *a, uint32_t addr, int as_n,
                             int bg_n, int dbr_n, int punt_n,
                             AmigaChipsAkikoSelects *out)
{
    if (a->pins) {
        Vakiko_pins_wrap *t = a->pins;

        t->addr = (addr >> 1) & 0x7fffff;
        t->as_n = as_n ? 1 : 0;
        t->bg_n = bg_n ? 1 : 0;
        t->dbr_n = dbr_n ? 1 : 0;
        t->punt_n = punt_n ? 1 : 0;
        t->eval();
        out->ramen_n = t->ramen_n;
        out->regen_n = t->regen_n;
        out->romen_n = t->romen_n;
        out->bls_n = t->bls_n;
        out->waiting = t->waiting;
        /*
         * THE OVERLAY IS NOT A PIN. On the package it is only visible
         * through what /ROMEN does at address zero, which is the
         * honest answer: a board can see the select and not the bit.
         */
        out->overlay = !t->romen_n && (addr >> 16) == 0;
        t->as_n = 1;
        t->eval();
        return;
    }

    Vakiko_decode *d = a->dec;

    d->a = (addr >> 16) & 0xff;
    d->as_n = as_n ? 1 : 0;
    d->bg_n = bg_n ? 1 : 0;
    d->dbr_n = dbr_n ? 1 : 0;
    d->punt_n = punt_n ? 1 : 0;
    d->eval();
    out->ramen_n = d->ramen_n;
    out->regen_n = d->regen_n;
    out->romen_n = d->romen_n;
    out->bls_n = d->bls_n;
    out->waiting = d->waiting;
    out->overlay = d->overlay_out;
}

void amigachips_akiko_mem(AmigaChipsAkiko *a, int as_n, int rw,
                          unsigned siz, unsigned a1a0, int ramen_n,
                          int dbr_n, int bg_n, int ras_in_n, int cas_in_n,
                          int we_in_n, int dra0, int dra1,
                          uint32_t cpu_din, uint32_t ram_din,
                          AmigaChipsAkikoMem *out)
{
    if (a->pins) {
        Vakiko_pins_wrap *t = a->pins;

        /*
         * /RAMEN IS NOT AN INPUT ON THE PART: this chip decodes it.
         * So the host gives an address in chip RAM and the chip
         * decides, where the block had to be told -- which is one
         * fewer thing for a host to get wrong and one more for it to
         * supply.
         */
        t->addr = ramen_n ? 0x7fffff : 0;
        t->as_n = as_n ? 1 : 0;
        t->rw = rw ? 1 : 0;
        t->siz = siz & 3;
        t->a1a0 = a1a0 & 3;
        t->dbr_n = dbr_n ? 1 : 0;
        t->bg_n = bg_n ? 1 : 0;
        t->ras_in_n = ras_in_n ? 1 : 0;
        t->cas_in_n = cas_in_n ? 1 : 0;
        t->we_in_n = we_in_n ? 1 : 0;
        t->dra0_in = dra0 ? 1 : 0;
        t->dra1_in = dra1 ? 1 : 0;
        if (rw) {
            ak_put(t->host_drv, AK_PIN_DRD, 32, ram_din);
            ak_put(t->host_oe, AK_PIN_DRD, 32, 0xffffffffu);
            ak_put(t->host_oe, AK_PIN_D32, 32, 0);
        } else {
            ak_put(t->host_drv, AK_PIN_D32, 32, cpu_din);
            ak_put(t->host_oe, AK_PIN_D32, 32, 0xffffffffu);
            ak_put(t->host_oe, AK_PIN_DRD, 32, 0);
        }
        t->eval();
        out->cas_lane_n = t->cas_lane_n;
        out->ras_n = t->ras_n;
        out->bwe_n = t->bwe_n;
        out->bdra1 = t->bdra1_out;
        out->cpu_dout = ak_get(t->pin_val, AK_PIN_D32, 32);
        out->cpu_doe = rw;
        out->ram_dout = ak_get(t->pin_val, AK_PIN_DRD, 32);
        out->ram_doe = rw ? 0 : 3;
        ak_put(t->host_oe, AK_PIN_D32, 32, 0);
        ak_put(t->host_oe, AK_PIN_DRD, 32, 0);
        t->as_n = 1;
        t->eval();
        return;
    }

    Vakiko_mem *m = a->mem;

    m->as_n = as_n ? 1 : 0;
    m->rw = rw ? 1 : 0;
    m->siz = siz & 3;
    m->a1a0 = a1a0 & 3;
    m->ramen_n = ramen_n ? 1 : 0;
    m->dbr_n = dbr_n ? 1 : 0;
    m->bg_n = bg_n ? 1 : 0;
    m->ras_in_n = ras_in_n ? 1 : 0;
    m->cas_in_n = cas_in_n ? 1 : 0;
    m->we_in_n = we_in_n ? 1 : 0;
    m->dra0_in = dra0 ? 1 : 0;
    m->dra1_in = dra1 ? 1 : 0;
    m->cpu_din = cpu_din;
    m->ram_din = ram_din;
    m->eval();
    out->cas_lane_n = m->cas_lane_n;
    out->ras_n = m->ras_n;
    out->bwe_n = m->bwe_n;
    out->bdra1 = m->bdra1_out;
    out->cpu_dout = m->cpu_dout;
    out->cpu_doe = m->cpu_doe;
    out->ram_dout = m->ram_dout;
    out->ram_doe = m->ram_doe;
}

void amigachips_akiko_i2s_frame(AmigaChipsAkiko *a, uint16_t left,
                                uint16_t right, int c2, uint16_t *left_out,
                                uint16_t *right_out, int *c2_out)
{
    if (a->pins) {
        Vakiko_pins_wrap *t = a->pins;
        uint32_t words[2] = { 0, 0 };
        int bits[2] = { 0, 0 };
        int prev = t->da_bclk, c2seen = 0, guard;
        int last_ch = -1, started = 0;

        t->cd_left = left;
        t->cd_right = right;
        t->cd_c2 = c2 ? 1 : 0;
        t->cd_valid = 1;
        t->eval();
        for (guard = 0; guard < 512 && (bits[0] < 16 || bits[1] < 16);
             guard++) {
            clk1(t);
            if (t->da_bclk && !prev) {
                int ch = t->da_lrclk ? 1 : 0;

                if (!started) {
                    if (ch == 0 && last_ch == 1) {
                        started = 1;
                    } else {
                        last_ch = ch;
                        prev = t->da_bclk;
                        continue;
                    }
                }
                last_ch = ch;
                if (bits[ch] < 16) {
                    words[ch] = (words[ch] << 1) | t->da_data;
                    bits[ch]++;
                    if (t->da_c2po) {
                        c2seen = 1;
                    }
                }
            }
            prev = t->da_bclk;
        }
        t->cd_valid = 0;
        t->eval();
        if (left_out) {
            *left_out = (uint16_t)words[0];
        }
        if (right_out) {
            *right_out = (uint16_t)words[1];
        }
        if (c2_out) {
            *c2_out = c2seen;
        }
        return;
    }

    Vakiko_i2s *s = a->i2s;
    uint32_t words[2] = { 0, 0 };
    int bits[2] = { 0, 0 };
    int prev = s->da_bclk, c2seen = 0, guard;
    int last_ch = -1, started = 0;

    s->left = left;
    s->right = right;
    s->c2 = c2 ? 1 : 0;
    s->valid = 1;
    s->eval();

    /*
     * ENOUGH CLOCKS FOR A WHOLE FRAME AND NO MORE: 16 bits a channel,
     * two channels, CLK_DIV=2 clocks a half period -- so 128 clocks
     * carry the pair, and the guard is twice that because the frame
     * the host asked for starts at the next channel boundary rather
     * than immediately.
     */
    for (guard = 0; guard < 512 && (bits[0] < 16 || bits[1] < 16); guard++) {
        tick_blocks(a);
        if (s->da_bclk && !prev) {
            int ch = s->da_lrclk ? 1 : 0;   /* LRCLK low is the left */

            /*
             * START AT A WORD BOUNDARY OR COLLECT NONSENSE. The
             * serialiser is free running, so the first edge after
             * this call is somewhere in the middle of whatever it was
             * already sending -- taking sixteen bits from there
             * splices the tail of one word onto the head of the next.
             * The boundary is LRCLK going high to low, which is also
             * where the pair asked for is loaded.
             */
            if (!started) {
                if (ch == 0 && last_ch == 1) {
                    started = 1;
                } else {
                    last_ch = ch;
                    prev = s->da_bclk;
                    continue;
                }
            }
            last_ch = ch;
            if (bits[ch] < 16) {
                words[ch] = (words[ch] << 1) | s->da_data;
                bits[ch]++;
                if (s->da_c2po) {
                    c2seen = 1;
                }
            }
        }
        prev = s->da_bclk;
    }
    s->valid = 0;
    s->eval();
    if (left_out) {
        *left_out = (uint16_t)words[0];
    }
    if (right_out) {
        *right_out = (uint16_t)words[1];
    }
    if (c2_out) {
        *c2_out = c2seen;
    }
}

}
