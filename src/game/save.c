/*
 * save.c - the save slots in cartridge SRAM (disasm: loc_14984 ... loc_14A4A).
 *
 * SRAM is byte-wide on odd addresses from $200001. Each slot is $1000
 * addresses ($800 bytes): slots 0 and 1 are the game's two saved games, 2
 * and 3 their backups. The port has seven files: files 3 to 7 follow, each
 * slot with its backup next to it (slots 4-13), so the first two stay where
 * the game and other emulators look for them. Slot layout (byte offsets,
 * every byte at +2 in the bus):
 *   $01        0 when the slot is in use
 *   $02-$0F    "PHANTASY STAR3"
 *   $10-$13    checksum of bytes $14-$7FE (low word: sum, high word: xor)
 *   $14...     saved RAM, see k_save_map
 */
#include "game.h"
#include "rom_addresses.h"

#define SRAM_SLOT(n) (0x200001u + (uint32_t)(n) * 0x1000u)

static int file_index(int file) { return file < 0 || file >= SAVE_FILES ? 0 : file; }
static int main_slot(int file)   { file = file_index(file); return file < 2 ? file : file * 2; }
static int backup_slot(int file) { file = file_index(file); return file < 2 ? file + 2 : file * 2 + 1; }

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
    return true;
}

static void copy_slot(int from, int to)
{
    uint32_t s = SRAM_SLOT(from), d = SRAM_SLOT(to);
    for (int i = 0; i < 0x800; i++, s += 2, d += 2)
        bus_write8(d, bus_read8(s));
}

void SaveSlotRestoreBackup(int file) { copy_slot(backup_slot(file), main_slot(file)); }

void SaveSlotInvalidate(int file)
{
    bus_write8(SaveFileAddress(file) + 4, 0);
}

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

    /* The map control object and the five party members following it. */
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
    VDPEnableVInterrupt();
    return 0;
}
