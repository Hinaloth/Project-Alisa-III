/*
 * f1menu.h - the PC menu opened with F1: PC settings, quality of life and
 * cheats, drawn with the game's own window graphics (overlay.h).
 *
 * While it is open the game is frozen (main.c stops running frames; the
 * music keeps playing) and every key, button and mouse event goes to the
 * menu instead of the game.
 */
#ifndef PS3_UI_F1MENU_H
#define PS3_UI_F1MENU_H

#include <SDL3/SDL.h>
#include <stdbool.h>
#include <stdint.h>

void f1menu_init(void);
bool f1menu_is_open(void);
void f1menu_open(void);
/* The title box (Start / Continue, Randomizer, Options, Quit game), opened by Start
 * on the title screen. */
void f1menu_open_title(void);
/* Gives the menu an event. Returns true if the menu used it (the game must
 * not see it). F1, or Select on a controller, opens and closes the menu. */
bool f1menu_event(const SDL_Event *ev);
/* One frame of animation and held-button repeat. */
void f1menu_update(void);
/* The game window gained or lost focus (for "mute in background"). */
void f1menu_set_focus(bool focused);
/* Draws the menu over the 320x224 picture. */
void f1menu_render(uint32_t *pixels);
/* Shows a short note at the top of the screen for a moment. */
void f1menu_toast(const char *text);
/* The same for something found: these wait for one another, and one that a
 * toast covers comes back after it. */
void f1menu_notice(const char *text);
bool f1menu_noticing(void);

#endif
