/*
 * darkforce.c - the Dark Force, the last fight of every generation
 * (loc_5F9C ... loc_6672).
 *
 * The Dark Force is not built from an enemy formation like other foes. It
 * is four objects, each taking two slots of the tertiary table (the second
 * slot is an empty object, loc_5F9A, so the first can use fields up to $7F):
 *
 *   $C980  the body: a picture in plane A, moved by vertical scrolling. It
 *          rises while four lines of text are shown, flashes white, and
 *          then fights. When its HP run out it sinks shaking and the whole
 *          Dark Force goes away.
 *   $CA00  the right hand and
 *   $CA80  the left hand: sprites that come up beside the body. Each can be
 *          disabled on its own; they sink with the body.
 *   $CB00  a sprite over the body that shows for half a second each time
 *          the body has attacked.
 *
 * The hands and the flash follow the body's routine ($C982) and its
 * scroll position ($C99C).
 */
#include "game.h"
#include "window.h"
#include "rom_addresses.h"
#include "vdp.h"

#define BF               0xFFFFD00Au
#define RAM_ENEMY_SLOTS  0xFFFFD0EAu
#define RAM_ENEMIES_ALIVE 0xFFFFD102u
#define RAM_VSCROLL      0xFFFF4000u
#define B_DAMAGE         WV(0x74)
#define B_CURSOR         WV(0x0C)
#define B_EXPERIENCE     WV(0x80)
#define B_MESETA         WV(0x84)

#define DF_BODY          0xFFFFC980u
#define DF_BODY_ROUTINE  (DF_BODY + OBJ_ROUTINE)
#define DF_BODY_SCROLL   (DF_BODY + OBJ_SPRITE_Y_POS)
#define DF_BODY_ATTACKED (DF_BODY + 0x68)

#define ENEMY_BODY       0x03BDF0u
#define ENEMY_RIGHT_HAND 0x03AC44u
#define ENEMY_LEFT_HAND  0x03AC62u
#define MAPS_LEFT_HAND   0x021A42u
#define MAPS_RIGHT_HAND  0x021A5Cu
#define MAPS_FLASH       0x021A76u
#define WIN_BATTLE_MESSAGE 0x03D8E6u
#define BATTLE_UI_PALETTE  0x03D7DEu
#define SFX_DISABLED     0xCF
#define SFX_SHUTTLE      0xDD

/* The four lines the Dark Force speaks as it rises (USA/EU script). */
static const uint32_t k_intro_lines[4] = { 0x02F8D4u, 0x02F906u, 0x02F938u, 0x02F96Au };

/* Movement paths: a count, then that many steps. */
#define BODY_ATTACK      0x00667Eu   /* dy bytes */
#define BODY_HURT        0x006694u
#define RIGHT_ATTACK     0x0066A4u   /* (dx, dy) pairs */
#define RIGHT_HURT       0x0066C6u
#define LEFT_ATTACK      0x0066DEu
#define LEFT_HURT        0x006700u

static uint16_t routine_of(uint32_t o)               { return ram_u16(o + OBJ_ROUTINE); }
static void     set_routine(uint32_t o, uint16_t r)  { ram_w16(o + OBJ_ROUTINE, r); }
static void     next(uint32_t o)                     { set_routine(o, (uint16_t)(routine_of(o) + 4)); }
/* btst + bclr: true if the bit was set. */
static bool take_bit(uint32_t a, int bit)
{
    bool was = ram_btst(a, bit);
    ram_bclr(a, bit);
    return was;
}

static uint16_t body_routine(void)                   { return ram_u16(DF_BODY_ROUTINE); }
static uint16_t body_scroll(void)                    { return ram_u16(DF_BODY_SCROLL); }

/* Counts the byte at $C up to the mask; true when it wraps to 0. */
static bool every(uint32_t o, uint8_t mask)
{
    uint8_t c = (uint8_t)((ram_u8(o + OBJ_FRAME_COUNTER) + 1) & mask);
    ram_w8(o + OBJ_FRAME_COUNTER, c);
    return c == 0;
}

static void start_path(uint32_t o, uint32_t path, uint16_t routine)
{
    set_routine(o, routine);
    ram_w16(o + OBJ_FRAME_COUNTER, bus_read16(path));
    ram_w32(o + 0x64, path + 2);
}

/* One step of a path; false once it is done. */
static bool path_step(uint32_t o, bool with_x)
{
    uint16_t c = ram_u16(o + OBJ_FRAME_COUNTER);
    ram_w16(o + OBJ_FRAME_COUNTER, (uint16_t)(c - 1));
    if (c == 0)
        return false;
    uint32_t p = ram_u32(o + 0x64);
    if (with_x)
        ram_w16(o + OBJ_SPRITE_X_POS, (uint16_t)(ram_u16(o + OBJ_SPRITE_X_POS) + (int8_t)bus_read8(p++)));
    ram_w16(o + OBJ_SPRITE_Y_POS, (uint16_t)(ram_u16(o + OBJ_SPRITE_Y_POS) + (int8_t)bus_read8(p++)));
    ram_w32(o + 0x64, p);
    return true;
}

/* A hit is over: true while the part still has HP. */
static bool take_damage(uint32_t o)
{
    ram_bset(BF, 2);
    int16_t hp = (int16_t)(ram_u16(o + 0x32) - ram_u16(B_DAMAGE));
    ram_w16(o + 0x32, (uint16_t)hp);
    return hp > 0;
}

/* loc_664E: the body's picture in plane A follows its scroll position. */
static void body_scroll_planes(uint32_t o)
{
    uint16_t y = ram_u16(o + OBJ_SPRITE_Y_POS);
    uint16_t row = (uint16_t)((int16_t)y >> 3);
    ram_w16(0xFFFFD21Cu, row);
    ram_w16(RAM_CAMERA_X_POS, row);
    for (uint32_t i = 0; i < 0x50; i += 4)
        ram_w32(RAM_VSCROLL + i, (uint32_t)y << 16);
    dma_queue_add(RAM_VSCROLL, 0x70C6u, 0, 0x50);
}

/* ---- the body (loc_5F9C) ------------------------------------------------- */

static void body_init(uint32_t o)
{
    ram_w32(B_EXPERIENCE, 0);
    ram_w32(B_MESETA, 0);
    ram_w8(o + 0x28, 0x28);
    ram_w8(o + 0x29, 6);
    ram_w16(RAM_ENEMY_SLOTS + 0x0A * 2, (uint16_t)o);
    ram_w16(o + 0x32, 8000);
    ram_w8(o + 0x24, 100);
    ram_w16(o + 0x30, 100);
    ram_w8(o + 0x2A, 2);
    ram_w8(o + 0x2B, 3);
    ram_w8(o + 0x2C, 3);
    ram_w8(o + 0x2E, 0x0A);
    ram_w8(o + 0x2D, 0);
    ram_w32(o + 0x3C, ENEMY_BODY);
    ram_w8(o + 0x25, 0);
    ram_w16(o + OBJ_SPRITE_Y_POS, 0xFFC0);
    ram_w16(o + OBJ_FRAME_COUNTER, 0);
    next(o);
    ram_w16(o + OBJ_X_POS, 0);
    ram_w16(o + OBJ_Y_POS, 0xA0);
    body_scroll_planes(o);
}

void Obj_DarkForceBody(uint32_t o)
{
    uint16_t r = routine_of(o);
    switch (r) {
    case 0x00:
        body_init(o);
        return;
    case 0x04: case 0x10: case 0x1C: case 0x28:   /* a line of its speech */
        if (every(o, 0x1F)) {
            next(o);
            ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)(k_intro_lines[(r - 4) / 0x0C] - ADDR_GameScript));
            MainGame_GameScript();
            ram_w16(RAM_GAME_GENERAL_ROUTINE, 0);
            ram_w8(B_CURSOR, 3);
        }
        return;
    case 0x08: case 0x14: case 0x20: case 0x2C:   /* until the text is done */
        if (!ram_btst(RAM_SCRIPT_FLAGS, 6))
            next(o);
        return;
    case 0x0C: case 0x18: case 0x24: case 0x30:   /* rise a little */
        if (every(o, 0x0F))
            next(o);
        ram_w16(o + OBJ_SPRITE_Y_POS, (uint16_t)(body_scroll() - 1));
        body_scroll_planes(o);
        return;
    case 0x34:   /* a white flash */
        FadeToWhite();
        FadeFromWhite();
        next(o);
        ram_w16(o + OBJ_FRAME_COUNTER, 0);
        return;
    case 0x38: case 0x3C: case 0x40: case 0x44:   /* the hands come up */
        if (every(o, 0x1F))
            next(o);
        return;
    case 0x48:
        ram_w8(o + OBJ_FRAME_COUNTER, 0x28);
        next(o);
        /* fall through */
    case 0x4C: {   /* settle down */
        uint8_t c = (uint8_t)(ram_u8(o + OBJ_FRAME_COUNTER) - 1);
        ram_w8(o + OBJ_FRAME_COUNTER, c);
        if (c == 0)
            next(o);
        ram_w16(o + OBJ_SPRITE_Y_POS, (uint16_t)(body_scroll() + 4));
        body_scroll_planes(o);
        return;
    }
    case 0x50:   /* the battle window: the fight begins */
        vdp_write_ctrl16(0x9293);
        Win_LoadAttributes(WIN_BATTLE_MESSAGE);
        ram_w16(WV(0x7C), 0);
        ram_w16(WV(0x7E), ram_u16(WV(0x42)));
        ram_w8(B_CURSOR, 0);
        next(o);
        ram_w16(0xFFFFDC02u, bus_read16(BATTLE_UI_PALETTE));
        ram_w32(0xFFFFDC04u, bus_read32(BATTLE_UI_PALETTE + 2));
        ram_w32(0xFFFFDC20u, bus_read32(BATTLE_UI_PALETTE + 6));
        ram_w32(0xFFFFDC24u, bus_read32(BATTLE_UI_PALETTE + 10));
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 6);
        return;
    case 0x54:   /* waiting for its turn or a blow */
        BattleEnemyJoin(o, false);
        if (take_bit(o + 0x25, 7))
            start_path(o, BODY_ATTACK, 0x58);
        else if (take_bit(o + 0x25, 6))
            start_path(o, BODY_HURT, 0x5C);
        return;
    case 0x58:   /* lunges */
        if (path_step(o, false)) {
            body_scroll_planes(o);
            return;
        }
        set_routine(o, 0x54);
        ram_w8(o + 0x68, 0xFF);
        ram_bset(BF, 3);
        return;
    case 0x5C:   /* shakes from a blow */
        if (path_step(o, false)) {
            body_scroll_planes(o);
            return;
        }
        if (take_damage(o)) {
            set_routine(o, 0x54);
            return;
        }
        UpdateSFX(SFX_SHUTTLE);
        ram_w16(RAM_ENEMIES_ALIVE, 0);
        next(o);
        ram_w8(o + OBJ_FRAME_COUNTER, 0x1C);
        return;
    case 0x60: {   /* sinks, shaking */
        uint8_t c = (uint8_t)(ram_u8(o + OBJ_FRAME_COUNTER) - 1);
        ram_w8(o + OBJ_FRAME_COUNTER, c);
        if (c == 0)
            next(o);
        ram_w16(o + OBJ_SPRITE_Y_POS, (uint16_t)(body_scroll() - 8));
        next(o);
        body_scroll_planes(o);
        return;
    }
    case 0x64:
        ram_w16(o + OBJ_SPRITE_Y_POS, (uint16_t)(body_scroll() + 2));
        set_routine(o, 0x60);
        body_scroll_planes(o);
        return;
    default:   /* gone, with its hands and the flash */
        ram_w16(o, 0);
        ram_w16(o + 0x80, 0);
        ram_w16(o + 0x100, 0);
        ram_w16(o + 0x180, 0);
        return;
    }
}

/* ---- the hands (loc_62A6 right, loc_626E left) --------------------------- */

static void hand_init(uint32_t o, bool right)
{
    ram_w16(o + 0x32, right ? 1200 : 300);
    ram_w8(o + 0x24, right ? 0x82 : 0x3C);
    ram_w16(o + 0x30, 100);
    ram_w8(o + 0x2A, 0);
    ram_w8(o + 0x2B, right ? 0 : 1);
    ram_w8(o + 0x2C, right ? 0 : 1);
    ram_w8(o + 0x2D, 0);
    ram_w8(o + 0x2E, 0x0A);
    ram_w32(o + 0x3C, right ? ENEMY_RIGHT_HAND : ENEMY_LEFT_HAND);
    ram_w8(o + 0x25, 0);
    uint16_t x = right ? 0xB0 : 0x190;
    ram_w16(o + OBJ_SPRITE_X_POS, x);
    ram_w16(o + OBJ_X_POS, x);
    ram_w16(o + OBJ_Y_POS, 0xF8);
    ram_w32(o + OBJ_MAPPINGS, right ? MAPS_RIGHT_HAND : MAPS_LEFT_HAND);
    uint16_t slot = right ? 0 : 3;
    ram_w16(o + 0x70, slot);
    ram_w16(RAM_ENEMY_SLOTS + slot * 2, (uint16_t)o);
    ram_w16(o + OBJ_SPRITE_Y_POS, 0x140);
    ram_w16(o + OBJ_SPRITE_TYPE, 0x14);
    ram_w16(o + OBJ_FRAME_COUNTER, 0);
    ram_w16(o + OBJ_MAPPING_FRAME, 0);
    ram_w16(o + OBJ_ART_TILE, 0x4000);
    ram_w8(o + 0x29, 0x38);
    ram_w8(o + 0x28, 0x40);
    next(o);
}

/* loc_657C / loc_6582: sinks with the body, then goes. */
static void hand_sink(uint32_t o)
{
    set_routine(o, 0x2C);
    uint16_t y = (uint16_t)(0x108 - body_scroll());
    if (y >= 0x160) {
        ram_w16(o, 0);
        return;
    }
    ram_w16(o + OBJ_SPRITE_Y_POS, y);
    Obj_LoadSprite(o);
}

static void hand(uint32_t o, bool right)
{
    switch (routine_of(o)) {
    case 0x00:
        hand_init(o, right);
        return;
    case 0x04:   /* wait for its turn to come up */
        if (body_routine() == (right ? 0x40 : 0x44)) {
            next(o);
            ram_w8(o + OBJ_FRAME_COUNTER, 0x0C);
        }
        return;
    case 0x08: {
        uint8_t c = (uint8_t)(ram_u8(o + OBJ_FRAME_COUNTER) - 1);
        ram_w8(o + OBJ_FRAME_COUNTER, c);
        if (c == 0) {
            next(o);
            ram_w8(o + OBJ_FRAME_COUNTER, 0x0C);
        }
        ram_w16(o + OBJ_SPRITE_Y_POS, (uint16_t)(ram_u16(o + OBJ_SPRITE_Y_POS) - 4));
        Obj_LoadSprite(o);
        return;
    }
    case 0x0C: {
        uint8_t c = (uint8_t)(ram_u8(o + OBJ_FRAME_COUNTER) - 1);
        ram_w8(o + OBJ_FRAME_COUNTER, c);
        if (c == 0)
            next(o);
        ram_w16(o + OBJ_SPRITE_Y_POS, (uint16_t)(ram_u16(o + OBJ_SPRITE_Y_POS) + 2));
        Obj_LoadSprite(o);
        return;
    }
    case 0x10: {   /* keep beside the body while it settles */
        uint16_t y = (uint16_t)(0x110 - body_scroll());
        if (y < ram_u16(o + OBJ_SPRITE_Y_POS))
            ram_w16(o + OBJ_SPRITE_Y_POS, y);
        if (body_routine() == 0x50)
            next(o);
        Obj_LoadSprite(o);
        return;
    }
    case 0x14:   /* waiting for its turn or a blow */
        if (body_routine() >= 0x60) {
            hand_sink(o);
            return;
        }
        BattleEnemyJoin(o, true);
        if (take_bit(o + 0x25, 7))
            start_path(o, right ? RIGHT_ATTACK : LEFT_ATTACK, 0x18);
        else if (take_bit(o + 0x25, 6))
            start_path(o, right ? RIGHT_HURT : LEFT_HURT, 0x1C);
        Obj_LoadSprite(o);
        return;
    case 0x18:   /* strikes */
        if (!path_step(o, true)) {
            set_routine(o, 0x14);
            ram_bset(BF, 3);
        }
        Obj_LoadSprite(o);
        return;
    case 0x1C:   /* shakes from a blow */
        if (!path_step(o, true)) {
            if (take_damage(o)) {
                set_routine(o, 0x14);
            } else {   /* disabled */
                UpdateSFX(SFX_DISABLED);
                ram_w16(RAM_ENEMIES_ALIVE,
                        (uint16_t)(ram_u16(RAM_ENEMIES_ALIVE) & ~(1u << (ram_u16(o + 0x70) & 15))));
                next(o);
                ram_w8(o + OBJ_FRAME_COUNTER, 0x19);
            }
        }
        Obj_LoadSprite(o);
        return;
    case 0x20: case 0x24: case 0x28:   /* disabled: still there */
        if (body_routine() == 0x60) {
            hand_sink(o);
            return;
        }
        Obj_LoadSprite(o);
        return;
    default:
        hand_sink(o);
        return;
    }
}

void Obj_DarkForceRightHand(uint32_t o) { hand(o, true); }
void Obj_DarkForceLeftHand(uint32_t o)  { hand(o, false); }

/* ---- the flash over the body after it attacks (loc_65A0) ----------------- */

void Obj_DarkForceFlash(uint32_t o)
{
    switch (routine_of(o)) {
    case 0x00:
        ram_w32(o + OBJ_MAPPINGS, MAPS_FLASH);
        ram_w16(o + OBJ_ART_TILE, 0x2000);
        ram_w16(o + OBJ_SPRITE_X_POS, 0x120);
        ram_w16(o + OBJ_X_POS, 0x120);
        ram_w16(o + OBJ_SPRITE_Y_POS, 0xE0);
        ram_w16(o + OBJ_Y_POS, 0xE0);
        ram_w16(o + OBJ_SPRITE_TYPE, 0x14);
        ram_w16(o + OBJ_FRAME_COUNTER, 0);
        ram_w16(o + OBJ_MAPPING_FRAME, 0);
        next(o);
        return;
    case 0x04:
        if (body_routine() == 0x60) {
            set_routine(o, 0x0C);
        } else if (ram_u8(DF_BODY_ATTACKED) & 0x80) {
            ram_w16(o + OBJ_FRAME_COUNTER, 0);
            next(o);
        }
        return;
    case 0x08:
        if (!every(o, 0x1F)) {
            Obj_LoadSprite(o);
            return;
        }
        ram_w8(DF_BODY_ATTACKED, 0);
        set_routine(o, 0x04);
        return;
    default: {
        uint16_t y = (uint16_t)(0xF8 - body_scroll());
        if (y >= 0x160) {
            ram_w16(o, 0);
            return;
        }
        ram_w16(o + OBJ_SPRITE_Y_POS, y);
        Obj_LoadSprite(o);
        return;
    }
    }
}

/* loc_5F9A: the second slot of each part. */
void Obj_DarkForceSlot(uint32_t o) { (void)o; }
