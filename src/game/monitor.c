/*
 * monitor.c - the monitor: a map of the seven worlds with a blinking mark
 * where the party is (disasm: MainGame_Monitor $1B02A, loc_1B15E,
 * loc_1B276).
 *
 * Reached from the menu (or a field request). The worlds the current
 * generation has reached are drawn in colour. Any button goes back to the
 * field. The camera and scene saved by the menu ($10..$18 of the window
 * variables) are what the field is restored from.
 */
#include "game.h"
#include "window.h"

#define SCENE_MONITOR      0x376
#define MONITOR_SAVED_CAM  (WINVARS + 0x10)   /* x, y, x copy, y copy, scene */
#define MONITOR_PICTURE    0x01B430u          /* { base, width-1, height-1, words... } */
#define WORLD_COLOURS      0x01B856u          /* the 4 colours of a reached world */
#define MARK_OFFSETS       0x01B85Eu          /* { x, y } of each world on the map */
#define MARK_X             0x30
#define MARK_Y             0x32

void MainGame_Monitor(void)
{
    ProcessFadeOut();
    VDPDisableDisplay();
    VDPDisableVInterrupt();
    ram_w16(WINVARS + 2, 0);
    ram_w16(WINVARS + 0x0C, 0);
    ram_w16(RAM_GAME_GENERAL_ROUTINE, 0);
    ram_w16(RAM_SCENE_ID, SCENE_MONITOR);
    ProcessSceneData();
    RunPrimaryObjs();
    ram_w16(RAM_CAMERA_X_POS, 0);
    ram_w16(RAM_CAMERA_Y_POS, 0);
    ram_w16(RAM_CAMERA_X_POS_COPY, 0);
    ram_w16(RAM_CAMERA_Y_POS_COPY, 0);
    UploadCameraScroll();
    ClearMapLayouts();
    ClearSprites();
    EmptyTertiaryObjTable();
    ram_w32(RAM_TERTIARY_OBJ_TABLE, 0xC0000000u);
    ram_w32(RAM_TERTIARY_OBJ_TABLE + 4, 0x01B15Eu);
    ram_w32(RAM_TERTIARY_OBJ_TABLE + 0x80, 0xC0000000u);
    ram_w32(RAM_TERTIARY_OBJ_TABLE + 0x84, 0x01B276u);
    RunTertiaryObjs();
    VDPEnableVInterrupt();
    VDPEnableDisplay();
    ProcessFadeIn();
    for (;;) {
        WaitVBlankAndGamePause();
        if (ram_u8(RAM_JOYPAD_PRESSED_1) & 0x7F)
            break;
        RunTertiaryObjs();
        BuildSprites();
    }

    ram_w16(RAM_SCENE_ID, ram_u16(MONITOR_SAVED_CAM + 8));
    ProcessFadeOut();
    VDPDisableDisplay();
    VDPDisableVInterrupt();
    EmptyTertiaryObjTable();
    RunPrimaryObjs();
    ram_w16(RAM_CAMERA_X_POS, ram_u16(MONITOR_SAVED_CAM));
    ram_w16(RAM_CAMERA_Y_POS, ram_u16(MONITOR_SAVED_CAM + 2));
    ram_w16(RAM_CAMERA_X_POS_COPY, ram_u16(MONITOR_SAVED_CAM + 4));
    ram_w16(RAM_CAMERA_Y_POS_COPY, ram_u16(MONITOR_SAVED_CAM + 6));
    UploadCameraScroll();
    ram_w16(WINVARS, 0);
    ProcessSceneData();
    DrawFullMap();
    ram_w8(RAM_JOYPAD_HELD_1, 0);
    ram_w8(RAM_JOYPAD_PRESSED_1, 0);
    RunPrimaryObjs();
    RunSecondaryObjs();
    BuildSprites();
    VDPEnableVInterrupt();
    VDPEnableDisplay();
    ProcessFadeIn();
}

/* Colours the four palette entries at `at` (bytes into the buffer) as a
 * reached world. */
static void world_colours(uint32_t at)
{
    for (uint32_t i = 0; i < 8; i += 2)
        ram_w16(RAM_PALETTE_TABLE_BUFFER + at + i, bus_read16(WORLD_COLOURS + i));
}

/* loc_1B15E: the map, and its colours. */
void Obj_MonitorMap(uint32_t obj)
{
    if (ram_u16(obj + OBJ_ROUTINE) != 0)
        return;
    uint32_t p = MONITOR_PICTURE;
    uint16_t base = bus_read16(p);
    int w = bus_read16(p + 2) + 1, h = bus_read16(p + 4) + 1;
    p += 6;
    uint32_t row = RAM_MAP_LAYOUT_FG + 0x10C;
    for (int y = 0; y < h; y++, row += 0x80)
        for (int x = 0; x < w; x++, p += 2)
            ram_w16(row + (uint32_t)x * 2, (uint16_t)(base + bus_read16(p)));

    const uint32_t pal = RAM_PALETTE_TABLE_BUFFER;
    ram_w16(pal, 0);
    ram_w16(pal + 2, 0xCCC);
    ram_w16(pal + 4, 0xCCC);
    ram_w16(pal + 6, 0xCCC);
    world_colours(0x08);
    world_colours(0x48);
    ram_w16(pal + 0x50, 0x4AA);
    switch (ram_u16(RAM_GENERATION_INDEX)) {
    case 0:   /* Rhys: Landen only */
        break;
    case 1:   /* Ayn */
        world_colours(0x30);
        break;
    case 2:   /* Nial */
        world_colours(0x10);
        world_colours(0x18);
        ram_w16(obj + OBJ_ROUTINE, 4);
        CopyTargetPaletteTable(pal, 0, 0x40);
        QueueMapLayoutsToVRAM();
        return;
    default:  /* the third generation: everywhere */
        world_colours(0x10);
        world_colours(0x18);
        world_colours(0x28);
        world_colours(0x30);
        break;
    }
    world_colours(0x38);
    CopyTargetPaletteTable(pal, 0, 0x40);
    ram_w16(obj + OBJ_ROUTINE, 4);
    QueueMapLayoutsToVRAM();
}

/* loc_1B276: the party's place, scaled down onto its world, blinking. */
static uint32_t world_offsets(uint16_t scene)
{
    switch (scene) {
    case 0x002: case 0x1E6: case 0x1EA:            return MARK_OFFSETS + 4;
    case 0x004: case 0x00E: case 0x1E4: case 0x378: return MARK_OFFSETS + 8;
    case 0x006: return MARK_OFFSETS + 0x0C;
    case 0x008: return MARK_OFFSETS + 0x10;
    case 0x00A: return MARK_OFFSETS + 0x14;
    case 0x00C: return MARK_OFFSETS + 0x18;
    default:    return MARK_OFFSETS;   /* Landen ($000, $010, $1E8) and anywhere else */
    }
}

static void mark_draw(uint32_t obj)
{
    Obj_SpritePosOnScreenTest(obj);
    Obj_LoadSprite(obj);
}

static bool blink(uint32_t obj, uint16_t then)
{
    uint8_t c = (uint8_t)(ram_u8(obj + OBJ_FRAME_COUNTER) - 1);
    if (c == 0) {
        ram_w16(obj + OBJ_ROUTINE, then);
        c = 0x10;
    }
    ram_w8(obj + OBJ_FRAME_COUNTER, c);
    return true;
}

void Obj_MonitorMarker(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00: {
        uint32_t x = (uint16_t)(ram_u16(RAM_MAP_CONTROLS + OBJ_X_POS) - 0x80);
        uint32_t y = (uint16_t)(ram_u16(RAM_MAP_CONTROLS + OBJ_Y_POS) - 0x80);
        ram_w16(obj + MARK_X, (uint16_t)(x * 0x3A / 0xC00));
        ram_w16(obj + MARK_Y, (uint16_t)(y * 0x3A / 0x600));
        ram_w16(obj + OBJ_ROUTINE, 4);
        return;
    }
    case 0x04: {
        uint32_t t = world_offsets(ram_u16(MONITOR_SAVED_CAM + 8));
        ram_w16(obj + OBJ_X_POS, (uint16_t)(ram_u16(obj + MARK_X) + bus_read16(t) + 0x80 + 0x30));
        ram_w16(obj + OBJ_Y_POS, (uint16_t)(ram_u16(obj + MARK_Y) + bus_read16(t + 2) + 0x80 + 0x34));
        ram_w16(obj + OBJ_SPRITE_TYPE, 0x14);
        ram_w16(obj + OBJ_ART_TILE, 0);
        ram_w32(obj + OBJ_MAPPINGS, 0x02116Au);
        ram_w16(obj + OBJ_ROUTINE, 8);
        ram_w8(obj + OBJ_FRAME_COUNTER, 0x10);
        mark_draw(obj);
        return;
    }
    case 0x08:
        blink(obj, 0x0C);
        mark_draw(obj);
        return;
    default:
        blink(obj, 0x08);
        return;
    }
}
