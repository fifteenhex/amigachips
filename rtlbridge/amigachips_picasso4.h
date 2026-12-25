/*
 * amigachips_picasso4.h - the Picasso IV, a Zorro III card around the
 * CL-GD5446, behind a C interface.
 *
 * rtl/picasso4/picasso4.sv with retrochips' rtl/gd5446 inside it: the
 * AutoConfig space, the board's windows and their byte lanes, the bank
 * byte, the flash, the flicker-fixer bytes, and the chip. doc/picasso4.md
 * says where each window came from and which are unverified.
 *
 * TIME IS THE HOST'S. One tick is one clock of the card with the chip's
 * pixel clock enabled: a pixel a tick, a BitBLT lane a tick, a Zorro
 * access a few ticks (the ticks it took are in _ticks()). A host that
 * wants frames at a rate runs amigachips_picasso4_run_frame() once per
 * display update; one that cannot afford the million ticks of a big mode
 * draws with amigachips_picasso4_render(), which is retrochips' C reading
 * of the same registers, and clocks the RTL for proof.
 *
 * THE ZORRO SIDE takes 68000 values: a 32-bit `val` for a size-4 access is
 * the long as the CPU has it, a size-2 is the word, a size-1 the byte;
 * `addr` is the full address (the board decodes its base itself once
 * configured). `slave` says whether the board answered (/SLAVE); a read
 * nobody answered is all ones.
 *
 * THE CONFIGURATION SPACE (FF000000h) is the backplane's to route: the
 * host calls _cfg_read/_cfg_write with the offset while it is this
 * board's turn (_set_cfgin). A host that configures boards itself (a
 * direct kernel boot, where no ROM runs expansion.library) calls
 * _configure(base) instead, which is the same as the write to 44h.
 * _autoconfig() gives the ExpansionRom bytes the board answers with, so
 * a backplane model can describe the board the same way.
 *
 * THE FLASH is optional: a 128-Kbyte image gives the card its firmware
 * (and the autoconfig ROM bit); NULL builds the model without one, and
 * the flash window then reads FFh.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#ifndef AMIGACHIPS_PICASSO4_H
#define AMIGACHIPS_PICASSO4_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AmigaChipsPicasso4 AmigaChipsPicasso4;

AmigaChipsPicasso4 *amigachips_picasso4_new(const uint8_t *flash, size_t flash_len);
void amigachips_picasso4_free(AmigaChipsPicasso4 *p);
void amigachips_picasso4_reset(AmigaChipsPicasso4 *p);

void amigachips_picasso4_run(AmigaChipsPicasso4 *p, uint64_t ticks);
uint64_t amigachips_picasso4_ticks(const AmigaChipsPicasso4 *p);

/* the board as the bus sees it */
uint32_t amigachips_picasso4_read(AmigaChipsPicasso4 *p, uint32_t addr, int size, int *slave);
void amigachips_picasso4_write(AmigaChipsPicasso4 *p, uint32_t addr, int size, uint32_t val, int *slave);

/* AutoConfig */
void amigachips_picasso4_set_cfgin(AmigaChipsPicasso4 *p, int level);
uint32_t amigachips_picasso4_cfg_read(AmigaChipsPicasso4 *p, uint32_t offset, int size);
void amigachips_picasso4_cfg_write(AmigaChipsPicasso4 *p, uint32_t offset, int size, uint32_t val);
void amigachips_picasso4_configure(AmigaChipsPicasso4 *p, uint32_t base);
int amigachips_picasso4_configured(const AmigaChipsPicasso4 *p, uint32_t *base);
int amigachips_picasso4_shutup(const AmigaChipsPicasso4 *p);
void amigachips_picasso4_autoconfig(const AmigaChipsPicasso4 *p, uint8_t *er_type, uint8_t *er_product,
                                    uint8_t *er_flags, uint16_t *er_manufacturer, uint32_t *size);

/* /INT2 as a level (1 = pulling low) */
int amigachips_picasso4_int2(AmigaChipsPicasso4 *p);

/* the chip's 4 Mbytes of display memory (the board's DRAM) and the flash */
uint8_t *amigachips_picasso4_vram(AmigaChipsPicasso4 *p, size_t *size);
uint8_t *amigachips_picasso4_flash(AmigaChipsPicasso4 *p, size_t *size);

/* the display: geometry and clock from the chip's registers */
int amigachips_picasso4_mode(AmigaChipsPicasso4 *p, int *width, int *height, int *bpp,
                             uint32_t *pixel_clock_hz, uint32_t *frame_ticks);
/* clock the RTL through the next whole frame (0 if none within max_ticks) */
int amigachips_picasso4_run_frame(AmigaChipsPicasso4 *p, uint64_t max_ticks,
                                  const uint32_t **pixels, int *w, int *h);
/* the picture from the register state, 0x00RRGGBB, width x height of _mode() */
int amigachips_picasso4_render(AmigaChipsPicasso4 *p, uint32_t *out, int max_pixels);
/* ticks run per GR31 poll while the engine is busy (default 64) */
void amigachips_picasso4_set_poll_boost(AmigaChipsPicasso4 *p, unsigned ticks);
int amigachips_picasso4_blt_busy(AmigaChipsPicasso4 *p);
unsigned amigachips_picasso4_underruns(AmigaChipsPicasso4 *p);

#ifdef __cplusplus
}
#endif
#endif
