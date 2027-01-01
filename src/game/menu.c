/*
 * menu.c - the field menu opened with Start (disasm: MainGame_Menu $8746,
 * MainMenu_Routines, loc_10A88, MainGameMenu_Exit).
 *
 * The field is swapped for the portrait scene. On it: the command window
 * (Item, Technique, Stats, Equip, Switch) at the top left and a window per
 * party slot with the member's face, HP, TP, name and level. Each window
 * is first built in a 10x12 buffer at $9A80.. and then copied into plane
 * A. The selected command is shown by flipping the palette bit ($2000) of
 * its text.
 *
 * game_general_routine picks the command being run; a negative value
 * leaves the menu.
 */
#include "game.h"
#include "rando.h"
#include "roster.h"
#include "ui/settings.h"
#include "window.h"
#include "input.h"
#include "rom_addresses.h"
#include "tweaks.h"

#define MV_SELECTION      WV(0x0C)   /* byte: option index * 2 */
#define MV_BLINK          WV(0x0D)   /* byte */
#define MV_SAVED_CAMERA_X       WV(0x10)
#define MV_SAVED_CAMERA_Y       WV(0x12)
#define MV_SAVED_CAMERA_X_COPY  WV(0x14)
#define MV_SAVED_CAMERA_Y_COPY  WV(0x16)
#define MV_SAVED_SCENE    WV(0x18)
#define MV_CURSOR_BASE    WV(0x3C)   /* plane A offset of the window with the cursor */
#define MV_EXIT_ACTION    WV(0x9E)   /* what to do on leaving: 0 back to the field */

#define WINDOW_ROW        0x14        /* bytes per row of a window buffer (10 cells) */
#define WINDOW_ROWS       12
#define TECH_USERS_MASK   0xBE        /* CharID_TechUsers_Mask */
#define FG(off)           (RAM_MAP_LAYOUT_FG + (off))

#define ADDR_MenuWinAttrBuild   0x01F566u   /* attributes while building windows */
#define ADDR_MenuWinAttrCursor  0x01F572u   /* attributes of the command window on screen */
#define ADDR_MenuWinBuffers     0x01F592u   /* 6 long pointers: window buffers */
#define ADDR_MenuWinScreenPos   0x01F5AAu   /* 6 long pointers: where they go in plane A */
#define ADDR_MenuTplCommand     0x01F5CEu   /* 12 bytes: row patterns, command window */
#define ADDR_MenuTplMember      0x01F5DAu   /* ... a party member's window */
#define ADDR_MenuTplEmpty       0x01F5E6u   /* ... an empty slot */
#define ADDR_MenuRowPatterns    0x01F5F2u   /* rows of 10 cells */
#define ADDR_MenuTextCommands   0x01F6CEu   /* "Item / Technique / Stats / Equip" */
#define ADDR_MenuTextSwitch     0x01F6EBu   /* "Switch" */

static uint16_t routine(void)           { return ram_u16(RAM_GAME_GENERAL_ROUTINE); }
static uint8_t  pressed(void)           { return ram_u8(RAM_JOYPAD_PRESSED_1); }

/* ---- drawing ---------------------------------------------------------------- */

/* loc_10C6C: fills a window buffer from a template of row patterns. */
static void build_window(uint32_t buf, uint32_t tpl)
{
    for (int r = 0; r < WINDOW_ROWS; r++) {
        uint32_t row = ADDR_MenuRowPatterns + bus_read8(tpl + (uint32_t)r);
        for (int i = 0; i < WINDOW_ROW; i += 2)
            ram_w16(buf + (uint32_t)(r * WINDOW_ROW + i), bus_read16(row + (uint32_t)i));
    }
}

static void draw_number(uint32_t at, uint32_t value, int digits, uint16_t attr)
{
    Win_DrawNumber(at, value, digits, attr);
}

static void draw_number3(uint32_t at, uint16_t value, uint16_t attr)   /* loc_FF7E */
{
    draw_number(at, value > 999 ? 999 : value, 3, attr);
}

/* loc_10B66: a member's face (8x8 cells from the chunk table) and stats. */
static void draw_member(uint32_t buf, uint32_t stats, uint32_t face)
{
    uint32_t p = buf + 2;
    for (int r = 0; r < 8; r++, p += WINDOW_ROW)
        for (int i = 0; i < 16; i += 2)
            ram_w16(p + (uint32_t)i, ram_u16(face + (uint32_t)(r * 16 + i)));
    bool tech_user = ram_u8(stats + 0x3E) & TECH_USERS_MASK;
    draw_number3(p + 0x0C, ram_u16(stats + 0x2E), 0x8000);               /* max HP */
    draw_number3(p + 0x04, ram_u16(stats + 0x32), 0x8000);               /* HP */
    draw_number3(p + 0x20, tech_user ? ram_u16(stats + 0x30) : 0, 0x8000); /* max TP */
    draw_number3(p + 0x18, tech_user ? ram_u16(stats + 0x34) : 0, 0x8000); /* TP */
    Win_SetupText(stats + 0x27, p + 0x28, 0x8000);                         /* name */
    draw_number3(p + 0x46, ram_u8(stats + 0x2D), 0x8000);                  /* level */
    if (ram_btst(stats + 1, 6))   /* dead */
        ram_w16(p + 0x36, 0x8050);
}

/* loc_10C42: copies window buffer n into plane A at its place. */
static void place_window(int n)
{
    uint32_t src = bus_read32(ADDR_MenuWinBuffers + (uint32_t)n * 4);
    uint32_t dst = bus_read32(ADDR_MenuWinScreenPos + (uint32_t)n * 4);
    for (int r = 0; r < WINDOW_ROWS; r++)
        for (int i = 0; i < WINDOW_ROW; i += 2)
            ram_w16(dst + (uint32_t)(r * 0x80 + i), ram_u16(src + (uint32_t)(r * WINDOW_ROW + i)));
}

/* loc_10A94: builds every window and puts them on screen. */
static void draw_menu_windows(void)
{
    Win_LoadAttributes(ADDR_MenuWinAttrBuild);
    Win_SetPosition();
    build_window(bus_read32(ADDR_MenuWinBuffers), ADDR_MenuTplCommand);
    Win_SetupText(ADDR_MenuTextCommands, 0xFFFF9A82u, 0x8000);
    if (ram_u16(RAM_PARTY_MEMBERS_NUM))
        Win_SetupText(ADDR_MenuTextSwitch, 0xFFFF9B22u, 0x8000);

    int members = ram_u16(RAM_PARTY_MEMBERS_NUM) + 1;
    for (int n = 1; n <= 5; n++) {
        uint32_t buf = bus_read32(ADDR_MenuWinBuffers + (uint32_t)n * 4);
        if (n <= members) {
            build_window(buf, ADDR_MenuTplMember);
            draw_member(buf, RAM_CHAR_STATS + (uint32_t)(n - 1) * 0x80,
                        RAM_CHUNK_TABLE + (uint32_t)(n - 1) * 0x80);
        } else {
            build_window(buf, ADDR_MenuTplEmpty);
        }
    }
    for (int n = 0; n < 6; n++)
        place_window(n);
    ram_w16(RAM_GAME_GENERAL_ROUTINE, 0);
    Win_LoadAttributes(ADDR_MenuWinAttrCursor);
    Win_SetPosition();
}

/* loc_FC18: sends plane A's layout to VRAM. */
static void upload_plane_a(void) { dma_queue_add_vram(RAM_MAP_LAYOUT_FG, 0x00000003u /* $C000 */, 0x0E00); }

/* loc_B89C + loc_B868 / loc_B7DE / loc_B81C: the highlight of option
 * `sel` (index * 2) in the window at MV_CURSOR_BASE. */
typedef enum { HL_TOGGLE, HL_ON, HL_OFF, HL_EQUIPPED } Highlight;

/* Row `row` of the window at MV_CURSOR_BASE: the cells of the text's
 * lower half. Row -1 is the "more" arrow above an item list: 4 cells, or
 * 8 for the wide variants (loc_B7D4, loc_B812, loc_B85E, loc_B850). */
static void highlight_cells(int row, Highlight how, bool wide)
{
    uint32_t a = RAM_MAP_LAYOUT_FG + ram_u16(MV_CURSOR_BASE) + (uint32_t)(row * 0x80 + 2) + 0x80;
    int cells = ram_u16(WV_CHARS_PER_LINE);
    uint16_t toggle = how == HL_EQUIPPED ? 0x4000 : 0x2000;
    if (row < 0) {
        a += 2;
        cells = wide ? 8 : 4;
        toggle = 0x2000;
    }
    for (int i = 0; i < cells; i++, a += 2) {
        uint16_t v = ram_u16(a);
        switch (how) {
        case HL_TOGGLE:
        case HL_EQUIPPED: v ^= toggle; break;
        case HL_ON:       v |= 0x2000; break;
        case HL_OFF:      v &= 0xDFFF; break;
        }
        ram_w16(a, v);
    }
}

static void highlight(int sel, Highlight how)      { highlight_cells(sel, how, false); }
static void highlight_wide(int sel, Highlight how) { highlight_cells(sel, how, true); }

/* ---- commands --------------------------------------------------------------- */

/* loc_8834: starts the command under the cursor. */
static void start_command(void)
{
    int sel = ram_u8(MV_SELECTION);
    ram_w16(MV_SELECTION, 0);
    ram_w16(WV_SAVED_ROUTINE, 0);
    ram_w16(RAM_GAME_GENERAL_ROUTINE, (uint16_t)((sel + 2) * 2));
    highlight(sel, HL_ON);
}

/* Menu_BackToMain: back to the command list. */
static void back_to_commands(void)
{
    ram_w16(RAM_GAME_GENERAL_ROUTINE, 0);
    ram_w16(WV_SAVED_ROUTINE, 0);
    ram_w16(MV_SELECTION, 0);
    draw_menu_windows();
    upload_plane_a();
}

static void menu_actions(void)   /* MainMenu_Actions */
{
    uint8_t pad = pressed();
    if (pad & PAD_B) {
        PlaySelectionSound();
        ram_w16(RAM_GAME_GENERAL_ROUTINE, 0xFFFF);
        return;
    }
    if (pad & (PAD_A | PAD_C)) {
        PlaySelectionSound();
        start_command();
        upload_plane_a();
        return;
    }
    int last = ram_u16(RAM_PARTY_MEMBERS_NUM) ? 8 : 6;   /* Switch needs two members */
    int sel = ram_u8(MV_SELECTION);
    if (pad & (PAD_UP | PAD_DOWN)) {
        highlight(sel, HL_OFF);
        if (pad & PAD_UP)
            sel = sel >= 2 ? sel - 2 : last;
        else
            sel = sel + 2 <= last ? sel + 2 : 0;
        ram_w8(MV_SELECTION, (uint8_t)sel);
    } else {
        uint8_t b = (uint8_t)((ram_u8(MV_BLINK) + 1) & 7);
        ram_w8(MV_BLINK, b);
        if (b)
            return;
    }
    ram_w8(MV_BLINK, 0);
    highlight(ram_u8(MV_SELECTION), HL_TOGGLE);
    upload_plane_a();
}

static void menu_unported(const char *what, uint32_t addr)
{
    report_unported(what, addr);
    back_to_commands();
}

/* ---- Item ------------------------------------------------------------------
 * MainMenu_Items: pick whose items (the cursor lights the member's name),
 * that member's window moves to the middle and their items are listed in
 * the windows around it, five per window. Then pick an item and what to
 * do with it. */

#define MV_SUB            WV_SAVED_ROUTINE   /* step inside a command */
#define MV_SUB_BLINK      WV(0x0C)   /* byte, inside the item list */
#define MV_SUB_SEL        WV(0x0D)   /* byte */
#define MV_MEMBER         WV(0x1A)   /* byte: member under the cursor */
#define MV_CHOSEN         WV(0x1B)   /* byte: member picked */
#define MV_ITEM           WV(0x1C)   /* word: item picked * 2 */
#define MV_PARTY_COUNT    WV(0x1E)   /* byte */
#define MV_PARTY_MASK     WV(0x1F)   /* byte: members that can be picked */
#define MV_LAST           WV(0x24)   /* word: index * 2 of the last list entry */
#define MV_PAGE           WV(0x28)   /* word */
#define RAM_CHAR_INVENTORY_LIST 0xFFFFDE80u

#define ADDR_MenuPartyMasks     0x01F974u
#define ADDR_MenuCommandAreas   0x01F97Au   /* long: the command window's text area */
#define ADDR_MenuNameCursor     0x01F5C2u   /* word per window: its plane A offset */
#define ADDR_MenuPrompts        0x01F724u   /* per command: offset of its prompt */
#define ADDR_MenuTextWhat       0x01F744u
#define ADDR_MenuTextItemActs   0x01F760u   /* "Use / Give / Discard" */
#define ADDR_MenuTextClearActs  0x01F778u
#define ADDR_MenuItemCursor     0x01F99Eu   /* word per list entry */
#define ADDR_MenuPickNext       0x01075Au   /* member to go to per direction */

static void set_sub(uint16_t s) { ram_w16(MV_SUB, s); }

/* loc_A0D6: { word plane A offset, word attributes, text }. */
static void draw_text_entry(uint32_t entry)
{
    Win_SetupText(entry + 4, RAM_MAP_LAYOUT_FG + bus_read16(entry), bus_read16(entry + 2));
}

/* loc_9E4A: the cursor goes on member MV_MEMBER's name (row 10). */
static int name_cursor(void)
{
    ram_w16(MV_CURSOR_BASE, bus_read16(ADDR_MenuNameCursor + (uint32_t)(ram_u8(MV_MEMBER) + 1) * 2));
    return 0x0A;
}

/* loc_10CB6: writes a window template straight into plane A slot n. */
static void put_template(uint32_t tpl, int n)
{
    uint32_t dst = bus_read32(ADDR_MenuWinScreenPos + (uint32_t)n * 4);
    for (int r = 0; r < WINDOW_ROWS; r++) {
        uint32_t row = ADDR_MenuRowPatterns + bus_read8(tpl + (uint32_t)r);
        for (int i = 0; i < WINDOW_ROW; i += 2)
            ram_w16(dst + (uint32_t)(r * 0x80 + i), bus_read16(row + (uint32_t)i));
    }
}

/* loc_9E74: clears the command window below its title. */
static void clear_command_area(void)
{
    uint32_t area = bus_read32(ADDR_MenuCommandAreas);
    uint16_t cmd = (uint16_t)(ram_u16(RAM_GAME_GENERAL_ROUTINE) - 4);
    if (cmd == 0) {
        area += 0x100;
    } else {   /* the command's name moves up to the title row */
        uint32_t src = bus_read32(ADDR_MenuCommandAreas + cmd);
        for (int r = 0; r < 2; r++)
            for (int i = 0; i < 10; i += 2)
                ram_w16(area + (uint32_t)(r * 0x80 + i), ram_u16(src + (uint32_t)(r * 0x80 + i)));
        area += 0x100;
    }
    for (int r = 0; r < 8; r++)
        for (int i = 0; i < 14; i += 2)
            ram_w16(area + (uint32_t)(r * 0x80 + i), 0x001F);
}

/* loc_1070E: the member the D-pad points to, or -1. */
static int pick_member_dpad(void)
{
    uint8_t pad = pressed();
    int cur = ram_u8(MV_MEMBER);
    for (int dir = 0; dir < 4; dir++) {
        if (!(pad & (1 << dir)))
            continue;
        uint32_t list = ADDR_MenuPickNext + (uint32_t)cur * 16 + (uint32_t)dir * 4;
        for (int i = 0; i < 4; i++) {
            uint8_t m = bus_read8(list + (uint32_t)i);
            if (ram_u8(MV_PARTY_MASK) & (1 << m))
                return m != cur ? m : -1;
        }
        return -1;
    }
    return -1;
}

/* The port's scrolling Equip list (QoL): the first item shown, in items.
 * Always 0 outside Equip, and while the option is off. */
static int s_scroll;

/* loc_9F2C: lists five items from MV_PAGE at `at`; false if none. */
static bool list_items(uint32_t at)
{
    uint32_t inv = RAM_CHAR_INVENTORY_LIST + (uint32_t)ram_u8(MV_MEMBER) * 0x20;
    int bytes = ram_u16(inv);
    int skip = ram_u16(MV_PAGE) * 5 + s_scroll * 2;
    if (bytes == 0 || bytes - skip <= 0)
        return false;
    int n = (bytes - skip) / 2;
    if (n > 5)
        n = 5;
    ram_w16(MV_LAST, (uint16_t)(n - 1));
    uint32_t p = inv + 2 + (uint32_t)skip;
    for (int i = 0; i < n; i++, p += 2, at += 0x100) {
        uint16_t item = ram_u16(p);
        uint16_t attr = (item & 0x8000) ? 0xC000 : 0x8000;   /* equipped */
        uint32_t data = ADDR_InventoryData + (item & 0xFF0);
        Win_SetupText(ADDR_InventoryNameData + bus_read16(data + 2), at, attr);
    }
    return true;
}

/* loc_9EC0 */
static void show_item_windows(void)
{
    for (int n = 2; n <= 5; n++)
        put_template(ADDR_MenuTplCommand, n);
    static const struct { uint32_t at; int slot; } pages[3] = {
        { 0xFFFF2108u, 5 }, { 0xFFFF2788u, 3 }, { 0xFFFF2134u, 4 },
    };
    s_scroll = 0;
    for (int i = 0; i < 3; i++) {
        ram_w16(MV_PAGE, (uint16_t)(i * 2));
        if (!list_items(pages[i].at))
            put_template(ADDR_MenuTplEmpty, pages[i].slot);
    }
    put_template(ADDR_MenuTplEmpty, 2);
}

static void items_get_chars(void)   /* MainMenu_GetChars */
{
    uint16_t n = ram_u16(RAM_PARTY_MEMBERS_NUM);
    ram_w8(MV_PARTY_COUNT, (uint8_t)n);
    ram_w8(MV_SELECTION, (uint8_t)n);
    ram_w8(MV_PARTY_MASK, bus_read8(ADDR_MenuPartyMasks + n));
    ram_w8(MV_MEMBER, 0);
    set_sub(4);
    clear_command_area();
    highlight(0, HL_OFF);
    highlight(name_cursor(), HL_ON);
    uint32_t prompts = ADDR_MenuPrompts + (uint32_t)(ram_u16(RAM_GAME_GENERAL_ROUTINE) - 4) / 2;
    draw_text_entry(prompts + bus_read16(prompts));
    upload_plane_a();
}

static void menu_back(void)   /* Menu_BackToMain */
{
    PlaySelectionSound();
    ram_w16(WV_SAVED_ROUTINE, 0);
    ram_w16(MV_SELECTION, 0);
    ram_w16(RAM_GAME_GENERAL_ROUTINE, 0);
    ClearMapLayouts();
    draw_menu_windows();
    QueueMapLayoutsToVRAM();
}

/* loc_9E04: moving the cursor between members. */
static void pick_member_step(void)
{
    int m = ram_u16(RAM_PARTY_MEMBERS_NUM) ? pick_member_dpad() : -1;
    if (m >= 0) {
        highlight(name_cursor(), HL_OFF);
        ram_w8(MV_MEMBER, (uint8_t)m);
        ram_w8(MV_SUB_SEL, 0);
        highlight(name_cursor(), HL_ON);
        upload_plane_a();
        return;
    }
    uint8_t b = (uint8_t)((ram_u8(MV_SUB_SEL) + 1) & 7);
    ram_w8(MV_SUB_SEL, b);
    if (b == 0) {
        highlight(name_cursor(), HL_TOGGLE);
        upload_plane_a();
    }
}

/* loc_9D5C: the picked member's window goes to the middle slot. */
static void move_member_to_middle(void)
{
    uint32_t from = bus_read32(ADDR_MenuWinScreenPos + 4 + (uint32_t)ram_u8(MV_MEMBER) * 4);
    uint32_t to = bus_read32(ADDR_MenuWinScreenPos + 4);
    for (int r = 0; r < WINDOW_ROWS; r++)
        for (int i = 0; i < WINDOW_ROW; i += 2)
            ram_w16(to + (uint32_t)(r * 0x80 + i), ram_u16(from + (uint32_t)(r * 0x80 + i)));
}

/* loc_9DEC + loc_9DB2: the member's name goes into the command window. */
static void name_to_command_window(void)
{
    uint32_t to = RAM_MAP_LAYOUT_FG + bus_read16(ADDR_MenuNameCursor) + 0x100 + 4;
    uint32_t from = bus_read32(ADDR_MenuWinBuffers + (uint32_t)(ram_u8(MV_MEMBER) + 1) * 4) + 0xCA;
    for (int r = 0; r < 2; r++) {
        for (int i = 0; i < 10; i += 2)
            ram_w16(to + (uint32_t)i, ram_u16(from + (uint32_t)i));
        ram_w16(to + 10, 0x801F);
        to += 0x80;
        from += WINDOW_ROW;
    }
}

static void items_pick_char(void)   /* MainMenu_PickChar */
{
    uint8_t pad = pressed();
    if (pad & PAD_B) {
        menu_back();
        return;
    }
    if (!(pad & (PAD_A | PAD_C))) {
        pick_member_step();
        return;
    }
    PlaySelectionSound();
    ram_w8(MV_CHOSEN, ram_u8(MV_MEMBER));
    highlight(name_cursor(), HL_OFF);
    name_to_command_window();
    move_member_to_middle();
    ram_w16(WV_CHARS_PER_LINE, 8);
    draw_text_entry(ADDR_MenuTextClearActs);
    ram_w16(WV_CHARS_PER_LINE, 0x0A);
    draw_text_entry(ADDR_MenuTextWhat);
    show_item_windows();
    ram_w16(MV_SELECTION, 0);
    uint16_t bytes = ram_u16(RAM_CHAR_INVENTORY_LIST + (uint32_t)ram_u8(MV_MEMBER) * 0x20);
    if (bytes) {
        ram_w16(MV_LAST, (uint16_t)(bytes - 2));
        set_sub(8);
    } else {
        put_template(ADDR_MenuTplCommand, 5);
        set_sub(0x30);
    }
    upload_plane_a();
}

static void item_cursor_at(int entry)
{
    ram_w16(MV_CURSOR_BASE, bus_read16(ADDR_MenuItemCursor + (uint32_t)entry));
}

/* Back from the item list to "Whose?" (loc_10A94 + loc_8834). */
static void items_restart(void)
{
    ram_w8(MV_SELECTION, 0);
    draw_menu_windows();
    start_command();
    upload_plane_a();
}

static void items_list(void)   /* MenuItem_Inventory */
{
    {   /* the port's item info box: the list fills the top left window,
         * then the bottom left and the top right one, and the box goes on
         * the other half */
        int on = ram_u8(MV_SUB_SEL);
        uint32_t inv = RAM_CHAR_INVENTORY_LIST + (uint32_t)ram_u8(MV_CHOSEN) * 0x20;
        if (on < ram_u16(inv))
            Tweaks_HoverItem(ram_u16(inv + 2 + (uint32_t)on), on / 2 / 5 == 1 ? HOVER_TOP : HOVER_BOTTOM);
    }
    uint8_t pad = pressed();
    if (pad & PAD_B) {
        PlaySelectionSound();
        items_restart();
        return;
    }
    int sel = ram_u8(MV_SUB_SEL);
    if (pad & (PAD_A | PAD_C)) {
        PlaySelectionSound();
        ram_w16(MV_ITEM, (uint16_t)sel);
        item_cursor_at(sel);
        highlight(0, HL_ON);
        ram_w16(WV_CHARS_PER_LINE, 8);
        draw_text_entry(ADDR_MenuTextItemActs);
        ram_w16(MV_CURSOR_BASE, 0x320);
        ram_w16(MV_SELECTION, 0);
        set_sub(0x0C);
        upload_plane_a();
        return;
    }
    int last = ram_u16(MV_LAST);
    if (pad & (PAD_UP | PAD_DOWN)) {
        int to = (pad & PAD_UP) ? (sel >= 2 ? sel - 2 : last) : (sel + 2 <= last ? sel + 2 : 0);
        ram_w8(MV_SUB_SEL, (uint8_t)to);
        item_cursor_at(sel);
        highlight(0, HL_OFF);
    } else {
        uint8_t b = (uint8_t)((ram_u8(MV_SUB_BLINK) + 1) & 7);
        ram_w8(MV_SUB_BLINK, b);
        if (b)
            return;
    }
    item_cursor_at(ram_u8(MV_SUB_SEL));
    highlight(0, HL_TOGGLE);
    upload_plane_a();
}

static void items_action(void)   /* MenuItem_ItemAction: Use, Give, Discard */
{
    uint8_t pad = pressed();
    if (pad & PAD_B) {
        items_restart();
        return;
    }
    int sel = ram_u8(MV_SUB_SEL);
    if (pad & (PAD_A | PAD_C)) {
        PlaySelectionSound();
        highlight(sel, HL_ON);
        ram_w16(MV_SELECTION, 0);
        set_sub((uint16_t)(ram_u16(MV_SUB) + sel * 2 + 4));
        upload_plane_a();
        return;
    }
    if (pad & (PAD_UP | PAD_DOWN)) {
        int to = (pad & PAD_UP) ? (sel >= 2 ? sel - 2 : 4) : (sel + 2 < 6 ? sel + 2 : 0);
        highlight(sel, HL_OFF);
        ram_w8(MV_SUB_SEL, (uint8_t)to);
    } else {
        uint8_t b = (uint8_t)((ram_u8(MV_SUB_BLINK) + 1) & 7);
        ram_w8(MV_SUB_BLINK, b);
        if (b)
            return;
    }
    highlight(ram_u8(MV_SUB_SEL), HL_TOGGLE);
    upload_plane_a();
}

/* ---- Item: Give and Discard ------------------------------------------------- */

#define ADDR_MenuTextToWhom     0x01F750u
#define ADDR_MenuTextCantDiscard 0x01F9CBu
#define ADDR_MenuTextCantGive   0x01F9D2u
#define ITEM_DISCARDABLE        6   /* bit of InventoryData byte $F */

/* Menu_GetItem: the picked member's inventory and the picked item. */
typedef struct PickedItem { uint32_t stats, inv, slot, data; } PickedItem;

static PickedItem picked_item(void)
{
    PickedItem p;
    int m = ram_u8(MV_CHOSEN);
    p.stats = RAM_CHAR_STATS + (uint32_t)m * 0x80;
    p.inv = RAM_CHAR_INVENTORY_LIST + (uint32_t)m * 0x20;
    p.slot = p.inv + 2 + ram_u16(MV_ITEM);
    p.data = ADDR_InventoryData + (ram_u16(p.slot) & 0xFF0);
    return p;
}

/* loc_8E78: an equipped item leaving takes its bonuses with it. */
static void unequip_bonuses(uint32_t stats, uint16_t item)
{
    if (!(item & 0xF00F))
        return;
    uint32_t d = ADDR_InventoryData + (item & 0xFF0);
    uint8_t atk = bus_read8(d + 8), def = bus_read8(d + 9), spd = bus_read8(d + 0xA);
    ram_w16(stats + 0x36, (uint16_t)(ram_u16(stats + 0x36) - atk));
    ram_w16(stats + 0x5C, (uint16_t)(ram_u16(stats + 0x5C) - atk));
    ram_w16(stats + 0x38, (uint16_t)(ram_u16(stats + 0x38) - def));
    ram_w16(stats + 0x5E, (uint16_t)(ram_u16(stats + 0x5E) - def));
    ram_w8(stats + 0x24, (uint8_t)(ram_u8(stats + 0x24) - spd));
}

/* Takes the picked item out of the list; returns it without its
 * "equipped" bits. */
static uint16_t take_picked_item(void)
{
    PickedItem p = picked_item();
    uint16_t item = ram_u16(p.slot);
    unequip_bonuses(p.stats, item);
    uint16_t bytes = ram_u16(p.inv);
    for (uint32_t a = p.slot; a + 2 < p.inv + 2 + bytes; a += 2)
        ram_w16(a, ram_u16(a + 2));
    ram_w16(p.inv, (uint16_t)(bytes - 2));
    return item & 0xFF0;
}

/* "Can't" in the window under the actions, then any button goes back. */
static void say_cant(uint32_t text, uint32_t at, uint16_t cursor, uint16_t next)
{
    Win_SetupText(text, at, 0x8000);
    set_sub(next);
    ram_w16(MV_CURSOR_BASE, cursor);
    ram_w16(WV_CHARS_PER_LINE, 8);
    ram_w8(MV_SELECTION, 0);
    upload_plane_a();
}

static void cant_give(void) { say_cant(ADDR_MenuTextCantGive, 0xFFFF2420u, 0x41E, 0x28); }

/* loc_9CDC: "To whom?" and the party windows back as they were. */
static void ask_to_whom(void)
{
    draw_text_entry(ADDR_MenuTextToWhom);
    for (int n = 1; n <= 5; n++)
        place_window(n);
    upload_plane_a();
}

static void item_give(void)   /* MenuItem_ActionGive */
{
    if (!ram_u16(RAM_PARTY_MEMBERS_NUM)) {
        cant_give();
        return;
    }
    int m = ram_u8(MV_MEMBER);
    ram_w8(MV_CHOSEN, (uint8_t)m);
    ram_w8(MV_PARTY_MASK, (uint8_t)(ram_u8(MV_PARTY_MASK) & ~(1 << m)));
    int first = 0;   /* loc_9E64 */
    while (!(ram_u8(MV_PARTY_MASK) & (1 << first)))
        first++;
    ram_w8(MV_MEMBER, (uint8_t)first);
    set_sub(0x24);
    ask_to_whom();
}

static void item_give_pick(void)   /* loc_8DB8 */
{
    uint8_t pad = pressed();
    if (pad & PAD_B) {
        PlaySelectionSound();
        ram_w8(MV_MEMBER, ram_u8(MV_CHOSEN));
        uint32_t at = FG(bus_read16(ADDR_MenuNameCursor) + 0x300 + 4);   /* loc_9D8E */
        for (int r = 0; r < 2; r++)
            for (int i = 0; i < 16; i += 2)
                ram_w16(at + (uint32_t)(r * 0x80 + i), 0x001F);
        items_restart();
        return;
    }
    if (pad & (PAD_A | PAD_C)) {
        PlaySelectionSound();
        set_sub(0x2C);
        return;
    }
    pick_member_step();
}

static void item_give_do(void)   /* loc_8E04 */
{
    uint32_t to = RAM_CHAR_INVENTORY_LIST + (uint32_t)ram_u8(MV_MEMBER) * 0x20;
    uint16_t bytes = ram_u16(to);
    if (bytes >= 0x1E) {   /* their bag is full */
        ram_w32(0xFFFF23A2u, 0x801F801Fu);
        cant_give();
        return;
    }
    uint16_t item = take_picked_item();
    bytes += 2;
    ram_w16(to, bytes);
    ram_w16(to + bytes, item);
    ram_w8(MV_MEMBER, ram_u8(MV_CHOSEN));
    set_sub(0x1C);
}

static void item_discard(void)   /* MenuItem_ActionDiscard */
{
    PickedItem p = picked_item();
    if (!(bus_read8(p.data + 0xF) & (1 << ITEM_DISCARDABLE))) {
        say_cant(ADDR_MenuTextCantDiscard, 0xFFFF2520u, 0x51E, 0x20);
        return;
    }
    take_picked_item();
    set_sub(0x1C);
    ram_w8(MV_SELECTION, 0);
}

/* loc_8D4A: after giving or discarding, a short pause or a button. */
static void item_done_pause(void)
{
    if (!(pressed() & (PAD_A | PAD_B | PAD_C))) {
        uint8_t t = (uint8_t)((ram_u8(MV_SUB_BLINK) + 1) & 0xF);
        ram_w8(MV_SUB_BLINK, t);
        if (t)
            return;
    } else {
        PlaySelectionSound();
    }
    items_restart();
}

/* loc_8D82: "Can't" blinks until a button is pressed. */
static void item_cant_wait(void)
{
    if (pressed() & (PAD_A | PAD_B | PAD_C)) {
        PlaySelectionSound();
        items_restart();
        return;
    }
    uint8_t b = (uint8_t)((ram_u8(MV_SUB_BLINK) + 1) & 7);
    ram_w8(MV_SUB_BLINK, b);
    if (b == 0) {
        highlight(0, HL_TOGGLE);
        upload_plane_a();
    }
}

/* ---- Item: Use ---------------------------------------------------------------
 * MenuItem_ActionUse. Healing items work as the technique named in their
 * data ($B) at the strength given there ($C): Res (one member), Gires
 * (everyone), Rever (revive) and Anti (cure poison). A negative technique
 * number is a special item: Escapipe, Pendant, Monitor. Items with bit 7
 * of byte $F are used up. */

#define TECH_RES      0x08
#define TECH_GIRES    0x0A
#define TECH_REVER    0x0C
#define TECH_ANTI     0x0E
#define TECH_NER      0x10
#define ITEM_SHORT_SWORD 0x80
#define SFX_RES       0xC9
#define SFX_ESCAPIPE  0xBC
#define STATUS_DEAD     7   /* bits of stats byte 1 */
#define STATUS_POISONED 6
#define ADDR_MenuTextCantUse 0x01F9D9u
#define EXIT_ESCAPIPE 4
#define EXIT_PENDANT  0x0C
#define EXIT_MONITOR  0x10
#define GSF4_ESCAPIPE_OK 4
#define RAM_MAP_KIND  0xFFFFD208u   /* $60: a map the Monitor works on */

static uint8_t rng_byte(void) { return (uint8_t)UpdateRNGSeed(); }

/* Character_CalcTechRate: base + 3 * power, at most 255. */
static bool tech_roll(int base, int power)
{
    int rate = base + 3 * power;
    if (rate > 0xFF)
        rate = 0xFF;
    return rate >= rng_byte();
}

static void heal(uint32_t st, int amount)
{
    if (ram_btst(st + 1, STATUS_DEAD) || ram_btst(st + 1, STATUS_POISONED))
        return;
    int hp = ram_u16(st + 0x32) + amount;
    if (hp > ram_u16(st + 0x2E))
        hp = ram_u16(st + 0x2E);
    ram_w16(st + 0x32, (uint16_t)hp);
}

/* loc_10CE2 for items: the technique's field effect on `target`. */
static void item_effect(uint8_t tech, int power, uint32_t target)
{
    switch (tech) {
    case TECH_RES:   /* loc_10EE8 */
        heal(target, power * 5);
        break;
    case TECH_GIRES:   /* loc_10E84, outside battle: the whole party */
        for (int i = 0; i <= ram_u16(RAM_PARTY_MEMBERS_NUM); i++)
            heal(RAM_CHAR_STATS + (uint32_t)i * 0x80, power * 2);
        break;
    case TECH_REVER:   /* loc_10E3E */
        if (tech_roll(0x4D, power) && ram_btst(target + 1, STATUS_DEAD)) {
            ram_bclr(target + 1, STATUS_DEAD);
            ram_w16(target + 0x32, ram_u16(target + 0x2E));
        }
        break;
    case TECH_ANTI:   /* loc_10F36 */
        if (tech_roll(0x7F, power))
            ram_bclr(target + 1, STATUS_POISONED);
        break;
    default:
        break;
    }
}

static void item_cant_use(void)   /* MenuItem_NoUse */
{
    say_cant(ADDR_MenuTextCantUse, 0xFFFF2320u, 0x31E, 0x20);
}

static void remove_picked_item(void)   /* loc_8C5A */
{
    PickedItem p = picked_item();
    uint16_t bytes = ram_u16(p.inv);
    for (uint32_t a = p.slot; a + 2 < p.inv + 2 + bytes; a += 2)
        ram_w16(a, ram_u16(a + 2));
    ram_w16(p.inv, (uint16_t)(bytes - 2));
}

static void leave_with(uint16_t action)
{
    ram_w16(MV_EXIT_ACTION, action);
    ram_w16(RAM_GAME_GENERAL_ROUTINE, 0xFFFF);
}

static void item_use(void)   /* MenuItem_ActionUse */
{
    PickedItem p = picked_item();
    uint16_t item = ram_u16(p.slot) & 0xFF0;
    uint8_t tech = bus_read8(p.data + 0xB);
    if (tech & 0x80) {   /* loc_8BDA: special items */
        switch ((uint8_t)(-tech)) {
        case 0x04:   /* Escapipe */
            if (!ram_btst(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_ESCAPIPE_OK)) {
                item_cant_use();
                return;
            }
            UpdateSFX(SFX_ESCAPIPE);
            leave_with(EXIT_ESCAPIPE);
            remove_picked_item();
            return;
        case 0x14:   /* Pendant */
            leave_with(EXIT_PENDANT);
            return;
        case 0x18:   /* Monitor */
            if (ram_u16(RAM_MAP_KIND) != 0x60) {
                item_cant_use();
                return;
            }
            leave_with(EXIT_MONITOR);
            return;
        default:
            item_cant_use();
            return;
        }
    }
    if (!bus_read8(p.data + 0xC) || item >= ITEM_SHORT_SWORD || tech < TECH_RES || tech >= TECH_NER) {
        item_cant_use();
        return;
    }
    if (tech == TECH_GIRES) {   /* everyone: no one to pick */
        set_sub(0x58);
        return;
    }
    /* MenuItemTech_SingleCharUse: "To whom?" */
    int first = 0;
    while (!(ram_u8(MV_PARTY_MASK) & (1 << first)))
        first++;
    ram_w8(MV_MEMBER, (uint8_t)first);
    uint32_t at = FG(bus_read16(ADDR_MenuNameCursor) + 0x200 + 4);   /* loc_9D8E(0, 2) */
    for (int r = 0; r < 2; r++)
        for (int i = 0; i < 16; i += 2)
            ram_w16(at + (uint32_t)(r * 0x80 + i), 0x001F);
    set_sub((uint16_t)(0x34 + (tech - TECH_RES) * 2 + 0x10));
    ask_to_whom();
}

static void item_use_pick(void)   /* MenuItem_PickCharForUse */
{
    uint8_t pad = pressed();
    if (pad & PAD_B) {
        PlaySelectionSound();
        items_restart();
        return;
    }
    if (pad & (PAD_A | PAD_C)) {
        PlaySelectionSound();
        set_sub((uint16_t)(ram_u16(MV_SUB) + 0x10));
        return;
    }
    pick_member_step();
}

static void item_use_apply(void)   /* loc_8C28 */
{
    PickedItem p = picked_item();
    uint32_t target = RAM_CHAR_STATS + (uint32_t)ram_u8(MV_MEMBER) * 0x80;
    UpdateSFX(SFX_RES);
    item_effect(bus_read8(p.data + 0xB), bus_read8(p.data + 0xC), target);
    UpdateSFX(SFX_RES);
    if (bus_read8(p.data + 0xF) & 0x80)
        remove_picked_item();
    ram_w16(WV_SAVED_ROUTINE, 0);   /* loc_8C6A: back to the commands */
    ram_w16(MV_SELECTION, 0);
    ram_w16(RAM_GAME_GENERAL_ROUTINE, 0);
    ClearMapLayouts();
    draw_menu_windows();
    QueueMapLayoutsToVRAM();
}

static void menu_items(void)   /* MainMenu_Items */
{
    switch (ram_u16(MV_SUB)) {
    case 0x00: items_get_chars(); return;
    case 0x04: items_pick_char(); return;
    case 0x08: items_list(); return;
    case 0x0C: items_action(); return;
    case 0x10: item_use(); return;
    case 0x14: item_give(); return;
    case 0x18: item_discard(); return;
    case 0x1C: item_done_pause(); return;
    case 0x20: item_cant_wait(); return;
    case 0x24: item_give_pick(); return;
    case 0x28:   /* loc_8D76 */
        ram_w8(MV_MEMBER, ram_u8(MV_CHOSEN));
        set_sub(0x20);
        item_cant_wait();
        return;
    case 0x2C: item_give_do(); return;
    case 0x44: case 0x48: case 0x4C: case 0x50: item_use_pick(); return;
    case 0x54: case 0x58: case 0x5C: case 0x60: item_use_apply(); return;
    case 0x30:   /* MenuItem_NoItems */
        if (pressed() & (PAD_A | PAD_B | PAD_C)) {
            PlaySelectionSound();
            ram_w16(WV_SAVED_ROUTINE, 0);
            ram_w16(MV_SELECTION, 0);
            ram_w16(RAM_GAME_GENERAL_ROUTINE, 0);
            ClearMapLayouts();
            draw_menu_windows();
            QueueMapLayoutsToVRAM();
        }
        return;
    default:
        menu_unported("menu: item step", ram_u16(MV_SUB));
        return;
    }
}

/* ---- Stats -----------------------------------------------------------------
 * MainMenu_Stats: after picking a member, a page of numbers; A shows their
 * items, A again their techniques, A again goes back. */

#define ADDR_MenuStatsTexts   0x01F80Eu   /* 4 self-relative offsets to text entries */
#define ADDR_MenuTechPos      0x01F920u   /* 16 plane A offsets */
#define ADDR_MenuTechTexts    0x01F86Eu   /* 16 self-relative offsets to text entries */
#define ADDR_MenuTextMegido   0x00A0E4u
#define ADDR_MenuTextGrantz   0x00A0EBu
#define EVENT_FLAG_ORAKIO_SWORD    0xE3
#define EVENT_FLAG_ANCIENT_WORD    0xE6
#define MAX_8_DIGITS          99999999u

static void stats_page(void)   /* loc_919E */
{
    for (int n = 2; n <= 5; n++)
        put_template(ADDR_MenuTplCommand, n);
    ram_w16(WV_CHARS_PER_LINE, 8);
    for (uint32_t i = 0; i < 4; i++) {
        uint32_t e = ADDR_MenuStatsTexts + i * 2;
        draw_text_entry(e + bus_read16(e));
    }
    uint32_t st = RAM_CHAR_STATS + (uint32_t)ram_u8(MV_MEMBER) * 0x80;
    uint8_t level = ram_u8(st + 0x2D);
    uint32_t exp = ram_u32(st + 0x3A);
    uint32_t next = bus_read32(ram_u32(st + 0x54) + (uint32_t)level * 4);
    draw_number(FG(0x58A), next >= exp ? next - exp : MAX_8_DIGITS, 8, 0x8000);   /* to next level */
    draw_number3(FG(0x194), level, 0x8000);
    draw_number(FG(0x38A), exp, 8, 0x8000);
    draw_number3(FG(0x814), ram_u8(st + 0x24), 0x8000);                  /* speed */
    draw_number(FG(0xA10), ram_u16(st + 0x36), 5, 0x8000);                /* damage */
    draw_number(FG(0xC10), ram_u16(st + 0x38), 5, 0x8000);                /* defense */
    draw_number3(FG(0x840), ram_u8(st + 0x52), 0x8000);                  /* luck */
    draw_number3(FG(0xA40), ram_u8(st + 0x53), 0x8000);                  /* skill */
    uint16_t tp = ram_u16(st + 0x30);
    draw_number(FG(0x1BA), (uint16_t)(tp / 2 + tp / 4), 5, 0x8000);       /* intelligence */
    draw_number(FG(0x3BA), (uint16_t)(ram_u16(st + 0x2E) / 2), 5, 0x8000); /* stamina */
    ram_w16(FG(0x520), 0x804D);   /* "MES" */
    ram_w16(FG(0x522), 0x8045);
    ram_w16(FG(0x524), 0x8053);
    uint32_t money = ram_u32(RAM_MONEY_OWNED);
    draw_number(FG(0x5A0), money < MAX_8_DIGITS ? money : MAX_8_DIGITS, 8, 0x8000);
    set_sub(8);
    upload_plane_a();
}

static void techs_page(void)   /* loc_9F9E */
{
    for (int n = 2; n <= 5; n++)
        put_template(ADDR_MenuTplCommand, n);
    uint32_t techs = RAM_CHAR_TECHS + (uint32_t)ram_u8(MV_MEMBER) * 0x20;
    for (uint32_t i = 0; i < 16; i++) {
        int level = ram_u8(techs + i * 2) + ram_u8(techs + i * 2 + 1);
        if (!level)
            continue;
        draw_number3(FG(bus_read16(ADDR_MenuTechPos + i * 2)), (uint16_t)(level - 1), 0x8000);
        uint32_t e = ADDR_MenuTechTexts + i * 2;
        draw_text_entry(e + bus_read16(e));
    }
    bool story = Rando_StoryItems();   /* the port's Randomizer: once found */
    if ((story ? Rando_StoryFound(RANDO_MEGIDO) : ram_u8(RAM_EVENT_FLAGS + EVENT_FLAG_ORAKIO_SWORD)) &&
        ram_u8(MV_MEMBER) == 0)
        Win_SetupText(ADDR_MenuTextMegido, FG(0x736), 0);
    else if ((story ? Rando_StoryFound(RANDO_GRANTZ) : ram_u8(RAM_EVENT_FLAGS + EVENT_FLAG_ANCIENT_WORD)) &&
             ram_u8(MV_MEMBER) == 1)
        Win_SetupText(ADDR_MenuTextGrantz, FG(0x0B6), 0);
}

static bool pressed_a_or_c(void) { return pressed() & (PAD_A | PAD_C); }

static void menu_stats(void)   /* MainMenu_Stats */
{
    switch (ram_u16(MV_SUB)) {
    case 0x00: items_get_chars(); return;
    case 0x04:   /* loc_9162 */
        if (pressed() & PAD_B) { menu_back(); return; }
        if (!pressed_a_or_c()) { pick_member_step(); return; }
        PlaySelectionSound();
        highlight(name_cursor(), HL_OFF);
        name_to_command_window();
        move_member_to_middle();
        stats_page();
        return;
    case 0x08:   /* loc_92C2 */
        if (pressed() & PAD_B) {
            PlaySelectionSound();
            ram_w8(MV_SELECTION, 4);
            draw_menu_windows();
            start_command();
            upload_plane_a();
            return;
        }
        if (!pressed_a_or_c())
            return;
        goto show_items;
    case 0x0C:   /* loc_930A */
        if (pressed() & PAD_B) { stats_page(); return; }
        if (!pressed_a_or_c())
            return;
        PlaySelectionSound();
        ram_w16(WV_CHARS_PER_LINE, 8);
        techs_page();
        ram_w16(WV_CHARS_PER_LINE, 0x0A);
        set_sub(0x10);
        upload_plane_a();
        return;
    case 0x10:   /* loc_9346 */
        if (pressed() & PAD_B)
            goto show_items;
        if (!pressed_a_or_c())
            return;
        PlaySelectionSound();
        ram_w16(WV_SAVED_ROUTINE, 0);
        ram_w16(MV_SELECTION, 0);
        ram_w16(RAM_GAME_GENERAL_ROUTINE, 0);
        ClearMapLayouts();
        draw_menu_windows();
        QueueMapLayoutsToVRAM();
        return;
    default:
        return;
    }
show_items:   /* loc_92F0 */
    PlaySelectionSound();
    ram_w16(WV_CHARS_PER_LINE, 0x0A);
    show_item_windows();
    set_sub(0x0C);
    upload_plane_a();
}

/* ---- Techniques -------------------------------------------------------------
 * MainMenu_Techs: pick who casts; their techniques are listed and the
 * cursor goes over the four that work outside battle (Res, Gires, Rever,
 * Anti), then "To whom?" for all but Gires. Someone without Res has nothing
 * to cast here, so any button goes back. The technique costs its TP as in
 * battle (BattleTechEffect); without enough TP nothing happens. */

#define ADDR_MenuTechCursor  0x01F9BCu   /* word per technique: plane A offset */
#define TECH_SEL_TECHNIQUES  2           /* the command's place in the list */

static void techs_restart(void)   /* loc_10A94 + loc_8834 */
{
    ram_w8(MV_SELECTION, TECH_SEL_TECHNIQUES);
    draw_menu_windows();
    start_command();
    upload_plane_a();
}

/* The game's cursor goes over the four that can be cast here (0-3). With the
 * info box (QoL) it reaches the twelve others too, to read about them: 4-15,
 * from the ninth in the lists, then the first four. */
#define TECHS_CAST 4
static int tech_at(int cursor) { return (cursor + 4) & 15; }   /* in the lists' order */
static int cursor_of(int tech) { return (tech - 4) & 15; }
static int tech_level(int tech)
{
    uint32_t t = RAM_CHAR_TECHS + (uint32_t)ram_u8(MV_CHOSEN) * 0x20 + (uint32_t)tech * 2;
    return ram_u8(t) + ram_u8(t + 1);
}

static void tech_cursor(void)   /* loc_9002 */
{
    int c = ram_u8(MV_SUB_BLINK);
    ram_w16(MV_CURSOR_BASE, c < TECHS_CAST ? bus_read16(ADDR_MenuTechCursor + (uint32_t)c * 2)
                                           : (uint16_t)(bus_read16(ADDR_MenuTechPos + (uint32_t)tech_at(c) * 2) - 0x10A));
}

/* Where the D-pad takes the cursor among all sixteen: round its column, or
 * across to the other, past what the member hasn't learned. */
static int next_tech(int c, uint8_t pad)
{
    int t = tech_at(c);
    if (pad & (PAD_LEFT | PAD_RIGHT)) {
        for (int i = 0; i < 8; i++) {   /* the nearest across, downwards */
            int to = ((t ^ 8) & 8) | ((t + i) & 7);
            if (tech_level(to))
                return cursor_of(to);
        }
        return c;
    }
    do
        t = (t & 8) | ((t + ((pad & PAD_UP) ? 7 : 1)) & 7);
    while (!tech_level(t) && t != tech_at(c));
    return cursor_of(t);
}

static void techs_pick_caster(void)   /* loc_8F02 */
{
    uint8_t pad = pressed();
    if (pad & PAD_B) { menu_back(); return; }
    if (!(pad & (PAD_A | PAD_C))) { pick_member_step(); return; }
    PlaySelectionSound();
    ram_w8(MV_CHOSEN, ram_u8(MV_MEMBER));
    highlight(name_cursor(), HL_OFF);
    name_to_command_window();
    move_member_to_middle();
    techs_page();
    uint32_t res = RAM_CHAR_TECHS + (uint32_t)ram_u8(MV_MEMBER) * 0x20 + TECH_RES;
    if (!ram_u8(res)) {
        set_sub(0x0C);   /* nothing to cast */
    } else {
        draw_text_entry(ADDR_MenuTextWhat);
        set_sub(0x08);
        ram_w16(MV_SUB_BLINK, 0);   /* cursor 0, blink 0 */
    }
    upload_plane_a();
}

static void techs_pick_tech(void)   /* loc_8F72 */
{
    {   /* the port's info box, over the other techniques */
        int t = tech_at(ram_u8(MV_SUB_BLINK));
        if (tech_level(t))
            Tweaks_HoverTech(ram_u8(MV_CHOSEN), (uint8_t)(t * 2), t & 4 ? HOVER_TOP : HOVER_BOTTOM);
    }
    uint8_t pad = pressed();
    if (pad & PAD_B) {
        PlaySelectionSound();
        techs_restart();
        return;
    }
    if (pad & (PAD_A | PAD_C)) {
        if (ram_u8(MV_SUB_BLINK) >= TECHS_CAST)
            return;   /* only in battle */
        PlaySelectionSound();
        set_sub(0x10);
        return;
    }
    if (pad & (g_settings.qol_item_info ? PAD_UP | PAD_DOWN | PAD_LEFT | PAD_RIGHT : PAD_UP | PAD_DOWN)) {
        tech_cursor();
        highlight(0, HL_OFF);
        int c = ram_u8(MV_SUB_BLINK) + ((pad & PAD_UP) ? -1 : 1);
        ram_w8(MV_SUB_BLINK, (uint8_t)(g_settings.qol_item_info ? next_tech(ram_u8(MV_SUB_BLINK), pad) : c & 3));
        ram_w8(MV_SUB_SEL, 0);
        tech_cursor();
        highlight(0, HL_ON);
        upload_plane_a();
        return;
    }
    uint8_t b = (uint8_t)((ram_u8(MV_SUB_SEL) + 1) & 7);
    ram_w8(MV_SUB_SEL, b);
    if (b == 0) {
        tech_cursor();
        highlight(0, HL_TOGGLE);
        upload_plane_a();
    }
}

/* loc_903A: Res, Gires, Rever, Anti go to steps $14, $18, $1C, $20. */
static void techs_chosen(void)
{
    int c = ram_u8(MV_SUB_BLINK);
    if (c == 1) {   /* Gires: everyone, no one to pick */
        set_sub(0x38);
        return;
    }
    int first = 0;   /* MenuItemTech_SingleCharUse */
    while (!(ram_u8(MV_PARTY_MASK) & (1 << first)))
        first++;
    ram_w8(MV_MEMBER, (uint8_t)first);
    uint32_t at = FG(bus_read16(ADDR_MenuNameCursor) + 0x200 + 4);   /* loc_9D8E(0, 2) */
    for (int r = 0; r < 2; r++)
        for (int i = 0; i < 16; i += 2)
            ram_w16(at + (uint32_t)(r * 0x80 + i), 0x001F);
    set_sub((uint16_t)(0x24 + c * 4));
    ask_to_whom();
}

static void techs_pick_target(void)   /* loc_9094 */
{
    uint8_t pad = pressed();
    if (pad & PAD_B) {
        PlaySelectionSound();
        techs_restart();
        return;
    }
    if (pad & (PAD_A | PAD_C)) {
        PlaySelectionSound();
        set_sub((uint16_t)(ram_u16(MV_SUB) + 0x10));
        return;
    }
    pick_member_step();
}

/* loc_90D2..loc_910E (and loc_9116): the caster's technique on the target. */
static void techs_cast(void)
{
    static const uint8_t techs[] = { TECH_RES, TECH_GIRES, TECH_REVER, TECH_ANTI };
    uint8_t tech = techs[(ram_u16(MV_SUB) - 0x34) / 4];
    uint32_t caster = RAM_CHAR_STATS + (uint32_t)ram_u8(MV_CHOSEN) * 0x80;
    uint32_t target = RAM_CHAR_STATS + (uint32_t)ram_u8(MV_MEMBER) * 0x80;
    set_sub(0x44);
    UpdateSFX(SFX_RES);
    uint16_t leader = ram_u16(RAM_CHAR_STATS);
    BattleTechEffect(caster, target, tech, 0);
    /* Rhys brought back: the field music starts again. */
    if (tech == TECH_REVER && ((leader ^ ram_u16(RAM_CHAR_STATS)) & 0x80)
        && ram_u8(RAM_SOUND_QUEUE) == 0x8F)
        PlayMusicNow(0x8F);
}

static void menu_techs(void)   /* MainMenu_Techs */
{
    uint16_t sub = ram_u16(MV_SUB);
    switch (sub) {
    case 0x00: items_get_chars(); return;
    case 0x04: techs_pick_caster(); return;
    case 0x08: techs_pick_tech(); return;
    case 0x0C:   /* loc_901A: nothing to cast */
        if (pressed() & (PAD_A | PAD_B | PAD_C)) {
            PlaySelectionSound();
            techs_restart();
        }
        return;
    case 0x10: techs_chosen(); return;
    case 0x38: case 0x34: case 0x3C: case 0x40: techs_cast(); return;
    case 0x24: case 0x28: case 0x2C: case 0x30: techs_pick_target(); return;
    case 0x44:   /* Menu_BackToMain2 */
        ram_w16(MV_SUB, 0);
        ram_w16(MV_SELECTION, 0);
        ram_w16(RAM_GAME_GENERAL_ROUTINE, 0);
        ClearMapLayouts();
        draw_menu_windows();
        QueueMapLayoutsToVRAM();
        return;
    default:
        menu_unported("menu: technique step", sub);
        return;
    }
}

/* ---- Equip -----------------------------------------------------------------
 * MainMenu_Equip: the member's slots (Head, hands, Torso, Feet, Buckle) and
 * stats on the left, their items on the right, five per page with an
 * arrow row for more. Picking an item equips or unequips it; the stats
 * then count to their new values. */

#define MV_LAST_PAGE      WV(0x26)   /* word: last page * 2 */
#define MV_TARGET_DAMAGE  WV(0x68)   /* word */
#define MV_TARGET_DEFENSE WV(0x6A)   /* word */
#define MV_TARGET_SPEED   WV(0x6C)   /* byte */
#define ADDR_MenuTextSlots1    0x01F7C0u   /* Head / R Hand / L Hand */
#define ADDR_MenuTextSlots2    0x01F7DAu   /* Torso / Feet / Buckle */
#define ADDR_MenuTextEquipStat 0x01F7F2u   /* Damage / Defense / Speed */
#define ADDR_MenuEquipSlotPos  0x01F98Eu   /* 8 plane A offsets, by slot */
#define ADDR_MenuTextCantEquip 0x01F9C4u
#define ADDR_MenuTextBlank     0x01F9CAu
#define EQUIP_SEL_COMMAND      6           /* Equip's place in the command list */
#define CURSOR_ITEMS           (0xB4 - 2)  /* word at $1F5CA, less 2 */
#define CURSOR_SLOTS           (0x88 - 2)  /* word at $1F5CC, less 2 */
#define CURSOR_COMMANDS        (0x9E - 2)  /* word at $1F5C2, less 2 */

enum { SLOT_HEAD = 0, SLOT_R_HAND = 2, SLOT_L_HAND = 4, SLOT_TORSO = 6,
       SLOT_FEET = 8, SLOT_BUCKLE = 0xA, SLOT_BOTH_HANDS = 0xC };

static uint32_t member_stats(void) { return RAM_CHAR_STATS + (uint32_t)ram_u8(MV_MEMBER) * 0x80; }
static uint32_t member_items(void) { return RAM_CHAR_INVENTORY_LIST + (uint32_t)ram_u8(MV_MEMBER) * 0x20; }

static void target_add(uint16_t item, int sign)
{
    uint32_t d = ADDR_InventoryData + (item & 0xFF0);
    ram_w16(MV_TARGET_DAMAGE, (uint16_t)(ram_u16(MV_TARGET_DAMAGE) + sign * bus_read8(d + 8)));
    ram_w16(MV_TARGET_DEFENSE, (uint16_t)(ram_u16(MV_TARGET_DEFENSE) + sign * bus_read8(d + 9)));
    ram_w8(MV_TARGET_SPEED, (uint8_t)(ram_u8(MV_TARGET_SPEED) + sign * bus_read8(d + 0xA)));
}

/* loc_991E: unequips whatever is in `slot`. */
static void unequip_slot(int slot)
{
    uint32_t inv = member_items();
    int n = ram_u16(inv) / 2;
    for (int i = 0; i < n; i++) {
        uint32_t a = inv + 2 + (uint32_t)i * 2;
        uint16_t it = ram_u16(a);
        if ((it & 0x8000) && (it & 0xF) == slot) {
            ram_w16(a, it & 0xFF0);
            target_add(it, -1);
            return;
        }
    }
}

/* loc_A034: the names of the equipped items next to their slots. */
static void show_equipped(void)
{
    for (uint32_t i = 0; i < 8; i++) {
        uint32_t a = FG(bus_read16(ADDR_MenuEquipSlotPos + i * 2));
        for (int c = 0; c < 10; c++) {
            ram_w16(a + (uint32_t)c * 2, 0x801F);
            ram_w16(a + 0x80 + (uint32_t)c * 2, 0x801F);
        }
    }
    uint32_t inv = member_items();
    int n = ram_u16(inv) / 2;
    for (int i = 0; i < n; i++) {
        uint16_t it = ram_u16(inv + 2 + (uint32_t)i * 2);
        if (!(it & 0x8000))
            continue;
        uint32_t name = ADDR_InventoryNameData + bus_read16(ADDR_InventoryData + (it & 0xFF0) + 2);
        int slot = it & 0xF;
        do {   /* a two-handed item shows in both hands */
            Win_SetupText(name, FG(bus_read16(ADDR_MenuEquipSlotPos + (uint32_t)slot)), 0x8000);
            slot += 2;
        } while (slot == 0xE);
    }
}

static void draw_more_arrows(void)
{
    static const uint16_t k_more[8] = { 0x8017, 0x801F, 0x80AD, 0x80A4, 0x80B7, 0x80B3, 0x801F, 0x8017 };
    for (int i = 0; i < 8; i++)
        ram_w16(FG(0x0B6) + (uint32_t)i * 2, k_more[i]);
}

static void equip_back_to_whose(void)
{
    s_scroll = 0;
    ram_w8(MV_SELECTION, EQUIP_SEL_COMMAND);
    draw_menu_windows();
    start_command();
    upload_plane_a();
}

static void equip_open(void)   /* loc_956E */
{
    PlaySelectionSound();
    highlight(name_cursor(), HL_ON);
    name_to_command_window();
    move_member_to_middle();
    for (int n = 2; n <= 5; n++)
        put_template(ADDR_MenuTplCommand, n);
    draw_text_entry(ADDR_MenuTextSlots1);
    draw_text_entry(ADDR_MenuTextSlots2);
    draw_text_entry(ADDR_MenuTextEquipStat);
    for (int i = 0; i < 16; i += 2) {
        ram_w16(FG(0x00A) + (uint32_t)i, 0);
        ram_w16(FG(0x68A) + (uint32_t)i, 0);
    }
    set_sub(8);
    uint32_t st = member_stats();
    draw_number3(FG(0x840), ram_u16(st + 0x36), 0x8000);
    draw_number3(FG(0xA40), ram_u16(st + 0x38), 0x8000);
    draw_number3(FG(0xC40), ram_u8(st + 0x24), 0x8000);
    uint16_t bytes = ram_u16(member_items());
    uint16_t last_page = 0;
    s_scroll = 0;
    if (bytes == 0)
        set_sub(0x1C);
    if (g_settings.qol_scroll_items)
        bytes = 0;   /* the port: no pages, the list scrolls */
    if (bytes > 0x0A) {
        last_page = 2;
        draw_more_arrows();
    }
    if (bytes > 0x14)
        last_page = 4;
    static const uint16_t k_what[6] = { 0xA057, 0xA068, 0xA061, 0xA074, 0xA03F, 0xA01F };
    for (int i = 0; i < 6; i++)
        ram_w16(FG(0x322) + (uint32_t)i * 2, k_what[i]);
    ram_w16(MV_LAST_PAGE, last_page);
    ram_w16(MV_PAGE, 0);
    ram_w16(MV_SELECTION, 0);
    upload_plane_a();
}

static void equip_list(void)   /* loc_967C */
{
    ram_w16(MV_CURSOR_BASE, CURSOR_ITEMS);
    ram_w16(WV_CHARS_PER_LINE, 0x0A);
    set_sub((uint16_t)(ram_u16(MV_SUB) + 4));
    list_items(0xFFFF2134u);
    show_equipped();
    upload_plane_a();
}

static void equip_pick_item(void)   /* loc_96A4 */
{
    {   /* the port's item info box */
        int on = (int8_t)ram_u8(MV_SUB_SEL);
        int at = on * 2 + ram_u16(MV_PAGE) * 5 + s_scroll * 2;
        if (on >= 0 && at < ram_u16(member_items()))
            Tweaks_HoverItem(ram_u16(member_items() + 2 + (uint32_t)at), HOVER_BOTTOM);
    }
    uint8_t pad = pressed();
    if (pad & PAD_B) {
        PlaySelectionSound();
        equip_back_to_whose();
        return;
    }
    int8_t sel = (int8_t)ram_u8(MV_SUB_SEL);
    if (pad & (PAD_A | PAD_C)) {
        PlaySelectionSound();
        ram_w16(MV_ITEM, (uint16_t)(int16_t)sel);
        set_sub((uint16_t)(ram_u16(MV_SUB) + 4));
        highlight_wide(sel * 2 + 1, HL_ON);
        upload_plane_a();
        return;
    }
    int last = ram_u16(MV_LAST);
    int n = ram_u16(member_items()) / 2;
    if (g_settings.qol_scroll_items && n > 5 && (pad & (PAD_UP | PAD_DOWN)) &&
        (((pad & PAD_UP) && sel == 0) || ((pad & PAD_DOWN) && sel == 4))) {
        /* the port: at the top or bottom row the list moves a line, or
         * wraps to the other end */
        int to = sel;
        if (pad & PAD_UP) {
            if (s_scroll > 0) s_scroll--;
            else { s_scroll = n - 5; to = 4; }
        } else {
            if (s_scroll < n - 5) s_scroll++;
            else { s_scroll = 0; to = 0; }
        }
        list_items(0xFFFF2134u);
        ram_w8(MV_SUB_SEL, (uint8_t)to);
        ram_w8(MV_SUB_BLINK, 0);
        highlight_wide(to * 2 + 1, HL_ON);
        upload_plane_a();
        return;
    }
    int first = ram_u16(MV_LAST_PAGE) ? -1 : 0;   /* -1: the "more" row */
    if ((first < 0 || last != 0) && (pad & (PAD_UP | PAD_DOWN))) {
        highlight_wide(sel * 2 + 1, HL_OFF);
        int to = sel;
        if (pad & PAD_UP)
            to = sel - 1 < first ? last : sel - 1;
        else
            to = sel + 1 > last ? first : sel + 1;
        ram_w8(MV_SUB_SEL, (uint8_t)to);
        highlight_wide(to * 2 + 1, HL_ON);
        upload_plane_a();
        return;
    }
    uint8_t b = (uint8_t)((ram_u8(MV_SUB_BLINK) + 1) & 7);
    ram_w8(MV_SUB_BLINK, b);
    if (b == 0) {
        highlight_wide(sel * 2 + 1, HL_TOGGLE);
        upload_plane_a();
    }
}

static void cant_equip(void)   /* loc_984A */
{
    Win_SetupText(ADDR_MenuTextCantEquip, 0xFFFF249Eu, 0x8000);
    set_sub((uint16_t)(ram_u16(MV_SUB) + 4));
    ram_w8(MV_SELECTION, 0);
    upload_plane_a();
}

/* loc_98A8: the item goes on; its bonuses count toward the targets. */
static void equipped_now(uint32_t slot, int row)
{
    target_add(ram_u16(slot), +1);
    highlight_wide(row, HL_EQUIPPED);
    show_equipped();
    set_sub(0x18);
    upload_plane_a();
}

static void equip_item(void)   /* loc_976E */
{
    int16_t sel = (int16_t)ram_u16(MV_ITEM);
    if (sel < 0) {   /* next page */
        uint16_t page = (uint16_t)(ram_u16(MV_PAGE) + 2);
        if (ram_u16(MV_LAST_PAGE) < page)
            page = 0;
        ram_w16(MV_PAGE, page);
        ram_w8(MV_SUB_BLINK, 0);
        ram_w8(MV_SUB_SEL, 0xFF);
        set_sub(8);
        put_template(ADDR_MenuTplCommand, 4);
        draw_more_arrows();
        return;
    }
    uint32_t st = member_stats();
    ram_w16(MV_TARGET_DAMAGE, ram_u16(st + 0x36));
    ram_w16(MV_TARGET_DEFENSE, ram_u16(st + 0x38));
    ram_w8(MV_TARGET_SPEED, ram_u8(st + 0x24));
    int row = sel * 2 + 1;
    uint32_t slot = member_items() + 2 + (uint32_t)(sel * 2 + ram_u16(MV_PAGE) * 5 + s_scroll * 2);
    uint16_t item = ram_u16(slot);
    if (item & 0x8000) {   /* loc_996A: take it off */
        ram_w16(slot, item & 0xFF0);
        target_add(item, -1);
        highlight_wide(row, HL_EQUIPPED);
        show_equipped();
        set_sub(0x18);
        upload_plane_a();
        return;
    }
    uint32_t d = ADDR_InventoryData + (item & 0xFF0);
    if (!(ram_u8(st + 0x3E) & bus_read8(d + 0xD))) {   /* not for this member */
        cant_equip();
        return;
    }
    int where;
    switch (bus_read8(d + 0xE)) {
    case 0x04: where = SLOT_HEAD; break;
    case 0x08:   /* loc_9900: one hand - which one? */
        set_sub(0x28);
        ram_w8(MV_ITEM, ram_u8(MV_SUB_SEL));
        ram_w16(MV_SELECTION, 0);
        ram_w16(MV_CURSOR_BASE, CURSOR_SLOTS);
        return;
    case 0x0C:   /* both hands */
        unequip_slot(SLOT_R_HAND);
        unequip_slot(SLOT_L_HAND);
        where = SLOT_BOTH_HANDS;
        break;
    case 0x10: where = SLOT_TORSO; break;
    case 0x14: where = SLOT_FEET; break;
    case 0x18: where = SLOT_BUCKLE; break;
    default:   cant_equip(); return;
    }
    unequip_slot(where);
    ram_w16(slot, (uint16_t)((ram_u16(slot) & 0xFF0) | 0x8000 | where));
    equipped_now(slot, row);
}

static void equip_cant_wait(bool back_to_whose)   /* loc_99A6, loc_9AAE */
{
    if (pressed() & (PAD_A | PAD_B | PAD_C)) {
        PlaySelectionSound();
        Win_SetupText(ADDR_MenuTextBlank, 0xFFFF249Eu, 0x8000);
        if (back_to_whose) {
            equip_back_to_whose();
            return;
        }
        set_sub(0x0C);
        ram_w8(MV_SELECTION, 0);
        ram_w16(MV_CURSOR_BASE, CURSOR_ITEMS);
        upload_plane_a();
        return;
    }
    uint8_t b = (uint8_t)((ram_u8(MV_SELECTION) + 1) & 7);
    ram_w8(MV_SELECTION, b);
    if (b == 0) {
        ram_w16(MV_CURSOR_BASE, CURSOR_COMMANDS);
        highlight_wide(8, HL_TOGGLE);
        upload_plane_a();
    }
}

static int step_toward(int from, int to) { return from == to ? from : from < to ? from + 1 : from - 1; }

static void equip_count_stats(void)   /* loc_9A08 */
{
    uint8_t t = (uint8_t)((ram_u8(MV_SELECTION) + 1) & 1);
    ram_w8(MV_SELECTION, t);
    if (t)
        return;
    uint32_t st = member_stats();
    bool moved = false;
    uint8_t spd = ram_u8(st + 0x24);
    if (spd != ram_u8(MV_TARGET_SPEED)) {
        ram_w8(st + 0x24, (uint8_t)step_toward(spd, ram_u8(MV_TARGET_SPEED)));
        moved = true;
    }
    static const struct { uint32_t stat, alt, target; } k[2] = {
        { 0x36, 0x5C, MV_TARGET_DAMAGE }, { 0x38, 0x5E, MV_TARGET_DEFENSE },
    };
    for (int i = 0; i < 2; i++) {
        uint16_t v = ram_u16(st + k[i].stat), want = ram_u16(k[i].target);
        if (v == want)
            continue;
        int16_t dv = v < want ? 1 : -1;
        ram_w16(st + k[i].stat, (uint16_t)(v + dv));
        ram_w16(st + k[i].alt, (uint16_t)(ram_u16(st + k[i].alt) + dv));
        moved = true;
    }
    if (!moved) {
        set_sub(8);
        return;
    }
    draw_number(FG(0x83C), ram_u16(st + 0x36), 5, 0x8000);
    draw_number(FG(0xA3C), ram_u16(st + 0x38), 5, 0x8000);
    draw_number3(FG(0xC40), ram_u8(st + 0x24), 0x8000);
    upload_plane_a();
}

static void equip_pick_hand(void)   /* loc_9B04 */
{
    uint8_t pad = pressed();
    if (pad & PAD_B) {
        PlaySelectionSound();
        equip_back_to_whose();
        return;
    }
    int hand = ram_u8(MV_SUB_SEL);   /* 0 right, 2 left */
    if (pad & (PAD_A | PAD_C)) {
        PlaySelectionSound();
        highlight_wide(hand * 2 + 3, HL_OFF);
        int sel = ram_u8(MV_ITEM);
        uint32_t slot = member_items() + 2 + (uint32_t)(sel * 2 + ram_u16(MV_PAGE) * 5 + s_scroll * 2);
        unequip_slot(SLOT_R_HAND + hand);
        unequip_slot(SLOT_BOTH_HANDS);
        ram_w16(slot, (uint16_t)((ram_u16(slot) & 0xFF0) | (0x8002 + hand)));
        ram_w8(MV_SUB_SEL, (uint8_t)sel);
        ram_w16(MV_CURSOR_BASE, CURSOR_ITEMS);
        equipped_now(slot, sel * 2 + 1);
        return;
    }
    if (pad & (PAD_UP | PAD_DOWN)) {
        highlight_wide(hand * 2 + 3, HL_OFF);
        ram_w8(MV_SUB_SEL, (uint8_t)(hand ^ 2));
    } else {
        uint8_t b = (uint8_t)((ram_u8(MV_SUB_BLINK) + 1) & 7);
        ram_w8(MV_SUB_BLINK, b);
        if (b)
            return;
    }
    highlight_wide(ram_u8(MV_SUB_SEL) * 2 + 3, HL_TOGGLE);
    upload_plane_a();
}

static void menu_equip(void)   /* MainMenu_Equip */
{
    switch (ram_u16(MV_SUB)) {
    case 0x00: items_get_chars(); return;
    case 0x04:   /* loc_9550 */
        if (pressed() & PAD_B) { menu_back(); return; }
        if (pressed() & (PAD_A | PAD_C)) { equip_open(); return; }
        pick_member_step();
        return;
    case 0x08: case 0x1C: equip_list(); return;
    case 0x0C: equip_pick_item(); return;
    case 0x10: equip_item(); return;
    case 0x14: equip_cant_wait(false); return;
    case 0x18: equip_count_stats(); return;
    case 0x20: cant_equip(); return;
    case 0x24: equip_cant_wait(true); return;
    case 0x28: equip_pick_hand(); return;
    default:   /* loc_9BEC */
        PlaySelectionSound();
        if (pressed() & PAD_B) {
            ram_w16(WV_SAVED_ROUTINE, 0);
            ram_w16(MV_SELECTION, 0);
            ram_w16(RAM_GAME_GENERAL_ROUTINE, 0);
            ClearMapLayouts();
            draw_menu_windows();
            QueueMapLayoutsToVRAM();
        }
        return;
    }
}

/* ---- Switch ----------------------------------------------------------------
 * MainMenu_Switch: pick the members in their new order (First, Second...);
 * the last one is placed by itself, then the menu closes and the party
 * walks on in the new order. */

#define MV_ORDER          WV(0x5E)   /* bytes: members in pick order, from the end */
#define MV_SAVED_POS      WV(0x4A)   /* x, y words per member */
#define MV_SAVED_FACING   WV(0x63)   /* byte per member */
#define ADDR_MenuSlotOffsets  0x01F96Au   /* char_stats_offsets value per member */
#define ADDR_MenuSwitchPrompts 0x01F780u  /* "First" ... "Fifth" */
#define SWITCH_SEL_COMMAND 8

static int picks_left(void) { return ram_u8(MV_SELECTION); }

/* Row of the command window where pick number (count - left + 1) goes. */
static uint32_t switch_name_row(void)
{
    int row = ram_u8(MV_PARTY_COUNT) - picks_left() + 1;
    return FG(bus_read16(ADDR_MenuNameCursor) + (uint32_t)row * 0x100 + 4);
}

static void switch_pick(void)   /* loc_93F2 */
{
    int m = ram_u8(MV_MEMBER);
    ram_w8(MV_PARTY_MASK, (uint8_t)(ram_u8(MV_PARTY_MASK) & ~(1 << m)));
    ram_w8(MV_ORDER + (uint32_t)picks_left(), (uint8_t)m);
    highlight(name_cursor(), HL_ON);
    uint32_t to = switch_name_row();
    uint32_t from = bus_read32(ADDR_MenuWinBuffers + (uint32_t)(m + 1) * 4) + 0xCA;
    for (int r = 0; r < 2; r++, to += 0x80, from += WINDOW_ROW) {
        for (int i = 0; i < 10; i += 2)
            ram_w16(to + (uint32_t)i, ram_u16(from + (uint32_t)i));
        ram_w16(to + 10, 0x801F);
    }
}

/* loc_944E: the last member goes last; the party objects take the new
 * order, keeping the places they stood in. */
static void switch_finish(void)
{
    int m = 0;
    while (!(ram_u8(MV_PARTY_MASK) & (1 << m)))
        m++;
    ram_w8(MV_MEMBER, (uint8_t)m);
    ram_w8(MV_PARTY_MASK, (uint8_t)(ram_u8(MV_PARTY_MASK) & ~(1 << m)));
    ram_w8(MV_ORDER + (uint32_t)picks_left(), (uint8_t)m);
    highlight(name_cursor(), HL_TOGGLE);

    int n = ram_u16(RAM_PARTY_MEMBERS_NUM);
    for (int i = 0; i <= n; i++) {
        uint32_t o = RAM_PRIMARY_OBJ_TABLE + ram_u16(RAM_CHAR_STATS_OFFSETS + (uint32_t)i * 2);
        ram_w16(MV_SAVED_POS + (uint32_t)i * 4, ram_u16(o + OBJ_X_POS));
        ram_w16(MV_SAVED_POS + (uint32_t)i * 4 + 2, ram_u16(o + OBJ_Y_POS));
        ram_w8(MV_SAVED_FACING + (uint32_t)i, ram_u8(o + OBJ_FACING_DIR));
    }
    int count = ram_u8(MV_PARTY_COUNT);
    for (int i = count, slot = 0; i >= 0; i--, slot++) {
        int who = ram_u8(MV_ORDER + (uint32_t)i);
        ram_w16(RAM_CHAR_STATS_OFFSETS + (uint32_t)slot * 2, bus_read16(ADDR_MenuSlotOffsets + (uint32_t)who * 2));
        ram_w16(RAM_CHAR_STATS_INDEXES + (uint32_t)who * 2, (uint16_t)(slot * 2));
    }
    for (int i = 0; i <= n; i++) {
        uint32_t o = RAM_PRIMARY_OBJ_TABLE + ram_u16(RAM_CHAR_STATS_OFFSETS + (uint32_t)i * 2);
        ram_w16(o + OBJ_X_POS, ram_u16(MV_SAVED_POS + (uint32_t)i * 4));
        ram_w16(o + OBJ_Y_POS, ram_u16(MV_SAVED_POS + (uint32_t)i * 4 + 2));
        ram_w8(o + OBJ_FACING_DIR, ram_u8(MV_SAVED_FACING + (uint32_t)i));
        ram_w16(o + OBJ_ROUTINE, 0x0C);
    }
}

static void menu_switch(void)   /* MainMenu_Switch */
{
    if (ram_u16(MV_SUB) == 0) {
        if (!ram_u16(RAM_PARTY_MEMBERS_NUM)) {
            ram_w16(WV_SAVED_ROUTINE, 0);
            ram_w16(MV_SELECTION, 0);
            ram_w16(RAM_GAME_GENERAL_ROUTINE, 0);
            ClearMapLayouts();
            draw_menu_windows();
            QueueMapLayoutsToVRAM();
            return;
        }
        items_get_chars();
        return;
    }
    uint8_t pad = pressed();
    if (pad & PAD_B) {   /* loc_9386: start over, or leave if nothing picked */
        PlaySelectionSound();
        uint32_t at = switch_name_row();
        for (int r = 0; r < 2; r++)
            for (int i = 0; i < 16; i += 2)
                ram_w16(at + (uint32_t)(r * 0x80 + i), 0x001F);
        if (picks_left() + 1 > ram_u8(MV_PARTY_COUNT)) {
            ram_w16(WV_SAVED_ROUTINE, 0);
            ram_w16(MV_SELECTION, 0);
            ram_w16(RAM_GAME_GENERAL_ROUTINE, 0);
            ClearMapLayouts();
            draw_menu_windows();
            QueueMapLayoutsToVRAM();
            return;
        }
        ram_w8(MV_SELECTION, SWITCH_SEL_COMMAND);
        draw_menu_windows();
        start_command();
        upload_plane_a();
        return;
    }
    if (!(pad & (PAD_A | PAD_C))) {
        pick_member_step();
        return;
    }
    PlaySelectionSound();
    switch_pick();
    ram_w8(MV_SELECTION, (uint8_t)(picks_left() - 1));
    if (picks_left()) {
        int first = 0;
        while (!(ram_u8(MV_PARTY_MASK) & (1 << first)))
            first++;
        ram_w8(MV_MEMBER, (uint8_t)first);
        uint32_t e = ADDR_MenuSwitchPrompts + (uint32_t)(ram_u8(MV_PARTY_COUNT) - picks_left()) * 2;   /* loc_94F6 */
        draw_text_entry(e + bus_read16(e));
    } else {
        switch_finish();
        ram_w16(RAM_GAME_GENERAL_ROUTINE, 0xFFFF);
    }
    upload_plane_a();
}

/* ---- entering and leaving ------------------------------------------------------ */

/* MainGameMenu_Exit, routine 0 (loc_9C40): rebuild the field. */
static void leave_menu(void)
{
    ram_w16(RAM_SCENE_ID, ram_u16(MV_SAVED_SCENE));
    ProcessFadeOut();
    VDPDisableDisplay();
    VDPDisableVInterrupt();
    ram_w16(RAM_CAMERA_X_POS, ram_u16(MV_SAVED_CAMERA_X));
    ram_w16(RAM_CAMERA_Y_POS, ram_u16(MV_SAVED_CAMERA_Y));
    ram_w16(RAM_CAMERA_X_POS_COPY, ram_u16(MV_SAVED_CAMERA_X_COPY));
    ram_w16(RAM_CAMERA_Y_POS_COPY, ram_u16(MV_SAVED_CAMERA_Y_COPY));
    UploadCameraScroll();
    ram_w16(WINVARS, 0);
    ProcessSceneData();
    DrawFullMap();
    ram_w8(RAM_JOYPAD_HELD_1, 0);
    ram_w8(RAM_JOYPAD_PRESSED_1, 0);
    RunPrimaryObjs();
    RunSecondaryObjs();
    BuildSprites();
    VDPEnableVInterrupt();
    VDPEnableDisplay();
    FadeInField();
}

void MainGame_Menu(void)
{
    ram_w16(WV_SAVED_ROUTINE, 0);
    ram_w16(MV_SELECTION, 0);
    ram_w16(RAM_GAME_GENERAL_ROUTINE, 0);
    ram_w16(MV_EXIT_ACTION, 0);
    ram_w16(MV_SAVED_CAMERA_X, ram_u16(RAM_CAMERA_X_POS));
    ram_w16(MV_SAVED_CAMERA_Y, ram_u16(RAM_CAMERA_Y_POS));
    ram_w16(MV_SAVED_CAMERA_X_COPY, ram_u16(RAM_CAMERA_X_POS_COPY));
    ram_w16(MV_SAVED_CAMERA_Y_COPY, ram_u16(RAM_CAMERA_Y_POS_COPY));
    ram_w16(WV_WIDTH, 0x80);
    ram_w16(WV_CHARS_PER_LINE, 8);
    ram_w16(MV_SAVED_SCENE, ram_u16(RAM_SCENE_ID));
    ram_w16(RAM_SCENE_ID, bus_read16(ADDR_PortraitScenes + ram_u16(RAM_GENERATION_INDEX) * 2u));
    ProcessFadeOut();
    VDPDisableDisplay();
    VDPDisableVInterrupt();
    /* $D13A/$D13B: "can use the ... here" checks (loc_192FC, loc_1931C).
     * loc_1931C always says no; loc_192FC is for a map not reached yet. */
    ram_w16(0xFFFFD13Au, 0);
    ram_w16(RAM_CAMERA_X_POS, 0);
    ram_w16(RAM_CAMERA_Y_POS, 0);
    ram_w16(RAM_CAMERA_X_POS_COPY, 0);
    ram_w16(RAM_CAMERA_Y_POS_COPY, 0);
    UploadCameraScroll();
    ClearSprites();
    ProcessSceneData();
    Roster_LoadFaces();   /* the port: guests from other eras */
    ClearMapLayouts();
    draw_menu_windows();
    QueueMapLayoutsToVRAM();
    VDPEnableVInterrupt();
    VDPEnableDisplay();
    FadeInField();

    for (;;) {
        WaitVBlankAndGamePause();
        uint16_t r = routine();
        if (r & 0x8000)
            break;
        switch (r) {
        case 0x00: menu_actions(); break;
        case 0x04: menu_items(); break;
        case 0x08: menu_techs(); break;
        case 0x0C: menu_stats(); break;
        case 0x10: menu_equip(); break;
        default:   menu_switch(); break;
        }
    }
    switch (ram_u16(MV_EXIT_ACTION)) {   /* MainGameMenu_Exit */
    case EXIT_ESCAPIPE:   /* back to the last town: the field reloads there */
        ram_w16(WINVARS, 0);
        ram_w8(RAM_JOYPAD_HELD_1, 0);
        ram_w8(RAM_JOYPAD_PRESSED_1, 0);
        ram_w16(RAM_SCENE_ID_SAVED, ram_u16(0xFFFFD12Au));
        ram_w16(RAM_SCENE_X_POS, ram_u16(0xFFFFD12Cu));
        ram_w16(RAM_SCENE_Y_POS, ram_u16(0xFFFFD12Eu));
        ram_w8(RAM_SCREEN_X_POS, ram_u8(0xFFFFD130u));
        ram_w8(RAM_SCREEN_Y_POS, ram_u8(0xFFFFD131u));
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 4);
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_3, 0);
        return;
    case 0x08:   /* loc_9CCE (techniques) */
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_4, 1);
        ram_bset(0xFFFFD006u, 0);
        return;
    case EXIT_PENDANT:
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 2);
        ram_w16(RAM_SCRIPT_OFFSET, 0x47AE);   /* loc_2A6B8 - GameScript */
        leave_menu();
        return;
    case EXIT_MONITOR:   /* the monitor puts the field back itself */
        MainGame_Monitor();
        return;
    default:
        leave_menu();
        return;
    }
}
