/*
 * rom_image.c - puts the player's ROM inside the program. The installers
 * compile this on the player's computer, with ALISA3_ROM_FILE naming the ROM
 * they picked; it is not part of a normal build (see installer/README.md).
 *
 * A program built this way contains the game: never share it.
 */
#include "rom_image.h"

const unsigned char k_rom_image[] = {
#embed ALISA3_ROM_FILE
};
const size_t k_rom_image_size = sizeof k_rom_image;
