/*
 * battle_objs.c - the objects that take part in a battle:
 *
 *  - Obj_BattleCharacter ($4CC8): what the party members' map objects
 *    become during a battle. Each round they put themselves in the turn
 *    lists and work out which weapons they attack with (loc_D748).
 *  - The enemies (EnemyObjOffset $55D4: one entry per kind). Every kind
 *    starts the same way: front-row enemies are sprites that jump in
 *    (loc_50DC ... loc_51B2), back-row enemies are pictures drawn into
 *    plane A that rise from below (loc_5206 ... loc_538C). After that each
 *    kind has its own attack animation.
 *  - The weapon effects (WeaponObjPtrs $CC64, Obj_BattleWeapon $18382).
 *  - The target cursors (loc_C9C2, loc_C9E6, loc_CA7A).
 *
 * Enemy object fields ($40 bytes, tertiary table):
 *   $0C start delay / animation timer  $0D sub-timer  $1E/$20 jump speed
 *   $22 mapping frame  $24 speed  $25 bit 7 attack, bit 6 take a hit (set by
 *   battle.c)  $26 animation state  $28/$29 picture size in cells (back
 *   row)  $2A 1 = back row  $2B group  $2C index in the battle  $2D index in
 *   its group  $2E position (bit in $FFFFD102)  $30 power  $32 HP
 *   $34 name  $38 picture (back row)  $3C enemy data.
 *
 * Not ported yet: each enemy kind's own attack animation. All sprite
 * enemies use the lunge of kind 5 (loc_34F2) and all back-row enemies the
 * frame flicker of kind 3 (loc_424E); the timing of the battle (when the
 * blow lands, the damage) is the same as the original's.
 */
#include <stddef.h>
#include "game.h"
#include "rom_addresses.h"
#include "window.h"

#define BF                 0xFFFFD00Au
#define RAM_ENEMY_COUNT    0xFFFFD082u
#define RAM_ENEMY_LIST     0xFFFFD084u
#define RAM_PARTY_LIST     0xFFFFD09Cu
#define RAM_PARTY_LIST_2   0xFFFFD0A4u
#define RAM_ENEMY_SLOTS    0xFFFFD0EAu
#define RAM_ENEMIES_ALIVE  0xFFFFD102u
#define RAM_TARGETS        0xFFFFD104u
#define RAM_PALETTE_LIST   0xFFFFDE00u
#define RAM_VSCROLL        0xFFFF4000u
#define RAM_CURSORS        0xFFFFCC00u   /* 10 target cursors */
#define B_FORMATION        WV(0x60)
#define B_ESCAPE           WV(0x69)
#define B_ACTOR            WV(0x6C)
#define B_TARGET           WV(0x72)
#define B_DAMAGE           WV(0x74)
#define B_ENEMIES_LEFT     WV(0x5E)
#define B_CURSOR           WV(0x0C)

#define ENEMY_MAPPINGS     0x0054A2u   /* sprite frames of the two front groups */
#define ENEMY_ART_VRAM     0x0054C2u   /* VRAM address of each group's art */
#define ENEMY_FRONT_PLACES 0x0054CAu
#define ENEMY_BACK_PLACES  0x00552Cu
#define ENEMY_BACK_DELAYS  0x00554Eu
#define ENEMY_BACK_VSCROLL 0x005550u
#define ENEMY_PALETTES     0x031136u   /* EnemyPaletteTable */
#define BACK_ROW_COLUMNS   0x004B5Au
#define WEAPON_PALETTES    0x038262u
#define WEAPON_MAPPINGS    0x0381A2u
#define CURSOR_FRAMES_HIGH 0x021812u
#define CURSOR_FRAMES_MID  0x021832u
#define CURSOR_FRAMES_LOW  0x021852u
#define CURSOR_OBJECT      0x00CA7Au
#define CURSOR_PALETTE     0x03D7E8u

static uint16_t routine_of(uint32_t o)        { return ram_u16(o + OBJ_ROUTINE); }
static void     set_routine(uint32_t o, uint16_t r) { ram_w16(o + OBJ_ROUTINE, r); }
static void     next(uint32_t o)              { set_routine(o, (uint16_t)(routine_of(o) + 4)); }

static void draw(uint32_t o)
{
    Obj_SpritePosOnScreenTest(o);
    Obj_LoadSprite(o);
}

/* loc_D298: the vertical scroll columns go up next VBlank. */
static void upload_vscroll(void) { dma_queue_add(RAM_VSCROLL, 0x70C6u, 0, 0x50); }

/* ---- where a fighter stands (loc_CB48) ----------------------------------- */

void BattleFighterPosition(uint32_t f, uint16_t *x, uint16_t *y)
{
    uint16_t a = (uint16_t)f;
    if (a == 0xC000) {             /* the whole party */
        *x = 0x197;
        *y = 0x15A;
    } else if (a <= 0xC300) {      /* a party member: their column in the panel */
        uint16_t n = (uint16_t)((a - 0xC080) >> 4);
        *x = (uint16_t)(n * 5 + 0xC0);
        *y = 0x140;
    } else if (ram_u8(f + 0x2A) == 0) {   /* front-row enemy */
        *x = ram_u16(f + OBJ_X_POS);
        *y = (uint16_t)(ram_u16(f + OBJ_Y_POS) + 0x10);
    } else {                       /* back-row enemy: the middle of its picture */
        uint16_t w = ram_u8(f + 0x28), h = ram_u8(f + 0x29);
        *x = (uint16_t)(ram_u16(f + OBJ_X_POS) * 4 + w * 4 + 0x80);
        *y = (uint16_t)(0x80 + (0xA0 - h * 4));
    }
}

/* ---- party members ------------------------------------------------------- */

/* loc_D748: the weapons the member attacks with ($62: count * 2, then
 * InventoryData offsets). A two-handed weapon is the only one; with one in
 * each hand, both. */
static void build_attack_list(uint32_t c)
{
    uint32_t list = c + 0x62;
    ram_w16(list, 0);
    uint32_t inv = RAM_CHAR_INVENTORY + (uint32_t)ram_u8(c + 0x0F) * 16;
    int n = ram_u16(inv) / 2;
    uint32_t p = inv + 2;
    for (int i = 0; i < n; i++, p += 2) {
        uint16_t it = ram_u16(p);
        if (!(it & 0x8000))          /* not equipped */
            continue;
        uint16_t slot = it & 0xF, off = it & 0xFF0;
        if (!bus_read8(ADDR_InventoryData + off + 7))   /* no target: not a weapon */
            continue;
        uint16_t cnt = ram_u16(list);
        if (slot == 0xC) {           /* both hands */
            ram_w16(list, (uint16_t)(cnt + 2));
            ram_w16(list + 2, off);
            return;
        }
        if (slot == 2) {             /* right hand goes first */
            if (cnt) {
                ram_w16(list + 4, ram_u16(list + 2));
                ram_w16(list, 4);
                ram_w16(list + 2, off);
                return;
            }
            ram_w16(list, 2);
            ram_w16(list + 2, off);
        } else if (slot == 4) {      /* left hand */
            ram_w16(list, (uint16_t)(cnt + 2));
            ram_w16(list + cnt + 2, off);
        }
    }
}

void Obj_BattleCharacter(uint32_t c)
{
    if (!ram_btst(c, 6))
        return;
    if (ram_btst(RAM_MAP_CONTROLS, 0)) {   /* the battle is over */
        ram_bclr(RAM_MAP_CONTROLS, 1);
        ram_w32(c + OBJ_UPDATE_ADDR, ADDR_Obj_MapCharacter);
        set_routine(c, 4);
        return;
    }
    if (routine_of(c) == 0) {   /* loc_4CFE */
        ram_w16(c + 0x60, (uint16_t)(ram_u16(c + 0x36) + ram_u16(c + 0x38)));
        ram_w8(c + 0x70, 0);
        static const uint8_t cleared[] = { 0x48, 0x4A, 0x4C, 0x4E, 0x50, 0x6E, 0x6C };
        for (unsigned i = 0; i < sizeof(cleared); i++)
            ram_w16(c + cleared[i], 0);
        next(c);
    }
    /* loc_4D30: join this round's turn list. */
    uint8_t index2 = ram_u8(c + 0x0F);
    uint32_t list;
    if (index2 < 6) {
        if (!ram_btst(BF, 6))
            return;
        list = RAM_PARTY_LIST;
    } else {
        if (!ram_btst(BF, 5))
            return;
        list = RAM_PARTY_LIST_2;
    }
    uint16_t cmd = ram_u16(c + 0x48);
    if (cmd == 4 || cmd == 8) {   /* a technique or item is not kept for the next round */
        ram_w16(c + 0x48, 0);
        ram_w16(c + 0x4A, 0);
        ram_w16(c + 0x4C, 0);
        ram_w16(c + 0x4E, 0);
    }
    ram_w16(c + 0x50, 0);   /* no longer defended */
    if (!ram_u16(c + 0x32))
        return;
    uint16_t n = (uint16_t)(ram_u16(list) + 2);
    ram_w16(list, n);
    ram_w16(list + n, (uint16_t)c);
    build_attack_list(c);
}

/* ---- enemies --------------------------------------------------------------- */

/* loc_53DE / loc_53EA: join the turn list; the enemy hardest to escape
 * from sets the escape chance. */
void BattleEnemyJoin(uint32_t e, bool count)
{
    if (!ram_btst(BF, 4))
        return;
    if (count)
        ram_w16(RAM_ENEMY_COUNT, (uint16_t)(ram_u16(RAM_ENEMY_COUNT) + 2));
    uint16_t n = (uint16_t)(ram_u16(RAM_ENEMY_LIST) + 2);
    ram_w16(RAM_ENEMY_LIST, n);
    ram_w16(RAM_ENEMY_LIST + n, (uint16_t)e);
    uint8_t esc = bus_read8(ram_u32(e + 0x3C) + 0x15);
    if (esc < ram_u8(B_ESCAPE))
        ram_w8(B_ESCAPE, esc);
}

/* loc_5474: the group's 16 colours. */
static void enemy_palette(uint32_t e)
{
    uint32_t src = ENEMY_PALETTES + (uint32_t)(uint16_t)(ram_u16(e + OBJ_ART_TILE) << 5);
    uint32_t dst = RAM_PALETTE_LIST + (uint32_t)ram_u8(e + 0x2B) * 32;
    for (int i = 0; i < 32; i += 4)
        ram_w32(dst + (uint32_t)i, bus_read32(src + (uint32_t)i));
}

static void enemy_take_position(uint32_t e, unsigned position)
{
    ram_w8(e + 0x2E, (uint8_t)position);
    ram_w16(RAM_ENEMIES_ALIVE, (uint16_t)(ram_u16(RAM_ENEMIES_ALIVE) | (1u << position)));
    ram_w16(RAM_ENEMY_SLOTS + position * 2, (uint16_t)e);
}

static void enemy_art(unsigned group, uint32_t art)
{
    NemesisToVRAM(art, bus_read16(ENEMY_ART_VRAM + group * 2));
}

/* Table lookups by (enemies in the group - 1), then index in the group. */
static uint32_t place_entry(uint32_t table, uint32_t e)
{
    unsigned group = ram_u8(e + 0x2B);
    uint32_t a = table + (uint32_t)(ram_u8(B_FORMATION + group * 2 + 1) - 1) * 2;
    a += bus_read16(a);
    a += (uint32_t)ram_u8(e + 0x2D) * 2;
    a += bus_read16(a);
    return a;
}

/* loc_50DC: a front-row enemy appears. */
static void front_init(uint32_t e)
{
    unsigned group = ram_u8(e + 0x2B);
    uint32_t art = ram_u32(e + OBJ_MAPPINGS);
    uint32_t maps = ENEMY_MAPPINGS + group * 2;
    ram_w32(e + OBJ_MAPPINGS, maps + bus_read16(maps));
    ram_w16(e + OBJ_MAPPING_FRAME, 0);
    ram_w16(e + OBJ_SPRITE_TYPE, 0x0C);
    if (ram_u8(e + 0x2D) == 0)
        enemy_art(group, art);
    uint32_t p = place_entry(ENEMY_FRONT_PLACES, e) + group * 8;
    ram_w16(e + OBJ_X_POS, bus_read16(p));
    ram_w16(e + OBJ_Y_POS, bus_read16(p + 2));
    ram_w16(e + OBJ_FRAME_COUNTER, bus_read16(p + 4));
    ram_w16(e + 0x1E, (uint16_t)(int16_t)(int8_t)bus_read8(p + 6));
    ram_w16(e + 0x20, 0xFFF7);
    enemy_take_position(e, bus_read8(p + 7));
    enemy_palette(e);
    ram_w16(e + OBJ_ART_TILE, (uint16_t)((group & 7) << 13));
    next(e);
}

/* loc_51A0 / loc_51B2: wait, then jump in. Returns true while jumping. */
static bool front_appear(uint32_t e)
{
    if (routine_of(e) == 0x04) {
        uint16_t d = ram_u16(e + OBJ_FRAME_COUNTER);
        ram_w16(e + OBJ_FRAME_COUNTER, (uint16_t)(d - 1));
        if (d != 0)
            return true;
        ram_w8(e + OBJ_FRAME_COUNTER, 0x10);
        next(e);
    }
    uint8_t t = (uint8_t)(ram_u8(e + OBJ_FRAME_COUNTER) - 1);
    ram_w8(e + OBJ_FRAME_COUNTER, t);
    if (t == 0xFF) {   /* landed: one fewer enemy still to appear */
        next(e);
        ram_w8(B_CURSOR, (uint8_t)(ram_u8(B_CURSOR) - 1));
        draw(e);
        return true;
    }
    uint16_t dx = ram_u16(e + 0x1E), dy = ram_u16(e + 0x20);
    ram_w16(e + OBJ_X_POS, (uint16_t)(ram_u16(e + OBJ_X_POS) + dx));
    ram_w16(e + OBJ_Y_POS, (uint16_t)(ram_u16(e + OBJ_Y_POS) + dy));
    if ((uint16_t)(dy + 1) < dy)   /* the jump reached its top */
        ram_bset(e + 1, 7);
    ram_w16(e + 0x20, (uint16_t)(dy + 1));
    draw(e);
    return true;
}

/* loc_4202: blink while hurt, then take the damage. */
static void front_hurt(uint32_t e)
{
    uint8_t d = (uint8_t)((ram_u8(e + 0x0D) + 1) & 3);
    ram_w8(e + 0x0D, d);
    if (d)
        return;   /* hidden this frame */
    uint8_t t = (uint8_t)(ram_u8(e + OBJ_FRAME_COUNTER) - 1);
    if (t == 0) {
        ram_bset(BF, 2);
        int16_t hp = (int16_t)(ram_u16(e + 0x32) - ram_u16(B_DAMAGE));
        ram_w16(e + 0x32, (uint16_t)hp);
        if (hp <= 0) {
            ram_w16(RAM_ENEMIES_ALIVE, (uint16_t)(ram_u16(RAM_ENEMIES_ALIVE) & ~(1u << ram_u8(e + 0x2E))));
            ram_w16(e, 0);
            return;
        }
        set_routine(e, 0x0C);
    }
    ram_w8(e + OBJ_FRAME_COUNTER, t);
    draw(e);
}

/* Kind 5 (loc_34F2): idle; a lunge forward and back when it attacks. */
static void kind5_fight(uint32_t e)
{
    uint8_t t;
    switch (routine_of(e)) {
    case 0x0C:   /* loc_3526 */
        if (ram_btst(e + 0x25, 7)) {
            ram_bclr(e + 0x25, 7);
            set_routine(e, 0x10);
            ram_w8(e + OBJ_FRAME_COUNTER, 0x0A);
            break;
        }
        if (ram_btst(e + 0x25, 6)) {
            ram_bclr(e + 0x25, 6);
            set_routine(e, 0x24);
            ram_w8(e + OBJ_FRAME_COUNTER, 0x0A);
        }
        draw(e);
        return;
    case 0x24:
        front_hurt(e);
        return;
    default:
        break;
    }
    switch (routine_of(e)) {
    case 0x10:   /* rise */
        ram_w16(e + OBJ_Y_POS, (uint16_t)(ram_u16(e + OBJ_Y_POS) - 4));
        t = (uint8_t)(ram_u8(e + OBJ_FRAME_COUNTER) - 1);
        if (!t) {
            set_routine(e, 0x14);
            ram_bset(e + 1, 3);
            ram_bset(e + 1, 4);
            t = 2;
        }
        break;
    case 0x14:   /* swoop down */
        ram_w16(e + OBJ_Y_POS, (uint16_t)(ram_u16(e + OBJ_Y_POS) + 4));
        ram_w16(e + OBJ_X_POS, (uint16_t)(ram_u16(e + OBJ_X_POS) - 4));
        t = (uint8_t)(ram_u8(e + OBJ_FRAME_COUNTER) - 1);
        if (!t) {
            set_routine(e, 0x18);
            t = 0x0A;
        }
        break;
    case 0x18:   /* strike: frames flicker */
        t = ram_u8(e + OBJ_FRAME_COUNTER);
        ram_w8(e + 0x0D, (uint8_t)((ram_u8(e + 0x0D) + 1) & 1));
        if (!ram_u8(e + 0x0D)) {
            ram_w16(e + OBJ_MAPPING_FRAME, (uint16_t)((ram_u16(e + OBJ_MAPPING_FRAME) + 2) & 2));
            if (!--t) {
                set_routine(e, 0x1C);
                t = 2;
            }
        }
        break;
    case 0x1C:   /* back up */
        ram_w16(e + OBJ_Y_POS, (uint16_t)(ram_u16(e + OBJ_Y_POS) - 4));
        ram_w16(e + OBJ_X_POS, (uint16_t)(ram_u16(e + OBJ_X_POS) + 4));
        t = (uint8_t)(ram_u8(e + OBJ_FRAME_COUNTER) - 1);
        if (!t) {
            set_routine(e, 0x20);
            ram_bclr(e + 1, 3);
            ram_bclr(e + 1, 4);
            t = 0x0A;
        }
        break;
    case 0x20:   /* settle; the blow lands */
        ram_w16(e + OBJ_Y_POS, (uint16_t)(ram_u16(e + OBJ_Y_POS) + 4));
        t = (uint8_t)(ram_u8(e + OBJ_FRAME_COUNTER) - 1);
        if (!t) {
            set_routine(e, 0x0C);
            t = 0x10;
            ram_bset(BF, 3);
        }
        break;
    default:
        return;
    }
    ram_w8(e + OBJ_FRAME_COUNTER, t);
    draw(e);
}

/* The vertical scroll entries of a back-row group (5 pairs of columns). */
static uint32_t back_vscroll(uint32_t e)
{
    if (ram_btst(BF, 0))
        return RAM_VSCROLL + 0x14;
    uint32_t t = ENEMY_BACK_VSCROLL + (uint32_t)(ram_u8(e + 0x2B) - 2) * 2;
    return RAM_VSCROLL + bus_read16(t);
}

/* loc_5206: a back-row enemy is drawn into plane A, below the screen. */
static void back_init(uint32_t e)
{
    ram_w16(e + OBJ_MAPPING_FRAME, 0);
    unsigned group = ram_u8(e + 0x2B);
    if (ram_u8(e + 0x2D) == 0) {
        uint16_t vram = bus_read16(ENEMY_ART_VRAM + group * 2);
        enemy_art(group, ram_u32(e + OBJ_MAPPINGS));
        uint16_t base = (uint16_t)((group & 7) << 13);
        uint32_t frames = RAM_CHUNK_TABLE + ((group & 1) ? 0x1000u : 0);
        ram_w32(e + OBJ_MAPPINGS, frames);
        PlaneMapDecompress(ram_u32(e + 0x38), frames, (uint16_t)(base + (vram >> 5)));
        /* Start the group's columns lowered by its height. */
        uint32_t v = back_vscroll(e);
        uint32_t y = (uint32_t)(uint16_t)(-(int16_t)ram_u8(e + 0x29) * 8 - 0x60) << 16;
        for (int i = 0; i < 10; i++)
            ram_w32(v + (uint32_t)i * 4, y);
    } else {
        ram_w32(e + OBJ_MAPPINGS, ram_u32(e - 0x30));   /* the first one's frames */
    }

    uint32_t frames = ram_u32(e + OBJ_MAPPINGS);
    ram_w8(e + OBJ_FRAME_COUNTER, bus_read8(ENEMY_BACK_DELAYS + group - 2));
    uint32_t p = place_entry(ENEMY_BACK_PLACES, e) + (group - 2) * 4;
    uint16_t col = (uint16_t)(bus_read16(p) - (ram_u8(e + 0x28) & 0xE));
    uint32_t dst = RAM_MAP_LAYOUT_FG + col + (uint32_t)((0x10 - ram_u8(e + 0x29)) << 7);
    ram_w16(e + OBJ_X_POS, ram_btst(BF, 0) ? 0xA0 : col);
    int w = ram_u8(e + 0x28), h = ram_u8(e + 0x29);
    for (int r = 0; r < h; r++, dst += 0x80)
        for (int i = 0; i < w; i++, frames += 2)
            ram_w16(dst + (uint32_t)i * 2, ram_u16(frames));
    enemy_take_position(e, bus_read16(p + 2) & 0xFF);
    enemy_palette(e);
    next(e);
}

/* loc_5374 / loc_538C: wait, then rise into view. */
static void back_appear(uint32_t e)
{
    if (routine_of(e) == 0x04) {
        uint8_t t = (uint8_t)(ram_u8(e + OBJ_FRAME_COUNTER) - 1);
        ram_w8(e + OBJ_FRAME_COUNTER, t);
        if (t != 0xFF)
            return;
        ram_w8(e + OBJ_FRAME_COUNTER, (uint8_t)(ram_u8(e + 0x29) + 0x0C));
        next(e);
    }
    if (ram_u8(e + 0x2D) == 0) {
        uint8_t t = (uint8_t)(ram_u8(e + OBJ_FRAME_COUNTER) - 1);
        ram_w8(e + OBJ_FRAME_COUNTER, t);
        if (t != 0xFF) {
            uint32_t v = back_vscroll(e);
            for (int i = 0; i < 10; i++)
                ram_w32(v + (uint32_t)i * 4, ram_u32(v + (uint32_t)i * 4) + 0x80000u);
            upload_vscroll();
            return;
        }
    }
    next(e);
    ram_w8(B_CURSOR, (uint8_t)(ram_u8(B_CURSOR) - 1));
}

/* loc_5410: redraw the current frame of a back-row enemy. */
static void back_draw(uint32_t e)
{
    int w = ram_u8(e + 0x28), h = ram_u8(e + 0x29);
    uint32_t src = ram_u32(e + OBJ_MAPPINGS) + (uint32_t)(ram_u16(e + OBJ_MAPPING_FRAME) * w * h);
    uint16_t col = ram_btst(BF, 0) ? (uint16_t)(0x38 - w) : ram_u16(e + OBJ_X_POS);
    uint32_t dst = RAM_MAP_LAYOUT_FG + col + (uint32_t)((0x10 - h) << 7);
    for (int r = 0; r < h; r++, dst += 0x80)
        for (int i = 0; i < w; i++, src += 2)
            ram_w16(dst + (uint32_t)i * 2, ram_u16(src));
    ram_bset(BF, 7);
}

/* The columns of the plane the back-row enemy covers (loc_4B5A). */
static void back_columns(uint32_t e, uint32_t *col, int *count)
{
    unsigned i = ram_btst(BF, 0) ? 6 : (unsigned)(ram_u8(e + 0x2E) - 6);
    *count = bus_read8(BACK_ROW_COLUMNS + i * 2);
    *col = RAM_VSCROLL + (uint32_t)bus_read8(BACK_ROW_COLUMNS + i * 2 + 1) * 2;
}

/* loc_4A72 / loc_4AF2: flicker while hurt, then the damage; a defeated
 * enemy sinks out of view. */
static void back_hurt(uint32_t e, uint16_t hurt)
{
    uint32_t col;
    int count;
    back_columns(e, &col, &count);
    if (routine_of(e) == hurt) {
        uint8_t t = ram_u8(e + OBJ_FRAME_COUNTER);
        uint16_t y = 0;
        ram_w8(e + 0x0D, (uint8_t)((ram_u8(e + 0x0D) + 1) & 3));
        if (!ram_u8(e + 0x0D)) {
            y = 0xFF40;   /* out of view this frame */
            if (!--t) {
                int16_t hp = (int16_t)(ram_u16(e + 0x32) - ram_u16(B_DAMAGE));
                ram_w16(e + 0x32, (uint16_t)hp);
                if (hp > 0) {
                    ram_bset(BF, 2);
                    set_routine(e, 0x0C);
                    return;
                }
                next(e);
                ram_w8(e + OBJ_FRAME_COUNTER, 0x18);
                goto sink;
            }
        }
        for (int i = 0; i <= count; i++)
            ram_w16(col + (uint32_t)i * 4, y);
        ram_w8(e + OBJ_FRAME_COUNTER, t);
        upload_vscroll();
        return;
    }
sink:
    for (int i = 0; i <= count; i++)
        ram_w16(col + (uint32_t)i * 4, (uint16_t)(ram_u16(col + (uint32_t)i * 4) - 8));
    uint8_t t = (uint8_t)(ram_u8(e + OBJ_FRAME_COUNTER) - 1);
    if (!t) {
        ram_w16(RAM_ENEMIES_ALIVE, (uint16_t)(ram_u16(RAM_ENEMIES_ALIVE) & ~(1u << ram_u8(e + 0x2E))));
        ram_bset(BF, 2);
        ram_w16(e, 0);
        return;
    }
    ram_w8(e + OBJ_FRAME_COUNTER, t);
    upload_vscroll();
}

/* Kind 3 (loc_424E): idle; when it attacks its frames flicker. */
static void kind3_fight(uint32_t e)
{
    switch (routine_of(e)) {
    case 0x0C:   /* loc_4276 */
        if (ram_btst(e + 0x25, 7)) {
            ram_bclr(e + 0x25, 7);
            set_routine(e, 0x10);
            ram_w8(e + OBJ_FRAME_COUNTER, 6);
            break;
        }
        if (ram_btst(e + 0x25, 6)) {
            ram_bclr(e + 0x25, 6);
            set_routine(e, 0x14);
            ram_w8(e + OBJ_FRAME_COUNTER, 0x0A);
        }
        return;
    case 0x14: case 0x18:
        back_hurt(e, 0x14);
        return;
    case 0x10:
        break;
    default:
        return;
    }
    /* loc_42A6 */
    uint8_t t = ram_u8(e + OBJ_FRAME_COUNTER);
    ram_w8(e + 0x0D, (uint8_t)((ram_u8(e + 0x0D) + 1) & 3));
    if (!ram_u8(e + 0x0D)) {
        ram_w16(e + OBJ_MAPPING_FRAME, (uint16_t)((ram_u16(e + OBJ_MAPPING_FRAME) + 2) & 2));
        if (!--t) {
            set_routine(e, 0x0C);
            ram_w16(e + OBJ_MAPPING_FRAME, 0);
            ram_bset(BF, 3);
        }
    }
    ram_w8(e + OBJ_FRAME_COUNTER, t);
    back_draw(e);
}

/* ---- the other kinds' attacks -----------------------------------------------
 *
 * Every kind waits in routine $C until battle.c asks it to attack ($25 bit 7)
 * or to take a hit ($25 bit 6). Its attack is a short animation that ends
 * by setting $FFFFD00A bit 3: the blow lands. Front-row kinds are sprites
 * that move (byte $C counts the steps of the current move, $D the frames
 * between animation steps); back-row kinds are drawn into plane A and
 * animate their frames or their colours. */

static uint8_t cnt(uint32_t e)               { return ram_u8(e + OBJ_FRAME_COUNTER); }
static void    set_cnt(uint32_t e, uint8_t v) { ram_w8(e + OBJ_FRAME_COUNTER, v); }
static uint8_t sub(uint32_t e)               { return ram_u8(e + 0x0D); }
static void    set_sub(uint32_t e, uint8_t v) { ram_w8(e + 0x0D, v); }

/* $D steps round (mask + 1) frames; true on the frame it comes back to 0. */
static bool tick(uint32_t e, uint8_t mask)
{
    set_sub(e, (uint8_t)((sub(e) + 1) & mask));
    return sub(e) == 0;
}

static void move(uint32_t e, int dx, int dy)
{
    ram_w16(e + OBJ_X_POS, (uint16_t)(ram_u16(e + OBJ_X_POS) + dx));
    ram_w16(e + OBJ_Y_POS, (uint16_t)(ram_u16(e + OBJ_Y_POS) + dy));
}

static void other_frame(uint32_t e)
{
    ram_w16(e + OBJ_MAPPING_FRAME, (uint16_t)((ram_u16(e + OBJ_MAPPING_FRAME) + 2) & 2));
}

static void flip(uint32_t e, int bit, bool on)
{
    if (on)
        ram_bset(e + 1, bit);
    else
        ram_bclr(e + 1, bit);
}

static void blow_lands(uint32_t e)
{
    set_routine(e, 0x0C);
    ram_bset(BF, 3);
}

/* Counts the current move down; true when it is over. */
static bool counted(uint32_t e)
{
    uint8_t d = (uint8_t)(cnt(e) - 1);
    set_cnt(e, d);
    return d == 0;
}

/* Routine $C of a front-row kind: true when the attack starts this frame
 * (the caller then runs its first attack step at once). */
static bool front_idle(uint32_t e, uint16_t hurt)
{
    set_routine(e, 0x0C);
    if (ram_btst(e + 0x25, 7)) {
        ram_bclr(e + 0x25, 7);
        return true;
    }
    if (ram_btst(e + 0x25, 6)) {
        ram_bclr(e + 0x25, 6);
        set_routine(e, hurt);
        set_cnt(e, 0x0A);
    }
    draw(e);
    return false;
}

/* Kind 6 (loc_3668): rises flapping, then zigzags down and up again. */
static void kind6_fight(uint32_t e)
{
    uint8_t d, d1;
    switch (routine_of(e)) {
    case 0x0C:
        if (!front_idle(e, 0x20))
            return;
        set_cnt(e, 8);
        /* fall through */
    case 0x10:
        set_routine(e, 0x10);
        move(e, 0, -2);
        other_frame(e);
        if (counted(e)) {
            set_routine(e, 0x14);
            set_cnt(e, 2);
            set_sub(e, 4);
        }
        break;
    case 0x14:
        other_frame(e);
        d1 = (uint8_t)(sub(e) - 1);
        if (!d1) {
            move(e, -7, 3);
            set_routine(e, 0x18);
            d1 = 0x0A;
        }
        set_sub(e, d1);
        break;
    case 0x18:
        d = cnt(e);
        other_frame(e);
        d1 = (uint8_t)(sub(e) - 1);
        if (!d1) {
            set_routine(e, 0x14);
            move(e, 7, -3);
            d1 = 3;
            if (!--d) {
                set_routine(e, 0x1C);
                d = 8;
            }
        }
        set_sub(e, d1);
        set_cnt(e, d);
        break;
    case 0x1C:
        move(e, 0, 2);
        other_frame(e);
        if (counted(e)) {
            blow_lands(e);
            ram_w16(e + OBJ_MAPPING_FRAME, 0);
        }
        break;
    case 0x20:
        front_hurt(e);
        return;
    default:
        return;
    }
    draw(e);
}

/* Kind 9 (the disasm's loc_37C2, which is at $37CA in the ROM): rises, turns round flickering, comes down. */
static void kind9_fight(uint32_t e)
{
    uint8_t d;
    switch (routine_of(e)) {
    case 0x0C:
        if (!front_idle(e, 0x1C))
            return;
        set_cnt(e, 8);
        /* fall through */
    case 0x10:
        set_routine(e, 0x10);
        move(e, 0, -4);
        if (counted(e)) {
            set_routine(e, 0x14);
            flip(e, 3, true);
            set_cnt(e, 6);
        }
        break;
    case 0x14:
        d = cnt(e);
        if (tick(e, 3)) {
            other_frame(e);
            if (!--d) {
                set_routine(e, 0x18);
                flip(e, 3, false);
                d = 8;
            }
        }
        set_cnt(e, d);
        break;
    case 0x18:
        move(e, 0, 4);
        if (counted(e)) {
            blow_lands(e);
            set_cnt(e, 8);
        }
        break;
    case 0x1C:
        front_hurt(e);
        return;
    default:
        return;
    }
    draw(e);
}

/* Kind 10 (loc_38BA): bounces, each bounce half the last, then flaps. */
static void kind10_fight(uint32_t e)
{
    uint8_t d;
    switch (routine_of(e)) {
    case 0x0C:
        if (!front_idle(e, 0x1C))
            return;
        set_cnt(e, 0x10);
        set_sub(e, 8);
        /* fall through */
    case 0x10:
        set_routine(e, 0x10);
        move(e, 0, -2);
        d = (uint8_t)(sub(e) - 1);
        if (!d) {
            set_routine(e, 0x14);
            d = (uint8_t)(cnt(e) >> 1);
        }
        set_sub(e, d);
        break;
    case 0x14:
        move(e, 0, 2);
        d = (uint8_t)(sub(e) - 1);
        if (!d) {
            set_routine(e, 0x10);
            d = (uint8_t)(cnt(e) >> 1);
            set_cnt(e, d);
            if (d == 1) {
                set_routine(e, 0x18);
                set_sub(e, 5);
                break;
            }
            d >>= 1;
        }
        set_sub(e, d);
        break;
    case 0x18:
        d = sub(e);
        set_cnt(e, (uint8_t)((cnt(e) + 1) & 1));
        if (!cnt(e)) {
            other_frame(e);
            if (!--d) {
                ram_w16(e + OBJ_MAPPING_FRAME, 0);
                blow_lands(e);
                set_cnt(e, 0x10);
            }
        }
        set_sub(e, d);
        break;
    case 0x1C:
        front_hurt(e);
        return;
    default:
        return;
    }
    draw(e);
}

/* Kind 11 (loc_39D6): rises, shakes from side to side, swoops, recoils. */
static void kind11_fight(uint32_t e)
{
    uint8_t d;
    switch (routine_of(e)) {
    case 0x0C:
        if (!front_idle(e, 0x28))
            return;
        set_cnt(e, 8);
        /* fall through */
    case 0x10:
        set_routine(e, 0x10);
        move(e, 0, -4);
        if (counted(e)) {
            set_routine(e, 0x14);
            set_cnt(e, 2);
        }
        break;
    case 0x14:
        d = cnt(e);
        if (tick(e, 3)) {
            flip(e, 3, true);
            if (!--d) {
                d = 0x10;
                set_routine(e, 0x1C);
                flip(e, 3, false);
                move(e, 4, 0);
            } else {
                set_routine(e, 0x18);
            }
        }
        set_cnt(e, d);
        break;
    case 0x18:
        if (tick(e, 3)) {
            flip(e, 3, false);
            set_routine(e, 0x14);
        }
        break;
    case 0x1C:
        other_frame(e);
        if (counted(e)) {
            set_routine(e, 0x20);
            move(e, -4, 0);
            ram_w16(e + OBJ_MAPPING_FRAME, 0);
            set_cnt(e, 7);
        }
        break;
    case 0x20:
        move(e, 0, 6);
        if (counted(e)) {
            set_routine(e, 0x24);
            set_cnt(e, 5);
        }
        break;
    case 0x24:
        move(e, 0, -2);
        if (counted(e)) {
            blow_lands(e);
            set_cnt(e, 8);
        }
        break;
    case 0x28:
        front_hurt(e);
        return;
    default:
        return;
    }
    draw(e);
}

/* Kind 12 (loc_3B4E): rises, circles in shrinking diamonds, flaps, lands. */
static void kind12_fight(uint32_t e)
{
    uint16_t r = routine_of(e);
    int d = sub(e);
    uint8_t c;
    switch (r) {
    case 0x0C:
        if (!front_idle(e, 0x40))
            return;
        set_cnt(e, 8);
        set_sub(e, 6);
        /* fall through */
    case 0x10:
        set_routine(e, 0x10);
        move(e, 0, -4);
        if (counted(e)) {
            set_routine(e, 0x14);
            set_sub(e, 4);
        }
        break;
    case 0x14: case 0x18: next(e); move(e, -d,  d); break;
    case 0x1C: case 0x20: next(e); move(e,  d,  d); break;
    case 0x24: case 0x28: next(e); move(e,  d, -d); break;
    case 0x2C: case 0x30: next(e); move(e, -d, -d); break;
    case 0x34:
        if ((uint16_t)(d - 1) != 0) {   /* (a word: 0 goes round to $FF) */
            set_sub(e, (uint8_t)(d - 1));
            set_routine(e, 0x14);
            break;
        }
        set_sub(e, 0);
        set_cnt(e, 8);
        next(e);
        break;
    case 0x38:
        c = cnt(e);
        if (tick(e, 3)) {
            other_frame(e);
            if (!--c) {
                next(e);
                c = 8;
            }
        }
        set_cnt(e, c);
        break;
    case 0x3C:
        move(e, 0, 4);
        if (counted(e))
            blow_lands(e);
        break;
    case 0x40:
        front_hurt(e);
        return;
    default:
        return;
    }
    draw(e);
}

/* Kind 13 (loc_3D02): dips, then sways left, right and left again. */
static void kind13_sway(uint32_t e, int dx, uint16_t then, bool flipped, uint8_t count)
{
    uint8_t d = cnt(e);
    move(e, dx, 0);
    if (tick(e, 3)) {
        other_frame(e);
        if (!--d) {
            set_routine(e, then);
            flip(e, 3, flipped);
            d = count;
        }
    }
    set_cnt(e, d);
}

static void kind13_fight(uint32_t e)
{
    switch (routine_of(e)) {
    case 0x0C:
        if (!front_idle(e, 0x24))
            return;
        set_cnt(e, 4);
        /* fall through */
    case 0x10:
        set_routine(e, 0x10);
        move(e, 0, 2);
        if (counted(e)) {
            set_routine(e, 0x14);
            set_cnt(e, 2);
        }
        break;
    case 0x14: kind13_sway(e, -2, 0x18, true, 4);  break;
    case 0x18: kind13_sway(e,  2, 0x1C, false, 2); break;
    case 0x1C: kind13_sway(e, -2, 0x20, false, 4); break;
    case 0x20:
        move(e, 0, -2);
        if (counted(e)) {
            blow_lands(e);
            set_cnt(e, 8);
        }
        break;
    case 0x24:
        front_hurt(e);
        return;
    default:
        return;
    }
    draw(e);
}

/* Kind 14 (loc_3E7A): rises and spins (its sprite flipped round), first
 * quickly, then slowly, and comes down. */
static void kind14_fight(uint32_t e)
{
    uint8_t d;
    switch (routine_of(e)) {
    case 0x0C:
        if (!front_idle(e, 0x38))
            return;
        set_cnt(e, 8);
        /* fall through */
    case 0x10:
        set_routine(e, 0x10);
        move(e, 0, -4);
        if (counted(e)) {
            set_routine(e, 0x14);
            set_cnt(e, 6);
        }
        break;
    case 0x14: set_routine(e, 0x18); flip(e, 4, true);  break;
    case 0x18: set_routine(e, 0x1C); flip(e, 3, true);  break;
    case 0x1C: set_routine(e, 0x20); flip(e, 4, false); break;
    case 0x20:
        set_routine(e, 0x14);
        if (counted(e)) {
            set_routine(e, 0x24);
            set_cnt(e, 2);
        }
        flip(e, 3, false);
        break;
    case 0x24:
        if (tick(e, 3)) { set_routine(e, 0x28); flip(e, 4, true);  other_frame(e); }
        break;
    case 0x28:
        if (tick(e, 3)) { set_routine(e, 0x2C); flip(e, 3, true);  other_frame(e); }
        break;
    case 0x2C:
        if (tick(e, 3)) { set_routine(e, 0x30); flip(e, 4, false); other_frame(e); }
        break;
    case 0x30:
        if (tick(e, 3)) {
            set_routine(e, 0x24);
            d = (uint8_t)(cnt(e) - 1);
            if (!d) {
                set_routine(e, 0x34);
                d = 8;
                ram_w16(e + OBJ_MAPPING_FRAME, 2);
            }
            set_cnt(e, d);
            flip(e, 3, false);
            other_frame(e);
        }
        break;
    case 0x34:
        move(e, 0, 4);
        if (counted(e)) {
            blow_lands(e);
            set_cnt(e, 8);
        }
        break;
    case 0x38:
        front_hurt(e);
        return;
    default:
        return;
    }
    draw(e);
}

/* Kind 15 (loc_4070): leaps up and drifts down flapping. */
static void kind15_fight(uint32_t e)
{
    uint8_t d;
    switch (routine_of(e)) {
    case 0x0C:
        if (!front_idle(e, 0x18))
            return;
        set_cnt(e, 0x0C);
        /* fall through */
    case 0x10:
        set_routine(e, 0x10);
        move(e, 0, -4);
        if (counted(e)) {
            set_routine(e, 0x14);
            set_cnt(e, 6);
            set_sub(e, 0);
        }
        break;
    case 0x14:
        move(e, 0, 2);
        d = cnt(e);
        if (tick(e, 3)) {
            other_frame(e);
            if (!--d)
                blow_lands(e);
        }
        set_cnt(e, d);
        break;
    case 0x18:
        front_hurt(e);
        return;
    default:
        return;
    }
    draw(e);
}

/* Kind 16 (loc_4136): rises flapping fast, drops back down. */
static void kind16_fight(uint32_t e)
{
    uint8_t d;
    switch (routine_of(e)) {
    case 0x0C:
        if (!front_idle(e, 0x18))
            return;
        set_cnt(e, 8);
        set_sub(e, 0);
        /* fall through */
    case 0x10:
        set_routine(e, 0x10);
        move(e, 0, -2);
        d = cnt(e);
        if (tick(e, 1)) {
            other_frame(e);
            if (!--d) {
                set_routine(e, 0x14);
                d = 8;
                ram_w16(e + OBJ_MAPPING_FRAME, 0);
            }
        }
        set_cnt(e, d);
        break;
    case 0x14:
        move(e, 0, 4);
        if (counted(e))
            blow_lands(e);
        break;
    case 0x18:
        front_hurt(e);
        return;
    default:
        return;
    }
    draw(e);
}

/* Kind 2 (loc_3436): only stands there. */
static void kind2_fight(uint32_t e) { draw(e); }

/* Kind 4 (loc_3470): bobs up and down; it has no attack of its own. */
static void kind4_fight(uint32_t e)
{
    set_routine(e, 0x0C);
    if (ram_btst(e + 0x25, 7)) {
        ram_bclr(e + 0x25, 7);
    } else if (set_cnt(e, (uint8_t)((cnt(e) + 1) & 3)), cnt(e) == 0) {
        if (ram_u8(e + OBJ_SCRIPT_OFFS)) {
            move(e, 0, -2);
            if ((int16_t)(ram_u16(e + OBJ_Y_POS) - 0xE0) < 0) {
                ram_w16(e + OBJ_Y_POS, 0xE0);
                ram_w8(e + OBJ_SCRIPT_OFFS, 0);
            }
        } else {
            move(e, 0, 0x10);
            if ((int16_t)(ram_u16(e + OBJ_Y_POS) - 0x110) >= 0) {
                ram_w16(e + OBJ_Y_POS, 0x110);
                other_frame(e);
            }
        }
    }
    draw(e);
}

/* ---- back-row kinds ---- */

/* Routine $C of a back-row kind: true when the attack starts this frame. */
static bool back_idle(uint32_t e, uint16_t hurt, uint8_t count)
{
    set_routine(e, 0x0C);
    if (ram_btst(e + 0x25, 7)) {
        ram_bclr(e + 0x25, 7);
        set_routine(e, 0x10);
        set_cnt(e, count);
        return true;
    }
    if (ram_btst(e + 0x25, 6)) {
        ram_bclr(e + 0x25, 6);
        set_routine(e, hurt);
        set_cnt(e, 0x0A);
    }
    return false;
}

/* loc_4A16: one of the group's colours. */
static uint32_t group_colour(uint32_t e, unsigned off)
{
    return RAM_PALETTE_TABLE_BUFFER + (uint32_t)ram_u8(e + 0x2B) * 32 + off;
}

static void set_colour(uint32_t at, uint16_t v)
{
    ram_w16(at, v);
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, GSF2_UPDATE_CRAM);
}

/* loc_4A2A / loc_4A4E: one component (`mask`) a step darker / brighter. */
static void darker(uint32_t at, uint16_t mask, uint16_t step)
{
    uint16_t v = ram_u16(at);
    set_colour(at, (v & mask) ? (uint16_t)(v - step) : v);
}

static void brighter(uint32_t at, uint16_t mask, uint16_t step)
{
    uint16_t v = ram_u16(at);
    set_colour(at, (v & mask) != mask ? (uint16_t)(v + step) : v);
}

static void restore_colour(uint32_t e, unsigned off)
{
    set_colour(group_colour(e, off), bus_read16(ENEMY_PALETTES + (uint32_t)(uint16_t)(ram_u16(e + OBJ_ART_TILE) << 5) + off));
}

/* Kind 7 (loc_42E8): runs through its four frames. */
static void kind7_fight(uint32_t e)
{
    switch (routine_of(e)) {
    case 0x0C:
        if (!back_idle(e, 0x14, 0x0C))
            return;
        /* fall through */
    case 0x10:
        if (!tick(e, 3))
            return;
        ram_w16(e + OBJ_MAPPING_FRAME, (uint16_t)((ram_u16(e + OBJ_MAPPING_FRAME) + 2) & 6));
        if (counted(e))
            blow_lands(e);
        back_draw(e);
        return;
    case 0x14: case 0x18:
        back_hurt(e, 0x14);
        return;
    }
}

/* Kinds 8 and 24 (loc_444A, loc_437A): their frames forward to `last`,
 * back to the first, and once more. */
static void frames_there_and_back(uint32_t e, uint16_t last, uint16_t hurt)
{
    uint16_t r = routine_of(e);
    if (r == 0x0C) {
        if (!back_idle(e, hurt, 4))
            return;
        r = 0x10;
    }
    if (r == hurt || r == hurt + 4) {
        back_hurt(e, hurt);
        return;
    }
    uint16_t f = ram_u16(e + OBJ_MAPPING_FRAME);
    switch (r) {
    case 0x10: case 0x18:
        if (!tick(e, 3))
            return;
        f += 2;
        if (f == last + 2) {
            f = last;
            next(e);
        }
        break;
    case 0x14: case 0x1C:
        if (!tick(e, 3))
            return;
        f -= 2;
        if (f == 0)
            next(e);
        break;
    case 0x20:
        blow_lands(e);
        return;
    default:
        return;
    }
    ram_w16(e + OBJ_MAPPING_FRAME, f);
    back_draw(e);
}

static void kind8_fight(uint32_t e)  { frames_there_and_back(e, 0x0C, 0x24); }
static void kind24_fight(uint32_t e) { frames_there_and_back(e, 0x04, 0x24); }

/* Kinds 17 and 19 (loc_451A, loc_47BC): one colour fades and comes back
 * (17: the red of colour $18, then its frames flicker; 19: the green of
 * colour $1A). */
static void kind_glow(uint32_t e, unsigned off, uint16_t mask, uint16_t step, uint8_t speed,
                      uint16_t hurt, bool flicker)
{
    uint16_t r = routine_of(e);
    uint8_t d;
    switch (r) {
    case 0x0C:
        if (!back_idle(e, hurt, 4))
            return;
        /* fall through */
    case 0x10: case 0x14:
        r = routine_of(e);
        d = cnt(e);
        if (tick(e, speed)) {
            if (r == 0x10)
                darker(group_colour(e, off), mask, step);
            else
                brighter(group_colour(e, off), mask, step);
            d = (uint8_t)(cnt(e) - 1);
            if (!d) {
                next(e);
                d = r == 0x10 ? 4 : 3;
            }
        }
        set_cnt(e, d);
        back_draw(e);
        return;
    case 0x18:
        restore_colour(e, off);
        set_cnt(e, 6);
        if (flicker) {
            next(e);
        } else {
            set_routine(e, 0x0C);
            ram_bset(BF, 3);
        }
        back_draw(e);
        return;
    case 0x1C:
        if (flicker) {
            d = cnt(e);
            if (tick(e, 7)) {
                other_frame(e);
                if (!--d) {
                    ram_w16(e + OBJ_MAPPING_FRAME, 0);
                    blow_lands(e);
                }
            }
            set_cnt(e, d);
            back_draw(e);
            return;
        }
        /* fall through */
    default:
        if (r == hurt || r == hurt + 4)
            back_hurt(e, hurt);
        return;
    }
}

static void kind17_fight(uint32_t e) { kind_glow(e, 0x18, 0x0E, 0x02, 1, 0x20, true); }
static void kind19_fight(uint32_t e) { kind_glow(e, 0x1A, 0xE0, 0x20, 7, 0x1C, false); }

/* Kind 18 (loc_48EE): colour 8 shifts (darker, much brighter, back) . */
static void kind18_fight(uint32_t e)
{
    static const int16_t shift[3] = { -0x22, 0x222, -0x200 };
    uint16_t r = routine_of(e);
    if (r == 0x0C) {
        if (!back_idle(e, 0x1C, 7))
            return;
        r = 0x10;
    }
    if (r == 0x1C || r == 0x20) {
        back_hurt(e, 0x1C);
        return;
    }
    if (r < 0x10 || r > 0x18 || !tick(e, 3))
        return;
    uint32_t at = group_colour(e, 8);
    set_colour(at, (uint16_t)(ram_u16(at) + shift[(r - 0x10) / 4]));
    if (counted(e)) {
        if (r == 0x18)
            blow_lands(e);
        else
            next(e);
        set_cnt(e, 7);
    }
    back_draw(e);
}

/* Kind 20 (loc_4686): throws something that arcs over the party. */
#define PROJECTILE_OBJECT 0x00475Au
#define PROJECTILE_FRAMES 0x021B34u
#define PROJECTILE_PATH   0x004780u

static void kind20_fight(uint32_t e)
{
    switch (routine_of(e)) {
    case 0x0C:
        if (!back_idle(e, 0x14, 0x28))
            return;
        {   /* loc_4704 */
            uint32_t o = FindFreeSlotInTertObjTable();
            if (o) {
                ram_w16(o, 0xC000);
                ram_w32(o + OBJ_UPDATE_ADDR, PROJECTILE_OBJECT);
                ram_w16(o + OBJ_ART_TILE, (uint16_t)((ram_u8(e + 0x2B) & 3) << 13));
                ram_w32(o + OBJ_MAPPINGS, PROJECTILE_FRAMES);
                ram_w16(o + OBJ_SPRITE_X_POS, (uint16_t)(ram_u16(e + OBJ_X_POS) * 4 + 0x98));
                ram_w16(o + OBJ_SPRITE_Y_POS, 0xC0);
                ram_w16(o + OBJ_MAPPING_FRAME, 0);
                ram_w16(o + OBJ_FRAME_COUNTER, 0);
                ram_w32(o + 0x30, PROJECTILE_PATH);
                ram_w16(o + OBJ_SPRITE_TYPE, 0x14);
            }
        }
        /* fall through */
    case 0x10:
        if (counted(e))
            blow_lands(e);
        return;
    case 0x14: case 0x18:
        back_hurt(e, 0x14);
        return;
    }
}

/* loc_475A: the thrown thing follows its path, then vanishes. */
void Obj_EnemyProjectile(uint32_t o)
{
    uint32_t path = ram_u32(o + 0x30);
    if (!bus_read16(path)) {
        ram_w16(o, 0);
        return;
    }
    int dx = (int8_t)bus_read8(path), dy = (int8_t)bus_read8(path + 1);
    ram_w32(o + 0x30, path + 2);
    ram_w16(o + OBJ_SPRITE_X_POS, (uint16_t)(ram_u16(o + OBJ_SPRITE_X_POS) + dx));
    ram_w16(o + OBJ_SPRITE_Y_POS, (uint16_t)(ram_u16(o + OBJ_SPRITE_Y_POS) + dy));
    Obj_LoadSpriteInFront(o);
}

/* ---- the kinds ---- */

typedef void (*EnemyFight)(uint32_t e);

static const struct { uint32_t addr; EnemyFight fight; } k_enemy_kinds[] = {
    { 0x3436, kind2_fight },  { 0x424E, kind3_fight },  { 0x3470, kind4_fight },
    { 0x34F2, kind5_fight },  { 0x3668, kind6_fight },  { 0x42E8, kind7_fight },
    { 0x444A, kind8_fight },  { 0x37CA, kind9_fight },  { 0x38BA, kind10_fight },
    { 0x39D6, kind11_fight }, { 0x3B4E, kind12_fight }, { 0x3D02, kind13_fight },
    { 0x3E7A, kind14_fight }, { 0x4070, kind15_fight }, { 0x4136, kind16_fight },
    { 0x451A, kind17_fight }, { 0x48EE, kind18_fight }, { 0x47BC, kind19_fight },
    { 0x4686, kind20_fight }, { 0x437A, kind24_fight },
};

static EnemyFight fight_of(uint32_t kind)
{
    for (unsigned i = 0; i < sizeof(k_enemy_kinds) / sizeof(k_enemy_kinds[0]); i++)
        if (k_enemy_kinds[i].addr == kind)
            return k_enemy_kinds[i].fight;
    return NULL;
}

/* Every enemy kind in EnemyObjOffset. Kinds 0 and 1 (loc_50C4, loc_51EE)
 * only appear: they never join the fight. Kinds 21-23, the Dark Force's
 * body and hands, are in darkforce.c. */
void Obj_BattleEnemy(uint32_t e)
{
    uint32_t kind = ram_u32(e + OBJ_UPDATE_ADDR);
    bool back = ram_u8(e + 0x2A) != 0;
    EnemyFight fight = fight_of(kind);
    if (fight)
        BattleEnemyJoin(e, !back);
    if (back) {
        switch (routine_of(e)) {
        case 0x00: back_init(e); return;
        case 0x04: case 0x08: back_appear(e); return;
        default: if (fight) fight(e); return;
        }
    }
    switch (routine_of(e)) {
    case 0x00: front_init(e); return;
    case 0x04: case 0x08: front_appear(e); return;
    default:
        if (fight)
            fight(e);
        else
            draw(e);
        return;
    }
}

/* ---- weapon effects (Obj_BattleWeapon, Obj_BattleWeapon2) ---------------- */

static const struct { uint32_t addr; uint8_t sfx; bool front; } k_weapons[] = {
    { 0x182DE, 0xB4, false },   /* Obj_Sword */
    { 0x182F4, 0xB3, false },   /* Obj_Claw */
    { 0x18308, 0xB2, false },   /* Obj_Staff */
    { 0x1831C, 0xB4, false },   /* Obj_Knife */
    { 0x18330, 0xC7, false },   /* Obj_Needler */
    { 0x18344, 0xB5, false },   /* Obj_Shot */
    { 0x18358, 0xB1, true  },   /* Obj_Slicer */
    { 0x1836E, 0xB8, false },   /* Obj_Bow */
};
#define OBJ_BATTLE_WEAPON  0x018380u
#define OBJ_BATTLE_WEAPON2 0x018434u

static void battle_weapon(uint32_t o, bool front);

void Obj_Weapon(uint32_t o)
{
    uint32_t addr = ram_u32(o + OBJ_UPDATE_ADDR);
    for (unsigned i = 0; i < sizeof(k_weapons) / sizeof(k_weapons[0]); i++)
        if (k_weapons[i].addr == addr) {
            UpdateSFX(k_weapons[i].sfx);
            ram_w32(o + OBJ_UPDATE_ADDR, k_weapons[i].front ? OBJ_BATTLE_WEAPON2 : OBJ_BATTLE_WEAPON);
            battle_weapon(o, k_weapons[i].front);
            return;
        }
}

void Obj_BattleWeapon(uint32_t o)  { battle_weapon(o, false); }
void Obj_BattleWeapon2(uint32_t o) { battle_weapon(o, true); }

static void battle_weapon(uint32_t o, bool front)
{
    switch (routine_of(o)) {
    case 0x00:   /* loc_18870 */
        set_routine(o, 4);
        ram_w8(o + OBJ_FRAME_COUNTER, 3);
        ram_w8(o + 0x0D, 0);
        return;
    case 0x10:   /* loc_1893C: done, the blow lands */
        set_routine(o, 4);
        ram_bset(BF, 3);
        ram_w16(o, 0);
        return;
    default:
        break;
    }
    /* loc_1839C: three frames of 3 VBlank-steps each, in the weapon's colours. */
    uint16_t kind = ram_u16(o + 0x30);
    uint32_t pal = WEAPON_PALETTES + kind + kind / 2;
    ram_w16(RAM_PALETTE_TABLE_BUFFER + 0x22, bus_read16(pal));
    ram_w16(RAM_PALETTE_TABLE_BUFFER + 0x24, bus_read16(pal + 2));
    ram_w16(RAM_PALETTE_TABLE_BUFFER + 0x26, bus_read16(pal + 4));
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, GSF2_UPDATE_CRAM);
    ram_w16(o + OBJ_SPRITE_TYPE, 0x14);
    uint32_t maps = WEAPON_MAPPINGS + (uint32_t)kind * 6 + (routine_of(o) - 4);
    ram_w32(o + OBJ_MAPPINGS, bus_read32(maps));
    ram_w16(o + OBJ_ART_TILE, 0x2000);
    uint32_t target = 0xFFFF0000u | ram_u16(B_TARGET);
    if (ram_u8(target + 0x2E) >= 6)   /* back row: the larger frames */
        ram_w32(o + OBJ_MAPPINGS, bus_read32(maps + 0xC));
    uint8_t t = (uint8_t)(ram_u8(o + OBJ_FRAME_COUNTER) - 1);
    if (!t) {
        next(o);
        t = 4;
    }
    ram_w8(o + OBJ_FRAME_COUNTER, t);
    uint16_t x, y;
    BattleFighterPosition(target, &x, &y);
    ram_w16(o + OBJ_SPRITE_X_POS, x);
    if (front) {
        ram_w16(o + OBJ_SPRITE_Y_POS, (uint16_t)(y - 0x14));
        Obj_LoadSpriteFront(o);
    } else {
        ram_w16(o + OBJ_SPRITE_Y_POS, y);
        Obj_LoadSprite(o);
    }
}

/* ---- target cursors --------------------------------------------------------- */

/* loc_C9C2 */
void BattleTargetCursorsClear(void)
{
    for (int i = 0; i < 10; i++)
        ram_w16(RAM_CURSORS + (uint32_t)i * OBJ_SIZE, 0);
    ram_w32(0xFFFFDC24u, bus_read32(CURSOR_PALETTE));
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, GSF2_UPDATE_CRAM);
}

/* loc_C9E6: one blinking arrow over each target in the target list. */
void BattleTargetCursorsShow(void)
{
    int n = ram_u16(RAM_TARGETS) / 2;
    uint32_t c = RAM_CURSORS;
    for (int i = 0; i < n; i++, c += OBJ_SIZE) {
        uint32_t t = 0xFFFF0000u | ram_u16(RAM_TARGETS + 2 + (uint32_t)i * 2);
        ram_w16(c, 0xC000);
        ram_w16(c + OBJ_ROUTINE, 0);
        ram_w32(c + OBJ_UPDATE_ADDR, CURSOR_OBJECT);
        ram_w16(c + OBJ_SPRITE_TYPE, 0x14);
        ram_w16(c + OBJ_ART_TILE, 0x2000);
        uint16_t x, y;
        BattleFighterPosition(t, &x, &y);
        ram_w16(c + OBJ_SPRITE_X_POS, x);
        ram_w16(c + OBJ_SPRITE_Y_POS, y);
        uint32_t frames;
        if (ram_btst(0xFFFFD008u, 1))
            frames = y < 0x110 ? CURSOR_FRAMES_MID : CURSOR_FRAMES_LOW;
        else if (y < 0xF0)
            frames = CURSOR_FRAMES_MID;
        else if (y < 0x110)
            frames = CURSOR_FRAMES_HIGH;
        else
            frames = CURSOR_FRAMES_LOW;
        ram_w32(c + OBJ_MAPPINGS, frames);
    }
    ram_w32(0xFFFFDC24u, 0x062600EAu);
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, GSF2_UPDATE_CRAM);
}

/* loc_CA7A */
void Obj_BattleTargetCursor(uint32_t o)
{
    if (routine_of(o) == 0) {
        ram_w16(o + OBJ_MAPPING_FRAME, 0);
        ram_w16(o + OBJ_FRAME_COUNTER, 0);
        next(o);
    }
    ram_w8(o + OBJ_FRAME_COUNTER, (uint8_t)(ram_u8(o + OBJ_FRAME_COUNTER) + 1));
    if (!(ram_u8(o + OBJ_FRAME_COUNTER) & 8))
        Obj_LoadSprite(o);
}

/* ---- technique effects (TechniqueObjPtrs $CC84, Obj_Foi ... Obj_Gires2) ----
 *
 * Each kind plays its sound, takes a position, then shows a run of frames
 * (three VBlank-steps each) and finally sets $FFFFD008 bit 6: the technique
 * has landed. $30 is the effect number (technique data +$B, a multiple
 * of 4). */

enum { T_END, T_AT_TARGET_FROM_ACTOR, T_AT_TARGET, T_AT_ACTOR, T_AT_PARTY,
       T_FRAME_FOI, T_FRAME, T_FRAME_2, T_FRAME_GIRES2 };

typedef struct {
    uint32_t addr;
    uint8_t  steps[16];   /* after the sound (loc_18884), in order */
} TechObject;

#define RUN5(f)  f, f, f, f, f
static const TechObject k_tech_objects[] = {
    { 0x184EE, { T_AT_TARGET_FROM_ACTOR, RUN5(T_FRAME_FOI), T_AT_TARGET,
                 RUN5(T_FRAME), T_FRAME, T_FRAME, T_END } },                       /* Obj_Foi */
    { 0x18536, { T_AT_TARGET, RUN5(T_FRAME), RUN5(T_FRAME), T_FRAME, T_FRAME, T_END } },   /* Obj_Zan */
    { 0x1857A, { T_AT_TARGET, RUN5(T_FRAME), T_END } },                            /* Obj_Res */
    { 0x185A2, { T_AT_TARGET, RUN5(T_FRAME), T_FRAME, T_FRAME, T_FRAME, T_FRAME, T_END } },           /* Obj_Fanbi */
    { 0x185DA, { T_AT_ACTOR, RUN5(T_FRAME), T_END } },                             /* Obj_Ner */
    { 0x18602, { T_AT_PARTY, RUN5(T_FRAME), T_END } },                             /* Obj_Rimit */
    { 0x1862A, { T_AT_ACTOR, RUN5(T_FRAME), T_AT_TARGET, RUN5(T_FRAME), T_END } }, /* Obj_Nasak */
    { 0x1866A, { T_AT_TARGET, RUN5(T_FRAME_2), RUN5(T_FRAME_2), T_FRAME_2, T_FRAME_2, T_END } },  /* Obj_Foi2 */
    { 0x186AE, { T_AT_TARGET, RUN5(T_FRAME_GIRES2), T_END } },                     /* Obj_Gires2 */
};

#define TECH_SOUNDS        0x01894Cu
#define TECH_PALETTES      0x038712u
#define TECH_FRAMES        0x038292u
#define TECH_FRAMES_FRONT  0x0385D2u
#define TECH_FRAMES_2      0x018980u
#define TECH_FRAMES_GIRES2 0x018A40u

static void tech_colours(uint16_t effect)
{
    uint32_t pal = TECH_PALETTES + effect + effect / 2;
    for (uint32_t i = 0; i < 6; i += 2)
        ram_w16(RAM_PALETTE_TABLE_BUFFER + 0x22 + i, bus_read16(pal + i));
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, GSF2_UPDATE_CRAM);
}

static void tech_at(uint32_t o, uint32_t who, uint32_t y_from)
{
    uint16_t x, y;
    BattleFighterPosition(who, &x, &y);
    ram_w16(o + OBJ_SPRITE_X_POS, x);
    if (y_from != who)
        BattleFighterPosition(y_from, &x, &y);
    ram_w16(o + OBJ_SPRITE_Y_POS, (uint16_t)(y - 0x18));
}

void Obj_Technique(uint32_t o)
{
    const TechObject *t = NULL;
    uint32_t addr = ram_u32(o + OBJ_UPDATE_ADDR);
    for (unsigned i = 0; i < sizeof(k_tech_objects) / sizeof(k_tech_objects[0]); i++)
        if (k_tech_objects[i].addr == addr)
            t = &k_tech_objects[i];
    if (!t)
        return;
    uint16_t effect = ram_u16(o + 0x30);
    uint16_t r = routine_of(o);
    if (r == 0) {   /* loc_18884 */
        UpdateSFX((uint8_t)bus_read16(TECH_SOUNDS + effect / 2));
        set_routine(o, 4);
        ram_w8(o + OBJ_FRAME_COUNTER, 3);
        ram_w8(o + 0x0D, 0);
        return;
    }
    uint32_t actor = 0xFFFF0000u | ram_u16(B_ACTOR);
    uint32_t target = 0xFFFF0000u | ram_u16(B_TARGET);
    unsigned step = t->steps[r / 4 - 1];
    uint16_t frame = (uint16_t)(r - 8);   /* d2: 4 bytes per frame */
    uint32_t maps;
    switch (step) {
    case T_END:   /* loc_1892C */
        set_routine(o, 4);
        ram_bset(0xFFFFD008u, 6);
        ram_w16(o, 0);
        return;
    case T_AT_TARGET_FROM_ACTOR:   /* loc_188AE */
        next(o);
        tech_at(o, target, actor);
        return;
    case T_AT_TARGET:   /* loc_188D6 */
        next(o);
        tech_at(o, target, target);
        return;
    case T_AT_ACTOR:   /* loc_188F4 */
        next(o);
        tech_at(o, actor, actor);
        return;
    case T_AT_PARTY:   /* loc_18912 */
        next(o);
        ram_w16(o + OBJ_X_POS, 0x198);
        ram_w16(o + OBJ_Y_POS, 0x148);
        Obj_SpritePosOnScreenTest(o);
        return;
    case T_FRAME_FOI:   /* loc_1873C: smaller frames on the front row */
        tech_colours(effect);
        if (ram_u8(target + 0x2E) >= 6)
            maps = TECH_FRAMES + effect * 13u + frame;
        else
            maps = TECH_FRAMES_FRONT + effect * 5u + frame;
        break;
    case T_FRAME:   /* loc_18706 */
        tech_colours(effect);
        maps = TECH_FRAMES + effect * 13u + frame;
        break;
    case T_FRAME_2:   /* loc_1879E */
        tech_colours((uint16_t)(effect - 0x48));
        maps = TECH_FRAMES_2 + (uint32_t)(uint16_t)(effect - 0x48) * 12u + frame;
        break;
    default:   /* T_FRAME_GIRES2, loc_187D4 */
        tech_colours((uint16_t)(effect - 0x48));
        maps = TECH_FRAMES_GIRES2 + frame;
        break;
    }
    ram_w16(o + OBJ_SPRITE_TYPE, 0x14);
    ram_w32(o + OBJ_MAPPINGS, bus_read32(maps));
    ram_w16(o + OBJ_ART_TILE, 0x2000);
    /* loc_187F4 */
    uint8_t c = (uint8_t)(ram_u8(o + OBJ_FRAME_COUNTER) - 1);
    if (!c) {
        next(o);
        c = 3;
    }
    ram_w8(o + OBJ_FRAME_COUNTER, c);
    if (bus_read32(maps))   /* the tables have empty places; drawing one would wreck the memory */
        Obj_LoadSpriteInFront(o);
}
