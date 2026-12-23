/* Hardware非依存のUI入力デコード・設定・画面遷移。 */
#ifndef UI_H
#define UI_H
#include "arp.h"
#include "glide_time_control.h"
#include "midi_control.h"
#include "midi_input.h"
#include "preset_store.h"

#define UI_DEBOUNCE_US 20000u
#define UI_LONG_PRESS_US 1000000u
/* EC12の実機方向・クリック位相に応じ、この2定数だけで調整する。 */
#define UI_ENCODER_DIRECTION 1
#define UI_ENCODER_TRANSITIONS 4
#define UI_ROWS 23
#define UI_COLS 22
#define UI_HOME_CONTENT_ROWS 4u
#define UI_HOME_BODY_ROWS 3u
#define UI_HOME_LINE_PX 16u
#define UI_SCROLL_FRAME_US 12500u
#define UI_MENU_VISIBLE_ITEMS 2u
#define UI_DEFAULT_GLIDE_CURVE GLIDE_CURVE_LINEAR
#define UI_DEFAULT_POT_MAPPING GLIDE_POT_MAPPING_QUADRATIC
#define UI_GLIDE_BAR_VALUE 0u
#define UI_GLIDE_BAR_POSITION 1u

typedef struct {
    midi_control_settings_t midi;
    uint32_t glide_mode, rate_mode, curve, retrigger_us, pot_mapping;
    uint32_t assign_smooth;
    midi_input_source_t midi_input;
    uint32_t glide_bar;
} ui_settings_t;

typedef struct {
    bool raw, stable;
    uint64_t changed_us;
} ui_contact_t;

typedef struct {
    uint8_t encoder;
    int encoder_sum;
    ui_contact_t enter, back, sw_a, sw_b, sw_aux;
    bool back_long;
    uint64_t back_since_us;
} ui_input_t;

typedef struct {
    int rotation;
    bool enter, back, panic, glide_pressed, gate_pressed, arp_pressed;
} ui_event_t;

typedef enum { UI_HOME, UI_MENU, UI_EDIT, UI_RESET_CONFIRM, UI_STORAGE_RESULT,
               UI_PRESET_SELECT, UI_PRESET_OVERWRITE, UI_PRESET_RESULT } ui_screen_t;
typedef enum { UI_STORAGE_NONE, UI_STORAGE_SAVE, UI_STORAGE_RESET,
               UI_STORAGE_PRESET_SAVE, UI_STORAGE_PRESET_LOAD } ui_storage_request_t;
typedef enum { UI_STORAGE_STOP, UI_STORAGE_FAILED, UI_STORAGE_SAVED, UI_STORAGE_RESET_DONE } ui_storage_result_t;
typedef enum { UI_HOME_NORMAL, UI_HOME_RAM, UI_HOME_PANIC } ui_home_status_t;
typedef enum {
    UI_HOME_ITEM_NONE,
    UI_HOME_ITEM_STATUS,
    UI_HOME_ITEM_ARP,
    UI_HOME_ITEM_PATTERN,
    UI_HOME_ITEM_BPM,
    UI_HOME_ITEM_RATE,
    UI_HOME_ITEM_MODE,
    UI_HOME_ITEM_CHORD,
    UI_HOME_ITEM_KEY,
    UI_HOME_ITEM_SCALE,
    UI_HOME_ITEM_VOICING,
    UI_HOME_ITEM_OOS,
    UI_HOME_ITEM_RHYTHM,
    UI_HOME_ITEM_OCTAVE,
    UI_HOME_ITEM_GATE_LENGTH,
    UI_HOME_ITEM_HOLD,
    UI_HOME_ITEM_CLOCK,
    UI_HOME_ITEM_ACCENT_MODE,
    UI_HOME_ITEM_ACCENT_LEVEL,
    UI_HOME_ITEM_MENU,
    UI_HOME_ITEM_NOTE,
    UI_HOME_ITEM_GLIDE_GATE,
    UI_HOME_ITEM_GLIDE_TIME,
    UI_HOME_ITEM_CURVE,
    UI_HOME_ITEM_PAGE_MODE
} ui_home_item_t;
typedef struct {
    ui_screen_t screen;
    unsigned selected;
    unsigned menu_first;
    unsigned home_first;
    unsigned home_px;
    ui_home_status_t home_status;
    bool home_direct_edit;
    enum { UI_ARP_HOME_LEGACY, UI_ARP_HOME_OVERVIEW } arp_home;
    enum { UI_ARP_GLIDE_SETTING, UI_ARP_GLIDE_ON, UI_ARP_GLIDE_OFF } arp_glide;
    ui_home_item_t home_selection;
    ui_home_item_t home_edit;
    struct {
        bool enabled;
        uint16_t bpm;
        arp_pattern_t pattern;
        arp_rate_t rate;
        uint8_t octaves;
        uint8_t gate_length;
        bool hold;
        arp_clock_source_t clock_source;
        arp_external_status_t clock_status;
        unsigned external_bpm;
        bool clock_master_valid;
        midi_input_source_t clock_master;
        accent_mode_t accent_mode;
        uint8_t accent_level;
        rhythm_id_t rhythm;
        arp_mode_t mode;
        arp_chord_t chord;
        arp_diatonic_t diatonic;
    } home_arp;
    uint32_t candidate;
    uint32_t edit_original;
    bool stopped;
    uint32_t gate_mode;
    ui_storage_request_t storage_request;
    ui_storage_result_t storage_result;
    uint8_t preset_slot, preset_used;
    bool preset_saving, preset_catalog_error;
    preset_result_t preset_result;
    struct {
        unsigned ms;
        uint32_t rate_mode;
        bool valid;
    } home_time;
    struct {
        unsigned ms;
        bool valid;
    } basic_glide;
} ui_t;

typedef enum { UI_ARP_BADGE_NONE, UI_ARP_BADGE_ON, UI_ARP_BADGE_HOLD } ui_arp_badge_t;

typedef struct {
    uint64_t next_us;
    bool inverted;
} ui_edit_blink_t;

/* 論理High/Lowを渡す。起動時の入力を基準にし、偽の回転/短押しを生成しない。 */
void ui_input_init(ui_input_t *s, uint8_t ab, bool enter_high,
    bool back_high, bool sw_a_high, bool sw_b_high, uint64_t now_us);
/* AUXのActive Low押下をデバウンスし、押下確定時だけtrue。 */
bool ui_aux_pressed(ui_input_t *s, bool high, uint64_t now_us);
/* ABはbit1=A、bit0=B。隣接遷移の積算で揺れを相殺し、不正遷移は破棄。 */
int ui_encoder_sample(ui_input_t *s, uint8_t ab);
ui_event_t ui_buttons_poll(ui_input_t *s, bool enter_high, bool back_high,
    bool sw_a_high, bool sw_b_high, uint64_t now_us);
ui_event_t ui_input_poll(ui_input_t *s, uint8_t ab, bool enter_high,
    bool back_high, bool sw_a_high, bool sw_b_high, uint64_t now_us);
/* MIDIとGlideのRAM/UI共通検証。Gateと時間入力源は物理操作側で所有する。 */
ui_settings_t ui_settings_validate(ui_settings_t settings);
void ui_init(ui_t *s);
/* Normal画面に選択カーソルと直接編集を追加する。 */
void ui_enable_direct_edit(ui_t *s);
/* AUXでARPを開始したときに基本画面を開く。 */
void ui_show_arp_overview(ui_t *s);
/* 通常ARPステップに使うGlide Mode。SLIDEの判定は発音側で行う。 */
uint32_t ui_arp_glide_mode(const ui_t *s, uint32_t setting);
/* OLED本文の選択行。ヘッダーを0とし、選択なしの場合も0を返す。 */
unsigned ui_home_selected_row(const ui_t *s);
/* ARPの直接編集に入った時点で通常表示にし、500 ms間隔で反転を切り替える。 */
bool ui_edit_blink_update(ui_edit_blink_t *blink, const ui_t *s, uint64_t now_us);
/* 点滅位相を反映した描画用の選択行。0は反転なし。 */
unsigned ui_highlight_row(const ui_t *s, const ui_edit_blink_t *blink);
/* 基本画面内の編集を含め、固定ヘッダー付きの本文を描画する場合にtrue。 */
bool ui_home_visible(const ui_t *s);
/* 固定ヘッダーに描くARP状態。設定画面とARP OFFでは表示しない。 */
ui_arp_badge_t ui_home_arp_badge(const ui_t *s);
/* 反転する文字範囲を、開始列と終端列（終端を含まない）で返す。 */
void ui_home_selection_columns(const ui_t *s, char lines[UI_ROWS][UI_COLS],
                               unsigned *first, unsigned *end);
/* ENTER確定またはGlideボタン押下でrequestを変更してtrue。
 * PANIC時は編集中の候補を捨て通常画面へ戻る。停止出力は呼出側で行う。 */
bool ui_step(ui_t *s, ui_event_t event, ui_settings_t *request);
/* Pattern/Rate編集中なら開始時の値に戻して編集を終了する。 */
bool ui_cancel_arp_edit(ui_t *s);
/* 入力停止時に未確定のPRESET操作を取り消す。 */
bool ui_cancel_preset(ui_t *s);
/* MIDI INPUTのENTER確定だけを演奏処理前に消費する。 */
bool ui_confirm_midi_input(ui_t *s, ui_event_t *event, ui_settings_t *request);
/* Clock切替のENTERをMIDI受信より先に確定する。 */
bool ui_confirm_clock_source(ui_t *s, ui_event_t *event, ui_settings_t *request);
/* 次の音程切替に使う値へ、編集中のRATEまたはCURVEの候補を重ねる。 */
void ui_glide_preview(const ui_t *s, uint32_t *rate_mode, uint32_t *curve);
/* ASSIGN SMOOTHの編集中は現在の候補、それ以外は確定値を返す。 */
uint32_t ui_assign_smooth(const ui_t *s, const ui_settings_t *settings);
/* 論理行の文言を生成する。通常画面の時間表示には候補値に対するヒステリシスを適用する。 */
void ui_render(ui_t *s, const ui_settings_t *settings, bool legato, uint32_t pot_ms,
    int last_note, uint8_t mod_value, char lines[UI_ROWS][UI_COLS]);
/* Normal画面のバー値を0～GLIDE_MAX_MSの描画尺度で返す。
 * positionには正規化済みの0～1を渡す。VALUEは数値表示と同じ安定化済みの値を使う。
 */
bool ui_home_glide_bar(const ui_t *s, uint32_t mode, float position, unsigned *value);
/* 目標まで1 pxずつ進める。呼出側がフレーム間隔を管理する。 */
bool ui_scroll_active(const ui_t *s);
void ui_scroll_advance(ui_t *s);
/* 状態行を切り替え、本文の両端にスクロール位置を収める。 */
bool ui_home_set_status(ui_t *s, bool panic_visible, bool ram_time);
/* ホームのARP表示を更新する。bpm=0は表示なし。 */
void ui_home_set_arp(ui_t *s, bool enabled, uint16_t bpm);
unsigned ui_home_row_count(const ui_t *s);
#endif
