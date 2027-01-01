/*
 * screen_gamesel.c - after Start on the title: checking the saved games,
 * then continue / start / erase, the message speed, and on to the game
 * (disasm: Screen_GameSel, EnterGameSelect and its routines loc_114AE ...
 * loc_11BEC).
 *
 * EnterGameSelect is a small state machine driven by game_general_routine
 * (a multiple of 4). Most states are reusable window steps: prepare a
 * message, open it (several frames), wait, close it (several frames). The
 * table below is the original's, in order, so routine numbers that the
 * code jumps to ($6C, $158...) keep their meaning.
 *
 * Window variable block fields used here (offsets from $FFFFD280):
 *   $10-$18 camera and scene to restore when continuing
 *   $1A     slot being checked          $1C  chosen slot * 4 (8 = none)
 *   $22     yes/no answer (0 = yes)     $5E/$60  slot 0/1 state (4 = ok)
 *   $62     $5E + $60                   $64/$6C  saved names of slots 0/1
 *   $74     non-zero: a game was loaded $76  message speed cursor
 *
 * The port has seven files (save.c): their states are kept here rather
 * than in $5E/$60, "no file" is NO_FILE, and the file list is the port's
 * own window, one file a line as "Name - Lv - Place", then the auto-save if
 * there is one.
 */
#include "game.h"
#include "roster.h"
#include "tweaks.h"
#include "rando.h"
#include "rom_addresses.h"
#include "window.h"
#include "input.h"

#include <stdio.h>

#define SCENE_GAME_SELECT 0x222
#define SCENE_TITLE2      0x236
#define SCENE_TITLE       0x210   /* the title screen's first scene */
#define SCENE_GENERATION_TRANSITION 0x384
#define MUSIC_SHOP        0x84
#define MUSIC_TOWN        0x81

#define GS_SLOT_CHECKED   WV(0x1A)
#define GS_CHOSEN_SLOT    WV(0x1C)
#define GS_ANSWER         WV(0x22)
#define GS_SLOT1_STATE    WV(0x60)
#define GS_VALID_TOTAL    WV(0x62)
#define GS_NAME0          WV(0x64)
#define GS_LOADED         WV(0x74)
#define GS_SPEED_CURSOR   WV(0x76)

#define RAM_MSG_SPEED     0xFFFFD11Cu   /* battle_msg_timer_saved */

#define NO_FILE           0xFF          /* in GS_CHOSEN_SLOT: B pressed */
static uint16_t s_state[SAVE_AUTO + 1];  /* 0 none, 4 fine, 8 defect */

static int valid_files(void)
{
    int n = 0;
    for (int f = 0; f < Tweaks_SaveFiles(); f++)
        n += s_state[f] == 4;
    return n;
}

static bool has_auto(void) { return s_state[SAVE_AUTO] == 4; }
static int  saved_games(void) { return valid_files() + has_auto(); }

/* The one file in use, * 4 (only one game saved). */
static uint16_t the_only_file(void)
{
    for (int f = 0; f < Tweaks_SaveFiles(); f++)
        if (s_state[f] == 4)
            return (uint16_t)(f * 4);
    return has_auto() ? SAVE_AUTO * 4 : 0;
}

static uint16_t routine(void)            { return ram_u16(RAM_GAME_GENERAL_ROUTINE); }
static void     set_routine(uint16_t r)  { ram_w16(RAM_GAME_GENERAL_ROUTINE, r); }
static void     next(void)               { set_routine((uint16_t)(routine() + 4)); }
static uint8_t  pressed(void)            { return ram_u8(RAM_JOYPAD_PRESSED_1); }

/* ---- pauses -------------------------------------------------------------- */

/* loc_114AE / loc_114B4: remember where to go next (4 or 8 further on) and
 * show the message for up to $80 frames or until A, B or C. */
static void pause_then(int skip)
{
    set_routine((uint16_t)(routine() + skip));
    ram_w16(WV_SAVED_ROUTINE, routine());
    ram_w8(WV_TIMER, 0x80);
    set_routine(0x0C);
}
static void st_pause_next(void)      { pause_then(4); }   /* loc_114AE */
static void st_pause_skip_one(void)  { pause_then(8); }   /* loc_114B4 */

static void st_pause_wait(void)      /* loc_114CC */
{
    uint8_t t = (uint8_t)(ram_u8(WV_TIMER) - 1);
    ram_w8(WV_TIMER, t);
    if (t != 0) {
        if (!(pressed() & (PAD_A | PAD_B | PAD_C)))
            return;
        PlaySelectionSound();
    }
    set_routine(ram_u16(WV_SAVED_ROUTINE));
}

/* ---- window steps shared with shops ----------------------------------- */

static void st_open_message(void)       { Win_OpenMessage(); }          /* loc_A816 */
static void st_close_prepare(void)      { Win_PrepareCloseMessage(); }  /* loc_A954 */
static void st_close(void)              { Win_CloseStepRoutine(); }     /* loc_A966 */
static void st_yes_no_text(void)        { Win_ShowYesNoText(); }        /* loc_AC0E */
static void st_open_yes_no(void)        { Win_OpenYesNo(); }            /* loc_A834 */
static void st_close_yes_no_prepare(void) { Win_PrepareCloseYesNo(); }  /* loc_ABE6 */
static void st_open_options(void)       { Win_OpenStep(WINBUF_OPTIONS); }     /* loc_AA1A */
static void st_open_file_select(void)   { Win_OpenStep(WINBUF_FILE_SELECT); } /* loc_AD4C */
static void st_open_msg_speed(void)     { Win_OpenStep(WINBUF_MSG_SPEED); }   /* loc_B27E */

static void st_options_cursor(void)     /* loc_AA26 */
{
    next();
    ram_w16(WV_TIMER, 0);
    Win_CursorOn(1);
    Win_UploadRows(0xFFFF2326u);
}

/* Up/down menu input shared by several windows. Returns true when the
 * cursor moved or blinked (rows need uploading). */
static bool menu_move(uint8_t pad, int max_sel, bool wrap_to_zero)
{
    int sel = ram_u8(WV_SELECTION);
    if (pad & (PAD_UP | PAD_DOWN)) {
        int n;
        if (wrap_to_zero) {           /* two entries: toggle */
            n = (sel + 4) & 4;
        } else if (pad & PAD_DOWN) {
            n = sel + 4 > max_sel ? 0 : sel + 4;
        } else {
            n = sel - 4 < 0 ? max_sel : sel - 4;
        }
        ram_w8(WV_SELECTION, (uint8_t)n);
        Win_CursorOff(sel / 2 + 1);
        ram_w8(WV_TIMER, 0);
        Win_CursorToggle(n / 2 + 1);
        return true;
    }
    ram_w8(WV_TIMER, (uint8_t)((ram_u8(WV_TIMER) + 1) & 7));
    if (ram_u8(WV_TIMER) == 0) {      /* blink */
        Win_CursorToggle(sel / 2 + 1);
        return true;
    }
    return false;
}

/* ---- checking the saved games ----------------------------------------- */

/* Checked, and repaired from its backup, without a message. */
static void check_quietly(int f)
{
    uint16_t state = 0;
    if (SaveSlotHeaderValid(f)) {
        state = 4;
        if (!SaveSlotChecksumValid(f)) {
            SaveSlotRestoreBackup(f);
            if (!SaveSlotHeaderValid(f) || !SaveSlotChecksumValid(f)) {
                state = 0;
                SaveSlotSetAside(f);
            }
        }
    }
    s_state[f] = state;
}

static void st_checking_message(void)   /* loc_114EA */
{
    check_quietly(SAVE_AUTO);
    if (Tweaks_SaveFiles() > 2) {
        /* Seven files: checked, and repaired from their backups, without
         * a message each; straight on to Continue / Start / Erase. */
        for (int f = 0; f < SAVE_FILES; f++)
            check_quietly(f);
        ram_w16(GS_SLOT_CHECKED, SAVE_FILES);
        set_routine(0x6C);
        return;
    }
    for (int f = 0; f < SAVE_FILES; f++)
        s_state[f] = 0;
    Win_ShowMessage(ADDR_Text_CheckingSavedGames);
}

static void check_slot_state(void)
{
    int slot = ram_u16(GS_SLOT_CHECKED);
    uint16_t state = 0;
    if (SaveSlotHeaderValid(slot))
        state = SaveSlotChecksumValid(slot) ? 4 : 8;
    ram_w16(GS_SLOT1_STATE, state);
}


static void st_check_slot(void)         /* loc_11502 */
{
    check_slot_state();
    /* (Seven files are checked without messages: st_checking_message.) */
    ram_w32(RAM_MISC_NAME_SAVED_2, (uint32_t)ram_u16(GS_SLOT_CHECKED) + 1);
    Win_ShowMessage(bus_read32(ADDR_SlotStateTexts + ram_u16(GS_SLOT1_STATE)));
}

static void st_after_check(void)        /* loc_11554 */
{
    if (ram_u16(GS_SLOT1_STATE) != 8)   /* nothing to repair */
        set_routine((uint16_t)(routine() + 0x14));
    Win_PrepareCloseMessage();
}

static void st_repair(void)             /* loc_11580 */
{
    int slot = ram_u16(GS_SLOT_CHECKED);
    SaveSlotRestoreBackup(slot);
    uint16_t state = 0;
    if (SaveSlotHeaderValid(slot)) {
        state = 4;
        if (!SaveSlotChecksumValid(slot)) {
            state = 0;
            SaveSlotSetAside(slot);
        }
    }
    ram_w16(GS_SLOT1_STATE, state);
    Win_ShowMessage(bus_read32(ADDR_RepairResultTexts + state));
}

/* loc_115EA. The game checks its two slots with two copies of the same
 * steps; the port goes round the first copy once a file. */
static void st_next_slot(void)
{
    int slot = ram_u16(GS_SLOT_CHECKED);
    if (slot < SAVE_FILES)
        s_state[slot] = ram_u16(GS_SLOT1_STATE) & 4;   /* a defect left is no game */
    ram_w16(GS_SLOT_CHECKED, (uint16_t)(slot + 1));
    set_routine(slot + 1 < Tweaks_SaveFiles() ? 0x18 : 0x6C);
}

static void st_summary(void)            /* loc_115FA */
{
    ram_w16(GS_VALID_TOTAL, (uint16_t)(saved_games() * 4));
    if (saved_games() == 0)
        set_routine(0x158);             /* no saves: straight to message speed */
    else
        next();
}

/* ---- continue / start / erase ------------------------------------------ */

static void st_options_window(void)     /* loc_1163C */
{
    next();
    Win_LoadAttributes(ROM_Win_SystemOption);
    Win_SetPosition();
    Win_BuildFrame(WINBUF_OPTIONS);   /* the port's file list may have covered it */
    Win_SetupText(ADDR_Text_GameOptions, 0xFFFFA126u, 0x8000);
}

static void st_options_input(void)      /* loc_11660 */
{
    uint8_t pad = pressed();
    if (pad & (PAD_A | PAD_C)) {
        PlaySelectionSound();
        switch (ram_u8(WV_SELECTION)) {
        case 0:  set_routine(0x120); break;   /* continue */
        case 4:  set_routine(0x0E8); break;   /* start a new game */
        default: next();             break;   /* erase */
        }
        return;
    }
    if (menu_move(pad, 8, false))
        Win_UploadRows(0xFFFF2326u);
}

static void prepare_close(uint32_t attrs)   /* loc_116FA, loc_11820 */
{
    Win_LoadAttributes(attrs);
    Win_SetPosition();
    next();
    ram_w8(WV_SELECTION, (uint8_t)ram_u16(WV_WIDTH));
    ram_w8(WV_TIMER, 0);
}
static void st_close_options_prepare(void)     { prepare_close(ROM_Win_SystemOption); }

static bool s_list_auto;   /* the auto-save is listed, below the files */
static int  list_rows(void) { return Tweaks_SaveFiles() + s_list_auto; }
static int  file_of_row(int row) { return row < Tweaks_SaveFiles() ? row : SAVE_AUTO; }

/* The port's file list: seven or eight lines of "Name - Lv - Place", above the
 * message box, in the file select buffer and past it (over the message
 * speed and options windows, which are built again when they open). */
#define LIST_X      1
#define LIST_Y      (list_rows() > SAVE_FILES ? 1 : 3)
#define LIST_WIDTH  (38 * 2)
#define LIST_CHARS  36
#define LIST_HEIGHT (list_rows() * 2 + 2)

void FileListAttributes(void)
{
    Win_SetAttributes(LIST_X, LIST_Y, LIST_WIDTH, LIST_HEIGHT, LIST_CHARS, list_rows());
    Win_SetPosition();
}

static void build_list(uint32_t buffer)
{
    FileListAttributes();
    Win_BuildFrame(buffer);
    char text[(SAVE_AUTO + 1) * (LIST_CHARS + 2)];
    size_t len = 0;
    for (int f = 0; f < list_rows(); f++) {
        char line[56];
        Tweaks_SlotName(file_of_row(f), line, sizeof line);
        line[LIST_CHARS] = 0;
        len += (size_t)snprintf(text + len, sizeof text - len, "%s%s", f ? "\n" : "", line);
    }
    Win_SetupTextString(text, buffer + LIST_WIDTH + 2, 0x8000);
}

/* For an inn: the files only. */
void FileListBuild(uint32_t buffer)
{
    s_list_auto = false;
    build_list(buffer);
}

static void st_close_file_select_prepare(void)
{
    FileListAttributes();
    next();
    ram_w8(WV_SELECTION, (uint8_t)ram_u16(WV_WIDTH));
    ram_w8(WV_TIMER, 0);
}

static void st_erase_which(void)        /* loc_1171A */
{
    if (saved_games() == 1) {
        ram_w16(GS_CHOSEN_SLOT, the_only_file());
        set_routine(0xAC);
        return;
    }
    Win_ShowMessage(ADDR_Text_EraseWhichGame);
}

/* loc_11B88, for one file: its leader's name and level, for the texts
 * that name the game (name 0 and number 0). */
static void read_save_name(int file)
{
    ram_w32(RAM_CHAR_NAME_SAVED, GS_NAME0);
    SaveReadBytes(SaveFileAddress(file) + 0x28, GS_NAME0, 7);
    ram_w32(RAM_MISC_NAME_SAVED_2, bus_read8(SaveFileAddress(file) + 0x7A));
}

static void st_file_select_window(void) /* loc_1174E */
{
    next();
    s_list_auto = has_auto();
    build_list(WINBUF_FILE_SELECT);
}

static void st_file_select_input(void)  /* loc_1177E */
{
    uint8_t pad = pressed();
    uint32_t layout = ram_u32(WV_LAYOUT_PTR);
    if (pad & PAD_B) {
        PlaySelectionSound();
        ram_w16(GS_CHOSEN_SLOT, NO_FILE);
        next();
        return;
    }
    if (pad & (PAD_A | PAD_C)) {
        int sel = ram_u8(WV_SELECTION);
        bool erasing = routine() == 0x098;   /* else the continue list ($140) */
        if (s_state[file_of_row(sel / 4)] != 4 && !erasing)
            return;   /* nothing to continue there */
        PlaySelectionSound();
        ram_w16(GS_CHOSEN_SLOT, (uint16_t)(file_of_row(sel / 4) * 4));
        Win_CursorOn(sel / 2 + 1);
        next();
        Win_UploadRows(layout);
        return;
    }
    if (menu_move(pad, (list_rows() - 1) * 4, false))
        Win_UploadRows(layout);
}

static void st_confirm_erase(void)      /* loc_11840 */
{
    int file = ram_u16(GS_CHOSEN_SLOT) / 4;
    if (ram_u16(GS_CHOSEN_SLOT) == NO_FILE || s_state[file] != 4) {
        set_routine(0x6C);
        return;
    }
    read_save_name(file);
    Win_ShowMessage(bus_read32(ADDR_EraseQuestionTexts));   /* the one naming game 0 */
}

static void st_yes_no_input(void)       /* loc_11874 */
{
    uint8_t pad = pressed();
    if (pad & PAD_B) {
        PlaySelectionSound();
        ram_w8(GS_ANSWER, 8);
        next();
        return;
    }
    if (pad & (PAD_A | PAD_C)) {
        PlaySelectionSound();
        int sel = ram_u8(WV_SELECTION);
        ram_w8(GS_ANSWER, (uint8_t)sel);
        Win_CursorOn(sel / 2 + 1);
        next();
        Win_UploadRows(0xFFFF2A3Eu);
        return;
    }
    if (menu_move(pad, 4, true))
        Win_UploadRows(0xFFFF2A3Eu);
}

static void st_erase(void)              /* loc_11916 */
{
    if (ram_u8(GS_ANSWER) != 0) {
        set_routine(0x6C);
        return;
    }
    int slot = ram_u16(GS_CHOSEN_SLOT) >> 2;
    s_state[slot] = 0;
    ram_w16(GS_VALID_TOTAL, (uint16_t)(saved_games() * 4));
    SaveSlotInvalidate(slot);
    Win_ShowMessage(bus_read32(ADDR_ErasedTexts));   /* the name read for the question */
}

static void st_back_to_options(void)    { set_routine(0x6C); }   /* loc_11960 */

static void st_new_game_warning(void)   /* loc_11968: every file in use */
{
    if (valid_files() != Tweaks_SaveFiles()) {
        ram_w8(GS_ANSWER, 0);
        set_routine(0x11C);
        return;
    }
    Win_ShowMessage(ADDR_Text_NewGameErasesOld);
}

static void st_new_game_answer(void)    /* loc_11994 */
{
    set_routine(ram_u8(GS_ANSWER) ? 0x6C : 0x158);
}

static void st_continue_which(void)     /* loc_119AA */
{
    if (saved_games() == 1) {
        ram_w16(GS_CHOSEN_SLOT, the_only_file());
        set_routine(0x154);
        return;
    }
    Win_ShowMessage(ADDR_Text_ContinueWhichGame);
}

/* The port: a save also holds the camera ($D200-$D27F), and the game
 * select's message speed box comes after the load. VBlank scrolls the
 * planes by the camera, so with the saved one the box came out shifted to
 * one side, or off the screen, depending on where the game was saved. The
 * box keeps the game select's camera; the saved one goes back as the main
 * game starts. */
#define RAM_CAMERA_BLOCK 0xFFFFD200u
#define CAMERA_BYTES     0x80
static uint8_t s_saved_camera[CAMERA_BYTES];
static bool    s_camera_held;

static void st_load(void)               /* loc_119DE */
{
    if (ram_u16(GS_CHOSEN_SLOT) == NO_FILE) {
        set_routine(0x6C);
        return;
    }
    uint8_t mine[CAMERA_BYTES];
    for (uint32_t i = 0; i < CAMERA_BYTES; i++)
        mine[i] = ram_u8(RAM_CAMERA_BLOCK + i);
    if (SaveSlotLoad(ram_u16(GS_CHOSEN_SLOT) >> 2) == 0) {
        for (uint32_t i = 0; i < CAMERA_BYTES; i++) {
            s_saved_camera[i] = ram_u8(RAM_CAMERA_BLOCK + i);
            ram_w8(RAM_CAMERA_BLOCK + i, mine[i]);
        }
        s_camera_held = true;
    }
    ram_w16(GS_LOADED, 0xFFFF);
    set_routine(0x158);
}

/* ---- message speed ---------------------------------------------------- */

static void st_speed_message(void)      /* loc_11A04 */
{
    Win_ShowMessage(ADDR_Text_ScrollSpeed);
}

static void st_speed_window(void)       /* loc_11A1C */
{
    next();
    Win_LoadAttributes(ROM_Win_MessageSpeed);
    Win_SetPosition();
    Win_BuildFrame(WINBUF_MSG_SPEED);   /* the port's file list may have covered it */
    Win_SetupText(ADDR_Text_SpeedScale, 0xFFFF9E9Eu, 0x8000);
}

static void st_speed_init(void)         /* loc_11A40 */
{
    int cursor = 4;   /* "5" unless the saved value is one of the nine */
    for (int i = 0; i < 9; i++)
        if (bus_read8(ADDR_TextScrollSpeedValues + (uint32_t)i) == ram_u8(RAM_MSG_SPEED)) {
            cursor = i;
            break;
        }
    ram_w16(GS_SPEED_CURSOR, (uint16_t)cursor);
    ram_w16(WV_TIMER, 0);
    next();
}

/* The digit under the cursor: its glyph in the window, row 1 of plane A
 * line $24 (loc_11B46/11B5C/11B72 on $FFFF2414 + cursor * 4). */
static uint32_t speed_digit(void) { return 0xFFFF2414u + (uint32_t)ram_u16(GS_SPEED_CURSOR) * 4; }

static void toggle_speed_digit(void) { ram_w8(speed_digit(), (uint8_t)(ram_u8(speed_digit()) ^ 0x20)); }

static void st_speed_input(void)        /* loc_11A68 */
{
    uint8_t pad = pressed();
    int cursor = ram_u16(GS_SPEED_CURSOR);

    if (pad & (PAD_A | PAD_B | PAD_C)) {
        PlaySelectionSound();
        ram_bset(speed_digit(), 5);
        ram_w8(RAM_MSG_SPEED, bus_read8(ADDR_TextScrollSpeedValues + (uint32_t)cursor));
        set_routine(0xFFFF);
    } else if (pad & (PAD_RIGHT | PAD_LEFT)) {
        if (pad & PAD_RIGHT)
            cursor = cursor + 1 >= 9 ? 0 : cursor + 1;
        else
            cursor = cursor - 1 < 0 ? 8 : cursor - 1;
        ram_bclr(speed_digit(), 5);
        ram_w16(GS_SPEED_CURSOR, (uint16_t)cursor);
    } else {
        ram_w8(WV_TIMER, (uint8_t)((ram_u8(WV_TIMER) + 1) & 7));
        if (ram_u8(WV_TIMER) != 0)
            return;
    }
    toggle_speed_digit();
    Win_UploadRows(0xFFFF2308u);
}

/* ---- the state table ---------------------------------------------------- */

typedef void (*GameSelStep)(void);

static const GameSelStep k_steps[] = {
    /* $000 */ st_checking_message, st_open_message, st_pause_skip_one, st_pause_wait,
    /* $010 */ st_close_prepare, st_close, st_check_slot, st_open_message,
    /* $020 */ st_pause_next, st_after_check, st_close, st_repair,
    /* $030 */ st_open_message, st_pause_next, st_close_prepare, st_close,
    /* $040 */ st_next_slot, st_check_slot, st_open_message, st_pause_next,
    /* $050 */ st_after_check, st_close, st_repair, st_open_message,
    /* $060 */ st_pause_next, st_close_prepare, st_close, st_summary,
    /* $070 */ st_options_window, st_open_options, st_options_cursor, st_options_input,
    /* $080 */ st_close_options_prepare, st_close, st_erase_which, st_open_message,
    /* $090 */ st_file_select_window, st_open_file_select, st_file_select_input, st_close_file_select_prepare,
    /* $0A0 */ st_close, st_close_prepare, st_close, st_confirm_erase,
    /* $0B0 */ st_open_message, st_yes_no_text, st_open_yes_no, st_yes_no_input,
    /* $0C0 */ st_close_yes_no_prepare, st_close, st_close_prepare, st_close,
    /* $0D0 */ st_erase, st_open_message, st_pause_next, st_close_prepare,
    /* $0E0 */ st_close, st_back_to_options, st_close_options_prepare, st_close,
    /* $0F0 */ st_close_prepare, st_close, st_new_game_warning, st_open_message,
    /* $100 */ st_yes_no_text, st_open_yes_no, st_yes_no_input, st_close_yes_no_prepare,
    /* $110 */ st_close, st_close_prepare, st_close, st_new_game_answer,
    /* $120 */ st_close_options_prepare, st_close, st_close_prepare, st_close,
    /* $130 */ st_continue_which, st_open_message, st_file_select_window, st_open_file_select,
    /* $140 */ st_file_select_input, st_close_file_select_prepare, st_close, st_close_prepare,
    /* $150 */ st_close, st_load, st_speed_message, st_open_message,
    /* $160 */ st_speed_window, st_open_msg_speed, st_speed_init, st_speed_input,
};

/* loc_11AE0: clears the planes and builds the frames of all the windows. */
static void build_window_frames(void)
{
    ClearMapLayouts();
    QueueMapLayoutsToVRAM();
    static const struct { uint32_t attrs, buffer; } frames[] = {
        { ROM_Win_ShopSystemMsg, WINBUF_MESSAGE },
        { ROM_Win_YesNoBuySell,  WINBUF_YES_NO },
        { ROM_Win_SystemOption,  WINBUF_OPTIONS },
        { ROM_Win_FileSelect,    WINBUF_FILE_SELECT },
        { ROM_Win_MessageSpeed,  WINBUF_MSG_SPEED },
    };
    for (unsigned i = 0; i < sizeof(frames) / sizeof(frames[0]); i++) {
        Win_LoadAttributes(frames[i].attrs);
        Win_BuildFrame(frames[i].buffer);
    }
}

static void enter_loaded_game(void);
static int s_auto_slot = -1;   /* the port: a slot to load at once */

void EnterGameSelect(void)
{
    ram_w16(WV(0x02), 0);
    ram_w16(WV_TIMER, 0);
    set_routine(0);
    ram_w16(GS_SLOT_CHECKED, 0);
    ram_w16(GS_CHOSEN_SLOT, 0);
    ram_w8(GS_ANSWER, 0);
    ram_w16(GS_LOADED, 0);
    ram_w16(RAM_SCENE_ID, SCENE_GAME_SELECT);

    FadeOutMusic();
    ProcessFadeOut();
    VDPDisableDisplay();
    VDPDisableVInterrupt();
    EmptySecondaryObjTable();
    FontAddShadow();
    ram_w16(RAM_CAMERA_X_POS, 0);
    ram_w16(RAM_CAMERA_Y_POS, 0);
    ram_w16(RAM_CAMERA_X_POS_COPY, 0);
    ram_w16(RAM_CAMERA_Y_POS_COPY, 0);
    UploadCameraScroll();
    ClearSprites();
    ProcessSceneData();
    build_window_frames();
    VDPEnableVInterrupt();
    VDPEnableDisplay();
    if (s_auto_slot >= 0) {   /* the port's load from the F1 menu */
        if (SaveSlotLoad(s_auto_slot) != 0) {
            VDPEnableVInterrupt();   /* left off on a bad slot */
            return;
        }
        ram_w16(GS_LOADED, 0xFFFF);
        enter_loaded_game();
        return;
    }
    UpdateSoundQueue(MUSIC_SHOP);
    ProcessFadeIn();

    for (;;) {
        WaitVBlankAndGamePause();
        uint16_t r = routine();
        if (r & 0x8000)
            break;
        if (r / 4 < sizeof(k_steps) / sizeof(k_steps[0]))
            k_steps[r / 4]();
        else {
            report_unported("game select step", r);
            break;
        }
    }

    FadeOutMusic();
    if (ram_u16(GS_LOADED) == 0)
        return;   /* new game */
    enter_loaded_game();
}

/* The port: a game loaded from the F1 menu. The game has just started over
 * (GameRestart), so this goes the way the title would: the title's scenes
 * (the first loads the font and window tiles) and the game select's own
 * set-up, then the
 * slot is loaded in place of choosing it, and the main game is left at its
 * routine 4 as Screen_GameSel would. */
void LoadSavedGame(int slot)
{
    VDPDisableVInterrupt();
    ram_w16(RAM_GAME_SCREEN_INDEX, SCREEN_GAMESEL);
    ram_w16(RAM_SCENE_ID, SCENE_TITLE);   /* the font and window tiles */
    ProcessSceneData();
    FontFlatten();
    ram_w16(RAM_SCENE_ID, SCENE_TITLE2);
    ProcessSceneData();
    FontFlatten();
    VDPEnableVInterrupt();
    s_auto_slot = slot;
    EnterGameSelect();
    s_auto_slot = -1;
    if (ram_u16(GS_LOADED) == 0) {   /* a bad slot: the title, as after power-on */
        ram_w16(RAM_GAME_SCREEN_INDEX, SCREEN_SEGA);
        ram_w16(RAM_GAME_SCREEN_ROUTINE, 0);
        return;
    }
    ram_bset(RAM_GLOBAL_STATUS_FLAGS, GSF_ALLOW_PAUSE);
    ram_w16(RAM_GAME_SCREEN_ROUTINE, 4);
}

/* A saved game was loaded: show its generation's transition picture, then
 * restore the scene and camera and enter the main game. */
static void enter_loaded_game(void)
{
    Tweaks_AutoSaveHere();
    EnterRestoredGame();
}

void EnterRestoredGame(void)
{
    ProcessFadeOut();
    VDPDisableDisplay();
    VDPDisableVInterrupt();
    if (s_camera_held) {   /* the port: the saved camera, once the box has faded (see st_load) */
        for (uint32_t i = 0; i < CAMERA_BYTES; i++)
            ram_w8(RAM_CAMERA_BLOCK + i, s_saved_camera[i]);
        s_camera_held = false;
    }
    ram_w16(RAM_SCENE_ID, (uint16_t)(ram_u16(RAM_GENERATION_INDEX) * 2 + SCENE_GENERATION_TRANSITION));
    ProcessSceneData();
    Roster_LoadArt();
    ram_w16(RAM_GAME_SCREEN_INDEX, SCREEN_MAINGAME);
    ram_w16(RAM_GAME_SCREEN_ROUTINE, 0);
    ram_w16(RAM_SCENE_ID, ram_u16(WV(0x18)));
    Tweaks_RestorePalace();
    ram_w16(RAM_CAMERA_X_POS, ram_u16(WV(0x10)));
    ram_w16(RAM_CAMERA_Y_POS, ram_u16(WV(0x12)));
    ram_w16(RAM_CAMERA_X_POS_COPY, ram_u16(WV(0x14)));
    ram_w16(RAM_CAMERA_Y_POS_COPY, ram_u16(WV(0x16)));
    UploadCameraScroll();
    ram_w16(WINVARS, 0);
    ProcessSceneData();
    DrawFullMap();
    ram_w8(RAM_JOYPAD_PRESSED_1, 0);
    ram_w16(0xFFFFD02Cu, 0);
    EmptySecondaryObjTable();
    LoadSceneObjects();
    RunPrimaryObjs();
    RunSecondaryObjs();
    BuildSprites();
    VDPEnableVInterrupt();
    VDPEnableDisplay();
    /* Games were only saved at inns, in towns: the town music. The port
     * reads the scene's own music and battles instead, which is the same
     * at an inn, and right for a game saved anywhere from Debug. */
    uint8_t music = LoadedSceneSettings(MUSIC_TOWN);
    UpdateSoundQueue(music);
    ProcessFadeIn();
}

/* ---- Screen_GameSel ------------------------------------------------------ */

#define SCENE_GAME_START     0x3AE
#define SCENE_LANDEN         0x05A
#define MUSIC_TITLE          0x83
#define SCRIPT_NEW_GAME      0x11A
#define SCRIPT_OPENING_DONE  0x3F0

/* loc_1884: copies rectangles of the picture loaded into chunk_table into
 * the plane maps, dropping the priority bit. Entries: { width-1, height-1,
 * source offset, offset into map_layout_fg } ending with $FFFF. */
void DrawPictureRects(uint32_t list)
{
    while (bus_read16(list) != 0xFFFF) {
        int width  = bus_read16(list) + 1;
        int height = bus_read16(list + 2) + 1;
        uint32_t src = RAM_CHUNK_TABLE + bus_read16(list + 4);
        uint32_t row = RAM_MAP_LAYOUT_FG + bus_read16(list + 6);
        list += 8;
        for (int y = 0; y < height; y++, row += 0x80)
            for (int x = 0; x < width; x++, src += 2)
                ram_w16(row + (uint32_t)x * 2, (uint16_t)(ram_u16(src) - 0x8000));
    }
}

/* loc_17F4: the story text scrolls over a picture, then the game starts. */
static void new_game_opening(void)
{
    ram_w16(RAM_SCRIPT_OFFSET, SCRIPT_NEW_GAME);
    ProcessFadeOut();
    VDPDisableVInterrupt();
    VDPDisableDisplay();
    MainGameVDPSetup();
    ram_w16(RAM_SCENE_ID, SCENE_GAME_START);
    ProcessSceneData();
    FontFlatten();
    EmptySecondaryObjTable();
    ram_w32(RAM_SECONDARY_OBJ_TABLE, bus_read32(ADDR_OpeningTextObjDef));
    ram_w32(RAM_SECONDARY_OBJ_TABLE + 4, bus_read32(ADDR_OpeningTextObjDef + 4));
    ram_w16(RAM_SCREEN_TIMER, 0);
    ram_w16(RAM_CAMERA_Y_POS, 0);
    ram_w16(RAM_CAMERA_Y_POS_COPY, 0);
    ClearSprites();
    ClearMapLayouts();
    DrawPictureRects(ROM_OpeningBackgroundDisplayData);
    QueueMapLayoutsToVRAM();
    VDPEnableVInterrupt();
    VDPEnableDisplay();
    UpdateSoundQueue(MUSIC_TITLE);
    ProcessFadeIn();
    do {
        WaitVBlankAndGamePause();
        RunSecondaryObjs();
    } while (ram_u16(RAM_SCRIPT_OFFSET) != SCRIPT_OPENING_DONE);
}

/* loc_18DE: into the main game, in Landen. */
static void start_main_game(void)
{
    FadeOutMusic();
    ram_w16(RAM_GAME_SCREEN_INDEX, SCREEN_MAINGAME);
    ram_w16(RAM_GAME_SCREEN_ROUTINE, 0);
    ram_w16(RAM_SCENE_ID, SCENE_LANDEN);
    LoadGenerationStart();
    FadeOutField();
    VDPDisableDisplay();
    VDPDisableVInterrupt();
    ProcessSceneData();
    FontAddShadow();
    LoadMapSettings();
    VDPEnableVInterrupt();
    InitParty();
    Roster_Starter();   /* the port */
    Tweaks_AutoSaveHere();
    InitMapObjects();
    EmptySecondaryObjTable();
    LoadSceneObjects();
}

void Screen_GameSel(void)
{
    switch (ram_u16(RAM_GAME_SCREEN_ROUTINE)) {
    case 0x00:   /* loc_174A: the title picture again, without the logo animation */
        VDPDisableVInterrupt();
        MainGameVDPSetup();
        ram_w16(RAM_SCENE_ID, SCENE_TITLE2);
        ProcessSceneData();
        FontFlatten();
        EmptySecondaryObjTable();
        ram_w16(RAM_SCREEN_TIMER, 0);
        ram_w16(RAM_CAMERA_Y_POS, 0);
        ram_w16(RAM_CAMERA_Y_POS_COPY, 0);
        ClearSprites();
        ClearMapLayouts();
        DrawPlaneMaps(ADDR_TitlePlaneMapList);
        QueueMapLayoutsToVRAM();
        VDPEnableVInterrupt();
        VDPEnableDisplay();
        DrawText(ADDR_TitleText_1B48 + 4, bus_read16(ADDR_TitleText_1B48), bus_read16(ADDR_TitleText_1B48 + 2), 0x4000);
        DrawText(ADDR_TitleText_1B6C + 4, bus_read16(ADDR_TitleText_1B6C), bus_read16(ADDR_TitleText_1B6C + 2), 0x4000);
        DrawText(ADDR_TitleText_1B5C + 4, bus_read16(ADDR_TitleText_1B5C), bus_read16(ADDR_TitleText_1B5C + 2), 0x4000);
        ram_w16(RAM_GAME_SCREEN_ROUTINE, 4);
        ProcessFadeIn();
        break;
    case 0x04: { /* loc_17C2: hold for 64 frames, then fade out */
        uint16_t t = (uint16_t)((ram_u16(RAM_SCREEN_TIMER) + 1) & 0x3F);
        ram_w16(RAM_SCREEN_TIMER, t);
        if (t == 0) {
            ram_w16(RAM_GAME_SCREEN_ROUTINE, 8);
            FadeOutMusic();
            ProcessFadeOut();
        }
        break;
    }
    case 0x08:   /* loc_17E2 */
        EnterGameSelect();
        ram_bset(RAM_GLOBAL_STATUS_FLAGS, GSF_ALLOW_PAUSE);
        /* +4: the new game's opening next, or after loading a game, the
         * field's routine 4 (EnterGameSelect already faded the map in). */
        ram_w16(RAM_GAME_SCREEN_ROUTINE, (uint16_t)(ram_u16(RAM_GAME_SCREEN_ROUTINE) + 4));
        break;
    case 0x0C:   /* loc_17F4: the opening of a new game */
        Rando_NewGame();
        Tweaks_SetStoryScreen(true);   /* the port: Fast hurries the story text */
        new_game_opening();
        Tweaks_SetStoryScreen(false);
        start_main_game();
        break;
    case 0x10:   /* loc_18DE */
        start_main_game();
        break;
    default:
        break;
    }
}
