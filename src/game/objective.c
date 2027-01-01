/*
 * objective.c - the port's "current objective" (Quality of Life).
 *
 * Not part of the original game. Each generation's quest is a list of
 * steps, each with what marks it done: the game's story flags (event_flags,
 * named in the disassembly's EventFlag_*), an item in a bag, or who is in
 * the party. The objective is the first step not done yet.
 *
 * The steps follow the walkthrough at huguesjohnson.com/ps3, written here
 * in our own words. Lines are at most 64 characters (two lines of the
 * window).
 */

#include "objective.h"

#include <string.h>

#include "game.h"
#include "rando.h"
#include "tweaks.h"

/* ---- what the game remembers ------------------------------------------- */

#define FLAG(n)  (ram_u8(RAM_EVENT_FLAGS + (n)) != 0)

/* Items by number (see the item list in tweaks.c). */
#define ITEM_SAPPHIRE      0xA1
#define ITEM_DRAGON_TEAR   0xA4
#define ITEM_MYSTERY_STAR  0xA8
#define ITEM_SUB_PARTS     0xAA
#define ITEM_AERO_PARTS    0xAB
#define ITEM_LAYA_PENDANT  0xAC

#define SLOTS       7      /* party slots of $80 in RAM_CHAR_STATS */
#define SLOT_NAME   0x27   /* the name in a slot ($C0A7 - $C080) */

/* With the Randomizer's key items: also once its original place is empty. */
static bool has_item(uint8_t item)
{
    return Rando_KeyItems() ? Rando_KeyStepDone((uint16_t)(item << 4)) : Tweaks_PartyHasItem(item);
}

static bool in_party(const char *name)
{
    if (Rando_People())
        return Rando_Met(name);
    size_t n = strlen(name);
    for (uint32_t s = 0; s < SLOTS; s++) {
        uint32_t slot = RAM_CHAR_STATS + s * 0x80;
        if (!ram_u16(slot))
            continue;   /* an empty slot (someone who left) */
        size_t k = 0;
        while (k < n && ram_u8(slot + SLOT_NAME + (uint32_t)k) == (uint8_t)name[k])
            k++;
        if (k == n)
            return true;
    }
    return false;
}

/* ---- the steps --------------------------------------------------------------- */

typedef bool (*Done)(void);
typedef struct { const char *text; Done done; } Step;

/* Rhys */
static bool rhys_kidnap(void)   { return FLAG(0x03); }   /* MaiaKidnapped */
static bool rhys_escape(void)   { return FLAG(0x07); }   /* PrisonBreakout */
static bool rhys_mieu(void)     { return FLAG(0x09); }   /* MieuJoined */
static bool rhys_lyle1(void)    { return FLAG(0x0C) || has_item(ITEM_SAPPHIRE); }   /* MeetingLyle */
static bool rhys_wren(void)     { return FLAG(0x0E); }   /* WrenJoined */
static bool rhys_weather(void)  { return FLAG(0x10); }   /* WeatherFixed */
static bool rhys_boat(void)     { return FLAG(0x11); }   /* RyselBoatTrips */
static bool rhys_lena(void)     { return FLAG(0x12); }   /* LenaJoined */
static bool rhys_moons(void)    { return FLAG(0x13); }   /* TwoMoons */
static bool rhys_cille(void)    { return FLAG(0x14); }   /* CilleKingDefeated */
static bool rhys_wed(void)      { return FLAG(0x15) || FLAG(0x16); }

static const Step k_rhys[] = {
    { "Go to the wedding in Landen Castle.", rhys_kidnap },
    { "Find a way out of the Landen dungeon.", rhys_escape },
    { "Search the forest northeast of Landen for a cyborg.", rhys_mieu },
    { "Have the old man in Yaata sail you to the island cave.", rhys_lyle1 },
    { "Open the cave east of Ilan, cross Aquatica to Aridia and find "
      "Wren in its western cave.", rhys_wren },
    { "Repair the weather control in Aridia's tower.", rhys_weather },
    { "Ask for a boat in Rysel and sail on to Shusoran.", rhys_boat },
    { "Enter Shusoran Castle through the town's fountain.", rhys_lena },
    { "Put the moon gems in the satellite control, upstairs in "
      "Aridia's tower.", rhys_moons },
    { "Go north through Shusoran Castle to Cille and save Maia.", rhys_cille },
    { "Choose who Rhys will marry.", rhys_wed },
};

/* Ayn */
static bool ayn_tear(void)     { return has_item(ITEM_DRAGON_TEAR) || FLAG(0x25); }
static bool ayn_gate(void)     { return FLAG(0x25); }   /* LensolGateOpen */
static bool ayn_thea(void)     { return FLAG(0x28); }   /* TheaJoined */
static bool ayn_sari(void)     { return FLAG(0x29); }   /* SariJoined */
static bool ayn_dragon(void)   { return FLAG(0x2A); }   /* LyleDead */
static bool ayn_rocket(void)   { return FLAG(0x30) || FLAG(0x31); }   /* AzuraSpaceshipBoard */
static bool ayn_siren(void)    { return FLAG(0x34); }   /* AynQuestEnd */
static bool ayn_wed(void)      { return FLAG(0x35) || FLAG(0x36); }

static const Step k_ayn[] = {
    { "Head south for news, then cross to Aridia: the family went "
      "west of Hazatak.", ayn_tear },
    { "Take Aridia's eastern cave to Draconia. Ask in Endora about "
      "Lensol's gate.", ayn_gate },
    { "Free Thea from the prison of Lensol Castle.", ayn_thea },
    { "See Lyle in Aridia, then go to Landen and win the Power Topaz "
      "from Sari.", ayn_sari },
    { "Go to Cape Dragon Spine, east of Endora, to reach Techna.", ayn_dragon },
    { "Find the rocket to Azura in Techna Castle's dungeon.", ayn_rocket },
    { "Defeat Siren in the dungeon of Azura's palace.", ayn_siren },
    { "Choose who Ayn will marry.", ayn_wed },
};

/* Nial */
static bool nial_alair(void)   { return FLAG(0x49); }   /* AlairRescue */
static bool nial_ryan(void)    { return FLAG(0x4E); }   /* RyanJoined */
static bool nial_laya(void)    { return FLAG(0x4F); }   /* LayaJoined */
static bool nial_pendant(void) { return has_item(ITEM_LAYA_PENDANT); }
static bool nial_ship(void)    { return FLAG(0x50) || FLAG(0x51); }   /* DahliaSpaceshipBoard */
static bool nial_lune(void)    { return FLAG(0x51); }   /* Dahlia */
static bool nial_wed(void)     { return FLAG(0x55) || FLAG(0x56); }

static const Step k_nial[] = {
    { "Through Satera and its southern cave to Elysium; free Alair in "
      "Divisia Castle.", nial_alair },
    { "Find the rebels in the cave west of South Divisia.", nial_ryan },
    { "Take the cave south of Ilan to Aridia and find the whirlpool "
      "near Hazatak.", nial_laya },
    { "Open Aridia's southwestern cave; get Laya's Pendant in "
      "Mystoke Castle.", nial_pendant },
    { "Through the palace to Elysium; take Aerone's ship to Dahlia.", nial_ship },
    { "Face Lune in the Dahlia dungeon.", nial_lune },
    { "Choose who Nial will marry.", nial_wed },
};

/* The third generation */
static bool g3_sub(void)       { return has_item(ITEM_SUB_PARTS); }
static bool g3_laya(void)      { return in_party("Laya") || has_item(ITEM_MYSTERY_STAR) || has_item(ITEM_LAYA_PENDANT); }
static bool g3_pendant(void)   { return has_item(ITEM_LAYA_PENDANT); }
static bool g3_kara(void)      { return in_party("Kara") || FLAG(0x88) || FLAG(0xA8); }
static bool g3_aero(void)      { return has_item(ITEM_AERO_PARTS); }
static bool g3_laya_aron(void) { return in_party("Laya"); }
/* With the Randomizer's weapon hunt, the first of these three waits for all
 * five weapons and the last for the word; their texts are below. */
static bool g3_orakio(void)    { return Rando_Weapons() ? Rando_WeaponsFound() == RANDO_WEAPONS : FLAG(0xE3); }
static bool g3_miun(void)      { return Rando_Weapons() || FLAG(0xE4); }
static bool g3_siren(void)
{
    return Rando_StoryItems() ? Rando_StoryFound(RANDO_NEI) :
           Rando_Weapons() ? FLAG(0xE6) : FLAG(0xE5) || FLAG(0xE9);
}
static bool g3_nei(void)       { return FLAG(0xE7); }   /* NeiWeapons */
static bool g3_rulakir(void)   { return FLAG(0xE8); }   /* RulakirDefeated */
static bool g3_dark(void)      { return FLAG(0xEA); }   /* DarkForce */

#define STEPS_ELYSIUM_TO_DAHLIA \
    { "Take the southern cave to Elysium; get the Sub Parts in the "  \
      "Rebel Cave.", g3_sub },                                        \
    { "Go to Aridia and wake Laya, at the whirlpool near Hazatak.", g3_laya }, \
    { "Open Aridia's southwestern cave; get Laya's Pendant in "       \
      "Mystoke Castle.", g3_pendant },                                \
    { "Through the palace to Elysium; take Aerone's ship to Dahlia.", g3_kara }, \
    { "Get the Aero Parts in the Dahlia dungeon.", g3_aero }

#define STEPS_ENDING \
    { "Visit Skyhaven, then take Orakio's Sword from the Sunken "     \
      "Palace by Yaata.", g3_orakio },                                \
    { "Look for Miun just north of Hazatak, in Aridia.", g3_miun },   \
    { "Sail from the dock near Rysel to Sage Isle and face Siren.", g3_siren }, \
    { "Take the five legendary weapons to the elders of Skyhaven.", g3_nei }, \
    { "Fly east over Terminus to LaShute and defeat Rulakir.", g3_rulakir }, \
    { "Defeat Dark Force in the dungeon of LaShute.", g3_dark }

static const Step k_sean[] = { STEPS_ELYSIUM_TO_DAHLIA, STEPS_ENDING };
static const Step k_crys[] = { STEPS_ELYSIUM_TO_DAHLIA, STEPS_ENDING };
static const Step k_adan[] = {
    { "Reach Aerone (by Elysium or Aridia) and take its ship to "
      "Dahlia.", g3_kara },
    { "Get the Aero Parts in the Dahlia dungeon.", g3_aero },
    STEPS_ENDING,
};
static const Step k_aron[] = {
    { "Get the Aero Parts in the Dahlia dungeon.", g3_aero },
    { "Fly from Aerone's airport to Laya's palace, then find Laya at "
      "Aridia's whirlpool.", g3_laya_aron },
    STEPS_ENDING,
};

#define STEPS(a) { a, (int)(sizeof(a) / sizeof(a[0])) }
static const struct { const Step *steps; int count; } k_generations[] = {
    STEPS(k_rhys), STEPS(k_ayn), STEPS(k_nial), STEPS(k_sean),
    STEPS(k_crys), STEPS(k_adan), STEPS(k_aron),
};

const char *Objective_Current(void)
{
    if (ram_u16(RAM_GAME_SCREEN_INDEX) != SCREEN_MAINGAME)
        return NULL;
    uint16_t gen = ram_u16(RAM_GENERATION_INDEX);
    if (gen >= sizeof k_generations / sizeof k_generations[0])
        return NULL;
    for (int i = 0; i < k_generations[gen].count; i++)
        if (!k_generations[gen].steps[i].done()) {
            const Step *s = &k_generations[gen].steps[i];
            if (Rando_Weapons() && s->done == g3_orakio)
                return "Find the five legendary weapons, in any generation.";
            if (Rando_StoryItems() && s->done == g3_siren && FLAG(0xE6))
                return "Find the Nei word, in any generation.";
            if (Rando_StoryItems() && s->done == g3_siren)
                return "Find the Nei word. The elders of Sage Isle have something to give, too.";
            if (Rando_StoryItems() && s->done == g3_dark &&
                !(Rando_StoryFound(RANDO_MEGIDO) && Rando_StoryFound(RANDO_GRANTZ)))
                return "Find Megido and Grantz, then face Dark Force in LaShute's dungeon.";
            if (Rando_Weapons() && s->done == g3_siren)
                return "Sail to Sage Isle and learn the lost word from its elders.";
            return s->text;
        }
    return "The quest is done.";
}
