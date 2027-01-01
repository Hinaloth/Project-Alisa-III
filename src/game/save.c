/*
 * save.c - the save slots in cartridge SRAM (disasm: loc_14984 ... loc_14A4A).
 *
 * SRAM is byte-wide on odd addresses from $200001. Each slot is $1000
 * addresses ($800 bytes): slots 0 and 1 are the game's two saved games, 2
 * and 3 their backups. The port has seven files: files 3 to 7 follow, each
 * slot with its backup next to it (slots 4-13), and the auto-save (14, 15), so the first two stay where
 * the game and other emulators look for them. Slot layout (byte offsets,
 * every byte at +2 in the bus):
 *   $01        0 when the slot is in use
 *   $02-$0F    "PHANTASY STAR3"
 *   $10-$13    checksum of bytes $14-$7FE (low word: sum, high word: xor)
 *   $14...     saved RAM, see k_save_map
 */
#include "game.h"
#include "rom_addresses.h"
#include "rando.h"
#include "roster.h"
#include "sram.h"

#include <string.h>

#define SRAM_SLOT(n) (0x200001u + (uint32_t)(n) * 0x1000u)

static int file_index(int file) { return file < 0 || file > SAVE_AUTO ? 0 : file; }
static int main_slot(int file)   { return sram_main_slot(file_index(file)); }
static int backup_slot(int file) { return sram_backup_slot(file_index(file)); }

uint32_t SaveFileAddress(int file) { return SRAM_SLOT(main_slot(file)); }

static const char k_signature[] = "PHANTASY STAR3";

bool SaveSlotHeaderValid(int file)
{
    uint32_t a = SaveFileAddress(file);
    if (bus_read8(a + 2) != 0)
        return false;
    for (int i = 0; i < 14; i++)
        if (bus_read8(a + 4 + (uint32_t)i * 2) != (uint8_t)k_signature[i])
            return false;
    return true;
}

/* loc_14A1E */
static uint32_t slot_checksum(uint32_t a)
{
    uint16_t sum = 0, x = 0;
    uint32_t p = a + 0x28;
    for (int i = 0; i <= 0x7EA; i++, p += 2) {
        uint8_t b = bus_read8(p);
        sum = (uint16_t)(sum + b);
        x ^= b;
    }
    return ((uint32_t)x << 16) | sum;
}

static bool eras_intact(int file);

bool SaveSlotChecksumValid(int file)
{
    uint32_t a = SaveFileAddress(file);
    if (bus_read8(a + 2) != 0)
        return false;
    uint32_t sum = slot_checksum(a);
    for (int i = 0; i < 4; i++) {   /* stored lowest byte first */
        if (bus_read8(a + 0x20 + (uint32_t)i * 2) != (uint8_t)sum)
            return false;
        sum = (sum >> 8) | (sum << 24);
    }
    return !Rando_Active() || eras_intact(file);
}

/* What each slot of the Randomizer's file has past the game's own part: the
 * eras not being played, as images. */
static uint8_t *slot_eras(int slot) { return sram_eras(slot); }

static uint8_t *slot_roster(int slot) { return sram_roster(slot); }

static uint32_t eras_hash(int slot)
{
    const uint8_t *p = slot_eras(slot);
    uint32_t h = 2166136261u;
    for (uint32_t i = 0; i < ERAS * SAVE_IMAGE; i++)
        h = (h ^ p[i]) * 16777619u;
    p = slot_roster(slot);
    if (!Roster_Missing(p))   /* games of earlier builds have none */
        for (uint32_t i = 0; i < ROSTER_BYTES; i++)
            h = (h ^ p[i]) * 16777619u;
    return h;
}

static void copy_slot(int from, int to)
{
    if (Rando_Active()) {
        memcpy(slot_eras(to), slot_eras(from), ERAS * SAVE_IMAGE);
        memcpy(slot_roster(to), slot_roster(from), ROSTER_BYTES);
        sram_extra_changed(to);
    }
    uint32_t s = SRAM_SLOT(from), d = SRAM_SLOT(to);
    for (int i = 0; i < 0x800; i++, s += 2, d += 2)
        bus_write8(d, bus_read8(s));
}

void SaveSlotRestoreBackup(int file) { copy_slot(backup_slot(file), main_slot(file)); }

void SaveSlotInvalidate(int file)
{
    bus_write8(SaveFileAddress(file) + 4, 0);
}

void SaveSlotSetAside(int file) { sram_set_aside(file_index(file)); }

void SaveReadBytes(uint32_t sram, uint32_t ram, int count)
{
    for (int i = 0; i <= count; i++, sram += 2)
        ram_w8(ram + (uint32_t)i, bus_read8(sram));
}

/* loc_14A4A: { RAM address, offset in the slot, byte count - 1 }. */
static const struct { uint16_t ram, offset, count; } k_save_map[] = {
    { 0xD01E, 0x0038, 0x0001 },   /* generation */
    { 0xD02A, 0x003C, 0x0001 },
    { 0xD026, 0x0040, 0x0001 },   /* party size */
    { 0xD11F, 0x0044, 0x0000 },
    { 0xC000, 0x0600, 0x02FF },   /* primary objects (party on the map) */
    { 0xD380, 0x0C00, 0x003F },   /* game event object */
    { 0xDE80, 0x0C80, 0x009F },   /* inventories */
    { 0xDF20, 0x0DC0, 0x009F },   /* techniques */
    { 0xD280, 0x0F00, 0x007F },   /* window variables */
    { 0xD04A, 0x0046, 0x0005 },
    { 0xD200, 0x0500, 0x007F },   /* camera */
    { 0xD050, 0x0052, 0x0013 },   /* character stats offsets/indexes */
    { 0xBF00, 0x0300, 0x00FF },   /* event flags */
    { 0xC0AD, 0x007A, 0x0000 },
    { 0xC0A7, 0x0028, 0x0007 },
    { 0xD11C, 0x007C, 0x0000 },   /* message speed */
    { 0xBCA0, 0x0240, 0x005F },   /* treasure chests */
};

/* The same as an image in memory, a byte for each two bus addresses. */
void SaveCapture(uint8_t *image)
{
    for (unsigned i = 0; i < sizeof(k_save_map) / sizeof(k_save_map[0]); i++)
        for (uint32_t n = 0; n <= k_save_map[i].count; n++)
            image[k_save_map[i].offset / 2u + n] = ram_u8((0xFFFF0000u | k_save_map[i].ram) + n);
}

void SaveRestore(const uint8_t *image)
{
    for (unsigned i = 0; i < sizeof(k_save_map) / sizeof(k_save_map[0]); i++)
        for (uint32_t n = 0; n <= k_save_map[i].count; n++)
            ram_w8((0xFFFF0000u | k_save_map[i].ram) + n, image[k_save_map[i].offset / 2u + n]);
}

/* The Randomizer's seed, in bytes the game leaves unused (nothing in
 * k_save_map lies between $7E and $23F) but its checksum covers: "RND", the
 * rules with the options in the high half, then the seed, highest byte first. With eras, their state and a
 * hash of the images follow. */
#define RANDO_OFFSET  0x0080
#define RANDO_BYTES   (8 + RANDO_STATE_BYTES + 4)

static void put32(uint8_t *p, uint32_t v)
{
    for (int i = 0; i < 4; i++)
        p[i] = (uint8_t)(v >> (24 - 8 * i));
}
static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static void read_rando(uint32_t a, uint8_t b[RANDO_BYTES])
{
    for (uint32_t i = 0; i < RANDO_BYTES; i++)
        b[i] = bus_read8(a + RANDO_OFFSET + i * 2);
}

static bool eras_intact(int file)
{
    uint8_t b[RANDO_BYTES];
    read_rando(SaveFileAddress(file), b);
    if ((b[3] & 0xF) > RANDO_RULES)   /* from a newer build */
        return false;
    return b[3] < 2 || get32(b + 8 + RANDO_STATE_BYTES) == eras_hash(main_slot(file));
}

static void save_rando(int file)
{
    uint8_t b[RANDO_BYTES] = { 'R', 'N', 'D', (uint8_t)(Rando_Options() << 4 | Rando_Rules()) };
    put32(b + 4, Rando_Seed());
    if (Rando_Eras()) {
        memcpy(slot_eras(main_slot(file)), Rando_EraImages(), ERAS * SAVE_IMAGE);
        memcpy(slot_roster(main_slot(file)), Roster_Data(), ROSTER_BYTES);
        sram_extra_changed(main_slot(file));
        Rando_StoreState(b + 8);
        put32(b + 8 + RANDO_STATE_BYTES, eras_hash(main_slot(file)));
    }
    for (uint32_t i = 0; i < RANDO_BYTES; i++)
        bus_write8(SaveFileAddress(file) + RANDO_OFFSET + i * 2, b[i]);
}

static void load_rando(int file)
{
    uint8_t b[RANDO_BYTES];
    read_rando(SaveFileAddress(file), b);
    int rules = b[3] & 0xF, options = b[3] >> 4;
    if (rules >= 10 && b[8 + 2] & 0x80)   /* the fifth option: Rando_StoreState */
        options |= RANDO_XP_BUNDLES;
    Rando_SetGame(get32(b + 4), rules, options);
    if (Rando_Eras()) {
        memcpy(Rando_EraImages(), slot_eras(main_slot(file)), ERAS * SAVE_IMAGE);
        Rando_LoadState(b + 8);
        memcpy(Roster_Data(), slot_roster(main_slot(file)), ROSTER_BYTES);
        if (Roster_Missing(Roster_Data()))
            Roster_Import();
    }
}

/* loc_1488C: saves the game in slot 0 or 1 and copies it to its backup. */
void SaveSlotSave(int file)
{
    VDPDisableVInterrupt();
    uint32_t a = SaveFileAddress(file), backup = SRAM_SLOT(backup_slot(file));
    if (!SaveSlotHeaderValid(file))   /* loc_14972: start from a blank slot */
        for (int i = 0; i < 0x800; i++)
            bus_write8(a + (uint32_t)i * 2, 0);
    bus_write8(a + 2, 0xFF);   /* being written */
    bus_write8(backup + 2, 0xFF);
    for (unsigned i = 0; i < sizeof(k_save_map) / sizeof(k_save_map[0]); i++) {
        uint32_t d = a + k_save_map[i].offset, r = 0xFFFF0000u | k_save_map[i].ram;
        for (int n = 0; n <= k_save_map[i].count; n++, d += 2)
            bus_write8(d, ram_u8(r + (uint32_t)n));
    }
    if (Rando_Active())
        save_rando(file);
    uint32_t sum = slot_checksum(a);
    for (int i = 0; i < 4; i++) {   /* lowest byte first */
        bus_write8(a + 0x20 + (uint32_t)i * 2, (uint8_t)sum);
        sum = (sum >> 8) | (sum << 24);
    }
    for (int i = 0; i < 14; i++)
        bus_write8(a + 4 + (uint32_t)i * 2, (uint8_t)k_signature[i]);
    copy_slot(main_slot(file), backup_slot(file));
    bus_write8(a + 2, 0);
    bus_write8(backup + 2, 0);
    VDPEnableVInterrupt();
}

int SaveSlotLoad(int file)
{
    VDPDisableVInterrupt();
    if (!SaveSlotHeaderValid(file))
        return 4;
    if (!SaveSlotChecksumValid(file))
        return 8;

    uint32_t a = SaveFileAddress(file);
    for (unsigned i = 0; i < sizeof(k_save_map) / sizeof(k_save_map[0]); i++)
        SaveReadBytes(a + k_save_map[i].offset, 0xFFFF0000u | k_save_map[i].ram,
                      k_save_map[i].count);
    if (Rando_Active())
        load_rando(file);

    SaveLoadedParty();
    VDPEnableVInterrupt();
    return 0;
}

/* The map control object and the five party members following it. */
void SaveLoadedParty(void)
{
    uint32_t obj = RAM_PRIMARY_OBJ_TABLE;
    ram_w32(obj + 4, ADDR_Obj_MapControls);
    uint16_t x = ram_u16(obj + 8), y = ram_u16(obj + 10);
    for (int i = 0; i < 5; i++) {
        obj += 0x80;
        ram_w32(obj + 4, ADDR_Obj_MapCharacter);
        ram_w16(obj + 8, x);
        ram_w16(obj + 10, y);
    }
    /* loc_3146: no steps queued for the followers, nobody walking. */
    for (uint32_t i = 0; i < 16; i += 4)
        ram_w32(0xFFFFD03Au + i, 0);
    ram_bclr(RAM_GLOBAL_STATUS_FLAGS, 5);
}
