/*
 * vblank.c - VBlank interrupt, VBlank waiting, joypads and the RNG.
 * Disasm: VBlank, WaitVBlankAndGamePause, ReadJoypads, UpdateRNGSeed.
 */
#include "game.h"
#include "coro.h"
#include "input.h"
#include "vdp.h"
#include "tweaks.h"

bool g_interrupts_enabled;

/* Mirrors the VBlank-time sprite table upload (loc_729E): when the game has
 * asked for it, queue the sprite buffer for DMA to the sprite table. */
static void queue_sprite_table(void)
{
    if (!(ram_u8(RAM_GLOBAL_STATUS_FLAGS_3) & (1 << GSF3_CLEAR_SPRITES)))
        return;
    ram_bclr(RAM_GLOBAL_STATUS_FLAGS_3, GSF3_CLEAR_SPRITES);

    uint16_t bytes = ram_u16(RAM_SPRITE_NUM);
    if (bytes == 0) {
        /* no sprites: one blank entry whose link ends the list */
        ram_w32(RAM_SPRITE_TABLE_BUFFER, 0);
        ram_w32(RAM_SPRITE_TABLE_BUFFER + 4, 0);
        bytes = 8;
    }
    ram_w16(RAM_SPRITE_NUM_SAVED, ram_u16(RAM_SPRITE_NUM));
    ram_w16(RAM_SPRITE_NUM, 0);
    dma_queue_add_vram(RAM_SPRITE_TABLE_BUFFER, 0x28000002u /* VRAM $A800 */, bytes);
}

/* loc_6EA0: camera position to the H scroll table and VSRAM. Skipped while
 * the battle screen (primary object bit 1) manages scrolling itself. */
void UploadCameraScroll(void)
{
    if (ram_btst(RAM_PRIMARY_OBJ_TABLE, 1))
        return;
    LoadDataInVRAMWithOffset(RAM_CAMERA_X_POS, 0xAC00, 4);
    LoadVSRAMData(RAM_CAMERA_Y_POS, 0, 4);
}

void game_vblank_interrupt(void)
{
    if (!g_interrupts_enabled || !(vdp_get_reg(1) & 0x20))
        return;

    ram_bset(RAM_GLOBAL_STATUS_FLAGS, GSF_VBLANK);
    /* The original bails out if it interrupted a VRAM transfer or a Z80
     * access; in the port those always complete before a frame ends. */
    if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, GSF3_VRAM_BUSY) ||
        ram_btst(RAM_GLOBAL_STATUS_FLAGS_3, GSF3_Z80_STOPPED))
        return;

    ReadJoypads();
    queue_sprite_table();
    UploadCameraScroll();
    dma_queue_process();

    if (ram_btst(RAM_GLOBAL_STATUS_FLAGS_2, GSF2_UPDATE_CRAM)) {
        ram_bclr(RAM_GLOBAL_STATUS_FLAGS_2, GSF2_UPDATE_CRAM);
        UpdateCRAM();
    }
}

void wait_vblank_raw(void)
{
    while (!ram_btst(RAM_GLOBAL_STATUS_FLAGS, GSF_VBLANK))
        coro_yield();
    ram_bclr(RAM_GLOBAL_STATUS_FLAGS, GSF_VBLANK);
}

void WaitVBlankAndGamePause(void)
{
    for (;;) {
        wait_vblank_raw();
        if (Tweaks_LoadPending())
            GameRestart();   /* the port: a load from the F1 menu starts over */

        uint8_t flags = ram_u8(RAM_GLOBAL_STATUS_FLAGS);
        if (!(flags & (1 << GSF_ALLOW_PAUSE)) ||
            ram_btst(RAM_GLOBAL_STATUS_FLAGS_4, GSF4_SCENE_LOADING))
            break;

        if (ram_u8(RAM_JOYPAD_PRESSED_1) & PAD_START) {
            flags ^= (1 << GSF_PAUSED);
            ResumeOrStopMusic((flags & (1 << GSF_PAUSED)) ? 0x01 /* stop */ : 0x80 /* resume */);
            ram_w8(RAM_GLOBAL_STATUS_FLAGS, flags);
        }
        if (!(flags & (1 << GSF_PAUSED)))
            break;
    }
    UpdateRNGSeed();
}

/* Returns d0 as the original leaves it: new high word, old high word. */
uint32_t UpdateRNGSeed(void)
{
    /* Straight port of the 68000 sequence; see UpdateRNGSeed in the disasm. */
    uint32_t o = ram_u32(RAM_RNG_SEED);
    if ((o & 0xFFFF) == 0)
        o = (o & 0xFFFF0000u) | 0x365A;      /* only the low word is reset */

    unsigned shift = o & 63;                  /* asl.l d1,d1: count mod 64 */
    uint32_t v = shift >= 32 ? 0 : (o << shift);
    v += o;
    v <<= 3;
    v += o;

    uint16_t s  = (uint16_t)((v & 0xFFFF) + (v >> 16));
    uint16_t lo = (uint16_t)((v & 0xFFFF) + (o >> 16));
    ram_w32(RAM_RNG_SEED, ((uint32_t)s << 16) | lo);
    return ((uint32_t)s << 16) | (o >> 16);
}

void InitJoypads(void)
{
    /* Sets both pad ports' TH pin to output; nothing to do for SDL input. */
}

static void read_joypad(int port, uint32_t ram)
{
    uint8_t now = input_pad_state(port);
    uint8_t before = ram_u8(ram);
    ram_w8(ram, now);                               /* held */
    ram_w8(ram + 1, (uint8_t)((before ^ now) & now)); /* newly pressed */
}

void ReadJoypads(void)
{
    read_joypad(0, RAM_JOYPAD_HELD_1);
    read_joypad(1, RAM_JOYPAD_HELD_2);
}
