/*
 * amigachips_akiko.h - the CD32's system chip, behind a C interface.
 *
 * rtl/akiko/akiko.sv: the identification register, the
 * chunky-to-planar transpose, and the two I2C wires of the NVRAM.
 *
 * WHAT A HOST HAS TO GET RIGHT:
 *
 *   * EVERYTHING IS A WORD CYCLE. The chip's bus is 16 bits, so a
 *     longword access -- which is what the C2P port and the
 *     identification register take -- is TWO cycles, high half first.
 *     The transpose depends on it: a plane advances on the second of
 *     the pair, so a host that hands the chip 32 bits at a time reads
 *     every other plane and gets the first four twice.
 *   * THE I2C LINES ARE OPEN DRAIN. The chip drives them low or lets
 *     go; it never drives one high. So the host says what the wires
 *     actually read -- with the EEPROM's pull-down in it -- and the
 *     chip says which it is pulling.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#ifndef AMIGACHIPS_AKIKO_H
#define AMIGACHIPS_AKIKO_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AmigaChipsAkiko AmigaChipsAkiko;

AmigaChipsAkiko *amigachips_akiko_new(void);

/*
 * ...or the WHOLE part in its socket: rtl/akiko/akiko_pins.sv, which
 * is all six blocks on one package. Three differences a host feels:
 * the chip DECODES /RAMEN rather than being told it, the I2C wires,
 * the keyboard's two lines and the CD link's data line are
 * open-drain inouts, and there are three data buses -- D to the
 * chipset, D32 to the 68020 and DRD to the chip RAM.
 */
AmigaChipsAkiko *amigachips_akiko_new_pins(void);
int amigachips_akiko_is_pins(const AmigaChipsAkiko *a);
void amigachips_akiko_free(AmigaChipsAkiko *a);
void amigachips_akiko_reset(AmigaChipsAkiko *a);

/*
 * One bus cycle. `addr` is the chip's own 24-bit byte address with bit
 * 0 ignored -- $B80000 and up -- and the data is a word. A longword
 * access is two of these, high half first.
 */
uint16_t amigachips_akiko_read(AmigaChipsAkiko *a, uint32_t addr);
void amigachips_akiko_write(AmigaChipsAkiko *a, uint32_t addr, uint16_t val);

/* The two I2C wires as they read, after everything on the bus has had
 * its say; and what this chip is pulling low. */
void amigachips_akiko_set_i2c(AmigaChipsAkiko *a, int sda, int scl);
int amigachips_akiko_sda_pull(const AmigaChipsAkiko *a);
int amigachips_akiko_scl_pull(const AmigaChipsAkiko *a);

/*
 * ---- AND THE REST OF THE CONSOLE -----------------------------------
 *
 * akiko.sv is the part of this chip that answers the ID, the C2P port
 * and the NVRAM's two wires, and it is not the chip: a CD32 has no
 * CIA, no Gary and no separate memory controller, so Akiko is also
 * the console's I/O, its address decode, its 32-bit chip RAM
 * controller, its link to the CD drive and the serialiser that feeds
 * its DAC. Those are five more modules in rtl/akiko, each its own top
 * level, and until this interface existed NONE of them was compiled
 * into anything an emulator could call -- which the repo's survey was
 * reporting as "inside a bridge model" because it counted leftovers
 * rather than reading the build.
 *
 * They are separate tops because they are separate jobs with separate
 * pins; they share a clock and a register window, and that is what
 * this interface puts back together. A register access routes by
 * offset, the way the chip's own decode would:
 *
 *   $20..$27   the I/O block     akiko_io.sv
 *   $40..$47   the CD link       akiko_cd.sv
 *   anything else                akiko.sv, as before
 *
 * THE OFFSETS ARE PARAMETERS AND NOT FACTS. Akiko's register map has
 * never been published; see doc/akiko.md. What is modelled is the
 * MECHANISM -- a byte clocked down a wire, a subcode byte framed by
 * SCOR -- and the addresses are this project's guess, which is why
 * they are parameters of the RTL and repeated here.
 */

/* The blocks below are clocked and akiko.sv is not: they have serial
 * links and shift registers that run whether or not software is
 * looking. One call is one core clock. */
void amigachips_akiko_tick(AmigaChipsAkiko *a, unsigned n);

/* ---- the console's own pins (akiko_io.sv) ---- */

/* The joypad fire buttons and the keyboard's two wires, as LEVELS on
 * the pins -- the keyboard lines are open drain with the keyboard at
 * the other end, so what the host passes is what the wire reads. */
void amigachips_akiko_set_io_pins(AmigaChipsAkiko *a, int fire0_n,
                                  int fire1_n, int kb_clk, int kb_dat);
int amigachips_akiko_kb_clk_pull(const AmigaChipsAkiko *a);
int amigachips_akiko_kb_dat_pull(const AmigaChipsAkiko *a);
int amigachips_akiko_led_n(const AmigaChipsAkiko *a);
int amigachips_akiko_mute_n(const AmigaChipsAkiko *a);

/* What the chip is pulling towards Paula: bit 0 = /INT2, 1 = /INT3,
 * 2 = /INT6. All three are open drain and shared, so "pulling" is
 * again the only useful answer. */
unsigned amigachips_akiko_int_pull(const AmigaChipsAkiko *a);

/* ...and the three requests the CD side raises, which the interrupt
 * block takes as inputs because the registers that would raise them
 * are in the unpublished half of the map. */
void amigachips_akiko_set_int_req(AmigaChipsAkiko *a, unsigned mask);

/* ---- the drive's serial link (akiko_cd.sv) ---- */

/*
 * A BYTE EACH WAY, which is what the link carries: Akiko makes the
 * clock and the direction, and the drive is the other end. The host
 * calls these instead of toggling IF_CLK itself, because the clock is
 * the CHIP's and a host that generated it would be modelling the wrong
 * end of the wire.
 *
 * _send() hands a byte to the drive and returns what the drive saw on
 * IF_DATA; _recv() asks for one and returns what arrived.
 */
uint8_t amigachips_akiko_cd_send(AmigaChipsAkiko *a, uint8_t byte);
uint8_t amigachips_akiko_cd_recv(AmigaChipsAkiko *a, uint8_t from_drive);

/*
 * One subcode byte off the drive's other three wires. `scor` marks
 * the start of a block, and a byte is only latched if eight bits have
 * arrived since the last mark -- a partial group is discarded, which
 * is the whole reason SUB_SCOR is a pin and not decoration.
 */
void amigachips_akiko_cd_subcode(AmigaChipsAkiko *a, uint8_t byte,
                                 int scor);
int amigachips_akiko_cd_busy(const AmigaChipsAkiko *a);
int amigachips_akiko_cd_sub_ready(const AmigaChipsAkiko *a);

/* ---- the address decode (akiko_decode.sv) ---- */

typedef struct {
    int ramen_n;                /* chip RAM */
    int regen_n;                /* the custom chip registers */
    int romen_n;                /* the ROM */
    int bls_n;                  /* "blitter, slow down" */
    int waiting;                /* this cycle is not ours to answer */
    int overlay;                /* the ROM is still mapped at zero */
} AmigaChipsAkikoSelects;

/*
 * ONE CYCLE THROUGH THE DECODE. Only A23..A16 matter -- every
 * boundary in this map is a 64 KB page -- and the three qualifiers
 * are the ones that can take the bus away from the 68020: /BG says
 * another master has it, /DBR that Alice is using the chip bus, and
 * /PUNT that an expansion card is answering instead, which is Gayle's
 * /OVR under another name.
 */
void amigachips_akiko_decode(AmigaChipsAkiko *a, uint32_t addr, int as_n,
                             int bg_n, int dbr_n, int punt_n,
                             AmigaChipsAkikoSelects *out);

/* ---- the 32-bit chip RAM controller (akiko_mem.sv) ---- */

typedef struct {
    unsigned cas_lane_n;        /* 4 bits: CAS_UU_, _UM_, _LM_, _LL_ */
    int ras_n;
    int bwe_n;
    int bdra1;
    uint32_t cpu_dout;          /* what the 68020 is given... */
    int cpu_doe;
    uint32_t ram_dout;          /* ...and what reaches the DRAM */
    unsigned ram_doe;           /* one enable per 16-bit half */
} AmigaChipsAkikoMem;

/*
 * THE BYTE LANES OF ONE CYCLE, which is the job a CD32 has no Gary to
 * do: a 68020 says how wide a transfer is with SIZ1/SIZ0 and where it
 * starts with A1/A0, and this turns that into four CAS strobes.
 * Alice's own RAS/CAS/WE come in because she shares the bus, and the
 * two 32-bit data paths are switched here as well.
 */
void amigachips_akiko_mem(AmigaChipsAkiko *a, int as_n, int rw,
                          unsigned siz, unsigned a1a0, int ramen_n,
                          int dbr_n, int bg_n, int ras_in_n, int cas_in_n,
                          int we_in_n, int dra0, int dra1,
                          uint32_t cpu_din, uint32_t ram_din,
                          AmigaChipsAkikoMem *out);

/* ---- the audio serialiser (akiko_i2s.sv) ---- */

/*
 * ONE STEREO FRAME DOWN THE I2S WIRES, serialised bit by bit and read
 * back off DA_DATA the way the DAC reads it -- on the rising edge of
 * DA_BCLK, left channel while DA_LRCLK is low. The returned words are
 * what the DAC actually received, which is the only way to tell this
 * block works from outside it.
 *
 * `c2` is the C2 pointer: the CD's own flag for "this pair could not
 * be corrected", carried alongside the sample to DA_C2PO. It comes
 * back in `c2_out`.
 */
void amigachips_akiko_i2s_frame(AmigaChipsAkiko *a, uint16_t left,
                                uint16_t right, int c2, uint16_t *left_out,
                                uint16_t *right_out, int *c2_out);

#ifdef __cplusplus
}
#endif

#endif
