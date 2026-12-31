/*
 * sram.c - see sram.h.
 */
#include "sram.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>

static uint8_t s_sram[SRAM_SIZE];
static char    s_path[1100];
static bool    s_dirty;
static int     s_quiet;   /* frames since the last write, while dirty */

bool sram_contains(uint32_t addr)
{
    addr &= 0xFFFFFF;
    return addr >= SRAM_BASE && addr < SRAM_BASE + SRAM_SIZE;
}

uint8_t sram_read8(uint32_t addr)
{
    return s_sram[(addr & 0xFFFFFF) - SRAM_BASE];
}

void sram_write8(uint32_t addr, uint8_t v)
{
    uint8_t *p = &s_sram[(addr & 0xFFFFFF) - SRAM_BASE];
    if (*p != v) {
        *p = v;
        s_dirty = true;
        s_quiet = 0;
    }
}

void sram_load_file(const char *path)
{
    memset(s_sram, 0, sizeof(s_sram));
    s_dirty = false;
    SDL_strlcpy(s_path, path, sizeof(s_path));
    size_t size = 0;
    void *data = SDL_LoadFile(s_path, &size);
    if (data) {
        memcpy(s_sram, data, size < sizeof(s_sram) ? size : sizeof(s_sram));
        SDL_free(data);
    }
}

void sram_load(const char *rom_path)
{
    /* <rom path without extension>.srm */
    SDL_strlcpy(s_path, rom_path, sizeof(s_path) - 8);
    char *dot = SDL_strrchr(s_path, '.');
    char *slash = SDL_strrchr(s_path, '/');
    char *bslash = SDL_strrchr(s_path, '\\');
    if (bslash > slash)
        slash = bslash;
    if (dot && (!slash || dot > slash))
        *dot = '\0';
    SDL_strlcat(s_path, ".srm", sizeof(s_path));
    char path[sizeof(s_path)];
    SDL_strlcpy(path, s_path, sizeof(path));
    sram_load_file(path);
}

/* Once a second has passed with no more writes, the game is done saving:
 * write the file then, so a save survives the program being closed
 * abruptly. */
void sram_frame(void)
{
    if (s_dirty && ++s_quiet >= 60)
        sram_flush();
}

void sram_flush(void)
{
    if (!s_dirty || !s_path[0])
        return;
    if (SDL_SaveFile(s_path, s_sram, sizeof(s_sram)))
        s_dirty = false;
    else
        fprintf(stderr, "Could not write save file %s: %s\n", s_path, SDL_GetError());
}
