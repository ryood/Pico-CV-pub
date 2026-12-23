/* SSD1306互換OLEDの小分け転送。I2C自体は呼出側の期限付き関数へ委譲する。 */
#ifndef UI_OLED_H
#define UI_OLED_H
#include "ui.h"
#include <stddef.h>

#define UI_OLED_ADDRESS 0x3c
#define UI_OLED_TIMEOUT_US 1500u
#define UI_OLED_CHUNK 15u
typedef enum { UI_OLED_WRITE_PENDING, UI_OLED_WRITE_DONE, UI_OLED_WRITE_FAILED } ui_oled_write_t;
/* dataがNULLなら開始済みの転送の状態だけを確認する。 */
typedef ui_oled_write_t (*ui_oled_write_fn)(const uint8_t *data, size_t length, void *context);
typedef struct {
    uint8_t frame[1024], sent[1024];
    unsigned init_index, column, column_end, write_count;
    int page;
    uint8_t force_pages;
    uint8_t start_line, sent_start_line, write_start_line;
    bool start_pending;
    bool failed, address_pending, write_pending, replace_pending;
    uint64_t last_transfer_us;
} ui_oled_t;

void ui_oled_init(ui_oled_t *s);
/* 初期化中/未送信差分ありならtrue。通信失敗後はfalse。 */
bool ui_oled_busy(const ui_oled_t *s);
/* 選択行の指定文字範囲だけを反転する。終端列は含まない。 */
void ui_oled_screen_columns(ui_oled_t *s, char lines[UI_ROWS][UI_COLS], unsigned body_rows,
                            unsigned offset, unsigned selected_row, bool invert_header,
                            unsigned first, unsigned end, ui_arp_badge_t badge);
/* スクロールしない基本画面の最下行に、範囲0〜maximumのバーを描画する。 */
void ui_oled_bar(ui_oled_t *s, unsigned value, unsigned maximum);
/* 1回につき最大1トランザクションを開始または確認する。失敗後は再起動まで停止。
 * 呼出側はこの関数より先にMIDI/Gate/Glideと入力を処理する。 */
void ui_oled_poll(ui_oled_t *s, uint64_t now_us, ui_oled_write_fn write, void *context);
#endif
