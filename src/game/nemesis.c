/*
 * nemesis.c - Nemesis decompression (disasm: NemDecom, Nem_*).
 *
 * Format: a word with the pattern count (bit 15 set = XOR mode), a code
 * table, then a bitstream of codes. Each code yields a palette index and a
 * repeat count; pixels are packed 8 per long-word row. In XOR mode every row
 * is XORed with the previous one. A 6-bit escape (111111) is followed by an
 * inline 7-bit value: 3-bit repeat count, 4-bit palette index.
 *
 * Code table entries are 16 bits, indexed by an 8-bit code prefix:
 *   high byte = code length in bits, low byte = repeat count (bits 6-4) and
 *   palette index (bits 3-0), like the original's table at nem_code_table.
 *
 * The game also has a second, more compact variant used by the scene loader
 * (loc_D864 to RAM, loc_D878 to VRAM): see scene_nemesis_decode() below.
 */
#include "game.h"

typedef struct BitReader {
    uint32_t src;    /* next byte on the bus */
    uint32_t buf;    /* bits waiting, left-aligned in the low `count` bits */
    int      count;
} BitReader;

static void refill(BitReader *br)
{
    while (br->count <= 24) {
        br->buf = (br->buf << 8) | bus_read8(br->src++);
        br->count += 8;
    }
}

static unsigned peek(BitReader *br, int n)
{
    refill(br);
    return (br->buf >> (br->count - n)) & ((1u << n) - 1);
}

static void skip(BitReader *br, int n)
{
    br->count -= n;
}

uint32_t nemesis_decode(uint32_t src, uint8_t *out, uint32_t capacity)
{
    uint16_t header = bus_read16(src);
    src += 2;
    bool xor_mode = (header & 0x8000) != 0;
    uint32_t rows = (uint32_t)(header & 0x7FFF) * 8;   /* 8 rows per pattern */

    uint16_t table[256] = { 0 };

    /* Code table: [palette index byte (bit 7 set)] then entries
     * {repeat/length byte, code byte} until the next index byte or $FF. */
    uint8_t b = bus_read8(src++);
    while (b != 0xFF) {
        uint8_t pal = b & 0x0F;
        for (;;) {
            b = bus_read8(src++);
            if (b & 0x80)
                break;
            uint8_t repeat = b & 0x70;
            int len = b & 0x0F;
            uint8_t code = bus_read8(src++);
            uint16_t entry = (uint16_t)((len << 8) | repeat | pal);
            if (len == 0 || len > 8)
                continue;   /* not produced by valid data */
            int shift = 8 - len;
            int first = code << shift;
            for (int i = 0; i < (1 << shift); i++)
                table[(first + i) & 0xFF] = entry;
        }
    }

    BitReader br = { src, 0, 0 };
    uint32_t written = 0, row = 0, prev = 0;
    int pixels = 0;

    while (written < rows) {
        unsigned prefix = peek(&br, 8);
        unsigned pal, count;
        if (prefix >= 0xFC) {              /* inline: 6-bit escape + 7 bits */
            skip(&br, 6);
            unsigned v = peek(&br, 7);
            skip(&br, 7);
            pal = v & 0x0F;
            count = (v >> 4) & 7;
        } else {
            uint16_t e = table[prefix];
            skip(&br, e >> 8);
            pal = e & 0x0F;
            count = (e >> 4) & 7;
        }
        for (unsigned n = 0; n <= count && written < rows; n++) {
            row = (row << 4) | pal;
            if (++pixels == 8) {
                uint32_t v = xor_mode ? (prev ^= row) : row;
                if (written * 4 + 4 <= capacity) {
                    out[written * 4 + 0] = (uint8_t)(v >> 24);
                    out[written * 4 + 1] = (uint8_t)(v >> 16);
                    out[written * 4 + 2] = (uint8_t)(v >> 8);
                    out[written * 4 + 3] = (uint8_t)v;
                }
                written++;
                row = 0;
                pixels = 0;
            }
        }
    }
    return written * 4;
}

uint32_t NemDecom(uint32_t src, uint32_t dest)
{
    static uint8_t buffer[WORK_RAM_SIZE];
    uint32_t bytes = nemesis_decode(src, buffer, sizeof(buffer));
    for (uint32_t i = 0; i < bytes && i < sizeof(buffer); i++)
        ram_w8(dest + i, buffer[i]);
    return bytes;
}

/* Scene-loader variant (disasm: loc_D864 / loc_D878 / loc_D894...).
 *
 * Same header and row output as above, but:
 *  - the code table does not store codes: it is a list of groups
 *      { length byte (low nibble, bit 7 set except for the first group),
 *        value bytes ... }
 *    whose values take consecutive slots of the 8-bit prefix table, each
 *    filling 2^(8 - length) slots, in order;
 *  - a value byte is (repeat count << 4) | palette index, repeat up to 15;
 *  - the escape is 4 bits (prefix >= $F0) followed by an inline 7-bit value.
 */
uint32_t scene_nemesis_decode(uint32_t src, uint8_t *out, uint32_t capacity)
{
    uint16_t header = bus_read16(src);
    src += 2;
    bool xor_mode = (header & 0x8000) != 0;
    uint32_t rows = (uint32_t)(header & 0x7FFF) * 8;

    uint16_t table[256] = { 0 };
    unsigned slot = 0;
    uint8_t b = bus_read8(src++);
    while (b != 0xFF) {
        unsigned len = b & 0x0F;
        unsigned span = len <= 8 ? (1u << (8 - len)) : 1;
        for (;;) {
            b = bus_read8(src++);
            if (b & 0x80)
                break;
            for (unsigned i = 0; i < span; i++, slot++)
                table[slot & 0xFF] = (uint16_t)((len << 8) | b);
        }
    }

    BitReader br = { src, 0, 0 };
    uint32_t written = 0, row = 0, prev = 0;
    int pixels = 0;

    while (written < rows) {
        unsigned prefix = peek(&br, 8);
        unsigned value;
        if (prefix >= 0xF0) {
            skip(&br, 4);
            value = peek(&br, 7);
            skip(&br, 7);
        } else {
            skip(&br, table[prefix] >> 8);
            value = table[prefix] & 0xFF;
        }
        unsigned pal = value & 0x0F, count = (value >> 4) & 0x0F;
        for (unsigned n = 0; n <= count && written < rows; n++) {
            row = (row << 4) | pal;
            if (++pixels == 8) {
                uint32_t v = xor_mode ? (prev ^= row) : row;
                if (written * 4 + 4 <= capacity) {
                    out[written * 4 + 0] = (uint8_t)(v >> 24);
                    out[written * 4 + 1] = (uint8_t)(v >> 16);
                    out[written * 4 + 2] = (uint8_t)(v >> 8);
                    out[written * 4 + 3] = (uint8_t)v;
                }
                written++;
                row = 0;
                pixels = 0;
            }
        }
    }
    return written * 4;
}
