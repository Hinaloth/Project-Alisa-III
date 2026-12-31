/*
 * input.c - see input.h.
 *
 * Default keyboard (pad 1): arrows = D-pad, A/S/D = A/B/C (also Z/X/C),
 * Enter = Start, Left Shift = Fast, Page Up / Page Down = zoom, F1 = the
 * F1 menu. The first
 * connected gamepad also drives pad 1; by default, by position (Xbox
 * names): X / A / Y = A / B / C, Start = Start, B = Fast, RB / LB = zoom
 * in / out, Select (Back / View) = the F1 menu, and the left stick moves.
 * All of it can be changed (F1 menu,
 * PC Settings > Controls).
 */
#include "input.h"

static uint8_t      s_keys;
static uint8_t      s_forced[2];
static SDL_Gamepad *s_pad;
static uint8_t      s_ignored;   /* held when input_ignore_held was called */

static const uint8_t k_btn_bit[BTN_COUNT] = {
    PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT, PAD_A, PAD_B, PAD_C, PAD_START, 0, 0, 0, 0,
};
static int s_presses[BTN_COUNT];   /* the port's buttons, see input_take_presses */
static uint8_t s_fast_keys;   /* which of the Fast button's key slots are down */
static bool    s_fast_ignored;
static SDL_Keycode       s_keymap[BTN_COUNT][INPUT_KEY_SLOTS];
static SDL_GamepadButton s_padmap[BTN_COUNT];
static bool              s_stick = true;
static bool              s_keys_set, s_pad_set;   /* bindings filled in */

void input_default_keys(void)
{
    static const SDL_Keycode k[BTN_COUNT][INPUT_KEY_SLOTS] = {
        { SDLK_UP, SDLK_UNKNOWN }, { SDLK_DOWN, SDLK_UNKNOWN },
        { SDLK_LEFT, SDLK_UNKNOWN }, { SDLK_RIGHT, SDLK_UNKNOWN },
        { SDLK_A, SDLK_Z }, { SDLK_S, SDLK_X }, { SDLK_D, SDLK_C },
        { SDLK_RETURN, SDLK_UNKNOWN }, { SDLK_LSHIFT, SDLK_UNKNOWN },
        { SDLK_PAGEUP, SDLK_UNKNOWN }, { SDLK_PAGEDOWN, SDLK_UNKNOWN },
        { SDLK_M, SDLK_UNKNOWN }, { SDLK_F1, SDLK_UNKNOWN },
    };
    SDL_memcpy(s_keymap, k, sizeof k);
    s_keys = 0;
    s_fast_keys = 0;
    s_keys_set = true;
}

void input_default_pad(void)
{
    static const SDL_GamepadButton k[BTN_COUNT] = {
        SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_DOWN,
        SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT,
        SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_NORTH,   /* A, B (X), C (Y) */
        SDL_GAMEPAD_BUTTON_START, SDL_GAMEPAD_BUTTON_EAST,
        SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,
        SDL_GAMEPAD_BUTTON_RIGHT_STICK, SDL_GAMEPAD_BUTTON_BACK,
    };
    SDL_memcpy(s_padmap, k, sizeof k);
    s_stick = true;
    s_pad_set = true;
}

static void defaults_once(void);
SDL_Keycode input_key(int button, int slot) { defaults_once(); return s_keymap[button][slot]; }
void input_set_key(int button, int slot, SDL_Keycode key) { defaults_once(); s_keymap[button][slot] = key; s_keys = 0; s_fast_keys = 0; }
SDL_GamepadButton input_pad_button(int button) { defaults_once(); return s_padmap[button]; }
void input_set_pad_button(int button, SDL_GamepadButton b) { defaults_once(); s_padmap[button] = b; }
bool input_stick(void) { return s_stick; }
void input_set_stick(bool on) { s_stick = on; }
SDL_Gamepad *input_gamepad(void) { return s_pad; }

void input_init(void)
{
    SDL_InitSubSystem(SDL_INIT_GAMEPAD);
}

/* The default bindings, unless settings were loaded first. */
static void defaults_once(void)
{
    if (!s_keys_set)
        input_default_keys();
    if (!s_pad_set)
        input_default_pad();
}

void input_shutdown(void)
{
    if (s_pad)
        SDL_CloseGamepad(s_pad);
    s_pad = NULL;
}

static uint8_t key_bit(SDL_Keycode k)
{
    defaults_once();
    uint8_t bits = 0;
    if (k == SDLK_UNKNOWN)
        return 0;
    for (int b = 0; b < BTN_COUNT; b++)
        for (int slot = 0; slot < INPUT_KEY_SLOTS; slot++)
            if (s_keymap[b][slot] == k)
                bits |= k_btn_bit[b];
    return bits;
}

void input_handle_event(const SDL_Event *ev)
{
    switch (ev->type) {
    case SDL_EVENT_KEY_DOWN:
        if (!ev->key.repeat) {
            s_keys |= key_bit(ev->key.key);
            for (int slot = 0; slot < INPUT_KEY_SLOTS; slot++) {
                if (ev->key.key == SDLK_UNKNOWN)
                    break;
                if (s_keymap[BTN_FAST][slot] == ev->key.key)
                    s_fast_keys |= (uint8_t)(1 << slot);
                for (int b = BTN_ZOOM_IN; b <= BTN_MINIMAP; b++)
                    if (s_keymap[b][slot] == ev->key.key)
                        s_presses[b]++;
            }
        }
        break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        defaults_once();
        for (int b = BTN_ZOOM_IN; b <= BTN_MINIMAP; b++)
            if (s_padmap[b] != SDL_GAMEPAD_BUTTON_INVALID && s_padmap[b] == ev->gbutton.button)
                s_presses[b]++;
        break;
    case SDL_EVENT_KEY_UP:
        s_keys &= (uint8_t)~key_bit(ev->key.key);
        for (int slot = 0; slot < INPUT_KEY_SLOTS; slot++)
            if (s_keymap[BTN_FAST][slot] == ev->key.key)
                s_fast_keys &= (uint8_t)~(1 << slot);
        break;
    case SDL_EVENT_GAMEPAD_ADDED:
        if (!s_pad)
            s_pad = SDL_OpenGamepad(ev->gdevice.which);
        break;
    case SDL_EVENT_GAMEPAD_REMOVED:
        if (s_pad && SDL_GetGamepadID(s_pad) == ev->gdevice.which) {
            SDL_CloseGamepad(s_pad);
            s_pad = NULL;
        }
        break;
    default:
        break;
    }
}

static uint8_t gamepad_bits(void)
{
    if (!s_pad)
        return 0;
    defaults_once();
    uint8_t b = 0;
    for (int i = 0; i < BTN_COUNT; i++)
        if (s_padmap[i] != SDL_GAMEPAD_BUTTON_INVALID && SDL_GetGamepadButton(s_pad, s_padmap[i]))
            b |= k_btn_bit[i];
    if (!s_stick)
        return b;
    const Sint16 dead = 12000;
    Sint16 x = SDL_GetGamepadAxis(s_pad, SDL_GAMEPAD_AXIS_LEFTX);
    Sint16 y = SDL_GetGamepadAxis(s_pad, SDL_GAMEPAD_AXIS_LEFTY);
    if (x < -dead) b |= PAD_LEFT;
    if (x >  dead) b |= PAD_RIGHT;
    if (y < -dead) b |= PAD_UP;
    if (y >  dead) b |= PAD_DOWN;
    return b;
}

void input_force(int port, uint8_t buttons)
{
    s_forced[port & 1] = buttons;
}

static bool fast_raw(void)
{
    defaults_once();
    if (s_fast_keys)
        return true;
    return s_pad && s_padmap[BTN_FAST] != SDL_GAMEPAD_BUTTON_INVALID &&
           SDL_GetGamepadButton(s_pad, s_padmap[BTN_FAST]);
}

bool input_is_menu_key(SDL_Keycode k)
{
    defaults_once();
    if (k == SDLK_UNKNOWN)
        return false;
    SDL_Keycode a = s_keymap[BTN_MENU][0], b = s_keymap[BTN_MENU][1];
    if (a == SDLK_UNKNOWN && b == SDLK_UNKNOWN)
        return k == SDLK_ESCAPE;
    return k == a || k == b;
}

bool input_is_menu_pad(SDL_GamepadButton b)
{
    defaults_once();
    return b != SDL_GAMEPAD_BUTTON_INVALID && s_padmap[BTN_MENU] == b;
}

int input_take_presses(int button)
{
    if (button < 0 || button >= BTN_COUNT)
        return 0;
    int n = s_presses[button];
    s_presses[button] = 0;
    return n;
}

bool input_fast_held(void)
{
    bool held = fast_raw();
    if (!held)
        s_fast_ignored = false;
    return held && !s_fast_ignored;
}

void input_ignore_held(void)
{
    s_ignored = (uint8_t)(s_keys | gamepad_bits());
    s_fast_ignored = fast_raw();
}

uint8_t input_pad_state(int port)
{
    if (port == 0) {
        uint8_t held = (uint8_t)(s_keys | gamepad_bits());
        s_ignored &= held;                  /* let go: no longer ignored */
        return (uint8_t)((held & ~s_ignored) | s_forced[0]);
    }
    return s_forced[1];
}
