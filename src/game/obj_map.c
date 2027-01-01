/*
 * obj_map.c - walking around the field: the map control object (the
 * player's input, collision and scrolling) and the party members who
 * follow it (disasm: Obj_MapControls $2E22, Obj_MapCharacter $4B68 and the
 * helpers loc_6718 ... loc_6C5A, loc_740A, Obj_SpritePosOnScreenTest).
 *
 * Positions: x/y ($08/$0A) are map pixels + $80; sprite_x/y ($1A/$1C) are
 * screen positions + $80 as the VDP wants them. A step is 8 pixels: the
 * control object picks a direction, then moves one pixel per frame (or
 * scrolls the map instead while the player is in the middle of the screen).
 *
 * Collision map bytes (one per 8x8 cell, $FFFF0000 for plane A and
 * $FFFF1000 for plane B, 64x64 cells): bits 4-7 terrain, bit 1 object,
 * bit 0 party member, bit 2 something to talk to or search.
 *
 * Every step pushes its direction (1 up, 2 right, 3 down, 4 left) on a
 * 16-byte history at $FFFFD03A; party member n replays the entry its
 * char_stats_indexes value points to, which makes them trail behind.
 */
#include "game.h"
#include "tweaks.h"
#include "fieldview.h"
#include "rom_addresses.h"

#define RAM_DIR_HISTORY    0xFFFFD03Au
#define RAM_SCROLL_X_STEP  0xFFFFD220u   /* byte, pixels to scroll this frame */
#define RAM_SCROLL_Y_STEP  0xFFFFD221u
#define RAM_NEAR_CELLS     0xFFFFD22Au   /* 4 rows x 6 cells around the player */
#define RAM_MAP_PIXEL_W    0xFFFFD20Cu
#define RAM_MAP_PIXEL_H    0xFFFFD212u
#define SCREEN_BLOCK_X     0xFFFFD214u
#define SCREEN_CELL_X      0xFFFFD216u
#define SCREEN_PIXEL_X     0xFFFFD218u
#define SCREEN_BLOCK_Y     0xFFFFD21Au
#define SCREEN_CELL_Y      0xFFFFD21Cu
#define SCREEN_PIXEL_Y     0xFFFFD21Eu
#define MAP_BG_HALF        0xFFFFD222u
#define MAP_BG_PHASE       0xFFFFD224u

#define SCENE_SUNKEN_PALACE 0x040

#define MC_FLAGS           0x01   /* byte: bit 5 C pressed, bit 6 A pressed */
#define MC_BATTLE_TIMER    0x3F

#define ADDR_MapCharDeltas         0x004E4Au   /* loc_4E4A: {dx, dy} per direction */
#define ADDR_ObjectInteractionData 0x006CF4u   /* pc-relative lea at $6BAE */

static void    add16(uint32_t a, int v) { ram_w16(a, (uint16_t)(ram_u16(a) + v)); }
static uint8_t held(void) { return ram_u8(RAM_JOYPAD_HELD_1); }

/* ---- shared object helpers ---------------------------------------------- */

/* Obj_SpritePosOnScreenTest: screen position from the camera, and bit 5
 * of the flags set when off screen. */
void Obj_SpritePosOnScreenTest(uint32_t obj)
{
    FieldView_NoteObject(obj);   /* the port: for the minimap's markers */
    bool sunken = ram_u16(RAM_SCENE_ID) == SCENE_SUNKEN_PALACE;
    uint16_t y = (uint16_t)(ram_u16(obj + OBJ_Y_POS) - ram_u16(sunken ? RAM_CAMERA_Y_POS_COPY : RAM_CAMERA_Y_POS));
    uint16_t x = (uint16_t)(ram_u16(obj + OBJ_X_POS) + ram_u16(sunken ? RAM_CAMERA_X_POS_COPY : RAM_CAMERA_X_POS));
    ram_w16(obj + OBJ_SPRITE_Y_POS, y);
    ram_w16(obj + OBJ_SPRITE_X_POS, x);
    bool off;
    int x0, y0, x1, y1;
    if (FieldView_WideRect(&x0, &y0, &x1, &y1)) {
        /* The port's map zoom: the same margins around the zoomed view. */
        int sx = (int16_t)x - 0x80, sy = (int16_t)y - 0x80;
        off = sx < x0 - 0x20 || sx >= x1 + 0x20 || sy < y0 || sy >= y1 + 0x60;
    } else {
        uint16_t a = (uint16_t)(y - 0x80) | (uint16_t)(x - 0x60);
        uint16_t b = (uint16_t)~((uint16_t)(y - 0x1C0) & (uint16_t)(x - 0x1E0));
        off = ((uint16_t)(a | b) & 0x8000) != 0;
    }
    if (off)
        ram_bset(obj, 5);
    else
        ram_bclr(obj, 5);
}

bool Obj_InNormalView(uint32_t obj)
{
    int sx = (int16_t)ram_u16(obj + OBJ_SPRITE_X_POS) - 0x80;
    int sy = (int16_t)ram_u16(obj + OBJ_SPRITE_Y_POS) - 0x80;
    return sx >= -0x20 && sx < 0x160 && sy >= 0 && sy < 0x140;   /* as the test above */
}

/* Cell index in a 64x64 collision map for a pixel position (+$80). */
static uint16_t cell_row(uint16_t y, int dy) { return (uint16_t)(((((y - 0x80) >> 3) + dy) & 0x3F) << 6); }
static uint16_t cell_col(uint16_t x, int dx) { return (uint16_t)((((x - 0x80) >> 3) + dx) & 0x3F); }

/* MapCharacter_SetCollisionData: marks the 4x2 cells under a party member. */
static void mark_party_member(uint32_t obj)
{
    uint16_t row = cell_row(ram_u16(obj + OBJ_Y_POS), -2);
    uint16_t col = cell_col(ram_u16(obj + OBJ_X_POS), -2);
    for (int r = 0; r < 2; r++, row = (uint16_t)((row + 0x40) & 0xFC0))
        for (int c = 0; c < 4; c++) {
            uint32_t a = RAM_OBJ_COLLISION_DATA + row + ((col + c) & 0x3F);
            ram_w8(a, (uint8_t)(ram_u8(a) | 1));
        }
}

/* loc_6718: clears the party marks (6x2 cells around each member). */
static void clear_party_marks(void)
{
    int members = ram_u16(RAM_PARTY_MEMBERS_NUM);
    for (int i = 0; i <= members; i++) {
        uint32_t obj = RAM_PRIMARY_OBJ_TABLE + ram_u16(RAM_CHAR_STATS_OFFSETS + (uint32_t)i * 2);
        uint16_t row = cell_row(ram_u16(obj + OBJ_Y_POS), -2);
        uint16_t col = cell_col(ram_u16(obj + OBJ_X_POS), -2);
        for (int r = 0; r < 2; r++, row = (uint16_t)((row + 0x40) & 0xFC0))
            for (int c = 0; c < 6; c++) {
                uint32_t a = RAM_OBJ_COLLISION_DATA + row + ((col + c) & 0x3F);
                ram_w8(a, (uint8_t)(ram_u8(a) & 0xFE));
            }
    }
}

/* ---- collision around the player ---------------------------------------- */

/* loc_6884: copies the 4x6 cells around the player (both planes merged
 * unless the background is the static kind) to $FFFFD22A. */
static void read_near_cells(uint32_t obj)
{
    uint16_t y = ram_u16(obj + OBJ_Y_POS), x = ram_u16(obj + OBJ_X_POS);
    uint8_t mode = ram_u8(RAM_MAP_CONTROLS + 1);
    if (mode & 0x04)
        y = (uint16_t)(y + 0x10);
    else if (!(mode & 0x10) && (mode & 0x08))
        y = (uint16_t)(y + 8);
    uint16_t row = (uint16_t)((((y - 0x80) >> 3) - 3) << 6);
    uint16_t col0 = (uint16_t)(((x - 0x80) >> 3) - 3);
    uint32_t out = RAM_NEAR_CELLS;
    for (int r = 0; r < 4; r++, row = (uint16_t)(row + 0x40)) {
        uint16_t rr = row & 0xFC0;
        for (int c = 0; c < 6; c++) {
            uint16_t cc = (uint16_t)((col0 + c) & 0x3F);
            uint8_t v = ram_u8(RAM_OBJ_COLLISION_DATA + rr + cc);
            if (!ram_u16(MAP_BG_HALF))
                v |= ram_u8(0xFFFF1000u + rr + cc);
            ram_w8(out++, v);
        }
    }
}

/* loc_6A94: what blocks the player depends on the map controls mode. */
static uint8_t blocking(uint8_t cells)
{
    uint8_t mode = ram_u8(RAM_MAP_CONTROLS + 1);
    if (mode & 0x01)
        cells = 0;
    if (mode & 0x04)
        return cells & 0x80;
    if (mode & 0x10)
        return cells & 0x40;
    return cells & 0xB2;
}

/* The cell sets tested for each direction (loc_6904 ... loc_6A48),
 * as offsets into the 4x6 grid. */
static uint8_t test_cells(const uint8_t *offsets, int n)
{
    uint8_t v = 0;
    for (int i = 0; i < n; i++)
        v |= ram_u8(RAM_NEAR_CELLS + offsets[i]);
    return blocking(v);
}

#define TEST(...) test_cells((const uint8_t[]){ __VA_ARGS__ }, sizeof((const uint8_t[]){ __VA_ARGS__ }))
static uint8_t free_up(void)         { return TEST(0x01, 0x02, 0x03, 0x04); }               /* loc_6904 */
static uint8_t free_right(void)      { return TEST(0x0B, 0x11); }                           /* loc_691E */
static uint8_t free_down(void)       { return TEST(0x13, 0x14, 0x15, 0x16); }               /* loc_6930 */
static uint8_t free_left(void)       { return TEST(0x06, 0x0C); }                           /* loc_694A */
static uint8_t slide_right_up(void)  { return TEST(0x01, 0x02, 0x03, 0x04, 0x05, 0x0B); }   /* loc_695C */
static uint8_t slide_up_right(void)  { return TEST(0x02, 0x03, 0x04, 0x05, 0x0B, 0x11); }   /* loc_697E */
static uint8_t slide_down_right(void){ return TEST(0x0B, 0x11, 0x14, 0x15, 0x16, 0x17); }   /* loc_69A0 */
static uint8_t slide_right_down(void){ return TEST(0x11, 0x13, 0x14, 0x15, 0x16, 0x17); }   /* loc_69C2 */
static uint8_t slide_left_down(void) { return TEST(0x0C, 0x12, 0x13, 0x14, 0x15, 0x16); }   /* loc_69E4 */
static uint8_t slide_down_left(void) { return TEST(0x06, 0x0C, 0x12, 0x13, 0x14, 0x15); }   /* loc_6A06 */
static uint8_t slide_up_left(void)   { return TEST(0x00, 0x01, 0x02, 0x03, 0x06, 0x0C); }   /* loc_6A28 */
static uint8_t slide_left_up(void)   { return TEST(0x00, 0x01, 0x02, 0x03, 0x04, 0x06); }   /* loc_6A48 */
#undef TEST

/* ---- scrolling (loc_740A) ----------------------------------------------- */

void ScrollMap(uint32_t obj)
{
    int8_t dx = (int8_t)ram_u8(RAM_SCROLL_X_STEP);
    bool sunken = ram_u16(RAM_SCENE_ID) == SCENE_SUNKEN_PALACE;
    if (dx) {
        ram_w8(RAM_SCROLL_X_STEP, 0);
        int16_t px = (int16_t)(ram_u16(SCREEN_PIXEL_X) - dx);
        if (px < 0 || (uint16_t)px >= (uint16_t)(ram_u16(RAM_MAP_PIXEL_W) - 0x140)) {
            add16(obj + OBJ_SPRITE_X_POS, -dx);   /* at the edge: the player moves instead */
            return;
        }
        ram_w16(SCREEN_PIXEL_X, (uint16_t)px);
        uint16_t cam = (uint16_t)-px;
        ram_w16(RAM_CAMERA_X_POS, sunken ? (uint16_t)(cam * 2) : cam);
        ram_w16(MAP_BG_PHASE, (uint16_t)(ram_u16(MAP_BG_PHASE) ^ ram_u16(MAP_BG_HALF)));
        if (ram_u16(MAP_BG_PHASE) == 0)
            add16(RAM_CAMERA_X_POS_COPY, dx);
        uint16_t cells = (uint16_t)px >> 3;
        ram_w16(SCREEN_CELL_X, cells);
        if ((cells >> 2) != ram_u16(SCREEN_BLOCK_X)) {
            ram_w16(SCREEN_BLOCK_X, (uint16_t)(cells >> 2));
            if (dx < 0)
                DrawMapColumnRight();
            else
                DrawMapColumnLeft();
        }
        return;
    }
    int8_t dy = (int8_t)ram_u8(RAM_SCROLL_Y_STEP);
    if (!dy)
        return;
    ram_w8(RAM_SCROLL_Y_STEP, 0);
    int16_t py = (int16_t)(ram_u16(SCREEN_PIXEL_Y) + dy);
    if (py < 0 || (uint16_t)py >= (uint16_t)(ram_u16(RAM_MAP_PIXEL_H) - 0xE0)) {
        add16(obj + OBJ_SPRITE_Y_POS, dy);
        return;
    }
    ram_w16(SCREEN_PIXEL_Y, (uint16_t)py);
    ram_w16(RAM_CAMERA_Y_POS, sunken ? (uint16_t)(py * 2) : (uint16_t)py);
    ram_w16(MAP_BG_PHASE, (uint16_t)(ram_u16(MAP_BG_PHASE) ^ ram_u16(MAP_BG_HALF)));
    if (ram_u16(MAP_BG_PHASE) == 0)
        add16(RAM_CAMERA_Y_POS_COPY, dy);
    uint16_t cells = (uint16_t)py >> 3;
    ram_w16(SCREEN_CELL_Y, cells);
    if ((cells >> 2) != ram_u16(SCREEN_BLOCK_Y)) {
        ram_w16(SCREEN_BLOCK_Y, (uint16_t)(cells >> 2));
        if (dy < 0)
            DrawMapRowTop();
        else
            DrawMapRowBottom();
    }
}

/* ---- one pixel of movement (loc_3092 / loc_3118 / loc_30C0 / loc_30EC) --
 * In the middle of the screen the map scrolls; near the edges the player's
 * sprite moves. */
static void move_pixel(uint32_t obj, int dir)
{
    int n = ram_u16(RAM_MOVE_COUNTER);
    uint16_t sx = ram_u16(obj + OBJ_SPRITE_X_POS), sy = ram_u16(obj + OBJ_SPRITE_Y_POS);
    switch (dir) {
    case 1:   /* up */
        add16(obj + OBJ_Y_POS, -n);
        if (sy >= 0xF0) { add16(obj + OBJ_SPRITE_Y_POS, -n); return; }
        ram_w8(RAM_SCROLL_Y_STEP, (uint8_t)-n);
        break;
    case 2:   /* right */
        add16(obj + OBJ_X_POS, n);
        if (sx < 0x140) { add16(obj + OBJ_SPRITE_X_POS, n); return; }
        ram_w8(RAM_SCROLL_X_STEP, (uint8_t)-n);
        break;
    case 3:   /* down */
        add16(obj + OBJ_Y_POS, n);
        if (sy < 0x110) { add16(obj + OBJ_SPRITE_Y_POS, n); return; }
        ram_w8(RAM_SCROLL_Y_STEP, (uint8_t)n);
        break;
    case 4:   /* left */
        add16(obj + OBJ_X_POS, -n);
        if (sx >= 0x100) { add16(obj + OBJ_SPRITE_X_POS, -n); return; }
        ram_w8(RAM_SCROLL_X_STEP, (uint8_t)n);
        break;
    default:
        return;
    }
    ScrollMap(obj);
}

/* loc_315C: start a step in direction `dir` (0 = stay, as when fading). */
static void start_step(uint32_t obj, int dir, bool record)
{
    for (int i = 15; i > 0; i--)
        ram_w8(RAM_DIR_HISTORY + (uint32_t)i, ram_u8(RAM_DIR_HISTORY + (uint32_t)i - 1));
    if (record) {
        ram_w8(RAM_DIR_HISTORY, (uint8_t)dir);
        ram_w8(obj + OBJ_FACING_DIR, (uint8_t)dir);
    }
    ram_w16(obj + OBJ_ROUTINE, 8);
    ram_bset(RAM_GLOBAL_STATUS_FLAGS, 5);
    ram_w8(obj + OBJ_FRAME_COUNTER, 0);
}

static void step(uint32_t obj, int dir)
{
    move_pixel(obj, dir);
    start_step(obj, dir, true);
}

/* loc_3146 */
static void clear_history(void)
{
    for (int i = 0; i < 16; i++)
        ram_w8(RAM_DIR_HISTORY + (uint32_t)i, 0);
    ram_bclr(RAM_GLOBAL_STATUS_FLAGS, 5);
}

/* loc_6BAE / loc_6C04: marks (or unmarks) the two cells in front of the
 * leader as "being looked at", so the object there notices the A button. */
static void mark_cells_in_front(uint32_t obj, bool set)
{
    uint32_t leader = RAM_PRIMARY_OBJ_TABLE + ram_u16(RAM_CHAR_STATS_OFFSETS);
    uint32_t t = ADDR_ObjectInteractionData + (uint32_t)ram_u8(leader + OBJ_FACING_DIR) * 8;
    uint16_t y = (uint16_t)(ram_u16(obj + OBJ_Y_POS) - 0x80);
    uint16_t x = (uint16_t)(ram_u16(obj + OBJ_X_POS) - 0x80);
    for (int i = 0; i < 2; i++, t += 4) {
        uint16_t yy = (uint16_t)(y + bus_read16(t)), xx = (uint16_t)(x + bus_read16(t + 2));
        uint32_t a = RAM_OBJ_COLLISION_DATA + (((yy >> 3) << 6) & 0xFC0) + ((xx >> 3) & 0x3F);
        ram_w8(a, set ? (uint8_t)(ram_u8(a) | 4) : (uint8_t)(ram_u8(a) & 0xFB));
    }
}

/* loc_6C5A: did the player press A at this spot? The 8x8 cells from the
 * object's position are checked for the "in front of the player" mark;
 * if found, A is used up and the object's script will run. */
bool Obj_CheckSpot(uint32_t obj)
{
    uint16_t y = (uint16_t)(ram_u16(obj + OBJ_Y_POS) - 0x80);
    uint16_t x = (uint16_t)(ram_u16(obj + OBJ_X_POS) - 0x80);
    uint32_t a = RAM_OBJ_COLLISION_DATA + ((((uint32_t)(y >> 3)) << 6) & 0xFC0) + ((x >> 3) & 0x3F);
    uint8_t any = 0;
    for (int r = 0; r < 8; r++, a += 0x40)
        for (uint32_t i = 0; i < 8; i++)
            any |= ram_u8(a + i);
    if (!(any & 4))
        return false;
    ram_bclr(RAM_GLOBAL_STATUS_FLAGS_3, 5);
    ram_w16(RAM_SCRIPT_OFFSET, ram_u16(obj + OBJ_SCRIPT_OFFS));
    return true;
}

/* ---- Obj_MapControls ----------------------------------------------------- */

/* Input while standing (loc_2EC4). */
static void controls_ready(uint32_t obj)
{
    if (!ram_btst(RAM_GLOBAL_STATUS_FLAGS, 2)) {   /* no cutscene */
        if (ram_btst(obj + MC_FLAGS, 5)) {          /* C: menu */
            ram_bclr(obj + MC_FLAGS, 5);
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 3);
            PlaySelectionSound();
            ram_bclr(RAM_GLOBAL_STATUS_FLAGS, 5);
            return;
        }
        if (ram_btst(obj + MC_FLAGS, 6)) {          /* A: talk / search */
            ram_bclr(obj + MC_FLAGS, 6);
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_3, 5);
            mark_cells_in_front(obj, true);
            ram_w16(obj + OBJ_ROUTINE, 0x0C);
            PlaySelectionSound();
            ram_bclr(RAM_GLOBAL_STATUS_FLAGS, 5);
            return;
        }
        if (ram_btst(RAM_GLOBAL_STATUS_FLAGS, GSF_FADE_OUT)) {
            ram_bset(RAM_GLOBAL_STATUS_FLAGS, 5);   /* keep walking while the screen fades */
            start_step(obj, 0, false);
            return;
        }
        if (ram_btst(RAM_GLOBAL_STATUS_FLAGS, 1)) {   /* random battles */
            /* One countdown step per step taken (or none on some steps
             * with the port's encounter rate below x1). */
            for (int n = Tweaks_EncounterTicks(); n > 0; n--) {
                uint8_t t = ram_u8(obj + MC_BATTLE_TIMER);
                ram_w8(obj + MC_BATTLE_TIMER, (uint8_t)(t - 1));
                if (t == 0) {
                    ram_w8(obj + MC_BATTLE_TIMER, Tweaks_EncounterStart((uint8_t)((UpdateRNGSeed() & 0x3F) + 0x10)));
                    ram_bclr(RAM_GLOBAL_STATUS_FLAGS, 5);
                    ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 1);   /* MainGame_SetBattle */
                    return;
                }
            }
        }
    } else {   /* cutscene: only Start, plus the scripted input */
        ram_w8(RAM_JOYPAD_HELD_1, (uint8_t)((held() & 0x80) | ram_u8(RAM_CUTSCENE_JOYPAD_INPUT)));
    }

    read_near_cells(obj);
    uint8_t d;
    if (held() & 0x01) {                      /* up */
        if ((d = free_up()) == 0) { step(obj, 1); return; }
        if (d & 0xF0) {
            if (!slide_up_right()) { step(obj, 2); return; }
            if (!slide_up_left())  { step(obj, 4); return; }
        }
    } else if (held() & 0x02) {               /* down */
        if ((d = free_down()) == 0) { step(obj, 3); return; }
        if (d & 0xF0) {
            if (!slide_down_right()) { step(obj, 2); return; }
            if (!slide_down_left())  { step(obj, 4); return; }
        }
    }
    if (held() & 0x04) {  /* left */
        if ((d = free_left()) == 0) { step(obj, 4); return; }
        if (d & 0xF0) {
            if (!slide_left_down()) { step(obj, 3); return; }
            if (!slide_left_up())   { step(obj, 1); return; }
        }
    } else if (held() & 0x08) {   /* right */
        if ((d = free_right()) == 0) { step(obj, 2); return; }
        if (d & 0xF0) {
            if (!slide_right_down()) { step(obj, 3); return; }
            if (!slide_right_up())   { step(obj, 1); return; }
        }
    }
    if (ram_btst(RAM_GLOBAL_STATUS_FLAGS, 1))   /* no step: give the countdown back */
        ram_w8(obj + MC_BATTLE_TIMER, (uint8_t)(ram_u8(obj + MC_BATTLE_TIMER) + Tweaks_EncounterUndo()));
    ram_bclr(RAM_GLOBAL_STATUS_FLAGS, 5);
}

void Obj_MapControls(uint32_t obj)
{
    if (ram_btst(obj, 1))
        return;
    if (ram_btst(RAM_SCRIPT_FLAGS, 6))
        return;
    if (ram_btst(RAM_GLOBAL_STATUS_FLAGS, 2)) {
        ram_bclr(obj + MC_FLAGS, 6);
        ram_bclr(obj + MC_FLAGS, 5);
    } else {
        if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_SCENE_LOADING)) {
            ram_bclr(obj + MC_FLAGS, 6);
            ram_bclr(obj + MC_FLAGS, 5);
        }
        ram_bclr(obj, 0);
        if (ram_u8(RAM_JOYPAD_PRESSED_1) & 0x20)
            ram_bset(obj + MC_FLAGS, 5);
        if (ram_u8(RAM_JOYPAD_PRESSED_1) & 0x40)
            ram_bset(obj + MC_FLAGS, 6);
    }
    clear_party_marks();

    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00:   /* loc_2E9A */
        ram_w16(obj + OBJ_ROUTINE, 4);
        ram_w16(obj + OBJ_X_POS, ram_u16(RAM_SCENE_X_POS));
        ram_w16(obj + OBJ_Y_POS, ram_u16(RAM_SCENE_Y_POS));
        ram_w8(obj + MC_BATTLE_TIMER, Tweaks_EncounterStart((uint8_t)((UpdateRNGSeed() & 0x3F) + 0x10)));
        Obj_SpritePosOnScreenTest(obj);
        clear_history();
        break;
    case 0x04:
        controls_ready(obj);
        break;
    case 0x08: { /* loc_3036: keep moving until the 8-pixel step is done */
        uint8_t c = (uint8_t)((ram_u8(obj + OBJ_FRAME_COUNTER) + ram_u16(RAM_MOVE_COUNTER)) & 7);
        ram_w8(obj + OBJ_FRAME_COUNTER, c);
        if (c == 0) {
            ram_w16(obj + OBJ_ROUTINE, 4);
            controls_ready(obj);
            break;
        }
        move_pixel(obj, ram_u8(obj + OBJ_FACING_DIR));
        break;
    }
    case 0x0C:   /* loc_3076: A was pressed; run the script of what is in front */
        if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, 5)) {
            ram_bclr(RAM_GLOBAL_STATUS_FLAGS_3, 5);
            ram_w16(RAM_SCRIPT_OFFSET, 0);
        }
        if (ram_u16(RAM_SCRIPT_OFFSET) != SCRIPT_NONE)   /* the port: already told in a note */
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 2);
        ram_w16(obj + OBJ_ROUTINE, 4);
        mark_cells_in_front(obj, false);
        break;
    default:
        break;
    }
}

/* ---- Obj_MapCharacter ---------------------------------------------------- */

static void char_finish(uint32_t obj)
{
    Obj_SpritePosOnScreenTest(obj);
    mark_party_member(obj);
    Obj_LoadSprite(obj);
}

void Obj_MapCharacter(uint32_t obj)
{
    if (!ram_btst(obj, 6))
        return;
    if (ram_btst(RAM_SCRIPT_FLAGS, 6)) {
        char_finish(obj);
        return;
    }
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00:   /* MapCharacter_Init */
        ram_w16(obj + OBJ_SPRITE_TYPE, 8);
        ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        ram_w8(obj + OBJ_FACING_DIR, 2);
        ram_w16(obj + OBJ_X_POS, ram_u16(RAM_SCENE_X_POS));
        ram_w16(obj + OBJ_Y_POS, ram_u16(RAM_SCENE_Y_POS));
        ram_w16(obj + OBJ_ROUTINE, 4);
        Obj_SpritePosOnScreenTest(obj);
        Obj_LoadSprite(obj);
        return;

    case 0x04:   /* MapCharacter_Idle */
        if (ram_btst(RAM_MAP_CONTROLS, 1)) {   /* loc_4C30: a battle starts */
            ram_w32(obj + OBJ_UPDATE_ADDR, 0x4CC8);   /* Obj_BattleCharacter */
            ram_w16(obj + OBJ_ROUTINE, 0);
            return;
        }
        if (!ram_btst(RAM_GLOBAL_STATUS_FLAGS, 5)) {
            /* The leader turns to face the direction held. */
            if (ram_u16(RAM_CHAR_STATS_INDEXES + ram_u8(obj + 0x0F)) == 0) {
                uint8_t h = held() & 0x0F;
                if (h & 0x01)      ram_w8(obj + OBJ_FACING_DIR, 0);
                else if (h & 0x02) ram_w8(obj + OBJ_FACING_DIR, 2);
                else if (h & 0x08) ram_w8(obj + OBJ_FACING_DIR, 1);
                else if (h & 0x04) ram_w8(obj + OBJ_FACING_DIR, 3);
            }
            char_finish(obj);
            return;
        }
        ram_w16(obj + OBJ_ROUTINE, 8);
        /* fallthrough */
    case 0x08: { /* MapCharacter_Moving */
        if (!ram_btst(RAM_GLOBAL_STATUS_FLAGS, 5)) {
            ram_w16(obj + OBJ_ROUTINE, 4);
            ram_w16(obj + OBJ_MAPPING_FRAME, 0);
            char_finish(obj);
            return;
        }
        uint16_t index = ram_u16(RAM_CHAR_STATS_INDEXES + ram_u8(obj + 0x0F));
        uint8_t dir = ram_u8(RAM_DIR_HISTORY + index);
        ram_w8(obj + OBJ_FACING_DIR, (uint8_t)(dir - 1));
        uint32_t delta = ADDR_MapCharDeltas + (uint32_t)dir * 2;
        add16(obj + OBJ_X_POS, (int8_t)bus_read8(delta));
        add16(obj + OBJ_Y_POS, (int8_t)bus_read8(delta + 1));
        ram_w16(obj + OBJ_MAPPING_FRAME, (uint16_t)((ram_u16(obj + OBJ_FRAME_COUNTER) >> 2) & 6));
        add16(obj + OBJ_FRAME_COUNTER, 1);
        char_finish(obj);
        return;
    }
    case 0x0C:   /* MapCharacter_SetIdle */
        ram_w16(obj + OBJ_ROUTINE, 4);
        char_finish(obj);
        return;
    default:
        return;
    }
}

/* loc_1905A: Wren's vehicles glide one move a frame in the held direction
 * (up, down, left, right tested in that order), with no grid steps. What
 * blocks them depends on the vehicle bit in map_controls+1. */
void Vehicle_Steer(uint32_t obj)
{
    uint8_t keys = held();
    if (!keys)
        return;
    read_near_cells(obj);
    if ((keys & 0x01) && !free_up()) {
        ram_w8(obj + OBJ_FACING_DIR, 0);
        move_pixel(obj, 1);
    } else if ((keys & 0x02) && !free_down()) {
        ram_w8(obj + OBJ_FACING_DIR, 2);
        move_pixel(obj, 3);
    } else if ((keys & 0x04) && !free_left()) {
        ram_w8(obj + OBJ_FACING_DIR, 1);
        move_pixel(obj, 4);
    } else if ((keys & 0x08) && !free_right()) {
        ram_w8(obj + OBJ_FACING_DIR, 3);
        move_pixel(obj, 2);
    }
}
