/*
 * space.c - the "space screen": the short scenes played on a starfield
 * away from the map (disasm: MainGame_SpaceScreen .. loc_161C0).
 *
 * $FFFFD124 picks the scene (even numbers, 0..$18). Each has a scene id,
 * a starfield with some pictures drawn on plane B, optional music, sound
 * and script, and a set of objects (loaded into the tertiary table) that
 * act out the scene and end it by setting game_general_routine negative.
 * Some scenes also scroll two lines of story text at the bottom. Then the
 * scene goes back to the map, to Aridia (Sean's start), or on to the
 * credits:
 *
 *   $00 Sean's ending        $02 the story of New Mota   $04 the two moons
 *   $06 Crys's ending        $08 Adan's ending           $0A Aron's start
 *   $0C Aron's ending        $0E/$10 Sean's start        $12..$18 New Mota
 *
 * The objects keep their state in object RAM as the originals do; a timer
 * shared by several of them sits at $FFFFD15E.
 */
#include "game.h"
#include "rom_addresses.h"
#include "window.h"
#include "vdp.h"

#define RAM_SPACE_SCENE   0xFFFFD124u
#define RAM_SPACE_TIMER   0xFFFFD15Eu   /* word; its low byte also counts on its own */
#define SPACE_SAVED_CAM   (WINVARS + 0x10)   /* x, y, x copy, y copy, then the scene id */

#define SPACE_SCENE_IDS   0x015F0Eu
#define SPACE_EXITS       0x015F28u
#define SPACE_PICTURES    0x015F5Cu
#define SPACE_SCRIPTS     0x015F90u
#define SPACE_TEXTS       0x015FAAu
#define SPACE_SFX         0x015FC6u
#define SPACE_MUSIC       0x015FE0u
#define STAR_ROWS         0x0161C0u

#define EXIT_CREDITS      0x015066u
#define EXIT_BACK         0x014F68u
#define EXIT_ARIDIA       0x014FE2u

#define GAMESCRIPT2_OFFS  (0x0303C0u - ADDR_GameScript)
#define SCRIPT_CREDITS_END 0x03F0     /* loc_307B0-GameScript2, as rev 1 compares it */
#define SCRIPT_CRYS_END    0x011A     /* loc_304DA-GameScript2 */
#define SCRIPT_ARON_END    (0x0305FEu - ADDR_GameScript)

#define MUSIC_ENDING1     0xA4
#define MUSIC_CREDITS     0xA8
#define SFX_LASER         0xC8
#define SFX_DESTRUCTION   0xD4
#define SFX_EXPLOSION     0xD6
#define SFX_SCENE_END     0xE3
#define SCENE_WREN_TRANSFORM 0x238
#define SCENE_ARIDIA_WORLD   0x1EA
#define BLANK_LINE        0x001B8Cu   /* 40 spaces */

static uint16_t space_scene(void) { return ram_u16(RAM_SPACE_SCENE); }
static uint16_t timer(void) { return ram_u16(RAM_SPACE_TIMER); }
static void set_timer(uint16_t v) { ram_w16(RAM_SPACE_TIMER, v); }
static void end_scene(void) { ram_w8(RAM_GAME_GENERAL_ROUTINE, 0xFF); }
static void auto_scroll_text(void) { ram_bset(RAM_SCRIPT_FLAGS, 7); }
static void run_script(uint16_t offset)
{
    ram_w16(RAM_SCRIPT_OFFSET, offset);
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 2);
}

static uint16_t routine(uint32_t obj) { return ram_u16(obj + OBJ_ROUTINE); }
static void next_routine(uint32_t obj) { ram_w16(obj + OBJ_ROUTINE, (uint16_t)(routine(obj) + 4)); }
static uint16_t count(uint32_t obj)
{
    uint16_t c = (uint16_t)(ram_u16(obj + OBJ_FRAME_COUNTER) + 1);
    ram_w16(obj + OBJ_FRAME_COUNTER, c);
    return c;
}
static void move(uint32_t obj, int dx, int dy)
{
    ram_w16(obj + OBJ_X_POS, (uint16_t)(ram_u16(obj + OBJ_X_POS) + dx));
    ram_w16(obj + OBJ_Y_POS, (uint16_t)(ram_u16(obj + OBJ_Y_POS) + dy));
}
static void place(uint32_t obj, uint16_t x, uint16_t y)
{
    ram_w16(obj + OBJ_X_POS, x);
    ram_w16(obj + OBJ_Y_POS, y);
}
static void look(uint32_t obj, uint32_t mappings, uint16_t art)
{
    ram_w32(obj + OBJ_MAPPINGS, mappings);
    ram_w16(obj + OBJ_SPRITE_TYPE, 0x14);
    ram_w16(obj + OBJ_ART_TILE, art);
}
static void draw(uint32_t obj)
{
    Obj_SpritePosOnScreenTest(obj);
    Obj_LoadSprite(obj);
}
static void draw_front(uint32_t obj)
{
    Obj_SpritePosOnScreenTest(obj);
    Obj_LoadSpriteInFront(obj);
}
static void camera_copy_add(int d)
{
    ram_w16(RAM_CAMERA_X_POS_COPY, (uint16_t)(ram_u16(RAM_CAMERA_X_POS_COPY) + d));
}

/* ---- the starfield ------------------------------------------------------- */

/* loc_15FFA: both planes, the scroll table and more, all cleared. */
static void clear_layouts(void)
{
    for (uint32_t i = 0; i < 0x2400; i += 4)
        ram_w32(RAM_MAP_LAYOUT_FG + i, 0);
}

/* loc_160C4: plane B filled with black space and a scatter of stars
 * (one list of columns per row, used for both halves of the plane). */
void SpaceDrawStars(void)
{
    for (uint32_t i = 0; i < 0xE00; i += 2)
        ram_w16(RAM_MAP_LAYOUT_BG + i, 0x280);
    for (uint32_t half = 0; half <= 0x50; half += 0x50) {
        uint32_t row = RAM_MAP_LAYOUT_BG + half, t = STAR_ROWS;
        while (row < 0xFFFF3F80u) {
            uint8_t col = bus_read8(t++);
            if (col == 0xFF)
                row += 0x80;   /* next row */
            else
                ram_w16(row + col * 2u, 0x281);
        }
    }
}

/* ---- story text along the bottom ------------------------------------------ */

/* loc_14EA8: every 512 frames the next two lines; blanked a little before. */
static void scroll_story_text(void)
{
    if (!ram_btst(RAM_SCRIPT_FLAGS, 7))
        return;
    uint16_t t = timer();
    set_timer((uint16_t)(t + 1));
    t &= 0x1FF;
    if (t == 0x1E0) {
        FontFlatten();
        ClearTextRows(0x1C);
        return;
    }
    if (t != 0)
        return;
    FontFlatten();
    uint32_t list = bus_read32(SPACE_TEXTS + space_scene() * 2u);
    uint32_t e = list + (uint32_t)((int16_t)timer() >> 7);
    if (bus_read16(e + 4) == 0xFFFF)
        ram_bclr(RAM_SCRIPT_FLAGS, 7);
    DrawText(e + bus_read16(e), 8, 0x14, 0);
    e += 2;
    DrawText(e + bus_read16(e), 8, 0x16, 0);
}

/* loc_14E46: a line of dialogue asked for by an object. */
static void scene_dialogue(void)
{
    if (!ram_btst(RAM_GLOBAL_STATUS_FLAGS_2, 2))
        return;
    ram_bclr(RAM_GLOBAL_STATUS_FLAGS_2, 2);
    ram_bset(RAM_SCRIPT_FLAGS, 7);
    if (space_scene() != 2)
        ram_bset(0xFFFFD008u, 7);
    RunScriptKeepingCamera();
    ram_bclr(RAM_SCRIPT_FLAGS, 7);
    ram_bclr(0xFFFFD008u, 7);
    if (space_scene() >= 0x11)
        end_scene();
    if (space_scene() == 2) {
        ProcessFadeOut();
        RunTertiaryObjs();
        BuildSprites();
        ProcessFadeIn();
    }
}

/* ---- where the scene leads ------------------------------------------------ */

static void back_to_map(void)   /* loc_14F68 */
{
    ProcessFadeOut();
    VDPDisableDisplay();
    VDPDisableVInterrupt();
    ram_w16(RAM_SCENE_ID, ram_u16(SPACE_SAVED_CAM + 8));
    ram_w16(RAM_CAMERA_X_POS, ram_u16(SPACE_SAVED_CAM));
    ram_w16(RAM_CAMERA_Y_POS, ram_u16(SPACE_SAVED_CAM + 2));
    ram_w16(RAM_CAMERA_X_POS_COPY, ram_u16(SPACE_SAVED_CAM + 4));
    ram_w16(RAM_CAMERA_Y_POS_COPY, ram_u16(SPACE_SAVED_CAM + 6));
    vdp_write_ctrl16(0x8B00);
    UploadCameraScroll();
    ram_w16(WINVARS, 0);
    ProcessSceneData();
    DrawFullMap();
    ram_w8(RAM_JOYPAD_HELD_1, 0);
    ram_w8(RAM_JOYPAD_PRESSED_1, 0);
    RunPrimaryObjs();
    RunSecondaryObjs();
    BuildSprites();
    VDPEnableVInterrupt();
    VDPEnableDisplay();
    ProcessFadeIn();
}

static void on_to_aridia(void)   /* loc_14FE2 */
{
    ProcessFadeOut();
    VDPDisableDisplay();
    VDPDisableVInterrupt();
    ram_w16(RAM_SCENE_ID_SAVED, SCENE_ARIDIA_WORLD);
    ram_w16(RAM_SCENE_ID, SCENE_ARIDIA_WORLD);
    ram_w16(RAM_SCENE_X_POS, 0x640);
    ram_w16(RAM_SCENE_Y_POS, 0x330);
    ram_w8(RAM_SCREEN_X_POS, 0x29);
    ram_w8(RAM_SCREEN_Y_POS, 0x12);
    ClearMapLayouts();
    ProcessSceneData();
    LoadMapSettings();
    InitMapObjects();
    EmptySecondaryObjTable();
    LoadSceneObjects();
    ProcessGameEvents();
    RunPrimaryObjs();
    RunSecondaryObjs();
    BuildSprites();
    VDPEnableVInterrupt();
    VDPEnableDisplay();
    ProcessFadeIn();
}

/* loc_15066: the staff roll, then back to the title. */
static void credits(void)
{
    FadeOutMusic();
    ProcessFadeOut();
    VDPDisableDisplay();
    VDPDisableVInterrupt();
    ClearSprites();
    ram_w16(RAM_SCENE_ID, SCENE_WREN_TRANSFORM);
    ProcessSceneData();
    FontAddShadow();
    clear_layouts();
    ClearTextRows(0x40);
    QueueMapLayoutsToVRAM();
    EmptyTertiaryObjTable();
    ram_w32(RAM_TERTIARY_OBJ_TABLE, 0xC0000000u);
    ram_w32(RAM_TERTIARY_OBJ_TABLE + 4, 0x01A156u);
    UpdateSoundQueue(MUSIC_CREDITS);
    VDPEnableVInterrupt();
    VDPEnableDisplay();
    ProcessFadeIn();
    do {
        WaitVBlankAndGamePause();
        if (ram_u16(RAM_SCRIPT_OFFSET) == SCRIPT_CREDITS_END)
            break;
        RunTertiaryObjs();
    } while (1);
    FadeOutMusic();
    ProcessFadeOut();
    GameRestart();
}

void MainGame_SpaceScreen(void)
{
    const uint16_t s = space_scene();
    ram_w16(WINVARS + 2, 0);
    ram_w16(WINVARS + 0x0C, 0);
    ram_w16(RAM_GAME_GENERAL_ROUTINE, 0);
    ram_w16(SPACE_SAVED_CAM, ram_u16(RAM_CAMERA_X_POS));
    ram_w16(SPACE_SAVED_CAM + 2, ram_u16(RAM_CAMERA_Y_POS));
    ram_w16(SPACE_SAVED_CAM + 4, ram_u16(RAM_CAMERA_X_POS_COPY));
    ram_w16(SPACE_SAVED_CAM + 6, ram_u16(RAM_CAMERA_Y_POS_COPY));
    ram_w16(SPACE_SAVED_CAM + 8, ram_u16(RAM_SCENE_ID));
    ram_w16(RAM_SCENE_ID, bus_read16(SPACE_SCENE_IDS + s));
    uint16_t music = bus_read16(SPACE_MUSIC + s);
    if (!(music & 0x8000))
        UpdateSoundQueue(music);

    ProcessFadeOut();
    VDPDisableDisplay();
    VDPDisableVInterrupt();
    ram_w16(RAM_CAMERA_X_POS, 0);
    ram_w16(RAM_CAMERA_Y_POS, 0);
    ram_w16(RAM_CAMERA_X_POS_COPY, 0);
    ram_w16(RAM_CAMERA_Y_POS_COPY, 0);
    set_timer(0);
    UploadCameraScroll();
    ClearSprites();
    EmptyTertiaryObjTable();
    if (s < 0x13)
        LoadSceneObjectsTo(RAM_TERTIARY_OBJ_TABLE);
    ProcessSceneData();
    clear_layouts();
    uint16_t script = bus_read16(SPACE_SCRIPTS + s);
    if (!(script & 0x8000))
        run_script((uint16_t)(script + GAMESCRIPT2_OFFS));
    uint16_t sfx = bus_read16(SPACE_SFX + s);
    if (!(sfx & 0x8000))
        UpdateSFX(sfx);
    SpaceDrawStars();
    DrawPlaneMaps(bus_read32(SPACE_PICTURES + s * 2u));
    QueueMapLayoutsToVRAM();
    dma_queue_add_vram(0xFFFF2E00u, 0x2C000002u, 0x400);   /* loc_D27E */
    dma_queue_add(0xFFFF4000u, 0x70C6u, 0, 0x50);          /* loc_D298 */
    RunTertiaryObjs();
    BuildSprites();
    VDPEnableVInterrupt();
    VDPEnableDisplay();
    ProcessFadeIn();

    for (;;) {
        WaitVBlankAndGamePause();
        if (ram_u16(RAM_GAME_GENERAL_ROUTINE) & 0x8000)
            break;
        scene_dialogue();
        scroll_story_text();
        RunTertiaryObjs();
        BuildSprites();
    }

    UpdateSFX(SFX_SCENE_END);
    switch (bus_read32(SPACE_EXITS + s * 2u)) {
    case EXIT_CREDITS: credits(); break;
    case EXIT_ARIDIA:  on_to_aridia(); break;
    default:           back_to_map(); break;
    }
}

/* ---- the staff roll (loc_1A156) ------------------------------------------- */

/* Lines scroll up; each entry of the list is {x, time} and a string, drawn
 * just below the screen when the scroll reaches its time. Crys's ending
 * rolls at half speed with its own list, though rev 1 checks for it with
 * a script offset that never matches. */
#define CREDITS_LIST      0x01A2E6u
#define CREDITS_LIST_CRYS 0x01A2B8u
#define CREDITS_NEXT      0xFFFF2E00u   /* word: offset of the next entry */

static bool crys_credits(void) { return ram_u16(RAM_SCRIPT_OFFSET) == SCRIPT_CRYS_END; }
static uint16_t credits_scroll(uint16_t c) { return (uint16_t)(c >> (crys_credits() ? 2 : 1)); }

static void credits_scroll_up(uint32_t obj)   /* loc_1A1F4 */
{
    uint16_t y = credits_scroll(ram_u16(obj + OBJ_FRAME_COUNTER)) & 0x1FF;
    ram_w16(RAM_CAMERA_Y_POS, y);
    uint16_t c = count(obj);
    if (y & 7)
        return;
    uint16_t row = (credits_scroll(c) & 0x1FF) >> 3;
    DrawText(BLANK_LINE, 0, row, 0x6000);
}

void Obj_Credits(uint32_t obj)
{
    switch (routine(obj)) {
    case 0x00:
        ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        ram_w16(obj + OBJ_ROUTINE, 4);
        /* fallthrough */
    case 0x04: {
        uint32_t e = (crys_credits() ? CREDITS_LIST_CRYS : CREDITS_LIST) + ram_u16(CREDITS_NEXT);
        if (bus_read16(e) == 0xFFFF)
            next_routine(obj);
        e += bus_read16(e);
        uint16_t when = (uint16_t)((uint8_t)(bus_read8(e + 1) + 0x80) << 3);
        uint16_t now = credits_scroll(ram_u16(obj + OBJ_FRAME_COUNTER)) & 0x7FF;
        if (now == when) {
            DrawText(e + 2, bus_read8(e), ((now >> 3) + 0x1C) & 0x3F, 0x6000);
            ram_w16(CREDITS_NEXT, (uint16_t)(ram_u16(CREDITS_NEXT) + 2));
        }
        credits_scroll_up(obj);
        return;
    }
    case 0x08:   /* the last line goes up to the top */
        credits_scroll_up(obj);
        if (crys_credits()) {
            ram_w16(RAM_SCRIPT_OFFSET, SCRIPT_CREDITS_END);
            return;
        }
        if (ram_u16(RAM_CAMERA_Y_POS) != 0x10)
            return;
        ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        next_routine(obj);
        /* fallthrough */
    default:   /* and stays a while */
        if (count(obj) == 0x520)
            ram_w16(RAM_SCRIPT_OFFSET, SCRIPT_CREDITS_END);
        return;
    }
}

/* ---- the two moons (Obj_TwoMoonsManager) ----------------------------------- */

/* The two halves of the picture slide together; then any button (or ten
 * seconds) ends the scene. */
void Obj_TwoMoonsManager(uint32_t obj)
{
    if (routine(obj) == 0) {
        vdp_write_ctrl16(0x8B06);
        uint16_t c = (uint16_t)(ram_u16(WINVARS + 0x0C) + 1);
        ram_w16(WINVARS + 0x0C, c);
        uint16_t d = (uint16_t)((int16_t)c >> 3) & 0x1FF;
        if (d == 0x70) {
            next_routine(obj);
            ram_w16(WINVARS + 0x0C, 0x258);
        }
        uint32_t a = 0xFFFF2E00u;
        for (int i = 0; i < 14; i++, a += 0x20)
            ram_w16(a, d);
        for (int i = 0; i < 14; i++, a += 0x20)
            ram_w16(a, (uint16_t)(0x1FF - d));
        dma_queue_add_vram(0xFFFF2E00u, 0x2C000002u, 0x400);
        return;
    }
    uint16_t c = ram_u16(WINVARS + 0x0C);
    ram_w16(WINVARS + 0x0C, (uint16_t)(c - 1));
    if (c == 0 || (ram_u8(RAM_JOYPAD_PRESSED_1) & 0x7F))
        end_scene();
}

/* ---- shared spaceship pieces ---------------------------------------------- */

void SpaceShipInit(uint32_t obj)   /* loc_1543A */
{
    look(obj, 0x02185Au, 0);
    ram_w16(obj + OBJ_FRAME_COUNTER, 0);
    set_timer(0);
    place(obj, 0x130, 0xF0);
    next_routine(obj);
}

static void ship_parts_init(uint32_t obj)   /* loc_154C0 */
{
    look(obj, 0x021886u, 0);
    ram_w16(obj + OBJ_FRAME_COUNTER, 0);
    place(obj, 0x128, 0xC8);
    next_routine(obj);
}

static void drift_down_left(uint32_t obj)   /* loc_15816 */
{
    if ((timer() & 0x3F) == 0x1F)
        move(obj, -1, 1);
    draw(obj);
}

static void drift_left(uint32_t obj)   /* loc_157BC */
{
    if ((timer() & 0x1F) == 0x1F)
        move(obj, -1, 0);
    draw(obj);
}

/* Obj_CrysEndingHorizScroll: something far away, moving with the camera. */
void Obj_CrysEndingHorizScroll(uint32_t obj)
{
    look(obj, 0x021A14u, 0x4000);
    place(obj, (uint16_t)(0x1F8 + ram_u16(RAM_CAMERA_X_POS_COPY)), 0xB0);
    draw(obj);
}

/* ---- Sean's ending ---------------------------------------------------------- */

void Obj_SeanEndingSpaceship1(uint32_t obj)
{
    if (routine(obj) == 0) {
        SpaceShipInit(obj);
        return;
    }
    ram_w16(obj + OBJ_ART_TILE, 0x4000);
    uint16_t d = (uint16_t)((int16_t)count(obj) >> 5);
    place(obj, (uint16_t)((d - 0xC0 + 0x160) & 0x1FF), 0x100);
    draw(obj);
}

void Obj_SeanEndingSpaceship1Parts(uint32_t obj)
{
    if (routine(obj) == 0) {
        ship_parts_init(obj);
        return;
    }
    uint16_t d = (uint16_t)((int16_t)count(obj) >> 5);
    if (d == 0x23)
        auto_scroll_text();
    if (d == 0x90)
        end_scene();
    ram_w16(obj + OBJ_ART_TILE, 0x4000);
    place(obj, (uint16_t)((d - 0xC8 + 0x160) & 0x1FF), 0xF8);
    draw_front(obj);
}

void Obj_SeanEndingSpaceship2(uint32_t obj)
{
    if (routine(obj) == 0) {
        SpaceShipInit(obj);
        ram_w32(obj + OBJ_MAPPINGS, 0x02189Au);
        ram_w16(obj + OBJ_ART_TILE, 0x4000);
        place(obj, 0x138, 0xB0);
        return;
    }
    drift_down_left(obj);
}

/* ---- Aron's ending ------------------------------------------------------- */

/* loc_152C6: the ship climbs slowly; after a while the screen goes dark
 * and the black hole's script is set. */
static void aron_climb(uint32_t obj)
{
    uint16_t c = count(obj);
    if (c == 0x288) {
        ProcessFadeOut();
        next_routine(obj);
        ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)SCRIPT_ARON_END);
    }
    if ((c & 0xF) == 0)
        move(obj, 1, -1);
    draw(obj);
}

void Obj_AronEndingSpaceship(uint32_t obj)
{
    switch (routine(obj)) {
    case 0x00:
        look(obj, 0x02185Au, 0x4000);
        ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        place(obj, 0xC0, 0x148);
        next_routine(obj);
        /* fallthrough */
    case 0x04:
        aron_climb(obj);
        return;
    case 0x08:
        if (count(obj) != 0xC0) {
            draw(obj);
            return;
        }
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 2);
        UpdateSoundQueue(MUSIC_ENDING1);
        ram_w16(obj + OBJ_ROUTINE, 0x0C);
        ProcessFadeIn();
        /* fallthrough */
    default: {
        uint16_t c = count(obj);
        if (c == 0x600)
            auto_scroll_text();
        if ((int16_t)c >= 0x1500)
            end_scene();
        if ((c & 0x1F) == 0)
            camera_copy_add(-1);
        draw(obj);
        return;
    }
    }
}

/* loc_15D90: the rays of the black hole on plane B, stepping inwards; each
 * of eight directions shows while its bit of the counter is set. */
static void black_hole_rays(uint32_t obj)
{
    static const int16_t steps[8] = { 0x82, 0x7E, -0x7E, -0x82, -2, -0x80, 2, 0x80 };
    const uint32_t centre = 0xFFFF3928u;
    uint16_t c = ram_u16(obj + OBJ_FRAME_COUNTER);
    int dist = 15 - ((c >> 2) & 15);
    if (dist == 0) {
        for (int i = 0; i < 8; i++)
            ram_w16(centre + (uint32_t)(int32_t)steps[i], 0x8280);
    } else {
        for (int i = 0; i < 8; i++) {
            if (!(c & (0x20u << i)))
                continue;
            uint32_t a = centre + (uint32_t)(int32_t)(steps[i] * dist);
            ram_w16(a, 0x8281);
            ram_w16(a + (uint32_t)(int32_t)steps[i], 0x8280);
        }
    }
    QueueBackgroundLayoutToVRAM();
}

void Obj_AronEndingSpaceshipParts(uint32_t obj)
{
    switch (routine(obj)) {
    case 0x00:
        look(obj, 0x021886u, 0x4000);
        ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        place(obj, 0xB8, 0x140);
        next_routine(obj);
        /* fallthrough */
    case 0x04:
        aron_climb(obj);   /* drawn here once more, as in the original */
        black_hole_rays(obj);
        /* fallthrough */
    default:
        draw_front(obj);
        return;
    }
}

void Obj_AronEndingBlackHole(uint32_t obj)
{
    if (routine(obj) != 0)
        return;
    look(obj, 0x0219F4u, 0x2000);
    place(obj, 0x126, 0xFE);
    if (ram_u16(RAM_SCRIPT_OFFSET) == (uint16_t)SCRIPT_ARON_END)
        next_routine(obj);
    draw_front(obj);
}

/* ---- the story of New Mota -------------------------------------------------- */

void Obj_NewMotaSpaceship1(uint32_t obj)
{
    if (routine(obj) == 0) {
        SpaceShipInit(obj);
        return;
    }
    set_timer((uint16_t)(timer() + 1));
    if ((timer() & 0x1F) == 0x1F)
        move(obj, -2, 1);
    ram_w32(obj + OBJ_MAPPINGS, 0x02189Au);
    draw(obj);
}

static void mota2_drift(uint32_t obj)   /* loc_154FA */
{
    if ((timer() & 0x3F) == 0x3F)
        move(obj, -1, 1);
    ram_w32(obj + OBJ_MAPPINGS, 0x0218CCu);
    draw(obj);
}

static void mota2_next(uint32_t obj)   /* loc_1552A */
{
    ram_w32(obj + OBJ_MAPPINGS, 0x0218CCu);
    ram_w8(RAM_SPACE_TIMER + 1, 0);
    next_routine(obj);
    draw(obj);
}

/* loc_155C0: two rows of 40 cells, `up` rows above and below `row`. */
static void beam_rows(uint32_t row, uint16_t up, uint16_t tile)
{
    uint32_t top = row - 0x80u * up, bottom = row + 0x80u * (up + 1u);
    for (int i = 0; i < 0x28; i++) {
        ram_w16(top + i * 2u, (uint16_t)(0x6381 + tile));
        ram_w16(bottom + i * 2u, (uint16_t)(0x7381 + tile));
    }
}

/* The ship fires a beam across the screen, which widens, flashes and fades. */
void Obj_NewMotaSpaceship2(uint32_t obj)
{
    uint8_t t = ram_u8(RAM_SPACE_TIMER + 1);
    switch (routine(obj)) {
    case 0x00:
        ship_parts_init(obj);
        return;
    case 0x04:
        if (timer() == 0x100)
            mota2_next(obj);
        else
            mota2_drift(obj);
        return;
    case 0x08: {   /* the beam reaches out to the left */
        uint16_t n = (uint16_t)(t * 2);
        if (n >= 0x40) {
            next_routine(obj);
            ram_w8(RAM_SPACE_TIMER + 1, 0);
            UpdateSFX(SFX_DESTRUCTION);
            return;
        }
        n &= 0xFE;
        uint32_t a = 0xFFFF24B8u - n;
        for (uint16_t i = 0; i <= n; i++)
            ram_w16(a + i * 2u, 0x6382);
        mota2_drift(obj);
        QueueMapLayoutsToVRAM();
        return;
    }
    case 0x0C:   /* it widens */
        if (t == 0x1F) {
            next_routine(obj);
            SpaceDrawStars();
            return;
        }
        beam_rows(0xFFFF2480u, (uint16_t)(t >> 3), (uint16_t)(t & 7));
        mota2_drift(obj);
        QueueMapLayoutsToVRAM();
        return;
    case 0x10: {   /* and fades */
        if (t == 0xFF) {
            mota2_next(obj);
            return;
        }
        uint16_t up = (uint16_t)((3 - (t >> 6)) & 0xF);
        uint16_t tile = (uint16_t)(7 - ((t >> 3) & 7));
        if (tile == 0)
            tile = 0xFFFF;
        beam_rows(0xFFFF2480u, up, tile);
        QueueMapLayoutsToVRAM();
        mota2_drift(obj);
        return;
    }
    default:
        ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)(0x030A3Eu - ADDR_GameScript));
        auto_scroll_text();
        RunScriptKeepingCamera();
        end_scene();
        ram_bclr(RAM_SCRIPT_FLAGS, 7);
        draw(obj);
        return;
    }
}

static void mota3_drift(uint32_t obj)   /* loc_156C2 */
{
    if ((timer() & 0xF) == 0xE)
        move(obj, -1, 0);
}

void Obj_NewMotaSpaceship3(uint32_t obj)
{
    switch (routine(obj)) {
    case 0x00:
        SpaceShipInit(obj);
        return;
    case 0x04:
        next_routine(obj);
        place(obj, 0xC0, 0x108);
        break;
    default:
        mota3_drift(obj);
        break;
    }
    if ((int16_t)timer() < 0x200)
        draw(obj);
}

void Obj_NewMotaSpaceship3Parts(uint32_t obj)
{
    switch (routine(obj)) {
    case 0x00:
        ship_parts_init(obj);
        return;
    case 0x04:
        next_routine(obj);
        place(obj, 0xB8, 0x100);
        break;
    default:
        mota3_drift(obj);
        if ((int16_t)timer() >= 0x200)
            return;
        break;
    }
    draw_front(obj);
}

void Obj_NewMotaSpaceship4(uint32_t obj)
{
    if (routine(obj) == 0) {
        look(obj, 0x0218CCu, 0);
        place(obj, 0xF0, 0xC0);
        next_routine(obj);
        return;
    }
    if ((int16_t)timer() >= 0x2E0)
        return;
    if ((timer() & 0x1F) == 0x1F)
        move(obj, -1, 1);
    draw(obj);
}

void Obj_NewMotaSpaceship5(uint32_t obj)
{
    if (routine(obj) == 0) {
        look(obj, 0x0218D4u, 0);
        place(obj, 0x110, 0xB8);
        next_routine(obj);
        return;
    }
    drift_left(obj);
}

void Obj_NewMotaSpaceship6(uint32_t obj)
{
    if (routine(obj) == 0) {
        look(obj, 0x0218D4u, 0);
        place(obj, 0x130, 0xB8);
        next_routine(obj);
        return;
    }
    drift_down_left(obj);
}

/* ---- Aron's start: the attack on the ship ----------------------------------- */

void Obj_AronStartSpaceship1(uint32_t obj)
{
    if (routine(obj) == 0) {
        look(obj, 0x0218DCu, 0x4000);
        place(obj, 0xE0, 0xF8);
        next_routine(obj);
        return;
    }
    if (timer() == 0) {
        draw(obj);
        return;
    }
    set_timer((uint16_t)(timer() + 1));
    drift_down_left(obj);
}

void Obj_AronStartSpaceship2(uint32_t obj)
{
    switch (routine(obj)) {
    case 0x00:
        SpaceShipInit(obj);
        return;
    case 0x04:
        run_script((uint16_t)(0x02A61Cu - ADDR_GameScript));
        look(obj, 0x021950u, 0x4000);
        place(obj, 0x170, 0xE8);
        next_routine(obj);
        return;
    case 0x08: {
        uint16_t c = (uint16_t)(count(obj) & 0x1F);
        ram_w16(obj + OBJ_FRAME_COUNTER, c);
        if (c == 0)
            move(obj, -1, 0);
        if (ram_u16(obj + OBJ_X_POS) == 0x160) {
            next_routine(obj);
            run_script((uint16_t)(0x02A642u - ADDR_GameScript));
        }
        draw(obj);
        return;
    }
    case 0x0C: {   /* hit: it blinks, then blows up in a white flash */
        uint16_t c = count(obj);
        if ((int16_t)c < 0x140) {
            draw(obj);
            return;
        }
        if (c == 0x160) {
            next_routine(obj);
            UpdateSFX(SFX_DESTRUCTION);
            set_timer(1);
            FadeToWhite();
            return;
        }
        if (c & 3)
            draw(obj);
        return;
    }
    case 0x10:
        FadeFromWhite();
        next_routine(obj);
        return;
    default:
        return;
    }
}

/* Sean's shuttle (hidden in the second of his two scenes). */
void Obj_SeanStartShuttle(uint32_t obj)
{
    if (routine(obj) == 0) {
        if (space_scene() != 0x0E)
            SpaceShipInit(obj);
        ram_w32(obj + OBJ_MAPPINGS, 0x02143Cu);
        ram_w16(obj + OBJ_ART_TILE, 0x6000);
        place(obj, 0x128, 0xC0);
        return;
    }
    set_timer((uint16_t)(timer() + 1));
    drift_left(obj);
}

/* Obj_AronStartBeam: the attackers' lasers and the explosions they cause.
 * The low two bits of the routine count the shots of a volley. */
#define BEAM_FRAMES      0x015A8Au
#define EXPLOSION_FRAMES 0x015AA2u

/* loc_15A3A: one shot; returns the beam's x offset, or -1 between shots. */
static int beam_shot(uint32_t obj)
{
    uint16_t f = (count(obj) >> 1) & 7;
    if (f < 4) {
        ram_w16(obj + OBJ_Y_POS, 0xE9);
        ram_w16(obj + OBJ_ART_TILE, 0x4000);
        ram_w32(obj + OBJ_MAPPINGS, bus_read32(BEAM_FRAMES + f * 4u));
        return f * 2;
    }
    if (f == 7) {
        ram_w16(obj + OBJ_ROUTINE, (uint16_t)(routine(obj) + 1));
        UpdateSFX(SFX_LASER);
    }
    return -1;   /* the original uses a stale register here; keep x */
}

/* loc_15AD8: one explosion; returns its frame, 7 once it is over. */
static uint16_t explosion(uint32_t obj)
{
    uint16_t f = (count(obj) >> 3) & 7;
    if (f == 7) {
        ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        next_routine(obj);
        UpdateSFX(SFX_EXPLOSION);
        return f;
    }
    ram_w32(obj + OBJ_MAPPINGS, bus_read32(EXPLOSION_FRAMES + f * 4u));
    return f;
}

static void beam_at(uint32_t obj, int sign, uint16_t base)
{
    int d = beam_shot(obj);
    if (d >= 0)
        ram_w16(obj + OBJ_X_POS, (uint16_t)(base + sign * d));
    draw(obj);
}

static void explosion_at(uint32_t obj, uint16_t x, bool hide_at_end)
{
    uint16_t f = explosion(obj);
    ram_w16(obj + OBJ_X_POS, x);
    if (hide_at_end && f == 7)
        return;
    draw(obj);
}

void Obj_AronStartBeam(uint32_t obj)
{
    switch (routine(obj) & 0xFFFC) {
    case 0x00:
        SpaceShipInit(obj);
        return;
    case 0x04: {   /* a pause before the attack */
        uint16_t c = count(obj);
        if (space_scene() == 0x0E) {
            if (c == 0x180)
                next_routine(obj);
            return;
        }
        c &= 0xFF;
        ram_w16(obj + OBJ_FRAME_COUNTER, c);
        if (c == 0)
            next_routine(obj);
        return;
    }
    case 0x08:
    case 0x0C:
    case 0x24:   /* volleys to the right */
        beam_at(obj, 1, 0x110);
        return;
    case 0x10:
        explosion_at(obj, 0x148, false);
        return;
    case 0x14:
        if (space_scene() == 0x0A) {
            if (count(obj) == 0x120) {
                ram_w16(obj + OBJ_ROUTINE, (uint16_t)(routine(obj) + 8));
                ram_w16(obj + OBJ_FRAME_COUNTER, 0);
            }
            return;
        }
        /* fallthrough */
    case 0x28:
        explosion_at(obj, 0x158, false);
        return;
    case 0x18:
    case 0x2C:
        explosion_at(obj, 0x160, true);
        return;
    case 0x1C:
        if (space_scene() == 0x0A) {   /* a volley to the left */
            beam_at(obj, -1, 0x128);
            return;
        }
        ram_w16(obj + OBJ_ROUTINE, (uint16_t)(routine(obj) + 0x14));
        ram_w16(obj + OBJ_FRAME_COUNTER, bus_read16(0));   /* the start of the ROM: $FFFF */
        if (space_scene() == 0x0E)
            ram_w16(obj + OBJ_ROUTINE, (uint16_t)(routine(obj) - 8));
        return;
    case 0x20:
        explosion_at(obj, 0x120, false);
        return;
    default:
        if (count(obj) == 0xC0)
            end_scene();
        return;
    }
}

/* ---- Crys's and Adan's endings ---------------------------------------------- */

void Obj_CrysEndingSun(uint32_t obj)
{
    switch (routine(obj)) {
    case 0x00:
        ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        next_routine(obj);
        /* fallthrough */
    case 0x04: {   /* the sun rises into view */
        uint16_t c = count(obj);
        ram_w16(obj + OBJ_SPRITE_TYPE, 0x14);
        ram_w16(obj + OBJ_ART_TILE, 0);
        int16_t d = (int16_t)c >> 4;
        ram_w16(RAM_CAMERA_X_POS_COPY, (uint16_t)(d >> 1));
        if (d == 0x50)
            next_routine(obj);
        place(obj, (uint16_t)((d + 0xD4) & 0x1FF), 0xFE);
        break;
    }
    case 0x08:
        if (count(obj) == 0x600) {
            ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)(0x0304DAu - ADDR_GameScript));
            next_routine(obj);
            ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        }
        break;
    default: {
        uint16_t c = count(obj);
        if (c == 0x200) {
            UpdateSoundQueue(MUSIC_ENDING1);
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 2);
        }
        if (c == 0x460)
            auto_scroll_text();
        if ((c & 0x1F) == 0) {
            move(obj, -2, 0);
            camera_copy_add(-1);
        }
        if (ram_u16(RAM_CAMERA_X_POS_COPY) == 0xFF80)
            end_scene();
        break;
    }
    }
    ram_w32(obj + OBJ_MAPPINGS, (ram_u16(obj + OBJ_FRAME_COUNTER) & 4) ? 0x021B3Cu : 0x021B56u);
    draw(obj);
}

void Obj_AdanEndingBlackHole(uint32_t obj)
{
    if (routine(obj) == 0) {
        ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        next_routine(obj);
    }
    uint16_t c = count(obj);
    look(obj, 0x0219F4u, 0x6000);
    int16_t d = (int16_t)c >> 5;
    ram_w16(RAM_CAMERA_X_POS_COPY, (uint16_t)d);
    if (d == 0x24)
        auto_scroll_text();
    if (d == 0x90)
        end_scene();
    place(obj, (uint16_t)((d + 0x124) & 0x1FF), 0xFE);
    draw(obj);
    black_hole_rays(obj);
}
