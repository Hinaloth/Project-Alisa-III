/*
 * audio.h - the Mega Drive's sound side: the Z80 with its 8 KiB of RAM, the
 * YM2612 and the PSG, and the speakers.
 *
 * The game's own sound driver (a Z80 program kept in the cartridge) runs
 * on the emulated Z80 exactly as on the console; the 68000 side talks to it
 * by writing bytes into Z80 RAM between frames.
 */
#ifndef PS3_RUNTIME_AUDIO_H
#define PS3_RUNTIME_AUDIO_H

#include <stdbool.h>
#include <stdint.h>

#define Z80_RAM_SIZE 0x2000

/* Opens the output device (play = false: emulate silently, for tests). */
void audio_init(bool play);
void audio_shutdown(void);
/* Also writes everything played to a 16-bit stereo WAV file (for tests). */
void audio_record(const char *path);

/* The 68000's view of the Z80 ($A00000-$A01FFF) while it holds the bus. */
void    audio_z80_write(uint16_t addr, uint8_t v);
uint8_t audio_z80_read(uint16_t addr);
/* Z80 reset line: held = stopped; releasing it starts the program at 0. */
void    audio_z80_reset(bool held);

/* PC volume settings, 0-100 each. Effects and music share the chips'
 * channels; each frame a channel gets the effects volume while one of the
 * driver's sound effect tracks is using it, the music volume otherwise. */
void audio_set_volume(int master, int music, int effects);
/* Silences the output without stopping the sound hardware. */
void audio_set_muted(bool muted);

/* Runs the sound hardware for one video frame (1/60 s) and queues the
 * samples it made. Called once per frame, at vertical blank. */
void audio_run_frame(void);

#endif
