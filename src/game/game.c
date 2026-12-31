/*
 * game.c - power-on, the main loop and the screen dispatcher.
 * Disasm: EntryPoint / GameInit / GameProgram, MainGameLoop,
 * ProcessGameScreens, Screen_Sega.
 *
 * The hardware start-up the original does first (TMSS, Z80 and PSG reset,
 * ROM checksum) has no equivalent here: the host has already validated the
 * ROM and the runtime starts the VDP in its power-on state.
 */
#include "game.h"
#include "vdp.h"
#include "tweaks.h"

#include <setjmp.h>

static void Screen_Sega(void)
{
    VDPClearAll();
    ProcessSegaTiles();
    ram_w16(RAM_GAME_SCREEN_INDEX, SCREEN_TITLE);
    ram_w16(RAM_GAME_SCREEN_ROUTINE, 0);
    CopyMainPaletteTable(RAM_PALETTE_TABLE_BUFFER, 0, 0x40);
    ProcessFadeOut();
    VDPDisableVInterrupt();
    VDPDisableDisplay();
    MainGameVDPSetup();
    VDPClearAll();
    VDPEnableVInterrupt();
}

void ProcessGameScreens(void)
{
    switch (ram_u16(RAM_GAME_SCREEN_INDEX)) {
    case SCREEN_SEGA:     Screen_Sega(); break;
    case SCREEN_TITLE:    Screen_Title(); break;
    case SCREEN_INTRO:    Screen_Intro(); break;
    case SCREEN_GAMESEL:  Screen_GameSel(); break;
    case SCREEN_MAINGAME: Screen_MainGame(); break;
    default:              break;                        /* Screen_Null */
    }
}

/* GameInit can be reached from deep inside the game (after a game over),
 * so it unwinds back here. */
static jmp_buf s_game_init;

void GameRestart(void)
{
    longjmp(s_game_init, 1);
}

void game_entry(void)
{
    setjmp(s_game_init);

    /* GameInit: interrupts off, clear work RAM */
    g_interrupts_enabled = false;
    bus_reset();

    /* GameProgram */
    MainGameVDPSetup();
    VDPDisableDisplay();
    SetupSoundDriver();
    ClearCRAM();
    InitJoypads();
    VDPClearAll();
    ram_w8(RAM_EVENT_FLAGS, 0);
    VDPEnableDisplay();
    VDPEnableVInterrupt();

    int load = Tweaks_TakeLoad();   /* the port: a load asked for in the F1 menu */
    if (load >= 0)
        LoadSavedGame(load);
    else if (Tweaks_TakeTitle())   /* the port: Return to title, past the logo */
        ram_w16(RAM_GAME_SCREEN_INDEX, SCREEN_TITLE);

    for (;;) {   /* MainGameLoop */
        WaitVBlankAndGamePause();
        ProcessGameEvents();
        ProcessGameScreens();
        Tweaks_FastWalk();   /* the port's fast walk: the party only */
        RunPrimaryObjs();
        RunSecondaryObjs();
        BuildSprites();
    }
}
