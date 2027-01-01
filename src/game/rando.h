/*
 * rando.h - the Randomizer mode: a second game beside the normal one, with
 * its own save file. The title box's Randomizer page starts it.
 *
 * What is where follows from the seed alone, so two players with the same
 * seed get the same game. The seed is kept in each saved game (save.c).
 * With the mode off, every hook gives back what the original has.
 */
#ifndef PS3_GAME_RANDO_H
#define PS3_GAME_RANDO_H

#include <stdbool.h>
#include <stdint.h>

#define RANDO_SEED_MAX 99999999u   /* eight digits: easy to read out and type */

/* The mode being played. Changing it changes the save file too. */
bool     Rando_Active(void);
void     Rando_SetActive(bool on);

/* The seed the next new game gets: random until the player types one. */
uint32_t Rando_NextSeed(void);
void     Rando_SetNextSeed(uint32_t seed);
void     Rando_RollNextSeed(void);

/* A new game begins with the next seed; a loaded one with its own. Neither
 * does anything outside the mode. */
void     Rando_NewGame(void);
uint32_t Rando_Seed(void);

/* Which rules a game was started with. 1: only the chests are shuffled. 2:
 * the generations too, as below. 3: the key items as well. A game keeps its
 * rules for good. 4: and the five legendary weapons. 5: and the Nei word,
 * Megido and Grantz. 6: and bosses and shops as places. 7: and people.
 * 8: the heroes as people, one party for all generations, nobody brings
 * anything along, and every row of a shop as a place. */
#define RANDO_RULES 10
int      Rando_Rules(void);
void     Rando_SetGame(uint32_t seed, int rules, int options);
/* From rules 8, chosen on the Randomizer page for a new game. Without people
 * shuffled, the heroes join with their generations and the others where the
 * story has them join. */
#define RANDO_SHUFFLE_SHOPS  1
#define RANDO_SHUFFLE_PEOPLE 2
#define RANDO_ANY_STARTER    4   /* with people shuffled: the seed chooses who starts, Rhys is a find */
#define RANDO_EARLY_WEAPON   8   /* one of the three chests in the first cell has a weapon for the starter */
#define RANDO_XP_BUNDLES    16   /* ten chests and bosses give experience too (rules 10) */
/* Told on the map after a battle: how many on the bench rose in level. */
void     Rando_PartyRose(int count, const char *last, int level);   /* an XP bundle */
void     Rando_BenchRose(int count, const char *last, int level);
int      Rando_Starter(void);    /* who begins the game: a person, as in roster.h */
int      Rando_Options(void);
bool     Rando_OneParty(void);   /* rules 8: roster.h */

/* ---- eras (from rules 2) ---------------------------------------------------------
 * The seven generations are played side by side. Rhys's is open from the
 * start; the key to each of the others is in a chest or comes with a
 * wedding. Every era keeps its own story, place, hero and companions. Shared
 * by all: the chests, Meseta, Mieu and Wren with what they carry, and the
 * finale's story flags ($E0 on). A wedding doesn't end the generation. */
#define ERAS 7
bool        Rando_Eras(void);          /* the mode is on, with eras */
/* A scene of generation `era`'s story, got to in another one: it has to wait. */
bool        Rando_NotHere(int era);
const char *Rando_EraName(int era);
bool        Rando_EraOwned(int era);
bool        Rando_EraVisited(int era);
bool        Rando_EraWed(int era);     /* this era's wedding has been held */
/* Whether the party can leave for another era now: on foot with nothing
 * going on, and not in the middle of a scene that couldn't be resumed. */
bool        Rando_CanSwitch(void);
void        Rando_RequestEra(int era);
bool        Rando_RunRequest(void);    /* once a frame on the field; true: switched */
/* A chest, wedding or companion gave `item`; true when it was an era's key
 * or a key item, which need no room in a bag. */
bool        Rando_TakeKey(uint16_t item);
uint16_t    Rando_WeddingGift(int era);   /* as Rando_ChestContents, for eras 0 to 2 */
void        Rando_Wedding(void);       /* the bride has been chosen */

/* ---- key items (from rules 3) ------------------------------------------------
 * The four gems, Laya's Pendant and Wren's three parts can be in any chest,
 * at a wedding or with Thea or Ryan, and Laya. They are kept in a list all
 * eras share, not in a bag, and the locks look at that list. */
#define RANDO_KEY_ITEMS 8
bool        Rando_KeyItems(void);
uint16_t    Rando_KeyItem(int i);
/* A chest has just been opened: the XP bundle with its find, if any. */
void        Rando_ChestOpened(uint8_t id);
uint32_t    Rando_PlaceXp(int place);   /* that bundle's size, 0: none */              /* item id, 0 <= i < RANDO_KEY_ITEMS */
bool        Rando_IsKeyItem(uint16_t item);
bool        Rando_HasKeyItem(uint16_t item);
bool        Rando_KeyStepDone(uint16_t item);  /* found, or its original place is empty */
uint16_t    Rando_JoinGift(bool laya);         /* as Rando_ChestContents */
/* Thea or Ryan, or Laya, joins: call before their chest flag is set. */
void        Rando_Joined(const char *whose, bool laya);

/* ---- the legendary weapons (from rules 4) ---------------------------------------
 * Orakio's Sword, Miun's Claw, the Siren Shot, Laya's Bow and Lune's Slicer
 * can be in any chest, or where the sword was. Laya, Gwyn and Kara start
 * with something else. With all five found, wherever they are now, Sage Isle
 * tells the word and Skyhaven turns them into Nei's weapons. */
#define RANDO_WEAPONS 5
bool        Rando_Weapons(void);
uint16_t    Rando_Weapon(int i);              /* item id, 0 <= i < RANDO_WEAPONS */
bool        Rando_WeaponFound(int i);
int         Rando_WeaponsFound(void);
bool        Rando_IsWeapon(uint16_t item);
uint16_t    Rando_SwordContents(void);        /* as Rando_ChestContents */
uint16_t    Rando_StartingItem(uint16_t item);

/* ---- the Nei word, Megido and Grantz (from rules 5) -----------------------------
 * Three more things to find, anywhere before the finale; the elders of Sage
 * Isle, once all five weapons are found, are one more place. Skyhaven waits
 * for the word, and Dark Force's chest for the other two. */
#define RANDO_STORY_ITEMS 3
enum { RANDO_NEI, RANDO_MEGIDO, RANDO_GRANTZ };
bool        Rando_StoryItems(void);
const char *Rando_StoryName(int i);
bool        Rando_StoryFound(int i);
int         Rando_StoryItem(uint16_t contents);   /* which one a place holds, or -1 */
/* For the script (dialogue.c): whether `flag` is set, as the entry at ROM
 * address `entry` is to see it; and the entry to show in place of `entry`. */
bool        Rando_ScriptFlag(uint32_t entry, uint8_t flag);
uint32_t    Rando_ScriptEntry(uint32_t entry);

/* ---- bosses and shops (from rules 6) ---------------------------------------------
 * Beating a boss gives something, once. Each weapon and armour shop has one
 * thing to find among its goods, sold once. */
enum { RANDO_LYLE, RANDO_CILLE_KING, RANDO_SARI, RANDO_SIREN, RANDO_LUNE, RANDO_RULAKIR, RANDO_BOSSES };
bool        Rando_Checks(void);
void        Rando_BossBeaten(int boss);
/* A shop opens, its five words at `items` filled in: adds the thing to find. */
void        Rando_StockShop(int number, uint32_t items);
bool        Rando_ShopCheck(int row);   /* this row is a find */
bool        Rando_SoldOut(void);        /* every find here is bought, and there is nothing else */
void        Rando_ShopSeen(void);       /* its goods are on show */
uint16_t    Rando_ShopPrice(int row);
bool        Rando_BuyCheck(uint32_t items, int row);   /* false: not enough Meseta */
const char *Rando_ContentsName(uint16_t contents);
/* What a thing is worth to the player, shown by the colour of its name: white,
 * blue for the two best of each kind of gear someone can wear, and gold for
 * what the game can't be finished without. */
enum { RANDO_FILLER, RANDO_USEFUL, RANDO_PROGRESSION };
int         Rando_Class(uint16_t contents);      /* filler with the mode off */
const char *Rando_MarkedName(uint16_t contents); /* its name, coloured for f1menu_notice */
uint16_t    Rando_ContentsColour(uint16_t contents);   /* for window text: cell bits */
uint16_t    Rando_TextColour(uint32_t name);     /* the same, for the name at this address */
/* For the item info box; false: a plain item. */
bool        Rando_ContentsInfo(uint16_t contents, char *l1, char *l2, int n);

/* ---- the people (from rules 7) ----------------------------------------------------
 * Ten companions, one of each name, can be anywhere but in a shop, and each
 * meeting where the story has someone join gives something, once. Whoever is
 * found follows in every era; the story goes on as if its own people were
 * there. Wren's parts need him found. */
#define RANDO_PEOPLE 17                    /* the last seven, the heroes, from rules 8 */
bool        Rando_People(void);
int         Rando_PeopleCount(void);
const char *Rando_PersonName(int i);
int         Rando_Person(int i);          /* as roster.h numbers them */
bool        Rando_PersonFound(int i);
void        Rando_StoryMembers(int n);    /* `n` more join, unless people are shuffled */
void        Rando_Meet(int slot);         /* the story has whoever is in this slot join */
bool        Rando_Met(const char *name);  /* they would have joined in this era */

/* ---- the tracker ---------------------------------------------------------------
 * Every place that gives something, by area. What a place holds is only for
 * showing once it is done, or seen for sale in a shop. "Open" goes by the same rules the seeds are made
 * with: what can only be had for a while counts as closed. */
#define RANDO_AREAS 44
const char *Rando_AreaName(int area);
int         Rando_AreaPlace(int area, int n);   /* its nth place, or -1 */
const char *Rando_PlaceName(int place);
bool        Rando_PlaceDone(int place);
/* Only for the tracker: a shop's find seen for sale but not wanted counts as done
 * there. It stays on sale, and nothing else changes. */
bool        Rando_CanJunk(int place);
bool        Rando_PlaceJunked(int place);
void        Rando_JunkPlace(int place, bool junk);
bool        Rando_PlaceSeen(int place);         /* a shop's: its find has been seen for sale */
uint16_t    Rando_PlacePrice(int place);        /* a shop's */
bool        Rando_PlaceOpen(int place);         /* with an era and keys owned now */
uint16_t    Rando_PlaceContents(int place);
const char *Rando_PlaceOnly(int place);         /* the one generation with this chest, or NULL */
const char *Rando_PlaceHelp(int place);         /* with whom, or what is missing */

/* Whether every era and key item can be reached with the seed being played (tests). */
bool        Rando_SeedWorks(void);

/* For save.c: a saved game's record of all this. */
#define RANDO_STATE_BYTES 4
void     Rando_StoreState(uint8_t out[RANDO_STATE_BYTES]);
void     Rando_LoadState(const uint8_t in[RANDO_STATE_BYTES]);
uint8_t *Rando_EraImages(void);        /* ERAS images of SAVE_IMAGE bytes */

/* What chest `id` holds: `original` (the ROM's word: an item, or bit 15 and
 * an amount of Meseta) with the mode off. */
#define RANDO_KEY 0x4000u   /* + the era: its key */
uint16_t Rando_ChestContents(uint8_t id, uint16_t original);

#endif
