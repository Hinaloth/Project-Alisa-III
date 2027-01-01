/*
 * shuttle.c - the shuttles of Ayn's and Nial's quests (disasm: loc_19516 ..
 * loc_196A2, Obj_AzuraShuttle $19758, Obj_DahliaShuttle $19778,
 * Obj_AeroneShuttle $19798, Obj_TechnaDungnShuttle $197B8,
 * Obj_SpaceTravelShuttle $19704, Obj_ShuttleSound $194E4).
 *
 * A shuttle sprite waits at its dock. When the leader walks to it, the
 * party is walked aboard, the screen shakes, and the shuttle flies off;
 * then the game event object is borrowed for the flight itself: a list of
 * scene changes, lines of dialogue and camera moves (ShuttleScriptsOffs
 * $19A82, picked by $FFFFD128). At the end the event object gets its own
 * code back.
 */
#include "game.h"
#include "tweaks.h"
#include "rando.h"
#include "rom_addresses.h"

#define RAM_SHUTTLE_TRIP   0xFFFFD128u   /* word: offset in ShuttleScriptsOffs */
#define RAM_SAVED_EVENT    0xFFFFD15Au   /* long: the event code to go back to */
#define SHUTTLE_SCRIPTS    0x019A82u
#define ADDR_FLIGHT_OUT    0x019546u
#define ADDR_FLIGHT_BACK   0x019572u
#define FLIGHT_DATA        0x3C          /* long: next entry */
#define FLIGHT_CAMERA_DX   0x1E
#define SHUTTLE_TRIP       0x3E          /* word: which trip boarding starts */

#define EVENT_AZURA_SPACESHIP_BOARD  0x30
#define EVENT_AZURA                  0x31
#define EVENT_DAHLIA_SPACESHIP_BOARD 0x50
#define EVENT_DAHLIA                 0x51
#define SFX_SHUTTLE        0xDD
#define SFX_LIFT_OFF       0xCA
#define SFX_LANDED         0xE3
#define MUSIC_SATELLITE    0xA3
#define GEN_AYN 1
#define GEN_NIAL 2

/* The port's Randomizer: a flight can interrupt an event that is counting
 * something, so the event object is put back whole at the landing. */
static uint8_t s_event[0x40];
static bool    s_event_kept;

static bool tick(uint32_t obj, uint8_t mask)
{
    uint8_t c = (uint8_t)((ram_u8(obj + OBJ_FRAME_COUNTER) + 1) & mask);
    ram_w8(obj + OBJ_FRAME_COUNTER, c);
    return c == 0;
}

static void next_routine(uint32_t obj) { ram_w16(obj + OBJ_ROUTINE, (uint16_t)(ram_u16(obj + OBJ_ROUTINE) + 4)); }
static uint16_t take_word(uint32_t ev)
{
    uint32_t p = ram_u32(ev + FLIGHT_DATA);
    ram_w32(ev + FLIGHT_DATA, p + 2);
    return bus_read16(p);
}

/* loc_19516: a shuttle has asked for its flight. */
void Shuttle_CheckRequest(uint32_t ev)
{
    if (!ram_btst(0xFFFFD008u, 5))
        return;
    ram_bclr(0xFFFFD008u, 5);
    s_event_kept = Rando_Eras();
    for (uint32_t i = 0; i < sizeof s_event; i++)
        s_event[i] = ram_u8(ev + i);
    ram_w16(ev + OBJ_FRAME_COUNTER, 1);   /* shake by one pixel */
    uint32_t t = SHUTTLE_SCRIPTS + ram_u16(RAM_SHUTTLE_TRIP);
    t += bus_read16(t);
    ram_w32(RAM_SAVED_EVENT, ram_u32(ev + OBJ_UPDATE_ADDR));
    ram_w32(ev + OBJ_UPDATE_ADDR, bus_read32(t));
    ram_w32(ev + FLIGHT_DATA, t + 4);
    ram_w16(ev + OBJ_ROUTINE, 0);
}

/* ---- the flight steps ---------------------------------------------------- */

static void wait_lift_off(uint32_t ev)   /* loc_1959E: the camera shakes */
{
    if (ram_btst(0xFFFFD008u, 4)) {
        ram_bclr(0xFFFFD008u, 4);
        UpdateSFX(SFX_SHUTTLE);
        next_routine(ev);
    }
    int8_t d = (int8_t)ram_u8(ev + OBJ_FRAME_COUNTER + 1);
    ram_w16(RAM_CAMERA_X_POS, (uint16_t)(ram_u16(RAM_CAMERA_X_POS) + d));
    ram_w16(RAM_CAMERA_X_POS_COPY, (uint16_t)(ram_u16(RAM_CAMERA_X_POS_COPY) + d));
    ram_w8(ev + OBJ_FRAME_COUNTER + 1, (uint8_t)-d);
}

static void next_scene(uint32_t ev)   /* loc_195D2: after half a second */
{
    if (!tick(ev, 0x1F))
        return;
    ram_w16(RAM_SCENE_ID_SAVED, take_word(ev));
    ram_w16(RAM_SCENE_X_POS, take_word(ev));
    ram_w16(RAM_SCENE_Y_POS, take_word(ev));
    uint16_t screen = take_word(ev);
    ram_w8(RAM_SCREEN_X_POS, (uint8_t)(screen >> 8));
    ram_w8(RAM_SCREEN_Y_POS, (uint8_t)screen);
    ram_bset(0xFFFFD009u, 2);   /* keep the music */
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 4);
    next_routine(ev);
}

static void scroll_then_next_scene(uint32_t ev)   /* loc_195CA */
{
    ram_w16(RAM_CAMERA_X_POS, (uint16_t)(ram_u16(RAM_CAMERA_X_POS) + ram_u16(ev + FLIGHT_CAMERA_DX)));
    next_scene(ev);
}

static void first_line(uint32_t ev)   /* loc_1960C: the music of space */
{
    if (!tick(ev, 0x1F))
        return;
    uint16_t script = take_word(ev);
    ram_w16(RAM_SCRIPT_OFFSET, script);
    if (script) {
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 2);
        UpdateSoundQueue(MUSIC_SATELLITE);
    }
    ram_w16(ev + FLIGHT_CAMERA_DX, take_word(ev));
    next_routine(ev);
}

static void in_space(uint32_t ev)   /* loc_19644: two seconds drifting */
{
    if (tick(ev, 0x7F)) {
        ram_w16(0xFFFFD216u, (uint16_t)(ram_u16(0xFFFFD216u) + take_word(ev)));
        uint16_t script = take_word(ev);
        ram_w16(RAM_SCRIPT_OFFSET, script);
        if (script)
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 2);
        ram_w16(ev + FLIGHT_CAMERA_DX, take_word(ev));
        next_routine(ev);
    }
    ram_w16(RAM_CAMERA_X_POS, (uint16_t)(ram_u16(RAM_CAMERA_X_POS) + ram_u16(ev + FLIGHT_CAMERA_DX)));
}

static void last_line(uint32_t ev)   /* loc_1967C */
{
    if (!tick(ev, 0x3F))
        return;
    uint16_t script = take_word(ev);
    ram_w16(RAM_SCRIPT_OFFSET, script);
    if (script)
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, 2);
    next_routine(ev);
}

static void landed(uint32_t ev)   /* loc_196A2: the event object's own code again */
{
    ram_bclr(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_NO_PRIMARY_OBJS);
    Tweaks_SetRide(false);
    Tweaks_SetFlight(false);
    if (s_event_kept)
        for (uint32_t i = 0; i < sizeof s_event; i++)
            ram_w8(ev + i, s_event[i]);
    s_event_kept = false;
    ram_w32(ev + OBJ_UPDATE_ADDR, ram_u32(RAM_SAVED_EVENT));
    ram_bclr(0xFFFFD009u, 2);
    UpdateSFX(SFX_LANDED);
}

typedef void (*FlightStep)(uint32_t ev);

static void fly(uint32_t ev, const FlightStep *steps, unsigned n)
{
    unsigned i = ram_u16(ev + OBJ_ROUTINE) / 4u;
    if (i < n)
        steps[i](ev);
}

/* Out: the dock, the spaceship, space, the arrival. */
void Shuttle_FlightOut(uint32_t ev)
{
    static const FlightStep steps[] = { wait_lift_off, next_scene, next_scene, next_scene, first_line,
                                        in_space, scroll_then_next_scene, last_line, landed };
    fly(ev, steps, sizeof steps / sizeof steps[0]);
}

/* Back: space first, then the spaceship and the dock. */
void Shuttle_FlightBack(uint32_t ev)
{
    static const FlightStep steps[] = { wait_lift_off, next_scene, first_line, in_space,
                                        scroll_then_next_scene, next_scene, next_scene, last_line, landed };
    fly(ev, steps, sizeof steps / sizeof steps[0]);
}

/* ---- the shuttles at their docks ------------------------------------------ */

typedef struct Shuttle {
    uint32_t mappings;
    uint16_t x, y;
    bool     along_x;    /* the leader walks up along x (else along y) */
    uint16_t at;         /* the leader's other coordinate when at the door */
    uint16_t from;       /* start of the 65-pixel door range */
    uint8_t  walk;       /* the joypad direction the party is walked aboard */
    uint8_t  board_flag; /* set when boarded */
    uint8_t  trip_flag;  /* set when it lifts off */
    int16_t  speed;      /* added to the speed each frame after lift-off */
} Shuttle;

static bool boarded_before(void)
{
    return ram_u8(RAM_EVENT_FLAGS + EVENT_AZURA_SPACESHIP_BOARD) ||
           ram_u8(RAM_EVENT_FLAGS + EVENT_DAHLIA_SPACESHIP_BOARD);
}

static void shuttle_draw(uint32_t obj)
{
    Obj_SpritePosOnScreenTest(obj);
    Obj_LoadSprite(obj);
}

static void shuttle(uint32_t obj, const Shuttle *s, uint16_t trip)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00:
        UpdateSFX(SFX_SHUTTLE);   /* as in the original, even before anything happens */
        ram_w32(obj + OBJ_MAPPINGS, s->mappings);
        ram_w16(obj + OBJ_X_POS, s->x);
        ram_w16(obj + OBJ_Y_POS, s->y);
        ram_w16(obj + SHUTTLE_TRIP, trip);
        ram_w16(obj + OBJ_SPRITE_TYPE, 0x14);
        ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        ram_w16(obj + OBJ_MAPPING_FRAME, 0);
        ram_w16(obj + OBJ_ART_TILE, 0x4000);
        ram_w16(obj + OBJ_ROUTINE, 4);
        break;
    case 0x04: {   /* the leader comes to the door: walk the party in */
        uint16_t px = ram_u16(RAM_MAP_CONTROLS + OBJ_X_POS), py = ram_u16(RAM_MAP_CONTROLS + OBJ_Y_POS);
        uint16_t fixed = s->along_x ? py : px, moving = s->along_x ? px : py;
        if (fixed == s->at &&
            (int16_t)((uint16_t)(s->from - moving) ^ (uint16_t)(s->from + 0x41 - moving)) < 0) {
            ram_bset(RAM_GLOBAL_STATUS_FLAGS, 2);
            ram_w8(RAM_CUTSCENE_JOYPAD_INPUT, s->walk);
            ram_w16(obj + OBJ_FRAME_COUNTER, 0);
            ram_w16(obj + OBJ_ROUTINE, 8);
        }
        break;
    }
    case 0x08:   /* aboard: the party disappears */
        if (tick(obj, 0x3F)) {
            ram_bclr(RAM_GLOBAL_STATUS_FLAGS, 2);
            ram_w16(RAM_CUTSCENE_JOYPAD_INPUT, 0);
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_NO_PRIMARY_OBJS);
            Tweaks_SetRide(true);   /* the port: Fast hurries the flight */
            Tweaks_SetFlight(true);   /* and the minimap waits for the landing */
            ram_w16(obj + OBJ_ROUTINE, 0x0C);
            UpdateSFX(SFX_SHUTTLE);
        }
        break;
    case 0x0C:   /* the flight is asked for */
        if (tick(obj, 0x0F)) {
            ram_w16(obj + OBJ_ROUTINE, 0x10);
            ram_w16(RAM_SHUTTLE_TRIP, ram_u16(obj + SHUTTLE_TRIP));
            ram_bset(0xFFFFD008u, 5);
            ram_w8(RAM_EVENT_FLAGS + s->board_flag, 0xFF);
        }
        break;
    case 0x10:   /* lift-off */
        if (tick(obj, 0x3F)) {
            UpdateSFX(SFX_LIFT_OFF);
            ram_w16(obj + OBJ_ROUTINE, 0x14);
            ram_w16(obj + 0x1E, 0);
            ram_bset(0xFFFFD008u, 4);
            ram_w8(RAM_EVENT_FLAGS + s->trip_flag, 0xFF);
        }
        break;
    default:   /* it speeds away sideways */
        ram_w16(obj + 0x1E, (uint16_t)(ram_u16(obj + 0x1E) + s->speed));
        ram_w16(obj + OBJ_X_POS, (uint16_t)(ram_u16(obj + OBJ_X_POS) + ((int16_t)ram_u16(obj + 0x1E) >> 4)));
        break;
    }
    shuttle_draw(obj);
}

void Obj_AzuraShuttle(uint32_t obj)
{
    static const Shuttle s = { 0x02144Cu, 0x120, 0x0B8, true, 0x100, 0x108, 1,
                               EVENT_AZURA_SPACESHIP_BOARD, EVENT_AZURA, -8 };
    shuttle(obj, &s, 4);   /* back from Azura */
}

void Obj_DahliaShuttle(uint32_t obj)
{
    static const Shuttle s = { 0x021454u, 0x440, 0x0B8, true, 0x0F0, 0x420, 1,
                               EVENT_DAHLIA_SPACESHIP_BOARD, EVENT_DAHLIA, 8 };
    shuttle(obj, &s, 0x0A);   /* back from Dahlia */
}

void Obj_AeroneShuttle(uint32_t obj)
{
    static const Shuttle s = { 0x02143Cu, 0x130, 0x158, false, 0x180, 0x140, 4,
                               EVENT_DAHLIA_SPACESHIP_BOARD, EVENT_DAHLIA, -8 };
    bool talk = !boarded_before() && !Rando_NotHere(GEN_NIAL);
    shuttle(obj, &s, talk ? 6 : 8);   /* to Dahlia, with the talk only the first time */
}

void Obj_TechnaDungnShuttle(uint32_t obj)
{
    static const Shuttle s = { 0x021444u, 0x1E0, 0x2B8, false, 0x1A0, 0x2A8, 8,
                               EVENT_AZURA_SPACESHIP_BOARD, EVENT_AZURA, 8 };
    if (ram_u16(obj + OBJ_ROUTINE) == 0 && ram_u16(RAM_GENERATION_INDEX) != GEN_AYN) {
        ram_w16(obj, 0);
        return;
    }
    shuttle(obj, &s, boarded_before() ? 2 : 0);   /* to Azura, with the talk only the first time */
}

/* The shuttle drawn in the spaceship hangars and in space ($01 picks the
 * position, the trip the sprite). */
#define SHUTTLE_POSITIONS 0x019C1Au
#define SHUTTLE_SPRITES   0x019C3Au

static void space_shuttle_init(uint32_t obj)
{
    uint32_t p = SHUTTLE_POSITIONS + ram_u8(obj + OBJ_SUBTYPE);
    ram_w16(obj + OBJ_X_POS, bus_read16(p));
    ram_w16(obj + OBJ_Y_POS, bus_read16(p + 2));
    ram_w32(obj + OBJ_MAPPINGS, bus_read32(SHUTTLE_SPRITES + ram_u16(RAM_SHUTTLE_TRIP) * 2u));
    ram_w16(obj + OBJ_ART_TILE, 0x4000);
    ram_w16(obj + OBJ_SPRITE_TYPE, 0x14);
    ram_w16(obj + OBJ_ROUTINE, 4);
    Obj_SpritePosOnScreenTest(obj);
}

void Obj_SpaceTravelShuttle(uint32_t obj)
{
    if (ram_u16(obj + OBJ_ROUTINE) == 0)
        space_shuttle_init(obj);
    Obj_LoadSpriteInFront(obj);
}

/* Unused: the same, slowing down to a stop. */
void Obj_SpaceTravelShuttleUnused(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00:
        space_shuttle_init(obj);
        Obj_LoadSpriteInFront(obj);
        return;
    case 0x04:
        ram_w16(obj + 0x1E, 0xC8);
        ram_w16(obj + OBJ_ROUTINE, 8);
        /* fallthrough */
    case 0x08: {
        uint16_t v = ram_u16(obj + 0x1E);
        uint16_t n = (uint16_t)(v - 8);
        if (v <= 8)
            ram_w16(obj + OBJ_ROUTINE, 0x0C);
        ram_w16(obj + 0x1E, n);
    }
        /* fallthrough */
    default:
        Obj_SpritePosOnScreenTest(obj);
        Obj_LoadSpriteInFront(obj);
        return;
    }
}

/* A shuttle's engine heard a few frames after arriving. */
void Obj_ShuttleSound(uint32_t obj)
{
    if (ram_u16(obj + OBJ_ROUTINE) == 0) {
        ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        ram_w16(obj + OBJ_ROUTINE, 4);
    }
    if (tick(obj, 3)) {
        UpdateSFX(SFX_SHUTTLE);
        ram_w16(obj, 0);
    }
}

/* Obj_SpaceTravelAlisaIII: the Alisa III drifting past in space during a
 * flight, drawn at a screen position (the trip picks where it starts, how
 * fast it goes and what is drawn behind it). */
#define ALISA_TRIPS     0x019BC6u   /* per trip: speed, then plane pictures */
#define ALISA_POSITIONS 0x019C52u

void Obj_SpaceTravelAlisaIII(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00: {
        uint16_t trip = ram_u16(RAM_SHUTTLE_TRIP);
        uint32_t t = ALISA_TRIPS + trip;
        t += bus_read16(t);
        ram_w16(obj + 0x1E, bus_read16(t));
        SpaceDrawStars();
        DrawPlaneMaps(t + 2);
        SpaceShipInit(obj);
        ram_w32(obj + OBJ_MAPPINGS, 0x0218DCu);
        ram_w16(obj + OBJ_ART_TILE, 0x4000);
        uint32_t p = ALISA_POSITIONS + trip * 2u;
        ram_w16(obj + OBJ_SPRITE_X_POS, bus_read16(p));
        ram_w16(obj + OBJ_SPRITE_Y_POS, bus_read16(p + 2));
        QueueMapLayoutsToVRAM();
    }
        /* fallthrough */
    case 0x04:   /* it moves every other frame */
        ram_w16(obj + OBJ_SPRITE_X_POS, (uint16_t)(ram_u16(obj + OBJ_SPRITE_X_POS) + ram_u16(obj + 0x1E)));
        ram_w16(obj + OBJ_ROUTINE, (uint16_t)(ram_u16(obj + OBJ_ROUTINE) + 4));
        Obj_LoadSprite(obj);
        return;
    default:
        ram_w16(obj + OBJ_ROUTINE, (uint16_t)(ram_u16(obj + OBJ_ROUTINE) - 4));
        Obj_LoadSprite(obj);
        return;
    }
}
