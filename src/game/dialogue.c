/*
 * dialogue.c - the field text box that shows the game script (disasm:
 * MainGame_GameScript $A0FE and its routines loc_A1B4 ... loc_A3D2).
 *
 * The script is a list of entries at GameScript + script_offset:
 *   word  offset of another entry to use instead...
 *   byte  ...when this event flag is set (event_flags + n)
 *   byte  event flag to set when this entry is shown
 *   text  (window text codes, $FC at the end)
 * so what people say changes as the story moves on.
 *
 * The box is 26x6 cells, placed over the map relative to the camera. The
 * plane A cells under it are read back from VRAM first ($9A80, a working
 * copy, and $9BB8, kept to restore). The text goes into a framed buffer
 * at $9CF0, and the box opens from the middle outwards by copying columns
 * of that buffer into the working copy, which is uploaded every frame.
 * Two lines show at a time; at a $EC page break the text scrolls up a line
 * after a key press.
 *
 * Unlike the other screens this runs as one blocking call with its own
 * frame loop, the way the original does.
 */
#include "game.h"
#include "rando.h"
#include "window.h"
#include "rom_addresses.h"
#include "tweaks.h"

#define DLG_WORK      0xFFFF9A80u   /* what is on screen in the box area */
#define DLG_SAVED     0xFFFF9BB8u   /* the map under the box */
#define DLG_FRAME     0xFFFF9CF0u   /* the box with its text */
#define DLG_TEXT_POS  0xFFFF9D26u   /* DLG_FRAME, row 1, column 1 */
#define DLG_ROW       0x34          /* bytes per buffer row (26 cells) */

#define WV_PAGE_STEP  WV(0x0C)   /* byte: frame counter while scrolling */
#define WV_PAGE_LINES WV(0x0D)   /* byte: scroll steps left */
#define WV_AUTO_DELAY WV(0x20)   /* byte: frames per page when auto scrolling */
#define WV_AUTO_TIMER WV(0x21)

#define SCENE_SUNKEN_PALACE 0x040
#define SCREEN_CELL_X 0xFFFFD216u
#define SCREEN_CELL_Y 0xFFFFD21Cu
#define MAP_CELL_W    0xFFFFD20Au

static uint16_t wv16(uint32_t a) { return ram_u16(a); }
static void add_wv(uint32_t a, int v) { ram_w16(a, (uint16_t)(ram_u16(a) + v)); }

/* loc_FC02: copies one buffer column (every row) from `from` to `to`. */
static void copy_column(uint32_t from, uint32_t to)
{
    for (int r = 0; r < wv16(WV_HEIGHT); r++) {
        ram_w16(to, ram_u16(from));
        from += wv16(WV_WIDTH);
        to += wv16(WV_WIDTH);
    }
}

/* loc_A1B4: lay out the box, pick the script entry and write its text. */
static void dialogue_setup(void)
{
    Win_LoadAttributes(ADDR_Win_DialogueData);
    ram_w16(WV_ROW_SKIP, 0);
    ram_w16(WV_ROW_STRIDE, wv16(WV_WIDTH));

    uint16_t x = ram_u16(SCREEN_CELL_X), y = ram_u16(SCREEN_CELL_Y);
    if (ram_u16(RAM_SCENE_ID) == SCENE_SUNKEN_PALACE) {
        x = (uint16_t)(x * 2);
        y = (uint16_t)(y * 2);
    }
    x = (uint16_t)(((x + 7) & 0x3F) * 2);
    y = (uint16_t)((y + 0x14) & 0x3F);
    ram_w16(WV_LAYOUT_OFFSET, (uint16_t)((y << 7) + x));

    /* The plane is 64 cells wide: the box may wrap to the row's start. */
    uint16_t width = DLG_ROW;
    if (x + width > 0x80) {
        ram_w16(WV_UPLOAD_WIDTH, (uint16_t)(0x80 - x));
        ram_w16(WV_WRAP_WIDTH, (uint16_t)(width - (0x80 - x)));
    } else {
        ram_w16(WV_UPLOAD_WIDTH, width);
        ram_w16(WV_WRAP_WIDTH, 0);
    }
    Win_BuildFrame(DLG_FRAME);

    /* Follow the entry chain while its "unless" flag is set. */
    uint32_t entry = ADDR_GameScript + ram_u16(RAM_SCRIPT_OFFSET);
    while (Rando_ScriptFlag(entry, bus_read8(entry + 2)))
        entry = ADDR_GameScript + bus_read16(entry);
    entry = Rando_ScriptEntry(entry);   /* the port's Randomizer */
    ram_w8(RAM_EVENT_FLAGS + bus_read8(entry + 3), 0xFF);

    ram_bclr(WV_TEXT_FLAGS, 5);
    Win_SetupText(entry + 4, DLG_TEXT_POS, 0x8000);

    add_wv(RAM_GAME_GENERAL_ROUTINE, 4);
    ram_w16(WV_RESTORE_LEFT, 0);
    ram_w16(WV_RESTORE_RIGHT, 0);
    ram_w16(WV_OPEN_LEFT, 0x18);
    ram_w16(WV_OPEN_RIGHT, 0x1A);
    Win_ReadRowsPlaneA(DLG_WORK);
    Win_ReadRowsPlaneA(DLG_SAVED);
}

/* loc_A298: open two columns further; the edges move out and the inside
 * fills in behind them. */
static void dialogue_open(void)
{
    if (wv16(WV_RESTORE_LEFT)) {
        copy_column(DLG_FRAME + wv16(WV_RESTORE_LEFT), DLG_WORK + wv16(WV_RESTORE_LEFT));
        copy_column(DLG_FRAME + wv16(WV_RESTORE_RIGHT), DLG_WORK + wv16(WV_RESTORE_RIGHT));
    }
    uint16_t l = wv16(WV_OPEN_LEFT), r = wv16(WV_OPEN_RIGHT);
    copy_column(DLG_FRAME, DLG_WORK + l);
    copy_column(DLG_FRAME + DLG_ROW - 2, DLG_WORK + r);
    ram_w16(WV_RESTORE_LEFT, l);
    if (l == 0)
        add_wv(RAM_GAME_GENERAL_ROUTINE, 4);
    ram_w16(WV_RESTORE_RIGHT, r);
    add_wv(WV_OPEN_LEFT, -2);
    add_wv(WV_OPEN_RIGHT, 2);
    Win_UploadRowsPlaneA(DLG_WORK);
}

/* loc_A30E: wait for a key (or the auto scroll timer in cutscenes). */
static void dialogue_wait(void)
{
    if (ram_btst(RAM_SCRIPT_FLAGS, 7)) {
        uint8_t t = ram_u8(WV_AUTO_TIMER);
        ram_w8(WV_AUTO_TIMER, (uint8_t)(t - 1));
        if (t != 0 && !Tweaks_SkipText())   /* the port's event skip */
            return;
        ram_w8(WV_AUTO_TIMER, ram_u8(WV_AUTO_DELAY));
    } else {
        if (!(ram_u8(RAM_JOYPAD_PRESSED_1) & 0x7F) && !Tweaks_SkipText())
            return;
        PlaySelectionSound();
    }
    if (ram_btst(WV_TEXT_FLAGS, 5)) {   /* more text: scroll */
        ram_w16(WV_PAGE_STEP, 2);
        add_wv(RAM_GAME_GENERAL_ROUTINE, 4);
        return;
    }
    ram_w16(WV_RESTORE_LEFT, 0);         /* done: close */
    ram_w16(WV_RESTORE_RIGHT, DLG_ROW - 2);
    ram_w16(WV_OPEN_LEFT, 2);
    ram_w16(WV_OPEN_RIGHT, DLG_ROW - 4);
    ram_w16(RAM_GAME_GENERAL_ROUTINE, 0x10);
}

/* loc_A3BA: move the second text line up to the first. */
static void scroll_line_up(void)
{
    uint32_t to = DLG_WORK + DLG_ROW + 2;
    uint32_t from = to + 2 * DLG_ROW;
    for (int row = 0; row < 2; row++, to += DLG_ROW, from += DLG_ROW)
        for (int i = 0; i < 48; i += 2)
            ram_w16(to + (uint32_t)i, ram_u16(from + (uint32_t)i));
}

/* loc_A368: every 8 frames, scroll one line and write the next one. */
static void dialogue_scroll(void)
{
    uint8_t step = (uint8_t)((ram_u8(WV_PAGE_STEP) + 1) & 7);
    if (Tweaks_TextInstant())
        step = 0;   /* the port's Instant text speed: a line every frame */
    ram_w8(WV_PAGE_STEP, step);
    if (step)
        return;
    uint8_t left = ram_u8(WV_PAGE_LINES);
    ram_w8(WV_PAGE_LINES, (uint8_t)(left - 1));
    if (left == 0 || !ram_btst(WV_TEXT_FLAGS, 5)) {
        ram_w16(RAM_GAME_GENERAL_ROUTINE, 8);
        return;
    }
    scroll_line_up();
    ram_bclr(WV_TEXT_FLAGS, 5);
    Win_SetupText(ram_u32(WV_TEXT_RESUME), DLG_WORK + 3 * DLG_ROW + 2, 0x8000);
    Win_UploadRowsPlaneA(DLG_WORK);
}

/* loc_A3D2: close two columns at a time, putting the map back. */
static void dialogue_close(void)
{
    copy_column(DLG_SAVED + wv16(WV_RESTORE_LEFT), DLG_WORK + wv16(WV_RESTORE_LEFT));
    copy_column(DLG_SAVED + wv16(WV_RESTORE_RIGHT), DLG_WORK + wv16(WV_RESTORE_RIGHT));
    uint16_t l = wv16(WV_OPEN_LEFT), r = wv16(WV_OPEN_RIGHT);
    if (r < l) {
        ram_w16(RAM_GAME_GENERAL_ROUTINE, 0xFFFF);
    } else {
        copy_column(DLG_FRAME, DLG_WORK + l);
        copy_column(DLG_FRAME + DLG_ROW - 2, DLG_WORK + r);
        ram_w16(WV_RESTORE_LEFT, l);
        ram_w16(WV_RESTORE_RIGHT, r);
        add_wv(WV_OPEN_LEFT, 2);
        add_wv(WV_OPEN_RIGHT, -2);
    }
    Win_UploadRowsPlaneA(DLG_WORK);
}

void MainGame_GameScript(void)
{
    ram_bset(RAM_SCRIPT_FLAGS, 6);
    ram_w16(WV_TIMER, 0);
    ram_w16(RAM_GAME_GENERAL_ROUTINE, 0);
    uint8_t delay = 0xC0;
    if (ram_btst(RAM_PRIMARY_OBJ_TABLE, 1))
        delay = Tweaks_MessageFrames(ram_u8(RAM_BATTLE_MSG_TIMER_SAVED));
    ram_w8(WV_AUTO_DELAY, delay);
    ram_w8(WV_AUTO_TIMER, delay);

    for (;;) {
        WaitVBlankAndGamePause();
        uint16_t routine = ram_u16(RAM_GAME_GENERAL_ROUTINE);
        if (routine & 0x8000)
            break;
        switch (routine) {
        case 0x00: dialogue_setup();  break;
        case 0x04: dialogue_open();   break;
        case 0x08: dialogue_wait();   break;
        case 0x0C: dialogue_scroll(); break;
        case 0x10: dialogue_close();  break;
        default:   break;
        }
        if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_4, 7)) {   /* cutscenes: actors keep moving */
            RunSecondaryObjs();
            BuildSprites();
        } else if (ram_btst(0xFFFFD008u, 7)) {
            RunTertiaryObjs();
            BuildSprites();
        } else if (ram_btst(0xFFFFD008u, 1)) {   /* over the Dark Force */
            Battle_DoScroll();
            BuildSprites();
        }
    }
    ram_w16(RAM_SCRIPT_OFFSET, 0);
    ram_bclr(RAM_SCRIPT_FLAGS, 6);
    ram_bclr(RAM_GLOBAL_STATUS_FLAGS_4, 7);
}

/* ---- MainGame_Dialogue ($14AC6) --------------------------------------------
 * Conversations with portraits (Lena in the prison, the wedding vows...).
 * The field is swapped for a portrait scene: the two faces (portraits
 * D122 and D123, 8x8 cells each, stored in the scene's chunk table) are
 * put in plane A inside frames, the usual text box runs over them, then
 * the field is rebuilt as it was. */

#define WV_SAVED_CAMERA_X       WV(0x10)
#define WV_SAVED_CAMERA_Y       WV(0x12)
#define WV_SAVED_CAMERA_X_COPY  WV(0x14)
#define WV_SAVED_CAMERA_Y_COPY  WV(0x16)
#define WV_SAVED_SCENE          WV(0x18)
#define RAM_PORTRAIT_LEFT       0xFFFFD122u
#define RAM_PORTRAIT_RIGHT      0xFFFFD123u
#define RAM_PORTRAIT_SCENE      0xFFFFD158u
#define GSF4_KEEP_POSITIONS     2

/* loc_14CAE: a frame around an 8x8 portrait at `at` (map_layout_fg). */
void DrawPortraitFrame(uint32_t at)
{
    static const uint16_t top[10] = { 0x00BC, 0x00BA, 0x00BA, 0x00BA, 0x00BA,
                                      0x00BA, 0x00BA, 0x00BA, 0x00BA, 0x08BC };
    for (int i = 0; i < 10; i++) {
        ram_w16(at + (uint32_t)i * 2, top[i]);
        ram_w16(at + 9 * 0x80 + (uint32_t)i * 2, (uint16_t)(top[i] | 0x1000));   /* flipped */
    }
    for (int r = 1; r <= 8; r++) {
        ram_w16(at + (uint32_t)r * 0x80, 0x00BB);
        ram_w16(at + (uint32_t)r * 0x80 + 0x12, 0x08BB);
    }
}

/* loc_17D84 / part of loc_14C40: portrait `face` of the scene's chunk
 * table (8x8 cells) at `at` in map_layout_fg. */
void DrawPortrait(uint8_t face, uint32_t at)
{
    uint32_t src = RAM_CHUNK_TABLE + (uint32_t)face * 0x80;
    for (int row = 0; row < 8; row++)
        for (int i = 0; i < 16; i += 2)
            ram_w16(at + (uint32_t)row * 0x80 + (uint32_t)i, ram_u16(src + (uint32_t)row * 16 + (uint32_t)i));
}

/* loc_14C40: the two faces of the conversation, framed. */
void DrawPortraits(void)
{
    ClearMapLayouts();
    DrawPortrait(ram_u8(RAM_PORTRAIT_LEFT), PORTRAIT_LEFT_AT);
    DrawPortrait(ram_u8(RAM_PORTRAIT_RIGHT), PORTRAIT_RIGHT_AT);
    DrawPortraitFrame(PORTRAIT_LEFT_FRAME);
    DrawPortraitFrame(PORTRAIT_RIGHT_FRAME);
    QueueMapLayoutsToVRAM();
}

void MainGame_Dialogue(void)
{
    ram_w16(WV(0x02), 0);
    ram_w16(WV_TIMER, 0);
    ram_w16(RAM_GAME_GENERAL_ROUTINE, 0);
    bool keep_field = ram_btst(0xFFFFD009u, 5);
    if (!keep_field) {
        ram_w16(WV_SAVED_CAMERA_X, ram_u16(RAM_CAMERA_X_POS));
        ram_w16(WV_SAVED_CAMERA_Y, ram_u16(RAM_CAMERA_Y_POS));
        ram_w16(WV_SAVED_CAMERA_X_COPY, ram_u16(RAM_CAMERA_X_POS_COPY));
        ram_w16(WV_SAVED_CAMERA_Y_COPY, ram_u16(RAM_CAMERA_Y_POS_COPY));
        ram_w16(RAM_SCENE_X_POS, ram_u16(RAM_MAP_CONTROLS + OBJ_X_POS));
        ram_w16(RAM_SCENE_Y_POS, ram_u16(RAM_MAP_CONTROLS + OBJ_Y_POS));
        ram_w16(WV_SAVED_SCENE, ram_u16(RAM_SCENE_ID));
    }
    ram_w16(WV_WIDTH, 0x80);
    ram_w16(WV_CHARS_PER_LINE, 8);

    uint16_t which = ram_u16(RAM_GENERATION_INDEX);
    if (ram_btst(0xFFFFD008u, 2)) {
        ram_bclr(0xFFFFD008u, 2);
        which = ram_u16(RAM_PORTRAIT_SCENE);
    }
    ram_w16(RAM_SCENE_ID, bus_read16(ADDR_PortraitScenes + which * 2u));
    Tweaks_SetPortraitScene(true);
    if (!keep_field)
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
    DrawPortraits();
    VDPEnableVInterrupt();
    VDPEnableDisplay();
    FadeInField();

    /* The text box sits at a fixed place on this screen. */
    uint16_t cell_x = ram_u16(SCREEN_CELL_X), cell_y = ram_u16(SCREEN_CELL_Y), map_w = ram_u16(MAP_CELL_W);
    ram_w16(SCREEN_CELL_X, 0);
    ram_w16(SCREEN_CELL_Y, 0);
    ram_w16(MAP_CELL_W, 0);
    MainGame_GameScript();
    ram_w16(MAP_CELL_W, map_w);
    ram_w16(SCREEN_CELL_Y, cell_y);
    ram_w16(SCREEN_CELL_X, cell_x);

    ram_w16(RAM_SCENE_ID, ram_u16(WV_SAVED_SCENE));
    ProcessFadeOut();
    VDPDisableDisplay();
    Tweaks_SetPortraitScene(false);
    ram_bclr(0xFFFFD009u, 5);
    if (ram_btst(0xFFFFD009u, 4)) {   /* the caller rebuilds the field itself */
        ram_bclr(0xFFFFD009u, 4);
        return;
    }
    VDPDisableVInterrupt();
    ram_w16(RAM_CAMERA_X_POS, ram_u16(WV_SAVED_CAMERA_X));
    ram_w16(RAM_CAMERA_Y_POS, ram_u16(WV_SAVED_CAMERA_Y));
    ram_w16(RAM_CAMERA_X_POS_COPY, ram_u16(WV_SAVED_CAMERA_X_COPY));
    ram_w16(RAM_CAMERA_Y_POS_COPY, ram_u16(WV_SAVED_CAMERA_Y_COPY));
    UploadCameraScroll();
    ram_w16(WINVARS, 0);
    ProcessSceneData();
    DrawFullMap();
    ram_w8(RAM_JOYPAD_HELD_1, 0);
    ram_w8(RAM_JOYPAD_PRESSED_1, 0);
    if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_KEEP_POSITIONS)) {
        ram_bclr(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_KEEP_POSITIONS);
        ram_w16(RAM_PRIMARY_OBJ_TABLE, 0xC000);
        ram_w16(RAM_MAP_CONTROLS + OBJ_ROUTINE, 4);
    } else {
        InitMapObjects();
    }
    ProcessGameEvents();
    RunPrimaryObjs();
    RunSecondaryObjs();
    BuildSprites();
    VDPEnableVInterrupt();
    VDPEnableDisplay();
    FadeInField();
}
