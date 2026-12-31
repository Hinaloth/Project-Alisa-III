/*
 * palette.c - palette buffers and fades.
 * Disasm: CopyMainPaletteTable, loc_8290, MoveToMainPaletteTable,
 * ProcessFadeOut, loc_820C (fade in).
 *
 * The game keeps the palette in three forms:
 *   $FFFFDC00  64 CRAM words, uploaded during VBlank when requested;
 *   $FFFFDC80  64 x (blue, green, red) bytes: the colours as currently faded;
 *   $FFFFDD40  64 x (blue, green, red) bytes: the colours a fade-in aims for.
 * Fades step every component by 2 (one CRAM level) every 4 frames, 7 times.
 */
#include "game.h"

#define PALETTE_COMPONENTS (64 * 3)

static void copy_palette_components(uint32_t dest_table, uint32_t src, int byte_offset, int count)
{
    uint32_t d = dest_table + (uint32_t)byte_offset;
    for (int i = 0; i < count; i++) {
        uint16_t c = bus_read16(src + (uint32_t)i * 2);   /* ----BBB-GGG-RRR- */
        ram_w8(d++, (uint8_t)((c >> 8) & 0x0E));          /* blue  */
        ram_w8(d++, (uint8_t)((c >> 4) & 0x0E));          /* green */
        ram_w8(d++, (uint8_t)(c & 0x0E));                 /* red   */
    }
}

void CopyMainPaletteTable(uint32_t src, int byte_offset, int count)
{
    copy_palette_components(RAM_PALETTE_COMPONENTS, src, byte_offset, count);
}

void CopyTargetPaletteTable(uint32_t src, int byte_offset, int count)
{
    copy_palette_components(RAM_PALETTE_TARGET, src, byte_offset, count);
}

void MoveToMainPaletteTable(void)
{
    for (int i = 0; i < 64; i++) {
        uint32_t c = RAM_PALETTE_COMPONENTS + (uint32_t)i * 3;
        uint8_t b = ram_u8(c), g = ram_u8(c + 1), r = ram_u8(c + 2);
        ram_w16(RAM_PALETTE_TABLE_BUFFER + (uint32_t)i * 2, (uint16_t)((b << 8) | (uint8_t)(g << 4) | r));
    }
}

static void wait_frames(int n)
{
    while (n-- > 0)
        WaitVBlankAndGamePause();
}

void ProcessFadeOut(void)
{
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_SCENE_LOADING);
    ram_bset(RAM_GLOBAL_STATUS_FLAGS, GSF_FADE_OUT);
    for (int step = 0; step < 7; step++) {
        wait_frames(4);
        for (int i = 0; i < PALETTE_COMPONENTS; i++) {
            uint8_t v = ram_u8(RAM_PALETTE_COMPONENTS + (uint32_t)i);
            if (v)
                ram_w8(RAM_PALETTE_COMPONENTS + (uint32_t)i, (uint8_t)(v - 2));
        }
        MoveToMainPaletteTable();
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, GSF2_UPDATE_CRAM);
    }
    ram_bclr(RAM_GLOBAL_STATUS_FLAGS, GSF_FADE_OUT);
    WaitVBlankAndGamePause();
}

void ProcessFadeIn(void)
{
    for (int step = 0; step < 7; step++) {
        wait_frames(4);
        for (int i = 0; i < PALETTE_COMPONENTS; i++) {
            uint8_t v = ram_u8(RAM_PALETTE_COMPONENTS + (uint32_t)i);
            if (v != ram_u8(RAM_PALETTE_TARGET + (uint32_t)i))
                ram_w8(RAM_PALETTE_COMPONENTS + (uint32_t)i, (uint8_t)(v + 2));
        }
        MoveToMainPaletteTable();
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, GSF2_UPDATE_CRAM);
    }
    ram_bclr(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_SCENE_LOADING);
    WaitVBlankAndGamePause();
}
