/*
 * objects.c - object slot processing and the sprite builder.
 * Disasm: RunPrimaryObjs, RunSecondaryObjs, RunTertiaryObjs, BuildSprites,
 * EmptySecondaryObjTable, EmptyTertiaryObjTable.
 *
 * An object is a RAM slot whose first byte has bit 7 set when in use and
 * whose long at +4 is the ROM address of the code to run for it each frame.
 */
#include "game.h"
#include "rom_addresses.h"
#include "fieldview.h"
#include "rando.h"

/* $D400-$D7FF; a type $14 object writes up to 16 pieces at once. */
#define SPRITE_BUFFER_ROOM ((128 - 16) * 8)

static void run_object(uint32_t obj)
{
    if (ram_u8(obj + OBJ_RENDER_FLAGS) & 0x80)
        call_routine(ram_u32(obj + OBJ_UPDATE_ADDR), obj);
}

/* The map-control object first, then the five party slots in the order
 * given by char_stats_offsets (128-byte slots). */
void RunPrimaryObjs(void)
{
    if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_NO_PRIMARY_OBJS))
        return;
    run_object(RAM_PRIMARY_OBJ_TABLE);
    for (uint8_t i = 0; i < 0x0A; i = (uint8_t)(i + 2)) {
        ram_w8(RAM_OBJECT_COUNTER, (uint8_t)(i + 2));
        uint16_t offset = ram_u16(RAM_CHAR_STATS_OFFSETS + i);
        run_object(RAM_PRIMARY_OBJ_TABLE + offset);
    }
}

static void run_table(uint32_t table)
{
    for (int i = 0; i < SECONDARY_OBJ_COUNT; i++) {
        ram_w8(RAM_OBJECT_COUNTER, (uint8_t)(SECONDARY_OBJ_COUNT - i));
        run_object(table + (uint32_t)i * OBJ_SIZE);
    }
}

void RunSecondaryObjs(void) { run_table(RAM_SECONDARY_OBJ_TABLE); }
void RunTertiaryObjs(void)  { run_table(RAM_TERTIARY_OBJ_TABLE); }

void EmptySecondaryObjTable(void)
{
    for (int i = 0; i < SECONDARY_OBJ_COUNT; i++)
        ram_w16(RAM_SECONDARY_OBJ_TABLE + (uint32_t)i * OBJ_SIZE, 0);
}

void EmptyTertiaryObjTable(void)
{
    for (int i = 0; i < SECONDARY_OBJ_COUNT; i++)
        ram_w16(RAM_TERTIARY_OBJ_TABLE + (uint32_t)i * OBJ_SIZE, 0);
}

uint32_t FindFreeSlotInTertObjTable(void)
{
    for (int i = 0; i < SECONDARY_OBJ_COUNT; i++) {
        uint32_t o = RAM_TERTIARY_OBJ_TABLE + (uint32_t)i * OBJ_SIZE;
        if (!ram_u8(o))
            return o;
    }
    return 0;   /* the original runs off the end of the table */
}

/* ---- BuildSprites ----------------------------------------------------
 * $FFFFD800 holds 32 lists of 16 bytes: a word count (2 per object) and up
 * to 7 object addresses. Objects are turned into hardware sprite entries in
 * the buffer at $FFFFD400 according to their sprite type ($18). */

static void write_sprite(uint32_t *out, int16_t y, uint8_t size, uint8_t link,
                         uint16_t attr, int16_t x)
{
    ram_w16(*out + 0, (uint16_t)y);
    ram_w8 (*out + 2, size);
    ram_w8 (*out + 3, link);
    ram_w16(*out + 4, attr);
    ram_w16(*out + 6, (uint16_t)x);
    *out += 8;
}

static uint16_t art_tile_of(uint32_t obj) { return ram_u16(obj + OBJ_ART_TILE); }

/* Returns false for sprite types not ported yet. */
static bool build_object_sprite(uint32_t obj, uint32_t *out, uint8_t *count_io)
{
    uint8_t count = *count_io;
    uint32_t map = ram_u32(obj + OBJ_MAPPINGS);
    uint16_t type = ram_u16(obj + OBJ_SPRITE_TYPE);
    uint16_t art = ram_u16(obj + OBJ_ART_TILE);
    int16_t sx = (int16_t)ram_u16(obj + OBJ_SPRITE_X_POS);
    int16_t sy = (int16_t)ram_u16(obj + OBJ_SPRITE_Y_POS);

    switch (type) {
    case 0x00: {   /* loc_4EC6: one fixed piece {y, x, size, -, attr} */
        int16_t y = (int16_t)(int8_t)bus_read8(map);
        int16_t x = (int16_t)(int8_t)bus_read8(map + 1);
        write_sprite(out, (int16_t)(y + sy), bus_read8(map + 2), count,
                     (uint16_t)(bus_read16(map + 4) | art), (int16_t)(x + sx));
        return true;
    }
    case 0x04: {   /* loc_4EEA: one piece, tile offset chosen by frame */
        int16_t rel = (int16_t)bus_read16(map);
        uint32_t frames = map + (uint32_t)(int32_t)rel;
        uint16_t tile = bus_read16(frames + (ram_u16(obj + OBJ_MAPPING_FRAME) & 6));
        uint32_t p = map + 2;
        int16_t y = (int16_t)(int8_t)bus_read8(p);
        int16_t x = (int16_t)(int8_t)bus_read8(p + 1);
        write_sprite(out, (int16_t)(y + sy), bus_read8(p + 2), count,
                     (uint16_t)(bus_read16(p + 4) | tile | art), (int16_t)(x + sx));
        return true;
    }
    case 0x08: { /* loc_4F22: map characters. The frame's art is DMA'd to
                  * the character's own VRAM slot; the piece comes from the
                  * shared table at $1F9E0, indexed by facing and frame. */
        uint32_t art = bus_read32(map);
        uint32_t cmd = bus_read32(map + 4);
        uint32_t t = ADDR_MapCharPieces;
        int facing = (int8_t)ram_u8(obj + OBJ_FACING_DIR);
        uint32_t i = (uint32_t)(((ram_u16(obj + OBJ_MAPPING_FRAME) & 6) + (facing + 1) * 8) * 2);
        art = (art & 0xFFFF0000u) | (uint16_t)(art + bus_read16(t + 4 + i));
        /* The port's Randomizer: someone in a scene isn't who walks in that
         * slot, so they have pictures of their own, in the window plane's
         * place (only battles show that). */
        uint16_t moved = obj >= RAM_SECONDARY_OBJ_TABLE && Rando_People()
                             ? LoadNativeWalker(art, bus_read16(map + 8) & 0x7FF) : 0;
        if (moved)
            ;
        else if (Obj_InNormalView(obj))
            dma_queue_add_vram(art, cmd, 0x180);
        else
            dma_now_vram(art, cmd, 0x180);   /* only while the map is zoomed */
        uint16_t attr = (uint16_t)((bus_read16(map + 8) + moved) | bus_read16(t + 6 + i) | art_tile_of(obj));
        write_sprite(out, (int16_t)((int8_t)bus_read8(t) + sy), bus_read8(t + 2), count,
                     attr, (int16_t)((int8_t)bus_read8(t + 1) + sx));
        return true;
    }
    case 0x0C: {   /* loc_4F88: battle enemies: one piece, tile by frame ($22),
                    * priority and flips taken from the subtype byte */
        uint32_t frames = map + (uint32_t)(int32_t)(int16_t)bus_read16(map);
        uint16_t tile = bus_read16(frames + ram_u16(obj + OBJ_MAPPING_FRAME));
        tile |= (uint16_t)((ram_u8(obj + OBJ_SUBTYPE) & 0x98) << 8);
        uint32_t p = map + 2;
        write_sprite(out, (int16_t)((int8_t)bus_read8(p) + sy), bus_read8(p + 2), count,
                     (uint16_t)(tile | art_tile_of(obj)), (int16_t)((int8_t)bus_read8(p + 1) + sx));
        return true;
    }
    case 0x10:     /* loc_4FD2: one piece per facing, frame chosen by $22 & $C */
    case 0x18: {   /* loc_4FC6: one piece, frame chosen by $22 */
        uint32_t p = map;
        uint16_t frame = ram_u16(obj + OBJ_MAPPING_FRAME);
        if (type == 0x10) {
            p += (uint32_t)ram_u8(obj + OBJ_FACING_DIR) * 6;
            frame &= 0x0C;
        }
        uint32_t frames = p + (uint32_t)(int32_t)(int16_t)bus_read16(p) + frame;
        uint16_t tile = (uint16_t)(bus_read16(frames) | bus_read16(frames + 2));
        p += 2;
        write_sprite(out, (int16_t)((int8_t)bus_read8(p) + sy), bus_read8(p + 2), count,
                     (uint16_t)(tile | art_tile_of(obj)), (int16_t)((int8_t)bus_read8(p + 1) + sx));
        return true;
    }
    case 0x14: {   /* loc_501A: a list of pieces (count - 1, then 6 bytes each) */
        int n = bus_read16(map);
        uint32_t p = map + 2;
        for (int i = 0; i <= n; i++, p += 6) {
            write_sprite(out, (int16_t)((int8_t)bus_read8(p) + sy), bus_read8(p + 2), count,
                         (uint16_t)(bus_read16(p + 4) | art_tile_of(obj)),
                         (int16_t)((int8_t)bus_read8(p + 1) + sx));
            if (i < n)
                count++;
        }
        *count_io = count;   /* each piece used a sprite link */
        return true;
    }
    default:
        report_unported("sprite type", type);
        return false;
    }
}

void BuildSprites(void)
{
    VDPDisableVInterrupt();
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_3, GSF3_CLEAR_SPRITES);
    uint8_t count = 0;
    int x0, y0, x1, y1;
    const bool wide = FieldView_WideRect(&x0, &y0, &x1, &y1);

    if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_2, GSF2_UPDATE_SPRITES)) {
        ram_bclr(RAM_GLOBAL_STATUS_FLAGS_2, GSF2_UPDATE_SPRITES);
        uint32_t out = RAM_SPRITE_TABLE_BUFFER;
        for (int list = 0; list < 32; list++) {
            uint32_t l = RAM_SPRITE_TABLE_INPUT + (uint32_t)list * 16;
            int n = ram_u16(l) / 2;
            ram_w16(l, 0);
            for (int i = 0; i < n; i++) {
                uint32_t obj = 0xFFFF0000u | ram_u16(l + 2 + (uint32_t)i * 2);
                if (wide && out >= RAM_SPRITE_TABLE_BUFFER + SPRITE_BUFFER_ROOM)
                    break;   /* the zoomed view can hold more than the buffer */
                count++;
                if (!build_object_sprite(obj, &out, &count))
                    count--;
            }
        }
        ram_w8(out - 5, 0);   /* end the link chain at the last sprite */
    }
    ram_w16(RAM_SPRITE_NUM, (uint16_t)(count * 8));
    VDPEnableVInterrupt();
}

/* loc_5056: like Obj_LoadSprite, but sorted as if 32 pixels lower, so the
 * object is drawn in front of the others. */
void Obj_LoadSpriteInFront(uint32_t obj)
{
    ram_w16(obj + OBJ_SPRITE_Y_POS, (uint16_t)(ram_u16(obj + OBJ_SPRITE_Y_POS) + 0x20));
    Obj_LoadSprite(obj);
    ram_w16(obj + OBJ_SPRITE_Y_POS, (uint16_t)(ram_u16(obj + OBJ_SPRITE_Y_POS) - 0x20));
}

/* loc_508A: queues a visible object for BuildSprites. Objects go into one
 * of 32 lists by a depth key (normally the screen y), lowest on screen
 * first, so nearer objects are drawn in front. Returns false if every
 * list was full. */
static bool load_sprite_at_depth(uint32_t obj, uint16_t depth)
{
    if (ram_btst(obj, 5))
        return false;
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, GSF2_UPDATE_SPRITES);
    uint16_t offset = (uint16_t)((((uint16_t)-(depth - 0x180)) & 0xF8) * 2);
    for (;;) {
        uint32_t list = RAM_SPRITE_TABLE_INPUT + offset;
        uint16_t used = (uint16_t)(ram_u16(list) + 2);
        if (used < 0x10) {
            ram_w16(list, used);
            ram_w16(list + used, (uint16_t)obj);
            return true;
        }
        offset = (uint16_t)(offset + used);
        if (offset >= 0x200)
            return false;
    }
}

/* Obj_LoadSprite: sorted by the object's own screen y. */
bool Obj_LoadSprite(uint32_t obj)
{
    return load_sprite_at_depth(obj, ram_u16(obj + OBJ_SPRITE_Y_POS));
}

/* loc_5068: drawn behind everything (bridges, docks: things on the ground). */
bool Obj_LoadSpriteBehind(uint32_t obj)
{
    return load_sprite_at_depth(obj, 0x91);
}

/* loc_5074: drawn low, just above the things on the ground (the
 * Aquaskimmer). */
bool Obj_LoadSpriteLow(uint32_t obj)
{
    return load_sprite_at_depth(obj, 0x81);
}

/* loc_504A: drawn in front of the battle sprites (Slicer). */
bool Obj_LoadSpriteFront(uint32_t obj)
{
    return load_sprite_at_depth(obj, 0x160);
}
