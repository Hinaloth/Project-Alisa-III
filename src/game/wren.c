/*
 * wren.c - Wren's transformations: the car he turns into on the world maps
 * becomes the Aquaskimmer at a dock, the Aerojet at an airport and the
 * Submersible over the sunken palace, and turns back the same way
 * (disasm: MainGame_WrenTransform $18D16, Obj_WrenTransfSequence $18A54,
 * Obj_Submersible / Obj_Aerojet / Obj_Aquaskimmer $1900C..$1902C,
 * Obj_Airport $19166, Obj_Dock $1A7E8, Obj_SunkenPalace $1A9C6 and the
 * small objects around them).
 *
 * wren_transform_index says which way it goes: 0 Aquaskimmer, 2
 * Submersible, 4 Aerojet; 6, 8 and $A turn the Aquaskimmer, Submersible or
 * Aerojet back into Wren. While a vehicle is out, the party's objects are
 * stopped (GSF4 bit 6), map_controls+1 has the vehicle's bit (2 Aerojet,
 * 3 Submersible, 4 Aquaskimmer) and $D13C/$D13E hold its position.
 */
#include "game.h"
#include "tweaks.h"
#include "rom_addresses.h"
#include "window.h"

#define RAM_WREN_TRANSFORM_INDEX 0xFFFFD138u
#define RAM_VEHICLE_X            0xFFFFD13Cu
#define RAM_VEHICLE_Y            0xFFFFD13Eu
#define RAM_VEHICLE_MODE         (RAM_MAP_CONTROLS + 1)
#define MODE_AEROJET     2
#define MODE_SUBMERSIBLE 3
#define MODE_AQUASKIMMER 4

#define GSF2_SCENE_RELOAD 4
#define GSF4_REVERT    0
#define GSF4_TRANSFORM 1

#define SCENE_WREN_TRANSFORM 0x238
#define SCENE_LANDEN_WORLD   0x000
#define SCENE_SUNKEN_PALACE  0x040
#define MUSIC_WREN           0x9E
#define SFX_WREN_TRANSFORM   0xD3
#define SFX_AQUASKIMMER      0xDA
#define SFX_SUBMERSIBLE      0xDB

#define ADDR_Obj_Aquaskimmer 0x01902Cu
#define ADDR_Obj_Submersible 0x01900Cu
#define ADDR_Obj_Aerojet     0x01901Cu
#define ADDR_Obj_Airport     0x019166u
#define SPRMAP_VEHICLE       0x021A1Cu
#define SPRMAP_PARKED_SUB    0x02167Au

#define CHEST_LAYA_PENDANT 0x2C
#define CHEST_AQUA_PARTS   0x2E
#define CHEST_SUB_PARTS    0x3A
#define CHEST_AERO_PARTS   0x42

static uint16_t transform_index(void) { return ram_u16(RAM_WREN_TRANSFORM_INDEX); }
static bool mode(int bit) { return ram_btst(RAM_VEHICLE_MODE, bit); }
static bool chest(uint8_t id) { return Tweaks_HavePart(id); }   /* the port: or in a bag */
static void next_routine(uint32_t obj) { ram_w16(obj + OBJ_ROUTINE, (uint16_t)(ram_u16(obj + OBJ_ROUTINE) + 4)); }

static void request(uint16_t index, bool revert)
{
    ram_w16(RAM_WREN_TRANSFORM_INDEX, index);
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_TRANSFORM);
    if (revert)
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_REVERT);
}

/* The original's range test: true when `lo` and `hi`, both taken relative
 * to the same point, have different signs, i.e. lo <= p < hi (16 bits). */
static bool straddles(uint16_t lo, uint16_t hi) { return (int16_t)(lo ^ hi) < 0; }

/* ---- the transformation picture (Obj_WrenTransfSequence) -------------------
 * A square of rings around the middle of the screen; Wren's sprite changes
 * frame by frame into the vehicle (or back) while the rings are wiped away
 * and the colours flash. Then the line of text, and the screen ends. */

#define SEQ_FRAME_LISTS  0x018C9Eu   /* 3 lists of 6 frames, by vehicle */
#define SEQ_FLASH        0x018C12u   /* 4 colours */
#define SEQ_SCRIPTS      0x018CF2u   /* by transform index, from GameScript2 */
#define GAMESCRIPT2_FROM_GAMESCRIPT 0xA4B6u   /* GameScript2 - GameScript */
#define RING_CENTRE      0xFFFF3928u          /* in map_layout_bg */

/* loc_18C42: a square ring of `size` around the centre of plane B, drawn
 * with tile `tile`; returns the tile for the next ring (the palette line
 * goes round, and from ring 5 inwards the rings are blank). */
static uint16_t draw_ring(uint16_t size, uint16_t tile)
{
    size &= 0x1F;
    uint32_t a = RING_CENTRE - 0x82u * (size + 1u);
    uint16_t side = (uint16_t)(size * 2);
    for (int i = 0; i <= side; i++, a += 2) ram_w16(a, tile);   /* top */
    a -= 2;
    for (int i = 0; i <= side; i++, a += 0x80) ram_w16(a, tile);   /* right */
    a -= 0x7E;
    for (int i = 0; i <= side; i++) { a -= 2; ram_w16(a, tile); }  /* bottom */
    for (int i = 0; i <= side; i++, a -= 0x80) ram_w16(a, tile);   /* left */
    tile = (uint16_t)((tile + 0x2000) & 0x7FFF);
    if (size == 5)
        tile = 0;
    return tile;
}

/* loc_18BE4: colour 2 of the four palette lines from the flash table. */
static void flash(uint16_t phase)
{
    for (int line = 0; line < 4; line++, phase = (uint16_t)(phase + 2)) {
        phase &= 6;
        ram_w16(RAM_PALETTE_TABLE_BUFFER + (uint32_t)line * 0x20 + 4, bus_read16(SEQ_FLASH + phase));
    }
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, GSF2_UPDATE_CRAM);
}

static uint16_t ror(uint16_t v, int n) { return (uint16_t)((v >> n) | (v << (16 - n))); }

static void flash_forward(uint32_t obj) { flash(ror(ram_u16(obj + OBJ_FRAME_COUNTER), 2)); }   /* loc_18BCC */
static void flash_back(uint32_t obj)                                                          /* loc_18BD6 */
{
    uint16_t d = (uint16_t)(ror(ram_u16(obj + OBJ_FRAME_COUNTER), 2) & 6);
    flash((uint16_t)(6 - d));
}

static void seq_draw(uint32_t obj)
{
    Obj_SpritePosOnScreenTest(obj);
    Obj_LoadSprite(obj);
}

void Obj_WrenTransfSequence(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00: {
        uint16_t tile = 0x1F;
        for (int size = 0x10; size >= 0; size--)
            tile = draw_ring((uint16_t)size, tile);
        QueueMapLayoutsToVRAM();
        ram_w16(obj + OBJ_X_POS, 0x128);
        ram_w16(obj + OBJ_Y_POS, 0x108);
        ram_w16(obj + OBJ_SPRITE_TYPE, 0x14);
        ram_w16(obj + OBJ_ART_TILE, 0x2000);
        ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        ram_w16(obj + OBJ_ROUTINE, 4);
    }
        /* fallthrough */
    case 0x04: {   /* the sprite turns, one frame every 8 */
        uint16_t index = transform_index();
        bool back = index >= 6;
        if (back)
            index = (uint16_t)(index - 6);
        uint32_t frames = bus_read32(SEQ_FRAME_LISTS + index * 2u);
        uint16_t t = (uint16_t)(ram_u16(obj + OBJ_FRAME_COUNTER) + 1);
        ram_w16(obj + OBJ_FRAME_COUNTER, t);
        uint16_t n;
        if (!back) {   /* loc_18B8A */
            if (t == 0x28)
                next_routine(obj);
            n = (uint16_t)((t & 0x78) >> 1);
        } else {       /* loc_18BAA */
            uint16_t d = (uint16_t)(t - 0x30);
            if (d == 0)
                next_routine(obj);
            n = (uint16_t)(((uint16_t)-d & 0x78) >> 1);
        }
        ram_w32(obj + OBJ_MAPPINGS, bus_read32(frames + n));
        if (back)
            flash_back(obj);
        else
            flash_forward(obj);
        seq_draw(obj);
        return;
    }
    case 0x08: {   /* the rings are wiped */
        uint16_t t = (uint16_t)(ram_u16(obj + OBJ_FRAME_COUNTER) + 1);
        ram_w16(obj + OBJ_FRAME_COUNTER, t);
        uint16_t size = ror((uint16_t)(t - 0x28), 1);
        if (size == 0x11) {
            UpdateSFX(SFX_WREN_TRANSFORM);
            next_routine(obj);
            ram_w16(obj + OBJ_FRAME_COUNTER, 0x18);
        }
        uint16_t index = transform_index();
        ram_w16(RAM_SCRIPT_OFFSET, (uint16_t)(bus_read16(SEQ_SCRIPTS + index) + GAMESCRIPT2_FROM_GAMESCRIPT));
        if (index >= 6) {
            size = (uint16_t)(0x14 - size);
            draw_ring(size, 0);
            QueueBackgroundLayoutToVRAM();
            flash_back(obj);
        } else {
            draw_ring(size, 0);
            QueueBackgroundLayoutToVRAM();
            if ((size & 0x1F) < 0x0D)   /* the ring drawing masked the size */
                flash_forward(obj);
        }
        seq_draw(obj);
        return;
    }
    default: {   /* loc_18B76: the line of text, then the screen ends */
        uint16_t cx = ram_u16(0xFFFFD216u), cy = ram_u16(0xFFFFD21Cu), r = ram_u16(RAM_GAME_GENERAL_ROUTINE);
        ram_w16(0xFFFFD216u, 0);
        ram_w16(0xFFFFD21Cu, 0);
        MainGame_GameScript();
        ram_w16(RAM_GAME_GENERAL_ROUTINE, r);
        ram_w16(0xFFFFD21Cu, cy);
        ram_w16(0xFFFFD216u, cx);
        ram_w16(RAM_GAME_GENERAL_ROUTINE, 0xFFFF);
        seq_draw(obj);
        return;
    }
    }
}

/* ---- the vehicles --------------------------------------------------------- */

/* Frame tables by facing (2 frames each for the boats, 1 for the jet). */
#define FRAMES_AQUASKIMMER 0x01942Eu
#define FRAMES_AEROJET     0x01944Eu
#define FRAMES_SUBMERSIBLE 0x01945Eu

static void animate_boat(uint32_t obj, uint32_t table)   /* loc_193D0 / loc_1940A */
{
    uint8_t t = (uint8_t)(ram_u8(obj + OBJ_FRAME_COUNTER + 1) + 1);
    ram_w8(obj + OBJ_FRAME_COUNTER + 1, t);
    uint32_t i = ram_u8(obj + OBJ_FACING_DIR) * 8u + (t & 4u);
    ram_w32(obj + OBJ_MAPPINGS, bus_read32(table + i));
}

static void vehicle(uint32_t obj)   /* loc_1903C */
{
    if (ram_u16(obj + OBJ_ROUTINE) != 0) {   /* turning back: gone once the screen is done */
        if (!ram_btst(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_REVERT))
            ram_w16(obj, 0);
        return;
    }
    bool reverting = ram_btst(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_REVERT);
    if (reverting)
        ram_w16(obj + OBJ_ROUTINE, 4);
    Vehicle_Steer(obj);
    ScrollMap(obj);
    if (!reverting)   /* the port: Fast speeds the vehicles up like walking */
        for (int n = Tweaks_VehicleExtraMoves(); n > 0; n--) {
            Vehicle_Steer(obj);
            ScrollMap(obj);
        }
    Obj_SpritePosOnScreenTest(obj);
    if (mode(MODE_AEROJET))
        Obj_LoadSpriteFront(obj);
    else if (mode(MODE_AQUASKIMMER))
        Obj_LoadSpriteLow(obj);
    else
        Obj_LoadSpriteBehind(obj);
    /* Wren turns back where $D13C/$D13E say. Landing on the floating city
     * puts the city's landing spot there; the original then writes the
     * jet's own position over it when the jet's slot comes after the
     * city's, and the party walks into Skyhaven off the map. The port
     * leaves them as they are once the turn back is asked for. */
    if (!reverting) {
        ram_w16(RAM_VEHICLE_X, ram_u16(obj + OBJ_X_POS));
        ram_w16(RAM_VEHICLE_Y, ram_u16(obj + OBJ_Y_POS));
    }
}

void Obj_Aquaskimmer(uint32_t obj)
{
    animate_boat(obj, FRAMES_AQUASKIMMER);
    if (mode(MODE_AQUASKIMMER)) vehicle(obj); else ram_w16(obj, 0);
}

void Obj_Submersible(uint32_t obj)
{
    animate_boat(obj, FRAMES_SUBMERSIBLE);
    if (mode(MODE_SUBMERSIBLE)) vehicle(obj); else ram_w16(obj, 0);
}

void Obj_Aerojet(uint32_t obj)
{
    ram_w32(obj + OBJ_MAPPINGS, bus_read32(FRAMES_AEROJET + ram_u8(obj + OBJ_FACING_DIR) * 4u));
    if (mode(MODE_AEROJET)) vehicle(obj); else ram_w16(obj, 0);
}

static void set_mode(int on)
{
    ram_bclr(RAM_VEHICLE_MODE, MODE_AEROJET);
    ram_bclr(RAM_VEHICLE_MODE, MODE_SUBMERSIBLE);
    ram_bclr(RAM_VEHICLE_MODE, MODE_AQUASKIMMER);
    if (on >= 0)
        ram_bset(RAM_VEHICLE_MODE, on);
}

static void become_vehicle(uint32_t obj, uint32_t code, uint16_t speed, int mode_bit)
{
    ram_w32(obj + OBJ_UPDATE_ADDR, code);
    ram_w32(obj + OBJ_MAPPINGS, SPRMAP_VEHICLE);
    ram_w16(obj + OBJ_ART_TILE, 0x4000);
    ram_w16(obj + OBJ_SPRITE_TYPE, 0x14);
    ram_w16(RAM_MOVE_COUNTER, speed);
    set_mode(mode_bit);
}

/* Obj_SubmersibleSunkPal: the Submersible inside the sunken palace. */
void Obj_SubmersibleSunkPal(uint32_t obj)
{
    ram_w32(obj + OBJ_UPDATE_ADDR, ADDR_Obj_Submersible);
    ram_w32(obj + OBJ_MAPPINGS, SPRMAP_VEHICLE);
    ram_w16(obj + OBJ_ART_TILE, 0x4000);
    ram_w16(obj + OBJ_SPRITE_TYPE, 0x14);
    ram_w16(obj + OBJ_X_POS, 0x270);
    ram_w16(obj + OBJ_Y_POS, 0x340);
    ram_w16(RAM_MOVE_COUNTER, 2);
    ram_bset(RAM_VEHICLE_MODE, MODE_SUBMERSIBLE);
    Obj_Submersible(obj);
}

/* ---- MainGame_WrenTransform ------------------------------------------------ */

#define WT_SAVED_SCENE 0xFFFFD298u   /* $18 of the window variables */

void MainGame_WrenTransform(void)
{
    ram_w16(WINVARS + 2, 0);
    ram_w16(WINVARS + 0x0C, 0);
    ram_w16(RAM_GAME_GENERAL_ROUTINE, 0);
    ram_w16(WT_SAVED_SCENE, ram_u16(RAM_SCENE_ID));
    uint16_t cam_x = ram_u16(RAM_CAMERA_X_POS), cam_y = ram_u16(RAM_CAMERA_Y_POS);
    uint16_t cam_x2 = ram_u16(RAM_CAMERA_X_POS_COPY), cam_y2 = ram_u16(RAM_CAMERA_Y_POS_COPY);
    ram_w16(RAM_SCENE_ID, SCENE_WREN_TRANSFORM);
    ProcessFadeOut();
    VDPDisableDisplay();
    VDPDisableVInterrupt();
    ram_w16(RAM_CAMERA_X_POS, 0);
    ram_w16(RAM_CAMERA_Y_POS, 0);
    ram_w16(RAM_CAMERA_X_POS_COPY, 0);
    ram_w16(RAM_CAMERA_Y_POS_COPY, 0);
    UploadCameraScroll();
    ClearSprites();
    ClearMapLayouts();
    QueueMapLayoutsToVRAM();
    ProcessSceneData();
    EmptyTertiaryObjTable();
    if (transform_index() < 6)
        UpdateSoundQueue(MUSIC_WREN);
    LoadSceneObjectsTo(RAM_TERTIARY_OBJ_TABLE);
    RunTertiaryObjs();
    BuildSprites();
    VDPEnableVInterrupt();
    VDPEnableDisplay();
    ProcessFadeIn();
    for (;;) {
        WaitVBlankAndGamePause();
        if (ram_u16(RAM_GAME_GENERAL_ROUTINE) & 0x8000)
            break;
        RunTertiaryObjs();
        BuildSprites();
    }

    if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_REVERT)) {   /* back to Wren: the party is out again */
        ram_bclr(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_REVERT);
        ram_bclr(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_NO_PRIMARY_OBJS);
        set_mode(-1);
        ram_w16(RAM_SCENE_X_POS, (uint16_t)(ram_u16(RAM_VEHICLE_X) & 0xFFF8));
        ram_w16(RAM_SCENE_Y_POS, (uint16_t)(ram_u16(RAM_VEHICLE_Y) & 0xFFF8));
        InitMapObjects();
    } else {   /* the vehicle takes the party's place */
        uint32_t v = FindFreeSlotInSecObjTable();
        ram_w16(v, 0xC000);
        ram_w16(v + OBJ_ROUTINE, 0);
        ram_w16(v + OBJ_MAPPING_FRAME, 0);
        ram_w16(v + OBJ_X_POS, ram_u16(RAM_MAP_CONTROLS + OBJ_X_POS));
        ram_w16(v + OBJ_Y_POS, ram_u16(RAM_MAP_CONTROLS + OBJ_Y_POS));
        switch (transform_index()) {
        case 0:
            become_vehicle(v, ADDR_Obj_Aquaskimmer, 2, MODE_AQUASKIMMER);
            break;
        case 2:   /* the sunken palace follows at once; it has its own Submersible */
            become_vehicle(v, ADDR_Obj_Submersible, 2, MODE_SUBMERSIBLE);
            ram_w16(v, 0);
            break;
        default:
            become_vehicle(v, ADDR_Obj_Aerojet, 4, MODE_AEROJET);
            break;
        }
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_NO_PRIMARY_OBJS);
    }

    /* loc_18E2C: back to the map */
    ProcessFadeOut();
    VDPDisableDisplay();
    VDPDisableVInterrupt();
    ram_w16(RAM_SCENE_ID, ram_u16(WT_SAVED_SCENE));
    ram_w16(RAM_CAMERA_Y_POS_COPY, cam_y2);
    ram_w16(RAM_CAMERA_X_POS_COPY, cam_x2);
    ram_w16(RAM_CAMERA_Y_POS, cam_y);
    ram_w16(RAM_CAMERA_X_POS, cam_x);
    ram_w16(WINVARS, 0);
    UploadCameraScroll();
    ProcessSceneData();
    DrawFullMap();
    ram_w8(RAM_JOYPAD_HELD_1, 0);
    ram_w8(RAM_JOYPAD_PRESSED_1, 0);
    RunPrimaryObjs();
    RunSecondaryObjs();
    BuildSprites();
    VDPEnableVInterrupt();
    VDPEnableDisplay();
    switch (transform_index()) {
    case 0: UpdateSFX(SFX_AQUASKIMMER); break;
    case 2: UpdateSFX(SFX_SUBMERSIBLE); break;
    case 6:
    case 0x0A: {   /* the map's own music again */
        uint32_t s = ADDR_Scene_SettingsOffs + ram_u16(RAM_SCENE_ID);
        s += bus_read16(s);
        UpdateSoundQueue(bus_read8(s + 6));
        break;
    }
    default: break;
    }
    ProcessFadeIn();
}

/* ---- where the transformations happen -------------------------------------- */

/* Obj_Dock: the Aquaskimmer's dock. Walking onto it with the Aqua Parts
 * turns Wren into the boat; sailing back to it turns him back. Each dock
 * entry is { x, y, x when back on land, x of the boat }. */
#define DOCK_POSITIONS 0x01A948u
#define DOCK_MAPPINGS  0x021A94u

static bool near_dock(uint32_t obj, uint16_t x, uint16_t y)
{
    uint16_t ox = ram_u16(obj + OBJ_X_POS), oy = ram_u16(obj + OBJ_Y_POS);
    return straddles((uint16_t)((x + 0x0C) - (ox - 0x10)), (uint16_t)((x - 0x0C) - (ox + 0x10))) &&
           straddles((uint16_t)((y + 1) - (oy - 0x10)), (uint16_t)((y - 0x10) - (oy + 1)));
}

void Obj_Dock(uint32_t obj)
{
    uint32_t p = DOCK_POSITIONS + (uint32_t)ram_u8(obj + OBJ_SUBTYPE) * 8;
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0:   /* ObjDock_Init */
        ram_w32(obj + OBJ_MAPPINGS, DOCK_MAPPINGS);
        ram_w16(obj + OBJ_SPRITE_TYPE, 0x14);
        ram_w16(obj + OBJ_ART_TILE, 0);
        ram_w16(obj + OBJ_X_POS, bus_read16(p));
        ram_w16(obj + OBJ_Y_POS, bus_read16(p + 2));
        ram_w16(obj + OBJ_ROUTINE, chest(CHEST_AQUA_PARTS) ? 8 : 4);
        break;
    case 4:   /* ObjDock_NoParts */
        break;
    default:  /* ObjDock_Main */
        if (mode(MODE_AQUASKIMMER)) {
            if (near_dock(obj, ram_u16(RAM_VEHICLE_X), ram_u16(RAM_VEHICLE_Y))) {
                request(6, true);
                ram_w16(RAM_VEHICLE_X, bus_read16(p + 4));
                ram_w16(RAM_VEHICLE_Y, bus_read16(p + 2));
            }
        } else if (near_dock(obj, ram_u16(RAM_MAP_CONTROLS + OBJ_X_POS), ram_u16(RAM_MAP_CONTROLS + OBJ_Y_POS))) {
            request(0, false);
            ram_w16(RAM_MAP_CONTROLS + OBJ_X_POS, bus_read16(p + 6));
            ram_w16(RAM_MAP_CONTROLS + OBJ_Y_POS, bus_read16(p + 2));
        }
        break;
    }
    Obj_SpritePosOnScreenTest(obj);
    Obj_LoadSpriteBehind(obj);
}

/* Obj_Airport: flying in turns the Aerojet back into Wren, driving in with
 * the Aero Parts turns him into the jet. $30 points at the airport's
 * boxes: { count - 1, then x, y per box }, each $3F x $17. */
#define AIRPORT_BOXES 0x30   /* long */

static bool in_airport(uint32_t obj)   /* loc_19372 */
{
    uint16_t x, y;
    if (mode(MODE_AEROJET) || mode(MODE_AQUASKIMMER) || mode(MODE_SUBMERSIBLE)) {
        x = ram_u16(RAM_VEHICLE_X);
        y = ram_u16(RAM_VEHICLE_Y);
    } else {
        x = ram_u16(RAM_MAP_CONTROLS + OBJ_X_POS);
        y = ram_u16(RAM_MAP_CONTROLS + OBJ_Y_POS);
    }
    uint32_t a = ram_u32(obj + AIRPORT_BOXES);
    int16_t n = (int16_t)bus_read16(a);
    for (a += 2; n >= 0; n--, a += 4) {
        uint16_t bx = bus_read16(a), by = bus_read16(a + 2);
        if (straddles((uint16_t)(bx - x), (uint16_t)(bx + 0x3F - x)) &&
            straddles((uint16_t)(by - y), (uint16_t)(by + 0x17 - y)))
            return true;
    }
    return false;
}

void Obj_Airport(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0:
        if (!chest(CHEST_AERO_PARTS)) {
            ram_w16(obj, 0);
            return;
        }
        ram_w32(obj + OBJ_UPDATE_ADDR, ADDR_Obj_Airport);
        ram_w16(obj + OBJ_ROUTINE, in_airport(obj) ? 4 : 8);
        return;
    case 4:   /* inside: wait until the party leaves */
        if (!in_airport(obj))
            ram_w16(obj + OBJ_ROUTINE, 8);
        return;
    default:
        if (!in_airport(obj))
            return;
        ram_w16(obj + OBJ_ROUTINE, 4);
        if (mode(MODE_AEROJET))
            request(0x0A, true);
        else
            request(4, false);
        return;
    }
}

static void airport(uint32_t obj, uint32_t boxes)
{
    ram_w32(obj + AIRPORT_BOXES, boxes);
    Obj_Airport(obj);
}

void Obj_LandenAirport(uint32_t obj)   { airport(obj, 0x019486u); }
void Obj_AridiaAirport(uint32_t obj)   { airport(obj, 0x019494u); }
void Obj_AquaticaAirport(uint32_t obj) { airport(obj, 0x01949Au); }
void Obj_DraconiaAirport(uint32_t obj) { airport(obj, 0x0194A8u); }
void Obj_TerminusAirport(uint32_t obj) { airport(obj, 0x0194B6u); }
void Obj_FrigidiaAirport(uint32_t obj) { airport(obj, 0x0194C0u); }
void Obj_ElysiumAirport(uint32_t obj)  { airport(obj, 0x0194D2u); }

/* The Submersible parked where it surfaced (Aridia, Laya's world): drawn
 * while Wren is the Submersible. The original's Laya world version sets the
 * facing through the wrong register, so it keeps facing 0 there. */
static void parked_sub(uint32_t obj)
{
    for (;;) {
        switch (ram_u16(obj + OBJ_ROUTINE)) {
        case 0:
            if (!chest(CHEST_SUB_PARTS)) {
                ram_w16(obj, 0);
                return;
            }
            ram_w32(obj + OBJ_MAPPINGS, SPRMAP_PARKED_SUB);
            ram_w16(obj + OBJ_ART_TILE, 0x4000);
            ram_w16(obj + OBJ_SPRITE_TYPE, 0x14);
            ram_w16(obj + OBJ_ROUTINE, 4);
            /* fallthrough */
        case 4:
            if (mode(MODE_SUBMERSIBLE)) {
                animate_boat(obj, FRAMES_SUBMERSIBLE);
                Obj_SpritePosOnScreenTest(obj);
                Obj_LoadSprite(obj);
                return;
            }
            ram_w16(obj + OBJ_ROUTINE, 8);
            /* fallthrough */
        default:
            if (!mode(MODE_SUBMERSIBLE))
                return;
            ram_w16(obj + OBJ_ROUTINE, 0);
            continue;
        }
    }
}

void Obj_LayaWorldSubmersible(uint32_t obj)
{
    ram_w16(obj + OBJ_X_POS, 0x560);
    ram_w16(obj + OBJ_Y_POS, 0x200);
    parked_sub(obj);
}

void Obj_AridiaSubmersible(uint32_t obj)
{
    ram_w16(obj + OBJ_X_POS, 0x720);
    ram_w16(obj + OBJ_Y_POS, 0x3D0);
    ram_w8(obj + OBJ_FACING_DIR, 1);
    parked_sub(obj);
}

/* Surfacing: arriving in Aridia or Laya's world as the Submersible, Wren
 * turns back after half a second, next to the parked Submersible. */
static void surfaced(uint32_t obj, uint16_t x, uint16_t y)
{
    ram_w16(RAM_VEHICLE_X, x);
    ram_w16(RAM_VEHICLE_Y, y);
    if (!mode(MODE_SUBMERSIBLE)) {
        ram_w16(obj, 0);
        return;
    }
    if (ram_u16(obj + OBJ_ROUTINE) == 0) {
        ram_w16(obj + OBJ_FRAME_COUNTER, 0);
        next_routine(obj);
        return;
    }
    uint8_t t = (uint8_t)((ram_u8(obj + OBJ_FRAME_COUNTER) + 1) & 0x1F);
    ram_w8(obj + OBJ_FRAME_COUNTER, t);
    if (t)
        return;
    request(8, true);
    ram_w16(obj, 0);
}

void Obj_LayaWorldWrenOriginalForm(uint32_t obj) { surfaced(obj, 0x520, 0x208); }
void Obj_AridiaWrenOriginalForm(uint32_t obj)    { surfaced(obj, 0x710, 0x3B8); }

/* Obj_SunkenPalace: sailing the Aquaskimmer over it (with the Laya
 * Pendant) turns Wren into the Submersible, which dives into the palace. */
void Obj_SunkenPalace(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0:
        if (!chest(CHEST_LAYA_PENDANT)) {
            ram_w16(obj, 0);
            return;
        }
        ram_w16(obj + OBJ_ROUTINE, 4);
        /* fallthrough */
    case 4: {
        if (!mode(MODE_AQUASKIMMER))
            return;
        uint16_t x = ram_u16(RAM_VEHICLE_X), y = ram_u16(RAM_VEHICLE_Y);
        if (straddles((uint16_t)(x - 0x6F0), (uint16_t)(x - 0x739)) &&
            straddles((uint16_t)(y - 0x3B8), (uint16_t)(y - 0x401))) {
            request(2, false);
            ram_w16(obj + OBJ_ROUTINE, 8);
        }
        return;
    }
    default:   /* once the picture is over, dive */
        if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_TRANSFORM))
            return;
        ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, GSF2_SCENE_RELOAD);
        ram_w16(RAM_SCENE_ID_SAVED, SCENE_SUNKEN_PALACE);
        ram_w16(RAM_SCENE_X_POS, 0x270);
        ram_w16(RAM_SCENE_Y_POS, 0x340);
        ram_w8(RAM_SCREEN_X_POS, 0x0C);
        ram_w8(RAM_SCREEN_Y_POS, 0x10);
        return;
    }
}

/* Obj_SunkenPalaceExit: leaving the sunken palace, the Submersible comes
 * up on the Landen world map as the Aquaskimmer. */
void Obj_SunkenPalaceExit(uint32_t obj)
{
    if (!mode(MODE_SUBMERSIBLE))
        return;
    uint16_t x = ram_u16(RAM_VEHICLE_X), y = ram_u16(RAM_VEHICLE_Y);
    if (!(straddles((uint16_t)(x - 0x248), (uint16_t)(x - 0x299)) &&
          straddles((uint16_t)(y - 0x360), (uint16_t)(y - 0x371))))
        return;
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, GSF2_SCENE_RELOAD);
    ram_w16(RAM_SCENE_ID_SAVED, SCENE_LANDEN_WORLD);
    ram_w16(RAM_SCENE_X_POS, 0x710);
    ram_w16(RAM_SCENE_Y_POS, 0x410);
    ram_w8(RAM_SCREEN_X_POS, 0x2F);
    ram_w8(RAM_SCREEN_Y_POS, 0x17);
    request(0, false);
    ram_w16(RAM_MAP_CONTROLS + OBJ_X_POS, 0x710);
    ram_w16(RAM_MAP_CONTROLS + OBJ_Y_POS, 0x410);
    ram_w16(RAM_VEHICLE_X, 0x710);
    ram_w16(RAM_VEHICLE_Y, 0x410);
    ram_w16(obj, 0);
}

void Obj_SubmersibleSound(uint32_t obj)
{
    UpdateSFX(SFX_SUBMERSIBLE);
    ram_w16(obj, 0);
}

/* ---- the floating city (Obj_FloatingCity $141C0) ------------------------- */

/* The city drifts along a looping path over the sea. Flying the Aerojet
 * into it lands there: Wren turns back and the party walks in. Its exit
 * (Obj_FloatingCityExit) is a spot that turns Wren into the Aerojet again
 * and puts him back in the sky. Each destination is { scene, x, y, screen
 * x and y } at the subtype's offset. */
#define CITY_LANDINGS   0x0143C6u
#define CITY_EXIT_POS   0x0143C8u
#define CITY_TAKEOFFS   0x0143D6u
#define CITY_EXIT_BOXES 0x0143E6u
#define CITY_POSITIONS  0x0143F6u
#define CITY_PATH       0x0143FEu   /* { frames, dx, dy } ..., negative ends */
#define CITY_PATH_NOW   0x38
#define CITY_PATH_START 0x3C
#define CITY_STEPS      OBJ_FRAME_COUNTER   /* byte; the next byte halves the speed */
#define CITY_DX         0x1E
#define CITY_DY         0x20

static void go_to(uint32_t obj, uint32_t table)   /* loc_14392 */
{
    uint32_t e = table + ram_u8(obj + OBJ_SUBTYPE) * 2u;
    ram_w16(RAM_SCENE_ID_SAVED, bus_read16(e));
    ram_w16(RAM_VEHICLE_X, bus_read16(e + 2));
    ram_w16(RAM_SCENE_X_POS, bus_read16(e + 2));
    ram_w16(RAM_VEHICLE_Y, bus_read16(e + 4));
    ram_w16(RAM_SCENE_Y_POS, bus_read16(e + 4));
    ram_w8(RAM_SCREEN_X_POS, bus_read8(e + 6));
    ram_w8(RAM_SCREEN_Y_POS, bus_read8(e + 7));
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, GSF2_SCENE_RELOAD);
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_TRANSFORM);
}

static void city_draw(uint32_t obj)
{
    Obj_SpritePosOnScreenTest(obj);
    Obj_LoadSprite(obj);
}

/* loc_14270: with the Aerojet over the city, land on it. */
static void city_landing(uint32_t obj)
{
    if (mode(MODE_AEROJET)) {
        int16_t x = (int16_t)ram_u16(obj + OBJ_X_POS), y = (int16_t)ram_u16(obj + OBJ_Y_POS);
        int16_t vx = (int16_t)ram_u16(RAM_VEHICLE_X), vy = (int16_t)ram_u16(RAM_VEHICLE_Y);
        if (straddles((uint16_t)(x - 0x14 - (vx + 0x10)), (uint16_t)(x + 0x14 - (vx - 0x10))) &&
            straddles((uint16_t)(y - 0x28 - (vy + 0x10)), (uint16_t)(y - (vy - 0x10)))) {
            ram_w16(RAM_WREN_TRANSFORM_INDEX, 0x0A);
            ram_bset(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_REVERT);
            go_to(obj, CITY_LANDINGS);
            next_routine(obj);
        }
    }
    city_draw(obj);
}

void Obj_FloatingCity(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00: {
        uint32_t p = CITY_POSITIONS + ram_u8(obj + OBJ_SUBTYPE);
        ram_w16(obj + OBJ_X_POS, bus_read16(p));
        ram_w16(obj + OBJ_Y_POS, bus_read16(p + 2));
        ram_w32(obj + CITY_PATH_NOW, CITY_PATH);
        ram_w32(obj + CITY_PATH_START, CITY_PATH);
        ram_w16(obj + OBJ_SPRITE_TYPE, 0x14);
        ram_w32(obj + OBJ_MAPPINGS, 0x021A9Cu);
        ram_w16(obj + OBJ_ART_TILE, 0x4000);
        next_routine(obj);
        city_landing(obj);
        return;
    }
    case 0x04: {   /* the next leg of the path */
        uint32_t p = ram_u32(obj + CITY_PATH_NOW);
        int8_t n = (int8_t)bus_read8(p);
        if (n < 0) {
            p = ram_u32(obj + CITY_PATH_START);
            n = (int8_t)bus_read8(p);
        }
        ram_w8(obj + CITY_STEPS, (uint8_t)n);
        ram_w16(obj + CITY_DX, (uint16_t)(int16_t)(int8_t)bus_read8(p + 1));
        ram_w16(obj + CITY_DY, (uint16_t)(int16_t)(int8_t)bus_read8(p + 2));
        ram_w32(obj + CITY_PATH_NOW, p + 3);
        next_routine(obj);
    }
        /* fallthrough */
    case 0x08: {   /* one pixel every other frame */
        uint8_t half = (uint8_t)((ram_u8(obj + CITY_STEPS + 1) + 1) & 1);
        ram_w8(obj + CITY_STEPS + 1, half);
        if (half == 0) {
            ram_w16(obj + OBJ_X_POS, (uint16_t)(ram_u16(obj + OBJ_X_POS) + ram_u16(obj + CITY_DX)));
            ram_w16(obj + OBJ_Y_POS, (uint16_t)(ram_u16(obj + OBJ_Y_POS) + ram_u16(obj + CITY_DY)));
            uint8_t n = (uint8_t)(ram_u8(obj + CITY_STEPS) - 1);
            ram_w8(obj + CITY_STEPS, n);
            if (n == 0)
                ram_w16(obj + OBJ_ROUTINE, (uint16_t)(ram_u16(obj + OBJ_ROUTINE) - 4));
        }
        city_landing(obj);
        return;
    }
    default:   /* landed on */
        city_draw(obj);
        return;
    }
}

static void exit_draw(uint32_t obj)
{
    Obj_SpritePosOnScreenTest(obj);
    Obj_LoadSpriteInFront(obj);
}

void Obj_FloatingCityExit(uint32_t obj)
{
    switch (ram_u16(obj + OBJ_ROUTINE)) {
    case 0x00: {
        uint32_t p = CITY_EXIT_POS + ram_u8(obj + OBJ_SUBTYPE) * 2u;
        ram_w16(obj + OBJ_X_POS, bus_read16(p));
        ram_w16(obj + OBJ_Y_POS, bus_read16(p + 2));
        ram_w32(obj + OBJ_MAPPINGS, 0x0215DCu);
        ram_w16(obj + OBJ_ART_TILE, 0x4000);
        ram_w16(obj + OBJ_SPRITE_TYPE, 0x14);
        next_routine(obj);
    }
        /* fallthrough */
    case 0x04: {   /* shown only to the Aerojet; walking onto it takes off */
        if (mode(MODE_AEROJET)) {
            exit_draw(obj);
            return;
        }
        uint32_t b = CITY_EXIT_BOXES + ram_u8(obj + OBJ_SUBTYPE) * 2u;
        uint16_t px = ram_u16(RAM_MAP_CONTROLS + OBJ_X_POS), py = ram_u16(RAM_MAP_CONTROLS + OBJ_Y_POS);
        uint16_t x0 = (uint16_t)(bus_read16(b) - px), x1 = (uint16_t)(bus_read16(b + 2) - px);
        uint16_t y0 = (uint16_t)(bus_read16(b + 4) - py), y1 = (uint16_t)(bus_read16(b + 6) - py);
        if ((int16_t)((x0 ^ x1) & (y0 ^ y1)) < 0) {
            ram_w16(RAM_WREN_TRANSFORM_INDEX, 4);
            go_to(obj, CITY_TAKEOFFS);
            next_routine(obj);
            ram_bset(0xFFFFD009u, 3);
        }
        return;
    }
    default:
        if (!ram_btst(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_TRANSFORM))
            exit_draw(obj);
        return;
    }
}
