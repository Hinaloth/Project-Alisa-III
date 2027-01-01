/*
 * settings.c - see settings.h.
 */
#include "settings.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio.h"
#include "input.h"
#include "game/tweaks.h"

static const char *const k_btn_names[BTN_COUNT] = {
    "up", "down", "left", "right", "a", "b", "c", "start", "fast", "zoom_in", "zoom_out", "minimap", "menu",
};

Settings g_settings;
static char s_path[1024];

void settings_defaults(Settings *s)
{
    memset(s, 0, sizeof *s);
    s->window_mode = WINMODE_WINDOWED;
    s->window_scale = 3;
    s->scaling = SCALING_INTEGER;
    s->vsync = true;
    s->volume_master = s->volume_music = s->volume_effects = 100;
    s->mute_unfocused = false;
    s->qol_encounter = Tweaks_EncounterDefault();
    s->qol_exp = s->qol_meseta = Tweaks_RewardDefault();
    s->rando_shops = s->rando_people = true;
}

void settings_apply_audio(bool focused)
{
    const Settings *s = &g_settings;
    audio_set_volume(s->volume_master, s->volume_music, s->volume_effects);
    audio_set_muted(s->mute_unfocused && !focused);
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* Controls are kept by the input layer; their lines look like
 * "key_a_1 = Z", "pad_start = start", "stick = 1". */
static bool set_binding(const char *key, const char *val)
{
    for (int b = 0; b < BTN_COUNT; b++) {
        char name[32];
        for (int slot = 0; slot < INPUT_KEY_SLOTS; slot++) {
            snprintf(name, sizeof name, "key_%s_%d", k_btn_names[b], slot + 1);
            if (!strcmp(key, name)) {
                input_set_key(b, slot, strcmp(val, "none") ? SDL_GetKeyFromName(val) : SDLK_UNKNOWN);
                return true;
            }
        }
        snprintf(name, sizeof name, "pad_%s", k_btn_names[b]);
        if (!strcmp(key, name)) {
            input_set_pad_button(b, strcmp(val, "none") ? SDL_GetGamepadButtonFromString(val)
                                                        : SDL_GAMEPAD_BUTTON_INVALID);
            return true;
        }
    }
    if (!strcmp(key, "stick")) {
        input_set_stick(atoi(val) != 0);
        return true;
    }
    return false;
}

static void set_value(Settings *s, const char *key, const char *val)
{
    if (set_binding(key, val))
        return;
    int n = atoi(val);
    if (!strcmp(key, "window_mode"))       s->window_mode = clampi(n, 0, WINMODE_COUNT - 1);
    else if (!strcmp(key, "window_scale")) s->window_scale = clampi(n, 1, 8);
    else if (!strcmp(key, "fullscreen_width"))   s->fs_width = clampi(n, 0, 16384);
    else if (!strcmp(key, "fullscreen_height"))  s->fs_height = clampi(n, 0, 16384);
    else if (!strcmp(key, "fullscreen_refresh")) s->fs_refresh_mhz = clampi(n, 0, 1000000);
    else if (!strcmp(key, "scaling"))      s->scaling = clampi(n, 0, SCALING_COUNT - 1);
    else if (!strcmp(key, "vsync"))        s->vsync = n != 0;
    else if (!strcmp(key, "text_speed"))   s->text_speed = clampi(n, 0, 10);
    else if (!strcmp(key, "battle_parallax")) s->battle_parallax = n != 0;
    else if (!strcmp(key, "volume_master"))  s->volume_master = clampi(n, 0, 100);
    else if (!strcmp(key, "volume_music"))   s->volume_music = clampi(n, 0, 100);
    else if (!strcmp(key, "volume_effects")) s->volume_effects = clampi(n, 0, 100);
    else if (!strcmp(key, "mute_unfocused")) s->mute_unfocused = n != 0;
    else if (!strcmp(key, "pad_in_background")) s->pad_in_background = n != 0;
    else if (!strcmp(key, "encounter_rate")) s->qol_encounter = clampi(n, 0, Tweaks_EncounterChoices() - 1);
    else if (!strcmp(key, "experience"))     s->qol_exp = clampi(n, 0, Tweaks_RewardChoices() - 1);
    else if (!strcmp(key, "bench_exp"))      s->qol_bench_exp = clampi(n, 0, 2);
    else if (!strcmp(key, "meseta"))         s->qol_meseta = clampi(n, 0, Tweaks_RewardChoices() - 1);
    else if (!strcmp(key, "objective"))      s->qol_objective = n != 0;
    else if (!strcmp(key, "debug_menu"))     s->qol_debug = n != 0;
    else if (!strcmp(key, "shop_remember"))  s->qol_shop_remember = n != 0;
    else if (!strcmp(key, "scroll_items"))   s->qol_scroll_items = n != 0;
    else if (!strcmp(key, "item_info"))      s->qol_item_info = n != 0;
    else if (!strcmp(key, "equip_marks"))    s->qol_equip_marks = n != 0;
    else if (!strcmp(key, "seven_files"))    s->qol_seven_files = n != 0;
    else if (!strcmp(key, "auto_save"))      s->qol_auto_save = n != 0;
    else if (!strcmp(key, "shuffled_shops")) s->rando_shops = n != 0;
    else if (!strcmp(key, "shuffled_party")) s->rando_people = n != 0;
    else if (!strcmp(key, "random_starter")) s->rando_starter = n != 0;
    else if (!strcmp(key, "early_weapon")) s->rando_weapon = n != 0;
    else if (!strcmp(key, "xp_bundles")) s->rando_bundles = n != 0;
    else if (!strcmp(key, "spoiler_log")) s->rando_spoiler = n != 0;
    else if (!strcmp(key, "zoom_world_map")) s->qol_zoom_world = clampi(n, 0, 2);
    else if (!strcmp(key, "zoom_town_map"))  s->qol_zoom_town = clampi(n, 0, 2);
    else if (!strcmp(key, "minimap"))        s->qol_minimap = n != 0;
    else if (!strcmp(key, "minimap_markers")) s->qol_minimap_marks = n != 0;
    else if (!strcmp(key, "walk_speed"))     s->qol_walk_speed = clampi(n, 0, 4);
    else if (!strcmp(key, "event_skip"))     s->qol_event_skip = n != 0;
    else if (!strcmp(key, "cheat_infinite_hp")) s->cheat_inf_hp = n != 0;
    else if (!strcmp(key, "cheat_infinite_tp")) s->cheat_inf_tp = n != 0;
    else if (!strcmp(key, "cheat_level_up"))    s->cheat_level_up = n != 0;
}

void settings_load(const char *path)
{
    settings_defaults(&g_settings);
    input_default_keys();
    input_default_pad();
    snprintf(s_path, sizeof s_path, "%s", path);
    FILE *f = fopen(path, "r");
    if (!f)
        return;
    char line[256];
    while (fgets(line, sizeof line, f)) {
        char *eq = strchr(line, '=');
        if (line[0] == '#' || !eq)
            continue;
        *eq = 0;
        char key[64];
        if (sscanf(line, " %63s", key) != 1)
            continue;
        /* The value is the rest of the line (key names can have spaces). */
        char *val = eq + 1;
        while (*val == ' ' || *val == '\t')
            val++;
        size_t len = strlen(val);
        while (len && (val[len - 1] == '\n' || val[len - 1] == '\r' || val[len - 1] == ' '))
            val[--len] = 0;
        set_value(&g_settings, key, val);
    }
    fclose(f);
}

bool settings_have_file(void) { return s_path[0] != 0; }

/* SDL stops controller input while the window is in the background unless
 * told otherwise; it reads this hint whenever it changes. The keyboard
 * always goes to the active window: the system decides that. */
void settings_apply_input(void)
{
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, g_settings.pad_in_background ? "1" : "0");
}

void settings_save(void)
{
    if (!s_path[0])
        return;
    FILE *f = fopen(s_path, "w");
    if (!f) {
        fprintf(stderr, "could not save settings to %s\n", s_path);
        return;
    }
    const Settings *s = &g_settings;
    fprintf(f, "# Project Alisa III settings (F1 menu). Not part of the game's save.\n");
    fprintf(f, "window_mode = %d\n", s->window_mode);
    fprintf(f, "window_scale = %d\n", s->window_scale);
    fprintf(f, "fullscreen_width = %d\n", s->fs_width);
    fprintf(f, "fullscreen_height = %d\n", s->fs_height);
    fprintf(f, "fullscreen_refresh = %d\n", s->fs_refresh_mhz);
    fprintf(f, "scaling = %d\n", s->scaling);
    fprintf(f, "vsync = %d\n", s->vsync ? 1 : 0);
    fprintf(f, "battle_parallax = %d\n", s->battle_parallax ? 1 : 0);
    fprintf(f, "text_speed = %d\n", s->text_speed);
    fprintf(f, "volume_master = %d\n", s->volume_master);
    fprintf(f, "volume_music = %d\n", s->volume_music);
    fprintf(f, "volume_effects = %d\n", s->volume_effects);
    fprintf(f, "mute_unfocused = %d\n", s->mute_unfocused ? 1 : 0);
    fprintf(f, "pad_in_background = %d\n", s->pad_in_background ? 1 : 0);
    fprintf(f, "encounter_rate = %d\n", s->qol_encounter);
    fprintf(f, "experience = %d\n", s->qol_exp);
    fprintf(f, "bench_exp = %d\n", s->qol_bench_exp);
    fprintf(f, "meseta = %d\n", s->qol_meseta);
    fprintf(f, "objective = %d\n", s->qol_objective ? 1 : 0);
    fprintf(f, "debug_menu = %d\n", s->qol_debug ? 1 : 0);
    fprintf(f, "shop_remember = %d\n", s->qol_shop_remember ? 1 : 0);
    fprintf(f, "scroll_items = %d\n", s->qol_scroll_items ? 1 : 0);
    fprintf(f, "equip_marks = %d\n", s->qol_equip_marks ? 1 : 0);
    fprintf(f, "item_info = %d\n", s->qol_item_info ? 1 : 0);
    fprintf(f, "seven_files = %d\n", s->qol_seven_files ? 1 : 0);
    fprintf(f, "auto_save = %d\n", s->qol_auto_save ? 1 : 0);
    fprintf(f, "shuffled_shops = %d\n", s->rando_shops ? 1 : 0);
    fprintf(f, "shuffled_party = %d\n", s->rando_people ? 1 : 0);
    fprintf(f, "random_starter = %d\n", s->rando_starter ? 1 : 0);
    fprintf(f, "early_weapon = %d\n", s->rando_weapon ? 1 : 0);
    fprintf(f, "xp_bundles = %d\n", s->rando_bundles ? 1 : 0);
    fprintf(f, "spoiler_log = %d\n", s->rando_spoiler ? 1 : 0);
    fprintf(f, "zoom_world_map = %d\n", s->qol_zoom_world);
    fprintf(f, "zoom_town_map = %d\n", s->qol_zoom_town);
    fprintf(f, "minimap = %d\n", s->qol_minimap ? 1 : 0);
    fprintf(f, "minimap_markers = %d\n", s->qol_minimap_marks ? 1 : 0);
    fprintf(f, "walk_speed = %d\n", s->qol_walk_speed);
    fprintf(f, "event_skip = %d\n", s->qol_event_skip ? 1 : 0);
    fprintf(f, "cheat_infinite_hp = %d\n", s->cheat_inf_hp ? 1 : 0);
    fprintf(f, "cheat_infinite_tp = %d\n", s->cheat_inf_tp ? 1 : 0);
    fprintf(f, "cheat_level_up = %d\n", s->cheat_level_up ? 1 : 0);
    for (int b = 0; b < BTN_COUNT; b++) {
        for (int slot = 0; slot < INPUT_KEY_SLOTS; slot++) {
            SDL_Keycode k = input_key(b, slot);
            fprintf(f, "key_%s_%d = %s\n", k_btn_names[b], slot + 1,
                    k == SDLK_UNKNOWN ? "none" : SDL_GetKeyName(k));
        }
    }
    for (int b = 0; b < BTN_COUNT; b++) {
        SDL_GamepadButton p = input_pad_button(b);
        const char *n = p == SDL_GAMEPAD_BUTTON_INVALID ? NULL : SDL_GetGamepadStringForButton(p);
        fprintf(f, "pad_%s = %s\n", k_btn_names[b], n ? n : "none");
    }
    fprintf(f, "stick = %d\n", input_stick() ? 1 : 0);
    fclose(f);
}
