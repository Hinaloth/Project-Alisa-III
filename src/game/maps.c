/*
 * maps.c - the RAM copies of planes A and B ("map layouts") and drawing
 * small plane maps into them.
 * Disasm: loc_FBDE, loc_FC18/loc_FC30, loc_16014.
 *
 * map_layout_fg ($FFFF2000) and map_layout_bg ($FFFF3200) each hold 28 rows
 * of 64 name-table words (row stride $80) and are DMA'd to planes A and B.
 */
#include "game.h"

#define MAP_LAYOUT_BYTES 0x0E00
#define ROW_STRIDE       0x80

void ClearMapLayouts(void)
{
    for (uint32_t i = 0; i < MAP_LAYOUT_BYTES; i += 4) {
        ram_w32(RAM_MAP_LAYOUT_FG + i, 0);
        ram_w32(RAM_MAP_LAYOUT_BG + i, 0);
    }
}

void QueueMapLayoutsToVRAM(void)
{
    dma_queue_add_vram(RAM_MAP_LAYOUT_FG, 0x00000003u /* $C000 */, MAP_LAYOUT_BYTES);
    QueueBackgroundLayoutToVRAM();
}

void QueueBackgroundLayoutToVRAM(void)
{
    dma_queue_add_vram(RAM_MAP_LAYOUT_BG, 0x20000003u /* $E000 */, MAP_LAYOUT_BYTES);
}

/* A plane map: { word tile base, word width-1, word height-1, bytes... }.
 * The list: { word offset into map_layout_fg, word attributes, long map }
 * entries ending with $FFFF. Offsets past the foreground layout land in the
 * background one, which the title screen uses for its logo.
 *
 * Attribute bit 11 (h-flip) draws each row right to left from the offset;
 * bit 12 (v-flip) draws rows bottom to top. As in the original, the v-flip
 * only path adds to the existing word instead of clearing its high byte. */
void DrawPlaneMaps(uint32_t list)
{
    while (bus_read16(list) != 0xFFFF) {
        uint32_t row_start = RAM_MAP_LAYOUT_FG + bus_read16(list);
        uint16_t attr = bus_read16(list + 2);
        uint32_t map = bus_read32(list + 4);
        list += 8;

        attr = (uint16_t)(attr + bus_read16(map));
        int width  = bus_read16(map + 2) + 1;
        int height = bus_read16(map + 4) + 1;
        map += 6;

        bool hflip = attr & 0x0800, vflip = attr & 0x1000;
        for (int y = 0; y < height; y++) {
            uint32_t p = row_start;
            for (int x = 0; x < width; x++) {
                uint8_t tile = bus_read8(map++);
                if (hflip) {
                    p -= 2;
                    ram_w16(p, (uint16_t)(tile + attr));
                } else if (vflip) {
                    ram_w8(p + 1, tile);
                    ram_w16(p, (uint16_t)(ram_u16(p) + attr));
                    p += 2;
                } else {
                    ram_w16(p, (uint16_t)(tile + attr));
                    p += 2;
                }
            }
            row_start = vflip ? row_start - ROW_STRIDE : row_start + ROW_STRIDE;
        }
    }
}
