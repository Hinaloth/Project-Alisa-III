/*
 * rando.c - see rando.h.
 *
 * It shuffles the ordinary treasure chests among themselves, and with eras
 * (rules 2) puts the keys to the other generations among them and at the
 * weddings, each where it can be reached without itself. Up to rules 2 the
 * chests the story depends on keep what they hold: the game's locks look at
 * whether those chests were opened. From rules 3 the locks look at the key
 * items found, and those are placed with the keys. From rules 4 the five
 * legendary weapons are placed too, and from rules 5 the Nei word, Megido
 * and Grantz. From rules 6 beating a boss gives something, and each weapon
 * and armour shop sells one thing once. From rules 7 the companions are to be
 * found too, and each place where the story has one join gives something.
 * From rules 8 the heroes are people as well, every row of a weapon or armour
 * shop is a place, and shops and people can each be left out.
 */
#include "rando.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>

#include "game.h"
#include "rando_logic.h"
#include "roster.h"
#include "tweaks.h"
#include "window.h"
#include "ui/f1menu.h"
#include "ui/settings.h"
#include "rom_addresses.h"
#include "sram.h"
#include "vdp.h"

#define SCENE_RHYS_CELL 0x078   /* Landen's dungeon */
#define CHESTS 0x5C   /* $5C and $5D are only flags, set when Thea or Laya joins */

static bool     s_active;
static uint32_t s_seed, s_next_seed;
static bool     s_have_next;
/* What else gives something: three weddings (Rhys's, Ayn's and Nial's), and
 * the companions who bring a gem: Thea or Ryan, and Laya. */
#define WEDDINGS   3
#define JOIN_RUBY  (CHESTS + WEDDINGS)
#define JOIN_STAR  (JOIN_RUBY + 1)
#define SWORD      (JOIN_STAR + 1)   /* Orakio's Sword, in the Sunken Palace */
#define ELDERS     (SWORD + 1)       /* the word the Sage Isle elders tell */
#define BOSSES     (ELDERS + 1)      /* RANDO_LYLE ... RANDO_RULAKIR */
#define SHOPS      (BOSSES + RANDO_BOSSES)   /* as k_shop_id */
#define JOINS      (SHOPS + SHOP_CHECKS)     /* as k_join */
#define JOIN_CHECKS 16
#define SLOTS      (JOINS + JOIN_CHECKS)     /* five for each of k_shop_id, in place of SHOPS */
#define PLACES     (SLOTS + SHOP_CHECKS * 5)
static uint16_t s_contents[PLACES];
static uint8_t  s_sphere[PLACES];            /* 1 what can be got to at once, 2 with what that holds ...; 0 never */

static int      s_rules = RANDO_RULES;
static int      s_options;                   /* RANDO_SHUFFLE_...; 0 before rules 8 */
static uint8_t  s_owned, s_visited, s_wed;   /* a bit for each era */
static uint8_t  s_keys;                      /* key items found: K_S ... */
static uint8_t  s_images[ERAS][SAVE_IMAGE];  /* the eras not being played */
static int      s_request = -1;

/* The five legendary weapons, and where they are (from rules 4). */
static const uint16_t k_weapon[RANDO_WEAPONS] = { 0x110, 0x340, 0x460, 0x3C0, 0x290 };
static uint16_t s_weapon_at[RANDO_WEAPONS];

/* The Nei word, Megido and Grantz (from rules 5): not things for a bag, only
 * found or not, which the place each is in tells. */
#define STORY_ITEM 0x4010u   /* + 0 to 2 */
static const char *const k_story[RANDO_STORY_ITEMS] = { "Nei word", "Megido", "Grantz" };
static uint16_t s_story_at[RANDO_STORY_ITEMS];

/* The people to be found (from rules 7), one of each name, and each meeting
 * in the story where someone would have joined: the era, their slot there. */
#define PERSON_ITEM 0x4020u   /* + 0 to 9, or 16 */
#define WREN        1
#define HERO        10        /* + the generation; from rules 8 */
static int s_starter = HERO;  /* who the game starts with */
static const char *const k_people[RANDO_PEOPLE] = { "Mieu", "Wren", "Lyle", "Lena", "Thea", "Sari", "Ryan",
                                                    "Laya", "Kara", "Gwyn",
                                                    "Rhys", "Ayn", "Nial", "Sean", "Crys", "Adan", "Aron" };
static const uint8_t k_person[RANDO_PEOPLE] = { PERSON_MIEU, PERSON_WREN, 1, 2, 4, 5, 7, 8, 11, 16,
                                                0, 3, 6, 9, 12, 15, 18 };
static const struct { uint8_t era, slot, who; } k_join[JOIN_CHECKS] = {
    { 0, 1, 0 }, { 0, 2, 1 }, { 0, 3, 2 }, { 0, 4, 3 }, { 1, 3, 4 }, { 1, 4, 5 }, { 2, 3, 6 }, { 2, 4, 7 },
    { 3, 3, 7 }, { 3, 4, 8 }, { 4, 3, 7 }, { 4, 4, 8 }, { 5, 3, 9 }, { 5, 4, 8 }, { 6, 4, 7 }, { 6, 3, 8 },
};
static uint16_t s_person_at[RANDO_PEOPLE];
static bool is_person(uint16_t c) { return c >= PERSON_ITEM && c < PERSON_ITEM + RANDO_PEOPLE; }

static bool is_era_key(uint16_t c)    { return (c & 0xFFF8) == RANDO_KEY; }
/* Rules 9 only: an XP bundle as a find, $A000 + what each of the party gains / 10. */
#define XP_BUNDLE 0xA000u
static bool     is_xp(uint16_t c)     { return s_rules == 9 && (c & 0xE000) == XP_BUNDLE; }
static uint32_t xp_of(uint16_t c)     { return (c & 0x1FFFu) * 10u; }
static bool is_story_item(uint16_t c) { return c >= STORY_ITEM && c < STORY_ITEM + RANDO_STORY_ITEMS; }

static bool is_weapon(uint16_t item)
{
    for (int i = 0; i < RANDO_WEAPONS && !(item & 0xC000); i++)
        if ((item & 0xFF0) == k_weapon[i])
            return true;
    return false;
}

/* Left as they are: chests no map has, and the ones the story needs. */
static bool stays(int id)
{
    switch (id) {
    case 0x02: case 0x23: case 0x55: case 0x57: case 0x59:   /* on no map */
    case 0x03:   /* Sapphire */
    case 0x2C:   /* Laya's Pendant */
    case 0x2E:   /* Aqua Parts */
    case 0x3A:   /* Sub Parts */
    case 0x42:   /* Aero Parts */
    case 0x56:   /* Dragon Tear */
        return true;
    case 0x58:   /* Miun's Claw */
    case 0x5A:   /* Siren Shot */
        return s_rules < 4;
    default:
        return false;
    }
}

/* SplitMix64: small, and the same on every computer. */
static uint64_t next_random(uint64_t *state)
{
    uint64_t z = (*state += 0x9E3779B97F4A7C15u);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9u;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBu;
    return z ^ (z >> 31);
}

static void place_chests(void)
{
    int ids[CHESTS], n = 0;
    for (int id = 0; id < CHESTS; id++) {
        s_contents[id] = bus_read16(ADDR_TreasureChestData + (uint32_t)id * 6 + 4);
        if (!stays(id))
            ids[n++] = id;
    }
    uint64_t state = s_seed;
    for (int i = n - 1; i > 0; i--) {
        int j = (int)(next_random(&state) % (uint64_t)(i + 1));
        uint16_t t = s_contents[ids[i]];
        s_contents[ids[i]] = s_contents[ids[j]];
        s_contents[ids[j]] = t;
    }
}

/* ---- the eras' keys --------------------------------------------------------- */

static bool rule_met(uint8_t rule, uint8_t keys)
{
    const uint8_t *r = k_rules[rule];
    for (int i = 1; i <= r[0]; i++)
        if ((r[i] & keys) == r[i])
            return true;
    return false;
}

/* The key items, in the order of K_S ... K_E. */
#define KEY_ITEMS 8
static const uint16_t k_key_item[KEY_ITEMS] = { 0xA10, 0xA60, 0xA40, 0xA80, 0xAC0, 0xA90, 0xAA0, 0xAB0 };

static uint16_t key_of(uint16_t item)
{
    if (item == PERSON_ITEM + WREN && s_rules >= 7)
        return K_W;
    if (!(item & 0xC000))
        for (int i = 0; i < KEY_ITEMS; i++)
            if ((item & 0xFF0) == k_key_item[i])
                return (uint16_t)(1 << i);
    return 0;
}

/* Thea joins Ayn; Ryan joins Nial. */
static bool ruby_reached(int era, uint8_t k)
{
    return era == 2 || (era == 1 && k & (K_D | K_P));
}

/* Laya joins everyone but Rhys, Ayn and Adan. */
static bool star_reached(int era, uint8_t k)
{
    if (!(k & K_U))
        return false;
    switch (era) {
    case 2:  return k & (K_T | K_P);
    case 3:  return true;
    case 4:  return k & (K_S | K_T | K_P);
    case 6:  return k & K_P || (k & K_E && k & (K_S | K_T));
    default: return false;
    }
}

static bool wedding_reached(int era, uint8_t k);

/* A wedding needs its boss beaten first, and gives what he had if he somehow
 * wasn't. Sari is in Landen's dungeon until she joins Ayn. Rulakir is the
 * finale: nothing is counted on from there. */
static bool boss_reached(int boss, int era, uint8_t k)
{
    switch (boss) {
    case RANDO_LYLE:
    case RANDO_CILLE_KING: return era == 0 && wedding_reached(era, k);
    case RANDO_SARI:       return era == 1 && k & (K_T | K_P);
    case RANDO_SIREN:      return era == 1 && wedding_reached(era, k);
    case RANDO_LUNE:       return era == 2 && wedding_reached(era, k);
    default:               return false;
    }
}

static bool wedding_reached(int era, uint8_t k)
{
    switch (era) {
    case 0:  return k & (K_S | K_T | K_P);
    case 1:  return k & K_P || (k & K_D && k & (K_T | K_A | K_E));
    default: return k & (K_P | K_E);
    }
}

/* Miun, by Hazatak in Aridia. */
static bool miun_reached(int era, uint8_t k)
{
    switch (era) {
    case 3:  return true;
    case 4:
    case 5:  return k & (K_S | K_T | K_P);
    case 6:  return k & K_P || (k & K_E && k & (K_S | K_T));
    default: return false;
    }
}

/* Where the story has someone join, `j` in k_join. */
static bool join_reached(int j, int era, uint8_t k)
{
    if (k_join[j].era != era)
        return false;
    switch (k_join[j].who) {
    case 0: case 6: case 9: return true;              /* Mieu; Ryan; Gwyn, at once */
    case 1: case 2: case 3: return wedding_reached(era, k);
    case 4: return ruby_reached(era, k);
    case 5: return boss_reached(RANDO_SARI, era, k);
    case 7: return star_reached(era, k);
    default:                                          /* Kara; with Aron at once */
        return era == 6 || k & K_P || (k & K_E && (era != 3 || k & (K_S | K_T)));
    }
}

#define ADDR_ShopsInventoryData 0x03EEBEu   /* 5 bytes per shop: item, or $FF */

/* What a shop row sells in the original, + 1; 0: nothing. */
static int shop_item(int place)
{
    int item = bus_read8(ADDR_ShopsInventoryData + k_shop_id[(place - SLOTS) / 5] * 5u + (uint32_t)(place - SLOTS) % 5);
    return item == 0xFF ? 0 : (item << 4) + 1;
}

/* The same if the row is a place; else 0. */
static int usual_item(int place)
{
    return place >= SLOTS && s_options & RANDO_SHUFFLE_SHOPS ? shop_item(place) : 0;
}

/* Whether a chest, wedding or companion can be got to in `era` with `keys`. */
static bool place_reached(int place, int era, unsigned keys)
{
    uint8_t k = (uint8_t)(s_rules >= 7 && !(keys & K_W) ? keys & ~(unsigned)(K_A | K_U | K_E) : keys);
    if (place >= SLOTS)
        return usual_item(place) && rule_met(k_shop_rule[era][(place - SLOTS) / 5], k);
    if (place >= JOINS)
        return s_rules >= 7 && join_reached(place - JOINS, era, k);
    if (place == SWORD)
        return s_rules >= 4 && (k & (K_A | K_P)) == (K_A | K_P);
    if (place == 0x58)   /* Miun waits for the sword to be found */
        return place_reached(SWORD, era, k) && miun_reached(era, k);
    if (place == ELDERS)   /* and with all five weapons found: elders_wait */
        return s_rules >= 5 && rule_met(k_chest_rule[era][0x5A], k);
    if (place >= SHOPS)
        return (s_rules == 6 || s_rules == 7) && rule_met(k_shop_rule[era][place - SHOPS], k);
    if (place >= BOSSES)
        return s_rules >= 6 && boss_reached(place - BOSSES, era, k);
    if (place < CHESTS)
        return rule_met(k_chest_rule[era][place], k);
    if (place == JOIN_RUBY)
        return ruby_reached(era, k);
    if (place == JOIN_STAR)
        return star_reached(era, k);
    return place - CHESTS == era && wedding_reached(era, k);
}

/* Everything that can be reached from the eras in *owned and the key items in
 * *keys on; both grow to what is found on the way, a sphere at a time. */
/* What can be used from the start: Wren, if he is who starts. */
static uint16_t first_keys(void) { return s_starter == WREN ? K_W : 0; }

static void explore(uint8_t *owned, uint16_t *keys, bool reached[PLACES])
{
    memset(reached, 0, sizeof(bool) * PLACES);
    memset(s_sphere, 0, sizeof s_sphere);
    int sphere = 0;
    for (bool more = true; more;) {
        more = false;
        sphere++;
        for (int era = 0; era < ERAS; era++) {
            if (!(*owned >> era & 1))
                continue;
            for (int p = 0; p < PLACES; p++)
                reached[p] = reached[p] || place_reached(p, era, *keys);
        }
        for (int i = 0; i < PLACES; i++) {
            if (!reached[i])
                continue;
            if (!s_sphere[i])
                s_sphere[i] = (uint8_t)sphere;
            uint16_t c = s_contents[i];
            uint16_t key = key_of(c);
            uint8_t era = is_era_key(c) ? (uint8_t)(1 << (c & 7)) : 0;
            if ((key & ~*keys) || (era & ~*owned)) {
                *keys |= key;
                *owned |= era;
                more = true;
            }
        }
    }
}

static void shuffle(uint16_t *v, int n, uint64_t *state)
{
    for (int i = n - 1; i > 0; i--) {
        int j = (int)(next_random(state) % (uint64_t)(i + 1));
        uint16_t t = v[i];
        v[i] = v[j];
        v[j] = t;
    }
}

#define EMPTY    0x2000   /* no item has this number (0 is the Monomate) */
#define ANTIDOTE 0x0030   /* there are ten: they make room for the keys */
#define DIMATE   0x10

/* The chests whose contents are placed: with the key items, theirs too. */
static bool placed(int id)
{
    return !stays(id) || (s_rules >= 3 && key_of(bus_read16(ADDR_TreasureChestData + (uint32_t)id * 6 + 4)));
}

static bool in_shop(int place) { return (place >= SHOPS && place < JOINS) || place >= SLOTS; }

/* One go at placing the keys `v`: each where the others, all but itself and
 * those already placed out of reach, can lead. False if one has no place. */
static bool place_keys(const uint16_t *v, int n, uint64_t *state)
{
    for (int i = 0; i < n; i++) {
        uint8_t owned = 1;
        uint16_t keys = first_keys();
        for (int j = i + 1; j < n; j++) {
            keys |= key_of(v[j]);
            if (!key_of(v[j]))
                owned |= (uint8_t)(1 << (v[j] & 7));
        }
        bool reached[PLACES];
        explore(&owned, &keys, reached);
        int at[PLACES], places = 0;
        for (int p = 0; p < PLACES; p++)
            if (reached[p] && s_contents[p] == EMPTY && p != ELDERS &&   /* they wait for the weapons */
                !(is_person(v[i]) && in_shop(p)))
                at[places++] = p;
        if (!places)
            return false;
        s_contents[at[next_random(state) % (uint64_t)places]] = v[i];
    }
    return true;
}

/* The weapons lead nowhere until all are found, so each can be anywhere that
 * can be reached before the finale. Not at a wedding or with a companion:
 * they need room in a bag. */
static void place_weapons(uint64_t *state)
{
    uint8_t owned = 0x7F;
    uint16_t keys = 0x1FF;
    bool reached[PLACES];
    explore(&owned, &keys, reached);
    for (int i = 0; i < RANDO_WEAPONS; i++) {
        int at[PLACES], places = 0;
        for (int p = 0; p < PLACES; p++)
            if (reached[p] && s_contents[p] == EMPTY && (p < CHESTS || p == SWORD || in_shop(p)))
                at[places++] = p;
        s_weapon_at[i] = (uint16_t)at[next_random(state) % (uint64_t)places];
        s_contents[s_weapon_at[i]] = k_weapon[i];
    }
}

/* The word, Megido and Grantz only matter at the finale: anywhere before it. */
static void place_story(uint64_t *state)
{
    uint8_t owned = 0x7F;
    uint16_t keys = 0x1FF;
    bool reached[PLACES];
    explore(&owned, &keys, reached);
    for (int i = 0; i < RANDO_STORY_ITEMS; i++) {
        int at[PLACES], places = 0;
        for (int p = 0; p < PLACES; p++)
            if (reached[p] && s_contents[p] == EMPTY)
                at[places++] = p;
        s_story_at[i] = (uint16_t)at[next_random(state) % (uint64_t)places];
        s_contents[s_story_at[i]] = (uint16_t)(STORY_ITEM + i);
    }
}

/* Someone, anywhere before the finale but in a shop, or where the first steps
 * lead: Rhys isn't left alone for long. */
static void place_person(uint16_t item, bool early, uint64_t *state)
{
    uint8_t owned = early ? 1 : 0x7F;
    uint16_t keys = early ? first_keys() : 0x1FF;
    bool reached[PLACES];
    explore(&owned, &keys, reached);
    int at[PLACES], places = 0;
    for (int p = 0; p < PLACES; p++)
        if (reached[p] && s_contents[p] == EMPTY && !in_shop(p) && p != ELDERS)
            at[places++] = p;
    s_contents[at[next_random(state) % (uint64_t)places]] = item;
}


static uint16_t shop_last(int i)
{
    uint32_t list = ADDR_ShopsInventoryData + k_shop_id[i] * 5u;
    int n = 0;
    while (n < 5 && bus_read8(list + (uint32_t)n) != 0xFF)
        n++;
    return (uint16_t)(bus_read8(list + (uint32_t)n - 1) << 4);
}

/* The six eras' keys (and from rules 3 the eight key items) go to the
 * chests, weddings and companions, and what the chests held around them. A
 * wedding or companion without a key gives Meseta, so nobody needs room in a
 * bag there. */
static void place_eras(void)
{
    uint16_t items[PLACES], first[PLACES];
    int n = 0;
    uint64_t state = s_seed;
    for (int id = 0; id < CHESTS; id++) {
        uint16_t c = bus_read16(ADDR_TreasureChestData + (uint32_t)id * 6 + 4);
        first[id] = placed(id) ? EMPTY : c;
        if (placed(id) && !key_of(c) && !(s_rules >= 4 && is_weapon(c)))
            items[n++] = c;
    }
    for (int w = 0; w < WEDDINGS; w++)
        first[CHESTS + w] = EMPTY;
    first[JOIN_RUBY] = s_rules >= 3 ? EMPTY : k_key_item[1];
    first[JOIN_STAR] = s_rules >= 3 ? EMPTY : k_key_item[3];
    first[SWORD] = s_rules >= 4 ? EMPTY : k_weapon[0];
    first[ELDERS] = s_rules >= 5 ? EMPTY : 0;
    for (int p = BOSSES; p < SLOTS; p++)
        first[p] = s_rules >= (p < JOINS ? 6 : 7) ? EMPTY : 0;
    for (int i = 0; i < SHOP_CHECKS && s_rules >= 6; i++)   /* one more of the last thing each sells */
        items[n++] = shop_last(i);

    for (int p = SLOTS; p < PLACES; p++)
        first[p] = 0;

    uint16_t keys[ERAS + KEY_ITEMS], people[RANDO_PEOPLE];
    int count = 0;
    for (int i = 1; i < ERAS; i++)
        keys[count++] = (uint16_t)(RANDO_KEY + i);
    if (s_rules >= 3)
        for (int i = 0; i < KEY_ITEMS; i++)
            keys[count++] = k_key_item[i];
    int others = 0;   /* Wren opens ways, so he is placed as the keys are */
    for (int i = 0; i < HERO && s_rules >= 7; i++)
        if (i != WREN)
            people[others++] = (uint16_t)(PERSON_ITEM + i);
    if (s_rules >= 7) {
        keys[count++] = PERSON_ITEM + WREN;
        shuffle(people, others, &state);
    }
    do {   /* few places can be reached at the start: they may all be taken */
        memcpy(s_contents, first, sizeof first);
        shuffle(keys, count, &state);
        if (others)
            place_person(people[0], true, &state);
    } while (!place_keys(keys, count, &state));

    if (s_rules >= 4)
        place_weapons(&state);
    if (s_rules >= 5)
        place_story(&state);
    for (int i = 1; i < others; i++)
        place_person(people[i], false, &state);
    for (int p = CHESTS; p < SWORD; p++)
        if (s_contents[p] == EMPTY)
            s_contents[p] = (uint16_t)(0x8000 + 1000 * ((p - CHESTS) % WEDDINGS + 1) + next_random(&state) % 21 * 100);
    if (s_contents[ELDERS] == EMPTY)
        s_contents[ELDERS] = (uint16_t)(0x8000 + 5000 + next_random(&state) % 21 * 100);
    for (int p = BOSSES; p < SHOPS; p++)
        if (s_contents[p] == EMPTY)
            s_contents[p] = (uint16_t)(0x8000 + 3000 + next_random(&state) % 31 * 100);
    int room = s_contents[SWORD] == EMPTY;
    for (int p = SHOPS; p < (s_rules >= 7 ? SLOTS : JOINS); p++)
        room += s_contents[p] == EMPTY;
    for (int id = 0; id < CHESTS; id++)
        room += s_contents[id] == EMPTY;
    for (int i = n - 1; i >= 0 && n > room; i--)
        if (items[i] == ANTIDOTE)
            items[i] = items[--n];
    for (int i = n - 1; i >= 0 && n > room; i--)   /* then Monomates */
        if (items[i] == 0)
            items[i] = items[--n];
    while (s_rules >= 7 && n < room)   /* more places than things */
        items[n++] = (uint16_t)(0x8000 + 1000 + next_random(&state) % 21 * 100);
    shuffle(items, n, &state);
    for (int p = SHOPS; p < JOINS; p++)   /* a shop doesn't sell Meseta */
        for (int i = n - 1; i >= 0 && s_contents[p] == EMPTY; i--)
            if (!(items[i] & 0x8000)) {
                s_contents[p] = items[i];
                items[i] = items[--n];
            }
    for (int id = 0; id < CHESTS; id++)
        if (s_contents[id] == EMPTY)
            s_contents[id] = items[--n];
    if (s_contents[SWORD] == EMPTY)
        s_contents[SWORD] = items[--n];
    for (int p = JOINS; p < SLOTS; p++)
        if (s_contents[p] == EMPTY)
            s_contents[p] = items[--n];
    for (int p = 0; p < PLACES; p++)
        if (is_person(s_contents[p]))
            s_person_at[s_contents[p] - PERSON_ITEM] = (uint16_t)p;
}

static int  gear_kind(int item, int *worth);
static bool legendary(int i);
static bool best_gear(int item);

static bool starter_weapon(uint16_t c)
{
    int worth, i = c >> 4;
    return c < 0x1000 && gear_kind(i, &worth) == 1 && !legendary(i) &&
           bus_read8(ADDR_InventoryData + (uint32_t)i * 16 + 0xD) & Roster_Class(Rando_Starter());
}

/* One of the chests in the first cell gets a weapon whoever starts can use:
 * one of those in `items` (*n of them) or, if there is none, one the shops
 * sell, in place of one of the least of the items. */
static void early_weapon(uint16_t *contents, uint16_t *items, int *n, uint64_t *state)
{
    static const uint8_t k_cell[3] = { 0x00, 0x01, 0x5B };
    int at[PLACES], found = 0;
    for (int i = 0; i < *n; i++)
        if (starter_weapon(items[i]))
            at[found++] = i;
    if (!found) {
        uint16_t sold[PLACES];
        for (int p = SLOTS; p < PLACES; p++) {
            uint16_t c = (uint16_t)(shop_item(p) - 1);
            if (shop_item(p) && starter_weapon(c) && !best_gear(c >> 4))
                sold[found++] = c;
        }
        if (!found)
            return;
        int out = *n - 1;
        for (int i = 0; i < *n; i++)
            if (items[i] == ANTIDOTE || items[i] == 0)
                out = i;
        items[out] = sold[next_random(state) % (uint64_t)found];
        at[0] = out;
        found = 1;
    }
    int i = at[next_random(state) % (uint64_t)found];
    contents[k_cell[next_random(state) % 3]] = items[i];
    items[i] = items[--*n];
}

/* From rules 8. The same, but everything that is left goes round together:
 * what the chests held and, if they are shuffled, the shops' goods, with
 * Meseta for the places that remain. */
static void place_all(void)
{
    const bool shops = s_options & RANDO_SHUFFLE_SHOPS, folk = s_options & RANDO_SHUFFLE_PEOPLE;
    uint16_t items[PLACES], first[PLACES], keys[ERAS + KEY_ITEMS], people[RANDO_PEOPLE];
    int n = 0, count = 0, others = 0;
    uint64_t state = s_seed;
    for (int p = 0; p < PLACES; p++)
        first[p] = EMPTY;
    for (int id = 0; id < CHESTS; id++) {
        uint16_t c = bus_read16(ADDR_TreasureChestData + (uint32_t)id * 6 + 4);
        if (!placed(id))
            first[id] = c;
        else if (!key_of(c) && !is_weapon(c))
            items[n++] = c;
    }
    for (int p = SHOPS; p < JOINS; p++)
        first[p] = 0;
    for (int j = 0; j < JOIN_CHECKS && !folk; j++)
        first[JOINS + j] = (uint16_t)(PERSON_ITEM + k_join[j].who);
    for (int p = SLOTS; p < PLACES; p++) {
        if (usual_item(p))
            items[n++] = (uint16_t)(usual_item(p) - 1);
        else
            first[p] = 0;
    }

    if (s_options & RANDO_EARLY_WEAPON)   /* before the keys: later, it might push one out */
        early_weapon(first, items, &n, &state);

    for (int i = 1; i < ERAS; i++)
        keys[count++] = (uint16_t)(RANDO_KEY + i);
    for (int i = 0; i < KEY_ITEMS; i++)
        keys[count++] = k_key_item[i];
    for (int i = 0; i < RANDO_PEOPLE && folk; i++)
        if (i != WREN && i != s_starter)
            people[others++] = (uint16_t)(PERSON_ITEM + i);
    if (folk) {
        if (s_starter != WREN)
            keys[count++] = PERSON_ITEM + WREN;
        shuffle(people, others, &state);
    }
    do {
        memcpy(s_contents, first, sizeof first);
        shuffle(keys, count, &state);
        if (folk)
            place_person(people[0], true, &state);
    } while (!place_keys(keys, count, &state));
    place_weapons(&state);
    place_story(&state);
    for (int i = 1; i < others; i++)
        place_person(people[i], false, &state);

    int room = 0;
    for (int p = 0; p < PLACES; p++)
        room += s_contents[p] == EMPTY;
    shuffle(items, n, &state);
    for (int pass = 0; pass < 2; pass++)   /* too many: Antidotes, then Monomates, stay out */
        for (int i = n - 1; i >= 0 && n > room; i--)
            if (items[i] == (pass ? 0 : ANTIDOTE))
                items[i] = items[--n];
    for (int i = 0; i < n && s_rules == 9; i++)   /* about half of the cheap medicine: size_bundles says how much */
        if ((items[i] == 0 || items[i] == DIMATE || items[i] == ANTIDOTE) && next_random(&state) & 1)
            items[i] = (uint16_t)(XP_BUNDLE + next_random(&state) % 5);
    while (n < room)
        if (s_rules == 9 && next_random(&state) & 1)
            items[n++] = (uint16_t)(XP_BUNDLE + next_random(&state) % 5);
        else
            items[n++] = (uint16_t)(0x8000 + 1000 + next_random(&state) % 31 * 100);
    shuffle(items, n, &state);
    for (int p = SLOTS; p < PLACES && shops; p++)   /* a shop doesn't sell Meseta */
        for (int i = n - 1; i >= 0 && s_contents[p] == EMPTY; i--)
            if (!(items[i] & 0x8000)) {
                s_contents[p] = items[i];
                items[i] = items[--n];
            }
    shuffle(items, n, &state);
    for (int p = 0; p < PLACES; p++)
        if (s_contents[p] == EMPTY)
            s_contents[p] = items[--n];
    memset(s_person_at, 0, sizeof s_person_at);
    for (int p = 0; p < PLACES; p++)
        if (is_person(s_contents[p]))
            s_person_at[s_contents[p] - PERSON_ITEM] = (uint16_t)p;
}

/* What an XP bundle gives goes by how early it can be got to, as prices do:
 * from 40 to 80 at first, and twice as much for each sphere on. */
static uint32_t bundle_tens(int place, uint32_t from)
{
    uint32_t tens = 4 + from;
    for (int i = 1; i < s_sphere[place] && i < 9; i++)
        tens *= 2;
    return tens;
}

/* From rules 10: the bundles come with what ten of the chests and bosses
 * give. Drawn apart, so that the finds are the same with and without. */
#define BUNDLES 10
static uint16_t s_bundle[PLACES];   /* experience / 10 */
static void place_bundles(void)
{
    memset(s_bundle, 0, sizeof s_bundle);
    if (s_rules < 10 || !(s_options & RANDO_XP_BUNDLES))
        return;
    uint64_t state = s_seed ^ 0x5850u;
    uint16_t at[PLACES];
    int n = 0;
    for (int p = 0; p < SHOPS; p++)
        if (s_sphere[p] && (p < CHESTS ? placed(p) : p >= BOSSES))
            at[n++] = (uint16_t)p;
    shuffle(at, n, &state);
    for (int i = 0; i < n && i < BUNDLES; i++)
        s_bundle[at[i]] = (uint16_t)bundle_tens(at[i], next_random(&state) % 5);
}

static void size_bundles(void)
{
    for (int p = 0; p < PLACES; p++) {
        if (!is_xp(s_contents[p]))
            continue;
        s_contents[p] = (uint16_t)(XP_BUNDLE + bundle_tens(p, s_contents[p] & 0x1FFFu));
    }
}

uint16_t Rando_WeddingGift(int era) { return s_contents[CHESTS + era]; }
uint16_t Rando_JoinGift(bool laya)  { return s_contents[laya ? JOIN_STAR : JOIN_RUBY]; }

int Rando_Starter(void) { return k_person[s_starter]; }

static int people_count(void) { return s_rules >= 8 ? RANDO_PEOPLE : HERO; }

bool Rando_SeedWorks(void)
{
    bool reached[PLACES];
    uint8_t owned = 1;
    uint16_t keys = first_keys();
    explore(&owned, &keys, reached);
    for (int i = 0; i < RANDO_WEAPONS && s_rules >= 4; i++)
        if (!reached[s_weapon_at[i]] || s_contents[s_weapon_at[i]] != k_weapon[i])
            return false;
    for (int i = 0; i < RANDO_STORY_ITEMS && s_rules >= 5; i++)
        if (!reached[s_story_at[i]] || s_contents[s_story_at[i]] != STORY_ITEM + i)
            return false;
    for (int i = 0; i < people_count() && (s_rules == 7 || s_options & RANDO_SHUFFLE_PEOPLE); i++)
        if (i != s_starter && (!reached[s_person_at[i]] || s_contents[s_person_at[i]] != PERSON_ITEM + i))
            return false;
    return owned == 0x7F && keys == (s_rules >= 7 ? 0x1FF : 0xFF);
}

bool Rando_Active(void) { return s_active; }

void Rando_SetActive(bool on)
{
    s_active = on;
    vdp_text_colours(on);
    sram_select(on ? SRAM_RANDOMIZER : SRAM_NORMAL);
}

void Rando_RollNextSeed(void)
{
    s_next_seed = (uint32_t)(SDL_rand_bits() % (RANDO_SEED_MAX + 1u));
    s_have_next = true;
}

uint32_t Rando_NextSeed(void)
{
    if (!s_have_next)
        Rando_RollNextSeed();
    return s_next_seed;
}

void Rando_SetNextSeed(uint32_t seed)
{
    s_next_seed = seed;
    s_have_next = true;
}

uint32_t Rando_Seed(void) { return s_seed; }

int  Rando_Rules(void)     { return s_rules; }
int  Rando_Options(void)   { return s_options; }
bool Rando_OneParty(void)  { return s_active && s_rules >= 8; }
bool Rando_Eras(void)  { return s_active && s_rules >= 2; }
bool Rando_NotHere(int era) { return Rando_Eras() && ram_u16(RAM_GENERATION_INDEX) != era; }

/* The elders' line that tells the word and sets its flag, and the one they
 * say before it. With the word an item, the flag only means they have told. */
#define EVENT_WORD  0xE6
#define ELDERS_LINE 0x02F484u
#define WORTHY_LINE 0x02F3EAu
static void note(const char *text);
static void give(const char *from, uint16_t gift);
static void give_bundle(int place);

/* What weddings, companions and others gave, told on the map one by one. */
#define NOTES 8
static char s_note[NOTES][40];
static int  s_notes;

void Rando_PartyRose(int count, const char *last, int level)
{
    char text[40];
    if (count == 1)
        snprintf(text, sizeof text, "\x02%s\x03 is now level %d", last, level);
    else
        snprintf(text, sizeof text, "%d in the party gained levels", count);
    note(text);
}

void Rando_BenchRose(int count, const char *last, int level)
{
    char text[40];
    if (count == 1)
        snprintf(text, sizeof text, "\x02%s\x03 is now level %d", last, level);
    else
        snprintf(text, sizeof text, "%d on the bench gained levels", count);
    note(text);
}

void Rando_SetGame(uint32_t seed, int rules, int options)
{
    s_seed = seed;
    s_rules = rules;
    s_options = rules >= 8 ? options : 0;
    if (!(s_options & RANDO_SHUFFLE_PEOPLE))
        s_options &= ~RANDO_ANY_STARTER;
    s_starter = HERO;
    if (s_options & RANDO_ANY_STARTER) {
        uint64_t state = ~(uint64_t)seed;
        s_starter = (int)(next_random(&state) % RANDO_PEOPLE);
    }
    s_request = -1;
    s_owned = s_visited = 1;
    s_wed = s_keys = 0;
    s_notes = 0;
    if (rules >= 8)
        place_all();
    else if (rules >= 2)
        place_eras();
    else
        place_chests();
    bool reached[PLACES];   /* for s_sphere */
    uint8_t owned = 1;
    uint16_t keys = first_keys();
    explore(&owned, &keys, reached);
    size_bundles();
    place_bundles();
}

static void write_spoiler(void);

void Rando_NewGame(void)
{
    if (!s_active)
        return;
    Rando_SetGame(Rando_NextSeed(), RANDO_RULES, (g_settings.rando_shops ? RANDO_SHUFFLE_SHOPS : 0) |
                                                     (g_settings.rando_people ? RANDO_SHUFFLE_PEOPLE : 0) |
                                                     (g_settings.rando_starter ? RANDO_ANY_STARTER : 0) |
                                                     (g_settings.rando_weapon ? RANDO_EARLY_WEAPON : 0) |
                                                     (g_settings.rando_bundles ? RANDO_XP_BUNDLES : 0));
    memset(s_images, 0, sizeof s_images);
    Roster_NewGame();
    if (g_settings.rando_spoiler)
        write_spoiler();
    s_have_next = false;   /* another new game gets another seed */
}

uint16_t Rando_ChestContents(uint8_t id, uint16_t original)
{
    return s_active && id < CHESTS ? s_contents[id] : original;
}

/* ---- playing the eras ------------------------------------------------------- */

static const char *const k_eras[ERAS] = { "Rhys", "Ayn", "Nial", "Sean", "Crys", "Adan", "Aron" };

const char *Rando_EraName(int era)    { return k_eras[era]; }
bool        Rando_EraOwned(int era)   { return s_owned >> era & 1; }
bool        Rando_EraVisited(int era) { return s_visited >> era & 1; }
bool        Rando_EraWed(int era)     { return Rando_Eras() && (s_wed >> era & 1); }
uint8_t    *Rando_EraImages(void)     { return s_images[0]; }

void Rando_StoreState(uint8_t out[RANDO_STATE_BYTES])
{
    out[0] = s_owned;
    out[1] = s_visited;
    out[2] = (uint8_t)(s_wed | (s_options & RANDO_XP_BUNDLES ? 0x80 : 0));   /* save.c reads it: no room with the rest */
    out[3] = s_keys;
}

void Rando_LoadState(const uint8_t in[RANDO_STATE_BYTES])
{
    s_owned = in[0];
    s_visited = in[1];
    s_wed = in[2] & 0x7F;
    s_keys = in[3];
}

bool        Rando_KeyItems(void)      { return s_active && s_rules >= 3; }
uint16_t    Rando_KeyItem(int i)      { return k_key_item[i]; }
bool        Rando_IsKeyItem(uint16_t item) { return Rando_KeyItems() && key_of(item) & 0xFF; }
bool        Rando_HasKeyItem(uint16_t item) { return s_keys & key_of(item); }

bool     Rando_Weapons(void)       { return s_active && s_rules >= 4; }
uint16_t Rando_Weapon(int i)       { return k_weapon[i]; }
bool     Rando_WeaponFound(int i)  { return Rando_Weapons() && Rando_PlaceDone(s_weapon_at[i]); }
bool     Rando_IsWeapon(uint16_t item) { return Rando_Weapons() && is_weapon(item); }
uint16_t Rando_SwordContents(void) { return s_contents[SWORD]; }

int Rando_WeaponsFound(void)
{
    int n = 0;
    for (int i = 0; i < RANDO_WEAPONS; i++)
        n += Rando_WeaponFound(i);
    return n;
}

bool        Rando_StoryItems(void)     { return s_active && s_rules >= 5; }
const char *Rando_StoryName(int i)     { return k_story[i]; }
bool        Rando_StoryFound(int i)    { return Rando_StoryItems() && Rando_PlaceDone(s_story_at[i]); }

int         Rando_StoryItem(uint16_t c) { return is_story_item(c) ? c - STORY_ITEM : -1; }

bool Rando_ScriptFlag(uint32_t entry, uint8_t flag)
{
    if (flag == EVENT_WORD && entry != ELDERS_LINE && Rando_StoryItems())
        return Rando_StoryFound(RANDO_NEI) && Rando_WeaponsFound() == RANDO_WEAPONS;
    return ram_u8(RAM_EVENT_FLAGS + flag);
}

uint32_t Rando_ScriptEntry(uint32_t entry)
{
    if (entry != ELDERS_LINE || !Rando_StoryItems())
        return entry;
    ram_w8(RAM_EVENT_FLAGS + EVENT_WORD, 0xFF);
    give("Elders' gift", s_contents[ELDERS]);
    return WORTHY_LINE;
}

uint16_t Rando_StartingItem(uint16_t item)
{
    if (Rando_Weapons() && (item & 0xFF0) == 0x3C0)   /* Laya's Bow: a Huntg Bow */
        return (uint16_t)((item & ~0xFF0) | 0x360);
    if (Rando_Weapons() && (item & 0xFF0) == 0x290)   /* Lune's Slicer: a Lacon Slr */
        return (uint16_t)((item & ~0xFF0) | 0x260);
    return item;
}

/* The place each key item had in the original. */
static uint32_t original_place(uint16_t item)
{
    static const uint8_t k_chest[KEY_ITEMS] = { 0x03, 0x5C, 0x56, 0x5D, 0x2C, 0x2E, 0x3A, 0x42 };
    for (int i = 0; i < KEY_ITEMS; i++)
        if (key_of(item) == 1 << i)
            return RAM_TREASURE_CHEST_FLAGS + k_chest[i];
    return RAM_TREASURE_CHEST_FLAGS;
}

bool Rando_KeyStepDone(uint16_t item)
{
    return Rando_HasKeyItem(item) || ram_u8(original_place(item));
}

static bool s_bundle_named;   /* what found_name named is an XP bundle: not gold */
/* For "found a ...": window variables free on the field. */
static void found_name(const char *name)
{
    s_bundle_named = false;
    uint32_t n = 0;
    for (; name[n] && n < 15; n++)
        ram_w8(WV(0x64) + n, (uint8_t)name[n]);
    ram_w8(WV(0x64) + n, 0xFC);
    ram_w32(RAM_MISC_NAME_SAVED_1, WV(0x64));
}

bool Rando_TakeKey(uint16_t item)
{
    if (Rando_IsKeyItem(item)) {
        s_keys |= (uint8_t)key_of(item);
        ram_w32(RAM_MISC_NAME_SAVED_1, ADDR_InventoryNameData + bus_read16(ADDR_InventoryData + (item & 0xFF0) + 2u));
        return true;
    }
    if (is_xp(item)) {
        char text[40];
        found_name("bundle");
        s_bundle_named = true;
        snprintf(text, sizeof text, "%u XP for each of the party", (unsigned)xp_of(item));
        note(text);
        Roster_PartyExperience(xp_of(item));
        return true;
    }
    bool story = is_story_item(item);
    bool person = is_person(item) && Rando_People();
    if (!Rando_Eras() || !(story || person || is_era_key(item)))
        return false;
    int era = item & 7;
    if (person) {
        const char *who = k_people[item - PERSON_ITEM];
        char text[40];
        snprintf(text, sizeof text, Roster_Found(k_person[item - PERSON_ITEM]) ? "\x02%s\x03 joins the party" : "\x02%s\x03 waits on the bench", who);
        note(text);
    } else if (!story)
        s_owned |= (uint8_t)(1 << era);
    found_name(person ? "friend" : Rando_ContentsName(item));   /* the note says who */
    return true;
}

/* What beating each boss and buying from each shop has given: a bit each, in
 * event flags the game doesn't use, among those all eras share. */
static int first_of(int place) { return place < JOINS ? BOSSES : JOINS; }
static uint32_t done_byte(int place)
{
    return RAM_EVENT_FLAGS + (place < JOINS ? 0xF0 : 0xF9) + (uint32_t)(place - first_of(place)) / 8;
}
static bool place_bit(int place)
{
    if (place >= SLOTS)   /* no flags left for so many: kept with the people */
        return Roster_SlotBits(false)[(place - SLOTS) / 8] >> ((place - SLOTS) & 7) & 1;
    return ram_u8(done_byte(place)) >> ((place - first_of(place)) & 7) & 1;
}
/* The shops' finds the player has seen for sale: the 30 bits after those. */
static uint32_t seen_byte(int place) { return RAM_EVENT_FLAGS + 0xF5 + (uint32_t)(place - SHOPS) / 8; }
static void set_place_bit(int place)
{
    if (place >= SLOTS) {
        Roster_SlotBits(false)[(place - SLOTS) / 8] |= (uint8_t)(1 << ((place - SLOTS) & 7));
        return;
    }
    ram_w8(done_byte(place), (uint8_t)(ram_u8(done_byte(place)) | 1 << ((place - first_of(place)) & 7)));
}

static void note(const char *text)
{
    if (s_notes < NOTES)
        snprintf(s_note[s_notes++], sizeof s_note[0], "%s", text);
}

/* Gives something outside a chest, with a note for the map. */
static void give(const char *from, uint16_t gift)
{
    char text[40];
    snprintf(text, sizeof text, "%s: %s", from, is_xp(gift) ? "XP bundle" : Rando_MarkedName(gift));
    if (is_person(gift) || is_xp(gift)) {   /* the other note comes after */
        note(text);
        Rando_TakeKey(gift);
        return;
    }
    if (Rando_TakeKey(gift)) {
        ;
    } else if (!(gift & 0x8000)) {
        int member = FindInventoryRoom();
        if (member >= 0)
            AddItemTo(member, gift);
        else
            Bank_Put(gift);
    } else {
        ram_w32(RAM_MONEY_OWNED, ram_u32(RAM_MONEY_OWNED) + (gift & 0x7FFFu));
    }
    note(text);
}

/* ---- the people */

bool        Rando_People(void)       { return s_active && s_rules >= 7; }
int         Rando_PeopleCount(void)  { return people_count(); }
const char *Rando_PersonName(int i)  { return k_people[i]; }
int         Rando_Person(int i)      { return k_person[i]; }
bool        Rando_PersonFound(int i) { return Roster_Available(k_person[i]); }

/* The member count goes up by `n` in the original. */
void Rando_StoryMembers(int n)
{
    if (!Rando_People())
        ram_w16(RAM_PARTY_MEMBERS_NUM, (uint16_t)(ram_u16(RAM_PARTY_MEMBERS_NUM) + n));
}

void Rando_Meet(int slot)
{
    for (int j = 0; j < JOIN_CHECKS && Rando_People(); j++) {
        if (k_join[j].era != ram_u16(RAM_GENERATION_INDEX) || k_join[j].slot != slot || place_bit(JOINS + j))
            continue;
        uint16_t c = s_contents[JOINS + j];
        char from[24];
        snprintf(from, sizeof from, "Instead of %s", k_people[k_join[j].who]);
        set_place_bit(JOINS + j);
        if (s_rules >= 8 && !(s_options & RANDO_SHUFFLE_PEOPLE) && is_person(c) && Rando_PersonFound(c - PERSON_ITEM))
            continue;   /* with the party since another generation */
        if (c == PERSON_ITEM + k_join[j].who)
            Rando_TakeKey(c);
        else
            give(from, c);
    }
}

bool Rando_Met(const char *name)
{
    for (int j = 0; j < JOIN_CHECKS; j++)
        if (k_join[j].era == ram_u16(RAM_GENERATION_INDEX) && !strcmp(k_people[k_join[j].who], name))
            return place_bit(JOINS + j);
    return false;
}

void Rando_Wedding(void)
{
    int era = ram_u16(RAM_GENERATION_INDEX);
    if (era >= WEDDINGS || Rando_EraWed(era))
        return;
    if (era == 0) {   /* he can be passed by when things are done out of order */
        Rando_BossBeaten(RANDO_LYLE);
        Rando_BossBeaten(RANDO_CILLE_KING);
    } else {
        Rando_BossBeaten(era == 1 ? RANDO_SIREN : RANDO_LUNE);
    }
    s_wed |= (uint8_t)(1 << era);
    give("Wedding gift", Rando_WeddingGift(era));
}

bool Rando_Checks(void) { return s_active && s_rules >= 6; }

static const char *const k_boss[RANDO_BOSSES] = { "Lyle", "King of Cille", "Sari", "Siren", "Lune", "Rulakir" };

void Rando_BossBeaten(int boss)
{
    if (!Rando_Checks() || place_bit(BOSSES + boss))
        return;
    set_place_bit(BOSSES + boss);
    give(k_boss[boss], s_contents[BOSSES + boss]);
    give_bundle(BOSSES + boss);
}

uint32_t Rando_PlaceXp(int place) { return s_active ? s_bundle[place] * 10u : 0; }

static void give_bundle(int place)
{
    uint32_t xp = Rando_PlaceXp(place);
    if (!xp)
        return;
    char text[40];
    snprintf(text, sizeof text, "And %u XP for each of the party", (unsigned)xp);
    note(text);
    Roster_PartyExperience(xp);
}

void Rando_ChestOpened(uint8_t id)
{
    if (id < CHESTS)
        give_bundle(id);
}

/* ---- the shops */

static int s_row[5] = { -1, -1, -1, -1, -1 };   /* the place each row of the open shop is, or -1 */

static bool s_sold_out;

void Rando_StockShop(int number, uint32_t items)
{
    s_sold_out = false;
    for (int r = 0; r < 5; r++)
        s_row[r] = -1;
    int shop = -1;
    for (int i = 0; i < SHOP_CHECKS && Rando_Checks(); i++)
        if (k_shop_id[i] == number)
            shop = i;
    if (shop < 0)
        return;
    if (s_rules >= 8) {
        int n = 0;
        for (int r = 0; r < 5; r++) {
            int p = SLOTS + shop * 5 + r;
            if (usual_item(p) && place_bit(p))
                continue;   /* sold: those below move up */
            s_row[n] = usual_item(p) ? p : -1;
            ram_w16(items + (uint32_t)n++ * 2, ram_u16(items + (uint32_t)r * 2));
        }
        for (; n < 5; n++)
            ram_w16(items + (uint32_t)n * 2, 0xFFFF);
        s_sold_out = ram_u16(items) == 0xFFFF;
    } else if (!place_bit(SHOPS + shop)) {
        int n = 0;
        while (n < 4 && ram_u16(items + (uint32_t)n * 2) != 0xFFFF)
            n++;
        s_row[n] = SHOPS + shop;   /* a sixth thing doesn't fit: until it's sold, in the last one's place */
    }
    for (int r = 0; r < 5; r++)
        if (s_row[r] >= 0)
            ram_w16(items + (uint32_t)r * 2, s_contents[s_row[r]]);
}

bool Rando_SoldOut(void) { return Rando_Checks() && s_sold_out; }

bool Rando_ShopCheck(int row) { return row >= 0 && row < 5 && s_row[row] >= 0; }

/* A seed has either five places for each shop or one, never both. */
static uint8_t *junk_byte(int place, uint8_t *bit)
{
    int i = place >= SLOTS ? place - SLOTS : place - SHOPS;
    *bit = (uint8_t)(1 << (i & 7));
    return Roster_JunkBits() + i / 8;
}

void Rando_ShopSeen(void)
{
    for (int r = 0; r < 5; r++) {
        int p = s_row[r];
        uint8_t bit;
        if (p >= 0 && !Rando_PlaceSeen(p)) {   /* a mark from when unseen ones could be junked */
            uint8_t *b = junk_byte(p, &bit);
            *b = (uint8_t)(*b & ~bit);
        }
        if (p >= SLOTS)
            Roster_SlotBits(true)[(p - SLOTS) / 8] |= (uint8_t)(1 << ((p - SLOTS) & 7));
        else if (p >= 0)
            ram_w8(seen_byte(p), (uint8_t)(ram_u8(seen_byte(p)) | 1 << ((p - SHOPS) & 7)));
    }
}

bool Rando_PlaceSeen(int place)
{
    if (!Rando_Checks() || !in_shop(place))
        return false;
    if (place_bit(place))
        return true;
    return place >= SLOTS ? Roster_SlotBits(true)[(place - SLOTS) / 8] >> ((place - SLOTS) & 7) & 1
                          : ram_u8(seen_byte(place)) >> ((place - SHOPS) & 7) & 1;
}

bool Rando_CanJunk(int place) { return Rando_PlaceSeen(place) && !place_bit(place); }

bool Rando_PlaceJunked(int place)
{
    uint8_t bit;
    if (!Rando_CanJunk(place))
        return false;
    const uint8_t *b = junk_byte(place, &bit);
    return *b & bit;
}

void Rando_JunkPlace(int place, bool junk)
{
    uint8_t bit;
    if (!Rando_CanJunk(place))
        return;
    uint8_t *b = junk_byte(place, &bit);
    *b = (uint8_t)(junk ? *b | bit : *b & ~bit);
}

const char *Rando_ContentsName(uint16_t c)
{
    static char text[20];
    if (is_xp(c))
        snprintf(text, sizeof text, "%u XP", (unsigned)xp_of(c));
    else if (c & 0x8000)
        snprintf(text, sizeof text, "%u Meseta", c & 0x7FFFu);
    else if (is_person(c))
        snprintf(text, sizeof text, "%s", k_people[c - PERSON_ITEM]);
    else if (is_story_item(c))
        snprintf(text, sizeof text, "%s", k_story[c - STORY_ITEM]);
    else if (is_era_key(c))
        snprintf(text, sizeof text, "Key of %s", k_eras[c & 7]);
    else
        snprintf(text, sizeof text, "%s", Tweaks_ItemName((c & 0xFF0) >> 4));
    return text;
}

/* The two best things the wearers in `bit` have of `item`'s kind, by damage
 * for weapons and defence for the rest. The plainest of a kind never counts. */
static int gear_kind(int i, int *worth)
{
    uint32_t d = ADDR_InventoryData + (uint32_t)i * 16;
    int place = bus_read8(d + 0xE), dmg = bus_read8(d + 8), def = bus_read8(d + 9);
    bool hand = place == 0x08 || place == 0x0C;
    *worth = hand && dmg ? dmg : def;
    return !*worth ? 0 : hand ? (dmg ? 1 : 2) : place;
}
static bool legendary(int i)   /* or Nei's, which they turn into */
{
    return is_weapon((uint16_t)(i << 4)) || is_weapon((uint16_t)((i - 1) << 4));
}
static bool best_gear(int item)
{
    int worth, kind = gear_kind(item, &worth);
    uint8_t users = bus_read8(ADDR_InventoryData + (uint32_t)item * 16 + 0xD);
    for (int bit = 0; bit < 8 && kind; bit++) {
        if (!(users >> bit & 1))
            continue;
        int better = 0, worse = 0;
        for (int i = 1; i < Tweaks_ItemCount(); i++) {
            int w;
            if (gear_kind(i, &w) != kind || legendary(i) ||
                !(bus_read8(ADDR_InventoryData + (uint32_t)i * 16 + 0xD) >> bit & 1))
                continue;
            better += w > worth;
            worse += w < worth;
        }
        if (better < 2 && worse)
            return true;
    }
    return false;
}

int Rando_Class(uint16_t c)
{
    enum { MONITOR = 0x18 };
    static int8_t known[256];   /* class + 1 of the plain items */
    if (!s_active || c & 0x8000)
        return RANDO_FILLER;
    if (is_person(c) || is_story_item(c) || is_era_key(c))
        return RANDO_PROGRESSION;
    int i = (c & 0xFF0) >> 4;
    if (!i || i >= Tweaks_ItemCount())
        return RANDO_FILLER;
    if (!known[i]) {
        uint8_t use = (uint8_t)-bus_read8(ADDR_InventoryData + (uint32_t)i * 16 + 0xB);
        bool monitor = !bus_read8(ADDR_InventoryData + (uint32_t)i * 16 + 0xE) && use == MONITOR;
        known[i] = (int8_t)(1 + (key_of((uint16_t)(i << 4)) || legendary(i) ? RANDO_PROGRESSION :
                                 monitor || best_gear(i) ? RANDO_USEFUL : RANDO_FILLER));
    }
    return known[i] - 1;
}

const char *Rando_MarkedName(uint16_t c)
{
    static char text[24];
    int k = Rando_Class(c);
    if (k)
        snprintf(text, sizeof text, "%c%s\x03", k, Rando_ContentsName(c));
    else
        snprintf(text, sizeof text, "%s", Rando_ContentsName(c));
    return text;
}

static uint16_t text_bits(int k)
{
    return k == RANDO_PROGRESSION ? VDP_TEXT_GOLD : k == RANDO_USEFUL ? VDP_TEXT_BLUE : 0;
}

uint16_t Rando_ContentsColour(uint16_t c) { return text_bits(Rando_Class(c)); }

uint16_t Rando_TextColour(uint32_t name)
{
    if (!s_active)
        return 0;
    if (name == WV(0x64) && s_rules >= 2)   /* what Rando_TakeKey has just named */
        return ram_u32(RAM_MISC_NAME_SAVED_1) == name && !s_bundle_named ? VDP_TEXT_GOLD : 0;
    if (name < ADDR_InventoryNameData || name >= ADDR_InventoryNameData + 0x2000u)
        return 0;
    for (int i = 1; i < Tweaks_ItemCount(); i++)
        if (ADDR_InventoryNameData + bus_read16(ADDR_InventoryData + (uint32_t)i * 16 + 2) == name)
            return text_bits(Rando_Class((uint16_t)(i << 4)));
    return 0;
}

/* What the item info box says of the things that aren't the game's items. */
bool Rando_ContentsInfo(uint16_t c, char *l1, char *l2, int n)
{
    static const char *const k_info[RANDO_STORY_ITEMS] = {
        "Skyhaven needs it.", "Dark Force's chest needs it.", "Dark Force's chest needs it.",
    };
    if (!Rando_Eras() || !(is_story_item(c) || is_era_key(c)))
        return false;
    snprintf(l1, (size_t)n, is_era_key(c) ? "Opens %s's generation. Go there with" : "%s",
             is_era_key(c) ? k_eras[c & 7] : k_info[c - STORY_ITEM]);
    snprintf(l2, (size_t)n, "%s", is_era_key(c) ? "F1 > Options > Generations." : "Kept outside the bags.");
    return true;
}

/* What the find costs anywhere else: twice what it sells for. What can't be
 * sold goes by how early the shop can be got to: 50, and twice as much for
 * each sphere on. */
uint16_t Rando_PlacePrice(int place)
{
    uint16_t c = s_contents[place];
    if (!(c & 0xC000)) {
        uint16_t price = bus_read16(ADDR_InventoryData + (c & 0xFF0u) + 4);
        if (price && price != 0xFFFF)
            return price;
    }
    uint32_t price = 50;
    for (int i = 1; i < s_sphere[place] && price < 50000; i++)
        price *= 2;
    return price < 50000 ? (uint16_t)price : 50000;
}

uint16_t Rando_ShopPrice(int row) { return Rando_PlacePrice(s_row[row]); }

bool Rando_BuyCheck(uint32_t items, int row)
{
    int place = s_row[row];
    uint16_t price = Rando_PlacePrice(place);
    if (price > ram_u32(RAM_MONEY_OWNED) || !TakeFoundItem(s_contents[place]))
        return false;
    ram_w32(RAM_MONEY_OWNED, ram_u32(RAM_MONEY_OWNED) - price);
    set_place_bit(place);
    if (place >= SLOTS) {   /* gone for good: those below move up */
        for (; row < 4; row++) {
            s_row[row] = s_row[row + 1];
            ram_w16(items + (uint32_t)row * 2, ram_u16(items + (uint32_t)row * 2 + 2));
        }
        s_row[4] = -1;
        ram_w16(items + 8, 0xFFFF);
        s_sold_out = ram_u16(items) == 0xFFFF;
        return true;
    }
    uint8_t usual = bus_read8(ADDR_ShopsInventoryData + k_shop_id[place - SHOPS] * 5u + (uint32_t)row);
    ram_w16(items + (uint32_t)row * 2, usual == 0xFF ? 0xFFFF : (uint16_t)(usual << 4));
    s_row[row] = -1;
    return true;
}

void Rando_Joined(const char *whose, bool laya)
{
    char label[16];
    snprintf(label, sizeof label, "%s gift", whose);
    if (Rando_KeyItems() && !ram_u8(RAM_TREASURE_CHEST_FLAGS + (laya ? 0x5D : 0x5C)))
        give(label, Rando_JoinGift(laya));
}

/* The story steps that only wait for something, and can be left and taken
 * up again. The others are in the middle of a scene. */
bool Rando_CanSwitch(void)
{
    static const uint32_t k_waiting[] = {
        ADDR_Event_RhysChkShusoran, 0x000AEE,               /* Rhys: Shusoran, the wedding */
        0x000B96, 0x000BA6, 0x000BBE, 0x000BD6,             /* Ayn: two boat trips, the wedding */
        0x000C66,                                           /* Nial: the wedding */
        0x000E88, 0x000EA2, 0x000EBA, 0x000ECE,             /* the finale */
    };
    if (!Rando_Eras() || !Tweaks_FieldIdle())
        return false;
    uint32_t now = ram_u32(RAM_GAME_EVENT_POINTER);
    for (unsigned i = 0; i < sizeof k_waiting / sizeof k_waiting[0]; i++)
        if (now == k_waiting[i])
            return true;
    return false;
}

void Rando_RequestEra(int era)
{
    if (Rando_EraOwned(era))
        s_request = era;
}

/* What the eras share, carried over from the one being left (the people:
 * roster.c). */
static const struct { uint32_t at, bytes; } k_shared[] = {
    { RAM_MONEY_OWNED, 4 },
    { RAM_EVENT_FLAGS + 0xE0, 0x20 },                  /* the finale */
    { RAM_TREASURE_CHEST_FLAGS, 0x60 },
    { RAM_BATTLE_MSG_TIMER_SAVED, 1 },
};
#define SHARED_MAX 0x100

static void shared(uint8_t *keep, bool put_back)
{
    for (unsigned i = 0; i < sizeof k_shared / sizeof k_shared[0]; i++)
        for (uint32_t n = 0; n < k_shared[i].bytes; n++, keep++) {
            if (put_back)
                ram_w8(k_shared[i].at + n, *keep);
            else
                *keep = ram_u8(k_shared[i].at + n);
        }
}

/* Where Escapipe leads isn't in a saved game (inns are never in a dungeon):
 * kept in bytes of the image that nothing uses. */
#define IMAGE_ESCAPE   0x60
#define RAM_ESCAPE     0xFFFFD12Au
#define GSF4_ESCAPIPE  4

static void leave_era(void)
{
    uint8_t *image = s_images[ram_u16(RAM_GENERATION_INDEX)];
    Tweaks_MarkPlace();
    SaveCapture(image);
    Roster_Leave(ram_u16(RAM_GENERATION_INDEX));
    image[IMAGE_ESCAPE] = ram_btst(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_ESCAPIPE);
    for (uint32_t i = 0; i < 8; i++)
        image[IMAGE_ESCAPE + 1 + i] = ram_u8(RAM_ESCAPE + i);
}

static void resume_era(int era, uint8_t *keep)
{
    const uint8_t *image = s_images[era];
    VDPDisableVInterrupt();
    SaveRestore(image);
    shared(keep, true);
    Roster_Resume(era);
    SaveLoadedParty();
    for (uint32_t i = 0; i < 8; i++)
        ram_w8(RAM_ESCAPE + i, image[IMAGE_ESCAPE + 1 + i]);
    if (image[IMAGE_ESCAPE])
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_ESCAPIPE);
    VDPEnableVInterrupt();
    EnterRestoredGame();
    ram_w16(RAM_GAME_SCREEN_ROUTINE, 4);   /* already faded in */
}

static void set_flags(int from, int to, uint8_t v)
{
    for (int f = from; f <= to; f++)
        ram_w8(RAM_EVENT_FLAGS + (uint32_t)f, v);
}

/* A generation begun on its own finds the story flags its ancestors would
 * have left. */
static void begin_era(int era)
{
    const uint32_t flags = RAM_EVENT_FLAGS;
    set_flags(0x01, 0xDF, 0);
    ram_w8(flags, 0xFF);
    ram_w8(flags + 0x02, 3);          /* the wedding scene's lines */
    set_flags(0x03, 0x10, 0xFF);
    ram_w8(flags + 0x0B, 2);          /* boat trips: back on the near shore */
    ram_w8(flags + 0x11, 2);
    set_flags(0x12, 0x14, 0xFF);
    if (era == 1 || era == 3 || era == 4) {   /* Maia's line */
        ram_w8(flags + 0x15, 0xFF);
        if (era != 1) {
            set_flags(0x20, 0x2A, 0xFF);
            set_flags(0x30, 0x31, 0xFF);
            ram_w8(flags + 0x34, 0xFF);
            ram_w8(flags + (era == 3 ? 0x35 : 0x36), 0xFF);
        }
    } else {                                  /* Lena's */
        ram_w8(flags + 0x16, 0xFF);
        if (era != 2) {
            set_flags(0x40, 0x42, 0xFF);
            set_flags(0x47, 0x51, 0xFF);
            ram_w8(flags + (era == 5 ? 0x55 : 0x56), 0xFF);
        }
    }
    for (uint32_t a = 0x10; a < 0x40; a += 4)
        ram_w32(RAM_OBJ_GAME_EVENT + a, 0);
    ram_w32(RAM_GAME_EVENT_POINTER, bus_read32(ADDR_GenStartingEventPtrs + (uint32_t)era * 4));
    VDPDisableDisplay();
    VDPDisableVInterrupt();
    ClearSprites();
    int before = ram_u16(RAM_GENERATION_INDEX);
    if (!Rando_People())
        Roster_MieuAndWren();
    Roster_Began(era);
    StartGeneration((uint16_t)era);
    Roster_Follow(before, era);
    if (s_rules >= 8 && !(s_options & RANDO_SHUFFLE_PEOPLE) && !Rando_PersonFound(HERO + era))
        Rando_TakeKey((uint16_t)(PERSON_ITEM + HERO + era));
    s_visited |= (uint8_t)(1 << era);
}

bool Rando_RunRequest(void)
{
    Roster_Newcomers();
    if (s_notes && !f1menu_noticing()) {
        f1menu_notice(s_note[0]);
        s_notes--;
        memmove(s_note[0], s_note[1], sizeof s_note - sizeof s_note[0]);
    }
    int era = s_request;
    s_request = -1;
    if (era < 0 || era == ram_u16(RAM_GENERATION_INDEX) || !Rando_CanSwitch())
        return false;
    uint8_t keep[SHARED_MAX];
    Tweaks_SetFieldBusy(true);
    leave_era();
    shared(keep, false);
    FadeOutMusic();
    ProcessFadeOut();
    ram_bclr(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_ESCAPIPE);
    if (Rando_EraVisited(era))
        resume_era(era, keep);
    else
        begin_era(era);
    Tweaks_SetFieldBusy(false);
    return true;
}

/* ---- the tracker ------------------------------------------------------------- */

/* Every place, by area, as the disassembly's chest table has them. */
static const struct { const char *name; uint16_t from[3], to[3]; } k_area[RANDO_AREAS] = {
    { "Landen dungeon",   { 0x00, 0x04, 0x5B }, { 0x01, 0x08, 0x5B } },
    { "Island Cave",      { 0x03, 0x09 },       { 0x03, 0x0C } },
    { "Landen-Aquatica",  { 0x0D },             { 0x0E } },
    { "Aquatica-Aridia",  { 0x0F },             { 0x11 } },
    { "Wren's Cave",      { 0x12, 0x56 },       { 0x13, 0x56 } },
    { "Weather Control",  { 0x14 },             { 0x18 } },
    { "Shusoran dungeon", { 0x19 },             { 0x1B } },
    { "Cille dungeon",    { 0x1C },             { 0x1E } },
    { "Lensol dungeon",   { 0x1F },             { 0x21 } },
    { "Techna dungeon",   { 0x22 },             { 0x22 } },
    { "Mystoke",          { 0x2A },             { 0x2C } },
    { "Skyhaven",         { 0x2D },             { 0x32 } },
    { "Divisia dungeon",  { 0x33 },             { 0x34 } },
    { "Rebel Cave",       { 0x35 },             { 0x3A } },
    { "Sage Isle",        { 0x3B, 0x5A, ELDERS }, { 0x3E, 0x5A, ELDERS } },
    { "Aerone",           { 0x3F },             { 0x3F } },
    { "Dahlia",           { 0x40 },             { 0x45 } },
    { "Azura",            { 0x46 },             { 0x47 } },
    { "Aridia-Draconia",  { 0x48 },             { 0x4A } },
    { "Aridia-Frigidia",  { 0x4B },             { 0x4E } },
    { "Landen-Elysium",   { 0x4F },             { 0x51 } },
    { "Landen-Aridia",    { 0x52 },             { 0x54 } },
    { "Aridia (Miun)",    { 0x58 },             { 0x58 } },
    { "Sunken Palace",    { SWORD },            { SWORD } },
    { "LaShute",          { 0x24 },             { 0x29 } },
    { "Weddings",         { CHESTS },           { CHESTS + WEDDINGS - 1 } },
    { "Companions",       { JOIN_RUBY, JOINS }, { JOIN_STAR, SLOTS - 1 } },
    { "Bosses",           { BOSSES },           { SHOPS - 1 } },
    { "Shops",            { SHOPS },            { JOINS - 1 } },
#define TOWN(name, n) { name, { SLOTS + (n) * 10 }, { SLOTS + (n) * 10 + 9 } }   /* two shops */
    TOWN("Landen shops", 0), TOWN("Yaata shops", 1), TOWN("Ilan shops", 2), TOWN("Rysel shops", 3),
    TOWN("Hazatak shops", 4), TOWN("Agoe shops", 5), TOWN("Shusoran shops", 6), TOWN("Cille shops", 7),
    TOWN("Techna shops", 8), TOWN("Mystoke shops", 9), TOWN("S. Divisia shops", 10), TOWN("Aerone shops", 11),
    TOWN("New Mota shops", 12), TOWN("Endora shops", 13), TOWN("Lensol shops", 14),
};

static bool joins_give(void) { return s_rules == 7 || (s_rules >= 8 && s_options & RANDO_SHUFFLE_PEOPLE); }

const char *Rando_AreaName(int area) { return k_area[area].name; }

int Rando_AreaPlace(int area, int n)
{
    if ((k_area[area].from[0] == CHESTS && s_rules < 2) || (k_area[area].from[0] == JOIN_RUBY && s_rules < 3) ||
        (k_area[area].from[0] == SWORD && s_rules < 4) || (k_area[area].from[0] >= BOSSES && s_rules < 6) ||
        (k_area[area].from[0] == SHOPS && s_rules >= 8))
        return -1;   /* they give nothing */
    if (k_area[area].from[0] >= SLOTS) {
        for (int p = k_area[area].from[0]; p <= k_area[area].to[0]; p++)
            if (usual_item(p) && n-- == 0)
                return p;
        return -1;
    }
    for (int r = 0; r < 3 && (r == 0 || k_area[area].from[r]); r++) {
        if ((k_area[area].from[r] == ELDERS && s_rules < 5) || (k_area[area].from[r] == JOINS && !joins_give()))
            break;
        int here = k_area[area].to[r] - k_area[area].from[r] + 1;
        if (n < here)
            return k_area[area].from[r] + n;
        n -= here;
    }
    return -1;
}

const char *Rando_PlaceName(int place)
{
    static const char *const k_wedding[WEDDINGS] = { "Rhys's wedding", "Ayn's wedding", "Nial's wedding" };
    static const char *const k_shop[SHOP_CHECKS] = {
        "Landen armor", "Landen weapons", "Yaata weapons", "Yaata armor", "Ilan weapons", "Ilan armor",
        "Rysel weapons", "Rysel armor", "Hazatak weapons", "Hazatak armor", "Agoe weapons", "Agoe armor",
        "Shusoran weapons", "Shusoran armor", "Cille armor", "Cille weapons", "Techna weapons", "Techna armor",
        "Mystoke weapons", "Mystoke armor", "S. Divisia weapons", "S. Divisia armor", "Aerone weapons",
        "Aerone armor", "New Mota weapons", "New Mota armor", "Endora weapons", "Endora armor",
        "Lensol weapons", "Lensol armor",
    };
    static char name[16];
    if (place >= SLOTS) {
        snprintf(name, sizeof name, "%s %d", strstr(k_shop[(place - SLOTS) / 5], "armor") ? "Armor" : "Weapons",
                 (place - SLOTS) % 5 + 1);
        return name;
    }
    if (place >= JOINS) {
        snprintf(name, sizeof name, "%s (%s)", k_people[k_join[place - JOINS].who], k_eras[k_join[place - JOINS].era]);
        return name;
    }
    if (place >= BOSSES)
        return place < SHOPS ? k_boss[place - BOSSES] : k_shop[place - SHOPS];
    return place < CHESTS ? "Chest" : place == SWORD ? "The sword's place" : place == ELDERS ? "The elders" :
           place == JOIN_RUBY ? "Thea or Ryan" : place == JOIN_STAR ? "Laya" :
           k_wedding[place - CHESTS];
}

bool Rando_PlaceDone(int place)
{
    if (place == SWORD)
        return ram_u8(RAM_EVENT_FLAGS + 0xE3);
    if (place == ELDERS)
        return ram_u8(RAM_EVENT_FLAGS + EVENT_WORD);
    if (place >= BOSSES)
        return s_rules >= 6 && place_bit(place);
    if (place >= CHESTS && place < JOIN_RUBY)
        return s_wed >> (place - CHESTS) & 1;
    return ram_u8(RAM_TREASURE_CHEST_FLAGS + (uint32_t)(place < CHESTS ? place : 0x5C + place - JOIN_RUBY));
}

/* The only generation that leads to a chest, or NULL. */
const char *Rando_PlaceOnly(int place)
{
    int only = -1;
    for (int era = 0; era < ERAS && place < CHESTS && s_rules >= 2; era++)
        if (place_reached(place, era, 0x1FF)) {
            if (only >= 0)
                return NULL;
            only = era;
        }
    return only < 0 ? NULL : k_eras[only];
}

uint16_t Rando_PlaceContents(int place) { return s_contents[place]; }

/* The keys the locks would accept now. Up to rules 2 they look at where each
 * came from. */
static uint16_t keys_now(void)
{
    uint16_t keys = s_rules >= 3 ? s_keys : 0;
    if (s_rules >= 7 && Rando_PersonFound(WREN))
        keys |= K_W;
    for (int i = 0; i < KEY_ITEMS && s_rules < 3; i++)
        if (ram_u8(original_place(k_key_item[i])))
            keys |= (uint16_t)(1 << i);
    return keys;
}
static uint8_t eras_now(void)
{
    return s_rules >= 2 ? s_owned : (uint8_t)(1 << ram_u16(RAM_GENERATION_INDEX));
}

/* Rhys's own cell in Landen's dungeon can't be gone back to, so its chests
 * are never counted on; but they are there while he is. */
static bool in_the_cell(int place)
{
    return (place <= 0x01 || place == 0x5B) && ram_u16(RAM_GENERATION_INDEX) == 0 &&
           ram_u16(RAM_SCENE_ID) == SCENE_RHYS_CELL;
}

static bool elders_wait(int place) { return place == ELDERS && Rando_WeaponsFound() < RANDO_WEAPONS; }

/* The finale isn't counted on when a seed is made, but can be gone to:
 * Rulakir once Skyhaven has empowered the weapons, the chests behind him. */
static bool in_lashute(int place) { return place >= 0x24 && place <= 0x29; }
static bool finale_open(int place)
{
    return s_rules >= 6 && ((place == BOSSES + RANDO_RULAKIR && ram_u8(RAM_EVENT_FLAGS + 0xE7)) ||
                            (in_lashute(place) && ram_u8(RAM_EVENT_FLAGS + 0xE8)));
}

bool Rando_PlaceOpen(int place)
{
    if (finale_open(place))
        return true;
    if (elders_wait(place))
        return false;
    if (in_the_cell(place))
        return true;
    for (int era = 0; era < ERAS; era++)
        if (eras_now() >> era & 1 && place_reached(place, era, keys_now()))
            return true;
    return false;
}

static int bits(unsigned v)
{
    int n = 0;
    for (; v; v &= v - 1)
        n++;
    return n;
}

const char *Rando_PlaceHelp(int place)
{
    static char text[120];
    int n = 0;
    unsigned keys = keys_now();
    uint8_t eras = eras_now();
    if (in_the_cell(place))
        return "Here, until you leave this dungeon.";
    if (finale_open(place))
        return "At LaShute, with a third-generation hero.";
    if (place == BOSSES + RANDO_RULAKIR)
        return "Once Skyhaven has empowered the weapons.";
    if (elders_wait(place))
        return "Needs all five legendary weapons.";
    if (Rando_PlaceOpen(place)) {
        n = snprintf(text, sizeof text, "Can be reached with");
        const char *sep = " ";
        for (int era = 0; era < ERAS; era++)
            if (eras >> era & 1 && place_reached(place, era, keys)) {
                n += snprintf(text + n, sizeof text - (size_t)n, "%s%s", sep, k_eras[era]);
                sep = ", ";
            }
        snprintf(text + n, sizeof text - (size_t)n, ".");
        return text;
    }
    /* The least that is missing: keys, and an era if none of those owned do. */
    int best = 99, best_era = 0;
    unsigned best_keys = 0;
    for (int era = 0; era < ERAS; era++) {
        bool owned = eras >> era & 1;
        if (!owned && s_rules < 2)
            continue;
        for (unsigned more = 0; more < (s_rules >= 7 ? 0x200u : 0x100u); more++) {
            int cost = bits(more) * 2 + (owned ? 0 : 3);
            if (!(more & keys) && cost < best && place_reached(place, era, keys | more)) {
                best = cost;
                best_era = era;
                best_keys = more;
            }
        }
    }
    if (best == 99)
        return place >= 0x24 && place <= 0x29 ? "Behind Rulakir, at the end of the game." :
               place == 0x58 ? "Miun gives it as part of the story." : "Not in this generation.";
    n = snprintf(text, sizeof text, "Needs ");
    const char *sep = "";
    if (!(eras >> best_era & 1)) {
        n += snprintf(text + n, sizeof text - (size_t)n, "the Key of %s", k_eras[best_era]);
        sep = ", ";
    }
    for (int i = 0; i < KEY_ITEMS; i++)
        if (best_keys >> i & 1) {
            n += snprintf(text + n, sizeof text - (size_t)n, "%s%s", sep, Tweaks_ItemName(k_key_item[i] >> 4));
            sep = ", ";
        }
    if (best_keys & K_W)
        n += snprintf(text + n, sizeof text - (size_t)n, "%sWren", sep);
    snprintf(text + n, sizeof text - (size_t)n, eras >> best_era & 1 && s_rules >= 2 ? ", with %s." : ".",
             k_eras[best_era]);
    return text;
}

/* ---- the spoiler log --------------------------------------------------------- */

static void log_place(FILE *f, int area, int n, int p)
{
    char chest[16];
    snprintf(chest, sizeof chest, "Chest %d", n);
    fprintf(f, "  %s, %s: %s", k_area[area].name, p < CHESTS ? chest : Rando_PlaceName(p),
            Rando_ContentsName(s_contents[p]));
    if (s_bundle[p])
        fprintf(f, " and %u XP", s_bundle[p] * 10u);
    fprintf(f, "\n");
}

/* A text file next to the saved games: what opens the way, in the order it
 * can be found, then every place. */
static void write_spoiler(void)
{
    if (!sram_folder()[0])
        return;
    char path[1200];
    snprintf(path, sizeof path, "%s/Randomizer spoiler - seed %08u.txt", sram_folder(), (unsigned)s_seed);
    SDL_CreateDirectory(sram_folder());
    FILE *f = fopen(path, "w");
    if (!f) {
        fprintf(stderr, "Could not write %s\n", path);
        return;
    }
    static const struct { int option; const char *name; } k_options[] = {
        { RANDO_SHUFFLE_SHOPS, "Shuffled Shops" }, { RANDO_SHUFFLE_PEOPLE, "Shuffled Party Members" },
        { RANDO_ANY_STARTER, "Random Starter Character" }, { RANDO_EARLY_WEAPON, "Guaranteed Early Weapon" },
        { RANDO_XP_BUNDLES, "XP Bundles" },
    };
    fprintf(f, "Project Alisa III - Randomizer spoiler log\n\nSeed: %08u\nRules: %d\n", (unsigned)s_seed, s_rules);
    for (int i = 0; i < (int)(sizeof k_options / sizeof k_options[0]); i++)
        fprintf(f, "%s: %s\n", k_options[i].name, s_options & k_options[i].option ? "On" : "Off");
    fprintf(f, "Starts with: %s\n", k_people[s_starter]);

    int last = 0;
    for (int p = 0; p < PLACES; p++)
        if (s_sphere[p] > last)
            last = s_sphere[p];
    fprintf(f, "\n\nKEYS, PEOPLE, WEAPONS AND WORDS\n"
               "Each step can be reached with what the steps before it hold.\n");
    for (int s = 1; s <= last; s++) {
        bool any = false;
        for (int a = 0; a < RANDO_AREAS; a++)
            for (int i = 0, chest = 0, p; (p = Rando_AreaPlace(a, i)) >= 0; i++) {
                chest += p < CHESTS;
                if (s_sphere[p] != s || Rando_Class(s_contents[p]) != RANDO_PROGRESSION)
                    continue;
                if (!any)
                    fprintf(f, "\nStep %d\n", s);
                any = true;
                log_place(f, a, chest, p);
            }
    }
    fprintf(f, "\n\nEVERY PLACE\n");
    for (int a = 0; a < RANDO_AREAS; a++) {
        if (Rando_AreaPlace(a, 0) < 0)
            continue;
        fprintf(f, "\n");
        for (int i = 0, chest = 0, p; (p = Rando_AreaPlace(a, i)) >= 0; i++) {
            chest += p < CHESTS;
            log_place(f, a, chest, p);
        }
    }
    fclose(f);
}
