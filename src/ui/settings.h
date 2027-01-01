/*
 * settings.h - the player's PC settings, kept in our own file.
 *
 * They live in settings.cfg in the folder the game is started from (next
 * to rom/), one "key = value" per line. Nothing here is ever written to the
 * game's save RAM or .srm file.
 */
#ifndef PS3_UI_SETTINGS_H
#define PS3_UI_SETTINGS_H

#include <stdbool.h>

typedef enum { WINMODE_WINDOWED, WINMODE_BORDERLESS, WINMODE_FULLSCREEN, WINMODE_COUNT } WindowMode;
typedef enum { SCALING_INTEGER, SCALING_FIT, SCALING_STRETCH, SCALING_COUNT } Scaling;

typedef struct Settings {
    /* Display */
    int        window_mode;    /* WindowMode */
    int        window_scale;   /* 1..8, windowed only */
    int        fs_width, fs_height, fs_refresh_mhz;   /* fullscreen mode; 0 = the desktop's */
    int        scaling;        /* Scaling */
    bool       vsync;
    bool       battle_parallax;   /* the battle ground scrolls too (Tweaks_BattleScroll) */
    int        text_speed;   /* 0 the save's own, 1-9 the game's speeds, 10 instant */
    /* Audio, 0-100 */
    int        volume_master, volume_music, volume_effects;
    bool       mute_unfocused;   /* silent while another window has focus */
    bool       pad_in_background;   /* the controller still plays while another window has focus */
    /* Quality of Life (choices: index into the lists in game/tweaks.c) */
    int        qol_encounter;    /* random battle rate, x0 ... x50 */
    int        qol_bench_exp;    /* Randomizer: 0 none, 1 half, 2 as much as the party */
    int        qol_exp, qol_meseta;   /* battle reward multipliers */
    int        qol_zoom_world, qol_zoom_town;   /* 0 off, 1 x1.5, 2 x2 */
    bool       qol_minimap;
    bool       qol_minimap_marks;   /* chests and exits in dungeons, places on the world map */
    int        qol_walk_speed;   /* while Fast is held: 0 off, 1-4 x1.5 to x3 */
    bool       qol_event_skip;   /* Fast also hurries events and text along */
    bool       qol_objective;    /* the F1 menu shows the current objective */
    bool       qol_debug;        /* the F1 menu shows its Debug page */
    bool       qol_shop_remember;   /* shops go back to the list after each sale or purchase */
    bool       qol_scroll_items;    /* item lists scroll a line at a time instead of by pages */
    bool       qol_item_info;       /* a box on the item or technique under the cursor */
    bool       qol_equip_marks;     /* buying equipment: up / down / = / x after each name */
    bool       qol_seven_files;     /* seven save files instead of the game's two */
    /* The Randomizer's next new game (rando.h) */
    bool       qol_auto_save;       /* entering a map saves, in a file of its own */
    bool       rando_shops, rando_people, rando_starter, rando_weapon, rando_bundles, rando_spoiler;
    /* Cheats */
    bool       cheat_inf_hp, cheat_inf_tp, cheat_level_up;
} Settings;

extern Settings g_settings;

void settings_defaults(Settings *s);
/* Reads `path` over the defaults; a missing file just leaves the defaults. */
void settings_load(const char *path);
/* Writes the current settings to the path given to settings_load. */
void settings_save(void);
/* True when settings_load was given a path, so changes can be saved. */
bool settings_have_file(void);
/* Puts the audio settings into effect (focused: the game window has focus). */
void settings_apply_audio(bool focused);
void settings_apply_input(void);

#endif
