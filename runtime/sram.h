/*
 * sram.h - the cartridge's battery-backed save RAM.
 *
 * Phantasy Star III has 8 KiB of SRAM on the odd bytes of $200001-$203FFF
 * (the game only touches odd addresses). The port keeps an image addressed
 * like the bus and saves it next to the ROM as <rom name>.srm, the usual
 * emulator format. Its first 16 KiB are the game's two files and their
 * backups, so those move freely between the port and emulators; the port's
 * five extra files follow, up to $20DFFF.
 */
#ifndef PS3_RUNTIME_SRAM_H
#define PS3_RUNTIME_SRAM_H

#include <stdbool.h>
#include <stdint.h>

#define SRAM_BASE 0x200000u
#define SRAM_SIZE 0xE000u

bool    sram_contains(uint32_t addr);
uint8_t sram_read8(uint32_t addr);
void    sram_write8(uint32_t addr, uint8_t v);

/* Load the save file for `rom_path` (missing file = blank SRAM) and remember
 * where to write it back. */
void    sram_load(const char *rom_path);
/* Same with an explicit save file. */
void    sram_load_file(const char *path);
/* Write the file if anything changed since the last load or flush. */
void    sram_flush(void);
/* Once a frame: writes the file a second after the game stops saving. */
void    sram_frame(void);

#endif
