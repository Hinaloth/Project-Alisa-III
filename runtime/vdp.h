/*
 * vdp.h - Mega Drive video display processor (VDP) model.
 *
 * Two ways in:
 *  - the port interface (vdp_write_ctrl32 / vdp_write_data16), which behaves
 *    like $C00004 / $C00000 so code ported from the disasm can keep its
 *    command words ($40000080 etc.) where that is the clearest option;
 *  - direct helpers (vdp_vram_write, vdp_vram_fill, vdp_dma_to_vram...) for
 *    new, readable code.
 *
 * The renderer draws a whole frame at once: planes A/B with full, per-cell
 * and per-line horizontal scroll, full and 2-cell vertical scroll, the window
 * plane, and sprites with priority and the per-line sprite limit.
 */
#ifndef PS3_RUNTIME_VDP_H
#define PS3_RUNTIME_VDP_H

#include <stdint.h>
#include <stdbool.h>

#define VDP_SCREEN_W     320   /* output size; H32 modes are centred */
#define VDP_SCREEN_H     224
#define VDP_VRAM_SIZE    0x10000
#define VDP_CRAM_COLORS  64
#define VDP_VSRAM_WORDS  40
#define VDP_REG_COUNT    24

typedef struct Vdp {
    uint8_t  vram[VDP_VRAM_SIZE];
    uint16_t cram[VDP_CRAM_COLORS];   /* ----BBB-GGG-RRR- */
    uint16_t vsram[VDP_VSRAM_WORDS];
    uint8_t  reg[VDP_REG_COUNT];

    /* port state */
    bool     cmd_pending;    /* first half of a two-word command written */
    uint8_t  code;           /* access code (CD5..CD0) */
    uint16_t addr;
    bool     fill_pending;   /* DMA fill waits for the next data write */
} Vdp;

extern Vdp g_vdp;

void vdp_reset(void);

/* --- port interface ------------------------------------------------- */
void     vdp_write_ctrl16(uint16_t word);
void     vdp_write_ctrl32(uint32_t cmd);
void     vdp_write_data16(uint16_t word);
uint16_t vdp_read_data16(void);
uint16_t vdp_read_status(void);

/* --- direct helpers ------------------------------------------------- */
void     vdp_set_reg(int index, uint8_t value);
uint8_t  vdp_get_reg(int index);
void     vdp_vram_write(uint16_t addr, const uint16_t *words, int count);
void     vdp_vram_write_bytes(uint16_t addr, const uint8_t *be_bytes, int count);
void     vdp_vram_write16(uint16_t addr, uint16_t value);
uint16_t vdp_vram_read16(uint16_t addr);
void     vdp_vram_fill(uint16_t addr, uint8_t value, int count);
void     vdp_set_color(int index, uint16_t md_color);
void     vdp_set_vscroll(int index, uint16_t value);

/* Like a 68000-to-VDP DMA: copies `words` words read from the 68000 bus
 * (ROM or work RAM) starting at `src` to VRAM/CRAM/VSRAM. */
void     vdp_dma_to_vram (uint32_t src, uint16_t dest, int words);
void     vdp_dma_to_cram (uint32_t src, uint16_t dest, int words);
void     vdp_dma_to_vsram(uint32_t src, uint16_t dest, int words);

/* Base addresses decoded from the registers. */
uint16_t vdp_plane_a_base(void);
uint16_t vdp_plane_b_base(void);
uint16_t vdp_window_base(void);
uint16_t vdp_sprite_base(void);
uint16_t vdp_hscroll_base(void);

/* Converts a CRAM entry to 0xAARRGGBB. */
uint32_t vdp_color_to_argb(uint16_t md_color);

/* Draws the current frame into `pixels` (VDP_SCREEN_W x VDP_SCREEN_H ARGB). */
void vdp_render(uint32_t *pixels);

/* Layer pixels, for drawing the picture another way (the port's map zoom):
 * bits 0-5 the CRAM colour (0 in the low four: transparent), bit 7 the
 * priority flag. */
#define VDP_PIX_PRIO      0x80
#define VDP_PIX_COLOR(p)  ((p) & 0x3F)
#define VDP_PIX_OPAQUE(p) (((p) & 0x0F) != 0)
/* One pixel of a tile, for a name table entry (pcc vh ttttttttttt). */
uint8_t vdp_tile_pixel(uint16_t entry, int px, int py);

#endif
