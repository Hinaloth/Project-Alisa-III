/*
 * roster.h - the Randomizer's bench and bank: everyone who has joined in any
 * era, of whom the party takes along whom it likes, and the items kept out
 * of the bags. Shared by all eras; only with eras on (Rando_Eras).
 *
 * A person is one of the 21 people of the seven generations (the hero and
 * two companions of each), or Mieu or Wren. The game's five party slots stay
 * what the story expects: slot 0 is always the era's own hero, and someone
 * who hasn't joined yet waits in their own slot. With people shuffled
 * (Rando_People) the slots after the hero's fill as people are found. From
 * rules 8 (Rando_OneParty) the heroes are people like the others: one party,
 * of anyone found, goes through all the generations.
 */
#ifndef PS3_GAME_ROSTER_H
#define PS3_GAME_ROSTER_H

#include <stdbool.h>
#include <stdint.h>

#define PERSONS     23
#define PERSON_MIEU 21
#define PERSON_WREN 22
#define PARTY_SLOTS 5
#define NOBODY      0xFF

/* ---- for rando.c: moving between eras ---- */
void Roster_NewGame(void);
/* The party has just been set up for a new game: whoever starts it instead
 * of Rhys takes his place. */
void Roster_Starter(void);
/* A generation is being set up: the sprite of whoever leads the party, before
 * the screen fades in. */
void Roster_LeaderArt(void);
uint8_t Roster_Class(int person);   /* PersonClass */
/* Their face: CharacterPortrait. */
bool Roster_Portrait(int person, uint8_t pixels[64 * 64], uint16_t colours[16]);
void Roster_Leave(int era);       /* the party in RAM is put away */
void Roster_MieuAndWren(void);    /* into their slots, for a generation's start */
void Roster_Began(int era);       /* a generation has just been set up */
/* With people shuffled: those who walked with the last era's hero come along. */
void Roster_Follow(int from, int era);
/* Someone was found; true: there was room in the party. */
bool Roster_Found(int person);
/* From rules 8: whether each shop row's find is sold, or has been seen. */
uint8_t *Roster_SlotBits(bool seen);
uint8_t *Roster_JunkBits(void);               /* shop checks the player gave up on */
/* Once a frame on the field: who joined is given a place in the row. */
void Roster_Newcomers(void);
void Roster_Resume(int era);      /* its party, as it is now, into RAM */

/* ---- for save.c ---- */
#define ROSTER_BYTES 0x1000
uint8_t *Roster_Data(void);
/* A game from a build without a roster: made from the party in RAM and the
 * eras' images. */
bool     Roster_Missing(const uint8_t *data);
void     Roster_Import(void);

/* The walking sprites of those from other eras. After the era's own have
 * been loaded. */
void Roster_LoadArt(void);
/* Their faces, after the menu's scene has been loaded. */
void Roster_LoadFaces(void);

/* ---- the bench ---- */
int         Roster_InSlot(int slot);          /* the person there */
bool        Roster_Available(int person);     /* has joined somewhere */
bool        Roster_InParty(int person);
const char *Roster_Name(int person);
int         Roster_Level(int person);
const char *Roster_From(int person);          /* the era, or "" for Mieu and Wren */
/* Why the member in this slot must stay, or NULL. */
const char *Roster_WhyStays(int slot);
/* Why this person can't join now, or NULL. */
const char *Roster_WhyNot(int slot, int person);
bool        Roster_Swap(int slot, int person);

/* A battle gave each of the party this much: those on the bench get as much,
 * half, or nothing (Quality of Life), and rise in level with it. Like the
 * party's, the fallen get none. */
void        Roster_BenchExperience(uint32_t share);
/* An XP bundle: as much for each of the party, and the bench's share. */
void Roster_PartyExperience(uint32_t share);

/* ---- shops (from rules 8): whom to buy for or sell from ----
 * Page 0 is the party. The others put those on the bench in its place in
 * RAM, five at a time; the shop goes back to page 0 before anything else. */
int         Roster_ShopPages(void);
int         Roster_ShopPage(void);
void        Roster_ShowShopPage(int page);

/* ---- the bank: a count for each item number ---- */
#define BANK_ITEMS 0xAD
int  Bank_Count(int item);
bool Bank_Put(uint16_t item);             /* false: no room even there */
void Bank_Turn(int item, int into);       /* all of one become another */
bool Bank_Open(void);                     /* not in a dungeon */
bool Bank_Withdraw(int item, int member); /* false: the bag is full */
/* The member's bag: how many items, each one's id, and whether it is worn. */
int      Bank_BagCount(int member);
uint16_t Bank_BagItem(int member, int i);
bool     Bank_Deposit(int member, int i); /* false: worn, or no room */

#endif
