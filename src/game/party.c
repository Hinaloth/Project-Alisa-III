/*
 * party.c - setting up the party at the start of a generation
 * (disasm: loc_2DAE, InitCharStats, InitCharStatSingle, RemoveUniqueItems,
 * loc_2DE0).
 *
 * The five party slots are primary objects 1-5 ($FFFFC080 + $80 * n): the
 * same 128 bytes hold the character's map object and their stats.
 */
#include "game.h"
#include "rando.h"
#include "rom_addresses.h"

/* Character slot fields (ps3.constants.asm). */
#define CH_SPEED     0x24
#define CH_NAME      0x26   /* 6 bytes, the name starts at +$27 */
#define CH_MAX_HP    0x2E
#define CH_MAX_TP    0x30
#define CH_HP        0x32
#define CH_TP        0x34
#define CH_ATTACK    0x36
#define CH_DEFENSE   0x38
#define CH_ID        0x3E
#define CH_LUCK      0x52
#define CH_SKILL     0x53
#define CH_EXP_TABLE 0x54
#define CH_TECH_RATE 0x58

#define ITEM_MONITOR   0x070
#define ITEM_LAYA_BOW  0x3C0
#define ITEM_SAPPHIRE  0xA10
#define ITEM_AQUAPARTS 0xA90
#define ITEM_SUBPARTS  0xAA0
#define ITEM_LAYA_PNDT 0xAC0

typedef struct StatsInit {
    uint32_t stats;     /* a0: character slot */
    uint32_t sprites;   /* a3: CharSpritePtrs, 6 bytes per character */
    int      slot;      /* d7: slot * 2 */
} StatsInit;

/* InitCharStatSingle: one character from its initial data at `src`;
 * returns the address after it. */
static uint32_t init_char(StatsInit *s, uint32_t src)
{
    uint32_t a = s->stats;
    ram_w32(a + 0x00, 0);
    ram_w32(a + 0x04, ADDR_Obj_MapCharacter);
    ram_w16(a + 0x0C, 0);
    ram_w8 (a + 0x0E, 2);
    ram_w16(a + 0x18, 8);
    ram_w16(a + 0x22, 0);
    ram_w8 (a + 0x2D, 1);
    ram_w32(a + 0x3A, 0);
    ram_w8 (a + 0x0F, (uint8_t)s->slot);
    ram_w32(a + 0x10, bus_read32(s->sprites));
    ram_w16(a + 0x14, bus_read16(s->sprites + 4));
    s->sprites += 6;

    ram_w8(a + CH_ID, bus_read8(src++));
    uint16_t hp = bus_read8(src++);
    ram_w16(a + CH_MAX_HP, hp);
    ram_w16(a + CH_HP, hp);
    uint16_t tp = bus_read8(src++);
    ram_w16(a + CH_MAX_TP, tp);
    ram_w16(a + CH_TP, tp);
    ram_w16(a + CH_ATTACK, bus_read8(src++));
    ram_w16(a + CH_DEFENSE, bus_read8(src++));
    ram_w8(a + CH_SPEED, bus_read8(src++));
    ram_w32(a + CH_NAME, bus_read32(src));
    ram_w16(a + CH_NAME + 4, bus_read16(src + 4));
    src += 6;
    ram_w8(a + CH_LUCK, bus_read8(src++));
    ram_w8(a + CH_SKILL, bus_read8(src++));
    ram_w32(a + CH_EXP_TABLE, ADDR_ExpTableData + bus_read16(src));
    src += 2;
    ram_w32(a + CH_TECH_RATE, ADDR_TechPowerGrowthRate + bus_read16(src));
    src += 2;
    ram_w16(a + 0x5C, 0);
    ram_w16(a + 0x5E, 0);
    ram_w8(a + 0x71, 0);

    /* Starting items: a byte count, then the items, stored last first. Each
     * adds its attack, defence and speed bonuses. */
    uint32_t inv = RAM_CHAR_INVENTORY + (uint32_t)(s->slot << 4);
    uint16_t bytes = bus_read16(src);
    src += 2;
    const uint32_t end = src + bytes;
    if (Rando_OneParty()) {   /* the Randomizer: nobody brings anything along */
        src = end;
        bytes = 0;
    }
    for (uint32_t a = src; a < end; a += 2)   /* and before, key items have to be found */
        if (Rando_IsKeyItem(bus_read16(a) & 0xFF0))
            bytes = (uint16_t)(bytes - 2);
    ram_w16(inv, bytes);
    for (uint16_t n = bytes; src < end;) {
        uint16_t item = Rando_StartingItem(bus_read16(src));
        src += 2;
        if (Rando_IsKeyItem(item & 0xFF0))
            continue;
        ram_w16(inv + n, item);
        n = (uint16_t)(n - 2);
        uint32_t info = ADDR_InventoryData + (item & 0xFF0);
        uint8_t atk = bus_read8(info + 8), def = bus_read8(info + 9), spd = bus_read8(info + 10);
        ram_w16(a + 0x5C, (uint16_t)(ram_u16(a + 0x5C) + atk));
        ram_w16(a + CH_ATTACK, (uint16_t)(ram_u16(a + CH_ATTACK) + atk));
        ram_w16(a + 0x5E, (uint16_t)(ram_u16(a + 0x5E) + def));
        ram_w16(a + CH_DEFENSE, (uint16_t)(ram_u16(a + CH_DEFENSE) + def));
        ram_w8(a + CH_SPEED, (uint8_t)(ram_u8(a + CH_SPEED) + spd));
    }

    /* Techniques: 32 bytes. */
    uint32_t techs = RAM_CHAR_TECHS + (uint32_t)(s->slot << 4);
    for (int i = 0; i < 32; i += 4, src += 4)
        ram_w32(techs + (uint32_t)i, bus_read32(src));
    return src;
}

/* The port: one person as they start, into party slot `slot`: `who` is the
 * place they have in generation `gen`. */
static uint32_t person_data(int gen, int who)
{
    uint32_t src = ADDR_CharInitStatsDataOffset + (uint32_t)gen * 6 + (who < 3 ? 0u : (uint32_t)(who - 2) * 2);
    src += bus_read16(src);
    if (who == 1 || who == 2)
        src = ADDR_MieuInitStatsData;
    if (who == 2) {   /* Wren's follow Mieu's: past her items and techniques */
        src += 20;
        src += bus_read16(src - 2) + 32u;
    }
    return src;
}

uint8_t PersonClass(int gen, int who) { return bus_read8(person_data(gen, who)); }

void InitPerson(int gen, int who, int slot)
{
    StatsInit s = { RAM_CHAR_STATS + (uint32_t)slot * 0x80, ADDR_CharSpritePtrs + (uint32_t)slot * 6, slot * 2 };
    init_char(&s, person_data(gen, who));
}

static void next_slot(StatsInit *s)
{
    s->stats += 0x80;
    s->slot += 2;
}

/* The original (non bug-fixed) RemoveUniqueItems: removes at most one
 * unique item from Mieu and one from Wren when a generation ends. */
static bool is_unique_item(uint16_t id)
{
    id &= 0xFF0;
    return id == ITEM_LAYA_PNDT || id == ITEM_LAYA_BOW || id == ITEM_SUBPARTS ||
           id == ITEM_MONITOR || (id >= ITEM_SAPPHIRE && id < ITEM_AQUAPARTS);
}

static void remove_unique_items(void)
{
    uint32_t inv = RAM_CHAR_INVENTORY + 0x20;   /* Mieu, then Wren */
    for (int who = 0; who < 2; who++, inv += 0x20) {
        int count = ram_u16(inv) / 2;
        for (int i = 0; i < count; i++) {
            uint32_t p = inv + 2 + (uint32_t)i * 2;
            if (!is_unique_item(ram_u16(p)))
                continue;
            ram_w16(inv, (uint16_t)(ram_u16(inv) - 2));
            for (int j = i; j < count; j++)   /* shift the rest down (one extra word, as the original) */
                ram_w16(inv + 2 + (uint32_t)j * 2, ram_u16(inv + 4 + (uint32_t)j * 2));
            break;
        }
    }
}

void InitCharStats(void)
{
    int gen = ram_u16(RAM_GENERATION_INDEX);
    uint32_t offsets = ADDR_CharInitStatsDataOffset + (uint32_t)gen * 6;
    uint32_t mieu_wren = ADDR_MieuInitStatsData;
    StatsInit s = { RAM_CHAR_STATS, ADDR_CharSpritePtrs, 0 };

    /* Main character */
    init_char(&s, offsets + bus_read16(offsets));
    offsets += 2;
    next_slot(&s);

    /* Mieu and Wren: initialised in the first generation, kept after. */
    for (int i = 0; i < 2; i++) {
        if (gen == 0)
            mieu_wren = init_char(&s, mieu_wren);
        else
            s.sprites += 6;
        ram_w16(s.stats, 0);
        ram_w16(s.stats + CH_HP, ram_u16(s.stats + CH_MAX_HP));
        ram_w16(s.stats + CH_TP, ram_u16(s.stats + CH_MAX_TP));
        next_slot(&s);
    }

    /* The two other companions of this generation */
    for (int i = 0; i < 2; i++) {
        init_char(&s, offsets + bus_read16(offsets));
        offsets += 2;
        next_slot(&s);
    }
    if (!Rando_Eras())
        remove_unique_items();
}

/* loc_2DAE */
void InitParty(void)
{
    ram_w16(RAM_OBJ_GAME_EVENT + 0x10, 0);
    InitCharStats();
    for (int i = 0; i < 5; i++) {
        ram_w16(RAM_CHAR_STATS_OFFSETS + (uint32_t)i * 2, (uint16_t)(0x80 * (i + 1)));
        ram_w16(RAM_CHAR_STATS_INDEXES + (uint32_t)i * 2, (uint16_t)(2 * i));
    }
}

/* loc_2DE0: the map control object and the active party members. */
void InitMapObjects(void)
{
    uint32_t a = RAM_MAP_CONTROLS;
    ram_w8(a, 0xC0);
    ram_w16(a + 2, 0);
    ram_w32(a + 4, ADDR_Obj_MapControls);
    ram_w32(a + 0x0C, 0);
    int members = ram_u16(RAM_PARTY_MEMBERS_NUM);
    for (int i = 0; i <= members; i++) {
        a += 0x80;
        ram_w8(a, 0xC0);
        ram_w16(a + 2, 0);
        ram_w16(a + 0x0C, 0);
        ram_w16(a + 0x22, 0);
        ram_w8(a + 0x0E, 0xFF);
    }
    ram_w16(RAM_MOVE_COUNTER, 1);
}
