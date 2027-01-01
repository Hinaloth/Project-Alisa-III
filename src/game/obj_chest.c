/*
 * obj_chest.c - treasure chests (disasm: Obj_EventTreasureChest $17F1E,
 * Obj_TreasureChest $17F3E, TreasureChest_AddToInventory).
 *
 * A chest's subtype is its index in TreasureChestData ({x, y, contents},
 * 6 bytes each) and in treasure_chest_flags, which records the opened
 * ones. Contents with bit 15 set are money. Pressing A in front of a
 * closed chest gives its contents to the first party member with room
 * (15 items each) and sets the script line that announces it; the map
 * controls then show that line.
 */
#include <stdio.h>

#include "game.h"
#include "window.h"
#include "rando.h"
#include "roster.h"
#include "ui/f1menu.h"
#include "rom_addresses.h"

#define CHEST_ITEM      0x30   /* word */
#define CHEST_ID        0x32   /* byte */
#define RAM_TREASURE_CHEST_FLAGS 0xFFFFBCA0u
#define RAM_CHAR_INVENTORY       0xFFFFDE80u   /* $20 bytes per member */
#define RAM_MONEY_OWNED          0xFFFFC040u
#define CHAR_NAME_IN_SLOT        0xFFFFC0A7u   /* name inside each $80 party slot */
#define CHEST_MIUN_CLAW          0x58
#define SFX_CHEST                0xB7

/* Only shown once an event has opened the chest before it (subtype - 1). */
void Obj_EventTreasureChest(uint32_t obj)
{
    if (!ram_u8(RAM_TREASURE_CHEST_FLAGS + ram_u8(obj + OBJ_SUBTYPE))) {
        ram_w16(obj, 0);
        return;
    }
    ram_w8(obj + OBJ_SUBTYPE, (uint8_t)(ram_u8(obj + OBJ_SUBTYPE) + 1));
    ram_w32(obj + OBJ_UPDATE_ADDR, ADDR_Obj_TreasureChest);
    Obj_TreasureChest(obj);
}

/* The first party member with room for one more item, or -1. Their name
 * goes in the message buffer. */
int FindInventoryRoom(void)
{
    uint32_t inv = RAM_CHAR_INVENTORY;
    for (int member = 0; member <= ram_u16(RAM_PARTY_MEMBERS_NUM); member++, inv += 0x20)
        if (ram_u16(inv) < 0x1E) {
            ram_w32(RAM_CHAR_NAME_SAVED, CHAR_NAME_IN_SLOT + (uint32_t)member * 0x80);
            return member;
        }
    return -1;
}

/* Adds `item` to that member's bag and puts its name in the message buffer. */
void AddItemTo(int member, uint16_t item)
{
    uint32_t inv = RAM_CHAR_INVENTORY + (uint32_t)member * 0x20;
    uint16_t used = (uint16_t)(ram_u16(inv) + 2);
    ram_w16(inv, used);
    ram_w16(inv + used, item);
    ram_w32(RAM_MISC_NAME_SAVED_1, ADDR_InventoryNameData + bus_read16(ADDR_InventoryData + item + 2u));
}

/* The port's Randomizer: one more of the five legendary weapons. It counts
 * as found just after this. */
static void weapon_note(uint16_t item)
{
    if (!Rando_IsWeapon(item))
        return;
    char note[36];
    int n = Rando_WeaponsFound() + 1;
    if (n < RANDO_WEAPONS)
        snprintf(note, sizeof note, "Legendary weapons: %d of %d", n, RANDO_WEAPONS);
    else
        snprintf(note, sizeof note, "All five weapons! Go to Sage Isle");
    f1menu_notice(note);
}

/* Gives what was found and sets the line that says so. Returns false when
 * nobody has room (the "can't carry" line is set). */
bool TakeFoundItem(uint16_t found)
{
    if (Rando_TakeKey(found)) {   /* the port's Randomizer: no room needed */
        ram_w32(RAM_CHAR_NAME_SAVED, CHAR_NAME_IN_SLOT);
        ram_w16(RAM_SCRIPT_OFFSET, ADDR_ScriptChestFound - ADDR_GameScript);
        return true;
    }
    int member = FindInventoryRoom();
    if (member < 0 && Rando_Eras()) {   /* full bags: into the bank (Meseta needs no room) */
        ram_w32(RAM_CHAR_NAME_SAVED, CHAR_NAME_IN_SLOT);
        if (found & 0x8000) {
            member = 0;
        } else if (Bank_Put(found)) {
            ram_w32(RAM_MISC_NAME_SAVED_1, ADDR_InventoryNameData + bus_read16(ADDR_InventoryData + found + 2u));
            ram_w16(RAM_SCRIPT_OFFSET, ADDR_ScriptChestFound - ADDR_GameScript);
            f1menu_notice("Bags full: sent to the bank");
            weapon_note(found);
            return true;
        }
    }
    if (member < 0) {
        ram_w16(RAM_SCRIPT_OFFSET, ADDR_ScriptChestFull - ADDR_GameScript);
        return false;
    }
    if (found & 0x8000) {   /* money */
        uint32_t meseta = found & 0x7FFF;
        ram_w32(RAM_MONEY_OWNED, ram_u32(RAM_MONEY_OWNED) + meseta);
        ram_w32(RAM_MISC_NAME_SAVED_2, meseta);
        ram_w16(RAM_SCRIPT_OFFSET, ADDR_ScriptChestMoney - ADDR_GameScript);
        return true;
    }
    AddItemTo(member, found);
    ram_w16(RAM_SCRIPT_OFFSET, ADDR_ScriptChestFound - ADDR_GameScript);
    weapon_note(found);
    return true;
}

static bool add_to_inventory(uint32_t obj)
{
    ram_bclr(RAM_GLOBAL_STATUS_FLAGS_3, 5);
    return TakeFoundItem(ram_u16(obj + CHEST_ITEM));
}

static void chest_draw(uint32_t obj)
{
    Obj_SpritePosOnScreenTest(obj);
    Obj_SetCollisionData(obj);
    Obj_LoadSprite(obj);
}

void Obj_TreasureChest(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00: { /* TreasureChest_Init */
        ram_w16(obj + OBJ_SPRITE_TYPE, 4);
        ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        ram_w16(obj + OBJ_MAPPING_FRAME, 0);
        ram_w16(obj + OBJ_ART_TILE, 0x4000);
        ram_w16(obj + OBJ_SCRIPT_OFFS, ADDR_ScriptChestFound - ADDR_GameScript);
        uint8_t id = ram_u8(obj + OBJ_SUBTYPE);
        ram_w32(obj + OBJ_MAPPINGS, id == CHEST_MIUN_CLAW ? ADDR_SprMap_ChestMiunClaw : ADDR_SprMap_Chest);
        ram_w8(obj + OBJ_SUBTYPE, 0);
        ram_w8(obj + CHEST_ID, id);
        uint32_t data = ADDR_TreasureChestData + id * 6u;
        ram_w16(obj + OBJ_X_POS, bus_read16(data));
        ram_w16(obj + OBJ_Y_POS, bus_read16(data + 2));
        ram_w16(obj + CHEST_ITEM, Rando_ChestContents(id, bus_read16(data + 4)));
        ram_w16(obj + OBJ_ROUTINE, 4);
        if (ram_u8(RAM_TREASURE_CHEST_FLAGS + id)) {   /* already open */
            ram_w16(obj + OBJ_MAPPING_FRAME, 2);
            ram_w16(obj + OBJ_ROUTINE, 8);
        }
        chest_draw(obj);
        return;
    }
    case 0x04:   /* TreasureChest_Main */
        if (ram_btst(obj, 5)) {
            Obj_SpritePosOnScreenTest(obj);
            return;
        }
        if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, 5) && Obj_IsFacedByPlayer(obj) && add_to_inventory(obj)) {
            ram_w8(RAM_TREASURE_CHEST_FLAGS + ram_u8(obj + CHEST_ID), 0xFF);
            Rando_ChestOpened(ram_u8(obj + CHEST_ID));   /* the port */
            ram_w16(obj + OBJ_MAPPING_FRAME, (uint16_t)(ram_u16(obj + OBJ_MAPPING_FRAME) + 2));
            ram_w16(obj + OBJ_ROUTINE, 8);
            UpdateSFX2(SFX_CHEST);
        }
        chest_draw(obj);
        return;
    default:     /* TreasureChest_Done */
        chest_draw(obj);
        return;
    }
}
