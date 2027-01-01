/*
 * obj_scene.c - map exits (disasm: Obj_LoadSceneTransitions $245C,
 * Obj_SceneTransitions $25A2, loc_2594, loc_265E, loc_24D6).
 *
 * Each scene has a list of rectangles at Scene_TransitionDataOffs. When the
 * player stands inside one, the game reloads with the destination scene.
 * One entry is 16 bytes:
 *   long  x, y of the top-left corner (+$80 map pixels)
 *   word  destination scene, word x, word y (where the party appears)
 *   byte  width, byte height of the area
 *   byte  screen x, byte screen y (first visible block at the destination)
 *   byte  kind (index into the handler table at $277A)
 *   byte  parameter (stored at $2E)
 */
#include "game.h"
#include "rando.h"
#include "tweaks.h"
#include "rom_addresses.h"

#define ST_DEST_SCENE  0x20
#define ST_DEST_X      0x22
#define ST_DEST_Y      0x24
#define ST_WIDTH       0x26
#define ST_HEIGHT      0x27
#define ST_RIGHT       0x28
#define ST_BOTTOM      0x2A
#define ST_SCREEN_X    0x2C
#define ST_SCREEN_Y    0x2D
#define ST_PARAM       0x2E

#define RAM_ESCAPIPE_SCENE  0xFFFFD12Au   /* where Escapipe takes the party */
#define GSF2_SCENE_RELOAD   4
#define GSF4_CAN_ESCAPIPE   4

/* FindFreeSlotInSecObjTable. Like the original, returns the slot just past
 * the table when every one is taken. */
uint32_t FindFreeSlotInSecObjTable(void)
{
    uint32_t a = RAM_SECONDARY_OBJ_TABLE;
    for (int i = 0; i < SECONDARY_OBJ_COUNT && ram_u8(a); i++)
        a += OBJ_SIZE;
    return a;
}

/* Creates one exit object per entry for the current scene, then frees its
 * own slot. */
void Obj_LoadSceneTransitions(uint32_t obj)
{
    uint32_t list = ADDR_Scene_TransitionDataOffs + ram_u16(RAM_SCENE_ID);
    list += bus_read16(list);
    int16_t count = (int16_t)bus_read16(list);
    list += 2;
    for (int i = 0; i <= count; i++, list += 16) {
        uint32_t o = FindFreeSlotInSecObjTable();
        ram_w32(o, 0);
        ram_w8(o, 0xC0);
        ram_w32(o + OBJ_X_POS, bus_read32(list));
        ram_w16(o + ST_DEST_SCENE, bus_read16(list + 4));
        ram_w16(o + ST_DEST_X, bus_read16(list + 6));
        ram_w16(o + ST_DEST_Y, bus_read16(list + 8));
        ram_w8(o + ST_WIDTH, bus_read8(list + 10));
        ram_w8(o + ST_HEIGHT, bus_read8(list + 11));
        ram_w8(o + ST_SCREEN_X, bus_read8(list + 12));
        ram_w8(o + ST_SCREEN_Y, bus_read8(list + 13));
        ram_w32(o + OBJ_UPDATE_ADDR, bus_read32(ADDR_SceneTransitionKinds + bus_read8(list + 14) * 4u));
        ram_w16(o + ST_PARAM, bus_read8(list + 15));
    }
    ram_w16(obj, 0);
}

/* True while the map control object (the player) is inside the area
 * (loc_25D4's sign trick: x lies between left and right, y likewise). */
static bool player_inside(uint32_t obj)
{
    uint16_t px = ram_u16(RAM_MAP_CONTROLS + OBJ_X_POS), py = ram_u16(RAM_MAP_CONTROLS + OBJ_Y_POS);
    uint16_t l = (uint16_t)(ram_u16(obj + OBJ_X_POS) - px), r = (uint16_t)(ram_u16(obj + ST_RIGHT) - px);
    uint16_t t = (uint16_t)(ram_u16(obj + OBJ_Y_POS) - py), b = (uint16_t)(ram_u16(obj + ST_BOTTOM) - py);
    return ((uint16_t)((l ^ r) & (t ^ b))) & 0x8000;
}

/* loc_2600: go to the destination. Exits flagged with bit 7 of $01 lead
 * into dungeons and remember where Escapipe should bring the party back. */
static void take_exit(uint32_t obj)
{
    ram_w16(RAM_SCENE_ID_SAVED, ram_u16(obj + ST_DEST_SCENE));
    ram_w16(RAM_SCENE_X_POS, ram_u16(obj + ST_DEST_X));
    ram_w16(RAM_SCENE_Y_POS, ram_u16(obj + ST_DEST_Y));
    ram_w8(RAM_SCREEN_X_POS, ram_u8(obj + ST_SCREEN_X));
    ram_w8(RAM_SCREEN_Y_POS, ram_u8(obj + ST_SCREEN_Y));
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, GSF2_SCENE_RELOAD);
    if (ram_btst(obj + 1, 7)) {
        if (!ram_btst(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_CAN_ESCAPIPE)) {
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_CAN_ESCAPIPE);
            ram_w16(RAM_ESCAPIPE_SCENE, ram_u16(obj + ST_DEST_SCENE));
            ram_w16(RAM_ESCAPIPE_SCENE + 2, ram_u16(obj + ST_DEST_X));
            ram_w16(RAM_ESCAPIPE_SCENE + 4, ram_u16(obj + ST_DEST_Y));
            ram_w8(RAM_ESCAPIPE_SCENE + 6, ram_u8(obj + ST_SCREEN_X));
            ram_w8(RAM_ESCAPIPE_SCENE + 7, ram_u8(obj + ST_SCREEN_Y));
        }
    } else {
        ram_bclr(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_CAN_ESCAPIPE);
    }
    ram_w16(obj, 0);
}

void Obj_SceneTransitions(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0:   /* loc_25B2: work out the far corner */
        ram_w16(obj + ST_RIGHT, (uint16_t)(ram_u16(obj + OBJ_X_POS) + ram_u8(obj + ST_WIDTH)));
        ram_w16(obj + ST_BOTTOM, (uint16_t)(ram_u16(obj + OBJ_Y_POS) + ram_u8(obj + ST_HEIGHT)));
        ram_w16(obj + OBJ_ROUTINE, 4);
        break;
    case 4:   /* loc_25D4 */
        if (player_inside(obj))
            take_exit(obj);
        break;
    default:
        break;
    }
}

/* loc_2594: the dungeon-entrance kind; marks itself and becomes a plain exit. */
void Obj_SceneTransitionsDungeon(uint32_t obj)
{
    ram_bset(obj + 1, 7);
    ram_w32(obj + OBJ_UPDATE_ADDR, ADDR_Obj_SceneTransitions);
    Obj_SceneTransitions(obj);
}

/* ---- loc_265E: exits guarded by a treasure ------------------------------- */

/* Exits of this kind stay shut until a chest flag is set. While shut,
 * walking in pushes the party back a step and runs the script loc_285D8;
 * once open, the exit is taken and the script loc_28734 runs with the
 * row's item name. ST_PARAM picks the row of the table at loc_278A:
 * {chest flag, item id}. */
#define RAM_CHAR_NAME_SAVED   0xFFFFD480u
#define ADDR_TreasureExits    0x00278Au
#define SCRIPT_TREASURE_FOUND 0x028734u
#define SCRIPT_NOTHING_HERE   0x0285D8u

void Obj_SceneTransitionsTreasure(uint32_t obj)
{
    uint32_t row = ADDR_TreasureExits + (uint32_t)ram_u16(obj + ST_PARAM) * 4;
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0:   /* loc_2676: a dungeon exit; work out the far corner */
        ram_bset(obj + 1, 7);
        ram_w16(obj + ST_RIGHT, (uint16_t)(ram_u16(obj + OBJ_X_POS) + ram_u8(obj + ST_WIDTH)));
        ram_w16(obj + ST_BOTTOM, (uint16_t)(ram_u16(obj + OBJ_Y_POS) + ram_u8(obj + ST_HEIGHT)));
        ram_w16(obj + OBJ_ROUTINE, 4);
        break;
    case 4:   /* loc_26A2: open only once the chest flag is set */
        if (Rando_IsKeyItem(bus_read16(row + 2)) ? Rando_HasKeyItem(bus_read16(row + 2))
                                                 : ram_u8(RAM_TREASURE_CHEST_FLAGS + bus_read16(row)))
            ram_w16(obj + OBJ_ROUTINE, 8);
        else {
            ram_w16(obj + OBJ_ROUTINE, 12);
            Obj_SpritePosOnScreenTest(obj);
        }
        break;
    case 8:   /* loc_26CE */
        if (!player_inside(obj))
            break;
        take_exit(obj);
        ram_w32(RAM_CHAR_NAME_SAVED,
                ADDR_InventoryNameData + bus_read16(ADDR_InventoryData + 2 + bus_read16(row + 2)));
        ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)(SCRIPT_TREASURE_FOUND - ADDR_GameScript));
        ram_w8(RAM_MAP_CONTROLS + OBJ_FRAME_COUNTER, 0xFF);
        MainGame_GameScript();
        break;
    case 12:   /* loc_2710: still shut: step back out with a message */
        if (!player_inside(obj))
            break;
        ram_w16(RAM_SCENE_ID_SAVED, ram_u16(RAM_SCENE_ID));
        ram_w16(RAM_SCENE_X_POS, ram_u16(RAM_MAP_CONTROLS + OBJ_X_POS));
        ram_w16(RAM_SCENE_Y_POS, (uint16_t)(ram_u16(RAM_MAP_CONTROLS + OBJ_Y_POS) + 8));
        ram_w8(RAM_SCREEN_X_POS, ram_u8(0xFFFFD215u));
        ram_w8(RAM_SCREEN_Y_POS, ram_u8(0xFFFFD21Bu));
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, GSF2_SCENE_RELOAD);
        ram_bclr(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_CAN_ESCAPIPE);
        ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)(SCRIPT_NOTHING_HERE - ADDR_GameScript));
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 2);   /* run script */
        ram_w16(obj, 0);
        break;
    default:
        break;
    }
}

/* ---- loc_24D6: the exit where Wren becomes the Submersible ---------------- */

/* Only there once the Sub Parts chest (flag $3A) has been opened. Walking
 * in (on foot or not: it waits while the party rides) asks Wren to
 * transform into the Submersible, then runs two scripts (not on Laya's
 * world, where they don't apply) and is taken like any exit. */
#define CHEST_SUB_PARTS        0x3A
#define SCENE_LAYA_WORLD       0x00BA
#define RAM_WREN_INDEX         0xFFFFD138u   /* 2: the Submersible */
#define RAM_VEHICLE_X          0xFFFFD13Cu
#define RAM_VEHICLE_Y          0xFFFFD13Eu
#define SCRIPT_SUBMERSIBLE_1   0x02971Au
#define SCRIPT_SUBMERSIBLE_2   0x029748u
#define GSF4_WREN_TRANSFORM    1
#define GSF2_RUN_SCRIPT        2

void Obj_SceneTransitionsSubmersible(uint32_t obj)
{
    bool laya = ram_u16(RAM_SCENE_ID) == SCENE_LAYA_WORLD;
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0:   /* loc_24F2 */
        if (!Tweaks_HavePart(CHEST_SUB_PARTS)) {   /* the port: or in a bag */
            ram_w16(obj, 0);
            break;
        }
        ram_w16(obj + ST_RIGHT, (uint16_t)(ram_u16(obj + OBJ_X_POS) + ram_u8(obj + ST_WIDTH)));
        ram_w16(obj + ST_BOTTOM, (uint16_t)(ram_u16(obj + OBJ_Y_POS) + ram_u8(obj + ST_HEIGHT)));
        ram_w16(obj + OBJ_ROUTINE, 4);
        break;
    case 4:   /* loc_24FE: wait for the party (not while $C001 bit 3) */
        if (ram_btst(0xFFFFC001u, 3))
            break;
        if (player_inside(obj))
            ram_w16(obj + OBJ_ROUTINE, 8);
        break;
    case 8:   /* loc_253A */
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_WREN_TRANSFORM);
        ram_w16(RAM_WREN_INDEX, 2);
        ram_w16(RAM_VEHICLE_X, 0);   /* revision 1 */
        ram_w16(RAM_VEHICLE_Y, 0);
        ram_w16(obj + OBJ_ROUTINE, 12);
        break;
    case 12:   /* loc_2558 */
        if (!laya) {
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, GSF2_RUN_SCRIPT);
            ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)(SCRIPT_SUBMERSIBLE_1 - ADDR_GameScript));
        }
        ram_w16(obj + OBJ_ROUTINE, 16);
        break;
    case 16:   /* loc_2572: once that script is over, the second and the exit */
        if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_2, GSF2_RUN_SCRIPT))
            break;
        if (!laya) {
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, GSF2_RUN_SCRIPT);
            ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)(SCRIPT_SUBMERSIBLE_2 - ADDR_GameScript));
        }
        take_exit(obj);   /* loc_2600 */
        break;
    default:
        break;
    }
}
