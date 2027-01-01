/*
 * map.c - the field map: settings, drawing blocks into the planes, and the
 * collision maps (disasm: loc_74DA, loc_74FE, loc_75C0 ... loc_7856,
 * DrawChunk, loc_806C, loc_817C).
 *
 * In the main game the RAM areas used by menus for plane copies hold the
 * map instead:
 *   map_layout_fg ($FFFF2000)  foreground block grid, one byte per block
 *   map_layout_bg ($FFFF3200)  background block grid
 *   chunk_table   ($FFFF4400)  34-byte blocks: collision type word, then
 *                              4x4 name-table words (32x32 pixels)
 *   $FFFF0000 / $FFFF1000      collision maps of planes A and B: one byte
 *                              per 8x8 cell, 64 cells per row
 * Planes A ($C000) and B ($E000) are 64x64 cells, i.e. 16x16 blocks, used
 * as a ring buffer: block (x, y) goes to cell (x % 16 * 4, y % 16 * 4).
 *
 * Map state (words): $D208 width in blocks ($D20A in cells, $D20C pixels),
 * $D20E height, $D214 left screen block ($D216 cells, $D218 pixels),
 * $D21A top screen block, $D222 non-zero = background at half resolution.
 */
#include "game.h"
#include "rom_addresses.h"
#include "vdp.h"
#include "tweaks.h"

#define RAM_COLLISION_FG  0xFFFF0000u
#define RAM_COLLISION_BG  0xFFFF1000u

#define MAP_WIDTH       0xFFFFD208u
#define MAP_HEIGHT      0xFFFFD20Eu
#define SCREEN_BLOCK_X  0xFFFFD214u
#define SCREEN_CELL_X   0xFFFFD216u
#define SCREEN_PIXEL_X  0xFFFFD218u
#define SCREEN_BLOCK_Y  0xFFFFD21Au
#define SCREEN_CELL_Y   0xFFFFD21Cu
#define SCREEN_PIXEL_Y  0xFFFFD21Eu
#define MAP_BG_HALF     0xFFFFD222u

#define SCENE_SUNKEN_PALACE 0x040

static void add16(uint32_t a, int v) { ram_w16(a, (uint16_t)(ram_u16(a) + v)); }

/* loc_74DA: where each generation starts. */
void LoadGenerationStart(void)
{
    uint32_t a = ADDR_GenerationStartData + (uint32_t)ram_u16(RAM_GENERATION_INDEX) * 8;
    ram_w16(RAM_SCENE_ID_SAVED, bus_read16(a));
    ram_w16(RAM_SCENE_X_POS, bus_read16(a + 2));
    ram_w16(RAM_SCENE_Y_POS, bus_read16(a + 4));
    ram_w8(RAM_SCREEN_X_POS, bus_read8(a + 6));
    ram_w8(RAM_SCREEN_Y_POS, bus_read8(a + 7));
}

/* ---- drawing ------------------------------------------------------------ */

/* loc_77FC: the chunk (block definition) at the screen position. */
static uint32_t block_at(uint32_t layout)
{
    uint16_t y = ram_u16(SCREEN_BLOCK_Y), x = ram_u16(SCREEN_BLOCK_X);
    if (ram_u16(MAP_BG_HALF) && layout == RAM_MAP_LAYOUT_BG) {
        y >>= 1;
        x >>= 1;
    }
    uint16_t index = (uint16_t)(ram_u16(MAP_WIDTH) * y + x);
    uint8_t chunk = ram_u8(layout + index);
    return RAM_CHUNK_TABLE + (uint32_t)chunk * 34;
}

/* loc_7856: byte offset of the block in a 64-cell-wide plane. */
static uint16_t plane_offset(void)
{
    return (uint16_t)(((ram_u16(SCREEN_BLOCK_Y) & 0xF) << 9) + ((ram_u16(SCREEN_BLOCK_X) & 0xF) << 3));
}

/* loc_7836: the block's 4x4 collision cells, from its collision type. */
static void write_collision(uint32_t collision, uint16_t offset, uint32_t chunk)
{
    uint32_t a = collision + (offset >> 1);
    uint32_t pattern = ADDR_CollisionPatterns + ((uint32_t)ram_u16(chunk) << 4);
    for (int row = 0; row < 4; row++)
        ram_w32(a + (uint32_t)row * 0x40, bus_read32(pattern + (uint32_t)row * 4));
}

/* DrawChunk: 4 rows of 4 tiles straight into VRAM. */
static void draw_chunk(uint32_t tiles, uint16_t vram)
{
    for (int row = 0; row < 4; row++, vram = (uint16_t)(vram + 0x80))
        for (int col = 0; col < 4; col++, tiles += 2)
            vdp_vram_write16((uint16_t)(vram + col * 2), ram_u16(tiles));
}

static void draw_block(bool background)
{
    uint32_t chunk = block_at(background ? RAM_MAP_LAYOUT_BG : RAM_MAP_LAYOUT_FG);
    uint16_t offset = plane_offset();
    write_collision(background ? RAM_COLLISION_BG : RAM_COLLISION_FG, offset, chunk);
    draw_chunk(chunk + 2, (uint16_t)(offset + (background ? 0xE000 : 0xC000)));
}

/* Both planes, or only A when the background is the static half-size kind. */
static void draw_blocks_at_screen_pos(void)
{
    draw_block(false);
    if (!ram_u16(MAP_BG_HALF))
        draw_block(true);
}

/* loc_75C0: draws the whole 16x16-block ring around the screen position. */
void DrawFullMap(void)
{
    Tweaks_SetPortraitScene(false);   /* the port: a map again, see tweaks.c */
    if (ram_u16(MAP_BG_HALF))
        ram_w16(RAM_CHUNK_TABLE, 1);
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            draw_block(false);
            draw_block(true);
            add16(SCREEN_BLOCK_X, 1);
            add16(SCREEN_CELL_X, 4);
        }
        add16(SCREEN_BLOCK_Y, 1);
        add16(SCREEN_CELL_Y, 4);
        add16(SCREEN_BLOCK_X, -16);
        add16(SCREEN_CELL_X, -64);
    }
    add16(SCREEN_BLOCK_Y, -16);
    add16(SCREEN_CELL_Y, -64);
    Tweaks_SetFieldDrawn(true);
}

/* loc_7644: the top row of blocks (11 wide) at the screen position. */
void DrawMapRowTop(void)
{
    for (int x = 0; x < 11; x++) {
        draw_blocks_at_screen_pos();
        add16(SCREEN_BLOCK_X, 1);
        add16(SCREEN_CELL_X, 4);
    }
    add16(SCREEN_BLOCK_X, -11);
    add16(SCREEN_CELL_X, -44);
}

/* loc_76A6: the row of blocks 7 below the screen position. */
void DrawMapRowBottom(void)
{
    add16(SCREEN_BLOCK_Y, 7);
    add16(SCREEN_CELL_Y, 28);
    DrawMapRowTop();
    add16(SCREEN_BLOCK_Y, -7);
    add16(SCREEN_CELL_Y, -28);
}

/* loc_7720: the left column of blocks (8 high). */
void DrawMapColumnLeft(void)
{
    for (int y = 0; y < 8; y++) {
        draw_blocks_at_screen_pos();
        add16(SCREEN_BLOCK_Y, 1);
        add16(SCREEN_CELL_Y, 4);
    }
    add16(SCREEN_BLOCK_Y, -8);
    add16(SCREEN_CELL_Y, -32);
}

/* loc_7782: the column 10 blocks right of the screen position. */
void DrawMapColumnRight(void)
{
    add16(SCREEN_BLOCK_X, 10);
    add16(SCREEN_CELL_X, 40);
    DrawMapColumnLeft();
    add16(SCREEN_BLOCK_X, -10);
    add16(SCREEN_CELL_X, -40);
}

/* ---- settings ------------------------------------------------------------ */

/* Sets the three words base, base+2 (*4) and base+4 (*32) from a count. */
static uint16_t set_triplet(uint32_t base, uint16_t v)
{
    ram_w16(base, v);
    ram_w16(base + 2, (uint16_t)(v * 4));
    ram_w16(base + 4, (uint16_t)(v * 32));
    return (uint16_t)(v * 32);
}

/* loc_74FE: map size, camera from the screen position, battles, music;
 * then draws the map. Scene_SettingsOffs entry:
 *   { byte width, byte height, word (not used here), word battles
 *     (negative = random battles, low byte = battle background * 2),
 *     byte music, byte half-size background } */
void LoadMapSettings(void)
{
    uint32_t a = ADDR_Scene_SettingsOffs + ram_u16(RAM_SCENE_ID);
    a += (uint32_t)(int32_t)(int16_t)bus_read16(a);
    set_triplet(MAP_WIDTH, bus_read8(a));
    set_triplet(MAP_HEIGHT, bus_read8(a + 1));
    a += 2;

    bool sunken = ram_u16(RAM_SCENE_ID) == SCENE_SUNKEN_PALACE;
    uint16_t x = set_triplet(SCREEN_BLOCK_X, ram_u8(RAM_SCREEN_X_POS));
    uint16_t cam_x = (uint16_t)-x;
    ram_w16(RAM_CAMERA_X_POS, sunken ? (uint16_t)(cam_x * 2) : cam_x);
    ram_w16(RAM_CAMERA_X_POS_COPY, cam_x);
    uint16_t y = set_triplet(SCREEN_BLOCK_Y, ram_u8(RAM_SCREEN_Y_POS));
    /* In the Sunken Palace the original also adds d1 here, which holds
     * nothing meaningful at this point; the port leaves it out. */
    ram_w16(RAM_CAMERA_Y_POS, y);
    ram_w16(RAM_CAMERA_Y_POS_COPY, y);

    ram_bclr(RAM_GLOBAL_STATUS_FLAGS, 1);
    int16_t battles = (int16_t)bus_read16(a + 2);
    if (battles < 0) {
        ram_bset(RAM_GLOBAL_STATUS_FLAGS, 1);
        ram_w16(0xFFFFD028u, (uint16_t)(battles & 0xFF));
    }
    ram_w8(RAM_SOUND_QUEUE_SAVED_2, bus_read8(a + 4));
    ram_w16(MAP_BG_HALF, (uint16_t)(int16_t)(int8_t)bus_read8(a + 5));
    ram_w16(0xFFFFD224u, 0);
    DrawFullMap();
}

/* For a game saved away from a town (Quality of Life > Save anywhere):
 * the random battles and the music of the scene it was saved in, which
 * the load path otherwise leaves as a town's. Returns the scene's music,
 * or `fallback` if it has none. */
uint8_t LoadedSceneSettings(uint8_t fallback)
{
    uint32_t a = ADDR_Scene_SettingsOffs + ram_u16(RAM_SCENE_ID);
    a += (uint32_t)(int32_t)(int16_t)bus_read16(a);
    a += 2;
    ram_bclr(RAM_GLOBAL_STATUS_FLAGS, 1);
    int16_t battles = (int16_t)bus_read16(a + 2);
    if (battles < 0) {
        ram_bset(RAM_GLOBAL_STATUS_FLAGS, 1);
        ram_w16(0xFFFFD028u, (uint16_t)(battles & 0xFF));
    }
    uint8_t music = bus_read8(a + 4);
    if (!music)
        music = fallback;
    ram_w8(RAM_SOUND_QUEUE_SAVED_2, music);
    return music;
}

/* ---- fades that keep the map running ---------------------------------- */

/* loc_806C: fade to black over 28 frames while the field keeps running. */
void FadeOutField(void)
{
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_SCENE_LOADING);
    ram_bset(RAM_GLOBAL_STATUS_FLAGS, GSF_FADE_OUT);
    for (int step = 0; step < 7; step++) {
        for (int f = 4; f > 0; f--) {
            if (!(f & 1) && ram_u16(MAP_WIDTH) != 0x60 && !ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, 0)) {
                ProcessGameEvents();
                RunPrimaryObjs();
                RunSecondaryObjs();
                BuildSprites();
            }
            WaitVBlankAndGamePause();
        }
        for (uint32_t c = 0; c < 0xC0; c++) {
            uint8_t v = ram_u8(RAM_PALETTE_COMPONENTS + c);
            if (v)
                ram_w8(RAM_PALETTE_COMPONENTS + c, (uint8_t)(v - 2));
        }
        GuestColours_Fade(false);
        MoveToMainPaletteTable();
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, GSF2_UPDATE_CRAM);
    }
    ram_bclr(RAM_GLOBAL_STATUS_FLAGS, GSF_FADE_OUT);
    ram_bclr(RAM_GLOBAL_STATUS_FLAGS_3, 0);
    WaitVBlankAndGamePause();
}

/* loc_817C: fade in towards the target palette over 28 frames. */
void FadeInField(void)
{
    for (int step = 0; step < 7; step++) {
        for (int f = 0; f < 4; f++)
            WaitVBlankAndGamePause();
        for (uint32_t c = 0; c < 0xC0; c++) {
            uint8_t v = ram_u8(RAM_PALETTE_COMPONENTS + c);
            if (v != ram_u8(RAM_PALETTE_TARGET + c))
                ram_w8(RAM_PALETTE_COMPONENTS + c, (uint8_t)(v + 2));
        }
        GuestColours_Fade(true);
        MoveToMainPaletteTable();
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, GSF2_UPDATE_CRAM);
    }
    ram_bclr(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_SCENE_LOADING);
    WaitVBlankAndGamePause();
}
