/*
 * rom_image.h - the player's ROM inside the program. Only in installed copies
 * (ALISA3_INSTALLED); see rom_image.c.
 */
#ifndef PS3_ROM_IMAGE_H
#define PS3_ROM_IMAGE_H

#include <stddef.h>

extern const unsigned char k_rom_image[];
extern const size_t        k_rom_image_size;

#endif
