/*
 * scene.c - scene graphics loading and scene objects.
 * Disasm: ProcessSceneData, UpdateSceneID, SceneGraphics_*, the delta
 * decoders at loc_7A9C/loc_7AF8, PlaneMapDecomp_*, loc_BABA (scene objects).
 *
 * Every scene (map, menu, title...) has a list in ROM of graphics to load:
 *   { word size, word type, long source, long destination } ... , word 0
 * where type selects one of the loaders below.
 */
#include <string.h>

#include "game.h"
#include "rom_addresses.h"
#include "vdp.h"


/* ---- delta-coded tables (chunks and layouts) --------------------------
 * Rows are coded against the previous row: for each group of 2 or 4 bytes a
 * mask says which bytes repeat the byte above (bit set, most significant bit
 * = first byte) and which come from the stream. */

typedef struct Delta {
    uint32_t mask_src;   /* bus address of the next mask byte */
    uint32_t data_src;   /* bus address of the next literal byte */
    uint32_t prev;       /* RAM address of the previous row */
    uint32_t out;        /* RAM address being written */
} Delta;

static void delta_group(Delta *d, unsigned mask, int width)
{
    for (int i = 0; i < width; i++) {
        bool repeat = (mask >> (width - 1 - i)) & 1;
        uint8_t v = repeat ? ram_u8(d->prev + (uint32_t)i) : bus_read8(d->data_src++);
        ram_w8(d->out++, v);
    }
    d->prev += (uint32_t)width;
}

/* loc_7A9C: one mask byte, two groups of four. */
static void delta_pair_of_quads(Delta *d)
{
    uint8_t m = bus_read8(d->mask_src++);
    delta_group(d, m >> 4, 4);
    delta_group(d, m & 0x0F, 4);
}

static void raw_copy(Delta *d, int bytes)
{
    for (int i = 0; i < bytes; i++)
        ram_w8(d->out++, bus_read8(d->data_src++));
}

/* SceneGraphics_LoadChunks: 34-byte chunks (collision word + 4x4 tiles). */
static void load_chunks(uint32_t src, uint32_t table)
{
    ram_w16(table, 0);
    for (int i = 0; i < 16; i++)
        ram_w16(table + 2 + (uint32_t)i * 2, 0x0100);   /* chunk 0: empty */

    uint32_t prev = table;
    for (;;) {
        uint8_t n = bus_read8(src++);
        if (n == 0xFF)
            return;
        Delta d;
        if (n == 0) {   /* stored without delta coding */
            n = bus_read8(src++);
            d.out = table + n * 34u;
            d.data_src = src;
            raw_copy(&d, 34);
            prev = table + n * 34u;
            src = d.data_src;
            continue;
        }
        d.out = table + n * 34u;
        d.prev = prev;
        d.mask_src = src;
        d.data_src = src + 5;   /* 1 mask byte for the word, 4 for the quads */
        prev = d.out;
        uint8_t m = bus_read8(d.mask_src++);
        delta_group(&d, m & 3, 2);
        for (int q = 0; q < 4; q++)
            delta_pair_of_quads(&d);
        src = d.data_src;
    }
}

/* SceneGraphics_LoadLayout: 16-byte rows addressed by a row number. */
static void load_layout(uint32_t src, uint32_t base)
{
    uint32_t prev = base;
    for (;;) {
        uint8_t b = bus_read8(src++);
        if (b == 0xFF)
            return;
        Delta d;
        if (b == 0xC0) {   /* raw row */
            uint16_t row = (uint16_t)((bus_read8(src) << 8) | bus_read8(src + 1));
            src += 2;
            d.out = base + (uint16_t)(row << 4);
            d.data_src = src;
            prev = d.out;
            raw_copy(&d, 16);
            src = d.data_src;
            continue;
        }
        uint16_t row = (uint16_t)((b << 8) | bus_read8(src++));
        d.out = base + ((uint32_t)(uint16_t)(row << 4));
        d.prev = prev;
        prev = d.out;
        d.mask_src = src;
        d.data_src = src + 2;
        delta_pair_of_quads(&d);
        delta_pair_of_quads(&d);
        src = d.data_src;
    }
}

/* ---- plane map decompression (SceneGraphics_DecompressPlaneMaps) ------
 * A stream of commands, each producing 8 name-table words. The command
 * byte (a multiple of 4, negative = end) says which bit masks follow:
 *   bit 6 horizontal flip, bit 5 vertical flip, bit 4 copy previous,
 *   bit 3 previous + 1, bit 2 previous - 1      (mask bytes in that order)
 * Each mask is consumed one bit per word, most significant bit first. A
 * word that is not a copy/increment/decrement reads a tile byte, added to a
 * base that depends on where in RAM the map is written. */

static const uint16_t k_plane_map_art_base[] = {   /* PlaneMapDecompArtTileTable */
    0x0000, 0x2000, 0x2000, 0x4000, 0x6000, 0x4000, 0x4000, 0x4000,
    0x4000, 0x4000, 0x4000, 0x4000, 0x4000, 0x4000,
};

static void decompress_plane_map(uint32_t src, uint32_t dest)
{
    uint16_t base = (uint16_t)((uint16_t)(dest - RAM_CHUNK_TABLE) >> 1);
    unsigned slot = (unsigned)(base >> 5) / 2;
    base = (uint16_t)(base + 0x100);
    if (slot < sizeof(k_plane_map_art_base) / sizeof(k_plane_map_art_base[0]))
        base = (uint16_t)(base + k_plane_map_art_base[slot]);
    base |= 0x8000;   /* high priority */
    PlaneMapDecompress(src, dest, base);
}

/* PlaneMapDecomp_Main: `base` is added to every tile byte read. */
void PlaneMapDecompress(uint32_t src, uint32_t dest, uint16_t base)
{
    uint16_t value = 0;
    for (;;) {
        uint8_t cmd = bus_read8(src++);
        if (cmd & 0x80)
            return;
        unsigned t = cmd >> 2;
        uint8_t hflip = (t & 0x10) ? bus_read8(src++) : 0;
        uint8_t vflip = (t & 0x08) ? bus_read8(src++) : 0;
        uint8_t copy  = (t & 0x04) ? bus_read8(src++) : 0;
        uint8_t incr  = (t & 0x02) ? bus_read8(src++) : 0;
        uint8_t decr  = (t & 0x01) ? bus_read8(src++) : 0;

        for (int i = 0; i < 8; i++) {
            bool c = copy & 0x80, in = incr & 0x80, de = decr & 0x80;
            copy <<= 1; incr <<= 1; decr <<= 1;
            if (c)
                ;                            /* keep previous word */
            else if (in)
                value++;
            else if (de)
                value--;
            else
                value = (uint16_t)(bus_read8(src++) + base);

            if (t & 0x08) {
                if (vflip & 0x80) value |= 0x1000; else value &= ~0x1000;
                vflip <<= 1;
            }
            if (t & 0x10) {
                if (hflip & 0x80) value |= 0x0800; else value &= ~0x0800;
                hflip <<= 1;
            }
            ram_w16(dest, value);
            dest += 2;
        }
    }
}

/* ---- Nemesis to VRAM (loc_D878) -------------------------------------
 * The game streams straight into the VDP; the port decodes into a buffer
 * and copies it. */
static void nemesis_to_vram(uint32_t src, uint16_t vram_addr)
{
    static uint8_t buffer[VDP_VRAM_SIZE];
    uint32_t bytes = scene_nemesis_decode(src, buffer, sizeof(buffer));
    vdp_vram_write_bytes(vram_addr, buffer, (int)bytes);
}

void NemesisToVRAM(uint32_t src, uint16_t vram_addr) { nemesis_to_vram(src, vram_addr); }

/* loc_D864 */
static void nemesis_to_ram(uint32_t src, uint32_t dest)
{
    static uint8_t buffer[WORK_RAM_SIZE];
    uint32_t bytes = scene_nemesis_decode(src, buffer, sizeof(buffer));
    for (uint32_t i = 0; i < bytes && i < sizeof(buffer); i++)
        ram_w8(dest + i, buffer[i]);
}

/* ---- the loader ---------------------------------------------------------- */

static void load_uncompressed_to_ram(uint32_t src, uint32_t dest, uint16_t size)
{
    /* (size >> 4) blocks of 16 bytes (as a dbf count), then (size & $C)/4 longs */
    uint16_t blocks = (uint16_t)((size >> 4) - 1);
    uint32_t n = ((uint32_t)blocks + 1) * 16 + (size & 0x0C);
    for (uint32_t i = 0; i < n; i++)
        ram_w8(dest + i, bus_read8(src + i));
}

void UpdateSceneID(void)
{
    uint32_t a = ADDR_Scene_UpdateSceneOffs + ram_u16(RAM_SCENE_ID);
    a += (uint32_t)(int32_t)(int16_t)bus_read16(a);
    uint16_t scene = ram_u16(RAM_SCENE_ID);
    uint16_t gen = ram_u16(RAM_GENERATION_INDEX);
    /* { byte generation, byte event flag, word replacement scene } ... */
    for (;;) {
        uint8_t g = bus_read8(a);
        if (g & 0x80)
            break;
        if (g == gen && ram_u8(RAM_EVENT_FLAGS + bus_read8(a + 1)))
            scene = bus_read16(a + 2);
        a += 4;
    }
    ram_w16(RAM_SCENE_ID, scene);
}

/* The port: LoadNativeWalker has used the window plane. */
static bool s_native_used;

void ProcessSceneData(void)
{
    GuestColours_Clear();
    if (s_native_used)
        ClearWindowPlane();
    s_native_used = false;
    UpdateSceneID();
    uint32_t a = ADDR_Scene_GraphicsOffset + ram_u16(RAM_SCENE_ID);
    a += (uint32_t)(int32_t)(int16_t)bus_read16(a);

    for (;;) {
        uint16_t size = bus_read16(a);
        if (size == 0)
            return;
        uint16_t type = bus_read16(a + 2);
        uint32_t src  = bus_read32(a + 4);
        uint32_t dest = bus_read32(a + 8);
        a += 12;

        switch (type) {
        case 0x00: load_uncompressed_to_ram(src, dest, size); break;
        case 0x04: LoadDataInVRAMWithOffset(src, (uint16_t)dest, size); break;
        case 0x08: CopyTargetPaletteTable(src, (int)(uint16_t)dest, size); break;
        case 0x0C: nemesis_to_vram(src, (uint16_t)dest); break;
        case 0x10: load_chunks(src, dest); break;
        case 0x14: load_layout(src, dest); break;
        case 0x18: nemesis_to_ram(src, dest); break;
        case 0x1C: decompress_plane_map(src, dest); break;
        case 0x20:
            CopyTargetPaletteTable(src + ram_u16(RAM_GENERATION_INDEX) * 32u,
                                   (int)(uint16_t)dest, size);
            break;
        default:
            report_unported("scene graphics type", type);
            return;
        }
    }
}

/* The party's colours in each generation: light and dark pairs from 7 on
 * are the generation's own, the others are the same in all. */
#define CHARACTER_PALETTES 0x03A1F0u
static int colour_gap(int gen, int colour, int into, int as)
{
    uint16_t x = bus_read16(CHARACTER_PALETTES + (uint32_t)(gen * 32 + colour * 2));
    uint16_t y = bus_read16(CHARACTER_PALETTES + (uint32_t)(into * 32 + as * 2));
    int sum = 0;
    for (int s = 0; s < 12; s += 4) {
        int d = (x >> s & 0xF) - (y >> s & 0xF);
        sum += d * d;
    }
    return sum;
}

/* Where each party slot's walking sprites are in work RAM, and those of the
 * generation's own five as its transition scene has them. */
static const uint16_t k_walker[5] = { 0x6600, 0x9000, 0x8580, 0x7080, 0x7B00 };

static uint32_t decode_walker(int gen, int slot, uint8_t *out, uint32_t room)
{
    uint32_t a = ADDR_Scene_GraphicsOffset + 0x384 + (uint32_t)gen * 2;
    a += (uint32_t)(int32_t)(int16_t)bus_read16(a);
    for (; bus_read16(a); a += 12)
        if (bus_read16(a + 2) == 0x18 && bus_read16(a + 10) == k_walker[slot]) {
            uint32_t bytes = scene_nemesis_decode(bus_read32(a + 4), out, room);
            return bytes < room ? bytes : room;
        }
    return 0;
}

/* The port: the walking sprites of the character who is in slot `from` in
 * generation `gen`, into party slot `to`. The generation's own five are
 * loaded by its transition scene, each to a place of its own. Colours the
 * generation being played doesn't have become its nearest pair. */
void LoadCharacterArt(int gen, int from, int to)
{
    static const uint8_t k_own[3] = { 7, 11, 13 };
    static const uint8_t k_pair[7] = { 7, 11, 13, 2, 3, 5, 9 };
    static uint8_t art[WORK_RAM_SIZE];
    int now = ram_u16(RAM_GENERATION_INDEX);
    uint8_t as[16];
    for (int i = 0; i < 16; i++)
        as[i] = (uint8_t)i;
    for (int i = 0; i < 3; i++) {
        int c = k_own[i], best = c;
        int gap = colour_gap(gen, c, now, c) + colour_gap(gen, c + 1, now, c + 1);
        for (int j = 0; j < 7; j++) {
            int q = k_pair[j], g = colour_gap(gen, c, now, q) + colour_gap(gen, c + 1, now, q + 1);
            if (g < gap) {
                gap = g;
                best = q;
            }
        }
        as[c] = (uint8_t)best;
        as[c + 1] = (uint8_t)(best + 1);
    }
    uint32_t bytes = decode_walker(gen, from, art, sizeof art);
    for (uint32_t i = 0; i < bytes; i++)
        ram_w8((0xFFFF0000u | k_walker[to]) + i, (uint8_t)(as[art[i] >> 4] << 4 | as[art[i] & 0xF]));
}

/* In the window plane, which only battles show: cleared again with the next
 * scene. */
#define NATIVE_TILES 0xC0

uint16_t LoadNativeWalker(uint32_t art, uint16_t slot_tile)
{
    static uint8_t s_art[5][0x3000];
    static uint32_t s_bytes[5];
    static int s_gen[5] = { -1, -1, -1, -1, -1 };
    int gen = ram_u16(RAM_GENERATION_INDEX);
    for (int slot = 0; slot < 5; slot++) {
        uint32_t from = 0xFFFF0000u | k_walker[slot];
        if (art < from || art >= from + 0xA80)
            continue;
        if (s_gen[slot] != gen) {
            s_bytes[slot] = decode_walker(gen, slot, s_art[slot], sizeof s_art[slot]);
            s_gen[slot] = gen;
        }
        if (art - from + 0x180 > s_bytes[slot])
            return 0;
        vdp_vram_write_bytes((uint16_t)((slot_tile + NATIVE_TILES) * 32), s_art[slot] + (art - from), 0x180);
        s_native_used = true;
        return NATIVE_TILES;
    }
    return 0;
}

/* ---- the port: the face of someone from another generation ----------------
 * The menu's scene has a face for each of the generation's five: tiles, a
 * map of 8x8 cells and colours. The hero has colour line 0, slots 3 and 4
 * have lines 2 and 3, and Mieu and Wren share line 1. */
#define FACE_CELLS 64
static const uint8_t k_face_line[5] = { 0, 1, 1, 2, 3 };

typedef struct Face { uint32_t tiles, map, colours; } Face;

static Face find_face(int gen, int slot)
{
    Face f = { 0, 0, 0 };
    uint32_t a = ADDR_Scene_GraphicsOffset + bus_read16(ADDR_PortraitScenes + (uint32_t)gen * 2);
    a += (uint32_t)(int32_t)(int16_t)bus_read16(a);
    for (; bus_read16(a); a += 12) {
        uint16_t type = bus_read16(a + 2), to = bus_read16(a + 10);
        if (type == 0x0C && to == 0x2000 + slot * 0x800)
            f.tiles = bus_read32(a + 4);
        else if (type == 0x1C && to == 0x4400 + slot * 0x80)
            f.map = bus_read32(a + 4);
        else if (type == 0x08 && to == k_face_line[slot] * 0x30)
            f.colours = bus_read32(a + 4);
    }
    return f;
}

/* How far colour c of `colours` (in the ROM) is from its nearest in `line`
 * of the menu's own, which goes to *as. The first five are the windows'. */
static int nearest(uint32_t colours, int c, int line, uint8_t *as)
{
    uint16_t x = bus_read16(colours + (uint32_t)c * 2);
    int want[3] = { x >> 8 & 0xE, x >> 4 & 0xE, x & 0xE }, best = 9999;
    for (int i = 2; i < 16; i++) {
        uint32_t at = RAM_PALETTE_TARGET + (uint32_t)(line * 16 + i) * 3;
        int gap = 0;
        for (int k = 0; k < 3; k++) {
            int d = want[k] - ram_u8(at + (uint32_t)k);
            gap += d * d;
        }
        if (gap < best) {
            best = gap;
            *as = (uint8_t)i;
        }
    }
    return best;
}

/* The face of slot `from` in generation `gen` for party slot `to`. Slots 1
 * to 4 get colours of their own. Slot 0 takes over line 0, which the
 * windows use too: all but the first five, which every face has alike. */
void LoadCharacterFace(int gen, int from, int to)
{
    static uint8_t tiles[VDP_VRAM_SIZE];
    Face f = find_face(gen, from);
    if (!f.tiles || !f.map || !f.colours)
        return;
    uint32_t bytes = scene_nemesis_decode(f.tiles, tiles, sizeof tiles);
    if (bytes > 0x800)
        bytes = 0x800;
    if (to) {
        GuestColours_Set(to - 1, f.colours, 0x140);
    } else {
        CopyTargetPaletteTable(f.colours + 10, 15, 11);
        uint8_t as[16] = { 0 };
        for (int c = 1; c < 16; c++)
            nearest(f.colours, c, 0, &as[c]);
        for (uint32_t i = 0; i < bytes; i++)
            tiles[i] = (uint8_t)(as[tiles[i] >> 4] << 4 | as[tiles[i] & 0xF]);
    }
    vdp_vram_write_bytes((uint16_t)(0x2000 + to * 0x800), tiles, (int)bytes);
    uint32_t map = RAM_CHUNK_TABLE + (uint32_t)to * 0x80;
    PlaneMapDecompress(f.map, map, (uint16_t)(0x8000 | (0x100 + to * 0x40)));
    for (uint32_t i = 0; i < FACE_CELLS * 2; i += 2)
        ram_w16(map + i, (uint16_t)(ram_u16(map + i) & ~0x6000));
}

bool CharacterPortrait(int gen, int slot, uint8_t pixels[64 * 64], uint16_t colours[16])
{
    static uint8_t tiles[VDP_VRAM_SIZE];
    Face f = find_face(gen, slot);
    if (!f.tiles || !f.map || !f.colours)
        return false;
    scene_nemesis_decode(f.tiles, tiles, sizeof tiles);
    for (uint32_t i = 0; i < 16; i++)
        colours[i] = bus_read16(f.colours + i * 2);
    /* The map unpacks into RAM only: borrow a bit of it. */
    uint8_t keep[FACE_CELLS * 2];
    for (uint32_t i = 0; i < sizeof keep; i++)
        keep[i] = ram_u8(RAM_CHUNK_TABLE + i);
    PlaneMapDecompress(f.map, RAM_CHUNK_TABLE, 0);
    for (int c = 0; c < FACE_CELLS; c++) {
        uint16_t v = ram_u16(RAM_CHUNK_TABLE + (uint32_t)c * 2);
        const uint8_t *t = tiles + (v & 0x3F) * 32;
        for (int y = 0; y < 8; y++)
            for (int x = 0; x < 8; x++) {
                int tx = v & 0x0800 ? 7 - x : x, ty = v & 0x1000 ? 7 - y : y;
                uint8_t two = t[ty * 4 + tx / 2];
                pixels[(c / 8 * 8 + y) * 64 + c % 8 * 8 + x] = tx & 1 ? two & 0xF : two >> 4;
            }
    }
    for (uint32_t i = 0; i < sizeof keep; i++)
        ram_w8(RAM_CHUNK_TABLE + i, keep[i]);
    return true;
}

/* loc_BABA: copies the scene's object definitions (8 bytes each: header
 * and update address) into the secondary object slots. */
void LoadSceneObjects(void) { LoadSceneObjectsTo(RAM_SECONDARY_OBJ_TABLE); }

/* loc_BAB4 loads them into the tertiary table instead (Wren's
 * transformation picture). */
void LoadSceneObjectsTo(uint32_t table)
{
    uint32_t a = ADDR_Scene_ObjectOffs + ram_u16(RAM_SCENE_ID);
    a += (uint32_t)(int32_t)(int16_t)bus_read16(a);
    int16_t count = (int16_t)bus_read16(a);
    a += 2;
    uint32_t slot = table;
    for (int i = 0; i <= count; i++, a += 2, slot += OBJ_SIZE) {
        uint32_t def = a + (uint32_t)(int32_t)(int16_t)bus_read16(a);
        ram_w32(slot + 0, bus_read32(def));
        ram_w32(slot + 4, bus_read32(def + 4));
    }
}
