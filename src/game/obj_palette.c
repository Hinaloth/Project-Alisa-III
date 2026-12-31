/*
 * obj_palette.c - palette cycling objects (disasm: Obj_CyclingPalette1-5,
 * Obj_CyclingPaletteMain). Used for water, lava and the title screen sea.
 *
 * Table format: { word delay } then frames of
 *   { word palette byte offset, word colour } ... , word -1, { word delay }
 * and a negative delay where the next frame would be means "loop".
 *
 * Object fields: $02 routine, $0C frames left, $20 table start, $24 next frame.
 */
#include "game.h"
#include "rom_addresses.h"

#define OBJ_TIMER  0x0C
#define OBJ_TABLE  0x20
#define OBJ_NEXT   0x24

static void cycling_palette_main(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00: {   /* loc_1773A: first run, the table address was passed in */
        uint32_t table = ram_u32(obj + OBJ_TABLE);
        ram_w32(obj + OBJ_UPDATE_ADDR, ADDR_Obj_CyclingPaletteMain);
        ram_w16(obj + OBJ_ROUTINE, 4);
        ram_w16(obj + OBJ_TIMER, bus_read16(table));
        ram_w32(obj + OBJ_NEXT, table + 2);
        break;
    }
    case 0x04: {   /* loc_17754 */
        if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_SCENE_LOADING)) {
            ram_w16(obj + OBJ_ROUTINE, 8);
            break;
        }
        uint16_t timer = (uint16_t)(ram_u16(obj + OBJ_TIMER) - 1);
        ram_w16(obj + OBJ_TIMER, timer);
        if (timer != 0)
            break;
        uint32_t p = ram_u32(obj + OBJ_NEXT);
        for (;;) {
            int16_t offset = (int16_t)bus_read16(p);
            p += 2;
            if (offset < 0)
                break;
            ram_w16(RAM_PALETTE_TABLE_BUFFER + (uint32_t)(int32_t)offset, bus_read16(p));
            p += 2;
        }
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, GSF2_UPDATE_CRAM);
        int16_t delay = (int16_t)bus_read16(p);
        p += 2;
        if (delay < 0) {
            p = ram_u32(obj + OBJ_TABLE);
            delay = (int16_t)bus_read16(p);
            p += 2;
        }
        ram_w16(obj + OBJ_TIMER, (uint16_t)delay);
        ram_w32(obj + OBJ_NEXT, p);
        break;
    }
    case 0x08:     /* loc_17794: restart once the scene has loaded */
        if (!ram_btst(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_SCENE_LOADING)) {
            uint32_t table = ram_u32(obj + OBJ_TABLE);
            ram_w16(obj + OBJ_ROUTINE, 4);
            ram_w16(obj + OBJ_TIMER, bus_read16(table));
            ram_w32(obj + OBJ_NEXT, table + 2);
        }
        break;
    default:
        break;
    }
}

/* The entry points only differ in the table they hand over. On the first
 * call (routine 0) it is stored at $20; later calls go straight to Main. */
static void start_with(uint32_t obj, uint32_t table)
{
    if (ram_u16(obj + OBJ_ROUTINE) == 0)
        ram_w32(obj + OBJ_TABLE, table);
    cycling_palette_main(obj);
}

void Obj_CyclingPalette1(uint32_t obj) { start_with(obj, ADDR_CyclingPalette1Table); }
void Obj_CyclingPalette2(uint32_t obj) { start_with(obj, ADDR_CyclingPalette2Table); }
void Obj_CyclingPalette3(uint32_t obj) { start_with(obj, ADDR_CyclingPalette3Table); }
void Obj_CyclingPalette4(uint32_t obj) { start_with(obj, ADDR_CyclingPalette4Table); }

/* Only active during the title screen's routine 8 (the pause before the
 * "Generations of Doom" text). */
void Obj_CyclingPalette5(uint32_t obj)
{
    if (ram_u16(RAM_GAME_SCREEN_ROUTINE) != 8)
        return;
    start_with(obj, ADDR_CyclingPalette5Table);
}

void Obj_CyclingPaletteMain(uint32_t obj)
{
    cycling_palette_main(obj);
}
