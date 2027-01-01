/*
 * overlay.h - a layer of 8x8 cells drawn over the game picture, using the
 * game's own window graphics.
 *
 * The cells hold the same kind of word as plane A (tile number, palette
 * line in bits 13-15, flips in bits 11-12), but the tiles always come from
 * the font in the player's ROM (ROM_Art_Font, with the window shadow the
 * game adds, loc_733E) and the colours from the game select window's
 * palette, so the F1 menu looks the same whatever scene is underneath. The
 * game's own VRAM, palettes and RAM are never touched.
 */
#ifndef PS3_UI_OVERLAY_H
#define PS3_UI_OVERLAY_H

#include <stdbool.h>
#include <stdint.h>

#define OV_COLS 40
#define OV_ROWS 28

/* Palette lines of the overlay. */
#define OV_PAL_TEXT   0x0000   /* the game select window's own line */
#define OV_PAL_CURSOR 0x2000   /* the pink of a highlighted line */
#define OV_PAL_GREY   0x4000   /* greyed-out entries */
#define OV_PAL_HEADER 0x6000   /* section headers */
#define OV_PAL_BLUE   0x8000   /* useful things, in the Randomizer */
#define OV_PAL_GOLD   0xA000   /* and those the game can't be finished without */

/* Tiles of the export font (see window.c). */
#define OV_TILE_BLANK      0x1F
#define OV_TILE_CORNER     0x99
#define OV_TILE_EDGE_H     0x9A
#define OV_TILE_EDGE_V     0x98

void ov_init(void);          /* reads the font and palette out of the ROM */
void ov_clear(void);
void ov_put(int col, int row, uint16_t word);
uint16_t ov_get(int col, int row);
/* A window like the game's (Win_BuildFrame): frame and blank inside. */
void ov_window(int col, int row, int w, int h);
/* The game's window opening (Win_OpenStep): after `k` frames only the
 * middle 2k+1 columns show, with the window's left and right edges drawn
 * at their sides. k >= w/2 leaves the window whole. */
void ov_reveal(int col, int row, int w, int h, int k);
/* Text like a window line: the glyph in `row`, a blank in the row above.
 * Characters the font lacks become blanks. Returns the next column. */
int  ov_text(int col, int row, const char *s, uint16_t pal);
void ov_line(int col, int row, const char *s, uint16_t pal);   /* keeps the row above */
/* Toggles the palette of `n` cells (the game's blinking cursor). */
void ov_set_pal(int col, int row, int n, uint16_t pal);
/* Draws the layer over a 320x224 ARGB picture. */
void ov_render(uint32_t *pixels);
/* True if the font has a glyph for `c`. */
bool ov_has_char(char c);

#endif
