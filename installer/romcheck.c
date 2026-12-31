/*
 * romcheck.c - checks the player's ROM and writes it as a plain image.
 *   romcheck INPUT OUTPUT
 * Undoes .smd interleaving. Only the USA/Europe release is accepted.
 * Exit code: 0 good, 3 not the right ROM, 1 can't read or write.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define ROM_SIZE 786432u
#define ROM_CRC  0xC6B42B0Fu

static uint8_t raw[ROM_SIZE + 513], rom[ROM_SIZE];

static uint32_t crc32_of(const uint8_t *p, size_t n)
{
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) {
        crc ^= p[i];
        for (int b = 0; b < 8; b++)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

int main(int argc, char **argv)
{
    if (argc != 3)
        return 1;
    FILE *f = fopen(argv[1], "rb");
    if (!f)
        return 1;
    size_t n = fread(raw, 1, sizeof raw, f);
    fclose(f);

    if (n == ROM_SIZE) {
        memcpy(rom, raw, ROM_SIZE);
    } else if (n == ROM_SIZE + 512) {
        for (size_t block = 0; block < ROM_SIZE; block += 16384)
            for (size_t i = 0; i < 8192; i++) {
                rom[block + i * 2 + 1] = raw[512 + block + i];
                rom[block + i * 2]     = raw[512 + block + 8192 + i];
            }
    } else {
        return 3;
    }
    if (crc32_of(rom, ROM_SIZE) != ROM_CRC)
        return 3;

    f = fopen(argv[2], "wb");
    if (!f)
        return 1;
    n = fwrite(rom, 1, ROM_SIZE, f);
    return fclose(f) == 0 && n == ROM_SIZE ? 0 : 1;
}
