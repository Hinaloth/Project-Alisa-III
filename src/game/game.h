/*
 * game.h - interface between the host (src/main.c) and the ported game, plus
 * the shared helpers used across src/game/.
 *
 * Function names follow the disassembly labels where it has one, so the
 * original can be found with a search; the label is also given in a comment
 * for routines the disasm still calls loc_XXXX.
 */
#ifndef PS3_GAME_H
#define PS3_GAME_H

#include <stdbool.h>
#include <stdint.h>

#include "bus.h"
#include "ram_map.h"

/* ---- host interface ------------------------------------------------- */

/* Runs the game program (GameProgram + MainGameLoop). Never returns on its
 * own; runs inside the coroutine. */
void game_entry(void);

/* Called by the host once per frame after the game yields. Runs the VBlank
 * interrupt handler if the game has V-interrupts enabled. */
void game_vblank_interrupt(void);

/* ---- interrupts ----------------------------------------------------- */

/* The 68000 status register's interrupt mask, reduced to on/off:
 * `move #$2000,sr` = enabled, `move #$2700,sr` = disabled. */
extern bool g_interrupts_enabled;

/* WaitVBlankAndGamePause: waits for the next VBlank, handles Start to pause
 * when allowed, and advances the RNG. */
void WaitVBlankAndGamePause(void);

/* Waits for VBlank without the pause handling (inline loops in the disasm:
 * `btst #7,(global_status_flags).w / beq.s -`). */
void wait_vblank_raw(void);

uint32_t UpdateRNGSeed(void);

/* ---- VDP helpers (vdp_util.c) ---------------------------------------- */
void VDPEnableVInterrupt(void);
void VDPDisableVInterrupt(void);
void VDPEnableDisplay(void);
void VDPDisableDisplay(void);
void MainGameVDPSetup(void);
void VDPClearAll(void);
void ClearCRAM(void);
void ClearVSRAM(void);
void ClearHScroll(void);
void ClearSprites(void);
void ClearPlaneA(void);
void ClearPlaneB(void);
void ClearWindowPlane(void);
void UpdateCRAM(void);
/* The port: colours for guests' faces in the menu (palette.c). */
void GuestColours_Clear(void);
void GuestColours_Set(int line, uint32_t src, int first_tile);   /* 16 colours in the ROM */
void GuestColours_Fade(bool in);
void GuestColours_Upload(void);
/* For a scene where the party slot holds another: copies a frame (the $180
 * bytes at `art` of a slot's walking sprites) of the generation's own to
 * VRAM and returns how many tiles after the slot's it is; 0: not done. */
uint16_t LoadNativeWalker(uint32_t art, uint16_t slot_tile);

/* Writes `bytes` bytes from the 68000 bus at `src` to VRAM (LoadDataInVRAMWithOffset). */
void LoadDataInVRAMWithOffset(uint32_t src, uint16_t vram_addr, int bytes);
/* Same for VSRAM (LoadVSRAMData). */
void LoadVSRAMData(uint32_t src, uint16_t vsram_addr, int bytes);
/* DMA VRAM fill of `bytes` bytes with `value` (ProcessVRAMFill). */
void ProcessVRAMFill(uint16_t vram_addr, int bytes, uint8_t value);

/* Converts a VDP command long word ($40000080 style) to its VRAM address. */
uint16_t vdp_cmd_to_addr(uint32_t cmd);

/* VBlank DMA queue at $FFFFDA00 (loc_7184 / loc_71A6). */
void dma_queue_add_vram(uint32_t src, uint32_t vdp_cmd, uint16_t bytes);
/* Copies to VRAM at once instead of at the next VBlank (the port's map
 * zoom, for people beyond the normal view: the game's queue only has
 * room for what the normal screen needs). */
void dma_now_vram(uint32_t src, uint32_t vdp_cmd, uint16_t bytes);
/* Any queued routine: $70FE VRAM, $70C6 VSRAM, $71DE VRAM fill (zero). */
void dma_queue_add(uint32_t src, uint32_t routine, uint32_t vdp_cmd, uint32_t bytes);
void dma_queue_process(void);

/* ---- palettes (palette.c) -------------------------------------------- */
void CopyMainPaletteTable(uint32_t src, int byte_offset, int count);
void CopyTargetPaletteTable(uint32_t src, int byte_offset, int count);   /* loc_8290 */
void MoveToMainPaletteTable(void);
void ProcessFadeOut(void);
void ProcessFadeIn(void);         /* loc_820C */

/* ---- objects / sprites (objects.c) ------------------------------------ */
void RunPrimaryObjs(void);
void RunSecondaryObjs(void);
void RunTertiaryObjs(void);
void BuildSprites(void);
void EmptySecondaryObjTable(void);
void EmptyTertiaryObjTable(void);
uint32_t FindFreeSlotInTertObjTable(void);   /* 0 if full */
bool Obj_LoadSprite(uint32_t obj);
void Obj_LoadSpriteInFront(uint32_t obj);   /* loc_5056 */
bool Obj_LoadSpriteBehind(uint32_t obj);    /* loc_5068 */
bool Obj_LoadSpriteFront(uint32_t obj);     /* loc_504A */
bool Obj_LoadSpriteLow(uint32_t obj);       /* loc_5074 */
uint32_t FindFreeSlotInSecObjTable(void);   /* obj_scene.c */
void Obj_SetCollisionData(uint32_t obj);    /* obj_npc.c */
void Obj_ClearCollisionData(uint32_t obj);  /* Obj_SetCollisionData2 */
bool Obj_CheckTalkedTo(uint32_t obj);
bool Obj_CheckSpot(uint32_t obj);           /* obj_map.c */
bool Obj_IsFacedByPlayer(uint32_t obj);
void MainGame_Dialogue(void);              /* dialogue.c */
#define PORTRAIT_LEFT_AT     0xFFFF2310u   /* map_layout_fg, inside the frames */
#define PORTRAIT_RIGHT_AT    0xFFFF2330u
#define PORTRAIT_LEFT_FRAME  0xFFFF228Eu
#define PORTRAIT_RIGHT_FRAME 0xFFFF22AEu
void DrawPortrait(uint8_t face, uint32_t at);  /* loc_17D84 */
void DrawPortraitFrame(uint32_t at);           /* loc_14CAE */
void DrawPortraits(void);                      /* loc_14C40 */
void MainGame_MarriageOptions(void);           /* marriage.c */
void MainGame_Menu(void);                  /* menu.c */
void MainGame_Store(void);                 /* store.c */
uint8_t LoadedSceneSettings(uint8_t fallback);   /* map.c */
void Obj_TreasureChest(uint32_t obj);       /* obj_chest.c */
void MainGame_GameScript(void);             /* dialogue.c */
void ScrollMap(uint32_t obj);
void Vehicle_Steer(uint32_t obj);   /* loc_1905A, obj_map.c */
void MainGame_WrenTransform(void);  /* wren.c */
void Shuttle_CheckRequest(uint32_t ev);   /* shuttle.c, loc_19516 */
void MainGame_SpaceScreen(void);   /* space.c */
void Screen_Intro(void);           /* screen_intro.c */
void MainGame_Monitor(void);       /* monitor.c */
void MainGame_Ending(void);        /* events_gen3.c */
void BattleEnemyJoin(uint32_t e, bool count);   /* battle_objs.c */
void SpaceDrawStars(void);         /* loc_160C4, space.c */
void SpaceShipInit(uint32_t obj);  /* loc_1543A, space.c */
void DrawPictureRects(uint32_t list); /* loc_1884, screen_gamesel.c */
void ClearTextRows(int last);      /* loc_151E, screen_title.c */
void FadeToWhite(void);            /* ProcessFadeIn in the disasm, battle.c */
void FadeFromWhite(void);          /* loc_81BE, battle.c */
void RunScriptKeepingCamera(void); /* loc_18C1A, gameover.c */
int  FindInventoryRoom(void);       /* obj_chest.c */
#define SCRIPT_NONE 0xFFFFu   /* as the script offset: nothing to say (the port) */
bool TakeFoundItem(uint16_t found);      /* as a chest's contents */
void AddItemTo(int member, uint16_t item);                /* obj_map.c, loc_740A */
void Obj_SpritePosOnScreenTest(uint32_t obj);   /* obj_map.c */
/* Within the margins of the normal 320x224 view (the port's map zoom
 * draws people beyond it). */
bool Obj_InNormalView(uint32_t obj);

/* ---- events (events.c) ----------------------------------------------- */
void ProcessGameEvents(void);

/* ---- screens --------------------------------------------------------- */
void ProcessGameScreens(void);
void ProcessSegaTiles(void);       /* screen_sega.c */
void Screen_Title(void);           /* screen_title.c */

/* ---- font recolouring (font.c) ---------------------------------------- */
void UploadCameraScroll(void);    /* loc_6EA0, vblank.c */
void FontFlatten(void);            /* loc_72FE */
void FontAddShadow(void);          /* loc_733E */

/* ---- save RAM (save.c) ------------------------------------------------- */
/* Files 0-6 (the game has two; the port adds five), each with a backup. */
#define SAVE_FILES 7
#define SAVE_AUTO  7   /* the auto-save, after them (QoL) */
/* Where a file's slot starts on the bus; its saved bytes are at +$28 (the
 * leader's name, 8 bytes), +$7A (level), +$F00 (the window variables, so
 * +$F30 the scene to go back to), each byte 2 bus addresses apart. */
uint32_t SaveFileAddress(int file);
bool SaveSlotHeaderValid(int file);       /* loc_14984 */
bool SaveSlotChecksumValid(int file);     /* loc_149B6 */
void SaveSlotRestoreBackup(int file);     /* loc_149F2 */
void SaveSlotInvalidate(int file);        /* erased */
void SaveSlotSetAside(int file);          /* neither it nor its backup can be read */
/* loc_149E6: copies count+1 bytes from SRAM (odd bytes) to RAM. */
void SaveReadBytes(uint32_t sram, uint32_t ram, int count);
/* loc_148FA: restores the game from a file; 0, or 4/8 if invalid. */
int  SaveSlotLoad(int file);
void SaveSlotSave(int file);             /* loc_1488C */
/* What a saved game holds, to and from an image in memory (the Randomizer's
 * eras), and the end of a load: the party stands where it was. */
#define SAVE_IMAGE 0x800
void SaveCapture(uint8_t *image);
void SaveRestore(const uint8_t *image);
void SaveLoadedParty(void);
void EnterRestoredGame(void);           /* screen_gamesel.c */
void StartGeneration(uint16_t gen);     /* marriage.c */
void InitPerson(int gen, int who, int slot);          /* party.c */
bool LevelUpMember(unsigned who);                     /* battle.c */
uint8_t PersonClass(int gen, int who);                /* the bit items name who can use them by */
void LoadCharacterArt(int gen, int from, int to);   /* scene.c */
void LoadCharacterFace(int gen, int from, int to);
/* The same face as a 64x64 picture of colour numbers, and its 16 colours as
 * the Mega Drive has them. Touches nothing of the game's. */
bool CharacterPortrait(int gen, int slot, uint8_t pixels[64 * 64], uint16_t colours[16]);
void ConvertLegendWeapons(void);        /* events_gen3.c */
/* The port's file list window (screen_gamesel.c), for the game select and
 * inns: its attributes, and the window built in `buffer` (1216 bytes). */
#define FILE_LIST_BYTES (38 * 2 * (SAVE_FILES * 2 + 2))
void FileListAttributes(void);
void FileListBuild(uint32_t buffer);

/* ---- field map (map.c, party.c, screen_maingame.c) ---------------------- */
void LoadGenerationStart(void);    /* loc_74DA */
void LoadMapSettings(void);        /* loc_74FE (+ loc_75C0) */
void DrawFullMap(void);            /* loc_75C0 */
void DrawMapRowTop(void);          /* loc_7644 */
void DrawMapRowBottom(void);       /* loc_76A6 */
void DrawMapColumnLeft(void);      /* loc_7720 */
void DrawMapColumnRight(void);     /* loc_7782 */
void FadeOutField(void);           /* loc_806C */
void FadeInField(void);            /* loc_817C */
void InitCharStats(void);
void InitParty(void);              /* loc_2DAE */
void InitMapObjects(void);         /* loc_2DE0 */
void Screen_MainGame(void);

/* ---- menus ------------------------------------------------------------ */
void EnterGameSelect(void);        /* screen_gamesel.c */
void LoadSavedGame(int slot);      /* the port's load from the F1 menu */
void Screen_GameSel(void);

/* ---- scenes (scene.c) ------------------------------------------------- */
void UpdateSceneID(void);
void ProcessSceneData(void);
void LoadSceneObjects(void);
void LoadSceneObjectsTo(uint32_t table);       /* loc_BABA */

/* ---- plane maps and text (maps.c, text.c) ------------------------------ */
void ClearMapLayouts(void);        /* loc_FBDE */
void QueueMapLayoutsToVRAM(void);  /* loc_FC30 */
void QueueBackgroundLayoutToVRAM(void); /* loc_FC32 */
void DrawPlaneMaps(uint32_t list); /* loc_16014 */
/* loc_F7F0: draws a $FC-terminated string at cell (x, y) of plane A, with
 * attribute bits `attr` (palette/priority); returns the address after it. */
uint32_t DrawText(uint32_t str, int x, int y, uint16_t attr);

/* ---- decompression (nemesis.c) ---------------------------------------- */
/* Decodes Nemesis data at bus address `src` into `out`; returns the number
 * of bytes produced (output beyond `capacity` is dropped). */
uint32_t nemesis_decode(uint32_t src, uint8_t *out, uint32_t capacity);
/* The scene loader's variant of the format (loc_D864 / loc_D878). */
uint32_t scene_nemesis_decode(uint32_t src, uint8_t *out, uint32_t capacity);
void NemesisToVRAM(uint32_t src, uint16_t vram_addr);
void PlaneMapDecompress(uint32_t src, uint32_t dest, uint16_t base);
void MainGame_Battle(void);
void MainGame_GameOver(void);           /* gameover.c */
void GameRestart(void);                 /* game.c: back to GameInit */
void Battle_DoScroll(void);
void BattleTechEffect(uint32_t actor, uint32_t target, uint16_t tech, uint16_t enemy_power);   /* battle_tech.c */
void BattleItemEffect(uint32_t actor, uint32_t target, uint16_t slot);
/* Decompresses Nemesis data at ROM/bus address `src` into work RAM at
 * `dest`. Returns the number of bytes written. */
uint32_t NemDecom(uint32_t src, uint32_t dest);

/* ---- sound (sound.c, silent for now) ---------------------------------- */
void SetupSoundDriver(void);
void UpdateSoundQueue(uint8_t id);
void UpdateSFX(uint8_t id);
void UpdateSFX2(uint8_t id);           /* loc_14836 */
void ResumeOrStopMusic(uint8_t command);
void FadeOutMusic(void);          /* loc_147E0 */
void PlayMusicNow(uint8_t id);    /* loc_147EE */
void PlaySelectionSound(void);    /* GetSelectionSound */

/* ---- input ----------------------------------------------------------- */
void InitJoypads(void);
void ReadJoypads(void);

/* ---- code pointers (routines.c) -------------------------------------- */

typedef void (*GameRoutine)(uint32_t obj);   /* obj = RAM address of the object */

/* Runs the C port of the routine whose original ROM address is `addr`.
 * Unported routines are reported once and skipped. */
void call_routine(uint32_t addr, uint32_t obj);

/* Reports a routine that has not been ported yet (once per address). */
void report_unported(const char *what, uint32_t addr);

#endif
