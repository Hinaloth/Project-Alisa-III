/*
 * bus.c - see bus.h.
 */
#include "bus.h"
#include "rom.h"
#include "sram.h"

#include <string.h>

uint8_t g_work_ram[WORK_RAM_SIZE];

void bus_reset(void)
{
    memset(g_work_ram, 0, sizeof(g_work_ram));
}

uint8_t bus_read8(uint32_t addr)
{
    addr &= 0xFFFFFF;
    if (addr >= 0xFF0000)
        return g_work_ram[addr & 0xFFFF];
    if (sram_contains(addr))
        return sram_read8(addr);
    if (addr < 0x400000 && g_rom)
        return rom_u8(g_rom, addr);
    return 0;
}

uint16_t bus_read16(uint32_t addr)
{
    return (uint16_t)((bus_read8(addr) << 8) | bus_read8(addr + 1));
}

uint32_t bus_read32(uint32_t addr)
{
    return ((uint32_t)bus_read16(addr) << 16) | bus_read16(addr + 2);
}

void bus_write8(uint32_t addr, uint8_t v)
{
    addr &= 0xFFFFFF;
    if (addr >= 0xFF0000)
        g_work_ram[addr & 0xFFFF] = v;
    else if (sram_contains(addr))
        sram_write8(addr, v);
    /* writes to ROM are ignored, as on the cartridge */
}
