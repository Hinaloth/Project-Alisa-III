/*
 * marriage.c - choosing a bride, the wedding, and the move to the next
 * generation (disasm: MainGame_MarriageOptions $179C2 and loc_17A54 ...
 * loc_17E4C, loc_1AAD0).
 *
 * The screen shows the two brides side by side in frames, with "I will
 * marry ..." for each in the message box. Left/right moves the choice
 * (the frame of the chosen one lights up), A or C confirms. Then comes the
 * proposal conversation, the wedding picture with its vows, and the next
 * generation starts with the chosen bride's son or daughter.
 *
 * The choice sets an event flag (table at $17E66). Setting it and running
 * the events lets the generation's story event decide who the next hero
 * is, in generation_index_saved.
 */
#include "game.h"
#include "rando.h"
#include "roster.h"
#include "input.h"
#include "window.h"

#define ADDR_MarriageScenes        0x017E58u   /* the choosing scene, per generation */
#define ADDR_MarriageFlags         0x017E66u   /* 2 bytes per generation: event flag of each bride */
#define ADDR_GenerationStartScenes 0x017E6Cu   /* first scene of each generation */
#define ADDR_MarriageFrames        0x017E7Au   /* 2 longs: frame of each bride in map_layout_fg */
#define ADDR_MarriagePortraits     0x017E82u   /* 2 bytes per generation: portrait of each bride */
#define ADDR_MarriageScripts       0x017E88u   /* per generation: { proposal, vows } per bride */
#define ADDR_MarriageTexts         0x017EA6u   /* per generation: "I will marry ..." x2 */
#define ADDR_WeddingPlaneMap       0x01AC14u   /* loc_1AC14 */
#define ADDR_WeddingPortraitOffs   0x01AB3Au   /* MarriagePortraitArtOffs */
#define ADDR_WinAttrMarriage       0x03DB70u   /* message box */
#define ADDR_WinAttrMarriage2      0x03DB7Cu   /* second frame (unused text) */

#define SCENE_GENERATION_TRANSITION 0x384
#define SCENE_WEDDING               0x3B0
#define MUSIC_WEDDING               0x91
#define RAM_GENERATION_INDEX_SAVED  0xFFFFD136u
#define RAM_PORTRAIT_LEFT           0xFFFFD122u
#define RAM_PORTRAIT_RIGHT          0xFFFFD123u
#define GSF4_CAN_ESCAPIPE           4

#define MV_BLINK      WV(0x0C)   /* byte: blink timer (and the word at $0C) */
#define MV_CHOICE     WV(0x0D)   /* byte: 0 left bride, 4 right bride */
#define MV_CHOSEN     WV(0x22)   /* byte: the confirmed choice */

static uint16_t generation(void) { return ram_u16(RAM_GENERATION_INDEX); }
static void next_routine(void) { ram_w16(RAM_GAME_GENERAL_ROUTINE, (uint16_t)(ram_u16(RAM_GAME_GENERAL_ROUTINE) + 4)); }

/* The row of the message box for choice `sel` (0 / 4): rows 1 and 3. */
static int choice_row(int sel) { return sel / 2 + 1; }

/* loc_17DA6 / loc_17DE0 / loc_17E1A: switches palette line 2 on the frame
 * around bride `sel`'s portrait (toggle, on, off). */
typedef enum { FRAME_TOGGLE, FRAME_ON, FRAME_OFF } FrameOp;

static void frame_word(uint32_t a, FrameOp op)
{
    uint16_t v = ram_u16(a);
    v = op == FRAME_TOGGLE ? (uint16_t)(v ^ 0x2000) : op == FRAME_ON ? (uint16_t)(v | 0x2000) : (uint16_t)(v & 0xDFFF);
    ram_w16(a, v);
}

static void frame_light(int sel, FrameOp op)
{
    uint32_t at = bus_read32(ADDR_MarriageFrames + (uint32_t)sel);
    for (int i = 0; i < 10; i++)
        frame_word(at + (uint32_t)i * 2, op);
    for (int r = 1; r <= 8; r++) {
        frame_word(at + (uint32_t)r * 0x80, op);
        frame_word(at + (uint32_t)r * 0x80 + 0x12, op);
    }
    for (int i = 0; i < 10; i++)
        frame_word(at + 9 * 0x80 + (uint32_t)i * 2, op);
}

static void upload_plane_a(void)   /* loc_FC18 */
{
    dma_queue_add_vram(RAM_MAP_LAYOUT_FG, 0x00000003u /* $C000 */, 0x0E00);
}

/* loc_17D16: both brides framed, and the message box frames. */
static void draw_brides(void)
{
    ClearMapLayouts();
    Win_LoadAttributes(ADDR_WinAttrMarriage);
    Win_BuildFrame(WINBUF_MESSAGE);
    Win_LoadAttributes(ADDR_WinAttrMarriage2);
    Win_BuildFrame(WINBUF_YES_NO);
    uint32_t faces = ADDR_MarriagePortraits + generation() * 2u;
    DrawPortrait(bus_read8(faces), PORTRAIT_LEFT_AT);
    DrawPortrait(bus_read8(faces + 1), PORTRAIT_RIGHT_AT);
    DrawPortraitFrame(PORTRAIT_LEFT_FRAME);
    DrawPortraitFrame(PORTRAIT_RIGHT_FRAME);
    QueueMapLayoutsToVRAM();
}

/* loc_1AAD0: the wedding picture (a plane map at $2200), and from the
 * second generation on, the chosen bride's face painted into it. */
static void draw_wedding(void)
{
    uint32_t m = ADDR_WeddingPlaneMap;
    uint16_t base = bus_read16(m);
    int w = bus_read16(m + 2), h = bus_read16(m + 4);
    m += 6;
    for (int y = 0; y <= h; y++)
        for (int x = 0; x <= w; x++, m += 2)
            ram_w16(RAM_MAP_LAYOUT_FG + 0x200 + (uint32_t)y * 0x80 + (uint32_t)x * 2,
                    (uint16_t)(base + bus_read16(m)));
    if (generation() != 0) {   /* loc_1AB06 */
        uint32_t t = ADDR_WeddingPortraitOffs + generation() * 2u;
        t += bus_read16(t);
        t += ram_u8(MV_CHOSEN) / 2u;
        t += bus_read16(t);
        uint32_t to = RAM_MAP_LAYOUT_FG + 0x49E;
        for (int r = 0; r < 5; r++, to += 0x80, t += 10)
            for (int i = 0; i < 10; i += 2)
                ram_w16(to + (uint32_t)i, bus_read16(t + (uint32_t)i));
    }
    QueueMapLayoutsToVRAM();
}

/* The proposal (which = 0) or the vows (which = 2) for the chosen bride. */
static void run_marriage_script(int which)
{
    uint32_t t = ADDR_MarriageScripts + generation() * 2u;
    t += bus_read16(t);
    t += ram_u8(MV_CHOSEN);
    ram_w16(RAM_SCRIPT_OFFSET, bus_read16(t + (uint32_t)which));
    ram_w16(0xFFFFD216u, 0);
    ram_w16(0xFFFFD21Cu, 0);
    ram_w16(0xFFFFD20Au, 0);
    MainGame_GameScript();
}

static void screen_swap(void (*draw)(void))
{
    ProcessFadeOut();
    VDPDisableDisplay();
    VDPDisableVInterrupt();
    ClearSprites();
    draw();
    VDPEnableVInterrupt();
    VDPEnableDisplay();
    ProcessFadeIn();
    next_routine();
    ram_w16(MV_BLINK, 0);
}

static void wedding_scene(void)   /* loc_17C96 */
{
    ClearMapLayouts();
    ram_w16(RAM_SCENE_ID, SCENE_WEDDING);
    ProcessSceneData();
    draw_wedding();
}

/* loc_17B68: moving between the two brides and choosing one. */
static void choose(void)
{
    uint8_t pressed = ram_u8(RAM_JOYPAD_PRESSED_1);
    int sel = ram_u8(MV_CHOICE);
    if (pressed & (PAD_C | PAD_A)) {
        PlaySelectionSound();
        ram_w8(MV_CHOSEN, (uint8_t)sel);
        uint32_t i = (uint32_t)(sel >> 2) + generation() * 2u;
        ram_w8(RAM_PORTRAIT_LEFT, 0);
        ram_w8(RAM_PORTRAIT_RIGHT, bus_read8(ADDR_MarriagePortraits + i));
        ram_w8(RAM_EVENT_FLAGS + bus_read8(ADDR_MarriageFlags + i), 0xFF);
        ProcessGameEvents();   /* the story event picks the next generation */
        Win_CursorOn(choice_row(sel));
        frame_light(sel, FRAME_ON);
        next_routine();
        upload_plane_a();
        return;
    }
    if (pressed & (PAD_UP | PAD_DOWN | PAD_LEFT | PAD_RIGHT)) {
        int now = (sel + 4) & 4;
        ram_w8(MV_CHOICE, (uint8_t)now);
        Win_CursorOff(choice_row(sel));
        frame_light(sel, FRAME_OFF);
        ram_w8(MV_BLINK, 0);
        sel = now;
    } else {
        uint8_t t = (uint8_t)((ram_u8(MV_BLINK) + 1) & 7);
        ram_w8(MV_BLINK, t);
        if (t)
            return;
    }
    Win_CursorToggle(choice_row(sel));
    frame_light(sel, FRAME_TOGGLE);
    upload_plane_a();
}

static void marriage_step(void)
{
    switch (ram_u16(RAM_GAME_GENERAL_ROUTINE)) {
    case 0x00: {   /* loc_17B28: the "I will marry ..." lines */
        next_routine();
        Win_LoadAttributes(ADDR_WinAttrMarriage);
        Win_SetPosition();
        uint32_t text = ADDR_MarriageTexts + generation() * 2u;
        text += bus_read16(text);
        Win_SetupText(text, WINBUF_MESSAGE + 0x36, 0x8000);
        break;
    }
    case 0x04: Win_OpenMessage(); break;
    case 0x08: ram_w16(MV_BLINK, 0); next_routine(); /* fall through */
    case 0x0C: choose(); break;
    case 0x10: screen_swap(DrawPortraits); break;   /* the proposal, face to face */
    case 0x14:
        run_marriage_script(0);
        ram_w16(RAM_GAME_GENERAL_ROUTINE, 0x18);
        break;
    case 0x18: screen_swap(wedding_scene); break;
    case 0x1C:
        run_marriage_script(2);
        ram_w8(RAM_GAME_GENERAL_ROUTINE, 0xFF);   /* done */
        break;
    default: break;
    }
}

/* loc_17A78: the new generation begins. */
static void start_next_generation(void)
{
    FadeOutMusic();
    ProcessFadeOut();
    VDPDisableDisplay();
    VDPDisableVInterrupt();
    ClearSprites();
    StartGeneration(ram_u16(RAM_GENERATION_INDEX_SAVED));
}

/* The rest of it, once the screen is dark. */
void StartGeneration(uint16_t next)
{
    ram_w16(RAM_SCENE_ID, (uint16_t)(SCENE_GENERATION_TRANSITION + next * 2));
    ProcessSceneData();
    ram_w16(RAM_GAME_SCREEN_INDEX, SCREEN_MAINGAME);
    ram_w16(RAM_GAME_SCREEN_ROUTINE, 0);
    ram_w16(RAM_GENERATION_INDEX, next);
    ram_w16(RAM_SCENE_ID, bus_read16(ADDR_GenerationStartScenes + next * 2u));
    ram_w16(RAM_PARTY_MEMBERS_NUM, 0);
    LoadGenerationStart();
    ProcessSceneData();
    LoadMapSettings();
    InitParty();
    Roster_LeaderArt();   /* the port */
    InitMapObjects();
    EmptySecondaryObjTable();
    LoadSceneObjects();
    ProcessGameEvents();
    RunPrimaryObjs();
    RunSecondaryObjs();
    BuildSprites();
    VDPEnableVInterrupt();
    VDPEnableDisplay();
    ram_bclr(0xFFFFD009u, 5);
    ProcessFadeIn();
}

/* The Randomizer: the generation goes on where the wedding began. */
static void back_to_the_map(uint16_t scene, uint8_t screen_x, uint8_t screen_y)
{
    Rando_Wedding();
    FadeOutMusic();
    ProcessFadeOut();
    ram_w16(RAM_SCENE_ID_SAVED, scene);
    ram_w16(RAM_SCENE_X_POS, ram_u16(RAM_MAP_CONTROLS + OBJ_X_POS));
    ram_w16(RAM_SCENE_Y_POS, ram_u16(RAM_MAP_CONTROLS + OBJ_Y_POS));
    ram_w8(RAM_SCREEN_X_POS, screen_x);
    ram_w8(RAM_SCREEN_Y_POS, screen_y);
    ram_bclr(0xFFFFD009u, 5);
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 4);   /* the scene reloads next frame */
}

void MainGame_MarriageOptions(void)
{
    const uint16_t scene = ram_u16(RAM_SCENE_ID);
    const uint8_t screen_x = ram_u8(0xFFFFD215u), screen_y = ram_u8(0xFFFFD21Bu);
    ram_w16(WV(0x02), 0);
    ram_w16(MV_BLINK, 0);
    ram_w16(RAM_GAME_GENERAL_ROUTINE, 0);
    ram_w16(WV_WIDTH, 0x80);
    ram_w16(WV_CHARS_PER_LINE, 8);
    ram_w16(RAM_SCENE_ID, bus_read16(ADDR_MarriageScenes + generation() * 2u));
    if (!ram_btst(0xFFFFD009u, 5))
        ProcessFadeOut();
    ram_bclr(0xFFFFD009u, 5);
    FadeOutMusic();
    VDPDisableDisplay();
    VDPDisableVInterrupt();
    ram_w16(RAM_CAMERA_X_POS, 0);
    ram_w16(RAM_CAMERA_Y_POS, 0);
    ram_w16(RAM_CAMERA_X_POS_COPY, 0);
    ram_w16(RAM_CAMERA_Y_POS_COPY, 0);
    UploadCameraScroll();
    ClearSprites();
    ProcessSceneData();
    draw_brides();
    VDPEnableVInterrupt();
    VDPEnableDisplay();
    UpdateSoundQueue(MUSIC_WEDDING);
    ProcessFadeIn();

    for (;;) {
        WaitVBlankAndGamePause();
        if (ram_u16(RAM_GAME_GENERAL_ROUTINE) & 0x8000)
            break;
        marriage_step();
    }
    if (Rando_Eras()) {
        back_to_the_map(scene, screen_x, screen_y);
        return;
    }
    start_next_generation();
}
