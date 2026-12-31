/*
 * routines.c - maps original ROM code addresses to their C ports.
 *
 * The game stores code addresses in RAM (object and event "update" fields)
 * and in ROM tables. The port keeps those values unchanged and looks the C
 * function up here when it is time to call it. Add an entry whenever a
 * routine that is reached through a pointer gets ported.
 */
#include "game.h"
#include "rom_addresses.h"

#include <stdio.h>

void Event_RhysStart(uint32_t obj);          /* events.c */
void Obj_CyclingPalette1(uint32_t obj);      /* obj_palette.c */
void Obj_CyclingPalette2(uint32_t obj);
void Obj_CyclingPalette3(uint32_t obj);
void Obj_CyclingPalette4(uint32_t obj);
void Obj_CyclingPalette5(uint32_t obj);
void Obj_CyclingPaletteMain(uint32_t obj);
void Obj_OpeningText(uint32_t obj);          /* obj_opening.c */
void Obj_MapControls(uint32_t obj);          /* obj_map.c */
void Obj_MapCharacter(uint32_t obj);
void Obj_LoadSceneTransitions(uint32_t obj);   /* obj_scene.c */
void Obj_SceneTransitions(uint32_t obj);
void Obj_SceneTransitionsDungeon(uint32_t obj);
void Obj_SceneTransitionsTreasure(uint32_t obj);
void Obj_SceneTransitionsSubmersible(uint32_t obj);
void Obj_LandenBoat(uint32_t obj);           /* obj_world.c */
void Obj_CaveWren(uint32_t obj);
void Obj_TechDistributor(uint32_t obj);     /* store.c */
void Obj_IsleCaveLyle(uint32_t obj);
void Obj_WthrCtrlSys(uint32_t obj);
void Obj_SandBar(uint32_t obj);
void Obj_SatellCtrlSys(uint32_t obj);
void Obj_ShusoranLena(uint32_t obj);
void Obj_ShusoranLyle(uint32_t obj);
void Obj_ShusoranGuard(uint32_t obj);
void Event_RhysShusoranCastle(uint32_t obj);
void Event_RhysChkSpotShusoran(uint32_t obj);
void Event_LyleLeaves(uint32_t obj);
void Event_WaitLyleFight(uint32_t obj);
void Event_AfterLyleFight(uint32_t obj);
void Event_RhysChooseBride(uint32_t obj);
void Obj_WthrTowerLyle(uint32_t obj);
void Obj_BattleCharacter(uint32_t obj);      /* battle_objs.c */
void Obj_BattleEnemy(uint32_t obj);
void Obj_Weapon(uint32_t obj);
void Obj_BattleWeapon(uint32_t obj);
void Obj_BattleWeapon2(uint32_t obj);
void Obj_Technique(uint32_t obj);
void Obj_EnemyProjectile(uint32_t obj);
void Obj_BattleTargetCursor(uint32_t obj);
void Obj_IntroDialogueText(uint32_t obj);    /* gameover.c */
void Obj_GameOverWaves(uint32_t obj);
void Obj_Bridge(uint32_t obj);
void Obj_Dock(uint32_t obj);
void Obj_LayaPalace(uint32_t obj);
void Obj_LandenAirport(uint32_t obj);
void Obj_SunkenPalace(uint32_t obj);
void Obj_LandenMieu(uint32_t obj);
void Obj_NPCManager(uint32_t obj);          /* obj_npc.c */
void Obj_BaseNPC(uint32_t obj);
void Event_RhysMaiaWedding(uint32_t obj);    /* events.c */
void Event_RhysMaiaWeddingMusic(uint32_t obj);
void Event_RhysToLandenDungeon(uint32_t obj);
void Event_RhysInLandenDungeon(uint32_t obj);
void Event_RhysInPrison(uint32_t obj);
void Event_RhysEscapeSequence(uint32_t obj);
void Event_RhysWaitTechStore(uint32_t obj);
void Event_RhysInsideTechStore(uint32_t obj);
void Event_RhysChkOutsideTechStore(uint32_t obj);
void Event_RhysChkShusoran(uint32_t obj);
void Obj_LandenDungnLena(uint32_t obj);      /* obj_npc.c */
void Obj_Shopkeeper(uint32_t obj);
void Obj_LandenTechDistributor(uint32_t obj);
void Obj_LandenTechYoungWoman(uint32_t obj);
void Obj_RhysMaiaWeddingCutscene(uint32_t obj);   /* cutscene.c */
void Obj_LandenWalkToPrisonCutscene(uint32_t obj);
void Obj_RhysPrisonEscapeCutscene(uint32_t obj);
void Obj_RhysEscapeTechShopCutscene(uint32_t obj);
void Obj_LandenDragon(uint32_t obj);
void Obj_EventTreasureChest(uint32_t obj);  /* obj_chest.c */
struct CastleGate;
const struct CastleGate *castle_gate(uint32_t addr);   /* obj_castle.c */
void Obj_CastleGate(uint32_t obj);
void Obj_LandenPrisonDoor(uint32_t obj);
void Obj_WrenCaveKingRhys(uint32_t obj);
void Obj_WrenCaveQueen(uint32_t obj);
void Obj_WrenCaveKingLyle(uint32_t obj);
void Obj_CilleKing(uint32_t obj);
void Event_AynStart(uint32_t obj);
void Event_AynTalk(uint32_t obj);
void Event_AynBoatWatch(uint32_t obj);
void Event_AynBoat1(uint32_t obj);
void Event_AynBoat2(uint32_t obj);
void Event_AynChooseBride(uint32_t obj);
void Event_NialStart(uint32_t obj);
void Event_NialTalk(uint32_t obj);
void Event_NialChooseBride(uint32_t obj);
void Obj_AynQuestStart(uint32_t obj);
void Obj_NialQuestStart(uint32_t obj);
void Obj_AynCilleCastleMieu(uint32_t obj);
void Obj_AynCilleCastleWren(uint32_t obj);
void Obj_NialLandenCastleMieu(uint32_t obj);
void Obj_NialLandenCastleWren(uint32_t obj);
void Obj_LensolThea(uint32_t obj);
void Obj_LandenDungnSari(uint32_t obj);
void Obj_PrisonDoor(uint32_t obj);
void Obj_DivisiaDungnDoor(uint32_t obj);
void Obj_LensPrsnDoorUpper(uint32_t obj);
void Obj_LensPrsnDoorLower(uint32_t obj);
void Obj_DivisiaDungnDoor1(uint32_t obj);
void Obj_DivisiaDungnDoor2(uint32_t obj);
void Obj_TechnaDungnOldMan(uint32_t obj);
void Obj_AzuraSiren(uint32_t obj);
void Obj_DivisiaDungnAlair(uint32_t obj);
void Obj_RebelCaveCutscene(uint32_t obj);
void Obj_RebelCaveRyan(uint32_t obj);
void Obj_RebelCaveLune(uint32_t obj);
void Obj_DahliaDungnLune(uint32_t obj);
void Obj_WrenTransfSequence(uint32_t obj);
void Obj_Aquaskimmer(uint32_t obj);
void Obj_Submersible(uint32_t obj);
void Obj_Aerojet(uint32_t obj);
void Obj_SubmersibleSunkPal(uint32_t obj);
void Obj_Airport(uint32_t obj);
void Obj_ElysiumAirport(uint32_t obj);
void Obj_FrigidiaAirport(uint32_t obj);
void Obj_TerminusAirport(uint32_t obj);
void Obj_DraconiaAirport(uint32_t obj);
void Obj_AquaticaAirport(uint32_t obj);
void Obj_AridiaAirport(uint32_t obj);
void Obj_LayaWorldSubmersible(uint32_t obj);
void Obj_AridiaSubmersible(uint32_t obj);
void Obj_LayaWorldWrenOriginalForm(uint32_t obj);
void Obj_AridiaWrenOriginalForm(uint32_t obj);
void Obj_SubmersibleSound(uint32_t obj);
void Obj_SunkenPalaceExit(uint32_t obj);
void Obj_DraconiaDragon(uint32_t obj);
void Obj_KaraUnused(uint32_t obj);
void Obj_SeanDahliaKara(uint32_t obj);
void Obj_AdanDahliaKara(uint32_t obj);
void Obj_AronDahliaKara(uint32_t obj);
void Obj_SageIsleSiren(uint32_t obj);
void Obj_Miun(uint32_t obj);
void Obj_CrysLandenCastleMieu(uint32_t obj);
void Obj_CrysLandenCastleWren(uint32_t obj);
void Obj_AdanLandenCastleMieu(uint32_t obj);
void Obj_AdanLandenCastleWren(uint32_t obj);
void Obj_AronDahliaMieu(uint32_t obj);
void Obj_AronDahliaWren(uint32_t obj);
void Obj_OrakioSword(uint32_t obj);
void Obj_OrakioSwordGrave(uint32_t obj);
void Obj_LashuteRulakir(uint32_t obj);
void Obj_ChestDarkForce(uint32_t obj);
void Obj_AquaticaBoat(uint32_t obj);
void Obj_LayaPalaceTransition(uint32_t obj);
void Obj_Laya(uint32_t obj);
void Obj_LayaTempleGuard(uint32_t obj);
void Obj_LayaTempleOldMan(uint32_t obj);
void Shuttle_FlightOut(uint32_t obj);
void Shuttle_FlightBack(uint32_t obj);
void Obj_AzuraShuttle(uint32_t obj);
void Obj_DahliaShuttle(uint32_t obj);
void Obj_AeroneShuttle(uint32_t obj);
void Obj_TechnaDungnShuttle(uint32_t obj);
void Obj_SpaceTravelShuttle(uint32_t obj);
void Obj_SpaceTravelShuttleUnused(uint32_t obj);
void Obj_ShuttleSound(uint32_t obj);
void Obj_Credits(uint32_t obj);
void Obj_TwoMoonsManager(uint32_t obj);
void Obj_CrysEndingHorizScroll(uint32_t obj);
void Obj_SeanEndingSpaceship1(uint32_t obj);
void Obj_SeanEndingSpaceship1Parts(uint32_t obj);
void Obj_SeanEndingSpaceship2(uint32_t obj);
void Obj_AronEndingSpaceship(uint32_t obj);
void Obj_AronEndingSpaceshipParts(uint32_t obj);
void Obj_AronEndingBlackHole(uint32_t obj);
void Obj_NewMotaSpaceship1(uint32_t obj);
void Obj_NewMotaSpaceship2(uint32_t obj);
void Obj_NewMotaSpaceship3(uint32_t obj);
void Obj_NewMotaSpaceship3Parts(uint32_t obj);
void Obj_NewMotaSpaceship4(uint32_t obj);
void Obj_NewMotaSpaceship5(uint32_t obj);
void Obj_NewMotaSpaceship6(uint32_t obj);
void Obj_AronStartSpaceship1(uint32_t obj);
void Obj_AronStartSpaceship2(uint32_t obj);
void Obj_SeanStartShuttle(uint32_t obj);
void Obj_AronStartBeam(uint32_t obj);
void Obj_CrysEndingSun(uint32_t obj);
void Obj_AdanEndingBlackHole(uint32_t obj);
void Event_SeanStart(uint32_t obj);
void Event_SeanWait(uint32_t obj);
void Event_SeanPictures(uint32_t obj);
void Event_SeanSpace(uint32_t obj);
void Event_SeanExplosions(uint32_t obj);
void Event_SeanBlast(uint32_t obj);
void Event_SeanTalk(uint32_t obj);
void Event_SeanEscape(uint32_t obj);
void Event_SeanAridia(uint32_t obj);
void Event_Gen3Shuttles(uint32_t obj);
void Event_Gen3SirenWakes(uint32_t obj);
void Event_Gen3NeiWeapons(uint32_t obj);
void Event_Gen3DarkForce(uint32_t obj);
void Event_Gen3End(uint32_t obj);
void Event_CrysStart(uint32_t obj);
void Event_CrysWait(uint32_t obj);
void Event_CrysJoin(uint32_t obj);
void Event_AdanStart(uint32_t obj);
void Event_AdanWait(uint32_t obj);
void Event_AdanQuake(uint32_t obj);
void Event_AdanPictures(uint32_t obj);
void Event_AdanJoin(uint32_t obj);
void Event_AronStart(uint32_t obj);
void Event_AronWait(uint32_t obj);
void Event_AronPictures(uint32_t obj);
void Event_AronSpace(uint32_t obj);
void Event_AronJoin(uint32_t obj);
void Obj_Gen3Explosion(uint32_t obj);
void Obj_FloatingCity(uint32_t obj);
void Obj_FloatingCityExit(uint32_t obj);
void Obj_SpaceTravelAlisaIII(uint32_t obj);
void Obj_IntroPortraits(uint32_t obj);
void Obj_IntroMaia(uint32_t obj);
void Obj_MonitorMap(uint32_t obj);
void Obj_MonitorMarker(uint32_t obj);
void Event_Ending(uint32_t obj);
void Obj_DarkForceBody(uint32_t obj);
void Obj_DarkForceRightHand(uint32_t obj);
void Obj_DarkForceLeftHand(uint32_t obj);
void Obj_DarkForceFlash(uint32_t obj);
void Obj_DarkForceSlot(uint32_t obj);
void Obj_LandenMaia(uint32_t obj);           /* obj_npc.c */
void Obj_YaataOldMan(uint32_t obj);
void Obj_NewMotaOldMan(uint32_t obj);
void Obj_YaataOldManTalked(uint32_t obj);
void Obj_YaataOldManFerry(uint32_t obj);
void Obj_YaataOldManDone(uint32_t obj);
void Obj_KingQueen(uint32_t obj);
void Obj_UpstairsYoungWoman(uint32_t obj);
void Obj_ChildUpstairs(uint32_t obj);
void Obj_LandenAquaticaPassageGuard(uint32_t obj);
void Obj_WrenCaveGuard(uint32_t obj);
void Obj_CilleMaia(uint32_t obj);
void Obj_LandenNialGuard(uint32_t obj);
void Obj_CilleAynGuard(uint32_t obj);
void Obj_LandenCrysGuard(uint32_t obj);
void Obj_CilleShusoranShopkeeper(uint32_t obj);
void Obj_LensolCastleGuard1(uint32_t obj);
void Obj_LensolCastleGuard2(uint32_t obj);
void Obj_LensolCastleGuard3(uint32_t obj);
void Obj_LensolCastleGuard4(uint32_t obj);
void Obj_CilleRobedMan(uint32_t obj);
void Obj_LashuteNoble(uint32_t obj);
void Obj_AynSariShopkeeper(uint32_t obj);
void Obj_LaterShopkeeper(uint32_t obj);
void Obj_FortuneTeller(uint32_t obj);
void Obj_ShopkeeperAside(uint32_t obj);
void Obj_Nobleman(uint32_t obj);
void Obj_Nobleman2(uint32_t obj);
void Obj_LandenDungeonGuard(uint32_t obj);

typedef struct RoutineEntry {
    uint32_t    addr;
    GameRoutine fn;
    const char *name;
} RoutineEntry;

#define ROUTINE(addr, fn) { addr, fn, #fn }

static const RoutineEntry k_routines[] = {
    ROUTINE(ADDR_Event_RhysStart,        Event_RhysStart),
    ROUTINE(ADDR_Obj_CyclingPalette1,    Obj_CyclingPalette1),
    ROUTINE(ADDR_Obj_CyclingPalette2,    Obj_CyclingPalette2),
    ROUTINE(ADDR_Obj_CyclingPalette3,    Obj_CyclingPalette3),
    ROUTINE(ADDR_Obj_CyclingPalette4,    Obj_CyclingPalette4),
    ROUTINE(ADDR_Obj_CyclingPalette5,    Obj_CyclingPalette5),
    ROUTINE(ADDR_Obj_CyclingPaletteMain, Obj_CyclingPaletteMain),
    ROUTINE(ADDR_Obj_OpeningText,        Obj_OpeningText),
    ROUTINE(ADDR_Obj_MapControls,        Obj_MapControls),
    ROUTINE(ADDR_Obj_MapCharacter,       Obj_MapCharacter),
    ROUTINE(ADDR_Obj_LoadSceneTransitions, Obj_LoadSceneTransitions),
    ROUTINE(ADDR_Obj_SceneTransitions,   Obj_SceneTransitions),
    ROUTINE(ADDR_Obj_SceneTransitionsDungeon, Obj_SceneTransitionsDungeon),
    ROUTINE(0x00265E, Obj_SceneTransitionsTreasure),
    ROUTINE(0x0024D6, Obj_SceneTransitionsSubmersible),
    ROUTINE(0x0172D0, Obj_LandenBoat),
    ROUTINE(0x004CC8, Obj_BattleCharacter),
    ROUTINE(0x0050C4, Obj_BattleEnemy),
    ROUTINE(0x0051EE, Obj_BattleEnemy),
    ROUTINE(0x003436, Obj_BattleEnemy),
    ROUTINE(0x00424E, Obj_BattleEnemy),
    ROUTINE(0x003470, Obj_BattleEnemy),
    ROUTINE(0x0034F2, Obj_BattleEnemy),
    ROUTINE(0x003668, Obj_BattleEnemy),
    ROUTINE(0x0042E8, Obj_BattleEnemy),
    ROUTINE(0x00444A, Obj_BattleEnemy),
    ROUTINE(0x0037CA, Obj_BattleEnemy),
    ROUTINE(0x0038BA, Obj_BattleEnemy),
    ROUTINE(0x0039D6, Obj_BattleEnemy),
    ROUTINE(0x003B4E, Obj_BattleEnemy),
    ROUTINE(0x003D02, Obj_BattleEnemy),
    ROUTINE(0x003E7A, Obj_BattleEnemy),
    ROUTINE(0x004070, Obj_BattleEnemy),
    ROUTINE(0x004136, Obj_BattleEnemy),
    ROUTINE(0x00451A, Obj_BattleEnemy),
    ROUTINE(0x0048EE, Obj_BattleEnemy),
    ROUTINE(0x0047BC, Obj_BattleEnemy),
    ROUTINE(0x004686, Obj_BattleEnemy),
    ROUTINE(0x005F9C, Obj_DarkForceBody),
    ROUTINE(0x0062A6, Obj_DarkForceRightHand),
    ROUTINE(0x00626E, Obj_DarkForceLeftHand),
    ROUTINE(0x00437A, Obj_BattleEnemy),
    ROUTINE(0x0182DE, Obj_Weapon),
    ROUTINE(0x0182F4, Obj_Weapon),
    ROUTINE(0x018308, Obj_Weapon),
    ROUTINE(0x01831C, Obj_Weapon),
    ROUTINE(0x018330, Obj_Weapon),
    ROUTINE(0x018344, Obj_Weapon),
    ROUTINE(0x018358, Obj_Weapon),
    ROUTINE(0x01836E, Obj_Weapon),
    ROUTINE(0x018380, Obj_BattleWeapon),
    ROUTINE(0x018434, Obj_BattleWeapon2),
    ROUTINE(0x00475A, Obj_EnemyProjectile),
    ROUTINE(0x0184EE, Obj_Technique),   /* Obj_Foi */
    ROUTINE(0x018536, Obj_Technique),   /* Obj_Zan */
    ROUTINE(0x01857A, Obj_Technique),   /* Obj_Res */
    ROUTINE(0x0185A2, Obj_Technique),   /* Obj_Fanbi */
    ROUTINE(0x0185DA, Obj_Technique),   /* Obj_Ner */
    ROUTINE(0x018602, Obj_Technique),   /* Obj_Rimit */
    ROUTINE(0x01862A, Obj_Technique),   /* Obj_Nasak */
    ROUTINE(0x01866A, Obj_Technique),   /* Obj_Foi2 */
    ROUTINE(0x0186AE, Obj_Technique),   /* Obj_Gires2 */
    ROUTINE(0x00CA7A, Obj_BattleTargetCursor),
    ROUTINE(0x0169BC, Obj_IntroDialogueText),
    ROUTINE(0x01699C, Obj_GameOverWaves),
    ROUTINE(0x0177B0, Obj_Bridge),
    ROUTINE(0x01A7E8, Obj_Dock),
    ROUTINE(0x019C6A, Obj_LayaPalace),
    ROUTINE(0x01915E, Obj_LandenAirport),
    ROUTINE(0x01A9C6, Obj_SunkenPalace),
    ROUTINE(0x011F7E, Obj_LandenMieu),
    ROUTINE(0x01205C, Obj_CaveWren),
    ROUTINE(0x00C726, Obj_TechDistributor),
    ROUTINE(0x0122DE, Obj_IsleCaveLyle),
    ROUTINE(0x01265A, Obj_WthrCtrlSys),
    ROUTINE(0x01784E, Obj_SandBar),
    ROUTINE(0x0126FA, Obj_SatellCtrlSys),
    ROUTINE(0x0121FA, Obj_ShusoranLena),
    ROUTINE(0x01249E, Obj_ShusoranLyle),
    ROUTINE(0x0125D2, Obj_ShusoranGuard),
    ROUTINE(ADDR_Event_RhysShusoranCastle, Event_RhysShusoranCastle),
    ROUTINE(0x0009F2, Event_RhysChkSpotShusoran),
    ROUTINE(0x000A3E, Event_LyleLeaves),
    ROUTINE(0x000ABA, Event_WaitLyleFight),
    ROUTINE(0x000ACC, Event_AfterLyleFight),
    ROUTINE(0x000AEE, Event_RhysChooseBride),
    ROUTINE(0x0123C8, Obj_WthrTowerLyle),
    ROUTINE(ADDR_Obj_NPCManager,         Obj_NPCManager),
    ROUTINE(ADDR_Obj_BaseNPC,            Obj_BaseNPC),
    ROUTINE(ADDR_Event_RhysMaiaWedding,  Event_RhysMaiaWedding),
    ROUTINE(ADDR_Event_RhysMaiaWeddingMusic, Event_RhysMaiaWeddingMusic),
    ROUTINE(ADDR_Event_RhysToLandenDungeon,  Event_RhysToLandenDungeon),
    ROUTINE(ADDR_Event_RhysInLandenDungeon,  Event_RhysInLandenDungeon),
    ROUTINE(ADDR_Event_RhysInPrison,         Event_RhysInPrison),
    ROUTINE(ADDR_Event_RhysEscapeSequence,   Event_RhysEscapeSequence),
    ROUTINE(ADDR_Event_RhysWaitTechStore,    Event_RhysWaitTechStore),
    ROUTINE(ADDR_Event_RhysInsideTechStore,  Event_RhysInsideTechStore),
    ROUTINE(ADDR_Event_RhysChkOutsideTechStore, Event_RhysChkOutsideTechStore),
    ROUTINE(ADDR_Event_RhysChkShusoran,      Event_RhysChkShusoran),
    ROUTINE(ADDR_Obj_LandenDungnLena,        Obj_LandenDungnLena),
    ROUTINE(ADDR_Obj_Shopkeeper,             Obj_Shopkeeper),
    ROUTINE(ADDR_Obj_LandenTechDistributor,  Obj_LandenTechDistributor),
    ROUTINE(ADDR_Obj_LandenTechYoungWoman,   Obj_LandenTechYoungWoman),
    ROUTINE(ADDR_Obj_RhysMaiaWeddingCutscene,    Obj_RhysMaiaWeddingCutscene),
    ROUTINE(ADDR_Obj_LandenWalkToPrisonCutscene, Obj_LandenWalkToPrisonCutscene),
    ROUTINE(ADDR_Obj_RhysPrisonEscapeCutscene,   Obj_RhysPrisonEscapeCutscene),
    ROUTINE(ADDR_Obj_RhysEscapeTechShopCutscene, Obj_RhysEscapeTechShopCutscene),
    ROUTINE(ADDR_Obj_LandenDragon,       Obj_LandenDragon),
    ROUTINE(ADDR_Obj_EventTreasureChest, Obj_EventTreasureChest),
    ROUTINE(ADDR_Obj_TreasureChest,      Obj_TreasureChest),
    ROUTINE(ADDR_Obj_LandenPrisonDoor,   Obj_LandenPrisonDoor),
    ROUTINE(0x0129DA, Obj_WrenCaveKingRhys),
    ROUTINE(0x012A0E, Obj_WrenCaveQueen),
    ROUTINE(0x012A42, Obj_WrenCaveKingLyle),
    ROUTINE(0x0127D6, Obj_CilleKing),
    ROUTINE(0x000B36, Event_AynStart),
    ROUTINE(0x000B7A, Event_AynTalk),
    ROUTINE(0x000B96, Event_AynBoatWatch),
    ROUTINE(0x000BA6, Event_AynBoat1),
    ROUTINE(0x000BBE, Event_AynBoat2),
    ROUTINE(0x000BD6, Event_AynChooseBride),
    ROUTINE(0x000C06, Event_NialStart),
    ROUTINE(0x000C4A, Event_NialTalk),
    ROUTINE(0x000C66, Event_NialChooseBride),
    ROUTINE(0x012892, Obj_AynQuestStart),
    ROUTINE(0x013304, Obj_NialQuestStart),
    ROUTINE(0x012906, Obj_AynCilleCastleMieu),
    ROUTINE(0x01297C, Obj_AynCilleCastleWren),
    ROUTINE(0x013378, Obj_NialLandenCastleMieu),
    ROUTINE(0x0133C4, Obj_NialLandenCastleWren),
    ROUTINE(0x012BE0, Obj_LensolThea),
    ROUTINE(0x012CB6, Obj_LandenDungnSari),
    ROUTINE(0x012FF4, Obj_PrisonDoor),
    ROUTINE(0x01342A, Obj_DivisiaDungnDoor),
    ROUTINE(0x012FBE, Obj_LensPrsnDoorUpper),
    ROUTINE(0x012FDA, Obj_LensPrsnDoorLower),
    ROUTINE(0x0133F4, Obj_DivisiaDungnDoor1),
    ROUTINE(0x013410, Obj_DivisiaDungnDoor2),
    ROUTINE(0x013108, Obj_TechnaDungnOldMan),
    ROUTINE(0x0131E4, Obj_AzuraSiren),
    ROUTINE(0x01345C, Obj_DivisiaDungnAlair),
    ROUTINE(0x013546, Obj_RebelCaveCutscene),
    ROUTINE(0x0136F0, Obj_RebelCaveRyan),
    ROUTINE(0x01379E, Obj_RebelCaveLune),
    ROUTINE(0x013850, Obj_DahliaDungnLune),
    ROUTINE(0x018A54, Obj_WrenTransfSequence),
    ROUTINE(0x01902C, Obj_Aquaskimmer),
    ROUTINE(0x01900C, Obj_Submersible),
    ROUTINE(0x01901C, Obj_Aerojet),
    ROUTINE(0x018FD8, Obj_SubmersibleSunkPal),
    ROUTINE(0x019166, Obj_Airport),
    ROUTINE(0x019122, Obj_ElysiumAirport),
    ROUTINE(0x01912C, Obj_FrigidiaAirport),
    ROUTINE(0x019136, Obj_TerminusAirport),
    ROUTINE(0x019140, Obj_DraconiaAirport),
    ROUTINE(0x01914A, Obj_AquaticaAirport),
    ROUTINE(0x019154, Obj_AridiaAirport),
    ROUTINE(0x0191E8, Obj_LayaWorldSubmersible),
    ROUTINE(0x0191FE, Obj_AridiaSubmersible),
    ROUTINE(0x01927C, Obj_LayaWorldWrenOriginalForm),
    ROUTINE(0x01928A, Obj_AridiaWrenOriginalForm),
    ROUTINE(0x01A9B8, Obj_SubmersibleSound),
    ROUTINE(0x01AA56, Obj_SunkenPalaceExit),
    ROUTINE(0x012DC6, Obj_DraconiaDragon),
    ROUTINE(0x013A98, Obj_KaraUnused),
    ROUTINE(0x013AB0, Obj_SeanDahliaKara),
    ROUTINE(0x013AC8, Obj_AdanDahliaKara),
    ROUTINE(0x013AE0, Obj_AronDahliaKara),
    ROUTINE(0x013C24, Obj_SageIsleSiren),
    ROUTINE(0x013D2A, Obj_Miun),
    ROUTINE(0x013E6C, Obj_CrysLandenCastleMieu),
    ROUTINE(0x013EB8, Obj_CrysLandenCastleWren),
    ROUTINE(0x013EE8, Obj_AdanLandenCastleMieu),
    ROUTINE(0x013F34, Obj_AdanLandenCastleWren),
    ROUTINE(0x014144, Obj_AronDahliaMieu),
    ROUTINE(0x014190, Obj_AronDahliaWren),
    ROUTINE(0x013F64, Obj_OrakioSword),
    ROUTINE(0x014050, Obj_OrakioSwordGrave),
    ROUTINE(0x0144BA, Obj_LashuteRulakir),
    ROUTINE(0x0145DA, Obj_ChestDarkForce),
    ROUTINE(0x0172C0, Obj_AquaticaBoat),
    ROUTINE(0x019CE2, Obj_LayaPalaceTransition),
    ROUTINE(0x019DC2, Obj_Laya),
    ROUTINE(0x019F18, Obj_LayaTempleGuard),
    ROUTINE(0x019F46, Obj_LayaTempleOldMan),
    ROUTINE(0x019546, Shuttle_FlightOut),
    ROUTINE(0x019572, Shuttle_FlightBack),
    ROUTINE(0x019758, Obj_AzuraShuttle),
    ROUTINE(0x019778, Obj_DahliaShuttle),
    ROUTINE(0x019798, Obj_AeroneShuttle),
    ROUTINE(0x0197B8, Obj_TechnaDungnShuttle),
    ROUTINE(0x019704, Obj_SpaceTravelShuttle),
    ROUTINE(0x0196C4, Obj_SpaceTravelShuttleUnused),
    ROUTINE(0x0194E4, Obj_ShuttleSound),
    ROUTINE(0x01A156, Obj_Credits),
    ROUTINE(0x015104, Obj_TwoMoonsManager),
    ROUTINE(0x015182, Obj_CrysEndingHorizScroll),
    ROUTINE(0x0151B0, Obj_SeanEndingSpaceship1),
    ROUTINE(0x0151F4, Obj_SeanEndingSpaceship1Parts),
    ROUTINE(0x015252, Obj_SeanEndingSpaceship2),
    ROUTINE(0x015282, Obj_AronEndingSpaceship),
    ROUTINE(0x01538A, Obj_AronEndingSpaceshipParts),
    ROUTINE(0x0153DE, Obj_AronEndingBlackHole),
    ROUTINE(0x01542A, Obj_NewMotaSpaceship1),
    ROUTINE(0x0154A0, Obj_NewMotaSpaceship2),
    ROUTINE(0x01567E, Obj_NewMotaSpaceship3),
    ROUTINE(0x0156DA, Obj_NewMotaSpaceship3Parts),
    ROUTINE(0x01571C, Obj_NewMotaSpaceship4),
    ROUTINE(0x015784, Obj_NewMotaSpaceship5),
    ROUTINE(0x0157DE, Obj_NewMotaSpaceship6),
    ROUTINE(0x01583E, Obj_AronStartSpaceship1),
    ROUTINE(0x015894, Obj_AronStartSpaceship2),
    ROUTINE(0x015972, Obj_SeanStartShuttle),
    ROUTINE(0x0159B6, Obj_AronStartBeam),
    ROUTINE(0x015C02, Obj_CrysEndingSun),
    ROUTINE(0x015D14, Obj_AdanEndingBlackHole),
    ROUTINE(0x000C96, Event_SeanStart),
    ROUTINE(0x000CC8, Event_SeanWait),
    ROUTINE(0x000CDC, Event_SeanPictures),
    ROUTINE(0x000D26, Event_SeanSpace),
    ROUTINE(0x000D4C, Event_SeanExplosions),
    ROUTINE(0x000D5C, Event_SeanBlast),
    ROUTINE(0x000D9A, Event_SeanTalk),
    ROUTINE(0x000E38, Event_SeanEscape),
    ROUTINE(0x000E56, Event_SeanAridia),
    ROUTINE(0x000E82, Event_Gen3Shuttles),
    ROUTINE(0x001082, Event_Gen3Shuttles),
    ROUTINE(0x001238, Event_Gen3Shuttles),
    ROUTINE(0x001354, Event_Gen3Shuttles),
    ROUTINE(0x000E88, Event_Gen3SirenWakes),
    ROUTINE(0x000EA2, Event_Gen3NeiWeapons),
    ROUTINE(0x000EBA, Event_Gen3DarkForce),
    ROUTINE(0x000ECE, Event_Gen3End),
    ROUTINE(0x000FBA, Event_CrysStart),
    ROUTINE(0x000FEC, Event_CrysWait),
    ROUTINE(0x00105E, Event_CrysJoin),
    ROUTINE(0x0010F4, Event_AdanStart),
    ROUTINE(0x00112A, Event_AdanWait),
    ROUTINE(0x00115A, Event_AdanQuake),
    ROUTINE(0x001182, Event_AdanPictures),
    ROUTINE(0x001210, Event_AdanJoin),
    ROUTINE(0x00123E, Event_AronStart),
    ROUTINE(0x001278, Event_AronWait),
    ROUTINE(0x00128C, Event_AronPictures),
    ROUTINE(0x0012C8, Event_AronSpace),
    ROUTINE(0x001330, Event_AronJoin),
    ROUTINE(0x013A2C, Obj_Gen3Explosion),
    ROUTINE(0x0141C0, Obj_FloatingCity),
    ROUTINE(0x0142E4, Obj_FloatingCityExit),
    ROUTINE(0x019A00, Obj_SpaceTravelAlisaIII),
    ROUTINE(0x01684E, Obj_IntroPortraits),
    ROUTINE(0x016C20, Obj_IntroMaia),
    ROUTINE(0x01B15E, Obj_MonitorMap),
    ROUTINE(0x01B276, Obj_MonitorMarker),
    ROUTINE(0x005846, Event_Ending),
    ROUTINE(0x0065A0, Obj_DarkForceFlash),
    ROUTINE(0x005F9A, Obj_DarkForceSlot),
    ROUTINE(ADDR_Obj_LandenMaia,         Obj_LandenMaia),
    ROUTINE(0x001C44, Obj_YaataOldMan),
    ROUTINE(0x014448, Obj_NewMotaOldMan),
    ROUTINE(0x001C92, Obj_YaataOldManTalked),
    ROUTINE(0x001C9C, Obj_YaataOldManFerry),
    ROUTINE(0x001CD2, Obj_YaataOldManDone),
    ROUTINE(0x001CDA, Obj_KingQueen),
    ROUTINE(0x001D42, Obj_UpstairsYoungWoman),
    ROUTINE(0x001D52, Obj_ChildUpstairs),
    ROUTINE(0x001D64, Obj_LandenAquaticaPassageGuard),
    ROUTINE(0x001D76, Obj_WrenCaveGuard),
    ROUTINE(0x001D8C, Obj_CilleMaia),
    ROUTINE(0x001FC8, Obj_LandenNialGuard),
    ROUTINE(0x001FE4, Obj_CilleAynGuard),
    ROUTINE(0x002000, Obj_LandenCrysGuard),
    ROUTINE(0x00213A, Obj_CilleShusoranShopkeeper),
    ROUTINE(0x002160, Obj_LensolCastleGuard1),
    ROUTINE(0x002174, Obj_LensolCastleGuard2),
    ROUTINE(0x002188, Obj_LensolCastleGuard3),
    ROUTINE(0x00219C, Obj_LensolCastleGuard4),
    ROUTINE(0x0021B4, Obj_CilleRobedMan),
    ROUTINE(0x0021C8, Obj_LashuteNoble),
    ROUTINE(0x0021D2, Obj_AynSariShopkeeper),
    ROUTINE(0x0021EE, Obj_LaterShopkeeper),
    ROUTINE(0x00220C, Obj_FortuneTeller),
    ROUTINE(0x002242, Obj_ShopkeeperAside),
    ROUTINE(ADDR_Obj_Nobleman,           Obj_Nobleman),
    ROUTINE(ADDR_Obj_Nobleman2,          Obj_Nobleman2),
    ROUTINE(ADDR_Obj_LandenDungeonGuard, Obj_LandenDungeonGuard),
};

void report_unported(const char *what, uint32_t addr)
{
    static uint32_t seen[256];
    static int seen_count;
    for (int i = 0; i < seen_count; i++)
        if (seen[i] == addr)
            return;
    if (seen_count < (int)(sizeof(seen) / sizeof(seen[0])))
        seen[seen_count++] = addr;
    fprintf(stderr, "unported %s at $%06X (skipped)\n", what, (unsigned)addr);
}

void call_routine(uint32_t addr, uint32_t obj)
{
    for (size_t i = 0; i < sizeof(k_routines) / sizeof(k_routines[0]); i++) {
        if (k_routines[i].addr == addr) {
            k_routines[i].fn(obj);
            return;
        }
    }
    if (castle_gate(addr)) {   /* 23 gate objects share one routine */
        Obj_CastleGate(obj);
        return;
    }
    report_unported("routine", addr);
}
