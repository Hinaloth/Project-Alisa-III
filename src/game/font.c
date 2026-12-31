/*
 * font.c - recolouring the font in VRAM (disasm: loc_72FE, loc_733E).
 *
 * Both read the font tiles (VRAM $0020, $17E0 bytes) back into RAM at
 * ram_artnem_sega, change three ranges of them and write them back:
 *   loc_72FE keeps only colour 1, so the font can be tinted by palette;
 *   loc_733E adds colour 2 around every pixel that is not colour 1
 *            (a drop shadow), as used on windows.
 */
#include "game.h"
#include "vdp.h"

#define FONT_VRAM  0x0020
#define FONT_BYTES 0x17E0

/* loc_73C4 (USA/Europe): RAM address and number of tiles. */
static const struct { uint16_t ram; int tiles; } k_font_ranges[] = {
    { 0xE400, 0x20 }, { 0xE800, 0x70 }, { 0xFBA0, 0x02 },
};

static void font_read(void)
{
    for (int i = 0; i < FONT_BYTES; i += 2)
        ram_w16(RAM_ARTNEM_SEGA + (uint32_t)i, vdp_vram_read16((uint16_t)(FONT_VRAM + i)));
}

static void font_write(void)
{
    LoadDataInVRAMWithOffset(RAM_ARTNEM_SEGA, FONT_VRAM, FONT_BYTES);
}

void FontFlatten(void)
{
    font_read();
    for (unsigned r = 0; r < sizeof(k_font_ranges) / sizeof(k_font_ranges[0]); r++)
        for (int b = 0; b < k_font_ranges[r].tiles * 32; b += 4) {
            uint32_t a = 0xFFFF0000u | (uint32_t)(k_font_ranges[r].ram + b);
            ram_w32(a, ram_u32(a) & 0x11111111u);
        }
    font_write();
}

void FontAddShadow(void)
{
    font_read();
    for (unsigned r = 0; r < sizeof(k_font_ranges) / sizeof(k_font_ranges[0]); r++)
        for (int b = 0; b < k_font_ranges[r].tiles * 32; b += 4) {
            uint32_t a = 0xFFFF0000u | (uint32_t)(k_font_ranges[r].ram + b);
            uint32_t v = ram_u32(a);
            ram_w32(a, v | (~(v << 1) & 0x22222222u));
        }
    font_write();
}
