/*
 * battle_tech.c - what techniques and items do in battle (disasm:
 * loc_10CE2, loc_10D20 and the effect routines up to loc_11176,
 * Character_GetTechPower, Character_CalcTechDamage, Character_CalcTechRate,
 * Enemy_CalcTechDamage).
 *
 * Every effect works on one target at a time: battle.c calls it once for
 * each fighter in the target list. `actor` is the fighter using the
 * technique (its TP pays for it), `target` the one it works on. A
 * technique the actor no longer has the TP for does nothing.
 *
 * An item works as the technique named in its data (+$B), at the strength
 * given there (+$C) instead of the user's own, and costs no TP.
 *
 * Results go to the window variables: $74 the damage (or healing) to show,
 * $9A set once the "uses" message has been shown (attack techniques only
 * pay for the first target), $9B set when the technique failed.
 */
#include "game.h"
#include "rom_addresses.h"
#include "window.h"

#define B_RIMIT        WV(0x6A)
#define B_DAMAGE       WV(0x74)
#define B_TECH_SHOWN   WV(0x9A)
#define B_TECH_FAILED  WV(0x9B)

#define ITEM_TP_REFUND 0x0111E0u   /* TP an item puts back, by technique / 8 */

/* Character stats fields. */
#define CH_STATUS      0x01   /* bit 7 dead, bit 6 poisoned */
#define CH_MAX_HP      0x2E
#define CH_HP          0x32
#define CH_TP          0x34
#define CH_ATTACK_MOD  0x6C
#define CH_DEFENSE_MOD 0x6E
#define CH_SPEED_MOD   0x70

/* Enemy object fields. */
#define EN_STATUS      0x01   /* bit 0 asleep, bit 1 techniques sealed, bit 6 poisoned */
#define EN_HP          0x32
#define EN_DATA        0x3C
#define ED_MAX_HP      0x0A
#define ED_RESIST      0x1C   /* bit per technique kind */

static uint8_t rng8(void) { return (uint8_t)UpdateRNGSeed(); }

/* The actor pays `cost` TP; false (and nothing happens) if it can't. */
static bool pay(uint32_t actor, uint16_t cost)
{
    uint16_t tp = ram_u16(actor + CH_TP);
    if (tp < cost)
        return false;
    ram_w16(actor + CH_TP, (uint16_t)(tp - cost));
    return true;
}

/* Attack techniques pay only once for all their targets. */
static bool pay_once(uint32_t actor, uint16_t cost)
{
    return ram_u8(B_TECH_SHOWN) || pay(actor, cost);
}

/* Character_GetTechPower: the member's level in technique `tech` plus its
 * bonus, minus 1 (char_techs: 8 bytes a technique pair, $20 a member). */
static uint32_t tech_entry(uint32_t actor, uint16_t tech)
{
    return RAM_CHAR_TECHS + tech + (uint32_t)((uint16_t)(actor - RAM_CHAR_STATS) >> 2);
}

static uint16_t tech_power(uint32_t actor, uint16_t tech)
{
    uint32_t e = tech_entry(actor, tech);
    return (uint16_t)(uint8_t)(ram_u8(e) + ram_u8(e + 1)) - 1;
}

/* Character_CalcTechRate: does a technique with base chance `base` work? */
static bool tech_works(uint8_t base, uint16_t power)
{
    unsigned rate = base;
    for (int i = 0; i < 3; i++)
        rate += (uint8_t)power;
    if (rate > 0xFF)
        rate = 0xFF;
    return (uint8_t)rate >= rng8();
}

/* Character_CalcTechDamage: power plus up to half again; a quarter (at
 * least 1) if the enemy resists technique kind `kind`. */
static void tech_damage(uint32_t target, uint16_t power, int kind)
{
    uint16_t d = (uint16_t)(power + (((uint32_t)power * (rng8() & 0x7F)) >> 8));
    if (bus_read16(ram_u32(target + EN_DATA) + ED_RESIST) & (1u << kind)) {
        d >>= 2;
        if (!d)
            d = 1;
    }
    ram_w16(B_DAMAGE, d);
}

/* Enemy_CalcTechDamage */
static void enemy_tech_damage(uint16_t power)
{
    ram_w16(B_DAMAGE, (uint16_t)(power + (((uint32_t)power * (rng8() & 0x7F)) >> 8)));
}

static void heal(uint32_t c, uint16_t amount)
{
    if (ram_btst(c + CH_STATUS, 7) || ram_btst(c + CH_STATUS, 6))
        return;   /* the dead and the poisoned can't be healed */
    uint32_t hp = (uint32_t)ram_u16(c + CH_HP) + amount;
    if (hp >= ram_u16(c + CH_MAX_HP))
        hp = ram_u16(c + CH_MAX_HP);
    ram_w16(c + CH_HP, (uint16_t)hp);
}

static void fail(void) { ram_w8(B_TECH_FAILED, 0xFF); }

/* Status techniques on an enemy: `resist` its resistance bit. */
static bool status_lands(uint32_t actor, uint32_t target, uint16_t tech, int resist)
{
    if (!(bus_read16(ram_u32(target + EN_DATA) + ED_RESIST) & (1u << resist))
        && tech_works(0x7F, tech_power(actor, tech)))
        return true;
    fail();
    return false;
}

static uint8_t add_capped8(uint8_t a, uint16_t b)
{
    unsigned v = a + (uint8_t)b;
    return v > 0xFF ? 0xFF : (uint8_t)v;
}

/* loc_10D20. `tech` is the technique id (even), `enemy_power` the power of
 * an enemy's technique (d1 in the original). */
void BattleTechEffect(uint32_t actor, uint32_t target, uint16_t tech, uint16_t enemy_power)
{
    uint16_t p;
    switch (tech) {
    case 0x00:   /* Foi (loc_10D84): every target pays */
        if (!pay(actor, 2))
            return;
        p = tech_power(actor, 0x00);
        tech_damage(target, (uint16_t)(p * 5), 0);
        return;
    case 0x02:   /* Zan */
        if (!pay_once(actor, 2))
            return;
        p = tech_power(actor, 0x02);
        tech_damage(target, (uint16_t)(p * 3), 1);
        return;
    case 0x04:   /* Gra */
        if (!pay_once(actor, 2))
            return;
        p = tech_power(actor, 0x04);
        tech_damage(target, (uint16_t)(p * 2), 2);
        return;
    case 0x06:   /* Tsu */
        if (!pay_once(actor, 2))
            return;
        p = tech_power(actor, 0x06);
        tech_damage(target, (uint16_t)(p * 3), 3);
        return;
    case 0x08:   /* Res (loc_10EE8): one member */
        if (!pay(actor, 5))
            return;
        p = tech_power(actor, 0x08);
        heal(target, (uint16_t)(p * 5));
        return;
    case 0x0A:   /* Gires (loc_10E84): in battle each target in turn; on the map the party */
        if (!ram_btst(RAM_PRIMARY_OBJ_TABLE, 1) || !ram_u8(B_TECH_SHOWN))
            if (!pay(actor, 5))
                return;
        p = (uint16_t)(tech_power(actor, 0x0A) * 2);
        if (ram_btst(RAM_PRIMARY_OBJ_TABLE, 1)) {
            heal(target, p);
        } else {
            for (unsigned i = 0; i <= ram_u16(RAM_PARTY_MEMBERS_NUM); i++)
                heal(RAM_CHAR_STATS + i * 0x80, p);
        }
        return;
    case 0x0C: {   /* Rever (loc_10E3E): bring a member back */
        if (!pay(actor, 5))
            return;
        p = tech_power(actor, 0x0C);
        unsigned rate = 0x4D + 3u * (uint8_t)p;
        if (rate > 0xFF || (uint8_t)rate >= rng8()) {
            if (ram_btst(target + CH_STATUS, 7)) {
                ram_bclr(target + CH_STATUS, 7);
                ram_w16(target + CH_HP, ram_u16(target + CH_MAX_HP));
                return;
            }
        }
        fail();
        return;
    }
    case 0x0E:   /* Anti (loc_10F36): cure poison */
        if (!pay(actor, 5))
            return;
        if (tech_works(0x7F, tech_power(actor, 0x0E)))
            ram_bclr(target + CH_STATUS, 6);
        else
            fail();
        return;
    case 0x10:   /* Ner: faster */
        if (!pay(actor, 1))
            return;
        ram_w8(target + CH_SPEED_MOD, add_capped8(ram_u8(target + CH_SPEED_MOD), tech_power(actor, 0x10)));
        return;
    case 0x12: {   /* Rimit: easier to escape */
        if (!pay(actor, 1))
            return;
        p = tech_power(actor, 0x12);
        unsigned v = (uint8_t)p * 2u;
        unsigned total = v > 0xFF ? 0x100 : v + (uint8_t)p;
        if (total > 0xFF || ram_u8(B_RIMIT) + total > 0xFF)
            ram_w8(B_RIMIT, 0xFF);
        else
            ram_w8(B_RIMIT, (uint8_t)(ram_u8(B_RIMIT) + total));
        return;
    }
    case 0x14:   /* Shiza: seals an enemy's techniques for 0-3 turns */
        if (!pay(actor, 1))
            return;
        if (status_lands(actor, target, 0x14, 0xA)) {
            ram_bset(target + EN_STATUS, 1);
            ram_w8(target + 0x0E, (uint8_t)(rng8() & 3));
        }
        return;
    case 0x16:   /* Deban: puts an enemy to sleep for 0-3 turns */
        if (!pay(actor, 1))
            return;
        if (status_lands(actor, target, 0x16, 0xB)) {
            ram_bset(target + EN_STATUS, 0);
            ram_w8(target + 0x0F, (uint8_t)(rng8() & 3));
        }
        return;
    case 0x18: {   /* Fanbi: stronger attacks */
        if (!pay(actor, 1))
            return;
        uint32_t v = (uint32_t)ram_u16(target + CH_ATTACK_MOD) + tech_power(actor, 0x18);
        ram_w16(target + CH_ATTACK_MOD, v > 0xFFFF ? 255 : (uint16_t)v);
        return;
    }
    case 0x1A:   /* Forsa: destroys an android */
        if (!pay(actor, 1))
            return;
        if (!(bus_read16(ram_u32(target + EN_DATA) + ED_RESIST) & (1u << 0xD))
            && tech_works(0x7F, tech_power(actor, 0x1A))) {
            ram_w16(B_DAMAGE, 5000);
        } else {
            fail();
            ram_w16(B_DAMAGE, 0);
        }
        return;
    case 0x1C:   /* Nasak: the user gives their life to heal a member fully */
        if (!ram_u8(B_TECH_SHOWN)) {
            if (!pay(actor, 1))
                return;
            if (!tech_works(0x7F, tech_power(actor, 0x1C))) {
                fail();
                return;
            }
        }
        if (ram_u8(B_TECH_FAILED))
            return;
        if (target == actor) {
            ram_w16(actor + CH_HP, 0);
            ram_bset(actor + CH_STATUS, 7);
        } else if (!ram_btst(target - 0x3680, 7)) {
            /* The original tests a byte $3680 bytes before the member
             * (not their status byte); kept as it is. */
            ram_w16(target + CH_HP, ram_u16(target + CH_MAX_HP));
        }
        return;
    case 0x1E: {   /* Shu: better defence */
        if (!pay(actor, 1))
            return;
        uint32_t v = (uint32_t)ram_u16(target + CH_DEFENSE_MOD) + tech_power(actor, 0x1E);
        ram_w16(target + CH_DEFENSE_MOD, v > 0xFFFF ? 255 : (uint16_t)v);
        return;
    }
    case 0x20: case 0x22:   /* Megido, Grantz: enemies only */
        return;
    /* Enemy techniques. */
    case 0x24: enemy_tech_damage((uint16_t)(enemy_power * 5)); return;   /* Foi */
    case 0x26: enemy_tech_damage((uint16_t)(enemy_power * 3)); return;   /* Zan */
    case 0x28: enemy_tech_damage((uint16_t)(enemy_power * 2)); return;   /* Gra */
    case 0x2A: enemy_tech_damage((uint16_t)(enemy_power * 3)); return;   /* Tsu */
    case 0x2C: {   /* Gires: the enemy heals itself */
        uint16_t max = bus_read16(ram_u32(target + EN_DATA) + ED_MAX_HP);
        uint16_t old = ram_u16(target + EN_HP);
        uint32_t hp = (uint32_t)old + (uint16_t)(enemy_power * 2);
        if (hp >= max)
            hp = max;
        ram_w16(target + EN_HP, (uint16_t)hp);
        ram_w16(B_DAMAGE, (uint16_t)(hp - old));
        return;
    }
    case 0x2E:   /* poison */
        ram_bset(target + CH_STATUS, 6);
        return;
    default:
        return;
    }
}

/* loc_10CE2: the item in inventory slot `slot` (byte offset) of `actor`. */
void BattleItemEffect(uint32_t actor, uint32_t target, uint16_t slot)
{
    uint32_t inv = RAM_CHAR_INVENTORY + 2 + slot + (uint32_t)((uint16_t)(actor - RAM_CHAR_STATS) >> 2);
    uint32_t item = ADDR_InventoryData + (ram_u16(inv) & 0xFF0);
    uint16_t tech = bus_read8(item + 0xB);
    uint8_t power = bus_read8(item + 0xC);
    /* The item's strength stands in for the user's level in the technique
     * and its TP cost is put back; both are restored afterwards. */
    uint32_t e = tech_entry(actor, tech);
    uint16_t saved_entry = ram_u16(e), saved_tp = ram_u16(actor + CH_TP);
    ram_w16(actor + CH_TP, (uint16_t)(saved_tp + bus_read8(ITEM_TP_REFUND + (tech >> 3))));
    ram_w8(e, power);
    ram_w8(e + 1, 1);
    BattleTechEffect(actor, target, tech, 0);
    ram_w16(e, saved_entry);
    ram_w16(actor + CH_TP, saved_tp);
}
