/*
 * fieldview.c - see fieldview.h.
 *
 * The planes in VRAM only hold a ring of 16x16 blocks around the screen,
 * and only the part on screen is kept up to date, so a zoomed-out view
 * can't come from them. It is drawn instead from what the planes are
 * drawn from (map.c): the block grids in RAM, the 34-byte block
 * definitions (4x4 name table words each) and the tiles in VRAM, with the
 * VDP's priority rules. While zoomed, the game is asked to draw people
 * over the whole zoomed view (Obj_SpritePosOnScreenTest), and the sprites
 * are drawn from its sprite list, which keeps their full positions.
 */
#include "fieldview.h"

#include <stdio.h>
#include <string.h>

#include "game.h"
#include "tweaks.h"
#include "rom_addresses.h"
#include "vdp.h"
#include "ui/settings.h"
#include "ui/f1menu.h"
#include "input.h"

#define MAP_WIDTH    0xFFFFD208u   /* blocks */
#define MAP_HEIGHT   0xFFFFD20Eu
#define MAP_BG_HALF  0xFFFFD222u   /* plane B is drawn once and scrolls on its own */
#define CHUNK_SIZE   34
#define WORLD_MAP_WIDTH 0x60       /* every world map is 96 x 48 blocks */
#define SCENE_SUNKEN_PALACE 0x040  /* its camera runs at double speed */

static const float k_zoom[] = { 1.0f, 1.5f, 2.0f };
static const char *const k_zoom_names[] = { "Off", "x1.5", "x2" };

int         FieldView_ZoomChoices(void) { return 3; }
const char *FieldView_ZoomName(int i)   { return k_zoom_names[i < 0 || i > 2 ? 0 : i]; }

static int map_w(void) { return ram_u16(MAP_WIDTH); }
static int map_h(void) { return ram_u16(MAP_HEIGHT); }

/* Every world map is 96 x 48 blocks, but for Laya's world, the small one
 * with the Cryogenic Temple. */
#define SCENE_LAYA_WORLD 0x0BA
static bool is_world(void)
{
    return map_w() == WORLD_MAP_WIDTH || ram_u16(RAM_SCENE_ID) == SCENE_LAYA_WORLD;
}

/* A map is on screen: the minimap can show it. */
static bool map_on_screen(void)
{
    return Tweaks_FieldShown() && map_w() > 0 && map_h() > 0 && map_w() <= 0x60 &&
           map_h() <= 0x30 && (vdp_get_reg(1) & 0x40) && !Tweaks_PortraitScene();
}

/* ...and the zoom too: not in the sunken palace, whose camera runs at
 * double speed. */
static bool map_shown(void)
{
    return map_on_screen() && ram_u16(RAM_SCENE_ID) != SCENE_SUNKEN_PALACE;
}

/* The top left of the normal view, in map pixels. */
static int native_left(void) { return -(int16_t)ram_u16(RAM_CAMERA_X_POS); }
static int native_top(void)  { return (int16_t)ram_u16(RAM_CAMERA_Y_POS); }

/* One pixel of a tile from a name table entry (as the VDP reads it). */
static inline uint8_t tile_px(uint16_t entry, int px, int py)
{
    if (entry & 0x0800) px = 7 - px;
    if (entry & 0x1000) py = 7 - py;
    uint8_t byte = g_vdp.vram[(((uint32_t)(entry & 0x07FF) << 5) + (uint32_t)py * 4 + (uint32_t)(px >> 1)) & 0xFFFF];
    uint8_t idx = (px & 1) ? (byte & 0x0F) : (byte >> 4);
    if (!idx)
        return (uint8_t)(entry & 0x8000 ? VDP_PIX_PRIO : 0);
    return (uint8_t)(((entry >> 13) & 3) << 4 | idx | ((entry & 0x8000) ? VDP_PIX_PRIO : 0));
}

/* The name table entry of the map at (x, y), in map pixels; -1 off it. */
static inline int32_t map_entry(const uint8_t *layout, int w, int h, int x, int y)
{
    if (x < 0 || y < 0 || (x >> 5) >= w || (y >> 5) >= h)
        return -1;
    uint8_t chunk = layout[(y >> 5) * w + (x >> 5)];
    const uint8_t *e = &g_work_ram[(RAM_CHUNK_TABLE & 0xFFFF) + (uint32_t)chunk * CHUNK_SIZE + 2 +
                                   (uint32_t)(((y >> 3) & 3) * 8 + ((x >> 3) & 3) * 2)];
    return (int32_t)((e[0] << 8) | e[1]);
}

static float zoom_wanted(void)
{
    int choice = is_world() ? g_settings.qol_zoom_world : g_settings.qol_zoom_town;
    return k_zoom[choice < 0 || choice > 2 ? 0 : choice];
}

/* The zoomed view: its top left in map pixels and its scale. False when
 * the normal frame stays. */
static bool zoom_view(float *left_out, float *top_out, float *z_out)
{
    if (!map_shown())
        return false;
    const int w = map_w(), h = map_h();
    float z = zoom_wanted();
    /* Never wider than the map itself. */
    float zw = (float)(w * 32) / VDP_SCREEN_W, zh = (float)(h * 32) / VDP_SCREEN_H;
    if (z > zw) z = zw;
    if (z > zh) z = zh;
    if (z < 1.05f)
        return false;
    float vw = VDP_SCREEN_W * z, vh = VDP_SCREEN_H * z;
    /* Centred on the normal view, but kept on the map. */
    float left = (float)native_left() + VDP_SCREEN_W / 2.0f - vw / 2.0f;
    float top  = (float)native_top() + VDP_SCREEN_H / 2.0f - vh / 2.0f;
    float max_l = (float)(w * 32) - vw, max_t = (float)(h * 32) - vh;
    if (left > max_l) left = max_l;
    if (top > max_t)  top = max_t;
    if (left < 0) left = 0;
    if (top < 0)  top = 0;
    *left_out = left; *top_out = top; *z_out = z;
    return true;
}

bool FieldView_WideRect(int *x0, int *y0, int *x1, int *y1)
{
    float left, top, z;
    if (!zoom_view(&left, &top, &z))
        return false;
    *x0 = (int)left - native_left();
    *y0 = (int)top - native_top();
    *x1 = *x0 + (int)(VDP_SCREEN_W * z) + 1;
    *y1 = *y0 + (int)(VDP_SCREEN_H * z) + 1;
    return true;
}

/* ---- sprites over the whole zoomed view ----------------------------------------------
 * Drawn from the game's sprite list in RAM rather than the VDP's copy:
 * the list keeps full positions, where the VDP only has nine bits. */

#define SPR_W 720
#define SPR_H 520
#define SPRITE_LIST_MAX 128   /* the buffer at $D400 holds 128 entries */

static uint8_t s_spr[SPR_W * SPR_H];
static int s_spr_x0, s_spr_y0;   /* screen position of s_spr's top left */

static void draw_sprites(int x0, int y0)
{
    memset(s_spr, 0, sizeof s_spr);
    s_spr_x0 = x0;
    s_spr_y0 = y0;
    /* VBlank has sent the list to the VDP and kept its length here. */
    int count = ram_u16(RAM_SPRITE_NUM_SAVED) / 8;
    if (count > SPRITE_LIST_MAX)
        count = SPRITE_LIST_MAX;
    int index = 0;
    for (int n = 0; n < count; n++) {
        uint32_t e = RAM_SPRITE_TABLE_BUFFER + (uint32_t)index * 8;
        int y = (int16_t)ram_u16(e) - 128;
        uint8_t size = ram_u8(e + 2);
        uint8_t link = ram_u8(e + 3) & 0x7F;
        uint16_t attr = ram_u16(e + 4);
        int x = (int16_t)ram_u16(e + 6) - 128;
        int wc = ((size >> 2) & 3) + 1, hc = (size & 3) + 1;
        for (int py = 0; py < hc * 8; py++) {
            int dy = y + py - y0;
            if (dy < 0 || dy >= SPR_H)
                continue;
            int ty = (attr & 0x1000) ? hc * 8 - 1 - py : py;
            for (int px = 0; px < wc * 8; px++) {
                int dx = x + px - x0;
                if (dx < 0 || dx >= SPR_W || VDP_PIX_OPAQUE(s_spr[dy * SPR_W + dx]))
                    continue;   /* earlier sprites are in front */
                int tx = (attr & 0x0800) ? wc * 8 - 1 - px : px;
                uint16_t tile = (uint16_t)((attr & 0x07FF) + (tx >> 3) * hc + (ty >> 3));
                uint16_t entry = (uint16_t)((attr & 0x8000) | (attr & 0x6000) | (tile & 0x07FF));
                s_spr[dy * SPR_W + dx] = vdp_tile_pixel(entry, tx & 7, ty & 7);
            }
        }
        if (link == 0 || link >= count)
            break;
        index = link;
    }
}

/* The game's windows (messages, a chest's contents, yes/no) are written
 * into plane A over the map. Where plane A on screen holds something else
 * than the map at that spot, a window is there: those pixels are kept from
 * the normal picture (`pixels` holds it on entry) and laid over the zoomed
 * view, at their normal size and place. Returns how many there are. */
static uint32_t s_win_px[VDP_SCREEN_W * VDP_SCREEN_H];
static uint8_t  s_win_mask[VDP_SCREEN_W * VDP_SCREEN_H];

static int keep_windows(const uint32_t *pixels, int nl, int nt, int w, int h)
{
    const uint8_t *fg = &g_work_ram[RAM_MAP_LAYOUT_FG & 0xFFFF];
    const uint16_t base_a = vdp_plane_a_base();
    const int hs_a = vdp_vram_read16(vdp_hscroll_base()) & 0x3FF;
    const int vs_a = g_vdp.vsram[0] & 0x3FF;
    int n = 0;
    for (int y = 0; y < VDP_SCREEN_H; y++)
        for (int x = 0; x < VDP_SCREEN_W; x++) {
            int px = (x - hs_a) & 511, py = (y + vs_a) & 511;
            const uint8_t *e = &g_vdp.vram[(uint16_t)(base_a + ((py >> 3) * 64 + (px >> 3)) * 2)];
            uint16_t on_screen = (uint16_t)((e[0] << 8) | e[1]);
            int32_t map = map_entry(fg, w, h, nl + x, nt + y);
            bool win = map >= 0 && on_screen != (uint16_t)map;
            s_win_mask[y * VDP_SCREEN_W + x] = win;
            if (win) {
                s_win_px[y * VDP_SCREEN_W + x] = pixels[y * VDP_SCREEN_W + x];
                n++;
            }
        }
    return n;
}

bool FieldView_Render(uint32_t *pixels)
{
    float left, top, z;
    if (!zoom_view(&left, &top, &z))
        return false;
    const int w = map_w(), h = map_h();
    const int nl = native_left(), nt = native_top();
    const int windows = keep_windows(pixels, nl, nt, w, h);
    draw_sprites((int)left - nl - 8, (int)top - nt - 8);

    uint32_t palette[VDP_CRAM_COLORS];
    for (int i = 0; i < VDP_CRAM_COLORS; i++)
        palette[i] = vdp_color_to_argb(g_vdp.cram[i]);
    const uint8_t backdrop = vdp_get_reg(7) & 0x3F;
    const bool bg_apart = ram_u16(MAP_BG_HALF) != 0;
    const uint8_t *fg = &g_work_ram[RAM_MAP_LAYOUT_FG & 0xFFFF];
    const uint8_t *bgl = &g_work_ram[RAM_MAP_LAYOUT_BG & 0xFFFF];
    /* Plane B's own scroll, for backgrounds that move apart from the map. */
    const int hs_b = vdp_vram_read16((uint16_t)(vdp_hscroll_base() + 2)) & 0x3FF;
    const int vs_b = g_vdp.vsram[1] & 0x3FF;
    const uint16_t base_b = vdp_plane_b_base();

    int mxs[VDP_SCREEN_W];
    for (int x = 0; x < VDP_SCREEN_W; x++)
        mxs[x] = (int)(left + (float)x * z);

    for (int y = 0; y < VDP_SCREEN_H; y++) {
        const int my = (int)(top + (float)y * z);
        const int sy = my - nt;
        const int ry = sy - s_spr_y0;
        uint32_t *row = pixels + y * VDP_SCREEN_W;
        for (int x = 0; x < VDP_SCREEN_W; x++) {
            const int mx = mxs[x], sx = mx - nl;
            int32_t ea = map_entry(fg, w, h, mx, my);
            uint8_t pa = ea < 0 ? 0 : tile_px((uint16_t)ea, mx & 7, my & 7);
            uint8_t pb;
            if (bg_apart) {
                int px = (sx - hs_b) & 511, py = (sy + vs_b) & 511;
                const uint8_t *e = &g_vdp.vram[(uint16_t)(base_b + ((py >> 3) * 64 + (px >> 3)) * 2)];
                pb = tile_px((uint16_t)((e[0] << 8) | e[1]), px & 7, py & 7);
            } else {
                int32_t eb = map_entry(bgl, w, h, mx, my);
                pb = eb < 0 ? 0 : tile_px((uint16_t)eb, mx & 7, my & 7);
            }
            const int rx = sx - s_spr_x0;
            uint8_t ps = (ry >= 0 && ry < SPR_H && rx >= 0 && rx < SPR_W) ? s_spr[ry * SPR_W + rx] : 0;
            uint8_t c = backdrop;
            if      (VDP_PIX_OPAQUE(ps) && (ps & VDP_PIX_PRIO)) c = VDP_PIX_COLOR(ps);
            else if (VDP_PIX_OPAQUE(pa) && (pa & VDP_PIX_PRIO)) c = VDP_PIX_COLOR(pa);
            else if (VDP_PIX_OPAQUE(pb) && (pb & VDP_PIX_PRIO)) c = VDP_PIX_COLOR(pb);
            else if (VDP_PIX_OPAQUE(ps))                        c = VDP_PIX_COLOR(ps);
            else if (VDP_PIX_OPAQUE(pa))                        c = VDP_PIX_COLOR(pa);
            else if (VDP_PIX_OPAQUE(pb))                        c = VDP_PIX_COLOR(pb);
            row[x] = palette[c];
        }
    }
    if (windows)
        for (int i = 0; i < VDP_SCREEN_W * VDP_SCREEN_H; i++)
            if (s_win_mask[i])
                pixels[i] = s_win_px[i];
    return true;
}

/* ---- zoom keys ------------------------------------------------------------------ */

void FieldView_ZoomKeys(void)
{
    int in = input_take_presses(BTN_ZOOM_IN), out = input_take_presses(BTN_ZOOM_OUT);
    if ((!in && !out) || !map_shown())
        return;   /* presses elsewhere are dropped */
    bool world = is_world();
    int *z = world ? &g_settings.qol_zoom_world : &g_settings.qol_zoom_town;
    int v = *z;
    for (; in > 0; in--)
        if (v > 0) v--;
    for (; out > 0; out--)
        if (v + 1 < FieldView_ZoomChoices()) v++;   /* stays at the widest */
    if (v == *z)
        return;
    *z = v;
    settings_save();
    char note[24];
    snprintf(note, sizeof note, "%s zoom %s", world ? "World map" : "Town map", FieldView_ZoomName(v));
    f1menu_toast(note);
}

/* Each secondary object's last placing, in frames (s_place_tick counts
 * the frames drawn). */
static uint32_t s_placed[SECONDARY_OBJ_COUNT], s_place_tick;

void FieldView_NoteObject(uint32_t obj)
{
    uint32_t slot = (obj - RAM_SECONDARY_OBJ_TABLE) / OBJ_SIZE;
    if (obj >= RAM_SECONDARY_OBJ_TABLE && slot < SECONDARY_OBJ_COUNT)
        s_placed[slot] = s_place_tick;
}

/* The Minimap button: hides or shows it (Quality of Life > Minimap). */
void FieldView_MinimapKey(void)
{
    int n = input_take_presses(BTN_MINIMAP);
    if (!(n & 1))
        return;
    if (!Tweaks_HaveMonitor()) {
        f1menu_toast("No Monitor: no minimap");
        return;
    }
    g_settings.qol_minimap = !g_settings.qol_minimap;
    settings_save();
    f1menu_toast(g_settings.qol_minimap ? "Minimap on" : "Minimap off");
}

/* ---- minimap ---------------------------------------------------------------------- */

/* The average colour of each block definition, for each layer: one pixel
 * of the minimap per block. */
static struct {
    uint32_t colour[256];   /* opaque pixels of the block, averaged */
    uint8_t  cover[256];    /* how much of the block is opaque, 0-64 */
    uint8_t  solid[256];    /* how many of its 4x4 collision cells block, 0-16 */
    bool     lift[256];     /* a floor that looks like a wall here: drawn lighter */
    bool     dim[256];      /* a wall that a floor here looks like: drawn darker */
    int      frames;        /* refreshed now and then: palettes animate */
    uint16_t scene;
} s_mini;

static void block_colours(void)
{
    for (int c = 0; c < 256; c++) {
        uint32_t r = 0, g = 0, b = 0, n = 0;
        uint32_t def = RAM_CHUNK_TABLE + (uint32_t)c * CHUNK_SIZE + 2;
        for (int t = 0; t < 16; t++) {
            uint16_t entry = ram_u16(def + (uint32_t)t * 2);
            for (int py = 0; py < 8; py += 2)
                for (int px = 0; px < 8; px += 2) {
                    uint8_t p = vdp_tile_pixel(entry, px, py);
                    if (!VDP_PIX_OPAQUE(p))
                        continue;
                    uint32_t argb = vdp_color_to_argb(g_vdp.cram[VDP_PIX_COLOR(p)]);
                    r += (argb >> 16) & 0xFF; g += (argb >> 8) & 0xFF; b += argb & 0xFF;
                    n++;
                }
        }
        s_mini.cover[c] = (uint8_t)(n / 4);   /* 256 samples -> 0-64 */
        uint32_t pattern = ADDR_CollisionPatterns + ((uint32_t)ram_u16(def - 2) << 4);
        int solid = 0;
        for (int i = 0; i < 16; i++)
            solid += bus_read8(pattern + (uint32_t)i) != 0;
        s_mini.solid[c] = (uint8_t)solid;
        s_mini.colour[c] = n ? 0xFF000000u | (r / n) << 16 | (g / n) << 8 | (b / n) : 0xFF000000u;
    }
}

static uint32_t mix(uint32_t a, uint32_t b, int wa /* 0-64 */)
{
    uint32_t out = 0xFF000000u;
    for (int sh = 0; sh <= 16; sh += 8) {
        uint32_t ca = (a >> sh) & 0xFF, cb = (b >> sh) & 0xFF;
        out |= ((ca * (uint32_t)wa + cb * (uint32_t)(64 - wa)) / 64) << sh;
    }
    return out;
}

static void put(uint32_t *pixels, int x, int y, uint32_t c)
{
    if (x >= 0 && x < VDP_SCREEN_W && y >= 0 && y < VDP_SCREEN_H)
        pixels[y * VDP_SCREEN_W + x] = c;
}

/* ---- minimap markers ---------------------------------------------------------------
 * Dungeons: the chests not opened yet and the scene's exits (stairs, doors,
 * the way out). The world map: its exits, which are the towns, dungeons
 * and other places. Towns: none. */

#define ADDR_TRANSITIONS          ADDR_Scene_TransitionDataOffs   /* 16 bytes an exit */
#define LAYA_PALACE_DATA          0x019F9Cu   /* LayaPalaceDataOffs, as in obj_world.c */
#define RAM_TREASURE_CHEST_FLAGS  0xFFFFBCA0u
#define GSF4_CAN_ESCAPIPE         4
#define GSF_RANDOM_BATTLES        1      /* the scene has random battles */
/* Objects (the party, chests, people, exits) sit in sprite space: a map
 * pixel plus $80 on each axis, the VDP's sprite origin. */
#define OBJ_ORIGIN                0x80
/* A walker's y is at its feet, the bottom edge of the block it stands on:
 * half a block up is the block itself. */
#define FEET                      16
#define CHEST_ID                  0x32   /* a chest's index in the opened flags (obj_chest.c) */

/* A marker fills the one block it is on, the size of a block on the
 * minimap, as the party's square does; on the world map, where a block is
 * a single pixel, two pixels square so it can still be seen. */
static void mark(uint32_t *pixels, int x0, int y0, int mw, int mh, int bx, int by, int scale, uint32_t colour)
{
    int size = scale < 2 ? 2 : scale;
    for (int dy = 0; dy < size; dy++)
        for (int dx = 0; dx < size; dx++) {
            int px = bx * scale + dx, py = by * scale + dy;
            if (px >= 0 && px < mw && py >= 0 && py < mh)
                put(pixels, x0 + px, y0 + py, colour);
        }
}

/* Where Wren changes, in their own colour, while the party has what it
 * takes (the part in a bag, or its chest opened, as the spots themselves
 * check): the Aquaskimmer's piers (Obj_Dock, at its x, its y the bottom of
 * a 32-pixel box), the airstrips (Obj_Airport: boxes of $3F x $17 from the
 * list at $30) and the dives (Obj_SceneTransitionsSubmersible, a box at
 * its x, y). The airstrips and dives leave the scene when the part isn't
 * there; the piers stay, so that is checked here. */
#define OBJ_DOCK          0x01A7E8u
#define OBJ_AIRPORT       0x019166u
#define OBJ_DIVE          0x0024D6u
#define AIRPORT_BOXES     0x30
#define DIVE_WIDTH        0x26
#define DIVE_HEIGHT       0x27
#define CHEST_AQUA_PARTS  0x2E

static void wren_spots(uint32_t *pixels, int x0, int y0, int mw, int mh, int scale)
{
    uint32_t colour = vdp_color_to_argb(0x0E0E);
    for (int i = 0; i < SECONDARY_OBJ_COUNT; i++) {
        uint32_t o = RAM_SECONDARY_OBJ_TABLE + (uint32_t)i * OBJ_SIZE;
        if (!ram_u8(o))
            continue;
        uint32_t code = ram_u32(o + OBJ_UPDATE_ADDR) & 0xFFFFFFu;
        int ox = ram_u16(o + OBJ_X_POS) - OBJ_ORIGIN, oy = ram_u16(o + OBJ_Y_POS) - OBJ_ORIGIN;
        if (code == OBJ_DOCK && Tweaks_HavePart(CHEST_AQUA_PARTS)) {
            mark(pixels, x0, y0, mw, mh, ox / 32, (oy - 8) / 32, scale, colour);
        } else if (code == OBJ_DIVE) {
            int x = ox + ram_u8(o + DIVE_WIDTH) / 2, y = oy + ram_u8(o + DIVE_HEIGHT) / 2;
            mark(pixels, x0, y0, mw, mh, x / 32, y / 32, scale, colour);
        } else if (code == OBJ_AIRPORT) {
            uint32_t a = ram_u32(o + AIRPORT_BOXES);
            int16_t n = (int16_t)bus_read16(a);
            for (a += 2; n >= 0; n--, a += 4) {
                int x = bus_read16(a) + 0x1F - OBJ_ORIGIN, y = bus_read16(a + 2) + 0x0B - OBJ_ORIGIN;
                mark(pixels, x0, y0, mw, mh, x / 32, y / 32, scale, colour);
            }
        }
    }
}

static void draw_marks(uint32_t *pixels, int x0, int y0, int mw, int mh, int scale)
{
    bool world = is_world();
    /* A dungeon: random battles happen there (towns have none), or it was
     * entered through an exit that lets Escapipe bring the party back.
     * The first holds after loading a save too; the second covers the
     * few dungeons without battles. */
    bool dungeon = !world && (ram_btst(RAM_GLOBAL_STATUS_FLAGS, GSF_RANDOM_BATTLES) ||
                              ram_btst(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_CAN_ESCAPIPE));
    if (!world && !dungeon)
        return;
    /* World map places in red: the party is the white square. */
    uint32_t exit_colour = world ? vdp_color_to_argb(0x044E) : vdp_color_to_argb(0x0E80);
    uint32_t list = ADDR_TRANSITIONS + ram_u16(RAM_SCENE_ID);
    list += bus_read16(list);
    int16_t count = (int16_t)bus_read16(list);
    list += 2;
    for (int i = 0; i <= count; i++, list += 16) {
        int x = bus_read16(list) + bus_read8(list + 10) / 2 - OBJ_ORIGIN;
        int y = bus_read16(list + 2) + bus_read8(list + 11) / 2 - OBJ_ORIGIN;
        mark(pixels, x0, y0, mw, mh, x / 32, y / 32, scale, exit_colour);
    }
    if (world) {
        /* The Laya palaces aren't exits: one object (Obj_LayaPalace) checks
         * the world's list of them, {x, y, destination}, ending with a
         * negative x. They're marked like the exits. */
        for (int i = 0; i < SECONDARY_OBJ_COUNT; i++) {
            uint32_t o = RAM_SECONDARY_OBJ_TABLE + (uint32_t)i * OBJ_SIZE;
            if (!ram_u8(o) || ram_u32(o + OBJ_UPDATE_ADDR) != 0x019C6Au)   /* Obj_LayaPalace */
                continue;
            uint32_t p = LAYA_PALACE_DATA + ram_u8(o + OBJ_SUBTYPE) * 2u;
            p += bus_read16(p);
            for (; !(bus_read16(p) & 0x8000); p += 6) {
                int x = bus_read16(p) + 0x10 - OBJ_ORIGIN, y = bus_read16(p + 2) + 0x0C - OBJ_ORIGIN;
                mark(pixels, x0, y0, mw, mh, x / 32, y / 32, scale, exit_colour);
            }
            break;
        }
        wren_spots(pixels, x0, y0, mw, mh, scale);
    }
    if (!dungeon)
        return;
    /* The scene's objects: chests, and people (bosses are people too, the
     * fight starts when they're talked to or reached). */
    uint32_t yellow = vdp_color_to_argb(0x00EE), pink = vdp_color_to_argb(0x0C6E);
    /* The last frame any object was placed: while the game is paused (the
     * F1 menu), nothing is, and the markers stay as they were. */
    uint32_t latest = 0;
    for (int i = 0; i < SECONDARY_OBJ_COUNT; i++)
        if (s_placed[i] > latest)
            latest = s_placed[i];
    for (int i = 0; i < SECONDARY_OBJ_COUNT; i++) {
        uint32_t o = RAM_SECONDARY_OBJ_TABLE + (uint32_t)i * OBJ_SIZE;
        if (!ram_u8(o))
            continue;
        if (s_placed[i] + 2 < latest)
            continue;   /* no longer placed: parked out of the game's sight */
        uint32_t code = ram_u32(o + OBJ_UPDATE_ADDR);
        int x = ram_u16(o + OBJ_X_POS) - OBJ_ORIGIN, y = ram_u16(o + OBJ_Y_POS) - OBJ_ORIGIN - FEET;
        uint32_t colour;
        if (code == ADDR_Obj_TreasureChest) {
            if (ram_u8(RAM_TREASURE_CHEST_FLAGS + ram_u8(o + CHEST_ID)))
                continue;   /* opened */
            colour = yellow;
        } else if (code == ADDR_Obj_EventTreasureChest || code == ADDR_Obj_SceneTransitions ||
                   code == ADDR_Obj_SceneTransitionsDungeon || !ram_u32(o + OBJ_MAPPINGS) ||
                   code == 0x012FF4u || code == 0x01342Au) {
            /* hidden chests, exits (marked above), things that draw nothing,
             * and the barred gates (Obj_PrisonDoor, Obj_DivisiaDungnDoor) */
            continue;
        } else {
            colour = pink;
        }
        if (x < 0 || y < 0 || x >= map_w() * 32 || y >= map_h() * 32)
            continue;
        mark(pixels, x0, y0, mw, mh, x / 32, y / 32, scale, colour);
    }
}

/* Floors that look like the map's walls (broken glass among whole panes)
 * would vanish on the minimap: mark them to be drawn lighter. Floors that
 * already look like floors (grass, roads) are left as they are. */
static void find_lookalikes(int w, int h)
{
    bool used[256] = { false };
    for (int i = 0; i < w * h; i++)
        used[ram_u8(RAM_MAP_LAYOUT_FG + (uint32_t)i)] = true;
    memset(s_mini.dim, 0, sizeof s_mini.dim);
    for (int f = 0; f < 256; f++) {
        s_mini.lift[f] = false;
        if (!used[f] || s_mini.solid[f] > 4)
            continue;
        for (int wl = 0; wl < 256; wl++) {
            if (!used[wl] || s_mini.solid[wl] < 12)
                continue;
            int d = 0;
            for (int sh = 0; sh <= 16; sh += 8) {
                int e = (int)((s_mini.colour[f] >> sh) & 0xFF) - (int)((s_mini.colour[wl] >> sh) & 0xFF);
                d += e * e;
            }
            if (d < 40 * 40)
                s_mini.lift[f] = s_mini.dim[wl] = true;
        }
    }
}

void FieldView_Minimap(uint32_t *pixels, int frame)
{
    s_place_tick++;
    (void)frame;   /* nothing blinks now */
    if (!g_settings.qol_minimap || !map_on_screen() || !Tweaks_HaveMonitor() || Tweaks_InFlight())
        return;   /* the minimap is the Monitor's: none without one */
    /* Houses, shops and other rooms are a single screen (10 x 7 blocks,
     * the size of every such map in the game): nothing to show there.
     * Towns, dungeons and the world map are all larger. */
    if (map_w() * 32 <= VDP_SCREEN_W && map_h() * 32 <= VDP_SCREEN_H)
        return;
    if (!Tweaks_FieldSettled())
        return;   /* not over fades: its colours come from the palette */
    if (s_mini.frames-- <= 0 || s_mini.scene != ram_u16(RAM_SCENE_ID)) {
        block_colours();
        find_lookalikes(map_w(), map_h());
        s_mini.frames = 30;
        s_mini.scene = ram_u16(RAM_SCENE_ID);
    }
    int w = map_w(), h = map_h();
    int scale = (w <= 48 && h <= 28) ? 2 : 1;
    int mw = w * scale, mh = h * scale;
    int y0 = 10;
    int px = ram_u16(RAM_MAP_CONTROLS + OBJ_X_POS) - OBJ_ORIGIN;
    int py = ram_u16(RAM_MAP_CONTROLS + OBJ_Y_POS) - OBJ_ORIGIN - FEET;
    if (ram_u8(RAM_MAP_CONTROLS + 1) & (1 << 2 | 1 << 3 | 1 << 4)) {   /* MODE_AEROJET ... */
        px = ram_u16(0xFFFFD13Cu) - OBJ_ORIGIN;   /* RAM_VEHICLE_X */
        py = ram_u16(0xFFFFD13Eu) - OBJ_ORIGIN;   /* RAM_VEHICLE_Y */
    }
    /* Top right, or top left while the party (its sprite, around the
     * point above) would be under it there; it stays where it moved to
     * until the party walks under that side instead. */
    static bool s_left;
    {
        int sx = px - native_left(), sy = py - native_top();
        int l = sx - 12, r = sx + 12, t = sy - 20;   /* the sprite: head to feet */
        int right_x0 = VDP_SCREEN_W - mw - 10, left_x0 = 10;
        bool under_right = r >= right_x0 - 4 && l < right_x0 + mw + 4 && t < y0 + mh + 4;
        bool under_left  = r >= left_x0 - 4 && l < left_x0 + mw + 4 && t < y0 + mh + 4;
        if (!s_left && under_right && !under_left)
            s_left = true;
        else if (s_left && under_left && !under_right)
            s_left = false;
    }
    int x0 = s_left ? 10 : VDP_SCREEN_W - mw - 10;
    /* A frame in the colours of the game's windows. */
    uint32_t light = vdp_color_to_argb(0x0EEE), dark = vdp_color_to_argb(0x0222);
    for (int x = -2; x < mw + 2; x++) {
        put(pixels, x0 + x, y0 - 2, light); put(pixels, x0 + x, y0 + mh + 1, light);
        put(pixels, x0 + x, y0 - 1, dark);  put(pixels, x0 + x, y0 + mh, dark);
    }
    for (int y = -2; y < mh + 2; y++) {
        put(pixels, x0 - 2, y0 + y, light); put(pixels, x0 + mw + 1, y0 + y, light);
        put(pixels, x0 - 1, y0 + y, dark);  put(pixels, x0 + mw, y0 + y, dark);
    }
    bool bg_apart = ram_u16(MAP_BG_HALF) != 0;
    for (int by = 0; by < h; by++)
        for (int bx = 0; bx < w; bx++) {
            uint8_t fg = ram_u8(RAM_MAP_LAYOUT_FG + (uint32_t)(by * w + bx));
            uint32_t c = s_mini.colour[fg];
            if (!bg_apart && s_mini.cover[fg] < 64) {
                uint8_t bg = ram_u8(RAM_MAP_LAYOUT_BG + (uint32_t)(by * w + bx));
                c = s_mini.cover[fg] ? mix(c, s_mini.colour[bg], s_mini.cover[fg]) : s_mini.colour[bg];
            }
            if (s_mini.lift[fg])
                c = mix(c, 0xFFFFFFFFu, 40);
            else if (s_mini.dim[fg])
                c = mix(c, 0xFF000000u, 40);
            for (int dy = 0; dy < scale; dy++)
                for (int dx = 0; dx < scale; dx++)
                    put(pixels, x0 + bx * scale + dx, y0 + by * scale + dy, c);
        }
    if (g_settings.qol_minimap_marks)
        draw_marks(pixels, x0, y0, mw, mh, scale);
    /* The party: a white square on the block it stands on, or where Wren's
     * Aerojet, Submersible or Aquaskimmer is (the party stays where it
     * boarded; the vehicle has its own position, its centre). */
    mark(pixels, x0, y0, mw, mh, px / 32, py / 32, scale, light);

}
