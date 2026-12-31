/*
 * scene.c - scene graphics loading and scene objects.
 * Disasm: ProcessSceneData, UpdateSceneID, SceneGraphics_*, the delta
 * decoders at loc_7A9C/loc_7AF8, PlaneMapDecomp_*, loc_BABA (scene objects).
 *
 * Every scene (map, menu, title...) has a list in ROM of graphics to load:
 *   { word size, word type, long source, long destination } ... , word 0
 * where type selects one of the loaders below.
 */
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

void ProcessSceneData(void)
{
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
