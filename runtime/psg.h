/*
 * psg.h - the Mega Drive's SN76489-style PSG: three square-wave channels and
 * a noise channel, written one byte at a time.
 */
#ifndef PS3_RUNTIME_PSG_H
#define PS3_RUNTIME_PSG_H

#include <stdint.h>

#define PSG_CLOCK 3579545   /* NTSC master clock / 15 */

void    psg_reset(void);
void    psg_write(uint8_t v);
/* Volume of each channel (0-2 tone, 3 noise), 256 = as made. */
void    psg_set_gain(int channel, int gain);
/* Advances the chip by `clocks` PSG clocks and returns the mixed level. */
int32_t psg_run(int clocks);

#endif
