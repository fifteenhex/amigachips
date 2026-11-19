/*
 * amigachips_paulaaudio.h - Paula's four audio channels, behind a C
 * interface.
 *
 * rtl/paula8364/paula_audio.sv: four state machines, their period and
 * volume counters, the modulation paths, the DMA requests and the mix.
 *
 * TIME HERE IS THE COLOUR CLOCK and there is no way round it: a
 * channel's period is counted in colour clocks, down to 124 of them,
 * and the output changes whenever one expires. So a host that wants
 * sound runs the model at 3.5 MHz and samples `left` and `right` at
 * whatever rate its own audio wants. What it costs is measured in
 * test_paulaaudio.c rather than guessed at -- and it costs NOTHING
 * when every channel is off, which is the state a machine is in
 * except when it is making a noise.
 *
 * WHAT A HOST HAS TO GET RIGHT:
 *
 *   * AGNUS FETCHES, PAULA PLAYS. There is no memory port on this
 *     block: when a channel wants a word it raises its DMA request,
 *     and the word arrives as a write to AUDxDAT, which is exactly
 *     what Agnus does for it. The pointers live outside.
 *   * THE REQUEST IS A PULSE THAT ONLY EXISTS WHILE CCK IS HIGH, so a
 *     host that looks at it between colour clocks sees nothing. This
 *     interface latches them for you.
 *   * AND A SERVICED REQUEST IS CLEARED BY STRHOR, the horizontal
 *     strobe, which arrives every scanline on a real machine whatever
 *     else is happening. A host that never issues one has requests
 *     pile up.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#ifndef AMIGACHIPS_PAULAAUDIO_H
#define AMIGACHIPS_PAULAAUDIO_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AmigaChipsPaulaAudio AmigaChipsPaulaAudio;

typedef struct {
    /*
     * A channel wants its next word. `special` is the chip's
     * dma_special for that channel: the word that follows is the
     * first of the loop, which is where a host reloads the pointer
     * from AUDxLC. The host answers by writing AUDxDAT.
     */
    void (*dma_fetch)(void *opaque, int ch, int special);
    void *opaque;
} AmigaChipsPaulaAudioOps;

AmigaChipsPaulaAudio *amigachips_paulaaudio_new(
    const AmigaChipsPaulaAudioOps *ops);
void amigachips_paulaaudio_free(AmigaChipsPaulaAudio *a);
void amigachips_paulaaudio_reset(AmigaChipsPaulaAudio *a);

/* $0A0..$0DE: AUDxLCH/L are the host's, the rest are the chip's. */
void amigachips_paulaaudio_write(AmigaChipsPaulaAudio *a, unsigned addr,
                                 uint16_t val);

/* DMACON's four audio bits, ADKCON's modulation byte, and the four
 * AUDx interrupts as the interrupt controller holds them. */
void amigachips_paulaaudio_set_dma(AmigaChipsPaulaAudio *a, unsigned mask);
void amigachips_paulaaudio_set_adkcon(AmigaChipsPaulaAudio *a, uint8_t mod);
void amigachips_paulaaudio_set_int_pending(AmigaChipsPaulaAudio *a,
                                           unsigned mask);

/* Run for `ccks` colour clocks, calling back for every DMA request.
 * Returns the colour clocks actually used -- zero when nothing is
 * playing, so a host may call it as often as it likes. */
unsigned amigachips_paulaaudio_run(AmigaChipsPaulaAudio *a, unsigned ccks);

/* Is anything playing? */
int amigachips_paulaaudio_busy(const AmigaChipsPaulaAudio *a);

/* The mix, as the chip's two output pins have it. */
int16_t amigachips_paulaaudio_left(const AmigaChipsPaulaAudio *a);
int16_t amigachips_paulaaudio_right(const AmigaChipsPaulaAudio *a);

/* The four AUDx interrupt requests, latched since the last call. */
unsigned amigachips_paulaaudio_take_int(AmigaChipsPaulaAudio *a);

#ifdef __cplusplus
}
#endif

#endif
