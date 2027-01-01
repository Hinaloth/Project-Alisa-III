/*
 * battle.c - battles (disasm: MainGame_Battle $CD18, Battle_MainLoop,
 * MainGameBattle_Exit, Battle_DoScroll, the screen set-up loc_D17C ...
 * loc_D2CA, and the battle state machine ProcessBattleRoutines /
 * BattleMainRoutineJmpTbl $DCE0 with its routines $DDCC ... $F1C8, the
 * enemy turn $10238 ... $105B0 and the target lists $1070E ... $10A82).
 *
 * The objects that take part (party members, enemies, weapon effects and
 * the target cursor) are in battle_objs.c.
 *
 * How a battle runs:
 *  - The field's map-control object sets global_status_flags_2 bit 1 when
 *    the encounter timer runs out; the field loop then calls
 *    MainGame_Battle.
 *  - The battle screen is built: background planes from the battle scene
 *    ($D028 picks the background), the enemy formation for the place on the
 *    map, one tertiary object per enemy (sprites for the front groups, plane
 *    A pictures for the back groups), palettes, and the party panel.
 *  - game_general_routine then walks the routine table below every frame,
 *    like the menus do: the command menu, one round of fighting (each
 *    fighter in order of speed), messages (which wait for a button or a
 *    timer), victory or defeat. A negative routine ends the battle.
 *
 * Window variable block ($FFFFD280, a6 in the disasm) fields used here:
 *   $02 routine to resume after a message     $0C/$0D cursor and timers
 *   $10-$18 saved camera and scene            $1A member being commanded
 *   $1C item cursor  $1E last member  $1F members still to command (bits)
 *   $23 command picked in the menu            $24-$28 item list paging
 *   $5E enemies still to appear  $60-$67 formation: {kind, count} x 4
 *   $69 lowest escape chance of the enemies   $6A Rimit escape bonus
 *   $6C fighter acting (address)  $6E its weapon/item/tech data (long)
 *   $72 target (address)  $74 damage  $80 experience  $84 meseta (longs)
 *   $96 enemy technique data  $9A/$9B technique message shown / failed
 *
 * $FFFFD00A (battle flags): bit 0 scripted battle, 1 auto battle, 2 effect
 * done, 3 hit landed, 4 enemies join the turn list, 5/6 party lists join,
 * 7 plane A needs uploading.
 */
#include "game.h"
#include "roster.h"
#include "rando.h"
#include "rom_addresses.h"
#include "tweaks.h"
#include "window.h"
#include "vdp.h"

/* ---- RAM ----------------------------------------------------------------- */

#define BF                 0xFFFFD00Au   /* battle flags, see above */
#define BF_SCRIPTED        0
#define BF_AUTO            1
#define BF_EFFECT_DONE     2
#define BF_HIT             3
#define BF_JOIN_ENEMIES    4
#define BF_JOIN_LIST2      5
#define BF_JOIN_LIST1      6
#define BF_UPLOAD_PLANE_A  7
#define RAM_D008           0xFFFFD008u   /* bit 1 Dark Force battle, bit 6 technique hit */
#define RAM_D009           0xFFFFD009u   /* bit 7 the party struck first */
#define RAM_BATTLE_BG      0xFFFFD028u   /* background, * 2 */
#define RAM_ENEMY_COUNT    0xFFFFD082u
#define RAM_ENEMY_LIST     0xFFFFD084u   /* word count * 2, then addresses */
#define RAM_PARTY_LIST     0xFFFFD09Cu   /* battle_char_list */
#define RAM_PARTY_LIST_2   0xFFFFD0A4u   /* battle_char_list_2 */
#define RAM_TURN_DATA      0xFFFFD0AAu   /* battle_turn_data */
#define RAM_ENEMY_SLOTS    0xFFFFD0EAu   /* enemy object by position, 12 words */
#define RAM_ENEMIES_ALIVE  0xFFFFD102u   /* bit per position */
#define RAM_TARGETS        0xFFFFD104u   /* word count * 2, then addresses */
#define RAM_TARGET_RESULT  0xFFFFD11Au
#define RAM_MSG_TIMER_SAVED RAM_BATTLE_MSG_TIMER_SAVED
#define RAM_MSG_TIMER      0xFFFFD11Du
#define RAM_PARTY_POWER    0xFFFFD132u
#define RAM_ENEMY_POWER    0xFFFFD134u
#define RAM_SOUND_QUEUE_SAVED 0xFFFFD11Fu
#define RAM_PALETTE_LIST   0xFFFFDE00u   /* palette words loaded for the battle */
#define RAM_D160           0xFFFFD160u

#define BV(off)            WV(off)
#define B_SAVED_ROUTINE    BV(0x02)
#define B_CURSOR           BV(0x0C)
#define B_CURSOR2          BV(0x0D)
#define B_CAM_X            BV(0x10)
#define B_CAM_Y            BV(0x12)
#define B_CAM_X2           BV(0x14)
#define B_CAM_Y2           BV(0x16)
#define B_SCENE            BV(0x18)
#define B_MEMBER           BV(0x1A)
#define B_MEMBER_SAVED     BV(0x1B)
#define B_ITEM_CURSOR      BV(0x1C)
#define B_LAST_MEMBER      BV(0x1E)
#define B_TO_COMMAND       BV(0x1F)
#define B_COMMAND          BV(0x23)
#define B_ITEM_ROWS        BV(0x24)
#define B_ITEM_PAGES       BV(0x26)
#define B_ITEM_PAGE        BV(0x28)
#define B_ENEMIES_LEFT     BV(0x5E)
#define B_FORMATION        BV(0x60)
#define B_ESCAPE           BV(0x69)
#define B_RIMIT            BV(0x6A)
#define B_ACTOR            BV(0x6C)
#define B_ACTION_DATA      BV(0x6E)
#define B_TARGET           BV(0x72)
#define B_DAMAGE           BV(0x74)
#define B_EXPERIENCE       BV(0x80)
#define B_MESETA           BV(0x84)
#define B_ENEMY_TECH       BV(0x96)
#define B_TECH_SHOWN       BV(0x9A)
#define B_TECH_FAILED      BV(0x9B)
#define B_SCRIPTED_INDEX   BV(0x9C)

/* Character stats fields (char_stats, $80 per member, also the party
 * members' map objects). */
#define CH_STATUS     0x01   /* bit 7 dead, bit 6 poisoned */
#define CH_SPEED      0x24
#define CH_NAME       0x27
#define CH_LEVEL      0x2D
#define CH_MAX_HP     0x2E
#define CH_MAX_TP     0x30
#define CH_HP         0x32
#define CH_TP         0x34
#define CH_ATTACK     0x36
#define CH_DEFENSE    0x38
#define CH_EXP        0x3A
#define CH_ID_MASK    0x3E
#define CH_COMMAND    0x48   /* 0 attack, 4 technique, 8 item, $C defend */
#define CH_ACTION     0x4A
#define CH_TARGETS    0x4C
#define CH_DEFENDING  0x50
#define CH_LUCK       0x52
#define CH_SKILL      0x53
#define CH_EXP_TABLE  0x54
#define CH_TECH_GROWTH 0x58
#define CH_WEAPONS    0x62   /* word count * 2, then weapon data offsets */
#define CH_ATTACK_MOD 0x6C
#define CH_DEFENSE_MOD 0x6E
#define CH_SPEED_MOD  0x70
#define CH_ITEM_SLOT  0x4E   /* the item used: byte offset in the bag */
#define CH_ACTION_NAME 0x68  /* long: name of the technique or item used */
#define CH_TECH_STEP  0x71
#define TECH_USERS_MASK 0xBE

/* Enemy objects (tertiary table, $40 bytes). */
#define EN_STATUS     0x01
#define EN_COLS       0x28
#define EN_ROWS       0x29
#define EN_PLANE      0x2A   /* 0 sprite, 1 drawn in plane A */
#define EN_GROUP      0x2B
#define EN_HP         0x32
#define EN_NAME       0x34
#define EN_DATA       0x3C   /* long: its EnemyData entry */

/* EnemyData fields (front row 30 bytes, back row 36). */
#define ED_NAME       0x08
#define ED_MAX_HP     0x0A
#define ED_ATTACK     0x10
#define ED_DEFENSE    0x12
#define ED_ESCAPE     0x15
#define ED_EXP        0x16
#define ED_MESETA     0x18
#define ED_POWER      0x1A

/* ---- ROM (USA/Europe rev 1) ----------------------------------------------- */

#define ART_BATTLE_UI          0x0B0698u   /* Nemesis, to VRAM $2000 */
#define BATTLE_BACKGROUNDS     0x078000u   /* 2 bytes per background */
#define BATTLE_BG_LAYOUTS      0x0781BCu   /* loc_781BC_Offset */
#define BATTLE_BG_PALETTES_IDX 0x078002u
#define BATTLE_BG_PALETTES     0x078038u
#define BATTLE_SCROLL_TABLE    0x0780C0u   /* BattleScrollValuesTbl */
#define BATTLE_UI_PALETTE      0x03D7DEu
#define BATTLE_CURSOR_PALETTE  0x03D7E8u
#define BATTLE_TECH_GROWTH     0x03D7ECu
#define BATTLE_ITEM_GRID       0x03D7F4u
#define BATTLE_PARTY_MASKS     0x03D8A8u   /* members that can be commanded */
#define BATTLE_LINE_PTRS       0x03D8AEu   /* item list lines */
#define BATTLE_PANEL_PTRS      0x03D8D2u   /* party panel columns */
#define WIN_BATTLE_MESSAGE     0x03D8E6u
#define WIN_GROUP_NAMES        0x03D8F2u   /* 4 windows of 6 bytes */
#define BATTLE_COMMAND_ART     0x0788DCu   /* command panel pieces */
#define BATTLE_COMMAND_ART_2   0x0788E8u
#define BATTLE_COMMAND_CURSOR  0x0788F4u
#define BATTLE_FRAME_ART       0x078904u
#define ENEMY_FORMATIONS       0x07940Au   /* EnemyFormationDataPtrs */
#define ENEMY_GROUPS           0x079000u   /* EnemyGroupOffset */
#define ENEMY_DATA_FRONT       0x03A5F0u
#define ENEMY_DATA_BACK        0x03AC80u
#define ENEMY_NAMES            0x03BE14u
#define ENEMY_OBJECTS          0x0055D4u   /* EnemyObjOffset */
#define SCRIPTED_FORMATIONS    0x00D7F4u
#define STAT_INCREASES         0x01E4E4u
#define TECHNIQUE_DATA         0x0398B0u
#define WEAPON_OBJECTS         0x00CC64u
#define TECH_OBJECTS           0x00CC84u   /* TechniqueObjPtrs */
#define TECH_UI_COLOURS        0x03D7DEu   /* panel colours put back after an enemy technique */
#define LIST_CURSOR_GRID       0x03D7F4u   /* where each arrow moves the list cursor */
#define BATTLE_LIST_ROWS       0x03D8AEu   /* panel rows of the list entries */
#define LIST_NEXT_LABEL        0xFFFF2C96u
#define TARGET_CHANCES         0x07C32Au   /* CharacterTargetChances */
#define BATTLE_MUSIC_BY_ODDS   0x00EFA6u
#define CHAR_NAVIGATION        0x01075Au

#define TXT_AMBUSHED           0x03D90Au
#define TXT_STRUCK_FIRST       0x03D920u
#define TXT_TRY_TO_RUN         0x03D939u
#define TXT_CANT_ESCAPE        0x03D94Eu
#define TXT_ATTACKS            0x03D966u
#define TXT_DAMAGE             0x03D972u
#define TXT_VICTORY            0x03D97Cu
#define TXT_VICTORY_ALONE      0x03D9A8u
#define TXT_LEVEL_UP           0x03D9CCu
#define TXT_NO_WEAPON          0x03D9DFu
#define TXT_DEFENDS_OTHER      0x03D9F1u
#define TXT_DEFENDS            0x03DA01u
#define TXT_NO_TECHNIQUES      0x03DA18u
#define TXT_NOT_ENOUGH_TP      0x03DA2Eu
#define TXT_CANT_USE           0x03DA43u
#define TXT_USES               0x03DA57u
#define TXT_TECH_DAMAGE        0x03DA63u
#define TXT_DIED               0x03DA78u
#define TXT_PARTY_DEFEATED     0x03DA8Fu
#define TXT_EFFECT_ON          0x03DAA7u
#define TXT_TECH_WORKED        0x03DABDu
#define TXT_TECH_FAILED        0x03DAC8u

#define SCENE_BATTLE           0x232
#define MUSIC_BATTLE_START     0x97
#define MUSIC_VICTORY          0x89
#define SFX_STAFF              0xB2
#define SFX_LEVEL_UP           0xCC
#define PARTY_NAME             0xFFFFC0A7u   /* "Rhys" etc.: the leader's name */

/* Battle window buffer rows (map_layout_fg, the window plane in battle). */
#define FG_MESSAGE_TEXT        0xFFFF2C0Au
#define FG_PANEL_TEXT          0xFFFF2A0Au
#define FG_PANEL               0xFFFF2A08u
#define BUF_NAMES              0xFFFF9CA0u
#define BUF_NAMES_FRAME        0xFFFF9A80u

void BattleTargetCursorsClear(void);            /* loc_C9C2 */
void BattleTargetCursorsShow(void);             /* loc_C9E6 */

static uint16_t routine(void)            { return ram_u16(RAM_GAME_GENERAL_ROUTINE); }
static void     set_routine(uint16_t r)  { ram_w16(RAM_GAME_GENERAL_ROUTINE, r); }
static void     next(void)               { set_routine((uint16_t)(routine() + 4)); }
static uint8_t  pressed(void)            { return ram_u8(RAM_JOYPAD_PRESSED_1); }
static uint16_t members(void)            { return ram_u16(RAM_PARTY_MEMBERS_NUM); }

/* ---- screen ---------------------------------------------------------------- */

/* loc_D218: a layout made of runs of identical rows:
 * {width - 1, repeats - 1, groups - 1} then for each group one row of
 * words, written `repeats` times. */
static uint32_t copy_row_runs(uint32_t src, uint32_t dst)
{
    int w = bus_read16(src) , rep = bus_read16(src + 2), groups = bus_read16(src + 4);
    src += 6;
    for (int g = 0; g < groups; g++) {
        uint32_t row = src;
        for (int r = 0; r < rep; r++) {
            row = src;
            for (int i = 0; i < w; i++, row += 2, dst += 2)
                ram_w16(dst, bus_read16(row));
        }
        src = row;
    }
    return dst;
}

/* loc_D23E: uploads plane A, plane B, the horizontal scroll table and the
 * vertical scroll columns through the VBlank queue. */
static void upload_planes(void)
{
    dma_queue_add_vram(RAM_MAP_LAYOUT_FG, 0x00000003u, 0xE00);
    dma_queue_add_vram(RAM_MAP_LAYOUT_BG, 0x20000003u, 0xE00);
    dma_queue_add_vram(0xFFFF2E00u, 0x2C000002u, 0x400);
    dma_queue_add(0xFFFF4000u, 0x70C6u, 0, 0x50);
}

/* loc_D27E: just the scroll table. */
static void upload_hscroll(void) { dma_queue_add_vram(0xFFFF2E00u, 0x2C000002u, 0x400); }

/* loc_D17C: clears plane A, loads the battle interface art and draws the
 * background into plane B. */
static void draw_background(void)
{
    for (uint32_t a = 0; a < 0x2400; a += 4)
        ram_w32(RAM_MAP_LAYOUT_FG + a, 0);
    if (ram_btst(BF, BF_SCRIPTED))
        for (int i = 0; i < 20; i++)
            ram_w16(0xFFFF2E00u + (uint32_t)i * 0x20, 0xFFC0);

    static uint8_t art[0x8000];
    uint32_t n = scene_nemesis_decode(ART_BATTLE_UI, art, sizeof(art));
    vdp_vram_write_bytes(0x2000, art, (int)n);

    uint32_t idx = BATTLE_BACKGROUNDS + ram_u16(RAM_BATTLE_BG);
    uint32_t a = BATTLE_BG_LAYOUTS + bus_read8(idx);
    uint32_t b = BATTLE_BG_LAYOUTS + bus_read8(idx + 1);
    a += bus_read16(a);
    b += bus_read16(b);
    uint32_t dst = copy_row_runs(a, RAM_MAP_LAYOUT_BG);
    for (int i = 0; i < 0x30 * 8; i += 4, dst += 4)
        ram_w32(dst, 0);
    copy_row_runs(b, dst);
    upload_planes();
}

/* Battle_DoScroll: the background layers drift sideways, each band of 8
 * lines at its own speed (BattleScrollValuesTbl, by background). */
void Battle_DoScroll(void)
{
    unsigned bg = ram_u16(RAM_BATTLE_BG) >> 2;
    uint32_t t = BATTLE_SCROLL_TABLE + bg * 2;
    t += bus_read16(t);
    uint32_t a = 0xFFFF2E02u;
    for (int i = 0; i < 0x1C; i++, a += 0x20) {
        int speed = Tweaks_BattleScroll(bg, i, (int8_t)bus_read8(t++));
        int32_t step = speed * 0x1000;   /* 1/16 pixels, as 16.16 */
        /* plane B's scroll word, with a fraction in the word after it */
        uint32_t v = ram_u32(a) + (uint32_t)step;
        ram_w32(a, v & 0x01FFFFFFu);
    }
    upload_hscroll();
}

/* LoadEnemyFrontRow / LoadEnemyBackRow */
static uint32_t enemy_data(unsigned kind, bool back)
{
    return back ? ENEMY_DATA_BACK + kind * 36u : ENEMY_DATA_FRONT + kind * 30u;
}

/* loc_D4C4 / loc_D4B2: one enemy object. */
static void spawn_enemy(uint32_t o, uint32_t data, uint32_t name, unsigned group,
                        unsigned position, unsigned index, bool back)
{
    ram_w32(o, 0);
    ram_w8(o, 0xC0);
    if (back) {
        ram_w32(o + 0x38, bus_read32(data + 0x1E));
        ram_w8(o + EN_COLS, bus_read8(data + 0x22));
        ram_w8(o + EN_ROWS, bus_read8(data + 0x23));
    }
    ram_w32(o + EN_NAME, name);
    uint32_t obj = ENEMY_OBJECTS + bus_read16(data + 6);
    obj += (uint32_t)(int32_t)(int16_t)bus_read16(obj);   /* backwards offsets */
    ram_w32(o + OBJ_UPDATE_ADDR, obj);
    ram_w16(o + OBJ_FRAME_COUNTER, (uint16_t)group);
    ram_w32(o + OBJ_MAPPINGS, bus_read32(data));
    ram_w16(o + OBJ_ART_TILE, bus_read16(data + 4));
    ram_w8(o + EN_PLANE, back ? 1 : 0);
    ram_w8(o + EN_GROUP, (uint8_t)group);
    ram_w8(o + 0x2C, (uint8_t)position);
    ram_w8(o + 0x2D, (uint8_t)index);
    if (ram_u8(B_FORMATION + 6) == 0x75)   /* EnemyID_Lyle: his HP is Lyle's own */
    {
        uint16_t hp = ram_u16(RAM_CHAR_STATS + 0x1AE);
        if (Rando_People()) {   /* slot 3 is anyone's: he is a match for Rhys, or as he joins */
            hp = ram_u16(RAM_CHAR_STATS + CH_MAX_HP);
            hp = hp < 75 ? 75 : hp;
        }
        ram_w16(o + EN_HP, hp);
    }
    else
        ram_w16(o + EN_HP, bus_read16(data + ED_MAX_HP));
    ram_w8(o + 0x24, bus_read8(data + 0x14));
    ram_w16(o + 0x30, bus_read16(data + ED_POWER));
    ram_w32(B_EXPERIENCE, ram_u32(B_EXPERIENCE) + bus_read16(data + ED_EXP));
    ram_w32(B_MESETA, ram_u32(B_MESETA) + bus_read16(data + ED_MESETA));
    ram_w32(o + EN_DATA, data);
    ram_w8(o + 0x25, 0);
}

/* loc_5AC2: before scripted battle 0, Rhys fights alone, healed. */
#define RAM_SAVED_STATS_OFFSETS 0xFFFFD144u

static uint16_t s_members_before;   /* the port, with people shuffled: any number */

static void scripted_setup(void)
{
    if (ram_u16(B_SCRIPTED_INDEX) >> 2 != 0)
        return;
    s_members_before = ram_u16(RAM_PARTY_MEMBERS_NUM);
    ram_w16(RAM_PARTY_MEMBERS_NUM, 0);
    ram_w16(RAM_CHAR_STATS + CH_HP, ram_u16(RAM_CHAR_STATS + CH_MAX_HP));
    ram_bclr(RAM_CHAR_STATS + CH_STATUS, 7);
    ram_bclr(RAM_CHAR_STATS + CH_STATUS, 6);
    for (uint32_t i = 1; i <= (Rando_People() ? 4u : 3u); i++)
        ram_w16(RAM_CHAR_STATS + i * 0x80, 0);
    for (uint32_t i = 0; i < 10; i += 2) {
        ram_w16(RAM_SAVED_STATS_OFFSETS + i, ram_u16(RAM_CHAR_STATS_OFFSETS + i));
        ram_w16(RAM_CHAR_STATS_OFFSETS + i, (uint16_t)(0x80 + i * 0x40));
    }
    if (!Rando_People())
        ram_w16(RAM_CHAR_STATS_INDEXES, 8);   /* (the original writes 0, 2, 4, 6, 8 to the same word) */
}

/* loc_5B5C: after it, the party of three is back, all healed. */
static void scripted_aftermath(void)
{
    if (ram_u16(B_SCRIPTED_INDEX) >> 2 != 0)
        return;
    ram_w16(RAM_PARTY_MEMBERS_NUM, Rando_People() ? s_members_before : 2);
    for (uint32_t i = 0; i < (Rando_People() ? s_members_before + 1u : 4u); i++) {
        uint32_t c = RAM_CHAR_STATS + i * 0x80;
        ram_w16(c, 0xC000);
        ram_w16(c + CH_HP, ram_u16(c + CH_MAX_HP));
        ram_w16(c + CH_TP, ram_u16(c + CH_MAX_TP));
    }
    for (uint32_t i = 0; i < 10; i += 2)
        ram_w16(RAM_CHAR_STATS_OFFSETS + i, ram_u16(RAM_SAVED_STATS_OFFSETS + i));
}

/* loc_D2CA: picks the formation for the leader's position on the map (or
 * the scripted one), creates the enemy objects and loads the palettes. */
static void load_enemies(void)
{
    if (ram_btst(BF, BF_SCRIPTED)) {
        uint32_t p = SCRIPTED_FORMATIONS + ram_u16(B_SCRIPTED_INDEX);
        for (int i = 0; i < 8; i++)
            ram_w8(B_FORMATION + (uint32_t)i, bus_read8(p + (uint32_t)i));
        ram_w8(B_ENEMIES_LEFT, bus_read8(p + 8));
        ram_w8(B_CURSOR, bus_read8(p + 9));
        scripted_setup();
    } else {
        uint32_t a = bus_read32(ENEMY_FORMATIONS + (uint32_t)ram_u16(RAM_GENERATION_INDEX) * 4);
        a += ram_u16(B_SCENE);
        a += bus_read16(a);
        uint16_t x = (uint16_t)((ram_u16(RAM_PRIMARY_OBJ_TABLE + OBJ_X_POS) - 0x80) >> 8);
        uint16_t y = (uint16_t)((ram_u16(RAM_PRIMARY_OBJ_TABLE + OBJ_Y_POS) - 0x80) >> 8);
        uint16_t w = (uint16_t)(ram_u16(0xFFFFD208u) >> 3);
        a += (uint32_t)(uint16_t)((uint16_t)(y * w) + x) * 2;
        a += bus_read16(a);
        unsigned g1 = bus_read8(a + (UpdateRNGSeed() & 7));
        unsigned g2 = bus_read8(a + (UpdateRNGSeed() & 7));
        uint32_t groups = ENEMY_GROUPS + (uint32_t)ram_u16(RAM_GENERATION_INDEX) * 2;
        groups += bus_read16(groups);
        uint32_t p1 = groups + g1 * 4, p2 = groups + g2 * 4;
        unsigned total = 0;
        ram_w8(B_FORMATION + 0, bus_read8(p1 + 0));
        ram_w8(B_FORMATION + 1, bus_read8(p1 + 1));
        total += bus_read8(p1 + 1);
        ram_w8(B_FORMATION + 4, bus_read8(p1 + 2));
        ram_w8(B_FORMATION + 5, bus_read8(p1 + 3));
        total += bus_read8(p1 + 3);
        ram_w8(B_FORMATION + 2, bus_read8(p2 + 0));
        ram_w8(B_FORMATION + 3, bus_read8(p2 + 1));
        total += bus_read8(p2 + 1);
        ram_w8(B_FORMATION + 6, bus_read8(p2 + 2));
        ram_w8(B_FORMATION + 7, bus_read8(p2 + 3));
        total += bus_read8(p2 + 3);
        total &= 0xFF;
        if (total == 0) {
            total = 1;
            ram_w8(B_FORMATION + 1, 1);
        }
        ram_w8(B_ENEMIES_LEFT, (uint8_t)total);
        ram_w8(B_CURSOR, (uint8_t)total);
    }

    /* loc_D3C6: two front groups (sprites), two back groups (plane A). */
    uint32_t o = RAM_TERTIARY_OBJ_TABLE;
    unsigned position = 0;
    for (unsigned g = 0; g < 4; g++) {
        bool back = g >= 2;
        unsigned kind = ram_u8(B_FORMATION + g * 2);
        unsigned count = ram_u8(B_FORMATION + g * 2 + 1);
        uint32_t names = RAM_CHAR_NAME_SAVED + g * 4;
        ram_w32(names + 0x20, count);
        if (!count)
            continue;
        uint32_t data = enemy_data(kind, back);
        uint32_t name = ENEMY_NAMES + bus_read16(data + ED_NAME);
        ram_w32(names, name);
        for (unsigned i = 0; i < count; i++, o += OBJ_SIZE, position++)
            spawn_enemy(o, data, name, g, position, i, back);
    }
    ram_w16(RAM_ENEMIES_ALIVE, 0);
    RunTertiaryObjs();

    /* Palettes: interface colours on top of the enemy palettes, then the
     * background's. */
    uint32_t pidx = BATTLE_BG_PALETTES_IDX + ram_u16(RAM_BATTLE_BG);
    uint32_t pa = BATTLE_BG_PALETTES + bus_read8(pidx);
    uint32_t pb = BATTLE_BG_PALETTES + bus_read8(pidx + 1);
    uint32_t d = RAM_PALETTE_LIST;
    ram_w16(d, bus_read16(pa));
    ram_w16(d + 2, bus_read16(BATTLE_UI_PALETTE));
    ram_w32(d + 4, bus_read32(BATTLE_UI_PALETTE + 2));
    ram_w32(d + 0x20, bus_read32(BATTLE_UI_PALETTE + 6));
    ram_w32(d + 0x24, bus_read32(BATTLE_UI_PALETTE + 10));
    ram_w32(d + 0x40, bus_read32(pa));
    ram_w32(d + 0x44, bus_read32(pa + 4));
    ram_w32(d + 0x60, bus_read32(pb));
    ram_w32(d + 0x64, bus_read32(pb + 4));
    CopyTargetPaletteTable(RAM_PALETTE_LIST, 0, 0x40);
}

/* The interface colours back (after the screen flashed). */
static void restore_ui_palette(void)
{
    ram_w16(0xFFFFDC02u, bus_read16(BATTLE_UI_PALETTE));
    ram_w32(0xFFFFDC04u, bus_read32(BATTLE_UI_PALETTE + 2));
    ram_w32(0xFFFFDC20u, bus_read32(BATTLE_UI_PALETTE + 6));
    ram_w32(0xFFFFDC24u, bus_read32(BATTLE_UI_PALETTE + 10));
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, GSF2_UPDATE_CRAM);
}

/* ProcessFadeIn in the disasm: everything fades to white. */
void FadeToWhite(void)
{
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_SCENE_LOADING);
    ram_bset(RAM_GLOBAL_STATUS_FLAGS, GSF_FADE_OUT);
    for (int step = 0; step < 7; step++) {
        for (int f = 0; f < 4; f++)
            WaitVBlankAndGamePause();
        for (uint32_t i = 0; i < 0xC0; i++) {
            uint8_t v = ram_u8(RAM_PALETTE_COMPONENTS + i);
            if (v < 0x0E)
                ram_w8(RAM_PALETTE_COMPONENTS + i, (uint8_t)(v + 2));
        }
        MoveToMainPaletteTable();
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, GSF2_UPDATE_CRAM);
    }
    ram_bclr(RAM_GLOBAL_STATUS_FLAGS, GSF_FADE_OUT);
    WaitVBlankAndGamePause();
}

/* loc_81BE: from white down to the battle's colours, the background
 * drifting meanwhile. */
void FadeFromWhite(void)
{
    for (int step = 0; step < 7; step++) {
        for (int f = 0; f < 4; f++) {
            WaitVBlankAndGamePause();
            if (ram_btst(RAM_PRIMARY_OBJ_TABLE, 1))
                Battle_DoScroll();
        }
        for (uint32_t i = 0; i < 0xC0; i++) {
            uint8_t v = ram_u8(RAM_PALETTE_COMPONENTS + i);
            if (v != ram_u8(RAM_PALETTE_TARGET + i))
                ram_w8(RAM_PALETTE_COMPONENTS + i, (uint8_t)(v - 2));
        }
        MoveToMainPaletteTable();
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, GSF2_UPDATE_CRAM);
    }
    ram_bclr(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_SCENE_LOADING);
    WaitVBlankAndGamePause();
}

/* ---- windows ---------------------------------------------------------------- */

/* loc_FF68: the battle message window's attributes. */
static void message_window_attributes(uint32_t table)
{
    Win_LoadAttributes(table);
    Win_SetPosition();
    ram_w8(B_CURSOR2, (uint8_t)ram_u16(WV_WIDTH));
    ram_w8(B_CURSOR, 0);
}

#define WIN_BATTLE_PANEL 0x010202u   /* loc_10202 */
#define WIN_BATTLE_LINE  0x01021Au   /* loc_1021A */

/* loc_FF30: uploads the battle panel. */
static void panel_upload(void)
{
    message_window_attributes(WIN_BATTLE_PANEL);
    Win_UploadRows(ram_u32(WV_LAYOUT_PTR));
}

/* loc_FF0A: writes a message into the panel and uploads it. */
static void panel_message(uint32_t text, uint32_t dest)
{
    message_window_attributes(WIN_BATTLE_PANEL);
    Win_SetupText(text, dest, 0x8000);
    Win_UploadRows(ram_u32(WV_LAYOUT_PTR));
}

/* loc_FF5E: one line of text (names in lists). */
static void panel_line(uint32_t text, uint32_t dest)
{
    message_window_attributes(WIN_BATTLE_LINE);
    Win_SetupText(text, dest, 0x8000);
}

/* loc_E92C: wait for a button before going on. */
static void wait_button(void)
{
    ram_w16(B_SAVED_ROUTINE, routine());
    set_routine(0x188);
}

/* loc_E952: wait for the message timer (or a button). */
static void wait_message(void)
{
    ram_w16(B_SAVED_ROUTINE, routine());
    ram_w8(RAM_MSG_TIMER, Tweaks_MessageFrames(ram_u8(RAM_MSG_TIMER_SAVED)));
    set_routine(0x18C);
}

/* loc_CF52: blanks the party panel. */
static void panel_clear(void)
{
    uint32_t a = FG_PANEL;
    for (int r = 0; r < 6; r++, a += 0x80)
        for (int i = 0; i < 13; i++)
            ram_w32(a + (uint32_t)i * 4, 0x801F801Fu);
}

/* Battle_WriteCharStats: name, HP and TP of member `who` in column `col`. */
static void write_char_stats(unsigned who, unsigned col)
{
    uint32_t c = RAM_CHAR_STATS + who * 0x80;
    uint32_t off = col * 10;
    ram_w16(WV_CHARS_PER_LINE, 4);
    ram_w16(WV_WIDTH, 0x80);
    Win_SetupText(c + CH_NAME, 0xFFFF2A0Cu + off, 0x8000);
    uint32_t a = 0xFFFF2B0Eu + off;
    uint16_t hp = ram_u16(c + CH_HP);
    if (hp && ram_btst(c + CH_STATUS, 6))
        ram_w16(a - 0xFC, 0x8050);   /* poisoned */
    Win_DrawNumber(a, hp > 999 ? 999 : hp, 3, 0x8000);
    a += 0x80;
    uint16_t tp = (ram_u8(c + CH_ID_MASK) & TECH_USERS_MASK) ? ram_u16(c + CH_TP) : 0;
    Win_DrawNumber(a, tp > 999 ? 999 : tp, 3, 0x8000);
}

/* loc_CF72: the panel for every member, then the HP / TP labels. */
static void panel_party(void)
{
    for (int i = members(); i >= 0; i--)
        write_char_stats((unsigned)i, (unsigned)i);
    ram_w32(0xFFFF2B08u, 0x80908093u);
    ram_w32(0xFFFF2B88u, 0x80948093u);
}

/* loc_D64C: draws one panel piece {row offset, counter, frames, w - 1, h - 1,
 * frame offsets...} into the window rows, animated by the counters at
 * $FFFFD308. */
static void draw_piece(uint32_t p, uint32_t dest, uint16_t stride)
{
    dest += bus_read16(p);
    p += 2;
    unsigned counter = bus_read8(p), frames = bus_read8(p + 1);
    p += 2;
    uint32_t cnt = 0xFFFFD308u + counter;
    unsigned f = ram_u8(cnt);
    if (f >= frames) {
        f = 0;
        ram_w8(cnt, 0);
    }
    int w = bus_read8(p), h = bus_read8(p + 1);
    p += 2;
    p += f * 2;
    p += bus_read16(p);
    for (int r = 0; r <= h; r++, dest += stride)
        for (int i = 0; i <= w; i++, p += 2)
            ram_w16(dest + (uint32_t)i * 2, bus_read16(p));
}

static void clear_piece_counters(void)
{
    ram_w32(0xFFFFD308u, 0);
    ram_w32(0xFFFFD30Cu, 0);
    ram_w16(0xFFFFD310u, 0);
}

/* loc_D622 / loc_D62A: the command panels (a list of pieces). */
static void draw_pieces(uint32_t list)
{
    clear_piece_counters();
    int n = bus_read16(list);
    uint32_t p = list + 2;
    for (int i = 0; i <= n; i++, p += 2)
        draw_piece(p + bus_read16(p), 0xFFFF29BEu, 0x80);
}
static void draw_command_panel(void)   { draw_pieces(BATTLE_COMMAND_ART); }
static void draw_command_panel_2(void) { draw_pieces(BATTLE_COMMAND_ART_2); }

/* loc_D71E: uploads the panel rows. */
static void command_panel_upload(void) { Win_UploadRows(ram_u32(WV_LAYOUT_PTR)); }

/* loc_D6D0: the cursor piece of command `index` (4 more in the member menu). */
static void draw_command_cursor(unsigned index)
{
    uint32_t p = BATTLE_COMMAND_CURSOR + index * 2;
    p += bus_read16(p);
    draw_piece(p, 0xFFFF29BEu, 0x80);
    command_panel_upload();
}

static unsigned command_index(unsigned member_menu_routine)
{
    unsigned i = ram_u8(B_CURSOR);
    if (routine() == member_menu_routine)
        i += 4;
    return i;
}

/* loc_D692: the frame around the commands, then the cursor. */
static void command_frame(void)
{
    draw_piece(BATTLE_FRAME_ART, 0xFFFF29BEu, 0x80);
    clear_piece_counters();
    draw_command_cursor(command_index(0x58));
}

/* loc_D6B8: cursor blink step. */
static void command_blink(void)
{
    unsigned i = command_index(0x54);
    uint32_t c = 0xFFFFD309u + i;
    ram_w8(c, (uint8_t)(ram_u8(c) + 1));
    draw_command_cursor(i);
}

/* loc_D6E2: cursor moved: reset its blink. */
static void command_cursor_moved(void)
{
    unsigned i = command_index(0x54);
    ram_w8(0xFFFFD309u + i, 0);
    draw_command_cursor(i);
}

/* loc_D598 / loc_D56C / loc_D57C / loc_D58A: highlight (palette bit) of the
 * member's column in the party panel: off, toggle, on. */
static void member_highlight(int op)
{
    uint32_t a = bus_read32(BATTLE_PANEL_PTRS + (uint32_t)ram_u8(B_MEMBER) * 4);
    for (uint32_t o = 0x80; o <= 0x84; o += 4) {
        uint32_t v = ram_u32(a + o);
        v = op < 0 ? (v & ~0x20002000u) : op == 0 ? (v ^ 0x20002000u) : (v | 0x20002000u);
        ram_w32(a + o, v);
    }
}

/* ---- the turn order ---------------------------------------------------------- */

/* loc_E9E6: the party's strength. */
static void add_party_power(uint32_t list)
{
    int n = ram_u16(list) / 2;
    for (int i = 0; i < n; i++) {
        uint32_t c = 0xFFFF0000u | ram_u16(list + 2 + (uint32_t)i * 2);
        uint32_t v = (uint32_t)(uint16_t)(ram_u16(c + CH_ATTACK) + ram_u16(c + CH_DEFENSE));
        v *= ram_u16(c + CH_HP);
        uint16_t max = ram_u16(c + CH_MAX_HP);
        v = max ? (uint16_t)(v / max) : 0;
        uint32_t sum = ram_u16(RAM_PARTY_POWER) + v;
        ram_w16(RAM_PARTY_POWER, sum > 0xFFFF ? 0xFFFF : (uint16_t)sum);
    }
}

/* loc_EA14: the enemies' strength. */
static void add_enemy_power(void)
{
    int n = ram_u16(RAM_ENEMY_LIST) / 2;
    for (int i = 0; i < n; i++) {
        uint32_t e = 0xFFFF0000u | ram_u16(RAM_ENEMY_LIST + 2 + (uint32_t)i * 2);
        uint32_t data = ram_u32(e + EN_DATA);
        uint32_t v = (uint32_t)bus_read16(data + ED_POWER) * ram_u16(e + EN_HP);
        uint16_t max = bus_read16(data + ED_MAX_HP);
        v = max ? (uint16_t)(v / max) : 0;
        uint32_t sum = ram_u16(RAM_ENEMY_POWER) + v;
        ram_w16(RAM_ENEMY_POWER, sum > 0xFFFF ? 0xFFFF : (uint16_t)sum);
    }
}

/* loc_E9B0: everyone in `list` gets a turn entry {address, side, speed}. */
static void add_turns(uint32_t list, uint8_t side, uint32_t *out)
{
    int n = ram_u16(list) / 2;
    ram_w16(RAM_TURN_DATA, (uint16_t)(ram_u16(RAM_TURN_DATA) + n * 4));
    for (int i = 0; i < n; i++) {
        uint32_t f = 0xFFFF0000u | ram_u16(list + 2 + (uint32_t)i * 2);
        unsigned s = (UpdateRNGSeed() & 0x7F) + ram_u8(f + CH_SPEED);
        if (s > 255) s = 255;
        if (side != 8) {
            s += ram_u8(f + CH_SPEED_MOD);
            if (s > 255) s = 255;
        }
        ram_w16(*out, (uint16_t)f);
        ram_w8(*out + 2, side);
        ram_w8(*out + 3, (uint8_t)s);
        *out += 4;
    }
}

/* loc_EA42: battle music by how the two sides compare. */
static void pick_battle_music(void)
{
    if (ram_btst(RAM_D008, 1))
        return;
    uint32_t party = ram_u16(RAM_PARTY_POWER), enemies = (uint32_t)ram_u16(RAM_ENEMY_POWER) * 4;
    unsigned i = 0;
    for (int k = 0; k < 4 && party < enemies; k++) {
        party *= 2;
        i += 2;
    }
    UpdateSoundQueue((uint8_t)bus_read16(BATTLE_MUSIC_BY_ODDS + i));
}

/* ---- targets (loc_107BE and the lists it builds) ---------------------------------- */

static void targets_clear(void) { ram_w16(RAM_TARGETS, 0); }
static void target_add(uint16_t who)
{
    uint16_t n = (uint16_t)(ram_u16(RAM_TARGETS) + 2);
    ram_w16(RAM_TARGETS, n);
    ram_w16(RAM_TARGETS + n, who);
}

/* loc_10942: the first living member stands for "the party". */
static void targets_party_as_one(void)
{
    targets_clear();
    for (unsigned i = 0; i <= members(); i++)
        if (!ram_btst(RAM_CHAR_STATS + i * 0x80 + CH_STATUS, 7)) {
            ram_w16(RAM_TARGETS + 2, 0xC000);
            ram_w16(RAM_TARGETS, 2);
            return;
        }
}

/* loc_1096E: member `n` (wrapping). */
static uint16_t targets_member(uint16_t n)
{
    if (n > members())
        n = 0;
    ram_w16(RAM_TARGETS, 2);
    ram_w16(RAM_TARGETS + 2, (uint16_t)(0xC080 + n * 0x80));
    return n;
}

/* loc_1098C: every living member, last first. */
static void targets_living_members(void)
{
    targets_clear();
    for (int i = members(); i >= 0; i--) {
        uint32_t c = RAM_CHAR_STATS + (uint32_t)i * 0x80;
        if (!ram_btst(c + CH_STATUS, 7))
            target_add((uint16_t)c);
    }
}

/* loc_10A70: every enemy whose bit is in `mask`, highest position first. */
static void targets_enemies(uint16_t mask)
{
    for (int p = 11; p >= 0; p--)
        if (mask & (1u << p))
            target_add(ram_u16(RAM_ENEMY_SLOTS + (uint32_t)p * 2));
}

/* loc_109DE / loc_10A0A: one enemy at position `n` (the first form only
 * allows the front of each row when the row in front is still there). */
static void targets_one_enemy(uint16_t n, bool front_only)
{
    targets_clear();
    uint16_t alive = ram_u16(RAM_ENEMIES_ALIVE);
    if (front_only) {
        if (!alive)
            return;
        if (alive & 7)
            alive &= 0xE3F;
        if (alive & 0x38)
            alive &= 0x1FF;
    }
    if (alive & (1u << n)) {
        ram_w16(RAM_TARGETS + 2, ram_u16(RAM_ENEMY_SLOTS + (uint32_t)n * 2));
        ram_w16(RAM_TARGETS, 2);
    }
}

/* loc_107BE: builds the target list for target code `code` (weapon data +7,
 * technique data +9: even numbers), starting from choice `n`; returns the
 * choice used ($FFFFD11A, -1 if nothing). */
static int16_t pick_targets(unsigned code, uint16_t n)
{
    int16_t r = 0;
    switch (code / 2) {
    case 0:   /* nobody */
        r = -1;
        break;
    case 1: case 3: {   /* one member */
        int tries = members() + 1;
        r = -1;
        for (int i = 0; i < tries; i++) {
            n = targets_member(n);
            if (ram_u16(RAM_TARGETS)) { r = (int16_t)n; break; }
            if (++n > members()) n = 0;
        }
        break;
    }
    case 2:   /* the whole party */
        targets_living_members();
        r = ram_u16(RAM_TARGETS) ? 0 : -1;
        break;
    case 4: case 5: {   /* one enemy */
        r = -1;
        for (int i = 0; i < 12; i++) {
            targets_one_enemy(n, code / 2 == 4);
            if (ram_u16(RAM_TARGETS)) { r = (int16_t)n; break; }
            if (++n > 11) n = 0;
        }
        break;
    }
    case 6: case 7: {   /* a row of enemies (front/back, or left/right) */
        uint16_t m = code / 2 == 6 ? 0x3F : 0x1C7;
        r = -1;
        n &= 1;
        for (int k = 0; k < 2; k++, n ^= 1) {
            targets_clear();
            uint16_t mask = (n & 1) ? (uint16_t)~m : m;
            targets_enemies((uint16_t)(ram_u16(RAM_ENEMIES_ALIVE) & mask));
            if (ram_u16(RAM_TARGETS)) { r = (int16_t)n; break; }
        }
        break;
    }
    case 8:   /* every enemy */
        targets_clear();
        targets_enemies(ram_u16(RAM_ENEMIES_ALIVE));
        r = ram_u16(RAM_TARGETS) ? 0 : -1;
        break;
    case 9:   /* the party as one */
        targets_party_as_one();
        r = ram_u16(RAM_TARGETS) ? 0 : -1;
        break;
    default:
        r = -1;
        break;
    }
    ram_w16(RAM_TARGET_RESULT, (uint16_t)r);
    /* The original hands back the choice (d1); the types without a choice
     * leave it as it was, even when there is nobody to target. */
    switch (code / 2) {
    case 0: case 2: case 8: case 9:
        return (int16_t)n;
    default:
        return r;
    }
}

static bool targets_found(void) { return (int16_t)ram_u16(RAM_TARGET_RESULT) >= 0; }

/* loc_107AA: the target type of the weapon or item at InventoryData offset `item`. */
static unsigned item_target_type(uint16_t item)
{
    ram_w32(B_ACTION_DATA, ADDR_InventoryData + item);
    return bus_read8(ADDR_InventoryData + item + 7);
}

/* ---- damage ------------------------------------------------------------------- */

/* Character_CalcAttackDamage */
static void character_attack_damage(void)
{
    uint32_t rng = UpdateRNGSeed();
    uint32_t c = 0xFFFF0000u | ram_u16(B_ACTOR);
    uint32_t e = 0xFFFF0000u | ram_u16(B_TARGET);
    uint32_t w = ram_u32(B_ACTION_DATA);
    uint16_t power = (uint16_t)(bus_read8(w + 8) + ram_u16(c + CH_ATTACK_MOD));
    if (bus_read8(w + 0xF) & 0x10) {   /* guns: fixed damage */
        uint32_t extra = ((uint32_t)power * (rng & 0x1F)) >> 8;
        ram_w16(B_DAMAGE, (uint16_t)(power + extra));
        return;
    }
    uint32_t base = (uint16_t)(ram_u16(c + CH_ATTACK) - ram_u16(c + 0x5C) + 30);
    uint32_t total = (uint16_t)base * (uint32_t)power;
    uint16_t def = (uint16_t)(bus_read16(ram_u32(e + EN_DATA) + ED_DEFENSE) + 30);
    uint16_t d = (uint16_t)(total / def);
    d = (uint16_t)(d + (((uint32_t)d * (rng & 0x3F)) >> 8));
    ram_w16(B_DAMAGE, d);
}

/* Enemy_CalcAttackDamage */
static void enemy_attack_damage(void)
{
    uint32_t rng = UpdateRNGSeed() & 0x3F;
    uint32_t e = 0xFFFF0000u | ram_u16(B_ACTOR);
    uint32_t c = 0xFFFF0000u | ram_u16(B_TARGET);
    uint16_t power = bus_read16(ram_u32(e + EN_DATA) + ED_ATTACK);
    uint32_t total = (uint32_t)(uint16_t)(power + 30) * power;
    uint16_t def = (uint16_t)(ram_u16(c + CH_DEFENSE) + ram_u16(c + CH_DEFENSE_MOD) + 30);
    uint16_t d = (uint16_t)(total / def);
    d = (uint16_t)(d + (((uint32_t)d * rng) >> 8));
    d = (uint16_t)(d >> ram_u16(c + CH_DEFENDING));
    ram_w16(B_DAMAGE, d);
}

/* ---- routines -------------------------------------------------------------------- */

static void clear_turn_lists(void)
{
    ram_w16(RAM_ENEMY_LIST, 0);
    ram_w16(RAM_ENEMY_COUNT, 0);
    ram_w16(RAM_PARTY_LIST, 0);
    ram_w16(RAM_PARTY_LIST_2, 0);
}

/* $C: Battle_SetAttackPriority */
static void r_attack_priority(void);
/* $18: Battle_SetupRegular */
static void r_setup_regular(void)
{
    clear_turn_lists();
    ram_w8(B_ESCAPE, 0xFF);
    ram_bset(BF, BF_JOIN_ENEMIES);
    ram_bset(BF, BF_JOIN_LIST1);
    ram_bset(BF, BF_JOIN_LIST2);
    set_routine(0x1C);
}

static void r_attack_priority(void)
{
    if (ram_btst(BF, BF_SCRIPTED) || ram_btst(RAM_D008, 1)) {
        r_setup_regular();
        return;
    }
    ram_bclr(RAM_D009, 7);
    int8_t r = (int8_t)((UpdateRNGSeed() & 7) - 1);
    if (r < 0) {   /* Battle_SetupPreempStrike */
        clear_turn_lists();
        ram_bset(BF, BF_JOIN_LIST1);
        ram_bset(BF, BF_JOIN_LIST2);
        ram_bset(RAM_D009, 7);
        set_routine((uint16_t)(routine() + 8));
    } else if (r == 0) {   /* Battle_SetupAmbush */
        clear_turn_lists();
        ram_w8(B_ESCAPE, 0xFF);
        ram_bset(BF, BF_JOIN_ENEMIES);
        next();
    } else {
        r_setup_regular();
    }
}

/* $170: Battle_SetupAmbush (after a failed escape) */
static void r_setup_ambush(void)
{
    clear_turn_lists();
    ram_w8(B_ESCAPE, 0xFF);
    ram_bset(BF, BF_JOIN_ENEMIES);
    next();
}

/* $10: Battle_Ambushed */
static void r_ambushed(void)
{
    ram_w32(RAM_CHAR_NAME_SAVED, PARTY_NAME);
    panel_message(TXT_AMBUSHED, FG_MESSAGE_TEXT);
    /* falls into $174 */
    ram_bclr(BF, BF_JOIN_ENEMIES);
    set_routine(0x190);
    wait_message();
}

/* $174 */
static void r_enemies_only(void)
{
    ram_bclr(BF, BF_JOIN_ENEMIES);
    set_routine(0x190);
    wait_message();
}

/* $14: Battle_PreempStrike */
static void r_struck_first(void)
{
    ram_bclr(BF, BF_JOIN_LIST1);
    ram_bclr(BF, BF_JOIN_LIST2);
    set_routine(0x20);
    ram_w32(RAM_CHAR_NAME_SAVED, PARTY_NAME);
    panel_message(TXT_STRUCK_FIRST, FG_MESSAGE_TEXT);
    wait_message();
}

/* $1C: everyone has registered: on to the menu, or the battle is over. */
static void r_after_join(void)
{
    ram_bclr(BF, BF_JOIN_ENEMIES);
    ram_bclr(BF, BF_JOIN_LIST1);
    ram_bclr(BF, BF_JOIN_LIST2);
    if (!ram_u16(RAM_ENEMY_LIST)) {
        set_routine(0x258);   /* no enemies left: victory */
        return;
    }
    if (!(ram_u16(RAM_PARTY_LIST) + ram_u16(RAM_PARTY_LIST_2))) {
        set_routine(0x318);   /* nobody left standing */
        return;
    }
    next();
    wait_message();
}

/* $20: the main command menu. */
static void r_open_menu(void)
{
    panel_clear();
    panel_party();
    draw_command_panel();
    ram_w8(B_CURSOR, ram_u8(B_COMMAND));
    ram_w8(B_CURSOR2, 0);
    set_routine(0x24);
    panel_upload();
    ram_w8(B_COMMAND, 1);
    ram_w8(B_CURSOR, ram_u8(B_COMMAND));
}

/* $24 / $54: Battle_PickMainCommands (the 2 x 2 grid of commands). */
static void r_pick_command(void)
{
    if (ram_btst(BF, BF_AUTO)) {
        ram_w8(B_CURSOR, 0);
        ram_w8(B_COMMAND, 0);
        next();
        command_frame();
        return;
    }
    uint8_t k = pressed();
    if (k) {
        if (k & 0x20) {   /* C */
            PlaySelectionSound();
            ram_w8(B_COMMAND, ram_u8(B_CURSOR));
            next();
            command_frame();
            return;
        }
        if ((k & 0x10) && routine() == 0x54) {   /* B in a member's menu */
            set_routine(0x20);
            return;
        }
        uint8_t c = ram_u8(B_CURSOR), n = c;
        if ((k & c) & 0x01)                         n &= (uint8_t)~1;   /* up, on the bottom row */
        else if ((k & (uint8_t)~(c << 1)) & 0x02)   n |= 1;             /* down, on the top row */
        else if ((k & (uint8_t)(c << 1)) & 0x04)    n &= (uint8_t)~2;   /* left, on the right column */
        else if ((k & (uint8_t)~(c << 2)) & 0x08)   n |= 2;             /* right, on the left column */
        else goto blink;
        ram_w8(B_CURSOR2, n);
        command_cursor_moved();
        ram_w8(B_CURSOR, ram_u8(B_CURSOR2));
        ram_w8(B_CURSOR2, 0);
        return;
    }
blink:
    ram_w8(B_CURSOR2, (uint8_t)((ram_u8(B_CURSOR2) + 1) & 3));
    if (ram_u8(B_CURSOR2) == 0)
        command_blink();
}

/* $28: Battle_MainCommandActions */
static void r_main_command(void)
{
    switch (ram_u8(B_COMMAND)) {
    case 0:   /* BattleComm_Auto */
        ram_bset(BF, BF_AUTO);
        set_routine(0x190);
        break;
    case 1:   /* BattleComm_OneRound */
        set_routine(0x190);
        break;
    case 2:   /* BattleComm_CharActions */
        panel_clear();
        ram_w8(B_TO_COMMAND, bus_read8(BATTLE_PARTY_MASKS + members()));
        ram_w8(B_LAST_MEMBER, (uint8_t)members());
        panel_party();
        ram_w16(B_CURSOR, 0);
        next();
        panel_upload();
        break;
    default:   /* run */
        set_routine(0x168);
        ram_w8(RAM_MSG_TIMER, Tweaks_MessageFrames(ram_u8(RAM_MSG_TIMER_SAVED)));
        ram_w32(RAM_CHAR_NAME_SAVED, PARTY_NAME);
        panel_message(TXT_TRY_TO_RUN, FG_MESSAGE_TEXT);
        break;
    }
}

/* $2C: choose which member to command. */
static void r_pick_member(void)
{
    uint8_t k = pressed();
    if (k) {
        if (k & 0x10) {
            set_routine(0x20);
            member_highlight(-1);
            panel_upload();
            return;
        }
        if (k & 0x20) {
            PlaySelectionSound();
            set_routine(0x50);
            member_highlight(1);
            panel_upload();
            return;
        }
        if (ram_u8(B_LAST_MEMBER) && (k & 0x0C)) {
            uint8_t mask = ram_u8(B_TO_COMMAND), m = ram_u8(B_MEMBER);
            do {
                m = (uint8_t)((k & 0x08 ? m + 1 : m - 1) & 7);
            } while (!(mask & (1u << m)));
            ram_w8(B_CURSOR2, m);
            member_highlight(-1);
            ram_w8(B_CURSOR, 0);
            ram_w8(B_MEMBER, ram_u8(B_CURSOR2));
            member_highlight(1);
            panel_upload();
            return;
        }
    }
    ram_w8(B_CURSOR, (uint8_t)((ram_u8(B_CURSOR) + 1) & 7));
    if (ram_u8(B_CURSOR) == 0) {
        member_highlight(0);
        panel_upload();
    }
}

/* $30: on to the next member still to command. */
static void r_next_member(void)
{
    panel_clear();
    draw_command_panel();
    uint8_t mask = ram_u8(B_TO_COMMAND), m = ram_u8(B_MEMBER);
    do {
        m = (uint8_t)((m + 1) & 7);
    } while (!(mask & (1u << m)));
    ram_w8(B_CURSOR, m);
    panel_party();
    ram_w8(B_MEMBER, ram_u8(B_CURSOR));
    ram_w16(B_CURSOR, 0);
    set_routine(0x2C);
    panel_upload();
}

/* $50: open that member's command grid. */
static void r_member_menu(void)
{
    draw_command_panel_2();
    ram_bclr(B_TO_COMMAND, ram_u8(B_MEMBER) & 7);
    ram_w16(B_CURSOR, 0);
    next();
    panel_upload();
}

/* $58: the member's command. */
static void r_member_command(void)
{
    unsigned cmd = ram_u8(B_COMMAND) * 4u;
    uint32_t c = RAM_CHAR_STATS + (uint32_t)ram_u8(B_MEMBER) * 0x80;
    ram_w16(B_ACTOR, (uint16_t)c);
    ram_w16(c + CH_COMMAND, (uint16_t)cmd);
    switch (cmd) {
    case 0:  ram_w16(B_CURSOR, 0); next(); break;   /* attack */
    case 4:  set_routine(0xC8); break;              /* technique */
    case 8:  set_routine(0x78); break;              /* item */
    default: set_routine(0x140); break;             /* defend */
    }
}

/* $5C: attack: which weapons does the member hold? */
static void r_attack_weapons(void)
{
    uint32_t c = 0xFFFF0000u | ram_u16(B_ACTOR);
    uint16_t n = ram_u16(c + CH_WEAPONS);
    ram_w8(B_CURSOR, (uint8_t)n);
    if (!n) {   /* bare-handed: nothing to attack with */
        ram_w16(c + CH_COMMAND, 0);
        ram_w32(RAM_CHAR_NAME_SAVED, c + CH_NAME);
        panel_message(TXT_NO_WEAPON, FG_MESSAGE_TEXT);
        set_routine(0x20);
        wait_button();
        return;
    }
    uint16_t saved = ram_u16(B_CURSOR);
    panel_clear();
    write_char_stats(ram_u8(B_MEMBER), 0);
    ram_w32(0xFFFF2B08u, 0x80908093u);
    ram_w32(0xFFFF2B88u, 0x80948093u);
    /* loc_CFCC: the names of the weapons in hand. */
    uint32_t inv = RAM_CHAR_INVENTORY + (uint32_t)ram_u8(B_MEMBER) * 0x20;
    int left = ram_u16(inv);
    uint32_t p = inv + 2;
    while ((left -= 2) >= 0) {
        uint16_t it = ram_u16(p);
        p += 2;
        unsigned slot = it & 0xF;
        uint32_t line;
        if (slot == 4)       line = bus_read32(BATTLE_LINE_PTRS);
        else if (slot == 0xC) line = bus_read32(BATTLE_LINE_PTRS) + 0xA;
        else if (slot == 2)  line = bus_read32(BATTLE_LINE_PTRS + 4);
        else continue;
        uint32_t name = ADDR_InventoryNameData + bus_read16(ADDR_InventoryData + 2 + (it & 0xFF0));
        panel_line(name, line);
    }
    next();
    panel_upload();
    ram_w16(B_CURSOR, saved);
}

/* $60: each weapon picks its targets in turn (loc_E356 / loc_E364). */
static void attack_target_step(void)
{
    uint32_t c = 0xFFFF0000u | ram_u16(B_ACTOR);
    uint16_t w = ram_u16(c + CH_WEAPONS + 2 + ram_u8(B_CURSOR));
    ram_w16(c + CH_ACTION, w);
    unsigned type = item_target_type(w);
    int16_t r = pick_targets(type, ram_u8(B_CURSOR2));
    ram_w8(B_CURSOR2, (uint8_t)r);
    if (targets_found()) {
        set_routine(0x64);
        BattleTargetCursorsClear();
        BattleTargetCursorsShow();
    } else {
        set_routine(0x1C);
    }
}

static void r_attack_targets(void)
{
    uint8_t c = ram_u8(B_CURSOR);
    if (c < 2) {
        set_routine(0x20);
        return;
    }
    ram_w8(B_CURSOR, (uint8_t)(c - 2));
    attack_target_step();
}

/* $64: move the target cursor, C confirms. */
static void r_attack_choose(void)
{
    uint8_t k = pressed();
    if (k & 0x10) {
        set_routine(0x20);
        BattleTargetCursorsClear();
        return;
    }
    if (k & 0x20) {
        PlaySelectionSound();
        uint32_t c = 0xFFFF0000u | ram_u16(B_ACTOR);
        ram_w16(c + CH_TARGETS + ram_u8(B_CURSOR), ram_u8(B_CURSOR2));
        draw_command_panel();
        ram_w8(B_CURSOR2, 0);
        set_routine(0x60);
        uint16_t saved = ram_u16(B_CURSOR);
        panel_upload();
        ram_w16(B_CURSOR, saved);
        BattleTargetCursorsClear();
        return;
    }
    if (k & 0x0F) {
        ram_w8(B_CURSOR2, (uint8_t)(ram_u8(B_CURSOR2) + 1));
        attack_target_step();
    }
}

/* $140 / $148: defend: pick the member to protect. */
static void defend_target_step(void)
{
    int16_t r = pick_targets(2, ram_u8(B_CURSOR2));
    ram_w8(B_CURSOR2, (uint8_t)r);
    set_routine(0x144);
    BattleTargetCursorsClear();
    BattleTargetCursorsShow();
}

static void r_defend(void)
{
    ram_w8(B_MEMBER_SAVED, ram_u8(B_MEMBER));
    panel_clear();
    panel_party();
    panel_upload();
    ram_w8(B_CURSOR2, ram_u8(B_MEMBER_SAVED));
    defend_target_step();
}

static void r_defend_choose(void)
{
    uint8_t k = pressed();
    uint32_t c = 0xFFFF0000u | ram_u16(B_ACTOR);
    if (k & 0x10) {
        ram_w16(c + CH_COMMAND, 0);
        set_routine(0x20);
        BattleTargetCursorsClear();
        return;
    }
    if (k & 0x20) {
        PlaySelectionSound();
        ram_w16(c + CH_TARGETS, (uint16_t)(0xC080 + ram_u8(B_CURSOR2) * 0x80));
        draw_command_panel();
        ram_w8(B_CURSOR2, 0);
        set_routine(0x20);
        uint16_t saved = ram_u16(B_CURSOR);
        panel_upload();
        ram_w16(B_CURSOR, saved);
        BattleTargetCursorsClear();
        return;
    }
    if (k & 0x0F) {
        ram_w8(B_CURSOR2, (uint8_t)(ram_u8(B_CURSOR2) + 1));
        set_routine(0x148);
    }
}

/* ---- techniques and items: the menus ------------------------------------------
 *
 * Both lists show up to four names in the panel (row pointers at
 * BATTLE_LIST_ROWS) with a fifth place, "NEXT", when there is more than one
 * page. B_ITEM_ROWS is the last cursor place, B_ITEM_PAGES the last page
 * and B_ITEM_PAGE the page shown (techniques: its byte offset, 8 a page).
 * An item works as the technique named in its data, so from the target
 * choice on items and techniques share the same steps. */

static uint32_t actor(void) { return 0xFFFF0000u | ram_u16(B_ACTOR); }

static uint32_t technique(uint16_t id) { return ADDR_TechniqueData + (uint32_t)id * 8; }

/* loc_CFB6: the HP / TP labels. */
static void panel_labels(void)
{
    ram_w32(0xFFFF2B08u, 0x80908093u);
    ram_w32(0xFFFF2B88u, 0x80948093u);
}

static void list_next_label(void)
{
    ram_w32(LIST_NEXT_LABEL, 0x804E8045u);   /* "NEXT" */
    ram_w32(LIST_NEXT_LABEL + 4, 0x80588054u);
}

/* loc_D024: the member's items, one page. */
static void draw_item_list(void)
{
    uint32_t inv = RAM_CHAR_INVENTORY + (uint32_t)ram_u8(B_MEMBER) * 0x20;
    ram_w16(B_ITEM_ROWS, 0);
    uint16_t bytes = ram_u16(inv);
    if (!bytes)
        return;
    if (ram_u16(B_ITEM_PAGES)) {
        list_next_label();
        ram_w16(B_ITEM_ROWS, 1);
    }
    uint16_t first = (uint16_t)(ram_u16(B_ITEM_PAGE) * 4);
    uint16_t last = (uint16_t)(((uint16_t)(bytes - 2) >> 1) - first);
    if (last > 3)
        last = 3;
    ram_w16(B_ITEM_ROWS, (uint16_t)(ram_u16(B_ITEM_ROWS) + last));
    for (unsigned i = 0; i <= last; i++) {
        uint16_t item = ram_u16(inv + 2 + (first + i) * 2u) & 0xFF0;
        uint32_t name = ADDR_InventoryNameData + bus_read16(ADDR_InventoryData + 2 + item);
        panel_line(name, bus_read32(BATTLE_LIST_ROWS + i * 4));
    }
}

/* loc_D098: the member's techniques, one group of four. */
static void draw_tech_list(void)
{
    uint32_t techs = RAM_CHAR_TECHS + (uint32_t)ram_u8(B_MEMBER) * 0x20;
    ram_w16(B_ITEM_ROWS, 3);
    if (ram_u16(B_ITEM_PAGES)) {
        list_next_label();
        ram_w16(B_ITEM_ROWS, 4);
    }
    uint16_t page = ram_u16(B_ITEM_PAGE);
    while (!ram_u16(techs + page)) {   /* skip groups the member doesn't have */
        page = (uint16_t)((page + 8) & 0x18);
        ram_w16(B_ITEM_PAGE, page);
    }
    for (unsigned i = 0; i < 4; i++)
        panel_line(technique((uint16_t)(page + i * 2)), bus_read32(BATTLE_LIST_ROWS + i * 4));
}

/* loc_D5B4 / loc_D5D0 / loc_D5EA: the list cursor, a bar two rows high. */
static void list_cursor(int op)
{
    uint32_t a = bus_read32(BATTLE_LIST_ROWS + (uint32_t)ram_u16(B_ITEM_CURSOR) * 4);
    for (uint32_t row = 0; row < 0x100; row += 0x80)
        for (uint32_t i = 0; i < 18; i += 2) {
            uint16_t v = ram_u16(a + row + i);
            v = op > 0 ? (v | 0x2000) : op < 0 ? (v & ~0x2000) : (v ^ 0x2000);
            ram_w16(a + row + i, (uint16_t)v);
        }
}

/* The panel with the member's name, HP and TP on the left. */
static void list_panel(void)
{
    panel_clear();
    write_char_stats(ram_u8(B_MEMBER), 0);
    panel_labels();
}

/* $78: the item list. */
static void r_item_menu(void)
{
    list_panel();
    uint32_t inv = RAM_CHAR_INVENTORY + (uint32_t)ram_u8(B_MEMBER) * 0x20;
    ram_w16(B_ITEM_PAGES, (uint16_t)((uint16_t)(ram_u16(inv) - 2) >> 3));
    ram_w16(B_ITEM_PAGE, 0);
    draw_item_list();
    ram_w16(B_ITEM_CURSOR, 0);
    next();
    panel_upload();
}

/* $7C / $CC: move through the list; C picks, B goes back. */
static void r_list_cursor(void)
{
    uint8_t k = pressed();
    if (k & 0x20) {
        PlaySelectionSound();
        next();
        list_cursor(1);
        panel_upload();
        return;
    }
    if (k & 0x10) {
        ram_w16(actor() + CH_COMMAND, 0);
        set_routine(0x20);
        return;
    }
    uint16_t rows = ram_u16(B_ITEM_ROWS);
    uint32_t grid = LIST_CURSOR_GRID + rows * 20u + (ram_u16(B_ITEM_PAGES) ? 0x3C : 0);
    uint16_t at = ram_u16(B_ITEM_CURSOR);
    for (unsigned d = 0; d < 4; d++) {
        if (!(k & (1u << d)))
            continue;
        uint16_t to = bus_read8(grid + d * 5 + at);
        if (to == at)
            break;
        ram_w16(B_CURSOR, to);
        list_cursor(-1);
        ram_w16(B_ITEM_CURSOR, to);
        list_cursor(1);
        panel_upload();
        return;
    }
    uint8_t t = (uint8_t)((ram_u8(B_CURSOR) + 1) & 7);
    ram_w8(B_CURSOR, t);
    if (!t) {
        list_cursor(0);
        panel_upload();
    }
}

/* $80: the item picked (or the next page). */
static void r_item_pick(void)
{
    uint32_t c = actor();
    if (ram_u16(B_ITEM_CURSOR) == 4) {
        uint16_t page = (uint16_t)(ram_u16(B_ITEM_PAGE) + 1);
        if (page > ram_u16(B_ITEM_PAGES))
            page = 0;
        ram_w16(B_ITEM_PAGE, page);
        list_panel();
        draw_item_list();
        set_routine(0x7C);
        panel_upload();
        return;
    }
    uint16_t slot = (uint16_t)((ram_u16(B_ITEM_CURSOR) + ram_u16(B_ITEM_PAGE) * 4) * 2);
    uint16_t item = ram_u16(RAM_CHAR_INVENTORY + 2 + (uint32_t)ram_u8(B_MEMBER) * 0x20 + slot) & 0xFF0;
    uint32_t data = ADDR_InventoryData + item;
    if (!bus_read8(data + 0xC)) {   /* not something to use in battle */
        ram_w16(c + CH_COMMAND, 0);
        next();
        panel_message(TXT_CANT_USE, FG_MESSAGE_TEXT);
        set_routine(0x20);
        wait_button();
        return;
    }
    ram_w16(c + CH_ITEM_SLOT, slot);
    ram_w16(c + CH_ACTION, bus_read8(data + 0xB));
    ram_w32(c + CH_ACTION_NAME, ADDR_InventoryNameData + bus_read16(data + 2));
    next();
    ram_w16(RAM_D160, 0);
}

/* $C8: the technique list, if the member has any. */
static void tech_list_open(void)   /* loc_E5F6 */
{
    set_routine(0xCC);
    ram_w16(B_ITEM_CURSOR, 0);
    list_panel();
    draw_tech_list();
}

static void r_tech_menu(void)
{
    uint32_t techs = RAM_CHAR_TECHS + (uint32_t)((uint16_t)(ram_u16(B_ACTOR) - 0xC080) >> 2);
    uint16_t groups = 0;
    for (uint32_t i = 0; i < 0x20; i += 8)
        if (ram_u16(techs + i))
            groups += 8;
    if (!groups) {
        ram_w16(actor() + CH_COMMAND, 0);
        ram_w32(RAM_CHAR_NAME_SAVED, actor() + CH_NAME);
        next();
        panel_message(TXT_NO_TECHNIQUES, FG_MESSAGE_TEXT);
        set_routine(0x20);
        wait_button();
        return;
    }
    ram_w16(B_ITEM_PAGES, (uint16_t)(groups - 8));
    ram_w16(B_ITEM_PAGE, 0);
    tech_list_open();
}

/* $D0: the technique picked (or the next group). */
static void r_tech_pick(void)
{
    if (ram_u16(B_ITEM_CURSOR) == 4) {
        ram_w16(B_ITEM_PAGE, (uint16_t)((ram_u16(B_ITEM_PAGE) + 8) & 0x18));
        tech_list_open();
        return;
    }
    uint16_t id = (uint16_t)(ram_u16(B_ITEM_CURSOR) * 2 + ram_u16(B_ITEM_PAGE));
    uint32_t c = actor();
    ram_w16(c + CH_ACTION, id);
    ram_w8(B_CURSOR2, 0);
    ram_w32(c + CH_ACTION_NAME, technique(id));
    next();
}

/* The target choice opens on the party panel. */
static void target_choice_open(void)
{
    set_routine(0xD8);
    BattleTargetCursorsClear();
    BattleTargetCursorsShow();
    panel_clear();
    ram_w8(B_TO_COMMAND, bus_read8(BATTLE_PARTY_MASKS + members()));
    ram_w8(B_LAST_MEMBER, (uint8_t)members());
    panel_party();
    uint16_t saved = ram_u16(B_CURSOR);
    ram_w16(B_CURSOR, 0);
    panel_upload();
    ram_w16(B_CURSOR, saved);
}

/* $84 (items, loc_E66C) and $D4 / arrows in $D8 (loc_E712): find the
 * targets; techniques first check the TP. */
static void tech_targets(bool first)
{
    uint32_t c = actor();
    uint32_t t = technique(ram_u16(c + CH_ACTION));
    if (routine() == 0xD4 && bus_read8(t + 0xA) > ram_u16(c + CH_TP)) {
        ram_w16(c + CH_COMMAND, 0);
        panel_message(TXT_NOT_ENOUGH_TP, FG_MESSAGE_TEXT);
        set_routine(0x1C);
        wait_button();
        return;
    }
    if (first) {
        int16_t r = pick_targets(bus_read8(t + 9), ram_u16(RAM_D160));
        ram_w16(RAM_D160, (uint16_t)r);
        ram_w16(B_CURSOR, (uint16_t)r);
    } else {
        int16_t r = pick_targets(bus_read8(t + 9), ram_u8(B_CURSOR2));
        ram_w8(B_CURSOR2, (uint8_t)r);
    }
    if (!targets_found()) {
        set_routine(0x1C);
        return;
    }
    target_choice_open();
}

static void r_item_targets(void) { tech_targets(true); }
static void r_tech_targets(void) { tech_targets(false); }

/* $D8: move between targets; C confirms, B goes back. */
static void r_tech_choose(void)
{
    uint8_t k = pressed();
    uint32_t c = actor();
    if (k & 0x10) {
        ram_w16(c + CH_COMMAND, 0);
        set_routine(0x20);
        BattleTargetCursorsClear();
        return;
    }
    if (k & 0x20) {
        PlaySelectionSound();
        ram_w16(c + CH_TARGETS, ram_u8(B_CURSOR2));
        draw_command_panel();
        ram_w8(B_CURSOR2, 0);
        set_routine(0x20);
        uint16_t saved = ram_u16(B_CURSOR);
        panel_upload();
        ram_w16(B_CURSOR, saved);
        BattleTargetCursorsClear();
        return;
    }
    if (k & 0x0F) {
        ram_w8(B_CURSOR2, (uint8_t)(ram_u8(B_CURSOR2) + 1));
        tech_targets(false);
    }
}

/* $DC-$EC (loc_E818): back to the menu after a message. */
static void r_tech_back(void)
{
    set_routine(0x20);
    wait_button();
}

/* ---- techniques and items: in the round ---------------------------------------- */

/* $280 / $2A8 (loc_EFB0): the targets, chosen again now. */
static void r_tech_begin(void)
{
    uint32_t c = actor();
    uint32_t t = technique(ram_u16(c + CH_ACTION));
    ram_w32(B_ACTION_DATA, t);
    int16_t r = pick_targets(bus_read8(t + 9), ram_u16(c + CH_TARGETS));
    ram_w16(c + CH_TARGETS, (uint16_t)r);
    if (r < 0)
        set_routine(0x1B4);   /* (and on to $1B8 below, as in the original) */
    ram_w8(B_TECH_SHOWN, 0);
    ram_w8(B_TECH_FAILED, 0);
    next();
}

/* loc_F010: the effect object for the next target. */
static uint32_t tech_next_target(void)
{
    uint16_t n = ram_u16(RAM_TARGETS);
    uint32_t target = 0xFFFF0000u | ram_u16(RAM_TARGETS + n);
    ram_w16(B_TARGET, (uint16_t)target);
    ram_bclr(BF, BF_HIT);
    ram_bclr(RAM_D008, 6);
    uint32_t o = FindFreeSlotInTertObjTable();
    if (o) {
        ram_w32(o, 0);
        ram_w8(o, 0xC0);
        uint16_t effect = bus_read8(ram_u32(B_ACTION_DATA) + 0xB);
        ram_w16(o + 0x30, effect);
        ram_w32(o + OBJ_UPDATE_ADDR, bus_read32(TECH_OBJECTS + effect));
    }
    return target;
}

/* loc_F050: the "uses" message, once. */
static void tech_used(void)
{
    uint32_t c = actor();
    ram_w16(RAM_TARGETS, (uint16_t)(ram_u16(RAM_TARGETS) - 2));
    next();
    ram_w8(B_CURSOR, 0);
    if (ram_u8(B_TECH_SHOWN))
        return;
    ram_w8(B_TECH_SHOWN, 0xFF);
    ram_w32(RAM_CHAR_NAME_SAVED, c + CH_NAME);
    ram_w32(RAM_MISC_NAME_SAVED_1, ram_u32(c + CH_ACTION_NAME));
    panel_message(TXT_USES, FG_MESSAGE_TEXT);
    wait_message();
}

/* $284 (loc_EFEE): the technique on the next target. */
static void r_tech_cast(void)
{
    if (!ram_u16(RAM_TARGETS)) {
        set_routine(0x1B4);
        return;
    }
    uint32_t target = tech_next_target();
    BattleTechEffect(actor(), target, ram_u16(actor() + CH_ACTION), 0);
    tech_used();
}

/* loc_F0B6: a used-up item leaves the bag. */
static void item_used_up(void)
{
    uint32_t c = actor();
    uint32_t inv = RAM_CHAR_INVENTORY + (uint32_t)((uint16_t)(c - RAM_CHAR_STATS) >> 2);
    uint16_t slot = ram_u16(c + CH_ITEM_SLOT);
    uint16_t bytes = ram_u16(inv);
    uint32_t at = inv + 2 + slot;
    uint32_t data = ADDR_InventoryData + (ram_u16(at) & 0xFF0);
    if (!(bus_read8(data + 0xF) & 0x80))
        return;
    ram_w16(inv, (uint16_t)(bytes - 2));
    for (uint16_t left = (uint16_t)(bytes - slot); (left = (uint16_t)(left - 2)) != 0; at += 2)
        ram_w16(at, ram_u16(at + 2));
}

/* $2AC (loc_F092): the item on the next target; used up after the last. */
static void r_item_cast(void)
{
    if (!ram_u16(RAM_TARGETS)) {
        set_routine(0x1B4);
        item_used_up();
        return;
    }
    uint32_t target = tech_next_target();
    BattleItemEffect(actor(), target, ram_u16(actor() + CH_ITEM_SLOT));
    tech_used();
}

/* $288 / $2B0 (loc_F0FA): once the effect has played, the result. */
static void r_tech_land(void)
{
    if (!ram_btst(RAM_D008, 6))
        return;
    ram_bclr(RAM_D008, 6);
    uint32_t target = 0xFFFF0000u | ram_u16(B_TARGET);
    uint32_t text = 0;
    switch (ram_u16(actor() + CH_ACTION)) {
    case 0x00: case 0x02: case 0x04: case 0x06:   /* Foi, Zan, Gra, Tsu: damage */
        ram_bset(target + 0x25, 6);   /* the enemy takes it (battle_objs.c) */
        next();
        ram_w32(RAM_MISC_NAME_SAVED_2, ram_u16(B_DAMAGE));
        panel_message(TXT_TECH_DAMAGE, FG_MESSAGE_TEXT);
        wait_message();
        return;
    case 0x0C: case 0x0E: case 0x14: case 0x16: case 0x1C:   /* worked or not */
        ram_bset(BF, BF_EFFECT_DONE);
        text = ram_u8(B_TECH_FAILED) ? TXT_TECH_FAILED : TXT_TECH_WORKED;
        break;
    case 0x1A:   /* Forsa: the android is hit */
        if (ram_u8(B_TECH_FAILED))
            ram_bset(BF, BF_EFFECT_DONE);
        else
            ram_bset(target + 0x25, 6);
        text = ram_u8(B_TECH_FAILED) ? TXT_TECH_FAILED : TXT_TECH_WORKED;
        break;
    default:   /* Res, Gires, Ner, Rimit, Fanbi, Shu: nothing to say */
        ram_bset(BF, BF_EFFECT_DONE);
        next();
        wait_message();
        return;
    }
    next();
    panel_message(text, FG_MESSAGE_TEXT);
    wait_message();
}

/* $28C / $2B4 (loc_F1C8): the panel shows the result; the next target. */
static void r_tech_done(void)
{
    if (!ram_btst(BF, BF_EFFECT_DONE))
        return;
    ram_bclr(BF, BF_EFFECT_DONE);
    panel_party();
    panel_upload();
    if (!ram_u16(RAM_ENEMIES_ALIVE))
        set_routine(0x258);
    else
        set_routine((uint16_t)(routine() - 8));
}

/* Routines still missing: back to the menu, like an action that cannot be
 * used. */
static void r_unported_action(void)
{
    uint32_t c = actor();
    report_unported("battle action", routine());
    ram_w16(c + CH_COMMAND, 0);
    set_routine(0x20);
}

/* $168: Battle_Escape */
static void r_escape(void)
{
    uint8_t t = (uint8_t)(ram_u8(RAM_MSG_TIMER) - 1);
    ram_w8(RAM_MSG_TIMER, t);
    if (t)
        return;
    uint8_t rnd = (uint8_t)UpdateRNGSeed();
    uint8_t chance = ram_u8(B_ESCAPE);
    bool away = false;
    if (chance) {
        if (ram_btst(RAM_D009, 7)) {
            ram_bclr(RAM_D009, 7);
            away = true;
        } else {
            unsigned c = (unsigned)chance + ram_u8(B_RIMIT);
            away = c > 255 || rnd < (uint8_t)c;
        }
    }
    if (away) {   /* Battle_Exit */
        set_routine(0xFFFF);
        return;
    }
    next();
    ram_w8(RAM_MSG_TIMER, Tweaks_MessageFrames(ram_u8(RAM_MSG_TIMER_SAVED)));
    ram_w32(RAM_CHAR_NAME_SAVED, PARTY_NAME);
    panel_message(TXT_CANT_ESCAPE, FG_MESSAGE_TEXT);
}

/* $16C: Battle_EscapeFailedWait */
static void r_escape_failed(void)
{
    uint8_t t = (uint8_t)(ram_u8(RAM_MSG_TIMER) - 1);
    ram_w8(RAM_MSG_TIMER, t);
    if (!t)
        next();
}

/* $188: ChkBattleMsgButtonPress */
static void r_message_button(void)
{
    if (pressed() & 0x70) {
        PlaySelectionSound();
        set_routine(ram_u16(B_SAVED_ROUTINE));
    }
}

/* $18C: Battle_SubtractMsgTimer */
static void r_message_timer(void)
{
    uint8_t t = (uint8_t)(ram_u8(RAM_MSG_TIMER) - 1);
    ram_w8(RAM_MSG_TIMER, t);
    if (t)
        r_message_button();
    else
        set_routine(ram_u16(B_SAVED_ROUTINE));
}

/* $190: the round starts: build the turn order. */
static void r_round_start(void)
{
    next();
    ram_w16(RAM_PARTY_POWER, 0);
    ram_w16(RAM_ENEMY_POWER, 0);
    ram_w32(RAM_TURN_DATA, 0);
    uint32_t out = RAM_TURN_DATA + 4;
    add_party_power(RAM_PARTY_LIST);
    add_turns(RAM_PARTY_LIST, 0, &out);
    add_party_power(RAM_PARTY_LIST_2);
    add_turns(RAM_PARTY_LIST_2, 4, &out);
    add_enemy_power();
    pick_battle_music();
    add_turns(RAM_ENEMY_LIST, 8, &out);
}

/* $194: the fastest fighter left acts. */
static void r_next_fighter(void)
{
    for (;;) {
        uint16_t n = ram_u16(RAM_TURN_DATA);
        if (!n) {
            set_routine(0x1B8);
            return;
        }
        uint32_t best = RAM_TURN_DATA + 4, at = best;
        for (uint16_t k = 0; k < n; k += 4, at += 4)
            if (ram_u8(at + 3) > ram_u8(best + 3))
                best = at;
        uint32_t entry = ram_u32(best);
        ram_w32(best, ram_u32(RAM_TURN_DATA + n));
        ram_w16(RAM_TURN_DATA, (uint16_t)(n - 4));
        uint32_t f = 0xFFFF0000u | (entry >> 16);
        ram_w16(B_ACTOR, (uint16_t)f);
        if (!ram_u16(f) || (int16_t)ram_u16(f + CH_HP) <= 0)
            continue;
        ram_w16(B_CURSOR, 0);
        panel_clear();
        panel_party();
        unsigned side = (entry >> 8) & 0xFF;
        if (side == 8)
            set_routine(0x1E0);
        else
            next();
        return;
    }
}

/* $198: the member's command. */
static void r_member_action(void)
{
    uint32_t c = 0xFFFF0000u | ram_u16(B_ACTOR);
    ram_w16(c + OBJ_FRAME_COUNTER, 0);
    switch (ram_u16(c + CH_COMMAND)) {
    case 0:  next(); break;
    case 4:  set_routine(0x280); break;
    case 8:  set_routine(0x2A8); break;
    default: set_routine(0x230); break;
    }
}

/* $19C: bare-handed members defend themselves. */
static void r_check_weapons(void)
{
    uint32_t c = 0xFFFF0000u | ram_u16(B_ACTOR);
    if (!ram_u16(c + CH_WEAPONS)) {
        ram_w16(c + CH_COMMAND, 0xC);
        ram_w16(c + CH_TARGETS, (uint16_t)c);
        set_routine(0x230);
        return;
    }
    next();
}

/* $1A0: the next weapon in hand, and its targets. */
static void r_next_weapon(void)
{
    uint32_t c = 0xFFFF0000u | ram_u16(B_ACTOR);
    uint16_t n = ram_u16(c + CH_WEAPONS);
    if (!n) {
        set_routine(0x1B4);
        return;
    }
    uint32_t w = ADDR_InventoryData + ram_u16(c + CH_WEAPONS + n);
    ram_w32(B_ACTION_DATA, w);
    ram_w16(c + CH_ACTION, ram_u16(c + CH_WEAPONS + n));
    next();
    uint16_t k = (uint16_t)(n - 2);
    ram_w16(c + CH_WEAPONS, k);
    uint16_t choice = ram_u16(c + CH_TARGETS + k);
    unsigned type = item_target_type(ram_u16(c + CH_ACTION));
    int16_t r = pick_targets(type, choice);
    ram_w16(c + CH_TARGETS + k, (uint16_t)r);
    if (r < 0)
        set_routine(0x258);
}

/* $1A4: strike the next target. */
static void r_strike(void)
{
    uint16_t n = ram_u16(RAM_TARGETS);
    if (!n) {
        set_routine((uint16_t)(routine() + 0xC));
        return;
    }
    ram_w16(B_TARGET, ram_u16(RAM_TARGETS + n));
    ram_bclr(BF, BF_HIT);
    uint32_t o = FindFreeSlotInTertObjTable();
    if (o) {
        ram_w32(o, 0);
        ram_w8(o, 0xC0);
        uint32_t w = ram_u32(B_ACTION_DATA);
        unsigned kind = bus_read8(w + 6);
        ram_w16(o + 0x30, (uint16_t)kind);
        ram_w32(o + OBJ_UPDATE_ADDR, bus_read32(WEAPON_OBJECTS + kind));
    }
    character_attack_damage();
    ram_w16(RAM_TARGETS, (uint16_t)(n - 2));
    next();
    ram_w32(RAM_CHAR_NAME_SAVED, (0xFFFF0000u | ram_u16(B_ACTOR)) + CH_NAME);
    panel_message(TXT_ATTACKS, FG_MESSAGE_TEXT);
    wait_message();
}

/* $1A8: once the hit lands, the damage. */
static void r_strike_hit(void)
{
    if (!ram_btst(BF, BF_HIT))
        return;
    ram_bclr(BF, BF_HIT);
    uint32_t e = 0xFFFF0000u | ram_u16(B_TARGET);
    ram_bset(e + 0x25, 6);   /* the enemy takes the hit (battle_objs.c) */
    ram_w32(RAM_MISC_NAME_SAVED_2, ram_u16(B_DAMAGE));
    panel_message(TXT_DAMAGE, FG_MESSAGE_TEXT);
    next();
}

/* $1AC: the enemy object reports back (bit 2) once it has taken the hit. */
static void r_strike_done(void)
{
    if (!ram_btst(BF, BF_EFFECT_DONE))
        return;
    ram_bclr(BF, BF_EFFECT_DONE);
    set_routine(ram_u16(RAM_ENEMIES_ALIVE) ? 0x1A4 : 0x258);
}

/* $1B0 / $1B4 / $1B8 */
static void r_back_to_weapons(void) { set_routine(0x1A0); wait_message(); }
static void r_back_to_fighters(void) { set_routine(0x194); wait_message(); }
static void r_round_over(void)      { set_routine(0x1BC); wait_message(); }

/* $1BC: the round is over: everyone registers again. */
static void r_new_round(void)
{
    r_setup_regular();
    restore_ui_palette();
}

/* $230: defend */
static void r_defend_action(void)
{
    uint32_t c = 0xFFFF0000u | ram_u16(B_ACTOR);
    uint32_t t = 0xFFFF0000u | ram_u16(c + CH_TARGETS);
    ram_w16(t + CH_DEFENDING, (uint16_t)(ram_u16(t + CH_DEFENDING) + 1));
    ram_w32(RAM_CHAR_NAME_SAVED, c + CH_NAME);
    ram_w32(RAM_MISC_NAME_SAVED_1, t + CH_NAME);
    set_routine(0x194);
    panel_message(c == t ? TXT_DEFENDS : TXT_DEFENDS_OTHER, FG_MESSAGE_TEXT);
    wait_message();
}

/* $234...$258: victory */
static void r_victory(void)
{
    /* The port's experience and meseta multipliers (Quality of Life). */
    unsigned alive = 0;
    for (unsigned i = 0; i <= members(); i++)
        if (ram_u16(RAM_CHAR_STATS + i * 0x80 + CH_HP))
            alive++;
    ram_w32(B_EXPERIENCE, Tweaks_Experience(ram_u32(B_EXPERIENCE), alive));
    ram_w32(B_MESETA, Tweaks_Meseta(ram_u32(B_MESETA)));
    UpdateSoundQueue(MUSIC_VICTORY);
    panel_clear();
    ram_w32(RAM_CHAR_NAME_SAVED, PARTY_NAME);
    ram_w32(RAM_MISC_NAME_SAVED_2, ram_u32(B_EXPERIENCE));
    ram_w32(RAM_MISC_NAME_SAVED_3, ram_u32(B_MESETA));
    panel_message(members() ? TXT_VICTORY : TXT_VICTORY_ALONE, FG_PANEL_TEXT);
    set_routine(0x25C);
    wait_message();
}

/* $25C: meseta, and the experience shared by the living. */
static void r_rewards(void)
{
    uint32_t money = ram_u32(B_MESETA) + ram_u32(RAM_PRIMARY_OBJ_TABLE + 0x40);
    if (money < ram_u32(B_MESETA))
        money = 0xFFFFFFFFu;
    ram_w32(RAM_PRIMARY_OBJ_TABLE + 0x40, money);
    unsigned alive = 0;
    for (unsigned i = 0; i <= members(); i++)
        if (ram_u16(RAM_CHAR_STATS + i * 0x80 + CH_HP))
            alive++;
    uint32_t exp = ram_u32(B_EXPERIENCE);
    uint32_t share = alive ? (uint16_t)(exp / alive) : 0;
    if (alive && (uint16_t)(exp % alive))
        share++;
    for (unsigned i = 0; i <= members(); i++) {
        uint32_t c = RAM_CHAR_STATS + i * 0x80;
        if (!ram_u16(c + CH_HP))
            continue;
        uint32_t e = share + ram_u32(c + CH_EXP);
        if (e >= 99999999u)
            e = 99999999u;
        if (Tweaks_LevelUpEveryBattle()) {   /* cheat: at least the next level */
            uint32_t table = ram_u32(c + CH_EXP_TABLE);
            uint32_t level = ram_u8(c + CH_LEVEL);
            if (level < bus_read32(table) && e < bus_read32(table + level * 4))
                e = bus_read32(table + level * 4);
        }
        ram_w32(c + CH_EXP, e);
    }
    Roster_BenchExperience(share);   /* the port: the Randomizer's bench */
    set_routine(0x260);
}

/* FetchStatIncrease */
static uint8_t stat_increase(uint32_t *rng, uint32_t *growth)
{
    unsigned i = *rng & 7;
    *rng >>= 3;
    *growth -= 1;
    return bus_read8(STAT_INCREASES + bus_read8(*growth) + i);
}

/* Every level a member's experience is enough for. False: none. */
bool LevelUpMember(unsigned who)
{
    uint32_t c = RAM_CHAR_STATS + who * 0x80;
    uint32_t techs = RAM_CHAR_TECHS + who * 0x20;
    uint32_t table = ram_u32(c + CH_EXP_TABLE);
    uint32_t level = ram_u8(c + CH_LEVEL);
    if (level >= bus_read32(table))
        return false;
    uint32_t need = table + level * 4;
    uint32_t exp = ram_u32(c + CH_EXP);
    if (exp < bus_read32(need))   /* experience needed for the next level */
        return false;
    need += 4;
    do {   /* loc_EE36: one level */
        uint32_t rng = UpdateRNGSeed();
        uint32_t growth = table;
        ram_w8(c + CH_LEVEL, (uint8_t)(ram_u8(c + CH_LEVEL) + 1));
        unsigned v;
        v = ram_u8(c + CH_SKILL) + stat_increase(&rng, &growth); ram_w8(c + CH_SKILL, v > 255 ? 255 : (uint8_t)v);
        v = ram_u8(c + CH_LUCK)  + stat_increase(&rng, &growth); ram_w8(c + CH_LUCK,  v > 255 ? 255 : (uint8_t)v);
        v = ram_u8(c + CH_SPEED) + stat_increase(&rng, &growth); ram_w8(c + CH_SPEED, v > 255 ? 255 : (uint8_t)v);
        ram_w16(c + CH_DEFENSE, (uint16_t)(ram_u16(c + CH_DEFENSE) + stat_increase(&rng, &growth)));
        ram_w16(c + CH_ATTACK,  (uint16_t)(ram_u16(c + CH_ATTACK)  + stat_increase(&rng, &growth)));
        ram_w16(c + CH_MAX_TP,  (uint16_t)(ram_u16(c + CH_MAX_TP)  + stat_increase(&rng, &growth)));
        ram_w16(c + CH_MAX_HP,  (uint16_t)(ram_u16(c + CH_MAX_HP)  + stat_increase(&rng, &growth)));
        /* Technique growth: one bit per level in the member's table. */
        uint32_t g = ram_u32(c + CH_TECH_GROWTH);
        unsigned lv = ram_u8(c + CH_LEVEL);
        g += lv >> 3;
        unsigned bit = 16 - (lv & 7);
        if (bus_read8(g) & (1u << (bit & 7))) {
            unsigned step = ram_u8(c + CH_TECH_STEP);
            ram_w8(c + CH_TECH_STEP, (uint8_t)(step + 1));
            step = (step & 3) * 2;
            unsigned lvl_at = bus_read8(BATTLE_TECH_GROWTH + step + 1);
            unsigned cnt_at = bus_read8(BATTLE_TECH_GROWTH + step);
            for (int k = 0; k < 4; k++) {
                uint32_t t = techs + (uint32_t)k * 8;
                uint8_t l = ram_u8(t + lvl_at);
                if (l) {
                    ram_w8(t + lvl_at, (uint8_t)(l + 1));
                    ram_w8(t + cnt_at, (uint8_t)(ram_u8(t + cnt_at) + 1));
                }
            }
        }
        uint32_t n = bus_read32(need);
        need += 4;
        if (!n || exp < n)
            break;
    } while (1);
    return true;
}

/* $260 / $264: level ups, one member at a time. */
static void r_level_ups(void)
{
    if (routine() == 0x260) {
        ram_w8(B_MEMBER, 0);
        set_routine(0x264);
    }
    for (;;) {
        unsigned who = ram_u8(B_MEMBER);
        ram_w8(B_MEMBER, (uint8_t)(who + 1));
        if (who > members()) {
            ram_w16(B_CURSOR, 0);
            set_routine(0x320);
            wait_message();
            return;
        }
        if (!LevelUpMember(who))
            continue;
        UpdateSFX(SFX_LEVEL_UP);
        ram_w32(RAM_CHAR_NAME_SAVED, RAM_CHAR_STATS + who * 0x80 + CH_NAME);
        panel_clear();
        panel_message(TXT_LEVEL_UP, FG_PANEL_TEXT);
        wait_message();
        return;
    }
}

/* $318: the party has fallen. */
static void r_defeated(void)
{
    ram_w32(RAM_CHAR_NAME_SAVED, PARTY_NAME);
    panel_message(TXT_PARTY_DEFEATED, FG_MESSAGE_TEXT);
    next();
    ram_w8(B_CURSOR, 0);
}

/* $31C: wait (about two seconds or a button), then game over. */
static void r_defeated_wait(void)
{
    ram_w8(B_CURSOR, (uint8_t)((ram_u8(B_CURSOR) + 1) & 0x7F));
    if (ram_u8(B_CURSOR) == 0 || (pressed() & 0x70)) {
        if (ram_u8(B_CURSOR))
            PlaySelectionSound();
        ram_bclr(RAM_GLOBAL_STATUS_FLAGS, 6);   /* dead */
        set_routine(0xFFFF);
    }
}

/* $320: after the victory messages. */
static void r_victory_wait(void)
{
    ram_w8(B_CURSOR, (uint8_t)((ram_u8(B_CURSOR) + 1) & 0x7F));
    if (ram_u8(B_CURSOR) == 0 || (pressed() & 0x70))
        set_routine(0xFFFF);
}

/* ---- the enemy's turn ------------------------------------------------------------- */

/* loc_102E6: a living member, weighted by CharacterTargetChances. */
static int16_t enemy_pick_member(uint32_t *member)
{
    uint32_t rng = UpdateRNGSeed();
    uint32_t row = TARGET_CHANCES + (uint32_t)members() * 16;
    for (int16_t tries = 15; tries >= 0; tries--) {
        rng &= 0xF;
        unsigned slot = bus_read8(row + rng);
        *member = RAM_PRIMARY_OBJ_TABLE + ram_u16(RAM_CHAR_STATS_OFFSETS + slot);
        if (ram_u16(*member + CH_HP))
            return tries;
        rng++;
    }
    return -1;
}

/* $1E0: is the enemy asleep or bound? does it use a technique? */
static void r_enemy_turn(void)
{
    uint8_t rng = (uint8_t)UpdateRNGSeed();
    uint32_t e = 0xFFFF0000u | ram_u16(B_ACTOR);
    uint32_t data = ram_u32(e + EN_DATA);
    uint8_t tech_rate = bus_read8(data + 0xF);
    if (tech_rate && tech_rate >= rng) {
        if (ram_btst(e + EN_STATUS, 1)) {   /* its techniques are sealed */
            uint8_t t = ram_u8(e + 0x0E);
            ram_w8(e + 0x0E, (uint8_t)(t - 1));
            if (t == 0)
                ram_bclr(e + EN_STATUS, 1);
            set_routine(0x194);
            return;
        }
        set_routine(0x1EC);
        return;
    }
    if (ram_btst(e + EN_STATUS, 0)) {   /* asleep */
        uint8_t t = ram_u8(e + 0x0F);
        ram_w8(e + 0x0F, (uint8_t)(t - 1));
        if (t == 0)
            ram_bclr(e + EN_STATUS, 0);
        set_routine(0x194);
        return;
    }
    next();
}

/* $1E4: it attacks a member. */
static void r_enemy_attack(void)
{
    uint32_t m;
    if (enemy_pick_member(&m) < 0) {
        set_routine(0x194);
        panel_party();
        panel_upload();
        return;
    }
    ram_w16(B_TARGET, (uint16_t)m);
    uint32_t e = 0xFFFF0000u | ram_u16(B_ACTOR);
    ram_bclr(BF, BF_HIT);
    ram_bset(e + 0x25, 7);   /* the enemy's attack animation (battle_objs.c) */
    next();
    enemy_attack_damage();
    ram_w32(RAM_CHAR_NAME_SAVED, ram_u32(e + EN_NAME));
    panel_message(TXT_ATTACKS, FG_MESSAGE_TEXT);
}

/* $1E8: once the blow lands, the damage. */
static void r_enemy_hit(void)
{
    if (!ram_btst(BF, BF_HIT))
        return;
    ram_bclr(BF, BF_HIT);
    uint32_t c = 0xFFFF0000u | ram_u16(B_TARGET);
    int32_t hp = (int32_t)ram_u16(c + CH_HP) - ram_u16(B_DAMAGE);
    if (Tweaks_InfiniteHP())   /* cheat: the blow lands but takes nothing */
        hp = ram_u16(c + CH_HP);
    uint32_t text;
    if (hp <= 0) {
        ram_w16(c + CH_HP, 0);
        ram_bset(c + CH_STATUS, 7);
        panel_party();
        ram_w32(RAM_CHAR_NAME_SAVED, c + CH_NAME);
        text = TXT_DIED;
    } else {
        ram_w16(c + CH_HP, (uint16_t)hp);
        ram_w32(RAM_MISC_NAME_SAVED_2, ram_u16(B_DAMAGE));
        panel_party();
        text = TXT_DAMAGE;
    }
    panel_message(text, FG_MESSAGE_TEXT);
    set_routine(0x194);
    UpdateSFX(SFX_STAFF);
    wait_message();
}

/* ---- enemy techniques ----------------------------------------------------------
 *
 * An enemy's technique is in its data: +$C the technique (id * 2, the
 * enemy copies from $48 on) and +$E its power. */

static uint16_t enemy_tech(uint32_t e) { return bus_read16(ram_u32(e + EN_DATA) + 0xC); }

/* $1EC (loc_1039C): its targets. */
static void r_enemy_technique(void)
{
    uint32_t e = actor();
    uint32_t t = ADDR_TechniqueData + (uint32_t)enemy_tech(e) * 4;
    ram_w32(B_ENEMY_TECH, t);
    unsigned code = bus_read8(t + 9);
    if (code == 2) {   /* one member, like an attack */
        uint32_t m;
        if (enemy_pick_member(&m) < 0) {
            set_routine(0x194);
            panel_party();
            panel_upload();
            return;
        }
        ram_w16(B_TARGET, (uint16_t)m);
        ram_w16(RAM_TARGETS, 2);
        ram_w16(RAM_TARGETS + 2, (uint16_t)m);
    } else {
        pick_targets(code, 0);
        if (!targets_found()) {
            set_routine(0x194);
            return;
        }
    }
    ram_w8(B_TECH_SHOWN, 0);
    next();
}

/* $1F0 (loc_10412): the technique on the next target. */
static void r_enemy_tech_cast(void)
{
    uint16_t n = ram_u16(RAM_TARGETS);
    if (!n) {
        set_routine(0x194);
        wait_message();
        return;
    }
    uint32_t target = 0xFFFF0000u | ram_u16(RAM_TARGETS + n);
    uint32_t e = actor();
    ram_w16(B_TARGET, (uint16_t)target);
    ram_bclr(BF, BF_HIT);
    ram_bclr(RAM_D008, 6);
    ram_bset(e + 0x25, 7);   /* the enemy's attack animation */
    uint32_t o = FindFreeSlotInTertObjTable();
    if (o) {
        ram_w32(o, 0);
        ram_w8(o, 0xC0);
        uint16_t effect = bus_read8(ram_u32(B_ENEMY_TECH) + 0xB);
        ram_w16(o + 0x30, effect);
        ram_w32(o + OBJ_UPDATE_ADDR, bus_read32(TECH_OBJECTS + effect));
    }
    BattleTechEffect(e, target, (uint16_t)(enemy_tech(e) / 2), bus_read8(ram_u32(e + EN_DATA) + 0xE));
    ram_w16(RAM_TARGETS, (uint16_t)(n - 2));
    next();
    ram_w8(B_CURSOR, 0);
    if (ram_u8(B_TECH_SHOWN))
        return;
    ram_w8(B_TECH_SHOWN, 0xFF);
    ram_w32(RAM_CHAR_NAME_SAVED, ram_u32(e + EN_NAME));
    ram_w32(RAM_MISC_NAME_SAVED_1, ram_u32(B_ENEMY_TECH));
    panel_message(TXT_USES, FG_MESSAGE_TEXT);
    wait_message();
}

/* $1F8 (loc_1055E): a member takes the technique's damage. */
static void r_enemy_tech_damage(void)
{
    uint32_t c = 0xFFFF0000u | ram_u16(B_TARGET);
    int32_t hp = (int32_t)ram_u16(c + CH_HP) - ram_u16(B_DAMAGE);
    if (Tweaks_InfiniteHP())
        hp = ram_u16(c + CH_HP);
    uint32_t text;
    if (hp <= 0) {
        ram_w16(c + CH_HP, 0);
        ram_bset(c + CH_STATUS, 7);
        panel_party();
        ram_w32(RAM_CHAR_NAME_SAVED, c + CH_NAME);
        text = TXT_DIED;
    } else {
        ram_w16(c + CH_HP, (uint16_t)hp);
        ram_w32(RAM_MISC_NAME_SAVED_2, ram_u16(B_DAMAGE));
        panel_party();
        text = TXT_TECH_DAMAGE;
    }
    panel_message(text, FG_MESSAGE_TEXT);
    /* the colours the effect borrowed */
    ram_w16(RAM_PALETTE_TABLE_BUFFER + 2, bus_read16(TECH_UI_COLOURS));
    ram_w32(RAM_PALETTE_TABLE_BUFFER + 4, bus_read32(TECH_UI_COLOURS + 2));
    ram_w32(RAM_PALETTE_TABLE_BUFFER + 0x20, bus_read32(TECH_UI_COLOURS + 6));
    ram_w32(RAM_PALETTE_TABLE_BUFFER + 0x24, bus_read32(TECH_UI_COLOURS + 10));
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, GSF2_UPDATE_CRAM);
    set_routine(0x1F0);
    wait_message();
}

/* $1F4 (loc_104CC): once the blow and the effect have both landed. */
static void r_enemy_tech_land(void)
{
    if (!ram_btst(BF, BF_HIT) || !ram_btst(RAM_D008, 6))
        return;
    ram_bclr(BF, BF_HIT);
    ram_bclr(RAM_D008, 6);
    set_routine(0x1F0);
    switch (enemy_tech(actor())) {
    case 0x58:   /* Gires: it heals */
        ram_w32(RAM_MISC_NAME_SAVED_2, ram_u16(B_DAMAGE));
        panel_message(TXT_TECH_DAMAGE, FG_MESSAGE_TEXT);
        wait_message();
        return;
    case 0x5C:   /* poison */
        ram_w32(RAM_CHAR_NAME_SAVED, (0xFFFF0000u | ram_u16(B_TARGET)) + CH_NAME);
        panel_message(TXT_EFFECT_ON, FG_MESSAGE_TEXT);
        wait_message();
        return;
    default:   /* Foi, Zan, Gra, Tsu */
        set_routine(0x1F8);
        r_enemy_tech_damage();
        return;
    }
}

/* ---- the table ---------------------------------------------------------------- */

static void r_null(void) {}

static void r_init(void)   /* $0: Battle_Init */
{
    if (ram_u8(B_CURSOR) == 0) {
        ram_w8(B_CURSOR, ram_u8(B_ENEMIES_LEFT));
        next();
    }
}

static void r_build_names(void)   /* $4: the enemy names window */
{
    ram_w16(WV(0x30), 0x44);
    ram_w16(WV(0x32), 0);
    for (uint32_t a = 0; a < 0x220; a += 4)
        ram_w32(BUF_NAMES_FRAME + a, 0);
    uint32_t a = BUF_NAMES;
    ram_w16(a, 0x8096); a += 2;
    for (int i = 0; i < 13; i++, a += 4) ram_w32(a, 0x80978097u);
    ram_w16(a, 0x8896); a += 2 + 0xC;
    for (int r = 0; r < 6; r++) {
        ram_w16(a, 0x8098); a += 2;
        for (int i = 0; i < 13; i++, a += 4) ram_w32(a, 0x801F801Fu);
        ram_w16(a, 0x8898); a += 2 + 0xC;
    }
    ram_w16(a, 0x8099); a += 2;
    for (int i = 0; i < 13; i++, a += 4) ram_w32(a, 0x809A809Au);
    ram_w16(a, 0x8899);

    draw_piece(BATTLE_FRAME_ART, 0xFFFF9CD8u, 0x44);
    /* The names of the groups present, with how many there are. */
    if (ram_u8(B_FORMATION + 1)) Win_SetupText(WIN_GROUP_NAMES + 0x00, 0xFFFF9D70u, 0x8000);
    if (ram_u8(B_FORMATION + 5)) Win_SetupText(WIN_GROUP_NAMES + 0x0C, 0xFFFF9CE8u, 0x8000);
    ram_w16(WV_CHARS_PER_LINE, 0xC);
    if (ram_u8(B_FORMATION + 3)) Win_SetupText(WIN_GROUP_NAMES + 0x06, 0xFFFF9D86u, 0x8000);
    if (ram_u8(B_FORMATION + 7)) Win_SetupText(WIN_GROUP_NAMES + 0x12, 0xFFFF9CFEu, 0x8000);
    next();
    ram_w16(WV_RESTORE_LEFT, 0);
    ram_w16(WV_RESTORE_RIGHT, 0);
    ram_w16(WV_OPEN_LEFT, 0x20);
    ram_w16(WV_OPEN_RIGHT, 0x22);
    Win_LoadAttributes(WIN_BATTLE_MESSAGE);
    Win_SetPosition();
    ram_w8(B_CURSOR2, (uint8_t)ram_u16(WV_WIDTH));
    ram_w8(B_CURSOR, 0);
}

static void r_open_names(void) { Win_OpenStep(BUF_NAMES); }   /* $8 */

typedef void (*BattleStep)(void);

static BattleStep step_for(uint16_t r)
{
    switch (r) {
    case 0x000: return r_init;
    case 0x004: return r_build_names;
    case 0x008: return r_open_names;
    case 0x00C: return r_attack_priority;
    case 0x010: return r_ambushed;
    case 0x014: return r_struck_first;
    case 0x018: return r_setup_regular;
    case 0x01C: return r_after_join;
    case 0x020: return r_open_menu;
    case 0x024: case 0x054: return r_pick_command;
    case 0x028: return r_main_command;
    case 0x02C: return r_pick_member;
    case 0x030: return r_next_member;
    case 0x050: return r_member_menu;
    case 0x058: return r_member_command;
    case 0x05C: return r_attack_weapons;
    case 0x060: return r_attack_targets;
    case 0x064: return r_attack_choose;
    case 0x078: return r_item_menu;
    case 0x07C: case 0x0CC: return r_list_cursor;
    case 0x080: return r_item_pick;
    case 0x084: return r_item_targets;
    case 0x0C8: return r_tech_menu;
    case 0x0D0: return r_tech_pick;
    case 0x0D4: return r_tech_targets;
    case 0x0D8: return r_tech_choose;
    case 0x0DC: case 0x0E0: case 0x0E4: case 0x0E8: case 0x0EC: return r_tech_back;
    case 0x280: case 0x2A8: return r_tech_begin;
    case 0x284: return r_tech_cast;
    case 0x2AC: return r_item_cast;
    case 0x288: case 0x2B0: return r_tech_land;
    case 0x28C: case 0x2B4: return r_tech_done;
    case 0x140: return r_defend;
    case 0x144: return r_defend_choose;
    case 0x148: return defend_target_step;
    case 0x168: return r_escape;
    case 0x16C: return r_escape_failed;
    case 0x170: return r_setup_ambush;
    case 0x174: return r_enemies_only;
    case 0x188: return r_message_button;
    case 0x18C: return r_message_timer;
    case 0x190: return r_round_start;
    case 0x194: return r_next_fighter;
    case 0x198: return r_member_action;
    case 0x19C: return r_check_weapons;
    case 0x1A0: return r_next_weapon;
    case 0x1A4: return r_strike;
    case 0x1A8: return r_strike_hit;
    case 0x1AC: return r_strike_done;
    case 0x1B0: return r_back_to_weapons;
    case 0x1B4: return r_back_to_fighters;
    case 0x1B8: return r_round_over;
    case 0x1BC: return r_new_round;
    case 0x1E0: return r_enemy_turn;
    case 0x1E4: return r_enemy_attack;
    case 0x1E8: return r_enemy_hit;
    case 0x1EC: return r_enemy_technique;
    case 0x1F0: return r_enemy_tech_cast;
    case 0x1F4: return r_enemy_tech_land;
    case 0x1F8: return r_enemy_tech_damage;
    case 0x230: return r_defend_action;
    case 0x258: return r_victory;
    case 0x25C: return r_rewards;
    case 0x260: case 0x264: return r_level_ups;
    case 0x318: return r_defeated;
    case 0x31C: return r_defeated_wait;
    case 0x320: return r_victory_wait;
    default: break;
    }
    if ((r >= 0x078 && r <= 0x0D8) || (r >= 0x280 && r <= 0x2B4) || r == 0x208)
        return r_unported_action;
    return r_null;
}

static void process_battle_routines(void)   /* ProcessBattleRoutines */
{
    if (pressed() & 0x1F)
        ram_bclr(BF, BF_AUTO);
    step_for(routine())();
}

/* ---- the Dark Force (loc_5606) ------------------------------------------------------ */

/* Its picture: a word layout for the left half of plane A, the right half
 * is the same flipped. */
#define DARK_FORCE_LAYOUT      0x005BC0u
#define DARK_FORCE_FORMATION   0x00D854u
#define DARK_FORCE_SCENE       0x3B2
#define DARK_FORCE_BG          0x34
#define MUSIC_DARK_FORCE       0xA1
#define NAME_BODY              0x005F86u
#define NAME_RIGHT_HAND        0x005F8Bu
#define NAME_LEFT_HAND         0x005F92u

void Obj_DarkForceBody(uint32_t o);
void Obj_DarkForceRightHand(uint32_t o);
void Obj_DarkForceLeftHand(uint32_t o);
void Obj_DarkForceFlash(uint32_t o);

/* loc_5A3A */
static void draw_dark_force(void)
{
    for (uint32_t a = 0; a < 0x2000; a += 4)
        ram_w32(RAM_CHUNK_TABLE + a, 0);
    uint16_t base = bus_read16(DARK_FORCE_LAYOUT);
    unsigned w = bus_read16(DARK_FORCE_LAYOUT + 2) + 1u, h = bus_read16(DARK_FORCE_LAYOUT + 4) + 1u;
    uint32_t src = DARK_FORCE_LAYOUT + 6;
    for (unsigned y = 0; y < h; y++)
        for (unsigned x = 0; x < w; x++) {
            uint16_t t = bus_read16(src + (y * w + x) * 2);
            ram_w16(RAM_MAP_LAYOUT_FG + y * 0x80 + x * 2, (uint16_t)(base + t));
            ram_w16(RAM_MAP_LAYOUT_FG + 0x4E + y * 0x80 - x * 2, (uint16_t)((base | 0x800) + t));
        }
    dma_queue_add_vram(RAM_CHUNK_TABLE, 0x00000003u, 0x2000);
}

static void dark_force_part(uint32_t o, uint32_t code, uint32_t name)
{
    ram_w32(o, 0xC0000000u);
    ram_w32(o + OBJ_UPDATE_ADDR, code);
    if (name)
        ram_w32(o + 0x34, name);
    ram_w16(o + 0x40, 0xC000);   /* the part's second slot */
    ram_w32(o + 0x44, 0x005F9Au);
}

static void dark_force_setup(void)
{
    FadeOutMusic();
    ProcessFadeOut();
    VDPDisableDisplay();
    VDPDisableVInterrupt();
    ram_w16(RAM_CAMERA_X_POS, 0);
    ram_w16(RAM_CAMERA_Y_POS, 0);
    ram_w16(RAM_CAMERA_X_POS_COPY, 0);
    ram_w16(RAM_CAMERA_Y_POS_COPY, 0);
    UploadCameraScroll();
    ClearSprites();
    vdp_write_ctrl16(0x8B06);
    dma_queue_add(0, 0x71DEu, 0xB980E602u, 0x400);   /* loc_D2AE: clear VRAM $B980 */
    ram_bclr(BF, BF_UPLOAD_PLANE_A);
    EmptyTertiaryObjTable();
    ram_w16(RAM_BATTLE_BG, DARK_FORCE_BG);
    draw_background();
    ram_w16(RAM_SCENE_ID, DARK_FORCE_SCENE);
    ProcessSceneData();
    draw_background();
    draw_dark_force();
    upload_planes();
    for (int i = 0; i < 8; i++)
        ram_w8(B_FORMATION + (uint32_t)i, bus_read8(DARK_FORCE_FORMATION + (uint32_t)i));
    ram_w8(B_ENEMIES_LEFT, bus_read8(DARK_FORCE_FORMATION + 8));
    ram_w8(B_CURSOR, bus_read8(DARK_FORCE_FORMATION + 9));
    ram_w32(RAM_CHAR_NAME_SAVED + 0x0C, NAME_BODY);
    ram_w32(RAM_CHAR_NAME_SAVED + 0x2C, 1);
    ram_w32(RAM_CHAR_NAME_SAVED + 0x00, NAME_RIGHT_HAND);
    ram_w32(RAM_CHAR_NAME_SAVED + 0x20, 1);
    ram_w32(RAM_CHAR_NAME_SAVED + 0x04, NAME_LEFT_HAND);
    ram_w32(RAM_CHAR_NAME_SAVED + 0x24, 1);
    ram_w16(RAM_ENEMIES_ALIVE, 0x409);
    uint32_t o = RAM_TERTIARY_OBJ_TABLE;
    dark_force_part(o,         0x005F9Cu, NAME_BODY);
    dark_force_part(o + 0x80,  0x0062A6u, NAME_RIGHT_HAND);
    dark_force_part(o + 0x100, 0x00626Eu, NAME_LEFT_HAND);
    dark_force_part(o + 0x180, 0x0065A0u, 0);
    ram_w16(0xFFFFD216u, 0);
    ram_w16(0xFFFFD20Au, 0x28);
    for (uint32_t i = 0; i < 0x50; i += 4)
        ram_w32(0xFFFF4000u + i, 0xFFC00000u);
    dma_queue_add(0xFFFF4000u, 0x70C6u, 0, 0x50);
    RunTertiaryObjs();
    VDPEnableVInterrupt();
    VDPEnableDisplay();
    UpdateSoundQueue(MUSIC_DARK_FORCE);
    ProcessFadeIn();
}

/* loc_57CA: after the Dark Force falls, the party stands on the map again
 * and the end of the game follows (MainGame_Ending). */
static void dark_force_beaten(void)
{
    ram_bset(0xFFFFD009u, 6);
    ram_w16(0xFFFFD216u, 0x98);
    ram_w16(0xFFFFD21Cu, 0x14);
    ram_w16(0xFFFFD20Au, 0xC0);
    ram_w16(RAM_PRIMARY_OBJ_TABLE, 0xC100);
    ram_w16(RAM_PRIMARY_OBJ_TABLE + OBJ_ROUTINE, 4);
    for (uint32_t c = RAM_PRIMARY_OBJ_TABLE + 0x80; c <= RAM_PRIMARY_OBJ_TABLE + 0x280; c += 0x80) {
        ram_w32(c + OBJ_UPDATE_ADDR, ADDR_Obj_MapCharacter);
        ram_w16(c + OBJ_ROUTINE, 4);
    }
}

/* ---- MainGame_Battle --------------------------------------------------------------- */

static void battle_main_loop(void);

void MainGame_Battle(void)
{
    ram_w16(B_SAVED_ROUTINE, 0);
    ram_w16(B_CURSOR, 0);
    set_routine(0);
    ram_w8(B_COMMAND, 0);
    ram_w8(B_MEMBER, 0);
    ram_w32(B_EXPERIENCE, 0);
    ram_w32(B_MESETA, 0);
    ram_w8(B_RIMIT, 0);
    ram_w16(B_CAM_X, ram_u16(RAM_CAMERA_X_POS));
    ram_w16(B_CAM_Y, ram_u16(RAM_CAMERA_Y_POS));
    ram_w16(B_CAM_X2, ram_u16(RAM_CAMERA_X_POS_COPY));
    ram_w16(B_CAM_Y2, ram_u16(RAM_CAMERA_Y_POS_COPY));
    ram_w16(B_SCENE, ram_u16(RAM_SCENE_ID));
    ram_bclr(BF, BF_AUTO);
    Win_LoadAttributes(WIN_BATTLE_MESSAGE);
    ram_w16(WV_ROW_SKIP, 0);
    ram_w16(WV_ROW_STRIDE, ram_u16(WV_WIDTH));
    ram_w8(RAM_SOUND_QUEUE_SAVED, ram_u8(RAM_SOUND_QUEUE));
    ram_bset(RAM_PRIMARY_OBJ_TABLE, 1);
    if (ram_btst(RAM_D008, 1)) {
        dark_force_setup();
        battle_main_loop();
        return;
    }
    Tweaks_SetFieldFading(true);   /* the map zoom stays through the flash */
    FadeToWhite();
    Tweaks_SetFieldFading(false);
    VDPDisableDisplay();
    UpdateSoundQueue(MUSIC_BATTLE_START);
    VDPDisableVInterrupt();
    ram_w16(RAM_SCENE_ID, SCENE_BATTLE);
    ProcessSceneData();
    RunPrimaryObjs();
    ram_w16(RAM_CAMERA_X_POS, 0);
    ram_w16(RAM_CAMERA_Y_POS, 0);
    ram_w16(RAM_CAMERA_X_POS_COPY, 0);
    ram_w16(RAM_CAMERA_Y_POS_COPY, 0);
    UploadCameraScroll();
    ClearSprites();
    ClearPlaneA();
    vdp_write_ctrl16(0x8B06);   /* scroll by 8-line bands and 2-cell columns */
    vdp_write_ctrl16(0x9293);   /* window plane: rows from the bottom */
    dma_queue_add(0, 0x71DEu, 0xB980E602u, 0x400);   /* loc_D2AE: clear VRAM $B980 */
    ram_bclr(BF, BF_UPLOAD_PLANE_A);
    EmptyTertiaryObjTable();
    draw_background();
    load_enemies();
    upload_planes();
    VDPEnableVInterrupt();
    VDPEnableDisplay();
    FadeFromWhite();
    battle_main_loop();
}

/* Battle_MainLoop, then MainGameBattle_Exit. */
static void battle_main_loop(void)
{
    for (;;) {
        WaitVBlankAndGamePause();
        if (routine() & 0x8000)
            break;
        process_battle_routines();
        Battle_DoScroll();
        RunPrimaryObjs();
        RunTertiaryObjs();
        BuildSprites();
        if (ram_btst(BF, BF_UPLOAD_PLANE_A)) {
            ram_bclr(BF, BF_UPLOAD_PLANE_A);
            dma_queue_add_vram(RAM_MAP_LAYOUT_FG, 0x00000003u, 0x800);
        }
    }

    /* MainGameBattle_Exit */
    if (ram_btst(RAM_D008, 1)) {
        ram_bclr(RAM_D008, 1);
        dark_force_beaten();
    }
    ram_w16(RAM_SCENE_ID, ram_u16(B_SCENE));
    FadeOutMusic();
    ProcessFadeOut();
    VDPDisableDisplay();
    VDPDisableVInterrupt();
    if (!ram_btst(RAM_GLOBAL_STATUS_FLAGS, 6)) {
        ram_bclr(RAM_PRIMARY_OBJ_TABLE, 1);
        MainGame_GameOver();   /* does not return: the game starts again */
    }
    EmptyTertiaryObjTable();
    ram_w16(RAM_ENEMY_LIST, 0);
    ram_w16(RAM_ENEMY_COUNT, 0);
    ram_w16(RAM_PARTY_LIST, 0);
    ram_w16(RAM_PARTY_LIST_2, 0);
    if (ram_btst(BF, BF_SCRIPTED)) {
        ram_bclr(BF, BF_SCRIPTED);
        scripted_aftermath();
    }
    ram_w8(BF, 0);
    ram_bset(RAM_PRIMARY_OBJ_TABLE, 0);
    RunPrimaryObjs();
    ram_w16(RAM_CAMERA_X_POS, ram_u16(B_CAM_X));
    ram_w16(RAM_CAMERA_Y_POS, ram_u16(B_CAM_Y));
    ram_w16(RAM_CAMERA_X_POS_COPY, ram_u16(B_CAM_X2));
    ram_w16(RAM_CAMERA_Y_POS_COPY, ram_u16(B_CAM_Y2));
    UploadCameraScroll();
    vdp_write_ctrl16(0x8B00);
    vdp_write_ctrl16(0x9100);
    vdp_write_ctrl16(0x9200);
    ram_w16(WINVARS, 0);
    ProcessSceneData();
    DrawFullMap();
    ram_w8(RAM_JOYPAD_HELD_1, 0);
    ram_w8(RAM_JOYPAD_PRESSED_1, 0);
    RunPrimaryObjs();
    RunSecondaryObjs();
    BuildSprites();
    UpdateSoundQueue(ram_u8(RAM_SOUND_QUEUE_SAVED));
    VDPEnableVInterrupt();
    VDPEnableDisplay();
    Tweaks_SetFieldFading(true);
    ProcessFadeIn();
    Tweaks_SetFieldFading(false);
}
