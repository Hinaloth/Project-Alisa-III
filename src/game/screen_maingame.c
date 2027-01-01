/*
 * screen_maingame.c - the field (disasm: Screen_MainGame, loc_193E,
 * loc_195A).
 *
 * Routine 0 fades the map in; routine 4 runs every frame and starts
 * whatever a map object or event asked for through status flags: the
 * menu, a script, dialogue, a shop, a battle, a map change...
 */
#include "game.h"
#include "tweaks.h"
#include "rando.h"
#include "rom_addresses.h"

/* loc_1A22: reload the field at scene_id_saved / scene_x,y_pos. The next
 * frame, routine 0 fades the new map in. */
static void change_map(void)
{
    ram_w16(RAM_SCENE_ID, ram_u16(RAM_SCENE_ID_SAVED));
    ram_w16(RAM_GAME_SCREEN_ROUTINE, 0);
    uint32_t settings = ADDR_Scene_SettingsOffs + ram_u16(RAM_SCENE_ID);
    settings += bus_read16(settings);
    uint8_t music = bus_read8(settings + 6);
    if (music && music != ram_u8(RAM_SOUND_QUEUE) && !ram_btst(0xFFFFD009u, 2))
        FadeOutMusic();
    Tweaks_SetFieldFading(true);
    FadeOutField();
    Tweaks_SetFieldFading(false);
    VDPDisableDisplay();
    VDPDisableVInterrupt();
    ClearMapLayouts();
    ProcessSceneData();
    LoadMapSettings();
    VDPEnableVInterrupt();
    InitMapObjects();
    EmptySecondaryObjTable();
    LoadSceneObjects();
    ProcessGameEvents();
    if (ram_btst(0xFFFFD009u, 3)) {
        ram_bclr(0xFFFFD009u, 3);
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_NO_PRIMARY_OBJS);
        ram_w16(RAM_MAP_CONTROLS + OBJ_X_POS, ram_u16(RAM_SCENE_X_POS));
        ram_w16(RAM_OBJ_GAME_EVENT + OBJ_X_POS, ram_u16(RAM_SCENE_X_POS));
        ram_w16(RAM_MAP_CONTROLS + OBJ_Y_POS, ram_u16(RAM_SCENE_Y_POS));
        ram_w16(RAM_OBJ_GAME_EVENT + OBJ_Y_POS, ram_u16(RAM_SCENE_Y_POS));
    }
}

static void field_requests_run(void);

/* While a sub-screen (menu, shop, battle...) runs, the field isn't idle:
 * the F1 menu's Save and Shops wait for it. */
static void field_requests(void)
{
    Tweaks_SetFieldBusy(true);
    field_requests_run();
    Tweaks_SetFieldBusy(false);
}

static void field_requests_run(void)   /* loc_195A */
{

    if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_2, 5)) {   /* back to the generation's start */
        ram_bclr(RAM_GLOBAL_STATUS_FLAGS_2, 5);
        LoadGenerationStart();
        change_map();
        return;
    }
    if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_2, 3)) {
        ram_bclr(RAM_GLOBAL_STATUS_FLAGS_2, 3);
        MainGame_Menu();
    }
    if (ram_btst(0xFFFFD008u, 3)) {
        ram_bclr(0xFFFFD008u, 3);
        MainGame_GameScript();
    }
    if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_2, 4)) {   /* map exit */
        ram_bclr(RAM_GLOBAL_STATUS_FLAGS_2, 4);
        change_map();
        return;
    }
    if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_2, 2)) {   /* talk / search */
        ram_bclr(RAM_GLOBAL_STATUS_FLAGS_2, 2);
        Tweaks_SetFieldScript(true);   /* the port's zoom stays on */
        MainGame_GameScript();
        Tweaks_SetFieldScript(false);
    }
    if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, 1)) {   /* portrait conversation */
        ram_bclr(RAM_GLOBAL_STATUS_FLAGS_3, 1);
        Tweaks_SetStoryScreen(true);   /* events the port can hurry */
        MainGame_Dialogue();
        Tweaks_SetStoryScreen(false);
    }
    if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, 4)) {   /* shop */
        ram_bclr(RAM_GLOBAL_STATUS_FLAGS_3, 4);
        MainGame_Store();
    }
    if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_2, 1)) {   /* random battle */
        ram_bclr(RAM_GLOBAL_STATUS_FLAGS_2, 1);
        MainGame_Battle();
        return;
    }
    if (ram_btst(RAM_GLOBAL_STATUS_FLAGS, 0)) {   /* space screen */
        ram_bclr(RAM_GLOBAL_STATUS_FLAGS, 0);
        Tweaks_SetStoryScreen(true);   /* events the port can hurry */
        MainGame_SpaceScreen();
        Tweaks_SetStoryScreen(false);
        return;
    }
    if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_4, 3)) {   /* choosing a bride */
        ram_bclr(RAM_GLOBAL_STATUS_FLAGS_4, 3);
        MainGame_MarriageOptions();
        return;
    }
    if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_4, 1)) {   /* Wren transforms */
        ram_bclr(RAM_GLOBAL_STATUS_FLAGS_4, 1);
        Tweaks_SetStoryScreen(true);   /* events the port can hurry */
        MainGame_WrenTransform();
        Tweaks_SetStoryScreen(false);
        return;
    }
    if (ram_btst(0xFFFFD009u, 6)) {   /* the Dark Force is beaten */
        ram_bclr(0xFFFFD009u, 6);
        Tweaks_SetStoryScreen(true);   /* events the port can hurry */
        MainGame_Ending();
        Tweaks_SetStoryScreen(false);
        return;
    }
    if (ram_btst(0xFFFFD009u, 1)) {   /* the monitor */
        ram_bclr(0xFFFFD009u, 1);
        Tweaks_SetStoryScreen(true);   /* events the port can hurry */
        MainGame_Monitor();
        Tweaks_SetStoryScreen(false);
        return;
    }
    /* A request raised during this frame's handlers (a script asking for
     * a map change, say) stays set: the next frame takes it, as loc_195A
     * does. */
}

void Screen_MainGame(void)
{
    switch (ram_u16(RAM_GAME_SCREEN_ROUTINE)) {
    case 0x00:   /* loc_193E */
        VDPEnableDisplay();
        if (ram_u8(RAM_SOUND_QUEUE_SAVED_2))
            UpdateSoundQueue(ram_u8(RAM_SOUND_QUEUE_SAVED_2));
        FadeInField();
        ram_w16(RAM_GAME_SCREEN_ROUTINE, 4);
        break;
    case 0x04:
        Tweaks_AutoSave();   /* the port */
        if (Rando_RunRequest())
            break;
        field_requests();
        break;
    default:
        break;
    }
}
