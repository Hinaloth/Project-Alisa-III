/*
 * events.c - the story event chain.
 * Disasm: ProcessGameEvents, InitGameEvents, Event_*.
 *
 * obj_game_event ($FFFFD380) is a small object whose update pointer (+4) is
 * the current story event. Each event checks its condition once per frame
 * and, when met, starts a cutscene and moves the pointer to the next event.
 */
#include "game.h"
#include "rando.h"
#include "rom_addresses.h"

#define EVENT_FLAG_RHYS_GENERATION 0x18
#define EVENT_FLAG_CRYS_GENERATION 0x1C

/* Only runs once, the first time through the main loop: picks the starting
 * event of the current generation (Rhys at power-on) and clears the flags. */
static void InitGameEvents(void)
{
    uint16_t gen = ram_u16(RAM_GENERATION_INDEX);
    ram_w32(RAM_GAME_EVENT_POINTER, bus_read32(ADDR_GenStartingEventPtrs + gen * 4u));
    for (uint32_t a = RAM_OBJ_GAME_EVENT + 0x10; a < RAM_OBJ_GAME_EVENT + 0x40; a += 4)
        ram_w32(a, 0);
    for (uint32_t a = RAM_EVENT_FLAGS; a < RAM_EVENT_FLAGS + 0x100; a += 4)
        ram_w32(a, 0);
    ram_w8(RAM_EVENT_FLAGS, 0xFF);   /* "initialised"; also always-set flag 0 */
}

void ProcessGameEvents(void)
{
    if (!(ram_u8(RAM_EVENT_FLAGS) & 0x80)) {
        InitGameEvents();
        return;
    }
    if (Rando_Eras())   /* Aero Parts bring every hero to the shuttles, at any point of the story */
        Shuttle_CheckRequest(RAM_OBJ_GAME_EVENT);
    /* Skyhaven can be got to early too, and only the third generation's
     * events look at whether its weapons have been worked on. */
    if (Rando_Weapons() && ram_u16(RAM_GENERATION_INDEX) < 3 && ram_u8(RAM_EVENT_FLAGS + 0xE7))
        ConvertLegendWeapons();
    call_routine(ram_u32(RAM_OBJ_GAME_EVENT + OBJ_UPDATE_ADDR), RAM_OBJ_GAME_EVENT);
}

/* Very first event of a new game. */
void Event_RhysStart(uint32_t ev)
{
    ram_w8(RAM_EVENT_FLAGS, 0xFF);
    /* Flags $18-$1F are set while NOT in the matching generation; Rhys's own
     * flag ($18) is cleared. */
    ram_w32(RAM_EVENT_FLAGS + EVENT_FLAG_RHYS_GENERATION, 0x00FFFFFFu);
    ram_w32(RAM_EVENT_FLAGS + EVENT_FLAG_CRYS_GENERATION, 0xFFFFFFFFu);
    ram_w32(ev + OBJ_UPDATE_ADDR, ADDR_Event_RhysMaiaWedding);
}

/* ---- Rhys's generation: the wedding and the prison ----------------------
 * Disasm: Event_RhysMaiaWedding $836 and the events after it. */

#define SCENE_LANDEN_CASTLE   0x03C
#define SCENE_LANDEN_DUNGEON  0x078
#define SCENE_LANDEN_TECH_STORE 0x0C0
#define SCENE_SHUSORAN_CASTLE 0x044
#define RAM_PORTRAIT_LEFT     0xFFFFD122u
#define RAM_PORTRAIT_RIGHT    0xFFFFD123u
#define RAM_BATTLE_FLAGS      0xFFFFD00Au   /* bit 0: a story battle */
#define RAM_GENERATION_INDEX_SAVED 0xFFFFD136u
#define EVENT_FLAG_MAIA_WEDDING 0x15
#define EVENT_FLAG_LENA_WEDDING 0x16
#define ADDR_Event_RhysChkSpotShusoran 0x0009F2u
#define ADDR_Event_LyleLeaves          0x000A3Eu
#define ADDR_Event_WaitLyleFight       0x000ABAu
#define ADDR_Event_AfterLyleFight      0x000ACCu
#define ADDR_Event_RhysChooseBride     0x000AEEu
#define ADDR_Obj_ShusoranLena          0x0121FAu
#define ADDR_Obj_ShusoranLyle          0x01249Eu
#define ADDR_Obj_ShusoranGuard         0x0125D2u
#define EVENT_FLAG_PRISON_DOOR     6
#define EVENT_FLAG_PRISON_BREAKOUT 7
#define RAM_TREASURE_CHESTS   0xFFFFBCA0u
#define MUSIC_WEDDING         0x91
#define EV_TIMER              0x10   /* byte in the event object */

/* Starts a cutscene object in a free secondary slot. */
static void start_cutscene(uint32_t code)
{
    uint32_t o = FindFreeSlotInSecObjTable();
    ram_w32(o, 0);
    ram_w16(o, 0xC000);
    ram_w32(o + OBJ_UPDATE_ADDR, code);
    ram_bset(RAM_GLOBAL_STATUS_FLAGS, 2);   /* cutscene: input is scripted */
    ram_w16(RAM_CUTSCENE_JOYPAD_INPUT, 0);
}

/* Waits for Rhys to step onto the spot before the altar in the castle. */
void Event_RhysMaiaWedding(uint32_t ev)
{
    if (ram_u16(RAM_MAP_CONTROLS + OBJ_X_POS) != 0x150 ||
        ram_u16(RAM_MAP_CONTROLS + OBJ_Y_POS) != 0x1C0 ||
        ram_u16(RAM_SCENE_ID) != SCENE_LANDEN_CASTLE)
        return;
    start_cutscene(ADDR_Obj_RhysMaiaWeddingCutscene);
    ram_w32(ev + OBJ_UPDATE_ADDR, ADDR_Event_RhysMaiaWeddingMusic);
}

void Event_RhysMaiaWeddingMusic(uint32_t ev)
{
    UpdateSoundQueue(MUSIC_WEDDING);
    ram_w32(ev + OBJ_UPDATE_ADDR, ADDR_Event_RhysToLandenDungeon);
}

/* After Maia is taken, Rhys ends up in the dungeon. */
void Event_RhysToLandenDungeon(uint32_t ev)
{
    if (ram_u16(RAM_SCENE_ID) != SCENE_LANDEN_DUNGEON)
        return;
    ram_w32(ev + OBJ_UPDATE_ADDR, ADDR_Event_RhysInLandenDungeon);
    ram_w8(ev + EV_TIMER, 0x1C);
    ram_w16(RAM_CUTSCENE_JOYPAD_INPUT, 0);
}

void Event_RhysInLandenDungeon(uint32_t ev)
{
    uint8_t t = (uint8_t)(ram_u8(ev + EV_TIMER) - 1);
    ram_w8(ev + EV_TIMER, t);
    if (t)
        return;
    start_cutscene(ADDR_Obj_LandenWalkToPrisonCutscene);
    uint32_t o = FindFreeSlotInSecObjTable();   /* the bars of his cell */
    ram_w32(o, 0);
    ram_w16(o, 0xC000);
    ram_w32(o + OBJ_UPDATE_ADDR, ADDR_Obj_LandenPrisonDoor);
    ram_w32(ev + OBJ_UPDATE_ADDR, ADDR_Event_RhysInPrison);
}

static void spawn(uint32_t code)
{
    uint32_t o = FindFreeSlotInSecObjTable();
    ram_w32(o, 0);
    ram_w16(o, 0xC000);
    ram_w32(o + OBJ_UPDATE_ADDR, code);
}

/* Once Rhys has opened both chests in his cell, Lena comes to the bars. */
void Event_RhysInPrison(uint32_t ev)
{
    if (!ram_u8(RAM_TREASURE_CHESTS + 0) || !ram_u8(RAM_TREASURE_CHESTS + 1))
        return;
    spawn(ADDR_Obj_LandenDungnLena);
    ram_w32(ev + OBJ_UPDATE_ADDR, ADDR_Event_RhysEscapeSequence);
}

/* She opens the door: Rhys is walked out to the technique store. */
void Event_RhysEscapeSequence(uint32_t ev)
{
    if (!ram_u8(RAM_EVENT_FLAGS + EVENT_FLAG_PRISON_DOOR))
        return;
    start_cutscene(ADDR_Obj_RhysPrisonEscapeCutscene);
    ram_w32(ev + OBJ_UPDATE_ADDR, ADDR_Event_RhysWaitTechStore);
}

void Event_RhysWaitTechStore(uint32_t ev)
{
    if (ram_u16(RAM_SCENE_ID) != SCENE_LANDEN_TECH_STORE)
        return;
    ram_w32(ev + OBJ_UPDATE_ADDR, ADDR_Event_RhysInsideTechStore);
    ram_w8(ev + EV_TIMER, 0x1C);
    ram_w16(RAM_CUTSCENE_JOYPAD_INPUT, 0);
}

void Event_RhysInsideTechStore(uint32_t ev)
{
    uint8_t t = (uint8_t)(ram_u8(ev + EV_TIMER) - 1);
    ram_w8(ev + EV_TIMER, t);
    if (t)
        return;
    start_cutscene(ADDR_Obj_RhysEscapeTechShopCutscene);
    ram_w32(ev + OBJ_UPDATE_ADDR, ADDR_Event_RhysChkOutsideTechStore);
}

/* Leaving the store ends the escape and gives control back. */
void Event_RhysChkOutsideTechStore(uint32_t ev)
{
    if (ram_u16(RAM_SCENE_ID) == SCENE_LANDEN_TECH_STORE)
        return;
    ram_w8(RAM_EVENT_FLAGS + EVENT_FLAG_PRISON_BREAKOUT, 0xFF);
    ram_w16(RAM_CUTSCENE_JOYPAD_INPUT, 0);
    ram_bclr(RAM_SCRIPT_FLAGS, 7);
    ram_bclr(RAM_GLOBAL_STATUS_FLAGS, 2);
    ram_w32(ev + OBJ_UPDATE_ADDR, ADDR_Event_RhysChkShusoran);
}

#define EVENT_FLAG_LENA_JOINED 0x12

void Event_RhysChkShusoran(uint32_t ev)
{
    /* The port: Lena has joined but Lyle's talk in the castle never came.
     * Fast walk could step over its one spot before the port's fix, and
     * then Lena stood in the castle again every visit. Go on as the game
     * does after Lyle's fight. */
    if (ram_u8(RAM_EVENT_FLAGS + EVENT_FLAG_LENA_JOINED)) {
        ram_w32(ev + OBJ_UPDATE_ADDR, ADDR_Event_RhysChooseBride);
        return;
    }
    if (ram_u16(RAM_SCENE_ID) == SCENE_SHUSORAN_CASTLE)
        ram_w32(ev + OBJ_UPDATE_ADDR, ADDR_Event_RhysShusoranCastle);
}

/* In Shusoran castle (once the map is loaded), Lena is there. */
void Event_RhysShusoranCastle(uint32_t ev)
{
    if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_4, 5))
        return;
    spawn(ADDR_Obj_ShusoranLena);
    ram_w32(ev + OBJ_UPDATE_ADDR, ADDR_Event_RhysChkSpotShusoran);
}

/* Rhys at (496, 520) in the castle: Lyle's talk about Lena. Leaving the
 * castle first starts the castle check again (its objects must reload). */
void Event_RhysChkSpotShusoran(uint32_t ev)
{
    if (ram_u16(RAM_SCENE_ID) != SCENE_SHUSORAN_CASTLE) {
        ram_w32(ev + OBJ_UPDATE_ADDR, ADDR_Event_RhysChkShusoran);
        return;
    }
    if (ram_u16(RAM_MAP_CONTROLS + OBJ_X_POS) != 0x1F0 || ram_u16(RAM_MAP_CONTROLS + OBJ_Y_POS) != 0x208)
        return;
    ram_bclr(RAM_GLOBAL_STATUS_FLAGS_4, 4);   /* no Escapipe */
    ram_w8(RAM_PORTRAIT_LEFT, 0);
    ram_w8(RAM_PORTRAIT_RIGHT, 3);
    ram_w16(RAM_SCRIPT_OFFSET, 0x26C44 - ADDR_GameScript);
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_3, 1);   /* conversation */
    ram_w32(ev + OBJ_UPDATE_ADDR, ADDR_Event_LyleLeaves);
}

/* loc_A3E: after the talk Lyle leaves the party: the members behind him
 * move up one place. Then he comes back to fight Rhys. */
void Event_LyleLeaves(uint32_t ev)
{
    if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, 1))
        return;
    if (Rando_People()) {   /* the port: he isn't who walks in slot 3 */
        spawn(ADDR_Obj_ShusoranLyle);
        spawn(ADDR_Obj_ShusoranGuard);
        ram_w32(ev + OBJ_UPDATE_ADDR, ADDR_Event_WaitLyleFight);
        return;
    }
    ram_w16(RAM_PARTY_MEMBERS_NUM, (uint16_t)(ram_u16(RAM_PARTY_MEMBERS_NUM) - 1));
    ram_w16(RAM_CHAR_STATS + 3 * 0x80, 0);
    uint16_t lyle = ram_u16(RAM_CHAR_STATS_INDEXES + 6);
    for (uint32_t i = 0; i < 3; i++) {
        uint16_t v = ram_u16(RAM_CHAR_STATS_INDEXES + i * 2);
        if (v >= lyle)
            v = (uint16_t)(v - 2);
        ram_w16(RAM_CHAR_STATS_INDEXES + i * 2, v);
    }
    ram_w16(RAM_CHAR_STATS_INDEXES + 6, 6);
    for (uint32_t i = 0; i < 4; i++)
        ram_w16(RAM_CHAR_STATS_OFFSETS + ram_u16(RAM_CHAR_STATS_INDEXES + i * 2), (uint16_t)(0x80 * (i + 1)));
    spawn(ADDR_Obj_ShusoranLyle);
    spawn(ADDR_Obj_ShusoranGuard);
    ram_w32(ev + OBJ_UPDATE_ADDR, ADDR_Event_WaitLyleFight);
}

void Event_WaitLyleFight(uint32_t ev)   /* loc_ABA */
{
    if (ram_btst(RAM_BATTLE_FLAGS, 0))
        ram_w32(ev + OBJ_UPDATE_ADDR, ADDR_Event_AfterLyleFight);
}

/* loc_ACC: Lyle is back with the party; no more random battles. */
void Event_AfterLyleFight(uint32_t ev)
{
    if (ram_btst(RAM_BATTLE_FLAGS, 0))
        return;
    ram_w32(ev + OBJ_UPDATE_ADDR, ADDR_Event_RhysChooseBride);
    if (!Rando_People()) {
        ram_w16(RAM_PARTY_MEMBERS_NUM, (uint16_t)(ram_u16(RAM_PARTY_MEMBERS_NUM) + 1));
        ram_w16(RAM_CHAR_STATS + 3 * 0x80, 0xC000);
    }
    ram_bclr(RAM_GLOBAL_STATUS_FLAGS, 1);
}

/* loc_AEE: whom Rhys marries picks the next generation. */
void Event_RhysChooseBride(uint32_t ev)
{
    if (Rando_Eras())
        return;   /* the wedding doesn't end his generation */
    if (ram_u8(RAM_EVENT_FLAGS + EVENT_FLAG_MAIA_WEDDING)) {
        ram_w32(ev + OBJ_UPDATE_ADDR, bus_read32(ADDR_GenStartingEventPtrs + 1 * 4));   /* Ayn */
        ram_w16(RAM_GENERATION_INDEX_SAVED, 1);
    } else if (ram_u8(RAM_EVENT_FLAGS + EVENT_FLAG_LENA_WEDDING)) {
        ram_w32(ev + OBJ_UPDATE_ADDR, bus_read32(ADDR_GenStartingEventPtrs + 2 * 4));   /* Nial */
        ram_w16(RAM_GENERATION_INDEX_SAVED, 2);
    }
}

/* ---- the second generation: Ayn (Maia's son) and Nial (Lena's son) --------
 * Disasm: Event_AynStart $B36, Event_NialStart $C06 and the events after
 * them. Each starts in the hero's castle with a short scripted walk to
 * Rhys's throne, then a conversation with Rhys, after which the quest
 * begins. The last event of each waits for the hero's wedding to pick the
 * third generation. */

#define ADDR_Event_AynStart        0x000B36u
#define ADDR_Event_AynTalk         0x000B7Au
#define ADDR_Event_AynBoatWatch    0x000B96u
#define ADDR_Event_AynBoat1        0x000BA6u
#define ADDR_Event_AynBoat2        0x000BBEu
#define ADDR_Event_AynChooseBride  0x000BD6u
#define ADDR_Event_NialStart       0x000C06u
#define ADDR_Event_NialTalk        0x000C4Au
#define ADDR_Event_NialChooseBride 0x000C66u
#define ADDR_Obj_AynQuestStart     0x012892u
#define ADDR_Obj_NialQuestStart    0x013304u
#define SCENE_AYN_CILLE_CASTLE     0x04A
#define SCENE_NIAL_LANDEN_CASTLE   0x1A2
#define EVENT_FLAG_RYSEL_BOAT_TRIPS    0x11
#define EVENT_FLAG_AYN_QUEST_START     0x20
#define EVENT_FLAG_AYN_TALKING_TO_RHYS 0x21
#define EVENT_FLAG_AYN_SHUSORAN_BOAT   0x23
#define EVENT_FLAG_AYN_SHUSORAN_BOAT2  0x24
#define EVENT_FLAG_THEA_WEDDING        0x35
#define EVENT_FLAG_SARI_WEDDING        0x36
#define EVENT_FLAG_NIAL_QUEST_START    0x40
#define EVENT_FLAG_NIAL_TALKING_TO_RHYS 0x41
#define EVENT_FLAG_LAYA_WEDDING        0x55
#define EVENT_FLAG_ALAIR_WEDDING       0x56
#define EV_BOAT_TRIPS                  0x30   /* byte in the event object */

static bool ev_flag(uint8_t f) { return ram_u8(RAM_EVENT_FLAGS + f) != 0; }

/* The hero's first steps: flags, then the walk to the throne. */
static void start_generation(uint32_t ev, uint8_t quest_flag, uint32_t generation_flags,
                             uint32_t next, uint32_t cutscene_obj)
{
    ram_w8(RAM_EVENT_FLAGS + quest_flag, 0xFF);
    ram_w32(RAM_EVENT_FLAGS + EVENT_FLAG_RHYS_GENERATION, generation_flags);
    ram_w32(RAM_EVENT_FLAGS + EVENT_FLAG_CRYS_GENERATION, 0xFFFFFFFFu);
    ram_w32(ev + OBJ_UPDATE_ADDR, next);
    uint32_t o = FindFreeSlotInSecObjTable();
    ram_w32(o, 0);
    ram_w16(o, 0xC000);
    ram_w32(o + OBJ_UPDATE_ADDR, cutscene_obj);
    ram_bset(RAM_GLOBAL_STATUS_FLAGS, 2);   /* cutscene */
    ram_w16(RAM_CUTSCENE_JOYPAD_INPUT, 0);
}

/* The cutscene runs until the hero has spoken to Rhys. */
static void wait_for_talk(uint32_t ev, uint8_t talked_flag, uint32_t next)
{
    ram_bset(RAM_GLOBAL_STATUS_FLAGS, 2);
    if (ev_flag(talked_flag)) {
        ram_bclr(RAM_GLOBAL_STATUS_FLAGS, 2);
        ram_w32(ev + OBJ_UPDATE_ADDR, next);
    }
}

/* loc_19516: the shuttles of the later generations. */
static void shuttle_requests(uint32_t ev)
{
    Shuttle_CheckRequest(ev);
}

/* A wedding picks the next generation (the bride screen sets the flag). */
static void wait_for_wedding(uint32_t ev, uint8_t first_bride, uint8_t second_bride, int first_gen)
{
    if (Rando_Eras()) {   /* the generation goes on after it */
        shuttle_requests(ev);
        return;
    }
    if (ev_flag(first_bride)) {
        ram_w32(ev + OBJ_UPDATE_ADDR, bus_read32(ADDR_GenStartingEventPtrs + (uint32_t)first_gen * 4));
        ram_w16(RAM_GENERATION_INDEX_SAVED, (uint16_t)first_gen);
        return;
    }
    if (ev_flag(second_bride)) {
        ram_w32(ev + OBJ_UPDATE_ADDR, bus_read32(ADDR_GenStartingEventPtrs + (uint32_t)(first_gen + 1) * 4));
        ram_w16(RAM_GENERATION_INDEX_SAVED, (uint16_t)(first_gen + 1));
    }
    shuttle_requests(ev);
}

void Event_AynStart(uint32_t ev)
{
    if (ram_u16(RAM_SCENE_ID) == SCENE_AYN_CILLE_CASTLE)
        start_generation(ev, EVENT_FLAG_AYN_QUEST_START, 0xFF00FFFFu, ADDR_Event_AynTalk, ADDR_Obj_AynQuestStart);
}

void Event_AynTalk(uint32_t ev) { wait_for_talk(ev, EVENT_FLAG_AYN_TALKING_TO_RHYS, ADDR_Event_AynBoatWatch); }

/* Ayn's first two boat trips from Rysel each set a flag (the shopkeepers
 * of Cille leave after the second). */
void Event_AynBoatWatch(uint32_t ev)
{
    ram_w8(ev + EV_BOAT_TRIPS, ram_u8(RAM_EVENT_FLAGS + EVENT_FLAG_RYSEL_BOAT_TRIPS));
    ram_w32(ev + OBJ_UPDATE_ADDR, ADDR_Event_AynBoat1);
}

static void boat_trip(uint32_t ev, uint8_t f, uint32_t next)
{
    if (ram_u8(RAM_EVENT_FLAGS + EVENT_FLAG_RYSEL_BOAT_TRIPS) == ram_u8(ev + EV_BOAT_TRIPS))
        return;
    ram_w8(RAM_EVENT_FLAGS + f, 0xFF);
    ram_w32(ev + OBJ_UPDATE_ADDR, next);
}

void Event_AynBoat1(uint32_t ev) { boat_trip(ev, EVENT_FLAG_AYN_SHUSORAN_BOAT, ADDR_Event_AynBoat2); }
void Event_AynBoat2(uint32_t ev) { boat_trip(ev, EVENT_FLAG_AYN_SHUSORAN_BOAT2, ADDR_Event_AynChooseBride); }
void Event_AynChooseBride(uint32_t ev) { wait_for_wedding(ev, EVENT_FLAG_THEA_WEDDING, EVENT_FLAG_SARI_WEDDING, 3); }

void Event_NialStart(uint32_t ev)
{
    if (ram_u16(RAM_SCENE_ID) == SCENE_NIAL_LANDEN_CASTLE)
        start_generation(ev, EVENT_FLAG_NIAL_QUEST_START, 0xFFFF00FFu, ADDR_Event_NialTalk, ADDR_Obj_NialQuestStart);
}

void Event_NialTalk(uint32_t ev) { wait_for_talk(ev, EVENT_FLAG_NIAL_TALKING_TO_RHYS, ADDR_Event_NialChooseBride); }
void Event_NialChooseBride(uint32_t ev) { wait_for_wedding(ev, EVENT_FLAG_LAYA_WEDDING, EVENT_FLAG_ALAIR_WEDDING, 5); }
