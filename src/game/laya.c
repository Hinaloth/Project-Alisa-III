/*
 * laya.c - inside the Laya palaces (disasm: Obj_LayaPalaceTransition
 * $19CE2, Obj_Laya $19DC2, Obj_LayaTempleGuard $19F18,
 * Obj_LayaTempleOldMan $19F46).
 *
 * Obj_LayaPalace (obj_world.c) leaves the world in $FFFFD142 and the
 * palace's number in that world in $FFFFD143 when the party walks in.
 * In the palace, the door at the top leads on (with the Laya Pendant) and
 * the one at the bottom back out to the world map. World 7 is the hidden
 * palace in Aridia, where Laya herself waits.
 */
#include "game.h"
#include "rando.h"
#include "rom_addresses.h"

#define ITEM_LAYA_PNDT 0xAC0

#define RAM_PALACE_WORLD   0xFFFFD142u   /* byte; $D143 is the palace number */
#define RAM_PALACE_NEXT    0xFFFFD140u
#define HIDDEN_PALACE      7
#define SCENE_LAYA_PALACE  0xB6
#define EXIT_LOCATIONS     0x01A05Eu     /* LayanPalaceExitLocOffs */
#define CHEST_LAYA_PENDANT 0x2C
#define SFX_ESCAPIPE       0xBC
#define EVENT_LAYA_JOINED  0x4F
#define GEN_NIAL 2
#define GEN_ADAN 5

void Obj_BaseNPC(uint32_t obj);   /* obj_npc.c */

static bool in_box(uint16_t x1, uint16_t y1, uint16_t w, uint16_t h)   /* loc_19F7C */
{
    uint16_t px = ram_u16(RAM_MAP_CONTROLS + OBJ_X_POS), py = ram_u16(RAM_MAP_CONTROLS + OBJ_Y_POS);
    return (int16_t)((uint16_t)(x1 - px) ^ (uint16_t)(x1 + w - px)) < 0 &&
           (int16_t)((uint16_t)(y1 - py) ^ (uint16_t)(y1 + h - py)) < 0;
}

static bool at_inner_door(void) { return in_box(0x10F, 0x0F7, 0x22, 0x22); }   /* loc_19F68 */
static bool at_way_out(void)    { return in_box(0x107, 0x277, 0x32, 0x12); }   /* loc_19F52 */

static void leave_palace(uint32_t obj)   /* loc_19D7A */
{
    uint32_t t = EXIT_LOCATIONS + ram_u8(RAM_PALACE_WORLD) * 2u;
    t += bus_read16(t);
    ram_w16(RAM_SCENE_ID_SAVED, bus_read16(t));
    t += 2 + ram_u8(RAM_PALACE_WORLD + 1) * 6u;
    ram_w16(RAM_SCENE_X_POS, bus_read16(t));
    ram_w16(RAM_SCENE_Y_POS, bus_read16(t + 2));
    ram_w8(RAM_SCREEN_X_POS, bus_read8(t + 4));
    ram_w8(RAM_SCREEN_Y_POS, bus_read8(t + 5));
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 4);   /* scene reload */
    ram_w16(obj, 0);
}

void Obj_LayaPalaceTransition(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00:   /* arriving through the inner door: wait until off it */
        if (!at_inner_door())
            ram_w16(obj + OBJ_ROUTINE, 4);
        return;
    case 0x04:
        if (ram_u8(RAM_PALACE_WORLD) != HIDDEN_PALACE && at_inner_door()) {
            ram_w16(obj + OBJ_ROUTINE, 0);
            ram_bset(0xFFFFD008u, 3);   /* script */
            if (Rando_KeyItems() ? !Rando_HasKeyItem(ITEM_LAYA_PNDT)   /* the port */
                                 : !ram_u8(RAM_TREASURE_CHEST_FLAGS + CHEST_LAYA_PENDANT)) {
                ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)(0x02875A - ADDR_GameScript));
                return;
            }
            /* the Pendant opens the way to the next palace */
            ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)(0x0287AA - ADDR_GameScript));
            uint16_t next = ram_u16(RAM_PALACE_NEXT);
            ram_w16(RAM_PALACE_NEXT, ram_u16(RAM_PALACE_WORLD));
            ram_w16(RAM_PALACE_WORLD, next);
            ram_w16(RAM_SCENE_ID_SAVED, SCENE_LAYA_PALACE);
            ram_w16(RAM_SCENE_X_POS, 0x120);
            ram_w16(RAM_SCENE_Y_POS, 0x108);
            ram_w8(RAM_SCREEN_X_POS, 0);
            ram_w8(RAM_SCREEN_Y_POS, 0);
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 4);
            ram_w16(obj + OBJ_ROUTINE, 8);
            return;
        }
        if (at_way_out())
            leave_palace(obj);
        return;
    default:   /* after the message: a teleport sound */
        if (ram_btst(0xFFFFD008u, 3))
            return;
        ram_w16(obj, 0);
        UpdateSFX(SFX_ESCAPIPE);
        return;
    }
}

/* Laya, in the hidden palace (not in Adan's time, when she is his
 * mother): the screen scrolls up to her as she appears, and spoken to she
 * joins. Her portrait, script and sprite depend on the generation. */
#define LAYA_TALK_IDS  0x019F94u
#define LAYA_MAPPINGS  0x01A12Cu
#define LAYA_SCRIPTS   0x01A148u   /* ObjLaya_ScriptOffset */

static void laya_draw(uint32_t obj, bool solid)
{
    Obj_SpritePosOnScreenTest(obj);
    if (solid)
        Obj_SetCollisionData(obj);
    Obj_LoadSprite(obj);
}

void Obj_Laya(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00: {
        uint16_t gen = ram_u16(RAM_GENERATION_INDEX);
        if (ram_u8(RAM_PALACE_WORLD) != HIDDEN_PALACE || ram_u8(RAM_EVENT_FLAGS + EVENT_LAYA_JOINED) ||
            gen == GEN_ADAN || (Rando_Eras() && gen < GEN_NIAL)) {   /* the port: she joins nobody sooner */
            ram_w16(obj, 0);
            return;
        }
        ram_w8(obj + 0x37, bus_read8(LAYA_TALK_IDS + gen));
        ram_w16(obj + OBJ_SCRIPT_OFFS, bus_read16(LAYA_SCRIPTS + gen * 2u));
        ram_w32(obj + OBJ_MAPPINGS, bus_read32(LAYA_MAPPINGS + gen * 4u));
        ram_w16(obj + OBJ_SPRITE_TYPE, 8);
        ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        ram_w16(obj + OBJ_MAPPING_FRAME, 0);
        ram_w16(obj + OBJ_ART_TILE, 0x4000);
        ram_w8(obj + OBJ_FACING_DIR, 0xFF);
        ram_w16(obj + OBJ_X_POS, 0x120);
        ram_w16(obj + OBJ_Y_POS, 0x108);
        ram_w16(obj + OBJ_ROUTINE, 4);
        return;
    }
    case 0x04:   /* the party reaches the middle of the hall */
        if (ram_u16(RAM_MAP_CONTROLS + OBJ_Y_POS) == 0x138) {
            ram_bset(RAM_GLOBAL_STATUS_FLAGS, 2);   /* cutscene */
            ram_w16(RAM_CUTSCENE_JOYPAD_INPUT, 0);
            ram_w16(obj + OBJ_FRAME_COUNTER, 0x30);
            ram_w16(obj + OBJ_ROUTINE, 8);
        }
        return;
    case 0x08: {   /* the view scrolls up 48 pixels */
        uint8_t n = ram_u8(obj + OBJ_FRAME_COUNTER + 1);
        ram_w8(obj + OBJ_FRAME_COUNTER + 1, (uint8_t)(n - 1));
        if (n == 0) {
            ram_w16(obj + OBJ_ROUTINE, 0x0C);
            return;
        }
        ram_w16(0xFFFFD220u, 0x00FF);
        ScrollMap(obj);
        return;
    }
    case 0x0C: {   /* she appears */
        uint8_t c = (uint8_t)((ram_u8(obj + OBJ_FRAME_COUNTER) + 1) & 0x0F);
        ram_w8(obj + OBJ_FRAME_COUNTER, c);
        if (c == 0) {
            ram_w16(obj + OBJ_ROUTINE, 0x10);
            ram_bclr(RAM_GLOBAL_STATUS_FLAGS, 2);
        } else if (!(c & 1)) {
            return;
        }
        laya_draw(obj, false);
        return;
    }
    case 0x10:
        if (ram_btst(obj, 5)) {
            Obj_SpritePosOnScreenTest(obj);
            return;
        }
        if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, 5) && Obj_CheckTalkedTo(obj)) {
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_3, 1);
            Rando_StoryMembers(1);
            Rando_Meet(ram_u8(obj + 0x37));
            ram_w16(obj + OBJ_ROUTINE, 0x14);
        }
        laya_draw(obj, true);
        return;
    default:
        if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, 1)) {
            laya_draw(obj, true);
            return;
        }
        ram_w8(RAM_EVENT_FLAGS + EVENT_LAYA_JOINED, 0xFF);
        Rando_Joined("Laya's", true);
        ram_w8(RAM_TREASURE_CHEST_FLAGS + 0x5D, 0xFF);
        ram_w16(obj, 0);
        return;
    }
}

/* Palace guards: townspeople in some palaces in Nial's time (the list at
 * $1A120 holds the world/palace words). */
void Obj_LayaTempleGuard(uint32_t obj)
{
    if (ram_u16(RAM_GENERATION_INDEX) == GEN_NIAL) {
        uint32_t t = 0x01A120u;
        int16_t n = (int16_t)bus_read16(t);
        uint16_t here = ram_u16(RAM_PALACE_WORLD);
        for (t += 2; n >= 0; n--, t += 2)
            if (bus_read16(t) == here) {
                ram_w32(obj + OBJ_UPDATE_ADDR, ADDR_Obj_BaseNPC);
                Obj_BaseNPC(obj);
                return;
            }
    }
    ram_w16(obj, 0);
}

/* The old man of the hidden palace. */
void Obj_LayaTempleOldMan(uint32_t obj)
{
    if (ram_u8(RAM_PALACE_WORLD) != HIDDEN_PALACE) {
        ram_w16(obj, 0);
        return;
    }
    ram_w32(obj + OBJ_UPDATE_ADDR, ADDR_Obj_BaseNPC);
    Obj_BaseNPC(obj);
}
