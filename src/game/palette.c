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
#include <string.h>

#include "game.h"
#include "vdp.h"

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

/* The port: the colours of up to four faces of guests (Roster_LoadFaces),
 * which fade with the rest. */
static uint8_t s_guest[VDP_EXTRA_LINES * 48], s_guest_target[VDP_EXTRA_LINES * 48], s_guest_lines;

void GuestColours_Clear(void)
{
    s_guest_lines = 0;
    vdp_extra_lines(0, 0);
}

void GuestColours_Set(int line, uint32_t src, int first_tile)
{
    for (int i = 0; i < 16; i++) {
        uint16_t c = bus_read16(src + (uint32_t)i * 2);
        uint8_t *t = s_guest_target + line * 48 + i * 3;
        t[0] = (uint8_t)(c >> 8 & 0xE);
        t[1] = (uint8_t)(c >> 4 & 0xE);
        t[2] = (uint8_t)(c & 0xE);
    }
    memset(s_guest + line * 48, 0, 48);   /* the screen is dark when they are loaded */
    s_guest_lines |= (uint8_t)(1 << line);
    vdp_extra_lines(first_tile, s_guest_lines);
}

void GuestColours_Fade(bool in)
{
    for (int i = 0; i < VDP_EXTRA_LINES * 48 && s_guest_lines; i++)
        s_guest[i] = (uint8_t)(in ? s_guest[i] + (s_guest[i] < s_guest_target[i] ? 2 : 0)
                                  : s_guest[i] - (s_guest[i] ? 2 : 0));
}

void GuestColours_Upload(void)
{
    for (int i = 0; i < VDP_EXTRA_LINES * 16; i++)
        g_vdp_extra_cram[i] = (uint16_t)(s_guest[i * 3] << 8 | s_guest[i * 3 + 1] << 4 | s_guest[i * 3 + 2]);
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
        GuestColours_Fade(false);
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
        GuestColours_Fade(true);
        MoveToMainPaletteTable();
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, GSF2_UPDATE_CRAM);
    }
    ram_bclr(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_SCENE_LOADING);
    WaitVBlankAndGamePause();
}
