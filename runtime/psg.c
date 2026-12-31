/*
 * psg.c - the PSG (see psg.h).
 *
 * Each channel counts down at clock / 16; a tone channel flips its output
 * when its counter runs out, the noise channel shifts a 16-bit register
 * (white noise taps bits 0 and 3). Volumes fall 2 dB a step; 15 is off.
 */
#include "psg.h"

#include <math.h>
#include <stdbool.h>
#include <string.h>

static struct {
    uint16_t tone[3];
    uint8_t vol[4];
    uint8_t noise;
    int latch;            /* register selected by the last latch byte */
    int count[4];
    int out[4];           /* +1 / -1 */
    uint16_t lfsr;
    int sub;              /* clocks towards the next /16 tick */
} g;

static int32_t g_vol[16];
static int     g_gain[4] = { 256, 256, 256, 256 };   /* not reset: a PC setting */

void psg_set_gain(int channel, int gain)
{
    if (channel >= 0 && channel < 4)
        g_gain[channel] = gain;
}
static bool g_tables;

void psg_reset(void)
{
    if (!g_tables) {
        for (int i = 0; i < 15; i++)
            g_vol[i] = (int32_t)lrint(2048.0 * pow(10.0, -0.1 * i));   /* 2 dB a step */
        g_vol[15] = 0;
        g_tables = true;
    }
    memset(&g, 0, sizeof g);
    for (int i = 0; i < 4; i++) {
        g.vol[i] = 15;
        g.out[i] = 1;
    }
    g.lfsr = 0x8000;
}

void psg_write(uint8_t v)
{
    if (v & 0x80) {
        g.latch = (v >> 4) & 7;
        int ch = g.latch >> 1;
        if (g.latch & 1) {
            g.vol[ch] = v & 15;
        } else if (ch < 3) {
            g.tone[ch] = (uint16_t)((g.tone[ch] & 0x3F0) | (v & 15));
        } else {
            g.noise = v & 7;
            g.lfsr = 0x8000;
        }
        return;
    }
    int ch = g.latch >> 1;
    if (g.latch & 1)
        g.vol[ch] = v & 15;
    else if (ch < 3)
        g.tone[ch] = (uint16_t)((g.tone[ch] & 15) | ((v & 0x3F) << 4));
    else {
        g.noise = v & 7;
        g.lfsr = 0x8000;
    }
}

static int noise_period(void)
{
    switch (g.noise & 3) {
    case 0: return 0x10;
    case 1: return 0x20;
    case 2: return 0x40;
    default: return g.tone[2] ? g.tone[2] : 1;
    }
}

static void tick(void)
{
    for (int c = 0; c < 3; c++) {
        if (--g.count[c] <= 0) {
            g.count[c] = g.tone[c] ? g.tone[c] : 1;
            g.out[c] = g.tone[c] > 1 ? -g.out[c] : 1;   /* periods 0 and 1 hold the output high */
        }
    }
    if (--g.count[3] <= 0) {
        g.count[3] = noise_period();
        g.out[3] = -g.out[3];
        if (g.out[3] > 0) {   /* the shift register moves on each rising edge */
            int fb = (g.noise & 4) ? ((g.lfsr & 1) ^ ((g.lfsr >> 3) & 1)) : (g.lfsr & 1);
            g.lfsr = (uint16_t)((g.lfsr >> 1) | (fb << 15));
        }
    }
}

static int32_t mix_now(void)
{
    int32_t mix = 0;
    for (int c = 0; c < 3; c++)
        mix += g.out[c] * g_vol[g.vol[c]] * g_gain[c] / 256;
    mix += ((g.lfsr & 1) ? 1 : -1) * g_vol[g.vol[3]] * g_gain[3] / 256;
    return mix;
}

/* The output averaged over the sample's ticks: a high tone flips several
 * times per sample, and taking only its last value would fold it into
 * false, wavering lower tones. */
int32_t psg_run(int clocks)
{
    g.sub += clocks;
    int32_t sum = 0;
    int n = 0;
    while (g.sub >= 16) {
        g.sub -= 16;
        tick();
        sum += mix_now();
        n++;
    }
    return n ? sum / n : mix_now();
}
