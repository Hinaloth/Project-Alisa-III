/*
 * window.h - text windows (message boxes, menus) drawn into plane A.
 *
 * Disasm: Win_LoadAttributes, SetupWindow, loc_B8BA, loc_FCE2 (frame),
 * loc_FD3E (open), loc_FDCE (close), loc_FC58 (upload), loc_B7DE/B81C/B868
 * (cursor), and the small loc_A8xx/A9xx wrappers shared by menus and shops.
 *
 * How a window is shown:
 *  1. Its frame is built once into a RAM buffer (loc_FCE2) the size of the
 *     window: corners, edges and blank inside.
 *  2. Text is written into that buffer (SetupWindow). Each character takes
 *     two cells: a blank on top and the glyph below.
 *  3. The open animation copies the buffer into map_layout_fg two columns
 *     per frame, from the middle outwards; every step uploads the window's
 *     rows to VRAM. Closing does the reverse.
 *
 * All the state lives where the game keeps it, in the "window variables"
 * block at $FFFFD280 (a6 in the disasm), shared with whatever menu is
 * running (the game select screen, shops, the main menu...).
 */
#ifndef PS3_GAME_WINDOW_H
#define PS3_GAME_WINDOW_H

#include <stdint.h>

#define WINVARS            0xFFFFD280u
#define WV(off)            (WINVARS + (off))

#define WV_TEXT_FLAGS      WV(0x01)   /* bit 4 inside a name, bit 5 more text, bits 6/7 marks */
#define WV_SAVED_ROUTINE   WV(0x02)   /* routine to resume after a message pause */
#define WV_X               WV(0x08)
#define WV_Y               WV(0x0A)
#define WV_TIMER           WV(0x0C)   /* byte: blink / pause timer, close progress */
#define WV_SELECTION       WV(0x0D)   /* byte: cursor position * 4, or bytes left to close */
#define WV_UPLOAD_WIDTH    WV(0x30)
#define WV_WRAP_WIDTH      WV(0x32)
#define WV_RESTORE_LEFT    WV(0x34)
#define WV_RESTORE_RIGHT   WV(0x36)
#define WV_OPEN_LEFT       WV(0x38)
#define WV_OPEN_RIGHT      WV(0x3A)
#define WV_LAYOUT_OFFSET   WV(0x3C)   /* window position as a byte offset into plane A */
#define WV_TEXT_RESUME     WV(0x3E)   /* long: text after a $EC page break */
#define WV_WIDTH           WV(0x42)   /* bytes (2 per cell) */
#define WV_CHARS_PER_LINE  WV(0x44)
#define WV_HEIGHT          WV(0x46)   /* rows */
#define WV_LINES           WV(0x48)
#define WV_LAYOUT_PTR      WV(0x78)   /* long: map_layout_fg address of the window */
#define WV_ROW_SKIP        WV(0x7C)
#define WV_ROW_STRIDE      WV(0x7E)

#define RAM_GAME_GENERAL_ROUTINE 0xFFFFD284u
#define RAM_CHAR_NAME_SAVED      0xFFFFD480u   /* long pointers to names (USA/EU) */
#define RAM_MISC_NAME_SAVED_1    0xFFFFD484u
#define RAM_MISC_NAME_SAVED_2    0xFFFFD4A0u   /* longs: numbers shown by $E4 */
#define RAM_MISC_NAME_SAVED_3    0xFFFFD4A4u

/* Frame buffers for the system windows (rev 1 addresses). */
#define WINBUF_MESSAGE     0xFFFF9A80u
#define WINBUF_YES_NO      0xFFFF9BB8u
#define WINBUF_FILE_SELECT 0xFFFF9C80u
#define WINBUF_MSG_SPEED   0xFFFF9E60u
#define WINBUF_OPTIONS     0xFFFFA100u

void Win_LoadAttributes(uint32_t attr_table);   /* Win_LoadAttributes */
/* The port: the same from numbers, for windows the game doesn't have. */
void Win_SetAttributes(int x, int y, int width_bytes, int height, int chars_per_line, int lines);
void Win_SetPosition(void);                      /* loc_B8BA */
void Win_BuildFrame(uint32_t buffer);            /* loc_FCE2 */
/* SetupWindow: writes `text` into the frame buffer at `dest` (row 1,
 * column 1 of the buffer) with tile attribute `attr`. */
void Win_SetupText(uint32_t text, uint32_t dest, uint16_t attr);
/* The port: text written here (ASCII, '\n' a new line), not in the ROM. */
void Win_SetupTextString(const char *text, uint32_t dest, uint16_t attr);
/* loc_FD3E: one step of the open animation; advances
 * game_general_routine when the window is fully open. */
void Win_OpenStep(uint32_t frame_buffer);
void Win_Redraw(uint32_t buffer);   /* the port: an open window's buffer, at once */
/* loc_FDCE: one step of the close animation (WV_SELECTION must hold the
 * width); advances game_general_routine when closed. */
void Win_CloseStep(void);
/* loc_FE3C: closing step that brings back the window below from `below`. */
void Win_CloseStepOver(uint32_t below);
/* A number right aligned in `digits` cells, leading zeros blank. */
void Win_DrawNumber(uint32_t at, uint32_t value, int digits, uint16_t attr);
/* loc_FC58: uploads the window's rows from `src` (a map_layout_fg address). */
void Win_UploadRows(uint32_t src);
/* loc_7090 through loc_FC58: reads the same rows back from VRAM into `dst`. */
void Win_ReadRows(uint32_t dst);
void Win_UploadRowsPlaneA(uint32_t src);
void Win_ReadRowsPlaneA(uint32_t dst);

/* Cursor: highlights a text row (row = line * 2 + 1) by switching its
 * glyphs to palette 1 (loc_B7DE on, loc_B81C off, loc_B868 toggle). */
void Win_CursorOn(int row);
void Win_CursorOff(int row);
void Win_CursorToggle(int row);

/* Shared steps used by menus (disasm names in brackets). */
void Win_PrepareMessage(void);      /* [loc_A804] message box attributes, routine += 4 */
void Win_OpenMessage(void);         /* [loc_A816] */
void Win_PrepareYesNo(void);        /* [loc_A822] */
void Win_OpenYesNo(void);           /* [loc_A834] */
void Win_ShowYesNoText(void);       /* [loc_AC0E] */
void Win_PrepareCloseYesNo(void);   /* [loc_ABE6] */
void Win_PrepareCloseMessage(void); /* [loc_A954] */
void Win_CloseStepRoutine(void);    /* [loc_A966] */
/* Message text in the message box: Win_PrepareMessage + SetupWindow. */
void Win_ShowMessage(uint32_t text);

#endif
