/*
 * f1menu.c - see f1menu.h.
 *
 * Screen layout, in overlay cells (40 x 28), following the game's windows:
 *   rows  0-3   title window
 *   rows  4-21  the page: one entry per two rows (a blank row above each
 *               line of text, as in every window of the game)
 *   rows 22-27  help window: what the entry does, and the buttons to use
 * The highlighted entry blinks pink every 8 frames, like the game's cursor
 * (Win_CursorToggle), windows open from the middle one column a side per
 * frame (Win_OpenStep) and confirming plays the game's selection sound.
 *
 * A page is a list of entries. Kinds: a link to another page, on/off, a
 * choice among names, a slider, a section header, an action, a key or a
 * controller button to change. An entry can
 * be greyed out: it is drawn in grey and does nothing, but the cursor can
 * still reach it so the help line can say why. New pages and entries only
 * need adding to the tables below.
 */
#include "f1menu.h"

#include <stdio.h>
#include <string.h>

#include "display.h"
#include "input.h"
#include "overlay.h"
#include "settings.h"

#include "game/game.h"     /* PlaySelectionSound */
#include "game/rando.h"
#include "game/roster.h"
#include "vdp.h"
#include "game/tweaks.h"   /* what Quality of Life and Cheats do in the game */
#include "game/fieldview.h"
#include "game/objective.h"

/* ---- entries and pages ------------------------------------------------- */

typedef enum {
    IT_PAGE, IT_TOGGLE, IT_CHOICE, IT_SLIDER, IT_HEADER, IT_ACTION,
    IT_KEY,      /* the keys for a Mega Drive button (.bind = BTN_*) */
    IT_PADBTN,   /* the controller button for one */
} ItemType;

typedef struct Item {
    ItemType    type;
    const char *label;
    const char *help;
    int         page;                   /* IT_PAGE */
    int       (*get)(void);             /* IT_TOGGLE, IT_CHOICE, IT_SLIDER */
    void      (*set)(int);
    int       (*count)(void);           /* IT_CHOICE: number of names */
    const char *(*name)(int);           /* IT_CHOICE */
    int         min, max, step;         /* IT_SLIDER */
    bool      (*enabled)(void);         /* NULL: always */
    bool      (*grey)(int arg);         /* shown grey all the same, given bind */
    const char *(*disabled_help)(void); /* why it is greyed out */
    void      (*action)(void);          /* IT_ACTION */
    int         bind;                   /* IT_KEY, IT_PADBTN: BTN_*; else an argument */
    void      (*action_arg)(int);       /* IT_ACTION, given .bind */
    const char *(*help_arg)(int);       /* made each frame from .bind, in place of .help */
    int       (*label_class)(int);      /* Rando_Class of the thing named, given bind: its colour */
    int       (*value_class)(int);
    bool        confirm_twice;          /* IT_ACTION: a second press does it */
} Item;

typedef struct Page {
    const char *title;
    const Item *items;
    int         count;
} Page;

#define MAX_WORLDS 9
enum { P_ROOT, P_TITLE, P_PC, P_DISPLAY, P_AUDIO, P_CONTROLS, P_QOL, P_QOL_BATTLES, P_QOL_MAPS, P_QOL_MENUS, P_QOL_FAST, P_CHEATS, P_SHOPS, P_SAVE,
       P_DEBUG, P_TELEPORT, P_ITEMS, P_GIVE_WHO, P_RANDO, P_ERAS, P_KEYS, P_PARTS,
       P_TRACK, P_AREA, P_WEAPONS, P_PEOPLE, P_PARTY, P_BENCH, P_BANK, P_BANK_WHO, P_BAG_WHO, P_BAG,
       P_TELEPORT_WORLD,                       /* one page per world */
       P_SHOPS_WORLD = P_TELEPORT_WORLD + MAX_WORLDS,
       P_COUNT = P_SHOPS_WORLD + MAX_WORLDS };

/* ---- Display ------------------------------------------------------------------ */

static void changed(void)
{
    display_apply();
    settings_save();
}

static int  get_winmode(void) { return g_settings.window_mode; }
static void set_winmode(int v) { g_settings.window_mode = v; changed(); }
static int  count_winmode(void) { return WINMODE_COUNT; }
static const char *name_winmode(int v)
{
    static const char *k[] = { "Window", "Borderless", "Fullscreen" };
    return k[v];
}

static int  get_scale(void) { return g_settings.window_scale - 1; }
static void set_scale(int v) { g_settings.window_scale = v + 1; changed(); }
static int  count_scale(void) { return 8; }
static const char *name_scale(int v)
{
    static char s[24];
    snprintf(s, sizeof s, "%dx%d", 320 * (v + 1), 224 * (v + 1));
    return s;
}
static bool is_windowed(void) { return g_settings.window_mode == WINMODE_WINDOWED; }
static const char *why_not_windowed(void) { return "Only in Window mode."; }

static int  get_fsmode(void) { return display_mode_index(); }
static void set_fsmode(int v) { display_mode_select(v); changed(); }
static int  count_fsmode(void) { return display_mode_count(); }
static const char *name_fsmode(int v) { return display_mode_name(v); }
static bool is_fullscreen(void) { return g_settings.window_mode == WINMODE_FULLSCREEN; }
static const char *why_not_fullscreen(void) { return "Only in Fullscreen mode."; }

static int  get_scaling(void) { return g_settings.scaling; }
static void set_scaling(int v) { g_settings.scaling = v; changed(); }
static int  count_scaling(void) { return SCALING_COUNT; }
static const char *name_scaling(int v)
{
    static const char *k[] = { "Sharp", "Fit", "Stretch" };
    return k[v];
}

static int  get_parallax(void) { return g_settings.battle_parallax; }
static void set_parallax(int v)
{
    g_settings.battle_parallax = v != 0;
    changed();
}

static int  get_text_speed(void) { return g_settings.text_speed; }
static void set_text_speed(int v) { g_settings.text_speed = v; changed(); }

static int  get_vsync(void) { return g_settings.vsync; }
static void set_vsync(int v) { g_settings.vsync = v != 0; changed(); }

static void reset_display(void)
{
    Settings d;
    settings_defaults(&d);
    g_settings.window_mode = d.window_mode;
    g_settings.window_scale = d.window_scale;
    g_settings.fs_width = d.fs_width;
    g_settings.fs_height = d.fs_height;
    g_settings.fs_refresh_mhz = d.fs_refresh_mhz;
    g_settings.scaling = d.scaling;
    g_settings.vsync = d.vsync;
    g_settings.text_speed = d.text_speed;
    g_settings.battle_parallax = d.battle_parallax;
    changed();
}

static const Item k_display[] = {
    { IT_HEADER, .label = "Window" },
    { IT_CHOICE, "Mode", "Window, borderless or fullscreen.",
      .get = get_winmode, .set = set_winmode, .count = count_winmode, .name = name_winmode },
    { IT_CHOICE, "Window size", "Size of the window on the desktop.",
      .get = get_scale, .set = set_scale, .count = count_scale, .name = name_scale,
      .enabled = is_windowed, .disabled_help = why_not_windowed },
    { IT_CHOICE, "Resolution", "Screen resolution in Fullscreen mode.",
      .get = get_fsmode, .set = set_fsmode, .count = count_fsmode, .name = name_fsmode,
      .enabled = is_fullscreen, .disabled_help = why_not_fullscreen },
    { IT_HEADER, .label = "Picture" },
    { IT_CHOICE, "Scaling", "Sharp keeps every pixel the same size.",
      .get = get_scaling, .set = set_scaling, .count = count_scaling, .name = name_scaling },
    { IT_TOGGLE, "VSync", "Wait for the monitor: no tearing.",
      .get = get_vsync, .set = set_vsync },
    { IT_TOGGLE, "Battle parallax", "The battle ground scrolls too.",
      .get = get_parallax, .set = set_parallax },
    { IT_HEADER, .label = "Text" },
    { IT_CHOICE, "Text speed", "How long battle messages stay up. Your save keeps its own choice.",
      .get = get_text_speed, .set = set_text_speed,
      .count = Tweaks_TextSpeedChoices, .name = Tweaks_TextSpeedName },
    { IT_ACTION, "Reset to default", "Put every Display setting back.", .action = reset_display },
};

/* ---- Audio --------------------------------------------------------------------- */

static bool s_focused = true;
static void audio_changed(void)
{
    settings_apply_audio(s_focused);
    settings_save();
}
static int  get_master(void) { return g_settings.volume_master; }
static void set_master(int v) { g_settings.volume_master = v; audio_changed(); }
static int  get_music(void) { return g_settings.volume_music; }
static void set_music(int v) { g_settings.volume_music = v; audio_changed(); }
static int  get_effects(void) { return g_settings.volume_effects; }
static void set_effects(int v) { g_settings.volume_effects = v; audio_changed(); }
static int  get_mute_bg(void) { return g_settings.mute_unfocused; }
static void set_mute_bg(int v) { g_settings.mute_unfocused = v != 0; audio_changed(); }

static void reset_audio(void)
{
    Settings d;
    settings_defaults(&d);
    g_settings.volume_master = d.volume_master;
    g_settings.volume_music = d.volume_music;
    g_settings.volume_effects = d.volume_effects;
    g_settings.mute_unfocused = d.mute_unfocused;
    audio_changed();
}

static const Item k_audio[] = {
    { IT_HEADER, .label = "Volume" },
    { IT_SLIDER, "Master", "Everything the game plays.",
      .get = get_master, .set = set_master, .min = 0, .max = 100, .step = 5 },
    { IT_SLIDER, "Music", "Background music.",
      .get = get_music, .set = set_music, .min = 0, .max = 100, .step = 5 },
    { IT_SLIDER, "Effects", "Sound effects and menu sounds.",
      .get = get_effects, .set = set_effects, .min = 0, .max = 100, .step = 5 },
    { IT_HEADER, .label = "Other" },
    { IT_TOGGLE, "Mute in background", "Silent when you switch windows.",
      .get = get_mute_bg, .set = set_mute_bg },
    { IT_ACTION, "Reset to default", "Put every Audio setting back.", .action = reset_audio },
};

void f1menu_set_focus(bool focused)
{
    s_focused = focused;
    settings_apply_audio(focused);
}

/* ---- Controls --------------------------------------------------------------- */

static const char *const k_btn_label[BTN_COUNT] = {
    "Up", "Down", "Left", "Right", "A", "B", "C", "Start", "Fast", "Zoom in", "Zoom out", "Minimap", "Menu",
};

/* Text for a key in the game's font. The font has plain English letters,
 * digits and a little punctuation, so other characters are spelled out
 * or written without their accents; a key whose name still can't be
 * shown gets its position on a US keyboard instead. */
static void font_safe(const char *in, char *out, size_t n)
{
    static const struct { unsigned cp; const char *s; } k_map[] = {
        { '+', "Plus" }, { '*', "Star" }, { '#', "Hash" }, { '%', "Percent" },
        { '&', "And" }, { '(', "[" }, { ')', "]" }, { '{', "[" }, { '}', "]" },
        { '|', "Bar" }, { '~', "Tilde" }, { '`', "'" }, { '^', "Caret" },
        { '\\', "Backslash" }, { '$', "Dollar" },
        { 0xB2, "2" }, { 0xB5, "Mu" }, { 0xA7, "Section" }, { 0xB0, "Degree" },
        { 0xA3, "Pound" }, { 0xE9, "E" }, { 0xE8, "E" }, { 0xEA, "E" }, { 0xEB, "E" },
        { 0xC9, "E" }, { 0xC8, "E" }, { 0xE0, "A" }, { 0xC0, "A" }, { 0xE2, "A" },
        { 0xE4, "A" }, { 0xC4, "A" }, { 0xE7, "C" }, { 0xC7, "C" }, { 0xF9, "U" },
        { 0xD9, "U" }, { 0xFC, "U" }, { 0xDC, "U" }, { 0xF6, "O" }, { 0xD6, "O" },
        { 0xF4, "O" }, { 0xEE, "I" }, { 0xEF, "I" }, { 0xF1, "N" }, { 0xD1, "N" },
        { 0xDF, "SS" },
    };
    size_t o = 0;
    out[0] = 0;
    for (const unsigned char *c = (const unsigned char *)in; *c && o + 1 < n; ) {
        unsigned cp = *c++;
        if (cp >= 0xC0 && (cp & 0xE0) == 0xC0 && (*c & 0xC0) == 0x80)
            cp = ((cp & 0x1F) << 6) | (*c++ & 0x3F);          /* two-byte UTF-8 */
        else if (cp >= 0x80) {
            out[0] = 0;                                         /* give up */
            return;
        }
        const char *rep = NULL;
        char one[2] = { (char)cp, 0 };
        if (cp < 0x80 && (cp == ' ' || ov_has_char((char)cp)))
            rep = one;
        for (size_t i = 0; !rep && i < sizeof k_map / sizeof k_map[0]; i++)
            if (k_map[i].cp == cp)
                rep = k_map[i].s;
        if (!rep) {
            out[0] = 0;
            return;
        }
        for (; *rep && o + 1 < n; rep++)
            out[o++] = *rep;
        out[o] = 0;
    }
}

static void key_label(SDL_Keycode k, char *out, size_t n)
{
    if (k == SDLK_UNKNOWN) {
        snprintf(out, n, "-");
        return;
    }
    font_safe(SDL_GetKeyName(k), out, n);
    if (!out[0])
        font_safe(SDL_GetScancodeName(SDL_GetScancodeFromKey(k, NULL)), out, n);
    if (!out[0])
        snprintf(out, n, "Key %d", (int)SDL_GetScancodeFromKey(k, NULL));
}

static SDL_Gamepad *menu_pad(void);

/* A controller button by what is printed on it where SDL knows. */
static const char *button_label(SDL_GamepadButton b)
{
    SDL_Gamepad *g = menu_pad();
    switch (b) {
    case SDL_GAMEPAD_BUTTON_SOUTH: case SDL_GAMEPAD_BUTTON_EAST:
    case SDL_GAMEPAD_BUTTON_WEST:  case SDL_GAMEPAD_BUTTON_NORTH:
        switch (g ? SDL_GetGamepadButtonLabel(g, b) : SDL_GAMEPAD_BUTTON_LABEL_UNKNOWN) {
        case SDL_GAMEPAD_BUTTON_LABEL_A:        return "A";
        case SDL_GAMEPAD_BUTTON_LABEL_B:        return "B";
        case SDL_GAMEPAD_BUTTON_LABEL_X:        return "X";
        case SDL_GAMEPAD_BUTTON_LABEL_Y:        return "Y";
        case SDL_GAMEPAD_BUTTON_LABEL_CROSS:    return "Cross";
        case SDL_GAMEPAD_BUTTON_LABEL_CIRCLE:   return "Circle";
        case SDL_GAMEPAD_BUTTON_LABEL_SQUARE:   return "Square";
        case SDL_GAMEPAD_BUTTON_LABEL_TRIANGLE: return "Triangle";
        default:
            return b == SDL_GAMEPAD_BUTTON_SOUTH ? "Bottom" : b == SDL_GAMEPAD_BUTTON_EAST ? "Right" :
                   b == SDL_GAMEPAD_BUTTON_WEST ? "Left" : "Top";
        }
    case SDL_GAMEPAD_BUTTON_DPAD_UP:        return "D-pad up";
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN:      return "D-pad down";
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT:      return "D-pad left";
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:     return "D-pad right";
    case SDL_GAMEPAD_BUTTON_START:          return "Start";
    case SDL_GAMEPAD_BUTTON_BACK:           return "Select";
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:  return "L shoulder";
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return "R shoulder";
    case SDL_GAMEPAD_BUTTON_LEFT_STICK:     return "L stick";
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK:    return "R stick";
    case SDL_GAMEPAD_BUTTON_INVALID:        return "-";
    default:                                return "Extra";
    }
}

static void controls_changed(void) { settings_save(); }

static int  get_background(void) { return g_settings.pad_in_background; }
static void set_background(int v)
{
    g_settings.pad_in_background = v != 0;
    settings_apply_input();
    controls_changed();
}
static int  get_stick(void) { return input_stick(); }
static void set_stick(int v) { input_set_stick(v != 0); controls_changed(); }
static bool have_pad(void) { return input_gamepad() != NULL; }
static const char *why_no_pad(void) { return "Connect a controller first."; }
static void reset_keys(void) { input_default_keys(); controls_changed(); }
static void reset_pad(void) { input_default_pad(); controls_changed(); }

#define KEY(b, h)  { IT_KEY, k_btn_label[0], h, .bind = b }
static const Item k_controls[] = {
    { IT_HEADER, .label = "Keyboard" },
    { IT_KEY, "Up",    "Keys for Up.",    .bind = BTN_UP },
    { IT_KEY, "Down",  "Keys for Down.",  .bind = BTN_DOWN },
    { IT_KEY, "Left",  "Keys for Left.",  .bind = BTN_LEFT },
    { IT_KEY, "Right", "Keys for Right.", .bind = BTN_RIGHT },
    { IT_KEY, "A",     "Keys for A.",     .bind = BTN_A },
    { IT_KEY, "B",     "Keys for B.",     .bind = BTN_B },
    { IT_KEY, "C",     "Keys for C.",     .bind = BTN_C },
    { IT_KEY, "Start", "Keys for Start.", .bind = BTN_START },
    { IT_KEY, "Fast",  "Hold: walk faster, skip events.", .bind = BTN_FAST },
    { IT_KEY, "Zoom in",  "Map zoom: closer, on a map.", .bind = BTN_ZOOM_IN },
    { IT_KEY, "Zoom out", "Map zoom: further, then back to normal.", .bind = BTN_ZOOM_OUT },
    { IT_KEY, "Minimap", "Hides or shows the minimap.", .bind = BTN_MINIMAP },
    { IT_KEY, "Menu", "Opens and closes this menu. Escape always opens it too.", .bind = BTN_MENU },
    { IT_ACTION, "Reset keyboard", "Put every key back.", .action = reset_keys },
    { IT_HEADER, .label = "Controller" },
    { IT_PADBTN, "Up",    "Button for Up.",    .bind = BTN_UP,    .enabled = have_pad, .disabled_help = why_no_pad },
    { IT_PADBTN, "Down",  "Button for Down.",  .bind = BTN_DOWN,  .enabled = have_pad, .disabled_help = why_no_pad },
    { IT_PADBTN, "Left",  "Button for Left.",  .bind = BTN_LEFT,  .enabled = have_pad, .disabled_help = why_no_pad },
    { IT_PADBTN, "Right", "Button for Right.", .bind = BTN_RIGHT, .enabled = have_pad, .disabled_help = why_no_pad },
    { IT_PADBTN, "A",     "Button for A.",     .bind = BTN_A,     .enabled = have_pad, .disabled_help = why_no_pad },
    { IT_PADBTN, "B",     "Button for B.",     .bind = BTN_B,     .enabled = have_pad, .disabled_help = why_no_pad },
    { IT_PADBTN, "C",     "Button for C.",     .bind = BTN_C,     .enabled = have_pad, .disabled_help = why_no_pad },
    { IT_PADBTN, "Start", "Button for Start.", .bind = BTN_START, .enabled = have_pad, .disabled_help = why_no_pad },
    { IT_PADBTN, "Fast",  "Hold: walk faster, skip events.", .bind = BTN_FAST, .enabled = have_pad, .disabled_help = why_no_pad },
    { IT_PADBTN, "Zoom in",  "Map zoom: closer, on a map.", .bind = BTN_ZOOM_IN, .enabled = have_pad, .disabled_help = why_no_pad },
    { IT_PADBTN, "Zoom out", "Map zoom: further, then back to normal.", .bind = BTN_ZOOM_OUT, .enabled = have_pad, .disabled_help = why_no_pad },
    { IT_PADBTN, "Minimap", "Hides or shows the minimap.", .bind = BTN_MINIMAP, .enabled = have_pad, .disabled_help = why_no_pad },
    { IT_PADBTN, "Menu", "Opens and closes this menu.", .bind = BTN_MENU, .enabled = have_pad, .disabled_help = why_no_pad },
    { IT_TOGGLE, "Left stick moves", "The left stick works as the D-pad.",
      .get = get_stick, .set = set_stick },
    { IT_TOGGLE, "Play in background", "The controller still works when another window is active. Keys only reach the active window.",
      .get = get_background, .set = set_background },
    { IT_ACTION, "Reset controller", "Put every button back.", .action = reset_pad },
};
#undef KEY

/* ---- Quality of Life ----------------------------------------------------------- */

static void start_close(void);
static void sound_select(void);
static void set_notice(const char *s);

static void tweak_changed(void) { settings_save(); }

static int  get_rate(void) { return g_settings.qol_encounter; }
static void set_rate(int v) { g_settings.qol_encounter = v; tweak_changed(); }
static int  get_exp(void) { return g_settings.qol_exp; }
static void set_exp(int v) { g_settings.qol_exp = v; tweak_changed(); }
static int  get_meseta(void) { return g_settings.qol_meseta; }
static void set_meseta(int v) { g_settings.qol_meseta = v; tweak_changed(); }
static void refresh_root(void);

static int  get_auto_save(void) { return g_settings.qol_auto_save; }
static void set_auto_save(int v) { g_settings.qol_auto_save = v != 0; tweak_changed(); }
static int  get_objective(void) { return g_settings.qol_objective; }
static void set_objective(int v) { g_settings.qol_objective = v != 0; tweak_changed(); }
static int  get_debug(void) { return g_settings.qol_debug; }
static void set_debug(int v) { g_settings.qol_debug = v != 0; tweak_changed(); refresh_root(); }

static bool can_save(void) { return Tweaks_FieldIdle(); }
static const char *why_no_save(void) { return "Only while walking around a map."; }
/* Loading starts the game over from the save, so it works from the moment
 * the game starts (logo, title, intro, game select); in the game itself,
 * not in the middle of a scene, a battle or a menu. */
static bool can_load_now(void)
{
    return ram_u16(RAM_GAME_SCREEN_INDEX) != SCREEN_MAINGAME || Tweaks_FieldIdle();
}
static bool can_load(int slot) { return can_load_now() && (slot < Tweaks_SaveFiles() || slot == SAVE_AUTO) && Tweaks_SlotValid(slot); }
static bool can_load_1(void) { return can_load(0); }
static bool can_load_2(void) { return can_load(1); }
static bool can_load_3(void) { return can_load(2); }
static bool can_load_4(void) { return can_load(3); }
static bool can_load_5(void) { return can_load(4); }
static bool can_load_6(void) { return can_load(5); }
static bool can_load_7(void) { return can_load(6); }
static bool can_load_auto(void) { return can_load(SAVE_AUTO); }
static const char *why_no_load(void)
{
    return can_load_now() ? "That file holds no game." : "Only while walking around a map.";
}
static const char *why_no_load_extra(void)
{
    return g_settings.qol_seven_files ? why_no_load() : "Turn on Seven save files in QoL first.";
}
/* Files 3 to 7: only with the Seven save files option. */
static bool can_save_extra(void) { return can_save() && g_settings.qol_seven_files; }
static const char *why_no_save_extra(void)
{
    return g_settings.qol_seven_files ? why_no_save() : "Turn on Seven save files in QoL first.";
}
static void load_from(int slot)
{
    Tweaks_RequestLoad(slot);
    start_close();   /* the game starts over from the save as the menu closes */
}
static const char *slot_name(int slot)
{
    static char s[SAVE_AUTO + 1][56];
    if (slot < 0 || slot > SAVE_AUTO)
        return "";
    Tweaks_SlotName(slot, s[slot], sizeof s[0]);
    return s[slot];
}
static void save_to(int slot)
{
    Tweaks_SaveGame(slot);
    char msg[40];
    snprintf(msg, sizeof msg, "Saved in file %d.", slot + 1);
    set_notice(msg);
}

static int  get_zoom_world(void) { return g_settings.qol_zoom_world; }
static void set_zoom_world(int v) { g_settings.qol_zoom_world = v; tweak_changed(); }
static int  get_zoom_town(void) { return g_settings.qol_zoom_town; }
static void set_zoom_town(int v) { g_settings.qol_zoom_town = v; tweak_changed(); }
static int  get_walk_speed(void) { return g_settings.qol_walk_speed; }
static void set_walk_speed(int v) { g_settings.qol_walk_speed = v; tweak_changed(); }
static int  get_event_skip(void) { return g_settings.qol_event_skip; }
static void set_event_skip(int v) { g_settings.qol_event_skip = v != 0; tweak_changed(); }
static int  get_minimap(void) { return g_settings.qol_minimap; }
static void set_minimap(int v) { g_settings.qol_minimap = v != 0; tweak_changed(); }
static int  get_marks(void) { return g_settings.qol_minimap_marks; }
static void set_marks(int v) { g_settings.qol_minimap_marks = v != 0; tweak_changed(); }
static int  get_shop_remember(void) { return g_settings.qol_shop_remember; }
static void set_shop_remember(int v) { g_settings.qol_shop_remember = v != 0; tweak_changed(); }
static int  get_scroll_items(void) { return g_settings.qol_scroll_items; }
static void set_scroll_items(int v) { g_settings.qol_scroll_items = v != 0; tweak_changed(); }
static int  get_seven_files(void) { return g_settings.qol_seven_files; }
static void set_seven_files(int v) { g_settings.qol_seven_files = v != 0; tweak_changed(); }
static int  get_item_info(void) { return g_settings.qol_item_info; }
static void set_item_info(int v) { g_settings.qol_item_info = v != 0; tweak_changed(); }
static int  get_equip_marks(void) { return g_settings.qol_equip_marks; }
static void set_equip_marks(int v) { g_settings.qol_equip_marks = v != 0; tweak_changed(); }
static bool minimap_on(void) { return g_settings.qol_minimap; }
static const char *why_no_minimap(void) { return "Turn the minimap on first."; }

static void reset_qol(void)
{
    Settings d;
    settings_defaults(&d);
    g_settings.qol_encounter = d.qol_encounter;
    g_settings.qol_exp = d.qol_exp;
    g_settings.qol_meseta = d.qol_meseta;
    g_settings.qol_bench_exp = d.qol_bench_exp;
    g_settings.qol_objective = d.qol_objective;
    g_settings.qol_debug = d.qol_debug;
    g_settings.qol_shop_remember = d.qol_shop_remember;
    g_settings.qol_scroll_items = d.qol_scroll_items;
    g_settings.qol_equip_marks = d.qol_equip_marks;
    g_settings.qol_item_info = d.qol_item_info;
    g_settings.qol_auto_save = d.qol_auto_save;
    g_settings.qol_seven_files = d.qol_seven_files;
    g_settings.qol_zoom_world = d.qol_zoom_world;
    g_settings.qol_zoom_town = d.qol_zoom_town;
    g_settings.qol_minimap = d.qol_minimap;
    g_settings.qol_minimap_marks = d.qol_minimap_marks;
    g_settings.qol_walk_speed = d.qol_walk_speed;
    g_settings.qol_event_skip = d.qol_event_skip;
    tweak_changed();
    refresh_root();
}

/* Bench XP can be set at the title and in a randomized game with a bench. */
static int  get_bench_exp(void) { return g_settings.qol_bench_exp; }
static void set_bench_exp(int v) { g_settings.qol_bench_exp = v; tweak_changed(); }
static int  bench_exp_choices(void) { return 3; }
static const char *bench_exp_name(int i) { return i == 0 ? "Off" : i == 1 ? "Half" : "Full"; }
static bool has_bench(void) { return Rando_Eras() || ram_u16(RAM_GAME_SCREEN_INDEX) != SCREEN_MAINGAME; }
static const char *why_no_bench(void) { return "Only in the Randomizer."; }

static const Item k_qol_battles[] = {
    { IT_CHOICE, "Encounter rate", "How often random battles happen.",
      .get = get_rate, .set = set_rate, .count = Tweaks_EncounterChoices, .name = Tweaks_EncounterName },
    { IT_CHOICE, "Experience", "Experience won in battle.",
      .get = get_exp, .set = set_exp, .count = Tweaks_RewardChoices, .name = Tweaks_RewardName },
    { IT_CHOICE, "Meseta", "Meseta won in battle.",
      .get = get_meseta, .set = set_meseta, .count = Tweaks_RewardChoices, .name = Tweaks_RewardName },
    { IT_CHOICE, "Bench XP", "Randomizer only: those on the bench gain as much as each of the party (Full), or half.",
      .get = get_bench_exp, .set = set_bench_exp, .count = bench_exp_choices, .name = bench_exp_name,
      .enabled = has_bench, .disabled_help = why_no_bench },
};
static const Item k_qol_maps[] = {
    { IT_CHOICE, "World map zoom", "See more of the world map.",
      .get = get_zoom_world, .set = set_zoom_world, .count = FieldView_ZoomChoices, .name = FieldView_ZoomName },
    { IT_CHOICE, "Town map zoom", "Towns, castles and dungeons.",
      .get = get_zoom_town, .set = set_zoom_town, .count = FieldView_ZoomChoices, .name = FieldView_ZoomName },
    { IT_TOGGLE, "Minimap", "The whole map in a corner, while someone carries a Monitor.", .get = get_minimap, .set = set_minimap },
    { IT_TOGGLE, "Minimap markers", "Dungeons: unopened chests (yellow), stairs and exits (blue), people and bosses (pink). World map: towns and other places (white). Towns: none.",
      .get = get_marks, .set = set_marks, .enabled = minimap_on, .disabled_help = why_no_minimap },
};
static const Item k_qol_menus[] = {
    { IT_TOGGLE, "Remember shop choice", "After buying or selling, stay in the shop's list or the bag instead of going back to Buy / Sell.",
      .get = get_shop_remember, .set = set_shop_remember },
    { IT_TOGGLE, "Scrolling inventory", "Item lists in shops and Equip scroll a line at a time at the top and bottom, instead of turning pages.",
      .get = get_scroll_items, .set = set_scroll_items },
    { IT_TOGGLE, "Equipment marks", "Buying a weapon or armour, a mark after each name: ^ better, v worse, = no change, x can't equip it.",
      .get = get_equip_marks, .set = set_equip_marks },
    { IT_TOGGLE, "Item / Technique info", "A box on the item or technique under the cursor in the menus and shops: what it does, its numbers, who can use it and where.",
      .get = get_item_info, .set = set_item_info },
};
static const Item k_qol_fast[] = {
    { IT_CHOICE, "Walk speed", "Walking while Fast is held.",
      .get = get_walk_speed, .set = set_walk_speed,
      .count = Tweaks_WalkSpeedChoices, .name = Tweaks_WalkSpeedName },
    { IT_TOGGLE, "Skip events", "Hold Fast to hurry scenes and text.",
      .get = get_event_skip, .set = set_event_skip },
};
/* All of it fits without scrolling, here and on each page. */
static const Item k_qol[] = {
    { IT_PAGE, "Battles", "Encounter rate, experience and Meseta.", .page = P_QOL_BATTLES },
    { IT_PAGE, "Maps", "Zoom and minimap.", .page = P_QOL_MAPS },
    { IT_PAGE, "Shops and items", "Item lists, equipment marks, item and technique info.", .page = P_QOL_MENUS },
    { IT_PAGE, "Fast button", "What holding Fast does.", .page = P_QOL_FAST },
    { IT_TOGGLE, "Objective", "Shows what to do next under the first page of this menu.",
      .get = get_objective, .set = set_objective },
    { IT_TOGGLE, "Auto-save", "Saves on entering another map, in a file of its own below the others on the file screen. Your own files are never written over.",
      .get = get_auto_save, .set = set_auto_save },
    { IT_TOGGLE, "Seven save files", "Seven files instead of two, at inns, on the file screen and in Debug. Saved games are checked without a message.",
      .get = get_seven_files, .set = set_seven_files },
    { IT_TOGGLE, "Debug menu", "Adds Debug to the first page of this menu: save or load anywhere, open any shop, teleport, give any item.",
      .get = get_debug, .set = set_debug },
    { IT_ACTION, "Reset to default", "Put every Quality of Life setting back.", .action = reset_qol },
};

/* ---- Cheats ------------------------------------------------------------------- */

static int  get_inf_hp(void) { return g_settings.cheat_inf_hp; }
static void set_inf_hp(int v) { g_settings.cheat_inf_hp = v != 0; tweak_changed(); }
static int  get_inf_tp(void) { return g_settings.cheat_inf_tp; }
static void set_inf_tp(int v) { g_settings.cheat_inf_tp = v != 0; tweak_changed(); }
static int  get_lvl(void) { return g_settings.cheat_level_up; }
static void set_lvl(int v) { g_settings.cheat_level_up = v != 0; tweak_changed(); }

static const uint32_t k_meseta_amounts[] = { 100, 1000, 10000, 100000, 1000000 };
static int s_meseta_amount = 2;
static int  get_meseta_amount(void) { return s_meseta_amount; }
static void set_meseta_amount(int v) { s_meseta_amount = v; }
static int  meseta_amount_count(void) { return (int)(sizeof k_meseta_amounts / sizeof k_meseta_amounts[0]); }
static const char *meseta_amount_name(int i)
{
    static const char *const names[] = { "100", "1,000", "10,000", "100,000", "1,000,000" };
    return names[i < 0 || i >= meseta_amount_count() ? 0 : i];
}
static bool in_field(void) { return Tweaks_FieldIdle(); }
static const char *why_not_in_field(void) { return "Only while walking around a map."; }
static void give_meseta(void)
{
    uint32_t total = Tweaks_GiveMeseta(k_meseta_amounts[s_meseta_amount]);
    char msg[40];
    snprintf(msg, sizeof msg, "Meseta now %lu.", (unsigned long)total);
    set_notice(msg);
}

static void cheats_off(void)
{
    g_settings.cheat_inf_hp = g_settings.cheat_inf_tp = g_settings.cheat_level_up = false;
    tweak_changed();
}

static const Item k_cheats[] = {
    { IT_TOGGLE, "Infinite HP", "Nothing can hurt the party.", .get = get_inf_hp, .set = set_inf_hp },
    { IT_TOGGLE, "Infinite TP", "Techniques cost nothing.", .get = get_inf_tp, .set = set_inf_tp },
    { IT_TOGGLE, "Level up every battle", "Each win gives at least a level.",
      .get = get_lvl, .set = set_lvl },
    { IT_CHOICE, "Meseta amount", "How much Give Meseta adds.",
      .get = get_meseta_amount, .set = set_meseta_amount, .count = meseta_amount_count, .name = meseta_amount_name },
    { IT_ACTION, "Give Meseta", "Adds that much Meseta (9,999,999 at most).", .action = give_meseta,
      .enabled = in_field, .disabled_help = why_not_in_field },
    { IT_ACTION, "Turn all off", "Every cheat back off.", .action = cheats_off },
};

/* Debug: Teleport and Shops both list the worlds first; each world's page
 * has its places under Towns / Dungeons / Ways to other worlds, or its
 * shops under their town's name. Filled in at start from the game's data
 * (see tweaks.c). */
static Page k_pages[P_COUNT];

static bool can_shop(void) { return Tweaks_FieldIdle(); }
static const char *why_no_shop(void) { return "Only while walking around a map."; }
static void open_shop(int s)
{
    Tweaks_OpenShop(s);
    start_close();   /* the shop opens as the menu closes */
}
static void teleport_to(int wi)
{
    if (Tweaks_Teleport(wi / 64, wi % 64))
        start_close();   /* the map changes as the menu closes */
}
/* ---- state (used by the pages that change under the cursor) ---- */
#define MAX_DEPTH 8
#define VISIBLE   8          /* entries shown at once */
#define WIN_X     1
#define WIN_W     38         /* wide enough for a saved game's "Name - Lv - Place" */
#define PAGE_Y    4

typedef enum { DEV_KEYBOARD, DEV_MOUSE, DEV_PAD } Device;

static struct {
    bool open, closing;
    int  depth;
    int  page[MAX_DEPTH], sel[MAX_DEPTH], scroll[MAX_DEPTH];
    int  anim;               /* frames since the current page opened */
    int  close_anim;
    int  blink;
    Device dev;
    SDL_JoystickID pad_id;   /* the pad that last pressed something */
    int  repeat_dir, repeat_timer;   /* held stick/d-pad on a controller */
    /* Waiting for the key or button to put on an entry (IT_KEY/IT_PADBTN):
     * that press goes to the entry and nowhere else. */
    const Item *capture;
    char notice[40];         /* shown in place of the help until the cursor moves */
    const Item *armed;       /* a confirm_twice entry pressed once */
} m;
static void set_notice(const char *s);
static void back(void);

/* Give item: the item's description on the help line, then a page to
 * pick who gets it; a full bag is said and nothing is given. */
static void push(int page);
static int  s_give_item;
static char s_give_title[24];
static char s_who_names[6][12];
static Item k_give_who[6];

static const char *item_help(int i)
{
    static char help[80];
    char l[ITEM_INFO_LINES][ITEM_INFO_LEN];
    Tweaks_ItemInfo((uint16_t)(i << 4), l);
    snprintf(help, sizeof help, "%s %s", l[0], l[1]);
    return help;
}

static const char *who_help(int member)
{
    static char help[40];
    int n = Tweaks_BagCount(member);
    snprintf(help, sizeof help, "Carries %d of 15 items.%s", n, n >= 15 ? " Full." : "");
    return help;
}

static void give_to(int member)
{
    char msg[40];
    if (!Tweaks_GiveItemTo(s_give_item, member)) {
        snprintf(msg, sizeof msg, "%s's bag is full.", s_who_names[member]);
        set_notice(msg);
        return;
    }
    snprintf(msg, sizeof msg, "%s now has a %s.", s_who_names[member], Tweaks_ItemName(s_give_item));
    set_notice(msg);
}

static void give_item(int i)
{
    s_give_item = i;
    int n = Tweaks_PartySize();
    if (n > 6)
        n = 6;
    for (int m = 0; m < n; m++) {
        Item *it = &k_give_who[m];
        memset(it, 0, sizeof *it);
        Tweaks_MemberName(m, s_who_names[m], sizeof s_who_names[m]);
        it->type = IT_ACTION;
        it->label = s_who_names[m];
        it->bind = m;
        it->help_arg = who_help;
        it->action_arg = give_to;
        it->enabled = in_field;
        it->disabled_help = why_not_in_field;
    }
    snprintf(s_give_title, sizeof s_give_title, "Give %s to", Tweaks_ItemName(i));
    k_pages[P_GIVE_WHO] = (Page){ s_give_title, k_give_who, n };
    push(P_GIVE_WHO);
}

#define MAX_WORLD_ITEMS 48
#define MAX_GIVE_ITEMS  192
static Item k_tp_worlds[MAX_WORLDS], k_shop_worlds[MAX_WORLDS];
static Item k_tp_world[MAX_WORLDS][MAX_WORLD_ITEMS];
static Item k_shop_world[MAX_WORLDS][MAX_WORLD_ITEMS];
static Item k_items[MAX_GIVE_ITEMS];

static Item *add_item(Item *list, int *n, ItemType type, const char *label)
{
    if (*n >= MAX_WORLD_ITEMS)
        return NULL;
    Item *it = &list[(*n)++];
    memset(it, 0, sizeof *it);
    it->type = type;
    it->label = label;
    return it;
}

static void build_world_pages(void)
{
    static const char *const k_kind_header[] = { "Towns", "Dungeons", "Ways to other worlds", "Laya palaces" };
    static const char *const k_kind_help[] = {
        "Go to this town at once, on foot.",
        "Go to its entrance at once.",
        "Go there at once, on foot.",
        "Go to its door at once, on foot.",
    };
    int worlds = Tweaks_WorldCount();
    if (worlds > MAX_WORLDS)
        worlds = MAX_WORLDS;
    int tp_worlds = 0, shop_worlds = 0;
    for (int w = 0; w < worlds; w++) {
        /* Teleport: the world's places, by kind */
        int n = 0;
        Item *list = k_tp_world[w];
        for (int kind = PLACE_TOWN; kind <= PLACE_PALACE; kind++) {
            bool header = false;
            for (int i = 0; i < Tweaks_PlaceCount(w); i++) {
                if (Tweaks_PlaceKind(w, i) != kind || !Tweaks_PlaceReachable(w, i))
                    continue;
                if (!header && add_item(list, &n, IT_HEADER, k_kind_header[kind]))
                    header = true;
                const char *label = Tweaks_PlaceName(w, i);
                if (kind == PLACE_PALACE) {   /* the name is made each call: keep a copy */
                    static char s_labels[MAX_WORLDS][8][24];
                    char *dst = s_labels[w][i % 8];
                    snprintf(dst, sizeof s_labels[0][0], "%s", label);
                    label = dst;
                }
                Item *it = add_item(list, &n, IT_ACTION, label);
                if (!it)
                    break;
                it->help = k_kind_help[kind];
                it->bind = w * 64 + i;
                it->action_arg = teleport_to;
                it->enabled = in_field;
                it->disabled_help = why_not_in_field;
            }
        }
        k_pages[P_TELEPORT_WORLD + w] = (Page){ Tweaks_WorldName(w), list, n };
        Item *it = &k_tp_worlds[tp_worlds++];
        memset(it, 0, sizeof *it);
        it->type = IT_PAGE;
        it->label = Tweaks_WorldName(w);
        it->help = "Its towns, dungeons and ways to other worlds.";
        it->page = P_TELEPORT_WORLD + w;

        /* Shops: under each town's name; a world without any isn't listed */
        n = 0;
        list = k_shop_world[w];
        int town = -1;
        for (int s = 0; s < Tweaks_ShopCount(); s++) {
            if (Tweaks_ShopWorld(s) != w)
                continue;
            if (Tweaks_ShopTown(s) != town) {
                town = Tweaks_ShopTown(s);
                add_item(list, &n, IT_HEADER, Tweaks_PlaceName(w, town));
            }
            Item *sh = add_item(list, &n, IT_ACTION, Tweaks_ShopLabel(s));
            if (!sh)
                break;
            sh->help = Tweaks_ShopGoods(s);
            sh->bind = s;
            sh->action_arg = open_shop;
            sh->enabled = can_shop;
            sh->disabled_help = why_no_shop;
        }
        if (!n)
            continue;
        k_pages[P_SHOPS_WORLD + w] = (Page){ Tweaks_WorldName(w), list, n };
        it = &k_shop_worlds[shop_worlds++];
        memset(it, 0, sizeof *it);
        it->type = IT_PAGE;
        it->label = Tweaks_WorldName(w);
        it->help = "The shops of its towns.";
        it->page = P_SHOPS_WORLD + w;
    }
    k_pages[P_TELEPORT].count = tp_worlds;
    k_pages[P_SHOPS].count = shop_worlds;
}

static int build_items(void)
{
    int n = 0;
    for (int i = 0; i < Tweaks_ItemCount() && n < MAX_GIVE_ITEMS; i++) {
        if (!Tweaks_ItemName(i)[0])
            continue;   /* an unused item number */
        Item *it = &k_items[n++];
        it->type = IT_ACTION;
        it->label = Tweaks_ItemName(i);
        it->help_arg = item_help;
        it->bind = i;
        it->action_arg = give_item;
        it->enabled = in_field;
        it->disabled_help = why_not_in_field;
    }
    return n;
}

static const Item k_debug[] = {
    { IT_PAGE, "Save / Load", "Save or load a file, anywhere.", .page = P_SAVE },
    { IT_PAGE, "Shops", "Any town's shops, by world.", .page = P_SHOPS },
    { IT_PAGE, "Teleport", "Any town, dungeon or way to another world.", .page = P_TELEPORT },
    { IT_PAGE, "Give item", "Any item in the game.", .page = P_ITEMS },
};

/* The files are listed as the game's file screen shows them, so the
 * entries have no label of their own (see draw_value). */
#define SAVE_ENTRY(n) \
    { IT_ACTION, "", "File " #n ". Press twice to write over a game.", .name = slot_name, .bind = n - 1, \
      .action_arg = save_to, .confirm_twice = true, \
      .enabled = n > 2 ? can_save_extra : can_save, .disabled_help = n > 2 ? why_no_save_extra : why_no_save }
#define LOAD_ENTRY(n) \
    { IT_ACTION, "", "File " #n ". Press twice: what isn't saved is lost.", .name = slot_name, .bind = n - 1, \
      .action_arg = load_from, .confirm_twice = true, .enabled = can_load_##n, \
      .disabled_help = n > 2 ? why_no_load_extra : why_no_load }
static const Item k_save[] = {
    { IT_HEADER, .label = "Save" },
    SAVE_ENTRY(1), SAVE_ENTRY(2), SAVE_ENTRY(3), SAVE_ENTRY(4), SAVE_ENTRY(5), SAVE_ENTRY(6), SAVE_ENTRY(7),
    { IT_HEADER, .label = "Load" },
    LOAD_ENTRY(1), LOAD_ENTRY(2), LOAD_ENTRY(3), LOAD_ENTRY(4), LOAD_ENTRY(5), LOAD_ENTRY(6), LOAD_ENTRY(7),
    { IT_ACTION, "", "The auto-save (QoL). Press twice: what isn't saved is lost.", .name = slot_name, .bind = SAVE_AUTO,
      .action_arg = load_from, .confirm_twice = true, .enabled = can_load_auto, .disabled_help = why_no_load },
};
#undef SAVE_ENTRY
#undef LOAD_ENTRY

/* The first page: Debug ends it while the Debug menu is on (see
 * refresh_root). */
/* Return to title: the game starts over at the title screen. Not on the
 * logo or the title themselves. */
static bool not_at_title(void)
{
    uint16_t s = ram_u16(RAM_GAME_SCREEN_INDEX);
    return s != SCREEN_SEGA && s != SCREEN_TITLE;
}
static const char *why_at_title(void) { return "This is the title already."; }
static void return_to_title(int unused)
{
    (void)unused;
    Tweaks_RequestTitle();
    start_close();
}
static const Item k_root_title = { IT_ACTION, "Return to title", "Press twice: what isn't saved is lost.",
    .action_arg = return_to_title, .confirm_twice = true, .enabled = not_at_title, .disabled_help = why_at_title };

/* The title box: Start on the title screen opens it. */
static void title_start(int unused)
{
    (void)unused;
    Rando_SetActive(false);
    Tweaks_TitleGo();
    start_close();
}
/* The Randomizer page: the mode's own saved games, and the seed its next
 * new game uses. */
static void rando_start(int unused)
{
    (void)unused;
    Rando_SetActive(true);
    Tweaks_TitleGo();
    start_close();
}
static const char *seed_text(uint32_t seed)
{
    static char s[12];
    snprintf(s, sizeof s, "%08u", (unsigned)seed);
    return s;
}
static const char *next_seed_name(int unused) { (void)unused; return seed_text(Rando_NextSeed()); }
static void roll_seed(int unused) { (void)unused; Rando_RollNextSeed(); }
static int  get_rando_shops(void)   { return g_settings.rando_shops; }
static void set_rando_shops(int v)  { g_settings.rando_shops = v != 0; tweak_changed(); }
static int  get_rando_people(void)  { return g_settings.rando_people; }
static void set_rando_people(int v) { g_settings.rando_people = v != 0; tweak_changed(); }
static int  get_rando_starter(void)  { return g_settings.rando_people && g_settings.rando_starter; }
static void set_rando_starter(int v) { g_settings.rando_starter = v != 0; tweak_changed(); }
static bool people_shuffled(void) { return g_settings.rando_people; }
static const char *why_not_starter(void) { return "Needs Shuffled Party Members."; }
static int  get_rando_weapon(void)   { return g_settings.rando_weapon; }
static void set_rando_weapon(int v)  { g_settings.rando_weapon = v != 0; tweak_changed(); }
static int  get_rando_bundles(void)  { return g_settings.rando_bundles; }
static void set_rando_bundles(int v) { g_settings.rando_bundles = v != 0; tweak_changed(); }
static int  get_rando_spoiler(void)  { return g_settings.rando_spoiler; }
static void set_rando_spoiler(int v) { g_settings.rando_spoiler = v != 0; tweak_changed(); }
static const Item k_rando[] = {
    { IT_ACTION, "Start / Continue", "The Randomizer's own saved games.", .action_arg = rando_start },
    { IT_ACTION, "Seed", "For a new game. Type digits, or OK for a random one.", .name = next_seed_name,
      .action_arg = roll_seed },
    { IT_TOGGLE, "Shuffled Shops", "For a new game: all a weapon or armor shop sells is shuffled.",
      .get = get_rando_shops, .set = set_rando_shops },
    { IT_TOGGLE, "Shuffled Party Members", "For a new game: anyone can be found anywhere, heroes too.",
      .get = get_rando_people, .set = set_rando_people },
    { IT_TOGGLE, "Random Starter Character", "For a new game: start as anyone. Rhys is then found like the others.",
      .get = get_rando_starter, .set = set_rando_starter, .enabled = people_shuffled, .disabled_help = why_not_starter },
    { IT_TOGGLE, "Guaranteed Early Weapon", "For a new game: one of the first three chests in Landen's dungeon has a weapon your first character can use.",
      .get = get_rando_weapon, .set = set_rando_weapon },
    { IT_TOGGLE, "XP Bundles", "For a new game: ten chests and bosses give experience on top of their find. The bench gets what Bench XP says.",
      .get = get_rando_bundles, .set = set_rando_bundles },
    { IT_TOGGLE, "Spoiler Log", "For a new game: writes where everything is to a text file in the save folder.",
      .get = get_rando_spoiler, .set = set_rando_spoiler },
};
/* A digit typed on the Seed entry comes in from the right, as on a
 * calculator; the oldest falls off the left. */
static bool type_seed(SDL_Keycode k, const Item *it)
{
    if (it->action_arg != roll_seed)
        return false;
    int d = k >= SDLK_0 && k <= SDLK_9 ? (int)(k - SDLK_0) : k == SDLK_KP_0 ? 0 :
            k >= SDLK_KP_1 && k <= SDLK_KP_9 ? (int)(k - SDLK_KP_1) + 1 : -1;
    if (d < 0)
        return false;
    Rando_SetNextSeed((uint32_t)((Rando_NextSeed() * 10ull + (unsigned)d) % (RANDO_SEED_MAX + 1u)));
    sound_select();
    return true;
}

/* The eras: the ones whose key was found can be gone to. */
static bool any_era(void) { return Rando_CanSwitch(); }
static const char *why_not_era(void)
{
    return in_field() ? "Not in the middle of this scene." : why_not_in_field();
}
static const char *era_status(int e)
{
    return !Rando_EraOwned(e) ? "Locked" : e == ram_u16(RAM_GENERATION_INDEX) ? "Here" :
           Rando_EraVisited(e) ? "Open" : "New";
}
static const char *era_help(int e)
{
    return !Rando_EraOwned(e) ? "Its key is still to be found." :
           e == ram_u16(RAM_GENERATION_INDEX) ? "The generation being played." :
           Rando_EraVisited(e) ? "Go on where you left this generation." : "Begin this generation.";
}
static void go_to_era(int e)
{
    if (!Rando_EraOwned(e) || e == ram_u16(RAM_GENERATION_INDEX))
        return;
    Rando_RequestEra(e);
    start_close();
}
#define ERA(n) { IT_ACTION, NULL, .bind = n, .name = era_status, .help_arg = era_help, \
                 .action_arg = go_to_era, .enabled = any_era, .disabled_help = why_not_era }
static Item k_eras[ERAS] = { ERA(0), ERA(1), ERA(2), ERA(3), ERA(4), ERA(5), ERA(6) };
static const Item k_root_eras = { IT_PAGE, "Generations", "Travel to another generation.", .page = P_ERAS };

static bool never(void) { return false; }

/* The key items: only looked at. The keys come first, then Wren's parts. */
#define KEYS 5
static const char *key_status(int i) { return Rando_HasKeyItem(Rando_KeyItem(i)) ? "Found" : "-"; }
static const char *key_help(int i)
{
    static const char *const k_help[RANDO_KEY_ITEMS] = {
        "Opens the Landen-Aquatica cave.", "Opens the Landen-Aridia cave.",
        "Opens the Aridia-Draconia cave.", "Opens the Aridia-Frigidia cave.",
        "Opens the way between the palaces.", "Lets Wren sail.",
        "Lets Wren dive.", "Lets Wren fly.",
    };
    return k_help[i];
}
static void look(int unused) { (void)unused; }
#define KEY(n) { IT_ACTION, NULL, .bind = n, .name = key_status, .help_arg = key_help, .action_arg = look }
static Item k_keys[RANDO_KEY_ITEMS] = { KEY(0), KEY(1), KEY(2), KEY(3), KEY(4), KEY(5), KEY(6), KEY(7) };

/* The tracker: what has been found, and every area with the checks in it,
 * those that can be reached first. Made anew when its page opens. */
#define AREA_CHECKS 32
static Item s_track[RANDO_AREAS + 8];
static Item s_area[AREA_CHECKS];
static char s_area_names[AREA_CHECKS][20];
static int  s_open_checks, s_left_checks;

static void page_of(int page) { push(page); }
/* Found, or a shop's the player has junked. */
static bool place_over(int p) { return Rando_PlaceDone(p) || Rando_PlaceJunked(p); }
static int area_count(int area, bool open_only)
{
    int n = 0;
    for (int i = 0, p; (p = Rando_AreaPlace(area, i)) >= 0; i++)
        n += !place_over(p) && (!open_only || Rando_PlaceOpen(p));
    return n;
}
static const char *area_status(int area)
{
    static char text[24];
    int open = area_count(area, true), left = area_count(area, false);
    if (!left)
        return "Done";
    if (open)
        snprintf(text, sizeof text, "%d open %2d left", open, left);
    else
        snprintf(text, sizeof text, "Closed %2d left", left);
    return text;
}
/* The first one open, or else the first one left. */
static const char *area_help(int area)
{
    int show = -1;
    bool junk = false;
    for (int i = 0, p; (p = Rando_AreaPlace(area, i)) >= 0; i++) {
        junk |= Rando_PlaceJunked(p);
        if (!place_over(p) && (show < 0 || (Rando_PlaceOpen(p) && !Rando_PlaceOpen(show))))
            show = p;
    }
    return show >= 0 ? Rando_PlaceHelp(show) :
           junk ? "Everything here has been found or junked." : "Everything here has been found.";
}
static const char *place_status(int p)
{
    static char text[24];
    if (!Rando_PlaceDone(p) && !Rando_PlaceSeen(p))
        return Rando_PlaceOpen(p) ? "Open" : "Closed";
    uint16_t c = Rando_PlaceContents(p);
    if (Rando_PlaceDone(p) && Rando_PlaceXp(p))
        snprintf(text, sizeof text, "%s, %u XP", Rando_ContentsName(c), (unsigned)Rando_PlaceXp(p));
    else
        snprintf(text, sizeof text, "%s", Rando_ContentsName(c));
    return text;
}
static int place_class(int p)
{
    return Rando_PlaceDone(p) || Rando_PlaceSeen(p) ? Rando_Class(Rando_PlaceContents(p)) : RANDO_FILLER;
}
static const char *place_help(int p)
{
    static char text[160];
    if (Rando_PlaceDone(p))
        return "Found: this is what it held.";
    if (Rando_PlaceJunked(p))
        return "Junked: counts as done here. It stays on sale.";
    if (!Rando_PlaceSeen(p))
        return Rando_PlaceHelp(p);
    snprintf(text, sizeof text, "On sale for %u Meseta. %s", Rando_PlacePrice(p), Rando_PlaceHelp(p));
    return text;
}
/* Grey: what can't be reached yet, and what was seen for sale and is bought
 * (only the shops' names are known beforehand). */
static bool place_grey(int p)
{
    return Rando_PlaceDone(p) ? Rando_PlaceSeen(p) : Rando_PlaceJunked(p) || !Rando_PlaceOpen(p);
}
/* What confirming does to a shop's check: junks it, or takes that back. */
static void count_checks(void)
{
    s_open_checks = s_left_checks = 0;
    for (int a = 0; a < RANDO_AREAS; a++) {
        s_open_checks += area_count(a, true);
        s_left_checks += area_count(a, false);
    }
}
static void toggle_junk(int p)
{
    Rando_JunkPlace(p, !Rando_PlaceJunked(p));
    count_checks();
}
static bool area_closed(int area) { return !area_count(area, true); }
static void show_area(int area)
{
    int n = 0;
    for (int p; n < AREA_CHECKS && (p = Rando_AreaPlace(area, n)) >= 0; n++) {
        const char *only = Rando_PlaceOnly(p);
        if (strcmp(Rando_PlaceName(p), "Chest"))
            snprintf(s_area_names[n], sizeof s_area_names[n], "%s", Rando_PlaceName(p));
        else
            snprintf(s_area_names[n], sizeof s_area_names[n], only ? "Chest %d, %s only" : "Chest %d", n + 1, only);
        s_area[n] = (Item){ IT_ACTION, s_area_names[n], .bind = p, .name = place_status, .help_arg = place_help,
                            .action_arg = Rando_CanJunk(p) ? toggle_junk : look, .grey = place_grey,
                            .value_class = place_class };
    }
    k_pages[P_AREA] = (Page){ Rando_AreaName(area), s_area, n };
    push(P_AREA);
}
static const char *checks_status(int unused)
{
    (void)unused;
    static char text[24];
    snprintf(text, sizeof text, "%d open %2d left", s_open_checks, s_left_checks);
    return text;
}
static const char *eras_found(int unused)
{
    (void)unused;
    static char text[12];
    int n = 0;
    for (int e = 0; e < ERAS; e++)
        n += Rando_EraOwned(e);
    snprintf(text, sizeof text, "%d of %d >", n, ERAS);
    return text;
}
static const char *keys_found(int page)
{
    static char text[12];
    int n = 0;
    int from = page == P_PARTS ? KEYS : 0, to = page == P_PARTS ? RANDO_KEY_ITEMS : KEYS;
    for (int i = from; i < to; i++)
        n += Rando_HasKeyItem(Rando_KeyItem(i));
    snprintf(text, sizeof text, "%d of %d >", n, to - from);
    return text;
}
static const char *weapons_found(int unused)
{
    (void)unused;
    static char text[12];
    int n = Rando_WeaponsFound();
    for (int i = 0; i < RANDO_STORY_ITEMS; i++)
        n += Rando_StoryFound(i);
    snprintf(text, sizeof text, "%d of %d >", n, RANDO_WEAPONS + (Rando_StoryItems() ? RANDO_STORY_ITEMS : 0));
    return text;
}
static const char *weapon_status(int i) { return Rando_WeaponFound(i) ? "Found" : "-"; }
static const char *weapon_help(int unused)
{
    (void)unused;
    return Rando_WeaponsFound() < RANDO_WEAPONS ? "Skyhaven waits for all five." :
           ram_u8(RAM_EVENT_FLAGS + 0xE7) ? "They are Nei's weapons now." :
           Rando_StoryItems() ? (Rando_StoryFound(RANDO_NEI) ? "Go to Skyhaven." : "Skyhaven waits for the Nei word.") :
           ram_u8(RAM_EVENT_FLAGS + 0xE6) ? "Go to Skyhaven." : "A third-generation hero can learn the lost word on Sage Isle.";
}
static const char *story_status(int i) { return Rando_StoryFound(i) ? "Found" : "-"; }
static const char *story_help(int i)
{
    return i == RANDO_NEI ? "Skyhaven needs it to empower the weapons." : "Dark Force's chest is sealed without it.";
}
static void show_weapons(int unused)
{
    (void)unused;
    static Item s_weapons[RANDO_WEAPONS + RANDO_STORY_ITEMS];
    for (int i = 0; i < RANDO_WEAPONS; i++)
        s_weapons[i] = (Item){ IT_ACTION, Tweaks_ItemName(Rando_Weapon(i) >> 4), .bind = i, .name = weapon_status,
                               .help_arg = weapon_help, .action_arg = look };
    int n = RANDO_WEAPONS;
    for (int i = 0; i < RANDO_STORY_ITEMS && Rando_StoryItems(); i++)
        s_weapons[n++] = (Item){ IT_ACTION, Rando_StoryName(i), .bind = i, .name = story_status,
                                 .help_arg = story_help, .action_arg = look };
    k_pages[P_WEAPONS] = (Page){ Rando_StoryItems() ? "For the finale" : "Legendary weapons", s_weapons, n };
    push(P_WEAPONS);
}
static const char *people_found(int unused)
{
    (void)unused;
    static char text[12];
    int n = 0;
    for (int i = 0; i < Rando_PeopleCount(); i++)
        n += Rando_PersonFound(i);
    snprintf(text, sizeof text, "%d of %d >", n, Rando_PeopleCount());
    return text;
}
static const char *found_status(int i)
{
    return !Rando_PersonFound(i) ? "-" : Roster_InParty(Rando_Person(i)) ? "In the party" : "On the bench";
}
static const char *found_help(int i)
{
    return !strcmp(Rando_PersonName(i), "Wren") ? "His parts do nothing without him." : "Can come along in every generation once found.";
}
static void show_people(int unused)
{
    (void)unused;
    static Item s_people[RANDO_PEOPLE];
    for (int i = 0; i < Rando_PeopleCount(); i++)
        s_people[i] = (Item){ IT_ACTION, Rando_PersonName(i), .bind = i, .name = found_status, .help_arg = found_help,
                              .action_arg = look };
    k_pages[P_PEOPLE] = (Page){ "People", s_people, Rando_PeopleCount() };
    push(P_PEOPLE);
}
static void build_tracker(void)
{
    int n = 0;
    if (Rando_Eras())
        s_track[n++] = (Item){ IT_ACTION, "Generations", "Whose keys have been found.", .bind = P_ERAS,
                               .name = eras_found, .action_arg = page_of };
    if (Rando_KeyItems()) {
        s_track[n++] = (Item){ IT_ACTION, "Keys", "The gems and the Pendant, which open caves and palaces.",
                               .bind = P_KEYS, .name = keys_found, .action_arg = page_of };
        s_track[n++] = (Item){ IT_ACTION, "Parts", "What Wren needs to sail, dive and fly.",
                               .bind = P_PARTS, .name = keys_found, .action_arg = page_of };
    }
    if (Rando_Weapons())
        s_track[n++] = (Item){ IT_ACTION, Rando_StoryItems() ? "Finale" : "Weapons",
                               Rando_StoryItems() ? "The weapons, the Nei word, Megido and Grantz." :
                               "The five legendary weapons.", .name = weapons_found,
                               .action_arg = show_weapons };
    if (Rando_People())
        s_track[n++] = (Item){ IT_ACTION, "People", "Who has been found, in any generation.", .name = people_found,
                               .action_arg = show_people };
    s_track[n++] = (Item){ IT_ACTION, "All checks", "Open: can be reached with what you have now.",
                           .name = checks_status, .action_arg = look };
    s_track[n++] = (Item){ IT_HEADER, .label = "Areas" };
    count_checks();
    for (int pass = 0; pass < 3; pass++)   /* open, closed, done */
        for (int a = 0; a < RANDO_AREAS; a++) {
            int open = area_count(a, true), left = area_count(a, false);
            if (Rando_AreaPlace(a, 0) < 0 || (open ? 0 : left ? 1 : 2) != pass)
                continue;
            s_track[n++] = (Item){ IT_ACTION, Rando_AreaName(a), .bind = a, .name = area_status,
                                   .help_arg = area_help, .action_arg = show_area, .grey = area_closed };
        }
    k_pages[P_TRACK] = (Page){ "Tracker", s_track, n };
}
static const Item k_root_track = { IT_PAGE, "Tracker", "What you have found, and where there is more to find.",
    .page = P_TRACK };

/* Bank and bench. The party's places from the second on can be given to
 * anyone who has joined in any era. */
static Item s_party[PARTY_SLOTS + 4], s_bench[PERSONS + 1], s_bank[BANK_ITEMS + 1], s_bank_who[PARTY_SLOTS],
            s_bag_who[PARTY_SLOTS], s_bag[17];
static char s_bench_title[24], s_bank_title[28], s_bag_title[24];
static int  s_bench_slot, s_bank_item, s_bag_member;

static const Item k_nobody = { IT_ACTION, "Nobody", "Others who join, in any generation, wait here.", .action_arg = look };
static const Item k_nothing = { IT_ACTION, "Nothing", "What doesn't fit in the bags is sent to the bank.",
    .action_arg = look };
static int party_members(void) { int n = Tweaks_PartySize(); return n > PARTY_SLOTS ? PARTY_SLOTS : n; }
static bool bank_open(void) { return Bank_Open(); }
static const char *why_not_bank(void)
{
    return in_field() ? "The bank can't be reached from here." : why_not_in_field();
}

static const char *person_status(int person)
{
    static char text[24];
    const char *from = Roster_From(person);
    snprintf(text, sizeof text, from[0] ? "Lv %d  (%s)" : "Lv %d", Roster_Level(person), from);
    return text;
}
static const char *slot_status(int slot) { return person_status(Roster_InSlot(slot)); }
static const char *slot_help(int slot)
{
    const char *why = Roster_WhyStays(slot);
    return why ? why : "Choose who takes this place.";
}
static void build_party(void);
static void take_place(int person)
{
    const char *why = Roster_WhyNot(s_bench_slot, person);
    if (why || !Roster_Swap(s_bench_slot, person)) {
        set_notice(why ? why : "Not possible right now.");
        return;
    }
    char msg[40];
    snprintf(msg, sizeof msg, "%s joins the party.", Roster_Name(person));
    build_party();
    back();
    set_notice(msg);
}
static const char *bench_help(int person)
{
    const char *why = Roster_WhyNot(s_bench_slot, person);
    return why ? why : "Joins with their own bag and gear.";
}
static void choose_place(int slot)
{
    if (Roster_WhyStays(slot)) {
        set_notice(Roster_WhyStays(slot));
        return;
    }
    s_bench_slot = slot;
    int n = 0;
    for (int p = 0; p < PERSONS; p++)
        if (Roster_Available(p) && !Roster_InParty(p))
            s_bench[n++] = (Item){ IT_ACTION, Roster_Name(p), .bind = p, .name = person_status,
                                   .help_arg = bench_help, .action_arg = take_place, .enabled = any_era,
                                   .disabled_help = why_not_era };
    if (!n)
        s_bench[n++] = k_nobody;
    snprintf(s_bench_title, sizeof s_bench_title, "In place of %s", Roster_Name(Roster_InSlot(slot)));
    k_pages[P_BENCH] = (Page){ s_bench_title, s_bench, n };
    push(P_BENCH);
}

static void rebuilt(int page, const char *title, const Item *items, int n)
{
    k_pages[page] = (Page){ title, items, n };
    if (m.page[m.depth] == page) {   /* its list got shorter under the cursor */
        if (m.sel[m.depth] >= n)
            m.sel[m.depth] = n - 1;
        if (m.scroll[m.depth] > 0 && m.scroll[m.depth] + VISIBLE > n)
            m.scroll[m.depth] = n > VISIBLE ? n - VISIBLE : 0;
    }
}
static const char *bank_status(int item)
{
    static char text[8];
    snprintf(text, sizeof text, "x%d", Bank_Count(item));
    return text;
}
static void withdraw_to(int member)
{
    char msg[40];
    if (!Bank_Withdraw(s_bank_item, member)) {
        snprintf(msg, sizeof msg, Tweaks_BagFull(member) ? "%s's bag is full." : "There are no more.",
                 Roster_Name(Roster_InSlot(member)));
        set_notice(msg);
        return;
    }
    snprintf(msg, sizeof msg, "%s takes the %s.", Roster_Name(Roster_InSlot(member)), Tweaks_ItemName(s_bank_item));
    set_notice(msg);
}
static void withdraw(int item)
{
    s_bank_item = item;
    int n = party_members();
    for (int i = 0; i < n; i++)
        s_bank_who[i] = (Item){ IT_ACTION, Roster_Name(Roster_InSlot(i)), .bind = i, .help_arg = who_help,
                                .action_arg = withdraw_to, .enabled = bank_open, .disabled_help = why_not_bank };
    snprintf(s_bank_title, sizeof s_bank_title, "Give %s to", Tweaks_ItemName(item));
    k_pages[P_BANK_WHO] = (Page){ s_bank_title, s_bank_who, n };
    push(P_BANK_WHO);
}
static int item_class(int i) { return Rando_Class((uint16_t)(i << 4)); }
static void build_bank(void)
{
    int n = 0;
    for (int i = 0; i < BANK_ITEMS; i++)
        if (Bank_Count(i))
            s_bank[n++] = (Item){ IT_ACTION, Tweaks_ItemName(i), .bind = i, .name = bank_status, .help_arg = item_help,
                                  .action_arg = withdraw, .enabled = bank_open, .disabled_help = why_not_bank,
                                  .label_class = item_class };
    if (!n)
        s_bank[n++] = k_nothing;
    rebuilt(P_BANK, "Withdraw", s_bank, n);
}

static const char *why_worn(void) { return "Worn, or needed by the story."; }
static void build_bag(void);
static void deposit(int i)
{
    char msg[40];
    snprintf(msg, sizeof msg, "%s is in the bank.", Tweaks_ItemName((Bank_BagItem(s_bag_member, i) & 0xFF0) >> 4));
    bool done = Bank_Deposit(s_bag_member, i);
    build_bag();
    set_notice(done ? msg : "The bank has no room for more.");
}
static int bag_class(int i) { return Rando_Class(Bank_BagItem(s_bag_member, i) & 0xFF0); }
static const char *bag_help(int i) { return item_help((Bank_BagItem(s_bag_member, i) & 0xFF0) >> 4); }
static void build_bag(void)
{
    int n = Bank_BagCount(s_bag_member);
    if (n > 16)
        n = 16;
    for (int i = 0; i < n; i++) {
        uint16_t item = Bank_BagItem(s_bag_member, i);
        bool worn = item & 0x8000;
        s_bag[i] = (Item){ IT_ACTION, Tweaks_ItemName((item & 0xFF0) >> 4), .bind = i, .help_arg = bag_help,
                           .action_arg = deposit, .enabled = worn ? never : bank_open,
                           .disabled_help = worn ? why_worn : why_not_bank, .label_class = bag_class };
    }
    if (!n)
        s_bag[n++] = k_nothing;
    snprintf(s_bag_title, sizeof s_bag_title, "%s's bag", Roster_Name(Roster_InSlot(s_bag_member)));
    rebuilt(P_BAG, s_bag_title, s_bag, n);
}
static void open_bag(int member)
{
    s_bag_member = member;
    build_bag();
    push(P_BAG);
}

static void build_party(void)
{
    int n = 0, size = party_members();
    s_party[n++] = (Item){ IT_HEADER, .label = "Party" };
    for (int i = Rando_OneParty() ? 0 : 1; i < size; i++)
        s_party[n++] = (Item){ IT_ACTION, Roster_Name(Roster_InSlot(i)), .bind = i, .name = slot_status,
                               .help_arg = slot_help, .action_arg = choose_place, .enabled = any_era,
                               .disabled_help = why_not_era };
    if (size < 2) {
        s_party[n] = k_nobody;
        s_party[n++].label = "Nobody else yet";
    }
    s_party[n++] = (Item){ IT_HEADER, .label = "Bank" };
    s_party[n++] = (Item){ IT_PAGE, "Withdraw", "Take something out. Not in dungeons.", .page = P_BANK };
    s_party[n++] = (Item){ IT_PAGE, "Deposit", "Put something in. Not in dungeons.", .page = P_BAG_WHO };
    rebuilt(P_PARTY, "Bank and bench", s_party, n);
    for (int i = 0; i < size; i++)
        s_bag_who[i] = (Item){ IT_ACTION, Roster_Name(Roster_InSlot(i)), .bind = i, .help_arg = who_help,
                               .action_arg = open_bag };
    k_pages[P_BAG_WHO] = (Page){ "Whose bag?", s_bag_who, size };
}
static const Item k_root_party = { IT_PAGE, "Bank and bench", "Change the party, and keep items for later.",
    .page = P_PARTY };

/* While a randomized game is played, Options shows its seed. */
static const char *seed_shown(int unused) { (void)unused; return seed_text(Rando_Seed()); }
static const char *why_seed_shown(void)
{
    static char text[160];
    int o = Rando_Options();
    if (Rando_Rules() < 8)
        return "This game's Randomizer seed.";
    snprintf(text, sizeof text, "Shuffled Shops: %s. Shuffled Party Members: %s. Random Starter: %s. Early Weapon: %s. XP Bundles: %s.",
             o & RANDO_SHUFFLE_SHOPS ? "On" : "Off", o & RANDO_SHUFFLE_PEOPLE ? "On" : "Off",
             o & RANDO_ANY_STARTER ? "On" : "Off", o & RANDO_EARLY_WEAPON ? "On" : "Off",
             o & RANDO_XP_BUNDLES ? "On" : "Off");
    return text;
}
static const Item k_root_seed = { IT_ACTION, "Seed", "", .name = seed_shown, .enabled = never,
    .disabled_help = why_seed_shown };

static void quit_game(int unused)
{
    (void)unused;
    SDL_Event e;
    SDL_zero(e);
    e.type = SDL_EVENT_QUIT;
    SDL_PushEvent(&e);
}
static const Item k_title[] = {
    { IT_ACTION, "Start / Continue", "Start a new game or continue a saved one.", .action_arg = title_start },
    { IT_PAGE, "Randomizer", "The game with its treasures shuffled.", .page = P_RANDO },
    { IT_PAGE, "Options", "Settings, quality of life and cheats.", .page = P_ROOT },
    { IT_ACTION, "Quit game", "Close the game.", .action_arg = quit_game },
};

static const Item k_root_debug = { IT_PAGE, "Debug", "Save anywhere, shops, teleport and items.", .page = P_DEBUG };
static Item k_root_now[12];
static const Item k_root[] = {
    { IT_PAGE, "PC Settings", "Display, sound and controls.", .page = P_PC },
    { IT_PAGE, "Quality of Life", "Helpers that make the game easier.", .page = P_QOL },
    { IT_PAGE, "Cheats", "Change the rules of the game.", .page = P_CHEATS },
};

static const Item k_pc[] = {
    { IT_PAGE, "Display", "Window, resolution and picture.", .page = P_DISPLAY },
    { IT_PAGE, "Audio", "Music and sound effect volume.", .page = P_AUDIO },
    { IT_PAGE, "Controls", "Keys and controller buttons.", .page = P_CONTROLS },
};

#define PAGE(t, items) { t, items, (int)(sizeof(items) / sizeof(items[0])) }
static Page k_pages[P_COUNT] = {
    [P_ROOT]    = { "Options", k_root_now, 0 },   /* see refresh_root */
    [P_TITLE]   = PAGE("Menu", k_title),
    [P_RANDO]   = PAGE("Randomizer", k_rando),
    [P_ERAS]    = PAGE("Generations", k_eras),
    [P_KEYS]    = { "Keys", k_keys, KEYS },
    [P_PARTS]   = { "Parts", k_keys + KEYS, RANDO_KEY_ITEMS - KEYS },
    [P_PC]      = PAGE("PC Settings", k_pc),
    [P_DISPLAY] = PAGE("Display", k_display),
    [P_AUDIO]   = PAGE("Audio", k_audio),
    [P_CONTROLS] = PAGE("Controls", k_controls),
    [P_QOL]     = PAGE("Quality of Life", k_qol),
    [P_QOL_BATTLES] = PAGE("Battles", k_qol_battles),
    [P_QOL_MAPS]  = PAGE("Maps", k_qol_maps),
    [P_QOL_MENUS] = PAGE("Shops and items", k_qol_menus),
    [P_QOL_FAST]  = PAGE("Fast button", k_qol_fast),
    [P_CHEATS]  = PAGE("Cheats", k_cheats),
    [P_SHOPS]   = { "Shops", k_shop_worlds, 0 },   /* filled in by build_world_pages */
    [P_SAVE]    = PAGE("Save / Load", k_save),
    [P_DEBUG]   = PAGE("Debug", k_debug),
    [P_TELEPORT] = { "Teleport", k_tp_worlds, 0 },
    [P_ITEMS]   = { "Give item", k_items, 0 },
    [P_GIVE_WHO] = { "Give", k_give_who, 0 },   /* filled in by give_item */
};


/* ---- state --------------------------------------------------------------------- */


static void refresh_root(void)
{
    /* Rebuilt from what is turned on; the cursor stays on the same entry. */
    const Page *root = &k_pages[P_ROOT];
    int rd = 0;
    while (rd < m.depth && m.page[rd] != P_ROOT)
        rd++;
    const char *was = root->count ? root->items[m.sel[rd] < root->count ? m.sel[rd] : 0].label : NULL;
    int n = 0;
    if (Rando_Eras() && ram_u16(RAM_GAME_SCREEN_INDEX) == SCREEN_MAINGAME) {
        for (int e = 0; e < ERAS; e++)
            k_eras[e].label = Rando_EraName(e);
        k_root_now[n++] = k_root_eras;
        k_root_now[n++] = k_root_party;
        for (int i = 0; i < RANDO_KEY_ITEMS; i++)
            k_keys[i].label = Tweaks_ItemName(Rando_KeyItem(i) >> 4);
    }
    if (Rando_Active() && ram_u16(RAM_GAME_SCREEN_INDEX) == SCREEN_MAINGAME)
        k_root_now[n++] = k_root_track;
    for (unsigned i = 0; i < sizeof k_root / sizeof k_root[0]; i++)
        k_root_now[n++] = k_root[i];
    if (g_settings.qol_debug)
        k_root_now[n++] = k_root_debug;
    if (Rando_Active() && ram_u16(RAM_GAME_SCREEN_INDEX) == SCREEN_MAINGAME)
        k_root_now[n++] = k_root_seed;
    k_root_now[n++] = k_root_title;
    k_pages[P_ROOT].count = n;
    int d = 0;   /* the root's depth: 1 when opened from the title box */
    while (d < m.depth && m.page[d] != P_ROOT)
        d++;
    m.sel[d] = 0;
    for (int i = 0; i < n && was; i++)
        if (k_root_now[i].label == was)
            m.sel[d] = i;
}

static void set_notice(const char *s) { snprintf(m.notice, sizeof m.notice, "%s", s); }

static SDL_Gamepad *menu_pad(void)
{
    SDL_Gamepad *g = m.pad_id ? SDL_GetGamepadFromID(m.pad_id) : NULL;
    return g ? g : input_gamepad();
}

static const Page *cur_page(void) { return &k_pages[m.page[m.depth]]; }
static int *cur_sel(void) { return &m.sel[m.depth]; }

static bool item_enabled(const Item *it) { return !it->enabled || it->enabled(); }
static bool selectable(const Item *it) { return it->type != IT_HEADER; }

static void sound_select(void) { PlaySelectionSound(); }

/* ---- navigation ----------------------------------------------------------------- */

static void keep_in_view(void)
{
    int *sel = cur_sel(), *scroll = &m.scroll[m.depth];
    int n = cur_page()->count;
    if (*sel < *scroll)
        *scroll = *sel;
    if (*sel >= *scroll + VISIBLE)
        *scroll = *sel - VISIBLE + 1;
    /* Keep a header above the first entry in view. */
    if (*scroll > 0 && *sel == *scroll && cur_page()->items[*scroll - 1].type == IT_HEADER)
        (*scroll)--;
    if (*scroll > n - VISIBLE)
        *scroll = n > VISIBLE ? n - VISIBLE : 0;
    if (*scroll < 0)
        *scroll = 0;
}

static void first_selectable(void)
{
    const Page *p = cur_page();
    int *sel = cur_sel();
    *sel = 0;
    while (*sel < p->count - 1 && !selectable(&p->items[*sel]))
        (*sel)++;
    m.scroll[m.depth] = 0;
    keep_in_view();
}

static void move(int dir)
{
    const Page *p = cur_page();
    if (p->count == 0)
        return;
    int s = *cur_sel();
    for (int tries = 0; tries < p->count; tries++) {
        s = (s + dir + p->count) % p->count;
        if (selectable(&p->items[s]))
            break;
    }
    *cur_sel() = s;
    m.blink = 0;
    m.notice[0] = 0;
    m.armed = NULL;
    keep_in_view();
}

static void push(int page)
{
    if (m.depth + 1 >= MAX_DEPTH)
        return;
    if (page == P_TRACK)
        build_tracker();
    else if (page == P_PARTY)
        build_party();
    else if (page == P_BANK)
        build_bank();
    m.depth++;
    m.page[m.depth] = page;
    m.notice[0] = 0;
    first_selectable();
    m.anim = 0;
    m.blink = 0;
}

static void start_close(void)
{
    m.closing = true;
    m.close_anim = 0;
}

static void back(void)
{
    sound_select();
    if (m.depth == 0) {
        start_close();
        return;
    }
    m.depth--;
    if (m.page[m.depth] == P_BANK)   /* what was taken out is gone from it */
        build_bank();
    m.anim = 0;
    m.blink = 0;
    m.notice[0] = 0;
}

static void change(const Item *it, int delta)
{
    if (!item_enabled(it))
        return;
    switch (it->type) {
    case IT_TOGGLE:
        it->set(!it->get());
        break;
    case IT_CHOICE: {
        int n = it->count();
        if (n > 1)
            it->set((it->get() + delta + n) % n);
        break;
    }
    case IT_SLIDER: {
        int v = it->get() + delta * it->step;
        v = v < it->min ? it->min : v > it->max ? it->max : v;
        if (v != it->get())
            it->set(v);
        break;
    }
    default:
        return;
    }
    sound_select();
}

static void confirm(void)
{
    const Page *p = cur_page();
    if (p->count == 0)
        return;
    const Item *it = &p->items[*cur_sel()];
    if (!item_enabled(it))
        return;
    switch (it->type) {
    case IT_PAGE:
        sound_select();
        push(it->page);
        break;
    case IT_ACTION:
        sound_select();
        if (it->confirm_twice && m.armed != it) {
            /* Writing over a saved game, loading, leaving for the title:
             * ask once. */
            char what[24];
            snprintf(what, sizeof what, "%s", it->name ? it->name(it->bind) : "");
            if (strcmp(what, "Empty") != 0) {
                m.armed = it;
                set_notice(it->action_arg == save_to ? "Press again to write over it."
                                                     : "Press again to confirm.");
                break;
            }
        }
        m.armed = NULL;
        if (it->action_arg)
            it->action_arg(it->bind);
        else
            it->action();
        break;
    case IT_TOGGLE:
    case IT_CHOICE:
        change(it, +1);
        break;
    case IT_KEY:
    case IT_PADBTN:
        sound_select();
        m.capture = it;
        m.repeat_dir = 0;
        m.notice[0] = 0;
        break;
    default:
        break;
    }
}

/* ---- changing keys and buttons ------------------------------------------------------ */

/* A Mega Drive button with no key or no controller button left gets a
 * note, so the player knows before going back to the game. */
static void note_unbound(bool keys, int changed)
{
    for (int i = 0; i <= BTN_COUNT; i++) {
        int b = i == 0 ? changed : i - 1;      /* the button just changed first */
        bool none = keys ? input_key(b, 0) == SDLK_UNKNOWN && input_key(b, 1) == SDLK_UNKNOWN
                         : input_pad_button(b) == SDL_GAMEPAD_BUTTON_INVALID;
        if (none) {
            if (keys && b == BTN_MENU)
                snprintf(m.notice, sizeof m.notice, "No Menu key now: Escape opens it.");
            else
                snprintf(m.notice, sizeof m.notice, "%s has no %s now.", k_btn_label[b],
                         keys ? "key" : "button");
            return;
        }
    }
}

/* The new key becomes the first for its button and the old first key the
 * second. A key does one thing: it is taken off any other button. */
static void bind_key(int btn, SDL_Keycode k)
{
    SDL_Keycode first = input_key(btn, 0);
    for (int b = 0; b < BTN_COUNT; b++)
        for (int slot = 0; slot < INPUT_KEY_SLOTS; slot++)
            if (input_key(b, slot) == k && !(b == btn && slot == 0))
                input_set_key(b, slot, SDLK_UNKNOWN);
    input_set_key(btn, 0, k);
    if (first != k)
        input_set_key(btn, 1, first);
    note_unbound(true, btn);
    controls_changed();
}

/* A controller button already used elsewhere swaps with this one. */
static void bind_pad(int btn, SDL_GamepadButton pb)
{
    SDL_GamepadButton old = input_pad_button(btn);
    for (int b = 0; b < BTN_COUNT; b++)
        if (b != btn && input_pad_button(b) == pb)
            input_set_pad_button(b, old);
    input_set_pad_button(btn, pb);
    note_unbound(false, btn);
    controls_changed();
}

static void end_capture(void)
{
    if (!m.notice[0])
        note_unbound(m.capture->type == IT_KEY, m.capture->bind);
    m.capture = NULL;
    m.blink = 0;
    sound_select();
}

/* While waiting for a key or button, every event comes here and nothing
 * else sees it: the press that is being bound doesn't move or close the
 * menu, and it doesn't reach the game. */
static void capture_event(const SDL_Event *ev)
{
    const Item *it = m.capture;
    switch (ev->type) {
    case SDL_EVENT_KEY_DOWN:
        if (ev->key.repeat)
            return;
        if (ev->key.key == SDLK_ESCAPE ||
            (it->bind != BTN_MENU && input_is_menu_key(ev->key.key))) {   /* cancel */
            end_capture();
        } else if (it->type == IT_KEY && ev->key.key == SDLK_BACKSPACE) {   /* clear */
            input_set_key(it->bind, 0, SDLK_UNKNOWN);
            input_set_key(it->bind, 1, SDLK_UNKNOWN);
            note_unbound(true, it->bind);
            controls_changed();
            end_capture();
        } else if (it->type == IT_KEY) {
            bind_key(it->bind, ev->key.key);
            end_capture();
        }
        return;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN: {
        SDL_GamepadButton b = (SDL_GamepadButton)ev->gbutton.button;
        m.pad_id = ev->gbutton.which;
        if (b == SDL_GAMEPAD_BUTTON_GUIDE || (it->bind != BTN_MENU && input_is_menu_pad(b)) ||
            (it->type == IT_KEY && b == SDL_GAMEPAD_BUTTON_EAST)) {
            end_capture();                                  /* cancel */
        } else if (it->type == IT_PADBTN) {
            bind_pad(it->bind, b);
            end_capture();
        }
        return;
    }
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (ev->button.button == SDL_BUTTON_RIGHT)
            end_capture();
        return;
    default:
        return;   /* motion, wheel, sticks, releases: ignored */
    }
}

static void left_right(int dir)
{
    const Page *p = cur_page();
    if (p->count)
        change(&p->items[*cur_sel()], dir);
}

/* ---- open / close ----------------------------------------------------------------- */

void f1menu_init(void)
{
    ov_init();
    memset(&m, 0, sizeof m);
    build_world_pages();
    k_pages[P_ITEMS].count = build_items();
    refresh_root();
}

bool f1menu_is_open(void) { return m.open; }

void f1menu_open(void)
{
    if (m.open)
        return;
    m.open = true;
    m.closing = false;
    m.depth = 0;
    m.page[0] = P_ROOT;
    refresh_root();
    first_selectable();
    m.anim = 0;
    m.blink = 0;
    sound_select();
}

void f1menu_open_title(void)
{
    if (m.open)
        return;
    f1menu_open();
    m.page[0] = P_TITLE;
    first_selectable();
}

/* ---- input ---------------------------------------------------------------------------- */

static void value_text(const Item *it, char *buf, size_t n);

/* The pages that choose who walks along show the face of whoever is under
 * the cursor, in a window of its own beside the list. */
#define FACE_W 10
static bool faces_shown(void) { return m.page[m.depth] == P_PARTY || m.page[m.depth] == P_BENCH; }
static int  win_w(void) { return faces_shown() ? WIN_W - FACE_W : WIN_W; }

/* Where the entries are on screen. */
static int page_rows(void)
{
    int n = cur_page()->count;
    return n < VISIBLE ? (n ? n : 1) : VISIBLE;
}
static int value_end(void) { return WIN_X + win_w() - 2; }

/* Entry under the mouse (overlay cell), or -1. */
static int item_at(int col, int row)
{
    if (col <= WIN_X || col >= WIN_X + win_w() - 1)
        return -1;
    int top = PAGE_Y + 1;
    if (row < top || row >= top + page_rows() * 2)
        return -1;
    int i = m.scroll[m.depth] + (row - top) / 2;
    return i < cur_page()->count ? i : -1;
}

static void mouse_to_cell(float wx, float wy, int *col, int *row)
{
    /* Window coordinates to the 320x224 picture (handles scaling and the
     * black borders). */
    float x = wx, y = wy;
    SDL_Window *w = SDL_GetMouseFocus();
    SDL_Renderer *r = w ? SDL_GetRenderer(w) : NULL;
    if (r)
        SDL_RenderCoordinatesFromWindow(r, wx, wy, &x, &y);
    *col = x < 0 ? -1 : (int)(x / 8);
    *row = y < 0 ? -1 : (int)(y / 8);
}

static void mouse_click(int col, int row, bool right)
{
    m.dev = DEV_MOUSE;
    if (right) {
        back();
        return;
    }
    int i = item_at(col, row);
    if (i < 0)
        return;
    const Item *it = &cur_page()->items[i];
    if (!selectable(it))
        return;
    *cur_sel() = i;
    if (it->type == IT_CHOICE || it->type == IT_SLIDER) {
        /* The arrows either side of the value, or a point on a slider. */
        char buf[48];
        value_text(it, buf, sizeof buf);
        int start = value_end() - (int)strlen(buf);
        int gt = start + (int)(strchr(buf, '>') - buf);
        if (col >= start && col <= start + 1 && !(it->type == IT_SLIDER && col == start + 1)) {
            change(it, -1);
            return;
        }
        if (col >= gt - (it->type == IT_SLIDER ? 0 : 1) && col < value_end()) {
            change(it, +1);
            return;
        }
        if (it->type == IT_SLIDER && col > start && col < gt && item_enabled(it)) {
            int v = it->min + (col - start) * (it->max - it->min) / 10;
            v = v / it->step * it->step;
            if (v != it->get()) {
                it->set(v);
                sound_select();
            }
            return;
        }
    }
    confirm();
}

static void pad_dir(int dir)
{
    switch (dir) {
    case 1: move(-1); break;
    case 2: move(+1); break;
    case 3: left_right(-1); break;
    case 4: left_right(+1); break;
    default: break;
    }
}

bool f1menu_event(const SDL_Event *ev)
{
    if (m.open && m.capture) {
        bool mine = ev->type != SDL_EVENT_QUIT && ev->type != SDL_EVENT_GAMEPAD_ADDED &&
                    ev->type != SDL_EVENT_GAMEPAD_REMOVED && ev->type != SDL_EVENT_KEY_UP &&
                    !(ev->type >= SDL_EVENT_WINDOW_FIRST && ev->type <= SDL_EVENT_WINDOW_LAST);
        if (mine)
            capture_event(ev);
        return mine;
    }
    /* Escape is a second Menu key that can't be rebound: it opens the menu
     * (it never quits the game), and inside it goes back a page as usual. */
    if (ev->type == SDL_EVENT_KEY_DOWN && ev->key.key == SDLK_ESCAPE && !ev->key.repeat && !m.open) {
        m.dev = DEV_KEYBOARD;
        f1menu_open();
        return true;
    }
    if (ev->type == SDL_EVENT_KEY_DOWN && input_is_menu_key(ev->key.key) && !ev->key.repeat) {
        if (!m.open) {
            m.dev = DEV_KEYBOARD;
            f1menu_open();
        } else if (!m.closing) {
            sound_select();
            start_close();
        }
        return true;
    }
    /* On a controller, the Menu button (Select by default: the game never
     * uses it) opens it; it, or Guide, closes it again below. */
    if (ev->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN &&
        input_is_menu_pad((SDL_GamepadButton)ev->gbutton.button) && !m.open) {
        m.dev = DEV_PAD;
        m.pad_id = ev->gbutton.which;
        f1menu_open();
        return true;
    }
    if (!m.open)
        return false;

    switch (ev->type) {
    case SDL_EVENT_KEY_DOWN:
        m.dev = DEV_KEYBOARD;
        if (m.closing)
            return true;
        switch (ev->key.key) {
        case SDLK_UP:    move(-1); break;
        case SDLK_DOWN:  move(+1); break;
        case SDLK_LEFT:  left_right(-1); break;
        case SDLK_RIGHT: left_right(+1); break;
        case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE:
            if (!ev->key.repeat) confirm();
            break;
        case SDLK_ESCAPE: case SDLK_BACKSPACE:
            if (!ev->key.repeat) back();
            break;
        default:
            if (cur_page()->count)
                type_seed(ev->key.key, &cur_page()->items[*cur_sel()]);
            break;
        }
        return true;
    case SDL_EVENT_KEY_UP:
        return true;
    case SDL_EVENT_MOUSE_MOTION: {
        int col, row;
        mouse_to_cell(ev->motion.x, ev->motion.y, &col, &row);
        int i = item_at(col, row);
        if (i >= 0 && selectable(&cur_page()->items[i]) && i != *cur_sel()) {
            *cur_sel() = i;
            m.blink = 0;
        }
        m.dev = DEV_MOUSE;
        return true;
    }
    case SDL_EVENT_MOUSE_BUTTON_DOWN: {
        if (m.closing)
            return true;
        int col, row;
        mouse_to_cell(ev->button.x, ev->button.y, &col, &row);
        if (ev->button.button == SDL_BUTTON_LEFT)
            mouse_click(col, row, false);
        else if (ev->button.button == SDL_BUTTON_RIGHT)
            mouse_click(col, row, true);
        return true;
    }
    case SDL_EVENT_MOUSE_WHEEL:
        m.dev = DEV_MOUSE;
        if (!m.closing) {
            const Page *p = cur_page();
            const Item *it = p->count ? &p->items[*cur_sel()] : NULL;
            int d = ev->wheel.y > 0 ? -1 : ev->wheel.y < 0 ? 1 : 0;
            if (it && (it->type == IT_CHOICE || it->type == IT_SLIDER))
                change(it, -d);
            else if (d)
                move(d);
        }
        return true;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        return true;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        m.dev = DEV_PAD;
        m.pad_id = ev->gbutton.which;
        if (m.closing)
            return true;
        if (input_is_menu_pad((SDL_GamepadButton)ev->gbutton.button) ||
            ev->gbutton.button == SDL_GAMEPAD_BUTTON_GUIDE) {
            sound_select();
            start_close();
            return true;
        }
        switch (ev->gbutton.button) {
        case SDL_GAMEPAD_BUTTON_DPAD_UP:    pad_dir(1); m.repeat_dir = 1; m.repeat_timer = 0; break;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN:  pad_dir(2); m.repeat_dir = 2; m.repeat_timer = 0; break;
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT:  pad_dir(3); m.repeat_dir = 3; m.repeat_timer = 0; break;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: pad_dir(4); m.repeat_dir = 4; m.repeat_timer = 0; break;
        case SDL_GAMEPAD_BUTTON_SOUTH: confirm(); break;
        case SDL_GAMEPAD_BUTTON_EAST:  back(); break;
        default: break;
        }
        return true;
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        m.repeat_dir = 0;
        return true;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
        /* The left stick works like the d-pad. */
        if (ev->gaxis.axis != SDL_GAMEPAD_AXIS_LEFTX && ev->gaxis.axis != SDL_GAMEPAD_AXIS_LEFTY)
            return true;
        const int dead = 16000;
        int dir = 0;
        if (ev->gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY)
            dir = ev->gaxis.value < -dead ? 1 : ev->gaxis.value > dead ? 2 : 0;
        else
            dir = ev->gaxis.value < -dead ? 3 : ev->gaxis.value > dead ? 4 : 0;
        bool same_axis = (ev->gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY) == (m.repeat_dir == 1 || m.repeat_dir == 2);
        if (dir && dir != m.repeat_dir) {
            m.dev = DEV_PAD;
            m.pad_id = ev->gaxis.which;
            if (!m.closing)
                pad_dir(dir);
            m.repeat_dir = dir;
            m.repeat_timer = 0;
        } else if (!dir && same_axis) {
            m.repeat_dir = 0;
        }
        return true;
    }
    default:
        return false;
    }
}

void f1menu_update(void)
{
    if (!m.open)
        return;
    m.anim++;
    m.blink++;
    if (m.closing) {
        if (++m.close_anim > WIN_W / 2 + 1) {
            m.open = false;
            m.closing = false;
        }
        return;
    }
    /* Held d-pad or stick on a controller: repeat after 20 frames, then
     * every 6 (keyboard repeat comes from the system). */
    if (m.repeat_dir) {
        m.repeat_timer++;
        if (m.repeat_timer >= 20 && (m.repeat_timer - 20) % 6 == 0)
            pad_dir(m.repeat_dir);
    }
}

/* ---- drawing ------------------------------------------------------------------------------ */

static const char *pad_name(SDL_GamepadButton b)
{
    const char *s = button_label(b);
    if (!strcmp(s, "Bottom")) return "A";      /* no label known: Xbox names */
    if (!strcmp(s, "Right"))  return "B";
    return s;
}

static void prompt_line(char *out, size_t n, const Item *it)
{
    if (m.capture) {
        if (m.capture->type == IT_KEY)
            snprintf(out, n, m.dev == DEV_PAD ? "%s:Cancel" : "Esc:Cancel  Backspace:Clear",
                     pad_name(SDL_GAMEPAD_BUTTON_EAST));
        else
            snprintf(out, n, m.dev == DEV_MOUSE ? "Right click:Cancel" :
                             m.dev == DEV_PAD ? "Select:Cancel" : "Esc:Cancel");
        return;
    }
    bool adjustable = it && item_enabled(it) && (it->type == IT_CHOICE || it->type == IT_SLIDER);
    if (it && !item_enabled(it)) {   /* nothing to do here but go back */
        if (m.dev == DEV_MOUSE)    snprintf(out, n, "Right click:Back");
        else if (m.dev == DEV_PAD) snprintf(out, n, "%s:Back", pad_name(SDL_GAMEPAD_BUTTON_EAST));
        else                       snprintf(out, n, "Esc:Back");
        return;
    }
    const char *ok = !it || it->action_arg != toggle_junk ? "OK" : Rando_PlaceJunked(it->bind) ? "Unjunk" : "Junk";
    switch (m.dev) {
    case DEV_MOUSE:
        if (adjustable) snprintf(out, n, "Click:Change  Right click:Back");
        else            snprintf(out, n, "Click:%s  Right click:Back", ok);
        break;
    case DEV_PAD: {
        char a[16], b[16];
        snprintf(a, sizeof a, "%s", pad_name(SDL_GAMEPAD_BUTTON_SOUTH));
        snprintf(b, sizeof b, "%s", pad_name(SDL_GAMEPAD_BUTTON_EAST));
        if (adjustable) snprintf(out, n, "Left/Right:Change  %s:Back", b);
        else            snprintf(out, n, "%s:%s  %s:Back", a, ok, b);
        break;
    }
    default:
        if (adjustable) snprintf(out, n, "Left/Right:Change  Esc:Back");
        else            snprintf(out, n, "Enter:%s  Esc:Back", ok);
        break;
    }
}

static void value_text(const Item *it, char *buf, size_t n)
{
    buf[0] = 0;
    if ((it->type == IT_TOGGLE || it->type == IT_CHOICE || it->type == IT_SLIDER) && !it->get) {
        if (it->type == IT_TOGGLE)
            snprintf(buf, n, "Off");   /* a placeholder for something to come */
        return;
    }
    switch (it->type) {
    case IT_TOGGLE:
        snprintf(buf, n, "%s", it->get() ? "On" : "Off");
        break;
    case IT_CHOICE:
        snprintf(buf, n, "<%s>", it->name(it->get()));
        break;
    case IT_SLIDER: {
        /* <==========>  ten steps, then the number. */
        int span = it->max - it->min, v = it->get() - it->min;
        int filled = span ? (v * 10 + span / 2) / span : 0;
        char bar[16];
        for (int i = 0; i < 10; i++)
            bar[i] = i < filled ? '=' : '-';
        bar[10] = 0;
        snprintf(buf, n, "<%s>%3d", bar, it->get());
        break;
    }
    case IT_PAGE:
        snprintf(buf, n, ">");
        break;
    case IT_KEY: {
        char a[24], b[24];
        key_label(input_key(it->bind, 0), a, sizeof a);
        key_label(input_key(it->bind, 1), b, sizeof b);
        if (input_key(it->bind, 1) == SDLK_UNKNOWN)
            snprintf(buf, n, "%.20s", a);
        else
            snprintf(buf, n, "%.11s  %.11s", a, b);
        break;
    }
    case IT_PADBTN:
        snprintf(buf, n, "%s", button_label(input_pad_button(it->bind)));
        break;
    case IT_ACTION:
        if (it->name)
            snprintf(buf, n, "%s", it->name(it->bind));
        break;
    default:
        break;
    }
}

static void draw_value(int row, const Item *it, uint16_t pal)
{
    char buf[48];
    value_text(it, buf, sizeof buf);
    if (!buf[0])
        return;
    if (it->type == IT_ACTION && !it->label[0]) {   /* a saved game: the whole row */
        int room = value_end() - (WIN_X + 2);
        if (room >= 0 && room < (int)sizeof buf)
            buf[room] = 0;
        ov_text(WIN_X + 2, row, buf, pal);
        return;
    }
    ov_text(value_end() - (int)strlen(buf), row, buf, pal);
}

/* The help line. The window holds 34 characters; a longer text rolls
 * along a character at a time, waiting a moment at each end, so all of
 * it can be read. */
#define HELP_COLS       34
#define HELP_HOLD       75   /* frames shown still at the start and the end */
#define HELP_STEP       8    /* frames per character */

static void help_line(const char *help)
{
    static char shown[160];
    static int  tick;
    if (strcmp(shown, help) != 0) {   /* a new text starts from its beginning */
        snprintf(shown, sizeof shown, "%s", help);
        tick = 0;
    }
    int len = (int)strlen(shown);
    int offset = 0;
    if (len > HELP_COLS) {
        int travel = (len - HELP_COLS) * HELP_STEP;
        int t = tick++ % (HELP_HOLD + travel + HELP_HOLD);
        if (t >= HELP_HOLD)
            offset = (t - HELP_HOLD) / HELP_STEP;
        if (offset > len - HELP_COLS)
            offset = len - HELP_COLS;
    }
    char line[HELP_COLS + 1];
    snprintf(line, sizeof line, "%s", shown + offset);
    ov_text(3, 24, line, OV_PAL_TEXT);
}

/* The objective's window, from row y down to the help box: its name in
 * the top border, then the text cut at spaces into rows of its width. */
static int objective_h(int y) { return 22 - y; }
static void draw_objective(int y, const char *text)
{
    int h = objective_h(y);
    ov_window(WIN_X, y, WIN_W, h);
    static const char k_title[] = " Objective ";
    for (int i = 0; k_title[i]; i++)
        ov_put(WIN_X + 2 + i, y, (uint16_t)(OV_PAL_HEADER | (k_title[i] == ' ' ? OV_TILE_BLANK : (uint8_t)k_title[i])));
    /* Cut at spaces into lines of the window's width. */
    enum { MAX_LINES = 12 };
    char lines[MAX_LINES][48];
    int n = 0, width = WIN_W - 4;
    const char *t = text;
    while (*t && n < MAX_LINES) {
        int len = (int)strlen(t), cut = len;
        if (len > width) {
            cut = width;
            while (cut > 0 && t[cut] != ' ')
                cut--;
            if (cut == 0)
                cut = width;
        }
        snprintf(lines[n++], sizeof lines[0], "%.*s", cut, t);
        t += cut;
        while (*t == ' ')
            t++;
    }
    /* More lines than fit: they roll up one at a time, wait at the end,
     * and start over, like the help line slides. */
    int fit = (h - 2) / 2;
    if (fit < 1)
        fit = 1;
    int first = 0;
    static const char *s_text;
    static unsigned s_tick;
    if (text != s_text) {
        s_text = text;
        s_tick = 0;
    }
    if (n > fit) {
        enum { HOLD = 150, STEP = 90 };
        int extra = n - fit;
        unsigned t2 = s_tick++ % (unsigned)(HOLD + extra * STEP + HOLD);
        if (t2 >= HOLD)
            first = (int)((t2 - HOLD) / STEP) + 1;
        if (first > extra)
            first = extra;
    }
    for (int i = 0; i < fit && first + i < n; i++)
        ov_text(WIN_X + 2, y + 2 + i * 2, lines[first + i], OV_PAL_TEXT);
}

static void draw_more(int row)
{
    /* The game's "more" marker (draw_more_arrows): a dot either side of
     * the word in the big letters. */
    static const uint16_t k_more[] = { 0x17, 0xAC, 0xAE, 0xB1, 0xA4, 0x17 };
    int x = WIN_X + win_w() / 2 - 3;
    for (int i = 0; i < 6; i++)
        ov_put(x + i, row, k_more[i]);
}

/* A short note in the corner while the game runs (the zoom keys). */
static struct { char text[36]; int frames; } s_toast;   /* 35 letters fill the screen */

void f1menu_toast(const char *text)
{
    snprintf(s_toast.text, sizeof s_toast.text, "%s", text);
    s_toast.frames = strlen(text) > 23 ? 180 : 90;   /* time to read it */
}

#define NOTICES 4
#define NOTICE_FRAMES 180
static char s_notice[NOTICES][40];   /* 1, 2: blue or gold text from here; 3: white again */
static int  s_notices, s_notice_frames;

void f1menu_notice(const char *text)
{
    if (s_notices < NOTICES)
        snprintf(s_notice[s_notices++], sizeof s_notice[0], "%s", text);
}

bool f1menu_noticing(void) { return s_notices > 0; }

static uint16_t class_pal(int k)
{
    return k == RANDO_PROGRESSION ? OV_PAL_GOLD : k == RANDO_USEFUL ? OV_PAL_BLUE : OV_PAL_TEXT;
}

static bool draw_toast(void)
{
    char text[40] = "";
    if (s_toast.frames > 0) {
        s_toast.frames--;
        s_notice_frames = 0;   /* the notice it covers gets its full time after it */
        snprintf(text, sizeof text, "%s", s_toast.text);
    } else if (s_notices) {
        memcpy(text, s_notice[0], sizeof text);
        if (++s_notice_frames >= NOTICE_FRAMES) {
            s_notice_frames = 0;
            s_notices--;
            memmove(s_notice[0], s_notice[1], sizeof s_notice - sizeof s_notice[0]);
        }
    } else {
        return false;
    }
    int n = 0;
    for (const char *p = text; *p; p++)
        n += *p > 3;
    ov_window(1, 0, n + 4, 4);
    uint16_t pal = OV_PAL_TEXT;
    int x = 3;
    for (const char *p = text; *p; p++)
        if (*p <= 3)
            pal = class_pal(*p % 3);
        else
            x = ov_text(x, 2, (char[2]){ *p, 0 }, pal);
    return true;
}

/* The info box (QoL): up to four lines on the item or technique under the game's cursor,
 * at the bottom of the screen, or the top when the list is low. */
static bool draw_item_info(void)
{
    uint16_t item;
    int y;
    if (!Tweaks_HoveredItem(&item, &y))
        return false;
    char l[ITEM_INFO_LINES][ITEM_INFO_LEN] = { "" };
    if (Rando_IsKeyItem(item)) {
        for (int i = 0; i < RANDO_KEY_ITEMS; i++)
            if (Rando_KeyItem(i) == (item & 0xFF0))
                snprintf(l[0], sizeof l[0], "%s", key_help(i));
    } else if (!Rando_ContentsInfo(item, l[0], l[1], ITEM_INFO_LEN)) {
        Tweaks_ItemInfo(item, l);
    }
    ov_window(0, y, 40, 6);
    if (l[2][0]) {   /* more than two: a line on every row */
        for (int i = 0; i < ITEM_INFO_LINES; i++)
            ov_line(2, y + 1 + i, l[i], OV_PAL_TEXT);
    } else {
        ov_text(2, y + 2, l[0], OV_PAL_TEXT);
        ov_text(2, y + 4, l[1], OV_PAL_TEXT);
    }
    return true;
}

#define FACE_X (WIN_X + WIN_W - FACE_W)
static int face_at_cursor(void)
{
    const Page *p = cur_page();
    const Item *it = faces_shown() && p->count ? &p->items[*cur_sel()] : NULL;
    return !it ? NOBODY : it->action_arg == choose_place ? Roster_InSlot(it->bind) :
           it->action_arg == take_place ? it->bind : NOBODY;
}

static void draw_face(uint32_t *pixels, int person)
{
    static int      s_who = NOBODY;
    static uint8_t  s_face[64 * 64];
    static uint16_t s_colours[16];
    if (person != s_who && !Roster_Portrait(person, s_face, s_colours))
        return;
    s_who = person;
    uint32_t *out = pixels + (PAGE_Y + 1) * 8 * 320 + (FACE_X + 1) * 8;
    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 64; x++)
            if (s_face[y * 64 + x])
                out[y * 320 + x] = vdp_color_to_argb(s_colours[s_face[y * 64 + x]]);
}

void f1menu_render(uint32_t *pixels)
{
    if (!m.open) {
        ov_clear();
        bool info = draw_item_info();
        bool toast = draw_toast();
        if (info || toast)
            ov_render(pixels);
        return;
    }
    s_toast.frames = 0;
    ov_clear();
    const Page *p = cur_page();

    /* Title. */
    int tw = (int)strlen(p->title) + 4;
    int tx = 20 - tw / 2;
    ov_window(tx, 0, tw, 4);
    ov_text(tx + 2, 2, p->title, OV_PAL_TEXT);

    /* Entries. */
    int rows = page_rows();
    int h = rows * 2 + 2;
    ov_window(WIN_X, PAGE_Y, win_w(), h);
    int face = face_at_cursor();
    if (face != NOBODY)
        ov_window(FACE_X, PAGE_Y, FACE_W, FACE_W);
    int scroll = m.scroll[m.depth];
    for (int i = 0; i < rows && scroll + i < p->count; i++) {
        const Item *it = &p->items[scroll + i];
        int row = PAGE_Y + 2 + i * 2;
        if (it->type == IT_HEADER) {
            ov_text(WIN_X + 1, row, it->label, OV_PAL_HEADER);
            continue;
        }
        uint16_t pal = item_enabled(it) && !(it->grey && it->grey(it->bind)) ? OV_PAL_TEXT : OV_PAL_GREY;
        bool grey = pal == OV_PAL_GREY;
        ov_text(WIN_X + 2, row, it->label, grey || !it->label_class ? pal : class_pal(it->label_class(it->bind)));
        if (it == m.capture)
            ov_text(value_end() - 3, row, "...", OV_PAL_CURSOR);
        else
            draw_value(row, it, grey || !it->value_class ? pal : class_pal(it->value_class(it->bind)));
        /* The blinking cursor: on for 8 frames, off for 8. */
        if (scroll + i == *cur_sel() && ((m.blink & 8) == 0 || m.capture) && !m.closing)
            ov_set_pal(WIN_X + 1, row, win_w() - 2, OV_PAL_CURSOR);
    }
    if (p->count == 0)
        ov_text(WIN_X + 2, PAGE_Y + 2, "Nothing here yet.", OV_PAL_GREY);
    if (scroll > 0)
        draw_more(PAGE_Y);
    if (scroll + rows < p->count)
        draw_more(PAGE_Y + h - 1);

    /* The current objective, under the first page (Quality of Life). */
    const char *goal = m.depth == 0 && g_settings.qol_objective ? Objective_Current() : NULL;
    int goal_y = PAGE_Y + h;
    if (goal && objective_h(goal_y) >= 6)
        draw_objective(goal_y, goal);
    else
        goal = NULL;

    /* Help and buttons. */
    const Item *it = p->count ? &p->items[*cur_sel()] : NULL;
    ov_window(1, 22, 38, 6);
    if (it) {
        const char *help = it->help_arg ? it->help_arg(it->bind) : it->help ? it->help : "";
        if (!item_enabled(it) && it->disabled_help)
            help = it->disabled_help();
        char wait[40];
        if (m.capture) {
            snprintf(wait, sizeof wait, "Press a %s for %s.",
                     m.capture->type == IT_KEY ? "key" : "button", k_btn_label[m.capture->bind]);
            help = wait;
        } else if (m.notice[0]) {
            help = m.notice;
        }
        help_line(help);
    }
    char prompt[64];
    prompt_line(prompt, sizeof prompt, it);
    ov_text(3, 26, prompt, OV_PAL_HEADER);

    /* Opening (or closing) from the middle, a column a side per frame. */
    int k = m.closing ? WIN_W / 2 - m.close_anim : m.anim;
    if (k < 0)
        k = 0;
    ov_reveal(tx, 0, tw, 4, k);
    ov_reveal(WIN_X, PAGE_Y, win_w(), h, k);
    if (face != NOBODY)
        ov_reveal(FACE_X, PAGE_Y, FACE_W, FACE_W, k);
    ov_reveal(1, 22, 38, 6, k);
    if (goal)
        ov_reveal(WIN_X, goal_y, WIN_W, objective_h(goal_y), k);
    if (m.closing && m.close_anim > WIN_W / 2)
        return;
    ov_render(pixels);
    if (face != NOBODY && k >= FACE_W / 2)
        draw_face(pixels, face);
}
