/*
 * sram.c - see sram.h.
 */
#include "sram.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>

#define PATH_SIZE 1100
#define SLOT_SIZE 0x1000u
#define SLOTS        16
#define ERAS_BYTES   SRAM_ERAS_BYTES
#define ROSTER_ROOM  SRAM_ROSTER_BYTES
/* All in one file: 14 slots, then their eras, then their benches. */
#define ONE_SLOTS    14u
#define ONE_SIZE     (ONE_SLOTS * SLOT_SIZE)
#define ONE_ERAS     (ONE_SLOTS * ERAS_BYTES)
#define ONE_EXTRA    (ONE_ERAS + ONE_SLOTS * ROSTER_ROOM)

/* One image, and where to write it back. */
typedef struct SaveRam {
    uint8_t data[SRAM_SIZE];
    char    path[PATH_SIZE];               /* all in one file (--save) */
    char    game_path[SRAM_GAMES][PATH_SIZE];   /* each game's file, "" = none */
    bool    changed[SRAM_GAMES];
    bool    dirty;
    int     quiet;   /* frames since the last write, while dirty */
} SaveRam;

static char s_folder[PATH_SIZE];   /* "" = all in one file */
static SramDescribe s_describe;

int sram_main_slot(int game)   { return game < 2 ? game : game * 2; }
int sram_backup_slot(int game) { return game < 2 ? game + 2 : game * 2 + 1; }
static int game_of_slot(int slot) { return slot < 4 ? slot & 1 : slot / 2; }

static SaveRam  s_files[SRAM_FILES];
static SaveRam *s_cur = &s_files[SRAM_NORMAL];

bool sram_contains(uint32_t addr)
{
    addr &= 0xFFFFFF;
    return addr >= SRAM_BASE && addr < SRAM_BASE + SRAM_SIZE;
}

uint8_t sram_read8(uint32_t addr)
{
    return s_cur->data[(addr & 0xFFFFFF) - SRAM_BASE];
}

void sram_write8(uint32_t addr, uint8_t v)
{
    uint8_t *p = &s_cur->data[(addr & 0xFFFFFF) - SRAM_BASE];
    if (*p != v) {
        *p = v;
        s_cur->changed[game_of_slot((int)((p - s_cur->data) / SLOT_SIZE))] = true;
        s_cur->dirty = true;
        s_cur->quiet = 0;
    }
}

static uint8_t s_eras[SLOTS][ERAS_BYTES], s_roster[SLOTS][ROSTER_ROOM];

uint8_t *sram_eras(int slot)   { return s_eras[slot]; }
uint8_t *sram_roster(int slot) { return s_roster[slot]; }
const char *sram_folder(void)  { return s_folder; }

static void clear_extra(void)
{
    memset(s_eras, 0, sizeof s_eras);
    memset(s_roster, 0, sizeof s_roster);
}

void sram_extra_changed(int slot)
{
    s_files[SRAM_RANDOMIZER].changed[game_of_slot(slot)] = true;
    s_files[SRAM_RANDOMIZER].dirty = true;
    s_files[SRAM_RANDOMIZER].quiet = 0;
}

void sram_select(SramFile file)
{
    s_cur = &s_files[file];
}

#define SRAM_RANDOMIZER_NAME " - Randomizer Generations.srm"

static void load_one(SaveRam *f)
{
    memset(f->data, 0, sizeof(f->data));
    f->dirty = false;
    size_t size = 0;
    void *data = SDL_LoadFile(f->path, &size);
    if (f == &s_files[SRAM_RANDOMIZER]) {
        clear_extra();
        /* none yet: the file of an earlier build, if any */
        static const char *const k_older[] = { " - Randomizer People.srm", " - Randomizer Checks.srm",
                                              " - Randomizer Words.srm", " - Randomizer Weapons.srm",
                                              " - Randomizer Party.srm", " - Randomizer Keys.srm",
                                              " - Randomizer Eras.srm", " - Randomizer.srm" };
        char old[sizeof f->path];
        SDL_strlcpy(old, f->path, sizeof old);
        char *end = SDL_strstr(old, SRAM_RANDOMIZER_NAME);
        for (int i = 0; i < (int)(sizeof k_older / sizeof k_older[0]) && !data && end; i++) {
            SDL_strlcpy(end, k_older[i], sizeof old - (size_t)(end - old));
            data = SDL_LoadFile(old, &size);
        }
        if (data && size > ONE_SIZE) {   /* the earlier files are shorter */
            static uint8_t extra[ONE_EXTRA];
            size_t more = size - ONE_SIZE;
            memset(extra, 0, sizeof extra);
            memcpy(extra, (uint8_t *)data + ONE_SIZE, more < sizeof extra ? more : sizeof extra);
            memcpy(s_eras, extra, ONE_ERAS);
            memcpy(s_roster, extra + ONE_ERAS, sizeof extra - ONE_ERAS);
        }
    }
    if (data) {
        memcpy(f->data, data, size < ONE_SIZE ? size : ONE_SIZE);
        SDL_free(data);
    }
}

/* Cuts the extension off a path. */
static void cut_extension(char *path)
{
    char *dot = SDL_strrchr(path, '.');
    char *slash = SDL_strrchr(path, '/');
    char *bslash = SDL_strrchr(path, '\\');
    if (bslash > slash)
        slash = bslash;
    if (dot && (!slash || dot > slash))
        *dot = '\0';
}

void sram_load_file(const char *path)
{
    char *normal = s_files[SRAM_NORMAL].path, *rando = s_files[SRAM_RANDOMIZER].path;
    const size_t n = sizeof(s_files[0].path);
    SDL_strlcpy(normal, path, n);
    /* <the same name> - Randomizer Generations.srm */
    SDL_strlcpy(rando, path, n - 32);
    cut_extension(rando);
    SDL_strlcat(rando, SRAM_RANDOMIZER_NAME, n);
    for (int i = 0; i < SRAM_FILES; i++)
        load_one(&s_files[i]);
}

/* ---- a file for each game ------------------------------------------------ */

static const char *const k_prefix[SRAM_FILES] = { "File ", "Randomizer " };
static const char *const k_auto[SRAM_FILES] = { "Auto-save", "Randomizer auto-save" };

/* A game's parts in its file: the slot and its backup where an emulator has
 * its first file and that one's backup, then (Randomizer) the eras and the
 * bench and bank of both. */
#define GAME_SIZE (4u * SLOT_SIZE)
#define GAME_SIZE_RANDOMIZER (GAME_SIZE + 2u * (ERAS_BYTES + ROSTER_ROOM))

static uint32_t copy_game(SaveRam *f, int game, uint8_t *file, bool to_file)
{
    const int slots[2] = { sram_main_slot(game), sram_backup_slot(game) };
    uint8_t *at = file + GAME_SIZE;
    for (int i = 0; i < 2; i++) {
        struct { uint8_t *image, *file; size_t n; } part[3] = {
            { f->data + (uint32_t)slots[i] * SLOT_SIZE, file + (uint32_t)i * 2 * SLOT_SIZE, SLOT_SIZE },
            { s_eras[slots[i]], at, ERAS_BYTES },
            { s_roster[slots[i]], at + ERAS_BYTES, ROSTER_ROOM },
        };
        for (int k = 0; k < (f == &s_files[SRAM_RANDOMIZER] ? 3 : 1); k++)
            memcpy(to_file ? part[k].file : part[k].image, to_file ? part[k].image : part[k].file, part[k].n);
        at += ERAS_BYTES + ROSTER_ROOM;
    }
    return f == &s_files[SRAM_RANDOMIZER] ? GAME_SIZE_RANDOMIZER : GAME_SIZE;
}

/* Is a saved game there (bytes $01-$0F of a slot, on odd addresses)? */
static bool slot_used(const uint8_t *slot)
{
    static const char k_mark[] = "PHANTASY STAR3";
    if (slot[3] != 0)
        return false;
    for (int i = 0; i < 14; i++)
        if (slot[5 + i * 2] != (uint8_t)k_mark[i])
            return false;
    return true;
}
static bool game_used(const SaveRam *f, int game)
{
    return slot_used(f->data + (uint32_t)sram_main_slot(game) * SLOT_SIZE);
}

/* Which game a file is, from the start of its name: 0-7, or -1. */
static int game_of_name(const char *name, int k)
{
    const char *prefix = k_prefix[k];
    if (SDL_strncasecmp(name, k_auto[k], strlen(k_auto[k])) == 0)
        return SRAM_AUTO;
    size_t n = strlen(prefix);
    if (SDL_strncasecmp(name, prefix, n) != 0 || name[n] < '1' || name[n] >= '1' + SRAM_AUTO ||
        (name[n + 1] >= '0' && name[n + 1] <= '9'))
        return -1;
    return name[n] - '1';
}

static void load_folder(void)
{
    SDL_Time newest[SRAM_FILES][SRAM_GAMES] = { { 0 } };
    int count = 0;
    char **names = SDL_GlobDirectory(s_folder, "*.srm", SDL_GLOB_CASEINSENSITIVE, &count);
    for (int i = 0; names && i < count; i++)
        for (int k = 0; k < SRAM_FILES; k++) {
            SaveRam *f = &s_files[k];
            int game = game_of_name(names[i], k);
            char path[PATH_SIZE];
            SDL_PathInfo info;
            SDL_snprintf(path, sizeof path, "%s/%s", s_folder, names[i]);
            /* two for the same game: the newest */
            if (game < 0 || !SDL_GetPathInfo(path, &info) ||
                (f->game_path[game][0] && info.modify_time <= newest[k][game]))
                continue;
            static uint8_t whole[GAME_SIZE_RANDOMIZER];
            size_t size = 0;
            void *data = SDL_LoadFile(path, &size);
            memset(whole, 0, sizeof whole);
            if (data)
                memcpy(whole, data, size < sizeof whole ? size : sizeof whole);
            SDL_free(data);
            if (!slot_used(whole)) {
                fprintf(stderr, "No saved game in %s\n", path);
                continue;
            }
            copy_game(f, game, whole, false);
            SDL_strlcpy(f->game_path[game], path, PATH_SIZE);
            newest[k][game] = info.modify_time;
        }
    SDL_free(names);
}

void sram_load_folder(const char *dir, const char *rom_path, SramDescribe describe)
{
    s_describe = describe;
    SDL_PathInfo info;
    if (SDL_GetPathInfo(dir, &info)) {
        for (int k = 0; k < SRAM_FILES; k++)
            memset(&s_files[k], 0, sizeof s_files[k]);
        clear_extra();
        SDL_strlcpy(s_folder, dir, sizeof s_folder);
        load_folder();
        return;
    }
    /* <rom path without extension>.srm */
    char path[PATH_SIZE];
    SDL_strlcpy(path, rom_path, sizeof(path) - 8);
    cut_extension(path);
    SDL_strlcat(path, ".srm", sizeof(path));
    sram_load_file(path);
    SDL_strlcpy(s_folder, dir, sizeof s_folder);
    for (int k = 0; k < SRAM_FILES; k++)
        for (int g = 0; g < SRAM_GAMES; g++)
            if (game_used(&s_files[k], g))
                s_files[k].changed[g] = s_files[k].dirty = true;
    sram_flush();
}

void sram_set_aside(int game)
{
    char *path = s_cur->game_path[game];
    if (path[0]) {
        char aside[PATH_SIZE + 16];
        SDL_snprintf(aside, sizeof aside, "%s.damaged", path);
        if (SDL_RenamePath(path, aside))
            fprintf(stderr, "Damaged save kept as %s\n", aside);
        path[0] = '\0';   /* never removed, even if it couldn't be renamed */
    }
    sram_write8(SRAM_BASE + (uint32_t)sram_main_slot(game) * SLOT_SIZE + 5, 0);
}

static bool flush_game(SaveRam *f, int game)
{
    char *old = f->game_path[game];
    if (!game_used(f, game)) {   /* erased */
        if (old[0] && !SDL_RemovePath(old))
            return false;
        old[0] = '\0';
        return true;
    }
    char name[64] = "", path[PATH_SIZE], tmp[PATH_SIZE + 8];
    SaveRam *cur = s_cur;
    s_cur = f;
    if (s_describe)
        s_describe(game, name, sizeof name);
    s_cur = cur;
    for (char *c = name; *c; c++)   /* not allowed in file names */
        if ((uint8_t)*c < 0x20 || strchr("<>:\"/\\|?*", *c))
            *c = '_';
    char number[32];
    SDL_snprintf(number, sizeof number, "%s%d", k_prefix[f - s_files], game + 1);
    SDL_snprintf(path, sizeof path, "%s/%s%s%s.srm", s_folder, game == SRAM_AUTO ? k_auto[f - s_files] : number,
                 name[0] ? " - " : "", name);
    static uint8_t whole[GAME_SIZE_RANDOMIZER];
    memset(whole, 0, sizeof whole);
    uint32_t size = copy_game(f, game, whole, true);
    /* written whole under another name first, so a crash can't spoil the old one */
    SDL_snprintf(tmp, sizeof tmp, "%s.new", path);
    if (!SDL_CreateDirectory(s_folder) || !SDL_SaveFile(tmp, whole, size) || !SDL_RenamePath(tmp, path))
        return false;
    if (old[0] && strcmp(old, path) != 0)
        SDL_RemovePath(old);
    SDL_strlcpy(old, path, PATH_SIZE);
    return true;
}

static void flush_one(SaveRam *f)
{
    if (f->dirty && s_folder[0]) {
        f->dirty = false;
        for (int g = 0; g < SRAM_GAMES; g++) {
            if (!f->changed[g])
                continue;
            if (flush_game(f, g)) {
                f->changed[g] = false;
            } else {
                fprintf(stderr, "Could not write saved game %d in %s: %s\n", g + 1, s_folder, SDL_GetError());
                f->dirty = true;   /* tried again in a second */
                f->quiet = 0;
            }
        }
        return;
    }
    if (!f->dirty || !f->path[0])
        return;
    bool ok;
    if (f == &s_files[SRAM_RANDOMIZER]) {
        static uint8_t whole[ONE_SIZE + ONE_EXTRA];
        memcpy(whole, f->data, ONE_SIZE);
        memcpy(whole + ONE_SIZE, s_eras, ONE_ERAS);
        memcpy(whole + ONE_SIZE + ONE_ERAS, s_roster, ONE_EXTRA - ONE_ERAS);
        ok = SDL_SaveFile(f->path, whole, sizeof whole);
    } else {
        ok = SDL_SaveFile(f->path, f->data, ONE_SIZE);
    }
    if (ok)
        f->dirty = false;
    else
        fprintf(stderr, "Could not write save file %s: %s\n", f->path, SDL_GetError());
}

/* Once a second has passed with no more writes, the game is done saving:
 * write the file then, so a save survives the program being closed
 * abruptly. */
void sram_frame(void)
{
    for (int i = 0; i < SRAM_FILES; i++)
        if (s_files[i].dirty && ++s_files[i].quiet >= 60)
            flush_one(&s_files[i]);
}

void sram_flush(void)
{
    for (int i = 0; i < SRAM_FILES; i++)
        flush_one(&s_files[i]);
}
