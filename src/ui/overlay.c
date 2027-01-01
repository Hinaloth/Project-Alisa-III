/*
 * overlay.c - see overlay.h.
 */
#include "overlay.h"

#include <string.h>

#include "rom.h"
#include "vdp.h"

#define ROM_ART_FONT      0x066000u   /* 256 tiles, uncompressed */
#define ROM_PAL_GAMESEL   0x039CF0u   /* Pal_GameSelectItemShop: line 0 */
#define ROM_PAL_GAMESEL_1 0x039D10u   /* the line with the pink cursor colour */

static uint8_t  s_tiles[256][64];      /* colour index per pixel */
static uint32_t s_pal[6][16];
static uint16_t s_cells[OV_ROWS][OV_COLS];

static uint16_t rom16(uint32_t a)
{
    return (uint16_t)(g_rom->data[a] << 8 | g_rom->data[a + 1]);
}

/* The characters of the export font (ASCII codes are tile numbers). Missing
 * glyphs in the $20-$7F range are blank tiles in the ROM. */
static const char k_glyphs[] =
    "0123456789"
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
    " !\"',-./:;<=>?@[]_";

bool ov_has_char(char c)
{
    return c && strchr(k_glyphs, c) != NULL;
}

void ov_init(void)
{
    for (int t = 0; t < 256; t++) {
        for (int y = 0; y < 8; y++) {
            uint32_t row = (uint32_t)rom16(ROM_ART_FONT + (uint32_t)(t * 32 + y * 4)) << 16 |
                           rom16(ROM_ART_FONT + (uint32_t)(t * 32 + y * 4 + 2));
            /* The game's window shadow (FontAddShadow): every pixel that is
             * not colour 1 gets colour 2 added. Only the text tiles get it. */
            bool text_tile = t < 0x80 || (t >= 0xA0 && t < 0xC0);
            if (text_tile)
                row |= ~(row << 1) & 0x22222222u;
            for (int x = 0; x < 8; x++)
                s_tiles[t][y * 8 + x] = (uint8_t)((row >> (28 - 4 * x)) & 15);
        }
    }
    for (int i = 0; i < 16; i++) {
        uint16_t c0 = rom16(ROM_PAL_GAMESEL + (uint32_t)i * 2);
        s_pal[0][i] = vdp_color_to_argb(c0);
        s_pal[1][i] = vdp_color_to_argb(rom16(ROM_PAL_GAMESEL_1 + (uint32_t)i * 2));
        s_pal[2][i] = s_pal[0][i];
        s_pal[3][i] = s_pal[4][i] = s_pal[5][i] = s_pal[0][i];
    }
    /* Grey text and headers reuse colours of the same palette: its grey
     * (index 6) and its light blue (index 8). */
    s_pal[2][1] = s_pal[0][6];
    s_pal[3][1] = s_pal[0][8];
    s_pal[4][1] = VDP_ARGB_BLUE;
    s_pal[5][1] = VDP_ARGB_GOLD;
    ov_clear();
}

void ov_clear(void)
{
    memset(s_cells, 0, sizeof s_cells);
}

void ov_put(int col, int row, uint16_t word)
{
    if (col >= 0 && col < OV_COLS && row >= 0 && row < OV_ROWS)
        s_cells[row][col] = word;
}

uint16_t ov_get(int col, int row)
{
    if (col >= 0 && col < OV_COLS && row >= 0 && row < OV_ROWS)
        return s_cells[row][col];
    return 0;
}

/* Same words as Win_BuildFrame (loc_FCE2), minus the priority bit. */
void ov_window(int col, int row, int w, int h)
{
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            uint16_t v;
            bool top = y == 0, bottom = y == h - 1, left = x == 0, right = x == w - 1;
            if (top || bottom) {
                uint16_t vflip = top ? 0x1000 : 0;
                if (left)       v = (uint16_t)(vflip | OV_TILE_CORNER);
                else if (right) v = (uint16_t)(vflip | 0x0800 | OV_TILE_CORNER);
                else            v = (uint16_t)(vflip | OV_TILE_EDGE_H);
            } else if (left) {
                v = OV_TILE_EDGE_V;
            } else if (right) {
                v = 0x0800 | OV_TILE_EDGE_V;
            } else {
                v = OV_TILE_BLANK;
            }
            ov_put(col + x, row + y, v);
        }
    }
}

/* Like ov_text, without blanking the row above: for lines on every row. */
void ov_line(int col, int row, const char *s, uint16_t pal)
{
    for (; *s; s++, col++)
        ov_put(col, row, (uint16_t)(pal | (*s != ' ' && ov_has_char(*s) ? (uint8_t)*s : OV_TILE_BLANK)));
}

int ov_text(int col, int row, const char *s, uint16_t pal)
{
    for (; *s; s++, col++) {
        uint8_t c = ov_has_char(*s) ? (uint8_t)*s : OV_TILE_BLANK;
        if (*s == ' ')
            c = OV_TILE_BLANK;
        ov_put(col, row - 1, (uint16_t)(pal | OV_TILE_BLANK));
        ov_put(col, row, (uint16_t)(pal | c));
    }
    return col;
}

void ov_set_pal(int col, int row, int n, uint16_t pal)
{
    for (int i = 0; i < n; i++) {
        uint16_t v = ov_get(col + i, row);
        if (v)
            ov_put(col + i, row, (uint16_t)((v & 0x1FFF) | pal));
    }
}

void ov_reveal(int col, int row, int w, int h, int k)
{
    if (k * 2 + 1 >= w)
        return;
    int mid = col + w / 2;
    int lo = mid - k, hi = mid + k;
    for (int y = row; y < row + h; y++) {
        uint16_t left = ov_get(col, y), right = ov_get(col + w - 1, y);
        for (int x = col; x < col + w; x++)
            if (x < lo || x > hi)
                ov_put(x, y, 0);
        ov_put(lo, y, left);
        ov_put(hi, y, right);
    }
}

void ov_render(uint32_t *pixels)
{
    for (int r = 0; r < OV_ROWS; r++) {
        for (int c = 0; c < OV_COLS; c++) {
            uint16_t v = s_cells[r][c];
            if (!v)
                continue;
            const uint8_t *t = s_tiles[v & 0xFF];
            const uint32_t *pal = s_pal[v >> 13];
            bool hf = v & 0x0800, vf = v & 0x1000;
            for (int y = 0; y < 8; y++) {
                uint32_t *out = pixels + (r * 8 + y) * 320 + c * 8;
                int ty = vf ? 7 - y : y;
                for (int x = 0; x < 8; x++) {
                    uint8_t ci = t[ty * 8 + (hf ? 7 - x : x)];
                    if (ci)
                        out[x] = pal[ci];
                }
            }
        }
    }
}
