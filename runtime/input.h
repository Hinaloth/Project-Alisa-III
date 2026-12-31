/*
 * input.h - Mega Drive 3-button pads, fed from keyboard and SDL gamepads.
 *
 * Bits match what the game's ReadJoypad builds (1 = pressed):
 *   7 Start, 6 A, 5 C, 4 B, 3 Right, 2 Left, 1 Down, 0 Up
 */
#ifndef PS3_RUNTIME_INPUT_H
#define PS3_RUNTIME_INPUT_H

#include <SDL3/SDL.h>
#include <stdint.h>

enum {
    PAD_UP    = 1 << 0,
    PAD_DOWN  = 1 << 1,
    PAD_LEFT  = 1 << 2,
    PAD_RIGHT = 1 << 3,
    PAD_B     = 1 << 4,
    PAD_C     = 1 << 5,
    PAD_A     = 1 << 6,
    PAD_START = 1 << 7,
};

/* The eight Mega Drive buttons in the order the bindings use, then the
 * port's own, which are no pad bits (the game never sees them): Fast
 * (held: the player walks faster, events go by quickly) and Zoom in / out
 * (the map zoom) and Minimap (hides or shows it), see the F1 menu, Quality
 * of Life; and Menu, which opens and closes the F1 menu itself. */
enum { BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT, BTN_A, BTN_B, BTN_C, BTN_START,
       BTN_FAST, BTN_ZOOM_IN, BTN_ZOOM_OUT, BTN_MINIMAP, BTN_MENU, BTN_COUNT };
#define INPUT_KEY_SLOTS 2

/* Which PC keys and controller buttons press each Mega Drive button.
 * SDLK_UNKNOWN / SDL_GAMEPAD_BUTTON_INVALID: none. */
SDL_Keycode       input_key(int button, int slot);
void              input_set_key(int button, int slot, SDL_Keycode key);
SDL_GamepadButton input_pad_button(int button);
void              input_set_pad_button(int button, SDL_GamepadButton b);
bool              input_stick(void);              /* left stick moves too */
void              input_set_stick(bool on);
void              input_default_keys(void);
void              input_default_pad(void);
/* The first connected controller, or NULL. */
SDL_Gamepad      *input_gamepad(void);

void    input_init(void);
void    input_handle_event(const SDL_Event *ev);
uint8_t input_pad_state(int port);   /* port 0 or 1 */
void    input_shutdown(void);

/* Buttons held right now stay ignored until they are let go (so the press
 * that closed a menu doesn't also reach the game). */
void    input_ignore_held(void);

/* The Fast button is held (keyboard or controller). */
bool    input_fast_held(void);
/* The key or controller button is one bound to Menu. With no key bound to
 * it, Escape stands in, so the menu can always be opened. */
bool    input_is_menu_key(SDL_Keycode k);
bool    input_is_menu_pad(SDL_GamepadButton b);
/* Presses of one of the port's buttons since the last call. */
int     input_take_presses(int button);

/* Test hook: buttons forced on for the next frames (used by --press). */
void    input_force(int port, uint8_t buttons);

#endif
