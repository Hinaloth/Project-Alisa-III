/*
 * rom_addresses.h - ROM addresses (USA/Europe release) the port relies on
 * that the generated rom_symbols.h cannot provide: code entry points that
 * the game stores as pointers, and tables found by reading the operands of
 * the code that uses them.
 *
 * Each entry says how it was established. Addresses only; no game data.
 */
#ifndef PS3_ROM_ADDRESSES_H
#define PS3_ROM_ADDRESSES_H

#include "rom_symbols.h"

/* Operand of `lea (GenStartingEventPtrs).l,a0` in InitGameEvents ($7D6). */
#define ADDR_GenStartingEventPtrs   0x000B1Au

/* First entry of GenStartingEventPtrs. */
#define ADDR_Event_RhysStart        0x000818u
/* Operand of `move.l #Event_RhysMaiaWedding,4(a5)` in Event_RhysStart. */
#define ADDR_Event_RhysMaiaWedding  0x000836u

/* Operand of `lea (Scene_GraphicsOffset).l,a4` in ProcessSceneData ($78EA). */
#define ADDR_Scene_GraphicsOffset   0x021B70u
/* Operand of `lea (Scene_UpdateSceneOffs).l,a0` in UpdateSceneID ($8016). */
#define ADDR_Scene_UpdateSceneOffs  0x03EF86u
/* Operand of `lea (Scene_ObjectOffs).l,a0` in loc_BABA. */
#define ADDR_Scene_ObjectOffs       0x01B87Au

/* Title screen data (loc_ labels are named after their address). */
#define ADDR_TitlePlaneMapList      0x00064Eu   /* loc_64E */
#define ADDR_Art_GenerationsOfDoom  0x000530u   /* pixel reveal order */
#define ADDR_TitleText_1B48         0x001B48u
#define ADDR_TitleText_1B5C         0x001B5Cu
#define ADDR_TitleText_1B6C         0x001B6Cu
#define ADDR_TitleText_PressStart   0x001B74u
#define ADDR_TitleText_BlankLine    0x001B8Cu
#define ADDR_TitleStoryTextTable    0x01A286u   /* loc_1A286 */

/* Cycling palette objects (Obj_CyclingPalette1-5) and their tables, read
 * from the `lea (table).l,a0` operands at $176F4-$17724. */
#define ADDR_Obj_CyclingPalette1    0x0176F4u
#define ADDR_Obj_CyclingPalette2    0x0176FCu
#define ADDR_Obj_CyclingPalette3    0x017704u
#define ADDR_Obj_CyclingPalette4    0x01770Cu
#define ADDR_Obj_CyclingPalette5    0x017714u
#define ADDR_Obj_CyclingPaletteMain 0x017726u
#define ADDR_CyclingPalette1Table   0x03F826u
#define ADDR_CyclingPalette2Table   0x03F8B8u
#define ADDR_CyclingPalette3Table   0x03F95Eu
#define ADDR_CyclingPalette4Table   0x03FED6u
#define ADDR_CyclingPalette5Table   0x03F9C0u

/* Game select screen (EnterGameSelect, $11236). Texts are the `lea` operands
 * of the routines named; the pointer tables are labels named after their
 * address. */
#define ADDR_Text_CheckingSavedGames 0x03E350u  /* loc_114EA */
#define ADDR_SlotStateTexts          0x011BCCu  /* none / fine / defect */
#define ADDR_RepairResultTexts       0x011BD8u  /* failed / repaired / failed */
#define ADDR_EraseQuestionTexts      0x011BE4u
#define ADDR_ErasedTexts             0x011BECu
#define ADDR_TextScrollSpeedValues   0x011BF4u
#define ADDR_Text_GameOptions        0x03E402u  /* loc_1163C */
#define ADDR_Text_EraseWhichGame     0x03E430u  /* loc_1171A */
#define ADDR_Text_FileList           0x03E443u  /* loc_1174E */
#define ADDR_Text_NewGameErasesOld   0x03E4D5u  /* loc_11968 */
#define ADDR_Text_ContinueWhichGame  0x03E506u  /* loc_119AA */
#define ADDR_Text_ScrollSpeed        0x03E52Au  /* loc_11A04, ScrollSpeedMsg */
#define ADDR_Text_SpeedScale         0x03E54Au  /* loc_11A1C */
#define ADDR_Text_YesNo              0x03DF7Du  /* loc_AC0E */

/* The scrolling story text: object loc_1A156 (defined at loc_1A2B0) and the
 * two story lists it picks with `lea` at $1A17A / $1A18C. */
#define ADDR_Obj_OpeningText         0x01A156u
#define ADDR_OpeningTextObjDef       0x01A2B0u
#define ADDR_IntroStoryList          0x01A2E6u
#define ADDR_NewGameStoryList        0x01A2B8u

/* Main game set-up, from the `lea (...).l` operands of the routines named. */
#define ADDR_GenerationStartData     0x0078B2u  /* loc_74DA */
#define ADDR_Scene_SettingsOffs      0x03C36Au  /* loc_74FE */
#define ADDR_CollisionPatterns       0x03C83Au  /* loc_7836 (loc_3C83A) */
#define ADDR_CharInitStatsDataOffset 0x01E0A2u  /* InitCharStats ($3240) */
#define ADDR_MieuInitStatsData       0x01E032u
#define ADDR_CharSpritePtrs          0x01E4C6u
#define ADDR_ExpTableData            0x01E56Au  /* InitCharStatSingle */
#define ADDR_TechPowerGrowthRate     0x01E52Cu
#define ADDR_TechniqueData           0x0398B0u
#define ADDR_InventoryData           0x038772u

/* Map exits: per-scene lists (lea in loc_246C), the handler for each kind
 * of exit (loc_277A) and the plain exit object. */
#define ADDR_Scene_TransitionDataOffs 0x034E4Au
#define ADDR_SceneTransitionKinds    0x00277Au
#define ADDR_Obj_LoadSceneTransitions 0x00245Cu
#define ADDR_Obj_SceneTransitions    0x0025A2u
#define ADDR_Obj_SceneTransitionsDungeon 0x002594u
#define ADDR_Scene_NPCDataOffs       0x033996u   /* lea in loc_1BC6 */
#define ADDR_Obj_NPCManager          0x001BB6u
#define ADDR_Obj_BaseNPC             0x001D9Au   /* first entry of NPCObjectPtrs ($2346) */

/* Field dialogue: the box layout (x, y, width, height, ...) and the script
 * text (base of every script_offset; lea in loc_A230). */
#define ADDR_Win_DialogueData        0x00A44Au
#define ADDR_GameScript              0x025F0Au

/* Rhys's opening events (jump targets in the event code at $836..$8F2). */
#define ADDR_Event_RhysMaiaWeddingMusic  0x000880u
#define ADDR_Event_RhysToLandenDungeon   0x000894u
#define ADDR_Event_RhysInLandenDungeon   0x0008B0u
#define ADDR_Event_RhysInPrison          0x0008F2u
#define ADDR_Event_RhysEscapeSequence    0x00091Cu
#define ADDR_Event_RhysWaitTechStore     0x00094Au
#define ADDR_Event_RhysInsideTechStore   0x000966u
#define ADDR_Event_RhysChkOutsideTechStore 0x000994u
#define ADDR_Event_RhysChkShusoran       0x0009BAu
#define ADDR_Event_RhysShusoranCastle    0x0009CCu
#define ADDR_Obj_LandenDungnLena         0x012130u   /* Lena at Rhys's cell */
#define ADDR_SprMap_Lena                 0x01E014u
#define ADDR_ScriptLenaPrison            0x0265A2u

/* Cutscene objects and their input lists (move.l #Cutscene_...,d7 at
 * loc_11C5E..loc_11C76), and the script lines they show. */
#define ADDR_Obj_RhysMaiaWeddingCutscene    0x011BFEu
#define ADDR_Obj_LandenWalkToPrisonCutscene 0x011C16u
#define ADDR_Obj_RhysPrisonEscapeCutscene   0x011C2Eu
#define ADDR_Obj_RhysEscapeTechShopCutscene 0x011C46u
#define ADDR_Obj_LandenPrisonDoor           0x011E62u
#define ADDR_SprMap_PrisonDoor              0x02141Cu   /* loc_2141C */
#define ADDR_CutsceneData_RhysMarriage       0x03ECD0u
#define ADDR_CutsceneData_LandenWalkToPrison 0x03ED30u
#define ADDR_CutsceneData_RhysPrisonEscape   0x03ED3Au
#define ADDR_CutsceneData_RhysEscapeTechShop 0x03ED54u
#define ADDR_CutsceneScriptOffsets           0x03EE9Eu
#define ADDR_Obj_LandenDragon                0x011D30u
#define ADDR_SprMap_LandenDragon             0x020744u   /* loc_20744 */
#define ADDR_LandenDragonPath                0x03EDB2u   /* loc_3EDB2 */

/* Townspeople with scripted roles (entries of NPCObjectPtrs). */
#define ADDR_Obj_LandenDungeonGuard  0x002014u
#define ADDR_Obj_Nobleman            0x0022B4u
#define ADDR_Obj_LandenMaia          0x001F42u
#define ADDR_Obj_Nobleman2           0x001F0Au
#define ADDR_Obj_Shopkeeper          0x002248u
#define ADDR_Obj_LandenTechDistributor 0x002118u
#define ADDR_Obj_LandenTechYoungWoman  0x002220u

#define ADDR_PortraitScenes         0x01F940u   /* scene per generation, MainGame_Dialogue */

/* Treasure chests (Obj_EventTreasureChest falls into Obj_TreasureChest). */
#define ADDR_Obj_EventTreasureChest  0x017F1Eu
#define ADDR_Obj_TreasureChest       0x017F3Eu
#define ADDR_TreasureChestData       0x0180B6u   /* lea in TreasureChest_Init */
#define ADDR_SprMap_Chest            0x021404u
#define ADDR_SprMap_ChestMiunClaw    0x021410u
#define ADDR_InventoryNameData       0x039242u
#define ADDR_ScriptChestFound        0x0286B4u   /* "<name> found <item>." */
#define ADDR_ScriptChestFull         0x0286CEu
#define ADDR_ScriptChestMoney        0x028702u

/* Sprite pieces and art offsets of map characters (lea in loc_4F22). */
#define ADDR_MapCharPieces           0x01F9E0u

/* Operands of the `move.l #Obj_...,4(a0)` in loc_148FA (loading a game). */
#define ADDR_Obj_MapControls         0x002E22u
#define ADDR_Obj_MapCharacter        0x004B68u

/* Data located by tools/find_rom_symbols.py, renamed for readability. */
#define ADDR_ArtNem_Sega            ROM_ArtNem_Sega

#endif
