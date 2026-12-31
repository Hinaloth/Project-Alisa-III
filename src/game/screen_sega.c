/*
 * screen_sega.c - the SEGA logo screen (disasm: ProcessSegaTiles and
 * loc_8440 ... loc_8690, USA/Europe code path).
 *
 * The logo is drawn by "walkers": each one stands on a pixel of the logo's
 * outline and, every frame, looks around (in eight directions, starting 90
 * degrees left of where it last went) for a neighbouring logo pixel that is
 * not drawn yet. The first one found becomes its next step; any further ones
 * spawn new walkers. A walker with nowhere to go retires. When none are left
 * the whole logo is revealed, its colours fade in, a shine sweeps across it
 * and the "TM" mark appears.
 *
 * The logo art (12 x 4 tiles) is decompressed from the ROM into RAM; the
 * partially drawn copy lives in another RAM buffer and is uploaded to VRAM
 * tiles 0-48 every frame.
 */
#include "game.h"
#include "rom_addresses.h"
#include "vdp.h"

#define LOGO_TILES_W      12
#define LOGO_ROW_BYTES    (LOGO_TILES_W * 32)   /* $180: one row of tiles */
#define DRAWN_BYTES       0x620                 /* tiles 0..48 */
#define WALKER_SLOTS      32

/* Walker slot layout (8 bytes):
 *   +0 x within tile (0-7), or -1 when the slot is free
 *   +2 y within tile (0-7); $FFxx = spawned this frame, starts next frame
 *   +4 byte offset of the current tile row/column in the art
 *   +6 direction 0,2,...,14 (0 = right, then clockwise) */

static uint32_t walker_addr(int i) { return RAM_SEGA_WALKERS + (uint32_t)i * 8; }

/* Shine colours for palette entries 4-15 (loc_86C0): 8 frames of 3 colours,
 * read from the ROM. */
#define ADDR_SHINE_COLORS 0x86C0u

/* The "TM" mark: two 8x8 tiles in colour 1 (loc_86F4), read from the ROM,
 * written to VRAM $A000 and placed on plane A next to the logo (loc_86F0). */
#define ADDR_TM_TILES 0x86F4u
#define TM_TILE_WORDS 32

/* Sega screen VDP setup (SegaScreen_VDPRegs). Same as the main game setup
 * except DMA is on and the sprite table sits at $A000 - which is where the
 * TM tiles get written later, so on real hardware a few stray sprites can
 * flash on the logo. The disasm's bugfixes option moves it to $A800. */
static const uint16_t k_sega_regs[] = {
    0x8004, 0x8134, 0x8230, 0x832C, 0x8407, 0x8550, 0x8600, 0x8700,
    0x8800, 0x8900, 0x8A00, 0x8B00, 0x8C81, 0x8D2B, 0x8E00, 0x8F02,
    0x9011, 0x9100, 0x9200,
};

/* loc_8346: request a CRAM update and wait for VBlank. */
static void frame_with_cram_update(void)
{
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_2, GSF2_UPDATE_CRAM);
    wait_vblank_raw();
}

/* loc_854E: upload $620 bytes of tile data from RAM to VRAM $0000. */
static void upload_logo_tiles(uint32_t ram)
{
    LoadDataInVRAMWithOffset(ram, 0x0000, DRAWN_BYTES);
}

/* Moves a pixel position one step in `dir` (loc_862A..loc_8690). */
static void step_position(int dir, int16_t *x, int16_t *y, int16_t *tile)
{
    bool right = dir == 0 || dir == 2 || dir == 14;
    bool left  = dir == 6 || dir == 8 || dir == 10;
    bool down  = dir == 2 || dir == 4 || dir == 6;
    bool up    = dir == 10 || dir == 12 || dir == 14;

    if (right && ++*x >= 8)  { *x = 0; *tile += 0x20; }
    if (left  && --*x < 0)   { *x = 7; *tile -= 0x20; }
    if (down  && ++*y >= 8)  { *y = 0; *tile += LOGO_ROW_BYTES; }
    if (up    && --*y < 0)   { *y = 7; *tile -= LOGO_ROW_BYTES; }
}

/* loc_8568: one walker's turn. */
static void walker_step(uint32_t w)
{
    bool moved = false;
    int dir = (ram_u16(w + 6) + 4) & 0x0E;   /* start 90 degrees to the left */

    for (int tries = 0; tries < 5; tries++, dir = (dir - 2) & 0x0E) {
        int16_t x = (int16_t)ram_u16(w + 0);
        int16_t y = (int16_t)ram_u16(w + 2);
        int16_t tile = (int16_t)ram_u16(w + 4);
        step_position(dir, &x, &y, &tile);

        uint8_t value = (x & 1) ? 0x01 : 0x10;   /* colour 1 in this nibble */
        uint8_t mask  = (x & 1) ? 0x0F : 0xF0;
        uint16_t offset = (uint16_t)((x >> 1) + y * 4 + tile);

        if ((ram_u8(RAM_ARTNEM_SEGA + offset) & mask) != value)
            continue;   /* not part of the logo */
        uint32_t drawn = RAM_SEGA_DRAWN_ART + offset;
        if ((ram_u8(drawn) & mask) == value)
            continue;   /* already drawn */
        ram_w8(drawn, (uint8_t)(ram_u8(drawn) | value));

        if (!moved) {
            moved = true;
            ram_w16(w + 6, (uint16_t)dir);
            ram_w16(RAM_SEGA_SAVED_POS + 0, (uint16_t)x);
            ram_w16(RAM_SEGA_SAVED_POS + 2, (uint16_t)y);
            ram_w16(RAM_SEGA_SAVED_POS + 4, (uint16_t)tile);
        } else {
            /* spawn a walker in the first free slot */
            ram_w16(RAM_SEGA_WALKER_COUNT, (uint16_t)(ram_u16(RAM_SEGA_WALKER_COUNT) + 1));
            uint32_t s = RAM_SEGA_WALKERS;
            while (!(ram_u16(s) & 0x8000))
                s += 8;
            ram_w16(s + 0, (uint16_t)x);
            ram_w16(s + 2, (uint16_t)(0xFF00 | (uint16_t)y));
            ram_w16(s + 4, (uint16_t)tile);
            ram_w16(s + 6, (uint16_t)dir);
        }
    }

    ram_w8(RAM_SEGA_STEP_FLAGS, moved ? 0x80 : 0);
    if (moved) {
        ram_w16(w + 0, ram_u16(RAM_SEGA_SAVED_POS + 0));
        ram_w16(w + 2, ram_u16(RAM_SEGA_SAVED_POS + 2));
        ram_w16(w + 4, ram_u16(RAM_SEGA_SAVED_POS + 4));
    } else {
        ram_w16(RAM_SEGA_WALKER_COUNT, (uint16_t)(ram_u16(RAM_SEGA_WALKER_COUNT) - 1));
        ram_w16(w + 0, 0xFFFF);
    }
}

static void trace_logo(void)
{
    do {
        for (int i = 0; i < WALKER_SLOTS; i++) {
            uint32_t w = walker_addr(i);
            if (ram_u16(w) & 0x8000)
                continue;                         /* free slot */
            uint16_t y = ram_u16(w + 2);
            if (y & 0x8000)                       /* spawned last frame */
                ram_w16(w + 2, (uint16_t)(int16_t)(int8_t)(y & 0xFF));
            else
                walker_step(w);
        }
        upload_logo_tiles(RAM_SEGA_DRAWN_ART);
        frame_with_cram_update();
    } while (ram_u16(RAM_SEGA_WALKER_COUNT) != 0);

    upload_logo_tiles(RAM_ARTNEM_SEGA);           /* reveal the full logo */
}

static void set_logo_color(int index, uint16_t color)
{
    ram_w16(RAM_PALETTE_TABLE_BUFFER + (uint32_t)index * 2, color);
    ram_w16(RAM_PALETTE_TABLE_BUFFER + 0x20 + (uint32_t)index * 2, color);
}

static void fade_in_logo_colors(void)
{
    uint16_t level = 0;
    for (int step = 0; step < 14; step++) {
        level = (uint16_t)(level + 0x111);
        for (int c = 2; c < 16; c++)
            set_logo_color(c, level);
        frame_with_cram_update();
    }
}

static void shine(void)
{
    int16_t pos[2] = { 7, 10 };   /* $FFFFF50E: one sweep per palette */
    for (int t = 13; t >= 0; t--) {
        if (t >= 6) {
            uint32_t c2 = RAM_PALETTE_TABLE_BUFFER + 2 * 2;
            ram_w16(c2, (uint16_t)(ram_u16(c2) - 0x111));
            ram_w16(c2 + 0x20, (uint16_t)(ram_u16(c2 + 0x20) - 0x111));
        }
        for (int pal = 0; pal < 2; pal++) {
            int frame = --pos[pal];
            uint32_t dst = RAM_PALETTE_TABLE_BUFFER + (uint32_t)pal * 0x20 + 4 * 2;
            for (int group = 0; group < 4; group++, dst += 6) {
                frame++;
                if (frame < 0 || frame >= 8)
                    continue;
                for (int k = 0; k < 3; k++)
                    ram_w16(dst + (uint32_t)k * 2, bus_read16(ADDR_SHINE_COLORS + (uint32_t)(frame * 3 + k) * 2));
            }
        }
        frame_with_cram_update();
        frame_with_cram_update();
    }
    ram_w16(RAM_SEGA_SHINE_POS + 0, (uint16_t)pos[0]);
    ram_w16(RAM_SEGA_SHINE_POS + 2, (uint16_t)pos[1]);
}

void ProcessSegaTiles(void)
{
    g_interrupts_enabled = false;
    (void)vdp_read_status();
    for (unsigned i = 0; i < sizeof(k_sega_regs) / sizeof(k_sega_regs[0]); i++)
        vdp_write_ctrl16(k_sega_regs[i]);

    vdp_set_vscroll(0, 0);
    vdp_set_vscroll(1, 0);
    vdp_vram_fill(0x0000, 0, VDP_VRAM_SIZE);   /* DMA fill of all of VRAM */

    NemDecom(ADDR_ArtNem_Sega, RAM_ARTNEM_SEGA);
    for (uint32_t a = 0; a < DRAWN_BYTES; a += 4)
        ram_w32(RAM_SEGA_DRAWN_ART + a, 0);

    /* Plane A at $C61C: 4 rows of 12 tiles, numbered from 1; the lower two
     * rows use palette 1. */
    uint16_t tile = 1;
    for (int pal = 0; pal < 2; pal++) {
        for (int row = 0; row < 2; row++) {
            uint16_t addr = (uint16_t)(0xC61C + (pal * 2 + row) * 0x80);
            for (int col = 0; col < LOGO_TILES_W; col++)
                vdp_vram_write16((uint16_t)(addr + col * 2), tile++);
        }
        tile |= 0x2000;
    }

    /* Palettes 0 and 1: colour 1 white, everything else black. */
    for (int c = 0; c < 32; c++)
        ram_w16(RAM_PALETTE_TABLE_BUFFER + (uint32_t)c * 2, (c & 15) == 1 ? 0x0EEE : 0);

    /* One walker to start with (loc_86B8): x 1, y 1, tile offset $20,
     * direction 2; all other slots free. */
    ram_w16(RAM_SEGA_WALKER_COUNT, 1);
    ram_w16(walker_addr(0) + 0, 0x0001);
    ram_w16(walker_addr(0) + 2, 0x0001);
    ram_w16(walker_addr(0) + 4, 0x0020);
    ram_w16(walker_addr(0) + 6, 0x0002);
    for (int i = 1; i < WALKER_SLOTS; i++)
        ram_w16(walker_addr(i), 0xFFFF);

    g_interrupts_enabled = true;
    vdp_write_ctrl16(0x8174);   /* display on, V-int on, DMA on */

    trace_logo();
    fade_in_logo_colors();
    shine();

    g_interrupts_enabled = false;
    for (unsigned i = 0; i < TM_TILE_WORDS; i++)
        vdp_vram_write16((uint16_t)(0xA000 + i * 2), bus_read16(ADDR_TM_TILES + i * 2));
    vdp_vram_write16(0xC634, 0x0500);
    vdp_vram_write16(0xC636, 0x0501);
    g_interrupts_enabled = true;

    for (int i = 0; i < 120; i++)
        frame_with_cram_update();
}
