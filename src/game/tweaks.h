/*
 * tweaks.h - the port's own Quality of Life options and cheats, where they
 * reach into the game (F1 menu: Quality of Life, Cheats).
 *
 * Every hook is a no-op with the options at their defaults, so the game
 * plays exactly as the original unless the player turns something on.
 */
#ifndef PS3_GAME_TWEAKS_H
#define PS3_GAME_TWEAKS_H

#include <stdbool.h>
#include <stdint.h>

/* ---- the choices offered (index stored in the settings) ---- */
int         Tweaks_EncounterChoices(void);
const char *Tweaks_EncounterName(int i);
int         Tweaks_EncounterDefault(void);   /* x1 */
int         Tweaks_RewardChoices(void);
const char *Tweaks_RewardName(int i);
int         Tweaks_RewardDefault(void);      /* x1 */

/* ---- hooks the game calls ---- */
/* Random battles: how many steps of the encounter countdown this step
 * counts for (1 with the default rate, 0 with none). The map code takes
 * them back with Tweaks_EncounterUndo when the player didn't move. */
int  Tweaks_EncounterTicks(void);
int  Tweaks_EncounterUndo(void);
/* The countdown's starting value (steps to the next battle), shortened
 * for rates above x1. */
uint8_t Tweaks_EncounterStart(uint8_t steps);
/* Battle rewards with the multipliers applied; `alive` living members
 * share the experience (each share has to fit in 16 bits). */
uint32_t Tweaks_Experience(uint32_t exp, unsigned alive);
uint32_t Tweaks_Meseta(uint32_t meseta);
/* Text speed (F1 menu, Display). The game's own setting is chosen at the
 * game select and kept in the save as frames a message stays up; this
 * overrides it without ever writing it, so the save keeps its own. */
int         Tweaks_TextSpeedChoices(void);
const char *Tweaks_TextSpeedName(int i);
uint8_t     Tweaks_MessageFrames(uint8_t saved);   /* in place of $D11C */
bool        Tweaks_TextInstant(void);             /* field text: no line by line scroll */
/* Battle parallax (F1 menu, Display): the scroll speed of one 8-line band
 * (0-27, top to bottom) of battle background `bg`, in 1/16 pixel a frame.
 * `original` is the ROM's own speed, returned as it is with the option off. */
int         Tweaks_BattleScroll(unsigned bg, int band, int original);

/* Fast walk and event skip (F1 menu, Quality of Life; the Fast button). */
int         Tweaks_WalkSpeedChoices(void);
const char *Tweaks_WalkSpeedName(int i);
/* Called by the main loop before the party moves: while Fast is held on
 * foot, moves the player and the party extra pixels (nothing else). */
void Tweaks_FastWalk(void);
/* Events hurried along: the host runs several game frames per frame. */
bool Tweaks_EventSkipping(void);
/* A text box page may go on without A (Fast held, event skip on). */
bool Tweaks_SkipText(void);
/* Around story screens run from the field (space, ending, transform...). */
void Tweaks_SetStoryScreen(bool on);
/* A boat or shuttle ride, which the Fast button hurries like an event. */
void Tweaks_SetRide(bool on);
/* Extra moves this frame for Wren's vehicles while Fast is held. */
int  Tweaks_VehicleExtraMoves(void);
/* A shuttle flight, from boarding to landing: no minimap. */
void Tweaks_SetFlight(bool on);
bool Tweaks_InFlight(void);

bool Tweaks_InfiniteHP(void);
bool Tweaks_LevelUpEveryBattle(void);

/* Once a frame while the game runs (not while the F1 menu is open). */
void Tweaks_Frame(void);

/* ---- things the F1 menu can do in the game ---- */
/* The player is walking around a map with nothing else going on: no
 * menu, shop, battle, conversation or cutscene, and not mid-step. */
bool Tweaks_FieldIdle(void);
/* The map is on screen and in RAM (no menu, shop, battle or conversation
 * has taken over the screen or the RAM the map lives in). */
bool Tweaks_FieldShown(void);
/* Set around the field's fades (doors, battles): the field is still what
 * is on screen, so the map zoom stays. */
void Tweaks_SetFieldFading(bool fading);
/* DrawFullMap puts the map on the planes; turning the display off is
 * where a sub-screen replaces it. */
void Tweaks_SetFieldDrawn(bool drawn);
/* Around the field's talk / search script: its windows sit over the map. */
void Tweaks_SetFieldScript(bool on);
/* The field is on screen in its own colours: no fade, no sub-screen. */
bool Tweaks_FieldSettled(void);
/* Field_requests marks when it is inside a sub-screen (menu, battle...). */
void Tweaks_SetFieldBusy(bool busy);
/* Saves to file 0-6 as an inn would. Only when Tweaks_FieldIdle. */
void Tweaks_MarkPlace(void);   /* notes where the party is, for a save to resume */
void Tweaks_SaveGame(int slot);
/* A file as the file lists show it ("Rhys - Lv 5 - Landen") or "Empty". */
void Tweaks_SlotName(int slot, char *out, int n);
void Tweaks_DescribeSave(int file, char *out, int n);
/* How many save files there are: the game's two, or seven (QoL). */
int  Tweaks_SaveFiles(void);
/* Auto-save (QoL): each frame of the field, before anything else. Entering
 * another map saves the game in a file of its own, SAVE_AUTO. Here: a game
 * starts or was loaded, so where it is isn't new. */
void Tweaks_AutoSave(void);
void Tweaks_AutoSaveHere(void);
/* The file holds a game that can be loaded. */
bool Tweaks_SlotValid(int slot);
/* Loading from the F1 menu: the request is kept outside the game's RAM,
 * the game starts over (GameRestart) and loads it instead of showing the
 * title. Tweaks_TakeLoad: the slot asked for and the request cleared, or -1. */
void Tweaks_RequestLoad(int slot);
/* The F1 menu's Return to title: the game starts over at the title screen
 * (LoadPending is true until it does). */
void Tweaks_RequestTitle(void);
bool Tweaks_TakeTitle(void);
/* The title box's Start / Continue: the title goes on to the game select
 * as if Start had been pressed. */
void Tweaks_TitleGo(void);
void Tweaks_SetTitleBox(bool on);   /* off for runs scripted with --press */
bool Tweaks_TitleBox(void);
bool Tweaks_TakeTitleGo(void);
bool Tweaks_LoadPending(void);
int  Tweaks_TakeLoad(void);

/* Debug: the worlds, and in each its towns, dungeons and ways to other
 * worlds (PLACE_*). Teleporting reloads the scene there on the next frame,
 * as walking in would; only when Tweaks_FieldIdle. */
enum { PLACE_TOWN, PLACE_DUNGEON, PLACE_PASSAGE, PLACE_PALACE };
int         Tweaks_WorldCount(void);
const char *Tweaks_WorldName(int w);
int         Tweaks_PlaceCount(int w);
const char *Tweaks_PlaceName(int w, int i);
int         Tweaks_PlaceKind(int w, int i);
bool        Tweaks_PlaceReachable(int w, int i);   /* its entrance is in the ROM */
bool        Tweaks_Teleport(int w, int i);

/* Debug: every town's shops (in each generation), numbered across all the
 * worlds in world and town order. Tweaks_ShopTown is the town's place. */
int         Tweaks_ShopCount(void);
int         Tweaks_ShopWorld(int s);
int         Tweaks_ShopTown(int s);
const char *Tweaks_ShopLabel(int s);   /* "Weapons", "Items 2" */
const char *Tweaks_ShopGoods(int s);   /* "Knife, Short Swd, Needle" */
/* Opens shop s as if its shopkeeper was spoken to (Tweaks_FieldIdle). */
void Tweaks_OpenShop(int s);

/* Anyone in the party carries this item (by number). The minimap needs
 * the Monitor, the game's own map item. */
bool Tweaks_PartyHasItem(uint8_t item);
bool Tweaks_HaveMonitor(void);
void Tweaks_RestorePalace(void);   /* a game saved in a Laya palace: which one */
void Tweaks_SetPortraitScene(bool on);   /* MainGame_Dialogue's portrait screen */
bool Tweaks_PortraitScene(void);
/* Wren's part from this chest ($2E Aqua, $3A Sub, $42 Aero): its chest
 * opened, or the part in a bag. */
bool Tweaks_HavePart(uint8_t chest);

/* Debug: every item by number (some names are blank: unused numbers);
 * giving one puts it in the first bag with room, writes that member's
 * name to `who` and returns the member, or -1 when every bag is full. */
int         Tweaks_ItemCount(void);
const char *Tweaks_ItemName(int i);
int         Tweaks_GiveItem(int i, char *who, int n);
/* Give item, to one member: false if their bag is full. */
bool        Tweaks_GiveItemTo(int i, int member);
int         Tweaks_PartySize(void);
bool        Tweaks_BagFull(int member);
int         Tweaks_BagCount(int member);
void        Tweaks_MemberName(int member, char *who, int n);
/* Up to four short lines on an item (an item word: its number in bits
 * 4-11): where it is worn and its numbers, or what it does; who can wear
 * it; if it hits several enemies; what using it does, and where. */
#define ITEM_INFO_LINES 4
#define ITEM_INFO_LEN   37   /* 36 characters a line */
void        Tweaks_ItemInfo(uint16_t item, char out[ITEM_INFO_LINES][ITEM_INFO_LEN]);
/* The item under the cursor in a game list this frame (the info box). */
/* `row`: the box's top row on screen (it is 6 rows high). */
#define HOVER_TOP     0
#define HOVER_BOTTOM  22
#define HOVER_SHOP    20   /* over the shop's message window */
void        Tweaks_HoverItem(uint16_t item, int row);
/* The same for a technique (its id, even) of the party member in `slot`. */
void        Tweaks_HoverTech(int slot, uint8_t tech, int row);
bool        Tweaks_HoveredItem(uint16_t *item, int *row);
/* Adds Meseta (at most 9,999,999 in all); returns the new total. */
uint32_t    Tweaks_GiveMeseta(uint32_t amount);

#endif
