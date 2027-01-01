/*
 * screen_title.c - the title screen (disasm: Screen_Title, loc_13DA ...
 * loc_15AC, loc_45C, loc_72FE, loc_1AEA; USA/Europe code path).
 *
 * Sequence, one step per value of game_screen_routine:
 *   $00  load the scene, set up the logo, fade in
 *   $04  the PHANTASY STAR III logo scrolls into place (plane B, $90 lines)
 *   $08  pause, then "Generations of Doom" appears pixel by pixel
 *   $0C  pause, then the copyright and PRESS START texts appear
 *   $10  after 256 frames the texts change palette
 *   $14  after 256 more, fade out and clear the screen
 *   $18  story texts, a pair every 256 frames, until the list ends
 *   then the intro screen. Start at any point goes to the game select.
 *
 * $FFFFD016 counts frames; some steps count with its high byte only
 * (addq.b on $D016), the story step with the whole word.
 */
#include "game.h"
#include "rom_addresses.h"
#include "vdp.h"
#include "tweaks.h"
#include "rando.h"
#include "ui/f1menu.h"

#define SCENE_ID_TITLE  0x210
#define MUSIC_TITLE     0x83

#define ROUTINE_ADVANCE() \
    ram_w16(RAM_GAME_SCREEN_ROUTINE, (uint16_t)(ram_u16(RAM_GAME_SCREEN_ROUTINE) + 4))

static uint8_t timer_hi(void)            { return ram_u8(RAM_SCREEN_TIMER); }
static void    set_timer_hi(uint8_t v)   { ram_w8(RAM_SCREEN_TIMER, v); }
static uint8_t tick_timer_hi(void)
{
    set_timer_hi((uint8_t)(timer_hi() + 1));
    return timer_hi();
}

/* loc_1AEA: Start goes to the game select screen. The port puts its title
 * box first (Start / Continue, Randomizer, Options, Quit Game): Start opens
 * it, and its Start / Continue, or the Randomizer's, comes back here to go on. */
static bool check_start(void)
{
    if (!Tweaks_TitleBox()) {
        if (!(ram_u8(RAM_JOYPAD_PRESSED_1) & 0x80))
            return false;
    } else if (!Tweaks_TakeTitleGo()) {
        if (ram_u8(RAM_JOYPAD_PRESSED_1) & 0x80)
            f1menu_open_title();
        return false;
    }
    ram_w16(RAM_GAME_SCREEN_INDEX, SCREEN_GAMESEL);
    ram_w16(RAM_GAME_SCREEN_ROUTINE, 0);
    ram_w16(RAM_SCREEN_TIMER, 0);
    CopyMainPaletteTable(RAM_PALETTE_TABLE_BUFFER, 0, 0x40);
    UpdateSoundQueue(0xE0);   /* loc_147E0: fade out music */
    ProcessFadeOut();
    VDPDisableDisplay();
    return true;
}

/* loc_432: clear the tiles the "Generations of Doom" art will be revealed
 * into, draw the two logo plane maps and queue the layouts. */
static void setup_logo_maps(void)
{
    ProcessVRAMFill(0x2000, 0x2000, 0);
    DrawPlaneMaps(ADDR_TitlePlaneMapList);
    QueueMapLayoutsToVRAM();
}

/* loc_4EC: reveals one pixel of one tile. `order` picks which of its 64
 * pixels; the source art sits in RAM (chunk_table) and is ORed into VRAM. */
static void reveal_pixel(uint32_t src_tile, uint16_t vram_tile, uint8_t order)
{
    static const uint16_t nibble_mask[4] = { 0xF000, 0x0F00, 0x00F0, 0x000F };
    unsigned which = ((order & 1) ? 1 : 0) | ((order & 2) ? 2 : 0);
    uint16_t offset = (uint16_t)((order >> 1) & ~1u);
    uint16_t bits = ram_u16(src_tile + offset) & nibble_mask[which];
    uint16_t addr = (uint16_t)(vram_tile + offset);
    vdp_vram_write16(addr, (uint16_t)(vdp_vram_read16(addr) | bits));
}

/* loc_45C: 64 steps of 4 frames; each step adds one pixel to each of the
 * 256 tiles at VRAM $2000. Returns false if Start interrupted it. */
static bool reveal_generations_of_doom(void)
{
    for (int step = 0; step < 64; step++) {
        for (int f = 0; f < 4; f++) {
            WaitVBlankAndGamePause();
            RunSecondaryObjs();
            check_start();
            if (ram_u16(RAM_GAME_SCREEN_ROUTINE) == 0) {
                CopyMainPaletteTable(RAM_PALETTE_TABLE_BUFFER, 0, 0x40);
                return false;
            }
        }
        uint8_t order = bus_read8(ADDR_Art_GenerationsOfDoom + (uint32_t)step);
        for (int t = 0; t < 256; t++)
            reveal_pixel(RAM_CHUNK_TABLE + (uint32_t)t * 32, (uint16_t)(0x2000 + t * 32), order);
    }
    return true;
}

/* loc_14D6: { word x, word y } then the string. */
static void draw_title_text(uint32_t entry, uint16_t attr)
{
    DrawText(entry + 4, bus_read16(entry), bus_read16(entry + 2), attr);
}

/* loc_151E: blanks rows `last`..0 of plane A with the 40-space string. */
void ClearTextRows(int last)
{
    for (int y = last; y >= 0; y--)
        DrawText(ADDR_TitleText_BlankLine, 0, y, 0x6000);
}

static void title_init(void)   /* routine $00, loc_13DA */
{
    Rando_SetActive(false);   /* the title box chooses the mode again */
    VDPDisableVInterrupt();
    ram_w16(RAM_SCENE_ID, SCENE_ID_TITLE);
    ProcessSceneData();
    FontFlatten();
    EmptySecondaryObjTable();
    LoadSceneObjects();
    VDPEnableVInterrupt();
    UpdateSoundQueue(MUSIC_TITLE);
    ClearSprites();
    ClearMapLayouts();
    setup_logo_maps();
    ram_w16(RAM_CAMERA_Y_POS_COPY, 0x90);
    QueueMapLayoutsToVRAM();
    VDPEnableDisplay();
    ProcessFadeIn();
    ROUTINE_ADVANCE();
}

static void title_scroll_logo(void)   /* routine $04, loc_142E */
{
    uint16_t y = (uint16_t)(ram_u16(RAM_CAMERA_Y_POS_COPY) - 1);
    ram_w16(RAM_CAMERA_Y_POS_COPY, y);
    if (y == 0)
        ROUTINE_ADVANCE();
    check_start();
}

static void title_show_texts(uint16_t attr, bool with_1b48)
{
    if (with_1b48)
        draw_title_text(ADDR_TitleText_1B48, attr);
    draw_title_text(ADDR_TitleText_1B6C, attr);
    draw_title_text(ADDR_TitleText_1B5C, attr);
    draw_title_text(ADDR_TitleText_PressStart, attr);
}

/* routine $18, loc_153A / loc_155C */
static void title_story(void)
{
    uint16_t t = ram_u16(RAM_SCREEN_TIMER);
    ram_w16(RAM_SCREEN_TIMER, (uint16_t)(t + 1));
    t &= 0xFF;
    if (t == 0xA0) {
        ProcessFadeOut();
        check_start();
    } else if (t == 0) {
        ClearTextRows(0x10);
        uint16_t index = (uint16_t)(ram_u16(RAM_SCREEN_TIMER) >> 6);
        uint32_t e = ADDR_TitleStoryTextTable + index;
        if (bus_read16(e) == 0xFFFF) {
            /* loc_15AC: on to the intro */
            ram_w16(RAM_GAME_SCREEN_INDEX, SCREEN_INTRO);
            ram_w16(RAM_GAME_SCREEN_ROUTINE, 0);
            ram_w16(RAM_CAMERA_Y_POS, 0);
            ram_w16(0xFFFF2E00u, 0);
            VDPDisableDisplay();
            ClearPlaneA();
            ClearPlaneB();
            return;
        }
        uint32_t s = e + bus_read16(e);
        DrawText(s + 2, bus_read8(s), 0x0E, 0x4000);
        e = ADDR_TitleStoryTextTable + (uint16_t)(index + 2);
        s = e + bus_read16(e);
        DrawText(s + 2, bus_read8(s), 0x10, 0x4000);
        ProcessFadeIn();
        return;
    } else {
        check_start();
    }
}

void Screen_Title(void)
{
    switch (ram_u16(RAM_GAME_SCREEN_ROUTINE)) {
    case 0x00:
        title_init();
        title_scroll_logo();   /* falls through in the original */
        break;
    case 0x04:
        title_scroll_logo();
        break;
    case 0x08:   /* loc_1440 */
        if (tick_timer_hi() != 0xA0) {
            check_start();
            break;
        }
        set_timer_hi(0);
        if (!reveal_generations_of_doom())
            break;
        ROUTINE_ADVANCE();
        /* fall into $0C */
        /* fallthrough */
    case 0x0C:   /* loc_145A */
        if (tick_timer_hi() != 0xF0) {
            check_start();
            break;
        }
        set_timer_hi(0);
        ROUTINE_ADVANCE();
        title_show_texts(0x6000, true);
        check_start();
        break;
    case 0x10:   /* loc_14A0 */
        if (tick_timer_hi() == 0) {
            ROUTINE_ADVANCE();
            title_show_texts(0x4000, false);
        }
        check_start();
        break;
    case 0x14:   /* loc_14E0 */
        if (tick_timer_hi() != 0) {
            check_start();
            break;
        }
        ROUTINE_ADVANCE();
        EmptySecondaryObjTable();
        CopyMainPaletteTable(RAM_PALETTE_TABLE_BUFFER, 0, 0x40);
        ProcessFadeOut();
        ClearMapLayouts();
        QueueMapLayoutsToVRAM();
        ClearTextRows(0x1B);
        break;
    case 0x18:
        title_story();
        break;
    default:
        break;
    }
}
