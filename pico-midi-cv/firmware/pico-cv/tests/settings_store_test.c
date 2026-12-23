/* Flashの消去・書き込み失敗と途中電源断を模擬する。 */
#include <assert.h>
#include <string.h>

#include "note_manager.h"
#include "note_playback.h"
#include "settings_store.h"

#define PAGE_WORDS (SETTINGS_PAGE_SIZE / sizeof(uint32_t))

typedef enum { WRITE_OK, ERASE_TORN, DATA_TORN, EXTENSION_TORN, MARKER_TORN } fault_t;
typedef struct {
    uint32_t pages[SETTINGS_SLOT_COUNT][2][PAGE_WORDS];
    fault_t fault;
    unsigned erase_count;
} fake_flash_t;

static void read_page(void *context, unsigned slot, unsigned page, uint32_t *data)
{
    fake_flash_t *flash = context;
    memcpy(data, flash->pages[slot][page], SETTINGS_PAGE_SIZE);
}

static bool erase_slot(void *context, unsigned slot)
{
    fake_flash_t *flash = context;
    ++flash->erase_count;
    if (flash->fault == ERASE_TORN) {
        flash->pages[slot][0][0] = UINT32_MAX;
        return false;
    }
    memset(flash->pages[slot], 0xff, sizeof(flash->pages[slot]));
    return true;
}

static void program_page(void *context, unsigned slot, unsigned page, const uint32_t *data)
{
    fake_flash_t *flash = context;
    if (page == 0 && flash->fault == DATA_TORN) {
        flash->pages[slot][page][0] &= data[0];
        return;
    }
    if (page == 0 && flash->fault == EXTENSION_TORN) {
        /* 旧設定と旧CRC、拡張タグだけが書けた状態で中断する。 */
        for (unsigned i = 0; i < 15; ++i) flash->pages[slot][page][i] &= data[i];
        return;
    }
    if (page == 1 && flash->fault == MARKER_TORN) {
        flash->pages[slot][page][0] &= data[0] | 0xffff0000u;
        return;
    }
    for (unsigned i = 0; i < PAGE_WORDS; ++i) flash->pages[slot][page][i] &= data[i];
}

static void assert_settings(saved_settings_t a, saved_settings_t b)
{
    assert(a.gate_mode == b.gate_mode);
    assert(a.ui.glide_bar == b.ui.glide_bar);
    assert(a.ui.midi_input == b.ui.midi_input);
    assert(a.ui.midi.channel == b.ui.midi.channel && a.ui.midi.bend_range == b.ui.midi.bend_range);
    assert(a.ui.midi.assign_source == b.ui.midi.assign_source && a.ui.midi.assign_cc == b.ui.midi.assign_cc);
    assert(a.ui.glide_mode == b.ui.glide_mode && a.ui.rate_mode == b.ui.rate_mode);
    assert(a.ui.curve == b.ui.curve && a.ui.pot_mapping == b.ui.pot_mapping);
    assert(a.ui.retrigger_us == b.ui.retrigger_us && a.ui.assign_smooth == b.ui.assign_smooth);
}

/* 旧版の先頭14ワードを独立に検証し、拡張を持たない旧版の再保存を模擬する。 */
static uint32_t legacy_crc(const uint32_t *page)
{
    uint32_t crc = UINT32_MAX;
    for (unsigned i = 0; i < 13; ++i) {
        crc ^= page[i];
        for (unsigned bit = 0; bit < 32; ++bit) {
            crc = (crc & 1u) ? (crc >> 1) ^ 0xedb88320u : crc >> 1;
        }
    }
    return ~crc;
}

static void test_legacy_and_extension(const fake_flash_t *saved, saved_settings_t expected)
{
    fake_flash_t flash = *saved;
    settings_store_t store = {&flash, read_page, erase_slot, program_page};
    uint32_t *page = flash.pages[0][0];
    assert(page[0] == 0x50435601u && page[13] == legacy_crc(page));
    assert(flash.pages[0][1][0] == 0x5a174c3bu);
    assert_settings(settings_load(&store), expected);

    page[16] ^= 1u;
    expected.ui.midi_input = MIDI_INPUT_TRS;
    assert_settings(settings_load(&store), expected);
    page[16] ^= 1u;

    assert(page[10] == GLIDE_POT_MAPPING_QUADRATIC);
    assert(page[18] == GLIDE_POT_MAPPING_CUBIC && page[19] == UI_GLIDE_BAR_POSITION);
    expected.ui.midi_input = MIDI_INPUT_USB;
    expected.ui.pot_mapping = GLIDE_POT_MAPPING_QUADRATIC;
    expected.ui.glide_bar = UI_GLIDE_BAR_VALUE;
    for (unsigned word = 17; word <= 20; ++word) {
        page[word] ^= 1u;
        assert_settings(settings_load(&store), expected);
        page[word] ^= 1u;
    }
    fake_flash_t previous_release = flash;
    memset(&previous_release.pages[0][0][17], 0xff, 4 * sizeof(*page));
    settings_store_t legacy_store = {&previous_release, read_page, erase_slot, program_page};
    assert_settings(settings_load(&legacy_store), expected);

    memcpy(flash.pages[1][0], page, 14 * sizeof(*page));
    flash.pages[1][0][1] = page[1] + 1u;
    flash.pages[1][0][3] = 12u;
    flash.pages[1][0][13] = legacy_crc(flash.pages[1][0]);
    flash.pages[1][1][0] = 0x5a174c3bu;
    expected.ui.midi.channel = 12u;
    expected.ui.midi_input = MIDI_INPUT_TRS;
    assert_settings(settings_load(&store), expected);

    /* 他レコードの有効な拡張を持ち込んでも、連番と設定が異なれば受理しない。 */
    memcpy(&flash.pages[1][0][14], &page[14], 7 * sizeof(*page));
    assert_settings(settings_load(&store), expected);

    /* 最大連番の旧レコードに続く保存は0に周回する。 */
    flash.pages[1][0][1] = UINT32_MAX;
    flash.pages[1][0][13] = legacy_crc(flash.pages[1][0]);
    flash.pages[0][1][0] = UINT32_MAX;
    assert_settings(settings_load(&store), expected);
    saved_settings_t next = expected;
    next.ui.pot_mapping = GLIDE_POT_MAPPING_CUBIC;
    next.ui.glide_bar = UI_GLIDE_BAR_POSITION;
    ui_t ui = {.storage_request = UI_STORAGE_SAVE};
    assert(!settings_handle_request(&store, &ui, true, &next));
    assert(ui.storage_result == UI_STORAGE_SAVED && flash.pages[0][0][1] == 0);
    assert_settings(settings_load(&store), next);
}

/* 停止判定は製品と共通。受信残りは実機のFIFOに代えて注入する。 */
static void request_save(const settings_store_t *store, const note_output_t *notes,
                         bool selected_input_pending, ui_t *ui, saved_settings_t *current)
{
    bool stopped = note_playback_is_stopped(notes);
    ui->storage_request = UI_STORAGE_SAVE;
    assert(!settings_handle_request(store, ui, stopped && !selected_input_pending, current));
}

static void test_save_inhibition(void)
{
    fake_flash_t flash = {0};
    memset(flash.pages, 0xff, sizeof(flash.pages));
    settings_store_t store = {&flash, read_page, erase_slot, program_page};
    saved_settings_t current = settings_defaults();
    current.ui.midi.channel = 3;
    ui_t ui;
    ui_init(&ui);
    note_output_t notes;
    const pitch_cv_config_t pitch = {36, 2.0f, 0.0f, 5.0f};
    note_playback_init(&notes, &pitch);

    note_playback_on(&notes, 60, NOTE_OUTPUT_RETRIGGER, 5000, 0);
    assert(notes.gate_high);
    request_save(&store, &notes, false, &ui, &current);
    assert(ui.storage_result == UI_STORAGE_STOP && flash.erase_count == 0);

    note_playback_on(&notes, 72, NOTE_OUTPUT_RETRIGGER, 5000, 1000);
    assert(notes.pending && !notes.gate_high);
    request_save(&store, &notes, false, &ui, &current);
    assert(ui.storage_result == UI_STORAGE_STOP && flash.erase_count == 0);

    note_playback_off(&notes, 72, 8192);
    note_playback_off(&notes, 60, 8192);
    assert(!notes.pending && !notes.gate_high && !note_manager_has_active_notes());
    request_save(&store, &notes, true, &ui, &current);
    assert(ui.storage_result == UI_STORAGE_STOP && flash.erase_count == 0);
    assert_settings(settings_load(&store), settings_defaults());

    /* 押鍵・Gate・予約がなくても、共通再生が動作中なら書き込まない。 */
    assert(note_output_select_pitch(&notes, 60, false, GLIDE_OFF, 0,
        GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 8192, 2000).code == 2000);
    assert(!note_manager_has_active_notes() && !notes.gate_high && !notes.pending);
    assert(note_output_is_playing(&notes));
    request_save(&store, &notes, false, &ui, &current);
    assert(ui.storage_result == UI_STORAGE_STOP && flash.erase_count == 0);
    note_output_stop(&notes, 8192);

    request_save(&store, &notes, false, &ui, &current);
    assert(ui.storage_result == UI_STORAGE_SAVED && flash.erase_count == 1);
    assert_settings(settings_load(&store), current);
}

int main(void)
{
    test_save_inhibition();
    fake_flash_t flash = {0};
    memset(flash.pages, 0xff, sizeof(flash.pages));
    settings_store_t store = {&flash, read_page, erase_slot, program_page};
    saved_settings_t defaults = settings_defaults();
    assert(defaults.gate_mode == NOTE_OUTPUT_LEGATO && defaults.ui.midi_input == MIDI_INPUT_MERGE);
    assert(defaults.ui.glide_mode == GLIDE_LEGATO_ONLY && defaults.ui.rate_mode == GLIDE_TIME_CONSTANT);
    assert_settings(settings_load(&store), defaults);

    saved_settings_t custom = {
        {{7u, 16u, ASSIGN_VELOCITY, 112u}, GLIDE_ALWAYS, GLIDE_RATE_CONSTANT,
         GLIDE_CURVE_SLOW_START, 6400u, GLIDE_POT_MAPPING_CUBIC, ASSIGN_IIR_100_MS, MIDI_INPUT_USB, UI_GLIDE_BAR_POSITION},
        NOTE_OUTPUT_RETRIGGER,
    };
    saved_settings_t current = custom;
    ui_t ui;
    ui_init(&ui);
    ui_step(&ui, (ui_event_t){.enter = true}, &current.ui);
    for (unsigned i = 0; i < 13; ++i) ui_step(&ui, (ui_event_t){.rotation = 1}, &current.ui);
    ui_step(&ui, (ui_event_t){.enter = true}, &current.ui);
    assert(ui.screen == UI_STORAGE_RESULT && ui.storage_result == UI_STORAGE_STOP);
    assert(flash.erase_count == 0);
    ui_step(&ui, (ui_event_t){.back = true}, &current.ui);
    ui.stopped = true;
    ui_step(&ui, (ui_event_t){.enter = true}, &current.ui);
    assert(ui.storage_request == UI_STORAGE_SAVE);
    assert(!settings_handle_request(&store, &ui, true, &current));
    assert(ui.storage_result == UI_STORAGE_SAVED);
    assert_settings(settings_load(&store), custom);
    test_legacy_and_extension(&flash, custom);

    flash.pages[0][0][3] ^= 1u;
    assert_settings(settings_load(&store), defaults);
    flash.pages[0][0][3] ^= 1u;
    current.ui.midi.channel = 12u;
    ui.storage_request = UI_STORAGE_SAVE;
    settings_handle_request(&store, &ui, true, &current);
    saved_settings_t latest = current;
    assert_settings(settings_load(&store), latest);
    flash.pages[1][0][3] ^= 1u;
    assert_settings(settings_load(&store), custom);
    flash.pages[1][0][3] ^= 1u;

    ui_step(&ui, (ui_event_t){.back = true}, &current.ui);
    ui_step(&ui, (ui_event_t){.rotation = 1, .enter = true}, &current.ui);
    assert(ui.screen == UI_RESET_CONFIRM);
    ui_step(&ui, (ui_event_t){.back = true}, &current.ui);
    assert(ui.screen == UI_MENU && ui.storage_request == UI_STORAGE_NONE);
    assert(!settings_handle_request(&store, &ui, true, &current));
    assert(flash.erase_count == 2);
    assert_settings(current, latest);
    assert_settings(settings_load(&store), latest);

    ui_step(&ui, (ui_event_t){.enter = true}, &current.ui);
    ui_step(&ui, (ui_event_t){.enter = true}, &current.ui);
    assert(ui.storage_request == UI_STORAGE_RESET);
    assert(!settings_handle_request(&store, &ui, false, &current));
    assert(ui.storage_result == UI_STORAGE_STOP && flash.erase_count == 2);

    for (fault_t fault = ERASE_TORN; fault <= MARKER_TORN; ++fault) {
        flash.fault = fault;
        ui.storage_request = UI_STORAGE_RESET;
        assert(!settings_handle_request(&store, &ui, true, &current));
        assert(ui.storage_result == UI_STORAGE_FAILED);
        assert_settings(current, latest);
        /* 起動時と同じ読み出しで、RAM状態なしに前回値を選べる。 */
        assert_settings(settings_load(&store), latest);
    }
    flash.fault = WRITE_OK;
    ui_step(&ui, (ui_event_t){.back = true}, &current.ui);
    ui_step(&ui, (ui_event_t){.enter = true}, &current.ui);
    ui_step(&ui, (ui_event_t){.enter = true}, &current.ui);
    assert(settings_handle_request(&store, &ui, true, &current));
    assert(ui.storage_result == UI_STORAGE_RESET_DONE);
    assert_settings(current, defaults);
    assert_settings(settings_load(&store), defaults);
    current.ui.midi_input = MIDI_INPUT_MERGE;
    ui.storage_request = UI_STORAGE_SAVE;
    assert(!settings_handle_request(&store, &ui, true, &current));
    assert(ui.storage_result == UI_STORAGE_SAVED);
    assert_settings(settings_load(&store), current);
    return 0;
}
