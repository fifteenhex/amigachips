/*
 * test_paulaaudio.c - does the audio LIBRARY work, and what does it cost?
 *
 * The chip is checked in tb/tb_paula_audio.cpp. This is the host's
 * view, and the host's part is the one Agnus plays: when a channel
 * wants a word it raises a DMA request and the word arrives as a
 * write to AUDxDAT. There is no memory port on this block, because
 * there is none on the real one either.
 *
 * AND IT PRINTS WHAT A SECOND OF SOUND COSTS, because "that would be
 * too slow" is a claim and this is the measurement. A second is
 * 3,546,895 colour clocks -- and nothing at all when every channel is
 * off, which is the state a machine is in except when it is making a
 * noise.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 amigachips contributors
 */
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "amigachips_paulaaudio.h"

#define AUD0        0x0a0
#define AUD_STRIDE  0x010
#define R_LEN       0x004
#define R_PER       0x006
#define R_VOL       0x008
#define R_DAT       0x00a

#define CCK_HZ      3546895

static int fails;

static void ck(const char *w, int ok)
{
    printf(ok ? "  ok   %s\n" : "  FAIL %s\n", w);
    if (!ok) {
        fails++;
    }
}

static unsigned fetches;
static AmigaChipsPaulaAudio *audio;

/* Agnus's part: hand over the next word of the sample. */
static void dma_fetch(void *o, int ch, int special)
{
    fetches++;
    /* a square wave, two bytes a word */
    amigachips_paulaaudio_write(audio, AUD0 + ch * AUD_STRIDE + R_DAT,
                                (fetches & 1) ? 0x4040 : 0xc0c0);
}

static void wr(int ch, unsigned reg, uint16_t v)
{
    amigachips_paulaaudio_write(audio, AUD0 + ch * AUD_STRIDE + reg, v);
}

int main(void)
{
    AmigaChipsPaulaAudioOps ops = { dma_fetch, NULL };
    struct timespec t0, t1;
    double ms;
    unsigned used, i;
    int moved;

    audio = amigachips_paulaaudio_new(&ops);

    printf("paula's audio: four channels and a colour clock\n");

    printf("\nsilence costs nothing\n");
    ck("an idle chip consumes no clocks at all",
       amigachips_paulaaudio_run(audio, 1000000) == 0);
    ck("and says it is idle", !amigachips_paulaaudio_busy(audio));

    printf("\na channel playing from memory, fed the way Agnus feeds it\n");
    fetches = 0;
    wr(0, R_VOL, 64);
    wr(0, R_PER, 200);
    wr(0, R_LEN, 4);
    amigachips_paulaaudio_set_dma(audio, 1);
    used = amigachips_paulaaudio_run(audio, 20000);
    ck("the clocks were spent", used == 20000);
    ck("and the channel asked for words", fetches > 0);
    moved = 0;
    for (i = 0; i < 4000; i++) {
        int16_t before = amigachips_paulaaudio_left(audio);

        amigachips_paulaaudio_run(audio, 100);
        if (amigachips_paulaaudio_left(audio) != before) {
            moved = 1;
            break;
        }
    }
    ck("and the output moved, which is a sound", moved);

    printf("\nthe interrupt is the channel asking for the next buffer\n");
    ck("AUD0 fired", (amigachips_paulaaudio_take_int(audio) & 1) != 0);

    printf("\nturning the DMA off stops it\n");
    amigachips_paulaaudio_set_dma(audio, 0);
    amigachips_paulaaudio_reset(audio);
    ck("and then it is idle again", !amigachips_paulaaudio_busy(audio));

    printf("\nwhat a second of four-channel sound costs\n");
    fetches = 0;
    for (i = 0; i < 4; i++) {
        wr(i, R_VOL, 64);
        wr(i, R_PER, 124 + i);          /* the fastest a channel goes */
        wr(i, R_LEN, 16);
    }
    amigachips_paulaaudio_set_dma(audio, 0xf);
    clock_gettime(CLOCK_MONOTONIC, &t0);
    amigachips_paulaaudio_run(audio, CCK_HZ);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    ms = (t1.tv_sec - t0.tv_sec) * 1000.0 +
         (t1.tv_nsec - t0.tv_nsec) / 1e6;
    printf("       %d colour clocks, %u fetches, %.0f ms -- %.0f%% of a "
           "core while sound is playing\n", CCK_HZ, fetches, ms,
           ms / 1000.0 * 100.0);
    ck("a second of sound takes less than four seconds to make",
       ms < 4000.0);

    amigachips_paulaaudio_free(audio);
    printf("\n%s: %d failure(s)\n", fails ? "FAILED" : "passed", fails);
    return fails ? 1 : 0;
}
