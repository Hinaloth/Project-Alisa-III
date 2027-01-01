/*
 * tweaks.c - see tweaks.h.
 *
 * The options themselves live in the PC settings (ui/settings.h), so they
 * are kept in settings.cfg and never in the game's save.
 */
#include "tweaks.h"

#include <stdio.h>
#include <string.h>

#include "game.h"
#include "rando.h"
#include "rom_addresses.h"
#include "window.h"
#include "ui/settings.h"
#include "input.h"

/* ---- choices --------------------------------------------------------------- */

/* Encounter rate, in quarters of the original: x0 ... x50. */
static const struct { int quarters; const char *name; } k_rates[] = {
    { 0, "x0" }, { 1, "x0.25" }, { 2, "x0.5" }, { 4, "x1" }, { 6, "x1.5" }, { 8, "x2" },
    { 12, "x3" }, { 20, "x5" }, { 40, "x10" }, { 80, "x20" }, { 200, "x50" },
};
#define RATE_X1 3

/* Experience and meseta, in halves. */
static const struct { int halves; const char *name; } k_rewards[] = {
    { 1, "x0.5" }, { 2, "x1" }, { 3, "x1.5" }, { 4, "x2" }, { 6, "x3" }, { 10, "x5" }, { 20, "x10" },
};
#define REWARD_X1 1

#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))

int         Tweaks_EncounterChoices(void) { return COUNT(k_rates); }
const char *Tweaks_EncounterName(int i)   { return k_rates[i].name; }
int         Tweaks_EncounterDefault(void) { return RATE_X1; }
int         Tweaks_RewardChoices(void)    { return COUNT(k_rewards); }
const char *Tweaks_RewardName(int i)      { return k_rewards[i].name; }
int         Tweaks_RewardDefault(void)    { return REWARD_X1; }

static int clamp_index(int i, int n, int def) { return i < 0 || i >= n ? def : i; }

/* ---- hooks ----------------------------------------------------------------- */

static int s_quarters;     /* the part of a countdown step not used yet */
static int s_last_ticks;

/* The countdown only ever moves one step at a time, as in the original
 * (it is taken back when the player doesn't move, so it can only reach
 * zero on a real step). Rates below x1 skip some steps; rates above x1
 * start the countdown lower instead. */
static int rate_quarters(void)
{
    return k_rates[clamp_index(g_settings.qol_encounter, COUNT(k_rates), RATE_X1)].quarters;
}

int Tweaks_EncounterTicks(void)
{
    int q = rate_quarters();
    if (q >= 4) {
        s_last_ticks = 1;
    } else {
        s_quarters += q;
        s_last_ticks = s_quarters / 4;
        s_quarters %= 4;
    }
    return s_last_ticks;
}

int Tweaks_EncounterUndo(void)
{
    int q = rate_quarters();
    if (q < 4)   /* standing still: the step didn't happen, nor its share */
        s_quarters = (s_quarters - q + 4) % 4;
    int t = s_last_ticks;
    s_last_ticks = 0;
    return t;
}

uint8_t Tweaks_EncounterStart(uint8_t steps)
{
    int q = rate_quarters();
    return q > 4 ? (uint8_t)(steps * 4 / q) : steps;
}

static uint32_t scale_halves(uint32_t v, int halves)
{
    uint64_t r = (uint64_t)v * (uint64_t)halves / 2u;
    return r > 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)r;
}

uint32_t Tweaks_Experience(uint32_t exp, unsigned alive)
{
    int h = k_rewards[clamp_index(g_settings.qol_exp, COUNT(k_rewards), REWARD_X1)].halves;
    if (h == 2)
        return exp;
    uint32_t r = scale_halves(exp, h);
    uint32_t cap = 0xFFFFu * (alive ? alive : 1);   /* each share is a word */
    return r > cap ? cap : r;
}

uint32_t Tweaks_Meseta(uint32_t meseta)
{
    int h = k_rewards[clamp_index(g_settings.qol_meseta, COUNT(k_rewards), REWARD_X1)].halves;
    return h == 2 ? meseta : scale_halves(meseta, h);
}

/* ---- text speed ---------------------------------------------------------------- */

#define TEXT_SPEED_GAME    0
#define TEXT_SPEED_INSTANT 10

static const char *const k_text_speeds[] = {
    "From save", "1 Slow", "2", "3", "4", "5", "6", "7", "8", "9 Fast", "Instant",
};

int         Tweaks_TextSpeedChoices(void) { return COUNT(k_text_speeds); }
const char *Tweaks_TextSpeedName(int i)
{
    return k_text_speeds[i < 0 || i >= (int)COUNT(k_text_speeds) ? 0 : i];
}

uint8_t Tweaks_MessageFrames(uint8_t saved)
{
    int s = g_settings.text_speed;
    if (s == TEXT_SPEED_INSTANT)
        return 1;   /* gone the next frame */
    if (s > TEXT_SPEED_GAME && s < TEXT_SPEED_INSTANT)
        return bus_read8(ADDR_TextScrollSpeedValues + (uint32_t)(s - 1));   /* the game's nine */
    return saved;
}

bool Tweaks_TextInstant(void) { return g_settings.text_speed == TEXT_SPEED_INSTANT; }

/* Battle parallax: the sky drifts one way, fastest at the top, and the
 * ground the other way, fastest at the bottom, nearest the viewer. Each band
 * of the picture gets a steady ramp of speeds. Where the scenery has drawings
 * taller than one band, the bands it covers share a speed so that it doesn't
 * shear. The result is how the Japanese release scrolls. */
#define SKY_BANDS    10   /* bands 0-9; 10-12, the horizon, stand still */
#define GROUND_BAND  13   /* bands 13-27 */

/* Bands that move together: `first` to `last`, by background type. */
typedef struct { uint8_t first, last; } BandGroup;
static const BandGroup k_ground_tall[] = { { 18, 19 }, { 20, 22 }, { 23, 27 } };
static const BandGroup k_ground_low[]  = { { 17, 18 }, { 19, 20 }, { 21, 23 }, { 24, 27 } };
static const BandGroup k_sky_clouds[]  = { { 0, 2 }, { 3, 4 } };

typedef struct {
    uint8_t          sky_ramp, ground_ramp;   /* change of speed per band */
    const BandGroup *sky, *ground;
    uint8_t          sky_count, ground_count;
} ScrollType;

static const ScrollType k_scroll_types[] = {
    { 2, 4, NULL,         NULL,          0, 0 },   /* open ground */
    { 1, 2, NULL,         NULL,          0, 0 },   /* the same at half speed */
    { 2, 4, NULL,         k_ground_low,  0, COUNT(k_ground_low) },
    { 2, 2, k_sky_clouds, k_ground_tall, COUNT(k_sky_clouds), COUNT(k_ground_tall) },
    { 2, 2, k_sky_clouds, k_ground_low,  COUNT(k_sky_clouds), COUNT(k_ground_low) },
};
static const uint8_t k_scroll_type_of[] = { 0, 0, 0, 1, 2, 3, 3, 4, 4, 3, 4, 4, 4, 3 };

int Tweaks_BattleScroll(unsigned bg, int band, int original)
{
    if (!g_settings.battle_parallax || bg >= (unsigned)COUNT(k_scroll_type_of))
        return original;
    const ScrollType *t = &k_scroll_types[k_scroll_type_of[bg]];
    if (band < SKY_BANDS) {
        for (int i = 0; i < t->sky_count; i++)
            if (band >= t->sky[i].first && band <= t->sky[i].last)
                band = t->sky[i].first;
        return (band - SKY_BANDS) * t->sky_ramp;
    }
    if (band < GROUND_BAND)
        return 0;
    for (int i = 0; i < t->ground_count; i++)
        if (band >= t->ground[i].first && band <= t->ground[i].last)
            band = t->ground[i].last;
    return (band - GROUND_BAND + 5) * t->ground_ramp;
}

bool Tweaks_InfiniteHP(void)          { return g_settings.cheat_inf_hp; }
bool Tweaks_LevelUpEveryBattle(void)  { return g_settings.cheat_level_up; }

#define CH_STATUS 0x01
#define CH_MAX_HP 0x2E
#define CH_MAX_TP 0x30
#define CH_HP     0x32
#define CH_TP     0x34

void Tweaks_Frame(void)
{
    if (ram_u16(RAM_GAME_SCREEN_INDEX) != SCREEN_MAINGAME)
        return;
    if (!g_settings.cheat_inf_hp && !g_settings.cheat_inf_tp)
        return;
    unsigned n = ram_u16(RAM_PARTY_MEMBERS_NUM);
    if (n > 4)
        return;
    for (unsigned i = 0; i <= n; i++) {
        uint32_t c = RAM_CHAR_STATS + i * 0x80;
        if (ram_btst(c + CH_STATUS, 7) || ram_u16(c + CH_HP) == 0)
            continue;   /* the fallen stay down until revived */
        if (g_settings.cheat_inf_hp)
            ram_w16(c + CH_HP, ram_u16(c + CH_MAX_HP));
        if (g_settings.cheat_inf_tp)
            ram_w16(c + CH_TP, ram_u16(c + CH_MAX_TP));
    }
}

/* ---- the field --------------------------------------------------------------- */

static bool s_field_busy;

void Tweaks_SetFieldBusy(bool busy) { s_field_busy = busy; }

static bool s_field_fading;
static bool s_field_drawn;   /* the planes hold the map: drawn since the display last went off */

void Tweaks_SetFieldFading(bool fading) { s_field_fading = fading; }
void Tweaks_SetFieldDrawn(bool drawn)   { s_field_drawn = drawn; }
static bool s_field_script;   /* talking, searching, a chest: windows over the map */
void Tweaks_SetFieldScript(bool on)     { s_field_script = on; }

bool Tweaks_FieldSettled(void)
{
    return ram_u16(RAM_GAME_SCREEN_INDEX) == SCREEN_MAINGAME && !s_field_fading &&
           ram_u16(RAM_GAME_SCREEN_ROUTINE) == 4 && !s_field_busy;
}

bool Tweaks_FieldShown(void)
{
    if (ram_u16(RAM_GAME_SCREEN_INDEX) != SCREEN_MAINGAME)
        return false;
    if (s_field_fading)
        return true;   /* the field fading out or in around a door or a battle */
    if (s_field_script && s_field_drawn)
        return true;   /* a message over the map: the zoom draws the windows over it */
    uint16_t r = ram_u16(RAM_GAME_SCREEN_ROUTINE);
    if ((r == 4 || r == 0) && !s_field_busy)   /* 0: a new map fading in */
        return true;
    /* A sub-screen (the menu, a shop, a portrait scene...) fading the field
     * out before it, or back in after it: the field is still what shows. */
    return s_field_drawn && (ram_btst(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_SCENE_LOADING) ||
                             ram_btst(RAM_GLOBAL_STATUS_FLAGS, GSF_FADE_OUT));
}

/* The player walks the map on foot with nothing else going on; `walking`:
 * also while between two squares. */
static bool field_free(bool walking)
{
    if (ram_u16(RAM_GAME_SCREEN_INDEX) != SCREEN_MAINGAME || ram_u16(RAM_GAME_SCREEN_ROUTINE) != 4)
        return false;
    if (s_field_busy)
        return false;
    if (ram_u32(RAM_MAP_CONTROLS + 4) != ADDR_Obj_MapControls)
        return false;   /* on a vehicle, or the party isn't on the map */
    if (ram_btst(RAM_GLOBAL_STATUS_FLAGS, 2) || ram_btst(RAM_GLOBAL_STATUS_FLAGS, GSF_FADE_OUT) ||
        (!walking && ram_btst(RAM_GLOBAL_STATUS_FLAGS, 5)))
        return false;   /* cutscene, fading, or between two squares */
    if (ram_btst(RAM_SCRIPT_FLAGS, 6))
        return false;
    if (ram_u8(RAM_GLOBAL_STATUS_FLAGS_2) & 0x3E)
        return false;   /* a battle, script, menu or map change is about to start */
    if (ram_u8(RAM_GLOBAL_STATUS_FLAGS_3) & 0x32)
        return false;   /* conversation, shop, or talking */
    return true;
}

bool Tweaks_FieldIdle(void) { return field_free(false); }

/* Wren's vehicles under the Fast button: how many extra moves this frame
 * (the walk speed's share, x1.5 ... x3), while nothing else goes on. */
int Tweaks_VehicleExtraMoves(void)
{
    static int half_steps;
    if (!g_settings.qol_walk_speed || !input_fast_held() ||
        ram_u16(RAM_GAME_SCREEN_INDEX) != SCREEN_MAINGAME || ram_u16(RAM_GAME_SCREEN_ROUTINE) != 4 ||
        s_field_busy || ram_btst(RAM_GLOBAL_STATUS_FLAGS, GSF_FADE_OUT) ||
        ram_btst(RAM_SCRIPT_FLAGS, 6) || (ram_u8(RAM_GLOBAL_STATUS_FLAGS_2) & 0x3E) ||
        (ram_u8(RAM_GLOBAL_STATUS_FLAGS_3) & 0x32)) {
        half_steps = 0;
        return 0;
    }
    half_steps += g_settings.qol_walk_speed;
    int extra = half_steps / 2;
    half_steps %= 2;
    return extra;
}

/* ---- fast walk and event skip ---------------------------------------------------- */

static const char *const k_walk_speeds[] = { "Off", "x1.5", "x2", "x2.5", "x3" };

int         Tweaks_WalkSpeedChoices(void) { return COUNT(k_walk_speeds); }
const char *Tweaks_WalkSpeedName(int i)
{
    return k_walk_speeds[i < 0 || i >= (int)COUNT(k_walk_speeds) ? 0 : i];
}

#define MAP_CONTROLS_ROUTINE (RAM_MAP_CONTROLS + OBJ_ROUTINE)
#define SPRITE_LISTS_SIZE    0x200   /* RAM_SPRITE_TABLE_INPUT: 32 lists of 16 bytes */

void Tweaks_FastWalk(void)
{
    static int half_steps;   /* x1.5 and x2.5: an extra pixel every other frame */
    if (!g_settings.qol_walk_speed || !input_fast_held() || !field_free(true)) {
        half_steps = 0;
        return;
    }
    half_steps += g_settings.qol_walk_speed;   /* in half pixels a frame beyond the first */
    int extra = half_steps / 2;
    half_steps %= 2;
    /* An extra run that starts something (a battle, a script, a map
     * change...) is taken back, whole, and the frame's own run does it
     * instead: starting those twice in one frame breaks them (a battle
     * started in an extra run left the party out of it). */
    static uint8_t before[WORK_RAM_SIZE];
    for (; extra > 0; extra--) {
        uint16_t r = ram_u16(MAP_CONTROLS_ROUTINE);
        if (r != 4 && r != 8)
            return;
        if (!field_free(true))
            return;
        memcpy(before, g_work_ram, sizeof before);
        int quarters = s_quarters, last_ticks = s_last_ticks;
        /* The player's input is seen once a frame: no second press. And
         * only the last run of the frame puts the party on screen. */
        uint8_t pressed = ram_u8(RAM_JOYPAD_PRESSED_1);
        ram_w8(RAM_JOYPAD_PRESSED_1, 0);
        RunPrimaryObjs();
        r = ram_u16(MAP_CONTROLS_ROUTINE);
        if ((r != 4 && r != 8) || !field_free(true)) {
            memcpy(g_work_ram, before, sizeof before);
            s_quarters = quarters;
            s_last_ticks = last_ticks;
            return;
        }
        ram_w8(RAM_JOYPAD_PRESSED_1, pressed);
        memcpy(&g_work_ram[RAM_SPRITE_TABLE_INPUT & 0xFFFF], &before[RAM_SPRITE_TABLE_INPUT & 0xFFFF],
               SPRITE_LISTS_SIZE);
        /* The story events look at the party once a frame, and some wait
         * for one exact spot (Lyle's talk in Shusoran castle at 496,520).
         * Ask them about this step too: if one starts, it stays started
         * and the fast steps stop there. If none does, whatever they
         * counted or checked is put back, so a frame is still one frame
         * to them. */
        static uint8_t events_before[WORK_RAM_SIZE];
        memcpy(events_before, g_work_ram, sizeof events_before);
        uint32_t event = ram_u32(RAM_GAME_EVENT_POINTER);
        ProcessGameEvents();
        if (ram_u32(RAM_GAME_EVENT_POINTER) != event)
            return;
        memcpy(g_work_ram, events_before, sizeof events_before);
        /* The same for the scene's objects: some wait for the party at one
         * exact spot too (Laya in the Cryogenic Temple, at y $138). One
         * that starts something (a cutscene, a talk) keeps it; otherwise
         * this run is taken back. */
        RunSecondaryObjs();
        if (!field_free(true))
            return;
        memcpy(g_work_ram, events_before, sizeof events_before);
    }
}

static bool s_story_screen;

void Tweaks_SetStoryScreen(bool on) { s_story_screen = on; }

/* Boat and shuttle rides: the party is hidden while the boat or shuttle
 * moves on its own (GSF4 bit 6, which Wren's vehicles also set while you
 * drive them, hence the ride's own mark). */
static bool s_ride;
void Tweaks_SetRide(bool on) { s_ride = on; }
static bool riding(void)
{
    if (s_ride && !ram_btst(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_NO_PRIMARY_OBJS))
        s_ride = false;   /* ended some other way (a load, a scene change) */
    return s_ride;
}

/* The item under the cursor in Item, Equip or a shop (the info box, QoL):
 * the list code sets it each frame its cursor is on an item; read and
 * cleared once a frame by the overlay. */
static uint16_t s_hover_item;
static int      s_hover_row;
static int      s_hover_ttl;   /* frames it still holds without being set again */
void Tweaks_HoverItem(uint16_t item, int row)
{
    s_hover_item = item;
    s_hover_row = row;
    s_hover_ttl = 2;
}
/* No item has such a number. */
#define HOVER_IS_TECH 0xE000u
void Tweaks_HoverTech(int slot, uint8_t tech, int row)
{
    Tweaks_HoverItem((uint16_t)(HOVER_IS_TECH | (unsigned)slot << 8 | tech), row);
}
bool Tweaks_HoveredItem(uint16_t *item, int *row)
{
    if (s_hover_ttl <= 0)
        return false;
    s_hover_ttl--;
    *item = s_hover_item;
    *row = s_hover_row;
    return g_settings.qol_item_info;
}

/* A shuttle flight: its pictures of the dock, the ship and the landing
 * are maps shown for a moment, not the scene the party is in. */
static bool s_flight;
void Tweaks_SetFlight(bool on) { s_flight = on; }
bool Tweaks_InFlight(void)
{
    if (s_flight && !ram_btst(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_NO_PRIMARY_OBJS))
        s_flight = false;   /* ended some other way (a load) */
    return s_flight;
}

bool Tweaks_EventSkipping(void)
{
    if (!g_settings.qol_event_skip || !input_fast_held())
        return false;
    uint16_t screen = ram_u16(RAM_GAME_SCREEN_INDEX);
    if (screen == SCREEN_TITLE || screen == SCREEN_INTRO)
        return true;    /* the opening: the logo, the story texts, Maia's beach */
    if (screen == SCREEN_GAMESEL)
        return s_story_screen;   /* a new game's opening story text */
    if (screen != SCREEN_MAINGAME)
        return false;
    if (ram_btst(RAM_PRIMARY_OBJ_TABLE, 1))
        return false;   /* a battle: never hurried */
    return s_story_screen || riding() || ram_btst(RAM_GLOBAL_STATUS_FLAGS, 2) || ram_btst(RAM_SCRIPT_FLAGS, 7);
}

bool Tweaks_SkipText(void)
{
    return g_settings.qol_event_skip && input_fast_held();
}

#define SAVED_PALACE_MARK 0x4C50   /* "LP" */

void Tweaks_RestorePalace(void)
{
    if (ram_u16(WV(0x54)) != SAVED_PALACE_MARK)
        return;
    ram_w16(WV(0x54), 0);
    if (ram_u16(WV(0x18)) != 0xB6)   /* SCENE_LAYA_PALACE */
        return;
    ram_w16(0xFFFFD140u, ram_u16(WV(0x50)));
    ram_w16(0xFFFFD142u, ram_u16(WV(0x52)));
}

void Tweaks_MarkPlace(void)
{
    /* Where the game picks up again (what an inn's shop screen records). */
    ram_w16(WV(0x10), ram_u16(RAM_CAMERA_X_POS));
    ram_w16(WV(0x12), ram_u16(RAM_CAMERA_Y_POS));
    ram_w16(WV(0x14), ram_u16(RAM_CAMERA_X_POS_COPY));
    ram_w16(WV(0x16), ram_u16(RAM_CAMERA_Y_POS_COPY));
    ram_w16(WV(0x18), ram_u16(RAM_SCENE_ID));
    /* Inside a Laya palace, which one it is ($D140-$D143: the world and
     * palace it was entered from, and the other end) isn't in a save:
     * every palace is the same scene, and inns are never in one. Kept in
     * window variables nothing else uses, with a mark, for the load. */
    ram_w16(WV(0x50), ram_u16(0xFFFFD140u));
    ram_w16(WV(0x52), ram_u16(0xFFFFD142u));
    ram_w16(WV(0x54), SAVED_PALACE_MARK);
}

void Tweaks_SaveGame(int slot)
{
    Tweaks_MarkPlace();
    SaveSlotSave(slot);
}

/* The map the game is on; a generation's maps are its own. */
static int  s_auto_map = -1;
static bool s_auto_here;
static int  s_auto_calm;   /* frames to go without an event, 0 when there is nothing to save */

void Tweaks_AutoSaveHere(void) { s_auto_here = true; }

void Tweaks_AutoSave(void)
{
    int map = ram_u16(RAM_GENERATION_INDEX) << 16 | ram_u16(RAM_SCENE_ID);
    bool free = Tweaks_FieldIdle();
    if (s_auto_here || map != s_auto_map) {
        /* At once, as the party stands at the entrance. In an event: when it
         * is over, which takes more than a frame's pause. */
        s_auto_calm = s_auto_here ? 0 : free ? 1 : 20;
        s_auto_here = false;
        s_auto_map = map;
    }
    if (!s_auto_calm)
        return;
    if (!free) {
        s_auto_calm = 20;
        return;
    }
    if (--s_auto_calm == 0 && g_settings.qol_auto_save)
        Tweaks_SaveGame(SAVE_AUTO);
}

int Tweaks_SaveFiles(void) { return g_settings.qol_seven_files ? SAVE_FILES : 2; }

bool Tweaks_SlotValid(int slot)
{
    return SaveSlotHeaderValid(slot) && SaveSlotChecksumValid(slot);
}

static int s_load_slot = -1;
static bool s_title_request, s_title_go;
void Tweaks_RequestLoad(int slot) { s_load_slot = slot; }
void Tweaks_RequestTitle(void) { s_title_request = true; }
bool Tweaks_LoadPending(void) { return s_load_slot >= 0 || s_title_request; }
/* A conversation with portraits, or a story picture (the openings of the
 * third generation): a backdrop, not a map to show on the minimap. Set
 * when one is put up; cleared when a map is drawn again. */
static bool s_portraits;
void Tweaks_SetPortraitScene(bool on) { s_portraits = on; }
bool Tweaks_PortraitScene(void)       { return s_portraits; }

bool Tweaks_TakeTitle(void)
{
    bool t = s_title_request;
    s_title_request = false;
    if (t)
        s_portraits = false;   /* left in the middle of one */
    return t;
}
static bool s_title_box = true;
void Tweaks_SetTitleBox(bool on) { s_title_box = on; }
void Tweaks_TitleGo(void) { s_title_go = true; }
bool Tweaks_TitleBox(void) { return s_title_box; }
bool Tweaks_TakeTitleGo(void)
{
    bool g = s_title_go;
    s_title_go = false;
    return g;
}
int  Tweaks_TakeLoad(void)
{
    int s = s_load_slot;
    s_load_slot = -1;
    if (s >= 0)
        s_portraits = false;   /* left in the middle of one */
    return s;
}

/* ---- shops ----------------------------------------------------------------------- */

#define ADDR_NPCObjectPtrs      0x002346u
#define ADDR_ShopsInventoryData 0x03EEBEu   /* 5 item numbers per shop, $FF: none */
#define RAM_SHOP_ID             0xFFFFD02Au
#define RAM_SHOP_ITEMS          0xFFFFD068u
#define RAM_ESCAPIPE_SCENE_TW   0xFFFFD12Au   /* where Escapipe takes the party (obj_scene.c) */

static void item_name(uint8_t item, char *out, int n)
{
    uint32_t a = ADDR_InventoryNameData + bus_read16(ADDR_InventoryData + ((uint32_t)item << 4 & 0xFF0) + 2);
    int len = 0;
    for (; len < n - 1 && len < 12; len++) {
        uint8_t ch = bus_read8(a + (uint32_t)len);
        if (ch == 0xFC || ch < 0x20 || ch > 0x7E)
            break;
        out[len] = (char)ch;
    }
    out[len] = 0;
}

/* Anyone's bag holds this item (by number): $20 bytes a member, a word of
 * bytes used, then item ids (number * $10, bit 15: equipped). */
bool Tweaks_PartyHasItem(uint8_t item)
{
    for (uint32_t b = 0; b < 8; b++) {
        uint32_t bag = RAM_CHAR_INVENTORY + b * 0x20;
        uint16_t used = ram_u16(bag);
        if (used > 0x1E)
            continue;
        for (uint32_t i = 2; i < 2u + used; i += 2)
            if (((ram_u16(bag + i) >> 4) & 0xFF) == item)
                return true;
    }
    return false;
}

bool Tweaks_HaveMonitor(void) { return Tweaks_PartyHasItem(0x07); }   /* the Monitor */

/* Wren's parts. The original only checks that the chest holding a part was
 * opened (Skyhaven $2E, Rebel Cave $3A, Dahlia $42). The port also takes
 * the part in anyone's bag, so a part can come from elsewhere (the Debug
 * menu, or later additions) without opening its chest. */
bool Tweaks_HavePart(uint8_t chest)
{
    if (Rando_People() && !Rando_PersonFound(1))
        return false;   /* they are Wren's */
    if (Rando_KeyItems())
        return Rando_HasKeyItem(chest == 0x2E ? 0xA90 : chest == 0x3A ? 0xAA0 : chest == 0x42 ? 0xAB0 : 0);
    if (ram_u8(RAM_TREASURE_CHEST_FLAGS + chest))
        return true;
    switch (chest) {
    case 0x2E: return Tweaks_PartyHasItem(0xA9);   /* Aqua Parts */
    case 0x3A: return Tweaks_PartyHasItem(0xAA);   /* Sub Parts */
    case 0x42: return Tweaks_PartyHasItem(0xAB);   /* Aero Parts */
    default:   return false;
    }
}

/* ---- debug: items, Meseta, teleport ------------------------------------------- */

#define ITEM_COUNT   0xAD          /* item numbers 0..$AC; an item's id is its number * $10 */
#define MESETA_MAX   9999999u

int Tweaks_ItemCount(void) { return ITEM_COUNT; }

const char *Tweaks_ItemName(int i)
{
    static char names[ITEM_COUNT][16];
    static bool read;
    if (!read) {
        read = true;
        for (int n = 0; n < ITEM_COUNT; n++)
            item_name((uint8_t)n, names[n], sizeof names[n]);
    }
    return i >= 0 && i < ITEM_COUNT ? names[i] : "";
}

/* A party member's name, inside their $80-byte party slot (as chests use). */
void Tweaks_MemberName(int member, char *who, int n)
{
    uint32_t a = 0xFFFFC0A7u + (uint32_t)member * 0x80;
    int len = 0;
    for (; len < n - 1 && len < 8; len++) {
        uint8_t ch = ram_u8(a + (uint32_t)len);
        if (ch < 0x20 || ch > 0x7E)
            break;
        who[len] = (char)ch;
    }
    while (len && who[len - 1] == ' ')
        len--;
    who[len] = 0;
}

int Tweaks_BagCount(int member)
{
    return ram_u16(RAM_CHAR_INVENTORY + (uint32_t)member * 0x20) / 2;
}

int Tweaks_PartySize(void) { return ram_u16(RAM_PARTY_MEMBERS_NUM) + 1; }

#define BAG_FULL_BYTES 0x1E   /* 15 items */
bool Tweaks_BagFull(int member)
{
    return ram_u16(RAM_CHAR_INVENTORY + (uint32_t)member * 0x20) >= BAG_FULL_BYTES;
}

int Tweaks_GiveItem(int i, char *who, int n)
{
    if (i < 0 || i >= ITEM_COUNT)
        return -1;
    if (Rando_TakeKey((uint16_t)(i << 4))) {
        Tweaks_MemberName(0, who, n);
        return 0;
    }
    int member = FindInventoryRoom();
    if (member < 0)
        return -1;
    AddItemTo(member, (uint16_t)(i << 4));
    Tweaks_MemberName(member, who, n);
    return member;
}

bool Tweaks_GiveItemTo(int i, int member)
{
    if (i < 0 || i >= ITEM_COUNT || member < 0 || member >= Tweaks_PartySize())
        return false;
    if (Rando_TakeKey((uint16_t)(i << 4)))
        return true;
    if (Tweaks_BagFull(member))
        return false;
    AddItemTo(member, (uint16_t)(i << 4));
    return true;
}

/* ---- item descriptions (QoL) ----------------------------------------------------
 * Made from the item's own data (InventoryData, 16 bytes: name, price, then
 * damage +8, defence +9, speed +$A, technique +$B and its power +$C, who
 * may wear it +$D, where +$E), in the port's words. */
static const char *const k_tech_names[] = {
    "Foi", "Zan", "Gra", "Tsu", "Res", "Gires", "Rever", "Anti", "Ner", "Rimit", "Shiza",
    "Deban", "Fanbi", "Forsa", "Nasak", "Shu", "Megido", "Grantz", "Foi", "Zan", "Gra", "Tsu",
    "Gires", "Poison",
};
#define TECH_RES_ID   0x08
#define TECH_GIRES_ID 0x0A
#define TECH_REVER_ID 0x0C
#define TECH_ANTI_ID  0x0E

static const char *wear_place(uint8_t place)
{
    switch (place) {
    case 0x04: return "Head";
    case 0x08: return "1 hand";
    case 0x0C: return "2 hands";
    case 0x10: return "Torso";
    case 0x14: return "Feet";
    case 0x18: return "Buckle";
    default:   return NULL;
    }
}

/* What using a piece of equipment in battle does: it casts the technique
 * in its data at the strength given there. */
static void battle_use(uint8_t tech, int power, char *l, size_t n)
{
    switch (tech) {
    case 0x00: snprintf(l, n, "Damages one enemy."); break;
    case 0x02: snprintf(l, n, "Damages the front or back row."); break;
    case 0x04: snprintf(l, n, "Damages every enemy."); break;
    case 0x06: snprintf(l, n, "Damages the left or right side."); break;
    case TECH_RES_ID:   snprintf(l, n, "Heals %d HP of one member.", power * 5); break;
    case TECH_GIRES_ID: snprintf(l, n, "Heals %d HP of every member.", power * 2); break;
    case TECH_REVER_ID: snprintf(l, n, "May bring a fallen member back."); break;
    case TECH_ANTI_ID:  snprintf(l, n, "May cure one member's poison."); break;
    case 0x10: snprintf(l, n, "One member's Spd up %d this battle.", power); break;
    case 0x12: snprintf(l, n, "Makes it easier to escape."); break;
    case 0x14: snprintf(l, n, "May stop one enemy's techniques."); break;
    case 0x16: snprintf(l, n, "May put one enemy to sleep."); break;
    case 0x18: snprintf(l, n, "One member's Dmg up %d this battle.", power); break;
    case 0x1A: snprintf(l, n, "May destroy one android enemy."); break;
    case 0x1C: snprintf(l, n, "Heals the others fully; user dies."); break;
    case 0x1E: snprintf(l, n, "One member's Def up %d this battle.", power); break;
    default: break;
    }
}

/* Weapons that strike several enemies at once (target code, +7). */
static const char *weapon_spread(uint8_t code)
{
    switch (code) {
    case 0x0C: return "Hits the whole front or back row.";
    case 0x0E: return "Hits the whole left or right side.";
    case 0x10: return "Hits every enemy at once.";
    default:   return NULL;
    }
}

/* A technique in the menu: what it does at the member's level in it, its
 * cost, and where it works. */
static void tech_info(int slot, uint8_t tech, char out[ITEM_INFO_LINES][ITEM_INFO_LEN])
{
    uint32_t t = RAM_CHAR_TECHS + (uint32_t)slot * 0x20 + tech;
    int power = ram_u8(t) + ram_u8(t + 1) - 1;
    battle_use(tech, power, out[0], ITEM_INFO_LEN);
    unsigned cost = bus_read8(ADDR_TechniqueData + tech * 8u + 0xA);
    if (tech <= 0x06) {   /* as BattleTechEffect: up to half as much again, less if resisted */
        static const uint8_t k_times[] = { 5, 3, 2, 3 };
        int least = power * k_times[tech / 2];
        snprintf(out[1], ITEM_INFO_LEN, "%d to %d damage. Costs %u TP.", least, least + (least * 0x7F >> 8), cost);
    } else {
        snprintf(out[1], ITEM_INFO_LEN, "Costs %u TP.", cost);
    }
    snprintf(out[2], ITEM_INFO_LEN, tech >= TECH_RES_ID && tech <= TECH_ANTI_ID ?
             "Usable in battle and in the field." : "Usable in battle only.");
}

void Tweaks_ItemInfo(uint16_t item, char out[ITEM_INFO_LINES][ITEM_INFO_LEN])
{
    if ((item & HOVER_IS_TECH) == HOVER_IS_TECH) {
        tech_info(item >> 8 & 0xF, (uint8_t)item, out);
        return;
    }
    char *l1 = out[0], *l2 = out[1], *l3 = out[2], *l4 = out[3];
    const int n = ITEM_INFO_LEN;
    uint32_t d = ADDR_InventoryData + (item & 0xFF0);
    uint8_t dmg = bus_read8(d + 8), def = bus_read8(d + 9), spd = bus_read8(d + 0xA);
    uint8_t tech = bus_read8(d + 0xB), power = bus_read8(d + 0xC), users = bus_read8(d + 0xD);
    const char *place = wear_place(bus_read8(d + 0xE));
    l1[0] = l2[0] = l3[0] = l4[0] = 0;
    if (place) {
        int k = snprintf(l1, (size_t)n, "%s.", place);
        if (dmg && k < n) k += snprintf(l1 + k, (size_t)(n - k), " Dmg %d", dmg);
        if (def && k < n) k += snprintf(l1 + k, (size_t)(n - k), " Def %d", def);
        if (spd && k < n) k += snprintf(l1 + k, (size_t)(n - k), " Spd %d", spd);
        /* who in the party can wear it */
        int w = snprintf(l2, (size_t)n, "Equip:");
        int can = 0;
        for (int m = 0; m < Tweaks_PartySize(); m++) {
            if (!(users & ram_u8(RAM_CHAR_STATS + (uint32_t)m * 0x80 + 0x3E)))
                continue;
            char name[12];
            Tweaks_MemberName(m, name, sizeof name);
            if (w < n)
                w += snprintf(l2 + w, (size_t)(n - w), "%s %s", can ? "," : "", name);
            can++;
        }
        if (!can)
            snprintf(l2, (size_t)n, "No one in the party can equip it.");
        else if (can == Tweaks_PartySize() && can > 1)
            snprintf(l2, (size_t)n, "Equip: the whole party");
        /* Then, on the lines left: several targets, and its use in battle. */
        const char *spread = dmg ? weapon_spread(bus_read8(d + 7)) : NULL;
        char *l = l3;
        if (spread) {
            snprintf(l, (size_t)n, "%s", spread);
            l = l4;
        }
        if (power && tech / 2 < (int)COUNT(k_tech_names)) {
            snprintf(l, (size_t)n, "Usable in battle only: casts %s.", k_tech_names[tech / 2]);
            if (l == l3)
                battle_use(tech, power, l4, (size_t)n);
        }
        return;
    }
    if (tech & 0x80) {
        switch ((uint8_t)-tech) {
        case 0x04: snprintf(l1, (size_t)n, "Leaves a dungeon at once,"); snprintf(l2, (size_t)n, "back to its entrance. Used up."); snprintf(l3, (size_t)n, "Usable in the field only."); return;
        case 0x14: snprintf(l1, (size_t)n, "Opens the way on between"); snprintf(l2, (size_t)n, "the palaces of Laya."); snprintf(l3, (size_t)n, "Usable in the field only."); return;
        case 0x18: snprintf(l1, (size_t)n, "Shows the world map and where"); snprintf(l2, (size_t)n, "the party is. Minimap needs it."); snprintf(l3, (size_t)n, "Usable in the field only, outdoors."); return;
        default:   snprintf(l1, (size_t)n, "One of Wren's parts: lets him"); snprintf(l2, (size_t)n, "change form at the right spots."); return;
        }
    }
    if (power) {
        switch (tech) {
        case TECH_RES_ID:   snprintf(l1, (size_t)n, "Heals %d HP of one member.", power * 5); break;
        case TECH_GIRES_ID: snprintf(l1, (size_t)n, "Heals %d HP of every member.", power * 2); break;
        case TECH_REVER_ID: snprintf(l1, (size_t)n, "Brings a fallen member back."); break;
        case TECH_ANTI_ID:  snprintf(l1, (size_t)n, "Cures poison."); break;
        default:
            if (tech / 2 < (int)COUNT(k_tech_names))
                snprintf(l1, (size_t)n, "Casts %s.", k_tech_names[tech / 2]);
            break;
        }
        snprintf(l2, (size_t)n, "Usable in battle and in the field.");
        snprintf(l3, (size_t)n, "Used up when used.");
        return;
    }
    snprintf(l1, (size_t)n, "A treasure kept for the story.");
}

uint32_t Tweaks_GiveMeseta(uint32_t amount)
{
    uint32_t m = ram_u32(RAM_MONEY_OWNED);
    m = amount > MESETA_MAX - (m > MESETA_MAX ? MESETA_MAX : m) ? MESETA_MAX : m + amount;
    ram_w32(RAM_MONEY_OWNED, m);
    return m;
}

/* ---- debug: the worlds, for teleport and shops --------------------------------
 * Every place by world, then by kind: towns, dungeons, and the ways to other
 * worlds. Each arrives where an entrance puts the party: the exit entry in
 * `from`'s list (the game's own exit lists, read from the ROM) that leads to
 * `scene`. The game picks the scene's version for the generation being
 * played (UpdateSceneID), so one entry serves every generation. */
typedef struct { const char *name; uint16_t from, scene; uint8_t kind; } Place;

#define T PLACE_TOWN
#define D PLACE_DUNGEON
#define W PLACE_PASSAGE
static const Place k_landen[] = {
    { "Landen", 0x000, 0x05A, T }, { "Satera", 0x000, 0x03E, T },
    { "Yaata", 0x000, 0x05C, T },  { "Ilan", 0x000, 0x05E, T },
    { "Landen Castle dungeon", 0x03C, 0x078, D }, { "Landen Island Cave", 0x000, 0x07A, D },
    { "Landen-Aridia Cave", 0x000, 0x030, W }, { "Landen-Aquatica Cave", 0x000, 0x02C, W },
    { "Landen-Elysium Cave", 0x000, 0x1FC, W },
};
static const Place k_aridia[] = {
    { "Hazatak", 0x002, 0x062, T },
    { "Wren's Cave", 0x002, 0x080, D }, { "Control Tower", 0x002, 0x038, D },
    { "Landen-Aridia Cave", 0x002, 0x030, W }, { "Aquatica-Aridia Cave", 0x002, 0x02E, W },
    { "Aridia-Draconia Cave", 0x002, 0x1F8, W }, { "Aridia-Frigidia Cave", 0x002, 0x1FA, W },
    { "Edge to Terminus", 0x008, 0x002, W }, { "Edge to Elysium", 0x00C, 0x002, W },
    { "Edge to Laya's world", 0x0BA, 0x002, W },
};
static const Place k_aquatica[] = {
    { "Rysel", 0x004, 0x060, T }, { "Agoe", 0x004, 0x064, T }, { "Shusoran", 0x004, 0x066, T },
    { "Shusoran Castle", 0x00E, 0x044, T }, { "Cille", 0x004, 0x068, T },
    { "Sage Isle", 0x004, 0x248, D }, { "Shusoran dungeon", 0x066, 0x086, D },
    { "Cille dungeon", 0x068, 0x088, D },
    { "Landen-Aquatica Cave", 0x004, 0x02C, W }, { "Aquatica-Aridia Cave", 0x004, 0x02E, W },
    { "Edge to Draconia", 0x006, 0x004, W },
};
static const Place k_draconia[] = {
    { "Lensol", 0x006, 0x1CA, T }, { "Endora", 0x006, 0x1C8, T }, { "Techna", 0x006, 0x1C6, T },
    { "Lensol dungeon", 0x048, 0x0A8, D }, { "Techna dungeon", 0x052, 0x0AC, D },
    { "Aridia-Draconia Cave", 0x006, 0x1F8, W },
    { "Edge to Aquatica", 0x004, 0x006, W }, { "Edge to Terminus", 0x008, 0x006, W },
};
static const Place k_terminus[] = {
    { "Edge to Aridia", 0x002, 0x008, W }, { "Edge to Draconia", 0x006, 0x008, W },
    { "Edge to Frigidia", 0x00A, 0x008, W },
};
static const Place k_frigidia[] = {
    { "Mystoke", 0x00A, 0x1DC, T }, { "New Mota", 0x00A, 0x1E2, T },
    { "Mystoke dungeon", 0x1A4, 0x0AE, D },
    { "Aridia-Frigidia Cave", 0x00A, 0x1FA, W },
    { "Edge to Terminus", 0x008, 0x00A, W }, { "Edge to Elysium", 0x00C, 0x00A, W },
};
static const Place k_elysium[] = {
    { "North Divisia", 0x00C, 0x37A, T }, { "South Divisia", 0x00C, 0x1DE, T },
    { "Aerone", 0x00C, 0x1E0, T }, { "Divisia Castle", 0x1DE, 0x1A6, T },
    { "Rebel Cave", 0x00C, 0x1EC, D }, { "Divisia dungeon", 0x1A6, 0x0B0, D },
    { "Aerone dungeon", 0x1E0, 0x1F0, D },
    { "Landen-Elysium Cave", 0x00C, 0x1FC, W },
    { "Edge to Aridia", 0x002, 0x00C, W }, { "Edge to Frigidia", 0x00A, 0x00C, W },
};
/* Reached by spaceship: each arrives at its dungeon's way out. */
static const Place k_moons[] = {
    { "Dahlia", 0x1F2, 0x012, T }, { "Azura", 0x1F6, 0x014, T },
    { "Lashute", 0x240, 0x25C, T }, { "Skyhaven", 0x242, 0x25E, T },
    { "Dahlia dungeon", 0x012, 0x1F2, D }, { "Azura dungeon", 0x014, 0x1F6, D },
    { "Lashute dungeon", 0x25C, 0x240, D }, { "Skyhaven dungeon", 0x25E, 0x242, D },
};
/* Laya's world: the Cryogenic Temple is its one palace (added below). */
static const Place k_laya_world[] = {
    { "Edge to Aridia", 0x002, 0x0BA, W },
};
#undef T
#undef D
#undef W

static const struct { const char *name; const Place *places; int count; } k_worlds[] = {
    { "Landen",   k_landen,   COUNT(k_landen) },
    { "Aridia",   k_aridia,   COUNT(k_aridia) },
    { "Aquatica", k_aquatica, COUNT(k_aquatica) },
    { "Draconia", k_draconia, COUNT(k_draconia) },
    { "Terminus", k_terminus, COUNT(k_terminus) },
    { "Frigidia", k_frigidia, COUNT(k_frigidia) },
    { "Elysium",  k_elysium,  COUNT(k_elysium) },
    { "Satellites", k_moons, COUNT(k_moons) },
    { "Laya's world", k_laya_world, COUNT(k_laya_world) },
};
#define WORLD_LAYA 8

/* The Laya palaces: not exits but a list per world (LayaPalaceDataOffs:
 * {x, y, world it leads to, palace number there}, ending with a negative
 * x), in the order of the first seven worlds above. A teleport arrives
 * outside one, where leaving it puts the party (LayanPalaceExitLocOffs:
 * the world map's scene, then {x, y, screen x, screen y} per palace). */
#define PALACE_DATA      0x019F9Cu
#define PALACE_EXITS     0x01A05Eu
#define PALACE_WORLDS    7
#define PALACE_LAYA      7   /* the palace lists' entry for Laya's world */
#define MAX_PALACES      8
#define FROM_PALACE      0xFFFF

/* The palace lists' entry for world `w` of k_worlds, or -1. */
static int palace_world(int w)
{
    return w >= 0 && w < PALACE_WORLDS ? w : w == WORLD_LAYA ? PALACE_LAYA : -1;
}

static int palace_count(int w)
{
    w = palace_world(w);
    if (w < 0)
        return 0;
    uint32_t p = PALACE_DATA + (uint32_t)w * 2u;
    p += bus_read16(p);
    int n = 0;
    while (n < MAX_PALACES && !(bus_read16(p + (uint32_t)n * 6u) & 0x8000))
        n++;
    return n;
}

static const Place *palace_at(int w, int i)
{
    static Place s_palace;
    static char s_name[32];
    if (i < 0 || i >= palace_count(w))
        return NULL;
    int pw = palace_world(w);
    uint32_t p = PALACE_DATA + (uint32_t)pw * 2u;
    p += bus_read16(p);
    uint8_t to = bus_read8(p + (uint32_t)i * 6u + 4);
    if (to == PALACE_LAYA)
        snprintf(s_name, sizeof s_name, "Cryogenic Temple");
    else
        snprintf(s_name, sizeof s_name, "Palace to %s", to < PALACE_WORLDS ? k_worlds[to].name : "?");
    s_palace = (Place){ s_name, FROM_PALACE, (uint16_t)(pw << 8 | i), PLACE_PALACE };
    return &s_palace;
}

static const Place *place_at(int w, int i)
{
    if (w < 0 || w >= (int)COUNT(k_worlds) || i < 0)
        return NULL;
    if (i >= k_worlds[w].count)
        return palace_at(w, i - k_worlds[w].count);
    return &k_worlds[w].places[i];
}

int         Tweaks_WorldCount(void) { return COUNT(k_worlds); }
const char *Tweaks_WorldName(int w) { return w >= 0 && w < (int)COUNT(k_worlds) ? k_worlds[w].name : ""; }
int         Tweaks_PlaceCount(int w) { return w >= 0 && w < (int)COUNT(k_worlds) ? k_worlds[w].count + palace_count(w) : 0; }
const char *Tweaks_PlaceName(int w, int i) { const Place *p = place_at(w, i); return p ? p->name : ""; }
int         Tweaks_PlaceKind(int w, int i) { const Place *p = place_at(w, i); return p ? p->kind : 0; }

/* A scene's exit list: { word count - 1, then 16-byte entries }. */
static uint32_t exit_list(uint16_t scene, int *n)
{
    uint32_t list = ADDR_Scene_TransitionDataOffs + scene;
    list += (uint32_t)(int32_t)(int16_t)bus_read16(list);
    int16_t count = (int16_t)bus_read16(list);
    *n = count < 0 || count > 80 ? 0 : count + 1;
    return list + 2;
}

/* The exit entry in `from` leading to `to`, or 0. */
static uint32_t exit_entry(uint16_t from, uint16_t to)
{
    int n;
    uint32_t a = exit_list(from, &n);
    for (int e = 0; e < n; e++, a += 16)
        if (bus_read16(a + 4) == to)
            return a;
    return 0;
}

bool Tweaks_PlaceReachable(int w, int i)
{
    const Place *p = place_at(w, i);
    return p && (p->from == FROM_PALACE || exit_entry(p->from, p->scene));
}

static bool teleport_to_palace(int w, int i)
{
    uint32_t t = PALACE_EXITS + (uint32_t)w * 2u;
    t += bus_read16(t);
    ram_w16(RAM_SCENE_ID_SAVED, bus_read16(t));
    t += 2 + (uint32_t)i * 6u;
    ram_w16(RAM_SCENE_X_POS, bus_read16(t));
    ram_w16(RAM_SCENE_Y_POS, bus_read16(t + 2));
    ram_w8(RAM_SCREEN_X_POS, bus_read8(t + 4));
    ram_w8(RAM_SCREEN_Y_POS, bus_read8(t + 5));
    ram_bclr(RAM_GLOBAL_STATUS_FLAGS_4, 4);
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 4);   /* the scene reloads next frame */
    return true;
}

bool Tweaks_Teleport(int w, int i)
{
    const Place *p = place_at(w, i);
    if (!p || !Tweaks_FieldIdle())
        return false;
    if (p->from == FROM_PALACE)
        return teleport_to_palace(p->scene >> 8, p->scene & 0xFF);
    uint32_t a = exit_entry(p->from, p->scene);
    if (!a)
        return false;
    /* As walking through that entrance would (take_exit in obj_scene.c). */
    ram_w16(RAM_SCENE_ID_SAVED, bus_read16(a + 4));
    ram_w16(RAM_SCENE_X_POS, bus_read16(a + 6));
    ram_w16(RAM_SCENE_Y_POS, bus_read16(a + 8));
    ram_w8(RAM_SCREEN_X_POS, bus_read8(a + 12));
    ram_w8(RAM_SCREEN_Y_POS, bus_read8(a + 13));
    uint8_t kind = bus_read8(a + 14);
    if (kind == 1 || kind == 2) {   /* a dungeon's entrance: Escapipe leads back to it */
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_4, 4);
        ram_w16(RAM_ESCAPIPE_SCENE_TW, bus_read16(a + 4));
        ram_w16(RAM_ESCAPIPE_SCENE_TW + 2, bus_read16(a + 6));
        ram_w16(RAM_ESCAPIPE_SCENE_TW + 4, bus_read16(a + 8));
        ram_w8(RAM_ESCAPIPE_SCENE_TW + 6, bus_read8(a + 12));
        ram_w8(RAM_ESCAPIPE_SCENE_TW + 7, bus_read8(a + 13));
    } else {
        ram_bclr(RAM_GLOBAL_STATUS_FLAGS_4, 4);
    }
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 4);   /* the scene reloads next frame */
    return true;
}

/* ---- debug: shops, by world and town ---------------------------------------------
 * A town's shops are the shopkeepers in the scenes its doors lead to (two
 * steps: the shop, then its upstairs), in each generation's version of the
 * town. Their numbers say the kind (high byte) and the goods (low byte). */

static bool is_shopkeeper(uint32_t update)
{
    /* Obj_Shopkeeper and the townspeople who turn into one. */
    static const uint32_t k[] = { 0x2248, 0x2242, 0x2118, 0x213A, 0x21D2, 0x21EE, 0x220C };
    for (int i = 0; i < COUNT(k); i++)
        if (update == k[i])
            return true;
    return false;
}

static void item_name(uint8_t item, char *out, int n);

#define MAX_SHOP_ENTRIES 200
static struct {
    bool     scanned;
    int      count;
    uint8_t  world[MAX_SHOP_ENTRIES], town[MAX_SHOP_ENTRIES];
    uint16_t id[MAX_SHOP_ENTRIES];
    char     label[MAX_SHOP_ENTRIES][20];
    char     goods[MAX_SHOP_ENTRIES][40];
} s_shops;

static bool is_world_map(uint16_t scene)
{
    return scene < 0x16 || scene == 0x1E4 || scene == 0x1E6 || scene == 0x1E8 || scene == 0x1EA || scene == 0x378;
}

static bool is_listed_place(uint16_t scene, uint8_t kind)
{
    for (unsigned w = 0; w < COUNT(k_worlds); w++)
        for (int i = 0; i < k_worlds[w].count; i++)
            if (k_worlds[w].places[i].scene == scene && k_worlds[w].places[i].kind == kind)
                return true;
    return false;
}

/* Adds the shopkeepers' shop numbers in `scene` to ids (no repeats). */
static void shops_in_scene(uint16_t scene, uint16_t *ids, int *n, int max)
{
    uint32_t list = ADDR_Scene_NPCDataOffs + scene;
    list += (uint32_t)(int32_t)(int16_t)bus_read16(list);
    if (list >= 0x80000u)
        return;
    int16_t count = (int16_t)bus_read16(list);
    if (count < 0 || count > 60)
        return;
    list += 2;
    for (int i = 0; i <= count; i++, list += 10) {
        if (!is_shopkeeper(bus_read32(ADDR_NPCObjectPtrs + bus_read8(list))))
            continue;
        uint16_t id = bus_read16(list + 6);
        bool seen = false;
        for (int k = 0; k < *n; k++)
            seen |= ids[k] == id;
        if (!seen && *n < max)
            ids[(*n)++] = id;
    }
}

static void town_shops(uint16_t town, uint16_t *ids, int *n, int max)
{
    uint16_t todo[64], depth[64], seen[128];
    int nt = 0, ns = 0;
    /* The town and its versions for other generations / later events. */
    uint32_t a = ADDR_Scene_UpdateSceneOffs + town;
    a += (uint32_t)(int32_t)(int16_t)bus_read16(a);
    todo[nt] = town; depth[nt++] = 0;
    for (; !(bus_read8(a) & 0x80) && nt < 16; a += 4) {
        todo[nt] = bus_read16(a + 2);
        depth[nt++] = 0;
    }
    while (nt > 0) {
        nt--;
        uint16_t sc = todo[nt], dp = depth[nt];
        bool done = false;
        for (int k = 0; k < ns; k++)
            done |= seen[k] == sc;
        if (done || ns >= (int)COUNT(seen))
            continue;
        seen[ns++] = sc;
        shops_in_scene(sc, ids, n, max);
        if (dp >= 2)
            continue;
        int ne;
        uint32_t e = exit_list(sc, &ne);
        for (int k = 0; k < ne && nt < (int)COUNT(todo); k++, e += 16) {
            uint16_t to = bus_read16(e + 4);
            if (is_world_map(to) || is_listed_place(to, PLACE_TOWN) || is_listed_place(to, PLACE_DUNGEON))
                continue;
            todo[nt] = to;
            depth[nt++] = (uint16_t)(dp + 1);
        }
    }
}

static void scan_shops(void)
{
    s_shops.scanned = true;
    /* The order shops are listed in a town, by kind. Inns aren't listed:
     * saving is Debug's Save / Load. */
    static const uint8_t k_order[] = { 0, 1, 2, 5, 3, 4, 6 };
    static const char *const k_kind[] = {
        "Items", "Weapons", "Armour", "Clinic", "Church", "Technique store", "Fortune teller", "Inn",
    };
    static const char *const k_what[] = {
        "", "", "", "Healing and cures.", "Brings the fallen back.",
        "Techniques.", "Fortunes.", "Rest and save.",
    };
    for (unsigned w = 0; w < COUNT(k_worlds); w++)
        for (int t = 0; t < k_worlds[w].count; t++) {
            const Place *p = &k_worlds[w].places[t];
            if (p->kind != PLACE_TOWN)
                continue;
            uint16_t ids[32];
            int n = 0;
            town_shops(p->scene, ids, &n, COUNT(ids));
            for (unsigned o = 0; o < COUNT(k_order); o++) {
                int per_kind = 0, of_kind = 0;
                for (int i = 0; i < n; i++)
                    of_kind += (ids[i] >> 8) == k_order[o];
                for (int i = 0; i < n && s_shops.count < MAX_SHOP_ENTRIES; i++) {
                    unsigned kind = ids[i] >> 8;
                    if (kind != k_order[o])
                        continue;
                    int s = s_shops.count++;
                    s_shops.world[s] = (uint8_t)w;
                    s_shops.town[s] = (uint8_t)t;
                    s_shops.id[s] = ids[i];
                    per_kind++;
                    /* Two of a kind: the town's goods change with the generation. */
                    if (of_kind > 1)
                        snprintf(s_shops.label[s], sizeof s_shops.label[s], "%s %d", k_kind[kind], per_kind);
                    else
                        snprintf(s_shops.label[s], sizeof s_shops.label[s], "%s", k_kind[kind]);
                    char *g = s_shops.goods[s];
                    g[0] = 0;
                    if (kind < 3) {
                        uint32_t at = ADDR_ShopsInventoryData + (ids[i] & 0xFFu) * 5u;
                        for (uint32_t k = 0; k < 5; k++) {
                            uint8_t item = bus_read8(at + k);
                            if (item == 0xFF)
                                continue;
                            char name[16];
                            item_name(item, name, sizeof name);
                            size_t len = strlen(g);
                            snprintf(g + len, sizeof s_shops.goods[s] - len, "%s%s", len ? ", " : "", name);
                        }
                    } else {
                        snprintf(g, sizeof s_shops.goods[s], "%s", k_what[kind]);
                    }
                }
            }
        }
}

/* Shops are numbered across every world, in world and town order. */
int Tweaks_ShopCount(void)
{
    if (!s_shops.scanned)
        scan_shops();
    return s_shops.count;
}

int         Tweaks_ShopWorld(int s) { return s >= 0 && s < Tweaks_ShopCount() ? s_shops.world[s] : -1; }
int         Tweaks_ShopTown(int s)  { return s >= 0 && s < Tweaks_ShopCount() ? s_shops.town[s] : -1; }
const char *Tweaks_ShopLabel(int s) { return s >= 0 && s < Tweaks_ShopCount() ? s_shops.label[s] : ""; }
const char *Tweaks_ShopGoods(int s) { return s >= 0 && s < Tweaks_ShopCount() ? s_shops.goods[s] : ""; }

void Tweaks_OpenShop(int s)
{
    if (s < 0 || s >= Tweaks_ShopCount())
        return;
    /* What Obj_Shopkeeper does when spoken to across the counter. */
    uint16_t shop = s_shops.id[s];
    ram_w16(RAM_SHOP_ID, shop);
    uint32_t list = ADDR_ShopsInventoryData + (shop & 0xFFu) * 5u;
    for (uint32_t k = 0; k < 5; k++) {
        uint8_t item = bus_read8(list + k);
        ram_w16(RAM_SHOP_ITEMS + k * 2, item == 0xFF ? 0xFFFF : (uint16_t)(item << 4));
    }
    Rando_StockShop(shop & 0xFF, RAM_SHOP_ITEMS);
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_3, 4);
}

/* ---- where a saved game is ----------------------------------------------------- */

/* The scene a version stands in for: UpdateSceneOffs lists, for each base
 * scene, the versions later generations and events replace it with. */
#define MAX_SCENE 0x400
static uint16_t base_scene(uint16_t scene)
{
    static uint16_t s_base[MAX_SCENE / 2];
    static bool s_built;
    if (!s_built) {
        s_built = true;
        for (unsigned i = 0; i < COUNT(s_base); i++)
            s_base[i] = (uint16_t)(i * 2);
        uint16_t first = bus_read16(ADDR_Scene_UpdateSceneOffs);   /* the table ends where the lists start */
        for (uint16_t b = 0; b < first && b < MAX_SCENE; b += 2) {
            uint32_t a = ADDR_Scene_UpdateSceneOffs + b;
            a += (uint32_t)(int32_t)(int16_t)bus_read16(a);
            for (int k = 0; k < 16 && !(bus_read8(a) & 0x80); k++, a += 4) {
                uint16_t v = bus_read16(a + 2);
                if (v < MAX_SCENE && v != b && s_base[v / 2] == v)
                    s_base[v / 2] = b;
            }
        }
    }
    return scene < MAX_SCENE ? s_base[scene / 2] : scene;
}

/* The listed place `scene` is, or the world whose map it is. */
static const char *named_scene(uint16_t scene)
{
    /* A town or dungeon (Dahlia and Azura are world maps themselves). */
    for (unsigned w = 0; w < COUNT(k_worlds); w++)
        for (int i = 0; i < k_worlds[w].count; i++)
            if (k_worlds[w].places[i].scene == scene && k_worlds[w].places[i].kind != PLACE_PASSAGE)
                return k_worlds[w].places[i].name;
    /* A world map: the world whose list has a way onto it (its "Edge to"
     * entries arrive on its own map), else whose towns are entered from it. */
    if (is_world_map(scene)) {
        for (unsigned w = 0; w < COUNT(k_worlds); w++)
            for (int i = 0; i < k_worlds[w].count; i++)
                if (k_worlds[w].places[i].scene == scene)
                    return k_worlds[w].name;
        for (unsigned w = 0; w < COUNT(k_worlds); w++)
            for (int i = 0; i < k_worlds[w].count; i++)
                if (k_worlds[w].places[i].from == scene)
                    return k_worlds[w].name;
        return NULL;
    }
    for (unsigned w = 0; w < COUNT(k_worlds); w++)
        for (int i = 0; i < k_worlds[w].count; i++)
            if (k_worlds[w].places[i].scene == scene)
                return k_worlds[w].places[i].name;
    return NULL;
}

#define SCENE_LAYA_PALACE_TW 0x0B6
#define SCENE_LAYA_WORLD_TW  0x0BA
#define CRYOGENIC_PALACE     7

/* A name for where `scene` is: the place itself, else the nearest listed
 * place its exits lead to without crossing a world map (a house is in its
 * town, a dungeon's lower floors in the dungeon). */
static const char *place_of(uint16_t scene, int palace_world)
{
    scene = base_scene(scene);
    if (scene == SCENE_LAYA_PALACE_TW)
        return palace_world == CRYOGENIC_PALACE ? "Cryogenic Temple" : "Laya palace";
    if (scene == SCENE_LAYA_WORLD_TW)
        return "Laya's world";
    uint16_t queue[96];
    int head = 0, tail = 0;
    queue[tail++] = scene;
    while (head < tail) {
        uint16_t s = queue[head++];
        const char *name = named_scene(s);
        if (name)
            return name;
        if (is_world_map(s))
            continue;
        int n;
        uint32_t e = exit_list(s, &n);
        for (int k = 0; k < n; k++, e += 16) {
            uint16_t to = base_scene(bus_read16(e + 4));
            bool seen = false;
            for (int q = 0; q < tail; q++)
                seen |= queue[q] == to;
            if (!seen && tail < (int)COUNT(queue))
                queue[tail++] = to;
        }
    }
    return NULL;
}

/* A saved byte: the slot's bytes are 2 bus addresses apart. */
static uint8_t saved8(int file, uint32_t offset) { return bus_read8(SaveFileAddress(file) + offset); }
static uint16_t saved_wv(int file, int wv)
{
    uint32_t o = 0x0F00u + (uint32_t)wv * 2;   /* the window variables, from $D280 */
    return (uint16_t)(saved8(file, o) << 8 | saved8(file, o + 2));
}

void Tweaks_SlotName(int file, char *out, int n)
{
    if (file == SAVE_AUTO) {
        int len = snprintf(out, (size_t)n, "Auto: ");
        out += len;
        n -= len;
    }
    if (!Tweaks_SlotValid(file)) {
        snprintf(out, (size_t)n, "Empty");
        return;
    }
    Tweaks_DescribeSave(file, out, n);
}

/* The same for a game known to be there, without checking it. */
void Tweaks_DescribeSave(int file, char *out, int n)
{
    /* The leader's name and level, as the game's file list shows them. */
    char name[9];
    int len = 0;
    for (int i = 0; i < 8; i++) {
        uint8_t ch = saved8(file, 0x28u + (uint32_t)i * 2);
        if (ch < 0x20 || ch > 0x7E)
            break;
        name[len++] = (char)ch;
    }
    while (len && name[len - 1] == ' ')
        len--;
    name[len] = 0;
    int palace = saved_wv(file, 0x54) == SAVED_PALACE_MARK ? saved_wv(file, 0x52) >> 8 : -1;
    const char *where = place_of(saved_wv(file, 0x18), palace);
    if (where)
        snprintf(out, (size_t)n, "%s - Lv %u - %s", name, saved8(file, 0x7A), where);
    else
        snprintf(out, (size_t)n, "%s - Lv %u", name, saved8(file, 0x7A));
}
