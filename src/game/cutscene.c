/*
 * cutscene.c - scripted walks (disasm: Obj_RhysMaiaWeddingCutscene $11BFE
 * and its siblings $11C16, $11C2E, $11C46).
 *
 * While bit 2 of global_status_flags is set the map controls take their
 * input from cutscene_joypad_input instead of the pad. A cutscene object
 * feeds that input from a list of byte pairs:
 *   n, buttons   hold `buttons` for n * 8 frames (n = 1..$7F)
 *   0, s         show line s of CutsceneScriptOffsets (0: a portrait scene)
 *   $80+         end
 * Text boxes auto scroll during cutscenes; event flag 2 counts the lines
 * shown, which other actors (Maia, the dragon...) watch to know when to act.
 */
#include "game.h"
#include "rando.h"
#include "rom_addresses.h"

#define CS_POS          0x20   /* long: position in the list */
#define CS_TIMER        0x24   /* byte */
#define EVENT_FLAG_CUTSCENE_STEPS 2
#define EVENT_FLAG_LANDEN_PRISON  4

/* Routines 4 and 8 of every cutscene object: runs the list, and moves on
 * to routine $C at its end. */
static void cutscene_list(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x04: { /* loc_11C94: next command */
        uint32_t p = ram_u32(obj + CS_POS);
        uint8_t n = bus_read8(p);
        if (n & 0x80) {
            ram_w16(obj + OBJ_ROUTINE, 0x0C);
            return;
        }
        if (n == 0) {
            uint8_t line = bus_read8(p + 1);
            ram_w32(obj + CS_POS, p + 2);
            ram_w16(RAM_SCRIPT_OFFSET, bus_read16(ADDR_CutsceneScriptOffsets + line * 2u));
            ram_w8(RAM_EVENT_FLAGS + EVENT_FLAG_CUTSCENE_STEPS,
                   (uint8_t)(ram_u8(RAM_EVENT_FLAGS + EVENT_FLAG_CUTSCENE_STEPS) + 1));
            if (line != 0) {
                MainGame_GameScript();
            } else {   /* loc_11CC8: the dialogue screen with portraits */
                ram_w8(0xFFFFD122u, 3);
                ram_w8(0xFFFFD123u, 0);
                ram_bset(RAM_GLOBAL_STATUS_FLAGS_3, 1);
                ram_bset(0xFFFFD008u, 2);
                ram_w16(0xFFFFD158u, 7);
            }
            return;
        }
        ram_w8(obj + CS_TIMER, (uint8_t)(n << 3));
        ram_w8(RAM_CUTSCENE_JOYPAD_INPUT, bus_read8(p + 1));
        ram_w32(obj + CS_POS, p + 2);
        ram_w16(obj + OBJ_ROUTINE, 8);
    }
        /* fallthrough */
    case 0x08: { /* loc_11CFA: hold the input */
        uint8_t t = (uint8_t)(ram_u8(obj + CS_TIMER) - 1);
        ram_w8(obj + CS_TIMER, t);
        if (t == 0)
            ram_w16(obj + OBJ_ROUTINE, 4);
        return;
    }
    default:
        return;
    }
}

static void cutscene(uint32_t obj, uint32_t list, bool locks_prison)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00:   /* loc_11C7C */
        ram_bset(RAM_SCRIPT_FLAGS, 7);   /* auto scroll */
        ram_w8(RAM_EVENT_FLAGS + EVENT_FLAG_CUTSCENE_STEPS, 0);
        ram_w32(obj + CS_POS, list);
        ram_w16(obj + CS_TIMER, 0);
        ram_w16(obj + OBJ_ROUTINE, 4);
        return;
    case 0x04:
    case 0x08:
        cutscene_list(obj);
        return;
    case 0x0C:   /* loc_11D06 / loc_11D0A: hand control back */
        if (locks_prison)
            ram_w8(RAM_EVENT_FLAGS + EVENT_FLAG_LANDEN_PRISON, 0xFF);
        ram_bclr(RAM_GLOBAL_STATUS_FLAGS, 2);
        ram_w16(RAM_CUTSCENE_JOYPAD_INPUT, 0);
        ram_bclr(RAM_SCRIPT_FLAGS, 7);
        ram_bclr(RAM_MAP_CONTROLS + 1, 5);
        ram_bclr(RAM_MAP_CONTROLS + 1, 6);
        ram_bclr(RAM_PRIMARY_OBJ_TABLE, 4);
        ram_w16(obj, 0);
        return;
    default:
        return;
    }
}

void Obj_RhysMaiaWeddingCutscene(uint32_t obj) { cutscene(obj, ADDR_CutsceneData_RhysMarriage, false); }
void Obj_LandenWalkToPrisonCutscene(uint32_t obj) { cutscene(obj, ADDR_CutsceneData_LandenWalkToPrison, true); }
void Obj_RhysPrisonEscapeCutscene(uint32_t obj) { cutscene(obj, ADDR_CutsceneData_RhysPrisonEscape, false); }
void Obj_RhysEscapeTechShopCutscene(uint32_t obj) { cutscene(obj, ADDR_CutsceneData_RhysEscapeTechShop, false); }

/* ---- the second generation's first steps (disasm: Obj_AynQuestStart
 * $12892, loc_13304 for Nial) ------------------------------------------------
 * The hero walks to Rhys's throne, then talks with his father (portraits
 * Rhys and the hero over background `background`), and the companions
 * join: party_members_num goes up by 2. */

typedef struct {
    uint32_t list, script;
    uint8_t background, talked_flag, started_flag;
} HeroIntro;

#define ADDR_Cutscene_AynIntro  0x03ED62u
#define ADDR_Cutscene_NialIntro 0x03ED86u

static void hero_intro(uint32_t obj, const HeroIntro *h)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00:
        ram_w32(obj + CS_POS, h->list);
        ram_w16(obj + CS_TIMER, 0);
        ram_w16(obj + OBJ_ROUTINE, 4);
        return;
    case 0x04:
    case 0x08:
        cutscene_list(obj);
        return;
    case 0x0C:
        ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)(h->script - ADDR_GameScript));
        ram_w8(0xFFFFD122u, 3);
        ram_w8(0xFFFFD123u, 0);
        ram_w16(obj + OBJ_ROUTINE, 0x10);
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_3, 1);   /* portrait conversation */
        ram_bset(0xFFFFD008u, 2);
        ram_w16(0xFFFFD158u, h->background);
        ram_w8(RAM_EVENT_FLAGS + h->talked_flag, 0xFF);
        Rando_StoryMembers(2);
        return;
    case 0x10:
        if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, 1))
            return;
        ram_w8(RAM_EVENT_FLAGS + h->started_flag, 0xFF);
        ram_w16(RAM_CUTSCENE_JOYPAD_INPUT, 0);
        ram_w16(obj, 0);
        return;
    default:
        return;
    }
}

void Obj_AynQuestStart(uint32_t obj)
{
    static const HeroIntro h = { ADDR_Cutscene_AynIntro, 0x028A3A, 8, 0x21, 0x22 };
    hero_intro(obj, &h);
}

void Obj_NialQuestStart(uint32_t obj)
{
    static const HeroIntro h = { ADDR_Cutscene_NialIntro, 0x0293DC, 0x0A, 0x41, 0x42 };
    hero_intro(obj, &h);
}

/* ---- Obj_LandenDragon ($11D30) --------------------------------------------
 * The dragon that carries Maia off. It waits for the second line of the
 * wedding, then flies along a path (count, dx, dy, scroll x, scroll y per
 * entry; the camera follows through loc_740A), waits for the third line,
 * marks Maia as taken and blinks away. */

#define DRAGON_PATH     0x38   /* long */
#define DRAGON_DX       0x1E
#define DRAGON_DY       0x20
#define DRAGON_SCROLL   0x30   /* word: scroll x and y bytes for loc_740A */
#define EVENT_FLAG_MAIA_KIDNAPPED 3
#define MUSIC_ANGER     0xA0

static void dragon_draw(uint32_t obj)   /* loc_11DFE */
{
    uint8_t t = (uint8_t)(ram_u8(obj + 0x0D) + 1);   /* loc_11E52: wing flaps */
    ram_w8(obj + 0x0D, t);
    ram_w8(obj + OBJ_MAPPING_FRAME + 1, (uint8_t)(t >> 2));
    ScrollMap(obj);
    Obj_SpritePosOnScreenTest(obj);
    Obj_LoadSpriteInFront(obj);
}

/* loc_11DAA / loc_11DDE: routine `read` takes the next path entry,
 * routine `read` + 4 flies it; at the end of the path the routine moves
 * on to `read` + 8. */
static void dragon_fly(uint32_t obj, uint16_t read)
{
    if (ram_u16(obj + OBJ_ROUTINE) == read) {
        uint32_t p = ram_u32(obj + DRAGON_PATH);
        uint8_t n = bus_read8(p);
        ram_w8(obj + OBJ_FRAME_COUNTER, n);
        if (n & 0x80) {
            ram_w8(obj + OBJ_FRAME_COUNTER, 0);
            ram_w16(obj + OBJ_ROUTINE, (uint16_t)(read + 8));
            dragon_draw(obj);
            return;
        }
        ram_w16(obj + DRAGON_DX, (uint16_t)(int16_t)(int8_t)bus_read8(p + 1));
        ram_w16(obj + DRAGON_DY, (uint16_t)(int16_t)(int8_t)bus_read8(p + 2));
        ram_w8(obj + DRAGON_SCROLL, bus_read8(p + 3));
        ram_w8(obj + DRAGON_SCROLL + 1, bus_read8(p + 4));
        ram_w32(obj + DRAGON_PATH, p + 5);
        ram_w16(obj + OBJ_ROUTINE, (uint16_t)(read + 4));
    }
    ram_w16(obj + OBJ_X_POS, (uint16_t)(ram_u16(obj + OBJ_X_POS) + ram_u16(obj + DRAGON_DX)));
    ram_w16(obj + OBJ_Y_POS, (uint16_t)(ram_u16(obj + OBJ_Y_POS) + ram_u16(obj + DRAGON_DY)));
    ram_w16(0xFFFFD220u, ram_u16(obj + DRAGON_SCROLL));
    uint8_t c = (uint8_t)(ram_u8(obj + OBJ_FRAME_COUNTER) - 1);
    ram_w8(obj + OBJ_FRAME_COUNTER, c);
    if (c == 0)
        ram_w16(obj + OBJ_ROUTINE, read);
    dragon_draw(obj);
}

void Obj_LandenDragon(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00:
        ram_w16(obj + OBJ_X_POS, 0x330);
        ram_w16(obj + OBJ_Y_POS, 0x110);
        ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        ram_w32(obj + OBJ_MAPPINGS, ADDR_SprMap_LandenDragon);
        ram_w16(obj + OBJ_ART_TILE, 0x4000);
        ram_w16(obj + OBJ_SPRITE_TYPE, 4);
        ram_w16(obj + DRAGON_DX, 0xFFFE);
        ram_w16(obj + DRAGON_DY, 1);
        ram_w16(obj + OBJ_MAPPING_FRAME, 0);
        ram_w32(obj + DRAGON_PATH, ADDR_LandenDragonPath);
        ram_w16(obj + OBJ_ROUTINE, 4);
        return;
    case 0x04:   /* hidden until the second line */
        if (ram_u8(RAM_EVENT_FLAGS + EVENT_FLAG_CUTSCENE_STEPS) >= 2) {
            ram_w16(obj + OBJ_ROUTINE, 8);
            UpdateSoundQueue(MUSIC_ANGER);
        }
        return;
    case 0x08:
    case 0x0C:
        dragon_fly(obj, 0x08);
        return;
    case 0x10:   /* wait for the third line, then take Maia */
        if (ram_u8(RAM_EVENT_FLAGS + EVENT_FLAG_CUTSCENE_STEPS) >= 3) {
            uint8_t c = (uint8_t)((ram_u8(obj + OBJ_FRAME_COUNTER) + 1) & 7);
            ram_w8(obj + OBJ_FRAME_COUNTER, c);
            if (c) {
                ram_w16(obj + OBJ_ROUTINE, 0x14);
                ram_w8(obj + OBJ_FRAME_COUNTER, 0);
                ram_w8(RAM_EVENT_FLAGS + EVENT_FLAG_MAIA_KIDNAPPED, 0xFF);
            }
        }
        dragon_draw(obj);
        return;
    case 0x14: { /* blink away */
        uint8_t c = (uint8_t)((ram_u8(obj + OBJ_FRAME_COUNTER) + 1) & 0x1F);
        ram_w8(obj + OBJ_FRAME_COUNTER, c);
        if (c == 0)
            ram_w16(obj, 0);
        else if (!(c & 2))
            dragon_draw(obj);
        return;
    }
    default:
        return;
    }
}

/* ---- Obj_DraconiaDragon ($12DC6) -------------------------------------------
 * In Ayn's time, after Sari has joined: the dragon of Draconia. Spoken to,
 * it flies off over the sea with the camera, lands, and turns out to be
 * Lyle, who talks with Ayn and dies. */

#define EVENT_FLAG_SARI_JOINED 0x29
#define EVENT_FLAG_LYLE_DEAD   0x2A
#define GEN_SEAN 3

static void set_palette_line3(uint32_t colours)   /* loc_12FAA: 8 colours at $FFFFDC60 */
{
    for (uint32_t i = 0; i < 16; i += 4)
        ram_w32(0xFFFFDC60u + i, bus_read32(colours + i));
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, GSF2_UPDATE_CRAM);
}

static void solid_draw(uint32_t obj)
{
    Obj_SpritePosOnScreenTest(obj);
    Obj_SetCollisionData(obj);
    Obj_LoadSprite(obj);
}

static void plain_draw(uint32_t obj)
{
    Obj_SpritePosOnScreenTest(obj);
    Obj_LoadSprite(obj);
}

static bool tick(uint32_t obj, uint8_t mask)
{
    uint8_t c = (uint8_t)((ram_u8(obj + OBJ_FRAME_COUNTER) + 1) & mask);
    ram_w8(obj + OBJ_FRAME_COUNTER, c);
    return c == 0;
}

void Obj_DraconiaDragon(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00:
        if (ram_u16(RAM_GENERATION_INDEX) >= GEN_SEAN ||
            !ram_u8(RAM_EVENT_FLAGS + EVENT_FLAG_SARI_JOINED) ||
            ram_u8(RAM_EVENT_FLAGS + EVENT_FLAG_LYLE_DEAD)) {
            ram_w16(obj, 0);
            return;
        }
        ram_w16(obj + OBJ_X_POS, 0x938);
        ram_w16(obj + OBJ_Y_POS, 0x300);
        ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        ram_w32(obj + OBJ_MAPPINGS, 0x020734u);
        ram_w16(obj + OBJ_ART_TILE, 0x6000);
        ram_w16(obj + OBJ_SPRITE_TYPE, 4);
        ram_w16(obj + DRAGON_DX, 0xFFFE);
        ram_w16(obj + DRAGON_DY, 1);
        ram_w16(obj + OBJ_MAPPING_FRAME, 0);
        ram_w16(obj + OBJ_SCRIPT_OFFS, (uint16_t)(0x028CF4 - ADDR_GameScript));
        ram_w32(obj + DRAGON_PATH, 0x03EDB8u);
        ram_w16(obj + OBJ_ROUTINE, 4);
        set_palette_line3(0x03A5B0u);
        return;
    case 0x04:
        if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, 5) && Obj_CheckTalkedTo(obj)) {
            ram_bset(RAM_GLOBAL_STATUS_FLAGS, 2);   /* cutscene */
            ram_w16(RAM_CUTSCENE_JOYPAD_INPUT, 0);
            ram_w16(obj + OBJ_FRAME_COUNTER, 0);
            ram_w16(obj + OBJ_ROUTINE, 8);
        }
        solid_draw(obj);
        return;
    case 0x08:
        if (tick(obj, 0x1F)) {
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_NO_PRIMARY_OBJS);
            ram_w16(obj + OBJ_ROUTINE, 0x0C);
        }
        solid_draw(obj);
        return;
    case 0x0C:
    case 0x10:
        dragon_fly(obj, 0x0C);
        return;
    case 0x14:   /* landed: the party stands by it again */
        InitMapObjects();
        ram_w16(RAM_SCENE_X_POS, 0x9B0);
        ram_w16(RAM_SCENE_Y_POS, 0x380);
        ram_bclr(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_NO_PRIMARY_OBJS);
        ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        ram_w16(obj + OBJ_ROUTINE, 0x18);
        /* fallthrough */
    case 0x18:
        if (tick(obj, 0x3F))
            ram_w16(obj + OBJ_ROUTINE, 0x1C);
        solid_draw(obj);
        return;
    case 0x1C:   /* it blinks, and Lyle stands there */
        if (tick(obj, 0x1F)) {
            ram_w16(obj + OBJ_SPRITE_TYPE, 0x10);
            ram_w32(obj + OBJ_MAPPINGS, 0x02070Cu);
            ram_w16(obj + OBJ_ROUTINE, 0x20);
            set_palette_line3(0x03A5D0u);
            return;
        }
        if (!(ram_u8(obj + OBJ_FRAME_COUNTER) & 2))
            plain_draw(obj);
        return;
    case 0x20:
        if (tick(obj, 0x1F)) {
            ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)(0x028D2A - ADDR_GameScript));
            ram_w8(0xFFFFD123u, 3);
            ram_w8(0xFFFFD122u, 0);
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_3, 1);
            ram_bset(0xFFFFD008u, 2);
            ram_w16(0xFFFFD158u, 9);
            ram_w16(obj + OBJ_ROUTINE, 0x24);
        }
        plain_draw(obj);
        return;
    default:     /* Lyle fades away */
        if (tick(obj, 0x1F)) {
            ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)(0x028DE8 - ADDR_GameScript));
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 2);
            ram_w16(obj, 0);
            ram_bclr(RAM_GLOBAL_STATUS_FLAGS, 2);
            ram_w16(RAM_CUTSCENE_JOYPAD_INPUT, 0);
            ram_w8(RAM_EVENT_FLAGS + EVENT_FLAG_LYLE_DEAD, 0xFF);
            return;
        }
        if (!(ram_u8(obj + OBJ_FRAME_COUNTER) & 2))
            plain_draw(obj);
        return;
    }
}

/* ---- Obj_LandenPrisonDoor ($11E62) ----------------------------------------
 * The bars of Rhys's cell: they slide shut once he is inside, and open
 * again when Lena comes to free him. */

#define EVENT_FLAG_LANDEN_PRISON  4
#define EVENT_FLAG_MEETING_LENA   5
#define EVENT_FLAG_PRISON_DOOR    6
#define DOOR_LIFT                 0x30   /* how far the bars have risen */
#define SFX_PRISON_DOOR           0xBB

static bool door_tick(uint32_t obj)   /* 16 frames per move */
{
    uint8_t c = (uint8_t)((ram_u8(obj + OBJ_FRAME_COUNTER) + 1) & 0x0F);
    ram_w8(obj + OBJ_FRAME_COUNTER, c);
    return c == 0;
}

void Obj_LandenPrisonDoor(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00:
        ram_w32(obj + OBJ_MAPPINGS, ADDR_SprMap_PrisonDoor);
        ram_w16(obj + OBJ_SPRITE_TYPE, 4);
        ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        ram_w16(obj + OBJ_MAPPING_FRAME, 0);
        ram_w16(obj + OBJ_ART_TILE, 0);
        ram_w16(obj + OBJ_X_POS, 0x2F0);
        ram_w16(obj + OBJ_Y_POS, 0x1E0);
        ram_w16(obj + OBJ_ROUTINE, 4);
        Obj_SpritePosOnScreenTest(obj);
        Obj_LoadSpriteInFront(obj);
        return;
    case 0x04:   /* open, until Rhys is in */
        if (ram_u8(RAM_EVENT_FLAGS + EVENT_FLAG_LANDEN_PRISON)) {
            ram_w16(obj + OBJ_ROUTINE, 8);
            ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        }
        Obj_SpritePosOnScreenTest(obj);
        Obj_LoadSpriteInFront(obj);
        return;
    case 0x08:   /* slide down */
        if (door_tick(obj)) {
            ram_w16(obj + OBJ_ROUTINE, 0x0C);
            UpdateSFX(SFX_PRISON_DOOR);
        }
        ram_w16(obj + OBJ_Y_POS, (uint16_t)(ram_u16(obj + OBJ_Y_POS) + 2));
        break;
    case 0x0C:   /* shut, until Lena comes */
        if (ram_u8(RAM_EVENT_FLAGS + EVENT_FLAG_MEETING_LENA)) {
            ram_w16(obj + OBJ_ROUTINE, 0x10);
            ram_w16(obj + DOOR_LIFT, 0);
        }
        break;
    case 0x10: { /* slide up; the sprite stays put while the bars retract */
        if (door_tick(obj)) {
            ram_w16(obj + OBJ_ROUTINE, 0x14);
            ram_w8(RAM_EVENT_FLAGS + EVENT_FLAG_PRISON_DOOR, 0xFF);
            UpdateSFX(SFX_PRISON_DOOR);
        }
        uint16_t lift = (uint16_t)(ram_u16(obj + DOOR_LIFT) + 2);
        ram_w16(obj + DOOR_LIFT, lift);
        ram_w16(obj + OBJ_Y_POS, (uint16_t)(ram_u16(obj + OBJ_Y_POS) - 2));
        Obj_SpritePosOnScreenTest(obj);
        Obj_SetCollisionData(obj);
        ram_w16(obj + OBJ_SPRITE_Y_POS, (uint16_t)(ram_u16(obj + OBJ_SPRITE_Y_POS) + lift));
        Obj_LoadSprite(obj);
        ram_w16(obj + OBJ_SPRITE_Y_POS, (uint16_t)(ram_u16(obj + OBJ_SPRITE_Y_POS) - lift));
        return;
    }
    case 0x14:   /* open for good */
        Obj_SpritePosOnScreenTest(obj);
        Obj_SetCollisionData(obj);
        Obj_LoadSpriteInFront(obj);
        return;
    default:
        return;
    }
    Obj_SpritePosOnScreenTest(obj);
    Obj_SetCollisionData(obj);
    Obj_LoadSprite(obj);
}

/* ---- Obj_RebelCaveCutscene ($13546) ----------------------------------------
 * In the rebels' cave: when Nial reaches the spot by the entrance, the
 * party walks in, Ryan speaks, Lune appears, argues with Ryan and leaves,
 * and Ryan joins. Each step waits a few frames (16 or 32) and/or for the
 * conversation to end; the event flags let Ryan and Lune act their parts. */

#define ADDR_Cutscene_RebelCave 0x03EDA6u
#define EVENT_REBEL_CAVE_LUNE        0x4A
#define EVENT_RYAN_TALKING_TO_LUNE   0x4B
#define EVENT_REBEL_CAVE_LUNE_GONE   0x4C
#define EVENT_RYAN_AFTER_LUNE        0x4D
#define EVENT_RYAN_JOINED            0x4E
#define CHEST_RYAN                   0x5C

/* Counts frames in the object's timer; true every `mask` + 1 frames. */
static bool every(uint32_t obj, uint8_t mask)
{
    uint8_t c = (uint8_t)((ram_u8(obj + OBJ_FRAME_COUNTER) + 1) & mask);
    ram_w8(obj + OBJ_FRAME_COUNTER, c);
    return c == 0;
}

static void conversation(uint8_t left, uint8_t right, uint32_t script)
{
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_3, 1);
    ram_w8(0xFFFFD122u, left);
    ram_w8(0xFFFFD123u, right);
    ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)(script - ADDR_GameScript));
}

static void next_routine(uint32_t obj) { ram_w16(obj + OBJ_ROUTINE, (uint16_t)(ram_u16(obj + OBJ_ROUTINE) + 4)); }
static bool talking(void) { return ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, 1); }

void Obj_RebelCaveCutscene(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00:
        if (Rando_NotHere(2)) {
            ram_w16(obj, 0);
            return;
        }
        if (ram_u16(RAM_MAP_CONTROLS + OBJ_X_POS) != 0x3F0 || ram_u16(RAM_MAP_CONTROLS + OBJ_Y_POS) != 0x318)
            return;
        ram_bset(RAM_GLOBAL_STATUS_FLAGS, 2);   /* cutscene */
        ram_w16(RAM_CUTSCENE_JOYPAD_INPUT, 0);
        ram_w32(obj + CS_POS, ADDR_Cutscene_RebelCave);
        ram_w16(obj + CS_TIMER, 0);
        next_routine(obj);
        return;
    case 0x04:
    case 0x08:
        cutscene_list(obj);
        return;
    case 0x0C:   /* Ryan speaks */
        conversation(0, 3, 0x029556);
        next_routine(obj);
        return;
    case 0x10:
        if (every(obj, 0x0F) && !talking()) {
            ram_w16(obj + OBJ_FRAME_COUNTER, 0);
            ram_w8(RAM_EVENT_FLAGS + EVENT_REBEL_CAVE_LUNE, 0xFF);   /* Lune appears */
            next_routine(obj);
        }
        return;
    case 0x14:
        if (every(obj, 0x1F)) {
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 2);   /* Lune's words */
            ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)(0x0295E4 - ADDR_GameScript));
            next_routine(obj);
        }
        return;
    case 0x18:
        if (every(obj, 0x0F)) {
            ram_w8(RAM_EVENT_FLAGS + EVENT_RYAN_TALKING_TO_LUNE, 0xFF);
            next_routine(obj);
        }
        return;
    case 0x1C:
        if (every(obj, 0x0F)) {
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 2);
            ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)(0x029618 - ADDR_GameScript));
            next_routine(obj);
        }
        return;
    case 0x20:
        if (every(obj, 0x0F)) {
            conversation(1, 3, 0x02964A);
            ram_bset(0xFFFFD008u, 2);
            ram_w16(0xFFFFD158u, 0x0B);
            next_routine(obj);
        }
        return;
    case 0x24:
        if (!talking() && every(obj, 0x0F)) {
            ram_w16(obj + OBJ_FRAME_COUNTER, 0);
            ram_w8(RAM_EVENT_FLAGS + EVENT_REBEL_CAVE_LUNE_GONE, 0xFF);
            next_routine(obj);
        }
        return;
    case 0x28:
        if (every(obj, 0x1F)) {
            next_routine(obj);
            ram_w8(RAM_EVENT_FLAGS + EVENT_RYAN_AFTER_LUNE, 0xFF);
        }
        return;
    case 0x2C:   /* Ryan joins */
        if (every(obj, 0x0F)) {
            Rando_StoryMembers(1);
            Rando_Meet(3);
            conversation(0, 3, 0x0296A2);
            next_routine(obj);
        }
        return;
    case 0x30:
        if (talking())
            return;
        ram_bclr(RAM_GLOBAL_STATUS_FLAGS, 2);
        ram_w8(RAM_EVENT_FLAGS + EVENT_RYAN_JOINED, 0xFF);
        Rando_Joined("Ryan's", false);
        ram_w8(0xFFFFBCA0u + CHEST_RYAN, 0xFF);
        ram_w16(obj, 0);
        return;
    default:
        return;
    }
}
