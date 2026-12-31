/*
 * display.c - see display.h.
 */
#include "display.h"

#include <stdio.h>

#include "settings.h"
#include "vdp.h"

#define MAX_MODES 64

static SDL_Window   *s_window;
static SDL_Renderer *s_renderer;
static SDL_Texture  *s_screen;
static SDL_DisplayMode s_modes[MAX_MODES];
static int  s_mode_count;
static bool s_vsync_paced;
static char s_name[48];

static void list_modes(void)
{
    s_mode_count = 0;
    int n = 0;
    SDL_DisplayMode **modes = SDL_GetFullscreenDisplayModes(SDL_GetDisplayForWindow(s_window), &n);
    for (int i = 0; modes && i < n && s_mode_count < MAX_MODES; i++) {
        /* Only sizes the picture fits in at least once. */
        if (modes[i]->w >= VDP_SCREEN_W && modes[i]->h >= VDP_SCREEN_H)
            s_modes[s_mode_count++] = *modes[i];
    }
    SDL_free(modes);
}

void display_init(SDL_Window *window, SDL_Renderer *renderer, SDL_Texture *screen)
{
    s_window = window;
    s_renderer = renderer;
    s_screen = screen;
    list_modes();
}

int display_mode_count(void) { return s_mode_count + 1; }

const char *display_mode_name(int i)
{
    if (i <= 0 || i > s_mode_count)
        return "Desktop";
    const SDL_DisplayMode *m = &s_modes[i - 1];
    snprintf(s_name, sizeof s_name, "%dx%d %dHz", m->w, m->h, (int)(m->refresh_rate + 0.5f));
    return s_name;
}

int display_mode_index(void)
{
    for (int i = 0; i < s_mode_count; i++)
        if (s_modes[i].w == g_settings.fs_width && s_modes[i].h == g_settings.fs_height &&
            (int)(s_modes[i].refresh_rate * 1000.0f + 0.5f) == g_settings.fs_refresh_mhz)
            return i + 1;
    return 0;
}

void display_mode_select(int i)
{
    if (i <= 0 || i > s_mode_count) {
        g_settings.fs_width = g_settings.fs_height = g_settings.fs_refresh_mhz = 0;
        return;
    }
    g_settings.fs_width = s_modes[i - 1].w;
    g_settings.fs_height = s_modes[i - 1].h;
    g_settings.fs_refresh_mhz = (int)(s_modes[i - 1].refresh_rate * 1000.0f + 0.5f);
}

bool display_vsync_paced(void) { return s_vsync_paced; }

void display_apply(void)
{
    if (!s_window)
        return;
    const Settings *s = &g_settings;

    switch (s->window_mode) {
    case WINMODE_FULLSCREEN: {
        int i = display_mode_index();
        SDL_SetWindowFullscreenMode(s_window, i > 0 ? &s_modes[i - 1] : NULL);
        SDL_SetWindowFullscreen(s_window, true);
        break;
    }
    case WINMODE_BORDERLESS:
        SDL_SetWindowFullscreenMode(s_window, NULL);   /* desktop-sized, no mode change */
        SDL_SetWindowFullscreen(s_window, true);
        break;
    default:
        SDL_SetWindowFullscreen(s_window, false);
        SDL_SetWindowSize(s_window, VDP_SCREEN_W * s->window_scale, VDP_SCREEN_H * s->window_scale);
        SDL_SetWindowPosition(s_window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
        break;
    }
    SDL_SyncWindow(s_window);

    static const SDL_RendererLogicalPresentation k_pres[SCALING_COUNT] = {
        SDL_LOGICAL_PRESENTATION_INTEGER_SCALE,
        SDL_LOGICAL_PRESENTATION_LETTERBOX,
        SDL_LOGICAL_PRESENTATION_STRETCH,
    };
    SDL_SetRenderLogicalPresentation(s_renderer, VDP_SCREEN_W, VDP_SCREEN_H, k_pres[s->scaling]);
    SDL_SetTextureScaleMode(s_screen, SDL_SCALEMODE_NEAREST);

    s_vsync_paced = false;
    if (SDL_SetRenderVSync(s_renderer, s->vsync ? 1 : 0) && s->vsync) {
        const SDL_DisplayMode *mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(s_window));
        s_vsync_paced = mode && mode->refresh_rate > 59.0f && mode->refresh_rate < 61.0f;
    }
}
