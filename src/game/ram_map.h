/*
 * ram_map.h - named work RAM locations (from disasm/ps3.constants.asm).
 *
 * The port keeps the original RAM layout, so these are the same $FFFFxxxx
 * addresses as in the disassembly. Unnamed locations the disasm still calls
 * ($FFFFD016) are given provisional names here, with the address in the name
 * where their purpose is not yet understood.
 */
#ifndef PS3_RAM_MAP_H
#define PS3_RAM_MAP_H

/* --- big areas ------------------------------------------------------ */
#define RAM_START                 0xFFFF0000u
#define RAM_OBJ_COLLISION_DATA    0xFFFF0000u
#define RAM_MAP_LAYOUT_FG         0xFFFF2000u
#define RAM_MAP_LAYOUT_BG         0xFFFF3200u
#define RAM_CHUNK_TABLE           0xFFFF4400u
#define RAM_NEM_CODE_TABLE        0xFFFFAA80u
#define RAM_TREASURE_CHEST_FLAGS  0xFFFFBCA0u
#define RAM_EVENT_FLAGS           0xFFFFBF00u   /* 256 bytes, see ps3.info.txt */

/* --- objects (64-byte slots unless noted) ---------------------------- */
#define RAM_PRIMARY_OBJ_TABLE     0xFFFFC000u   /* 128-byte slots */
#define RAM_MAP_CONTROLS          0xFFFFC000u
#define RAM_MONEY_OWNED           0xFFFFC040u
#define RAM_CHAR_STATS            0xFFFFC080u
#define RAM_SECONDARY_OBJ_TABLE   0xFFFFC300u   /* 26 slots */
#define RAM_TERTIARY_OBJ_TABLE    0xFFFFC980u   /* 26 slots */
#define SECONDARY_OBJ_COUNT       0x1A

/* object field offsets */
#define OBJ_RENDER_FLAGS   0x00   /* byte; bit 7 = slot in use */
#define OBJ_SUBTYPE        0x01
#define OBJ_ROUTINE        0x02   /* word */
#define OBJ_UPDATE_ADDR    0x04   /* long: ROM address of the code to run */
#define OBJ_X_POS          0x08
#define OBJ_Y_POS          0x0A
#define OBJ_FRAME_COUNTER  0x0C
#define OBJ_FACING_DIR     0x0E
#define OBJ_MAPPINGS       0x10   /* long */
#define OBJ_ART_TILE       0x14
#define OBJ_SPRITE_TYPE    0x18
#define OBJ_SPRITE_X_POS   0x1A
#define OBJ_SPRITE_Y_POS   0x1C
#define OBJ_MAPPING_FRAME  0x22
#define OBJ_SCRIPT_OFFS    0x26
#define OBJ_SIZE           0x40

/* --- system variables ------------------------------------------------ */
#define RAM_JOYPAD_HELD_1         0xFFFFD000u
#define RAM_JOYPAD_PRESSED_1      0xFFFFD001u
#define RAM_JOYPAD_HELD_2         0xFFFFD002u
#define RAM_JOYPAD_PRESSED_2      0xFFFFD003u
#define RAM_GLOBAL_STATUS_FLAGS   0xFFFFD004u
#define RAM_GLOBAL_STATUS_FLAGS_2 0xFFFFD005u
#define RAM_GLOBAL_STATUS_FLAGS_3 0xFFFFD006u
#define RAM_GLOBAL_STATUS_FLAGS_4 0xFFFFD007u
#define RAM_OBJECT_COUNTER        0xFFFFD00Bu
#define RAM_VDP_REG1_VALUES       0xFFFFD00Cu   /* word: last value written to reg 1 */
#define RAM_GAME_SCREEN_INDEX     0xFFFFD012u
#define RAM_GAME_SCREEN_ROUTINE   0xFFFFD014u
#define RAM_SCREEN_TIMER          0xFFFFD016u   /* title/intro frame counter */
#define RAM_SPRITE_NUM            0xFFFFD01Au   /* sprites * 8 */
#define RAM_SPRITE_NUM_SAVED      0xFFFFD01Cu
#define RAM_GENERATION_INDEX      0xFFFFD01Eu
#define RAM_SCENE_ID              0xFFFFD022u
#define RAM_SCENE_ID_SAVED        0xFFFFD024u
#define RAM_PARTY_MEMBERS_NUM     0xFFFFD026u
#define RAM_RNG_SEED              0xFFFFD036u
#define RAM_CHAR_STATS_OFFSETS    0xFFFFD050u
#define RAM_CHAR_STATS_INDEXES    0xFFFFD05Au
#define RAM_SCRIPT_OFFSET         0xFFFFD064u
#define RAM_SCENE_X_POS           0xFFFFD04Au   /* player position on the map, pixels */
#define RAM_SCENE_Y_POS           0xFFFFD04Cu
#define RAM_SCREEN_X_POS          0xFFFFD04Eu   /* byte: top-left screen block */
#define RAM_SCREEN_Y_POS          0xFFFFD04Fu
#define RAM_SOUND_QUEUE_SAVED_2   0xFFFFD120u   /* byte: map music */
#define RAM_MOVE_COUNTER          0xFFFFD242u
#define RAM_SOUND_QUEUE           0xFFFFD11Eu
#define RAM_CAMERA_X_POS          0xFFFFD200u
#define RAM_CAMERA_X_POS_COPY     0xFFFFD202u
#define RAM_CAMERA_Y_POS          0xFFFFD204u
#define RAM_CAMERA_Y_POS_COPY     0xFFFFD206u
#define RAM_SCRIPT_FLAGS          0xFFFFD286u
#define RAM_BATTLE_MSG_TIMER_SAVED 0xFFFFD11Cu   /* byte: message speed setting */
#define RAM_OBJ_GAME_EVENT        0xFFFFD380u
#define RAM_GAME_EVENT_POINTER    0xFFFFD384u
#define RAM_CUTSCENE_JOYPAD_INPUT 0xFFFFD396u
#define RAM_SPRITE_TABLE_BUFFER   0xFFFFD400u
#define RAM_SPRITE_TABLE_INPUT    0xFFFFD800u   /* 32 lists of 16 bytes */
#define RAM_DMA_QUEUE             0xFFFFDA00u   /* word count, then 16-byte entries */
#define RAM_PALETTE_TABLE_BUFFER  0xFFFFDC00u   /* 64 CRAM words */
#define RAM_PALETTE_COMPONENTS    0xFFFFDC80u   /* 64 x (B,G,R) bytes, faded */
#define RAM_PALETTE_TARGET        0xFFFFDD40u   /* 64 x (B,G,R) bytes, fade target */
#define RAM_CHAR_INVENTORY        0xFFFFDE80u
#define RAM_CHAR_TECHS            0xFFFFDF20u
#define RAM_ARTNEM_SEGA           0xFFFFE400u
#define RAM_SYSTEM_STACK          0xFFFFFE00u

/* --- Sega screen scratch (only used by ProcessSegaTiles) -------------- */
#define RAM_SEGA_DRAWN_ART        0xFFFFEC00u   /* logo as drawn so far */
#define RAM_SEGA_WALKERS          0xFFFFF400u   /* 32 x 8 bytes */
#define RAM_SEGA_SAVED_POS        0xFFFFF500u
#define RAM_SEGA_WALKER_COUNT     0xFFFFF508u
#define RAM_SEGA_SHINE_POS        0xFFFFF50Eu   /* 2 words */
#define RAM_SEGA_STEP_FLAGS       0xFFFFF512u

/* --- flag bits ------------------------------------------------------- */
/* global_status_flags */
#define GSF_VBLANK          7
#define GSF_ALLOW_PAUSE     6
#define GSF_PAUSED          4
#define GSF_FADE_OUT        3
#define GSF_CUTSCENE        2
/* global_status_flags_2 */
#define GSF2_UPDATE_SPRITES 7
#define GSF2_UPDATE_CRAM    6
/* global_status_flags_3 */
#define GSF3_VRAM_BUSY      6
#define GSF3_Z80_STOPPED    3
#define GSF3_CLEAR_SPRITES  2
/* global_status_flags_4 */
#define GSF4_NO_PRIMARY_OBJS 6
#define GSF4_SCENE_LOADING   5

/* game_screen_index values */
#define SCREEN_SEGA      0x00
#define SCREEN_TITLE     0x04
#define SCREEN_INTRO     0x08
#define SCREEN_GAMESEL   0x0C
#define SCREEN_MAINGAME  0x10
#define SCREEN_NULL      0x14

#endif
