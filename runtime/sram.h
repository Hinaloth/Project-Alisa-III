/*
 * sram.h - the cartridge's battery-backed save RAM.
 *
 * Phantasy Star III has 8 KiB of SRAM on the odd bytes of $200001-$203FFF
 * (the game only touches odd addresses). The port keeps an image addressed
 * like the bus: first the game's two files and their backups (16 KiB), then
 * the port's five extra files and the auto-save, each with its backup, up to
 * $20FFFF.
 *
 * On disk each saved game is a file of its own in the folder "save" beside
 * the program, named as the game's file list shows it:
 *   File 1 - Rhys - Lv 5 - Landen.srm          the normal game's file 1
 *   Randomizer 2 - Mieu - Lv 9 - Aquatica.srm  the Randomizer's file 2
 *   Auto-save - Rhys - Lv 5 - Landen.srm       and each one's auto-save
 *   Randomizer auto-save - Mieu - Lv 9 - Aquatica.srm
 * What counts when loading is the start, up to the number. Each holds the game
 * as an emulator's save file (.srm) would its first file, with the backup;
 * the Randomizer's have their extra data after that.
 */
#ifndef PS3_RUNTIME_SRAM_H
#define PS3_RUNTIME_SRAM_H

#include <stdbool.h>
#include <stdint.h>

#define SRAM_BASE 0x200000u
#define SRAM_SIZE 0x10000u

bool    sram_contains(uint32_t addr);
uint8_t sram_read8(uint32_t addr);
void    sram_write8(uint32_t addr, uint8_t v);

/* The normal game's saves and the Randomizer's are two images laid out the
 * same. Both are loaded at the start; the reads and writes go to the one
 * selected (the normal one, until told otherwise). */
typedef enum { SRAM_NORMAL, SRAM_RANDOMIZER, SRAM_FILES } SramFile;
void    sram_select(SramFile file);

/* Past the 16 slots, the Randomizer's image also has room for each one's
 * eras (7 images of $800 bytes), and for its bench and bank. Never on the
 * bus. */
#define SRAM_ERAS_BYTES   (7u * 0x800u)
#define SRAM_ROSTER_BYTES 0x1000u
uint8_t *sram_eras(int slot);
uint8_t *sram_roster(int slot);
void     sram_extra_changed(int slot);

/* The game's seven files, each a slot and its backup's, and the auto-save. */
#define SRAM_GAMES 8
#define SRAM_AUTO  7
int     sram_main_slot(int game);
int     sram_backup_slot(int game);

/* Load the saved games in the folder `dir`, and remember to write them there.
 * `describe` says what a game of the selected image is called, for its file's
 * name. While there is no such folder, the games are taken over from the files
 * earlier versions kept next to the ROM (<rom name>.srm and <rom name> -
 * Randomizer ....srm), which are left as they are. */
typedef void (*SramDescribe)(int game, char *out, int n);
void    sram_load_folder(const char *dir, const char *rom_path, SramDescribe describe);
/* All games in one file instead, as earlier versions had them (--save). The
 * auto-save has no room there: it is forgotten. */
void    sram_load_file(const char *path);
/* The folder the games are written to, "" if none. */
const char *sram_folder(void);
/* A game of the selected image that can't be read, nor its backup: takes it
 * out of the list, and keeps its file as "<name>.srm.damaged". */
void    sram_set_aside(int game);
/* Write the files if anything changed since the last load or flush. */
void    sram_flush(void);
/* Once a frame: writes the file a second after the game stops saving. */
void    sram_frame(void);

#endif
