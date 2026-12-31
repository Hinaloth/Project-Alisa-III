/*
 * text.c - fixed text drawn straight onto plane A (disasm: loc_F7F0).
 *
 * Strings are font tile numbers (ASCII in the export releases), with:
 *   $F8 = new line (two cells down, back to the first column)
 *   $FC = end
 *   $F4 / $F0 = Japanese voicing marks drawn above the next character
 * Every character also writes tile $1F (blank) in the cell above it, which
 * is where the voicing marks go.
 */
#include "game.h"
#include "vdp.h"

static void put_cell(int x, int y, uint16_t word)
{
    vdp_vram_write16((uint16_t)(0xC000 + y * 0x80 + x * 2), word);
}

uint32_t DrawText(uint32_t str, int x, int y, uint16_t attr)
{
    const int first_x = x;
    attr &= 0xE000;

    for (;;) {
        uint8_t c = bus_read8(str);
        switch (c) {
        case 0xFC:
            return str + 1;
        case 0xF8:
            x = first_x;
            y += 2;
            str++;
            continue;
        case 0xF4:
        case 0xF0:
            /* Only the Japanese release uses voicing marks. */
            report_unported("text voicing mark", str);
            str += 1;
            continue;
        default:
            put_cell(x, y - 1, (uint16_t)(attr | 0x1F));
            put_cell(x, y, (uint16_t)(attr | c));
            str++;
            x++;
            break;
        }
    }
}
