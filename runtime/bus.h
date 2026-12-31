/*
 * bus.h - the 68000 address space as seen by the ported game code.
 *
 * The port keeps the original 64 KiB work RAM byte-for-byte (big-endian), so
 * every RAM address in the disassembly ($FFFFxxxx) means the same thing here.
 * Fields that held code pointers on the 68000 keep holding the original ROM
 * address of the routine; src/game/routines.c maps those addresses to C
 * functions. This keeps ROM tables that point at code working unchanged.
 */
#ifndef PS3_RUNTIME_BUS_H
#define PS3_RUNTIME_BUS_H

#include <stdint.h>

#define WORK_RAM_SIZE 0x10000

extern uint8_t g_work_ram[WORK_RAM_SIZE];

void bus_reset(void);

/* Generic 24-bit bus reads (ROM at $000000, work RAM at $FF0000). Used by
 * DMA and by code that reads through pointers that may target either. */
uint8_t  bus_read8 (uint32_t addr);
uint16_t bus_read16(uint32_t addr);
uint32_t bus_read32(uint32_t addr);
/* Writes to work RAM or cartridge SRAM ($200000, see sram.h). */
void     bus_write8(uint32_t addr, uint8_t v);

/* Work RAM by address. Any address works; only the low 16 bits are used, so
 * both 0xFFFFD012 (as in the disasm) and 0xD012 are accepted. */
static inline uint8_t ram_u8(uint32_t a) { return g_work_ram[a & 0xFFFF]; }
static inline uint16_t ram_u16(uint32_t a)
{
    a &= 0xFFFF;
    return (uint16_t)((g_work_ram[a] << 8) | g_work_ram[(a + 1) & 0xFFFF]);
}
static inline uint32_t ram_u32(uint32_t a)
{
    return ((uint32_t)ram_u16(a) << 16) | ram_u16(a + 2);
}
static inline void ram_w8(uint32_t a, uint8_t v) { g_work_ram[a & 0xFFFF] = v; }
static inline void ram_w16(uint32_t a, uint16_t v)
{
    a &= 0xFFFF;
    g_work_ram[a] = (uint8_t)(v >> 8);
    g_work_ram[(a + 1) & 0xFFFF] = (uint8_t)v;
}
static inline void ram_w32(uint32_t a, uint32_t v)
{
    ram_w16(a, (uint16_t)(v >> 16));
    ram_w16(a + 2, (uint16_t)v);
}

/* Bit helpers mirroring btst/bset/bclr on a RAM byte. */
static inline int  ram_btst(uint32_t a, int bit) { return (ram_u8(a) >> bit) & 1; }
static inline void ram_bset(uint32_t a, int bit) { ram_w8(a, (uint8_t)(ram_u8(a) | (1u << bit))); }
static inline void ram_bclr(uint32_t a, int bit) { ram_w8(a, (uint8_t)(ram_u8(a) & ~(1u << bit))); }

#endif
