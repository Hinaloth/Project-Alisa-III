/*
 * display.h - applies the Display settings to the window and renderer.
 */
#ifndef PS3_UI_DISPLAY_H
#define PS3_UI_DISPLAY_H

#include <SDL3/SDL.h>
#include <stdbool.h>

void display_init(SDL_Window *window, SDL_Renderer *renderer, SDL_Texture *screen);
/* Puts g_settings' window mode, size, scaling and vsync into effect. */
void display_apply(void);

/* Fullscreen sizes the monitor offers, index 0 being "the desktop's". */
int         display_mode_count(void);
const char *display_mode_name(int i);
int         display_mode_index(void);          /* the one in g_settings */
void        display_mode_select(int i);        /* stores it in g_settings */

/* True when frames are paced by the monitor (vsync on a ~60 Hz display). */
bool display_vsync_paced(void);

#endif
