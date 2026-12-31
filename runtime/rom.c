/*
 * rom.c - finds the ROM in ./rom/, undoes .smd interleaving and identifies
 * the release from its header (see "Header:" in disasm/ps3.asm).
 */
#include "rom.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const Rom *g_rom = NULL;

#define HEADER_SYSTEM   0x100   /* "SEGA MEGA DRIVE " */
#define HEADER_SERIAL   0x180   /* "GM 1303-01    "   */
#define HEADER_CHECKSUM 0x18E
#define HEADER_ROM_END  0x1A4
#define HEADER_END      0x200

#define USA_EU_CRC32    0xC6B42B0Fu

static const struct { const char *serial; RomRevision rev; } k_serials[] = {
    { "GM 5503-00",     ROM_REV_JAPAN  },
    { "GM 1303-01",     ROM_REV_USA_EU },
    { "GM MK-1303 -00", ROM_REV_BRAZIL },
};

static const char *const k_extensions[] = { ".bin", ".md", ".gen", ".smd" };

const char *rom_revision_name(RomRevision rev)
{
    switch (rev) {
    case ROM_REV_JAPAN:  return "Japan (Toki no Keishousha)";
    case ROM_REV_USA_EU: return "USA/Europe (Generations of Doom)";
    case ROM_REV_BRAZIL: return "Brazil (Tectoy)";
    default:             return "unknown";
    }
}

uint8_t rom_u8(const Rom *rom, uint32_t addr)
{
    return addr < rom->size ? rom->data[addr] : 0;
}

uint16_t rom_u16(const Rom *rom, uint32_t addr)
{
    return (uint16_t)((rom_u8(rom, addr) << 8) | rom_u8(rom, addr + 1));
}

uint32_t rom_u32(const Rom *rom, uint32_t addr)
{
    return ((uint32_t)rom_u16(rom, addr) << 16) | rom_u16(rom, addr + 2);
}

static uint32_t crc32_of(const uint8_t *p, size_t n)
{
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) {
        crc ^= p[i];
        for (int b = 0; b < 8; b++)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

static bool has_sega_header(const uint8_t *p, size_t n)
{
    return n > HEADER_END && memcmp(p + HEADER_SYSTEM, "SEGA", 4) == 0;
}

/* .smd: 512-byte copier header, then 16 KiB blocks whose first half holds the
 * odd bytes and second half the even bytes. */
static uint8_t *deinterleave_smd(const uint8_t *src, size_t src_size, size_t *out_size)
{
    size_t body = src_size - 512;
    uint8_t *dst = malloc(body);
    if (!dst)
        return NULL;
    for (size_t block = 0; block < body; block += 16384) {
        const uint8_t *in = src + 512 + block;
        uint8_t *out = dst + block;
        for (size_t i = 0; i < 8192; i++) {
            out[i * 2 + 1] = in[i];
            out[i * 2 + 0] = in[8192 + i];
        }
    }
    *out_size = body;
    return dst;
}

static uint16_t compute_checksum(const Rom *rom)
{
    /* Same algorithm as the game's boot check: sum of words from $200 to
     * the end address stored in the header. */
    uint32_t end = rom_u32(rom, HEADER_ROM_END) + 1;
    if (end > rom->size)
        end = (uint32_t)rom->size;
    uint16_t sum = 0;
    for (uint32_t a = HEADER_END; a + 1 < end; a += 2)
        sum = (uint16_t)(sum + rom_u16(rom, a));
    return sum;
}

static void identify(Rom *rom)
{
    rom->revision = ROM_REV_UNKNOWN;
    for (size_t i = 0; i < SDL_arraysize(k_serials); i++) {
        size_t len = strlen(k_serials[i].serial);
        if (memcmp(rom->data + HEADER_SERIAL, k_serials[i].serial, len) == 0) {
            rom->revision = k_serials[i].rev;
            break;
        }
    }
    rom->header_checksum   = rom_u16(rom, HEADER_CHECKSUM);
    rom->computed_checksum = compute_checksum(rom);
    rom->crc32             = crc32_of(rom->data, rom->size);
}

bool rom_load_file(Rom *rom, const char *path)
{
    memset(rom, 0, sizeof(*rom));

    size_t size = 0;
    uint8_t *raw = SDL_LoadFile(path, &size);
    if (!raw)
        return false;

    uint8_t *data = NULL;
    if (size % 16384 == 512 && !has_sega_header(raw, size)) {
        data = deinterleave_smd(raw, size, &size);
        rom->was_interleaved = true;
    } else {
        data = malloc(size);
        if (data)
            memcpy(data, raw, size);
    }
    SDL_free(raw);

    if (!data || !has_sega_header(data, size)) {
        free(data);
        return false;
    }

    rom->data = data;
    rom->size = size;
    SDL_strlcpy(rom->path, path, sizeof(rom->path));
    identify(rom);
    return true;
}

void rom_free(Rom *rom)
{
    if (g_rom == rom)
        g_rom = NULL;
    free(rom->data);
    memset(rom, 0, sizeof(*rom));
}

bool rom_load_memory(Rom *rom, const uint8_t *image, size_t size, const char *path)
{
    memset(rom, 0, sizeof(*rom));
    if (!has_sega_header(image, size))
        return false;
    rom->data = malloc(size);
    if (!rom->data)
        return false;
    memcpy(rom->data, image, size);
    rom->size = size;
    SDL_strlcpy(rom->path, path, sizeof(rom->path));
    identify(rom);
    return true;
}

static bool has_rom_extension(const char *name)
{
    size_t n = strlen(name);
    for (size_t i = 0; i < SDL_arraysize(k_extensions); i++) {
        size_t e = strlen(k_extensions[i]);
        if (n > e && SDL_strcasecmp(name + n - e, k_extensions[i]) == 0)
            return true;
    }
    return false;
}

static int compare_names(const void *a, const void *b)
{
    return SDL_strcasecmp(*(const char *const *)a, *(const char *const *)b);
}

/* Tries every ROM-like file in `dir` in name order; the first one with a
 * valid Mega Drive header wins (so rom/README.md is skipped). */
static bool load_from_dir(Rom *rom, const char *dir)
{
    int count = 0;
    char **names = SDL_GlobDirectory(dir, NULL, 0, &count);
    if (!names)
        return false;

    qsort(names, (size_t)count, sizeof(*names), compare_names);

    bool ok = false;
    for (int i = 0; i < count && !ok; i++) {
        if (!has_rom_extension(names[i]))
            continue;
        char path[1024];
        SDL_snprintf(path, sizeof(path), "%s/%s", dir, names[i]);
        ok = rom_load_file(rom, path);
    }
    SDL_free(names);
    return ok;
}

bool rom_find_and_load(Rom *rom, const char *override_path)
{
    if (override_path) {
        if (rom_load_file(rom, override_path))
            return true;
        fprintf(stderr, "rom: '%s' is not a readable Mega Drive ROM\n", override_path);
        return false;
    }

    if (load_from_dir(rom, "rom"))
        return true;

    /* Running from build/ or an IDE: walk up from the executable. */
    const char *base = SDL_GetBasePath();
    if (base) {
        char dir[1024];
        SDL_strlcpy(dir, base, sizeof(dir));
        for (int up = 0; up <= 3; up++) {
            size_t n = strlen(dir);
            while (n > 0 && (dir[n - 1] == '/' || dir[n - 1] == '\\'))
                dir[--n] = '\0';
            char candidate[1100];
            SDL_snprintf(candidate, sizeof(candidate), "%s/rom", dir);
            if (load_from_dir(rom, candidate))
                return true;
            char *slash = strrchr(dir, '/');
            char *bslash = strrchr(dir, '\\');
            if (bslash > slash)
                slash = bslash;
            if (!slash)
                break;
            *slash = '\0';
        }
    }

    fprintf(stderr,
            "rom: no ROM found. Put your own copy of Phantasy Star III\n"
            "     (.bin, .md, .gen or .smd) in the 'rom' folder of the project.\n");
    return false;
}
