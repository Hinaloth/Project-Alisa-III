/*
 * rom.h - locating, loading and validating the player's ROM.
 *
 * The port never ships game data. Every original asset is read at runtime
 * from the ROM the player supplies in ./rom/.
 */
#ifndef PS3_RUNTIME_ROM_H
#define PS3_RUNTIME_ROM_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

/* Known releases. The port targets the USA/Europe one (disasm revision 1). */
typedef enum RomRevision {
    ROM_REV_UNKNOWN = -1,
    ROM_REV_JAPAN   = 0,   /* "GM 5503-00"  */
    ROM_REV_USA_EU  = 1,   /* "GM 1303-01"  */
    ROM_REV_BRAZIL  = 2,   /* "GM MK-1303 -00" */
} RomRevision;

typedef struct Rom {
    uint8_t    *data;          /* plain big-endian image, de-interleaved */
    size_t      size;
    RomRevision revision;
    uint16_t    header_checksum;
    uint16_t    computed_checksum;
    uint32_t    crc32;
    bool        was_interleaved;
    char        path[1024];
} Rom;

/* Searches the "rom" folder next to the working directory, then next to the
 * executable and up to three of its parent folders. `override_path` (may be
 * NULL) is tried first. Returns false and prints why on failure. */
bool rom_find_and_load(Rom *rom, const char *override_path);
bool rom_load_file(Rom *rom, const char *path);
/* Uses a ROM image that is already in memory (copied). `path` is the name it
 * goes by: the save is looked for next to it. */
bool rom_load_memory(Rom *rom, const uint8_t *image, size_t size, const char *path);
void rom_free(Rom *rom);

const char *rom_revision_name(RomRevision rev);

/* Big-endian accessors. Out-of-range reads return 0. */
uint8_t  rom_u8 (const Rom *rom, uint32_t addr);
uint16_t rom_u16(const Rom *rom, uint32_t addr);
uint32_t rom_u32(const Rom *rom, uint32_t addr);

/* The ROM currently in use; set once at startup by the host. */
extern const Rom *g_rom;

#endif
