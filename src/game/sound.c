/*
 * sound.c - the 68000's side of the sound driver (disasm: SetupSoundDriver,
 * ClearZ80RAM, ResumeOrStopMusic, UpdateSoundQueue, loc_147EE, UpdateSFX,
 * GetSelectionSound).
 *
 * The driver itself is a Z80 program kept in the cartridge: SetupSoundDriver
 * copies it (and the sound effect pointers) from the ROM into Z80 RAM and
 * starts the Z80. After that the game only drops bytes into the driver's
 * mailbox in Z80 RAM:
 *   $1C0A  music or sound effect to start      $1C0B  the menu "select" sound
 *   $1C0C  another sound effect slot            $1C10  pause ($80 plays on)
 */
#include <stddef.h>
#include "game.h"

#include "audio.h"

#define ROM_SOUND_DRIVER     0x0757B8u   /* the Z80 program */
#define SOUND_DRIVER_SIZE    0x0FCC
#define ROM_SFX_POINTERS     0x076783u   /* copied to Z80 $1000 */
#define SFX_POINTERS_SIZE    0x099B
#define Z80_SFX_POINTERS     0x1000

#define Z80_MAILBOX          0x1C09      /* + 1: music / SFX, + 2: select, + 3: SFX */
#define Z80_PAUSE            0x1C10
#define SOUND_SELECT         0xB0
#define SOUND_FADE_OUT       0xE0
#define MUSIC_FIELD          0x8F
#define MUSIC_LEADER_DEAD    0x92
#define RAM_SCENE_MUSIC      0xFFFFD027u   /* subtracted from the field music */

void SetupSoundDriver(void)
{
    ram_w8(RAM_SOUND_QUEUE, 0);
    audio_z80_reset(true);
    for (uint16_t a = 0; a < Z80_RAM_SIZE; a++)   /* ClearZ80RAM */
        audio_z80_write(a, 0);
    for (uint16_t i = 0; i < SOUND_DRIVER_SIZE; i++)
        audio_z80_write(i, bus_read8(ROM_SOUND_DRIVER + i));
    for (uint16_t i = 0; i < SFX_POINTERS_SIZE; i++)
        audio_z80_write((uint16_t)(Z80_SFX_POINTERS + i), bus_read8(ROM_SFX_POINTERS + i));
    static const struct { uint16_t addr; uint8_t v; } k_config[] = {
        { 0x1C00, 0x07 }, { 0x1C01, 0x00 },   /* ROM bank of the music data */
        { 0x1C02, 0x00 }, { 0x1C03, 0x80 },
        { 0x1C04, 0xB4 }, { 0x1C05, 0x00 },   /* timer A */
        { 0x1C06, 0xCB },                     /* timer B */
        { 0x1C07, 0x80 },
        { 0x1C09, 0x80 }, { 0x1C0A, 0x00 }, { 0x1C0B, 0x00 }, { 0x1C0C, 0x00 },
        { 0x1C10, 0x80 },
    };
    for (size_t i = 0; i < sizeof k_config / sizeof k_config[0]; i++)
        audio_z80_write(k_config[i].addr, k_config[i].v);
    audio_z80_reset(false);
}

/* ResumeOrStopMusic: $1C10. */
void ResumeOrStopMusic(uint8_t command)
{
    audio_z80_write(Z80_PAUSE, command);
}

/* loc_147EE: starts a piece of music (or a sound) at once. $8F, the field
 * music, depends on the scene, and becomes the fallen-leader theme while
 * the party's leader is dead. */
void PlayMusicNow(uint8_t id)
{
    if (id == MUSIC_FIELD) {
        id = (uint8_t)(id - ram_u8(RAM_SCENE_MUSIC));
        if (ram_btst(RAM_CHAR_STATS + 1, 7))
            id = MUSIC_LEADER_DEAD;
    }
    audio_z80_write(Z80_MAILBOX + 1, id);
}

/* UpdateSoundQueue: the same, unless it is already the current request. */
void UpdateSoundQueue(uint8_t id)
{
    if (ram_u8(RAM_SOUND_QUEUE) == id)
        return;
    ram_w8(RAM_SOUND_QUEUE, id);
    PlayMusicNow(id);
}

/* loc_147E0: fade the music out. */
void FadeOutMusic(void)
{
    UpdateSoundQueue(SOUND_FADE_OUT);
}

/* UpdateSFX: a sound effect, through the same mailbox byte as music. */
void UpdateSFX(uint8_t id)
{
    audio_z80_write(Z80_MAILBOX + 1, id);
}

/* GetSelectionSound: the menu confirm sound, in its own slot. */
void PlaySelectionSound(void)
{
    audio_z80_write(Z80_MAILBOX + 2, SOUND_SELECT);
}

/* loc_14836: a sound effect in the third slot, so it can play over one
 * started through UpdateSFX (the treasure chest opening). */
void UpdateSFX2(uint8_t id)
{
    audio_z80_write(Z80_MAILBOX + 3, id);
}
