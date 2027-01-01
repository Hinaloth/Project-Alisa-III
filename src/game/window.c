/*
 * window.c - text windows. See window.h for the overall scheme.
 */
#include "window.h"
#include "game.h"
#include "rando.h"
#include "vdp.h"
#include "rom_addresses.h"

#define ROW_BYTES 0x80   /* one plane row in map_layout_fg */

static uint16_t wv16(uint32_t a)               { return ram_u16(a); }
static void     wv16_set(uint32_t a, uint16_t v) { ram_w16(a, v); }

static void advance_routine(void)
{
    ram_w16(RAM_GAME_GENERAL_ROUTINE, (uint16_t)(ram_u16(RAM_GAME_GENERAL_ROUTINE) + 4));
}

/* ---- layout ------------------------------------------------------------ */

/* Table: { x, y, width in bytes, height in rows, chars per line, lines }. */
static void set_attributes(uint16_t x, uint16_t y, uint16_t width, uint16_t height, uint16_t chars, uint16_t lines);

void Win_LoadAttributes(uint32_t t)
{
    set_attributes(bus_read16(t + 0), bus_read16(t + 2), bus_read16(t + 4), bus_read16(t + 6),
                   bus_read16(t + 8), bus_read16(t + 10));
}

void Win_SetAttributes(int x, int y, int width_bytes, int height, int chars_per_line, int lines)
{
    set_attributes((uint16_t)x, (uint16_t)y, (uint16_t)width_bytes, (uint16_t)height,
                   (uint16_t)chars_per_line, (uint16_t)lines);
}

static void set_attributes(uint16_t x, uint16_t y, uint16_t width, uint16_t height, uint16_t chars, uint16_t lines)
{
    wv16_set(WV_X, x);
    wv16_set(WV_Y, y);
    wv16_set(WV_WIDTH, width);
    wv16_set(WV_UPLOAD_WIDTH, width);
    wv16_set(WV_ROW_STRIDE, ROW_BYTES);
    wv16_set(WV_ROW_SKIP, (uint16_t)(ROW_BYTES - width));
    wv16_set(WV_OPEN_RIGHT, (uint16_t)(width >> 1));
    wv16_set(WV_OPEN_LEFT, (uint16_t)((width >> 1) - 2));
    wv16_set(WV_HEIGHT, height);
    wv16_set(WV_CHARS_PER_LINE, chars);
    wv16_set(WV_LINES, lines);
    wv16_set(WV_WRAP_WIDTH, 0);
    wv16_set(WV_RESTORE_LEFT, 0);
    wv16_set(WV_RESTORE_RIGHT, 0);
}

void Win_SetPosition(void)
{
    uint16_t off = (uint16_t)(wv16(WV_Y) * ROW_BYTES + wv16(WV_X) * 2);
    wv16_set(WV_LAYOUT_OFFSET, off);
    ram_w32(WV_LAYOUT_PTR, RAM_MAP_LAYOUT_FG + off);
}

/* The frame tiles of the export releases: $99 corner, $9A horizontal edge,
 * $98 vertical edge, $1F blank; bit 11 flips horizontally, bit 12 vertically. */
void Win_BuildFrame(uint32_t a)
{
    int inner_longs = wv16(WV_WIDTH) / 4 - 1;   /* pairs of cells between the edges */
    int inner_rows  = wv16(WV_HEIGHT) - 2;

    #define PUT16(v) do { ram_w16(a, (uint16_t)(v)); a += 2; } while (0)
    PUT16(0x9099);
    for (int i = 0; i < inner_longs; i++) { PUT16(0x909A); PUT16(0x909A); }
    PUT16(0x9899);
    for (int r = 0; r < inner_rows; r++) {
        PUT16(0x8098);
        for (int i = 0; i < inner_longs; i++) { PUT16(0x801F); PUT16(0x801F); }
        PUT16(0x8898);
    }
    PUT16(0x8099);
    for (int i = 0; i < inner_longs; i++) { PUT16(0x809A); PUT16(0x809A); }
    PUT16(0x8899);
    #undef PUT16
}

/* ---- text (SetupWindow) ------------------------------------------------- */

/* WindowBlankLineTiles: the tile above a character. Index 0 is a plain
 * blank; the others hold Japanese voicing marks. */
static const uint16_t k_blank_above[] = { 0x001F, 0x0819, 0x001A, 0x0019, 0x001C, 0x001B };

typedef struct TextCursor {
    uint32_t src;      /* a0: next text byte */
    uint32_t line;     /* a1: start of the current line in the buffer */
    uint32_t out;      /* a2: next cell */
    int      stride;   /* d2: buffer row size in bytes */
    int      left;     /* d4: cells left on this line */
    int      mark;     /* d3: index into k_blank_above (in bytes, as the original) */
    uint16_t attr;     /* d0 */
} TextCursor;

static void put_char(TextCursor *c, uint16_t glyph, uint16_t above)
{
    ram_w16(c->out + (uint32_t)c->stride, glyph);
    ram_w16(c->out, above);
    c->out += 2;
    c->left--;
}

/* Fills the rest of the line with blanks (both rows). */
static void pad_line(TextCursor *c)
{
    uint16_t blank = (uint16_t)(0x1F | c->attr);
    if (c->left <= 0)
        return;
    put_char(c, blank, (uint16_t)(k_blank_above[c->mark / 2] | c->attr));
    while (c->left > 0)
        put_char(c, blank, blank);
}

static void new_line(TextCursor *c)
{
    c->line += (uint32_t)c->stride * 2;
    c->out = c->line;
    c->left = (int16_t)wv16(WV_CHARS_PER_LINE);
}

/* Returns when the string (or a nested name) ends. */
static void run_text(TextCursor *c)
{
    c->mark = 0;
    for (;;) {
        uint8_t ch = bus_read8(c->src++);

        if (ram_btst(WV_TEXT_FLAGS, 7)) { ram_bclr(WV_TEXT_FLAGS, 7); c->mark += 2; }
        else if (ram_btst(WV_TEXT_FLAGS, 6)) { ram_bclr(WV_TEXT_FLAGS, 6); c->mark += 4; }

        switch (ch) {
        case 0xFC:   /* end of text (or of a name) */
            if (ram_btst(WV_TEXT_FLAGS, 4)) {
                ram_bclr(WV_TEXT_FLAGS, 4);
                return;
            }
            pad_line(c);
            return;

        case 0xF8:   /* new line */
            if (ram_btst(WV_TEXT_FLAGS, 4))
                return;
            pad_line(c);
            new_line(c);
            c->mark = 0;
            continue;

        case 0xF4:   /* voicing marks (Japanese text only) */
        case 0xF0: {
            ram_bset(WV_TEXT_FLAGS, ch == 0xF4 ? 7 : 6);
            c->mark += ch == 0xF4 ? 6 : 12;
            uint8_t glyph = bus_read8(c->src++);
            put_char(c, (uint16_t)(glyph | c->attr),
                     (uint16_t)(k_blank_above[c->mark / 2] | c->attr));
            c->mark = 0;
            continue;
        }

        case 0xEC:   /* page break: the rest is shown after a key press */
            if (ram_btst(WV_TEXT_FLAGS, 4))
                return;
            ram_bset(WV_TEXT_FLAGS, 5);
            ram_w32(WV_TEXT_RESUME, c->src);
            pad_line(c);
            return;

        case 0xE8: { /* insert a name: pointer at char_name_saved + n */
            uint8_t n = bus_read8(c->src++);
            uint32_t saved = c->src;
            c->src = ram_u32(RAM_CHAR_NAME_SAVED + n);
            ram_bset(WV_TEXT_FLAGS, 4);
            uint16_t colour = Rando_TextColour(c->src);   /* the port's Randomizer */
            c->attr |= colour;
            run_text(c);
            c->attr = (uint16_t)(c->attr & ~colour);
            c->src = saved;
            continue;
        }

        case 0xE4: { /* insert a number: long at misc_name_saved_2 + n */
            uint8_t n = bus_read8(c->src++);
            uint32_t value = ram_u32(RAM_MISC_NAME_SAVED_2 + n) % 100000000u;
            char digits[12];
            int count = 0;
            do {
                digits[count++] = (char)(value % 10);
                value /= 10;
            } while (value);
            uint16_t above = (uint16_t)(k_blank_above[c->mark / 2] | c->attr);
            while (count--)   /* the font has the digits at tiles 1-10 */
                put_char(c, (uint16_t)((digits[count] + 1) | c->attr), above);
            c->mark = 0;
            continue;
        }

        default:
            if (ch >= 0xE0) {   /* unused control codes */
                report_unported("window text control code", ch);
                continue;
            }
            put_char(c, (uint16_t)(ch | c->attr),
                     (uint16_t)(k_blank_above[c->mark / 2] | c->attr));
            c->mark = 0;
            continue;
        }
    }
}

void Win_SetupText(uint32_t text, uint32_t dest, uint16_t attr)
{
    TextCursor c = {
        .src = text, .line = dest, .out = dest,
        .stride = wv16(WV_WIDTH),
        .left = (int16_t)wv16(WV_CHARS_PER_LINE),
        .mark = 0, .attr = (uint16_t)(attr | Rando_TextColour(text)),
    };
    run_text(&c);
}

/* The text is read through the bus, so it is put in RAM for the moment it
 * takes: over the Nemesis code table, which only decompression uses, and
 * put back after. */
#define TEXT_SCRATCH      RAM_NEM_CODE_TABLE
#define TEXT_SCRATCH_SIZE 0x200

void Win_SetupTextString(const char *text, uint32_t dest, uint16_t attr)
{
    uint8_t saved[TEXT_SCRATCH_SIZE];
    for (uint32_t i = 0; i < TEXT_SCRATCH_SIZE; i++)
        saved[i] = ram_u8(TEXT_SCRATCH + i);
    uint32_t n = 0;
    for (; *text && n < TEXT_SCRATCH_SIZE - 1; text++)
        ram_w8(TEXT_SCRATCH + n++, *text == '\n' ? 0xF8 : (uint8_t)*text);
    ram_w8(TEXT_SCRATCH + n, 0xFC);
    Win_SetupText(TEXT_SCRATCH, dest, attr);
    for (uint32_t i = 0; i < TEXT_SCRATCH_SIZE; i++)
        ram_w8(TEXT_SCRATCH + i, saved[i]);
}

/* ---- open / close / upload --------------------------------------------- */

/* Reads a window-sized area of plane A back from VRAM (loc_7090), so it
 * can be put back when the window closes. */
static void read_from_vram(uint32_t dst, uint16_t vram_addr, int bytes)
{
    for (int i = 0; i < bytes; i += 2)
        ram_w16(dst + (uint32_t)i, vdp_vram_read16((uint16_t)(vram_addr + i)));
}

static void write_to_vram(uint32_t src, uint16_t vram_addr, int bytes)
{
    LoadDataInVRAMWithOffset(src, vram_addr, bytes);
}

/* loc_FC58 / loc_FC4E: moves the window's rows between `buf` and plane A
 * (or the window plane while in battle). */
static void transfer_rows(uint32_t buf, void (*move)(uint32_t, uint16_t, int), bool plane_a)
{
    uint16_t base = 0xC000;
    uint16_t offset = wv16(WV_LAYOUT_OFFSET);
    if (!plane_a && ram_btst(RAM_PRIMARY_OBJ_TABLE, 1)) {   /* loc_FC4E: window plane */
        offset = 0x986;
        base = 0xB000;
    }
    int rows = wv16(WV_HEIGHT);
    uint16_t width = wv16(WV_UPLOAD_WIDTH);
    uint16_t wrap = wv16(WV_WRAP_WIDTH);
    for (int r = 0; r < rows; r++) {
        move(buf, (uint16_t)((offset & 0x1FFF) + base), width);
        buf += width;
        if (wrap) {   /* part of the window that wrapped to the row's start */
            uint16_t o = (uint16_t)(((offset + width - ROW_BYTES) & 0x1FFF) + base);
            move(buf, o, wrap);
            buf += wrap;
        }
        buf += wv16(WV_ROW_SKIP);
        offset = (uint16_t)(offset + ROW_BYTES);
    }
}

void Win_UploadRows(uint32_t src) { transfer_rows(src, write_to_vram, false); }
void Win_ReadRows(uint32_t dst)   { transfer_rows(dst, read_from_vram, false); }

/* loc_FC58 alone: the script text box is always in plane A, even over the
 * Dark Force's battle. */
void Win_UploadRowsPlaneA(uint32_t src) { transfer_rows(src, write_to_vram, true); }
void Win_ReadRowsPlaneA(uint32_t dst)   { transfer_rows(dst, read_from_vram, true); }

/* loc_FDB4: copies one column of the buffer into the layout. */
static void copy_column(uint32_t from, uint32_t to)
{
    int rows = wv16(WV_HEIGHT);
    for (int r = 0; r < rows; r++) {
        ram_w16(to, ram_u16(from));
        from += wv16(WV_WIDTH);
        to += wv16(WV_ROW_STRIDE);
    }
}

/* The port: puts an open window's buffer back on plane A at once, after
 * its contents changed (a scrolled list). */
void Win_Redraw(uint32_t buffer)
{
    uint32_t layout = ram_u32(WV_LAYOUT_PTR);
    for (uint16_t col = 0; col < wv16(WV_WIDTH); col = (uint16_t)(col + 2))
        copy_column(buffer + col, layout + col);
    Win_UploadRows(layout);
}

void Win_OpenStep(uint32_t buffer)
{
    uint32_t layout = ram_u32(WV_LAYOUT_PTR);

    /* Put back the real contents of the columns where the edges were. */
    uint16_t l = wv16(WV_RESTORE_LEFT);
    if (l) {
        copy_column(buffer + l, layout + l);
        uint16_t r = wv16(WV_RESTORE_RIGHT);
        copy_column(buffer + r, layout + r);
    }

    /* Draw the left and right edges one column further out. */
    uint16_t left = wv16(WV_OPEN_LEFT), right = wv16(WV_OPEN_RIGHT);
    copy_column(buffer, layout + left);
    copy_column(buffer + wv16(WV_WIDTH) - 2, layout + right);
    wv16_set(WV_RESTORE_LEFT, left);
    if (left == 0)
        advance_routine();
    wv16_set(WV_RESTORE_RIGHT, right);
    wv16_set(WV_OPEN_LEFT, (uint16_t)(left - 2));
    wv16_set(WV_OPEN_RIGHT, (uint16_t)(right + 2));

    Win_UploadRows(layout);
}

void Win_CloseStep(void)
{
    uint32_t base = RAM_MAP_LAYOUT_FG + wv16(WV_LAYOUT_OFFSET);
    uint8_t done = ram_u8(WV_TIMER);
    uint32_t a0 = base + done;
    uint32_t a1 = base + (uint32_t)(wv16(WV_WIDTH) - done);
    int rows = wv16(WV_HEIGHT);
    uint16_t stride = wv16(WV_ROW_STRIDE);

    uint8_t left = (uint8_t)(ram_u8(WV_SELECTION) - 4);
    ram_w8(WV_SELECTION, left);
    if (left != 0) {
        /* Slide both edges one column inwards, dragging what is outside the
         * window in behind them. */
        a1 -= 2;
        for (int r = 0; r < rows; r++) {
            ram_w32(a0, ram_u32(a0 - 2));
            ram_w32(a1 - 2, ram_u32(a1));
            a0 += stride;
            a1 += stride;
        }
        ram_w8(WV_TIMER, (uint8_t)(done + 2));
    } else {
        for (int r = 0; r < rows; r++) {
            ram_w32(a0, 0);
            a0 += stride;
        }
        advance_routine();
    }
    Win_UploadRows(ram_u32(WV_LAYOUT_PTR));
}

/* loc_FE3C: one step of closing a window that lies over another one: the
 * window below (its buffer at `below`, rows of WV_WIDTH bytes) comes back
 * from both edges inwards. */
void Win_CloseStepOver(uint32_t below)
{
    uint32_t base = RAM_MAP_LAYOUT_FG + wv16(WV_LAYOUT_OFFSET);
    uint8_t done = ram_u8(WV_TIMER);
    uint16_t width = wv16(WV_WIDTH);
    uint16_t stride = wv16(WV_ROW_STRIDE);
    int rows = wv16(WV_HEIGHT) - 1;
    uint32_t a0 = base + done, a1 = base + (uint32_t)(width - done);
    uint32_t a2 = below + done, a3 = below + (uint32_t)(width - done);

    uint8_t left = (uint8_t)(ram_u8(WV_SELECTION) - 4);
    ram_w8(WV_SELECTION, left);
    if (left == 0) {
        for (int r = 0; r < rows; r++, a0 += stride, a2 += width)
            ram_w32(a0, ram_u32(a2));
        ram_w32(a0, 0);
        advance_routine();
    } else {
        bool restore_right = done > 2;
        a1 -= 2;
        a3 -= 2;
        for (int r = 0; r < rows; r++, a0 += stride, a1 += stride, a2 += width, a3 += width) {
            ram_w16(a0 + 2, ram_u16(a0));
            ram_w16(a0, ram_u16(a2));
            ram_w16(a1 - 2, ram_u16(a1));
            ram_w16(a1, restore_right ? ram_u16(a3) : 0);
        }
        ram_w16(a0 + 2, ram_u16(a0));
        ram_w16(a0, 0);
        ram_w16(a1 - 2, ram_u16(a1));
        ram_w16(a1, 0);
        ram_w8(WV_TIMER, (uint8_t)(done + 2));
    }
    Win_UploadRows(ram_u32(WV_LAYOUT_PTR));
}

/* loc_FF7E / loc_FFA8 / loc_FFDC: `value` right aligned in `digits` cells,
 * leading zeros blank (tile $1F), digit d as tile d + 1. */
void Win_DrawNumber(uint32_t at, uint32_t value, int digits, uint16_t attr)
{
    uint32_t div = 1;
    for (int i = 1; i < digits; i++)
        div *= 10;
    bool shown = false;
    for (int i = 0; i < digits; i++, div /= 10) {
        int d = (int)(value / div % 10);
        uint16_t tile = 0x1F;
        if (d || shown) {
            shown = true;
            tile = (uint16_t)(d + 1);
        }
        ram_w16(at + (uint32_t)i * 2, (uint16_t)(tile | attr));
    }
    if (!shown)
        ram_w16(at + (uint32_t)(digits - 1) * 2, (uint16_t)(1 | attr));
}

/* ---- cursor ------------------------------------------------------------- */

/* loc_B89C: the glyph row of text row `row`. */
static uint32_t cursor_row(int row)
{
    return RAM_MAP_LAYOUT_FG + wv16(WV_LAYOUT_OFFSET) + (uint32_t)(row * ROW_BYTES + 2) + ROW_BYTES;
}

static void cursor_apply(int row, int op)
{
    uint32_t a = cursor_row(row);
    int n = wv16(WV_CHARS_PER_LINE);
    if (row < 0) {   /* the "more" mark in the top edge (loc_B7F2) */
        a += 2;
        n = 4;
    }
    for (int i = 0; i < n; i++, a += 2) {
        uint16_t v = ram_u16(a);
        v = op == 0 ? (uint16_t)(v | 0x2000) : op == 1 ? (uint16_t)(v & 0xDFFF) : (uint16_t)(v ^ 0x2000);
        ram_w16(a, v);
    }
}

void Win_CursorOn(int row)     { cursor_apply(row, 0); }
void Win_CursorOff(int row)    { cursor_apply(row, 1); }
void Win_CursorToggle(int row) { cursor_apply(row, 2); }

/* ---- shared menu steps --------------------------------------------------- */

void Win_PrepareMessage(void)
{
    advance_routine();
    Win_LoadAttributes(ROM_Win_ShopSystemMsg);
    Win_SetPosition();
}

void Win_ShowMessage(uint32_t text)
{
    Win_PrepareMessage();
    Win_SetupText(text, WINBUF_MESSAGE + 0x36, 0x8000);
}

void Win_OpenMessage(void)   { Win_OpenStep(WINBUF_MESSAGE); }

void Win_PrepareYesNo(void)
{
    advance_routine();
    Win_LoadAttributes(ROM_Win_YesNoBuySell);
    Win_SetPosition();
}

void Win_ShowYesNoText(void)
{
    Win_PrepareYesNo();
    Win_SetupText(ADDR_Text_YesNo, WINBUF_YES_NO + 0x0E, 0x8000);
}

void Win_OpenYesNo(void)     { Win_OpenStep(WINBUF_YES_NO); }

void Win_PrepareCloseYesNo(void)
{
    Win_PrepareYesNo();
    ram_w8(WV_SELECTION, (uint8_t)wv16(WV_WIDTH));
    ram_w8(WV_TIMER, 0);
}

void Win_PrepareCloseMessage(void)
{
    Win_PrepareMessage();
    ram_w8(WV_SELECTION, (uint8_t)wv16(WV_WIDTH));
    ram_w8(WV_TIMER, 0);
}

void Win_CloseStepRoutine(void) { Win_CloseStep(); }
