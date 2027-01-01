/*
 * roster.c - see roster.h.
 *
 * A person's record is what their party slot holds from the speed on (not
 * the map object before it, which belongs to the slot), their bag and their
 * techniques. The people in the party are in RAM; their records here are out
 * of date until the era is left or they are swapped out.
 */
#include "roster.h"

#include <string.h>

#include "game.h"
#include "rando.h"
#include "rom_addresses.h"
#include "tweaks.h"
#include "../ui/settings.h"

#define REC_FROM   0x24            /* first byte of a party slot kept */
#define REC_STATS  (0x80 - REC_FROM)
#define REC_BYTES  (REC_STATS + 0x20 + 0x20)
#define CH_NAME    0x26            /* the name starts at +$27 */
#define CH_LEVEL   0x2D
#define CH_HP      0x32
#define CH_EXP     0x3A
#define RAM_CHAR_TECHS 0xFFFFDF20u
#define GSF4_CAN_ESCAPIPE 4
#define ROSTER_MARK 0x52           /* 'R' */

typedef struct Roster {
    uint8_t mark;
    uint8_t party[ERAS][PARTY_SLOTS];
    uint8_t bank[BANK_ITEMS];
    uint8_t person[PERSONS][REC_BYTES];
    uint8_t found[PERSONS];       /* with people shuffled */
    uint8_t slots[2][19];         /* rules 8: shop rows sold, and seen; a bit each */
    uint8_t junk[19];             /* the tracker: shop checks set aside (0 in older saves) */
} Roster;

static union { Roster r; uint8_t bytes[ROSTER_BYTES]; } s;
_Static_assert(sizeof(Roster) <= ROSTER_BYTES, "the roster fits its place in a save");

uint8_t *Roster_Data(void) { return s.bytes; }
bool     Roster_Missing(const uint8_t *data) { return data[0] != ROSTER_MARK; }

static int era_now(void) { return ram_u16(RAM_GENERATION_INDEX); }

uint8_t *Roster_SlotBits(bool seen) { return s.r.slots[seen]; }
uint8_t *Roster_JunkBits(void)      { return s.r.junk; }

/* Who is in each slot. From rules 8 one party goes through all generations. */
static uint8_t *row(int era) { return s.r.party[Rando_OneParty() ? 0 : era]; }

/* Who the original has in this slot. */
static uint8_t native(int era, int slot)
{
    return (uint8_t)(slot == 1 ? PERSON_MIEU : slot == 2 ? PERSON_WREN : era * 3 + (slot ? slot - 2 : 0));
}

/* The era someone is from and their slot there (-1: Mieu and Wren). */
static int era_of(int person)  { return person < PERSON_MIEU ? person / 3 : -1; }
static int slot_of(int person)
{
    return person == PERSON_MIEU ? 1 : person == PERSON_WREN ? 2 : person % 3 ? person % 3 + 2 : 0;
}

/* ---- records ----------------------------------------------------------------- */

/* The three parts of a slot: where in RAM, and where in an image (save.c). */
static const struct { uint32_t ram; uint16_t image, stride, bytes; } k_part[] = {
    { RAM_CHAR_STATS + REC_FROM, 0x380 + REC_FROM, 0x80, REC_STATS },
    { RAM_CHAR_INVENTORY,        0x640,            0x20, 0x20 },
    { RAM_CHAR_TECHS,            0x6E0,            0x20, 0x20 },
};

static void put_away(int slot, int person)
{
    if (person == NOBODY)
        return;
    uint8_t *r = s.r.person[person];
    for (int p = 0; p < 3; p++)
        for (uint32_t i = 0; i < k_part[p].bytes; i++)
            *r++ = ram_u8(k_part[p].ram + (uint32_t)slot * k_part[p].stride + i);
}

static void bring(int slot, int person)
{
    if (person == NOBODY)
        return;
    const uint8_t *r = s.r.person[person];
    for (int p = 0; p < 3; p++)
        for (uint32_t i = 0; i < k_part[p].bytes; i++)
            ram_w8(k_part[p].ram + (uint32_t)slot * k_part[p].stride + i, *r++);
}

static void from_image(const uint8_t *image, int slot, int person)
{
    uint8_t *r = s.r.person[person];
    for (int p = 0; p < 3; p++, r += k_part[p - 1].bytes)
        memcpy(r, image + k_part[p].image + slot * k_part[p].stride, k_part[p].bytes);
}

/* ---- between eras ------------------------------------------------------------- */

static void natives(int era)
{
    for (int i = 0; i < PARTY_SLOTS; i++)
        row(era)[i] = i && Rando_People() ? NOBODY : native(era, i);
}

/* ---- people shuffled ---------------------------------------------------------- */

static void art(int slot, int person)
{
    LoadCharacterArt(era_of(person) < 0 ? 0 : era_of(person), slot_of(person), slot);
}

/* Who joins in a scene gets their sprites once it is over: scenes keep their
 * own pictures where the sprites go. */
static bool s_art_due[PARTY_SLOTS];

/* The next free place in the party, for someone whose record is ready. */
static bool follow(int person)
{
    int slot = Tweaks_PartySize();
    if (slot >= PARTY_SLOTS || Roster_InParty(person))
        return false;
    row(era_now())[slot] = (uint8_t)person;
    bring(slot, person);
    ram_w16(RAM_CHAR_STATS + (uint32_t)slot * 0x80, 0);   /* not in the row yet: Roster_Newcomers */
    ram_w16(RAM_CHAR_STATS_OFFSETS + (uint32_t)slot * 2, (uint16_t)(0x80 * (slot + 1)));
    ram_w16(RAM_CHAR_STATS_INDEXES + (uint32_t)slot * 2, (uint16_t)(slot * 2));
    ram_w16(RAM_PARTY_MEMBERS_NUM, (uint16_t)slot);
    s_art_due[slot] = true;
    return true;
}

static void fill_party(void)
{
    for (int i = 0; i < Rando_PeopleCount() && Rando_People(); i++)
        if (s.r.found[Rando_Person(i)])
            follow(Rando_Person(i));
}

/* The last slot is borrowed to work on someone who isn't in the party. */
enum { LAST = PARTY_SLOTS - 1 };
static uint8_t s_lent[0xC0];

static void borrow_slot(bool give_back)
{
    static const struct { uint32_t at, bytes; } k_slot[] = {
        { RAM_CHAR_STATS + LAST * 0x80, 0x80 }, { RAM_CHAR_INVENTORY + LAST * 0x20, 0x20 }, { RAM_CHAR_TECHS + LAST * 0x20, 0x20 },
    };
    uint8_t *k = s_lent;
    for (int p = 0; p < 3; p++)
        for (uint32_t i = 0; i < k_slot[p].bytes; i++, k++) {
            if (give_back)
                ram_w8(k_slot[p].at + i, *k);
            else
                *k = ram_u8(k_slot[p].at + i);
        }
}

bool Roster_Found(int person)
{
    if (s.r.found[person])
        return Roster_InParty(person);
    /* As they start. */
    borrow_slot(false);
    InitPerson(era_of(person) < 0 ? 0 : era_of(person), slot_of(person), LAST);
    put_away(LAST, person);
    borrow_slot(true);
    s.r.found[person] = 1;
    return follow(person);
}

/* One party for all generations: everyone into their slots, as they were put
 * away. `order`: in the order they walked in too, or else by slot. */
static uint8_t s_order[2 + 0x14];   /* how many, then the offsets and indexes */
#define RAM_MEMBERS   0xFFFFD026u
#define RAM_ORDER     0xFFFFD050u

static void seat_party(bool order)
{
    int n = 0;
    for (int i = 0; i < PARTY_SLOTS; i++) {
        bring(i, row(0)[i]);
        n += row(0)[i] != NOBODY;
        if (!order) {
            ram_w16(RAM_CHAR_STATS_OFFSETS + (uint32_t)i * 2, (uint16_t)(0x80 * (i + 1)));
            ram_w16(RAM_CHAR_STATS_INDEXES + (uint32_t)i * 2, (uint16_t)(i * 2));
        }
    }
    ram_w16(RAM_MEMBERS, (uint16_t)(n - 1));
    for (uint32_t i = 2; i < sizeof s_order && order; i++)
        ram_w8(RAM_ORDER + i - 2, s_order[i]);
}

void Roster_Follow(int from, int era)
{
    if (Rando_OneParty()) {
        seat_party(false);
        for (int i = 0; i < PARTY_SLOTS; i++) {
            s_art_due[i] = row(0)[i] != NOBODY;
            if (i)   /* in the row once the scene is over: Roster_Newcomers */
                ram_w16(RAM_CHAR_STATS + (uint32_t)i * 0x80, 0);
        }
        return;
    }
    if (!Rando_People())
        return;
    for (int i = 1; i < PARTY_SLOTS; i++) {
        int person = row(from)[i];
        if (person != NOBODY && person != native(era, 0))
            follow(person);
    }
    fill_party();
}

#define RAM_DIR_HISTORY 0xFFFFD03Au   /* the leader's last steps; member i is 2 * i behind */
#define GSF_WALKING     5
#define GSF4_VEHICLE    6

void Roster_Newcomers(void)
{
    if (!Rando_People() || !Tweaks_FieldIdle() || ram_btst(RAM_GLOBAL_STATUS_FLAGS, GSF_WALKING) ||
        ram_btst(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_VEHICLE))
        return;
    for (int i = 0; i < PARTY_SLOTS; i++) {
        if (s_art_due[i])
            art(i, Roster_InSlot(i));
        s_art_due[i] = false;
    }
    for (int i = 1; i < Tweaks_PartySize() && i < PARTY_SLOTS; i++) {
        uint32_t o = RAM_PRIMARY_OBJ_TABLE + ram_u16(RAM_CHAR_STATS_OFFSETS + (uint32_t)i * 2);
        uint32_t ahead = RAM_PRIMARY_OBJ_TABLE + ram_u16(RAM_CHAR_STATS_OFFSETS + (uint32_t)i * 2 - 2);
        if (ram_u16(o))
            continue;
        /* Where the one ahead stands, to set off two steps after them. */
        ram_w16(o, 0xC000);
        ram_w32(o + OBJ_UPDATE_ADDR, ADDR_Obj_MapCharacter);
        ram_w16(o + OBJ_ROUTINE, 4);
        ram_w16(o + OBJ_X_POS, ram_u16(ahead + OBJ_X_POS));
        ram_w16(o + OBJ_Y_POS, ram_u16(ahead + OBJ_Y_POS));
        ram_w8(o + OBJ_FACING_DIR, ram_u8(ahead + OBJ_FACING_DIR));
        ram_w16(o + OBJ_MAPPING_FRAME, 0);
        ram_w16(o + OBJ_FRAME_COUNTER, 0);
        ram_w8(RAM_DIR_HISTORY + (uint32_t)i * 2 - 1, 0);
        ram_w8(RAM_DIR_HISTORY + (uint32_t)i * 2 - 2, 0);
    }
}

void Roster_NewGame(void)
{
    memset(&s, 0, sizeof s);
    s.r.mark = ROSTER_MARK;
    for (int era = 0; era < ERAS; era++)
        natives(era);
    if (Rando_OneParty()) {
        memset(s.r.party, NOBODY, sizeof s.r.party);
        row(0)[0] = (uint8_t)Rando_Starter();
        s.r.found[row(0)[0]] = 1;
    }
}

void Roster_Starter(void)
{
    if (!Rando_OneParty() || row(0)[0] == native(0, 0))
        return;
    int person = row(0)[0];
    InitPerson(era_of(person) < 0 ? 0 : era_of(person), slot_of(person), 0);
    art(0, person);   /* before the screen fades in, or Rhys would be seen first */
}

void Roster_LeaderArt(void)
{
    if (Rando_OneParty() && row(0)[0] != native(era_now(), 0))
        art(0, row(0)[0]);
}

uint8_t Roster_Class(int person) { return PersonClass(era_of(person) < 0 ? 0 : era_of(person), slot_of(person)); }

bool Roster_Portrait(int person, uint8_t pixels[64 * 64], uint16_t colours[16])
{
    return CharacterPortrait(era_of(person) < 0 ? 0 : era_of(person), slot_of(person), pixels, colours);
}

void Roster_Leave(int era)
{
    for (int i = 0; i < PARTY_SLOTS; i++)
        put_away(i, row(era)[i]);
    for (uint32_t i = 0; i < 2; i++)
        s_order[i] = ram_u8(RAM_MEMBERS + i);
    for (uint32_t i = 2; i < sizeof s_order; i++)
        s_order[i] = ram_u8(RAM_ORDER + i - 2);
}

void Roster_MieuAndWren(void)
{
    bring(1, PERSON_MIEU);
    bring(2, PERSON_WREN);
}

void Roster_Began(int era)
{
    if (!Rando_OneParty())
        natives(era);
}

/* Whoever was away while the elders of Skyhaven worked on the weapons. */
static void weapons_too(void)
{
    if (ram_u8(RAM_EVENT_FLAGS + 0xE7))
        ConvertLegendWeapons();
}

void Roster_Resume(int era)
{
    if (Rando_OneParty()) {
        seat_party(true);
        weapons_too();
        return;
    }
    for (int i = 0; i < PARTY_SLOTS; i++)
        bring(i, row(era)[i]);
    fill_party();
    weapons_too();
}

void Roster_Import(void)
{
    static uint8_t now[SAVE_IMAGE];
    Roster_NewGame();
    SaveCapture(now);
    for (int era = 0; era < ERAS; era++) {
        if (era != era_now() && !Rando_EraVisited(era))
            continue;
        const uint8_t *image = era == era_now() ? now : Rando_EraImages() + era * SAVE_IMAGE;
        for (int i = 0; i < PARTY_SLOTS; i++)
            if (era == era_now() || (i != 1 && i != 2))   /* Mieu and Wren as they are now */
                from_image(image, i, native(era, i));
    }
}

void Roster_LoadArt(void)
{
    if (!Rando_Eras())
        return;
    for (int i = 0; i < PARTY_SLOTS; i++) {
        int person = row(era_now())[i];
        s_art_due[i] = false;
        if (person != NOBODY && person != native(era_now(), i))
            art(i, person);
    }
}

void Roster_LoadFaces(void)
{
    if (!Rando_Eras())
        return;
    for (int slot = 0; slot < PARTY_SLOTS; slot++) {
        int person = Roster_InSlot(slot);
        if (person != NOBODY && person != native(era_now(), slot))
            LoadCharacterFace(era_of(person) < 0 ? 0 : era_of(person), slot_of(person), slot);
    }
}

/* ---- the bench ------------------------------------------------------------------ */

int Roster_InSlot(int slot) { return row(era_now())[slot]; }

bool Roster_InParty(int person)
{
    for (int i = 0; i < Tweaks_PartySize() && i < PARTY_SLOTS; i++)
        if (Roster_InSlot(i) == person)
            return true;
    return false;
}

/* How many had joined in this era: the number of the last one's slot. */
static int joined(int era)
{
    if (era == era_now())
        return ram_u16(RAM_PARTY_MEMBERS_NUM);
    return Rando_EraVisited(era) ? Rando_EraImages()[era * SAVE_IMAGE + 0x21] : -1;
}

bool Roster_Available(int person)
{
    if (Rando_People() && (slot_of(person) || Rando_OneParty()))
        return s.r.found[person];
    if (era_of(person) >= 0)
        return joined(era_of(person)) >= slot_of(person);
    for (int era = 0; era < ERAS; era++)
        if (joined(era) >= slot_of(person))
            return true;
    return false;
}

void Roster_PartyExperience(uint32_t share)
{
    int rose = 0, last = 0;
    for (int i = 0; i <= ram_u16(RAM_PARTY_MEMBERS_NUM); i++) {
        const uint32_t c = RAM_CHAR_STATS + (uint32_t)i * 0x80;
        if (!ram_u16(c + CH_HP))
            continue;
        uint32_t e = ram_u32(c + CH_EXP) + share;
        ram_w32(c + CH_EXP, e > 99999999u ? 99999999u : e);
        if (LevelUpMember((unsigned)i)) {
            rose++;
            last = i;
        }
    }
    if (rose)
        Rando_PartyRose(rose, Roster_Name(Roster_InSlot(last)), ram_u8(RAM_CHAR_STATS + (uint32_t)last * 0x80 + CH_LEVEL));
    Roster_BenchExperience(share);
}

void Roster_BenchExperience(uint32_t share)
{
    if (!Rando_Eras() || !g_settings.qol_bench_exp)
        return;
    if (g_settings.qol_bench_exp == 1)
        share = (share + 1) / 2;
    int rose = 0, last = 0;
    borrow_slot(false);
    for (int p = 0; p < PERSONS; p++) {
        if (!Roster_Available(p) || Roster_InParty(p))
            continue;
        const uint32_t c = RAM_CHAR_STATS + LAST * 0x80;
        bring(LAST, p);
        if (!ram_u16(c + CH_HP))
            continue;
        uint32_t e = ram_u32(c + CH_EXP) + share;
        ram_w32(c + CH_EXP, e > 99999999u ? 99999999u : e);
        if (LevelUpMember(LAST)) {
            rose++;
            last = p;
        }
        put_away(LAST, p);
    }
    borrow_slot(true);
    if (rose)
        Rando_BenchRose(rose, Roster_Name(last), Roster_Level(last));
}

/* ---- shops: the bench in the party's place, five at a time ---- */

static int     s_shop_page;              /* 0: the party */
static uint8_t s_shop_who[PARTY_SLOTS];  /* who is in RAM on another page */

static int bench_list(uint8_t *who)
{
    int n = 0;
    for (int p = 0; p < PERSONS && Rando_OneParty(); p++) {
        bool walks = false;
        for (int i = 0; i < PARTY_SLOTS; i++)
            walks |= row(0)[i] == p;
        if (s.r.found[p] && !walks)
            who[n++] = (uint8_t)p;
    }
    return n;
}

int Roster_ShopPages(void)
{
    uint8_t who[PERSONS];
    return 1 + (bench_list(who) + PARTY_SLOTS - 1) / PARTY_SLOTS;
}

int Roster_ShopPage(void) { return s_shop_page; }

void Roster_ShowShopPage(int page)
{
    uint8_t who[PERSONS];
    if (page == s_shop_page)
        return;
    if (s_shop_page == 0)
        Roster_Leave(era_now());
    else
        for (int i = 0; i < PARTY_SLOTS; i++)
            put_away(i, s_shop_who[i]);
    s_shop_page = page;
    if (page == 0) {
        seat_party(true);
        return;
    }
    int n = bench_list(who) - (page - 1) * PARTY_SLOTS, here = 0;
    for (int i = 0; i < PARTY_SLOTS; i++) {
        s_shop_who[i] = i < n ? who[(page - 1) * PARTY_SLOTS + i] : NOBODY;
        bring(i, s_shop_who[i]);
        here += i < n;
    }
    ram_w16(RAM_MEMBERS, (uint16_t)(here - 1));
}

/* A byte of someone's slot, wherever they are. */
static uint8_t stat(int person, int at)
{
    for (int i = 0; i < PARTY_SLOTS; i++)
        if ((s_shop_page ? s_shop_who[i] : Roster_InSlot(i)) == person)
            return ram_u8(RAM_CHAR_STATS + (uint32_t)i * 0x80 + (uint32_t)at);
    return s.r.person[person][at - REC_FROM];
}

const char *Roster_Name(int person)
{
    static char names[PERSONS][8];
    char *n = names[person];
    int k = 0;
    for (; k < 5; k++) {
        uint8_t ch = stat(person, CH_NAME + 1 + k);
        if (ch < 0x20 || ch > 0x7E)
            break;
        n[k] = (char)ch;
    }
    n[k] = 0;
    return n;
}

int         Roster_Level(int person) { return stat(person, CH_LEVEL); }
const char *Roster_From(int person)  { return era_of(person) < 0 ? "" : Rando_EraName(era_of(person)); }

const char *Roster_WhyStays(int slot)
{
    if (slot == 0 && !Rando_OneParty())
        return "This generation's hero always leads the story.";
    /* Until the fight in Shusoran, the story takes slot 3 for Lyle. */
    if (!Rando_People() && era_now() == 0 && slot == 3 && ram_u32(RAM_GAME_EVENT_POINTER) != 0x000AEE)
        return "Lyle has something to settle first.";
    return NULL;
}

const char *Roster_WhyNot(int slot, int person)
{
    if (!Roster_Available(person))
        return "Hasn't joined yet.";
    if (Roster_InParty(person))
        return "Already in the party.";
    for (int i = 0; i < Tweaks_PartySize() && i < PARTY_SLOTS; i++)
        if (i != slot && strcmp(Roster_Name(Roster_InSlot(i)), Roster_Name(person)) == 0)
            return "The party has one already.";
    return NULL;
}

bool Roster_Swap(int slot, int person)
{
    if (!Rando_CanSwitch() || slot < 0 || slot >= Tweaks_PartySize() || slot >= PARTY_SLOTS ||
        Roster_WhyStays(slot) || Roster_WhyNot(slot, person))
        return false;
    put_away(slot, Roster_InSlot(slot));
    row(era_now())[slot] = (uint8_t)person;
    bring(slot, person);
    weapons_too();
    LoadCharacterArt(era_of(person) < 0 ? 0 : era_of(person), slot_of(person), slot);
    return true;
}

/* ---- the bank --------------------------------------------------------------------- */

static uint32_t bag(int member) { return RAM_CHAR_INVENTORY + (uint32_t)member * 0x20; }

int Bank_Count(int item) { return item >= 0 && item < BANK_ITEMS ? s.r.bank[item] : 0; }

bool Bank_Put(uint16_t item)
{
    int n = (item & 0xFF0) >> 4;
    if (!Rando_Eras() || n >= BANK_ITEMS || s.r.bank[n] == 0xFF)
        return false;
    s.r.bank[n]++;
    return true;
}

void Bank_Turn(int item, int into)
{
    if (!Rando_Eras())
        return;
    int n = s.r.bank[into] + s.r.bank[item];
    s.r.bank[into] = (uint8_t)(n > 0xFF ? 0xFF : n);
    s.r.bank[item] = 0;
}

bool Bank_Open(void)
{
    return Rando_Eras() && Tweaks_FieldIdle() && !ram_btst(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_CAN_ESCAPIPE);
}

bool Bank_Withdraw(int item, int member)
{
    if (!Bank_Open() || !Bank_Count(item) || member < 0 || member >= Tweaks_PartySize() || Tweaks_BagFull(member))
        return false;
    s.r.bank[item]--;
    AddItemTo(member, (uint16_t)(item << 4));
    weapons_too();
    return true;
}

int      Bank_BagCount(int member)       { return ram_u16(bag(member)) / 2; }
uint16_t Bank_BagItem(int member, int i) { return ram_u16(bag(member) + 2 + (uint32_t)i * 2); }

bool Bank_Deposit(int member, int i)
{
    if (!Bank_Open() || member < 0 || member >= Tweaks_PartySize() || i < 0 || i >= Bank_BagCount(member))
        return false;
    uint16_t item = Bank_BagItem(member, i);
    if (item & 0x8000 || !Bank_Put(item))
        return false;
    int n = Bank_BagCount(member) - 1;
    for (uint32_t a = bag(member) + 2 + (uint32_t)i * 2; i < n; i++, a += 2)
        ram_w16(a, ram_u16(a + 2));
    ram_w16(bag(member), (uint16_t)(n * 2));
    return true;
}
