/*
 * ym2612.h - the Mega Drive's FM sound chip (YM2612 / OPN2).
 *
 * Six 4-operator FM channels (the sixth can play 8-bit samples instead),
 * the LFO and the two timers the sound driver keeps time with. It makes
 * one stereo sample per call at the chip's own rate (clock / 144, about
 * 53.3 kHz on an NTSC console). SSG-EG and the CSM mode are not emulated.
 */
#ifndef PS3_RUNTIME_YM2612_H
#define PS3_RUNTIME_YM2612_H

#include <stdint.h>

#define YM2612_CLOCK 7670453   /* NTSC master clock / 7 */
#define YM2612_RATE  (YM2612_CLOCK / 144)

void    ym2612_reset(void);
/* port 0/2: register address (part I / II), 1/3: data */
void    ym2612_write(int port, uint8_t v);
uint8_t ym2612_read_status(void);
/* Volume of each channel (0-6), 256 = as made. For the PC volume
 * settings: music and sound effects share the chip's channels. */
void    ym2612_set_gain(int channel, int gain);
/* One output sample per channel side, roughly +-8192 per playing channel. */
void    ym2612_sample(int32_t *left, int32_t *right);

#endif
