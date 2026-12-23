/* SSD1306互換OLEDに7×12字形を描き、差分を小分けして転送する。 */
#include "ui_oled.h"
#include "ui_font_7x12.h"
#include <string.h>

enum { OLED_WIDTH = 128, OLED_LARGE_ADVANCE = 8 };

/* 各要素は1コマンドと引数。Page addressingと列オフセット0を使う。 */
static const uint8_t init_commands[][3] = {
    {1,0xae,0}, {2,0xd5,0x80}, {2,0xa8,0x3f}, {2,0xd3,0}, {1,0x40,0},
    {2,0x8d,0x14}, {2,0x20,2}, {1,0xa1,0}, {1,0xc8,0}, {2,0xda,0x12},
    {2,0x81,0x7f}, {2,0xd9,0xf1}, {2,0xdb,0x40}, {1,0xa4,0}, {1,0xa6,0},
    {1,0xaf,0}
};
#define INIT_COUNT (sizeof(init_commands) / sizeof(init_commands[0]))

void ui_oled_init(ui_oled_t *s)
{
    *s = (ui_oled_t){.page = -1, .force_pages = 0xff};
}

bool ui_oled_busy(const ui_oled_t *s)
{
    return !s->failed && (s->init_index < INIT_COUNT || s->page >= 0 ||
        s->force_pages != 0 || s->start_pending || s->start_line != s->sent_start_line ||
        memcmp(s->frame, s->sent, sizeof(s->frame)) != 0);
}

static void draw_column(uint8_t *frame, unsigned x, unsigned y, unsigned clip_page, uint32_t bits)
{
    bits <<= y % 8;
    for (unsigned page = y / 8; bits && page < 8; ++page, bits >>= 8) {
        if (page >= clip_page) frame[page * 128 + x] |= (uint8_t)bits;
    }
}


static void draw_large_char(ui_oled_t *s, unsigned x, unsigned y,
                            unsigned clip_page, unsigned char ch)
{
    const uint8_t *glyph = font_7x12['?' - 0x20];
    if (ch >= 0x20 && ch <= 0x5f) glyph = font_7x12[ch - 0x20];
    else {
        for (unsigned i = 0; i < sizeof font_7x12_units / sizeof font_7x12_units[0]; ++i) {
            if (ch == font_7x12_units[i].ch) {
                glyph = font_7x12_units[i].rows;
                break;
            }
        }
    }
    for (unsigned col = 0; col < 7; ++col) {
        uint32_t bits = 0;
        for (unsigned row = 0; row < 12; ++row) {
            if (glyph[row] & (0x80u >> col)) bits |= 1u << (row + 2);
        }
        draw_column(s->frame, x + col, y, clip_page, bits);
    }
}

static void begin_frame(ui_oled_t *s)
{
    if (s->page >= 0) {
        /* 部分送信したページはsentと異なる可能性があるので再送する。 */
        s->force_pages |= (uint8_t)(1u << s->page);
        if (s->write_pending) s->replace_pending = true;
        else s->page = -1;
    }
    memset(s->frame, 0, sizeof(s->frame));
}

static void draw_line(ui_oled_t *s, const char *text, unsigned x, unsigned y, unsigned clip_page)
{
    for (; x + OLED_LARGE_ADVANCE <= OLED_WIDTH && *text; x += OLED_LARGE_ADVANCE, ++text)
        draw_large_char(s, x, y, clip_page, (unsigned char)*text);
}

static void draw_arp_badge(uint8_t *frame, ui_arp_badge_t badge)
{
    enum { WIDTH = 39, HEIGHT = 13, RIGHT_MARGIN = 1, TOP = 1, FONT_HEIGHT = 9 };
    enum { FONT_WIDTH = 6, ADVANCE = 7, HOLD_GAP_EXTRA = 4 };
    /* 縦画2px、横画1pxの専用字形。列の下位ビットが上端。 */
    static const uint16_t glyphs[][FONT_WIDTH] = {
        {0x1fe, 0x1ff, 0x011, 0x011, 0x1ff, 0x1fe}, /* A */
        {0x1ff, 0x1ff, 0x031, 0x051, 0x1df, 0x18e}, /* R */
        {0x1ff, 0x1ff, 0x011, 0x011, 0x01f, 0x00e}, /* P */
        {0x1ff, 0x1ff, 0x010, 0x010, 0x1ff, 0x1ff}, /* H */
    };
    bool hold = badge == UI_ARP_BADGE_HOLD;
    unsigned glyph_count = hold ? sizeof glyphs / sizeof glyphs[0] : 3u;
    unsigned text_width = (glyph_count - 1u) * ADVANCE + FONT_WIDTH + (hold ? HOLD_GAP_EXTRA : 0u);
    unsigned text_x = (WIDTH - text_width) / 2;
    uint16_t columns[WIDTH];
    for (unsigned x = 0; x < WIDTH; ++x) {
        unsigned edge = x < WIDTH / 2 ? x : WIDTH - 1u - x;
        unsigned inset = edge < 2 ? 2u - edge : 0u;
        columns[x] = (uint16_t)(((1u << (HEIGHT - 2u * inset)) - 1u) << inset);
    }
    /* 白い背景から字形を抜き、黒文字にする。 */
    for (unsigned i = 0; i < glyph_count; ++i) {
        unsigned left = text_x + i * ADVANCE + (i == 3u ? HOLD_GAP_EXTRA : 0u);
        for (unsigned x = 0; x < FONT_WIDTH; ++x)
            columns[left + x] &= (uint16_t)~((unsigned)glyphs[i][x] << ((HEIGHT - FONT_HEIGHT) / 2));
    }
    for (unsigned x = 0; x < WIDTH; ++x)
        draw_column(frame, OLED_WIDTH - RIGHT_MARGIN - WIDTH + x, TOP, 0, columns[x]);
}

static void map_display_start_line(ui_oled_t *s, unsigned offset)
{
    s->start_line = (uint8_t)(offset % 64);
    if (!s->start_line) return;
    unsigned page_shift = s->start_line / 8;
    unsigned bit_shift = s->start_line % 8;
    /* 本文の共通部分はGDDRAM上の位置を保ち、表示開始行で縦送りする。 */
    for (unsigned x = 0; x < 128; ++x) {
        uint8_t column[8];
        for (unsigned page = 0; page < 8; ++page) column[page] = s->frame[page * 128 + x];
        for (unsigned page = 0; page < 8; ++page) {
            unsigned target = (page + page_shift) % 8;
            unsigned bits = ((unsigned)column[page] << bit_shift) |
                            ((unsigned)column[(page + 7) % 8] >> (8 - bit_shift));
            s->frame[target * 128 + x] = (uint8_t)bits;
        }
    }
}

static void invert_body_row(uint8_t *frame, int y, unsigned x_first, unsigned x_end)
{
    int first = y < (int)UI_HOME_LINE_PX ? (int)UI_HOME_LINE_PX : y;
    int end = y + (int)UI_HOME_LINE_PX;
    if (end > 64) end = 64;
    /* ヘッダーを除いた可視部分だけを、表示開始行で回転する前に反転する。 */
    for (int top = first; top < end;) {
        unsigned page = (unsigned)top / 8;
        int page_y = (int)page * 8;
        int bottom = page_y + 8 < end ? page_y + 8 : end;
        uint8_t mask = (uint8_t)(((1u << (bottom - top)) - 1u) << (top - page_y));
        for (unsigned x = x_first; x < x_end; ++x) frame[page * OLED_WIDTH + x] ^= mask;
        top = bottom;
    }
}

void ui_oled_screen_columns(ui_oled_t *s, char lines[UI_ROWS][UI_COLS], unsigned body_rows,
                            unsigned offset, unsigned selected_row, bool invert_header,
                            unsigned first, unsigned end, ui_arp_badge_t badge)
{
    if (s->failed) return;
    begin_frame(s);
    size_t title_width = strlen(lines[0]) * OLED_LARGE_ADVANCE;
    unsigned title_x = invert_header && title_width < OLED_WIDTH ? (unsigned)(OLED_WIDTH - title_width) / 2 : 0;
    draw_line(s, lines[0], title_x, 0, 0);
    if (invert_header) {
        for (unsigned i = 0; i < 2 * OLED_WIDTH; ++i) s->frame[i] ^= 0xffu;
    } else if (badge != UI_ARP_BADGE_NONE) draw_arp_badge(s->frame, badge);
    for (unsigned row = 1; row <= body_rows; ++row) {
        int y = (int)(row * UI_HOME_LINE_PX) - (int)offset;
        if (y > 0 && y < 64) draw_line(s, lines[row], 0, (unsigned)y, 2);
        if (row == selected_row && first < end && end <= OLED_WIDTH / OLED_LARGE_ADVANCE)
            invert_body_row(s->frame, y, first * OLED_LARGE_ADVANCE, end * OLED_LARGE_ADVANCE);
    }
    map_display_start_line(s, offset);
}

void ui_oled_bar(ui_oled_t *s, unsigned value, unsigned maximum)
{
    if (s->failed || s->start_line != 0 || maximum == 0) return;
    enum { LEFT = 2, RIGHT = OLED_WIDTH - 3, TOP = 52, INNER = RIGHT - LEFT - 1 };
    if (value > maximum) value = maximum;
    unsigned filled = (unsigned)(((uint64_t)value * INNER + maximum / 2u) / maximum);
    for (unsigned x = LEFT; x <= RIGHT; ++x) {
        bool solid = x == LEFT || x == RIGHT || x <= LEFT + filled;
        draw_column(s->frame, x, TOP, TOP / 8, solid ? 0xffu : 0x81u);
    }
}

static void select_dirty_page(ui_oled_t *s)
{
    for (unsigned page = 0; page < 8; ++page) {
        unsigned first = 0, end = 128;
        if (!(s->force_pages & (1u << page))) {
            const uint8_t *frame = s->frame + page * 128;
            const uint8_t *sent = s->sent + page * 128;
            while (first < end && frame[first] == sent[first]) ++first;
            if (first == end) continue;
            while (end > first && frame[end - 1] == sent[end - 1]) --end;
            /* アドレス設定より長い空白は、別の差分範囲として後で送る。 */
            unsigned gap = 0;
            for (unsigned column = first + 1; column < end; ++column) {
                gap = frame[column] == sent[column] ? gap + 1 : 0;
                if (gap == 8) {
                    end = column + 1 - gap;
                    break;
                }
            }
        }
        s->page = (int)page;
        s->column = first;
        s->column_end = end;
        s->address_pending = true;
        break;
    }
}

void ui_oled_poll(ui_oled_t *s, uint64_t now_us, ui_oled_write_fn write, void *context)
{
    if (s->failed || (!s->write_pending && now_us - s->last_transfer_us < 100u)) return;
    uint8_t packet[UI_OLED_CHUNK + 1] = {0};
    size_t length = 0;
    if (!s->write_pending && s->init_index < INIT_COUNT) {
        const uint8_t *cmd = init_commands[s->init_index];
        length = (size_t)cmd[0] + 1;
        memcpy(packet + 1, cmd + 1, cmd[0]);
    } else if (!s->write_pending) {
        if (s->page < 0) select_dirty_page(s);
        if (s->page < 0) {
            if (s->start_line == s->sent_start_line) return;
            s->write_start_line = s->start_line;
            s->start_pending = true;
            packet[1] = (uint8_t)(0x40u | s->write_start_line);
            length = 2;
        } else if (s->address_pending) {
            packet[1] = (uint8_t)(0xb0u + (unsigned)s->page);
            packet[2] = (uint8_t)(s->column & 0x0fu);
            packet[3] = (uint8_t)(0x10u | (s->column >> 4));
            length = 4;
        } else {
            packet[0] = 0x40;
            unsigned remaining = s->column_end - s->column;
            s->write_count = remaining < UI_OLED_CHUNK ? remaining : UI_OLED_CHUNK;
            memcpy(packet + 1, s->frame + (unsigned)s->page * 128 + s->column, s->write_count);
            length = s->write_count + 1;
        }
    }
    if (!s->write_pending) s->last_transfer_us = now_us;
    ui_oled_write_t result = write(length ? packet : NULL, length, context);
    s->write_pending = result == UI_OLED_WRITE_PENDING;
    if (s->write_pending) return;
    if (result == UI_OLED_WRITE_FAILED) {
        s->failed = true; /* NACK/timeout後は再試行せず演奏を続行する。 */
        return;
    }
    if (s->init_index < INIT_COUNT) ++s->init_index;
    else if (s->start_pending) {
        s->sent_start_line = s->write_start_line;
        s->start_pending = false;
    }
    else if (s->replace_pending) {
        s->page = -1;
        s->replace_pending = false;
    } else if (s->address_pending) s->address_pending = false;
    else {
        unsigned p = (unsigned)s->page;
        unsigned index = p * 128 + s->column;
        memcpy(s->sent + index, s->frame + index, s->write_count);
        s->column += s->write_count;
        if (s->column == s->column_end) {
            s->force_pages &= (uint8_t)~(1u << p);
            s->page = -1;
        }
    }
}
