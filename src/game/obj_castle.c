/*
 * obj_castle.c - the gates and gate walls of the castles (disasm:
 * Obj_CastleGateWalls..7 $279E-$2938, Obj_CastleGate..16 $2976-$2CC2,
 * with their shared helpers loc_2D06 and loc_2D44).
 *
 * They are all the same kind of object: a large sprite at a fixed spot,
 * some drawn in front of the party (loc_5056). Some also keep a few cells
 * of the collision map blocked every frame, so the party cannot walk
 * through a closed gate (four cells set to $80) or the gate's posts (a six
 * cell pattern). The original has one routine per object; here they are
 * one table.
 */
#include <stddef.h>
#include "game.h"

typedef enum GateKind { GATE_STATIC, GATE_BLOCKS, GATE_POSTS } GateKind;

typedef struct CastleGate {
    uint32_t addr;      /* the original object routine */
    uint16_t x, y;
    uint32_t mappings;
    bool     in_front;  /* first frame (static ones: every frame) via loc_5056 */
    GateKind kind;
    uint8_t  cells;     /* offset into the cell table at $2D88 */
    uint8_t  pattern;   /* offset into the post pattern at $2DA8 */
} CastleGate;

#define MAP_WALL   0x020754u   /* loc_20754 */
#define MAP_GATE_A 0x02076Eu   /* loc_2076E */
#define MAP_GATE_B 0x020788u   /* loc_20788 */
#define ADDR_GateCells    0x002D88u   /* {row offset, column} */
#define ADDR_GatePattern  0x002DA8u

static const CastleGate k_gates[] = {
    { 0x279E, 0x280, 0x0E0, MAP_WALL,   false, GATE_POSTS,  0x04, 0 },  /* Obj_CastleGateWalls */
    { 0x27E4, 0x280, 0x380, MAP_WALL,   false, GATE_POSTS,  0x08, 0 },
    { 0x282A, 0x480, 0x0E0, MAP_WALL,   false, GATE_POSTS,  0x10, 0 },
    { 0x2870, 0x480, 0x380, MAP_WALL,   false, GATE_POSTS,  0x14, 0 },
    { 0x28B6, 0x280, 0x360, MAP_WALL,   false, GATE_POSTS,  0x08, 0 },
    { 0x28FC, 0x180, 0x380, MAP_WALL,   false, GATE_STATIC, 0,    0 },
    { 0x2930, 0x480, 0x0C0, MAP_WALL,   false, GATE_POSTS,  0x1C, 0 },  /* ...Walls7 */
    { 0x2976, 0x280, 0x0C0, MAP_GATE_A, true,  GATE_STATIC, 0,    0 },  /* Obj_CastleGate */
    { 0x29AA, 0x280, 0x0E0, MAP_GATE_A, false, GATE_BLOCKS, 0x00, 0 },
    { 0x29EE, 0x280, 0x0C0, MAP_GATE_B, true,  GATE_STATIC, 0,    0 },
    { 0x2A22, 0x280, 0x0E0, MAP_GATE_B, false, GATE_BLOCKS, 0x00, 0 },
    { 0x2A66, 0x280, 0x360, MAP_GATE_A, true,  GATE_STATIC, 0,    0 },
    { 0x2A9A, 0x280, 0x360, MAP_GATE_B, true,  GATE_STATIC, 0,    0 },
    { 0x2ACE, 0x280, 0x380, MAP_GATE_B, true,  GATE_BLOCKS, 0x0C, 0 },
    { 0x2B12, 0x480, 0x0C8, MAP_GATE_B, true,  GATE_STATIC, 0,    0 },
    { 0x2B46, 0x480, 0x380, MAP_GATE_B, true,  GATE_BLOCKS, 0x18, 0 },
    { 0x2B8A, 0x480, 0x360, MAP_GATE_B, true,  GATE_STATIC, 0,    0 },
    { 0x2BBE, 0x280, 0x340, MAP_GATE_A, true,  GATE_STATIC, 0,    0 },
    { 0x2BF2, 0x280, 0x360, MAP_GATE_A, true,  GATE_STATIC, 0,    0 },
    { 0x2C26, 0x180, 0x360, MAP_GATE_A, true,  GATE_STATIC, 0,    0 },
    { 0x2C5A, 0x480, 0x0A8, MAP_GATE_A, true,  GATE_STATIC, 0,    0 },
    { 0x2C8E, 0x480, 0x360, MAP_GATE_A, true,  GATE_STATIC, 0,    0 },
    { 0x2CC2, 0x280, 0x380, MAP_GATE_A, true,  GATE_BLOCKS, 0x0C, 0 },  /* Obj_CastleGate16 */
};

const CastleGate *castle_gate(uint32_t addr)
{
    for (unsigned i = 0; i < sizeof(k_gates) / sizeof(k_gates[0]); i++)
        if (k_gates[i].addr == addr)
            return &k_gates[i];
    return NULL;
}

/* loc_2D06 / loc_2D44: keep the gate's cells blocked in the collision map. */
static void block_cells(const CastleGate *g)
{
    uint32_t t = ADDR_GateCells + g->cells;
    uint32_t row = RAM_OBJ_COLLISION_DATA + bus_read16(t);
    uint16_t col = bus_read16(t + 2);
    int n = g->kind == GATE_BLOCKS ? 4 : 6;
    for (int i = 0; i < n; i++, col = (uint16_t)((col + 1) & 0x3F))
        ram_w8(row + col, g->kind == GATE_BLOCKS ? 0x80 : bus_read8(ADDR_GatePattern + g->pattern + (uint32_t)i));
}

void Obj_CastleGate(uint32_t obj)
{
    const CastleGate *g = castle_gate(ram_u32(obj + OBJ_UPDATE_ADDR));
    if (!g)
        return;
    if (ram_u16(obj + OBJ_ROUTINE) == 0) {
        ram_w16(obj + OBJ_X_POS, g->x);
        ram_w16(obj + OBJ_Y_POS, g->y);
        ram_w16(obj + OBJ_SPRITE_TYPE, 0x14);
        ram_w16(obj + OBJ_ART_TILE, 0x4000);
        ram_w32(obj + OBJ_MAPPINGS, g->mappings);
        if (g->kind != GATE_STATIC)
            ram_w16(obj + OBJ_ROUTINE, 4);
        Obj_SpritePosOnScreenTest(obj);
        if (g->in_front)
            Obj_LoadSpriteInFront(obj);
        else
            Obj_LoadSprite(obj);
        return;
    }
    if (ram_btst(obj, 5)) {   /* off screen */
        Obj_SpritePosOnScreenTest(obj);
        return;
    }
    block_cells(g);
    Obj_SpritePosOnScreenTest(obj);
    Obj_LoadSprite(obj);
}
