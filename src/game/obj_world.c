/*
 * obj_world.c - objects placed on the world maps: the Landen boat, bridges,
 * the dock, the Laya palace entrances, airports, the sunken palace and the
 * Mieu encounter by the lake (disasm: Obj_LandenBoat $172D0, Obj_Bridge
 * $177B0, Obj_LandenAirport $1915E, Obj_LayaPalace $19C6A, Obj_Dock $1A7E8,
 * Obj_SunkenPalace $1A9C6, Obj_LandenMieu $11F7E).
 *
 * Several of these only matter later in the game (once a chest holding the
 * Aero Parts, the Aqua Parts or the Laya Pendant has been opened). Until
 * then they remove themselves, exactly like the original.
 */
#include <stddef.h>
#include "game.h"
#include "tweaks.h"
#include "rando.h"
#include "rom_addresses.h"

#define GSF2_RUN_SCRIPT      2
#define GSF2_SCENE_RELOAD    4
#define GSF4_SECONDARY_IN_SCRIPT 7
#define SCRIPT_FLAG_RUNNING  6

#define MUSIC_BOAT    0x86
#define MUSIC_WORLD1  0x8F
#define SCENE_AQUATICA_WORLD_FROZEN 4

/* True when (px, py) lies in [x1, x2) x [y1, y2): the original's sign trick
 * ((x1 - px) ^ (x2 - px)) & ((y1 - py) ^ (y2 - py)) < 0. */
static bool point_in_box(uint16_t px, uint16_t py, uint16_t x1, uint16_t x2, uint16_t y1, uint16_t y2)
{
    uint16_t a = (uint16_t)((uint16_t)(x1 - px) ^ (uint16_t)(x2 - px));
    uint16_t b = (uint16_t)((uint16_t)(y1 - py) ^ (uint16_t)(y2 - py));
    return (a & b) & 0x8000;
}

/* Clears one collision byte in both planes. */
static void clear_cell(uint16_t at)
{
    ram_w8(RAM_OBJ_COLLISION_DATA + at, 0);
    ram_w8(0xFFFF1000u + at, 0);
}

/* ---- Obj_LandenBoat ------------------------------------------------------ */

/*
 * The boat waits at a dock. Walking into it (holding the direction it is
 * boarded from) once its event flag is set starts a small cutscene: the
 * player walks on, the boat follows a list of moves while the map scrolls,
 * and at the far end the party is put ashore and the boat turns into the
 * return trip.
 *
 * Trip data (YaataBoatScript $17630 / IslandCaveBoatScript $1765E):
 *   +0 event flag counting the trips, +1 event flag that enables the boat,
 *   +2 boarding direction * 8, +3 unused here, +4 x, +6 y, +8 idle frame,
 *   then moves: {word frame << 8 | count, dx, dy, scroll x, scroll y},
 *   {0, script offset} to run a script, and $FFFF, landing x, y, next trip.
 */
#define BOAT_TRIP_FLAG   0x2C
#define BOAT_ENABLE_FLAG 0x2D
#define BOAT_DIRECTION   0x2E
#define BOAT_TRIP        0x24   /* long: start of the trip data */
#define BOAT_MOVES       0x28   /* long: next move */
#define BOAT_DX          0x1E
#define BOAT_DY          0x20
#define BOAT_SCROLL      0x30   /* word copied to $FFFFD220 each step */
#define BOAT_ANIM_TIMER  0x0D

#define BOAT_YAATA        0x017630u
#define BOAT_ISLAND_CAVE  0x01765Eu
#define BOAT_RYSEL        0x017688u   /* RyselBoatScript */
#define BOAT_SHUSORAN     0x0176BEu   /* ShusoranBoatScript */
#define BOAT_MAPPINGS     0x021A1Cu
#define BOAT_BOARD_BOXES  0x0175F0u   /* {x1, x2, y1, y2} per direction */
#define BOAT_BOARD_CELLS  0x017610u   /* {dx, dy, w - 1, h - 1} per direction */
#define RAM_SCROLL_STEP   0xFFFFD220u

/* loc_175D4: rocks the boat every 13 frames (not on the frozen sea). */
static void boat_rock(uint32_t obj)
{
    if (ram_u16(RAM_SCENE_ID) == SCENE_AQUATICA_WORLD_FROZEN)
        return;
    uint8_t t = ram_u8(obj + BOAT_ANIM_TIMER);
    ram_w8(obj + BOAT_ANIM_TIMER, (uint8_t)(t - 1));
    if (t == 0) {
        ram_w8(obj + BOAT_ANIM_TIMER, 12);
        ram_w16(obj + OBJ_MAPPING_FRAME, (uint16_t)(ram_u16(obj + OBJ_MAPPING_FRAME) ^ 4));
    }
}

static void boat_draw(uint32_t obj)
{
    Obj_SpritePosOnScreenTest(obj);
    Obj_LoadSprite(obj);
}

/* loc_17358: (re)starts from a trip's data. */
static void boat_start_trip(uint32_t obj, uint32_t trip)
{
    ram_w8(obj + BOAT_TRIP_FLAG, bus_read8(trip));
    ram_w8(obj + BOAT_ENABLE_FLAG, bus_read8(trip + 1));
    ram_w8(obj + BOAT_DIRECTION, bus_read8(trip + 2));
    ram_w8(obj + BOAT_DIRECTION + 1, bus_read8(trip + 3));
    ram_w16(obj + OBJ_X_POS, bus_read16(trip + 4));
    ram_w16(obj + OBJ_Y_POS, bus_read16(trip + 6));
    ram_w32(obj + BOAT_MOVES, trip + 8);
    ram_w8(obj + OBJ_MAPPING_FRAME + 1, (uint8_t)(bus_read8(trip + 8) << 3));
    ram_w16(obj + OBJ_ROUTINE, 4);
    boat_draw(obj);
}

/* loc_1738E: waiting for the party to board. */
static void boat_wait(uint32_t obj)
{
    if (!ram_u8(RAM_EVENT_FLAGS + ram_u8(obj + BOAT_ENABLE_FLAG)))
        goto done;
    uint16_t px = ram_u16(RAM_PRIMARY_OBJ_TABLE + OBJ_X_POS), py = ram_u16(RAM_PRIMARY_OBJ_TABLE + OBJ_Y_POS);
    uint16_t x = ram_u16(obj + OBJ_X_POS), y = ram_u16(obj + OBJ_Y_POS);
    unsigned dir8 = ram_u8(obj + BOAT_DIRECTION);
    uint32_t box = BOAT_BOARD_BOXES + dir8;
    if (!point_in_box(px, py, (uint16_t)(x + bus_read16(box)), (uint16_t)(x + bus_read16(box + 2)),
                      (uint16_t)(y + bus_read16(box + 4)), (uint16_t)(y + bus_read16(box + 6))))
        goto done;
    unsigned button = dir8 >> 3;
    if (!(ram_u8(RAM_JOYPAD_HELD_1) & (1u << button)))
        goto done;

    /* Keep walking that way on our own, through the cells under the boat. */
    ram_bset(RAM_GLOBAL_STATUS_FLAGS, GSF_CUTSCENE);
    ram_w16(RAM_CUTSCENE_JOYPAD_INPUT, 0);
    ram_w8(RAM_CUTSCENE_JOYPAD_INPUT, (uint8_t)(1u << button));
    uint32_t cells = BOAT_BOARD_CELLS + dir8;
    uint16_t col = (uint16_t)((((uint16_t)(x - 0x80 + bus_read16(cells))) & 0x1F8) >> 3);
    uint16_t row = (uint16_t)((((uint16_t)(y - 0x80 + bus_read16(cells + 2))) & 0x1F8) << 3);
    int w = bus_read16(cells + 4), h = bus_read16(cells + 6);
    for (int r = 0; r <= h; r++, row = (uint16_t)(row + 0x40)) {
        uint16_t c = col;
        for (int i = 0; i <= w; i++, c = (uint16_t)((c + 1) & 0x3F))
            clear_cell((uint16_t)(c + row));
    }
    ram_w16(obj + OBJ_ROUTINE, 8);
done:
    boat_rock(obj);
    boat_draw(obj);
}

/* loc_1746A: the party is on board once the leader stands on the deck. */
static void boat_boarding(uint32_t obj)
{
    uint16_t px = ram_u16(RAM_PRIMARY_OBJ_TABLE + OBJ_X_POS), py = ram_u16(RAM_PRIMARY_OBJ_TABLE + OBJ_Y_POS);
    uint16_t x = ram_u16(obj + OBJ_X_POS), y = ram_u16(obj + OBJ_Y_POS);
    if (point_in_box(px, py, (uint16_t)(x - 8), (uint16_t)(x + 8), (uint16_t)(y - 0x10), (uint16_t)(y - 8))) {
        UpdateSoundQueue(MUSIC_BOAT);
        ram_bclr(RAM_GLOBAL_STATUS_FLAGS, GSF_CUTSCENE);
        ram_w16(RAM_CUTSCENE_JOYPAD_INPUT, 0);
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_NO_PRIMARY_OBJS);
        Tweaks_SetRide(true);   /* the port: Fast hurries the crossing */
        ram_w16(obj + OBJ_ROUTINE, 12);
    }
    boat_rock(obj);
    boat_draw(obj);
}

/* loc_17546: one step of a move, scrolling the map along. */
static void boat_step(uint32_t obj)
{
    ram_w16(obj + OBJ_X_POS, (uint16_t)(ram_u16(obj + OBJ_X_POS) + ram_u16(obj + BOAT_DX)));
    ram_w16(obj + OBJ_Y_POS, (uint16_t)(ram_u16(obj + OBJ_Y_POS) + ram_u16(obj + BOAT_DY)));
    ram_w16(RAM_SCROLL_STEP, ram_u16(obj + BOAT_SCROLL));
    uint8_t n = (uint8_t)(ram_u8(obj + OBJ_FRAME_COUNTER) - 1);
    ram_w8(obj + OBJ_FRAME_COUNTER, n);
    if (n == 0)
        ram_w16(obj + OBJ_ROUTINE, 12);
    boat_rock(obj);
    ScrollMap(obj);
    boat_draw(obj);
}

/* loc_174CA: reads the next move. */
static void boat_next_move(uint32_t obj)
{
    uint32_t a = ram_u32(obj + BOAT_MOVES);
    uint16_t w = bus_read16(a);
    a += 2;
    if (w & 0x8000) {   /* end of the trip */
        ram_w16(obj + OBJ_ROUTINE, 0x14);
        ram_w32(obj + BOAT_MOVES, a);
        boat_rock(obj);
        boat_draw(obj);
        return;
    }
    ram_w8(obj + OBJ_FRAME_COUNTER, (uint8_t)w);
    if ((uint8_t)w == 0) {   /* run a script, secondary objects keep going */
        ram_w16(RAM_SCRIPT_OFFSET, bus_read16(a));
        a += 2;
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, GSF2_RUN_SCRIPT);
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_SECONDARY_IN_SCRIPT);
        ram_w32(obj + BOAT_MOVES, a);
        ram_w16(obj + OBJ_ROUTINE, 0x18);
        boat_rock(obj);
        boat_draw(obj);
        return;
    }
    ram_w16(obj + OBJ_MAPPING_FRAME, (uint16_t)((w & 0xFF00) >> 5));
    ram_w16(obj + BOAT_DX, (uint16_t)(int16_t)(int8_t)bus_read8(a));
    ram_w16(obj + BOAT_DY, (uint16_t)(int16_t)(int8_t)bus_read8(a + 1));
    ram_w8(obj + BOAT_SCROLL, bus_read8(a + 2));
    ram_w8(obj + BOAT_SCROLL + 1, bus_read8(a + 3));
    ram_w32(obj + BOAT_MOVES, a + 4);
    ram_w16(obj + OBJ_ROUTINE, 0x10);
    boat_step(obj);
}

/* loc_1757C: ashore. The party is placed at the landing spot and the boat
 * becomes the return trip. */
static void boat_land(uint32_t obj)
{
    UpdateSoundQueue(MUSIC_WORLD1);
    InitMapObjects();
    uint32_t a = ram_u32(obj + BOAT_MOVES);
    ram_w16(RAM_SCENE_X_POS, bus_read16(a));
    ram_w16(RAM_SCENE_Y_POS, bus_read16(a + 2));
    uint32_t next = bus_read32(a + 4);
    ram_w32(obj + BOAT_TRIP, next);
    ram_w32(obj + BOAT_MOVES, next);
    ram_bclr(RAM_SCRIPT_FLAGS, SCRIPT_FLAG_RUNNING);
    ram_bclr(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_NO_PRIMARY_OBJS);
    Tweaks_SetRide(false);
    uint32_t f = RAM_EVENT_FLAGS + ram_u8(obj + BOAT_TRIP_FLAG);
    ram_w8(f, (uint8_t)(ram_u8(f) + 1));
    boat_start_trip(obj, next);
}

static void boat(uint32_t obj, uint32_t first_trip, uint32_t second_trip)
{
    if (ram_btst(obj, 5)) {   /* loc_172DC: off screen */
        Obj_SpritePosOnScreenTest(obj);
        return;
    }
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00: {   /* loc_1730C: first or return trip, depending on the trip count */
        ram_w32(obj + OBJ_MAPPINGS, BOAT_MAPPINGS);
        ram_w16(obj + OBJ_ART_TILE, 0x6000);
        ram_w16(obj + OBJ_SPRITE_TYPE, 0x18);
        ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        ram_w16(obj + BOAT_DX, 0);
        ram_w16(obj + BOAT_DY, 0);
        ram_w16(obj + BOAT_SCROLL, 0);
        ram_w16(obj + OBJ_MAPPING_FRAME, 0);
        uint32_t trip = first_trip;
        if (ram_u8(RAM_EVENT_FLAGS + bus_read8(trip)) & 1)
            trip = second_trip;
        ram_w32(obj + BOAT_TRIP, trip);
        boat_start_trip(obj, trip);
        break;
    }
    case 0x04: boat_wait(obj); break;
    case 0x08: boat_boarding(obj); break;
    case 0x0C: boat_next_move(obj); break;
    case 0x10: boat_step(obj); break;
    case 0x14: boat_land(obj); break;
    case 0x18:   /* loc_175C0: wait for the script */
        if (!ram_btst(RAM_SCRIPT_FLAGS, SCRIPT_FLAG_RUNNING))
            ram_w16(obj + OBJ_ROUTINE, 0x0C);
        Obj_LoadSprite(obj);
        break;
    default:
        break;
    }
}

void Obj_LandenBoat(uint32_t obj)   { boat(obj, BOAT_YAATA, BOAT_ISLAND_CAVE); }

/* Obj_AquaticaBoat ($172C0): the same boat between Rysel and Shusoran. */
void Obj_AquaticaBoat(uint32_t obj) { boat(obj, BOAT_RYSEL, BOAT_SHUSORAN); }

/* ---- Obj_Bridge ---------------------------------------------------------- */

/* A bridge sprite over a river. Every frame it clears a column of 8 x 4
 * collision cells so the party can walk across. $01 picks the position
 * (loc_17960) and the cells (loc_17964); the two tables overlap, as in the
 * original. */
#define BRIDGE_POSITIONS 0x017960u
#define BRIDGE_CELLS     0x017964u
#define BRIDGE_MAPPINGS  0x0213F6u
#define BRIDGE_INDEX     0x24

void Obj_Bridge(uint32_t obj)
{
    if (ram_btst(obj, 5)) {
        Obj_SpritePosOnScreenTest(obj);
        return;
    }
    if (ram_u16(obj + OBJ_ROUTINE) == 0) {   /* loc_177CC */
        uint16_t i = ram_u8(obj + OBJ_SUBTYPE);
        ram_w16(obj + BRIDGE_INDEX, i);
        ram_w16(obj + OBJ_X_POS, bus_read16(BRIDGE_POSITIONS + i));
        ram_w16(obj + OBJ_Y_POS, bus_read16(BRIDGE_POSITIONS + i + 2));
        ram_w16(obj + OBJ_SPRITE_TYPE, 0x14);
        ram_w32(obj + OBJ_MAPPINGS, BRIDGE_MAPPINGS);
        ram_w16(obj + OBJ_ART_TILE, 0);
        ram_w16(obj + OBJ_ROUTINE, 4);
        Obj_SpritePosOnScreenTest(obj);
        Obj_LoadSpriteBehind(obj);
        return;
    }
    /* loc_17812 */
    uint16_t at = bus_read16(BRIDGE_CELLS + ram_u16(obj + BRIDGE_INDEX));
    for (int r = 0; r < 8; r++, at = (uint16_t)((at + 0x40) & 0xFFF))
        for (int c = 0; c < 4; c++)
            clear_cell((uint16_t)(at + c));
    Obj_SpritePosOnScreenTest(obj);
    Obj_LoadSpriteBehind(obj);
}

/* ---- Obj_LayaPalace ------------------------------------------------------ */

/* The entrance check for the Laya palaces of a world. $01 picks the world
 * (LayaPalaceDataOffs $19F9C); each entry is {x, y, destination word},
 * ending with a negative x. Stepping inside one 33 x 25 pixel box enters
 * the palace scene. */
#define LAYA_PALACE_DATA_OFFS 0x019F9Cu
#define SCENE_LAYA_PALACE     0xB6

void Obj_LayaPalace(uint32_t obj)
{
    uint8_t world = ram_u8(obj + OBJ_SUBTYPE);
    ram_w8(0xFFFFD142u, world);
    uint32_t p = LAYA_PALACE_DATA_OFFS + world * 2u;
    p += bus_read16(p);
    uint16_t px = ram_u16(RAM_MAP_CONTROLS + OBJ_X_POS), py = ram_u16(RAM_MAP_CONTROLS + OBJ_Y_POS);
    for (uint8_t n = 0;; n++, p += 6) {
        uint16_t x = bus_read16(p);
        if (x & 0x8000)
            return;
        uint16_t y = bus_read16(p + 2);
        if (point_in_box(px, py, x, (uint16_t)(x + 0x21), y, (uint16_t)(y + 0x19))) {
            ram_w16(0xFFFFD140u, bus_read16(p + 4));
            ram_w8(0xFFFFD143u, n);
            ram_w16(RAM_SCENE_ID_SAVED, SCENE_LAYA_PALACE);
            ram_w16(RAM_SCENE_X_POS, 0x120);
            ram_w16(RAM_SCENE_Y_POS, 0x260);
            ram_w8(RAM_SCREEN_X_POS, 0);
            ram_w8(RAM_SCREEN_Y_POS, 9);
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, GSF2_SCENE_RELOAD);
            ram_w16(obj, 0);
            return;
        }
    }
}

/* ---- objects that wait for later chests or events ------------------------ */

#define EVENT_MIEU_TRIGGER 8
#define EVENT_MIEU_JOINED  9

/* ---- party members who wait to join -------------------------------------- */

/*
 * Obj_LandenMieu ($11F7E) and Obj_CaveWren ($1205C): a future party member
 * stands still until Rhys talks to them; their conversation (a script) has
 * them join, and once it is over the event flag is set and they go.
 */
#define EVENT_WREN_JOINED 0x0E
#define EVENT_MEETING_LYLE 0x0C
#define EVENT_LYLE_JOINED  0x0F
#define GSF3_TALK         5
#define GSF3_CONVERSATION 1
#define MUSIC_FIELD       0x8F

#define NO_FLAG 0xFF

typedef struct {
    uint32_t mappings;
    uint16_t x, y;
    uint32_t script;      /* GameScript offset */
    uint8_t  portrait;
    uint8_t  talk_flag;   /* event flag set on talking, or NO_FLAG */
    bool     joins;       /* one more party member */
    uint8_t  done_flag;   /* event flag set once the talk is over, or NO_FLAG */
    void   (*after)(uint32_t obj);   /* then; by default the object goes */
} Recruit;

static void recruit(uint32_t obj, const Recruit *r)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00:
        ram_w32(obj + OBJ_MAPPINGS, r->mappings);
        ram_w16(obj + OBJ_SPRITE_TYPE, 8);
        ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        ram_w16(obj + OBJ_MAPPING_FRAME, 0);
        ram_w16(obj + OBJ_ART_TILE, 0x4000);
        ram_w8(obj + OBJ_FACING_DIR, 0xFF);
        ram_w16(obj + OBJ_X_POS, r->x);
        ram_w16(obj + OBJ_Y_POS, r->y);
        ram_w16(obj + OBJ_SCRIPT_OFFS, (uint16_t)r->script);
        ram_w8(obj + 0x37, r->portrait);
        ram_w16(obj + OBJ_ROUTINE, 4);
        Obj_SpritePosOnScreenTest(obj);
        Obj_LoadSprite(obj);
        return;
    case 0x04:
        if (ram_btst(obj, 5)) {   /* off screen */
            Obj_SpritePosOnScreenTest(obj);
            return;
        }
        if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, GSF3_TALK) && Obj_CheckTalkedTo(obj)) {
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_3, GSF3_CONVERSATION);
            if (r->joins) {
                Rando_StoryMembers(1);
                Rando_Meet(r->portrait);
            }
            if (r->talk_flag != NO_FLAG)
                ram_w8(RAM_EVENT_FLAGS + r->talk_flag, 0xFF);
            ram_w16(obj + OBJ_ROUTINE, 8);
        }
        break;
    default:
        if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, GSF3_CONVERSATION))
            break;
        if (r->done_flag != NO_FLAG)
            ram_w8(RAM_EVENT_FLAGS + r->done_flag, 0xFF);
        if (r->after)
            r->after(obj);
        else
            ram_w16(obj, 0);
        return;
    }
    Obj_SpritePosOnScreenTest(obj);
    Obj_SetCollisionData(obj);
    Obj_LoadSprite(obj);
}

static void mieu_after(uint32_t obj)
{
    ram_w16(obj, 0);
    PlayMusicNow(MUSIC_FIELD);
}

/* Lyle hands over the Sapphire: he turns into its chest (loc_123AE). */
#define CHEST_SAPPHIRE 2
void Obj_EventTreasureChest(uint32_t obj);

static void lyle_gives_sapphire(uint32_t obj)
{
    ram_w8(RAM_TREASURE_CHEST_FLAGS + CHEST_SAPPHIRE, 0xFF);
    ram_w16(obj, 0xC002);
    ram_w16(obj + OBJ_ROUTINE, 0);
    ram_w32(obj + OBJ_UPDATE_ADDR, ADDR_Obj_EventTreasureChest);
    Obj_EventTreasureChest(obj);
}

/* Mieu waits by the lake once someone has mentioned her, in the first
 * generation, until she joins. */
void Obj_LandenMieu(uint32_t obj)
{
    static const Recruit mieu = { 0x01E028, 0xA80, 0x1F8, 0x26804 - ADDR_GameScript, 1,
                                  NO_FLAG, true, EVENT_MIEU_JOINED, mieu_after };
    if (ram_u16(obj + OBJ_ROUTINE) == 0
        && (ram_u16(RAM_GENERATION_INDEX) != 0
            || !ram_u8(RAM_EVENT_FLAGS + EVENT_MIEU_TRIGGER)
            || ram_u8(RAM_EVENT_FLAGS + EVENT_MIEU_JOINED))) {
        ram_w16(obj, 0);
        return;
    }
    recruit(obj, &mieu);
}

/* Wren waits in his cave, in the first generation, until he joins. */
void Obj_CaveWren(uint32_t obj)
{
    static const Recruit wren = { 0x01E01E, 0x330, 0x1C0, 0x26B32 - ADDR_GameScript, 2,
                                  EVENT_WREN_JOINED, true, EVENT_WREN_JOINED, NULL };
    if (ram_u16(obj + OBJ_ROUTINE) == 0
        && (ram_u16(RAM_GENERATION_INDEX) != 0 || ram_u8(RAM_EVENT_FLAGS + EVENT_WREN_JOINED))) {
        ram_w16(obj, 0);
        return;
    }
    recruit(obj, &wren);
}

/* Obj_ShusoranLena ($121FA): Lena waits in Shusoran castle and joins;
 * then the castle is loaded again with Rhys at the throne. */
#define EVENT_LENA_JOINED 0x12
#define SCENE_SHUSORAN_CASTLE 0x044

static void lena_after(uint32_t obj)
{
    ram_w16(RAM_SCENE_ID_SAVED, SCENE_SHUSORAN_CASTLE);
    ram_w16(RAM_SCENE_X_POS, 0x1B0);
    ram_w16(RAM_SCENE_Y_POS, 0x150);
    ram_w8(RAM_SCREEN_X_POS, 4);
    ram_w8(RAM_SCREEN_Y_POS, 3);
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 4);   /* reload the scene */
    ram_w16(obj, 0);
}

void Obj_ShusoranLena(uint32_t obj)
{
    static const Recruit lena = { 0x01E014, 0x1B0, 0x138, 0x26D36 - ADDR_GameScript, 4,
                                  EVENT_LENA_JOINED, true, NO_FLAG, lena_after };
    recruit(obj, &lena);
}

/* Obj_IsleCaveLyle ($122DE): Lyle in the isle cave gives the Sapphire.
 * (In later generations he would still be there: nobody goes back.) */
void Obj_IsleCaveLyle(uint32_t obj)
{
    static const Recruit lyle = { 0x01E00A, 0x170, 0xD8, 0x268D8 - ADDR_GameScript, 3,
                                  EVENT_MEETING_LYLE, false, NO_FLAG, lyle_gives_sapphire };
    if (ram_u16(obj + OBJ_ROUTINE) == 0
        && (Rando_NotHere(0)
            || (ram_u16(RAM_GENERATION_INDEX) == 0 && ram_u8(RAM_EVENT_FLAGS + EVENT_MEETING_LYLE)))) {
        ram_w16(obj, 0);
        return;
    }
    recruit(obj, &lyle);
}

/* Obj_WthrTowerLyle ($123C8): once Wren is with the party, Lyle waits in
 * the weather tower to join. */
void Obj_WthrTowerLyle(uint32_t obj)
{
    static const Recruit lyle = { 0x01E00A, 0x3D0, 0x158, 0x2699C - ADDR_GameScript, 3,
                                  NO_FLAG, true, EVENT_LYLE_JOINED, NULL };
    if (ram_u16(obj + OBJ_ROUTINE) == 0
        && (ram_u16(RAM_GENERATION_INDEX) != 0 || !ram_u8(RAM_EVENT_FLAGS + EVENT_WREN_JOINED)
            || ram_u8(RAM_EVENT_FLAGS + EVENT_LYLE_JOINED))) {
        ram_w16(obj, 0);
        return;
    }
    recruit(obj, &lyle);
}

/* ---- control systems: invisible spots that answer A ---------------------- */

#define EVENT_WEATHER_FIXED 0x10
#define EVENT_TWO_MOONS     0x13
#define MUSIC_DUNGEON2      0x94

static void spot_idle(uint32_t obj)
{
    if (!ram_btst(obj, 5) && ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, GSF3_TALK))
        Obj_CheckSpot(obj);
    Obj_SpritePosOnScreenTest(obj);
}

/* Obj_WthrCtrlSys ($1265A): with Wren in the party, the weather control
 * system can be put right; otherwise (and after) it only says what it is. */
void Obj_WthrCtrlSys(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00:
        ram_w16(obj + OBJ_X_POS, 0x4C0);
        ram_w16(obj + OBJ_Y_POS, 0x1E0);
        if (ram_u16(RAM_GENERATION_INDEX) == 0 && ram_u8(RAM_EVENT_FLAGS + EVENT_WREN_JOINED)
            && !ram_u8(RAM_EVENT_FLAGS + EVENT_WEATHER_FIXED)) {
            ram_w16(obj + OBJ_SCRIPT_OFFS, 0x2843A - ADDR_GameScript);
            ram_w16(obj + OBJ_ROUTINE, 4);
        } else {
            ram_w16(obj + OBJ_SCRIPT_OFFS, 0x28412 - ADDR_GameScript);
            ram_w16(obj + OBJ_ROUTINE, 8);
        }
        return;
    case 0x04:
        if (!ram_btst(obj, 5) && ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, GSF3_TALK) && Obj_CheckSpot(obj)) {
            ram_w8(RAM_EVENT_FLAGS + EVENT_WEATHER_FIXED, 0xFF);
            ram_w16(obj + OBJ_SCRIPT_OFFS, 0x28412 - ADDR_GameScript);
            ram_w16(obj + OBJ_ROUTINE, 8);
        }
        Obj_SpritePosOnScreenTest(obj);
        return;
    default:
        spot_idle(obj);
        return;
    }
}

/* Obj_SatellCtrlSys ($126FA): with Lena in the party, the satellite
 * control system brings back the two moons: the space screen shows it. */
void Obj_SatellCtrlSys(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00:
        ram_w16(obj + OBJ_X_POS, 0x1A0);
        ram_w16(obj + OBJ_Y_POS, 0x2A0);
        if (ram_u16(RAM_GENERATION_INDEX) == 0 && ram_u8(RAM_EVENT_FLAGS + EVENT_LENA_JOINED)
            && !ram_u8(RAM_EVENT_FLAGS + EVENT_TWO_MOONS)) {
            ram_w16(obj + OBJ_SCRIPT_OFFS, 0x28518 - ADDR_GameScript);
            ram_w16(obj + OBJ_ROUTINE, 4);
        } else {
            ram_w16(obj + OBJ_SCRIPT_OFFS, 0x284EE - ADDR_GameScript);
            ram_w16(obj + OBJ_ROUTINE, 8);
        }
        return;
    case 0x04:
        if (!ram_btst(obj, 5) && ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, GSF3_TALK) && Obj_CheckSpot(obj)) {
            ram_w8(RAM_EVENT_FLAGS + EVENT_TWO_MOONS, 0xFF);
            ram_w16(obj + OBJ_SCRIPT_OFFS, 0x284EE - ADDR_GameScript);
            ram_w16(obj + OBJ_ROUTINE, 0x0C);
        }
        Obj_SpritePosOnScreenTest(obj);
        return;
    case 0x0C:   /* loc_12782: once the script is done, the space screen */
        ram_bset(RAM_GLOBAL_STATUS_FLAGS, 0);
        ram_w16(0xFFFFD124u, 4);
        ram_w16(obj + OBJ_ROUTINE, 0x10);
        ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        return;
    case 0x10: {   /* loc_12798: back from it, the dungeon music again */
        uint8_t c = (uint8_t)((ram_u8(obj + OBJ_FRAME_COUNTER) + 1) & 3);
        ram_w8(obj + OBJ_FRAME_COUNTER, c);
        if (!c) {
            ram_w16(obj + OBJ_ROUTINE, 8);
            UpdateSoundQueue(MUSIC_DUNGEON2);
        }
        return;
    }
    default:
        spot_idle(obj);
        return;
    }
}

/* ---- Obj_SandBar ($1784E) -------------------------------------------------- */

/* Once the two moons are back (first and second generations), stepping
 * onto the shore at (x $5C0, y $2B8 or $238) raises a sand bar across the
 * water: six frames, then its cells are cleared to walk on. */
#define GEN_SEAN         3
#define SFX_WAVE         0xBE
#define SANDBAR_FRAMES   0x017996u   /* 6 mappings */

/* loc_4E08: the on-screen test for it (the screen is 16 cells taller). */
static void sandbar_on_screen(uint32_t obj)
{
    uint16_t y = (uint16_t)(ram_u16(obj + OBJ_Y_POS) - ram_u16(RAM_CAMERA_Y_POS));
    uint16_t x = (uint16_t)(ram_u16(obj + OBJ_X_POS) + ram_u16(RAM_CAMERA_X_POS));
    ram_w16(obj + OBJ_SPRITE_Y_POS, y);
    ram_w16(obj + OBJ_SPRITE_X_POS, x);
    uint16_t a = (uint16_t)(y - 0x80) | (uint16_t)(x - 0x60);
    uint16_t b = (uint16_t)~((uint16_t)(y - 0x1E0) & (uint16_t)(x - 0x1E0));
    if ((uint16_t)(a | b) & 0x8000)
        ram_bset(obj, 5);
    else
        ram_bclr(obj, 5);
}

void Obj_SandBar(uint32_t obj)
{
    if (ram_u16(RAM_GENERATION_INDEX) >= GEN_SEAN) {
        ram_w16(obj, 0);
        return;
    }
    if (ram_btst(obj, 5)) {
        sandbar_on_screen(obj);
        return;
    }
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00:
        if (!ram_u8(RAM_EVENT_FLAGS + EVENT_TWO_MOONS)) {
            ram_w16(obj, 0);
            return;
        }
        ram_w16(obj + OBJ_X_POS, 0x5C0);
        ram_w16(obj + OBJ_Y_POS, 0x2B8);
        ram_w16(obj + OBJ_SPRITE_TYPE, 0x14);
        ram_w32(obj + OBJ_MAPPINGS, bus_read32(SANDBAR_FRAMES));
        ram_w16(obj + OBJ_ART_TILE, 0);
        ram_w16(obj + 0x24, 0);
        ram_w16(obj + OBJ_MAPPING_FRAME, 0);
        ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        ram_w16(obj + OBJ_ROUTINE, 4);
        sandbar_on_screen(obj);
        return;
    case 0x04: {
        uint16_t x = ram_u16(RAM_MAP_CONTROLS + OBJ_X_POS), y = ram_u16(RAM_MAP_CONTROLS + OBJ_Y_POS);
        if (x == 0x5C0 && !((uint16_t)(y - 0x2B8) & (uint16_t)(y - 0x238))) {
            ram_w16(obj + OBJ_ROUTINE, 8);
            UpdateSFX(SFX_WAVE);
        }
        sandbar_on_screen(obj);
        return;
    }
    case 0x08: {
        uint8_t c = (uint8_t)((ram_u8(obj + OBJ_FRAME_COUNTER) + 1) & 0x0F);
        ram_w8(obj + OBJ_FRAME_COUNTER, c);
        if (!c) {
            uint16_t f = (uint16_t)(ram_u16(obj + OBJ_MAPPING_FRAME) + 4);
            if (f >= 0x18) {
                ram_w16(obj + OBJ_ROUTINE, 0x0C);
            } else {
                ram_w16(obj + OBJ_MAPPING_FRAME, f);
                ram_w32(obj + OBJ_MAPPINGS, bus_read32(SANDBAR_FRAMES + f));
            }
        }
        break;
    }
    default: {   /* loc_1792C: walkable */
        uint16_t off = 0xDE6;
        for (int i = 0; i < 16; i++, off = (uint16_t)((off + 0x40) & 0xFFF)) {
            ram_w32(RAM_OBJ_COLLISION_DATA + off, 0);
            ram_w32(RAM_OBJ_COLLISION_DATA + 0x1000 + off, 0);
        }
        break;
    }
    }
    sandbar_on_screen(obj);
    Obj_LoadSpriteBehind(obj);
}

/* ---- the king and queen in Wren's cave (disasm: Obj_WrenCaveKingRhys
 * $129DA, Obj_WrenCaveQueen $12A0E, Obj_WrenCaveKingLyle $12A42) ----------
 * Each faces down and, when spoken to, opens a portrait conversation over
 * the cave background. After King Lyle's first talk a chest appears. */

typedef struct {
    uint8_t talk_id, left, right, background;
    bool gives_chest;
} Royal;

#define CHEST_WREN_CAVE_GIFT 0x55

static void royal(uint32_t obj, const Royal *r)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0:
        ram_w8(obj + OBJ_FACING_DIR, 2);
        ram_w16(obj + OBJ_MAPPING_FRAME, 0);
        ram_w8(obj + 0x37, r->talk_id);
        ram_w16(obj + OBJ_ROUTINE, 4);
        Obj_SpritePosOnScreenTest(obj);
        Obj_LoadSprite(obj);
        return;
    case 4:
        if (ram_btst(obj, 5)) {
            Obj_SpritePosOnScreenTest(obj);
            return;
        }
        if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, 5) && Obj_CheckTalkedTo(obj)) {
            ram_w8(0xFFFFD122u, r->left);
            ram_w8(0xFFFFD123u, r->right);
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_3, 1);   /* portrait conversation */
            ram_bset(0xFFFFD008u, 2);
            ram_w16(0xFFFFD158u, r->background);
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_4, 2);   /* the party stays where it is */
            ram_w16(obj + OBJ_ROUTINE, 8);
        }
        break;
    default:   /* loc_12B84 / loc_12BA2: wait for the conversation to end */
        if (r->gives_chest && !ram_u8(RAM_TREASURE_CHEST_FLAGS + CHEST_WREN_CAVE_GIFT)) {
            if (!ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, 1)) {
                ram_w16(obj + OBJ_ROUTINE, 4);
                ram_w8(RAM_TREASURE_CHEST_FLAGS + CHEST_WREN_CAVE_GIFT, 0xFF);
                uint32_t c = FindFreeSlotInSecObjTable();
                ram_w16(c, 0xC000 | CHEST_WREN_CAVE_GIFT);
                ram_w16(c + OBJ_ROUTINE, 0);
                ram_w32(c + OBJ_UPDATE_ADDR, ADDR_Obj_EventTreasureChest);
            }
        } else if (!ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, 1)) {
            ram_w16(obj + OBJ_ROUTINE, 4);
        }
        break;
    }
    Obj_SpritePosOnScreenTest(obj);
    Obj_SetCollisionData(obj);
    Obj_LoadSprite(obj);
}

void Obj_WrenCaveKingRhys(uint32_t obj)
{
    static const Royal r = { 0, 3, 0, 8, false };
    royal(obj, &r);
}

void Obj_WrenCaveQueen(uint32_t obj)
{
    static const Royal r = { 4, 0, 4, 8, false };
    royal(obj, &r);
}

void Obj_WrenCaveKingLyle(uint32_t obj)
{
    static const Royal r = { 3, 3, 0, 9, true };
    royal(obj, &r);
}

/* ---- Mieu and Wren waiting by the throne at the start of Ayn's and
 * Nial's quests (disasm: Obj_AynCilleCastleMieu $12906, ...Wren $1297C,
 * Obj_NialLandenCastleMieu $13378, ...Wren $133C4) ---------------------------
 * They stand there until the hero has spoken to Rhys; then they are part
 * of the party and the standing figures go. */

typedef struct {
    uint16_t generation;
    uint8_t talked_flag;
    uint16_t x, y;
    uint32_t mappings;
} ThroneCompanion;

static void throne_companion(uint32_t obj, const ThroneCompanion *t)
{
    bool talked = ram_u8(RAM_EVENT_FLAGS + t->talked_flag) != 0;
    if (ram_u16(obj + OBJ_ROUTINE) == 0) {
        if (ram_u16(RAM_GENERATION_INDEX) != t->generation || talked) {
            ram_w16(obj, 0);
            return;
        }
        ram_w16(obj + OBJ_X_POS, t->x);
        ram_w16(obj + OBJ_Y_POS, t->y);
        ram_w32(obj + OBJ_MAPPINGS, t->mappings);
        ram_w16(obj + OBJ_SPRITE_TYPE, 8);
        ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        ram_w16(obj + OBJ_MAPPING_FRAME, 0);
        ram_w16(obj + OBJ_ART_TILE, 0x4000);
        ram_w8(obj + OBJ_FACING_DIR, 0xFF);
        ram_w16(obj + OBJ_ROUTINE, 4);
    } else if (talked) {
        ram_w16(obj, 0);
        return;
    }
    Obj_SpritePosOnScreenTest(obj);
    Obj_LoadSprite(obj);
}

#define SPRMAP_MIEU 0x01E028u
#define SPRMAP_WREN 0x01E01Eu

void Obj_AynCilleCastleMieu(uint32_t obj)
{
    static const ThroneCompanion t = { 1, 0x21, 0x240, 0x1B8, SPRMAP_MIEU };
    throne_companion(obj, &t);
}

void Obj_AynCilleCastleWren(uint32_t obj)
{
    static const ThroneCompanion t = { 1, 0x21, 0x260, 0x1B8, SPRMAP_WREN };
    throne_companion(obj, &t);
}

void Obj_NialLandenCastleMieu(uint32_t obj)
{
    static const ThroneCompanion t = { 2, 0x41, 0x3A0, 0x138, SPRMAP_MIEU };
    throne_companion(obj, &t);
}

void Obj_NialLandenCastleWren(uint32_t obj)
{
    static const ThroneCompanion t = { 2, 0x41, 0x3C0, 0x138, SPRMAP_WREN };
    throne_companion(obj, &t);
}

/* The same pair waits in the third generation: in Landen castle for Crys
 * and Adan, in Dahlia for Aron (disasm $13E6C .. $14190). */
void Obj_CrysLandenCastleMieu(uint32_t obj) { static const ThroneCompanion t = { 4, 0x81, 0x3A0, 0x138, SPRMAP_MIEU }; throne_companion(obj, &t); }
void Obj_CrysLandenCastleWren(uint32_t obj) { static const ThroneCompanion t = { 4, 0x81, 0x3C0, 0x138, SPRMAP_WREN }; throne_companion(obj, &t); }
void Obj_AdanLandenCastleMieu(uint32_t obj) { static const ThroneCompanion t = { 5, 0xA1, 0x3A0, 0x138, SPRMAP_MIEU }; throne_companion(obj, &t); }
void Obj_AdanLandenCastleWren(uint32_t obj) { static const ThroneCompanion t = { 5, 0xA1, 0x3C0, 0x138, SPRMAP_WREN }; throne_companion(obj, &t); }
void Obj_AronDahliaMieu(uint32_t obj)       { static const ThroneCompanion t = { 6, 0xC1, 0x2D0, 0x0E0, SPRMAP_MIEU }; throne_companion(obj, &t); }
void Obj_AronDahliaWren(uint32_t obj)       { static const ThroneCompanion t = { 6, 0xC1, 0x2F0, 0x0E0, SPRMAP_WREN }; throne_companion(obj, &t); }

/* ---- Thea in the Lensol dungeon and Sari in the Landen dungeon
 * (disasm: Obj_LensolThea $12BE0, Obj_LandenDungnSari $12CB6) ---------------
 * Thea joins Ayn as soon as he speaks to her. Sari first fights him
 * (scripted battle 2), then joins. Neither is there from the third
 * generation on. */

#define EVENT_THEA_JOINED 0x28
#define EVENT_SARI_JOINED 0x29
#define CHEST_THEA        0x5C

static void thea_after(uint32_t obj)
{
    Rando_Joined("Thea's", false);
    ram_w8(RAM_TREASURE_CHEST_FLAGS + CHEST_THEA, 0xFF);
    ram_w16(obj, 0);
}

void Obj_LensolThea(uint32_t obj)
{
    static const Recruit thea = { 0x01E00A, 0x628, 0x1A0, 0x028B4C - ADDR_GameScript, 3,
                                  EVENT_THEA_JOINED, true, NO_FLAG, thea_after };
    if (ram_u16(obj + OBJ_ROUTINE) == 0 &&
        (ram_u16(RAM_GENERATION_INDEX) >= 3 || Rando_NotHere(1) || ram_u8(RAM_EVENT_FLAGS + EVENT_THEA_JOINED))) {
        ram_w16(obj, 0);
        return;
    }
    recruit(obj, &thea);
}

void Obj_LandenDungnSari(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00:
        if (ram_u16(RAM_GENERATION_INDEX) >= 3 || Rando_NotHere(1) || ram_u8(RAM_EVENT_FLAGS + EVENT_SARI_JOINED)) {
            ram_w16(obj, 0);
            return;
        }
        ram_w32(obj + OBJ_MAPPINGS, 0x01E014);
        ram_w16(obj + OBJ_SPRITE_TYPE, 8);
        ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        ram_w16(obj + OBJ_MAPPING_FRAME, 0);
        ram_w16(obj + OBJ_ART_TILE, 0x4000);
        ram_w8(obj + OBJ_FACING_DIR, 0xFF);
        ram_w16(obj + OBJ_X_POS, 0x3D0);
        ram_w16(obj + OBJ_Y_POS, 0x120);
        ram_w16(obj + OBJ_SCRIPT_OFFS, (uint16_t)(0x028BF4 - ADDR_GameScript));
        ram_w16(obj + 0x30, 0x5E);
        ram_w8(obj + 0x37, 4);
        ram_w16(obj + OBJ_ROUTINE, 4);
        Obj_SpritePosOnScreenTest(obj);
        Obj_LoadSprite(obj);
        return;
    case 0x04:   /* she challenges Ayn */
        if (ram_btst(obj, 5)) {
            Obj_SpritePosOnScreenTest(obj);
            return;
        }
        if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, GSF3_TALK) && Obj_CheckTalkedTo(obj)) {
            ram_w8(0xFFFFD122u, 0);
            ram_w8(0xFFFFD123u, ram_u8(obj + 0x37));
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_3, GSF3_CONVERSATION);
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_4, 2);   /* the party stays where it is */
            ram_bset(0xFFFFD00Au, 0);                 /* then a story battle */
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 1);
            ram_w16(0xFFFFD31Cu, 0x20);
            ram_w16(obj + OBJ_ROUTINE, 8);
        }
        break;
    case 0x08:   /* beaten, she joins */
        if (ram_btst(0xFFFFD00Au, 0))
            break;
        Rando_BossBeaten(RANDO_SARI);
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_3, GSF3_CONVERSATION);
        Rando_StoryMembers(1);
        Rando_Meet(4);
        ram_w8(RAM_EVENT_FLAGS + EVENT_SARI_JOINED, 0xFF);
        ram_w8(0xFFFFD122u, 0);
        ram_w8(0xFFFFD123u, ram_u8(obj + 0x37));
        ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)(0x028C7C - ADDR_GameScript));
        ram_w8(obj + OBJ_FRAME_COUNTER, 0);
        ram_w16(obj + OBJ_ROUTINE, 0x0C);
        break;
    default:
        if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, GSF3_CONVERSATION))
            break;
        ram_w16(obj, 0);
        return;
    }
    Obj_SpritePosOnScreenTest(obj);
    Obj_SetCollisionData(obj);
    Obj_LoadSprite(obj);
}

/* ---- prison doors that open when walked into (disasm: Obj_PrisonDoor
 * $12FF4 with Obj_LensPrsnDoorUpper/Lower; Obj_DivisiaDungnDoor $1342A with
 * Obj_DivisiaDungnDoor1/2) ---------------------------------------------------
 * The bars slide up once the leader stands right against them (below for
 * the Lensol doors, above for the Divisia ones); an event flag keeps them
 * open. */

#define ADDR_Obj_PrisonDoor        0x012FF4u
#define ADDR_Obj_DivisiaDungnDoor  0x01342Au
#define ADDR_SprMap_PrisonDoor2    0x02141Cu
#define DOOR_FLAG                  0x32   /* byte: event flag */
#define DOOR_RISE                  0x30
#define SFX_PRISON_DOOR2           0xBB

static void prison_door(uint32_t obj, int touch_dy)
{
    uint8_t f = ram_u8(obj + DOOR_FLAG);
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00:
        ram_w32(obj + OBJ_MAPPINGS, ADDR_SprMap_PrisonDoor2);
        ram_w16(obj + OBJ_SPRITE_TYPE, 4);
        ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        ram_w16(obj + OBJ_MAPPING_FRAME, 0);
        ram_w16(obj + OBJ_ART_TILE, 0);
        if (ram_u8(RAM_EVENT_FLAGS + f)) {   /* already open */
            ram_w16(obj + OBJ_ROUTINE, 0x0C);
            ram_w16(obj + OBJ_Y_POS, (uint16_t)(ram_u16(obj + OBJ_Y_POS) - 0x20));
        } else {
            ram_w16(obj + OBJ_ROUTINE, 4);
        }
        Obj_SpritePosOnScreenTest(obj);
        Obj_LoadSpriteInFront(obj);
        return;
    case 0x04: {   /* shut: does the leader stand against it? */
        int x = ram_u16(obj + OBJ_X_POS);
        int lx = ram_u16(RAM_MAP_CONTROLS + OBJ_X_POS);
        if (ram_u16(RAM_MAP_CONTROLS + OBJ_Y_POS) == (uint16_t)(ram_u16(obj + OBJ_Y_POS) + touch_dy) &&
            lx > x - 8 && lx <= x + 9) {
            ram_w16(obj + OBJ_ROUTINE, 8);
            ram_w16(obj + DOOR_RISE, 0);
        }
        Obj_SpritePosOnScreenTest(obj);
        Obj_SetCollisionData(obj);
        Obj_LoadSprite(obj);
        return;
    }
    case 0x08: {   /* rising for 16 frames; the sprite stays, the bars go */
        uint8_t c = (uint8_t)((ram_u8(obj + OBJ_FRAME_COUNTER) + 1) & 0x0F);
        ram_w8(obj + OBJ_FRAME_COUNTER, c);
        if (c != 0) {
            uint16_t rise = (uint16_t)(ram_u16(obj + DOOR_RISE) + 2);
            ram_w16(obj + DOOR_RISE, rise);
            ram_w16(obj + OBJ_Y_POS, (uint16_t)(ram_u16(obj + OBJ_Y_POS) - 2));
            Obj_SpritePosOnScreenTest(obj);
            ram_w16(obj + OBJ_SPRITE_Y_POS, (uint16_t)(ram_u16(obj + OBJ_SPRITE_Y_POS) + rise));
            Obj_LoadSprite(obj);
            ram_w16(obj + OBJ_SPRITE_Y_POS, (uint16_t)(ram_u16(obj + OBJ_SPRITE_Y_POS) - rise));
            return;
        }
        ram_w16(obj + OBJ_Y_POS, (uint16_t)(ram_u16(obj + OBJ_Y_POS) - 2));
        ram_w16(obj + OBJ_ROUTINE, 0x0C);
        UpdateSFX(SFX_PRISON_DOOR2);
        uint16_t rise = ram_u16(obj + DOOR_RISE);
        ram_w16(obj + OBJ_Y_POS, (uint16_t)(ram_u16(obj + OBJ_Y_POS) + rise));
        Obj_ClearCollisionData(obj);
        ram_w16(obj + OBJ_Y_POS, (uint16_t)(ram_u16(obj + OBJ_Y_POS) - rise));
        ram_w8(RAM_EVENT_FLAGS + f, 0xFF);
    }
        /* fallthrough */
    default:   /* open */
        Obj_SpritePosOnScreenTest(obj);
        Obj_LoadSpriteInFront(obj);
        return;
    }
}

void Obj_PrisonDoor(uint32_t obj)        { prison_door(obj, 0x10); }
void Obj_DivisiaDungnDoor(uint32_t obj)  { prison_door(obj, -0x10); }

static void place_door(uint32_t obj, uint8_t f, uint16_t x, uint16_t y, uint32_t code, void (*fn)(uint32_t))
{
    ram_w8(obj + DOOR_FLAG, f);
    ram_w16(obj + OBJ_X_POS, x);
    ram_w16(obj + OBJ_Y_POS, y);
    ram_w32(obj + OBJ_UPDATE_ADDR, code);
    fn(obj);
}

void Obj_LensPrsnDoorUpper(uint32_t obj) { place_door(obj, 0x27, 0x630, 0x240, ADDR_Obj_PrisonDoor, Obj_PrisonDoor); }
void Obj_LensPrsnDoorLower(uint32_t obj) { place_door(obj, 0x26, 0x630, 0x300, ADDR_Obj_PrisonDoor, Obj_PrisonDoor); }
void Obj_DivisiaDungnDoor1(uint32_t obj) { place_door(obj, 0x48, 0x1B0, 0x260, ADDR_Obj_DivisiaDungnDoor, Obj_DivisiaDungnDoor); }
void Obj_DivisiaDungnDoor2(uint32_t obj) { place_door(obj, 0x47, 0x190, 0x1A0, ADDR_Obj_DivisiaDungnDoor, Obj_DivisiaDungnDoor); }
