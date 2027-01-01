/*
 * obj_npc.c - townspeople (disasm: Obj_NPCManager $1BB6, Obj_BaseNPC and
 * the collision helpers Obj_SetCollisionData, loc_6AC0, loc_6B0C).
 *
 * Obj_NPCManager creates one object per entry of the scene's list at
 * Scene_NPCDataOffs (10 bytes each):
 *   byte  kind (index into NPCObjectPtrs: most use Obj_BaseNPC)
 *   byte  look (index into NPCSpriteMappingsPtrs, also picks the facing)
 *   word  x, word y
 *   word  script offset of what they say ($26)
 *   word  wander range ($30, offset into the table at $34D86)
 *
 * Obj_BaseNPC stands for a random time, then walks one step (8 pixels) in
 * a random direction, staying in its range and never walking into the
 * party. When the player presses A facing it, it turns to the leader and
 * its text becomes the script to run.
 */
#include "game.h"
#include "rando.h"
#include "rom_addresses.h"

#define NPC_STEP_DX     0x1E   /* byte */
#define NPC_STEP_DY     0x20   /* byte */
#define NPC_INDEX       0x24
#define NPC_RIGHT       0x28
#define NPC_LEFT        0x2A
#define NPC_BOTTOM      0x2C
#define NPC_TOP         0x2E
#define NPC_RANGE       0x30
#define NPC_DIR         0x36   /* byte */
#define NPC_TALK_ID     0x37   /* byte */

#define ADDR_NPCObjectPtrs          0x002346u   /* lea pc-relative at $1BEE */
#define ADDR_NPCSpriteMappingsPtrs  0x034DAEu
#define ADDR_NPCFacing              0x00240Au   /* loc_240A */
#define ADDR_NPCRanges              0x034D86u   /* loc_34D86 */
#define ADDR_NPCDirections          0x0023D6u   /* loc_23D6 */
#define ADDR_ObjectPauseNearCharData 0x006CB4u  /* lea pc-relative at $6AC2 */

static void add16(uint32_t a, int v) { ram_w16(a, (uint16_t)(ram_u16(a) + v)); }

/* ---- collision helpers --------------------------------------------------- */

static uint32_t cell(uint16_t row, uint16_t col)
{
    return RAM_OBJ_COLLISION_DATA + (row & 0xFC0) + (col & 0x3F);
}

/* The cells are a ring of 512 x 512 pixels. With the map zoomed out (the
 * port) objects further off move and are drawn too: they would mark cells
 * that stand for other places, near the player. Up to 240 pixels from the
 * middle of the view none can, and what someone walking off leaves there is
 * beyond the blocks still to be drawn, which clear it. */
static bool out_of_cells(uint32_t obj)
{
    int dx = (int16_t)ram_u16(obj + OBJ_SPRITE_X_POS) - 0x80 - 160;
    int dy = (int16_t)ram_u16(obj + OBJ_SPRITE_Y_POS) - 0x80 - 112;
    return ram_btst(obj, 5) || dx < -240 || dx >= 240 || dy < -240 || dy >= 240;
}

/* Obj_SetCollisionData: an NPC occupies the middle 2x2 cells of a 4x4
 * square (bit 1); the rest of the square is cleared, which erases where it
 * stood a pixel ago. */
void Obj_SetCollisionData(uint32_t obj)
{
    if (out_of_cells(obj))
        return;
    uint16_t row = (uint16_t)(((((ram_u16(obj + OBJ_Y_POS) - 0x80) >> 3) - 3) & 0x3F) << 6);
    uint16_t col = (uint16_t)((((ram_u16(obj + OBJ_X_POS) - 0x80) >> 3) - 2) & 0x3F);
    static const uint8_t middle[4] = { 0, 1, 1, 0 };
    for (int r = 0; r < 4; r++, row = (uint16_t)(row + 0x40)) {
        bool inner = r == 1 || r == 2;
        for (int c = 0; c < 4; c++) {
            uint32_t a = cell(row, (uint16_t)(col + c));
            if (inner && middle[c])
                ram_w8(a, (uint8_t)(ram_u8(a) | 2));
            else
                ram_w8(a, (uint8_t)(ram_u8(a) & 0xFD));
        }
    }
}

/* Obj_SetCollisionData2: clears the whole 4x4 square (an opened door). */
void Obj_ClearCollisionData(uint32_t obj)
{
    if (out_of_cells(obj))
        return;
    uint16_t row = (uint16_t)(((((ram_u16(obj + OBJ_Y_POS) - 0x80) >> 3) - 3) & 0x3F) << 6);
    uint16_t col = (uint16_t)((((ram_u16(obj + OBJ_X_POS) - 0x80) >> 3) - 2) & 0x3F);
    for (int r = 0; r < 4; r++, row = (uint16_t)(row + 0x40))
        for (int c = 0; c < 4; c++) {
            uint32_t a = cell(row, (uint16_t)(col + c));
            ram_w8(a, (uint8_t)(ram_u8(a) & 0xFD));
        }
}

/* loc_6B5C: OR of the 2x2 cells at a pixel position. */
static uint8_t cells_at(uint16_t y, uint16_t x)
{
    uint16_t row = (uint16_t)(((y - 0x80) >> 3) << 6);
    uint16_t col = (uint16_t)((x - 0x80) >> 3);
    return ram_u8(cell(row, col)) | ram_u8(cell(row, (uint16_t)(col + 1))) |
           ram_u8(cell((uint16_t)(row + 0x40), col)) | ram_u8(cell((uint16_t)(row + 0x40), (uint16_t)(col + 1)));
}

/* loc_6AC0: is a party member right where the NPC wants to walk? */
static bool party_in_the_way(uint32_t obj)
{
    uint32_t t = ADDR_ObjectPauseNearCharData + (uint32_t)ram_u8(obj + NPC_DIR) * 16;
    uint8_t v = 0;
    for (int i = 0; i < 4; i++, t += 4)
        v |= cells_at((uint16_t)(ram_u16(obj + OBJ_Y_POS) + bus_read16(t)),
                      (uint16_t)(ram_u16(obj + OBJ_X_POS) + bus_read16(t + 2)));
    return v & 1;
}

/* loc_6AF2 (with no offset): is the player facing this object right now? */
bool Obj_IsFacedByPlayer(uint32_t obj)
{
    return cells_at((uint16_t)(ram_u16(obj + OBJ_Y_POS) - 0x10), (uint16_t)(ram_u16(obj + OBJ_X_POS) - 8)) & 4;
}

/* loc_6AF2 with an offset: shopkeepers are spoken to across their counter. */
static bool faced_at(uint32_t obj, int dy, int dx)
{
    return cells_at((uint16_t)(ram_u16(obj + OBJ_Y_POS) + dy - 0x10), (uint16_t)(ram_u16(obj + OBJ_X_POS) + dx - 8)) & 4;
}

/* loc_6B0C: the player pressed A while facing this object. It turns to
 * face the leader and makes its text the next script. */
bool Obj_CheckTalkedTo(uint32_t obj)
{
    if (!Obj_IsFacedByPlayer(obj))
        return false;
    ram_bclr(RAM_GLOBAL_STATUS_FLAGS_3, 5);
    uint32_t leader = RAM_PRIMARY_OBJ_TABLE + ram_u16(RAM_CHAR_STATS_OFFSETS);
    ram_w8(obj + OBJ_FACING_DIR, (uint8_t)((ram_u8(leader + OBJ_FACING_DIR) + 2) & 3));
    ram_w16(obj + OBJ_MAPPING_FRAME, 0);
    ram_w8(0xFFFFD122u, 0);
    ram_w8(0xFFFFD123u, ram_u8(obj + NPC_TALK_ID));
    ram_w16(RAM_SCRIPT_OFFSET, ram_u16(obj + OBJ_SCRIPT_OFFS));
    return true;
}

/* ---- Obj_NPCManager ------------------------------------------------------ */

void Obj_NPCManager(uint32_t obj)
{
    if (ram_u16(obj + OBJ_ROUTINE) == 0) {
        uint32_t list = ADDR_Scene_NPCDataOffs + ram_u16(RAM_SCENE_ID);
        list += bus_read16(list);
        int16_t count = (int16_t)bus_read16(list);
        list += 2;
        for (int i = 0; i <= count; i++, list += 10) {
            uint32_t o = FindFreeSlotInSecObjTable();
            ram_w32(o, 0);
            ram_w8(o, 0xC0);
            ram_w16(o + OBJ_FRAME_COUNTER, 0);
            ram_w16(o + OBJ_SPRITE_TYPE, 0x10);
            ram_w32(o + OBJ_UPDATE_ADDR, bus_read32(ADDR_NPCObjectPtrs + bus_read8(list)));
            uint8_t look = bus_read8(list + 1);
            ram_w32(o + OBJ_MAPPINGS, bus_read32(ADDR_NPCSpriteMappingsPtrs + look));
            ram_w8(o + OBJ_FACING_DIR, bus_read8(ADDR_NPCFacing + (look >> 2)));
            ram_w16(o + OBJ_ART_TILE, 0x6000);
            ram_w32(o + OBJ_X_POS, bus_read32(list + 2));
            ram_w16(o + OBJ_SCRIPT_OFFS, bus_read16(list + 6));
            ram_w16(o + NPC_RANGE, bus_read16(list + 8));
            ram_w16(o + OBJ_MAPPING_FRAME, 0);
            ram_w16(o + NPC_INDEX, (uint16_t)(i * 2));
        }
        ram_w16(obj + OBJ_ROUTINE, 4);
    }
    ram_w16(obj, 0);
}

/* ---- Obj_BaseNPC --------------------------------------------------------- */

static void npc_finish(uint32_t obj, bool collide)
{
    Obj_SpritePosOnScreenTest(obj);
    if (collide)
        Obj_SetCollisionData(obj);
    Obj_LoadSprite(obj);
}

static void npc_wander(uint32_t obj);

/* loc_1E58: try to start a step in direction NPC_DIR. */
static void npc_try_step(uint32_t obj)
{
    uint32_t d = ADDR_NPCDirections + (uint32_t)(ram_u8(obj + NPC_DIR) & 3) * 8;
    uint16_t bound = ram_u16(obj + bus_read8(d));
    uint16_t pos = ram_u16(obj + bus_read8(d + 1));
    if (bound == pos || party_in_the_way(obj)) {
        ram_w16(obj + OBJ_MAPPING_FRAME, 0);
        ram_w16(obj + OBJ_ROUTINE, 4);
        npc_finish(obj, true);
        return;
    }
    ram_w8(obj + NPC_STEP_DX, bus_read8(d + 2));
    ram_w8(obj + NPC_STEP_DY, bus_read8(d + 3));
    ram_w8(obj + OBJ_FACING_DIR, ram_u8(obj + NPC_DIR));
    ram_w16(obj + OBJ_ROUTINE, 0x0C);
    ram_w8(obj + OBJ_FRAME_COUNTER, 8);
    add16(obj + OBJ_MAPPING_FRAME, 4);
    npc_finish(obj, true);
}

void Obj_BaseNPC(uint32_t obj)
{
    if (ram_btst(obj, 5)) {   /* off screen: only track the position */
        Obj_SpritePosOnScreenTest(obj);
        return;
    }
    if (ram_btst(RAM_SCRIPT_FLAGS, 6)) {   /* frozen while a script runs */
        npc_finish(obj, true);
        return;
    }
    if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, 5))
        Obj_CheckTalkedTo(obj);
    npc_wander(obj);
}

/* loc_1DBA: wandering about, the part after the talk check. */
static void npc_wander(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00: { /* loc_1DD6: the box it may wander in */
        uint32_t r = ADDR_NPCRanges + ram_u16(obj + NPC_RANGE);
        uint16_t x = ram_u16(obj + OBJ_X_POS), y = ram_u16(obj + OBJ_Y_POS);
        ram_w16(obj + NPC_RIGHT, (uint16_t)(x + bus_read16(r)));
        ram_w16(obj + NPC_LEFT, (uint16_t)(x - bus_read16(r)));
        ram_w16(obj + NPC_BOTTOM, (uint16_t)(y + bus_read16(r + 2)));
        ram_w16(obj + NPC_TOP, (uint16_t)(y - bus_read16(r + 2)));
        ram_w8(obj + OBJ_FRAME_COUNTER, 0xFF);
        ram_w16(obj + OBJ_ROUTINE, 4);
        Obj_SpritePosOnScreenTest(obj);
        Obj_LoadSprite(obj);
        return;
    }
    case 0x04: { /* loc_1E16: stand until the counter wraps, then wait a random time */
        uint8_t c = (uint8_t)((ram_u8(obj + OBJ_FRAME_COUNTER) + 1) & 0x3F);
        ram_w8(obj + OBJ_FRAME_COUNTER, c);
        if (c == 0) {
            UpdateRNGSeed();
            ram_w8(obj + OBJ_FRAME_COUNTER, (uint8_t)(ram_u32(RAM_RNG_SEED) & 0x3F));
            ram_w16(obj + OBJ_ROUTINE, 8);
        }
        npc_finish(obj, true);
        return;
    }
    case 0x08: { /* loc_1E3E: count down, then pick a direction */
        if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, 5)) {
            npc_finish(obj, true);
            return;
        }
        uint8_t c = (uint8_t)(ram_u8(obj + OBJ_FRAME_COUNTER) - 1);
        ram_w8(obj + OBJ_FRAME_COUNTER, c);
        if (c) {
            npc_finish(obj, true);
            return;
        }
        ram_w8(obj + NPC_DIR, (uint8_t)(UpdateRNGSeed() & 3));
        npc_try_step(obj);
        return;
    }
    case 0x0C:   /* loc_1EB4: walking one step */
        add16(obj + OBJ_X_POS, (int8_t)ram_u8(obj + NPC_STEP_DX));
        add16(obj + OBJ_Y_POS, (int8_t)ram_u8(obj + NPC_STEP_DY));
        ram_w8(obj + OBJ_FRAME_COUNTER, (uint8_t)(ram_u8(obj + OBJ_FRAME_COUNTER) - 1));
        if (ram_u8(obj + OBJ_FRAME_COUNTER) == 0) {
            UpdateRNGSeed();
            if (ram_u32(RAM_RNG_SEED) & 7) {
                ram_w16(obj + OBJ_ROUTINE, 0x10);   /* keep going the same way */
            } else {
                ram_w16(obj + OBJ_MAPPING_FRAME, 0);
                ram_w16(obj + OBJ_ROUTINE, 4);
            }
        }
        npc_finish(obj, true);
        return;
    case 0x10:   /* loc_1EF8 */
        ram_w16(obj + OBJ_ROUTINE, 8);
        npc_try_step(obj);
        return;
    default:
        return;
    }
}

/* ---- scripted townspeople ------------------------------------------------
 * Disasm: Obj_LandenMaia $1F42, Obj_Nobleman2 $1F0A, Obj_LandenDungeonGuard
 * $2014, Obj_Nobleman $22B4 and the steps they share (loc_203E ...
 * loc_210C). In a cutscene they wait for a given number of script lines
 * (event flag 2), then walk a path from the list at $3EE18; their
 * NPC_RANGE word is the path's offset there.
 *   path entry: n, dir   walk n * 8 frames in direction dir (even:
 *               index into the facing/step tables at $2400 and $23F6;
 *               0 = stand still); n < 0 ends the path
 */

#define ADDR_NPCWalkPaths    0x03EE18u   /* loc_3EE18 */
#define ADDR_NPCWalkFacing   0x002400u   /* loc_2400: {facing, frame step} */
#define ADDR_NPCWalkDeltas   0x0023F6u   /* loc_23F6: {dx, dy} */
#define ADDR_NoblemanSpots   0x00243Cu   /* loc_243C: {x, y} */
#define ADDR_SprMap_Guard    0x01FBE4u
#define WALK_DX              0x1E   /* word */
#define WALK_DY              0x20   /* word */
#define WALK_STEP            0x36   /* byte: mapping frame step */
#define EVENT_FLAG_CUTSCENE_STEPS 2
#define EVENT_FLAG_MAIA_KIDNAPPED 3

typedef enum Step {
    ST_ADVANCE, ST_WAIT_CUTSCENE, ST_WAIT_LINES, ST_WALK_READ, ST_WALK,
    ST_IDLE, ST_MAIA_INIT, ST_WAIT_KIDNAP, ST_VANISH,
} Step;

static uint8_t cutscene_lines(void) { return ram_u8(RAM_EVENT_FLAGS + EVENT_FLAG_CUTSCENE_STEPS); }

static void next_step(uint32_t obj) { add16(obj + OBJ_ROUTINE, 4); }

static void actor_draw(uint32_t obj) { npc_finish(obj, true); }

static void walk_move(uint32_t obj)   /* loc_20C4 */
{
    add16(obj + OBJ_X_POS, (int16_t)ram_u16(obj + WALK_DX));
    add16(obj + OBJ_Y_POS, (int16_t)ram_u16(obj + WALK_DY));
    if ((ram_u8(obj + OBJ_FRAME_COUNTER) & 7) == 0) {
        int step = ram_u8(obj + WALK_STEP);
        if (ram_u16(obj + OBJ_SPRITE_TYPE) == 0x10)
            step *= 2;
        add16(obj + OBJ_MAPPING_FRAME, step);
    }
    uint8_t c = (uint8_t)(ram_u8(obj + OBJ_FRAME_COUNTER) - 1);
    ram_w8(obj + OBJ_FRAME_COUNTER, c);
    if (c == 0) {
        add16(obj + OBJ_ROUTINE, -4);
        ram_w16(obj + OBJ_MAPPING_FRAME, 0);
    }
    actor_draw(obj);
}

static void walk_read(uint32_t obj)   /* loc_2066 */
{
    uint32_t p = ADDR_NPCWalkPaths + ram_u16(obj + NPC_RANGE);
    uint8_t n = bus_read8(p);
    if (n & 0x80) {
        add16(obj + OBJ_ROUTINE, 8);
        actor_draw(obj);
        return;
    }
    ram_w8(obj + OBJ_FRAME_COUNTER, (uint8_t)(n << 3));
    uint8_t dir = bus_read8(p + 1);
    if (dir)
        ram_w8(obj + OBJ_FACING_DIR, bus_read8(ADDR_NPCWalkFacing + dir));
    ram_w8(obj + WALK_STEP, bus_read8(ADDR_NPCWalkFacing + dir + 1u));
    ram_w16(obj + NPC_RANGE, (uint16_t)(p + 2 - ADDR_NPCWalkPaths));
    ram_w16(obj + WALK_DX, (uint16_t)(int16_t)(int8_t)bus_read8(ADDR_NPCWalkDeltas + dir));
    ram_w16(obj + WALK_DY, (uint16_t)(int16_t)(int8_t)bus_read8(ADDR_NPCWalkDeltas + dir + 1u));
    next_step(obj);
    walk_move(obj);
}

static void run_step(uint32_t obj, Step s, int lines)
{
    switch (s) {
    case ST_ADVANCE:   /* loc_203E */
        next_step(obj);
        actor_draw(obj);
        return;
    case ST_WAIT_CUTSCENE:   /* loc_204E */
        if (ram_btst(RAM_GLOBAL_STATUS_FLAGS, 2))
            next_step(obj);
        actor_draw(obj);
        return;
    case ST_WAIT_LINES:
        if (cutscene_lines() >= lines)
            next_step(obj);
        actor_draw(obj);
        return;
    case ST_WALK_READ: walk_read(obj); return;
    case ST_WALK:      walk_move(obj); return;
    case ST_IDLE:      actor_draw(obj); return;
    case ST_MAIA_INIT:   /* loc_1F70 */
        ram_w16(obj + OBJ_ART_TILE, 0x4000);
        next_step(obj);
        actor_draw(obj);
        return;
    case ST_WAIT_KIDNAP:   /* loc_1F9E */
        if (ram_u8(RAM_EVENT_FLAGS + EVENT_FLAG_MAIA_KIDNAPPED)) {
            next_step(obj);
            ram_w8(obj + OBJ_FRAME_COUNTER, 0);
        }
        actor_draw(obj);
        return;
    case ST_VANISH: {  /* loc_1FAE: blink for 32 frames, then go */
        uint8_t c = (uint8_t)((ram_u8(obj + OBJ_FRAME_COUNTER) + 1) & 0x1F);
        ram_w8(obj + OBJ_FRAME_COUNTER, c);
        if (c == 0)
            ram_w16(obj, 0);
        else if (!(c & 2))
            actor_draw(obj);
        return;
    }
    }
}

static void run_actor(uint32_t obj, const Step *steps, int count, int lines)
{
    int i = ram_u16(obj + OBJ_ROUTINE) / 4;
    if (i < count)
        run_step(obj, steps[i], lines);
}

void Obj_LandenMaia(uint32_t obj)
{
    static const Step steps[] = { ST_MAIA_INIT, ST_WAIT_CUTSCENE, ST_WAIT_LINES, ST_WALK_READ,
                                  ST_WALK, ST_WAIT_KIDNAP, ST_VANISH };
    if (ram_btst(obj, 5)) {
        Obj_SpritePosOnScreenTest(obj);
        return;
    }
    run_actor(obj, steps, 7, 1);
}

void Obj_Nobleman2(uint32_t obj)
{
    static const Step steps[] = { ST_ADVANCE, ST_WAIT_CUTSCENE, ST_WAIT_LINES, ST_WALK_READ,
                                  ST_WALK, ST_IDLE };
    run_actor(obj, steps, 6, 7);
}

void Obj_LandenDungeonGuard(uint32_t obj)
{
    static const Step steps[] = { ST_ADVANCE, ST_WAIT_CUTSCENE, ST_WALK_READ, ST_WALK, ST_IDLE };
    run_actor(obj, steps, 5, 0);
}

/* Obj_Nobleman: the two nobles who line up by the carpet once the wedding
 * starts, and turn into guards when the dragon comes. */
void Obj_Nobleman(uint32_t obj)
{
    if (!ram_btst(RAM_SCRIPT_FLAGS, 6) && ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, 5))
        Obj_CheckTalkedTo(obj);
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00:
        if (ram_btst(RAM_SCRIPT_FLAGS, 6))
            break;
        if (cutscene_lines()) {
            uint32_t spot = ADDR_NoblemanSpots + ram_u16(obj + NPC_RANGE);
            uint16_t x = bus_read16(spot);
            ram_w16(obj + OBJ_X_POS, x);
            ram_w16(obj + OBJ_Y_POS, bus_read16(spot + 2));
            ram_w8(obj + OBJ_FACING_DIR, x == 0x310 ? 1 : 3);
            next_step(obj);
        }
        break;
    case 0x04:
        if (ram_btst(RAM_SCRIPT_FLAGS, 6) || cutscene_lines() < 6)
            break;
        ram_w8(obj + OBJ_FACING_DIR, 0);
        ram_w32(obj + OBJ_MAPPINGS, ADDR_SprMap_Guard);
        next_step(obj);
        UpdateSFX(0xBD);
        break;
    default:
        break;
    }
    actor_draw(obj);
}

/* Obj_LandenDungnLena ($12130): Lena on the other side of Rhys's bars.
 * Talking to her (from inside the cell, 16 px below her) starts the
 * portrait conversation; then she walks to the door and opens it. */
#define EVENT_FLAG_MEETING_LENA 5
#define LENA_PATH  0x54   /* loc_3EE6C - loc_3EE18 */

void Obj_LandenDungnLena(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00:
        ram_w32(obj + OBJ_MAPPINGS, ADDR_SprMap_Lena);
        ram_w16(obj + OBJ_SPRITE_TYPE, 8);
        ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        ram_w16(obj + OBJ_MAPPING_FRAME, 0);
        ram_w16(obj + OBJ_ART_TILE, 0x4000);
        ram_w8(obj + NPC_TALK_ID, 4);
        ram_w8(obj + OBJ_FACING_DIR, 0xFF);
        ram_w16(obj + OBJ_X_POS, 0x2F0);
        ram_w16(obj + OBJ_Y_POS, 0x208);
        ram_w16(obj + OBJ_SCRIPT_OFFS, ADDR_ScriptLenaPrison - ADDR_GameScript);
        next_step(obj);
        Obj_SpritePosOnScreenTest(obj);
        Obj_LoadSprite(obj);
        return;
    case 0x04:
        if (ram_btst(obj, 5)) {
            Obj_SpritePosOnScreenTest(obj);
            return;
        }
        add16(obj + OBJ_Y_POS, -0x10);
        if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, 5) && Obj_CheckTalkedTo(obj)) {
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_3, 1);   /* portrait conversation */
            ram_w8(RAM_EVENT_FLAGS + EVENT_FLAG_MEETING_LENA, 0xFF);
            ram_w16(obj + OBJ_FRAME_COUNTER, 0);
            next_step(obj);
            ram_w16(obj + NPC_RANGE, LENA_PATH);
        }
        add16(obj + OBJ_Y_POS, 0x10);
        actor_draw(obj);
        return;
    case 0x08: walk_read(obj); return;
    case 0x0C: walk_move(obj); return;
    default:   actor_draw(obj); return;
    }
}

/* ---- Shusoran: Lyle turns on Rhys ----------------------------------------- */

#define RAM_BATTLE_FLAGS     0xFFFFD00Au   /* bit 0: a story battle */
#define RAM_SCRIPTED_BATTLE  0xFFFFD31Cu   /* which one (times 16) */
#define RAM_PORTRAIT_LEFT    0xFFFFD122u
#define RAM_PORTRAIT_RIGHT   0xFFFFD123u
#define LYLE_PATH            0x5E          /* loc_3EE76 - loc_3EE18 */

/* loc_1249E: Lyle walks up beside Rhys; talking to him starts story
 * battle 0, then a few more lines, and he goes (the two cells of
 * collision he left behind are cleared). */
void Obj_ShusoranLyle(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00:
        ram_w32(obj + OBJ_MAPPINGS, 0x01E00A);
        ram_w16(obj + OBJ_SPRITE_TYPE, 8);
        ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        ram_w16(obj + OBJ_MAPPING_FRAME, 0);
        ram_w16(obj + OBJ_ART_TILE, 0x4000);
        ram_w8(obj + OBJ_FACING_DIR, 0xFF);
        ram_w16(obj + OBJ_X_POS, (uint16_t)(ram_u16(RAM_PRIMARY_OBJ_TABLE + 0x200 + OBJ_X_POS) - 0x40));
        ram_w16(obj + OBJ_Y_POS, ram_u16(RAM_PRIMARY_OBJ_TABLE + 0x200 + OBJ_Y_POS));
        if (Rando_People()) {   /* the port: nobody may be in slot 3, so from where the last of four would stand */
            ram_w16(obj + OBJ_X_POS, (uint16_t)(ram_u16(RAM_MAP_CONTROLS + OBJ_X_POS) - 0x40));
            ram_w16(obj + OBJ_Y_POS, (uint16_t)(ram_u16(RAM_MAP_CONTROLS + OBJ_Y_POS) + 0x30));
        }
        ram_w16(obj + OBJ_SCRIPT_OFFS, 0x26BB6 - ADDR_GameScript);
        ram_w16(obj + NPC_RANGE, LYLE_PATH);
        ram_w8(obj + NPC_TALK_ID, 3);
        next_step(obj);
        Obj_SpritePosOnScreenTest(obj);
        Obj_LoadSprite(obj);
        return;
    case 0x04: walk_read(obj); return;
    case 0x08:
        if (ram_u16(obj + OBJ_Y_POS) > 0x148) {
            walk_move(obj);
            return;
        }
        ram_w16(obj + OBJ_Y_POS, 0x148);
        next_step(obj);
        /* fall through */
    case 0x0C:
        ram_w8(obj + OBJ_FACING_DIR, 0xFF);
        next_step(obj);
        /* fall through */
    case 0x10:
        if (ram_btst(obj, 5)) {
            Obj_SpritePosOnScreenTest(obj);
            return;
        }
        if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, 5) && Obj_CheckTalkedTo(obj)) {
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_3, 1);   /* conversation, then the battle */
            ram_bset(RAM_BATTLE_FLAGS, 0);
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 1);
            ram_w16(RAM_SCRIPTED_BATTLE, 0);
            next_step(obj);
        }
        break;
    case 0x14:   /* after the battle */
        if (ram_btst(RAM_BATTLE_FLAGS, 0))
            break;
        Rando_BossBeaten(RANDO_LYLE);
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_3, 1);
        ram_w8(RAM_PORTRAIT_LEFT, 0);
        ram_w8(RAM_PORTRAIT_RIGHT, ram_u8(obj + NPC_TALK_ID));
        ram_w16(RAM_SCRIPT_OFFSET, 0x26BE8 - ADDR_GameScript);
        ram_w8(obj + OBJ_FRAME_COUNTER, 0);
        next_step(obj);
        break;
    default: {
        uint8_t c = (uint8_t)((ram_u8(obj + OBJ_FRAME_COUNTER) + 1) & 7);
        ram_w8(obj + OBJ_FRAME_COUNTER, c);
        if (c)
            break;
        ram_w32(RAM_OBJ_COLLISION_DATA + 0x5E4, 0);
        ram_w32(RAM_OBJ_COLLISION_DATA + 0x624, 0);
        ram_w16(obj, 0);
        return;
    }
    }
    Obj_SpritePosOnScreenTest(obj);
    Obj_SetCollisionData(obj);
    Obj_LoadSprite(obj);
}

/* loc_125D2: a guard who stands in the way meanwhile. */
void Obj_ShusoranGuard(uint32_t obj)
{
    if (ram_u16(obj + OBJ_ROUTINE) == 0) {
        ram_w32(obj + OBJ_MAPPINGS, ADDR_SprMap_Guard);
        ram_w16(obj + OBJ_SPRITE_TYPE, 0x10);
        ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        ram_w16(obj + OBJ_MAPPING_FRAME, 0);
        ram_w16(obj + NPC_RANGE, 0);
        ram_w16(obj + OBJ_ART_TILE, 0x6000);
        ram_w16(obj + OBJ_FACING_DIR, 0);
        ram_w16(obj + OBJ_X_POS, 0x1F0);
        ram_w16(obj + OBJ_Y_POS, 0x170);
        ram_w16(obj + OBJ_SCRIPT_OFFS, 0x26364 - ADDR_GameScript);
        next_step(obj);
        Obj_SpritePosOnScreenTest(obj);
        Obj_LoadSprite(obj);
        return;
    }
    if (ram_btst(obj, 5)) {
        Obj_SpritePosOnScreenTest(obj);
        return;
    }
    if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, 5))
        Obj_CheckTalkedTo(obj);
    Obj_SpritePosOnScreenTest(obj);
    Obj_SetCollisionData(obj);
    Obj_LoadSprite(obj);
}

/* ---- shopkeepers and townspeople who come and go -------------------------- */

#define ADDR_ShopsInventoryData  0x03EEBEu   /* 5 bytes per shop */
#define RAM_SHOP_ID              0xFFFFD02Au
#define RAM_SHOP_ITEMS           0xFFFFD068u   /* 5 words: item * 16, or -1 */
#define EVENT_FLAG_LANDEN_PRISON   4
#define EVENT_FLAG_PRISON_BREAKOUT 7

/* Obj_Shopkeeper ($2248): talking to them across the counter opens the
 * shop; the low byte of the script word is the shop's number. (dy, dx) is
 * where the player has to stand, from the shopkeeper. */
static void shopkeeper(uint32_t obj, int dy, int dx)
{
    if (ram_btst(obj, 5)) {
        Obj_SpritePosOnScreenTest(obj);
        return;
    }
    if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, 5) && faced_at(obj, dy, dx)) {
        ram_bclr(RAM_GLOBAL_STATUS_FLAGS_3, 5);
        uint16_t shop = ram_u16(obj + OBJ_SCRIPT_OFFS);
        ram_w16(RAM_SHOP_ID, shop);
        uint32_t list = ADDR_ShopsInventoryData + (shop & 0xFF) * 5u;
        for (uint32_t i = 0; i < 5; i++) {
            uint8_t item = bus_read8(list + i);
            ram_w16(RAM_SHOP_ITEMS + i * 2, item == 0xFF ? 0xFFFF : (uint16_t)(item << 4));
        }
        Rando_StockShop(shop & 0xFF, RAM_SHOP_ITEMS);   /* the port's Randomizer */
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_3, 4);   /* shop screen */
    }
    actor_draw(obj);
}

void Obj_Shopkeeper(uint32_t obj) { shopkeeper(obj, 0x10, 0); }

/* loc_2242: one spoken to from up and to the left (unused, it seems). */
void Obj_ShopkeeperAside(uint32_t obj) { shopkeeper(obj, -16, -24); }

/* While Rhys is on the run, the technique store is closed to him. */
static bool away_during_escape(void)
{
    return ram_u16(RAM_GENERATION_INDEX) != 0 ||
           (ram_u8(RAM_EVENT_FLAGS + EVENT_FLAG_LANDEN_PRISON) &&
            !ram_u8(RAM_EVENT_FLAGS + EVENT_FLAG_PRISON_BREAKOUT));
}

void Obj_LandenTechDistributor(uint32_t obj)   /* $2118 */
{
    if (away_during_escape()) {
        ram_w16(obj, 0);
        return;
    }
    ram_w32(obj + OBJ_UPDATE_ADDR, ADDR_Obj_Shopkeeper);
    Obj_Shopkeeper(obj);
}

void Obj_LandenTechYoungWoman(uint32_t obj)   /* $2220 */
{
    if (away_during_escape()) {
        ram_w16(obj, 0);
        return;
    }
    ram_w32(obj + OBJ_UPDATE_ADDR, ADDR_Obj_BaseNPC);
    Obj_BaseNPC(obj);
}

/* ---- townspeople who only appear in some generations ----------------------
 * Disasm $1C44-$2242: each checks the generation (or a story flag) once,
 * then either leaves for good or turns into an ordinary townsperson or
 * shopkeeper. */

#define EVENT_FLAG_YAATA_BOAT          0x0A
#define EVENT_FLAG_AYN_QUEST_START2    0x22
#define EVENT_FLAG_AYN_SHUSORAN_BOAT2  0x24
#define EVENT_FLAG_SARI_JOINED         0x29
#define EVENT_FLAG_NIAL_QUEST_START2   0x42
#define EVENT_FLAG_CRYS_QUEST_START2   0x81
#define EVENT_FLAG_RULAKIR_DEFEATED    0xE8
#define GEN_RHYS 0
#define GEN_AYN  1
#define GEN_NIAL 2
#define GEN_SEAN 3

static uint16_t generation(void) { return ram_u16(RAM_GENERATION_INDEX); }
static bool flag(uint8_t f) { return ram_u8(RAM_EVENT_FLAGS + f) != 0; }

static void become_npc(uint32_t obj)
{
    ram_w32(obj + OBJ_UPDATE_ADDR, ADDR_Obj_BaseNPC);
    Obj_BaseNPC(obj);
}

static void become_shopkeeper(uint32_t obj)
{
    ram_w32(obj + OBJ_UPDATE_ADDR, ADDR_Obj_Shopkeeper);
    Obj_Shopkeeper(obj);
}

static void npc_if(uint32_t obj, bool here)
{
    if (here) become_npc(obj);
    else ram_w16(obj, 0);
}

static void shopkeeper_if(uint32_t obj, bool here)
{
    if (here) become_shopkeeper(obj);
    else ram_w16(obj, 0);
}

void Obj_UpstairsYoungWoman(uint32_t obj)  { npc_if(obj, generation() == GEN_RHYS); }   /* $1D3C */
void Obj_ChildUpstairs(uint32_t obj)       { npc_if(obj, generation() >= GEN_SEAN); }   /* $1D4C */
void Obj_WrenCaveGuard(uint32_t obj)       { npc_if(obj, generation() == GEN_NIAL); }   /* $1D70 */
void Obj_LandenAquaticaPassageGuard(uint32_t obj)   /* $1D5E */
{
    npc_if(obj, generation() == GEN_AYN || generation() == GEN_NIAL);
}
/* $2160-$219C: the Lensol castle guards (the men of Endora), one for each
 * of the last four generations. */
void Obj_LensolCastleGuard1(uint32_t obj)  { npc_if(obj, generation() == GEN_SEAN); }
void Obj_LensolCastleGuard2(uint32_t obj)  { npc_if(obj, generation() == GEN_SEAN + 1); }
void Obj_LensolCastleGuard3(uint32_t obj)  { npc_if(obj, generation() == GEN_SEAN + 2); }
void Obj_LensolCastleGuard4(uint32_t obj)  { npc_if(obj, generation() == GEN_SEAN + 3); }
void Obj_CilleRobedMan(uint32_t obj)       { npc_if(obj, generation() < GEN_SEAN); }    /* $21B4 */

void Obj_LashuteNoble(uint32_t obj)   /* $21C8: stays an NPC under this address */
{
    if (flag(EVENT_FLAG_RULAKIR_DEFEATED))
        ram_w16(obj, 0);
    else
        Obj_BaseNPC(obj);
}

/* Obj_CilleMaia ($1D8C): Maia waiting in Cille, drawn with palette line 2. */
void Obj_CilleMaia(uint32_t obj)
{
    ram_w16(obj + OBJ_ART_TILE, 0x4000);
    become_npc(obj);
}

void Obj_CilleShusoranShopkeeper(uint32_t obj)   /* $213A */
{
    shopkeeper_if(obj, !(generation() == GEN_AYN && flag(EVENT_FLAG_AYN_SHUSORAN_BOAT2)) &&
                       generation() < GEN_SEAN);
}
void Obj_AynSariShopkeeper(uint32_t obj)   /* loc_21D2 */
{
    shopkeeper_if(obj, !(generation() == GEN_AYN && !flag(EVENT_FLAG_SARI_JOINED)));
}
void Obj_LaterShopkeeper(uint32_t obj)   /* loc_21EE */
{
    shopkeeper_if(obj, generation() != GEN_AYN && generation() != GEN_NIAL);
}
void Obj_FortuneTeller(uint32_t obj) { shopkeeper_if(obj, generation() == GEN_RHYS); }   /* $220C */

/* The guards who walk off when Ayn's or Nial's quest starts in a castle. */
void Obj_CilleAynGuard(uint32_t obj)   /* $1FE4 */
{
    if (ram_u16(obj + OBJ_ROUTINE) == 0 && flag(EVENT_FLAG_AYN_QUEST_START2)) {
        ram_w16(obj, 0);
        return;
    }
    static const Step steps[] = { ST_ADVANCE, ST_WAIT_CUTSCENE, ST_WALK_READ, ST_WALK };
    run_actor(obj, steps, 4, 0);
}

void Obj_LandenNialGuard(uint32_t obj)   /* $1FC8 */
{
    uint16_t r = ram_u16(obj + OBJ_ROUTINE);
    if ((r == 0 && flag(EVENT_FLAG_NIAL_QUEST_START2)) || r == 0x10) {
        ram_w16(obj, 0);
        return;
    }
    static const Step steps[] = { ST_ADVANCE, ST_WAIT_CUTSCENE, ST_WALK_READ, ST_WALK };
    run_actor(obj, steps, 4, 0);
}

void Obj_LandenCrysGuard(uint32_t obj)   /* $2000 */
{
    if (flag(EVENT_FLAG_CRYS_QUEST_START2)) {
        ram_w16(obj, 0);
        return;
    }
    ram_w32(obj + OBJ_UPDATE_ADDR, ADDR_Obj_LandenDungeonGuard);
    Obj_LandenDungeonGuard(obj);
}

/* Obj_KingQueen ($1CDA): a king or queen on the throne. Talking opens the
 * portrait conversation; the script word's partner word gives the
 * background (high byte) and the two portraits (low byte, a nibble each). */
void Obj_KingQueen(uint32_t obj)
{
    if (ram_btst(obj, 5)) {
        Obj_SpritePosOnScreenTest(obj);
        return;
    }
    if (ram_u16(obj + OBJ_ROUTINE) == 0) {
        npc_wander(obj);   /* loc_1DD6: sets up, then routine 4 */
        return;
    }
    if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, 5) && Obj_CheckTalkedTo(obj)) {
        uint16_t w = ram_u16(obj + NPC_RANGE);
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_3, 1);   /* portrait conversation */
        ram_bset(0xFFFFD008u, 2);
        ram_w16(0xFFFFD158u, (uint16_t)(w >> 8));
        ram_w8(0xFFFFD122u, (uint8_t)((w >> 4) & 0xF));
        ram_w8(0xFFFFD123u, (uint8_t)(w & 0xF));
        ram_w16(RAM_SCRIPT_OFFSET, ram_u16(obj + OBJ_SCRIPT_OFFS));
    }
    npc_finish(obj, true);
}

void Obj_YaataOldManDone(uint32_t obj);

/* Obj_YaataOldMan ($1C44): in Rhys's time, once Rhys has company, the old
 * man of Yaata ferries the party across to the Landen side. */
#define ADDR_YaataOldMan_Talked   0x001C92u
#define ADDR_YaataOldMan_Ferry    0x001C9Cu
#define ADDR_YaataOldMan_Done     0x001CD2u

void Obj_YaataOldMan(uint32_t obj)
{
    if (generation() != GEN_RHYS) {
        ram_w16(obj, 0);
        return;
    }
    if (Rando_People() ? !Rando_Met("Mieu") : ram_u16(RAM_PARTY_MEMBERS_NUM) == 0) {
        become_npc(obj);
        return;
    }
    if (ram_btst(obj, 5)) {
        Obj_SpritePosOnScreenTest(obj);
        return;
    }
    if (ram_btst(RAM_SCRIPT_FLAGS, 6)) {
        npc_finish(obj, true);
        return;
    }
    if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, 5) && Obj_CheckTalkedTo(obj))
        ram_w32(obj + OBJ_UPDATE_ADDR, ADDR_YaataOldMan_Talked);
    npc_wander(obj);
}

void Obj_YaataOldManTalked(uint32_t obj)   /* loc_1C92: his words come first */
{
    ram_w32(obj + OBJ_UPDATE_ADDR, ADDR_YaataOldMan_Ferry);
    Obj_YaataOldManDone(obj);
}

void Obj_YaataOldManFerry(uint32_t obj)   /* loc_1C9C */
{
    ram_w16(RAM_SCENE_ID_SAVED, 0);   /* the Landen world map */
    ram_w16(RAM_SCENE_X_POS, 0x710);
    ram_w16(RAM_SCENE_Y_POS, 0x320);
    ram_w8(RAM_SCREEN_X_POS, 0x30);
    ram_w8(RAM_SCREEN_Y_POS, 0x11);
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 4);   /* reload the scene */
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_3, 0);   /* objects and events wait */
    ram_w32(obj + OBJ_UPDATE_ADDR, ADDR_YaataOldMan_Done);
    ram_w8(RAM_EVENT_FLAGS + EVENT_FLAG_YAATA_BOAT, 0xFF);
    Obj_YaataOldManDone(obj);
}

void Obj_YaataOldManDone(uint32_t obj)   /* loc_1CD2 */
{
    Obj_SpritePosOnScreenTest(obj);
    Obj_LoadSprite(obj);
}

/* Obj_CilleKing ($127D6): the king of Cille calls Rhys a spy and fights
 * him (scripted battle 1). Beaten, he yields, and Rhys must choose a
 * bride. */
#define CILLE_KING_SCRIPT     (0x0265FEu - ADDR_GameScript)
#define CILLE_KING_YIELDS     (0x026652u - ADDR_GameScript)
#define EVENT_FLAG_CILLE_KING_DEFEATED 0x14
#define SCRIPTED_BATTLE_CILLE_KING     0x10

void Obj_CilleKing(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00:
        if (Rando_NotHere(0) || Rando_EraWed(0)) {   /* beaten, and married since */
            ram_w16(obj, 0);
            return;
        }
        ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        ram_w16(obj + OBJ_SCRIPT_OFFS, (uint16_t)CILLE_KING_SCRIPT);
        ram_w16(obj + NPC_RANGE, 0x5E);
        ram_w8(obj + NPC_TALK_ID, 3);
        ram_w16(obj + OBJ_ROUTINE, 4);
        Obj_SpritePosOnScreenTest(obj);
        Obj_LoadSprite(obj);
        return;
    case 0x04:
        if (ram_btst(obj, 5)) {
            Obj_SpritePosOnScreenTest(obj);
            return;
        }
        if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, 5) && Obj_CheckTalkedTo(obj)) {
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 2);   /* his words */
            ram_bset(0xFFFFD00Au, 0);                 /* then a story battle */
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 1);
            ram_w16(0xFFFFD31Cu, SCRIPTED_BATTLE_CILLE_KING);
            ram_w16(obj + OBJ_ROUTINE, 8);
        }
        break;
    case 0x08:
        if (ram_btst(0xFFFFD00Au, 0))   /* still fighting */
            break;
        Rando_BossBeaten(RANDO_CILLE_KING);
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 2);
        ram_w8(0xFFFFD122u, 0);
        ram_w8(0xFFFFD123u, ram_u8(obj + NPC_TALK_ID));
        ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)CILLE_KING_YIELDS);
        ram_w8(obj + OBJ_FRAME_COUNTER, 0);
        ram_w16(obj + OBJ_ROUTINE, 0x0C);
        ram_w8(RAM_EVENT_FLAGS + EVENT_FLAG_CILLE_KING_DEFEATED, 0xFF);
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_4, 3);   /* choosing a bride */
        break;
    default:
        break;
    }
    npc_finish(obj, true);
}

/* Obj_TechnaDungnOldMan ($13108): in Ayn's time, an old man in the Techna
 * dungeon. Spoken to, he walks aside (path $74 of the walk list); once the
 * Azura spaceship has been boarded he already stands aside. */
#define ADDR_SprMap_LayaTempleOldMan 0x01FC2Cu
#define EVENT_FLAG_AZURA_SPACESHIP_BOARD 0x30

void Obj_TechnaDungnOldMan(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00:
        if (generation() != GEN_AYN) {
            ram_w16(obj, 0);
            return;
        }
        ram_w32(obj + OBJ_MAPPINGS, ADDR_SprMap_LayaTempleOldMan);
        ram_w16(obj + OBJ_SPRITE_TYPE, 0x10);
        ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        ram_w16(obj + OBJ_MAPPING_FRAME, 0);
        ram_w16(obj + OBJ_ART_TILE, 0x6000);
        ram_w8(obj + OBJ_FACING_DIR, 0);
        ram_w16(obj + OBJ_X_POS, 0x110);
        ram_w16(obj + OBJ_Y_POS, 0x278);
        ram_w16(obj + OBJ_SCRIPT_OFFS, (uint16_t)(0x028E18 - ADDR_GameScript));
        if (flag(EVENT_FLAG_AZURA_SPACESHIP_BOARD)) {
            ram_w16(obj + OBJ_X_POS, 0x110 - 0x20);
            ram_w16(obj + OBJ_ROUTINE, 0x10);
            actor_draw(obj);
            return;
        }
        ram_w16(obj + OBJ_ROUTINE, 4);
        Obj_SpritePosOnScreenTest(obj);
        Obj_LoadSprite(obj);
        return;
    case 0x04:
        if (ram_btst(obj, 5)) {
            Obj_SpritePosOnScreenTest(obj);
            return;
        }
        if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, 5) && Obj_CheckTalkedTo(obj)) {
            ram_w16(obj + OBJ_FRAME_COUNTER, 0);
            ram_w16(obj + OBJ_ROUTINE, 8);
            ram_w16(obj + NPC_RANGE, 0x74);   /* loc_3EE8C */
        }
        actor_draw(obj);
        return;
    case 0x08: walk_read(obj); return;
    case 0x0C: walk_move(obj); return;
    default:
        if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, 5))
            Obj_CheckTalkedTo(obj);
        actor_draw(obj);
        return;
    }
}

/* Obj_AzuraSiren ($131E4): the cyborg Siren guarding Azura. Spoken to, she
 * fights (scripted battle 3); beaten, she talks, and Ayn's quest ends with
 * the choice of a bride. */
#define ADDR_SprMap_MiunSirenAlair 0x01FC44u
#define EVENT_FLAG_AYN_QUEST_END   0x34

void Obj_AzuraSiren(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00:
        if (Rando_NotHere(GEN_AYN) || Rando_EraWed(1)) {   /* beaten, and married since */
            ram_w16(obj, 0);
            return;
        }
        ram_w32(obj + OBJ_MAPPINGS, ADDR_SprMap_MiunSirenAlair);
        ram_w16(obj + OBJ_SPRITE_TYPE, 0x10);
        ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        ram_w16(obj + OBJ_MAPPING_FRAME, 0);
        ram_w16(obj + OBJ_ART_TILE, 0x4000);
        ram_w8(obj + OBJ_FACING_DIR, 2);
        ram_w16(obj + OBJ_X_POS, 0x630);
        ram_w16(obj + OBJ_Y_POS, 0x218);
        ram_w16(obj + OBJ_SCRIPT_OFFS, (uint16_t)(0x028F9C - ADDR_GameScript));
        ram_w8(obj + NPC_TALK_ID, 2);
        ram_w16(obj + OBJ_ROUTINE, 4);
        Obj_SpritePosOnScreenTest(obj);
        Obj_LoadSprite(obj);
        return;
    case 0x04:
        if (ram_btst(obj, 5)) {
            Obj_SpritePosOnScreenTest(obj);
            return;
        }
        if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, 5) && Obj_CheckTalkedTo(obj)) {
            ram_w8(0xFFFFD122u, 0);
            ram_w8(0xFFFFD123u, 2);
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_3, 1);
            ram_bset(0xFFFFD008u, 2);
            ram_w16(0xFFFFD158u, 9);
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_4, 2);
            ram_bset(0xFFFFD00Au, 0);
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 1);
            ram_w16(0xFFFFD31Cu, 0x30);
            ram_w16(obj + OBJ_ROUTINE, 8);
        }
        break;
    case 0x08:
        if (ram_btst(0xFFFFD00Au, 0))
            break;
        Rando_BossBeaten(RANDO_SIREN);
        ram_w8(0xFFFFD122u, 0);
        ram_w8(0xFFFFD123u, 2);
        ram_bset(0xFFFFD009u, 4);   /* the bride screen follows: no field in between */
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_3, 1);
        ram_bset(0xFFFFD008u, 2);
        ram_w16(0xFFFFD158u, 9);
        ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)(0x029084 - ADDR_GameScript));
        ram_w8(obj + OBJ_FRAME_COUNTER, 0);
        ram_w16(obj + OBJ_ROUTINE, 0x0C);
        break;
    default:
        if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, 1))
            break;
        ram_w16(obj, 0);
        ram_bset(0xFFFFD009u, 5);
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_4, 3);   /* choosing a bride */
        ram_w8(RAM_EVENT_FLAGS + EVENT_FLAG_AYN_QUEST_END, 0xFF);
        return;
    }
    npc_finish(obj, true);
}

/* Obj_NewMotaOldMan ($14448, NPC type $74): the old man of New Mota. Talking
 * to him takes the party to a space scene: $30 picks which (stored at
 * $D124 for the space screen, see space.c). */
#define RAM_SPACE_SCENE_ID  0xFFFFD124u

void Obj_NewMotaOldMan(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0:   /* loc_14458 */
        ram_w8(obj + 0x0C, 0xFF);
        ram_w16(obj + OBJ_ROUTINE, 4);
        Obj_SpritePosOnScreenTest(obj);
        Obj_LoadSprite(obj);
        return;
    case 4:   /* loc_14476 */
        if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, 5) && Obj_CheckTalkedTo(obj)) {
            ram_bclr(0xFFFFC001u, 6);
            ram_bclr(RAM_GLOBAL_STATUS_FLAGS_2, 2);   /* no script */
            ram_bset(RAM_GLOBAL_STATUS_FLAGS, 0);     /* to the space screen */
            ram_w16(0xFFFFC002u, 4);
            ram_w16(RAM_SPACE_SCENE_ID, ram_u16(obj + 0x30));
        }
        Obj_SpritePosOnScreenTest(obj);
        Obj_SetCollisionData(obj);
        Obj_LoadSprite(obj);
        return;
    default:
        return;
    }
}
