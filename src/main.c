/*
 * main.c - host entry point: finds the ROM, opens the window and runs the
 * 60 Hz frame loop.
 *
 * Usage: alisa3 [options]
 *   --rom PATH        use this ROM instead of searching ./rom/
 *   --info            print what was found and exit (no window)
 *   --frames N        quit after N frames (for smoke tests)
 *   --scale N         window scale factor (default 3)
 *   --fast            don't wait between frames (for tests; also silent)
 *   --mute            no sound
 *   --title-box       keep the title box in a run scripted with --press
 *                     (such runs skip it: Start goes straight on, as on
 *                     the original, since --press can't work the box)
 *   --wav FILE        also record the sound to a WAV file (for tests)
 *   --shot N FILE     save frame N as a BMP (may be repeated)
 *   --press N [KEYS]  hold buttons on pad 1 during frames N..N+5 (for tests);
 *                     KEYS is any of UDLRABCS (default S = Start); repeatable
 *   --hold N M KEYS   hold buttons on pad 1 during frames N..M-1; repeatable
 *
 *   --key N NAME      press a key at frame N (for tests): F1, Up, Down, Left,
 *                     Right, Enter, Esc, Space, Backspace or SDL's name for
 *                     any other key; repeatable
 *   --click N X Y [right]  click at picture position X,Y at frame N (tests)
 *   --pad N BUTTON    a controller button press at frame N (tests; SDL's
 *                     name for it: a, b, x, y, start, back, dpup, dpdown...)
 *   --settings PATH   use this settings file (default ./settings.cfg; runs
 *                     scripted with --press/--hold/--key use none unless
 *                     given one, so tests never change the player's)
 *
 *   --save PATH       keep all saved games in this one file, instead of each in
 *                     its own in the folder "save" next to the program
 *   --save-dir PATH   use this folder instead of that one
 *   --dump-ram N FILE write the 64 KiB of work RAM at frame N (for tests)
 *
 * Runs scripted with --press / --hold / --key / --click start from blank
 * save RAM and never write any (unless --save or --save-dir names where), so
 * tests can't touch the player's saved games.
 *
 * The installers build with ALISA3_INSTALLED: the player's ROM is inside the
 * program (src/rom_image.c, made on their computer) and the save and
 * settings sit next to it, wherever it is started from.
 */
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <stdio.h>
#include <stdlib.h>

#include "audio.h"
#include "bus.h"
#include "coro.h"
#include "game/game.h"
#include "input.h"
#include "rom.h"
#include "sram.h"
#include "vdp.h"
#include "ui/display.h"
#include "ui/f1menu.h"
#include "ui/settings.h"
#include "game/tweaks.h"
#include "game/fieldview.h"

#ifdef ALISA3_INSTALLED
#include "rom_image.h"
#endif

#define FRAME_NS (SDL_NS_PER_SECOND / 60)

#define MAX_SHOTS 16
#define MAX_PRESSES 1024
#define MAX_EVENTS  256
#define TEST_MOUSE_ID 0x7E57   /* marks the clicks --click makes */
#define TEST_KEYBOARD_ID 0x7E57   /* and the keys --key / --keyhold press */
#define TEST_PAD_ID 0x7E57        /* and the buttons --pad presses */

typedef struct Shot {
    long        frame;
    const char *path;
} Shot;

typedef struct Options {
    const char *rom_path;
    const char *save_path;   /* --save */
    const char *save_dir;    /* --save-dir */
    long        dump_frame;  /* --dump-ram */
    const char *dump_path;
    bool        info_only;
    bool        fast;
    bool        mute;
    bool        title_box;   /* --title-box */
    const char *wav_path;
    long        max_frames;   /* 0 = run until closed */
    int         scale;
    Shot        shots[MAX_SHOTS];
    int         shot_count;
    struct { long frame, end; uint8_t buttons; } presses[MAX_PRESSES];
    int         press_count;
    /* --key / --click: events injected at a frame */
    struct { long frame, end; SDL_Keycode key; float x, y; int button; int pad; } events[MAX_EVENTS];
    int         event_count;
    const char *settings_path;
    bool        scale_given;
} Options;

static SDL_Keycode key_by_name(const char *n)
{
    static const struct { const char *name; SDL_Keycode key; } k[] = {
        { "F1", SDLK_F1 }, { "Up", SDLK_UP }, { "Down", SDLK_DOWN }, { "Left", SDLK_LEFT },
        { "Right", SDLK_RIGHT }, { "Enter", SDLK_RETURN }, { "Esc", SDLK_ESCAPE },
        { "Space", SDLK_SPACE }, { "Backspace", SDLK_BACKSPACE },
    };
    for (size_t i = 0; i < sizeof k / sizeof k[0]; i++)
        if (SDL_strcasecmp(n, k[i].name) == 0)
            return k[i].key;
    return SDL_GetKeyFromName(n);   /* any other key by SDL's name for it */
}

static bool parse_args(int argc, char **argv, Options *opt)
{
    SDL_zerop(opt);
    opt->rom_path   = NULL;
    opt->save_path  = NULL;
    opt->save_dir   = NULL;
    opt->dump_frame = -1;
    opt->dump_path  = NULL;
    opt->info_only  = false;
    opt->max_frames = 0;
    opt->scale      = 3;
    opt->fast       = false;
    opt->mute       = false;
    opt->wav_path   = NULL;
    opt->shot_count = 0;
    opt->press_count = 0;
    opt->event_count = 0;
    opt->settings_path = NULL;
    opt->scale_given = false;

    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (SDL_strcmp(a, "--rom") == 0 && i + 1 < argc) {
            opt->rom_path = argv[++i];
        } else if (SDL_strcmp(a, "--info") == 0) {
            opt->info_only = true;
        } else if (SDL_strcmp(a, "--frames") == 0 && i + 1 < argc) {
            opt->max_frames = strtol(argv[++i], NULL, 10);
        } else if (SDL_strcmp(a, "--scale") == 0 && i + 1 < argc) {
            int scale = atoi(argv[++i]);   /* SDL_clamp evaluates its argument more than once */
            opt->scale = SDL_clamp(scale, 1, 8);
            opt->scale_given = true;
        } else if (SDL_strcmp(a, "--settings") == 0 && i + 1 < argc) {
            opt->settings_path = argv[++i];
        } else if (SDL_strcmp(a, "--keyhold") == 0 && i + 3 < argc && opt->event_count < MAX_EVENTS) {
            opt->events[opt->event_count].frame = strtol(argv[++i], NULL, 10);
            opt->events[opt->event_count].end = strtol(argv[++i], NULL, 10);
            opt->events[opt->event_count].key = key_by_name(argv[++i]);
            opt->events[opt->event_count].button = 0;
            opt->events[opt->event_count].pad = SDL_GAMEPAD_BUTTON_INVALID;
            opt->event_count++;
        } else if (SDL_strcmp(a, "--key") == 0 && i + 2 < argc && opt->event_count < MAX_EVENTS) {
            opt->events[opt->event_count].frame = strtol(argv[++i], NULL, 10);
            opt->events[opt->event_count].key = key_by_name(argv[++i]);
            opt->events[opt->event_count].button = 0;
            opt->events[opt->event_count].pad = SDL_GAMEPAD_BUTTON_INVALID;
            opt->event_count++;
        } else if (SDL_strcmp(a, "--pad") == 0 && i + 2 < argc && opt->event_count < MAX_EVENTS) {
            opt->events[opt->event_count].frame = strtol(argv[++i], NULL, 10);
            opt->events[opt->event_count].pad = SDL_GetGamepadButtonFromString(argv[++i]);
            opt->events[opt->event_count].key = SDLK_UNKNOWN;
            opt->events[opt->event_count].button = 0;
            opt->event_count++;
        } else if (SDL_strcmp(a, "--click") == 0 && i + 3 < argc && opt->event_count < MAX_EVENTS) {
            opt->events[opt->event_count].frame = strtol(argv[++i], NULL, 10);
            opt->events[opt->event_count].x = (float)atof(argv[++i]);
            opt->events[opt->event_count].y = (float)atof(argv[++i]);
            opt->events[opt->event_count].key = SDLK_UNKNOWN;
            opt->events[opt->event_count].pad = SDL_GAMEPAD_BUTTON_INVALID;
            opt->events[opt->event_count].button = SDL_BUTTON_LEFT;
            if (i + 1 < argc && SDL_strcmp(argv[i + 1], "right") == 0) {
                opt->events[opt->event_count].button = SDL_BUTTON_RIGHT;
                i++;
            }
            opt->event_count++;
        } else if (SDL_strcmp(a, "--dump-ram") == 0 && i + 2 < argc) {
            opt->dump_frame = strtol(argv[++i], NULL, 10);
            opt->dump_path = argv[++i];
        } else if (SDL_strcmp(a, "--save") == 0 && i + 1 < argc) {
            opt->save_path = argv[++i];
        } else if (SDL_strcmp(a, "--save-dir") == 0 && i + 1 < argc) {
            opt->save_dir = argv[++i];
        } else if (SDL_strcmp(a, "--fast") == 0) {
            opt->fast = true;
        } else if (SDL_strcmp(a, "--mute") == 0) {
            opt->mute = true;
        } else if (SDL_strcmp(a, "--title-box") == 0) {
            opt->title_box = true;
        } else if (SDL_strcmp(a, "--wav") == 0 && i + 1 < argc) {
            opt->wav_path = argv[++i];
        } else if (SDL_strcmp(a, "--shot") == 0 && i + 2 < argc && opt->shot_count < MAX_SHOTS) {
            opt->shots[opt->shot_count].frame = strtol(argv[++i], NULL, 10);
            opt->shots[opt->shot_count].path = argv[++i];
            opt->shot_count++;
        } else if (((SDL_strcmp(a, "--press") == 0 && i + 1 < argc) ||
                    (SDL_strcmp(a, "--hold") == 0 && i + 3 < argc)) && opt->press_count < MAX_PRESSES) {
            bool hold = a[2] == 'h';
            long first = strtol(argv[++i], NULL, 10);
            opt->presses[opt->press_count].frame = first;
            opt->presses[opt->press_count].end = hold ? strtol(argv[++i], NULL, 10) : first + 6;
            uint8_t buttons = PAD_START;
            if (i + 1 < argc && argv[i + 1][0] != '-') {
                static const char names[] = "UDLRBCAS";   /* bit order of PAD_* */
                buttons = 0;
                for (const char *k = argv[++i]; *k; k++) {
                    const char *hit = SDL_strchr(names, *k);
                    if (hit)
                        buttons |= (uint8_t)(1u << (hit - names));
                }
            }
            opt->presses[opt->press_count++].buttons = buttons;
        } else {
            fprintf(stderr, "usage: %s [--rom PATH] [--info] [--frames N] [--scale N] [--fast] [--mute] [--wav FILE] [--save PATH] [--dump-ram N FILE] [--shot N FILE] [--press N [KEYS]] [--hold N M KEYS] [--key N NAME] [--click N X Y [right]] [--pad N BUTTON] [--settings PATH]\n", argv[0]);
            return false;
        }
    }
    return true;
}

static void print_rom_info(const Rom *rom)
{
    printf("Port:      Project Alisa III %s\n", ALISA3_VERSION);
    printf("ROM:       %s%s\n", rom->path, rom->was_interleaved ? " (de-interleaved .smd)" : "");
    printf("Size:      %zu bytes\n", rom->size);
    printf("Release:   %s\n", rom_revision_name(rom->revision));
    printf("Checksum:  header $%04X, computed $%04X%s\n", rom->header_checksum,
           rom->computed_checksum,
           rom->header_checksum == rom->computed_checksum ? "" : "  (MISMATCH)");
    printf("CRC32:     %08X\n", (unsigned)rom->crc32);
}

/* The port follows disasm revision 1; other releases have different code and
 * data offsets, so they are refused rather than run incorrectly. */
static bool rom_is_supported(const Rom *rom)
{
    if (rom->revision != ROM_REV_USA_EU) {
        fprintf(stderr, "This port needs the USA/Europe release of Phantasy Star III.\n");
        return false;
    }
    if (rom->crc32 != 0xC6B42B0Fu)
        fprintf(stderr, "warning: ROM CRC32 differs from the known clean dump; "
                        "a modified ROM may not work.\n");
    return true;
}

/* Tells the player why the game can't start: on the console, and in a message
 * box in an installed copy, which has no console. */
static void fatal(const char *what, const char *detail)
{
    fprintf(stderr, "%s%s%s\n", what, detail[0] ? ": " : "", detail);
#ifdef ALISA3_INSTALLED
    char text[512];
    SDL_snprintf(text, sizeof text, "%s\n%s", what, detail);
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Project Alisa III", text, NULL);
#endif
}

/* Installed copies keep their files next to the program; a copy built from
 * the source tree uses the current folder. */
static const char *settings_file(void)
{
#ifdef ALISA3_INSTALLED
    static char path[1100];
    const char *base = SDL_GetBasePath();
    SDL_snprintf(path, sizeof path, "%ssettings.cfg", base ? base : "");
    return path;
#else
    return "settings.cfg";
#endif
}

static const char *save_folder(void)
{
    static char path[1000];
    const char *base = SDL_GetBasePath();
    SDL_snprintf(path, sizeof path, "%ssave", base ? base : "");
    return path;
}

static bool load_rom(Rom *rom, const char *override_path)
{
#ifdef ALISA3_INSTALLED
    if (!override_path) {
        /* Where earlier versions had the save: alisa3.srm, next to the program. */
        char path[1024];
        const char *base = SDL_GetBasePath();
        SDL_snprintf(path, sizeof path, "%salisa3.md", base ? base : "");
        return rom_load_memory(rom, k_rom_image, k_rom_image_size, path);
    }
#endif
    return rom_find_and_load(rom, override_path);
}

static void save_shot(const uint32_t *pixels, const char *path)
{
    SDL_Surface *s = SDL_CreateSurfaceFrom(VDP_SCREEN_W, VDP_SCREEN_H, SDL_PIXELFORMAT_ARGB8888,
                                           (void *)pixels, VDP_SCREEN_W * 4);
    if (s && SDL_SaveBMP(s, path))
        printf("saved %s\n", path);
    else
        fprintf(stderr, "could not save %s: %s\n", path, SDL_GetError());
    SDL_DestroySurface(s);
}

int main(int argc, char **argv)
{
    Options opt;
    if (!parse_args(argc, argv, &opt))
        return 2;

    static Rom rom;
    if (!load_rom(&rom, opt.rom_path)) {
        fatal("The game could not read its ROM", "");
        return 1;
    }
    print_rom_info(&rom);
    if (!rom_is_supported(&rom)) {
        rom_free(&rom);
        return 1;
    }
    g_rom = &rom;
    bool scripted = opt.press_count > 0 || opt.event_count > 0;
    bool use_save = opt.save_path || opt.save_dir || !scripted;
    Tweaks_SetTitleBox(opt.title_box || opt.press_count == 0);
    if (opt.save_path)
        sram_load_file(opt.save_path);
    else if (use_save && !opt.info_only)
        sram_load_folder(opt.save_dir ? opt.save_dir : save_folder(), rom.path, Tweaks_DescribeSave);

    if (opt.info_only) {
        rom_free(&rom);
        return 0;
    }

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_GAMEPAD)) {
        fatal("SDL_Init failed", SDL_GetError());
        rom_free(&rom);
        return 1;
    }

    /* PC settings (F1 menu). Scripted test runs use the defaults and never
     * write the player's file unless --settings names one. */
    if (opt.settings_path)
        settings_load(opt.settings_path);
    else if (!scripted)
        settings_load(settings_file());
    else
        settings_defaults(&g_settings);
    if (opt.scale_given)
        g_settings.window_scale = opt.scale;

    SDL_Window *window = NULL;
    SDL_Renderer *renderer = NULL;
    if (!SDL_CreateWindowAndRenderer("Project Alisa III " ALISA3_VERSION,
                                     VDP_SCREEN_W * g_settings.window_scale,
                                     VDP_SCREEN_H * g_settings.window_scale,
                                     SDL_WINDOW_RESIZABLE, &window, &renderer)) {
        fatal("The game window could not be opened", SDL_GetError());
        SDL_Quit();
        rom_free(&rom);
        return 1;
    }
    SDL_Texture *screen = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
                                            SDL_TEXTUREACCESS_STREAMING,
                                            VDP_SCREEN_W, VDP_SCREEN_H);
    /* Window mode, size, scaling and vsync. Vsync shows each frame on the
     * monitor's refresh, not partway down the screen (tearing); on a 60 Hz
     * display that refresh also sets the pace, on others the timer below
     * does. Fast test runs never wait for the monitor. */
    if (opt.fast)
        g_settings.vsync = false, g_settings.window_mode = WINMODE_WINDOWED;
    display_init(window, renderer, screen);
    display_apply();
    f1menu_init();

    static uint32_t pixels[VDP_SCREEN_W * VDP_SCREEN_H];
    vdp_reset();
    bus_reset();
    audio_init(!opt.fast && !opt.mute);
    settings_apply_audio(true);
    if (opt.wav_path)
        audio_record(opt.wav_path);
    settings_apply_input();
    input_init();
    if (!coro_start(game_entry)) {
        fatal("The game thread could not be started", SDL_GetError());
        SDL_Quit();
        rom_free(&rom);
        return 1;
    }

    bool running = true;
    long frame = 0;
    Uint64 next_frame = SDL_GetTicksNS();

    while (running) {
        for (int i = 0; i < opt.event_count; i++) {
            long up_at = opt.events[i].end ? opt.events[i].end : opt.events[i].frame + 1;
            if (opt.events[i].frame != frame && up_at != frame)
                continue;
            bool down = opt.events[i].frame == frame;
            SDL_Event e;
            SDL_zero(e);
            if (opt.events[i].pad != SDL_GAMEPAD_BUTTON_INVALID) {
                e.type = down ? SDL_EVENT_GAMEPAD_BUTTON_DOWN : SDL_EVENT_GAMEPAD_BUTTON_UP;
                e.gbutton.button = (Uint8)opt.events[i].pad;
                e.gbutton.down = down;
                e.gbutton.which = TEST_PAD_ID;
            } else if (opt.events[i].key != SDLK_UNKNOWN) {
                e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
                e.key.key = opt.events[i].key;
                e.key.down = down;
                e.key.which = TEST_KEYBOARD_ID;
            } else {
                float wx, wy;
                SDL_RenderCoordinatesToWindow(renderer, opt.events[i].x, opt.events[i].y, &wx, &wy);
                e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
                e.button.button = (Uint8)opt.events[i].button;
                e.button.down = down;
                e.button.x = wx;
                e.button.y = wy;
                e.button.which = TEST_MOUSE_ID;
            }
            SDL_PushEvent(&e);
        }

        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_EVENT_QUIT) {
                running = false;
                continue;
            }
            if (ev.type == SDL_EVENT_WINDOW_FOCUS_GAINED || ev.type == SDL_EVENT_WINDOW_FOCUS_LOST)
                f1menu_set_focus(ev.type == SDL_EVENT_WINDOW_FOCUS_GAINED);
            /* Scripted runs ignore the real mouse, keyboard and pads (the
             * window may open under the mouse, or take the focus while
             * someone types elsewhere) and keep only the input they make. */
            if (scripted && (ev.type == SDL_EVENT_MOUSE_MOTION || ev.type == SDL_EVENT_MOUSE_WHEEL ||
                             ((ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN || ev.type == SDL_EVENT_MOUSE_BUTTON_UP) &&
                              ev.button.which != TEST_MOUSE_ID) ||
                             ((ev.type == SDL_EVENT_KEY_DOWN || ev.type == SDL_EVENT_KEY_UP) &&
                              ev.key.which != TEST_KEYBOARD_ID) ||
                             ((ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || ev.type == SDL_EVENT_GAMEPAD_BUTTON_UP ||
                               ev.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) &&
                              ev.gbutton.which != TEST_PAD_ID)))
                continue;
            bool was_open = f1menu_is_open();
            if (f1menu_event(&ev)) {
                /* Let go of keys and pads even while the menu has them, and
                 * keep track of pads coming and going. */
                if (ev.type == SDL_EVENT_KEY_UP)
                    input_handle_event(&ev);
                if (!was_open)
                    input_ignore_held();
                continue;
            }
            input_handle_event(&ev);   /* Escape opens the menu (f1menu.c), it doesn't quit */
        }

        bool menu_open = f1menu_is_open();
        if (opt.press_count) {
            uint8_t held = 0;
            for (int i = 0; i < opt.press_count; i++)
                if (frame >= opt.presses[i].frame && frame < opt.presses[i].end)
                    held |= opt.presses[i].buttons;
            input_force(0, held);
        }

        if (menu_open) {
            /* The game waits while the F1 menu is up; the music goes on. */
            f1menu_update();
            if (!f1menu_is_open())
                input_ignore_held();
        } else {
            /* Run the game until it waits for VBlank, then deliver the VBlank
             * interrupt and draw what the VDP now holds. */
            if (!coro_resume())
                running = false;
            game_vblank_interrupt();
            Tweaks_Frame();
            /* The port's event skip: while Fast is held in a scene, up to
             * seven more game frames go by (sound and picture once). */
            for (int extra = 0; running && extra < 7 && Tweaks_EventSkipping(); extra++) {
                if (!coro_resume())
                    running = false;
                game_vblank_interrupt();
                Tweaks_Frame();
            }
        }
        audio_run_frame();
        if (use_save)
            sram_frame();
        if (!menu_open) {
            FieldView_ZoomKeys();
            FieldView_MinimapKey();
        } else {
            input_take_presses(BTN_ZOOM_IN), input_take_presses(BTN_ZOOM_OUT);
            input_take_presses(BTN_MINIMAP);
        }

        vdp_render(pixels);
        FieldView_Render(pixels);
        FieldView_Minimap(pixels, (int)frame);
        f1menu_render(pixels);
        if (opt.dump_frame == frame && opt.dump_path)
            SDL_SaveFile(opt.dump_path, g_work_ram, WORK_RAM_SIZE);
        for (int i = 0; i < opt.shot_count; i++)
            if (opt.shots[i].frame == frame)
                save_shot(pixels, opt.shots[i].path);
        SDL_UpdateTexture(screen, NULL, pixels, VDP_SCREEN_W * (int)sizeof(uint32_t));
        SDL_RenderClear(renderer);
        SDL_RenderTexture(renderer, screen, NULL, NULL);
        SDL_RenderPresent(renderer);

        frame++;
        if (opt.max_frames > 0 && frame >= opt.max_frames)
            running = false;

        if (opt.fast || display_vsync_paced())
            continue;
        next_frame += FRAME_NS;
        Uint64 now = SDL_GetTicksNS();
        if (next_frame > now)
            SDL_DelayNS(next_frame - now);
        else
            next_frame = now;   /* fell behind: don't try to catch up */
    }

    printf("Ran %ld frames.\n", frame);
    coro_stop();
    if (use_save)
        sram_flush();
    input_shutdown();
    audio_shutdown();
    SDL_DestroyTexture(screen);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    rom_free(&rom);
    return 0;
}
