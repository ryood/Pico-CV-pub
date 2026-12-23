/* PRESETの形式、電源断復旧と既存SETTINGSの共存を模擬Flashで検証する。 */
#include <assert.h>
#include <string.h>

#include "preset_playback.h"
#include "note_manager.h"
#include "settings_store.h"

enum { DATA_LENGTH = 544, COMMIT_PAGE = 3, SETTINGS_BANK = 2 };
_Static_assert(PRESET_FLASH_OFFSET + SETTINGS_BANK * PRESET_SECTOR_SIZE == 0x3FE000u,
               "Settings boundary");

typedef struct {
    uint8_t bytes[4][PRESET_SECTOR_SIZE];
    unsigned operations, fail_at, corrupt_at;
} fake_flash_t;

static void read_preset(void *context, unsigned bank, unsigned page, uint8_t *data)
{
    fake_flash_t *flash = context;
    assert(bank < SETTINGS_BANK && page < PRESET_SECTOR_SIZE / PRESET_PAGE_SIZE);
    memcpy(data, flash->bytes[bank] + page * PRESET_PAGE_SIZE, PRESET_PAGE_SIZE);
}

static bool erase_preset(void *context, unsigned bank)
{
    fake_flash_t *flash = context;
    assert(bank < SETTINGS_BANK);
    bool interrupted = ++flash->operations == flash->fail_at;
    memset(flash->bytes[bank], 0xff, interrupted ? 100u : PRESET_SECTOR_SIZE);
    return !interrupted;
}

static bool write_preset(void *context, unsigned bank, unsigned page, const uint8_t *data)
{
    fake_flash_t *flash = context;
    assert(bank < SETTINGS_BANK && page <= COMMIT_PAGE);
    unsigned operation = ++flash->operations;
    bool interrupted = operation == flash->fail_at;
    unsigned length = interrupted ? 2u : PRESET_PAGE_SIZE;
    uint8_t *destination = flash->bytes[bank] + page * PRESET_PAGE_SIZE;
    for (unsigned i = 0; i < length; ++i) destination[i] &= data[i];
    if (operation == flash->corrupt_at) destination[0] ^= 1u;
    return !interrupted;
}

static preset_store_t preset_store(fake_flash_t *flash)
{
    return (preset_store_t){flash, read_preset, erase_preset, write_preset};
}

static void read_settings(void *context, unsigned bank, unsigned page, uint32_t *data)
{
    fake_flash_t *flash = context;
    memcpy(data, flash->bytes[SETTINGS_BANK + bank] + page * PRESET_PAGE_SIZE, PRESET_PAGE_SIZE);
}

static bool erase_settings(void *context, unsigned bank)
{
    fake_flash_t *flash = context;
    memset(flash->bytes[SETTINGS_BANK + bank], 0xff, PRESET_SECTOR_SIZE);
    return true;
}

static void write_settings(void *context, unsigned bank, unsigned page, const uint32_t *data)
{
    fake_flash_t *flash = context;
    memcpy(flash->bytes[SETTINGS_BANK + bank] + page * PRESET_PAGE_SIZE, data, PRESET_PAGE_SIZE);
}

static void initialize(fake_flash_t *flash)
{
    memset(flash, 0, sizeof(*flash));
    memset(flash->bytes, 0xff, sizeof(flash->bytes));
}

static preset_t example(void)
{
    return (preset_t){
        .assign_source = ASSIGN_CC, .assign_cc = 74, .assign_smooth = ASSIGN_IIR_30_MS,
        .glide_mode = GLIDE_LEGATO_ONLY, .glide_rate_mode = GLIDE_RATE_CONSTANT,
        .glide_curve = GLIDE_CURVE_SLOW_START, .arp_glide_on = 1,
        .gate_mode = NOTE_OUTPUT_RETRIGGER, .retrigger_us = 0x1234,
        .arp_mode = ARP_MODE_DIATONIC, .chord_type = ARP_CHORD_COUNT - 1,
        .key = 11, .scale = ARP_SCALE_NATURAL_MINOR, .voicing = ARP_VOICING_SEVENTH,
        .out_of_scale = ARP_OOS_UP, .order = ARP_PATTERN_RANDOM,
        .step = ARP_RATE_THIRTY_SECOND, .octaves = 4, .gate_length = 75,
        .accent_mode = ACCENT_SCALED, .accent_level = 65, .rhythm_name = "STRAIGHT"
    };
}

static void put32(uint8_t *p, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(value >> (8u * i));
}

/* 生データを変更した後に、形式検証の対象となるCRCを再計算する。 */
static void renew_crc(uint8_t *data)
{
    put32(data + 20, 0);
    uint32_t crc = UINT32_MAX;
    for (unsigned i = 0; i < DATA_LENGTH; ++i) {
        crc ^= data[i];
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ ((crc & 1u) ? 0xedb88320u : 0u);
    }
    put32(data + 20, ~crc);
}

static void test_all_slots_and_settings(void)
{
    fake_flash_t flash;
    initialize(&flash);
    preset_store_t store = preset_store(&flash);
    settings_store_t settings_store = {&flash, read_settings, erase_settings, write_settings};
    saved_settings_t settings = settings_defaults();
    settings.ui.midi.channel = 12;
    settings.ui.midi_input = MIDI_INPUT_USB;
    ui_t ui = {.storage_request = UI_STORAGE_SAVE};
    assert(!settings_handle_request(&settings_store, &ui, true, &settings));
    assert(ui.storage_result == UI_STORAGE_SAVED);
    /* MIDI INPUT拡張導入前の有効なSETTINGSページにする。 */
    memset(flash.bytes[SETTINGS_BANK] + 14u * sizeof(uint32_t), 0xff, 3u * sizeof(uint32_t));
    uint8_t legacy[2][PRESET_SECTOR_SIZE];
    memcpy(legacy, flash.bytes + SETTINGS_BANK, sizeof(legacy));

    preset_t p = example();
    uint8_t used = 0xff;
    assert(preset_catalog(&store, &used) == PRESET_EMPTY && used == 0);
    preset_t loaded = {0};
    unsigned rhythm = 999;
    for (unsigned slot = 1; slot <= PRESET_SLOT_COUNT; ++slot)
        assert(preset_load(&store, slot, true, &loaded, &rhythm) == PRESET_EMPTY);
    assert(rhythm == 999);
    for (unsigned slot = 1; slot <= PRESET_SLOT_COUNT; ++slot) {
        p.key = (uint8_t)slot;
        if (slot == PRESET_SLOT_COUNT) memcpy(p.rhythm_name, "ACCENT 5", sizeof("ACCENT 5"));
        assert(preset_save(&store, slot, true, &p) == PRESET_OK);
        assert(preset_catalog(&store, &used) == PRESET_OK && used == (1u << slot) - 1u);
    }
    for (unsigned slot = 1; slot <= PRESET_SLOT_COUNT; ++slot) {
        assert(preset_load(&store, slot, true, &loaded, &rhythm) == PRESET_OK);
        unsigned expected_id = slot == PRESET_SLOT_COUNT ? RHYTHM_ACCENT_5 : RHYTHM_STRAIGHT;
        assert(loaded.key == slot && rhythm == expected_id);
        assert(loaded.retrigger_us == 0x1234 && loaded.arp_glide_on == 1);
        assert(strcmp(loaded.rhythm_name, rhythm_preset((rhythm_id_t)expected_id)->name) == 0);
        unsigned operations = flash.operations;
        /* 全項目の往復結果を元の固定長レコードと照合する。 */
        assert(preset_save(&store, slot, true, &loaded) == PRESET_OK);
        assert(flash.operations == operations);
    }
    assert(memcmp(legacy, flash.bytes + SETTINGS_BANK, sizeof(legacy)) == 0);
    saved_settings_t legacy_loaded = settings_load(&settings_store);
    assert(legacy_loaded.ui.midi.channel == 12 && legacy_loaded.ui.midi_input == MIDI_INPUT_TRS);
    uint8_t presets[2][PRESET_SECTOR_SIZE];
    memcpy(presets, flash.bytes, sizeof(presets));
    ui.storage_request = UI_STORAGE_RESET;
    assert(settings_handle_request(&settings_store, &ui, true, &settings));
    assert(ui.storage_result == UI_STORAGE_RESET_DONE);
    assert(memcmp(presets, flash.bytes, sizeof(presets)) == 0);
}

static void test_interruption(void)
{
    fake_flash_t initial;
    initialize(&initial);
    preset_store_t store = preset_store(&initial);
    preset_t old = example();
    preset_t previous = old;
    previous.key = 1;
    assert(preset_save(&store, 1, true, &previous) == PRESET_OK);
    assert(preset_save(&store, 1, true, &old) == PRESET_OK);

    preset_t changed = old;
    changed.key = 2;
    /* 消去、各データページ、完了印を個別に中断する。 */
    for (unsigned phase = 1; phase <= 5; ++phase) {
        fake_flash_t flash = initial;
        store = preset_store(&flash);
        flash.fail_at = flash.operations + phase;
        assert(preset_save(&store, 1, true, &changed) == PRESET_IO_ERROR);
        preset_t loaded;
        unsigned rhythm;
        assert(preset_load(&store, 1, true, &loaded, &rhythm) == PRESET_OK);
        assert(loaded.key == old.key);
        assert(preset_save(&store, 1, true, &changed) == PRESET_OK);
        assert(preset_load(&store, 1, true, &loaded, &rhythm) == PRESET_OK && loaded.key == changed.key);
    }
    fake_flash_t flash = initial;
    store = preset_store(&flash);
    flash.corrupt_at = flash.operations + 3;
    assert(preset_save(&store, 1, true, &changed) == PRESET_IO_ERROR);
    assert(flash.operations == flash.corrupt_at);
}

static void test_validation_and_generation(void)
{
    fake_flash_t flash;
    initialize(&flash);
    preset_store_t store = preset_store(&flash);
    preset_t p = example();
    unsigned rhythm = 999;
    assert(preset_save(&store, 1, false, &p) == PRESET_BUSY);
    assert(preset_load(&store, 1, false, &p, &rhythm) == PRESET_BUSY);
    assert(preset_save(&store, 0, true, &p) == PRESET_INVALID);
    assert(preset_load(&store, 9, true, &p, &rhythm) == PRESET_INVALID);
    assert(rhythm == 999 && flash.operations == 0);
    p.assign_cc = 120;
    assert(preset_save(&store, 1, true, &p) == PRESET_INVALID);
    p = example();
    p.gate_length = 76;
    assert(preset_save(&store, 1, true, &p) == PRESET_INVALID);
    p = example();
    p.retrigger_us = NOTE_OUTPUT_LOW_MAX_US + 1u;
    assert(preset_save(&store, 1, true, &p) == PRESET_INVALID);
    p = example();
    memcpy(p.rhythm_name, "REMOVED", sizeof("REMOVED"));
    assert(preset_save(&store, 1, true, &p) == PRESET_RHYTHM_MISSING);
    p = example();
    assert(preset_save(&store, 1, true, &p) == PRESET_OK);
    assert(flash.bytes[0][52] == 0x34 && flash.bytes[0][53] == 0x12);
    put32(flash.bytes[0] + 12, UINT32_MAX);
    renew_crc(flash.bytes[0]);
    p.key = 3;
    assert(preset_save(&store, 1, true, &p) == PRESET_OK);
    assert(flash.bytes[1][12] == 0 && flash.bytes[1][13] == 0 &&
           flash.bytes[1][14] == 0 && flash.bytes[1][15] == 0);
    preset_t loaded;
    assert(preset_load(&store, 1, true, &loaded, &rhythm) == PRESET_OK && loaded.key == 3);

    flash.bytes[1][40] ^= 1u;
    assert(preset_load(&store, 1, true, &loaded, &rhythm) == PRESET_OK && loaded.key == 11);
    flash.bytes[1][40] ^= 1u;
    uint8_t *record = flash.bytes[1] + 32;
    record[1] = 120;
    renew_crc(flash.bytes[1]);
    assert(preset_load(&store, 1, true, &loaded, &rhythm) == PRESET_INVALID && loaded.key == 11);
    record[1] = 74;
    memcpy(record + 24, "REMOVED", 8);
    renew_crc(flash.bytes[1]);
    assert(preset_load(&store, 1, true, &loaded, &rhythm) == PRESET_RHYTHM_MISSING && loaded.key == 11);

    put32(flash.bytes[1] + 4, 2);
    unsigned operations = flash.operations;
    assert(preset_load(&store, 1, true, &loaded, &rhythm) == PRESET_OK && loaded.key == 11);
    assert(preset_save(&store, 1, true, &p) == PRESET_UNSUPPORTED);
    assert(flash.operations == operations);
    flash.bytes[0][40] ^= 1u;
    assert(preset_load(&store, 1, true, &loaded, &rhythm) == PRESET_UNSUPPORTED);
}

typedef struct {
    unsigned checks;
    unsigned deny_at;
    unsigned stops;
    note_output_action_t stop;
} access_control_t;

static bool allow_access(void *context)
{
    access_control_t *control = context;
    return ++control->checks != control->deny_at;
}

static void record_stop(void *context, note_output_action_t action)
{
    access_control_t *control = context;
    ++control->stops;
    control->stop = action;
}

static void test_playback_request(void)
{
    fake_flash_t flash;
    initialize(&flash);
    preset_store_t store = preset_store(&flash);
    preset_t value = example();
    memcpy(value.rhythm_name, "ACCENT 5", sizeof("ACCENT 5"));
    assert(preset_save(&store, 1, true, &value) == PRESET_OK);

    note_manager_init();
    note_output_t output;
    const pitch_cv_config_t pitch = {0};
    note_output_init(&output, &pitch);
    arp_t arp;
    arp_init(&arp);
    ui_t ui;
    ui_init(&ui);
    ui_settings_t settings = settings_defaults().ui;
    settings.midi_input = MIDI_INPUT_USB;
    settings.midi.channel = 12;
    settings.midi.bend_range = 7;
    settings.pot_mapping = GLIDE_POT_MAPPING_CUBIC;
    settings.glide_bar = UI_GLIDE_BAR_POSITION;
    arp.bpm = 123;
    arp.clock_source = ARP_CLOCK_EXTERNAL;
    ui.home_arp.clock_source = ARP_CLOCK_EXTERNAL;
    ui_home_set_arp(&ui, false, arp.bpm);
    access_control_t access = {0};
    unsigned operations = flash.operations;

    ui.storage_request = UI_STORAGE_PRESET_LOAD;
    ui.preset_slot = 1;
    arp.hold = true;
    arp.slide_link = true;
    arp.accent = true;
    assert(preset_handle_request(&store, &ui, &settings, &arp, &output, 8192,
                                 allow_access, &access, record_stop));
    assert(ui.preset_result == PRESET_OK && ui.storage_request == UI_STORAGE_NONE);
    assert(!arp.hold && !arp.slide_link && !arp.accent && !arp.running);
    assert(!output.gate_high && !output.pending && !access.stop.gate_high);
    assert(settings.midi_input == MIDI_INPUT_USB && settings.midi.channel == 12 &&
           settings.midi.bend_range == 7 && settings.pot_mapping == GLIDE_POT_MAPPING_CUBIC);
    assert(settings.glide_bar == UI_GLIDE_BAR_POSITION);
    assert(!arp.enabled && !ui.home_arp.enabled && arp.clock_source == ARP_CLOCK_EXTERNAL &&
           ui.home_arp.clock_source == ARP_CLOCK_EXTERNAL && arp.bpm == 123 && ui.home_arp.bpm == 123);
    assert(ui.home_arp.rhythm == RHYTHM_ACCENT_5 && flash.operations == operations);

    /* 通常画面の更新がARP OFF中の復元値を消さない。 */
    ui_home_set_arp(&ui, false, arp.bpm);
    (void)arp_set_enabled(&arp, &output, true, 8192);
    ui_home_set_arp(&ui, true, arp.bpm);
    ui_show_arp_overview(&ui);
    assert(ui_arp_glide_mode(&ui, settings.glide_mode) == GLIDE_ALWAYS);
    assert(settings.glide_mode == GLIDE_LEGATO_ONLY);
    assert(!arp.running && !output.gate_high);
    (void)ui_step(&ui, (ui_event_t){.glide_pressed = true}, &settings);
    assert(ui_arp_glide_mode(&ui, settings.glide_mode) == GLIDE_OFF);

    /* ARP ON中の再LOADから再保存し、全項目の復元と取得を照合する。 */
    settings.midi_input = MIDI_INPUT_MERGE;
    ui.storage_request = UI_STORAGE_PRESET_LOAD;
    assert(preset_handle_request(&store, &ui, &settings, &arp, &output, 8192,
                                 allow_access, &access, record_stop));
    assert(arp.enabled && ui.home_arp.enabled && arp.clock_source == ARP_CLOCK_EXTERNAL);
    assert(settings.midi_input == MIDI_INPUT_MERGE);
    assert(!arp.running && !output.gate_high && !output.pending && flash.operations == operations);
    ui.storage_request = UI_STORAGE_PRESET_SAVE;
    assert(!preset_handle_request(&store, &ui, &settings, &arp, &output, 8192,
                                  allow_access, &access, record_stop));
    assert(ui.preset_result == PRESET_OK && flash.operations == operations);

    /* 保存準備中に停止条件が変わっても、消去を開始せず要求を消費する。 */
    ui.home_arp.accent_level = 80;
    access = (access_control_t){.deny_at = 2};
    ui.storage_request = UI_STORAGE_PRESET_SAVE;
    assert(!preset_handle_request(&store, &ui, &settings, &arp, &output, 8192,
                                  allow_access, &access, record_stop));
    assert(ui.preset_result == PRESET_BUSY && ui.storage_request == UI_STORAGE_NONE &&
           access.checks == 2 && flash.operations == operations);

    /* 停止通知・HOLD保持・Gate・発音予約・外部再開待ちを別々に拒否する。 */
    for (unsigned blocked = 0; blocked < 6; ++blocked) {
        access = (access_control_t){.deny_at = blocked == 0 ? 1u : 0u};
        arp.held_count = blocked == 1 ? 1 : 0;
        output.gate_high = blocked == 2;
        output.pending = blocked == 3;
        arp.external.candidate_valid = blocked == 4;
        arp.running = blocked == 5;
        ui.storage_request = UI_STORAGE_PRESET_LOAD;
        assert(!preset_handle_request(&store, &ui, &settings, &arp, &output, 8192,
                                      allow_access, &access, record_stop));
        assert(ui.preset_result == PRESET_BUSY && ui.home_arp.accent_level == 80);
    }
    arp_cancel(&arp);
    assert(!output.pending && !output.gate_high);
    ui.preset_slot = 2;
    ui.storage_request = UI_STORAGE_PRESET_LOAD;
    assert(!preset_handle_request(&store, &ui, &settings, &arp, &output, 8192,
                                  allow_access, &access, record_stop));
    assert(ui.preset_result == PRESET_EMPTY && ui.home_arp.accent_level == 80);
    ui.preset_slot = 1;
    memcpy(flash.bytes[0] + 56, "MISSING", 8);
    renew_crc(flash.bytes[0]);
    ui.storage_request = UI_STORAGE_PRESET_LOAD;
    assert(!preset_handle_request(&store, &ui, &settings, &arp, &output, 8192,
                                  allow_access, &access, record_stop));
    assert(ui.preset_result == PRESET_RHYTHM_MISSING && ui.home_arp.accent_level == 80);
    flash.bytes[0][40] ^= 1;
    ui.storage_request = UI_STORAGE_PRESET_LOAD;
    assert(!preset_handle_request(&store, &ui, &settings, &arp, &output, 8192,
                                  allow_access, &access, record_stop));
    assert(ui.preset_result == PRESET_CORRUPT && ui.home_arp.accent_level == 80);
    assert(flash.operations == operations);

    ui.storage_request = UI_STORAGE_PRESET_LOAD;
    (void)ui_step(&ui, (ui_event_t){.panic = true}, &settings);
    assert(ui.storage_request == UI_STORAGE_NONE);
}

static void held_phrase(arp_t *arp, note_output_t *output, ui_t *ui)
{
    arp->hold = true;
    arp->held_count = 1;
    arp->held_notes[0] = 60;
    arp->running = true;
    arp->slide_link = true;
    arp->accent = true;
    arp->external.candidate_valid = true;
    output->gate_high = true;
    output->pending = true;
    ui->home_arp.hold = true;
}

static void test_hold_preset(void)
{
    fake_flash_t flash;
    initialize(&flash);
    preset_store_t store = preset_store(&flash);
    note_manager_init();
    note_output_t output;
    const pitch_cv_config_t pitch = {0};
    note_output_init(&output, &pitch);
    arp_t arp;
    arp_init(&arp);
    (void)arp_set_enabled(&arp, &output, true, 8192);
    ui_t ui;
    ui_init(&ui);
    ui_home_set_arp(&ui, true, 120);
    ui_show_arp_overview(&ui);
    ui.preset_slot = 1;
    ui_settings_t settings = settings_defaults().ui;
    access_control_t access = {0};

    held_phrase(&arp, &output, &ui);
    assert(ui_home_arp_badge(&ui) == UI_ARP_BADGE_HOLD);
    ui.storage_request = UI_STORAGE_PRESET_SAVE;
    assert(!preset_handle_request(&store, &ui, &settings, &arp, &output, 8192,
                                  allow_access, &access, record_stop));
    assert(ui.preset_result == PRESET_OK && access.stops == 1 && access.stop.gate_changed);
    assert(!ui.home_arp.hold && ui_home_arp_badge(&ui) == UI_ARP_BADGE_ON);
    assert(!arp.hold && !arp.held_count && !arp.running && !arp.accent && !arp.slide_link &&
           !arp.external.candidate_valid && !output.gate_high && !output.pending);
    unsigned saved_operations = flash.operations;

    held_phrase(&arp, &output, &ui);
    ui.home_arp.accent_level = 80;
    ui.storage_request = UI_STORAGE_PRESET_LOAD;
    assert(preset_handle_request(&store, &ui, &settings, &arp, &output, 8192,
                                 allow_access, &access, record_stop));
    assert(ui.preset_result == PRESET_OK && ui.home_arp.accent_level == 25 && access.stops == 2);
    assert(!arp.running && !arp.hold && !output.gate_high && !output.pending);
    assert(flash.operations == saved_operations);

    held_phrase(&arp, &output, &ui);
    ui.home_arp.accent_level = 80;
    ui.preset_slot = 2;
    ui.storage_request = UI_STORAGE_PRESET_LOAD;
    assert(!preset_handle_request(&store, &ui, &settings, &arp, &output, 8192,
                                  allow_access, &access, record_stop));
    assert(ui.preset_result == PRESET_EMPTY && ui.home_arp.accent_level == 80 && arp.hold && output.gate_high);

    ui.preset_slot = 1;
    memcpy(flash.bytes[0] + 56, "MISSING", 8);
    renew_crc(flash.bytes[0]);
    ui.storage_request = UI_STORAGE_PRESET_LOAD;
    assert(!preset_handle_request(&store, &ui, &settings, &arp, &output, 8192,
                                  allow_access, &access, record_stop));
    assert(ui.preset_result == PRESET_RHYTHM_MISSING && ui.home_arp.accent_level == 80 &&
           arp.hold && ui.home_arp.hold && output.gate_high);

    ui.storage_request = UI_STORAGE_PRESET_SAVE;
    (void)note_manager_note_on(64);
    assert(!preset_handle_request(&store, &ui, &settings, &arp, &output, 8192,
                                  allow_access, &access, record_stop));
    assert(ui.preset_result == PRESET_BUSY && note_manager_has_active_notes() && arp.hold);
    note_manager_clear();

    access = (access_control_t){.deny_at = 2};
    ui.storage_request = UI_STORAGE_PRESET_SAVE;
    assert(!preset_handle_request(&store, &ui, &settings, &arp, &output, 8192,
                                  allow_access, &access, record_stop));
    assert(ui.preset_result == PRESET_BUSY && ui.storage_request == UI_STORAGE_NONE &&
           arp.hold && access.stops == 0 && flash.operations == saved_operations);

    access = (access_control_t){0};
    flash.fail_at = flash.operations + 1u;
    ui.storage_request = UI_STORAGE_PRESET_SAVE;
    assert(!preset_handle_request(&store, &ui, &settings, &arp, &output, 8192,
                                  allow_access, &access, record_stop));
    assert(ui.preset_result == PRESET_IO_ERROR && access.stops == 1);
    assert(!arp.running && !arp.hold && !ui.home_arp.hold && !output.gate_high && !output.pending);
    (void)arp_poll(&arp, &output, 8192, 1000000);
    assert(!output.gate_high && !output.pending && !arp.running);
}

int main(void)
{
    test_all_slots_and_settings();
    test_interruption();
    test_validation_and_generation();
    test_playback_request();
    test_hold_preset();
    return 0;
}
