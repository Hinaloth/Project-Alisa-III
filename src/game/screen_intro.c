/*
 * screen_intro.c - the intro shown after the title's story text (disasm:
 * Screen_Intro $166E, Obj_IntroPortraits $1684E, Obj_IntroMaia $16C20).
 *
 * Maia lies washed up on a beach. A picture is drawn in plane A, and after
 * a few seconds it dissolves pixel by pixel; the text window
 * (Obj_IntroDialogueText, in gameover.c) tells how Rhys found her, with
 * the sea rising and falling. Start goes to the game select screen; after
 * a while the game goes back to the Sega screen.
 */
#include "game.h"
#include "vdp.h"

#define SCENE_INTRO       0x212
#define SFX_WAVE          0xBE
#define RAM_SCREEN_TIMER  0xFFFFD016u

#define INTRO_PICTURE     0x016FDAu   /* { base tile, width-1, height-1, words... } */
#define DISSOLVE_ORDER    0x017280u   /* which pixel of every tile goes, step by step */
#define PICTURE_TILES     0x123
#define PICTURE_VRAM      0x6000

static void intro_check_start(void)   /* loc_1B20: Start goes back to the title */
{
    if (!(ram_u8(RAM_JOYPAD_PRESSED_1) & 0x80))
        return;
    ram_w16(RAM_GAME_SCREEN_INDEX, SCREEN_TITLE);
    ram_w16(RAM_GAME_SCREEN_ROUTINE, 0);
    ram_w16(RAM_SCREEN_TIMER, 0);
    FadeOutMusic();
    ProcessFadeOut();
    VDPDisableDisplay();
}

void Screen_Intro(void)
{
    switch (ram_u16(RAM_GAME_SCREEN_ROUTINE)) {
    case 0x00:
        VDPDisableVInterrupt();
        ram_w16(RAM_SCENE_ID, SCENE_INTRO);
        ProcessSceneData();
        VDPEnableVInterrupt();
        VDPEnableDisplay();
        FontAddShadow();
        EmptySecondaryObjTable();
        LoadSceneObjects();
        ram_w16(RAM_GAME_SCREEN_ROUTINE, 4);
        ram_w16(RAM_SCREEN_TIMER, 0);
        return;
    case 0x04:
        FadeInField();
        ram_w16(RAM_GAME_SCREEN_ROUTINE, 8);
        /* fallthrough */
    default:
        break;
    }

    if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_2, 2)) {   /* the story text */
        ram_bclr(RAM_GLOBAL_STATUS_FLAGS_2, 2);
        ram_bset(RAM_SCRIPT_FLAGS, 7);              /* scrolls by itself */
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_4, 7);     /* objects keep running */
        MainGame_GameScript();
        ram_bclr(RAM_SCRIPT_FLAGS, 7);
        ram_bclr(RAM_GLOBAL_STATUS_FLAGS_4, 7);
        return;
    }
    uint16_t t = (uint16_t)((ram_u16(RAM_SCREEN_TIMER) + 1) & 0x1FF);
    ram_w16(RAM_SCREEN_TIMER, t);
    if (t != 0) {
        intro_check_start();
        return;
    }
    /* time's up: back to the Sega screen */
    FadeOutMusic();
    ram_w16(RAM_GAME_SCREEN_INDEX, SCREEN_SEGA);
    CopyMainPaletteTable(RAM_PALETTE_TABLE_BUFFER, 0, 0x40);
    ProcessFadeOut();
    VDPDisableDisplay();
    ClearSprites();
    ClearMapLayouts();
    EmptySecondaryObjTable();
    QueueMapLayoutsToVRAM();
}

/* One step of the dissolve: the same pixel of every tile of the picture
 * becomes transparent. */
static void dissolve_step(uint8_t which)
{
    static const uint16_t keep[4] = { 0x0FFF, 0xF0FF, 0xFF0F, 0xFFF0 };
    uint16_t offset = (uint16_t)((which >> 1) & 0x7E);
    uint16_t mask = keep[which & 3];
    for (uint16_t tile = 0; tile < PICTURE_TILES; tile++) {
        uint16_t a = (uint16_t)(PICTURE_VRAM + tile * 0x20 + offset);
        vdp_vram_write16(a, (uint16_t)(vdp_vram_read16(a) & mask));
    }
}

void Obj_IntroPortraits(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00: {   /* the picture */
        uint32_t p = INTRO_PICTURE;
        uint16_t base = bus_read16(p);
        int w = bus_read16(p + 2) + 1, h = bus_read16(p + 4) + 1;
        p += 6;
        uint32_t row = RAM_MAP_LAYOUT_FG + 0x210;
        for (int y = 0; y < h; y++, row += 0x80)
            for (int x = 0; x < w; x++, p += 2)
                ram_w16(row + (uint32_t)x * 2, (uint16_t)(base + bus_read16(p)));
        ram_w8(obj + OBJ_FRAME_COUNTER + 1, 4);
        ram_w8(obj + OBJ_FRAME_COUNTER, 0xC0);
        ram_w16(obj + OBJ_ROUTINE, 4);
        QueueMapLayoutsToVRAM();
        return;
    }
    case 0x04: {   /* shown for a while */
        uint8_t c = (uint8_t)(ram_u8(obj + OBJ_FRAME_COUNTER) - 1);
        if (c) {
            ram_w8(obj + OBJ_FRAME_COUNTER, c);
            return;
        }
        ram_w8(obj + OBJ_FRAME_COUNTER, 0xA0);
        uint8_t n = (uint8_t)(ram_u8(obj + OBJ_FRAME_COUNTER + 1) - 1);
        if (n)
            ram_w8(obj + OBJ_FRAME_COUNTER + 1, n);
        else
            ram_w16(obj + OBJ_ROUTINE, 8);
        return;
    }
    case 0x08:   /* then dissolves over 64 frames */
        for (uint32_t step = 0; step < 0x40; step++) {
            WaitVBlankAndGamePause();
            dissolve_step(bus_read8(DISSOLVE_ORDER + step));
        }
        UpdateSFX(SFX_WAVE);
        ram_w16(obj + OBJ_ROUTINE, 0x0C);
        return;
    default: {   /* the waves, every two seconds */
        uint8_t n = (uint8_t)((ram_u8(obj + OBJ_FRAME_COUNTER + 1) + 1) & 0x7F);
        ram_w8(obj + OBJ_FRAME_COUNTER + 1, n);
        if (n == 0)
            UpdateSFX(SFX_WAVE);
        return;
    }
    }
}

void Obj_IntroMaia(uint32_t obj)
{
    if (ram_u16(obj + OBJ_ROUTINE) == 0) {
        ram_w16(obj + OBJ_X_POS, 0x100);
        ram_w16(obj + OBJ_Y_POS, 0xF8);
        ram_w16(obj + OBJ_SPRITE_TYPE, 0x14);
        ram_w16(obj + OBJ_ART_TILE, 0x2000);
        ram_w32(obj + OBJ_MAPPINGS, 0x0213B0u);
        ram_w16(obj + OBJ_ROUTINE, 4);
    }
    Obj_SpritePosOnScreenTest(obj);
    Obj_LoadSprite(obj);
}
