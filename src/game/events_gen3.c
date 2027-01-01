/*
 * events_gen3.c - the story events of the third generation (disasm:
 * Event_SeanStart $C96 .. loc_1354, ConvertLegendToNeiWpns).
 *
 * Each of the four heirs starts with a cutscene told in pictures and
 * portraits, then joins the common chain: the Sage Isle Siren wakes once
 * Miun has been found, the legendary weapons become the Nei weapons once
 * the word of power is known, and the chain ends with the Dark Force.
 * Throughout, the shuttles can be called (loc_19516).
 */
#include "game.h"
#include "roster.h"
#include "rando.h"
#include "rom_addresses.h"
#include "window.h"
#include "tweaks.h"

#define EV_TIMER   OBJ_FRAME_COUNTER
#define EV_LIST    0x3C          /* long: next explosion position */
#define EV_SHAKE   0x1E

#define RAM_PORTRAIT_LEFT   0xFFFFD122u
#define RAM_PORTRAIT_RIGHT  0xFFFFD123u
#define RAM_SPACE_SCENE     0xFFFFD124u

#define EVENT_FLAG_RHYS_GENERATION 0x18
#define EVENT_FLAG_CRYS_GENERATION 0x1C
#define EVENT_FLAG_LAYA_JOINED     0x4F
#define EVENT_FLAG_SEAN_QUEST_START  0x60
#define EVENT_FLAG_AZURA_ESCAPE      0x61
#define EVENT_FLAG_SEAN_QUEST_START2 0x62
#define EVENT_FLAG_CRYS_QUEST_START  0x80
#define EVENT_FLAG_CRYS_QUEST_START2 0x81
#define EVENT_FLAG_ADAN_QUEST_START  0xA0
#define EVENT_FLAG_ADAN_QUEST_START2 0xA1
#define EVENT_FLAG_ARON_QUEST_START  0xC0
#define EVENT_FLAG_ARON_QUEST_START2 0xC1
#define EVENT_FLAG_MIUN              0xE4   /* a word: both bytes set once Miun has joined */
#define EVENT_FLAG_NEI_WEAPONS       0xE7
#define EVENT_FLAG_SIREN_SAGE_ISLE2  0xE9
#define EVENT_FLAG_DARK_FORCE        0xEA

#define SCENE_GEN3_AZURA          0x26C
#define SCENE_SEAN_TALK_AYN_THEA  0x39E
#define SCENE_SEAN_FIRST          0x3A0
#define SCENE_SEAN_SECOND         0x3A2
#define SCENE_CRYS_LANDEN_CASTLE  0x1AA
#define SCENE_CRYS_FIRST          0x3A4
#define SCENE_CRYS_TALK           0x3BE
#define SCENE_ADAN_LANDEN_CASTLE  0x1AC
#define SCENE_ADAN_FIRST          0x3A6
#define SCENE_ADAN_SECOND         0x3A8
#define SCENE_ADAN_MENU           0x20C
#define SCENE_ARON_DAHLIA         0x276
#define SCENE_ARON_FIRST          0x3AA
#define SCENE_ARON_MENU           0x20E

#define SFX_EARTHQUAKE  0xCB
#define SFX_EXPLOSION   0xD6

#define SEAN_EXPLOSIONS   0x000F84u
#define GEN3_PICTURE      0x01A7D6u   /* the two halves of the opening picture */
#define NEI_WEAPON_TABLE  0x000F60u   /* { legendary weapon, Nei weapon } x 5 */

/* The event chain's addresses (the event object stores them). */
#define EV_SEAN_WAIT       0x000CC8u
#define EV_SEAN_PICTURES   0x000CDCu
#define EV_SEAN_SPACE      0x000D26u
#define EV_SEAN_EXPLOSIONS 0x000D4Cu
#define EV_SEAN_BLAST      0x000D5Cu
#define EV_SEAN_TALK       0x000D9Au
#define EV_SEAN_ESCAPE     0x000E38u
#define EV_SEAN_ARIDIA     0x000E56u
#define EV_SIREN_WAKES     0x000E88u
#define EV_NEI_WEAPONS     0x000EA2u
#define EV_DARK_FORCE      0x000EBAu
#define EV_THE_END         0x000ECEu
#define EV_CRYS_WAIT       0x000FECu
#define EV_CRYS_JOIN       0x00105Eu
#define EV_ADAN_WAIT       0x00112Au
#define EV_ADAN_QUAKE      0x00115Au
#define EV_ADAN_PICTURES   0x001182u
#define EV_ADAN_JOIN       0x001210u
#define EV_ARON_WAIT       0x001278u
#define EV_ARON_PICTURES   0x00128Cu
#define EV_ARON_SPACE      0x0012C8u
#define EV_ARON_JOIN       0x001330u
#define OBJ_EXPLOSION      0x013A2Cu

static bool flag(uint8_t f) { return ram_u8(RAM_EVENT_FLAGS + f) != 0; }
static void set_flag(uint8_t f) { ram_w8(RAM_EVENT_FLAGS + f, 0xFF); }
static void next(uint32_t ev, uint32_t code) { ram_w32(ev + OBJ_UPDATE_ADDR, code); }
static void cutscene(bool on)
{
    if (on)
        ram_bset(RAM_GLOBAL_STATUS_FLAGS, 2);
    else
        ram_bclr(RAM_GLOBAL_STATUS_FLAGS, 2);
}

/* Counts the first byte of the timer to `mask`+1; true when it wraps. */
static bool every(uint32_t ev, uint8_t mask)
{
    uint8_t t = (uint8_t)((ram_u8(ev + EV_TIMER) + 1) & mask);
    ram_w8(ev + EV_TIMER, t);
    return t == 0;
}

/* Counts the word timer down; true when it reaches zero. */
static bool countdown(uint32_t ev)
{
    uint16_t t = (uint16_t)(ram_u16(ev + EV_TIMER) - 1);
    ram_w16(ev + EV_TIMER, t);
    return t == 0;
}

static void begin_quest(uint8_t quest_flag, uint32_t gen_flags_a, uint32_t gen_flags_b)
{
    set_flag(quest_flag);
    ram_w32(RAM_EVENT_FLAGS + EVENT_FLAG_RHYS_GENERATION, gen_flags_a);
    ram_w32(RAM_EVENT_FLAGS + EVENT_FLAG_CRYS_GENERATION, gen_flags_b);
    cutscene(true);
}

/* ---- the picture and portrait screens of the openings -------------------- */

static void screen_off(void)   /* loc_10A8 */
{
    Tweaks_SetPortraitScene(true);   /* the port: no minimap until a map is back */
    ProcessFadeOut();
    VDPDisableDisplay();
    VDPDisableVInterrupt();
    ram_w16(RAM_CAMERA_X_POS, 0);
    ram_w16(RAM_CAMERA_Y_POS, 0);
    ram_w16(RAM_CAMERA_X_POS_COPY, 0);
    ram_w16(RAM_CAMERA_Y_POS_COPY, 0);
    UploadCameraScroll();
    ClearSprites();
    ClearMapLayouts();
    ProcessSceneData();
}

static void screen_on(void)   /* loc_10E2 */
{
    VDPEnableVInterrupt();
    VDPEnableDisplay();
    ProcessFadeIn();
}

static void say(uint32_t script)
{
    ram_w16(0xFFFFD216u, 0);
    ram_w16(0xFFFFD21Cu, 0);
    ram_w16(0xFFFFD20Au, 0);
    ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)(script - ADDR_GameScript));
    MainGame_GameScript();
}

/* loc_1088: a full-screen picture, and what is said over it. */
static void picture(uint16_t scene, uint32_t script)
{
    ram_w16(RAM_SCENE_ID, scene);
    screen_off();
    DrawPictureRects(GEN3_PICTURE);
    QueueMapLayoutsToVRAM();
    screen_on();
    say(script);
}

/* loc_109A: two portraits talking. */
static void portraits(uint16_t scene, uint8_t left, uint8_t right, uint32_t script)
{
    ram_w8(RAM_PORTRAIT_LEFT, left);
    ram_w8(RAM_PORTRAIT_RIGHT, right);
    ram_w16(RAM_SCENE_ID, scene);
    screen_off();
    DrawPortraits();
    screen_on();
    say(script);
}

/* Back to the generation's starting map. */
static void to_start(uint32_t ev, uint32_t then)
{
    LoadGenerationStart();
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 4);
    next(ev, then);
    ram_w16(ev + EV_TIMER, 0);
}

/* ---- the common chain --------------------------------------------------- */

/* The unused "load" entries of the four generations: only the shuttles. */
void Event_Gen3Shuttles(uint32_t ev) { Shuttle_CheckRequest(ev); }

/* Miun has joined (her two flags): the Siren of the Sage Isle can appear. */
void Event_Gen3SirenWakes(uint32_t ev)
{
    /* The port's Randomizer: once the five weapons are found, wherever. */
    if (Rando_Weapons() ? Rando_WeaponsFound() == RANDO_WEAPONS
                        : ram_u16(RAM_EVENT_FLAGS + EVENT_FLAG_MIUN) == 0xFFFF) {
        set_flag(EVENT_FLAG_SIREN_SAGE_ISLE2);
        next(ev, EV_NEI_WEAPONS);
    }
    Shuttle_CheckRequest(ev);
}

/* loc_F1A: an equipped weapon taken away takes its bonuses with it. */
static void unequip_bonus(uint16_t item, unsigned member)
{
    uint32_t data = ADDR_InventoryData + item;
    uint32_t st = RAM_CHAR_STATS + member * 4u;
    uint8_t a = bus_read8(data + 8), d = bus_read8(data + 9), s = bus_read8(data + 0x0A);
    ram_w16(st + 0x36, (uint16_t)(ram_u16(st + 0x36) - a));
    ram_w16(st + 0x5C, (uint16_t)(ram_u16(st + 0x5C) - a));
    ram_w16(st + 0x38, (uint16_t)(ram_u16(st + 0x38) - d));
    ram_w16(st + 0x5E, (uint16_t)(ram_u16(st + 0x5E) - d));
    ram_w8(st + 0x24, (uint8_t)(ram_u8(st + 0x24) - s));
}

/* ConvertLegendToNeiWpns: every legendary weapon carried becomes the Nei
 * weapon of its kind (unequipped). The original walks an empty inventory
 * as if it had 32768 items, scanning RAM; empty ones are skipped here, as
 * the disassembly's bug fix does. */
void ConvertLegendWeapons(void)
{
    for (int m = 0x80; m >= 0; m -= 0x20) {
        uint32_t inv = RAM_CHAR_INVENTORY + (uint32_t)m;
        for (uint16_t n = ram_u16(inv); n != 0; n = (uint16_t)(n - 2)) {
            uint16_t item = ram_u16(inv + n);
            for (uint32_t t = NEI_WEAPON_TABLE; t < NEI_WEAPON_TABLE + 5 * 4; t += 4) {
                if ((item & 0x0FF0) != bus_read16(t))
                    continue;
                if (item & 0x8000)
                    unequip_bonus(item & 0x0FF0, (unsigned)m);
                ram_w16(inv + n, bus_read16(t + 2));
                break;
            }
        }
    }
    for (uint32_t t = NEI_WEAPON_TABLE; t < NEI_WEAPON_TABLE + 5 * 4; t += 4)   /* the port */
        Bank_Turn(bus_read16(t) >> 4, bus_read16(t + 2) >> 4);
}

void Event_Gen3NeiWeapons(uint32_t ev)
{
    if (flag(EVENT_FLAG_NEI_WEAPONS)) {
        ConvertLegendWeapons();
        next(ev, EV_DARK_FORCE);
    }
    Shuttle_CheckRequest(ev);
}

void Event_Gen3DarkForce(uint32_t ev)
{
    if (flag(EVENT_FLAG_DARK_FORCE))
        next(ev, EV_THE_END);
    Shuttle_CheckRequest(ev);
}

void Event_Gen3End(uint32_t ev) { (void)ev; }

/* ---- Sean: the attack on Azura ---------------------------------------------- */

void Event_SeanStart(uint32_t ev)
{
    if (ram_u16(RAM_SCENE_ID) != SCENE_GEN3_AZURA)
        return;
    set_flag(EVENT_FLAG_SEAN_QUEST_START);
    ram_w32(RAM_EVENT_FLAGS + EVENT_FLAG_RHYS_GENERATION, 0xFFFFFF00u);
    ram_w32(RAM_EVENT_FLAGS + EVENT_FLAG_CRYS_GENERATION, 0xFFFFFFFFu);
    ram_w16(ev + EV_TIMER, 0x10);
    next(ev, EV_SEAN_WAIT);
    cutscene(true);
}

void Event_SeanWait(uint32_t ev)
{
    if (countdown(ev)) {
        next(ev, EV_SEAN_PICTURES);
        ram_w16(ev + EV_TIMER, 0);
    }
}

void Event_SeanPictures(uint32_t ev)
{
    picture(SCENE_SEAN_FIRST, 0x02A09Eu);
    to_start(ev, EV_SEAN_SPACE);
}

void Event_SeanSpace(uint32_t ev)   /* the satellite is hit */
{
    if (!every(ev, 0x0F))
        return;
    ram_w16(RAM_SPACE_SCENE, 0x0E);
    ram_bset(RAM_GLOBAL_STATUS_FLAGS, 0);
    next(ev, EV_SEAN_EXPLOSIONS);
    ram_w16(ev + EV_TIMER, 0);
}

void Event_SeanBlast(uint32_t ev)   /* explosions all over Azura */
{
    if (!every(ev, 0x0F))
        return;
    uint32_t o = FindFreeSlotInSecObjTable();
    ram_w16(o, 0xC000);
    ram_w16(o + OBJ_ROUTINE, 0);
    ram_w32(o + OBJ_UPDATE_ADDR, OBJ_EXPLOSION);
    uint32_t p = ram_u32(ev + EV_LIST);
    uint16_t x = bus_read16(p);
    ram_w16(o + OBJ_X_POS, x);
    if (x & 0x8000)
        next(ev, EV_SEAN_TALK);
    ram_w16(o + OBJ_Y_POS, bus_read16(p + 2));
    ram_w32(ev + EV_LIST, p + 4);
}

void Event_SeanExplosions(uint32_t ev)
{
    ram_w32(ev + EV_LIST, SEAN_EXPLOSIONS);
    next(ev, EV_SEAN_BLAST);
    Event_SeanBlast(ev);
}

void Event_SeanTalk(uint32_t ev)   /* Ayn and Thea send Sean away */
{
    if (!every(ev, 0x0F))
        return;
    portraits(SCENE_SEAN_TALK_AYN_THEA, 3, 0, 0x02A0D0u);
    portraits(SCENE_SEAN_TALK_AYN_THEA, 4, 0, 0x02A194u);
    picture(SCENE_SEAN_SECOND, 0x02A24Eu);
    next(ev, EV_SEAN_ESCAPE);
    ram_w16(ev + EV_TIMER, 0);
}

void Event_SeanEscape(uint32_t ev)   /* the shuttle to Aridia */
{
    ram_w16(RAM_SPACE_SCENE, 0x10);
    ram_bset(RAM_GLOBAL_STATUS_FLAGS, 0);
    Rando_StoryMembers(2);
    set_flag(EVENT_FLAG_AZURA_ESCAPE);
    next(ev, EV_SEAN_ARIDIA);
}

void Event_SeanAridia(uint32_t ev)
{
    if (!every(ev, 0x0F))
        return;
    next(ev, EV_SIREN_WAKES);
    ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)(0x02A1F0u - ADDR_GameScript));
    MainGame_GameScript();
    set_flag(EVENT_FLAG_SEAN_QUEST_START2);
    cutscene(false);
}

/* ---- Crys: the news in Landen ---------------------------------------------- */

void Event_CrysStart(uint32_t ev)
{
    if (ram_u16(RAM_SCENE_ID) != SCENE_CRYS_LANDEN_CASTLE)
        return;
    begin_quest(EVENT_FLAG_CRYS_QUEST_START, 0xFFFFFFFFu, 0x00FFFFFFu);
    next(ev, EV_CRYS_WAIT);
    ram_w16(ev + EV_TIMER, 0x100);
}

void Event_CrysWait(uint32_t ev)
{
    if (!countdown(ev))
        return;
    ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)(0x02A3D6u - ADDR_GameScript));
    MainGame_GameScript();
    picture(SCENE_CRYS_FIRST, 0x02A404u);
    ram_w8(RAM_PORTRAIT_LEFT, 3);
    ram_w8(RAM_PORTRAIT_RIGHT, 0);
    ram_w16(RAM_SCENE_ID, SCENE_CRYS_TALK);
    screen_off();
    DrawPortraits();
    screen_on();
    ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)(0x02A494u - ADDR_GameScript));
    MainGame_GameScript();
    LoadGenerationStart();
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 4);
    set_flag(EVENT_FLAG_CRYS_QUEST_START2);
    next(ev, EV_CRYS_JOIN);
}

/* Once the map is back, Mieu and Wren are in the party. */
void Event_CrysJoin(uint32_t ev)
{
    if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_2, 4))
        return;
    Rando_StoryMembers(2);
    cutscene(false);
    InitMapObjects();
    next(ev, EV_SIREN_WAKES);
}

/* ---- Adan: the earthquake ---------------------------------------------------- */

void Event_AdanStart(uint32_t ev)
{
    if (ram_u16(RAM_SCENE_ID) != SCENE_ADAN_LANDEN_CASTLE)
        return;
    begin_quest(EVENT_FLAG_ADAN_QUEST_START, 0xFFFFFFFFu, 0xFF00FFFFu);
    next(ev, EV_ADAN_WAIT);
    ram_w16(ev + EV_TIMER, 0x40);
    ram_w16(RAM_CUTSCENE_JOYPAD_INPUT, 0);
}

void Event_AdanWait(uint32_t ev)
{
    if (!countdown(ev))
        return;
    ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)(0x02FCEAu - ADDR_GameScript));
    MainGame_GameScript();
    next(ev, EV_ADAN_QUAKE);
    ram_w16(ev + EV_TIMER, 0);
    ram_w16(ev + EV_SHAKE, 2);
    UpdateSFX(SFX_EARTHQUAKE);
}

void Event_AdanQuake(uint32_t ev)   /* half a second of shaking */
{
    if (every(ev, 0x1F))
        next(ev, EV_ADAN_PICTURES);
    int16_t d = (int16_t)ram_u16(ev + EV_SHAKE);
    ram_w16(RAM_CAMERA_X_POS, (uint16_t)(ram_u16(RAM_CAMERA_X_POS) + d));
    ram_w16(RAM_CAMERA_X_POS_COPY, (uint16_t)(ram_u16(RAM_CAMERA_X_POS_COPY) + d));
    ram_w16(ev + EV_SHAKE, (uint16_t)-d);
}

void Event_AdanPictures(uint32_t ev)
{
    picture(SCENE_ADAN_FIRST, 0x02FD1Au);
    picture(SCENE_ADAN_SECOND, 0x02FD46u);
    portraits(SCENE_ADAN_MENU, 0, 3, 0x02FDA8u);
    LoadGenerationStart();
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 4);
    set_flag(EVENT_FLAG_ADAN_QUEST_START2);
    next(ev, EV_ADAN_JOIN);
}

void Event_AdanJoin(uint32_t ev)
{
    if (!every(ev, 7))
        return;
    Rando_StoryMembers(3);
    Rando_Meet(3);
    cutscene(false);
    InitMapObjects();
    next(ev, EV_SIREN_WAKES);
}

/* ---- Aron: the attack in space ---------------------------------------------- */

void Event_AronStart(uint32_t ev)
{
    if (ram_u16(RAM_SCENE_ID) != SCENE_ARON_DAHLIA)
        return;
    set_flag(EVENT_FLAG_ARON_QUEST_START);
    ram_w32(RAM_EVENT_FLAGS + EVENT_FLAG_RHYS_GENERATION, 0xFFFFFFFFu);
    ram_w32(RAM_EVENT_FLAGS + EVENT_FLAG_CRYS_GENERATION, 0xFFFF00FFu);
    ram_w16(ev + EV_TIMER, 0x80);
    next(ev, EV_ARON_WAIT);
    cutscene(true);
    ram_w16(RAM_CUTSCENE_JOYPAD_INPUT, 0);
    ram_w8(RAM_EVENT_FLAGS + EVENT_FLAG_LAYA_JOINED, 0);
}

void Event_AronWait(uint32_t ev)
{
    if (countdown(ev)) {
        next(ev, EV_ARON_PICTURES);
        ram_w16(ev + EV_TIMER, 0);
    }
}

void Event_AronPictures(uint32_t ev)
{
    picture(SCENE_ARON_FIRST, 0x02A5F0u);
    to_start(ev, EV_ARON_SPACE);
}

void Event_AronSpace(uint32_t ev)
{
    if (!every(ev, 0x0F))
        return;
    ram_w16(RAM_SPACE_SCENE, 0x0A);
    MainGame_SpaceScreen();
    portraits(SCENE_ARON_MENU, 0, 3, 0x02A66Eu);
    LoadGenerationStart();
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 4);
    set_flag(EVENT_FLAG_ARON_QUEST_START2);
    next(ev, EV_ARON_JOIN);
    if (!Rando_People())
        ram_w16(RAM_PARTY_MEMBERS_NUM, 3);
    Rando_Meet(3);
}

void Event_AronJoin(uint32_t ev)
{
    if (!every(ev, 0x0F))
        return;
    cutscene(false);
    InitMapObjects();
    next(ev, EV_SIREN_WAKES);
}

/* ---- Sean's opening explosions (loc_13A2C) ------------------------------------ */

#define EXPLOSION_FRAMES 0x013E50u
#define OBJ_FRAME_INDEX  0x22

void Obj_Gen3Explosion(uint32_t obj)
{
    if (ram_u16(obj + OBJ_ROUTINE) == 0) {
        ram_w16(obj + OBJ_FRAME_COUNTER, 0xFFFF);
        ram_w32(obj + OBJ_MAPPINGS, 0x0219C4u);
        ram_w16(obj + OBJ_ART_TILE, 0x4000);
        ram_w16(obj + OBJ_SPRITE_TYPE, 0x14);
        ram_w16(obj + OBJ_FRAME_INDEX, 0);
        ram_w16(obj + OBJ_ROUTINE, 4);
        UpdateSFX(SFX_EXPLOSION);
    }
    uint8_t c = (uint8_t)((ram_u8(obj + OBJ_FRAME_COUNTER) + 1) & 3);
    ram_w8(obj + OBJ_FRAME_COUNTER, c);
    if (c == 0) {
        uint32_t m = bus_read32(EXPLOSION_FRAMES + ram_u16(obj + OBJ_FRAME_INDEX));
        ram_w32(obj + OBJ_MAPPINGS, m);
        if (m & 0x80000000u) {
            ram_w16(obj, 0);
            return;
        }
        ram_w16(obj + OBJ_FRAME_INDEX, (uint16_t)(ram_u16(obj + OBJ_FRAME_INDEX) + 4));
    }
    Obj_SpritePosOnScreenTest(obj);
    Obj_LoadSprite(obj);
}

/* ---- the end: Lashute falls (MainGame_Ending $5826) ------------------------- */

/* After the Dark Force is beaten the game event object is taken over: a
 * last word from the party, the Megido music, then four pictures (Megido,
 * Mieu and Wren, Grantz, Lashute collapsing), each followed by its sound,
 * and the ending of the generation's heir in space. */
#define ADDR_EVENT_ENDING   0x005846u
#define ENDING_SCRIPTS      0x005A16u   /* by heir: the party's last word */
#define ENDING_SPACE_SCENES 0x005A0Eu   /* by heir: the space screen scene */
#define GEN_SEAN            3
#define MUSIC_MEGIDO        0x9B
#define SFX_GRANTZ          0xC4
#define SFX_MEGIDO          0xC5
#define SFX_DESTRUCTION     0xD4
#define SFX_LASHUTE_COLLAPSE 0xD5

void MainGame_Ending(void)
{
    ram_w16(RAM_PRIMARY_OBJ_TABLE, 0xC100);
    ram_w16(RAM_PRIMARY_OBJ_TABLE + OBJ_ROUTINE, 4);
    ram_w16(RAM_OBJ_GAME_EVENT + OBJ_ROUTINE, 0);
    ram_w32(RAM_OBJ_GAME_EVENT + OBJ_UPDATE_ADDR, ADDR_EVENT_ENDING);
    cutscene(true);
    ram_w16(RAM_CUTSCENE_JOYPAD_INPUT, 0);
}

static uint16_t heir(void)
{
    int gen = ram_u16(RAM_GENERATION_INDEX);
    /* The port's Randomizer: in an earlier generation, the ending is that of the
     * first of the four heirs whose own has been played. */
    for (int e = GEN_SEAN; gen < GEN_SEAN && e < GEN_SEAN + 4; e++)
        if (Rando_EraVisited(e))
            gen = e;
    return (uint16_t)((gen < GEN_SEAN ? 0 : gen - GEN_SEAN) * 2);
}

static void ending_picture(uint16_t scene, uint32_t script, uint16_t sfx, uint8_t wait)
{
    ram_w16(RAM_SCENE_ID, scene);
    screen_off();
    DrawPictureRects(GEN3_PICTURE);
    QueueMapLayoutsToVRAM();
    screen_on();
    ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)(script - ADDR_GameScript));
    ram_w16(0xFFFFD216u, 0);
    ram_w16(0xFFFFD21Cu, 0);
    ram_w16(0xFFFFD20Au, 0);
    ram_w32(RAM_CHAR_NAME_SAVED, 0xFFFFC0A7u);
    MainGame_GameScript();
    UpdateSFX(sfx);
    for (uint8_t i = wait; i; i--)
        WaitVBlankAndGamePause();
}

void Event_Ending(uint32_t ev)
{
    switch (ram_u16(ev + OBJ_ROUTINE)) {
    case 0x00:   /* the party's last word, over the field */
        ram_w16(RAM_SCRIPT_OFFSET, bus_read16(ENDING_SCRIPTS + heir()));
        ram_w16(0xFFFFD216u, (uint16_t)((uint16_t)-ram_u16(RAM_CAMERA_X_POS) >> 3));
        ram_w16(0xFFFFD21Cu, (uint16_t)(ram_u16(RAM_CAMERA_Y_POS) >> 3));
        ram_w16(0xFFFFD20Au, 0xC0);
        ram_w16(ev + EV_TIMER, 0);
        ram_w16(ev + OBJ_ROUTINE, 4);
        MainGame_GameScript();
        FadeOutMusic();
        return;
    case 0x04:
        if (every(ev, 0x0F)) {
            UpdateSoundQueue(MUSIC_MEGIDO);
            ram_w16(ev + OBJ_ROUTINE, 8);
        }
        return;
    default:
        if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_2, 2))
            return;
        for (uint32_t i = 0; i < 0x600; i += 4)
            ram_w32(0xFFFF4480u + i, 0);
        ending_picture(0x3B4, 0x030154u, SFX_MEGIDO, 0x3C);
        ending_picture(0x3B6, 0x0301B2u, SFX_DESTRUCTION, 0x3C);
        ending_picture(0x3B8, 0x03023Eu, SFX_GRANTZ, 0x3C);
        ending_picture(0x3BA, 0x0302CAu, SFX_LASHUTE_COLLAPSE, 0xB4);
        ram_w16(RAM_SPACE_SCENE, bus_read16(ENDING_SPACE_SCENES + heir()));
        ram_bset(RAM_GLOBAL_STATUS_FLAGS, 0);
        return;
    }
}
