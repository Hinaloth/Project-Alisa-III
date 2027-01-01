/*
 * rando_logic.h - which chests can be reached in which generation, and with
 * which keys. Worked out from the game's maps, exits, boats, shuttles and
 * guards, one generation at a time in its late state, for every combination
 * of the eight keys. Left out: what can be missed (Landen's dungeon for
 * Rhys), LaShute (behind Rulakir) and event gifts outside their generation.
 */
#ifndef PS3_GAME_RANDO_LOGIC_H
#define PS3_GAME_RANDO_LOGIC_H

#include <stdint.h>

enum {
    K_S = 0x01,   /* Sapphire: the Landen - Aquatica cave */
    K_T = 0x02,   /* Twins Ruby: Landen - Aridia */
    K_D = 0x04,   /* Dragon Tear: Aridia - Draconia */
    K_M = 0x08,   /* Mystery Star: Aridia - Frigidia */
    K_P = 0x10,   /* Laya's Pendant: the palaces */
    K_A = 0x20,   /* Aqua Parts */
    K_U = 0x40,   /* Sub Parts */
    K_E = 0x80,   /* Aero Parts */
    K_W = 0x100,  /* Wren, once people are shuffled: without him his parts do nothing */
};

/* Each rule: how many alternatives (0: never), then the keys of each. */
static const uint8_t k_rules[][7] = {
    { 0 },
    { 1, 0 },
    { 1, K_S },
    { 3, K_S, K_T, K_P },
    { 6, K_P|K_A, K_P|K_E, K_S|K_D|K_A, K_T|K_D|K_A, K_S|K_D|K_E, K_T|K_D|K_E },
    { 3, K_P, K_S|K_M, K_T|K_M },
    { 3, K_P|K_E, K_S|K_M|K_E, K_T|K_M|K_E },
    { 2, K_P, K_E },
    { 3, K_S|K_A, K_T|K_A, K_P|K_A },
    { 3, K_S|K_D, K_T|K_D, K_D|K_P },
    { 3, K_S|K_M, K_T|K_M, K_M|K_P },
    { 2, K_T, K_P },
    { 2, K_D, K_P },
    { 2, K_M, K_P },
    { 2, K_M|K_E, K_P|K_E },
    { 2, K_P, K_T|K_E },
    { 1, K_A },
    { 1, K_D },
    { 1, K_M },
    { 1, K_T },
    { 1, K_P },
    { 4, K_P|K_A, K_P|K_E, K_T|K_D|K_A, K_T|K_D|K_E },
    { 2, K_P, K_T|K_M },
    { 2, K_P|K_E, K_T|K_M|K_E },
    { 1, K_P|K_A },
    { 2, K_T|K_D, K_D|K_P },
    { 2, K_T|K_M, K_M|K_P },
    { 4, K_D|K_A, K_P|K_A, K_D|K_E, K_P|K_E },
    { 3, K_P, K_S|K_E, K_T|K_E },
    { 3, K_P, K_S|K_D, K_T|K_D },
    { 2, K_S|K_P, K_S|K_E },
    { 3, K_P, K_S|K_D|K_E, K_T|K_D|K_E },
    { 4, K_P|K_A, K_P|K_E, K_S|K_D|K_E, K_T|K_D|K_E },
    { 3, K_P, K_S|K_M|K_E, K_T|K_M|K_E },
    { 3, K_P|K_A, K_S|K_A|K_E, K_T|K_A|K_E },
    { 3, K_D|K_P, K_S|K_D|K_E, K_T|K_D|K_E },
    { 3, K_M|K_P, K_S|K_M|K_E, K_T|K_M|K_E },
    { 2, K_T|K_P, K_T|K_E },
    { 6, K_S|K_M|K_A, K_T|K_M|K_A, K_P|K_A, K_S|K_M|K_E, K_T|K_M|K_E, K_P|K_E },
    { 4, K_M|K_A, K_P|K_A, K_M|K_E, K_P|K_E },
    { 4, K_T|K_M|K_A, K_P|K_A, K_T|K_M|K_E, K_P|K_E },
    { 2, K_T|K_D, K_P },
    { 4, K_P|K_A, K_S|K_M|K_E, K_T|K_M|K_E, K_P|K_E },
};

/* The rule for each chest, by generation. */
static const uint8_t k_chest_rule[7][0x5C] = {
    { 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3,
      3, 3, 3, 3, 3, 3, 3, 3, 0, 0, 0, 4, 0, 0, 0, 0, 0, 0, 0, 5, 5, 5, 6,
      6, 6, 6, 6, 6, 7, 7, 7, 7, 7, 7, 7, 7, 8, 8, 8, 8, 7, 0, 0, 0, 0, 0,
      0, 0, 0, 9, 9, 9, 10, 10, 10, 10, 7, 7, 7, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, },
    { 11, 11, 0, 0, 11, 11, 11, 11, 11, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1,
      1, 1, 1, 1, 1, 1, 1, 1, 12, 12, 12, 12, 0, 0, 0, 0, 0, 0, 0, 13, 13, 13, 14,
      14, 14, 14, 14, 14, 15, 15, 15, 15, 15, 15, 15, 15, 16, 16, 16, 16, 15, 15, 15, 15, 15, 15,
      15, 12, 12, 17, 17, 17, 18, 18, 18, 18, 15, 15, 15, 19, 19, 19, 0, 1, 0, 0, 0, 0, 11, },
    { 1, 1, 0, 0, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 11, 11, 11, 11, 11,
      11, 11, 20, 20, 20, 0, 0, 0, 0, 0, 0, 21, 0, 0, 0, 0, 0, 0, 0, 22, 22, 22, 23,
      23, 23, 23, 23, 23, 1, 1, 1, 1, 1, 1, 1, 1, 24, 24, 24, 24, 7, 7, 7, 7, 7, 7,
      7, 0, 0, 25, 25, 25, 26, 26, 26, 26, 1, 1, 1, 19, 19, 19, 0, 0, 0, 0, 0, 0, 1, },
    { 3, 3, 0, 0, 3, 3, 3, 3, 3, 0, 0, 0, 0, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1,
      1, 1, 1, 1, 1, 0, 0, 0, 12, 12, 12, 27, 0, 0, 0, 0, 0, 0, 0, 13, 13, 13, 14,
      14, 14, 14, 14, 14, 3, 3, 3, 3, 3, 3, 3, 3, 16, 16, 16, 16, 28, 28, 28, 28, 28, 28,
      28, 0, 0, 17, 17, 17, 18, 18, 18, 18, 3, 3, 3, 19, 19, 19, 0, 0, 0, 0, 0, 16, 3, },
    { 1, 1, 0, 0, 1, 1, 1, 1, 1, 0, 0, 0, 0, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3,
      3, 3, 3, 3, 3, 0, 0, 0, 29, 29, 29, 4, 0, 0, 0, 0, 0, 0, 0, 5, 5, 5, 6,
      6, 6, 6, 6, 6, 1, 1, 1, 1, 1, 1, 1, 1, 8, 8, 8, 8, 7, 7, 7, 7, 7, 7,
      7, 0, 0, 9, 9, 9, 10, 10, 10, 10, 1, 1, 1, 19, 19, 19, 0, 0, 0, 0, 0, 8, 1, },
    { 1, 1, 0, 0, 1, 1, 1, 1, 1, 0, 0, 0, 0, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3,
      3, 3, 3, 3, 3, 0, 0, 0, 29, 29, 29, 4, 0, 0, 0, 0, 0, 0, 0, 5, 5, 5, 6,
      6, 6, 6, 6, 6, 1, 1, 1, 1, 1, 1, 1, 1, 8, 8, 8, 8, 7, 7, 7, 7, 7, 7,
      7, 0, 0, 9, 9, 9, 10, 10, 10, 10, 1, 1, 1, 19, 19, 19, 0, 0, 0, 0, 0, 8, 1, },
    { 7, 7, 0, 0, 7, 7, 7, 7, 7, 0, 0, 0, 0, 30, 30, 28, 28, 28, 28, 28, 28, 28, 28,
      28, 28, 28, 28, 28, 0, 0, 0, 31, 31, 31, 32, 0, 0, 0, 0, 0, 0, 0, 33, 33, 33, 6,
      6, 6, 6, 6, 6, 7, 7, 7, 7, 7, 7, 7, 7, 34, 34, 34, 34, 1, 1, 1, 1, 1, 1,
      1, 0, 0, 35, 35, 35, 36, 36, 36, 36, 7, 7, 7, 37, 37, 37, 0, 0, 0, 0, 0, 34, 7, },
};

/* The weapon and armour shops that have something to find, by their number in
 * the game, and the rule for each, by generation. Shusoran and Cille are
 * empty after the second, and close during Ayn's story. */
#define SHOP_CHECKS 30
static const uint8_t k_shop_id[SHOP_CHECKS] = {
    0x00, 0x01, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A,
    0x0B, 0x0C, 0x0D, 0x0E, 0x10, 0x11, 0x12, 0x13, 0x15, 0x16,
    0x18, 0x19, 0x1D, 0x1E, 0x20, 0x21, 0x23, 0x24, 0x25, 0x26,
};
static const uint8_t k_shop_rule[7][SHOP_CHECKS] = {
    { 1, 1, 1, 1, 1, 1, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 5, 5, 7, 7, 7, 7, 38, 38, 29, 29, 29, 29, },
    { 11, 11, 11, 11, 11, 11, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 12, 12, 13, 13, 15, 15, 15, 15, 39, 39, 12, 12, 12, 12, },
    { 1, 1, 1, 1, 1, 1, 20, 20, 11, 11, 20, 20, 20, 20, 0, 0, 21, 21, 22, 22, 1, 1, 7, 7, 40, 40, 41, 41, 41, 41, },
    { 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 27, 27, 13, 13, 3, 3, 28, 28, 39, 39, 12, 12, 12, 12, },
    { 1, 1, 1, 1, 1, 1, 3, 3, 3, 3, 3, 3, 0, 0, 0, 0, 4, 4, 5, 5, 1, 1, 7, 7, 38, 38, 29, 29, 29, 29, },
    { 1, 1, 1, 1, 1, 1, 3, 3, 3, 3, 3, 3, 0, 0, 0, 0, 4, 4, 5, 5, 1, 1, 7, 7, 38, 38, 29, 29, 29, 29, },
    { 7, 7, 7, 7, 7, 7, 28, 28, 28, 28, 28, 28, 0, 0, 0, 0, 32, 32, 33, 33, 7, 7, 1, 1, 42, 42, 31, 31, 31, 31, },
};

#endif
