/*
 * gameover.c - the game over screen (disasm: MainGame_GameOver $15C8,
 * Obj_IntroDialogueText $169BC, loc_1699C).
 *
 * When the whole party falls, the battle ends with global_status_flags
 * bit 6 clear. The game over screen reuses the intro's beach scene: the
 * scene picture, the window frame and the sea that rises and falls with
 * the waves, the sound of the waves every two seconds. After about four
 * seconds a message runs, then the game starts again from power-on.
 *
 * Obj_IntroDialogueText is also the intro's text window (screen_intro.c);
 * on the game over screen the intro text it asks for never runs, because
 * nothing processes the field requests.
 */
#include "game.h"
#include "rom_addresses.h"
#include "window.h"

#define SCENE_INTRO          0x212
#define MUSIC_GAME_OVER      0x87
#define SFX_WAVE             0xBE
#define SCRIPT_GAME_OVER     0x0307B0u   /* loc_307B0 */
#define SCRIPT_INTRO         0x025F24u   /* loc_25F24 */
#define OBJ_INTRO_TEXT       0x0169BCu   /* Obj_IntroDialogueText */
#define OBJ_WAVES            0x01699Cu   /* loc_1699C */

#define BEACH_TOP            0x016C98u   /* plane maps of the scene */
#define BEACH_BOTTOM         0x016D8Eu
#define SEA_RISE_COLOURS     0x016DF4u   /* 6 colours per step */
#define SEA_FALL_COLOURS     0x016EB4u
#define SEA_STILL_COLOURS    0x016F80u
#define SEA_STEPS            0x016FC8u   /* how far the sea moves each step */
#define SEA_MAPPINGS         0x0213CAu

static uint16_t routine_of(uint32_t o)              { return ram_u16(o + OBJ_ROUTINE); }
static void     set_routine(uint32_t o, uint16_t r) { ram_w16(o + OBJ_ROUTINE, r); }

static void draw(uint32_t o)
{
    Obj_SpritePosOnScreenTest(o);
    Obj_LoadSprite(o);
}

/* loc_1699C: the waves break every 128 frames. */
void Obj_GameOverWaves(uint32_t o)
{
    ram_w8(o + 0x0D, (uint8_t)((ram_u8(o + 0x0D) + 1) & 0x7F));
    if (!ram_u8(o + 0x0D))
        UpdateSFX(SFX_WAVE);
    set_routine(o, 0x0C);
}

/* A plane map { word tile base, word width - 1, word height - 1, then one
 * byte per cell added to the base }. */
static void draw_byte_map(uint32_t src, uint32_t dst)
{
    uint16_t base = bus_read16(src);
    int w = bus_read16(src + 2), h = bus_read16(src + 4);
    src += 6;
    for (int r = 0; r <= h; r++, dst += 0x80)
        for (int i = 0; i <= w; i++)
            ram_w16(dst + (uint32_t)i * 2, (uint16_t)((base & 0xFF00) | (uint8_t)(base + bus_read8(src++))));
}

static void fill_row(uint32_t dst, uint16_t first, uint16_t middle, int count, uint16_t last)
{
    ram_w16(dst, first);
    for (int i = 0; i < count; i++)
        ram_w16(dst + 2 + (uint32_t)i * 2, middle);
    ram_w16(dst + 2 + (uint32_t)count * 2, last);
}

static void fill_column(uint32_t dst, uint16_t tile, int count)
{
    for (int i = 0; i < count; i++)
        ram_w16(dst + (uint32_t)i * 0x80, tile);
}

/* loc_16C62: the sea's six colours for step $0C of `table`. */
static void sea_colours(uint32_t o, uint32_t table)
{
    uint32_t src = table + (uint32_t)ram_u8(o + OBJ_FRAME_COUNTER) * 12;
    for (uint32_t i = 0; i < 12; i += 2)
        ram_w16(RAM_PALETTE_TABLE_BUFFER + 0x14 + i, bus_read16(src + i));
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, GSF2_UPDATE_CRAM);
}

void Obj_IntroDialogueText(uint32_t o)
{
    uint16_t r = routine_of(o);
    if (r == 0x00) {   /* loc_169EC: the beach, the window frame, the sea */
        ClearMapLayouts();
        QueueMapLayoutsToVRAM();
        draw_byte_map(BEACH_TOP, 0xFFFF3410u);
        draw_byte_map(BEACH_BOTTOM, 0xFFFF3910u);
        fill_row(0xFFFF218Eu, 0x80BC, 0x80BA, 0x18, 0x88BC);
        fill_column(0xFFFF220Eu, 0x80BB, 0x0E);
        fill_column(0xFFFF2240u, 0x88BB, 0x0E);
        fill_row(0xFFFF290Eu, 0x90BC, 0x90BA, 0x18, 0x98BC);
        for (int row = 0; row < 8; row++)
            for (int i = 0; i < 0x18; i++)
                ram_w16(0xFFFF3B10u + (uint32_t)row * 0x80 + (uint32_t)i * 2, 0xE01F);
        QueueMapLayoutsToVRAM();
        ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)(SCRIPT_INTRO - ADDR_GameScript));
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 2);
        ram_w16(o + OBJ_X_POS, 0x100);
        ram_w8(o + OBJ_FRAME_COUNTER, 0x10);
        ram_w16(o + OBJ_Y_POS, 0x120);
        ram_w16(o + OBJ_SPRITE_TYPE, 0x14);
        ram_w16(o + OBJ_ART_TILE, 0);
        ram_w32(o + OBJ_MAPPINGS, SEA_MAPPINGS);
        set_routine(o, 4);
        draw(o);
        return;
    }

    uint8_t step = ram_u8(o + OBJ_FRAME_COUNTER);
    if (r == 0x04) {   /* loc_16B16: the sea comes in, slower and slower */
        ram_w8(o + 0x0D, (uint8_t)((ram_u8(o + 0x0D) + 1) & 7));
        if (!ram_u8(o + 0x0D)) {
            ram_w16(o + OBJ_Y_POS, (uint16_t)(ram_u16(o + OBJ_Y_POS) + bus_read8(SEA_STEPS + step)));
            if (step) {
                ram_w8(o + OBJ_FRAME_COUNTER, (uint8_t)(step - 1));
                sea_colours(o, SEA_RISE_COLOURS);
            } else {
                ram_w8(o + OBJ_FRAME_COUNTER, 0);
                ram_w8(o + 0x0D, 0x10);
                set_routine(o, 8);
            }
        }
    } else if (r <= 0x1C) {   /* loc_16B70: six still steps, the colours shimmer */
        uint8_t d = (uint8_t)(ram_u8(o + 0x0D) - 1);
        if (!d) {
            sea_colours(o, SEA_STILL_COLOURS);
            ram_w8(o + OBJ_FRAME_COUNTER, (uint8_t)(step + 1));
            set_routine(o, (uint16_t)(r + 4));
            d = 0x10;
        }
        ram_w8(o + 0x0D, d);
    } else if (r == 0x20) {   /* loc_16BA2: a pause */
        ram_w8(o + OBJ_FRAME_COUNTER, (uint8_t)((step + 1) & 0x1F));
        if (!ram_u8(o + OBJ_FRAME_COUNTER))
            set_routine(o, 0x24);
    } else {   /* loc_16BCA: the sea goes back out */
        ram_w8(o + 0x0D, (uint8_t)((ram_u8(o + 0x0D) + 1) & 7));
        if (!ram_u8(o + 0x0D)) {
            ram_w16(o + OBJ_Y_POS, (uint16_t)(ram_u16(o + OBJ_Y_POS) - bus_read8(SEA_STEPS + step)));
            if (step == 0x10) {
                set_routine(o, 4);
            } else {
                ram_w8(o + OBJ_FRAME_COUNTER, (uint8_t)(step + 1));
                sea_colours(o, SEA_FALL_COLOURS);
            }
        }
    }
    draw(o);
}

/* MainGame_GameOver, then GameInit. */
void MainGame_GameOver(void)
{
    UpdateSoundQueue(MUSIC_GAME_OVER);
    VDPDisableVInterrupt();
    MainGameVDPSetup();
    ram_w16(RAM_SCENE_ID, SCENE_INTRO);
    ProcessSceneData();
    ClearSprites();
    ram_w16(RAM_CAMERA_X_POS, 0);
    ram_w16(RAM_CAMERA_Y_POS, 0);
    ClearMapLayouts();
    EmptySecondaryObjTable();
    ram_w16(0xFFFFD016u, 0);
    uint32_t t = RAM_SECONDARY_OBJ_TABLE;
    ram_w32(t, 0xC0000000u);
    ram_w32(t + OBJ_UPDATE_ADDR, OBJ_INTRO_TEXT);
    ram_w32(t + OBJ_SIZE, 0xC0000000u);
    ram_w32(t + OBJ_SIZE + OBJ_UPDATE_ADDR, OBJ_WAVES);
    VDPEnableVInterrupt();
    VDPEnableDisplay();
    RunSecondaryObjs();
    FadeInField();
    do {   /* about four seconds */
        WaitVBlankAndGamePause();
        RunSecondaryObjs();
        ram_w8(0xFFFFD016u, (uint8_t)(ram_u8(0xFFFFD016u) + 1));
        if (ram_u8(0xFFFFD016u))
            BuildSprites();
    } while (ram_u8(0xFFFFD016u));

    /* loc_18C1A: the message, with the sea still moving. */
    ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)(SCRIPT_GAME_OVER - ADDR_GameScript));
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_4, 7);
    RunScriptKeepingCamera();

    GameRestart();   /* GameInit */
}

/* loc_18C1A: runs the script with the window offsets cleared, then puts
 * them and game_general_routine back. */
void RunScriptKeepingCamera(void)
{
    uint16_t cx = ram_u16(0xFFFFD216u), cy = ram_u16(0xFFFFD21Cu), r = ram_u16(RAM_GAME_GENERAL_ROUTINE);
    ram_w16(0xFFFFD216u, 0);
    ram_w16(0xFFFFD21Cu, 0);
    MainGame_GameScript();
    ram_w16(RAM_GAME_GENERAL_ROUTINE, r);
    ram_w16(0xFFFFD21Cu, cy);
    ram_w16(0xFFFFD216u, cx);
}
