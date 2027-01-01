/*
 * vdp.c - see vdp.h.
 *
 * Written from public Mega Drive hardware documentation (Sega's Genesis
 * Technical Overview and community VDP notes). Timing is not modelled:
 * writes take effect immediately and the frame is drawn in one pass.
 */
#include "vdp.h"
#include "bus.h"

#include <string.h>

Vdp g_vdp;

/* Register values the game writes at boot (VDPInitValues in disasm/ps3.asm). */
static const uint8_t k_boot_regs[VDP_REG_COUNT] = {
    0x04, 0x14, 0x30, 0x3C, 0x07, 0x6C, 0x00, 0x00,
    0x00, 0x00, 0xFF, 0x00, 0x81, 0x37, 0x00, 0x01,
    0x01, 0x00, 0x00, 0xFF, 0xFF, 0x00, 0x00, 0x80,
};

enum {                     /* access codes, CD3..CD0 */
    CODE_VRAM_READ   = 0x0,
    CODE_VRAM_WRITE  = 0x1,
    CODE_CRAM_WRITE  = 0x3,
    CODE_VSRAM_READ  = 0x4,
    CODE_VSRAM_WRITE = 0x5,
    CODE_CRAM_READ   = 0x8,
    CODE_DMA         = 0x20,
};

void vdp_reset(void)
{
    memset(&g_vdp, 0, sizeof(g_vdp));
    memcpy(g_vdp.reg, k_boot_regs, sizeof(k_boot_regs));
}

/* ------------------------------------------------------------------ */
/* registers and decoded addresses                                    */

static bool is_h40(void) { return (g_vdp.reg[12] & 0x81) != 0; }
static int  screen_width(void) { return is_h40() ? 320 : 256; }

void vdp_set_reg(int index, uint8_t value)
{
    if (index >= 0 && index < VDP_REG_COUNT)
        g_vdp.reg[index] = value;
}

uint8_t vdp_get_reg(int index)
{
    return (index >= 0 && index < VDP_REG_COUNT) ? g_vdp.reg[index] : 0;
}

uint16_t vdp_plane_a_base(void) { return (uint16_t)((g_vdp.reg[2] & 0x38) << 10); }
uint16_t vdp_plane_b_base(void) { return (uint16_t)((g_vdp.reg[4] & 0x07) << 13); }
uint16_t vdp_hscroll_base(void) { return (uint16_t)((g_vdp.reg[13] & 0x3F) << 10); }

uint16_t vdp_window_base(void)
{
    return (uint16_t)((g_vdp.reg[3] & (is_h40() ? 0x3C : 0x3E)) << 10);
}

uint16_t vdp_sprite_base(void)
{
    return (uint16_t)((g_vdp.reg[5] & (is_h40() ? 0x7E : 0x7F)) << 9);
}

static int auto_increment(void) { return g_vdp.reg[15]; }

static uint32_t dma_length(void)
{
    uint32_t len = g_vdp.reg[19] | (g_vdp.reg[20] << 8);
    return len ? len : 0x10000;
}

/* ------------------------------------------------------------------ */
/* memory access                                                      */

void vdp_vram_write16(uint16_t addr, uint16_t value)
{
    /* Odd addresses write the word byte-swapped, as on hardware. */
    uint8_t hi = (uint8_t)(value >> 8), lo = (uint8_t)value;
    if (addr & 1) { uint8_t t = hi; hi = lo; lo = t; }
    g_vdp.vram[addr & 0xFFFE] = hi;
    g_vdp.vram[addr | 1]      = lo;
}

uint16_t vdp_vram_read16(uint16_t addr)
{
    addr &= 0xFFFE;
    return (uint16_t)((g_vdp.vram[addr] << 8) | g_vdp.vram[addr + 1]);
}

void vdp_set_color(int index, uint16_t md_color)
{
    g_vdp.cram[index & (VDP_CRAM_COLORS - 1)] = md_color & 0x0EEE;
}

void vdp_set_vscroll(int index, uint16_t value)
{
    if (index >= 0 && index < VDP_VSRAM_WORDS)
        g_vdp.vsram[index] = value & 0x07FF;
}

static void write_target(uint8_t code, uint16_t addr, uint16_t value)
{
    switch (code & 0x0F) {
    case CODE_VRAM_WRITE:  vdp_vram_write16(addr, value); break;
    case CODE_CRAM_WRITE:  vdp_set_color((addr >> 1) & 0x3F, value); break;
    case CODE_VSRAM_WRITE: vdp_set_vscroll((addr >> 1), value); break;
    default: break;   /* write while set up for reading: ignored */
    }
}

void vdp_vram_write(uint16_t addr, const uint16_t *words, int count)
{
    for (int i = 0; i < count; i++, addr += 2)
        vdp_vram_write16(addr, words[i]);
}

void vdp_vram_write_bytes(uint16_t addr, const uint8_t *p, int count)
{
    for (int i = 0; i < count; i++)
        g_vdp.vram[(uint16_t)(addr + i)] = p[i];
}

void vdp_vram_fill(uint16_t addr, uint8_t value, int count)
{
    for (int i = 0; i < count; i++)
        g_vdp.vram[(uint16_t)(addr + i)] = value;
}

static void dma_from_bus(uint8_t code, uint32_t src, uint16_t dest, int words, int inc)
{
    for (int i = 0; i < words; i++) {
        write_target(code, dest, bus_read16(src));
        src += 2;
        dest = (uint16_t)(dest + inc);
    }
}

void vdp_dma_to_vram(uint32_t src, uint16_t dest, int words)
{
    dma_from_bus(CODE_VRAM_WRITE, src, dest, words, 2);
}

void vdp_dma_to_cram(uint32_t src, uint16_t dest, int words)
{
    dma_from_bus(CODE_CRAM_WRITE, src, dest, words, 2);
}

void vdp_dma_to_vsram(uint32_t src, uint16_t dest, int words)
{
    dma_from_bus(CODE_VSRAM_WRITE, src, dest, words, 2);
}

/* ------------------------------------------------------------------ */
/* port interface                                                     */

static void start_dma(void)
{
    uint8_t mode = g_vdp.reg[23] >> 6;
    uint32_t len = dma_length();

    if (mode <= 1) {   /* 68000 bus -> VDP */
        uint32_t src = ((uint32_t)(g_vdp.reg[23] & 0x7F) << 17)
                     | ((uint32_t)g_vdp.reg[22] << 9)
                     | ((uint32_t)g_vdp.reg[21] << 1);
        dma_from_bus(g_vdp.code, src, g_vdp.addr, (int)len, auto_increment());
        g_vdp.addr = (uint16_t)(g_vdp.addr + len * auto_increment());
        src += len * 2;
        g_vdp.reg[21] = (uint8_t)(src >> 1);
        g_vdp.reg[22] = (uint8_t)(src >> 9);
        g_vdp.reg[19] = g_vdp.reg[20] = 0;
    } else if (mode == 2) {   /* fill: runs on the next data port write */
        g_vdp.fill_pending = true;
    } else {   /* VRAM copy */
        uint16_t src = (uint16_t)(g_vdp.reg[21] | (g_vdp.reg[22] << 8));
        for (uint32_t i = 0; i < len; i++) {
            g_vdp.vram[g_vdp.addr] = g_vdp.vram[src++];
            g_vdp.addr = (uint16_t)(g_vdp.addr + auto_increment());
        }
        g_vdp.reg[19] = g_vdp.reg[20] = 0;
    }
}

void vdp_write_ctrl16(uint16_t w)
{
    if (!g_vdp.cmd_pending) {
        if ((w & 0xE000) == 0x8000) {   /* register write: 100r rrrr vvvv vvvv */
            vdp_set_reg((w >> 8) & 0x1F, (uint8_t)w);
            return;
        }
        g_vdp.code = (uint8_t)((g_vdp.code & 0x3C) | (w >> 14));
        g_vdp.addr = (uint16_t)((g_vdp.addr & 0xC000) | (w & 0x3FFF));
        g_vdp.cmd_pending = true;
        return;
    }

    g_vdp.cmd_pending = false;
    g_vdp.code = (uint8_t)((g_vdp.code & 0x03) | ((w >> 2) & 0x3C));
    g_vdp.addr = (uint16_t)((g_vdp.addr & 0x3FFF) | ((w & 3) << 14));

    if ((g_vdp.code & CODE_DMA) && (g_vdp.reg[1] & 0x10))
        start_dma();
}

void vdp_write_ctrl32(uint32_t cmd)
{
    vdp_write_ctrl16((uint16_t)(cmd >> 16));
    vdp_write_ctrl16((uint16_t)cmd);
}

void vdp_write_data16(uint16_t w)
{
    g_vdp.cmd_pending = false;
    write_target(g_vdp.code, g_vdp.addr, w);
    g_vdp.addr = (uint16_t)(g_vdp.addr + auto_increment());

    if (g_vdp.fill_pending) {
        g_vdp.fill_pending = false;
        uint32_t len = dma_length();
        for (uint32_t i = 0; i < len; i++) {
            g_vdp.vram[g_vdp.addr ^ 1] = (uint8_t)(w >> 8);
            g_vdp.addr = (uint16_t)(g_vdp.addr + auto_increment());
        }
        g_vdp.reg[19] = g_vdp.reg[20] = 0;
    }
}

uint16_t vdp_read_data16(void)
{
    uint16_t v = 0;
    g_vdp.cmd_pending = false;
    switch (g_vdp.code & 0x0F) {
    case CODE_VRAM_READ:  v = vdp_vram_read16(g_vdp.addr); break;
    case CODE_CRAM_READ:  v = g_vdp.cram[(g_vdp.addr >> 1) & 0x3F]; break;
    case CODE_VSRAM_READ: v = g_vdp.vsram[((g_vdp.addr >> 1)) % VDP_VSRAM_WORDS]; break;
    default: break;
    }
    g_vdp.addr = (uint16_t)(g_vdp.addr + auto_increment());
    return v;
}

uint16_t vdp_read_status(void)
{
    /* FIFO empty, no DMA busy; the game only polls the DMA bit. */
    g_vdp.cmd_pending = false;
    return 0x3600;
}

/* ------------------------------------------------------------------ */
/* rendering                                                          */

uint32_t vdp_color_to_argb(uint16_t c)
{
    /* Each 3-bit component scaled to 0..255 (0, 36, 73, ... 255). */
    uint32_t r = ((c >> 1) & 7) * 255 / 7;
    uint32_t g = ((c >> 5) & 7) * 255 / 7;
    uint32_t b = ((c >> 9) & 7) * 255 / 7;
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

/* One line of a layer: colour index (0..63, 0 in a palette = transparent)
 * plus priority in bit 7. */
#define PIX_PRIO 0x80
#define PIX_COLOR(p) ((p) & 0x7F)   /* 64 on: g_vdp_extra_cram */
#define PIX_OPAQUE(p) (((p) & 0x7F) != 0)
#define PIX_BLUE 0x40   /* colour 0 of an extra line, which no tile can give */
#define PIX_GOLD 0x50

static int plane_cells(int bits)
{
    switch (bits & 3) {
    case 1:  return 64;
    case 3:  return 128;
    default: return 32;
    }
}

static uint8_t tile_pixel(uint16_t entry, int px, int py)
{
    /* entry: p cc v h ttttttttttt */
    if (entry & 0x0800) px = 7 - px;
    if (entry & 0x1000) py = 7 - py;
    uint32_t addr = ((uint32_t)(entry & 0x07FF) << 5) + (uint32_t)py * 4 + (uint32_t)(px >> 1);
    uint8_t byte = g_vdp.vram[addr & 0xFFFF];
    uint8_t idx = (px & 1) ? (byte & 0x0F) : (byte >> 4);
    if (!idx)
        return 0;
    return (uint8_t)(((entry >> 13) & 3) << 4 | idx | ((entry & 0x8000) ? PIX_PRIO : 0));
}

uint16_t g_vdp_extra_cram[VDP_EXTRA_LINES * 16];
static int     s_extra_first;
static uint8_t s_extra_lines;

void vdp_extra_lines(int first_tile, uint8_t lines)
{
    s_extra_first = first_tile;
    s_extra_lines = lines;
}

static bool s_text_colours;
void vdp_text_colours(bool on) { s_text_colours = on; }

static uint8_t plane_pixel(uint16_t entry, int px, int py)
{
    if (s_text_colours && (entry & 0x8780) == 0x8000 && entry & (VDP_TEXT_BLUE | VDP_TEXT_GOLD)) {
        uint8_t t = tile_pixel(entry & 0xE7FF, px, py);
        return (t & 0x0F) != 1 || entry & 0x6000 ? t : (uint8_t)(PIX_PRIO | (entry & VDP_TEXT_GOLD ? PIX_GOLD : PIX_BLUE));
    }
    uint8_t p = tile_pixel(entry, px, py);
    int run = ((entry & 0x07FF) - s_extra_first) / VDP_EXTRA_TILES;
    if (!s_extra_lines || !p || (entry & 0x07FF) < s_extra_first || run >= VDP_EXTRA_LINES ||
        !(s_extra_lines >> run & 1))
        return p;
    return (uint8_t)((p & (PIX_PRIO | 0x0F)) | 0x40 | run << 4);
}

static void draw_plane_line(uint8_t *out, int line, int width, uint16_t base,
                            int layer /* 0 = A, 1 = B */)
{
    int pw = plane_cells(g_vdp.reg[16]);
    int ph = plane_cells(g_vdp.reg[16] >> 4);
    if (pw == 128 && ph > 32) ph = 32;   /* hardware limit: 4096 cells */
    if (ph == 128 && pw > 32) pw = 32;

    int hs_line;
    switch (g_vdp.reg[11] & 3) {
    case 2:  hs_line = line & ~7; break;
    case 3:  hs_line = line; break;
    default: hs_line = 0; break;
    }
    uint16_t hs_addr = (uint16_t)(vdp_hscroll_base() + hs_line * 4 + layer * 2);
    int hscroll = vdp_vram_read16(hs_addr) & 0x3FF;
    bool column_vscroll = (g_vdp.reg[11] & 4) != 0;

    for (int x = 0; x < width; x++) {
        int vs_index = column_vscroll ? ((x >> 4) * 2 + layer) : layer;
        if (vs_index >= VDP_VSRAM_WORDS) vs_index = layer;
        int vscroll = g_vdp.vsram[vs_index] & 0x3FF;

        int px = (x - hscroll) & (pw * 8 - 1);
        int py = (line + vscroll) & (ph * 8 - 1);
        uint16_t entry = vdp_vram_read16((uint16_t)(base + ((py >> 3) * pw + (px >> 3)) * 2));
        uint8_t p = plane_pixel(entry, px & 7, py & 7);
        out[x] = p ? p : (uint8_t)(entry & 0x8000 ? PIX_PRIO : 0);
    }
}

/* Replaces plane A pixels with the window plane where the window is shown. */
static void draw_window_line(uint8_t *out, int line, int width)
{
    uint8_t hreg = g_vdp.reg[17], vreg = g_vdp.reg[18];
    int vcut = (vreg & 0x1F) * 8;
    bool whole_line = (vreg & 0x80) ? (line >= vcut) : (line < vcut);

    int x0 = 0, x1 = 0;
    if (whole_line) {
        x0 = 0; x1 = width;
    } else {
        int hcut = (hreg & 0x1F) * 16;
        if (hcut > width) hcut = width;
        if (hreg & 0x80) { x0 = hcut; x1 = width; }
        else             { x0 = 0;    x1 = hcut;  }
    }
    if (x0 >= x1)
        return;

    int ww = is_h40() ? 64 : 32;
    uint16_t base = vdp_window_base();
    for (int x = x0; x < x1; x++) {
        uint16_t entry = vdp_vram_read16((uint16_t)(base + ((line >> 3) * ww + (x >> 3)) * 2));
        uint8_t p = plane_pixel(entry, x & 7, line & 7);
        out[x] = p ? p : (uint8_t)(entry & 0x8000 ? PIX_PRIO : 0);
    }
}

static void draw_sprite_line(uint8_t *out, int line, int width)
{
    memset(out, 0, (size_t)width);

    const int max_sprites  = is_h40() ? 80 : 64;
    const int max_per_line = is_h40() ? 20 : 16;
    const int max_pixels   = width;
    uint16_t base = vdp_sprite_base();

    int index = 0, on_line = 0, pixels = 0;
    for (int n = 0; n < max_sprites; n++) {
        uint16_t e = (uint16_t)(base + index * 8);
        int y    = (vdp_vram_read16(e) & 0x3FF) - 128;
        uint8_t size = g_vdp.vram[(uint16_t)(e + 2)];
        uint8_t link = g_vdp.vram[(uint16_t)(e + 3)] & 0x7F;
        uint16_t attr = vdp_vram_read16((uint16_t)(e + 4));
        int raw_x = vdp_vram_read16((uint16_t)(e + 6)) & 0x1FF;
        int x = raw_x - 128;
        int wc = ((size >> 2) & 3) + 1;
        int hc = (size & 3) + 1;

        if (line >= y && line < y + hc * 8) {
            if (raw_x == 0 && on_line > 0)
                break;               /* sprite masking */
            if (++on_line > max_per_line)
                break;
            int sy = line - y;
            if (attr & 0x1000) sy = hc * 8 - 1 - sy;
            for (int sx = 0; sx < wc * 8; sx++) {
                if (++pixels > max_pixels)
                    break;
                int dx = x + sx;
                if (dx < 0 || dx >= width || PIX_OPAQUE(out[dx]))
                    continue;
                int tx = (attr & 0x0800) ? (wc * 8 - 1 - sx) : sx;
                uint16_t tile = (uint16_t)((attr & 0x07FF) + (tx >> 3) * hc + (sy >> 3));
                uint16_t entry = (uint16_t)((attr & 0xE000) | (tile & 0x07FF));
                out[dx] = tile_pixel(entry, tx & 7, sy & 7);
            }
            if (pixels > max_pixels)
                break;
        }

        if (link == 0 || link >= max_sprites)
            break;
        index = link;
    }
}

uint8_t vdp_tile_pixel(uint16_t entry, int px, int py) { return tile_pixel(entry, px, py); }

/* So that coloured text fades with the rest. */
static uint32_t no_brighter(uint32_t c, uint32_t text)
{
    uint32_t top = 0, out = 0xFF000000u;
    for (int s = 0; s < 24; s += 8)
        top = (text >> s & 0xFF) > top ? text >> s & 0xFF : top;
    for (int s = 0; s < 24; s += 8)
        out |= ((c >> s & 0xFF) * top / 255) << s;
    return out;
}

void vdp_render(uint32_t *pixels)
{
    const int display_on = g_vdp.reg[1] & 0x40;
    if (!display_on) {
        for (int i = 0; i < VDP_SCREEN_W * VDP_SCREEN_H; i++)
            pixels[i] = 0xFF000000u;
        return;
    }

    uint32_t palette[VDP_CRAM_COLORS + VDP_EXTRA_LINES * 16];
    for (int i = 0; i < VDP_CRAM_COLORS; i++)
        palette[i] = vdp_color_to_argb(g_vdp.cram[i]);
    for (int i = 0; i < VDP_EXTRA_LINES * 16; i++)
        palette[VDP_CRAM_COLORS + i] = vdp_color_to_argb(g_vdp_extra_cram[i]);
    palette[PIX_BLUE] = no_brighter(VDP_ARGB_BLUE, palette[1]);
    palette[PIX_GOLD] = no_brighter(VDP_ARGB_GOLD, palette[1]);

    const int width = screen_width();
    const int x_off = (VDP_SCREEN_W - width) / 2;
    const uint8_t backdrop = g_vdp.reg[7] & 0x3F;

    uint8_t a[VDP_SCREEN_W], b[VDP_SCREEN_W], s[VDP_SCREEN_W];
    for (int line = 0; line < VDP_SCREEN_H; line++) {
        draw_plane_line(b, line, width, vdp_plane_b_base(), 1);
        draw_plane_line(a, line, width, vdp_plane_a_base(), 0);
        draw_window_line(a, line, width);
        draw_sprite_line(s, line, width);

        uint32_t *row = pixels + line * VDP_SCREEN_W;
        for (int x = 0; x < VDP_SCREEN_W; x++)
            row[x] = palette[backdrop];

        for (int x = 0; x < width; x++) {
            uint8_t pa = a[x], pb = b[x], ps = s[x];
            uint8_t c = backdrop;
            /* priority order, front to back */
            if      (PIX_OPAQUE(ps) && (ps & PIX_PRIO)) c = PIX_COLOR(ps);
            else if (PIX_OPAQUE(pa) && (pa & PIX_PRIO)) c = PIX_COLOR(pa);
            else if (PIX_OPAQUE(pb) && (pb & PIX_PRIO)) c = PIX_COLOR(pb);
            else if (PIX_OPAQUE(ps))                    c = PIX_COLOR(ps);
            else if (PIX_OPAQUE(pa))                    c = PIX_COLOR(pa);
            else if (PIX_OPAQUE(pb))                    c = PIX_COLOR(pb);
            row[x + x_off] = palette[c];
        }
    }
}
