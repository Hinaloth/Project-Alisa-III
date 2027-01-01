/*
 * vdp_util.c - the game's VDP helper routines.
 * Disasm: VDPEnableVInterrupt ... ClearWindowPlane, LoadDataInVRAM*,
 * ProcessVRAMFill, loc_7184 / loc_71A6 (DMA queue), loc_70FE (DMA to VRAM).
 */
#include "game.h"
#include "vdp.h"
#include "tweaks.h"

#define ROUTINE_DMA_TO_VRAM  0x70FEu   /* loc_70FE */
#define ROUTINE_DMA_TO_VSRAM 0x70C6u   /* loc_70C6 */
#define ROUTINE_VRAM_FILL    0x71DEu   /* ProcessVRAMFill */

uint16_t vdp_cmd_to_addr(uint32_t cmd)
{
    return (uint16_t)(((cmd >> 16) & 0x3FFF) | ((cmd & 3) << 14));
}

static void write_reg1(uint16_t value)
{
    ram_w16(RAM_VDP_REG1_VALUES, value);
    vdp_write_ctrl16(value);
}

void VDPEnableVInterrupt(void)
{
    write_reg1(ram_u16(RAM_VDP_REG1_VALUES) | 0x0020);
    g_interrupts_enabled = true;
}

void VDPDisableVInterrupt(void)
{
    g_interrupts_enabled = false;
    write_reg1(ram_u16(RAM_VDP_REG1_VALUES) & ~0x0020);
}

void VDPEnableDisplay(void)
{
    write_reg1(ram_u16(RAM_VDP_REG1_VALUES) | 0x0040);
}

void VDPDisableDisplay(void)
{
    Tweaks_SetFieldDrawn(false);   /* whatever comes next may draw over the map */
    write_reg1(ram_u16(RAM_VDP_REG1_VALUES) & ~0x0040);
}

/* MainGameVDPSetupRegs */
static const uint16_t k_main_game_regs[] = {
    0x8004,   /* H-int off */
    0x8124,   /* display off, V-int on, DMA off */
    0x8230,   /* plane A at $C000 */
    0x832C,   /* window at $B000 */
    0x8407,   /* plane B at $E000 */
    0x8554,   /* sprite table at $A800 */
    0x8600,
    0x8700,   /* backdrop: palette 0 colour 0 */
    0x8800,
    0x8900,
    0x8A00,
    0x8B00,   /* full-screen H and V scroll */
    0x8C81,   /* 40 cells wide, no interlace, no shadow/highlight */
    0x8D2B,   /* H scroll table at $AC00 */
    0x8E00,
    0x8F02,   /* auto-increment 2 */
    0x9011,   /* planes 64x64 cells */
    0x9100,   /* window off */
    0x9200,
};

void MainGameVDPSetup(void)
{
    ram_w16(RAM_VDP_REG1_VALUES, k_main_game_regs[1]);
    for (unsigned i = 0; i < sizeof(k_main_game_regs) / sizeof(k_main_game_regs[0]); i++)
        vdp_write_ctrl16(k_main_game_regs[i]);
}

void ClearCRAM(void)
{
    for (int i = 0; i < VDP_CRAM_COLORS; i++)
        vdp_set_color(i, 0);
}

void ClearVSRAM(void)
{
    vdp_set_vscroll(0, 0);
    vdp_set_vscroll(1, 0);
}

void ClearHScroll(void)
{
    vdp_vram_write16(0xAC00, 0);
    vdp_vram_write16(0xAC02, 0);
}

void ClearSprites(void)
{
    ram_w16(RAM_SPRITE_NUM, 0);
    ram_bset(RAM_GLOBAL_STATUS_FLAGS_3, GSF3_CLEAR_SPRITES);
}

void ProcessVRAMFill(uint16_t vram_addr, int bytes, uint8_t value)
{
    vdp_vram_fill(vram_addr, value, bytes);
}

void ClearPlaneA(void)      { ProcessVRAMFill(0xC000, 0x2000, 0); }
void ClearPlaneB(void)      { ProcessVRAMFill(0xE000, 0x2000, 0); }
void ClearWindowPlane(void) { ProcessVRAMFill(0xB000, 0x1000, 0); }

void VDPClearAll(void)
{
    ClearSprites();
    ClearCRAM();
    ClearHScroll();
    ClearVSRAM();
    ClearWindowPlane();
    ClearPlaneA();
    ClearPlaneB();
}

void UpdateCRAM(void)
{
    for (int i = 0; i < VDP_CRAM_COLORS; i++)
        vdp_set_color(i, ram_u16(RAM_PALETTE_TABLE_BUFFER + i * 2));
    GuestColours_Upload();
}

void LoadDataInVRAMWithOffset(uint32_t src, uint16_t vram_addr, int bytes)
{
    for (int i = 0; i < bytes / 2; i++)
        vdp_vram_write16((uint16_t)(vram_addr + i * 2), bus_read16(src + (uint32_t)i * 2));
}

void LoadVSRAMData(uint32_t src, uint16_t vsram_addr, int bytes)
{
    for (int i = 0; i < bytes / 2; i++)
        vdp_set_vscroll((vsram_addr >> 1) + i, bus_read16(src + (uint32_t)i * 2));
}

/* ---- VBlank DMA queue ------------------------------------------------
 * $FFFFDA00: word = 16 * entries; entries follow from $FFFFDA10, each
 * { long source, long routine, long VDP command, long byte count }.
 * Up to 31 entries; processed last-in first-out during VBlank. */

void dma_queue_add(uint32_t src, uint32_t routine, uint32_t vdp_cmd, uint32_t bytes)
{
    uint16_t used = ram_u16(RAM_DMA_QUEUE) & 0x1F0;
    used = (uint16_t)(used + 0x10);
    if (used >= 0x200)
        return;   /* queue full: dropped, as in the original */
    ram_w16(RAM_DMA_QUEUE, used);
    uint32_t e = RAM_DMA_QUEUE + used;
    ram_w32(e + 0, src);
    ram_w32(e + 4, routine);
    ram_w32(e + 8, vdp_cmd);
    ram_w32(e + 12, bytes);
}

void dma_queue_add_vram(uint32_t src, uint32_t vdp_cmd, uint16_t bytes)
{
    dma_queue_add(src, ROUTINE_DMA_TO_VRAM, vdp_cmd, bytes);
}

void dma_now_vram(uint32_t src, uint32_t vdp_cmd, uint16_t bytes)
{
    vdp_dma_to_vram(src, vdp_cmd_to_addr(vdp_cmd), (int)(bytes / 2));
}

void dma_queue_process(void)
{
    for (;;) {
        uint16_t used = ram_u16(RAM_DMA_QUEUE) & 0x1F0;
        if (used == 0)
            return;
        used = (uint16_t)(used - 0x10);
        ram_w16(RAM_DMA_QUEUE, used);
        uint32_t e = RAM_DMA_QUEUE + 0x10 + used;
        uint32_t src     = ram_u32(e + 0);
        uint32_t routine = ram_u32(e + 4);
        uint32_t cmd     = ram_u32(e + 8);
        uint32_t bytes   = ram_u32(e + 12);
        if (bytes == 0)
            continue;
        if (routine == ROUTINE_DMA_TO_VRAM)
            vdp_dma_to_vram(src, vdp_cmd_to_addr(cmd), (int)(bytes / 2));
        else if (routine == ROUTINE_DMA_TO_VSRAM)   /* d1's high word: VSRAM address */
            LoadVSRAMData(src, (uint16_t)((cmd >> 16) & 0x7F), (int)bytes);
        else if (routine == ROUTINE_VRAM_FILL)
            ProcessVRAMFill(vdp_cmd_to_addr(cmd), (int)bytes, 0);
        else
            report_unported("DMA queue routine", routine);
    }
}
