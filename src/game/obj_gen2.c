/*
 * obj_gen2.c - characters of Nial's quest: Alair in the Divisia dungeon,
 * Ryan and Lune in the rebels' cave, and Lune in the Dahlia dungeon
 * (disasm: Obj_DivisiaDungnAlair $1345C, Obj_RebelCaveRyan $136F0,
 * Obj_RebelCaveLune $1379E, Obj_DahliaDungnLune $13850).
 *
 * The rebels' cave scene itself is run by Obj_RebelCaveCutscene
 * (cutscene.c); Ryan and Lune only watch its event flags to turn, appear
 * and leave.
 */
#include "game.h"
#include "rando.h"
#include "ui/f1menu.h"
#include "rom_addresses.h"

#define SPRMAP_RYAN            0x01E00Au
#define SPRMAP_LUNE            0x0206B4u
#define SPRMAP_MIUN_SIREN_ALAIR 0x01FC44u
#define TALK_ID                0x37      /* byte: portrait when spoken to */

#define EVENT_ALAIR_RESCUE           0x49
#define EVENT_REBEL_CAVE_LUNE        0x4A
#define EVENT_RYAN_TALKING_TO_LUNE   0x4B
#define EVENT_REBEL_CAVE_LUNE_GONE   0x4C
#define EVENT_RYAN_AFTER_LUNE        0x4D
#define EVENT_RYAN_JOINED            0x4E
#define EVENT_DAHLIA                 0x51
#define GEN_NIAL 2

static bool flag(uint8_t f) { return ram_u8(RAM_EVENT_FLAGS + f) != 0; }
static void next_routine(uint32_t obj) { ram_w16(obj + OBJ_ROUTINE, (uint16_t)(ram_u16(obj + OBJ_ROUTINE) + 4)); }
static bool talking(void) { return ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, 1); }

static void draw(uint32_t obj)
{
    Obj_SpritePosOnScreenTest(obj);
    Obj_LoadSprite(obj);
}

static void draw_solid(uint32_t obj)
{
    Obj_SpritePosOnScreenTest(obj);
    Obj_SetCollisionData(obj);
    Obj_LoadSprite(obj);
}

static void place(uint32_t obj, uint32_t mappings, uint16_t type, uint16_t art, uint8_t facing,
                  uint16_t x, uint16_t y, uint32_t script)
{
    ram_w32(obj + OBJ_MAPPINGS, mappings);
    ram_w16(obj + OBJ_SPRITE_TYPE, type);
    ram_w16(obj + OBJ_FRAME_COUNTER, 0);
    ram_w16(obj + OBJ_MAPPING_FRAME, 0);
    ram_w16(obj + OBJ_ART_TILE, art);
    ram_w8(obj + OBJ_FACING_DIR, facing);
    ram_w16(obj + OBJ_X_POS, x);
    ram_w16(obj + OBJ_Y_POS, y);
    ram_w16(obj + OBJ_SCRIPT_OFFS, (uint16_t)(script - ADDR_GameScript));
    next_routine(obj);
    draw(obj);
}

static void portrait_talk(uint8_t left, uint8_t right, uint16_t background, uint32_t script)
{
    ram_w8(0xFFFFD122u, left);
    ram_w8(0xFFFFD123u, right);
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_3, 1);
    ram_bset(0xFFFFD008u, 2);
    ram_w16(0xFFFFD158u, background);
    if (script)
        ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)(script - ADDR_GameScript));
}

static bool spoken_to(uint32_t obj)
{
    return ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, 5) && Obj_CheckTalkedTo(obj);
}

/* Alair, held in the Divisia dungeon: freed when Nial speaks to her. */
void Obj_DivisiaDungnAlair(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00:
        if (ram_u16(RAM_GENERATION_INDEX) != GEN_NIAL || flag(EVENT_ALAIR_RESCUE)) {
            ram_w16(obj, 0);
            return;
        }
        ram_w8(obj + TALK_ID, 4);
        place(obj, SPRMAP_MIUN_SIREN_ALAIR, 0x10, 0x6000, 2, 0x1B0, 0x228, 0x029468);
        return;
    case 0x04:
        if (ram_btst(obj, 5)) {
            Obj_SpritePosOnScreenTest(obj);
            return;
        }
        if (spoken_to(obj)) {
            ram_w8(RAM_EVENT_FLAGS + EVENT_ALAIR_RESCUE, 0xFF);
            portrait_talk(3, 0, 0x0C, 0x029468);
            next_routine(obj);
        }
        draw_solid(obj);
        return;
    default:
        if (talking())
            draw_solid(obj);
        else
            ram_w16(obj, 0);
        return;
    }
}

/* Ryan waits in the rebels' cave; he turns to Lune while she talks, faces
 * Nial again afterwards, and goes into the party at the end. */
void Obj_RebelCaveRyan(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00:
        if (Rando_NotHere(GEN_NIAL)) {
            ram_w16(obj, 0);
            return;
        }
        ram_w8(obj + TALK_ID, 3);
        place(obj, SPRMAP_RYAN, 8, 0x4000, 0xFF, 0x330, 0x258, 0x029556);
        return;
    case 0x04:
        if (flag(EVENT_RYAN_TALKING_TO_LUNE)) {
            ram_w8(obj + OBJ_FACING_DIR, 0);
            next_routine(obj);
        }
        break;
    case 0x08:
        if (flag(EVENT_RYAN_AFTER_LUNE)) {
            ram_w8(obj + OBJ_FACING_DIR, 2);
            next_routine(obj);
        }
        break;
    default:
        if (flag(EVENT_RYAN_JOINED)) {
            ram_w16(obj, 0);
            return;
        }
        break;
    }
    draw(obj);
}

/* Routines 8 and $10: blink for 16 frames (appearing, leaving). */
static void lune_blink(uint32_t obj)
{
    uint8_t c = (uint8_t)((ram_u8(obj + OBJ_FRAME_COUNTER) + 1) & 0x0F);
    ram_w8(obj + OBJ_FRAME_COUNTER, c);
    if (c == 0)
        next_routine(obj);
    if (!(c & 1))
        draw(obj);
}

void Obj_RebelCaveLune(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00:
        if (Rando_NotHere(GEN_NIAL)) {
            ram_w16(obj, 0);
            return;
        }
        place(obj, SPRMAP_LUNE, 0x10, 0x4000, 2, 0x330, 0x240, 0x0295E4);
        return;
    case 0x04:   /* not there yet */
        if (flag(EVENT_REBEL_CAVE_LUNE))
            next_routine(obj);
        return;
    case 0x08:
    case 0x10:
        lune_blink(obj);
        return;
    case 0x0C:
        if (flag(EVENT_REBEL_CAVE_LUNE_GONE))
            next_routine(obj);
        draw(obj);
        return;
    default:
        ram_w16(obj, 0);
        return;
    }
}

/* Lune at the end of the Dahlia dungeon: she fights Nial (scripted battle
 * 4), then two conversations, and Nial's quest ends with the choice of a
 * bride. */
void Obj_DahliaDungnLune(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00:
        if (Rando_NotHere(GEN_NIAL) || Rando_EraWed(2)) {   /* beaten, and married since */
            ram_w16(obj, 0);
            return;
        }
        place(obj, SPRMAP_LUNE, 0x10, 0x4000, 2, 0x110, 0x1E0, 0x02982C);
        return;
    case 0x04:
        if (ram_btst(obj, 5)) {
            Obj_SpritePosOnScreenTest(obj);
            return;
        }
        if (spoken_to(obj)) {
            portrait_talk(1, 0, 0x0B, 0);
            ram_bset(0xFFFFD00Au, 0);
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 1);
            ram_w16(0xFFFFD31Cu, 0x40);
            next_routine(obj);
        }
        break;
    case 0x08:
        if (ram_btst(0xFFFFD00Au, 0))
            break;
        Rando_BossBeaten(RANDO_LUNE);
        portrait_talk(1, 4, 0x0B, 0x0298E8);
        ram_bset(0xFFFFD009u, 4);   /* the next conversation follows straight on */
        ram_w8(obj + OBJ_FRAME_COUNTER, 0);
        next_routine(obj);
        break;
    case 0x0C:
        if (talking())
            break;
        portrait_talk(1, 0, 0x0B, 0x0299F8);
        ram_bset(0xFFFFD009u, 5);
        ram_bset(0xFFFFD009u, 4);
        ram_w8(obj + OBJ_FRAME_COUNTER, 0);
        next_routine(obj);
        break;
    case 0x10:
        next_routine(obj);
        ram_w8(RAM_EVENT_FLAGS + EVENT_DAHLIA, 0xFF);
        ram_bset(0xFFFFD009u, 5);
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_4, 3);   /* choosing a bride */
        break;
    default:
        break;
    }
    draw_solid(obj);
}

/* ===== Third generation ======================================================
 * Kara waiting in Dahlia (Obj_SeanDahliaKara $13AB0, Obj_AdanDahliaKara
 * $13AC8, Obj_AronDahliaKara $13AE0 and the unused Obj_KaraUnused $13A98),
 * the Siren on Sage Isle (Obj_SageIsleSiren $13C24) and Miun
 * (Obj_Miun $13D2A). */

void Obj_BaseNPC(uint32_t obj);               /* obj_npc.c */
void Obj_EventTreasureChest(uint32_t obj);    /* obj_chest.c */

#define SPRMAP_KARA_WARRIOR  0x01E014u
#define EVENT_KARA_UNUSED    0x68
#define EVENT_WARRIOR_KARA   0x88
#define EVENT_PRINCESS_KARA  0xA8
#define EVENT_ARON_QUEST2    0xC1
#define EVENT_ORAKIO_SWORD   0xE3
#define EVENT_MIUN           0xE4
#define EVENT_SIREN_SAGE     0xE5
#define BACKGROUNDS_BY_GEN   0x013E48u   /* portrait backgrounds, Sean's time on */
#define GEN_SEAN 3

/* Kara: spoken to, she joins the party; `joined` is the flag set after. */
static void kara(uint32_t obj, uint8_t talk_id, uint32_t mappings, uint32_t script, uint8_t joined)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00:
        if (joined && flag(joined)) {
            ram_w16(obj, 0);
            return;
        }
        ram_w8(obj + TALK_ID, talk_id);
        place(obj, mappings, 8, 0x4000, 2, 0x290, 0xE0, script);
        return;
    case 0x04:
        if (ram_btst(obj, 5)) {
            Obj_SpritePosOnScreenTest(obj);
            return;
        }
        if (spoken_to(obj)) {
            ram_w8(0xFFFFD122u, 0);
            ram_w8(0xFFFFD123u, ram_u8(obj + TALK_ID));
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_3, 1);
            Rando_StoryMembers(1);
            Rando_Meet(4);
            next_routine(obj);
        }
        draw_solid(obj);
        return;
    case 0x08:
        if (talking())
            draw_solid(obj);
        else
            next_routine(obj);
        return;
    default:
        if (joined)
            ram_w8(RAM_EVENT_FLAGS + joined, 0xFF);
        ram_w16(obj, 0);
        return;
    }
}

void Obj_KaraUnused(uint32_t obj)     { kara(obj, 4, SPRMAP_KARA_WARRIOR, 0x02FC74, EVENT_KARA_UNUSED); }
void Obj_SeanDahliaKara(uint32_t obj) { kara(obj, 4, SPRMAP_KARA_WARRIOR, 0x02FC74, EVENT_WARRIOR_KARA); }
void Obj_AdanDahliaKara(uint32_t obj) { kara(obj, 4, SPRMAP_KARA_WARRIOR, 0x02FDEC, EVENT_PRINCESS_KARA); }

/* In Aron's time the same spot holds someone drawn with Ryan's sprite who
 * only stands there, gone once Aron's quest has really begun. */
void Obj_AronDahliaKara(uint32_t obj)
{
    if (flag(EVENT_ARON_QUEST2)) {
        ram_w16(obj, 0);
        return;
    }
    if (ram_u16(obj + OBJ_ROUTINE) == 0) {
        ram_w8(obj + TALK_ID, 3);
        place(obj, SPRMAP_RYAN, 8, 0x4000, 2, 0x290, 0xE0, 0x02FDEC);
        return;
    }
    draw_solid(obj);
}

static bool third_generation(void) { return ram_u16(RAM_GENERATION_INDEX) >= GEN_SEAN; }
static uint16_t generation_background(void)
{
    return bus_read16(BACKGROUNDS_BY_GEN + (third_generation() ? ram_u16(RAM_GENERATION_INDEX) - GEN_SEAN : 0u) * 2);
}

/* After the talk, both leave a chest behind in their place. */
static void become_event_chest(uint32_t obj, uint8_t id)
{
    ram_w8(RAM_TREASURE_CHEST_FLAGS + id, 0xFF);
    ram_w16(obj, (uint16_t)(0xC000 | id));
    ram_w16(obj + OBJ_ROUTINE, 0);
    ram_w32(obj + OBJ_UPDATE_ADDR, ADDR_Obj_EventTreasureChest);
    Obj_EventTreasureChest(obj);
}

void Obj_SageIsleSiren(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00:
        if (flag(EVENT_SIREN_SAGE) || !third_generation()) {   /* the port's Randomizer: he can be got to sooner */
            ram_w16(obj, 0);
            return;
        }
        place(obj, SPRMAP_MIUN_SIREN_ALAIR, 0x10, 0x4000, 2, 0x650, 0x358, 0x02F62A);
        return;
    case 0x04:
        if (ram_btst(obj, 5)) {
            Obj_SpritePosOnScreenTest(obj);
            return;
        }
        if (spoken_to(obj)) {
            portrait_talk(0, 2, generation_background(), 0);
            ram_w8(RAM_EVENT_FLAGS + EVENT_SIREN_SAGE, 0xFF);
            next_routine(obj);
        }
        draw_solid(obj);
        return;
    default:
        if (talking()) {
            draw_solid(obj);
            return;
        }
        ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)(0x02F6EA - ADDR_GameScript));
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 2);
        become_event_chest(obj, 0x59);
        return;
    }
}

/* Miun: an ordinary townsperson until the Orakio sword is found; then she
 * talks with the party and leaves a chest. */
void Obj_Miun(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00:
        if (flag(EVENT_MIUN)) {
            ram_w16(obj, 0);
            return;
        }
        if (!flag(EVENT_ORAKIO_SWORD) || !third_generation()) {
            ram_w16(obj + OBJ_FRAME_COUNTER, 0);
            ram_w16(obj + OBJ_MAPPING_FRAME, 0);
            ram_w32(obj + OBJ_MAPPINGS, SPRMAP_MIUN_SIREN_ALAIR);
            ram_w16(obj + OBJ_SPRITE_TYPE, 0x10);
            ram_w16(obj + OBJ_ART_TILE, 0x4000);
            ram_w16(obj + OBJ_X_POS, 0x720);
            ram_w16(obj + OBJ_Y_POS, 0x250);
            ram_w8(obj + OBJ_FACING_DIR, 2);
            ram_w16(obj + OBJ_SCRIPT_OFFS, (uint16_t)(0x02F700 - ADDR_GameScript));
            ram_w32(obj + OBJ_UPDATE_ADDR, ADDR_Obj_BaseNPC);
            ram_w16(obj + 0x30, 0x24);
            return;
        }
        place(obj, SPRMAP_MIUN_SIREN_ALAIR, 0x10, 0x4000, 2, 0x720, 0x250, 0x02F700);
        return;
    case 0x04:
        if (ram_btst(obj, 5)) {
            Obj_SpritePosOnScreenTest(obj);
            return;
        }
        if (spoken_to(obj)) {
            portrait_talk(0, 1, generation_background(), 0);
            if (flag(EVENT_ORAKIO_SWORD)) {
                ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)(0x02F75A - ADDR_GameScript));
                ram_w8(RAM_EVENT_FLAGS + EVENT_MIUN, 0xFF);
                next_routine(obj);
            }
        }
        draw_solid(obj);
        return;
    default:
        if (talking()) {
            draw_solid(obj);
            return;
        }
        become_event_chest(obj, 0x57);
        return;
    }
}

/* ---- the Orakio sword in Lashute (Obj_OrakioSword $13F64, its grave
 * Obj_OrakioSwordGrave $14050) ------------------------------------------------
 * Stepping onto it (by the Wren position the original tests), the first
 * member with room takes the sword; then the ground shakes and Lashute's
 * music starts. With every bag full the party is told so, and it can come
 * back. */
#define SPRMAP_ORAKIO_SWORD 0x021A84u
#define SPRMAP_SWORD_GRAVE  0x021A8Cu
#define ITEM_ORAKIO_SWORD   0x110
#define MUSIC_LASHUTE       0x9C

static bool on_sword(uint32_t obj)   /* loc_140A6 */
{
    uint16_t x = ram_u16(obj + OBJ_X_POS), y = ram_u16(obj + OBJ_Y_POS);
    uint16_t wx = ram_u16(0xFFFFD13Cu), wy = ram_u16(0xFFFFD13Eu);
    if ((int16_t)(((uint16_t)((x - 4) - (wx + 8))) ^ (uint16_t)((x + 4) - (wx - 8))) >= 0)
        return false;
    return (int16_t)(((uint16_t)((y - 0x20) - wy)) ^ (uint16_t)(y - (wy - 0x10))) < 0;
}

static void ground_draw(uint32_t obj)
{
    Obj_SpritePosOnScreenTest(obj);
    Obj_LoadSpriteBehind(obj);
}

void Obj_OrakioSword(uint32_t obj)
{
    if (ram_btst(obj, 5)) {
        Obj_SpritePosOnScreenTest(obj);
        return;
    }
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00:
        if (flag(EVENT_ORAKIO_SWORD)) {
            ram_w16(obj, 0);
            return;
        }
        ram_w16(obj + 0x24, ram_u8(obj + OBJ_SUBTYPE));   /* kept as in the original */
        ram_w16(obj + OBJ_X_POS, 0x1F3);
        ram_w16(obj + OBJ_Y_POS, 0x228);
        ram_w16(obj + OBJ_SPRITE_TYPE, 0x14);
        ram_w32(obj + OBJ_MAPPINGS, SPRMAP_ORAKIO_SWORD);
        ram_w16(obj + OBJ_ART_TILE, 0x4000);
        ram_w16(obj + OBJ_ROUTINE, 4);
        /* fallthrough */
    case 0x04:
        if (on_sword(obj)) {
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 2);
            if (Rando_Weapons()) {   /* the port's Randomizer: as from a chest */
                bool taken = TakeFoundItem(Rando_SwordContents());
                if (taken)
                    ram_w8(RAM_EVENT_FLAGS + EVENT_ORAKIO_SWORD, 0xFF);
                ram_w16(obj + OBJ_ROUTINE, taken ? 0x0C : 8);
                ground_draw(obj);
                return;
            }
            int member = FindInventoryRoom();
            if (member < 0) {
                ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)(0x0286CE - ADDR_GameScript));
                ram_w16(obj + OBJ_ROUTINE, 8);
            } else {
                AddItemTo(member, ITEM_ORAKIO_SWORD);
                ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)(0x02F506 - ADDR_GameScript));
                ram_w8(RAM_EVENT_FLAGS + EVENT_ORAKIO_SWORD, 0xFF);
                ram_w16(obj + OBJ_ROUTINE, 0x0C);
            }
        }
        ground_draw(obj);
        return;
    case 0x08:   /* wait until stepped off */
        if (!on_sword(obj))
            ram_w16(obj + OBJ_ROUTINE, 4);
        ground_draw(obj);
        return;
    case 0x0C:   /* the message first */
        if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_2, 2)) {
            ground_draw(obj);
            return;
        }
        ram_w16(obj + OBJ_ROUTINE, 0x10);
        ram_w16(obj + 0x1E, 1);
        ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        return;
    default: {   /* the ground shakes */
        uint8_t c = (uint8_t)((ram_u8(obj + OBJ_FRAME_COUNTER) + 1) & 0x1F);
        ram_w8(obj + OBJ_FRAME_COUNTER, c);
        if (c) {
            uint16_t d = (uint16_t)-ram_u16(obj + 0x1E);
            ram_w16(obj + 0x1E, d);
            ram_w16(RAM_CAMERA_X_POS, (uint16_t)(ram_u16(RAM_CAMERA_X_POS) + d));
            ram_w16(RAM_CAMERA_X_POS_COPY, (uint16_t)(ram_u16(RAM_CAMERA_X_POS_COPY) + d));
            return;
        }
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 2);
        ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)(0x02F568 - ADDR_GameScript));
        ram_w16(obj, 0);
        UpdateSoundQueue(MUSIC_LASHUTE);
        return;
    }
    }
}

void Obj_OrakioSwordGrave(uint32_t obj)
{
    if (ram_btst(obj, 5)) {
        Obj_SpritePosOnScreenTest(obj);
        return;
    }
    if (ram_u16(obj + OBJ_ROUTINE) == 0) {
        ram_w16(obj + 0x24, ram_u8(obj + OBJ_SUBTYPE));   /* kept as in the original */
        ram_w16(obj + OBJ_X_POS, 0x1F0);
        ram_w16(obj + OBJ_Y_POS, 0x240);
        ram_w16(obj + OBJ_SPRITE_TYPE, 0x14);
        ram_w32(obj + OBJ_MAPPINGS, SPRMAP_SWORD_GRAVE);
        ram_w16(obj + OBJ_ART_TILE, 0x4000);
        ram_w16(obj + OBJ_ROUTINE, 4);
    }
    ground_draw(obj);
}

/* ---- the last battles (Obj_LashuteRulakir $144BA, Obj_ChestDarkForce
 * $145DA) -------------------------------------------------------------------
 * Rulakir waits on his throne in Lashute; once the party holds Nei's
 * weapons he fights (scripted battle 5), speaks, and blinks away. The
 * chest at the end holds Dark Force itself: opening it starts that battle
 * (the D008 bit 1 battle). */
#define SPRMAP_DAHLIA_KING   0x020584u
#define SPRMAP_DARK_FORCE_CHEST 0x021404u
#define EVENT_NEI_WEAPONS    0xE7
#define EVENT_RULAKIR_DEFEATED 0xE8
#define EVENT_DARK_FORCE     0xEA
#define MUSIC_DARK_FORCE     0xA1

void Obj_LashuteRulakir(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00:
        if (flag(EVENT_RULAKIR_DEFEATED)) {
            ram_w16(obj, 0);
            return;
        }
        place(obj, SPRMAP_DAHLIA_KING, 0x10, 0x6000, 3, 0xF0, 0xC0, 0x02BE76);
        return;
    case 0x04:
        if (ram_btst(obj, 5)) {
            Obj_SpritePosOnScreenTest(obj);
            return;
        }
        if (spoken_to(obj) && flag(EVENT_NEI_WEAPONS)) {
            ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)(0x02F7CC - ADDR_GameScript));
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 2);
            ram_bset(0xFFFFD00Au, 0);
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 1);
            ram_w16(0xFFFFD31Cu, 0x50);
            next_routine(obj);
        }
        draw_solid(obj);
        return;
    case 0x08:   /* after the battle */
        if (ram_btst(0xFFFFD00Au, 0)) {
            draw_solid(obj);
            return;
        }
        Rando_BossBeaten(RANDO_RULAKIR);
        ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)(0x02F85C - ADDR_GameScript));
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 2);
        ram_w8(obj + OBJ_FRAME_COUNTER, 0);
        next_routine(obj);
        draw(obj);
        return;
    case 0x0C:
        if (!talking()) {
            next_routine(obj);
            ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        }
        draw(obj);
        return;
    default: {   /* blinks away */
        uint8_t c = (uint8_t)((ram_u8(obj + OBJ_FRAME_COUNTER) + 1) & 0x0F);
        ram_w8(obj + OBJ_FRAME_COUNTER, c);
        if (c == 0) {
            ram_w8(RAM_EVENT_FLAGS + EVENT_RULAKIR_DEFEATED, 0xFF);
            ram_w16(obj, 0);
        } else if (!(c & 1)) {
            draw(obj);
        }
        return;
    }
    }
}

void Obj_ChestDarkForce(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00:
        if (flag(EVENT_DARK_FORCE)) {
            ram_w16(obj, 0);
            return;
        }
        ram_w32(obj + OBJ_MAPPINGS, SPRMAP_DARK_FORCE_CHEST);
        ram_w16(obj + OBJ_SPRITE_TYPE, 4);
        ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        ram_w16(obj + OBJ_MAPPING_FRAME, 0);
        ram_w16(obj + OBJ_ART_TILE, 0x4000);
        ram_w16(obj + OBJ_SCRIPT_OFFS, (uint16_t)(0x0286B4 - ADDR_GameScript));
        ram_w16(obj + OBJ_X_POS, 0x630);
        ram_w16(obj + OBJ_Y_POS, 0x1A0);
        ram_w16(obj + OBJ_ROUTINE, 4);
        break;
    case 0x04:
        if (ram_btst(obj, 5)) {
            Obj_SpritePosOnScreenTest(obj);
            return;
        }
        if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, 5) && Obj_IsFacedByPlayer(obj)) {
            if (Rando_StoryItems() &&   /* the port's Randomizer */
                !(Rando_StoryFound(RANDO_MEGIDO) && Rando_StoryFound(RANDO_GRANTZ))) {
                ram_bclr(RAM_GLOBAL_STATUS_FLAGS_3, 5);
                ram_w16(RAM_SCRIPT_OFFSET, SCRIPT_NONE);
                f1menu_notice("Sealed: needs Megido and Grantz");
                break;
            }
            ram_w8(RAM_EVENT_FLAGS + EVENT_DARK_FORCE, 0xFF);
            ram_bset(0xFFFFD008u, 1);
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 1);
            ram_w16(obj + OBJ_MAPPING_FRAME, (uint16_t)(ram_u16(obj + OBJ_MAPPING_FRAME) + 2));   /* lid open */
            ram_w16(obj + OBJ_ROUTINE, 8);
            UpdateSFX(MUSIC_DARK_FORCE);
        }
        break;
    default:   /* the original's jump table runs into the init here, which
                * removes the chest now that the flag is set */
        ram_w16(obj, 0);
        return;
    }
    draw_solid(obj);
}
