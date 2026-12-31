/*
 * obj_opening.c - the scrolling story text (disasm: loc_1A156, USA/Europe
 * code; the object definition is loc_1A2B0).
 *
 * Used twice: by the attract-mode intro and, at half speed, by the opening
 * of a new game (recognised by script_offset holding $11A). Plane A scrolls
 * up one line a pixel at a time; each line of the story is drawn just
 * below the visible area when the scroll reaches the row given in its
 * entry, and the row that left the top is blanked for reuse.
 *
 * Story list: relative word offsets ending with $FFFF; each entry is
 *   { byte x, byte row (+$80), text ending in $FC }.
 *
 * Fields: $02 routine, $0C frame counter. $FFFF2E00 is the next entry * 2.
 */
#include "game.h"
#include "rom_addresses.h"

#define OBJ_COUNTER          0x0C
#define RAM_STORY_INDEX      0xFFFF2E00u
#define SCRIPT_NEW_GAME      0x11A   /* loc_304DA-GameScript2 */
#define SCRIPT_OPENING_DONE  0x3F0   /* loc_307B0-GameScript2 */

static bool new_game_opening(void)
{
    return ram_u16(RAM_SCRIPT_OFFSET) == SCRIPT_NEW_GAME;
}

/* The scroll position for the current frame: counter / 2, or / 4 for the
 * slower new game opening. */
static uint16_t scroll_from_counter(uint32_t obj, uint16_t mask)
{
    uint16_t c = ram_u16(obj + OBJ_COUNTER);
    c = new_game_opening() ? (uint16_t)(c >> 2) : (uint16_t)(c >> 1);
    return (uint16_t)(c & mask);
}

/* loc_1A1F4: scroll one step; every 8 lines, blank the row that scrolled out. */
static void scroll(uint32_t obj)
{
    uint16_t y = scroll_from_counter(obj, 0x1FF);
    ram_w16(RAM_CAMERA_Y_POS, y);
    ram_w16(obj + OBJ_COUNTER, (uint16_t)(ram_u16(obj + OBJ_COUNTER) + 1));
    if (y & 7)
        return;
    int row = scroll_from_counter(obj, 0x1FF) >> 3;
    DrawText(ADDR_TitleText_BlankLine, 0, row, 0x6000);
}

static void finish(void)   /* loc_1A27C */
{
    ram_w16(RAM_SCRIPT_OFFSET, SCRIPT_OPENING_DONE);
}

void Obj_OpeningText(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00:
        ram_w16(obj + OBJ_COUNTER, 0);
        ram_w16(obj + OBJ_ROUTINE, 4);
        /* fallthrough */
    case 0x04: {   /* loc_1A17A: draw the next line when its time comes */
        uint32_t list = new_game_opening() ? ADDR_NewGameStoryList : ADDR_IntroStoryList;
        uint32_t e = list + ram_u16(RAM_STORY_INDEX);
        if (bus_read16(e) == 0xFFFF) {
            ram_w16(obj + OBJ_ROUTINE, 8);
            scroll(obj);
            break;
        }
        e += bus_read16(e);
        int x = bus_read8(e);
        uint16_t when = (uint16_t)((uint8_t)(bus_read8(e + 1) + 0x80) << 3);
        uint16_t now = scroll_from_counter(obj, 0x7FF);
        if (now == when) {
            int row = ((now >> 3) + 0x1C) & 0x3F;   /* just below the screen */
            DrawText(e + 2, x, row, 0x6000);
            ram_w16(RAM_STORY_INDEX, (uint16_t)(ram_u16(RAM_STORY_INDEX) + 2));
        }
        scroll(obj);
        break;
    }
    case 0x08:     /* loc_1A246: the list is done; let the last lines scroll up */
        scroll(obj);
        if (new_game_opening()) {
            finish();
            break;
        }
        if (ram_u16(RAM_CAMERA_Y_POS) != 0x10)
            break;
        ram_w16(obj + OBJ_COUNTER, 0);
        ram_w16(obj + OBJ_ROUTINE, 0x0C);
        /* fallthrough */
    case 0x0C: {   /* loc_1A26A: hold, then end */
        uint16_t c = (uint16_t)(ram_u16(obj + OBJ_COUNTER) + 1);
        ram_w16(obj + OBJ_COUNTER, c);
        if (c == 0x520)
            finish();
        break;
    }
    default:
        break;
    }
}
