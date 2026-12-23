/* 接点入力、確定/取消を伴うメニューと英数字画面を管理する。 */
#include "ui.h"
#include <stdio.h>
#include <string.h>

static bool contact(ui_contact_t *s, bool high, uint64_t now)
{
    if (high != s->raw) {
        s->raw = high;
        s->changed_us = now;
    }
    if (s->stable != s->raw && now - s->changed_us >= UI_DEBOUNCE_US) {
        s->stable = s->raw;
        return true;
    }
    return false;
}

void ui_input_init(ui_input_t *s, uint8_t ab, bool enter_high,
    bool back_high, bool sw_a_high, bool sw_b_high, uint64_t now_us)
{
    *s = (ui_input_t){.encoder = ab & 3u,
        .enter = {enter_high, enter_high, now_us},
        .back = {back_high, back_high, now_us},
        .sw_a = {sw_a_high, sw_a_high, now_us},
        .sw_b = {sw_b_high, sw_b_high, now_us}, .back_since_us = now_us};
}

bool ui_aux_pressed(ui_input_t *s, bool high, uint64_t now_us)
{
    return contact(&s->sw_aux, high, now_us) && !s->sw_aux.stable;
}

int ui_encoder_sample(ui_input_t *s, uint8_t ab)
{
    static const int8_t transitions[16] = {
        0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0
    };
    ab &= 3u;
    if ((s->encoder ^ ab) == 3u) {
        s->encoder_sum = 0; /* 2bit同時変化は方向を推測しない。 */
    } else {
        s->encoder_sum += transitions[s->encoder * 4u + ab];
    }
    s->encoder = ab;
    if (s->encoder_sum >= UI_ENCODER_TRANSITIONS) {
        s->encoder_sum = 0;
        return UI_ENCODER_DIRECTION;
    } else if (s->encoder_sum <= -UI_ENCODER_TRANSITIONS) {
        s->encoder_sum = 0;
        return -UI_ENCODER_DIRECTION;
    }
    return 0;
}

ui_event_t ui_buttons_poll(ui_input_t *s, bool enter_high, bool back_high,
    bool sw_a_high, bool sw_b_high, uint64_t now_us)
{
    ui_event_t e = {0};
    if (contact(&s->enter, enter_high, now_us) && !s->enter.stable) e.enter = true;
    if (contact(&s->back, back_high, now_us)) {
        if (!s->back.stable) {
            s->back_since_us = now_us;
            s->back_long = false;
        } else {
            e.back = !s->back_long;
        }
    }
    /* 解放デバウンス中もrawがHighなら新しい長押しを成立させない。 */
    if (!s->back.stable && !s->back.raw && !s->back_long &&
        now_us - s->back_since_us >= UI_LONG_PRESS_US) {
        s->back_long = true;
        e.panic = true;
    }
    e.glide_pressed = contact(&s->sw_a, sw_a_high, now_us) && !s->sw_a.stable;
    e.gate_pressed = contact(&s->sw_b, sw_b_high, now_us) && !s->sw_b.stable;
    return e;
}

ui_event_t ui_input_poll(ui_input_t *s, uint8_t ab, bool enter_high,
    bool back_high, bool sw_a_high, bool sw_b_high, uint64_t now_us)
{
    ui_event_t event = ui_buttons_poll(s, enter_high, back_high, sw_a_high, sw_b_high, now_us);
    event.rotation = ui_encoder_sample(s, ab);
    return event;
}

ui_settings_t ui_settings_validate(ui_settings_t s)
{
    s.midi = midi_control_validate(s.midi);
    if ((unsigned)s.midi_input > MIDI_INPUT_MERGE) s.midi_input = MIDI_INPUT_TRS;
    if (s.glide_mode > GLIDE_LEGATO_ONLY) s.glide_mode = GLIDE_OFF;
    if (s.rate_mode > GLIDE_RATE_CONSTANT) s.rate_mode = GLIDE_TIME_CONSTANT;
    if (s.curve > GLIDE_CURVE_SLOW_START) s.curve = GLIDE_CURVE_LINEAR;
    if (s.retrigger_us < NOTE_OUTPUT_LOW_MIN_US) s.retrigger_us = NOTE_OUTPUT_LOW_MIN_US;
    if (s.retrigger_us > NOTE_OUTPUT_LOW_MAX_US) s.retrigger_us = NOTE_OUTPUT_LOW_MAX_US;
    if (s.glide_bar > UI_GLIDE_BAR_POSITION) s.glide_bar = UI_GLIDE_BAR_VALUE;
    if (s.pot_mapping > GLIDE_POT_MAPPING_CUBIC) s.pot_mapping = GLIDE_POT_MAPPING_LINEAR;
    if (s.assign_smooth > ASSIGN_IIR_100_MS) s.assign_smooth = ASSIGN_IIR_OFF;
    return s;
}

void ui_init(ui_t *s)
{
    *s = (ui_t){.screen = UI_HOME, .home_arp = {.rate = ARP_RATE_EIGHTH, .octaves = 1,
        .accent_mode = ACCENT_ADD, .accent_level = ACCENT_LEVEL_DEFAULT, .gate_length = ARP_GATE_LENGTH_DEFAULT}};
}

static bool basic_home(const ui_t *s)
{
    return s->home_direct_edit && !s->home_arp.enabled;
}

static bool arp_overview(const ui_t *s)
{
    return s->home_arp.enabled && s->arp_home == UI_ARP_HOME_OVERVIEW;
}

enum { ARP_PAGE_BASIC, ARP_PAGE_NOTES, ARP_PAGE_EXPRESSION, ARP_PAGE_MODE,
       ARP_PAGE_ACCENT, ARP_PAGE_OTHER, ARP_PAGE_COUNT };

static const ui_home_item_t *arp_page_items(const ui_t *s, unsigned page)
{
    static const ui_home_item_t pages[ARP_PAGE_COUNT][UI_HOME_BODY_ROWS] = {
        [ARP_PAGE_BASIC] = {UI_HOME_ITEM_NONE, UI_HOME_ITEM_NONE, UI_HOME_ITEM_MODE},
        [ARP_PAGE_NOTES] = {UI_HOME_ITEM_PAGE_MODE, UI_HOME_ITEM_PATTERN, UI_HOME_ITEM_RATE},
        [ARP_PAGE_EXPRESSION] = {UI_HOME_ITEM_OCTAVE, UI_HOME_ITEM_RHYTHM, UI_HOME_ITEM_GATE_LENGTH},
        [ARP_PAGE_ACCENT] = {UI_HOME_ITEM_ACCENT_MODE, UI_HOME_ITEM_ACCENT_LEVEL},
        [ARP_PAGE_OTHER] = {UI_HOME_ITEM_CLOCK, UI_HOME_ITEM_MENU},
    };
    static const ui_home_item_t chord[UI_HOME_BODY_ROWS] = {UI_HOME_ITEM_CHORD};
    static const ui_home_item_t diatonic[UI_HOME_BODY_ROWS] = {
        UI_HOME_ITEM_KEY, UI_HOME_ITEM_SCALE, UI_HOME_ITEM_VOICING
    };
    if (page == ARP_PAGE_MODE) {
        if (s->home_arp.mode == ARP_MODE_CHORD) return chord;
        if (s->home_arp.mode == ARP_MODE_DIATONIC) return diatonic;
    }
    return pages[page];
}

/* 選択項目からページを求め、空白行や消えたモード固有ページを選ばない。 */
static unsigned arp_selected_page(const ui_t *s, unsigned *row)
{
    for (unsigned page = 0; page < ARP_PAGE_COUNT; ++page) {
        const ui_home_item_t *items = arp_page_items(s, page);
        for (unsigned i = 0; i < UI_HOME_BODY_ROWS; ++i) {
            if (items[i] != UI_HOME_ITEM_NONE && items[i] == s->home_selection) {
                *row = i + 1;
                return page;
            }
        }
    }
    *row = 0;
    return ARP_PAGE_BASIC;
}

bool ui_home_visible(const ui_t *s)
{
    return s->screen == UI_HOME || (s->screen == UI_EDIT && arp_overview(s) &&
                                   s->home_edit != UI_HOME_ITEM_NONE);
}

ui_arp_badge_t ui_home_arp_badge(const ui_t *s)
{
    if (!s->home_arp.enabled || !ui_home_visible(s)) return UI_ARP_BADGE_NONE;
    return s->home_arp.hold ? UI_ARP_BADGE_HOLD : UI_ARP_BADGE_ON;
}

uint32_t ui_arp_glide_mode(const ui_t *s, uint32_t setting)
{
    if (s->arp_glide == UI_ARP_GLIDE_ON) return GLIDE_ALWAYS;
    if (s->arp_glide == UI_ARP_GLIDE_OFF) return GLIDE_OFF;
    return setting;
}

static unsigned home_items(const ui_t *s, ui_home_item_t items[UI_ROWS])
{
    unsigned count = 0;
    if (arp_overview(s)) {
        for (unsigned page = 0; page < ARP_PAGE_COUNT; ++page) {
            const ui_home_item_t *page_items = arp_page_items(s, page);
            for (unsigned row = 0; row < UI_HOME_BODY_ROWS; ++row) {
                if (page_items[row] != UI_HOME_ITEM_NONE) items[count++] = page_items[row];
            }
        }
        return count;
    }
    if (s->home_status != UI_HOME_NORMAL) items[count++] = UI_HOME_ITEM_STATUS;
    if (s->home_arp.bpm) {
        items[count++] = UI_HOME_ITEM_ARP;
        if (s->home_arp.enabled) {
            items[count++] = UI_HOME_ITEM_PATTERN;
            items[count++] = UI_HOME_ITEM_BPM;
            items[count++] = UI_HOME_ITEM_RATE;
        }
    }
    if (s->home_arp.bpm && s->home_direct_edit) {
        items[count++] = UI_HOME_ITEM_MODE;
        if (s->home_arp.mode == ARP_MODE_CHORD) items[count++] = UI_HOME_ITEM_CHORD;
        if (s->home_arp.mode == ARP_MODE_DIATONIC) {
            items[count++] = UI_HOME_ITEM_KEY;
            items[count++] = UI_HOME_ITEM_SCALE;
            items[count++] = UI_HOME_ITEM_VOICING;
            items[count++] = UI_HOME_ITEM_OOS;
        }
    }
    if (s->home_direct_edit && s->home_arp.enabled) {
        items[count++] = UI_HOME_ITEM_RHYTHM;
        items[count++] = UI_HOME_ITEM_OCTAVE;
        items[count++] = UI_HOME_ITEM_ACCENT_MODE;
        items[count++] = UI_HOME_ITEM_ACCENT_LEVEL;
        items[count++] = UI_HOME_ITEM_GATE_LENGTH;
        items[count++] = UI_HOME_ITEM_HOLD;
        items[count++] = UI_HOME_ITEM_CLOCK;
    }
    if (s->home_direct_edit) items[count++] = UI_HOME_ITEM_MENU;
    items[count++] = UI_HOME_ITEM_NOTE;
    items[count++] = UI_HOME_ITEM_GLIDE_GATE;
    items[count++] = UI_HOME_ITEM_GLIDE_TIME;
    items[count++] = UI_HOME_ITEM_CURVE;
    return count;
}

unsigned ui_home_row_count(const ui_t *s)
{
    if (basic_home(s) || arp_overview(s)) return UI_HOME_BODY_ROWS;
    ui_home_item_t items[UI_ROWS];
    return home_items(s, items);
}

static unsigned find_home_item(const ui_home_item_t items[UI_ROWS], unsigned count, ui_home_item_t item)
{
    unsigned row = 0;
    while (row < count && items[row] != item) ++row;
    return row;
}

unsigned ui_home_selected_row(const ui_t *s)
{
    if (basic_home(s) || !s->home_direct_edit || !ui_home_visible(s)) return 0;
    if (arp_overview(s)) {
        unsigned row;
        arp_selected_page(s, &row);
        return row;
    }
    ui_home_item_t items[UI_ROWS];
    unsigned count = home_items(s, items);
    unsigned row = find_home_item(items, count, s->home_selection);
    return row == count ? 0 : row + 1;
}

static bool arp_direct_editing(const ui_t *s)
{
    return s->home_arp.enabled && s->screen == UI_EDIT && s->home_edit != UI_HOME_ITEM_NONE;
}

bool ui_edit_blink_update(ui_edit_blink_t *blink, const ui_t *s, uint64_t now_us)
{
    const uint32_t interval_us = 500000u;
    if (!arp_direct_editing(s)) {
        bool was_active = blink->next_us != 0;
        *blink = (ui_edit_blink_t){0};
        return was_active;
    }
    if (!blink->next_us) {
        blink->next_us = now_us + interval_us;
        return true;
    }
    if (now_us < blink->next_us) return false;

    /* 描画が遅れても、編集開始からの絶対時刻で位相を保つ。 */
    uint64_t elapsed = now_us - blink->next_us;
    bool changed = (elapsed / interval_us) % 2u == 0;
    if (changed) blink->inverted = !blink->inverted;
    blink->next_us = now_us + interval_us - elapsed % interval_us;
    return changed;
}

unsigned ui_highlight_row(const ui_t *s, const ui_edit_blink_t *blink)
{
    if (s->screen == UI_PRESET_SELECT || s->screen == UI_PRESET_OVERWRITE) return 1u;
    if (!arp_direct_editing(s)) return ui_home_selected_row(s);
    if (!blink->inverted) return 0;
    return ui_home_visible(s) ? ui_home_selected_row(s) : 3u;
}

void ui_home_selection_columns(const ui_t *s, char lines[UI_ROWS][UI_COLS],
                               unsigned *first, unsigned *end)
{
    *first = 0;
    *end = 16;
    if ((arp_direct_editing(s) && !ui_home_visible(s)) ||
        (arp_overview(s) && ui_home_visible(s))) {
        unsigned row = ui_home_visible(s) ? ui_home_selected_row(s) : UI_HOME_BODY_ROWS;
        size_t length = strlen(lines[row]);
        if (length < *end) *end = (unsigned)length;
    }
}

static void fit_home_selection(ui_t *s, const ui_home_item_t items[UI_ROWS], unsigned count)
{
    unsigned max_first = count - UI_HOME_BODY_ROWS;
    unsigned max_px = max_first * UI_HOME_LINE_PX;
    if (s->home_first > max_first) s->home_first = max_first;
    if (s->home_px > max_px) s->home_px = max_px;
    if (!s->home_direct_edit) return;
    if (arp_overview(s)) {
        s->home_first = 0;
        s->home_px = 0;
        if (find_home_item(items, count, s->home_selection) == count) s->home_selection = items[0];
        return;
    }

    unsigned row = find_home_item(items, count, s->home_selection);
    if (row == count) {
        /* ARP OFFなどで消えた選択は、表示中の先頭項目へ戻す。 */
        row = 0;
        s->home_selection = items[row];
    }
    if (row < s->home_first) s->home_first = row;
    else if (row >= s->home_first + UI_HOME_BODY_ROWS)
        s->home_first = row + 1 - UI_HOME_BODY_ROWS;
}

static void sync_home_selection(ui_t *s)
{
    if (basic_home(s)) {
        s->home_first = 0;
        s->home_px = 0;
        s->home_selection = UI_HOME_ITEM_NONE;
        return;
    }
    ui_home_item_t items[UI_ROWS];
    unsigned count = home_items(s, items);
    fit_home_selection(s, items, count);
}

static void move_home_selection(ui_t *s, int rotation)
{
    ui_home_item_t items[UI_ROWS];
    unsigned count = home_items(s, items);
    unsigned row = find_home_item(items, count, s->home_selection);
    if (row == count) row = 0;
    if (rotation > 0 && row + 1 < count) ++row;
    else if (rotation < 0 && row > 0) --row;
    s->home_selection = items[row];
    fit_home_selection(s, items, count);
}

void ui_enable_direct_edit(ui_t *s)
{
    s->home_direct_edit = true;
    sync_home_selection(s);
}

void ui_show_arp_overview(ui_t *s)
{
    ui_cancel_arp_edit(s);
    s->screen = UI_HOME;
    s->arp_home = UI_ARP_HOME_OVERVIEW;
    s->home_first = 0;
    s->home_px = 0;
    s->home_selection = UI_HOME_ITEM_MODE;
    s->home_edit = UI_HOME_ITEM_NONE;
    s->candidate = 0;
}

void ui_home_set_arp(ui_t *s, bool enabled, uint16_t bpm)
{
    bool mode_changed = enabled != s->home_arp.enabled;
    bool rows_changed = mode_changed || (!bpm != !s->home_arp.bpm);
    if (mode_changed) {
        /* 切替前のメニュー定義で編集を取り消してから表示を切り替える。 */
        ui_cancel_arp_edit(s);
        s->screen = UI_HOME;
        s->selected = 0;
        s->menu_first = 0;
        s->candidate = 0;
        s->storage_request = UI_STORAGE_NONE;
    }
    s->home_arp.enabled = enabled;
    s->home_arp.bpm = bpm;
    if (!enabled) {
        s->arp_home = UI_ARP_HOME_LEGACY;
        /* ARP OFF中に読み込んだGlideは、次のONまで保持する。 */
        if (mode_changed) s->arp_glide = UI_ARP_GLIDE_SETTING;
        s->home_arp.hold = false;
    }
    if (rows_changed) sync_home_selection(s);
}

bool ui_home_set_status(ui_t *s, bool panic_visible, bool ram_time)
{
    ui_home_status_t status = panic_visible ? UI_HOME_PANIC : ram_time ? UI_HOME_RAM : UI_HOME_NORMAL;
    if (status == s->home_status) return false;
    s->home_status = status;
    if (status == UI_HOME_PANIC) {
        s->home_first = 0;
        s->home_px = 0;
        s->home_selection = arp_overview(s) ? UI_HOME_ITEM_MODE : UI_HOME_ITEM_STATUS;
    }
    sync_home_selection(s);
    return true;
}

typedef enum {
    FIELD_MIDI_CHANNEL,
    FIELD_MIDI_INPUT,
    FIELD_BEND_RANGE,
    FIELD_ASSIGN_SOURCE,
    FIELD_ASSIGN_CC,
    FIELD_ASSIGN_SMOOTH,
    FIELD_GLIDE_RATE,
    FIELD_GLIDE_CURVE,
    FIELD_RETRIGGER_LOW,
    FIELD_POT_MAPPING,
    FIELD_ARP_PATTERN,
    FIELD_ARP_RATE,
    FIELD_ARP_MODE,
    FIELD_CHORD_TYPE,
    FIELD_KEY,
    FIELD_SCALE,
    FIELD_VOICING,
    FIELD_OOS,
    FIELD_RHYTHM,
    FIELD_OCTAVE,
    FIELD_ACCENT_MODE,
    FIELD_ACCENT_LEVEL,
    FIELD_GATE_LENGTH,
    FIELD_HOLD,
    FIELD_CLOCK,
    FIELD_GATE_MODE,
    FIELD_GLIDE_MODE,
    FIELD_GLIDE_BAR,
    MENU_SAVE, MENU_RESET, MENU_PRESET_LOAD, MENU_PRESET_SAVE,
} ui_field_t;

static ui_field_t home_edit_field(ui_home_item_t item)
{
    switch (item) {
    case UI_HOME_ITEM_PATTERN: return FIELD_ARP_PATTERN;
    case UI_HOME_ITEM_RATE: return FIELD_ARP_RATE;
    case UI_HOME_ITEM_MODE:
    case UI_HOME_ITEM_PAGE_MODE: return FIELD_ARP_MODE;
    case UI_HOME_ITEM_CHORD: return FIELD_CHORD_TYPE;
    case UI_HOME_ITEM_KEY: return FIELD_KEY;
    case UI_HOME_ITEM_SCALE: return FIELD_SCALE;
    case UI_HOME_ITEM_VOICING: return FIELD_VOICING;
    case UI_HOME_ITEM_OOS: return FIELD_OOS;
    case UI_HOME_ITEM_RHYTHM: return FIELD_RHYTHM;
    case UI_HOME_ITEM_OCTAVE: return FIELD_OCTAVE;
    case UI_HOME_ITEM_GATE_LENGTH: return FIELD_GATE_LENGTH;
    case UI_HOME_ITEM_HOLD: return FIELD_HOLD;
    case UI_HOME_ITEM_CLOCK: return FIELD_CLOCK;
    case UI_HOME_ITEM_ACCENT_MODE: return FIELD_ACCENT_MODE;
    case UI_HOME_ITEM_ACCENT_LEVEL: return FIELD_ACCENT_LEVEL;
    default: return FIELD_MIDI_CHANNEL;
    }
}

static const ui_field_t common_menu[] = {
    FIELD_MIDI_CHANNEL, FIELD_MIDI_INPUT, FIELD_BEND_RANGE,
    FIELD_ASSIGN_SOURCE, FIELD_ASSIGN_CC, FIELD_ASSIGN_SMOOTH,
    FIELD_GLIDE_RATE, FIELD_GLIDE_CURVE, FIELD_POT_MAPPING, FIELD_GLIDE_MODE
};
static const ui_field_t basic_menu[] = {FIELD_GATE_MODE, FIELD_RETRIGGER_LOW, FIELD_GLIDE_BAR};
/* 演奏ページや物理SWで操作できる項目はSETTINGSに重複させない。 */
static const ui_field_t arp_menu[] = {FIELD_OOS};
static const ui_field_t system_menu[] = {MENU_SAVE, MENU_RESET, MENU_PRESET_LOAD, MENU_PRESET_SAVE};

static unsigned mode_menu_count(const ui_t *s)
{
    return s->home_arp.enabled ? sizeof arp_menu / sizeof arp_menu[0] :
                                sizeof basic_menu / sizeof basic_menu[0];
}

static unsigned menu_count(const ui_t *s)
{
    return sizeof common_menu / sizeof common_menu[0] + mode_menu_count(s) +
           sizeof system_menu / sizeof system_menu[0];
}

static ui_field_t menu_item(const ui_t *s, unsigned index)
{
    unsigned count = sizeof common_menu / sizeof common_menu[0];
    if (index < count) return common_menu[index];
    index -= count;
    unsigned mode_count = mode_menu_count(s);
    if (index < mode_count) return s->home_arp.enabled ? arp_menu[index] : basic_menu[index];
    return system_menu[index - mode_count];
}

static ui_field_t field(const ui_t *s)
{
    if (s->home_edit != UI_HOME_ITEM_NONE) return home_edit_field(s->home_edit);
    return menu_item(s, s->selected);
}

static uint32_t value(const ui_t *ui, const ui_settings_t *s, ui_field_t f)
{
    switch (f) {
    case FIELD_MIDI_CHANNEL: return s->midi.channel;
    case FIELD_MIDI_INPUT: return s->midi_input;
    case FIELD_BEND_RANGE: return s->midi.bend_range;
    case FIELD_ASSIGN_SOURCE: return s->midi.assign_source;
    case FIELD_ASSIGN_CC: return s->midi.assign_cc;
    case FIELD_ASSIGN_SMOOTH: return s->assign_smooth;
    case FIELD_GLIDE_RATE: return s->rate_mode;
    case FIELD_GLIDE_CURVE: return s->curve;
    case FIELD_RETRIGGER_LOW: return s->retrigger_us;
    case FIELD_ARP_PATTERN: return ui->home_arp.pattern;
    case FIELD_ARP_RATE: return ui->home_arp.rate;
    case FIELD_ARP_MODE: return ui->home_arp.mode;
    case FIELD_CHORD_TYPE: return ui->home_arp.chord;
    case FIELD_KEY: return ui->home_arp.diatonic.key;
    case FIELD_SCALE: return ui->home_arp.diatonic.scale;
    case FIELD_VOICING: return ui->home_arp.diatonic.voicing;
    case FIELD_OOS: return ui->home_arp.diatonic.outside;
    case FIELD_RHYTHM: return ui->home_arp.rhythm;
    case FIELD_OCTAVE: return ui->home_arp.octaves - 1u;
    case FIELD_ACCENT_MODE: return ui->home_arp.accent_mode;
    case FIELD_ACCENT_LEVEL: return ui->home_arp.accent_level / ACCENT_LEVEL_STEP;
    case FIELD_GATE_LENGTH: return ui->home_arp.gate_length / ARP_GATE_LENGTH_STEP - 1u;
    case FIELD_HOLD: return ui->home_arp.hold;
    case FIELD_CLOCK: return ui->home_arp.clock_source;
    case FIELD_GATE_MODE: return ui->gate_mode;
    case FIELD_GLIDE_BAR: return s->glide_bar;
    case FIELD_GLIDE_MODE: return s->glide_mode;
    default: return s->pot_mapping;
    }
}

static bool is_arp_edit_field(ui_field_t field)
{
    return field >= FIELD_ARP_PATTERN && field <= FIELD_CLOCK;
}

static bool is_live_arp_field(ui_field_t field)
{
    return is_arp_edit_field(field) && field != FIELD_HOLD && field != FIELD_CLOCK;
}

static void set_arp_value(ui_t *ui, ui_field_t field, uint32_t value)
{
    switch (field) {
    case FIELD_ARP_PATTERN: ui->home_arp.pattern = (arp_pattern_t)value; break;
    case FIELD_ARP_RATE: ui->home_arp.rate = (arp_rate_t)value; break;
    case FIELD_ARP_MODE:
        ui->home_arp.mode = (arp_mode_t)value;
        sync_home_selection(ui);
        break;
    case FIELD_CHORD_TYPE: ui->home_arp.chord = (arp_chord_t)value; break;
    case FIELD_KEY: ui->home_arp.diatonic.key = (uint8_t)value; break;
    case FIELD_SCALE: ui->home_arp.diatonic.scale = (arp_scale_t)value; break;
    case FIELD_VOICING: ui->home_arp.diatonic.voicing = (arp_voicing_t)value; break;
    case FIELD_OOS: ui->home_arp.diatonic.outside = (arp_oos_t)value; break;
    case FIELD_RHYTHM: ui->home_arp.rhythm = (rhythm_id_t)value; break;
    case FIELD_OCTAVE: ui->home_arp.octaves = (uint8_t)(value + 1u); break;
    case FIELD_ACCENT_MODE: ui->home_arp.accent_mode = (accent_mode_t)value; break;
    case FIELD_ACCENT_LEVEL: ui->home_arp.accent_level = (uint8_t)(value * ACCENT_LEVEL_STEP); break;
    case FIELD_GATE_LENGTH: ui->home_arp.gate_length = (uint8_t)((value + 1u) * ARP_GATE_LENGTH_STEP); break;
    case FIELD_HOLD: ui->home_arp.hold = value != 0; break;
    case FIELD_CLOCK: ui->home_arp.clock_source = (arp_clock_source_t)value; break;
    default: break;
    }
}

static void set_value(ui_settings_t *s, ui_field_t f, uint32_t v)
{
    switch (f) {
    case FIELD_MIDI_CHANNEL: s->midi.channel = v; break;
    case FIELD_MIDI_INPUT: s->midi_input = (midi_input_source_t)v; break;
    case FIELD_BEND_RANGE: s->midi.bend_range = v; break;
    case FIELD_ASSIGN_SOURCE: s->midi.assign_source = v; break;
    case FIELD_ASSIGN_CC: s->midi.assign_cc = v; break;
    case FIELD_ASSIGN_SMOOTH: s->assign_smooth = v; break;
    case FIELD_GLIDE_RATE: s->rate_mode = v; break;
    case FIELD_GLIDE_CURVE: s->curve = v; break;
    case FIELD_GLIDE_MODE: s->glide_mode = v; break;
    case FIELD_GLIDE_BAR: s->glide_bar = v; break;
    case FIELD_RETRIGGER_LOW: s->retrigger_us = v; break;
    case FIELD_ARP_PATTERN:
    case FIELD_ARP_RATE:
    case FIELD_ARP_MODE:
    case FIELD_CHORD_TYPE:
    case FIELD_KEY:
    case FIELD_SCALE:
    case FIELD_VOICING:
    case FIELD_OOS:
    case FIELD_RHYTHM:
    case FIELD_OCTAVE:
    case FIELD_ACCENT_MODE:
    case FIELD_ACCENT_LEVEL:
    case FIELD_GATE_LENGTH:
    case FIELD_HOLD:
    case FIELD_CLOCK:
    case FIELD_GATE_MODE: break; /* UIのRAM状態として更新する。 */
    default: s->pot_mapping = v; break;
    }
}

static uint32_t change(ui_field_t f, uint32_t v, int direction)
{
    static const uint32_t ranges[] = {1, 2, 5, 7, 12};
    if (is_arp_edit_field(f)) {
        static const uint8_t counts[] = {ARP_PATTERN_COUNT, ARP_RATE_COUNT,
                                         ARP_MODE_COUNT, ARP_CHORD_COUNT, ARP_KEY_COUNT,
                                         ARP_SCALE_COUNT, ARP_VOICING_COUNT, ARP_OOS_COUNT, RHYTHM_COUNT,
                                         ARP_MAX_OCTAVES, ACCENT_MODE_COUNT,
                                         ACCENT_LEVEL_MAX / ACCENT_LEVEL_STEP + 1u,
                                         ARP_GATE_LENGTH_MAX / ARP_GATE_LENGTH_STEP, 2, 2};
        uint32_t count = counts[f - FIELD_ARP_PATTERN];
        if (direction > 0 && v + 1 < count) ++v;
        if (direction < 0 && v > 0) --v;
        return v;
    }
    if (f == FIELD_BEND_RANGE) {
        unsigned i = 0;
        while (i < 4 && ranges[i] != v) ++i;
        if (direction > 0 && i < 4) ++i;
        if (direction < 0 && i > 0) --i;
        return ranges[i];
    }
    uint32_t min = f == FIELD_MIDI_CHANNEL ? 1u : f == FIELD_RETRIGGER_LOW ? NOTE_OUTPUT_LOW_MIN_US : 0u;
    uint32_t max = f == FIELD_MIDI_CHANNEL ? 16u : f == FIELD_ASSIGN_SOURCE ? 3u : f == FIELD_ASSIGN_CC ? 119u :
        f == FIELD_ASSIGN_SMOOTH ? ASSIGN_IIR_100_MS : f == FIELD_GLIDE_CURVE ? 2u :
        f == FIELD_POT_MAPPING ? GLIDE_POT_MAPPING_CUBIC :
        f == FIELD_RETRIGGER_LOW ? NOTE_OUTPUT_LOW_MAX_US :
        f == FIELD_GLIDE_MODE ? GLIDE_LEGATO_ONLY : f == FIELD_MIDI_INPUT ? MIDI_INPUT_MERGE : 1u;
    /* 小さいLow時間は0.1ms、大きい範囲は1ms刻みで回転数を抑える。 */
    uint32_t step = f == FIELD_RETRIGGER_LOW ?
        ((direction > 0 ? v < 10000u : v <= 10000u) ? 100u : 1000u) : 1u;
    if (direction > 0) return max - v < step ? max : v + step;
    return v - min < step ? min : v - step;
}

static void begin_edit(ui_t *s, const ui_settings_t *request)
{
    s->candidate = value(s, request, field(s));
    s->edit_original = s->candidate;
    s->screen = UI_EDIT;
}

static void finish_edit(ui_t *s)
{
    s->candidate = 0;
    if (s->home_edit == UI_HOME_ITEM_NONE) {
        s->screen = UI_MENU;
        return;
    }
    s->home_selection = s->home_edit;
    s->home_edit = UI_HOME_ITEM_NONE;
    s->screen = UI_HOME;
    sync_home_selection(s);
}

bool ui_cancel_arp_edit(ui_t *s)
{
    if (s->screen != UI_EDIT || !is_arp_edit_field(field(s))) return false;
    if (is_live_arp_field(field(s))) set_arp_value(s, field(s), s->edit_original);
    finish_edit(s);
    return true;
}

static bool confirm_before_receive(ui_t *s, ui_event_t *event, ui_settings_t *request,
                                   ui_field_t requested)
{
    if (s->screen != UI_EDIT || field(s) != requested ||
        !event->enter || event->back || event->panic) {
        return false;
    }
    ui_step(s, (ui_event_t){.enter = true, .rotation = event->rotation}, request);
    event->enter = false;
    event->rotation = 0;
    return true;
}

bool ui_confirm_midi_input(ui_t *s, ui_event_t *event, ui_settings_t *request)
{
    return confirm_before_receive(s, event, request, FIELD_MIDI_INPUT);
}

bool ui_confirm_clock_source(ui_t *s, ui_event_t *event, ui_settings_t *request)
{
    return s->home_arp.enabled && confirm_before_receive(s, event, request, FIELD_CLOCK);
}

bool ui_cancel_preset(ui_t *s)
{
    if (s->screen != UI_PRESET_SELECT && s->screen != UI_PRESET_OVERWRITE) return false;
    s->storage_request = UI_STORAGE_NONE;
    s->screen = UI_MENU;
    return true;
}

bool ui_step(ui_t *s, ui_event_t e, ui_settings_t *request)
{
    bool basic = basic_home(s);
    bool arp_controls = s->home_arp.enabled && s->arp_home != UI_ARP_HOME_LEGACY;
    if (arp_controls && !e.panic && e.glide_pressed) {
        s->arp_glide = ui_arp_glide_mode(s, request->glide_mode) == GLIDE_ALWAYS ?
            UI_ARP_GLIDE_OFF : UI_ARP_GLIDE_ON;
    }
    if (arp_controls) e.glide_pressed = false;
    if (arp_controls && !e.panic && e.gate_pressed) {
        /* 物理操作を優先し、開いているHOLD候補を残さない。 */
        if (s->screen == UI_EDIT && field(s) == FIELD_HOLD) ui_cancel_arp_edit(s);
        s->home_arp.hold = !s->home_arp.hold;
        return false;
    }
    if (e.gate_pressed && !e.panic && (!basic || s->screen == UI_HOME))
        s->gate_mode = s->gate_mode == NOTE_OUTPUT_LEGATO ?
            NOTE_OUTPUT_RETRIGGER : NOTE_OUTPUT_LEGATO;
    if (e.glide_pressed) {
        if (basic) {
            request->glide_mode = request->glide_mode == GLIDE_OFF ?
                GLIDE_LEGATO_ONLY : GLIDE_OFF;
        } else {
            request->glide_mode = request->glide_mode < GLIDE_LEGATO_ONLY ?
                request->glide_mode + 1u : GLIDE_OFF;
        }
    }
    if (e.panic) {
        ui_cancel_arp_edit(s);
        s->home_arp.hold = false;
        *s = (ui_t){.screen = UI_HOME, .home_status = UI_HOME_PANIC,
                    .home_time = s->home_time, .home_arp = s->home_arp,
                    .gate_mode = s->gate_mode,
                    .arp_home = arp_controls ? UI_ARP_HOME_OVERVIEW : UI_ARP_HOME_LEGACY,
                    .arp_glide = s->arp_glide,
                    .home_direct_edit = s->home_direct_edit,
                    .home_selection = arp_controls ? UI_HOME_ITEM_MODE : UI_HOME_ITEM_STATUS};
        return e.glide_pressed;
    }
    if (s->screen == UI_PRESET_RESULT) {
        if (e.enter || e.back) {
            if (arp_controls) ui_show_arp_overview(s);
            else s->screen = UI_HOME;
        }
        return e.glide_pressed;
    }
    if (s->screen == UI_PRESET_SELECT || s->screen == UI_PRESET_OVERWRITE) {
        if (e.back) {
            s->screen = s->screen == UI_PRESET_OVERWRITE ? UI_PRESET_SELECT : UI_MENU;
            return e.glide_pressed;
        }
        if (s->screen == UI_PRESET_SELECT) {
            if (e.rotation > 0 && s->preset_slot < PRESET_SLOT_COUNT) ++s->preset_slot;
            if (e.rotation < 0 && s->preset_slot > 1u) --s->preset_slot;
        }
        if (!e.enter) return e.glide_pressed;
        if (!s->stopped && !s->home_arp.hold) {
            s->preset_result = PRESET_BUSY;
            s->screen = UI_PRESET_RESULT;
        } else if (s->preset_saving && s->screen == UI_PRESET_SELECT &&
                   (s->preset_used & (1u << (s->preset_slot - 1u)))) {
            s->screen = UI_PRESET_OVERWRITE;
        } else {
            s->storage_request = s->preset_saving ? UI_STORAGE_PRESET_SAVE : UI_STORAGE_PRESET_LOAD;
        }
        return e.glide_pressed;
    }
    if (s->screen == UI_STORAGE_RESULT) {
        if (e.enter || e.back) s->screen = UI_MENU;
        return e.glide_pressed;
    }
    if (s->screen == UI_RESET_CONFIRM) {
        if (e.back) s->screen = UI_MENU;
        else if (e.enter) s->storage_request = UI_STORAGE_RESET;
        return e.glide_pressed;
    }
    if (e.back) {
        if (s->screen == UI_EDIT) {
            if (!ui_cancel_arp_edit(s)) finish_edit(s);
        } else if (arp_controls) ui_show_arp_overview(s);
        else s->screen = UI_HOME;
        return e.glide_pressed;
    }
    if (s->screen == UI_HOME) {
        if (s->home_direct_edit && !basic_home(s)) {
            if (e.rotation) move_home_selection(s, e.rotation);
            if (!e.enter) return e.glide_pressed;
            if (is_arp_edit_field(home_edit_field(s->home_selection))) {
                s->home_edit = s->home_selection;
                begin_edit(s, request);
                return e.glide_pressed;
            }
            if (s->home_selection != UI_HOME_ITEM_MENU) return e.glide_pressed;
        }
        if (e.enter) {
            s->screen = UI_MENU;
            s->selected = 0;
            s->menu_first = 0;
        }
        else if (e.rotation > 0 && s->home_first < ui_home_row_count(s) - UI_HOME_BODY_ROWS) ++s->home_first;
        else if (e.rotation < 0 && s->home_first > 0) --s->home_first;
        return e.glide_pressed;
    }
    if (s->screen == UI_MENU) {
        unsigned max = menu_count(s) - 1u;
        if (e.rotation > 0 && s->selected < max) ++s->selected;
        if (e.rotation < 0 && s->selected > 0) --s->selected;
        /* 選択が見えている間は、一覧の位置を保つ。 */
        if (s->selected < s->menu_first) s->menu_first = s->selected;
        else if (s->selected >= s->menu_first + UI_MENU_VISIBLE_ITEMS) {
            s->menu_first = s->selected + 1 - UI_MENU_VISIBLE_ITEMS;
        }
        if (e.enter) {
            ui_field_t item = field(s);
            if (item == MENU_PRESET_LOAD || item == MENU_PRESET_SAVE) {
                s->preset_slot = 1;
                s->preset_saving = item == MENU_PRESET_SAVE;
                s->screen = UI_PRESET_SELECT;
            } else if (item == MENU_SAVE || item == MENU_RESET) {
                if (!s->stopped) {
                    s->storage_result = UI_STORAGE_STOP;
                    s->screen = UI_STORAGE_RESULT;
                } else if (item == MENU_RESET) {
                    s->screen = UI_RESET_CONFIRM;
                } else {
                    s->storage_request = UI_STORAGE_SAVE;
                }
            } else {
                begin_edit(s, request);
            }
        }
        return e.glide_pressed;
    }
    ui_field_t edited = field(s);
    bool arp_field = is_arp_edit_field(edited);
    if (e.rotation != 0) {
        s->candidate = change(edited, s->candidate, e.rotation);
        if (is_live_arp_field(edited)) set_arp_value(s, edited, s->candidate);
    }
    if (e.enter) {
        /* 停止を伴う設定はENTERで確定し、BACKでは候補だけを破棄する。 */
        if (arp_field && !is_live_arp_field(edited)) set_arp_value(s, edited, s->candidate);
        else if (edited == FIELD_GATE_MODE) s->gate_mode = s->candidate;
        else if (!arp_field) set_value(request, edited, s->candidate);
        if (edited == FIELD_GLIDE_MODE && arp_controls) s->arp_glide = UI_ARP_GLIDE_SETTING;
        finish_edit(s);
        return !arp_field || e.glide_pressed;
    }
    return e.glide_pressed;
}

void ui_glide_preview(const ui_t *s, uint32_t *rate_mode, uint32_t *curve)
{
    if (s->screen != UI_EDIT) return;
    ui_field_t f = field(s);
    if (f == FIELD_GLIDE_RATE) *rate_mode = s->candidate;
    if (f == FIELD_GLIDE_CURVE) *curve = s->candidate;
}

uint32_t ui_assign_smooth(const ui_t *s, const ui_settings_t *settings)
{
    return s->screen == UI_EDIT && field(s) == FIELD_ASSIGN_SMOOTH ?
        s->candidate : settings->assign_smooth;
}

static void format_glide_gate(char out[UI_COLS], uint32_t glide_mode, bool legato)
{
    static const char *const modes[] = {"OFF", "ALWY", "LEGT"};
    snprintf(out, UI_COLS, "GLD %-4s   %s", modes[glide_mode], legato ? "LEGTO" : "RETRG");
}
static const char *const rates[] = {"TIME", "RATE"};
static const char *const curves[] = {"LINEAR", "FAST START", "SLOW START"};
static const char *const sources[] = {"CC1", "CUSTOM CC", "VELOCITY", "OFF"};
static const char *const labels[] = {"MIDI CHANNEL", "MIDI INPUT", "BEND RANGE", "ASSIGN SOURCE",
    "ASSIGN CC", "ASSIGN SMOOTH", "GLIDE RATE MODE", "GLIDE CURVE", "RETRIGGER LOW", "POT MAPPING",
    "ARP PATTERN", "ARP RATE", "1FINGER", "CHORD TYPE", "KEY", "SCALE", "VOICING", "OUT OF SCALE", "RHYTHM", "OCTAVE", "ACC MODE", "ACC LEVEL", "GATE LEN", "HOLD", "CLOCK", "GATE MODE", "GLIDE MODE",
    "GLIDE BAR", "SAVE SETTINGS", "RESET SETTINGS", "LOAD PRESET", "SAVE PRESET"};
static const char *const clock_sources[] = {"INT", "EXT"};
static const char *const clock_states[] = {"WAIT", "START", "RUN", "STOP", "LOST"};
static const char *const patterns[ARP_PATTERN_COUNT] = {
    "UP", "DOWN", "UP-DOWN", "UP-DOWN 2", "RANDOM", "AS PLAYED"
};
static const char *const arp_rates[ARP_RATE_COUNT] = {
    "1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32"
};

static const char *const arp_modes[ARP_MODE_COUNT] = {"NORMAL", "CHORD", "DIATONIC"};
static const char *const one_finger_modes[ARP_MODE_COUNT] = {"NONE", "CHORD", "DIATONIC"};
static const char *const arp_chords[ARP_CHORD_COUNT] = {
    "MAJOR", "MINOR", "DIM", "AUG", "SUS2", "SUS4", "7TH", "MAJ7", "MIN7", "MAJ6", "MIN6", "POWER"
};

static const char *const arp_keys[ARP_KEY_COUNT] = {
    "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
};
static const char *const arp_scales[ARP_SCALE_COUNT] = {"MAJOR", "NATURAL MINOR"};
static const char *const arp_outside[ARP_OOS_COUNT] = {"IGNORE", "DOWN", "UP"};

static const char *const accent_modes[ACCENT_MODE_COUNT] = {"OFF", "ADD", "SCALED"};

static void format_value(char out[UI_COLS], ui_field_t f, uint32_t v)
{
    if (f == FIELD_MIDI_INPUT) snprintf(out, UI_COLS, "%s", v == MIDI_INPUT_MERGE ? "MERGE" : v == MIDI_INPUT_USB ? "USB" : "TRS");
    else if (f == FIELD_ASSIGN_SOURCE) snprintf(out, UI_COLS, "%s", sources[v]);
    else if (f == FIELD_ASSIGN_SMOOTH) {
        static const char *const modes[] = {"OFF", "10 MS", "20 MS", "30 MS", "50 MS", "100 MS"};
        snprintf(out, UI_COLS, "%s", modes[v]);
    } else if (f == FIELD_GLIDE_RATE) snprintf(out, UI_COLS, "%s", rates[v]);
    else if (f == FIELD_GLIDE_CURVE) snprintf(out, UI_COLS, "%s", curves[v]);
    else if (f == FIELD_ARP_PATTERN) snprintf(out, UI_COLS, "%s", patterns[v]);
    else if (f == FIELD_ARP_RATE) snprintf(out, UI_COLS, "%s", arp_rates[v]);
    else if (f == FIELD_ARP_MODE) snprintf(out, UI_COLS, "%s", one_finger_modes[v]);
    else if (f == FIELD_CHORD_TYPE) snprintf(out, UI_COLS, "%s", arp_chords[v]);
    else if (f == FIELD_KEY) snprintf(out, UI_COLS, "%s", arp_keys[v]);
    else if (f == FIELD_SCALE) snprintf(out, UI_COLS, "%s", arp_scales[v]);
    else if (f == FIELD_VOICING) snprintf(out, UI_COLS, "%u NOTES", (unsigned)v + 3u);
    else if (f == FIELD_OOS) snprintf(out, UI_COLS, "%s", arp_outside[v]);
    else if (f == FIELD_RHYTHM) snprintf(out, UI_COLS, "%s", rhythm_preset((rhythm_id_t)v)->name);
    else if (f == FIELD_OCTAVE) snprintf(out, UI_COLS, "%u OCTAVE%s", (unsigned)v + 1u, v ? "S" : "");
    else if (f == FIELD_ACCENT_MODE) snprintf(out, UI_COLS, "%s", accent_modes[v]);
    else if (f == FIELD_ACCENT_LEVEL) snprintf(out, UI_COLS, "%u%%", (unsigned)v * ACCENT_LEVEL_STEP);
    else if (f == FIELD_GATE_LENGTH) snprintf(out, UI_COLS, "%u%%", ((unsigned)v + 1u) * ARP_GATE_LENGTH_STEP);
    else if (f == FIELD_HOLD) snprintf(out, UI_COLS, "%s", v ? "ON" : "OFF");
    else if (f == FIELD_CLOCK) snprintf(out, UI_COLS, "%s", clock_sources[v]);
    else if (f == FIELD_GATE_MODE) snprintf(out, UI_COLS, "%s", v == NOTE_OUTPUT_LEGATO ? "LEGATO" : "RETRIGGER");
    else if (f == FIELD_GLIDE_MODE) {
        static const char *const modes[] = {"OFF", "ALWAYS", "LEGATO ONLY"};
        snprintf(out, UI_COLS, "%s", modes[v]);
    }
    else if (f == FIELD_POT_MAPPING) {
        static const char *const mappings[] = {"LINEAR", "SQUARE", "CUBIC"};
        snprintf(out, UI_COLS, "%s", mappings[v]);
    }
    else if (f == FIELD_GLIDE_BAR) snprintf(out, UI_COLS, "%s",
        v == UI_GLIDE_BAR_POSITION ? "POSITION" : "VALUE");
    else if (f == FIELD_RETRIGGER_LOW) snprintf(out, UI_COLS, "%lu.%lu MS", (unsigned long)(v / 1000),
                             (unsigned long)((v % 1000) / 100));
    else snprintf(out, UI_COLS, "%lu", (unsigned long)v);
}

static unsigned glide_display_ms(ui_t *s, uint32_t pot_ms)
{
    unsigned sample = pot_ms > GLIDE_MAX_MS ? GLIDE_MAX_MS : (unsigned)pot_ms;
    unsigned previous = s->basic_glide.ms;
    /* 10 ms丸めの境界に3 msの余裕を持たせ、両端は即時反映する。 */
    if (!s->basic_glide.valid || sample == 0 || sample == GLIDE_MAX_MS ||
        sample >= previous + 8u || sample + 8u <= previous) {
        s->basic_glide.ms = (sample + 5u) / 10u * 10u;
        s->basic_glide.valid = true;
    }
    return s->basic_glide.ms;
}

static void render_glide(ui_t *s, uint32_t mode, uint32_t rate_mode, uint32_t pot_ms,
                         char line[UI_COLS])
{
    unsigned ms = glide_display_ms(s, pot_ms);
    if (mode == GLIDE_OFF)
        snprintf(line, UI_COLS, "GLIDE        OFF");
    else if (rate_mode == GLIDE_RATE_CONSTANT)
        snprintf(line, UI_COLS, "RATE %5ums/oct", ms);
    else
        snprintf(line, UI_COLS, "GLIDE     %4ums", ms);
}

bool ui_home_glide_bar(const ui_t *s, uint32_t mode, float position, unsigned *value)
{
    if (s->screen != UI_HOME || !basic_home(s) || !s->basic_glide.valid) return false;
    *value = mode == UI_GLIDE_BAR_POSITION ?
        (unsigned)(position * (float)GLIDE_MAX_MS + 0.5f) : s->basic_glide.ms;
    return true;
}

static void render_arp_overview(ui_t *s, const ui_settings_t *settings, uint32_t pot_ms,
                                char lines[UI_ROWS][UI_COLS])
{
    if (s->home_arp.clock_source == ARP_CLOCK_INTERNAL) {
        snprintf(lines[1], UI_COLS, "BPM: %u", (unsigned)s->home_arp.bpm);
    } else {
        const char *status = clock_states[s->home_arp.clock_status];
        unsigned bpm = s->home_arp.external_bpm;
        const char *clock = s->home_arp.clock_master_valid ?
            (s->home_arp.clock_master == MIDI_INPUT_USB ? "USB" : "TRS") : "EXT";
        if (bpm && bpm <= 9999u)
            snprintf(lines[1], UI_COLS, "%s %u %s", clock, bpm, status);
        else snprintf(lines[1], UI_COLS, "%s -- %s", clock, status);
    }
    bool glide_on = ui_arp_glide_mode(s, settings->glide_mode) == GLIDE_ALWAYS;
    unsigned ms = glide_display_ms(s, pot_ms);
    if (settings->rate_mode == GLIDE_RATE_CONSTANT)
        snprintf(lines[2], UI_COLS, "%-6s%4ums/oct", glide_on ? "G ON" : "G OFF", ms);
    else snprintf(lines[2], UI_COLS, "%-10s%4ums", glide_on ? "GLIDE ON" : "GLIDE OFF", ms);
}

static void render_arp_page(ui_t *s, const ui_settings_t *settings, uint32_t pot_ms,
                            char lines[UI_ROWS][UI_COLS])
{
    unsigned selected_row;
    unsigned page = arp_selected_page(s, &selected_row);
    if (page == ARP_PAGE_BASIC) render_arp_overview(s, settings, pot_ms, lines);
    const ui_home_item_t *items = arp_page_items(s, page);
    for (unsigned row = 0; row < UI_HOME_BODY_ROWS; ++row) {
        char *line = lines[row + 1];
        ui_home_item_t item = items[row];
        if (item == UI_HOME_ITEM_NONE) continue;
        if (item == UI_HOME_ITEM_MENU) {
            snprintf(line, UI_COLS, "SETTINGS");
            continue;
        }

        ui_field_t f = home_edit_field(item);
        uint32_t v = s->screen == UI_EDIT && s->home_edit == item ?
            s->candidate : value(s, settings, f);
        switch (f) {
        case FIELD_ARP_MODE:
            snprintf(line, UI_COLS, "1FINGER:%s%s", v == ARP_MODE_DIATONIC ? "" : " ",
                     one_finger_modes[v]);
            break;
        case FIELD_ARP_PATTERN: snprintf(line, UI_COLS, "ORDER: %s", patterns[v]); break;
        case FIELD_ARP_RATE: snprintf(line, UI_COLS, "STEP: %s", arp_rates[v]); break;
        case FIELD_OCTAVE: snprintf(line, UI_COLS, "OCTAVE: %u", (unsigned)(uint8_t)v + 1u); break;
        case FIELD_CHORD_TYPE: snprintf(line, UI_COLS, "CHORD: %s", arp_chords[v]); break;
        case FIELD_KEY: snprintf(line, UI_COLS, "KEY: %s", arp_keys[v]); break;
        case FIELD_RHYTHM:
            snprintf(line, UI_COLS, "RHYTHM: %.8s", rhythm_preset((rhythm_id_t)v)->name);
            break;
        case FIELD_GATE_LENGTH:
            snprintf(line, UI_COLS, "GATE LEN: %u%%", ((unsigned)(uint8_t)v + 1u) * ARP_GATE_LENGTH_STEP);
            break;
        case FIELD_CLOCK: snprintf(line, UI_COLS, "CLOCK: %s", clock_sources[v]); break;
        case FIELD_SCALE:
            snprintf(line, UI_COLS, "SCALE: %s", v == ARP_SCALE_MAJOR ? "MAJOR" : "NAT MIN");
            break;
        case FIELD_VOICING: snprintf(line, UI_COLS, "CHORD NOTES: %u", (unsigned)(uint8_t)v + 3u); break;
        case FIELD_ACCENT_MODE:
            snprintf(line, UI_COLS, "%s: %s", v == ACCENT_SCALED ? "ACC MODE" : "ACCENT MODE",
                     accent_modes[v]);
            break;
        case FIELD_ACCENT_LEVEL:
            snprintf(line, UI_COLS, "%s:%u%%", v * ACCENT_LEVEL_STEP == 100u ?
                     "ACCENT LVL" : "ACCENT LEVEL", (unsigned)(uint8_t)v * ACCENT_LEVEL_STEP);
            break;
        default: break;
        }
    }
    if (page == ARP_PAGE_BASIC && s->home_status == UI_HOME_PANIC)
        snprintf(lines[3], UI_COLS, "PANIC: STOPPED");
}

void ui_render(ui_t *s, const ui_settings_t *settings, bool legato, uint32_t pot_ms,
    int last_note, uint8_t mod_value, char lines[UI_ROWS][UI_COLS])
{
    ui_settings_t valid = ui_settings_validate(*settings);
    const ui_settings_t *v = &valid;
    if (s->home_time.rate_mode != v->rate_mode) s->home_time.valid = false;
    s->home_time.rate_mode = v->rate_mode;
    memset(lines, 0, UI_ROWS * UI_COLS);
    if (!ui_home_visible(s) || (!basic_home(s) && !arp_overview(s))) s->basic_glide.valid = false;
    if (ui_home_visible(s)) {
        static const char *const home_curves[] = {"LINEAR", "FAST", "SLOW"};
        snprintf(lines[0], UI_COLS, "%s CH%02hhu",
                 v->midi_input == MIDI_INPUT_MERGE ? "MERGE" : v->midi_input == MIDI_INPUT_USB ? "USB" : "TRS",
                 (uint8_t)v->midi.channel);
        if (basic_home(s)) {
            if (s->home_status != UI_HOME_NORMAL)
                snprintf(lines[1], UI_COLS, "%s", s->home_status == UI_HOME_PANIC ?
                         "PANIC: STOPPED" : "RAM DEBUG TIME");
            else
                snprintf(lines[1], UI_COLS, "GATE: %s", legato ? "LEGATO" : "RETRIGGER");
            render_glide(s, v->glide_mode, v->rate_mode, pot_ms, lines[2]);
            return;
        }
        if (arp_overview(s)) {
            render_arp_page(s, v, pot_ms, lines);
            return;
        }
        ui_home_item_t items[UI_ROWS];
        unsigned count = home_items(s, items);
        for (unsigned i = 0; i < count; ++i) {
            char *line = lines[i + 1];
            switch (items[i]) {
            case UI_HOME_ITEM_STATUS:
                snprintf(line, UI_COLS, "%s",
                         s->home_status == UI_HOME_PANIC ? "PANIC: STOPPED" : "RAM DEBUG TIME");
                break;
            case UI_HOME_ITEM_ARP:
                snprintf(line, UI_COLS, "ARP: %s", s->home_arp.enabled ? "ON" : "OFF");
                break;
            case UI_HOME_ITEM_PATTERN: {
                const char *pattern = patterns[s->home_arp.pattern];
                /* 長いPattern名も大フォントの16文字幅に収める。 */
                if (strlen(pattern) <= (s->home_arp.mode == ARP_MODE_DIATONIC ? 5u : 7u)) {
                    snprintf(line, UI_COLS, "%s / %s", arp_modes[s->home_arp.mode], pattern);
                } else {
                    snprintf(line, UI_COLS, "PAT: %.11s", pattern);
                }
                break;
            }
            case UI_HOME_ITEM_BPM:
                if (s->home_arp.clock_source == ARP_CLOCK_INTERNAL)
                    snprintf(line, UI_COLS, "BPM: %u", (unsigned)s->home_arp.bpm);
                else if (s->home_arp.external_bpm)
                    snprintf(line, UI_COLS, "BPM: %u %s", s->home_arp.external_bpm,
                             clock_states[s->home_arp.clock_status]);
                else
                    snprintf(line, UI_COLS, "BPM: -- %s", clock_states[s->home_arp.clock_status]);
                break;
            case UI_HOME_ITEM_RATE:
                snprintf(line, UI_COLS, "RATE: %s", arp_rates[s->home_arp.rate]);
                break;
            case UI_HOME_ITEM_MODE:
                snprintf(line, UI_COLS, "MODE: %s", arp_modes[s->home_arp.mode]);
                break;
            case UI_HOME_ITEM_CHORD:
                snprintf(line, UI_COLS, "CHORD: %s", arp_chords[s->home_arp.chord]);
                break;
            case UI_HOME_ITEM_KEY:
                snprintf(line, UI_COLS, "KEY: %s", arp_keys[s->home_arp.diatonic.key]);
                break;
            case UI_HOME_ITEM_SCALE:
                snprintf(line, UI_COLS, "SCALE: %s",
                         s->home_arp.diatonic.scale == ARP_SCALE_MAJOR ? "MAJOR" : "NAT MIN");
                break;
            case UI_HOME_ITEM_VOICING:
                snprintf(line, UI_COLS, "VOICING: %u", (unsigned)s->home_arp.diatonic.voicing + 3u);
                break;
            case UI_HOME_ITEM_OOS:
                snprintf(line, UI_COLS, "OOS: %s", arp_outside[s->home_arp.diatonic.outside]);
                break;
            case UI_HOME_ITEM_RHYTHM:
                snprintf(line, UI_COLS, "RHYTHM: %s", rhythm_preset(s->home_arp.rhythm)->name);
                break;
            case UI_HOME_ITEM_OCTAVE:
                snprintf(line, UI_COLS, "OCTAVE: %u", (unsigned)s->home_arp.octaves);
                break;
            case UI_HOME_ITEM_GATE_LENGTH:
                snprintf(line, UI_COLS, "GATE LEN: %u%%", (unsigned)s->home_arp.gate_length);
                break;
            case UI_HOME_ITEM_HOLD:
                snprintf(line, UI_COLS, "HOLD: %s", s->home_arp.hold ? "ON" : "OFF");
                break;
            case UI_HOME_ITEM_CLOCK:
                snprintf(line, UI_COLS, "CLOCK: %s", clock_sources[s->home_arp.clock_source]);
                break;
            case UI_HOME_ITEM_ACCENT_MODE:
                snprintf(line, UI_COLS, "ACC MODE: %s", accent_modes[s->home_arp.accent_mode]);
                break;
            case UI_HOME_ITEM_ACCENT_LEVEL:
                snprintf(line, UI_COLS, "ACC LEVEL: %u%%", (unsigned)s->home_arp.accent_level);
                break;
            case UI_HOME_ITEM_MENU:
                snprintf(line, UI_COLS, "MENU");
                break;
            case UI_HOME_ITEM_NOTE:
                if (last_note < 0 || last_note > 127) {
                    snprintf(line, UI_COLS, "NOTE: -- MOD:%3u", (unsigned)mod_value);
                } else {
                    snprintf(line, UI_COLS, "NOTE:%3u MOD:%3u", (unsigned)last_note, (unsigned)mod_value);
                }
                break;
            case UI_HOME_ITEM_GLIDE_GATE:
                if (s->home_arp.enabled) {
                    static const char *const modes[] = {"OFF", "ALWAYS", "LEGATO"};
                    snprintf(line, UI_COLS, "GLD: %s", modes[ui_arp_glide_mode(s, v->glide_mode)]);
                } else {
                    format_glide_gate(line, v->glide_mode, legato);
                }
                break;
            case UI_HOME_ITEM_GLIDE_TIME:
                /* 現在の表示値を基準に、+6以上または-7以下で最新値へ切り替える。 */
                if (!s->home_time.valid || pot_ms >= s->home_time.ms + 6u ||
                    pot_ms + 6u < s->home_time.ms) {
                    s->home_time.ms = ((unsigned)pot_ms + 5u) / 10u * 10u;
                    s->home_time.valid = true;
                }
                snprintf(line, UI_COLS, v->rate_mode ? "RATE:%4u MS/OCT" : "TIME: %4u MS",
                         s->home_time.ms);
                break;
            case UI_HOME_ITEM_CURVE:
                snprintf(line, UI_COLS, "CURVE: %s", v->rate_mode ? "N/A" : home_curves[v->curve]);
                break;
            case UI_HOME_ITEM_NONE:
            case UI_HOME_ITEM_PAGE_MODE:
                break;
            }
        }
    } else if (s->screen == UI_EDIT) {
        ui_field_t f = field(s);
        snprintf(lines[0], UI_COLS, "EDIT SETTING");
        snprintf(lines[1], UI_COLS, "%s",
                 f == FIELD_GLIDE_CURVE && v->rate_mode == GLIDE_RATE_CONSTANT ?
                 "CURVE (RATE N/A)" : labels[f]);
        if (f == FIELD_GLIDE_RATE || f == FIELD_GLIDE_CURVE) {
            format_glide_gate(lines[2],
                s->home_arp.enabled ? ui_arp_glide_mode(s, v->glide_mode) : v->glide_mode, legato);
        }
        format_value(lines[3], f, s->candidate);
    } else if (s->screen == UI_RESET_CONFIRM) {
        snprintf(lines[0], UI_COLS, "RESET SETTINGS");
        snprintf(lines[1], UI_COLS, "RESET DEFAULTS?");
        snprintf(lines[2], UI_COLS, "ENTER: RESET");
        snprintf(lines[3], UI_COLS, "BACK: CANCEL");
    } else if (s->screen == UI_PRESET_SELECT) {
        bool used = (s->preset_used & (1u << (s->preset_slot - 1u))) != 0;
        snprintf(lines[0], UI_COLS, "%s PRESET", s->preset_saving ? "SAVE" : "LOAD");
        snprintf(lines[1], UI_COLS, "< PRESET %u >", (unsigned)s->preset_slot);
        snprintf(lines[2], UI_COLS, "%s", s->preset_catalog_error ? "DATA ERROR" : used ? "SAVED" : "EMPTY");
        snprintf(lines[3], UI_COLS, "ENTER: %s", s->preset_saving ? "SAVE" : "LOAD");
    } else if (s->screen == UI_PRESET_OVERWRITE) {
        snprintf(lines[0], UI_COLS, "OVERWRITE?");
        snprintf(lines[1], UI_COLS, "PRESET %u", (unsigned)s->preset_slot);
        snprintf(lines[2], UI_COLS, "ENTER: SAVE");
        snprintf(lines[3], UI_COLS, "BACK: CANCEL");
    } else if (s->screen == UI_PRESET_RESULT) {
        static const char *const messages[] = {
            [PRESET_EMPTY] = "EMPTY",
            [PRESET_BUSY] = "STOP PLAYING",
            [PRESET_INVALID] = "INVALID DATA",
            [PRESET_RHYTHM_MISSING] = "RHYTHM MISSING",
            [PRESET_UNSUPPORTED] = "UNSUPPORTED",
            [PRESET_CORRUPT] = "DATA CORRUPT",
            [PRESET_IO_ERROR] = "SAVE FAILED"
        };
        const char *message = s->preset_result == PRESET_OK ?
            (s->preset_saving ? "SAVED" : "LOADED") : messages[s->preset_result];
        snprintf(lines[0], UI_COLS, "PRESET %u", (unsigned)s->preset_slot);
        snprintf(lines[1], UI_COLS, "%s", message);
        snprintf(lines[3], UI_COLS, "ENTER / BACK");
    } else if (s->screen == UI_STORAGE_RESULT) {
        static const char *const results[] = {
            "STOP PLAYING", "SAVE FAILED", "SETTINGS SAVED", "DEFAULTS SAVED"
        };
        snprintf(lines[0], UI_COLS, "SETTINGS");
        snprintf(lines[1], UI_COLS, "%s", results[s->storage_result]);
        snprintf(lines[3], UI_COLS, "ENTER / BACK");
    } else {
        snprintf(lines[0], UI_COLS, "SETTINGS");
        for (unsigned row = 0; row < UI_MENU_VISIBLE_ITEMS; ++row) {
            unsigned i = s->menu_first + row;
            if (i < menu_count(s))
                snprintf(lines[row + 1], UI_COLS, "%c%s", i == s->selected ? '>' : ' ', labels[menu_item(s, i)]);
        }
        ui_field_t item = field(s);
        if (item < MENU_SAVE) {
            format_value(lines[3], item, value(s, v, item));
        }
    }
}

bool ui_scroll_active(const ui_t *s)
{
    return s->screen == UI_HOME && s->home_px != s->home_first * UI_HOME_LINE_PX;
}

void ui_scroll_advance(ui_t *s)
{
    unsigned target = s->home_first * UI_HOME_LINE_PX;
    if (s->screen == UI_HOME && s->home_px < target) ++s->home_px;
    if (s->screen == UI_HOME && s->home_px > target) --s->home_px;
}
