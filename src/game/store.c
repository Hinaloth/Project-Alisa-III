/*
 * store.c - the shop screen (disasm: MainGame_Store, Store_MainLoop and
 * its routines loc_A574 ... loc_B7BC, the screen set-up loc_B8DC).
 *
 * A shopkeeper (Obj_Shopkeeper) puts the shop's number in $D02A and its
 * goods in $D068, then sets global_status_flags_3 bit 4. The high byte of
 * $D02A is the kind of shop: 0 items, 1 weapons, 2 armour (all three run
 * the buy / sell screen below), 3 clinic, 4 church, 5 technique store,
 * 6 fortune teller, 7 inn.
 *
 * The buy / sell screen is a state machine driven by game_general_routine
 * like the game select screen, and shares its window steps (window.c).
 * The table keeps the original's order so the routine numbers the code
 * jumps to ($A0, $12C, $244...) keep their meaning.
 *
 * Window variable block fields used here (offsets from $FFFFD280):
 *   $01 bit 3  the inventory page has a "more" mark (6+ items)
 *   $10-$18    camera and scene to restore when leaving
 *   $1A        member chosen        $1C  item (buying) / slot (selling)
 *   $22        answer: 0 buy / yes, 2 sell / no
 *   $24        last selectable row of an inventory page
 *   $26        pages beyond the first, * 4
 *   $28        page the sale started on, * 4 (0, 4, 8)
 */
#include <stdio.h>

#include "game.h"
#include "ui/f1menu.h"
#include "rando.h"
#include "roster.h"
#include "rom_addresses.h"
#include "window.h"
#include "tweaks.h"
#include "input.h"
#include "ui/settings.h"

#define RAM_SHOP_ID          0xFFFFD02Au   /* high byte: kind of shop */
#define RAM_SHOP_ITEM_COUNT  0xFFFFD066u
#define RAM_SHOP_ITEMS       0xFFFFD068u   /* 5 words: item * 16, or -1 */
#define RAM_PICKED_ITEM      0xFFFFD072u   /* 16 bytes: the item's InventoryData */
#define RAM_PICKED_PRICE     0xFFFFD076u
#define RAM_PICKED_USERS     0xFFFFD07Fu   /* who can equip it (character masks) */

#define ST_MORE_FLAGS   WV(0x01)
#define ST_SAVED_CAM_X  WV(0x10)
#define ST_SAVED_CAM_Y  WV(0x12)
#define ST_SAVED_CAMX2  WV(0x14)
#define ST_SAVED_CAMY2  WV(0x16)
#define ST_SAVED_SCENE  WV(0x18)
#define ST_MEMBER       WV(0x1A)
#define ST_ITEM         WV(0x1C)
#define ST_ANSWER       WV(0x22)
#define ST_LAST_ROW     WV(0x24)
#define ST_PAGES        WV(0x26)
#define ST_PAGE         WV(0x28)

/* Frame buffers (rev 1). */
#define BUF_MESSAGE     WINBUF_MESSAGE
#define BUF_CHOICE      WINBUF_YES_NO
#define BUF_MESETA      0xFFFF9C00u
#define BUF_PARTY       0xFFFF9C80u
#define BUF_INV1        0xFFFF9D10u
#define BUF_INV2        0xFFFF9E60u
#define BUF_INV3        0xFFFF9FB0u
#define BUF_GOODS       0xFFFFA100u
#define MESETA_DIGITS   (BUF_MESETA + 0x4A)
#define MESETA_VRAM     0xC1B2

/* Where each window's rows start in map_layout_fg. */
#define FG_CHOICE       0xFFFF2A3Eu
#define FG_LIST         0xFFFF2326u   /* goods and inventory page 1 */
#define FG_PARTY        0xFFFF2318u
#define FG_INV2         0xFFFF23AAu
#define FG_INV3         0xFFFF242Eu

/* Texts (rev 1 USA/Europe). */
#define TXT_GREETINGS       0x03DDB8u   /* by kind of shop, self-relative */
#define TXT_BUY_SELL        0x03DEDFu
#define TXT_MESETA          0x03DEE7u
#define TXT_BUY_WHAT        0x03DEEBu
#define TXT_SELL_WHOSE_1    0x03DF1Au
#define TXT_SELL_WHOSE_2    0x03DF2Eu
#define TXT_BUY_FOR_WHOM    0x03DF40u
#define TXT_ANYTHING_ELSE   0x03DF5Au
#define TXT_NOT_ENOUGH      0x03DF85u
#define TXT_BAG_FULL        0x03DFAAu
#define TXT_CANT_EQUIP      0x03DFD1u
#define TXT_MORE_MARK       0x03DFFCu   /* 8 bytes put in an inventory page's top edge */
#define TXT_EMPTY_ROW       0x03E004u
#define TXT_SELL_PRICE      0x03E005u
#define TXT_CANT_SELL       0x03E01Bu
#define TXT_HAS_NOTHING     0x03E033u
#define ADDR_PartyNameSpots 0x03DD68u   /* longs: where each member's name goes */
#define ADDR_StorePortraits 0x03DB88u   /* StorePortraitPlaneMapOffs, by scene */
#define ADDR_StoreScenes    0x00BA1Cu   /* loc_BA1C: scene by kind of shop */

#define INV_BYTES       0x20
#define BAG_FULL        0x1E   /* 15 items */

static int s_scroll;   /* the port: first item shown in the scrolling bag */
static uint16_t routine(void)           { return ram_u16(RAM_GAME_GENERAL_ROUTINE); }
static void     set_routine(uint16_t r) { ram_w16(RAM_GAME_GENERAL_ROUTINE, r); }
static void     next(void)              { set_routine((uint16_t)(routine() + 4)); }
static void     leave(void)             { set_routine(0xFFFF); }
static uint8_t  pressed(void)           { return ram_u8(RAM_JOYPAD_PRESSED_1); }
static int      sel(void)               { return (int8_t)ram_u8(WV_SELECTION); }
static unsigned shop_kind(void)         { return ram_u16(RAM_SHOP_ID) >> 8; }
static uint32_t member_inventory(void)  { return RAM_CHAR_INVENTORY + ram_u8(ST_MEMBER) * (uint32_t)INV_BYTES; }
static uint32_t member_stats(void)      { return RAM_CHAR_STATS + ram_u8(ST_MEMBER) * 0x80u; }

static void prepare(uint32_t attrs, uint32_t buffer)   /* attributes + empty frame */
{
    Win_LoadAttributes(attrs);
    Win_BuildFrame(buffer);
    next();
    Win_SetPosition();
}

static void prepare_close(uint32_t attrs, uint32_t buffer)
{
    prepare(attrs, buffer);
    ram_w8(WV_SELECTION, (uint8_t)ram_u16(WV_WIDTH));
    ram_w8(WV_TIMER, 0);
}

static void cursor_on(int row_sel, uint32_t rows)
{
    Win_CursorOn(row_sel * 2 + 1);
    Win_UploadRows(rows);
}

static void cursor_off(int row_sel, uint32_t rows)
{
    Win_CursorOff(row_sel * 2 + 1);
    Win_UploadRows(rows);
}

static void first_row_cursor(uint32_t rows)   /* loc_AA26 and the like */
{
    next();
    ram_w16(WV_TIMER, 0);
    cursor_on(0, rows);
}

/* Blinks the cursor; with up/down moves it to `up` or `down`. */
static void move_cursor(uint8_t pad, int up, int down, uint32_t rows)
{
    int s = sel();
    if (pad & (PAD_UP | PAD_DOWN)) {
        Win_CursorOff(s * 2 + 1);
        s = (pad & PAD_UP) ? up : down;
        ram_w8(WV_SELECTION, (uint8_t)s);
        ram_w8(WV_TIMER, 0);
    } else {
        ram_w8(WV_TIMER, (uint8_t)((ram_u8(WV_TIMER) + 1) & 7));
        if (ram_u8(WV_TIMER) != 0)
            return;
    }
    Win_CursorToggle(s * 2 + 1);
    Win_UploadRows(rows);
}

static void show_money(void)
{
    Win_DrawNumber(MESETA_DIGITS, ram_u32(RAM_MONEY_OWNED), 10, 0x8000);
}

static void update_money(void)   /* the window stays open: straight to VRAM */
{
    show_money();
    LoadDataInVRAMWithOffset(MESETA_DIGITS, MESETA_VRAM, 0x14);
}

static void pick_item_data(uint16_t item)   /* InventoryData entry -> $D072 */
{
    uint32_t src = ADDR_InventoryData + (item & 0xFF0);
    for (uint32_t i = 0; i < 16; i += 4)
        ram_w32(RAM_PICKED_ITEM + i, bus_read32(src + i));
}

static uint32_t item_name(uint16_t item)
{
    return ADDR_InventoryNameData + bus_read16(ADDR_InventoryData + (item & 0xFF0) + 2);
}

static uint32_t greeting(void)
{
    uint32_t t = TXT_GREETINGS + shop_kind() * 2;
    return t + bus_read16(t);
}

/* ---- shared steps ---------------------------------------------------------- */

static void st_message(void)        { Win_PrepareMessage(); }            /* loc_A804 */
static void st_open_message(void)   { Win_OpenMessage(); }               /* loc_A816 */
static void st_choice(void)         { Win_PrepareYesNo(); }              /* loc_A822 */
static void st_open_choice(void)    { Win_OpenYesNo(); }                 /* loc_A834 */
static void st_meseta(void)         { Win_LoadAttributes(ROM_Win_Meseta); next(); Win_SetPosition(); } /* loc_A840 */
static void st_open_meseta(void)    { Win_OpenStep(BUF_MESETA); }        /* loc_A852 */
static void st_close_msg_prep(void) { Win_PrepareCloseMessage(); }       /* loc_A954 */
static void st_close(void)          { Win_CloseStepRoutine(); }          /* loc_A966 */
static void st_close_choice_prep(void) { Win_PrepareCloseYesNo(); }      /* loc_ABE6 */
static void st_yes_no(void)         { Win_ShowYesNoText(); }             /* loc_AC0E */

static void st_choice_cursor(void)   /* loc_A85E */
{
    Win_PrepareYesNo();
    ram_w16(WV_TIMER, 0);
    cursor_on(0, FG_CHOICE);
}

/* loc_A8D8: two-row choice (buy / sell, yes / no). */
static void choice_input(uint8_t pad)
{
    int row = (sel() & 2) + 1;
    if (pad & (PAD_A | PAD_C)) {   /* loc_A928 */
        PlaySelectionSound();
        next();
        ram_w8(ST_ANSWER, (uint8_t)(sel() & 2));
        Win_CursorOn(row);
        Win_UploadRows(FG_CHOICE);
        return;
    }
    if (pad & (PAD_UP | PAD_DOWN)) {
        Win_CursorOff(row);
        ram_w8(WV_SELECTION, (uint8_t)(sel() + 2));
        ram_w8(WV_TIMER, 0);
    } else {
        ram_w8(WV_TIMER, (uint8_t)((ram_u8(WV_TIMER) + 1) & 7));
        if (ram_u8(WV_TIMER) != 0)
            return;
    }
    Win_CursorToggle((sel() & 2) + 1);
    Win_UploadRows(FG_CHOICE);
}

static void st_choice_input(void)   /* loc_A8C2: B leaves the shop */
{
    uint8_t pad = pressed();
    if (pad & PAD_B) {
        PlaySelectionSound();
        leave();
        return;
    }
    if (routine() == 0x1C && (pad & (PAD_A | PAD_C)) && !(sel() & 2) && Rando_SoldOut()) {   /* "Buy", in the port's Randomizer */
        PlaySelectionSound();
        f1menu_notice("Sold out");
        return;
    }
    choice_input(pad);
}

static void st_yes_no_input(void)   /* loc_A88A: B answers no */
{
    uint8_t pad = pressed();
    if (pad & PAD_B) {
        PlaySelectionSound();
        next();
        ram_w8(ST_ANSWER, 2);
        Win_CursorOff((sel() & 2) + 1);
        Win_UploadRows(FG_CHOICE);
        return;
    }
    choice_input(pad);
}

static void st_buy_or_sell(void)   /* loc_A96A */
{
    if (ram_u8(ST_ANSWER) == 0) {
        Win_ShowMessage(TXT_BUY_WHAT);
    } else {   /* loc_A97A */
        Win_ShowMessage(TXT_SELL_WHOSE_1);
        set_routine(0xCC);
    }
}

static void st_sell_whose(void)   /* loc_A97A as a step of its own */
{
    Win_ShowMessage(TXT_SELL_WHOSE_1);
    set_routine(0xCC);
}

static void st_wait_b_leave(void)   /* loc_B6E8 */
{
    if (pressed() & PAD_B) {
        PlaySelectionSound();
        leave();
    }
}

static void st_wait_next(void)   /* loc_B714 */
{
    if (pressed() & (PAD_A | PAD_B | PAD_C)) {
        PlaySelectionSound();
        next();
    }
}

static void st_greeting(void)   /* loc_ACC0 */
{
    Win_PrepareMessage();
    Win_SetupText(greeting(), BUF_MESSAGE + 0x36, 0x8000);
}

static void st_buy_sell_words(void)   /* loc_ACE4 */
{
    Win_PrepareYesNo();
    Win_SetupText(TXT_BUY_SELL, BUF_CHOICE + 0x0E, 0x8000);
}

/* ---- buying ---------------------------------------------------------------- */

static void st_goods(void)   /* loc_A9A2 */
{
    Roster_ShowShopPage(0);
    prepare(ROM_Win_ShopInventory, BUF_GOODS);
    int n = 0;
    for (; n < 5; n++) {
        uint16_t item = ram_u16(RAM_SHOP_ITEMS + (uint32_t)n * 2);
        if (item == 0xFFFF)
            break;
        uint32_t at = BUF_GOODS + 0x26 + (uint32_t)n * 0x48;
        if (Rando_ShopCheck(n)) {   /* the port's Randomizer: something to find */
            Win_SetupTextString(Rando_ContentsName(item), at, (uint16_t)(0x8000 | Rando_ContentsColour(item)));
            Win_DrawNumber(at + 0x3A, Rando_ShopPrice(n), 5, 0x8000);
            continue;
        }
        Win_SetupText(item_name(item), at, 0x8000);
        Win_DrawNumber(at + 0x3A, bus_read16(ADDR_InventoryData + item + 4), 5, 0x8000);
    }
    ram_w16(RAM_SHOP_ITEM_COUNT, (uint16_t)n);
    Rando_ShopSeen();
}

static void st_open_goods(void)  { Win_OpenStep(BUF_GOODS); }   /* loc_AA1A */
static void st_goods_cursor(void) { first_row_cursor(FG_LIST); } /* loc_AA26 */

static void st_pick_goods(void)   /* loc_AA44 */
{
    bool check = Rando_ShopCheck(sel());
    if (sel() >= 0 && sel() < ram_u16(RAM_SHOP_ITEM_COUNT))   /* the port's item info box */
        Tweaks_HoverItem(ram_u16(RAM_SHOP_ITEMS + (uint32_t)sel() * 2), HOVER_SHOP);
    uint8_t pad = pressed();
    if (pad & PAD_B) {
        PlaySelectionSound();
        set_routine(0x1A4);
        cursor_on(sel(), FG_LIST);
        return;
    }
    if (pad & (PAD_A | PAD_C)) {   /* loc_AAE2 */
        PlaySelectionSound();
        uint16_t item = ram_u16(RAM_SHOP_ITEMS + (uint32_t)sel() * 2);
        if (check) {   /* for everyone: no question of whose bag */
            if (Rando_BuyCheck(RAM_SHOP_ITEMS, sel())) {
                char note[40];
                snprintf(note, sizeof note, "Bought: %s", Rando_MarkedName(item));
                f1menu_notice(note);
                update_money();
                set_routine(0x1A4);   /* the goods again from the start */
            } else {
                set_routine(0x18C);
                next();
            }
            cursor_on(sel(), FG_LIST);
            return;
        }
        ram_w16(ST_ITEM, item);
        pick_item_data(item);
        if (ram_u16(RAM_PICKED_PRICE) > ram_u32(RAM_MONEY_OWNED))
            set_routine(0x18C);
        next();
        cursor_on(sel(), FG_LIST);
        return;
    }
    int count = ram_u16(RAM_SHOP_ITEM_COUNT);
    int s = sel();
    move_cursor(pad, s - 1 < 0 ? count - 1 : s - 1, s + 1 >= count ? 0 : s + 1, FG_LIST);
}

static void st_buy_for_whom(void) { Win_ShowMessage(TXT_BUY_FOR_WHOM); }   /* loc_AB42 */

/* ---- the port's equipment marks (QoL) ------------------------------------------
 * Buying a weapon or armour, the party list is one cell wider (to the
 * left) and shows after each name what the item would do for them: up or
 * down for more or less damage + defence + speed than what it replaces,
 * = for no change, x if they can't equip it. The marks are the font's own
 * ^ v = x. */
static bool s_wide_party;
#define PLANE_ROW_BYTES 0x80
#define WIDE_ROWS  12
#define WIDE_CELLS 8
/* What the wide list covers (the portrait's edge, the goods' border), so
 * closing it can put that back instead of sliding the edges in. */
static uint16_t s_under[WIDE_ROWS][WIDE_CELLS];

static void wide_under(bool restore)
{
    uint32_t a = ram_u32(WV_LAYOUT_PTR);
    for (int r = 0; r < WIDE_ROWS; r++)
        for (int c = 0; c < WIDE_CELLS; c++) {
            uint32_t at = a + (uint32_t)(r * PLANE_ROW_BYTES + c * 2);
            if (restore) ram_w16(at, s_under[r][c]);
            else         s_under[r][c] = ram_u16(at);
        }
}

#define MARK_UP    0x5E
#define MARK_DOWN  0x76
#define MARK_SAME  0x3D
#define MARK_NO    0x78

static void party_attrs(void)
{
    Win_LoadAttributes(ROM_Win_ShopPartyList);
    if (!s_wide_party)
        return;
    uint16_t width = (uint16_t)(ram_u16(WV_WIDTH) + 4);   /* two cells: windows grow in pairs */
    ram_w16(WV_X, (uint16_t)(ram_u16(WV_X) - 2));
    ram_w16(WV_WIDTH, width);
    ram_w16(WV_UPLOAD_WIDTH, width);
    ram_w16(WV_ROW_SKIP, (uint16_t)(PLANE_ROW_BYTES - width));
    ram_w16(WV_OPEN_RIGHT, (uint16_t)(width >> 1));
    ram_w16(WV_OPEN_LEFT, (uint16_t)((width >> 1) - 2));
}

static uint32_t party_rows(void) { return s_wide_party ? FG_PARTY - 4 : FG_PARTY; }
/* The wide list doesn't fit its own buffer; the second bag page's is free
 * while buying. */
static uint32_t party_buf(void)  { return s_wide_party ? BUF_INV2 : BUF_PARTY; }

static int item_value(uint16_t item)   /* damage + defence + speed */
{
    uint32_t d = ADDR_InventoryData + (item & 0xFF0);
    return bus_read8(d + 8) + bus_read8(d + 9) + bus_read8(d + 0xA);
}

/* What member m wears in `slot` (the equipped item's low nibble), or 0. */
static uint16_t worn(int m, int slot)
{
    uint32_t inv = RAM_CHAR_INVENTORY + (uint32_t)m * INV_BYTES;
    for (int i = 0; i < ram_u16(inv) / 2; i++) {
        uint16_t it = ram_u16(inv + 2 + (uint32_t)i * 2);
        if ((it & 0x8000) && (it & 0xF) == slot)
            return it;
    }
    return 0;
}

static uint8_t equip_mark(int m)
{
    if (!(ram_u8(RAM_PICKED_USERS) & ram_u8(RAM_CHAR_STATS + (uint32_t)m * 0x80 + 0x3E)))
        return MARK_NO;
    int gain = ram_u8(RAM_PICKED_ITEM + 8) + ram_u8(RAM_PICKED_ITEM + 9) + ram_u8(RAM_PICKED_ITEM + 0xA);
    uint16_t both = worn(m, 0xC), r = worn(m, 2), l = worn(m, 4);
    int lose;
    switch (ram_u8(RAM_PICKED_ITEM + 0xE)) {
    case 0x04: lose = worn(m, 0) ? item_value(worn(m, 0)) : 0; break;
    case 0x10: lose = worn(m, 6) ? item_value(worn(m, 6)) : 0; break;
    case 0x14: lose = worn(m, 8) ? item_value(worn(m, 8)) : 0; break;
    case 0x18: lose = worn(m, 0xA) ? item_value(worn(m, 0xA)) : 0; break;
    case 0x0C:   /* both hands: whatever the hands hold now */
        lose = (both ? item_value(both) : 0) + (r ? item_value(r) : 0) + (l ? item_value(l) : 0);
        break;
    case 0x08: {  /* one hand: the better of the two places it could go */
        if (both) { lose = item_value(both); break; }
        int vr = r ? item_value(r) : 0, vl = l ? item_value(l) : 0;
        lose = vr < vl ? vr : vl;
        break;
    }
    default:
        return 0;   /* not something to wear */
    }
    return gain > lose ? MARK_UP : gain < lose ? MARK_DOWN : MARK_SAME;
}

/* The names, each with its mark. */
static void party_names(void)
{
    uint16_t width = ram_u16(WV_WIDTH);
    for (uint32_t i = 0; i <= ram_u16(RAM_PARTY_MEMBERS_NUM); i++) {
        uint32_t spot = s_wide_party ? BUF_INV2 + width * (1 + 2 * i) + 2
                                     : bus_read32(ADDR_PartyNameSpots + i * 4);
        Win_SetupText(RAM_CHAR_STATS + 0x27 + i * 0x80, spot, 0x8000);
        if (s_wide_party) {
            uint8_t mark = equip_mark((int)i);
            if (mark)
                ram_w16(spot + width + 10, (uint16_t)(0x8000 | mark));
        }
    }
}

/* The port's Randomizer: left and right go through those on the bench. */
static bool turn_party_page(uint8_t pad)
{
    int pages = Roster_ShopPages();
    if (!(pad & (PAD_LEFT | PAD_RIGHT)) || pages < 2)
        return false;
    PlaySelectionSound();
    Roster_ShowShopPage((Roster_ShopPage() + (pad & PAD_LEFT ? pages - 1 : 1)) % pages);
    Win_BuildFrame(party_buf());
    party_names();
    Win_Redraw(party_buf());
    ram_w8(WV_SELECTION, 0);
    ram_w8(WV_TIMER, 0);
    cursor_on(0, party_rows());
    return true;
}

static void st_party(void)   /* loc_AD06 */
{
    Roster_ShowShopPage(0);
    uint8_t place = ram_u8(RAM_PICKED_ITEM + 0xE);   /* where it is worn, if at all */
    s_wide_party = g_settings.qol_equip_marks && routine() == 0x50 &&
                   place >= 0x04 && place <= 0x18 && (place & 3) == 0;
    party_attrs();
    Win_BuildFrame(party_buf());
    next();
    Win_SetPosition();
    if (s_wide_party)
        wide_under(false);
    party_names();
    static bool s_told;
    if (Roster_ShopPages() > 1 && !s_told) {
        f1menu_notice("Left and Right: the bench");
        s_told = true;
    }
}

static void st_open_party(void)   { Win_OpenStep(party_buf()); }  /* loc_AD4C */
static void st_party_cursor(void) { first_row_cursor(party_rows()); } /* loc_AD58 */

static void st_pick_member(void)   /* loc_AD76 (buying at $5C, selling at $DC) */
{
    uint8_t pad = pressed();
    bool buying = routine() == 0x5C;
    if (turn_party_page(pad))
        return;
    if (pad & PAD_B) {
        PlaySelectionSound();
        set_routine(buying ? 0x90 : 0x98);
        return;
    }
    if (pad & (PAD_A | PAD_C)) {   /* loc_AE22 */
        PlaySelectionSound();
        ram_w8(ST_MEMBER, (uint8_t)sel());
        s_scroll = 0;
        if (!buying && ram_u16(member_inventory()) == 0)
            set_routine(0x260);
        next();
        cursor_on(sel(), party_rows());
        return;
    }
    int last = ram_u16(RAM_PARTY_MEMBERS_NUM);
    int s = sel();
    if (last == 0)
        pad &= (uint8_t)~(PAD_UP | PAD_DOWN);
    move_cursor(pad, s - 1 < 0 ? last : s - 1, s + 1 > last ? 0 : s + 1, party_rows());
}

/* loc_AB9C: the item goes in the bag (already written past the end). */
static void pay_and_keep(void)
{
    uint32_t inv = member_inventory();
    ram_w16(inv, (uint16_t)(ram_u16(inv) + 2));
    ram_w32(RAM_MONEY_OWNED, ram_u32(RAM_MONEY_OWNED) - ram_u16(RAM_PICKED_PRICE));
    next();
    update_money();
}

static void st_buy(void)   /* loc_AB58 */
{
    uint32_t inv = member_inventory();
    uint16_t bytes = ram_u16(inv);
    if (bytes >= BAG_FULL) {
        set_routine(0x1B0);
        return;
    }
    ram_w16(inv + 2 + bytes, ram_u16(ST_ITEM));
    if (!(ram_u8(RAM_PICKED_USERS) & ram_u8(member_stats() + 0x3E))) {
        set_routine(0x1D0);   /* can't equip it: buy anyway? */
        return;
    }
    pay_and_keep();
}

static void st_buy_anyway(void)   /* loc_B784 */
{
    set_routine(0x68);
    pay_and_keep();
}

/* The port's Remember shop choice (QoL): back to the goods after a
 * purchase, or to the same bag after a sale, instead of "anything else?"
 * and the Buy / Sell choice. */
static void remember_sell(void);

static void st_anything_else(void)   /* loc_ABF8 */
{
    if (g_settings.qol_shop_remember) {
        if (routine() == 0x74)
            set_routine(0x2A8);   /* close the party list, then the goods again */
        else
            remember_sell();
        return;
    }
    Win_ShowMessage(TXT_ANYTHING_ELSE);
}

/* loc_AC28: after "anything else?": yes goes on from the page the
 * sale started on, no leaves. */
static void again(void)
{
    if (ram_u8(ST_ANSWER) != 0) {
        leave();
        return;
    }
    switch (ram_u16(ST_PAGE)) {
    case 0: next(); break;
    case 4: ram_w16(ST_PAGE, 0); set_routine(0x230); break;
    default: ram_w16(ST_PAGE, 0); set_routine(0x228); break;
    }
}

static void st_again_first(void) { ram_w16(ST_PAGE, 0); again(); }   /* loc_AC24 */
static void st_again(void)       { again(); }                        /* loc_AC28 */

static void st_close_goods_prep(void) { prepare_close(ROM_Win_ShopInventory, BUF_GOODS); }  /* loc_AC70 */
static void st_close_party_prep(void)   /* loc_AC98 */
{
    party_attrs();   /* the port: the same size it opened at */
    Win_BuildFrame(party_buf());
    next();
    Win_SetPosition();
    if (s_wide_party) {   /* gone at once, what it covered back */
        wide_under(true);
        Win_UploadRows(ram_u32(WV_LAYOUT_PTR));
        next();
        return;
    }
    ram_w8(WV_SELECTION, (uint8_t)ram_u16(WV_WIDTH));
    ram_w8(WV_TIMER, 0);
}
static void st_to_choice(void)        { set_routine(0x18); }   /* loc_ACFA */
static void st_to_greeting(void)      { set_routine(0xA0); }   /* loc_B1C0, loc_B72A */
static void st_to_goods(void)         { set_routine(0x40); }   /* loc_B748 */
static void st_not_enough(void)       { Win_ShowMessage(TXT_NOT_ENOUGH); }   /* loc_B6FE */
static void st_bag_full(void)         { Win_ShowMessage(TXT_BAG_FULL); }     /* loc_B732 */
static void st_cant_equip(void)       { Win_ShowMessage(TXT_CANT_EQUIP); }   /* loc_B750 */

static void st_buy_anyway_answer(void)   /* loc_B766 */
{
    if (ram_u8(ST_ANSWER) == 0)
        next();
    else
        set_routine(0x1C4);
}

/* ---- selling ----------------------------------------------------------------- */

static void st_sell_whose_2(void) { Win_ShowMessage(TXT_SELL_WHOSE_2); }   /* loc_AE6A */

/* An inventory page: up to five items from `first`, equipped ones in the
 * highlight colour, empty rows after the last. */
static void fill_page(uint32_t buffer, int first, int n)
{
    uint32_t inv = member_inventory() + 2 + (uint32_t)first * 2;
    uint32_t at = buffer + 0x20;
    int i = 0;
    for (; i < n; i++, at += 0x38) {
        uint16_t item = ram_u16(inv + (uint32_t)i * 2);
        Win_SetupText(item_name(item), at, (item & 0x8000) ? 0xC000 : 0x8000);
    }
    for (; i < 5; i++, at += 0x38)
        Win_SetupText(TXT_EMPTY_ROW, at, 0x8000);
    ram_w16(ST_LAST_ROW, (uint16_t)(n - 1));
}

static void more_mark(uint32_t buffer)
{
    for (uint32_t i = 0; i < 8; i += 4)
        ram_w32(buffer + 4 + i, bus_read32(TXT_MORE_MARK + i));
}

static void st_page1(void)   /* loc_AE86 */
{
    prepare(ROM_Win_ShopCharInventory1, BUF_INV1);
    ram_bclr(ST_MORE_FLAGS, 3);
    int n = ram_u16(member_inventory()) / 2;
    if (g_settings.qol_scroll_items) {   /* the port: one window that scrolls */
        if (s_scroll > n - 5)
            s_scroll = n - 5;
        if (s_scroll < 0)
            s_scroll = 0;
        ram_w16(ST_PAGES, 0);
        fill_page(BUF_INV1, s_scroll, n > 5 ? 5 : n);
        return;
    }
    s_scroll = 0;
    int pages = n > 10 ? 8 : n > 5 ? 4 : 0;
    ram_w16(ST_PAGES, (uint16_t)pages);
    if (pages) {
        n = 5;
        ram_bset(ST_MORE_FLAGS, 3);
        more_mark(BUF_INV1);
    }
    fill_page(BUF_INV1, 0, n);
}

static void st_redo_page1(void) { set_routine(0xF4); st_page1(); }   /* loc_AE80 */

static void st_page2(void)   /* loc_B1C8 */
{
    prepare(ROM_Win_ShopCharInventory2, BUF_INV2);
    ram_bclr(ST_MORE_FLAGS, 3);
    int n = ram_u16(member_inventory()) / 2 - 5;
    if (n > 5) {
        n = 5;
        ram_bset(ST_MORE_FLAGS, 3);
    }
    more_mark(BUF_INV2);
    fill_page(BUF_INV2, 5, n);
}

static void st_page3(void)   /* loc_B40A */
{
    prepare(ROM_Win_ShopCharInventory3, BUF_INV3);
    ram_bclr(ST_MORE_FLAGS, 3);
    more_mark(BUF_INV3);
    fill_page(BUF_INV3, 10, ram_u16(member_inventory()) / 2 - 10);
}

static void st_open_page1(void)   { Win_OpenStep(BUF_INV1); }   /* loc_AF48 */
static void st_open_page2(void)   { Win_OpenStep(BUF_INV2); }   /* loc_B27E */
static void st_open_page3(void)   { Win_OpenStep(BUF_INV3); }   /* loc_B4B6 */
static void st_page2_cursor(void) { first_row_cursor(FG_INV2); } /* loc_B28A */
static void st_page3_cursor(void) { first_row_cursor(FG_INV3); } /* loc_B4C2 */

/* The item picked for sale: nothing to sell if it has no price. */
static void offer_slot(int slot, uint16_t then)
{
    uint16_t item = ram_u16(member_inventory() + 2 + (uint32_t)slot * 2);
    pick_item_data(item);
    uint16_t price = ram_u16(RAM_PICKED_PRICE);
    set_routine(price == 0 || price == 0xFFFF ? 0x250 : then);
}

/* The port's scrolling bag (QoL): up at the top row or down at the bottom
 * one moves the list a line, or wraps to the other end. True if handled. */
static bool scroll_page1(uint8_t pad, int s, uint32_t rows)
{
    int n = ram_u16(member_inventory()) / 2;
    if (!g_settings.qol_scroll_items || n <= 5)
        return false;
    int to = s, scroll = s_scroll;
    if ((pad & PAD_UP) && s == 0) {
        if (scroll > 0) scroll--;
        else { scroll = n - 5; to = 4; }
    } else if ((pad & PAD_DOWN) && s == 4) {
        if (scroll < n - 5) scroll++;
        else { scroll = 0; to = 0; }
    } else {
        return false;
    }
    s_scroll = scroll;
    fill_page(BUF_INV1, s_scroll, 5);
    Win_Redraw(BUF_INV1);
    ram_w8(WV_SELECTION, (uint8_t)to);
    ram_w8(WV_TIMER, 0);
    cursor_on(to, rows);
    return true;
}

/* Inventory page input. `first`: the page's first slot; `top`: lowest
 * row (-1 is the "more" mark); `on_b`/`on_mark`: where B and the mark go. */
static void pick_on_page(int page, uint32_t rows, int top, uint16_t on_b, uint16_t on_mark)
{
    uint8_t pad = pressed();
    int s = sel();
    {   /* the port's item info box */
        int at = s + (page == 0 ? s_scroll : page * 5);
        if (s >= 0 && at * 2 < ram_u16(member_inventory()))
            Tweaks_HoverItem(ram_u16(member_inventory() + 2 + (uint32_t)at * 2), HOVER_SHOP);
    }
    if (pad & PAD_B) {
        PlaySelectionSound();
        set_routine(on_b);
        cursor_on(s, rows);
        return;
    }
    if (pad & (PAD_A | PAD_C)) {
        PlaySelectionSound();
        ram_w16(ST_PAGE, (uint16_t)(page * 4));
        ram_w16(ST_ITEM, (uint16_t)(s + page * 5 + (page == 0 ? s_scroll : 0)));
        if (s < 0) {
            set_routine(on_mark);
            cursor_off(-1, rows);
            return;
        }
        if (page == 0)
            offer_slot(s + s_scroll, (uint16_t)(routine() + 4));
        else
            offer_slot(s + page * 5, 0x100);
        cursor_on(s, rows);
        return;
    }
    if (page == 0 && scroll_page1(pad, s, rows))
        return;
    int last = (int16_t)ram_u16(ST_LAST_ROW);
    if (page == 0 && last == 0)
        pad &= (uint8_t)~(PAD_UP | PAD_DOWN);
    move_cursor(pad, s - 1 < top ? last : s - 1, s + 1 > last ? top : s + 1, rows);
}

static void st_pick_page1(void)   /* loc_AF54 */
{
    pick_on_page(0, FG_LIST, ram_btst(ST_MORE_FLAGS, 3) ? -1 : 0, 0x12C, 0x208);
}

static void st_pick_page2(void)   /* loc_B2A8 */
{
    pick_on_page(1, FG_INV2, -1, 0x244, ram_btst(ST_MORE_FLAGS, 3) ? 0x218 : 0x278);
}

static void st_pick_page3(void)   /* loc_B4E0 */
{
    pick_on_page(2, FG_INV3, -1, 0x23C, 0x284);
}

static void st_sell_price(void)   /* loc_B092 */
{
    Win_PrepareMessage();
    ram_w32(RAM_MISC_NAME_SAVED_2, ram_u16(RAM_PICKED_PRICE) / 2u);
    Win_SetupText(TXT_SELL_PRICE, BUF_MESSAGE + 0x36, 0x8000);
}

/* After a refusal or a message: back to the page the sale started on. */
static void back_to_page(uint16_t page1, uint16_t page2, uint16_t page3)
{
    switch (ram_u16(ST_PAGE)) {
    case 0: set_routine(page1); break;
    case 4: ram_w16(ST_PAGE, 0); set_routine(page2); break;
    default: ram_w16(ST_PAGE, 0); set_routine(page3); break;
    }
}

static void st_sell(void)   /* loc_B0B4 */
{
    if (ram_u8(ST_ANSWER) != 0) {
        if (g_settings.qol_shop_remember)
            set_routine(0x148);   /* the port: close the question, stay in the bag */
        else
            back_to_page(0x12C, 0x244, 0x23C);
        return;
    }
    /* loc_B0F8: the item leaves the bag; if it was equipped, so do its
     * bonuses. */
    uint32_t inv = member_inventory();
    ram_w16(inv, (uint16_t)(ram_u16(inv) - 2));
    int slot = ram_u16(ST_ITEM);
    uint32_t a = inv + 2 + (uint32_t)slot * 2;
    uint16_t item = ram_u16(a);
    for (int i = 0; i < 0xE - slot; i++, a += 2)
        ram_w16(a, ram_u16(a + 2));
    if (item & 0x8000) {
        uint32_t st = member_stats();
        uint8_t dmg = ram_u8(RAM_PICKED_ITEM + 8), def = ram_u8(RAM_PICKED_ITEM + 9);
        ram_w16(st + 0x36, (uint16_t)(ram_u16(st + 0x36) - dmg));
        ram_w16(st + 0x5C, (uint16_t)(ram_u16(st + 0x5C) - dmg));
        ram_w16(st + 0x38, (uint16_t)(ram_u16(st + 0x38) - def));
        ram_w16(st + 0x5E, (uint16_t)(ram_u16(st + 0x5E) - def));
        ram_w8(st + 0x24, (uint8_t)(ram_u8(st + 0x24) - ram_u8(RAM_PICKED_ITEM + 0xA)));
    }
    set_routine(0x148);
    ram_w32(RAM_MONEY_OWNED, ram_u32(RAM_MONEY_OWNED) + ram_u16(RAM_PICKED_PRICE) / 2u);
    update_money();
}

static void st_close_page1_prep(void) { prepare_close(ROM_Win_ShopCharInventory1, BUF_INV1); } /* loc_B198 */
static void st_close_page2_prep(void) { prepare_close(ROM_Win_ShopCharInventory2, BUF_INV2); } /* loc_B656 */
static void st_close_page3_prep(void) { prepare_close(ROM_Win_ShopCharInventory3, BUF_INV3); } /* loc_B620 */
static void st_close_to_page1(void)   { Win_CloseStepOver(BUF_INV1 + 0x20); }   /* loc_B67E */
static void st_close_to_page2(void)   { Win_CloseStepOver(BUF_INV2 + 0x20); }   /* loc_B648 */
static void st_page3_to_page1(void)   { set_routine(0x278); st_close_page2_prep(); } /* loc_B650 */
static void st_to_sell_again(void)    { set_routine(0x174); }   /* loc_B686 */
static void st_to_page1_close(void)   { set_routine(0x12C); }   /* loc_B68E */
static void st_cant_sell(void)        { Win_ShowMessage(TXT_CANT_SELL); }   /* loc_B696 */

static void st_cant_sell_wait(void)   /* loc_B6AC */
{
    if (!ram_u8(RAM_JOYPAD_HELD_1))
        return;
    if (g_settings.qol_shop_remember)
        set_routine(0x150);   /* the port: close the message, stay in the bag */
    else
        back_to_page(0x12C, 0x244, 0x23C);
}

/* The bag again after a sale: close the second and third pages if they
 * were open, then "sell what?" and the first page, redrawn. */
static void remember_sell(void)
{
    uint16_t page = ram_u16(ST_PAGE);
    ram_w16(ST_PAGE, 0);
    set_routine(page == 8 ? 0x294 : page == 4 ? 0x29C : 0xE8);
}

static void st_rs_to_bag(void)   { set_routine(0xE8); }
static void st_rb_buy_what(void) { Win_ShowMessage(TXT_BUY_WHAT); }
static void st_rb_to_goods(void) { set_routine(0x30); }

static void st_has_nothing(void)   /* loc_B78E */
{
    ram_w32(RAM_CHAR_NAME_SAVED, member_stats() + 0x27);
    Win_ShowMessage(TXT_HAS_NOTHING);
}

static void st_has_nothing_wait(void)   /* loc_B7BC */
{
    if (pressed() & (PAD_A | PAD_B | PAD_C)) {
        PlaySelectionSound();
        set_routine(0x17C);
    }
}

/* ---- the table (loc_A574) --------------------------------------------------- */

typedef void (*StoreStep)(void);

static const StoreStep k_steps[] = {
    /* $000 */ st_message, st_open_message, st_choice, st_open_choice,
    /* $010 */ st_meseta, st_open_meseta, st_choice_cursor, st_choice_input,
    /* $020 */ st_close_msg_prep, st_close, st_buy_or_sell, st_open_message,
    /* $030 */ st_goods, st_open_goods, st_goods_cursor, st_pick_goods,
    /* $040 */ st_close_msg_prep, st_close, st_buy_for_whom, st_open_message,
    /* $050 */ st_party, st_open_party, st_party_cursor, st_pick_member,
    /* $060 */ st_close_msg_prep, st_close, st_buy, st_close_choice_prep,
    /* $070 */ st_close, st_anything_else, st_open_message, st_yes_no,
    /* $080 */ st_open_choice, st_choice_cursor, st_choice_input, st_again_first,
    /* $090 */ st_close_goods_prep, st_close, st_close_party_prep, st_close,
    /* $0A0 */ st_close_choice_prep, st_close, st_close_msg_prep, st_close,
    /* $0B0 */ st_greeting, st_open_message, st_buy_sell_words, st_open_choice,
    /* $0C0 */ st_to_choice, st_wait_b_leave, st_wait_b_leave, st_open_message,
    /* $0D0 */ st_party, st_open_party, st_party_cursor, st_pick_member,
    /* $0E0 */ st_close_msg_prep, st_close, st_sell_whose_2, st_open_message,
    /* $0F0 */ st_page1, st_open_page1, st_goods_cursor, st_pick_page1,
    /* $100 */ st_close_msg_prep, st_close, st_close_choice_prep, st_close,
    /* $110 */ st_sell_price, st_open_message, st_yes_no, st_open_choice,
    /* $120 */ st_choice_cursor, st_yes_no_input, st_sell, st_close_page1_prep,
    /* $130 */ st_close, st_close_party_prep, st_close, st_close_msg_prep,
    /* $140 */ st_close, st_sell_whose, st_close_choice_prep, st_close,
    /* $150 */ st_close_msg_prep, st_close, st_anything_else, st_open_message,
    /* $160 */ st_yes_no, st_open_choice, st_choice_cursor, st_choice_input,
    /* $170 */ st_again, st_close_page1_prep, st_close, st_close_party_prep,
    /* $180 */ st_close, st_to_greeting, st_wait_b_leave, st_wait_b_leave,
    /* $190 */ st_close_msg_prep, st_close, st_not_enough, st_open_message,
    /* $1A0 */ st_wait_next, st_close_goods_prep, st_close, st_to_greeting,
    /* $1B0 */ st_close_msg_prep, st_close, st_bag_full, st_open_message,
    /* $1C0 */ st_wait_next, st_close_party_prep, st_close, st_to_goods,
    /* $1D0 */ st_close_msg_prep, st_close, st_close_choice_prep, st_close,
    /* $1E0 */ st_cant_equip, st_open_message, st_yes_no, st_open_choice,
    /* $1F0 */ st_choice_cursor, st_yes_no_input, st_buy_anyway_answer, st_close_msg_prep,
    /* $200 */ st_close, st_buy_anyway, st_page2, st_open_page2,
    /* $210 */ st_page2_cursor, st_pick_page2, st_page3, st_open_page3,
    /* $220 */ st_page3_cursor, st_pick_page3, st_close_page3_prep, st_close_to_page2,
    /* $230 */ st_close_page2_prep, st_close_to_page1, st_to_sell_again, st_close_page3_prep,
    /* $240 */ st_close_to_page2, st_close_page2_prep, st_close_to_page1, st_to_page1_close,
    /* $250 */ st_close_msg_prep, st_close, st_cant_sell, st_open_message,
    /* $260 */ st_cant_sell_wait, st_close_msg_prep, st_close, st_has_nothing,
    /* $270 */ st_open_message, st_has_nothing_wait, st_close_page2_prep, st_close_to_page1,
    /* $280 */ st_redo_page1, st_close_page3_prep, st_close_to_page2, st_page3_to_page1,
    /* the port's Remember shop choice: */
    /* $290 */ st_rs_to_bag, st_close_page3_prep, st_close_to_page2, st_close_page2_prep,
    /* $2A0 */ st_close_to_page1, st_rs_to_bag, st_close_party_prep, st_close,
    /* $2B0 */ st_rb_buy_what, st_open_message, st_rb_to_goods,
};

/* ---- the inn (Store_Inn, loc_C22C) -------------------------------------------- */

#define TXT_INN_PRICE      0x03E0BBu
#define TXT_INN_NO_MONEY   0x03E0E0u
#define TXT_INN_SAVE       0x03E0F5u
#define TXT_INN_MORNING    0x03E10Cu
#define TXT_INN_OVERWRITE  0x03E2F7u
#define TXT_INN_SAVED_1    0x03E322u
#define RAM_MISC_NAME_SAVED_4 0xFFFFD4A8u
#define INN_FILE_NAME_1    WV(0x64)
#define FG_INN_MESETA      0xFFFF21B2u
#define NO_FILE            8

static uint32_t inn_price(void) { return (ram_u16(RAM_PARTY_MEMBERS_NUM) + 1u) * 5u; }

static void inn_price_msg(void)   /* loc_C33C */
{
    ram_w32(RAM_MISC_NAME_SAVED_2, inn_price());
    Win_ShowMessage(TXT_INN_PRICE);
}

static void inn_text(uint32_t text)   /* loc_C33C, then another text */
{
    inn_price_msg();
    Win_SetupText(text, BUF_MESSAGE + 0x36, 0x8000);
}

static void inn_not_enough(void) { inn_text(TXT_INN_NO_MONEY); }     /* loc_C396 */
static void inn_save_q(void)     { inn_text(TXT_INN_SAVE); }         /* loc_C3AA */
static void inn_morning(void)    { inn_text(TXT_INN_MORNING); }      /* loc_C41C */
/* loc_C432. The game's text offers position 1 or 2; the port has seven. */
static void inn_which_file(void)
{
    inn_price_msg();
    Win_SetupTextString("In which position do you\nwish to save your game?", BUF_MESSAGE + 0x36, 0x8000);
}

static void inn_answer(void)   /* loc_C64A */
{
    if (ram_u8(ST_ANSWER) == 0)
        next();
    else
        leave();
}

static void inn_pay(void)   /* loc_C366 */
{
    uint32_t money = ram_u32(RAM_MONEY_OWNED);
    if (money < inn_price()) {
        next();
        return;
    }
    set_routine(0x4C);
    ram_w32(RAM_MONEY_OWNED, money - inn_price());
    Win_DrawNumber(FG_INN_MESETA, ram_u32(RAM_MONEY_OWNED), 10, 0x8000);   /* loc_C714 */
    dma_queue_add_vram(RAM_MAP_LAYOUT_FG, 0x00000003u /* $C000 */, 0x0E00);
}

static void inn_wait_leave(void)   /* loc_C6A0 */
{
    if (pressed() & (PAD_A | PAD_B | PAD_C)) {
        PlaySelectionSound();
        leave();
    }
}

static void inn_save_answer(void)   /* loc_C3BE */
{
    if (ram_u8(ST_ANSWER) == 0)
        set_routine(0xA0);
    else
        next();
}

static void inn_fade_out(void) { next(); ProcessFadeOut(); }   /* loc_C3DC */
static void inn_fade_in(void)  { next(); ProcessFadeIn(); }    /* loc_C414 */

static void inn_rest(void)   /* loc_C3E4: the living, unpoisoned, wake up well */
{
    for (uint32_t i = 0; i <= ram_u16(RAM_PARTY_MEMBERS_NUM); i++) {
        uint32_t st = RAM_CHAR_STATS + i * 0x80;
        if (ram_u16(st + 0x32) == 0 || ram_btst(st + 1, 6))
            continue;
        ram_w16(st + 0x32, ram_u16(st + 0x2E));
        ram_w16(st + 0x34, ram_u16(st + 0x30));
    }
    next();
}

/* loc_11B88, for one file: its leader's name and level, as name 0 and
 * number 0 of the texts. */
static void read_save_name(int file)
{
    ram_w32(RAM_CHAR_NAME_SAVED, INN_FILE_NAME_1);
    SaveReadBytes(SaveFileAddress(file) + 0x28, INN_FILE_NAME_1, 7);
    ram_w32(RAM_MISC_NAME_SAVED_2, bus_read8(SaveFileAddress(file) + 0x7A));
}

/* The port's file list is wider and taller than the game's, over the
 * meseta box and the shopkeeper: what it covers is kept, and put back at
 * once when it closes. */
static uint8_t s_list_under[FILE_LIST_BYTES];

static void list_under(bool restore)
{
    FileListAttributes();
    uint32_t layout = ram_u32(WV_LAYOUT_PTR);
    int width = ram_u16(WV_WIDTH), rows = ram_u16(WV_HEIGHT);
    for (int r = 0; r < rows; r++)
        for (int b = 0; b < width; b++) {
            uint32_t a = layout + (uint32_t)(r * PLANE_ROW_BYTES + b);
            if (restore)
                ram_w8(a, s_list_under[r * width + b]);
            else
                s_list_under[r * width + b] = ram_u8(a);
        }
    if (restore)
        Win_UploadRows(layout);
}

static bool file_in_use(int slot)
{
    return SaveSlotHeaderValid(slot) && SaveSlotChecksumValid(slot);
}

static void inn_files(void)   /* loc_C448 */
{
    list_under(false);
    FileListBuild(BUF_PARTY);   /* over the inventory buffers, unused at an inn */
    next();
}

static void inn_clear_timer(void) { ram_w16(WV_TIMER, 0); next(); }   /* loc_C4CE */

static void inn_pick_file(void)   /* loc_11776 */
{
    uint8_t pad = pressed();
    int s = ram_u8(WV_SELECTION);
    if (pad & PAD_B) {
        PlaySelectionSound();
        ram_w16(ST_ITEM, NO_FILE);
        next();
        return;
    }
    uint32_t layout = ram_u32(WV_LAYOUT_PTR);
    if (pad & (PAD_A | PAD_C)) {
        PlaySelectionSound();
        ram_w16(ST_ITEM, (uint16_t)s);
        Win_CursorOn(s / 2 + 1);
        next();
        Win_UploadRows(layout);
        return;
    }
    if (pad & (PAD_UP | PAD_DOWN)) {
        Win_CursorOff(s / 2 + 1);
        int last = (Tweaks_SaveFiles() - 1) * 4;
        if (pad & PAD_DOWN)
            s = s + 4 > last ? 0 : s + 4;
        else
            s = s - 4 < 0 ? last : s - 4;
        ram_w8(WV_SELECTION, (uint8_t)s);
        ram_w8(WV_TIMER, 0);
    } else {
        ram_w8(WV_TIMER, (uint8_t)((ram_u8(WV_TIMER) + 1) & 7));
        if (ram_u8(WV_TIMER) != 0)
            return;
    }
    Win_CursorToggle(s / 2 + 1);
    Win_UploadRows(layout);
}

static int chosen_file(void) { return ram_u16(ST_ITEM) / 4; }

static void inn_check_file(void)   /* loc_C4D8: ask before writing over a game */
{
    if (ram_u16(ST_ITEM) == NO_FILE || !file_in_use(chosen_file()))
        set_routine(0xF0);
    else
        next();
}

static void inn_overwrite_q(void)   /* loc_C50E */
{
    if (ram_u16(ST_ITEM) == NO_FILE) {
        set_routine(0x78);
        return;
    }
    Win_PrepareMessage();
    ram_w32(RAM_MISC_NAME_SAVED_2, (uint32_t)chosen_file() + 1);
    Win_SetupText(TXT_INN_OVERWRITE, BUF_MESSAGE + 0x36, 0x8000);
}

static void inn_close_files_prep(void)   /* loc_11818, and its closing steps */
{
    list_under(true);
    set_routine(0xF8);
}

static void inn_save(void)   /* loc_C542 */
{
    if (ram_u16(ST_ITEM) == NO_FILE || ram_u8(ST_ANSWER) != 0) {
        set_routine(0x78);   /* sleep without saving */
        return;
    }
    inn_rest();
    SaveSlotSave(chosen_file());
}

static void inn_saved(void)   /* loc_C570 */
{
    Win_PrepareMessage();
    read_save_name(chosen_file());
    ram_w32(RAM_MISC_NAME_SAVED_4, (uint32_t)chosen_file() + 1);
    Win_SetupText(TXT_INN_SAVED_1, BUF_MESSAGE + 0x36, 0x8000);   /* the one naming game 0 */
}

static void inn_saved_wait(void)   /* loc_C5A2 */
{
    if (pressed() & (PAD_A | PAD_C)) {
        PlaySelectionSound();
        set_routine(0x78);
    }
}

static const StoreStep k_inn_steps[] = {
    /* $000 */ inn_price_msg, st_open_message, st_yes_no, st_open_choice,
    /* $010 */ st_meseta, st_open_meseta, st_choice_cursor, st_choice_input,
    /* $020 */ inn_answer, st_close_choice_prep, st_close, st_close_msg_prep,
    /* $030 */ st_close, inn_pay, st_close_msg_prep, st_close,
    /* $040 */ inn_not_enough, st_open_message, inn_wait_leave, st_close_choice_prep,
    /* $050 */ st_close, st_close_msg_prep, st_close, inn_save_q,
    /* $060 */ st_open_message, st_yes_no, st_open_choice, st_choice_cursor,
    /* $070 */ st_yes_no_input, inn_save_answer, st_close_choice_prep, st_close,
    /* $080 */ st_close_msg_prep, st_close, inn_fade_out, inn_rest,
    /* $090 */ inn_fade_in, inn_morning, st_open_message, inn_wait_leave,
    /* $0A0 */ st_close_choice_prep, st_close, st_close_msg_prep, st_close,
    /* $0B0 */ inn_which_file, st_open_message, inn_files, st_open_party,
    /* $0C0 */ inn_clear_timer, inn_pick_file, inn_check_file, st_close_msg_prep,
    /* $0D0 */ st_close, inn_overwrite_q, st_open_message, st_yes_no,
    /* $0E0 */ st_open_choice, st_choice_cursor, st_yes_no_input, inn_clear_timer,
    /* $0F0 */ inn_close_files_prep, st_close, st_close_msg_prep, st_close,
    /* $100 */ inn_save, inn_saved, st_open_message, inn_saved_wait,
};

/* ---- the clinic and the church (Store_Clinic, Store_Church) ---------------------
 * Same steps for both: pick a member; the clinic cures poison for 5
 * meseta, the church brings the dead back for 50. */

typedef struct HealerTexts {
    uint32_t greeting, nothing_wrong, offer, no_money;
    uint32_t price;
    int status_bit;   /* stats byte 1: 6 poisoned, 7 dead */
} HealerTexts;

static const HealerTexts k_clinic = { 0x03DE4Cu, 0x03E123u, 0x03E13Du, 0x03E15Cu, 5, 6 };
static const HealerTexts k_church = { 0x03DE62u, 0x03E1C4u, 0x03E1E2u, 0x03E185u, 50, 7 };
#define TXT_HEALER_THANKS 0x03E19Fu

static const HealerTexts *healer(void) { return shop_kind() == 3 ? &k_clinic : &k_church; }

static void heal_greeting(void)   /* loc_C03E, loc_BEEA */
{
    ram_w32(RAM_MISC_NAME_SAVED_2, healer()->price);
    Win_ShowMessage(healer()->greeting);
}

static void heal_pick_member(void)   /* loc_C05C: B leaves */
{
    uint8_t pad = pressed();
    if (pad & PAD_B) {
        PlaySelectionSound();
        leave();
        return;
    }
    if (pad & (PAD_A | PAD_C)) {   /* loc_C0F6 */
        PlaySelectionSound();
        ram_w8(ST_MEMBER, (uint8_t)sel());
        next();
        cursor_on(sel(), FG_PARTY);
        return;
    }
    int last = ram_u16(RAM_PARTY_MEMBERS_NUM);
    int s = sel();
    if (last == 0)
        pad &= (uint8_t)~(PAD_UP | PAD_DOWN);
    move_cursor(pad, s - 1 < 0 ? last : s - 1, s + 1 > last ? 0 : s + 1, FG_PARTY);
}

static void heal_check(void)   /* loc_C122, loc_BF08 */
{
    uint32_t st = member_stats();
    if (ram_btst(st + 1, healer()->status_bit)) {
        set_routine(0x38);
        return;
    }
    ram_w32(RAM_CHAR_NAME_SAVED, st + 0x27);
    next();
}

static void heal_nothing_wrong(void) { Win_ShowMessage(healer()->nothing_wrong); }   /* loc_C14E, loc_BF34 */
static void heal_offer(void)         { Win_ShowMessage(healer()->offer); }           /* loc_C164, loc_BF4A */
static void heal_no_money(void)      { Win_ShowMessage(healer()->no_money); }        /* loc_C1D0, loc_C1BA */
static void heal_thanks(void)        { Win_ShowMessage(TXT_HEALER_THANKS); }         /* loc_C200 */

static void heal_pay(void)   /* loc_C196, loc_BF60 */
{
    uint32_t money = ram_u32(RAM_MONEY_OWNED);
    if (money < healer()->price) {
        next();
        return;
    }
    set_routine(0x6C);
    ram_w32(RAM_MONEY_OWNED, money - healer()->price);
    Win_DrawNumber(FG_INN_MESETA, ram_u32(RAM_MONEY_OWNED), 10, 0x8000);   /* loc_C714 */
    dma_queue_add_vram(RAM_MAP_LAYOUT_FG, 0x00000003u /* $C000 */, 0x0E00);
}

static void heal_do(void)   /* loc_C1E6 (cure), loc_BF84 (revive) */
{
    uint32_t st = member_stats();
    ram_bclr(st + 1, healer()->status_bit);
    if (healer()->status_bit == 7)
        ram_w16(st + 0x32, ram_u16(st + 0x2E));
    next();
}

static const StoreStep k_healer_steps[] = {
    /* $000 */ heal_greeting, st_open_message, st_meseta, st_open_meseta,
    /* $010 */ st_party, st_open_party, st_party_cursor, heal_pick_member,
    /* $020 */ st_close_msg_prep, st_close, heal_check, heal_nothing_wrong,
    /* $030 */ st_open_message, inn_wait_leave, heal_offer, st_open_message,
    /* $040 */ st_yes_no, st_open_choice, st_choice_cursor, st_choice_input,
    /* $050 */ inn_answer, heal_pay, st_close_msg_prep, st_close,
    /* $060 */ heal_no_money, st_open_message, inn_wait_leave, heal_do,
    /* $070 */ st_close_msg_prep, st_close, heal_thanks, st_open_message,
    /* $080 */ inn_wait_leave,
};

/* ---- the technique store (Store_TechDistributor, loc_BAE4) ---------------------
 * For 10 meseta a technique user shares out again the levels of one group
 * of four techniques (attack, order, healing, time). The four sit in a
 * 2x2 box: left/right moves a column boundary (the techniques' levels),
 * up/down a row boundary (their bonuses), so the total never changes.
 * A or C keeps the new shares, B leaves without paying. */

#define TECH_STORE_PRICE  10
#define TXT_TECH_GREETING 0x03DE8Au
#define TXT_TECH_NO_MONEY 0x03E22Cu
#define TXT_TECH_WHOSE    0x03E255u
#define TXT_TECH_CANT     0x03E282u   /* "<name> can't use techniques" */
#define TXT_TECH_WHICH    0x03E29Fu
#define TXT_TECH_THANKS   0x03E2B1u
#define ADDR_TechGroupNames 0x03DD82u   /* 4 self-relative offsets */
#define NON_TECH_USERS    0x41          /* CharID_NonTechUsers_Mask */
#define ST_GROUP          WV(0x1C)      /* byte: group picked */
#define ST_GROUP_LAST     WV(0x24)      /* byte: last group in the list */
#define FG_TECH_BOX       0xFFFF231Eu
#define FG_TECH_FRAME     0xFFFF2604u
#define FG_TECH_NAMES     0xFFFF268Au
#define ADDR_Obj_TechDistributor 0x00C726u
#define DIST_SHARES       0x30          /* 8 bytes: level, bonus of each technique */
#define DIST_TARGET       0x38          /* long: where they go back */

static void tech_greeting(void)   /* loc_BBBA */
{
    ram_w32(RAM_MISC_NAME_SAVED_2, TECH_STORE_PRICE);
    Win_ShowMessage(TXT_TECH_GREETING);
}

static void tech_answer(void)   /* loc_C17A */
{
    if (ram_u8(ST_ANSWER) == 0)
        next();
    else
        leave();
}

static void tech_check_money(void)   /* loc_BBD8 */
{
    if (ram_u32(RAM_MONEY_OWNED) < TECH_STORE_PRICE)
        next();
    else
        set_routine(0x44);
}

static void tech_no_money(void) { inn_text(TXT_TECH_NO_MONEY); }   /* loc_BBF2 */
static void tech_whose(void)    { inn_text(TXT_TECH_WHOSE); }      /* loc_BC08 */
static void tech_cant(void)     { inn_text(TXT_TECH_CANT); }       /* loc_BC4C */
static void tech_which(void)    { inn_text(TXT_TECH_WHICH); }      /* loc_BC62 */
static void tech_thanks(void)   { inn_text(TXT_TECH_THANKS); }     /* loc_BE3A */

static uint32_t member_techs(void)
{
    return RAM_CHAR_TECHS + (uint32_t)ram_u8(ST_MEMBER) * 0x20;
}

static void tech_check_user(void)   /* loc_BC1E */
{
    uint32_t st = member_stats();
    if (ram_u8(st + 0x3E) & NON_TECH_USERS) {
        ram_w32(RAM_CHAR_NAME_SAVED, st + 0x27);
        next();
    } else {
        set_routine(0x74);
    }
}

/* loc_BC78: the groups the member has techniques in; their offsets go to
 * the shop item list. */
static void tech_groups(void)
{
    prepare(ROM_Win_ShopInventory, BUF_GOODS);
    uint32_t techs = member_techs();
    int last = -1;
    uint32_t at = BUF_GOODS + 0x26;
    for (uint32_t g = 0; g < 4; g++) {
        if (!ram_u16(techs + g * 8))
            continue;
        uint32_t e = ADDR_TechGroupNames + g * 2;
        Win_SetupText(e + bus_read16(e), at, 0x8000);
        at += 0x48;
        last++;
        ram_w16(RAM_SHOP_ITEMS + (uint32_t)last * 2, (uint16_t)(g * 8));
    }
    ram_w8(ST_GROUP_LAST, (uint8_t)last);
}

static void tech_pick_group(void)   /* loc_BCE6 */
{
    uint8_t pad = pressed();
    if (pad & PAD_B) {
        PlaySelectionSound();
        leave();
        return;
    }
    if (pad & (PAD_A | PAD_C)) {   /* loc_BD86 */
        PlaySelectionSound();
        next();
        ram_w8(ST_GROUP, (uint8_t)sel());
        cursor_on(sel(), FG_LIST);
        return;
    }
    int last = ram_u8(ST_GROUP_LAST);
    int s = sel();
    if (last == 0)
        pad &= (uint8_t)~(PAD_UP | PAD_DOWN);
    move_cursor(pad, s - 1 < 0 ? last : s - 1, s + 1 > last ? 0 : s + 1, FG_LIST);
}

/* loc_C852: the box, split where the shares say. Row 0 and the last row
 * show the column boundary, the side tiles the row boundary. */
static void draw_share_box(uint32_t shares)
{
    unsigned left = ram_u8(shares + 0), right = ram_u8(shares + 2);
    unsigned top = ram_u8(shares + 1), bottom = ram_u8(shares + 5);
    unsigned inner = left + right >= 2 ? left + right - 2 : 0;
    uint32_t row = FG_TECH_BOX, a = row;
    for (unsigned i = 0; i < left; i++, a += 2)  ram_w16(a, 0x4401);
    for (unsigned i = 0; i < right; i++, a += 2) ram_w16(a, 0x4402);
    for (unsigned half = 0; half < 2; half++) {
        unsigned rows = half ? bottom : top;
        uint16_t l = half ? 0x4403 : 0x4401, r = half ? 0x4404 : 0x4402;
        for (unsigned y = 1; y < rows; y++) {
            row += 0x80;
            a = row;
            ram_w16(a, l);
            a += 2;
            for (unsigned i = 0; i < inner; i++, a += 2)
                ram_w16(a, 0);
            ram_w16(a, r);
        }
    }
    row += 0x80;
    a = row;
    for (unsigned i = 0; i < left; i++, a += 2)  ram_w16(a, 0x4403);
    for (unsigned i = 0; i < right; i++, a += 2) ram_w16(a, 0x4404);
}

/* loc_C970: the frame around the box (12 x 10 cells). */
static void draw_share_frame(void)
{
    uint32_t a = FG_TECH_FRAME;
    ram_w16(a, 0x8096);
    for (int i = 1; i <= 10; i++) ram_w16(a + (uint32_t)i * 2, 0x8097);
    ram_w16(a + 22, 0x8896);
    for (int y = 0; y < 8; y++) {
        a += 0x80;
        ram_w16(a, 0x8098);
        ram_w16(a + 0x16, 0x8898);
    }
    a += 0x80;
    ram_w16(a, 0x8099);
    for (int i = 1; i <= 10; i++) ram_w16(a + (uint32_t)i * 2, 0x809A);
    ram_w16(a + 22, 0x8899);
}

static void st_upload_plane_a(void) { dma_queue_add_vram(RAM_MAP_LAYOUT_FG, 0x00000003u /* $C000 */, 0x0E00); }

/* loc_C8F4: frame, box, and the four techniques' names, each beside the
 * colour of its corner. */
static void draw_distributor(uint32_t shares)
{
    draw_share_frame();
    draw_share_box(shares);
    uint16_t group = ram_u16(RAM_SHOP_ITEMS + (uint32_t)ram_u8(ST_GROUP) * 2);
    uint32_t name = ADDR_TechniqueData + (uint32_t)group * 8;
    uint32_t at = FG_TECH_NAMES;
    uint16_t width = ram_u16(WV_WIDTH), chars = ram_u16(WV_CHARS_PER_LINE);
    ram_w16(WV_CHARS_PER_LINE, 8);
    ram_w16(WV_WIDTH, 0x80);
    for (unsigned i = 0; i < 4; i++, name += 0x10, at += 0x100) {
        ram_w32(at - 4, 0x801F801Fu);
        ram_w16(at + 0x7C, (uint16_t)(0x4401 + i));
        ram_w16(at + 0x7E, 0x0013);
        Win_SetupText(name, at, 0x8000);
    }
    ram_w16(WV_WIDTH, width);
    ram_w16(WV_CHARS_PER_LINE, chars);
    st_upload_plane_a();
}

static void tech_open_distributor(void)   /* loc_BDB2 */
{
    EmptyTertiaryObjTable();
    uint32_t group = member_techs() + ram_u16(RAM_SHOP_ITEMS + (uint32_t)ram_u8(ST_GROUP) * 2);
    uint32_t o = RAM_TERTIARY_OBJ_TABLE;
    ram_w32(o, 0);
    ram_w16(o, 0xC000);
    ram_w32(o + OBJ_UPDATE_ADDR, ADDR_Obj_TechDistributor);
    for (uint32_t i = 0; i < 8; i++)
        ram_w8(o + DIST_SHARES + i, ram_u8(group + i));
    ram_w32(o + DIST_TARGET, group);
    draw_distributor(group);
    next();
}

static void tech_distribute(void)   /* loc_BE00 */
{
    if (pressed() & PAD_B) {
        PlaySelectionSound();
        ram_w16(RAM_TERTIARY_OBJ_TABLE, 0);
        leave();
        return;
    }
    if (!ram_u16(RAM_TERTIARY_OBJ_TABLE)) {   /* kept: pay */
        ram_w32(RAM_MONEY_OWNED, ram_u32(RAM_MONEY_OWNED) - TECH_STORE_PRICE);
        next();
        Win_DrawNumber(FG_INN_MESETA, ram_u32(RAM_MONEY_OWNED), 10, 0x8000);   /* loc_C714 */
        st_upload_plane_a();
        return;
    }
    RunTertiaryObjs();
    BuildSprites();
}

/* loc_C828: the cursor sits on the box's inner corner. */
static void distributor_cursor(uint32_t o)
{
    ram_w16(o + OBJ_SPRITE_X_POS, (uint16_t)(ram_u16(o + OBJ_X_POS) + ram_u8(o + DIST_SHARES + 0) * 8));
    ram_w16(o + OBJ_SPRITE_Y_POS, (uint16_t)(ram_u16(o + OBJ_Y_POS) + ram_u8(o + DIST_SHARES + 1) * 8));
    Obj_LoadSprite(o);
}

/* Moves one share from technique `from` to `to` (byte offsets in the
 * shares) and keeps the box a box; false if `from` would reach 0. */
static bool shift(uint32_t sh, int from, int from2, int to, int to2)
{
    uint8_t v = ram_u8(sh + (uint32_t)from);
    if ((int8_t)(v - 1) <= 0)
        return false;
    ram_w8(sh + (uint32_t)from, (uint8_t)(v - 1));
    ram_w8(sh + (uint32_t)from2, (uint8_t)(ram_u8(sh + (uint32_t)from2) - 1));
    ram_w8(sh + (uint32_t)to, (uint8_t)(ram_u8(sh + (uint32_t)to) + 1));
    ram_w8(sh + (uint32_t)to2, (uint8_t)(ram_u8(sh + (uint32_t)to2) + 1));
    return true;
}

/* loc_C726: the technique store's cursor. */
void Obj_TechDistributor(uint32_t o)
{
    uint32_t sh = o + DIST_SHARES;
    if (ram_u16(o + OBJ_ROUTINE) == 0) {   /* loc_C736 */
        ram_w16(o + OBJ_FRAME_COUNTER, 0);
        ram_w16(o + OBJ_SPRITE_TYPE, 0);
        ram_w32(o + OBJ_MAPPINGS, 0x03DD7Cu);
        ram_w16(o + OBJ_ART_TILE, 0x2000);
        ram_w16(o + OBJ_X_POS, 0xF8);
        ram_w16(o + OBJ_Y_POS, 0xB0);
        ram_w16(o + OBJ_ROUTINE, 4);
        distributor_cursor(o);
        return;
    }
    ram_w8(o + OBJ_FRAME_COUNTER, (uint8_t)(ram_u8(o + OBJ_FRAME_COUNTER) + 1));
    uint8_t pad = pressed();
    if (pad & (PAD_A | PAD_C)) {   /* keep the new shares */
        PlaySelectionSound();
        uint32_t to = ram_u32(o + DIST_TARGET);
        for (uint32_t i = 0; i < 8; i++)
            ram_w8(to + i, ram_u8(sh + i));
        ram_w16(o, 0);
        Obj_LoadSprite(o);
        return;
    }
    bool moved = ((pad & PAD_UP)    && shift(sh, 1, 3, 5, 7))
              || ((pad & PAD_DOWN)  && shift(sh, 5, 7, 1, 3))
              || ((pad & PAD_RIGHT) && shift(sh, 2, 6, 0, 4))
              || ((pad & PAD_LEFT)  && shift(sh, 0, 4, 2, 6));
    if (moved) {
        ram_w8(o + OBJ_FRAME_COUNTER, 0);
        draw_share_box(sh);
        distributor_cursor(o);
        st_upload_plane_a();
        return;
    }
    if (!(ram_u8(o + OBJ_FRAME_COUNTER) & 8))   /* blinks */
        Obj_LoadSprite(o);
}

static const StoreStep k_tech_steps[] = {
    /* $000 */ tech_greeting, st_open_message, st_yes_no, st_open_choice,
    /* $010 */ st_meseta, st_open_meseta, st_choice_cursor, st_choice_input,
    /* $020 */ tech_answer, st_close_choice_prep, st_close, st_close_msg_prep,
    /* $030 */ st_close, tech_check_money, tech_no_money, st_open_message,
    /* $040 */ inn_wait_leave, tech_whose, st_open_message, st_party,
    /* $050 */ st_open_party, st_party_cursor, heal_pick_member, st_close_msg_prep,
    /* $060 */ st_close, tech_check_user, tech_cant, st_open_message,
    /* $070 */ inn_wait_leave, tech_which, st_open_message, tech_groups,
    /* $080 */ st_open_goods, st_goods_cursor, tech_pick_group, st_close_goods_prep,
    /* $090 */ st_close, st_close_party_prep, st_close, st_close_msg_prep,
    /* $0A0 */ st_close, inn_fade_out, tech_open_distributor, inn_fade_in,
    /* $0B0 */ tech_distribute, tech_thanks, st_open_message, inn_wait_leave,
};

/* ---- the fortune teller (Store_Fortune, loc_C5D0) ------------------------------ */

#define FORTUNE_PRICE        10
#define TXT_FORTUNE_GREETING 0x03DEB2u
#define TXT_FORTUNE_NO_MONEY 0x03E060u
#define TXT_FORTUNE_BYE      0x03E08Eu
#define SCRIPT_FORTUNE       0x027430u   /* loc_27430: the fortune itself */

static void fortune_greeting(void)   /* loc_C62C */
{
    ram_w32(RAM_MISC_NAME_SAVED_2, FORTUNE_PRICE);
    Win_ShowMessage(TXT_FORTUNE_GREETING);
}

static void fortune_pay(void)   /* loc_C666 */
{
    uint32_t money = ram_u32(RAM_MONEY_OWNED);
    if (money < FORTUNE_PRICE) {
        next();
        return;
    }
    set_routine(0x3C);
    ram_w32(RAM_MONEY_OWNED, money - FORTUNE_PRICE);
    Win_DrawNumber(FG_INN_MESETA, ram_u32(RAM_MONEY_OWNED), 10, 0x8000);   /* loc_C714 */
    dma_queue_add_vram(RAM_MAP_LAYOUT_FG, 0x00000003u /* $C000 */, 0x0E00);
}

static void fortune_no_money(void) { Win_ShowMessage(TXT_FORTUNE_NO_MONEY); }   /* loc_C68A */

static void fortune_tell(void)   /* loc_C6B6: the script runs in the message box */
{
    ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)(SCRIPT_FORTUNE - ADDR_GameScript));
    uint16_t r = routine();
    uint16_t cx = ram_u16(0xFFFFD216u), cy = ram_u16(0xFFFFD21Cu), w = ram_u16(0xFFFFD20Au);
    ram_w16(0xFFFFD216u, 0xFFFD);
    ram_w16(0xFFFFD21Cu, 0);
    ram_w16(0xFFFFD20Au, 0x40);
    MainGame_GameScript();
    ram_w16(0xFFFFD20Au, w);
    ram_w16(0xFFFFD21Cu, cy);
    ram_w16(0xFFFFD216u, cx);
    set_routine((uint16_t)(r + 4));
}

static void fortune_bye(void)   /* loc_C6F6 */
{
    Win_PrepareMessage();
    Win_BuildFrame(BUF_MESSAGE);
    Win_SetupText(TXT_FORTUNE_BYE, BUF_MESSAGE + 0x36, 0x8000);
}

static const StoreStep k_fortune_steps[] = {
    /* $000 */ fortune_greeting, st_open_message, st_yes_no, st_open_choice,
    /* $010 */ st_meseta, st_open_meseta, st_choice_cursor, st_choice_input,
    /* $020 */ inn_answer, fortune_pay, st_close_msg_prep, st_close,
    /* $030 */ fortune_no_money, st_open_message, inn_wait_leave, st_close_choice_prep,
    /* $040 */ st_close, st_close_msg_prep, st_close, fortune_tell,
    /* $050 */ fortune_bye, st_open_message, inn_wait_leave,
};

/* ---- the screen ------------------------------------------------------------------ */

/* loc_B8E4: the shopkeeper's portrait in its frame, and the message, buy /
 * sell and meseta windows ready to open. */
static void draw_store_screen(void)
{
    ClearMapLayouts();
    uint32_t a = 0xFFFF2184u;   /* frame: 9 x 9 cells */
    ram_w16(a, 0x80BC);
    for (int i = 1; i < 8; i++)
        ram_w16(a + (uint32_t)i * 2, 0x80BA);
    ram_w16(a + 16, 0x88BC);
    for (int r = 1; r < 8; r++) {
        ram_w16(a + (uint32_t)r * 0x80, 0x80BB);
        ram_w16(a + (uint32_t)r * 0x80 + 16, 0x88BB);
    }
    a += 8 * 0x80;
    ram_w16(a, 0x90BC);
    for (int i = 1; i < 8; i++)
        ram_w16(a + (uint32_t)i * 2, 0x90BA);
    ram_w16(a + 16, 0x98BC);

    uint32_t map = ADDR_StorePortraits + (uint32_t)(ram_u16(RAM_SCENE_ID) - 0x222);
    map += bus_read16(map);
    bool bytes = bus_read16(map) == 0;   /* 0: one byte per cell, tiles $81xx */
    map += 2;
    for (int r = 0; r < 7; r++) {
        uint32_t row = 0xFFFF2206u + (uint32_t)r * 0x80;
        for (int i = 0; i < 7; i++) {
            uint16_t cell;
            if (bytes)
                cell = (uint16_t)(0x8100 | bus_read8(map++));
            else {
                cell = bus_read16(map);
                map += 2;
            }
            ram_w16(row + (uint32_t)i * 2, cell);
        }
    }

    Win_LoadAttributes(ROM_Win_ShopSystemMsg);
    Win_BuildFrame(BUF_MESSAGE);
    Win_SetupText(greeting(), BUF_MESSAGE + 0x36, 0x8000);
    Win_LoadAttributes(ROM_Win_YesNoBuySell);
    Win_BuildFrame(BUF_CHOICE);
    Win_SetupText(TXT_BUY_SELL, BUF_CHOICE + 0x0E, 0x8000);
    Win_LoadAttributes(ROM_Win_Meseta);
    Win_BuildFrame(BUF_MESETA);
    Win_SetupText(TXT_MESETA, BUF_MESETA + 0x22, 0x8000);
    show_money();
    QueueMapLayoutsToVRAM();
}

static void run_steps(const StoreStep *steps, size_t count)   /* Store_MainLoop, Store_Inn... */
{
    for (;;) {
        WaitVBlankAndGamePause();
        uint16_t r = routine();
        if (r & 0x8000)
            return;
        if (r / 4 < count)
            steps[r / 4]();
        else {
            report_unported("store step", r);
            return;
        }
    }
}

void MainGame_Store(void)
{
    ram_w16(0xFFFFC002u, 4);
    ram_w16(WV_SAVED_ROUTINE, 0);
    ram_w16(WV_TIMER, 0);
    s_wide_party = false;
    set_routine(0);
    ram_w16(ST_SAVED_CAM_X, ram_u16(RAM_CAMERA_X_POS));
    ram_w16(ST_SAVED_CAM_Y, ram_u16(RAM_CAMERA_Y_POS));
    ram_w16(ST_SAVED_CAMX2, ram_u16(RAM_CAMERA_X_POS_COPY));
    ram_w16(ST_SAVED_CAMY2, ram_u16(RAM_CAMERA_Y_POS_COPY));
    ram_w16(ST_SAVED_SCENE, ram_u16(RAM_SCENE_ID));
    ram_w16(RAM_SCENE_ID, bus_read16(ADDR_StoreScenes + shop_kind() * 2));
    ProcessFadeOut();
    VDPDisableDisplay();
    VDPDisableVInterrupt();
    ram_w16(RAM_CAMERA_X_POS, 0);
    ram_w16(RAM_CAMERA_Y_POS, 0);
    ram_w16(RAM_CAMERA_X_POS_COPY, 0);
    ram_w16(RAM_CAMERA_Y_POS_COPY, 0);
    UploadCameraScroll();
    ClearSprites();
    ProcessSceneData();
    draw_store_screen();
    VDPEnableVInterrupt();
    VDPEnableDisplay();
    ProcessFadeIn();

    unsigned kind = shop_kind();
    if (kind <= 2)
        run_steps(k_steps, sizeof(k_steps) / sizeof(k_steps[0]));
    else if (kind == 7)
        run_steps(k_inn_steps, sizeof(k_inn_steps) / sizeof(k_inn_steps[0]));
    else if (kind == 3 || kind == 4)
        run_steps(k_healer_steps, sizeof(k_healer_steps) / sizeof(k_healer_steps[0]));
    else if (kind == 6)
        run_steps(k_fortune_steps, sizeof(k_fortune_steps) / sizeof(k_fortune_steps[0]));
    else if (kind == 5)
        run_steps(k_tech_steps, sizeof(k_tech_steps) / sizeof(k_tech_steps[0]));

    Roster_ShowShopPage(0);
    /* MainGameStore_Exit: back to the field. */
    ram_w16(RAM_SCENE_ID, ram_u16(ST_SAVED_SCENE));
    ProcessFadeOut();
    VDPDisableDisplay();
    VDPDisableVInterrupt();
    ram_w16(RAM_CAMERA_X_POS, ram_u16(ST_SAVED_CAM_X));
    ram_w16(RAM_CAMERA_Y_POS, ram_u16(ST_SAVED_CAM_Y));
    ram_w16(RAM_CAMERA_X_POS_COPY, ram_u16(ST_SAVED_CAMX2));
    ram_w16(RAM_CAMERA_Y_POS_COPY, ram_u16(ST_SAVED_CAMY2));
    UploadCameraScroll();
    ram_w16(WINVARS, 0);
    ProcessSceneData();
    DrawFullMap();
    ram_w8(RAM_JOYPAD_PRESSED_1, 0);
    ram_w16(0xFFFFD02Cu, 0);
    RunPrimaryObjs();
    RunSecondaryObjs();
    BuildSprites();
    VDPEnableVInterrupt();
    VDPEnableDisplay();
    ProcessFadeIn();
}
