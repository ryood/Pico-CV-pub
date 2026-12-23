/* 入力の揺れ、画面遷移、確定/取消とOLED分割転送をホスト検証する。 */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "note_playback.h"
#include "ui.h"
#include "ui_oled.h"
#include "../src/ui_font_7x12.h"

static ui_settings_t defaults(void)
{
    return (ui_settings_t){{2,1,ASSIGN_CC1,1}, GLIDE_OFF,GLIDE_TIME_CONSTANT,
                           UI_DEFAULT_GLIDE_CURVE,5000,UI_DEFAULT_POT_MAPPING,ASSIGN_IIR_OFF,MIDI_INPUT_TRS,UI_GLIDE_BAR_VALUE};
}

static bool event(ui_t *ui, ui_settings_t *s, int turn, bool enter, bool back)
{
    return ui_step(ui, (ui_event_t){.rotation = turn, .enter = enter, .back = back}, s);
}

static void test_navigation(void)
{
    ui_t ui;
    ui_init(&ui);
    ui_settings_t s = defaults();
    assert(!event(&ui, &s, 1, false, false) && ui.screen == UI_HOME);
    event(&ui, &s, 0, true, false);
    assert(ui.screen == UI_MENU && ui.selected == 0);
    event(&ui, &s, -1, false, false);
    assert(ui.selected == 0);
    event(&ui, &s, 0, true, false);
    assert(ui.screen == UI_EDIT && ui.candidate == 1);
    event(&ui, &s, 1, false, false);
    assert(ui.candidate == 2 && s.midi.channel == 1);
    event(&ui, &s, 0, false, true);
    assert(ui.screen == UI_MENU && s.midi.channel == 1);
    event(&ui, &s, 0, true, false);
    event(&ui, &s, 1, false, false);
    s.midi.assign_cc = 77; /* 編集中の別RAM設定を確定で消さない。 */
    assert(event(&ui, &s, 0, true, false));
    assert(s.midi.channel == 2 && s.midi.assign_cc == 77);
    event(&ui, &s, 0, false, true);
    assert(ui.screen == UI_HOME);
    event(&ui, &s, 0, true, false);
    for (unsigned i = 0; i < 11; ++i) event(&ui, &s, 1, false, false);
    event(&ui, &s, 0, true, false);
    event(&ui, &s, 1, false, false);
    assert(ui.candidate == 5100 && s.retrigger_us == 5000);
    assert(event(&ui, &s, 0, true, false) && s.retrigger_us == 5100);
    event(&ui, &s, 0, false, true);
    assert(ui.screen == UI_HOME);
    /* PANICはどの画面でも候補を破棄し、短押し/ENTERと重複しない。 */
    for (unsigned screen = UI_HOME; screen <= UI_STORAGE_RESULT; ++screen) {
        ui.screen = (ui_screen_t)screen;
        ui.selected = 1;
        ui.candidate = 1;
        assert(!ui_step(&ui, (ui_event_t){.panic=true,.back=true,.enter=true}, &s));
        assert(ui.screen == UI_HOME && s.pot_mapping == GLIDE_POT_MAPPING_QUADRATIC);
    }
}

static void test_values_and_render(void)
{
    const uint32_t minimum[] = {1,0,1,0,0,0,0,0,100,0};
    const uint32_t maximum[] = {16,MIDI_INPUT_MERGE,12,3,119,5,1,2,100000,GLIDE_POT_MAPPING_CUBIC};
    const unsigned positions[] = {0,1,2,3,4,5,6,7,11,8};
    for (unsigned f = 0; f < 10; ++f) {
        ui_settings_t s = defaults();
        ui_t ui = {.screen=UI_MENU,.selected=positions[f]};
        event(&ui, &s, 0, true, false);
        for (unsigned i = 0; i < 1100; ++i) event(&ui, &s, -1, false, false);
        assert(ui.candidate == minimum[f]);
        for (unsigned i = 0; i < 1100; ++i) event(&ui, &s, 1, false, false);
        assert(ui.candidate == maximum[f]);
        char lines[UI_ROWS][UI_COLS];
        ui_render(&ui, &s, true, 5000, -1, 0, lines);
        assert(lines[3][0] != '\0');
        for (unsigned row = 0; row < 4; ++row) assert(strlen(lines[row]) <= 16);
        assert(event(&ui, &s, 0, true, false));
        ui_settings_t valid = ui_settings_validate(s);
        assert(valid.midi.channel == s.midi.channel && valid.retrigger_us == s.retrigger_us);
    }
    ui_settings_t s = defaults();
    ui_t ui = {.screen=UI_EDIT,.selected=2,.candidate=1};
    const uint32_t ranges[] = {2,5,7,12,12};
    for (unsigned i = 0; i < 5; ++i) {
        event(&ui, &s, 1, false, false);
        assert(ui.candidate == ranges[i]);
    }
    ui = (ui_t){.screen=UI_EDIT,.selected=11,.candidate=9900};
    event(&ui, &s, 1, false, false);
    assert(ui.candidate==10000);
    event(&ui, &s, 1, false, false);
    assert(ui.candidate==11000);
    event(&ui, &s, -1, false, false);
    assert(ui.candidate==10000);
    event(&ui, &s, -1, false, false);
    assert(ui.candidate==9900);
    ui_init(&ui);
    char lines[UI_ROWS][UI_COLS];
    s.rate_mode = GLIDE_RATE_CONSTANT;
    ui_render(&ui, &s, true, 1234, -1, 0, lines);
    assert(strcmp(lines[0], "TRS CH01") == 0 && strcmp(lines[1], "NOTE: -- MOD:  0") == 0);
    assert(strstr(lines[3], "1230 MS/OCT") && strstr(lines[4], "N/A"));
    ui.screen = UI_EDIT; ui.selected = 7; ui.candidate = 2;
    ui_render(&ui, &s, true, 0, -1, 0, lines);
    assert(strcmp(lines[1], "CURVE (RATE N/A)") == 0);
    assert(strcmp(lines[2], "GLD OFF    LEGTO") == 0);
    assert(strcmp(lines[3], "SLOW START") == 0);
    s = (ui_settings_t){{999,99,99,999},99,99,99,0,99,99,(midi_input_source_t)99,99};
    s = ui_settings_validate(s);
    assert(s.midi.channel==1 && s.midi.bend_range==2 && s.midi.assign_cc==1);
    assert(s.midi.assign_source==ASSIGN_CC1 && s.glide_mode==0 && s.rate_mode==0);
    assert(s.curve==0 && s.retrigger_us==100 && s.pot_mapping==0 && s.assign_smooth==ASSIGN_IIR_OFF);
    assert(s.midi_input == MIDI_INPUT_TRS);
    s.retrigger_us=UINT32_MAX;
    assert(ui_settings_validate(s).retrigger_us==100000);
}

/* テスト用の省略形。描画自体は製品と同じ経路を使う。 */
static void ui_oled_screen(ui_oled_t *oled, char lines[UI_ROWS][UI_COLS], unsigned body_rows,
                           unsigned offset, unsigned selected_row, bool invert_header)
{
    ui_oled_screen_columns(oled, lines, body_rows, offset, selected_row, invert_header,
                           0, 16, UI_ARP_BADGE_NONE);
}

static void ui_oled_text(ui_oled_t *oled, char lines[UI_ROWS][UI_COLS], unsigned count)
{
    ui_oled_screen(oled, lines, count - 1, 0, 0, false);
}

static void assert_settings_screen(ui_t *ui, const ui_settings_t *settings,
                                   const char *title, const char *line2,
                                   const char *line3, const char *line4)
{
    char lines[UI_ROWS][UI_COLS];
    ui_render(ui, settings, true, 0, -1, 0, lines);
    assert(strcmp(lines[0], title) == 0);
    assert(strcmp(lines[1], line2) == 0);
    assert(strcmp(lines[2], line3) == 0);
    assert(strcmp(lines[3], line4) == 0);
    for (unsigned i = 0; i < UI_ROWS; ++i) {
        assert(strlen(lines[i]) <= 16);
        if (i >= 4) assert(lines[i][0] == '\0');
    }

    ui_oled_t oled, reference;
    ui_oled_init(&oled);
    ui_oled_init(&reference);
    ui_oled_screen(&oled, lines, 3, 0, 0, true);
    ui_oled_text(&reference, lines, 4);
    unsigned margin = (128u - (unsigned)strlen(title) * 8) / 2;
    assert(oled.start_line == 0);
    for (unsigned page = 0; page < 2; ++page) {
        for (unsigned x = 0; x < 128; ++x) {
            unsigned glyph = x >= margin ? reference.frame[page * 128 + x - margin] : 0;
            assert(oled.frame[page * 128 + x] == (glyph ^ 0xffu));
        }
    }
    assert(memcmp(oled.frame + 256, reference.frame + 256, 768) == 0);
}

static void test_settings_screens(void)
{
    ui_t ui;
    ui_init(&ui);
    ui_settings_t settings = defaults();
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, -1, false, false);
    assert_settings_screen(&ui, &settings, "SETTINGS", ">MIDI CHANNEL", " MIDI INPUT", "1");
    event(&ui, &settings, 1, false, false);
    assert_settings_screen(&ui, &settings, "SETTINGS", " MIDI CHANNEL", ">MIDI INPUT", "TRS");
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, false, false);
    assert_settings_screen(&ui, &settings, "EDIT SETTING", "MIDI INPUT", "", "USB");
    assert(settings.midi_input == MIDI_INPUT_TRS);
    assert(!event(&ui, &settings, 0, false, true));
    assert(settings.midi_input == MIDI_INPUT_TRS);
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, false, false);
    assert(event(&ui, &settings, 0, true, false));
    assert(settings.midi_input == MIDI_INPUT_USB);
    assert_settings_screen(&ui, &settings, "SETTINGS", " MIDI CHANNEL", ">MIDI INPUT", "USB");
    event(&ui, &settings, 1, false, false);
    assert_settings_screen(&ui, &settings, "SETTINGS", " MIDI INPUT", ">BEND RANGE", "2");
    event(&ui, &settings, 1, false, false);
    assert_settings_screen(&ui, &settings, "SETTINGS", " BEND RANGE", ">ASSIGN SOURCE", "CC1");
    event(&ui, &settings, -1, false, false);
    assert_settings_screen(&ui, &settings, "SETTINGS", ">BEND RANGE", " ASSIGN SOURCE", "2");
    event(&ui, &settings, -1, false, false);
    event(&ui, &settings, -1, false, false);
    assert_settings_screen(&ui, &settings, "SETTINGS", ">MIDI CHANNEL", " MIDI INPUT", "1");
    settings.rate_mode = GLIDE_RATE_CONSTANT;
    for (unsigned i = 0; i < 7; ++i) event(&ui, &settings, 1, false, false);
    assert_settings_screen(&ui, &settings, "SETTINGS", " GLIDE RATE MODE", ">GLIDE CURVE", "LINEAR");
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, false, false);
    assert_settings_screen(&ui, &settings, "EDIT SETTING", "CURVE (RATE N/A)", "GLD OFF    LEGTO", "FAST START");
    assert(!event(&ui, &settings, 0, false, true));
    assert_settings_screen(&ui, &settings, "SETTINGS", " GLIDE RATE MODE", ">GLIDE CURVE", "LINEAR");
    event(&ui, &settings, 1, false, false);
    assert_settings_screen(&ui, &settings, "SETTINGS", " GLIDE CURVE", ">POT MAPPING", "SQUARE");
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, -1, false, false);
    assert_settings_screen(&ui, &settings, "EDIT SETTING", "POT MAPPING", "", "LINEAR");
    assert(event(&ui, &settings, 0, true, false));
    assert_settings_screen(&ui, &settings, "SETTINGS", " GLIDE CURVE", ">POT MAPPING", "LINEAR");
    for (unsigned i = 0; i < 4; ++i) event(&ui, &settings, 1, false, false);
    assert_settings_screen(&ui, &settings, "SETTINGS", " RETRIGGER LOW", ">GLIDE BAR", "VALUE");
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, false, false);
    assert(settings.glide_bar == UI_GLIDE_BAR_VALUE);
    assert(event(&ui, &settings, 0, true, false) && settings.glide_bar == UI_GLIDE_BAR_POSITION);
    assert_settings_screen(&ui, &settings, "SETTINGS", " RETRIGGER LOW", ">GLIDE BAR", "POSITION");
    event(&ui, &settings, 1, false, false);
    assert_settings_screen(&ui, &settings, "SETTINGS", " GLIDE BAR", ">SAVE SETTINGS", "");
    event(&ui, &settings, 1, false, false);
    assert_settings_screen(&ui, &settings, "SETTINGS", " SAVE SETTINGS", ">RESET SETTINGS", "");
    ui.stopped = true;
    event(&ui, &settings, 0, true, false);
    assert_settings_screen(&ui, &settings, "RESET SETTINGS", "RESET DEFAULTS?", "ENTER: RESET", "BACK: CANCEL");
    event(&ui, &settings, 0, false, true);
    assert_settings_screen(&ui, &settings, "SETTINGS", " SAVE SETTINGS", ">RESET SETTINGS", "");
    assert(!ui_step(&ui, (ui_event_t){.panic = true, .enter = true}, &settings));
    assert(ui.screen == UI_HOME && ui.home_status == UI_HOME_PANIC);
}

static void test_assign_smooth_edit(void)
{
    static const char *const labels[] = {"OFF", "10 MS", "20 MS", "30 MS", "50 MS", "100 MS"};
    ui_t ui;
    ui_init(&ui);
    ui_settings_t settings = defaults();
    midi_control_t midi;
    midi_control_init(&midi);
    assert(ui_assign_smooth(&ui, &settings) == ASSIGN_IIR_OFF);

    event(&ui, &settings, 0, true, false);
    for (unsigned i = 0; i < 5; ++i) event(&ui, &settings, 1, false, false);
    assert_settings_screen(&ui, &settings, "SETTINGS", " ASSIGN CC", ">ASSIGN SMOOTH", "OFF");
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, -1, false, false);
    for (unsigned mode = ASSIGN_IIR_OFF; mode <= ASSIGN_IIR_100_MS; ++mode) {
        assert_settings_screen(&ui, &settings, "EDIT SETTING", "ASSIGN SMOOTH", "", labels[mode]);
        assert(settings.assign_smooth == ASSIGN_IIR_OFF);
        assert(ui_assign_smooth(&ui, &settings) == mode);
        midi_control_assign_set_iir(&midi, ui_assign_smooth(&ui, &settings));
        assert(midi.assign_iir_mode == mode);
        event(&ui, &settings, 1, false, false);
    }
    assert(ui_assign_smooth(&ui, &settings) == ASSIGN_IIR_100_MS);
    event(&ui, &settings, -1, false, false);
    assert(event(&ui, &settings, 0, true, false));
    assert(settings.assign_smooth == ASSIGN_IIR_50_MS);

    midi_control_assign_set_iir(&midi, ui_assign_smooth(&ui, &settings));
    midi_event_t cc1 = {MIDI_EVENT_CONTROL_CHANGE, 0, 1, 127, 0};
    assert(midi_control_receive(&midi, &cc1));
    midi_control_assign_tick(&midi);
    uint16_t output = midi_control_assign_output(&midi);
    assert(output > 0 && output < 4095);

    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, -1, false, false);
    event(&ui, &settings, -1, false, false);
    assert(ui_assign_smooth(&ui, &settings) == ASSIGN_IIR_20_MS);
    midi_control_assign_set_iir(&midi, ui_assign_smooth(&ui, &settings));
    assert(midi_control_assign_output(&midi) == output);
    assert(!event(&ui, &settings, 0, false, true));
    midi_control_assign_set_iir(&midi, ui_assign_smooth(&ui, &settings));
    assert(midi.assign_iir_mode == ASSIGN_IIR_50_MS && midi_control_assign_output(&midi) == output);

    event(&ui, &settings, 0, true, false);
    for (unsigned i = 0; i < ASSIGN_IIR_50_MS; ++i) event(&ui, &settings, -1, false, false);
    midi_control_assign_set_iir(&midi, ui_assign_smooth(&ui, &settings));
    assert(midi.assign_iir_mode == ASSIGN_IIR_OFF && midi_control_assign_output(&midi) == 4095);
    assert(!ui_step(&ui, (ui_event_t){.panic = true}, &settings));
    assert(ui.screen == UI_HOME && ui.home_status == UI_HOME_PANIC && ui.candidate == 0);
    midi_control_assign_set_iir(&midi, ui_assign_smooth(&ui, &settings));
    note_output_t notes;
    note_output_init(&notes, &(pitch_cv_config_t){0});
    (void)midi_control_panic(&midi, &notes);
    midi_control_assign_tick(&midi);
    assert(midi.assign_iir_mode == ASSIGN_IIR_50_MS && midi_control_assign_output(&midi) == 0);
    assert(midi.mod_value == 127);
}

static void test_home_scroll(void)
{
    ui_t ui;
    ui_init(&ui);
    ui_settings_t s = defaults();
    s.midi.channel = 16;
    char lines[UI_ROWS][UI_COLS];
    ui_render(&ui, &s, true, 5000, -1, 0, lines);
    assert(strcmp(lines[0], "TRS CH16") == 0);
    assert(ui_home_set_status(&ui, false, true));
    event(&ui, &s, -1, false, false);
    for (unsigned first = 0; first <= 2; ++first) {
        assert(ui.home_first == first);
        event(&ui, &s, 1, false, false);
    }
    assert(ui.home_first == 2);
    for (unsigned px = 1; px <= 32; ++px) {
        assert(ui_scroll_active(&ui));
        ui_scroll_advance(&ui);
        assert(ui.home_px == px);
    }
    assert(!ui_scroll_active(&ui));
    ui_scroll_advance(&ui);
    assert(ui.home_px == 32);
    for (unsigned i = 0; i < 5; ++i) event(&ui, &s, -1, false, false);
    ui_scroll_advance(&ui);
    assert(ui.home_first == 0 && ui.home_px == 31);
    for (unsigned i = 0; i < 4; ++i) event(&ui, &s, 1, false, false);
    ui_scroll_advance(&ui);
    assert(ui.home_px == 32);
    event(&ui, &s, -1, false, false);
    ui_scroll_advance(&ui);
    event(&ui, &s, 1, true, false);
    assert(ui.screen == UI_MENU && ui.selected == 0 && ui.home_first == 1);
    event(&ui, &s, 1, false, false);
    assert(ui.selected == 1 && ui.home_first == 1);

    event(&ui, &s, 0, false, true);
    assert(ui_scroll_active(&ui));
    ui_step(&ui, (ui_event_t){.panic = true, .enter = true, .rotation = -1}, &s);
    assert(ui.screen == UI_HOME && !ui_scroll_active(&ui) && ui.home_px == 0);
    assert(!ui_home_set_status(&ui, true, true));
    ui_render(&ui, &s, true, 5000, -1, 0, lines);
    assert(strcmp(lines[1], "PANIC: STOPPED") == 0);
    ui_init(&ui);
    ui_scroll_advance(&ui);
    assert(ui.home_px == 0);
}

static void test_home_body_and_status(void)
{
    ui_t ui;
    ui_init(&ui);
    ui_settings_t settings = defaults();
    char lines[UI_ROWS][UI_COLS];
    ui_render(&ui, &settings, true, 0, -1, 0, lines);
    assert(ui_home_row_count(&ui) == 4 && lines[5][0] == '\0');
    assert(strcmp(lines[1], "NOTE: -- MOD:  0") == 0);
    assert(strcmp(lines[2], "GLD OFF    LEGTO") == 0);
    assert(strcmp(lines[3], "TIME:    0 MS") == 0);
    assert(strcmp(lines[4], "CURVE: LINEAR") == 0);

    settings.glide_mode = GLIDE_ALWAYS;
    settings.curve = GLIDE_CURVE_FAST_START;
    assert(ui_home_set_status(&ui, false, true));
    ui_render(&ui, &settings, false, 50, 0, 0, lines);
    assert(ui_home_row_count(&ui) == 5 && lines[6][0] == '\0');
    assert(strcmp(lines[1], "RAM DEBUG TIME") == 0);
    assert(strcmp(lines[2], "NOTE:  0 MOD:  0") == 0);
    assert(strcmp(lines[3], "GLD ALWY   RETRG") == 0);
    assert(strcmp(lines[4], "TIME:   50 MS") == 0);
    assert(strcmp(lines[5], "CURVE: FAST") == 0);

    event(&ui, &settings, 1, false, false);
    event(&ui, &settings, 1, false, false);
    event(&ui, &settings, 1, false, false);
    for (unsigned i = 0; i < 25; ++i) ui_scroll_advance(&ui);
    assert(ui.home_first == 2 && ui.home_px == 25);
    assert(ui_home_set_status(&ui, false, false));
    assert(ui.home_first == 1 && ui.home_px == 16 && !ui_scroll_active(&ui));

    settings.curve = GLIDE_CURVE_SLOW_START;
    ui_render(&ui, &settings, true, 50, 127, 0, lines);
    assert(strcmp(lines[1], "NOTE:127 MOD:  0") == 0);
    assert(strcmp(lines[4], "CURVE: SLOW") == 0);
    settings.rate_mode = GLIDE_RATE_CONSTANT;
    assert(ui_home_set_status(&ui, true, true));
    assert(ui.home_px == 0 && !ui_scroll_active(&ui));
    ui_render(&ui, &settings, true, 50, 127, 0, lines);
    assert(strcmp(lines[1], "PANIC: STOPPED") == 0);
    assert(strcmp(lines[2], "NOTE:127 MOD:  0") == 0);
    assert(strcmp(lines[4], "RATE:  50 MS/OCT") == 0);
    assert(strcmp(lines[5], "CURVE: N/A") == 0);
    assert(ui_home_set_status(&ui, false, true));
    ui_render(&ui, &settings, true, 50, 127, 0, lines);
    assert(strcmp(lines[1], "RAM DEBUG TIME") == 0);
}

static void test_mod_display(void)
{
    ui_t ui;
    ui_init(&ui);
    ui_settings_t settings = defaults();
    midi_control_t midi;
    midi_control_init(&midi);
    note_output_t notes;
    note_output_init(&notes, &(pitch_cv_config_t){0});
    ui_oled_t oled, reference;
    ui_oled_init(&oled);
    ui_oled_init(&reference);
    char lines[UI_ROWS][UI_COLS];
    midi_event_t cc1 = {.type = MIDI_EVENT_CONTROL_CHANGE, .channel = 0, .data1 = 1, .data2 = 127};

    ui_render(&ui, &settings, true, 0, -1, midi.mod_value, lines);
    assert(strcmp(lines[1], "NOTE: -- MOD:  0") == 0);
    ui_oled_screen(&oled, lines, ui_home_row_count(&ui), ui.home_px, 0, true);
    uint8_t initial_row[256];
    memcpy(initial_row, oled.frame + 256, sizeof(initial_row));

    for (unsigned source = ASSIGN_CC1; source <= ASSIGN_OFF; ++source) {
        settings.midi.assign_source = source;
        settings.midi.assign_cc = 74;
        midi_control_apply(&midi, settings.midi, &notes, 0);
        const midi_event_t cc74 = {.type = MIDI_EVENT_CONTROL_CHANGE, .channel = 0, .data1 = 74, .data2 = 42};
        const midi_event_t note = {.type = MIDI_EVENT_NOTE_ON, .channel = 0, .data1 = 127, .data2 = 42};
        assert(midi_control_receive(&midi, &cc74));
        assert(midi_control_receive(&midi, &note));
        assert(midi_control_receive(&midi, &cc1) && midi.mod_value == 127);
        assert(midi.assign_value == (source == ASSIGN_CC1 ? 127u : source == ASSIGN_OFF ? 0u : 42u));
    }

    ui_render(&ui, &settings, true, 0, -1, midi.mod_value, lines);
    assert(strcmp(lines[1], "NOTE: -- MOD:127") == 0);
    ui_oled_screen(&oled, lines, ui_home_row_count(&ui), ui.home_px, 0, true);
    assert(memcmp(initial_row, oled.frame + 256, sizeof(initial_row)) != 0);
    assert(ui.home_px == 0 && !ui_scroll_active(&ui));

    cc1.channel = 1;
    cc1.data2 = 0;
    assert(!midi_control_receive(&midi, &cc1));
    ui_render(&ui, &settings, true, 0, 127, midi.mod_value, lines);
    assert(strcmp(lines[1], "NOTE:127 MOD:127") == 0);
    ui_oled_screen(&oled, lines, ui_home_row_count(&ui), ui.home_px, 0, true);
    char last_digit[UI_ROWS][UI_COLS] = {"7"};
    ui_oled_text(&reference, last_digit, 1);
    for (unsigned page = 0; page < 2; ++page) {
        assert(memcmp(oled.frame + (page + 2) * 128 + 120, reference.frame + page * 128, 8) == 0);
    }

    settings.midi.channel = 2;
    midi_control_apply(&midi, settings.midi, &notes, 0);
    assert(midi.mod_value == 0);
    cc1.data2 = 5;
    assert(midi_control_receive(&midi, &cc1) && midi.mod_value == 5);
}

static void test_encoder(void)
{
    ui_input_t in;
    ui_input_init(&in, 3, true, true, false, true, 0);
    /* 3->1->0->2->3で1クリック。逆方向、接点の往復、不正遷移も確認。 */
    const uint8_t forward[] = {1,0,2,3};
    const uint8_t reverse[] = {2,0,1,3};
    for (unsigned i=0; i<4; ++i) {
        ui_event_t e=ui_input_poll(&in, forward[i], true, true, false, true, i+1);
        assert(e.rotation==(i==3?1:0));
    }
    for (unsigned i=0; i<4; ++i) {
        ui_event_t e=ui_input_poll(&in, reverse[i], true, true, false, true, i+10);
        assert(e.rotation==(i==3?-1:0));
    }
    const uint8_t bounce[] = {1,3,1,0,1,0,2,3};
    int clicks=0;
    for (unsigned i=0; i<sizeof(bounce); ++i)
        clicks+=ui_input_poll(&in, bounce[i], true, true, false, true, i+20).rotation;
    assert(clicks==1);
    assert(ui_input_poll(&in, 0, true, true, false, true, 40).rotation==0);
    assert(ui_input_poll(&in, 3, true, true, false, true, 41).rotation==0);
    /* 起動位相を固定せず、各位相から1周期で同じ1クリック。 */
    const uint8_t cycle[] = {3,1,0,2};
    for (unsigned phase=0; phase<4; ++phase) {
        ui_input_init(&in, cycle[phase], true, true, true, true, 0);
        clicks=0;
        for (unsigned j=1; j<=4; ++j)
            clicks+=ui_input_poll(&in, cycle[(phase+j)%4], true, true, true, true, j).rotation;
        assert(clicks==1);
    }
    /* ループポーリングで最初の1相を読み逃すと、1クリック目が消える。 */
    ui_input_init(&in, 3, true, true, true, true, 0);
    assert(ui_encoder_sample(&in, 0) == 0);
    assert(ui_encoder_sample(&in, 2) == 0);
    assert(ui_encoder_sample(&in, 3) == 0);
    clicks = 0;
    for (unsigned i = 0; i < sizeof(forward); ++i) clicks += ui_encoder_sample(&in, forward[i]);
    assert(clicks == 1);
}

static void test_encoder_scroll_endpoints(void)
{
    const uint8_t phase[] = {3,1,0,2};
    for (unsigned start = 0; start < 4; ++start) {
        for (unsigned bottom = 0; bottom < 2; ++bottom) {
            unsigned endpoint = bottom ? 1 : 0;
            int outward = bottom ? 1 : -1;
            ui_settings_t settings = defaults();
            ui_t ui = {.screen = UI_HOME, .home_first = endpoint, .home_px = endpoint * 16};
            ui_input_t input;
            ui_input_init(&input, phase[start], true, true, true, true, 0);
            unsigned index = start;
            for (unsigned click = 0; click < 9; ++click) {
                int direction = click < 8 ? outward : -outward;
                for (unsigned edge = 0; edge < 4; ++edge) {
                    index = (index + (direction > 0 ? 1u : 3u)) % 4;
                    int rotation = ui_encoder_sample(&input, phase[index]);
                    assert(rotation == (edge == 3 ? direction : 0));
                    event(&ui, &settings, rotation, false, false);
                    if (click < 8 || edge < 3) assert(ui.home_first == endpoint);
                }
            }
            assert(ui.home_first == (bottom ? 0u : 1u));
            ui_scroll_advance(&ui);
            assert(ui.home_px == (bottom ? 15u : 1u));
        }
    }
}

static void test_contacts(void)
{
    ui_input_t in;
    ui_input_init(&in, 3, true, true, true, true, 0);
    assert(!ui_input_poll(&in, 3, false, true, true, true, 1000).enter);
    assert(!ui_input_poll(&in, 3, true, true, true, true, 2000).enter);
    (void)ui_input_poll(&in, 3, false, true, true, true, 3000);
    assert(!ui_input_poll(&in, 3, false, true, true, true, 22999).enter);
    ui_event_t e=ui_input_poll(&in, 3, false, true, true, true, 23000);
    assert(e.enter && !e.glide_pressed && !e.gate_pressed);
    assert(!ui_input_poll(&in, 3, false, true, true, true, 50000).enter);
    (void)ui_input_poll(&in, 3, true, false, true, true, 100000);
    e=ui_input_poll(&in, 3, true, false, true, true, 120000);
    assert(!e.back && !e.panic);
    assert(!ui_input_poll(&in, 3, true, false, true, true, 1119999).panic);
    assert(ui_input_poll(&in, 3, true, false, true, true, 1120000).panic);
    assert(!ui_input_poll(&in, 3, true, false, true, true, 2200000).panic);
    (void)ui_input_poll(&in, 3, true, true, true, true, 2300000);
    assert(!ui_input_poll(&in, 3, true, true, true, true, 2320000).back);
    (void)ui_input_poll(&in, 3, true, false, true, true, 2400000);
    (void)ui_input_poll(&in, 3, true, false, true, true, 2420000);
    (void)ui_input_poll(&in, 3, true, true, true, true, 2500000);
    e=ui_input_poll(&in, 3, true, true, true, true, 2520000);
    assert(e.back && !e.panic);
    /* 閾値直前に解放した短押しを、解放デバウンス中にPANIC化しない。 */
    (void)ui_input_poll(&in, 3, true, false, true, true, 3000000);
    (void)ui_input_poll(&in, 3, true, false, true, true, 3020000);
    assert(!ui_input_poll(&in, 3, true, true, true, true, 4019000).panic);
    e=ui_input_poll(&in, 3, true, true, true, true, 4039000);
    assert(e.back && !e.panic);
}

typedef struct { unsigned calls, data_calls, address_calls; bool fail; } bus_t;
static ui_oled_write_t write_fake(const uint8_t *bytes, size_t n, void *context)
{
    bus_t *bus=context;
    ++bus->calls;
    assert(n >= 2 && n <= UI_OLED_CHUNK + 1);
    if (bytes[0]==0x40) ++bus->data_calls;
    else {
        assert(bytes[0]==0);
        if (n==4) { assert(bytes[1]>=0xb0 && bytes[1]<=0xb7); ++bus->address_calls; }
    }
    return bus->fail ? UI_OLED_WRITE_FAILED : UI_OLED_WRITE_DONE;
}

static void test_oled(void)
{
    ui_oled_t oled;
    ui_oled_init(&oled);
    bus_t bus={0};
    char lines[UI_ROWS][UI_COLS] = {"PICO MIDI-CV ."};
    ui_oled_text(&oled, lines, 2);
    uint64_t time=0;
    while (ui_oled_busy(&oled) && time<1000000) {
        time+=1000;
        unsigned before=bus.calls;
        ui_oled_poll(&oled,time,write_fake,&bus);
        assert(bus.calls<=before+1);
        before=bus.calls;
        ui_oled_poll(&oled,time,write_fake,&bus);
        assert(bus.calls==before); /* 同時刻に連続転送しない。 */
    }
    assert(!ui_oled_busy(&oled) && !oled.failed);
    assert(bus.address_calls == 8 && bus.data_calls == 8 * ((128 + UI_OLED_CHUNK - 1) / UI_OLED_CHUNK));
    unsigned before=bus.calls;
    ui_oled_text(&oled, lines, 2);
    ui_oled_poll(&oled,time+1000,write_fake,&bus);
    assert(bus.calls==before);
    lines[0][13] = ' '; /* ピリオドは下側ページの差分だけを作る。 */
    ui_oled_text(&oled, lines, 2);
    while (ui_oled_busy(&oled)) { time+=1000; ui_oled_poll(&oled,time,write_fake,&bus); }
    assert(bus.calls == before + 2 && bus.address_calls == 9);
    bus.fail=true;
    lines[1][0] = 'B';
    ui_oled_text(&oled, lines, 2);
    ui_oled_poll(&oled,time+1000,write_fake,&bus);
    assert(oled.failed && !ui_oled_busy(&oled));
    before=bus.calls;
    for (unsigned i=0; i<100; ++i) ui_oled_poll(&oled,time+2000+i*1000,write_fake,&bus);
    assert(bus.calls==before);
    ui_oled_init(&oled);
    ui_oled_poll(&oled,1000,write_fake,&bus);
    assert(oled.failed); /* 未接続は初回で停止。 */
}

static void test_large_oled(void)
{
    ui_t ui = {.screen = UI_HOME, .home_first = 2, .home_px = 32, .home_status = UI_HOME_PANIC};
    ui_settings_t settings = defaults();
    settings.midi.channel = 16;
    settings.glide_mode = GLIDE_LEGATO_ONLY;
    settings.rate_mode = GLIDE_RATE_CONSTANT;
    char lines[UI_ROWS][UI_COLS];
    ui_render(&ui, &settings, true, 5000, 60, 0, lines);
    assert(strcmp(lines[3], "GLD LEGT   LEGTO") == 0);
    assert(strcmp(lines[4], "RATE:5000 MS/OCT") == 0);
    assert(strcmp(lines[1], "PANIC: STOPPED") == 0);
    ui_oled_t oled;
    ui_oled_init(&oled);
    ui_oled_screen(&oled, lines, ui_home_row_count(&ui), ui.home_px, 0, false);
    /* 採用字形の「6」と「T」で各行末尾のセル境界を確認する。 */
    const uint8_t *const glyphs[] = {font_7x12['6' - 0x20], font_7x12['T' - 0x20]};
    const unsigned last_cell_x[] = {56, 120};
    for (unsigned row = 0; row < 2; ++row) {
        for (unsigned y = 0; y < 16; ++y) {
            for (unsigned x = 0; x < 8; ++x) {
                unsigned page = (oled.start_line / 8 + row * 4 + y / 8) % 8;
                bool pixel = (oled.frame[page * 128 + last_cell_x[row] + x] & (1u << (y % 8))) != 0;
                bool expected = y >= 2 && y < 14 && x < 7 && (glyphs[row][y - 2] & (0x80u >> x));
                assert(pixel == expected);
            }
        }
    }
    for (unsigned page = 0; page < 2; ++page) {
        unsigned physical = (page + oled.start_line / 8) % 8;
        assert(oled.frame[physical * 128 + 127] == 0);
    }
}

static void test_scroll_clipping(void)
{
    ui_oled_t oled;
    ui_oled_init(&oled);
    char lines[UI_ROWS][UI_COLS] = {
        "TITLE", "FULL FIRST ROW",
        "SECOND", "THIRD", "FOURTH",
        "PANIC: STOPPED",
    };
    uint8_t title[256], body[5 * 256];
    ui_oled_screen(&oled, lines, 5, 0, 0, true);
    memcpy(title, oled.frame, sizeof(title));
    memcpy(body, oled.frame + 256, 3 * 256);
    ui_oled_screen(&oled, lines, 5, 32, 0, true);
    memcpy(body + 3 * 256, oled.frame, 2 * 256);
    for (unsigned offset = 1; offset < 32; ++offset) {
        ui_oled_screen(&oled, lines, 5, offset, 0, true);
        for (unsigned y = 0; y < 64; ++y) {
            unsigned physical_y = (y + oled.start_line) % 64;
            unsigned source_y = y < 16 ? y : y - 16 + offset;
            const uint8_t *source = y < 16 ? title : body;
            for (unsigned x = 0; x < 128; ++x) {
                bool pixel = (oled.frame[physical_y / 8 * 128 + x] & (1u << (physical_y % 8))) != 0;
                bool expected = (source[source_y / 8 * 128 + x] & (1u << (source_y % 8))) != 0;
                assert(pixel == expected);
            }
        }
    }
}

static void test_fixed_header_and_bottom_rows(void)
{
    const unsigned channels[] = {1, 16};
    const midi_input_source_t sources[] = {MIDI_INPUT_TRS, MIDI_INPUT_USB};
    char bottom[UI_ROWS][UI_COLS] = {
        "GLD OFF    LEGTO",
        "TIME:    0 MS",
        "CURVE: LINEAR",
    };
    ui_t ui = {.screen = UI_HOME, .home_first = 1, .home_px = 16};
    ui_settings_t settings = defaults();
    ui_oled_t oled, reference;
    ui_oled_init(&oled);
    ui_oled_init(&reference);
    char lines[UI_ROWS][UI_COLS];

    for (unsigned i = 0; i < 2; ++i) {
        settings.midi.channel = channels[i];
        settings.midi_input = sources[i];
        ui_render(&ui, &settings, true, 0, -1, 0, lines);
        ui_oled_screen(&oled, lines, ui_home_row_count(&ui), ui.home_px, 0, false);
        ui_oled_text(&reference, lines, 1);
        /* スクロール位置によらず、入力ヘッダー全体が固定表示される。 */
        for (unsigned page = 0; page < 2; ++page) {
            for (unsigned x = 0; x < 128; ++x) {
                unsigned glyph = reference.frame[page * 128 + x];
                assert(oled.frame[(page + 2) * 128 + x] == glyph);
            }
        }
        assert(lines[5][0] == '\0');
    }
    ui_oled_text(&reference, bottom, 3);
    for (unsigned page = 0; page < 6; ++page) {
        unsigned physical = (page + 4) % 8;
        assert(memcmp(oled.frame + physical * 128, reference.frame + page * 128, 128) == 0);
    }

    assert(ui_home_set_status(&ui, false, true));
    event(&ui, &settings, 1, false, false);
    event(&ui, &settings, 1, false, false);
    while (ui_scroll_active(&ui)) ui_scroll_advance(&ui);
    assert(ui.home_px == 32);
    settings.rate_mode = GLIDE_RATE_CONSTANT;
    ui_render(&ui, &settings, false, 5000, 60, 0, lines);
    ui_oled_screen(&oled, lines, ui_home_row_count(&ui), ui.home_px, 0, true);
    char rate_bottom[UI_ROWS][UI_COLS] = {
        "GLD OFF    RETRG",
        "RATE:5000 MS/OCT",
        "CURVE: N/A",
    };
    ui_oled_text(&reference, rate_bottom, 3);
    for (unsigned page = 0; page < 6; ++page) {
        unsigned physical = (page + 6) % 8;
        assert(memcmp(oled.frame + physical * 128, reference.frame + page * 128, 128) == 0);
    }
}

typedef struct {
    uint8_t frame[1024], packet[UI_OLED_CHUNK + 1];
    size_t length;
    unsigned page, column, start_line;
} async_bus_t;

static ui_oled_write_t write_async_fake(const uint8_t *bytes, size_t n, void *context)
{
    async_bus_t *bus = context;
    if (bytes) {
        assert(bus->length == 0 && n <= sizeof(bus->packet));
        memcpy(bus->packet, bytes, n);
        bus->length = n;
        return UI_OLED_WRITE_PENDING;
    }
    assert(n == 0 && bus->length > 0);
    if (bus->packet[0] == 0x40) {
        size_t count = bus->length - 1;
        assert(bus->column + count <= 128);
        memcpy(bus->frame + bus->page * 128 + bus->column, bus->packet + 1, count);
        bus->column += (unsigned)count;
    } else if (bus->length == 4) {
        bus->page = bus->packet[1] & 7u;
        bus->column = (bus->packet[2] & 15u) | ((bus->packet[3] & 15u) << 4);
    } else if (bus->length == 2 && (bus->packet[1] & 0xc0u) == 0x40u) {
        bus->start_line = bus->packet[1] & 63u;
    }
    bus->length = 0;
    return UI_OLED_WRITE_DONE;
}

static void test_panic_replaces_scroll_frame(void)
{
    ui_oled_t oled;
    ui_oled_init(&oled);
    async_bus_t bus = {0};
    ui_t ui = {.screen = UI_HOME, .home_first = 1, .home_px = 7};
    ui_settings_t settings = defaults();
    char lines[UI_ROWS][UI_COLS];
    ui_render(&ui, &settings, true, 0, -1, 0, lines);
    ui_oled_screen(&oled, lines, ui_home_row_count(&ui), ui.home_px, 0, true);
    uint64_t now = 0;
    do {
        now += 250;
        ui_oled_poll(&oled, now, write_async_fake, &bus);
        assert(now < 100000);
    } while (!(oled.page == 2 && oled.write_pending && bus.packet[0] == 0x40));

    assert(ui_scroll_active(&ui));
    ui_step(&ui, (ui_event_t){.panic = true}, &settings);
    ui_render(&ui, &settings, true, 0, -1, 0, lines);
    ui_oled_screen(&oled, lines, ui_home_row_count(&ui), ui.home_px, 0, true);
    assert(oled.replace_pending && !ui_scroll_active(&ui));
    ui_oled_poll(&oled, now + 250, write_async_fake, &bus);
    assert(!oled.replace_pending && oled.page < 0);
    now += 250;
    while (ui_oled_busy(&oled)) {
        now += 250;
        ui_oled_poll(&oled, now, write_async_fake, &bus);
        assert(now < 200000);
    }
    assert(memcmp(bus.frame, oled.frame, sizeof(bus.frame)) == 0);
    assert(bus.start_line == oled.start_line);
}

typedef struct { unsigned duration_us, bytes; } transfer_budget_t;

static ui_oled_write_t measure_transfer(const uint8_t *bytes, size_t n, void *context)
{
    (void)bytes;
    transfer_budget_t *budget = context;
    budget->bytes += (unsigned)n + 1;
    /* 400kHzでアドレス・ACKを含む9bit/byteとSTART/STOPの余裕を見積もる。 */
    unsigned wire_us = (45u * ((unsigned)n + 1) + 1) / 2 + 5;
    budget->duration_us += wire_us < 100 ? 100 : wire_us;
    return UI_OLED_WRITE_DONE;
}

static void test_scroll_transfer_budget(void)
{
    ui_oled_t oled;
    ui_oled_init(&oled);
    ui_t ui;
    ui_init(&ui);
    ui_settings_t settings = defaults();
    settings.midi.channel = 16;
    settings.glide_mode = GLIDE_LEGATO_ONLY;
    settings.rate_mode = GLIDE_RATE_CONSTANT;
    char lines[UI_ROWS][UI_COLS];
    ui_home_set_status(&ui, false, true);
    ui_render(&ui, &settings, false, GLIDE_MAX_MS, 127, 0, lines);
    uint64_t now = 0;
    unsigned slowest_line = 0, line_us = 0, largest_frame_bytes = 0;
    for (unsigned offset = 0; offset <= 32; ++offset) {
        ui_oled_screen(&oled, lines, ui_home_row_count(&ui), offset, 0, true);
        transfer_budget_t budget = {0};
        while (ui_oled_busy(&oled)) {
            now += 100;
            ui_oled_poll(&oled, now, measure_transfer, &budget);
        }
        if (offset == 0) continue;
        if (budget.bytes > largest_frame_bytes) largest_frame_bytes = budget.bytes;
        line_us += budget.duration_us > UI_SCROLL_FRAME_US ? budget.duration_us : UI_SCROLL_FRAME_US;
        if (offset % UI_HOME_LINE_PX == 0) {
            if (line_us > slowest_line) slowest_line = line_us;
            line_us = 0;
        }
    }
    fprintf(stderr, "Scroll wire budget: slowest 16 px %u us, largest frame %u bytes\n",
           slowest_line, largest_frame_bytes);
    assert(slowest_line <= 250000);
}

static void test_mode_switches(void)
{
    ui_input_t input;
    ui_input_init(&input, 3, true, true, false, false, 0);
    ui_event_t sampled = ui_buttons_poll(&input, true, true, false, false, 1000000);
    assert(!sampled.glide_pressed && !sampled.gate_pressed);

    ui_t ui;
    ui_init(&ui);
    ui_settings_t settings = defaults();
    char lines[UI_ROWS][UI_COLS];
    const uint32_t glide_modes[] = {GLIDE_ALWAYS, GLIDE_LEGATO_ONLY, GLIDE_OFF};
    uint64_t now = 1000000;

    for (unsigned i = 0; i < 3; ++i) {
        sampled = ui_buttons_poll(&input, true, true, true, true, now += 1000);
        assert(!sampled.glide_pressed && !sampled.gate_pressed);
        sampled = ui_buttons_poll(&input, true, true, true, true, now += UI_DEBOUNCE_US);
        assert(!sampled.glide_pressed && !sampled.gate_pressed);

        sampled = ui_buttons_poll(&input, true, true, false, false, now += 1000);
        assert(!sampled.glide_pressed && !sampled.gate_pressed);
        sampled = ui_buttons_poll(&input, true, true, true, true, now += 1000);
        assert(!sampled.glide_pressed && !sampled.gate_pressed);
        sampled = ui_buttons_poll(&input, true, true, false, false, now += 1000);
        assert(!sampled.glide_pressed && !sampled.gate_pressed);
        sampled = ui_buttons_poll(&input, true, true, false, false, now += UI_DEBOUNCE_US - 1);
        assert(!sampled.glide_pressed && !sampled.gate_pressed);
        sampled = ui_buttons_poll(&input, true, true, false, false, ++now);
        assert(sampled.glide_pressed && sampled.gate_pressed);
        assert(ui_step(&ui, sampled, &settings));
        assert(settings.glide_mode == glide_modes[i]);

        sampled = ui_buttons_poll(&input, true, true, false, false, now += UI_LONG_PRESS_US + 1);
        assert(!sampled.gate_pressed && !ui_step(&ui, sampled, &settings));
        assert(settings.glide_mode == glide_modes[i]);
    }

    event(&ui, &settings, 0, true, false);
    for (unsigned i = 0; i < 6; ++i) event(&ui, &settings, 1, false, false);
    assert(ui_step(&ui, (ui_event_t){.glide_pressed = true}, &settings));
    assert_settings_screen(&ui, &settings, "SETTINGS", " ASSIGN SMOOTH", ">GLIDE RATE MODE", "TIME");
    event(&ui, &settings, 0, true, false);
    assert(ui.screen == UI_EDIT && ui.candidate == GLIDE_TIME_CONSTANT);
    assert_settings_screen(&ui, &settings, "EDIT SETTING", "GLIDE RATE MODE", "GLD ALWY   LEGTO", "TIME");
    assert(ui_step(&ui, (ui_event_t){.glide_pressed = true}, &settings));
    assert(settings.glide_mode == GLIDE_LEGATO_ONLY && ui.candidate == GLIDE_TIME_CONSTANT);
    ui_render(&ui, &settings, false, 0, -1, 0, lines);
    assert(strcmp(lines[2], "GLD LEGT   RETRG") == 0);
    event(&ui, &settings, 0, false, true);
    event(&ui, &settings, 0, false, true);
    ui_render(&ui, &settings, false, 0, -1, 0, lines);
    assert(strcmp(lines[2], "GLD LEGT   RETRG") == 0);

    ui_input_init(&input, 3, true, true, true, true, now);
    (void)ui_buttons_poll(&input, true, true, false, true, now += 1000);
    sampled = ui_buttons_poll(&input, true, true, false, true, now += UI_DEBOUNCE_US);
    assert(sampled.glide_pressed && !sampled.gate_pressed);
    assert(ui_step(&ui, sampled, &settings));
    assert(settings.glide_mode == GLIDE_OFF);

    (void)ui_buttons_poll(&input, true, true, false, false, now += 1000);
    sampled = ui_buttons_poll(&input, true, true, false, false, now += UI_DEBOUNCE_US);
    assert(!sampled.glide_pressed && sampled.gate_pressed);
    assert(!ui_step(&ui, sampled, &settings) && settings.glide_mode == GLIDE_OFF);
}

static void test_glide_preview(void)
{
    ui_t ui;
    ui_init(&ui);
    ui_settings_t settings = defaults();
    assert(settings.pot_mapping == GLIDE_POT_MAPPING_QUADRATIC);
    assert(settings.curve == GLIDE_CURVE_LINEAR);

    pitch_cv_config_t config = {
        .base_note = 36, .bend_range_semitones = 2.0f,
        .min_voltage = 0.0f, .max_voltage = 5.0f,
    };
    glide_t glide;
    glide_init(&glide, &config);
    glide_select(&glide, 36, false, GLIDE_ALWAYS, 500, settings.rate_mode, settings.curve, 8192, 0);
    glide_select(&glide, 42, true, GLIDE_ALWAYS, 500, settings.rate_mode, settings.curve, 8192, 1000);
    assert(glide.duration_us == 500000 && glide.curve == GLIDE_CURVE_LINEAR);

    event(&ui, &settings, 0, true, false);
    for (unsigned i = 0; i < 6; ++i) event(&ui, &settings, 1, false, false);
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, false, false);
    assert(settings.rate_mode == GLIDE_TIME_CONSTANT);
    uint32_t rate = settings.rate_mode;
    uint32_t curve = settings.curve;
    ui_glide_preview(&ui, &rate, &curve);
    assert(rate == GLIDE_RATE_CONSTANT && curve == GLIDE_CURVE_LINEAR);
    assert(glide.duration_us == 500000 && glide.curve == GLIDE_CURVE_LINEAR);

    glide_update(&glide, 8192, 501000, true);
    glide_select(&glide, 48, true, GLIDE_ALWAYS, 500, rate, curve, 8192, 502000);
    assert(glide.duration_us > 249000 && glide.duration_us < 251000);
    event(&ui, &settings, 0, false, true);
    rate = settings.rate_mode;
    ui_glide_preview(&ui, &rate, &curve);
    assert(rate == GLIDE_TIME_CONSTANT && glide.duration_us < 251000);

    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, false, false);
    assert(event(&ui, &settings, 0, true, false));
    assert(settings.rate_mode == GLIDE_RATE_CONSTANT && ui.candidate == 0);
    event(&ui, &settings, 1, false, false);
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, false, false);
    rate = settings.rate_mode;
    curve = settings.curve;
    ui_glide_preview(&ui, &rate, &curve);
    assert(rate == GLIDE_RATE_CONSTANT && curve == GLIDE_CURVE_FAST_START);
    glide_select(&glide, 54, true, GLIDE_ALWAYS, 500, rate, curve, 8192, 800000);
    assert(glide.curve == GLIDE_CURVE_LINEAR);

    settings.rate_mode = GLIDE_TIME_CONSTANT;
    rate = settings.rate_mode;
    ui_glide_preview(&ui, &rate, &curve);
    glide_select(&glide, 60, true, GLIDE_ALWAYS, 500, rate, curve, 8192, 801000);
    assert(glide.curve == GLIDE_CURVE_FAST_START && settings.curve == GLIDE_CURVE_LINEAR);
    assert(ui_step(&ui, (ui_event_t){.glide_pressed = true}, &settings));
    assert(!ui_step(&ui, (ui_event_t){.panic = true, .enter = true}, &settings));
    assert(ui.screen == UI_HOME && ui.home_status == UI_HOME_PANIC && ui.candidate == 0);
    assert(settings.glide_mode == GLIDE_ALWAYS);
    curve = settings.curve;
    ui_glide_preview(&ui, &rate, &curve);
    assert(curve == GLIDE_CURVE_LINEAR);
}

static void test_home_mode_labels(void)
{
    static const char *const expected[][2] = {
        {"GLD OFF    LEGTO", "GLD OFF    RETRG"},
        {"GLD ALWY   LEGTO", "GLD ALWY   RETRG"},
        {"GLD LEGT   LEGTO", "GLD LEGT   RETRG"},
    };
    ui_t ui;
    ui_init(&ui);
    ui_settings_t settings = defaults();
    char lines[UI_ROWS][UI_COLS];

    for (unsigned mode = GLIDE_OFF; mode <= GLIDE_LEGATO_ONLY; ++mode) {
        settings.glide_mode = mode;
        for (unsigned gate = 0; gate < 2; ++gate) {
            ui_render(&ui, &settings, gate == 0, 0, -1, 0, lines);
            assert(strlen(lines[2]) == 16 && strcmp(lines[2], expected[mode][gate]) == 0);
        }
    }
}

static void test_home_time_rate_rounding(void)
{
    static const struct {
        uint32_t input_ms;
        const char *time_line;
        const char *rate_line;
    } cases[] = {
        {0,    "TIME:    0 MS", "RATE:   0 MS/OCT"},
        {1234, "TIME: 1230 MS", "RATE:1230 MS/OCT"},
        {1235, "TIME: 1240 MS", "RATE:1240 MS/OCT"},
        {4999, "TIME: 5000 MS", "RATE:5000 MS/OCT"},
        {5000, "TIME: 5000 MS", "RATE:5000 MS/OCT"},
    };
    ui_t ui;
    ui_init(&ui);
    ui_settings_t settings = defaults();
    char lines[UI_ROWS][UI_COLS];

    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        ui_init(&ui);
        settings.rate_mode = GLIDE_TIME_CONSTANT;
        ui_render(&ui, &settings, true, cases[i].input_ms, -1, 0, lines);
        assert(strcmp(lines[3], cases[i].time_line) == 0);

        settings.rate_mode = GLIDE_RATE_CONSTANT;
        ui_render(&ui, &settings, true, cases[i].input_ms, -1, 0, lines);
        assert(strcmp(lines[3], cases[i].rate_line) == 0);
    }
}

static void test_home_time_rate_hysteresis(void)
{
    static const struct {
        uint32_t mode;
        uint32_t input_ms;
        const char *expected;
    } cases[] = {
        {GLIDE_TIME_CONSTANT, 1234, "TIME: 1230 MS"},
        {GLIDE_TIME_CONSTANT, 1235, "TIME: 1230 MS"},
        {GLIDE_TIME_CONSTANT, 1234, "TIME: 1230 MS"},
        {GLIDE_TIME_CONSTANT, 1235, "TIME: 1230 MS"},
        {GLIDE_TIME_CONSTANT, 1236, "TIME: 1240 MS"},
        {GLIDE_TIME_CONSTANT, 1235, "TIME: 1240 MS"},
        {GLIDE_TIME_CONSTANT, 1234, "TIME: 1240 MS"},
        {GLIDE_TIME_CONSTANT, 1235, "TIME: 1240 MS"},
        {GLIDE_TIME_CONSTANT, 1234, "TIME: 1240 MS"},
        {GLIDE_TIME_CONSTANT, 1233, "TIME: 1230 MS"},
        {GLIDE_TIME_CONSTANT, 4325, "TIME: 4330 MS"},
        {GLIDE_TIME_CONSTANT, 1234, "TIME: 1230 MS"},
        {GLIDE_RATE_CONSTANT, 1235, "RATE:1240 MS/OCT"},
        {GLIDE_RATE_CONSTANT, 1234, "RATE:1240 MS/OCT"},
        {GLIDE_TIME_CONSTANT, 1234, "TIME: 1230 MS"},
        {GLIDE_TIME_CONSTANT, 5000, "TIME: 5000 MS"},
        {GLIDE_TIME_CONSTANT,    0, "TIME:    0 MS"},
        {GLIDE_RATE_CONSTANT,    0, "RATE:   0 MS/OCT"},
        {GLIDE_RATE_CONSTANT, 5000, "RATE:5000 MS/OCT"},
    };
    ui_t ui;
    ui_init(&ui);
    ui_settings_t settings = defaults();
    char lines[UI_ROWS][UI_COLS];

    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        settings.rate_mode = cases[i].mode;
        ui_render(&ui, &settings, true, cases[i].input_ms, -1, 0, lines);
        assert(strcmp(lines[3], cases[i].expected) == 0);
    }
}

static void test_home_line_width(void)
{
    ui_t ui;
    ui_init(&ui);
    ui_settings_t settings = defaults();
    char lines[UI_ROWS][UI_COLS];
    /* 時間値の全範囲を確認しながら、各行の独立した表示条件も巡回する。 */
    for (unsigned rate = 0; rate < 2; ++rate) {
        settings.rate_mode = rate;
        for (unsigned time = 0; time <= GLIDE_MAX_MS; ++time) {
            settings.midi.channel = time % 16 + 1;
            settings.glide_mode = time % 3;
            settings.curve = (time / 3) % 3;
            ui_home_set_status(&ui, time % 3 == 1, time % 3 == 2);
            ui_render(&ui, &settings, time % 2 == 0, time, (int)(time % 129) - 1, time % 128, lines);
            for (unsigned row = 0; row < UI_ROWS; ++row) assert(strlen(lines[row]) <= 16);
        }
    }
}


static void test_arp_home_rows(void)
{
    ui_t ui;
    ui_settings_t settings = ui_settings_validate((ui_settings_t){0});
    char lines[UI_ROWS][UI_COLS];
    ui_init(&ui);
    ui_home_set_arp(&ui, true, 120);
    ui_render(&ui, &settings, true, 0, 60, 0, lines);
    assert(ui_home_row_count(&ui) == 8);
    assert(strcmp(lines[0], "TRS CH01") == 0);
    assert(strcmp(lines[1], "ARP: ON") == 0);
    assert(strcmp(lines[2], "NORMAL / UP") == 0);
    assert(strcmp(lines[3], "BPM: 120") == 0);
    assert(strcmp(lines[4], "RATE: 1/8") == 0);
    for (unsigned i = 0; i <= ui_home_row_count(&ui); ++i)
        assert(strlen(lines[i]) <= 16);

    for (unsigned i = 0; i < UI_ROWS; ++i)
        ui_step(&ui, (ui_event_t){.rotation = 1}, &settings);
    while (ui_scroll_active(&ui)) ui_scroll_advance(&ui);
    assert(ui.home_first == 5 && ui.home_px == 5 * UI_HOME_LINE_PX);

    settings.midi_input = MIDI_INPUT_USB;
    ui_render(&ui, &settings, true, 0, 60, 0, lines);
    assert(strcmp(lines[0], "USB CH01") == 0);
    assert(strcmp(lines[1], "ARP: ON") == 0);

    ui_home_set_arp(&ui, false, 240);
    assert(ui_home_row_count(&ui) == 5);
    assert(ui.home_first == 2 && ui.home_px == 2 * UI_HOME_LINE_PX);
    ui_render(&ui, &settings, true, 0, 60, 0, lines);
    assert(strcmp(lines[0], "USB CH01") == 0);
    assert(strcmp(lines[1], "ARP: OFF") == 0);
    assert(strncmp(lines[2], "NOTE:", 5) == 0);
    assert(strncmp(lines[5], "CURVE:", 6) == 0);
    assert(lines[6][0] == '\0');

    ui_home_set_arp(&ui, true, 240);
    ui_step(&ui, (ui_event_t){.panic = true}, &settings);
    assert(ui.home_px == 0 && ui.home_first == 0);
    ui_render(&ui, &settings, true, 0, 60, 0, lines);
    assert(ui_home_row_count(&ui) == 9);
    assert(strcmp(lines[1], "PANIC: STOPPED") == 0);
    assert(strcmp(lines[2], "ARP: ON") == 0);
    assert(strcmp(lines[4], "BPM: 240") == 0);
    assert(strncmp(lines[9], "CURVE:", 6) == 0);
    ui_step(&ui, (ui_event_t){.enter = true}, &settings);
    ui_render(&ui, &settings, true, 0, 60, 0, lines);
    assert(strcmp(lines[0], "SETTINGS") == 0);
}

static void begin_page_item(ui_t *ui, ui_settings_t *settings, ui_home_item_t item)
{
    ui_home_set_arp(ui, true, 120);
    ui_enable_direct_edit(ui);
    ui_show_arp_overview(ui);
    for (unsigned i = 0; i < UI_ROWS && ui->home_selection != item; ++i)
        event(ui, settings, 1, false, false);
    assert(ui->home_selection == item);
    event(ui, settings, 0, true, false);
    assert(ui->screen == UI_EDIT);
}

static void test_arp_pattern_menu(void)
{
    ui_t ui;
    ui_settings_t settings = defaults();
    char lines[UI_ROWS][UI_COLS];
    ui_init(&ui);
    assert(ui.home_arp.pattern == ARP_PATTERN_UP);
    begin_page_item(&ui, &settings, UI_HOME_ITEM_PATTERN);
    event(&ui, &settings, 1, false, false);
    ui_render(&ui, &settings, true, 0, -1, 0, lines);
    assert(strcmp(lines[2], "ORDER: DOWN") == 0);
    assert(ui.home_arp.pattern == ARP_PATTERN_DOWN);
    event(&ui, &settings, 0, false, true);
    assert(ui.screen == UI_HOME && ui.home_arp.pattern == ARP_PATTERN_UP);
    event(&ui, &settings, 0, true, false);
    for (unsigned i = 0; i < 8; ++i) event(&ui, &settings, 1, false, false);
    event(&ui, &settings, 0, true, false);
    assert(ui.screen == UI_HOME && ui.home_arp.pattern == ARP_PATTERN_AS_PLAYED);
    assert(ui.storage_request == UI_STORAGE_NONE);
    ui_step(&ui, (ui_event_t){.panic = true}, &settings);
    assert(ui.home_arp.pattern == ARP_PATTERN_AS_PLAYED);
}


static void test_arp_rate_menu(void)
{
    ui_t ui;
    ui_settings_t settings = defaults();
    char lines[UI_ROWS][UI_COLS];
    ui_init(&ui);
    ui.home_arp.pattern = ARP_PATTERN_DOWN;
    assert(ui.home_arp.rate == ARP_RATE_EIGHTH);
    begin_page_item(&ui, &settings, UI_HOME_ITEM_RATE);
    event(&ui, &settings, 1, false, false);
    ui_render(&ui, &settings, true, 0, -1, 0, lines);
    assert(strcmp(lines[3], "STEP: 1/8T") == 0);
    assert(ui.home_arp.rate == ARP_RATE_EIGHTH_TRIPLET);
    event(&ui, &settings, 0, false, true);
    assert(ui.screen == UI_HOME && ui.home_arp.rate == ARP_RATE_EIGHTH);
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, false, false);
    event(&ui, &settings, 1, false, false);
    event(&ui, &settings, 0, true, false);
    assert(ui.screen == UI_HOME && ui.home_arp.rate == ARP_RATE_SIXTEENTH);
    assert(ui.home_arp.pattern == ARP_PATTERN_DOWN && ui.storage_request == UI_STORAGE_NONE);
    ui_step(&ui, (ui_event_t){.panic = true}, &settings);
    assert(ui.home_arp.rate == ARP_RATE_SIXTEENTH);
}


static void test_direct_home_edit(void)
{
    ui_t ui;
    ui_settings_t settings = defaults();
    char lines[UI_ROWS][UI_COLS];
    ui_init(&ui);
    ui_home_set_arp(&ui, true, 120);
    ui_enable_direct_edit(&ui);
    assert(ui.home_selection == UI_HOME_ITEM_ARP && ui_home_selected_row(&ui) == 1);
    event(&ui, &settings, 0, true, false);
    assert(ui.screen == UI_HOME);

    event(&ui, &settings, 1, false, false);
    assert(ui.home_selection == UI_HOME_ITEM_PATTERN);
    event(&ui, &settings, 0, true, false);
    assert(ui.screen == UI_EDIT);
    event(&ui, &settings, 1, false, false);
    ui_render(&ui, &settings, true, 0, -1, 0, lines);
    assert(strcmp(lines[1], "ARP PATTERN") == 0 && strcmp(lines[3], "DOWN") == 0);
    assert(ui.home_arp.pattern == ARP_PATTERN_DOWN);
    event(&ui, &settings, 0, true, false);
    assert(ui.screen == UI_HOME && ui.home_arp.pattern == ARP_PATTERN_DOWN);
    assert(ui.home_selection == UI_HOME_ITEM_PATTERN && ui.home_first == 0);

    event(&ui, &settings, 1, false, false);
    event(&ui, &settings, 0, true, false);
    assert(ui.screen == UI_HOME && ui.home_selection == UI_HOME_ITEM_BPM);
    event(&ui, &settings, 1, false, false);
    assert(ui.home_selection == UI_HOME_ITEM_RATE && ui.home_first == 1);
    while (ui_scroll_active(&ui)) ui_scroll_advance(&ui);
    assert(ui.home_px == UI_HOME_LINE_PX && ui_home_selected_row(&ui) == 4);
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, false, false);
    assert(ui.home_arp.rate == ARP_RATE_EIGHTH_TRIPLET);
    event(&ui, &settings, 1, false, false);
    assert(ui.home_arp.rate == ARP_RATE_SIXTEENTH);
    event(&ui, &settings, 0, false, true);
    assert(ui.screen == UI_HOME && ui.home_arp.rate == ARP_RATE_EIGHTH);
    assert(ui.home_selection == UI_HOME_ITEM_RATE && ui.home_px == UI_HOME_LINE_PX);

    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, false, false);
    event(&ui, &settings, 0, true, false);
    assert(ui.screen == UI_HOME && ui.home_arp.rate == ARP_RATE_EIGHTH_TRIPLET);
    assert(ui.home_selection == UI_HOME_ITEM_RATE && !ui_scroll_active(&ui));

    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, false, false);
    event(&ui, &settings, 0, true, false);
    assert(ui.screen == UI_HOME && ui.home_arp.rate == ARP_RATE_SIXTEENTH);

    /* AUX OFFの経路と同様に編集を取り消してから、表示行を更新する。 */
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, false, false);
    assert(ui.home_arp.rate == ARP_RATE_SIXTEENTH_TRIPLET);
    assert(ui_cancel_arp_edit(&ui));
    ui_home_set_arp(&ui, false, 120);
    assert(!ui_cancel_arp_edit(&ui));
    assert(ui.screen == UI_HOME && ui.home_arp.rate == ARP_RATE_SIXTEENTH);
    assert(ui.home_selection == UI_HOME_ITEM_NONE && ui_home_selected_row(&ui) == 0);
    assert(ui.home_first == 0);
    event(&ui, &settings, 1, false, false);
    assert(ui.home_selection == UI_HOME_ITEM_NONE && !ui_scroll_active(&ui));
    event(&ui, &settings, 0, true, false);
    assert(ui.screen == UI_MENU);
    ui_render(&ui, &settings, true, 0, -1, 0, lines);
    assert(strcmp(lines[1], ">MIDI CHANNEL") == 0);
    event(&ui, &settings, 0, false, true);
    assert(ui.screen == UI_HOME && ui.home_selection == UI_HOME_ITEM_NONE);

    ui_home_set_arp(&ui, true, 120);
    for (unsigned i = 0; i < 12; ++i) event(&ui, &settings, 1, false, false);
    assert(ui.home_selection == UI_HOME_ITEM_MENU);
    event(&ui, &settings, -1, false, false);
    assert(ui.home_selection == UI_HOME_ITEM_CLOCK);
    event(&ui, &settings, -1, false, false);
    assert(ui.home_selection == UI_HOME_ITEM_HOLD);
    event(&ui, &settings, -1, false, false);
    assert(ui.home_selection == UI_HOME_ITEM_GATE_LENGTH);
    event(&ui, &settings, -1, false, false);
    assert(ui.home_selection == UI_HOME_ITEM_ACCENT_LEVEL);
    event(&ui, &settings, -1, false, false);
    assert(ui.home_selection == UI_HOME_ITEM_ACCENT_MODE);
    event(&ui, &settings, -1, false, false);
    assert(ui.home_selection == UI_HOME_ITEM_OCTAVE);
    event(&ui, &settings, -1, false, false);
    assert(ui.home_selection == UI_HOME_ITEM_RHYTHM);
    event(&ui, &settings, -1, false, false);
    assert(ui.home_selection == UI_HOME_ITEM_MODE);
    event(&ui, &settings, -1, false, false);
    assert(ui.home_selection == UI_HOME_ITEM_RATE);
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, false, false);
    assert(ui.home_arp.rate == ARP_RATE_SIXTEENTH_TRIPLET);
    (void)ui_step(&ui, (ui_event_t){.panic = true, .enter = true, .rotation = 1}, &settings);
    assert(ui.screen == UI_HOME && ui.home_direct_edit && ui.home_px == 0);
    assert(ui.home_edit == UI_HOME_ITEM_NONE && ui.home_arp.rate == ARP_RATE_SIXTEENTH);
    ui_render(&ui, &settings, true, 0, -1, 0, lines);
    assert(strcmp(lines[0], "TRS CH01") == 0);
    assert(strcmp(lines[1], "PANIC: STOPPED") == 0 && ui_home_selected_row(&ui) == 1);
}

static void test_oled_selected_row_clipping(void)
{
    ui_t ui;
    ui_settings_t settings = defaults();
    char lines[UI_ROWS][UI_COLS];
    ui_oled_t plain, highlighted, title_reference;
    ui_init(&ui);
    ui_home_set_arp(&ui, true, 120);
    ui_enable_direct_edit(&ui);
    ui_render(&ui, &settings, true, 0, -1, 0, lines);
    ui_oled_init(&plain);
    ui_oled_init(&highlighted);
    ui_oled_init(&title_reference);
    ui_oled_text(&title_reference, lines, 1);

    const unsigned samples[][2] = {{0, 2}, {21, 2}, {23, 5}, {67, 6}, {48, 1}};
    for (unsigned i = 0; i < sizeof samples / sizeof samples[0]; ++i) {
        unsigned offset = samples[i][0], row = samples[i][1];
        unsigned count = ui_home_row_count(&ui);
        ui_oled_screen(&plain, lines, count, offset, 0, false);
        ui_oled_screen(&highlighted, lines, count, offset, row, false);
        assert(plain.start_line == highlighted.start_line);
        for (unsigned y = 0; y < 64; ++y) {
            unsigned physical_y = (y + plain.start_line) % 64;
            unsigned mask = 1u << (physical_y % 8);
            unsigned page = physical_y / 8;
            bool inverted = y >= 16 && y + offset >= row * 16 &&
                y + offset < (row + 1) * 16;
            for (unsigned x = 0; x < 128; ++x) {
                bool changed = ((plain.frame[page * 128 + x] ^
                                  highlighted.frame[page * 128 + x]) & mask) != 0;
                assert(changed == inverted);
                if (y < 16) {
                    bool pixel = (plain.frame[page * 128 + x] & mask) != 0;
                    bool normal = (title_reference.frame[(y / 8) * 128 + x] &
                                   (1u << (y % 8))) != 0;
                    assert(pixel == normal);
                }
            }
        }
    }
}

static void test_fixed_midi_arp_header(void)
{
    ui_t ui;
    ui_settings_t settings = defaults();
    char lines[UI_ROWS][UI_COLS];
    ui_oled_t oled, reference;
    ui_init(&ui);
    ui_enable_direct_edit(&ui);
    ui_oled_init(&oled);
    ui_oled_init(&reference);
    const char *const expected[][2] = {
        {"TRS CH16", "TRS CH16"},
        {"USB CH09", "USB CH09"}
    };
    for (unsigned source = 0; source < 2; ++source) {
        settings.midi_input = source ? MIDI_INPUT_USB : MIDI_INPUT_TRS;
        settings.midi.channel = source ? 9 : 16;
        for (unsigned enabled = 0; enabled < 2; ++enabled) {
            ui_home_set_arp(&ui, enabled != 0, 120);
            ui_render(&ui, &settings, true, 0, -1, 0, lines);
            assert(strcmp(lines[0], expected[source][enabled]) == 0);
            ui_oled_text(&reference, lines, 1);
            for (unsigned offset = 0; offset <= 48; ++offset) {
                ui_oled_screen(&oled, lines, ui_home_row_count(&ui), offset, 3, false);
                for (unsigned y = 0; y < UI_HOME_LINE_PX; ++y) {
                    unsigned mapped = (y + oled.start_line) % 64;
                    for (unsigned x = 0; x < 128; ++x) {
                        unsigned actual = (oled.frame[(mapped / 8) * 128 + x] >> (mapped % 8)) & 1u;
                        unsigned wanted = (reference.frame[(y / 8) * 128 + x] >> (y % 8)) & 1u;
                        assert(actual == wanted);
                    }
                }
            }
        }
    }
}

static void test_chord_editing(void)
{
    ui_t ui;
    ui_settings_t settings = defaults();
    char lines[UI_ROWS][UI_COLS];
    ui_init(&ui);
    ui_home_set_arp(&ui, true, 120);
    ui_enable_direct_edit(&ui);
    assert(ui.home_arp.mode == ARP_MODE_NORMAL && ui.home_arp.chord == ARP_CHORD_MAJOR);
    unsigned normal_rows = ui_home_row_count(&ui);
    for (unsigned i = 0; i < 4; ++i) event(&ui, &settings, 1, false, false);
    assert(ui.home_selection == UI_HOME_ITEM_MODE);
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, false, false);
    assert(ui.home_arp.mode == ARP_MODE_CHORD && ui_home_row_count(&ui) == normal_rows + 1);
    event(&ui, &settings, 0, false, true);
    assert(ui.home_arp.mode == ARP_MODE_NORMAL && ui_home_row_count(&ui) == normal_rows);
    assert(ui.home_selection == UI_HOME_ITEM_MODE);
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, false, false);
    event(&ui, &settings, 0, true, false);
    assert(ui.screen == UI_HOME && ui.home_selection == UI_HOME_ITEM_MODE);
    event(&ui, &settings, 1, false, false);
    assert(ui.home_selection == UI_HOME_ITEM_CHORD);
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, false, false);
    assert(ui.home_arp.chord == ARP_CHORD_MINOR);
    event(&ui, &settings, 0, true, false);
    assert(ui.screen == UI_HOME && ui.home_selection == UI_HOME_ITEM_CHORD);
    ui_render(&ui, &settings, true, 0, -1, 0, lines);
    assert(strcmp(lines[0], "TRS CH01") == 0);
    assert(strcmp(lines[2], "CHORD / UP") == 0);
    assert(strcmp(lines[6], "CHORD: MINOR") == 0);
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, false, false);
    assert(ui.home_arp.chord == ARP_CHORD_DIM);
    assert(ui_cancel_arp_edit(&ui));
    ui_home_set_arp(&ui, false, 120);
    assert(ui.home_arp.chord == ARP_CHORD_MINOR && ui.home_selection == UI_HOME_ITEM_NONE);
    ui_home_set_arp(&ui, true, 120);
    for (unsigned i = 0; i < 5; ++i) event(&ui, &settings, 1, false, false);
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, false, false);
    (void)ui_step(&ui, (ui_event_t){.panic = true}, &settings);
    assert(ui.screen == UI_HOME && ui.home_arp.chord == ARP_CHORD_MINOR);

    ui_init(&ui);
    ui.home_arp.mode = ARP_MODE_CHORD;
    begin_page_item(&ui, &settings, UI_HOME_ITEM_CHORD);
    event(&ui, &settings, 1, false, false);
    assert(ui.home_arp.chord == ARP_CHORD_MINOR);
    event(&ui, &settings, 0, false, true);
    assert(ui.screen == UI_HOME && ui.home_arp.chord == ARP_CHORD_MAJOR);
}

static void test_diatonic_editing(void)
{
    ui_t ui;
    ui_settings_t settings = defaults();
    char lines[UI_ROWS][UI_COLS];
    ui_init(&ui);
    ui_home_set_arp(&ui, true, 120);
    ui_enable_direct_edit(&ui);
    unsigned normal_rows = ui_home_row_count(&ui);
    for (unsigned i = 0; i < 4; ++i) event(&ui, &settings, 1, false, false);
    assert(ui.home_selection == UI_HOME_ITEM_MODE);
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, false, false);
    event(&ui, &settings, 1, false, false);
    assert(ui.home_arp.mode == ARP_MODE_DIATONIC);
    event(&ui, &settings, 0, true, false);
    assert(ui.home_selection == UI_HOME_ITEM_MODE && ui_home_row_count(&ui) == normal_rows + 4);
    for (unsigned i = 0; i < 4; ++i) {
        event(&ui, &settings, 1, false, false);
        assert(ui.home_selection == (ui_home_item_t)(UI_HOME_ITEM_KEY + i));
        event(&ui, &settings, 0, true, false);
        event(&ui, &settings, 1, false, false);
        assert(ui.screen == UI_EDIT && ui.candidate == 1);
        event(&ui, &settings, 0, true, false);
        assert(ui.screen == UI_HOME && ui.home_selection == (ui_home_item_t)(UI_HOME_ITEM_KEY + i));
    }
    ui_render(&ui, &settings, true, 0, -1, 0, lines);
    assert(strcmp(lines[0], "TRS CH01") == 0);
    assert(strcmp(lines[6], "KEY: C#") == 0 && strcmp(lines[7], "SCALE: NAT MIN") == 0);
    assert(strcmp(lines[8], "VOICING: 4") == 0 && strcmp(lines[9], "OOS: DOWN") == 0);
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, false, false);
    assert(ui.home_arp.diatonic.outside == ARP_OOS_UP);
    event(&ui, &settings, 0, false, true);
    assert(ui.screen == UI_HOME && ui.home_arp.diatonic.outside == ARP_OOS_DOWN);
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, false, false);
    assert(ui_cancel_arp_edit(&ui));
    ui_home_set_arp(&ui, false, 120);
    assert(ui.home_arp.diatonic.outside == ARP_OOS_DOWN &&
           ui.home_selection == UI_HOME_ITEM_NONE);
    ui_home_set_arp(&ui, true, 120);
    for (unsigned i = 0; i < 8; ++i) event(&ui, &settings, 1, false, false);
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, false, false);
    (void)ui_step(&ui, (ui_event_t){.panic = true}, &settings);
    assert(ui.screen == UI_HOME && ui.home_arp.diatonic.outside == ARP_OOS_DOWN);

    ui_init(&ui);
    ui.home_arp.mode = ARP_MODE_DIATONIC;
    begin_page_item(&ui, &settings, UI_HOME_ITEM_KEY);
    event(&ui, &settings, 1, false, false);
    assert(ui.home_arp.diatonic.key == 1);
    event(&ui, &settings, 0, false, true);
    assert(ui.screen == UI_HOME && ui.home_arp.diatonic.key == 0);
}

static void test_rhythm_editing(void)
{
    ui_t ui;
    ui_settings_t settings = defaults();
    char lines[UI_ROWS][UI_COLS];
    ui_init(&ui);
    ui_home_set_arp(&ui, true, 120);
    ui_enable_direct_edit(&ui);
    assert(ui.home_arp.rhythm == RHYTHM_STRAIGHT);
    for (unsigned i = 0; i < 5; ++i) event(&ui, &settings, 1, false, false);
    assert(ui.home_selection == UI_HOME_ITEM_RHYTHM);
    event(&ui, &settings, 0, true, false);
    for (unsigned i = 0; i < 6; ++i) event(&ui, &settings, 1, false, false);
    assert(ui.home_arp.rhythm == RHYTHM_ACID_2);
    event(&ui, &settings, 0, true, false);
    assert(ui.screen == UI_HOME && ui.home_selection == UI_HOME_ITEM_RHYTHM);
    ui_render(&ui, &settings, true, 0, -1, 0, lines);
    assert(strcmp(lines[0], "TRS CH01") == 0 && strcmp(lines[6], "RHYTHM: ACID 2") == 0);

    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, false, false);
    assert(ui.home_arp.rhythm == RHYTHM_ACID_3);
    event(&ui, &settings, 0, false, true);
    assert(ui.home_arp.rhythm == RHYTHM_ACID_2);
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, false, false);
    assert(ui_cancel_arp_edit(&ui));
    ui_home_set_arp(&ui, false, 120);
    assert(ui.home_arp.rhythm == RHYTHM_ACID_2 && ui.home_selection == UI_HOME_ITEM_NONE);
    ui_home_set_arp(&ui, true, 120);
    for (unsigned i = 0; i < 5; ++i) event(&ui, &settings, 1, false, false);
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, false, false);
    assert(ui.home_arp.rhythm == RHYTHM_ACID_3);
    (void)ui_step(&ui, (ui_event_t){.panic = true}, &settings);
    assert(ui.screen == UI_HOME && ui.home_arp.rhythm == RHYTHM_ACID_2);

    ui_init(&ui);
    begin_page_item(&ui, &settings, UI_HOME_ITEM_RHYTHM);
    for (unsigned i = 1; i < RHYTHM_COUNT; ++i) {
        event(&ui, &settings, 1, false, false);
        assert(ui.home_arp.rhythm == (rhythm_id_t)i);
        char expected[UI_COLS];
        snprintf(expected, sizeof expected, "RHYTHM: %.8s", rhythm_preset((rhythm_id_t)i)->name);
        ui_render(&ui, &settings, true, 0, -1, 0, lines);
        assert(strcmp(lines[2], expected) == 0);
    }
    event(&ui, &settings, 1, false, false);
    event(&ui, &settings, 0, true, false);
    assert(ui.screen == UI_HOME && ui.home_arp.rhythm == (rhythm_id_t)(RHYTHM_COUNT - 1));
}

static void test_arp_glide_display(void)
{
    ui_t ui;
    ui_settings_t settings = defaults();
    char lines[UI_ROWS][UI_COLS];
    ui_init(&ui);
    ui_home_set_arp(&ui, true, 120);
    ui_enable_direct_edit(&ui);
    (void)ui_step(&ui, (ui_event_t){.glide_pressed = true}, &settings);
    ui_render(&ui, &settings, true, 500, -1, 0, lines);
    bool mode = false, time = false;
    for (unsigned i = 1; i <= ui_home_row_count(&ui); ++i) {
        mode |= strcmp(lines[i], "GLD: ALWAYS") == 0;
        time |= strcmp(lines[i], "TIME:  500 MS") == 0;
    }
    assert(mode && time);
}

static void test_octave_editing(void)
{
    ui_t ui;
    ui_settings_t settings = defaults();
    char lines[UI_ROWS][UI_COLS];
    ui_init(&ui);
    ui_home_set_arp(&ui, true, 120);
    ui_enable_direct_edit(&ui);
    assert(ui.home_arp.octaves == 1);
    for (unsigned i = 0; i < 6; ++i) event(&ui, &settings, 1, false, false);
    assert(ui.home_selection == UI_HOME_ITEM_OCTAVE);
    event(&ui, &settings, 0, true, false);
    for (unsigned i = 0; i < 4; ++i) event(&ui, &settings, 1, false, false);
    assert(ui.home_arp.octaves == 4);
    ui_render(&ui, &settings, true, 0, -1, 0, lines);
    assert(strcmp(lines[3], "4 OCTAVES") == 0);
    event(&ui, &settings, 0, true, false);
    ui_render(&ui, &settings, true, 0, -1, 0, lines);
    assert(strcmp(lines[7], "OCTAVE: 4") == 0 && ui.home_selection == UI_HOME_ITEM_OCTAVE);
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, -1, false, false);
    assert(ui.home_arp.octaves == 3);
    event(&ui, &settings, 0, false, true);
    assert(ui.home_arp.octaves == 4);
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, -1, false, false);
    assert(ui_cancel_arp_edit(&ui)); /* AUX OFFの取消と同じ経路 */
    assert(ui.home_arp.octaves == 4);
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, -1, false, false);
    (void)ui_step(&ui, (ui_event_t){.panic = true}, &settings);
    assert(ui.screen == UI_HOME && ui.home_arp.octaves == 4);

    ui_init(&ui);
    begin_page_item(&ui, &settings, UI_HOME_ITEM_OCTAVE);
    event(&ui, &settings, 1, false, false);
    assert(ui.home_arp.octaves == 2);
    event(&ui, &settings, 0, true, false);
    assert(ui.screen == UI_HOME && ui.home_arp.octaves == 2);
}

static void test_accent_editing(void)
{
    ui_t ui;
    ui_settings_t settings = defaults();
    char lines[UI_ROWS][UI_COLS];
    ui_init(&ui);
    ui_home_set_arp(&ui, true, 120);
    ui_enable_direct_edit(&ui);
    assert(ui.home_arp.accent_mode == ACCENT_ADD && ui.home_arp.accent_level == 25);
    for (unsigned i = 0; i < 7; ++i) event(&ui, &settings, 1, false, false);
    assert(ui.home_selection == UI_HOME_ITEM_ACCENT_MODE);
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, -1, false, false);
    assert(ui.home_arp.accent_mode == ACCENT_OFF);
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, false, false);
    assert(ui.home_selection == UI_HOME_ITEM_ACCENT_LEVEL);
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, false, false);
    assert(ui.home_arp.accent_level == 30);
    event(&ui, &settings, 0, false, true);
    assert(ui.home_arp.accent_level == 25);
    ui_render(&ui, &settings, true, 0, -1, 0, lines);
    assert(strcmp(lines[8], "ACC MODE: OFF") == 0 && strcmp(lines[9], "ACC LEVEL: 25%") == 0);
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, false, false);
    assert(ui_cancel_arp_edit(&ui) && ui.home_arp.accent_level == 25);

    ui_init(&ui);
    begin_page_item(&ui, &settings, UI_HOME_ITEM_ACCENT_MODE);
    event(&ui, &settings, 1, false, false);
    assert(ui.home_arp.accent_mode == ACCENT_SCALED);
    (void)ui_step(&ui, (ui_event_t){.panic = true}, &settings);
    assert(ui.home_arp.accent_mode == ACCENT_ADD);

    begin_page_item(&ui, &settings, UI_HOME_ITEM_ACCENT_MODE);
    event(&ui, &settings, -1, false, false);
    event(&ui, &settings, 0, true, false);
    begin_page_item(&ui, &settings, UI_HOME_ITEM_RHYTHM);
    event(&ui, &settings, 1, false, false);
    event(&ui, &settings, 0, true, false);
    assert(ui.home_arp.accent_mode == ACCENT_OFF);
}

static void test_gate_length_editing(void)
{
    ui_t ui;
    ui_settings_t settings = defaults();
    char lines[UI_ROWS][UI_COLS];
    ui_init(&ui);
    ui_home_set_arp(&ui, true, 120);
    ui_enable_direct_edit(&ui);
    for (unsigned i = 0; i < 9; ++i) event(&ui, &settings, 1, false, false);
    assert(ui.home_selection == UI_HOME_ITEM_GATE_LENGTH);
    ui_render(&ui, &settings, true, 0, -1, 0, lines);
    assert(strcmp(lines[10], "GATE LEN: 50%") == 0);
    event(&ui, &settings, 0, true, false);
    for (unsigned i = 0; i < 20; ++i) event(&ui, &settings, -1, false, false);
    assert(ui.home_arp.gate_length == 5);
    event(&ui, &settings, 0, false, true);
    assert(ui.home_arp.gate_length == 50);
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, false, false);
    event(&ui, &settings, 0, true, false);
    assert(ui.home_arp.gate_length == 55);
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, false, false);
    assert(ui_cancel_arp_edit(&ui) && ui.home_arp.gate_length == 55);

    ui_init(&ui);
    begin_page_item(&ui, &settings, UI_HOME_ITEM_GATE_LENGTH);
    for (unsigned i = 0; i < 20; ++i) event(&ui, &settings, 1, false, false);
    assert(ui.home_arp.gate_length == 100);
    (void)ui_step(&ui, (ui_event_t){.panic = true}, &settings);
    assert(ui.home_arp.gate_length == 50);
}

static void test_hold_editing(void)
{
    ui_t ui;
    ui_settings_t settings = defaults();
    char lines[UI_ROWS][UI_COLS];
    ui_init(&ui);
    ui_home_set_arp(&ui, true, 120);
    ui_enable_direct_edit(&ui);
    for (unsigned i = 0; i < 10; ++i) event(&ui, &settings, 1, false, false);
    assert(ui.home_selection == UI_HOME_ITEM_HOLD);
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, false, false);
    assert(!ui.home_arp.hold);
    event(&ui, &settings, 0, false, true);
    assert(!ui.home_arp.hold);
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, false, false);
    event(&ui, &settings, 0, true, false);
    assert(ui.home_arp.hold);
    ui_render(&ui, &settings, true, 0, -1, 0, lines);
    assert(strcmp(lines[0], "TRS CH01") == 0 && strcmp(lines[11], "HOLD: ON") == 0);
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, -1, false, false);
    event(&ui, &settings, 0, false, true);
    assert(ui.home_arp.hold);
    event(&ui, &settings, 0, true, false);
    (void)ui_step(&ui, (ui_event_t){.panic = true, .enter = true}, &settings);
    assert(!ui.home_arp.hold && ui.screen == UI_HOME);

    ui_init(&ui);
    ui_home_set_arp(&ui, true, 120);
    ui_show_arp_overview(&ui);
    event(&ui, &settings, 0, true, false);
    (void)ui_step(&ui, (ui_event_t){.gate_pressed = true}, &settings);
    assert(ui.screen == UI_MENU && ui.home_arp.hold);
    event(&ui, &settings, 0, false, true);
    ui_render(&ui, &settings, true, 0, -1, 0, lines);
    assert(strcmp(lines[0], "TRS CH01") == 0);
    (void)ui_step(&ui, (ui_event_t){.gate_pressed = true}, &settings);
    assert(!ui.home_arp.hold);
    ui_home_set_arp(&ui, false, 120);
    ui_render(&ui, &settings, true, 0, -1, 0, lines);
    assert(ui.screen == UI_HOME && !ui.home_arp.hold);
}

static void test_clock_source_editing(void)
{
    ui_t ui;
    ui_settings_t settings = defaults();
    char lines[UI_ROWS][UI_COLS];
    ui_init(&ui);
    ui_home_set_arp(&ui, true, 120);
    ui_enable_direct_edit(&ui);
    for (unsigned i = 0; i < 11; ++i) event(&ui, &settings, 1, false, false);
    assert(ui.home_selection == UI_HOME_ITEM_CLOCK);
    ui_render(&ui, &settings, true, 0, -1, 0, lines);
    assert(strcmp(lines[12], "CLOCK: INT") == 0 && strcmp(lines[3], "BPM: 120") == 0);
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, false, false);
    assert(ui.home_arp.clock_source == ARP_CLOCK_INTERNAL);
    event(&ui, &settings, 0, false, true);
    assert(ui.home_arp.clock_source == ARP_CLOCK_INTERNAL);
    event(&ui, &settings, 0, true, false);
    ui_event_t confirm = {.rotation = 1, .enter = true};
    assert(ui_confirm_clock_source(&ui, &confirm, &settings));
    assert(!confirm.enter && !confirm.rotation && ui.home_arp.clock_source == ARP_CLOCK_EXTERNAL);
    ui.home_arp.hold = true;
    ui_render(&ui, &settings, true, 0, -1, 0, lines);
    assert(strcmp(lines[12], "CLOCK: EXT") == 0);
    assert(strcmp(lines[0], "TRS CH01") == 0 && strcmp(lines[3], "BPM: -- WAIT") == 0);
    static const char *const states[] = {
        "BPM: 1250 WAIT", "BPM: 1250 START", "BPM: 1250 RUN", "BPM: 1250 STOP", "BPM: 1250 LOST"
    };
    ui.home_arp.external_bpm = 1250;
    for (unsigned i = 0; i <= ARP_EXT_LOST; ++i) {
        ui.home_arp.clock_status = (arp_external_status_t)i;
        ui_render(&ui, &settings, true, 0, -1, 0, lines);
        assert(strlen(lines[3]) <= 16 && strcmp(lines[3], states[i]) == 0);
    }

    ui_init(&ui);
    begin_page_item(&ui, &settings, UI_HOME_ITEM_CLOCK);
    event(&ui, &settings, 1, true, false);
    assert(ui.home_arp.clock_source == ARP_CLOCK_EXTERNAL && ui.screen == UI_HOME);
}

static void test_gate_switch_during_playback(void)
{
    const pitch_cv_config_t pitch = {36, 2.0f, 0.0f, 5.0f};
    note_output_t notes;
    midi_control_t midi = {0};
    midi.bend = 8192;
    note_playback_init(&notes, &pitch);
    ui_t ui;
    ui_init(&ui);
    ui_enable_direct_edit(&ui);
    ui_settings_t settings = defaults();
    ui_input_t input;
    ui_input_init(&input, 3, true, true, true, true, 0);

    (void)note_playback_on(&notes, 60, ui.gate_mode, 5000, 0);
    (void)note_output_select_pitch(&notes, 60, false, GLIDE_OFF, 0, GLIDE_TIME_CONSTANT, 0, 8192, 0);
    (void)note_playback_on(&notes, 64, ui.gate_mode, 5000, 1);
    (void)note_output_select_pitch(&notes, 64, true, GLIDE_ALWAYS, 500, GLIDE_TIME_CONSTANT, 0, 8192, 1);
    ui_event_t sampled = ui_buttons_poll(&input, true, true, true, false, 2);
    (void)ui_step(&ui, sampled, &settings);
    assert(ui.gate_mode == NOTE_OUTPUT_LEGATO);
    sampled = ui_buttons_poll(&input, true, true, true, false, 2 + UI_DEBOUNCE_US);
    (void)ui_step(&ui, sampled, &settings);
    assert(ui.gate_mode == NOTE_OUTPUT_RETRIGGER && notes.gate_high && !notes.pending);
    assert(notes.glide.moving && notes.glide.start_us == 1 && notes.glide.duration_us == 500000);
    sampled = ui_buttons_poll(&input, true, true, true, false, 2 + UI_LONG_PRESS_US);
    (void)ui_step(&ui, sampled, &settings);
    assert(ui.gate_mode == NOTE_OUTPUT_RETRIGGER && !sampled.gate_pressed);

    (void)note_playback_on(&notes, 67, ui.gate_mode, 5000, 1010000);
    assert(notes.pending && !notes.gate_high && notes.deadline_us == 1015000);
    (void)ui_step(&ui, (ui_event_t){.gate_pressed = true}, &settings);
    assert(ui.gate_mode == NOTE_OUTPUT_LEGATO && notes.pending && notes.deadline_us == 1015000);
    (void)note_playback_on(&notes, 72, ui.gate_mode, 5000, 1012000);
    assert(notes.pending && notes.deadline_us == 1015000);
    assert(note_output_poll(&notes, 1015000).gate_high);
    assert(!note_playback_on(&notes, 76, ui.gate_mode, 5000, 1016000).gate_changed);

    const ui_screen_t blocked[] = {UI_EDIT, UI_RESET_CONFIRM, UI_PRESET_OVERWRITE};
    for (unsigned i = 0; i < sizeof(blocked) / sizeof(blocked[0]); ++i) {
        ui.screen = blocked[i];
        (void)ui_step(&ui, (ui_event_t){.gate_pressed = true}, &settings);
        assert(ui.gate_mode == NOTE_OUTPUT_LEGATO);
    }
    ui.screen = UI_HOME;
    (void)ui_step(&ui, (ui_event_t){.gate_pressed = true}, &settings);
    (void)note_playback_on(&notes, 77, ui.gate_mode, 5000, 1020000);
    assert(notes.pending);
    (void)ui_step(&ui, (ui_event_t){.gate_pressed = true, .panic = true}, &settings);
    (void)midi_control_panic(&midi, &notes);
    assert(ui.gate_mode == NOTE_OUTPUT_RETRIGGER && ui.home_status == UI_HOME_PANIC);
    assert(!notes.pending && !notes.gate_high && !note_output_poll(&notes, 1025000).gate_changed);
}

static void test_basic_playback_ui(void)
{
    ui_t ui;
    ui_settings_t settings = defaults();
    char lines[UI_ROWS][UI_COLS];
    settings.glide_mode = GLIDE_LEGATO_ONLY;
    ui_init(&ui);
    ui_home_set_arp(&ui, false, 120);
    ui_enable_direct_edit(&ui);
    ui_render(&ui, &settings, true, 350, 60, 0, lines);
    assert(strcmp(lines[0], "TRS CH01") == 0 && strcmp(lines[1], "GATE: LEGATO") == 0);
    assert(strcmp(lines[2], "GLIDE      350ms") == 0);
    assert(lines[3][0] == '\0');
    unsigned displayed;
    assert(ui_home_glide_bar(&ui, UI_GLIDE_BAR_VALUE, 0.0f, &displayed) && displayed == 350);
    assert(ui_home_row_count(&ui) == 3 && ui_home_selected_row(&ui) == 0);
    for (unsigned i = 0; i < UI_ROWS; ++i)
        assert(i < 4 ? strlen(lines[i]) <= 16 : lines[i][0] == '\0');
    ui_render(&ui, &settings, true, 0, -1, 0, lines);
    assert(ui_home_glide_bar(&ui, UI_GLIDE_BAR_VALUE, 0.0f, &displayed) && displayed == 0);
    ui_render(&ui, &settings, true, 5000, -1, 0, lines);
    assert(strcmp(lines[2], "GLIDE     5000ms") == 0);
    assert(ui_home_glide_bar(&ui, UI_GLIDE_BAR_VALUE, 0.0f, &displayed) && displayed == 5000);
    assert(ui_step(&ui, (ui_event_t){.glide_pressed = true, .gate_pressed = true}, &settings));
    assert(settings.glide_mode == GLIDE_OFF && ui.gate_mode == NOTE_OUTPUT_RETRIGGER);
    ui_render(&ui, &settings, false, 521, 60, 0, lines);
    assert(strcmp(lines[1], "GATE: RETRIGGER") == 0);
    assert(strcmp(lines[2], "GLIDE        OFF") == 0);
    assert(ui_home_glide_bar(&ui, UI_GLIDE_BAR_VALUE, 0.5f, &displayed) && displayed == 520);
    assert(ui_home_glide_bar(&ui, UI_GLIDE_BAR_POSITION, 0.5f, &displayed) && displayed == 2500);
    settings.pot_mapping = GLIDE_POT_MAPPING_CUBIC;
    ui_render(&ui, &settings, false, 625, 60, 0, lines);
    assert(ui_home_glide_bar(&ui, UI_GLIDE_BAR_POSITION, 0.5f, &displayed) && displayed == 2500);
    assert(ui_home_glide_bar(&ui, UI_GLIDE_BAR_VALUE, 0.5f, &displayed) && displayed == 630);
    assert(ui_home_glide_bar(&ui, UI_GLIDE_BAR_POSITION, 0.0f, &displayed) && displayed == 0);
    assert(ui_home_glide_bar(&ui, UI_GLIDE_BAR_POSITION, 1.0f, &displayed) && displayed == 5000);
    assert(ui_step(&ui, (ui_event_t){.glide_pressed = true}, &settings));
    assert(settings.glide_mode == GLIDE_LEGATO_ONLY && ui.gate_mode == NOTE_OUTPUT_RETRIGGER);
    (void)ui_step(&ui, (ui_event_t){.gate_pressed = true}, &settings);
    assert(ui.gate_mode == NOTE_OUTPUT_LEGATO);
    ui_render(&ui, &settings, true, 521, 60, 0, lines);
    assert(strcmp(lines[2], "GLIDE      520ms") == 0);

    event(&ui, &settings, 0, true, false);
    assert(ui.screen == UI_MENU);
    assert(!ui_home_glide_bar(&ui, UI_GLIDE_BAR_VALUE, 0.0f, &displayed));
    for (unsigned i = 0; i < 10; ++i) event(&ui, &settings, 1, false, false);
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, true, false);
    assert(ui.gate_mode == NOTE_OUTPUT_RETRIGGER);
    event(&ui, &settings, -1, false, false);
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, -1, false, false);
    event(&ui, &settings, -1, true, false);
    assert(settings.glide_mode == GLIDE_OFF);
    event(&ui, &settings, 0, false, true);
    assert(ui.screen == UI_HOME);
    ui_render(&ui, &settings, false, 350, 60, 0, lines);
    assert(strcmp(lines[2], "GLIDE        OFF") == 0);
    settings.glide_mode = GLIDE_ALWAYS;
    settings.rate_mode = GLIDE_RATE_CONSTANT;
    ui_render(&ui, &settings, false, 350, 60, 0, lines);
    assert(strstr(lines[2], "350ms/oct") && strlen(lines[2]) <= 16);
    assert(ui_step(&ui, (ui_event_t){.glide_pressed = true}, &settings));
    assert(settings.glide_mode == GLIDE_OFF && settings.rate_mode == GLIDE_RATE_CONSTANT);
    (void)ui_step(&ui, (ui_event_t){.panic = true, .gate_pressed = true}, &settings);
    ui_render(&ui, &settings, false, 350, 60, 0, lines);
    assert(strcmp(lines[1], "PANIC: STOPPED") == 0 && ui.gate_mode == NOTE_OUTPUT_RETRIGGER);
    assert(ui_step(&ui, (ui_event_t){.glide_pressed = true}, &settings));
    assert(settings.glide_mode == GLIDE_LEGATO_ONLY && settings.rate_mode == GLIDE_RATE_CONSTANT);
    ui_home_set_arp(&ui, true, 120);
    settings.glide_mode = GLIDE_ALWAYS;
    assert(ui_step(&ui, (ui_event_t){.glide_pressed = true, .gate_pressed = true}, &settings));
    assert(settings.glide_mode == GLIDE_LEGATO_ONLY && ui.gate_mode == NOTE_OUTPUT_LEGATO);

    ui_init(&ui);
    ui_enable_direct_edit(&ui);
    settings.glide_mode = GLIDE_OFF;
    assert(ui_step(&ui, (ui_event_t){.glide_pressed = true}, &settings));
    assert(settings.glide_mode == GLIDE_LEGATO_ONLY);
}

static bool frame_pixel(const ui_oled_t *oled, unsigned x, unsigned y)
{
    return (oled->frame[y / 8u * 128u + x] & (1u << (y % 8u))) != 0;
}

static void assert_arp_badge_frame(const ui_t *ui, const ui_settings_t *settings,
                                  ui_oled_t *oled, ui_arp_badge_t expected)
{
    ui_t display = *ui;
    char lines[UI_ROWS][UI_COLS];
    ui_render(&display, settings, true, 350, -1, 0, lines);
    assert(strcmp(lines[0], settings->midi_input == MIDI_INPUT_MERGE ? "MERGE CH01" : "USB CH16") == 0);
    assert(ui_home_arp_badge(ui) == expected);

    ui_oled_t plain;
    ui_oled_init(&plain);
    static const char text_rows[][32] = {
        ".####. #####. #####.     ##..##",
        "##..## ##..## ##..##     ##..##",
        "##..## ##..## ##..##     ##..##",
        "##..## ##..## ##..##     ##..##",
        "###### #####. #####.     ######",
        "##..## ###... ##....     ##..##",
        "##..## ##.##. ##....     ##..##",
        "##..## ##..## ##....     ##..##",
        "##..## ##..## ##....     ##..##",
    };
    unsigned text_width = expected == UI_ARP_BADGE_HOLD ? 31u : 20u;
    unsigned text_left = 88u + (39u - text_width) / 2u;

    for (unsigned offset = 0; offset <= 9; offset += 9) {
        ui_oled_screen(&plain, lines, 3, offset, 0, false);
        ui_oled_screen_columns(oled, lines, 3, offset, 0, false, 0, 16, expected);
        for (unsigned y = 0; y < 64; ++y) {
            unsigned mapped_y = (y + oled->start_line) % 64;
            for (unsigned x = 0; x < 128; ++x) {
                bool lit = frame_pixel(&plain, x, mapped_y);
                if (expected != UI_ARP_BADGE_NONE && x >= 88u && x <= 126u && y >= 1u && y <= 13u) {
                    assert(!lit); /* ヘッダーの文字とチップは重ならない。 */
                    unsigned inset = (y == 1u || y == 13u) ? 2u : (y == 2u || y == 12u);
                    lit = x >= 88u + inset && x <= 126u - inset;
                    if (x >= text_left && x < text_left + text_width && y >= 3u && y <= 11u)
                        lit = lit && text_rows[y - 3u][x - text_left] != '#';
                }
                assert(frame_pixel(oled, x, mapped_y) == lit);
            }
        }
    }
}

static void test_arp_badge(void)
{
    ui_t ui;
    ui_settings_t settings = defaults();
    settings.midi_input = MIDI_INPUT_USB;
    settings.midi.channel = 16;
    ui_oled_t oled;
    ui_oled_init(&oled);
    ui_init(&ui);
    ui_enable_direct_edit(&ui);
    assert_arp_badge_frame(&ui, &settings, &oled, UI_ARP_BADGE_NONE);
    ui_home_set_arp(&ui, true, 120);
    ui_show_arp_overview(&ui);
    assert_arp_badge_frame(&ui, &settings, &oled, UI_ARP_BADGE_ON);
    (void)ui_step(&ui, (ui_event_t){.gate_pressed = true}, &settings);
    assert_arp_badge_frame(&ui, &settings, &oled, UI_ARP_BADGE_HOLD);
    (void)ui_step(&ui, (ui_event_t){.gate_pressed = true}, &settings);
    assert_arp_badge_frame(&ui, &settings, &oled, UI_ARP_BADGE_ON);
    ui_home_set_arp(&ui, false, 120);
    assert_arp_badge_frame(&ui, &settings, &oled, UI_ARP_BADGE_NONE);
}

static void test_basic_glide_display(void)
{
    ui_t ui;
    ui_settings_t settings = defaults();
    settings.glide_mode = GLIDE_LEGATO_ONLY;
    ui_init(&ui);
    ui_enable_direct_edit(&ui);
    char lines[UI_ROWS][UI_COLS];
    static const struct { unsigned sample, shown; } samples[] = {
        {521, 520}, {524, 520}, {526, 520}, {527, 520}, {528, 530},
        {524, 530}, {523, 530}, {522, 520}, {0, 0}, {5000, 5000}
    };
    for (unsigned i = 0; i < sizeof samples / sizeof samples[0]; ++i) {
        unsigned displayed;
        ui_render(&ui, &settings, true, samples[i].sample, -1, 0, lines);
        assert(ui_home_glide_bar(&ui, UI_GLIDE_BAR_VALUE, 0.0f, &displayed) && displayed == samples[i].shown);
    }

    ui_oled_t bar, text_only;
    ui_oled_init(&bar);
    ui_oled_init(&text_only);
    static const unsigned values[] = {0, 2500, 5000};
    for (unsigned i = 0; i < sizeof values / sizeof values[0]; ++i) {
        ui_render(&ui, &settings, true, values[i], -1, 0, lines);
        ui_oled_screen(&bar, lines, 3, 0, 0, false);
        ui_oled_screen(&text_only, lines, 3, 0, 0, false);
        ui_oled_bar(&bar, values[i], GLIDE_MAX_MS);
        assert(memcmp(bar.frame, text_only.frame, 6u * 128u) == 0);
        for (unsigned y = 48; y < 64; ++y) {
            for (unsigned x = 0; x < 128; ++x) {
                bool within = x >= 2 && x <= 125 && y >= 52 && y <= 59;
                bool lit = within &&
                    (y == 52 || y == 59 || x == 2 || x == 125 || x <= 2 + 61 * i);
                assert(frame_pixel(&bar, x, y) == lit);
            }
        }
    }
    static const char *const glyphs[] = {"m", "s", "o", "c", "t", "?"};
    uint8_t drawn[sizeof glyphs / sizeof glyphs[0]][2u * 128u];
    for (unsigned i = 0; i < sizeof glyphs / sizeof glyphs[0]; ++i) {
        char glyph[UI_ROWS][UI_COLS] = {{0}};
        glyph[0][0] = glyphs[i][0];
        ui_oled_text(&bar, glyph, 1);
        memcpy(drawn[i], bar.frame, sizeof drawn[i]);
        for (unsigned j = 0; j < i; ++j)
            assert(memcmp(drawn[i], drawn[j], sizeof drawn[i]) != 0);
    }
}

static void assert_arp_selection_pixels(const ui_t *ui, char lines[UI_ROWS][UI_COLS],
                                        unsigned row, unsigned column, unsigned width)
{
    unsigned first, end;
    ui_home_selection_columns(ui, lines, &first, &end);
    assert(ui_home_selected_row(ui) == row && first == column && end == column + width);
    ui_oled_t selected, plain;
    ui_oled_init(&selected);
    ui_oled_init(&plain);
    ui_oled_screen_columns(&selected, lines, ui_home_row_count(ui), 0, row, false, first, end,
                           UI_ARP_BADGE_NONE);
    ui_oled_screen(&plain, lines, ui_home_row_count(ui), 0, 0, false);
    for (unsigned y = 0; y < 64; ++y) {
        for (unsigned x = 0; x < 128; ++x) {
            bool flipped = y / 16 == row && x / 8 >= first && x / 8 < end;
            assert(frame_pixel(&selected, x, y) == (frame_pixel(&plain, x, y) != flipped));
        }
    }
}

static void test_arp_overview(void)
{
    ui_t ui;
    ui_settings_t settings = defaults();
    settings.glide_mode = GLIDE_LEGATO_ONLY;
    char lines[UI_ROWS][UI_COLS];
    ui_init(&ui);
    ui_enable_direct_edit(&ui);
    ui_show_arp_overview(&ui);
    ui_home_set_arp(&ui, true, 120);
    ui_render(&ui, &settings, false, 350, -1, 0, lines);
    assert(strcmp(lines[0], "TRS CH01") == 0);
    assert(strcmp(lines[1], "BPM: 120") == 0);
    assert(strcmp(lines[2], "GLIDE OFF  350ms") == 0);
    assert(strcmp(lines[3], "1FINGER: NONE") == 0);
    assert_arp_selection_pixels(&ui, lines, 3, 0, 13);
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, false, false);
    assert(ui.home_arp.mode == ARP_MODE_CHORD);
    event(&ui, &settings, 0, false, true);
    assert(ui.home_arp.mode == ARP_MODE_NORMAL);
    event(&ui, &settings, 1, false, false);
    ui_render(&ui, &settings, false, 350, -1, 0, lines);
    assert(strcmp(lines[1], "1FINGER: NONE") == 0);
    assert(strcmp(lines[2], "ORDER: UP") == 0 && strcmp(lines[3], "STEP: 1/8") == 0);
    assert_arp_selection_pixels(&ui, lines, 1, 0, 13);
    event(&ui, &settings, -1, false, false);
    assert(ui.home_selection == UI_HOME_ITEM_MODE);
    event(&ui, &settings, 1, false, false);

    (void)ui_step(&ui, (ui_event_t){.gate_pressed = true, .glide_pressed = true}, &settings);
    ui_home_set_arp(&ui, true, 240);
    ui_render(&ui, &settings, false, 5000, -1, 0, lines);
    assert(ui.home_selection == UI_HOME_ITEM_PAGE_MODE && ui.home_arp.hold);
    assert(strcmp(lines[0], "TRS CH01") == 0 && strcmp(lines[1], "1FINGER: NONE") == 0);
    event(&ui, &settings, 0, false, true);
    ui_render(&ui, &settings, false, 5000, -1, 0, lines);
    assert(strcmp(lines[1], "BPM: 240") == 0 && strcmp(lines[2], "GLIDE ON  5000ms") == 0);
    settings.rate_mode = GLIDE_RATE_CONSTANT;
    ui.home_arp.clock_source = ARP_CLOCK_EXTERNAL;
    ui.home_arp.clock_status = ARP_EXT_RUNNING;
    ui.home_arp.external_bpm = 103;
    ui_render(&ui, &settings, false, 5000, -1, 0, lines);
    assert(strcmp(lines[1], "EXT 103 RUN") == 0 && strcmp(lines[2], "G ON  5000ms/oct") == 0);

    static const ui_home_item_t common[] = {
        UI_HOME_ITEM_PAGE_MODE, UI_HOME_ITEM_PATTERN, UI_HOME_ITEM_RATE, UI_HOME_ITEM_OCTAVE,
        UI_HOME_ITEM_RHYTHM, UI_HOME_ITEM_GATE_LENGTH
    };
    for (unsigned mode = ARP_MODE_NORMAL; mode < ARP_MODE_COUNT; ++mode) {
        static const char *const names[] = {"1FINGER: NONE", "1FINGER: CHORD", "1FINGER:DIATONIC"};
        ui.home_arp.mode = (arp_mode_t)mode;
        ui.home_arp.pattern = ARP_PATTERN_AS_PLAYED;
        ui.home_arp.accent_mode = ACCENT_SCALED;
        ui.home_arp.accent_level = 100;
        ui_show_arp_overview(&ui);
        ui_render(&ui, &settings, false, 5000, -1, 0, lines);
        assert(strcmp(lines[3], names[mode]) == 0);
        assert_arp_selection_pixels(&ui, lines, 3, 0, (unsigned)strlen(names[mode]));
        for (unsigned i = 0; i < sizeof common / sizeof common[0]; ++i) {
            event(&ui, &settings, 1, false, false);
            assert(ui.home_selection == common[i] && !ui_scroll_active(&ui));
            ui_render(&ui, &settings, false, 5000, -1, 0, lines);
            if (i == 0) {
                assert(strcmp(lines[1], names[mode]) == 0);
                assert_arp_selection_pixels(&ui, lines, 1, 0, (unsigned)strlen(names[mode]));
            }
            for (unsigned row = 0; row < 4; ++row) assert(strlen(lines[row]) <= 16);
        }
        event(&ui, &settings, 1, false, false);
        if (mode == ARP_MODE_CHORD) {
            assert(ui.home_selection == UI_HOME_ITEM_CHORD);
            ui_render(&ui, &settings, false, 0, -1, 0, lines);
            assert(strcmp(lines[1], "CHORD: MAJOR") == 0 && !lines[2][0] && !lines[3][0]);
            event(&ui, &settings, 1, false, false);
        } else if (mode == ARP_MODE_DIATONIC) {
            assert(ui.home_selection == UI_HOME_ITEM_KEY);
            ui_render(&ui, &settings, false, 0, -1, 0, lines);
            assert(strcmp(lines[3], "CHORD NOTES: 3") == 0);
            event(&ui, &settings, 1, false, false);
            assert(ui.home_selection == UI_HOME_ITEM_SCALE);
            event(&ui, &settings, 1, false, false);
            assert(ui.home_selection == UI_HOME_ITEM_VOICING);
            event(&ui, &settings, 1, false, false);
        }
        assert(ui.home_selection == UI_HOME_ITEM_ACCENT_MODE);
        ui_render(&ui, &settings, false, 0, -1, 0, lines);
        assert(strcmp(lines[1], "ACC MODE: SCALED") == 0);
        assert(strcmp(lines[2], "ACCENT LVL:100%") == 0 && !lines[3][0]);
        event(&ui, &settings, -1, false, false);
        assert(ui.home_selection == (mode == ARP_MODE_NORMAL ? UI_HOME_ITEM_GATE_LENGTH :
                                     mode == ARP_MODE_CHORD ? UI_HOME_ITEM_CHORD : UI_HOME_ITEM_VOICING));
    }

    ui_show_arp_overview(&ui);
    event(&ui, &settings, 1, false, false);
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, -1, false, false);
    assert(ui.home_arp.mode == ARP_MODE_CHORD);
    event(&ui, &settings, 0, true, false);
    assert(ui.home_selection == UI_HOME_ITEM_PAGE_MODE && ui.home_arp.mode == ARP_MODE_CHORD);
    for (unsigned i = 0; i < 10; ++i) event(&ui, &settings, 1, false, false);
    assert(ui.home_selection == UI_HOME_ITEM_MENU);
    ui_render(&ui, &settings, false, 0, -1, 0, lines);
    assert(strcmp(lines[1], "CLOCK: EXT") == 0 && strcmp(lines[2], "SETTINGS") == 0 && !lines[3][0]);
    event(&ui, &settings, 0, true, false);
    assert(ui.screen == UI_MENU);
    for (unsigned i = 0; i < 10; ++i) event(&ui, &settings, 1, false, false);
    ui_render(&ui, &settings, false, 350, -1, 0, lines);
    assert(strcmp(lines[2], ">OUT OF SCALE") == 0 && strcmp(lines[3], "IGNORE") == 0);
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, false, false);
    ui_render(&ui, &settings, false, 350, -1, 0, lines);
    assert(strcmp(lines[1], "OUT OF SCALE") == 0 && strcmp(lines[3], "DOWN") == 0);
    event(&ui, &settings, 0, false, true);
    event(&ui, &settings, 0, false, true);
    assert(ui.home_selection == UI_HOME_ITEM_MODE);
    (void)ui_step(&ui, (ui_event_t){.panic = true, .gate_pressed = true}, &settings);
    assert(!ui.home_arp.hold);
    ui_render(&ui, &settings, false, 350, -1, 0, lines);
    assert(strcmp(lines[3], "PANIC: STOPPED") == 0);
    ui_home_set_arp(&ui, false, 120);
    ui_render(&ui, &settings, false, 350, -1, 0, lines);
    unsigned value;
    assert(strcmp(lines[0], "TRS CH01") == 0 && ui_home_glide_bar(&ui, UI_GLIDE_BAR_VALUE, 0.0f, &value));
    assert(settings.glide_mode == GLIDE_LEGATO_ONLY);
}

static void test_direct_edit_blink(void)
{
    ui_t ui;
    ui_settings_t settings = defaults();
    ui_edit_blink_t blink = {0};
    char lines[UI_ROWS][UI_COLS];
    ui_init(&ui);
    ui_enable_direct_edit(&ui);
    ui_show_arp_overview(&ui);
    ui_home_set_arp(&ui, true, 120);
    assert(!ui_edit_blink_update(&blink, &ui, 1000));
    assert(ui_highlight_row(&ui, &blink) == 3);

    event(&ui, &settings, 0, true, false);
    assert(ui_edit_blink_update(&blink, &ui, 2000));
    assert(ui_highlight_row(&ui, &blink) == 0);
    ui_render(&ui, &settings, false, 0, -1, 0, lines);
    event(&ui, &settings, 1, false, false);
    event(&ui, &settings, 1, false, false);
    ui_render(&ui, &settings, false, 0, -1, 0, lines);
    assert(strcmp(lines[3], "1FINGER:DIATONIC") == 0);
    assert(!ui_edit_blink_update(&blink, &ui, 501999));
    assert(ui_edit_blink_update(&blink, &ui, 502000));
    assert(ui_highlight_row(&ui, &blink) == 3);
    assert_arp_selection_pixels(&ui, lines, 3, 0, 16);
    assert(ui_edit_blink_update(&blink, &ui, 1002000));
    assert(ui_highlight_row(&ui, &blink) == 0);
    event(&ui, &settings, 0, false, true);
    assert(ui_edit_blink_update(&blink, &ui, 1002001));
    assert(ui_highlight_row(&ui, &blink) == 3);

    for (unsigned i = 0; i < 9; ++i) event(&ui, &settings, 1, false, false);
    assert(ui.home_selection == UI_HOME_ITEM_CLOCK);
    event(&ui, &settings, 0, true, false);
    assert(ui_edit_blink_update(&blink, &ui, 1100000));
    assert(ui_highlight_row(&ui, &blink) == 0 && ui_home_visible(&ui));
    ui_render(&ui, &settings, false, 0, -1, 0, lines);
    assert(strcmp(lines[1], "CLOCK: INT") == 0);
    assert(ui_edit_blink_update(&blink, &ui, 1600000));
    assert(ui_highlight_row(&ui, &blink) == 1);
    unsigned first, end;
    ui_home_selection_columns(&ui, lines, &first, &end);
    assert(first == 0 && end == strlen(lines[1]));
    event(&ui, &settings, 0, false, true);
    assert(ui_edit_blink_update(&blink, &ui, 1600001));
    assert(ui_highlight_row(&ui, &blink) == ui_home_selected_row(&ui));

    event(&ui, &settings, 0, true, false);
    assert(ui_edit_blink_update(&blink, &ui, 1700000));
    assert(ui_highlight_row(&ui, &blink) == 0);
    (void)ui_step(&ui, (ui_event_t){.panic = true}, &settings);
    assert(ui_edit_blink_update(&blink, &ui, 1800000));
    assert(!ui_edit_blink_update(&blink, &ui, 2800000));
    assert(ui_highlight_row(&ui, &blink) == 3);
}

static void assert_menu_items(ui_t *ui, ui_settings_t *settings,
                              const char *const items[], unsigned count)
{
    char lines[UI_ROWS][UI_COLS];
    for (unsigned i = 0; i < count; ++i) {
        ui_render(ui, settings, true, 0, -1, 0, lines);
        unsigned row = 1 + ui->selected - ui->menu_first;
        assert(lines[row][0] == '>' && strcmp(lines[row] + 1, items[i]) == 0);
        for (unsigned j = 0; j < 4; ++j) assert(strlen(lines[j]) <= 16);
        for (unsigned j = 4; j < UI_ROWS; ++j) assert(!lines[j][0]);
        event(ui, settings, 1, false, false);
    }
    assert(ui->selected == count - 1);
}

static void test_separated_settings(void)
{
    static const char *const basic[] = {
        "MIDI CHANNEL", "MIDI INPUT", "BEND RANGE", "ASSIGN SOURCE", "ASSIGN CC",
        "ASSIGN SMOOTH", "GLIDE RATE MODE", "GLIDE CURVE", "POT MAPPING", "GLIDE MODE",
        "GATE MODE", "RETRIGGER LOW", "GLIDE BAR", "SAVE SETTINGS", "RESET SETTINGS", "LOAD PRESET", "SAVE PRESET"
    };
    static const char *const arp[] = {
        "MIDI CHANNEL", "MIDI INPUT", "BEND RANGE", "ASSIGN SOURCE", "ASSIGN CC",
        "ASSIGN SMOOTH", "GLIDE RATE MODE", "GLIDE CURVE", "POT MAPPING", "GLIDE MODE",
        "OUT OF SCALE", "SAVE SETTINGS", "RESET SETTINGS", "LOAD PRESET", "SAVE PRESET"
    };
    ui_t ui;
    ui_settings_t settings = defaults();
    ui_init(&ui);
    ui_enable_direct_edit(&ui);
    event(&ui, &settings, 0, true, false);
    assert_menu_items(&ui, &settings, basic, sizeof basic / sizeof basic[0]);

    ui_home_set_arp(&ui, true, 120);
    ui_show_arp_overview(&ui);
    assert(ui.screen == UI_HOME);
    for (unsigned i = 0; i < UI_ROWS && ui.home_selection != UI_HOME_ITEM_MENU; ++i)
        event(&ui, &settings, 1, false, false);
    assert(ui.home_selection == UI_HOME_ITEM_MENU);
    event(&ui, &settings, 0, true, false);
    assert_menu_items(&ui, &settings, arp, sizeof arp / sizeof arp[0]);
    event(&ui, &settings, -1, false, false);
    event(&ui, &settings, -1, false, false);
    event(&ui, &settings, -1, false, false);
    event(&ui, &settings, -1, true, false);
    event(&ui, &settings, 1, false, false);
    assert(ui.home_arp.diatonic.outside == ARP_OOS_DOWN);
    ui_home_set_arp(&ui, false, 120);
    assert(ui.screen == UI_HOME && ui.home_arp.diatonic.outside == ARP_OOS_IGNORE);

    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, true, false);
    event(&ui, &settings, 1, false, false);
    assert(ui.screen == UI_EDIT && settings.midi_input == MIDI_INPUT_TRS);
    ui_home_set_arp(&ui, true, 120);
    assert(ui.screen == UI_HOME && settings.midi_input == MIDI_INPUT_TRS);

    /* ARPの共有値を確定し、通常演奏の同じ編集項目で読み出す。 */
    ui_show_arp_overview(&ui);
    for (unsigned i = 0; i < UI_ROWS && ui.home_selection != UI_HOME_ITEM_MENU; ++i)
        event(&ui, &settings, 1, false, false);
    assert(ui.home_selection == UI_HOME_ITEM_MENU);
    event(&ui, &settings, 0, true, false);
    for (unsigned i = 0; i < 8; ++i) event(&ui, &settings, 1, false, false);
    event(&ui, &settings, 0, true, false);
    uint32_t before = settings.pot_mapping;
    event(&ui, &settings, before ? -1 : 1, true, false);
    assert(settings.pot_mapping != before);
    ui_home_set_arp(&ui, false, 120);
    event(&ui, &settings, 0, true, false);
    for (unsigned i = 0; i < 8; ++i) event(&ui, &settings, 1, false, false);
    event(&ui, &settings, 0, true, false);
    assert(ui.candidate == settings.pot_mapping);
    (void)ui_step(&ui, (ui_event_t){.panic = true}, &settings);
    assert(ui.screen == UI_HOME && ui.home_status == UI_HOME_PANIC);
}

static void enter_preset_menu(ui_t *ui, ui_settings_t *settings, bool enabled, bool save)
{
    ui_init(ui);
    ui_enable_direct_edit(ui);
    ui_home_set_arp(ui, enabled, 120);
    if (enabled) {
        ui_show_arp_overview(ui);
        for (unsigned i = 0; i < UI_ROWS && ui->home_selection != UI_HOME_ITEM_MENU; ++i)
            event(ui, settings, 1, false, false);
        assert(ui->home_selection == UI_HOME_ITEM_MENU);
    }
    event(ui, settings, 0, true, false);
    for (unsigned i = 0; i < (enabled ? 13u : 15u) + (save ? 1u : 0u); ++i)
        event(ui, settings, 1, false, false);
    event(ui, settings, 0, true, false);
    assert(ui->screen == UI_PRESET_SELECT && ui->preset_slot == 1 && ui->preset_saving == save);
}

static void test_preset_ui(void)
{
    ui_t ui;
    ui_settings_t settings = defaults();
    enter_preset_menu(&ui, &settings, false, false);
    ui.stopped = true;
    ui.preset_used = 1u;
    assert_settings_screen(&ui, &settings, "LOAD PRESET", "< PRESET 1 >", "SAVED", "ENTER: LOAD");
    assert(ui_highlight_row(&ui, &(ui_edit_blink_t){0}) == 1u);
    event(&ui, &settings, -1, false, false);
    for (unsigned slot = 1; slot <= PRESET_SLOT_COUNT; ++slot) {
        assert(ui.preset_slot == slot && ui.storage_request == UI_STORAGE_NONE);
        assert(settings.midi.assign_source == ASSIGN_CC1);
        event(&ui, &settings, 1, false, false);
    }
    assert_settings_screen(&ui, &settings, "LOAD PRESET", "< PRESET 8 >", "EMPTY", "ENTER: LOAD");
    event(&ui, &settings, 0, true, false);
    assert(ui.storage_request == UI_STORAGE_PRESET_LOAD);
    ui.storage_request = UI_STORAGE_NONE;
    ui.screen = UI_PRESET_RESULT;
    ui.preset_result = PRESET_EMPTY;
    assert_settings_screen(&ui, &settings, "PRESET 8", "EMPTY", "", "ENTER / BACK");
    event(&ui, &settings, 0, false, true);
    assert(ui.screen == UI_HOME);

    enter_preset_menu(&ui, &settings, true, true);
    ui.home_arp.hold = true;
    ui.stopped = false;
    ui.preset_used = 1u;
    event(&ui, &settings, 1, false, false);
    assert_settings_screen(&ui, &settings, "SAVE PRESET", "< PRESET 2 >", "EMPTY", "ENTER: SAVE");
    event(&ui, &settings, 0, true, false);
    assert(ui.storage_request == UI_STORAGE_PRESET_SAVE);
    ui.storage_request = UI_STORAGE_NONE;
    event(&ui, &settings, -1, false, false);
    event(&ui, &settings, 0, true, false);
    assert_settings_screen(&ui, &settings, "OVERWRITE?", "PRESET 1", "ENTER: SAVE", "BACK: CANCEL");
    assert(ui.storage_request == UI_STORAGE_NONE);
    event(&ui, &settings, 1, false, false);
    assert(ui.preset_slot == 1);
    event(&ui, &settings, 0, false, true);
    assert(ui.screen == UI_PRESET_SELECT && ui.storage_request == UI_STORAGE_NONE);
    assert(ui.home_arp.hold);
    event(&ui, &settings, 0, true, false);
    assert(ui.home_arp.hold);
    event(&ui, &settings, 0, true, false);
    assert(ui.storage_request == UI_STORAGE_PRESET_SAVE);
    assert(ui_cancel_preset(&ui) && ui.storage_request == UI_STORAGE_NONE);

    enter_preset_menu(&ui, &settings, true, false);
    event(&ui, &settings, 0, true, false);
    assert(ui.screen == UI_PRESET_RESULT && ui.preset_result == PRESET_BUSY);
    assert(ui.storage_request == UI_STORAGE_NONE);
    assert_settings_screen(&ui, &settings, "PRESET 1", "STOP PLAYING", "", "ENTER / BACK");
    static const struct { preset_result_t result; const char *message; } results[] = {
        {PRESET_OK, "LOADED"}, {PRESET_CORRUPT, "DATA CORRUPT"},
        {PRESET_RHYTHM_MISSING, "RHYTHM MISSING"}, {PRESET_IO_ERROR, "SAVE FAILED"}
    };
    for (unsigned i = 0; i < sizeof results / sizeof results[0]; ++i) {
        ui.preset_result = results[i].result;
        assert_settings_screen(&ui, &settings, "PRESET 1", results[i].message, "", "ENTER / BACK");
    }
    ui.preset_saving = true;
    ui.preset_result = PRESET_OK;
    assert_settings_screen(&ui, &settings, "PRESET 1", "SAVED", "", "ENTER / BACK");
    event(&ui, &settings, 0, true, false);
    assert(ui.screen == UI_HOME && ui.home_arp.enabled);

    enter_preset_menu(&ui, &settings, true, true);
    ui.stopped = true;
    ui.preset_used = 1u;
    event(&ui, &settings, 0, true, false);
    assert(ui.screen == UI_PRESET_OVERWRITE);
    (void)ui_step(&ui, (ui_event_t){.panic = true, .enter = true}, &settings);
    assert(ui.screen == UI_HOME && ui.storage_request == UI_STORAGE_NONE);
    enter_preset_menu(&ui, &settings, true, false);
    ui_home_set_arp(&ui, false, 120);
    assert(ui.screen == UI_HOME && ui.storage_request == UI_STORAGE_NONE);
}

static void test_merge_display(void)
{
    ui_t ui;
    ui_oled_t oled = {0};
    ui_settings_t settings = defaults();
    ui_init(&ui);
    ui_enable_direct_edit(&ui);
    event(&ui, &settings, 0, true, false);
    event(&ui, &settings, 1, true, false);
    event(&ui, &settings, 1, false, false);
    event(&ui, &settings, 1, false, false);
    event(&ui, &settings, 0, true, false);
    assert(settings.midi_input == MIDI_INPUT_MERGE);
    ui_home_set_arp(&ui, true, 120);
    ui_show_arp_overview(&ui);
    ui.home_arp.hold = true;
    ui.home_arp.clock_source = ARP_CLOCK_EXTERNAL;
    ui.home_arp.clock_master_valid = true;
    ui.home_arp.clock_master = MIDI_INPUT_USB;
    ui.home_arp.clock_status = ARP_EXT_RUNNING;
    ui.home_arp.external_bpm = 120;
    char lines[UI_ROWS][UI_COLS];
    ui_render(&ui, &settings, true, 0, -1, 0, lines);
    assert(strcmp(lines[0], "MERGE CH01") == 0 && strcmp(lines[1], "USB 120 RUN") == 0);
    assert_arp_badge_frame(&ui, &settings, &oled, UI_ARP_BADGE_HOLD);
}

static void test_standard_font_pixels(void)
{
    ui_oled_t oled;
    ui_oled_init(&oled);
    const unsigned unit_count = sizeof font_7x12_units / sizeof font_7x12_units[0];
    assert(unit_count == 5);
    char lines[UI_ROWS][UI_COLS] = {{0}};
    for (unsigned i = 0; i <= 64 + unit_count; ++i) {
        const uint8_t *rows;
        if (i < 64) {
            lines[1][0] = (char)(0x20 + i);
            rows = font_7x12[i];
        } else if (i < 64 + unit_count) {
            unsigned unit = i - 64;
            lines[1][0] = (char)font_7x12_units[unit].ch;
            rows = font_7x12_units[unit].rows;
        } else {
            lines[1][0] = '~';
            rows = font_7x12['?' - 0x20];
        }
        for (unsigned invert = 0; invert < 2; ++invert) {
            ui_oled_screen_columns(&oled, lines, 1, 0, invert, false, 0, 1, UI_ARP_BADGE_NONE);
            for (unsigned y = 0; y < 16; ++y)
                for (unsigned x = 0; x < 8; ++x) {
                    bool lit = y >= 2 && y < 14 && x < 7 && (rows[y - 2] & (0x80u >> x));
                    assert(frame_pixel(&oled, x, 16 + y) == (lit != (invert != 0)));
                }
        }
    }
}

int main(void)
{
    test_standard_font_pixels();
    test_arp_badge();
    test_merge_display();
    test_separated_settings();
    test_preset_ui();
    test_direct_edit_blink();
    test_arp_overview();
    test_basic_glide_display();
    test_basic_playback_ui();
    test_gate_switch_during_playback();
    test_clock_source_editing();
    test_hold_editing();
    test_gate_length_editing();
    test_accent_editing();
    test_octave_editing();
    test_arp_glide_display();
    test_rhythm_editing();
    test_diatonic_editing();
    test_chord_editing();
    test_fixed_midi_arp_header();
    test_arp_home_rows();
    test_direct_home_edit();
    test_oled_selected_row_clipping();
    test_arp_pattern_menu();
    test_arp_rate_menu();
    test_navigation(); test_values_and_render(); test_encoder(); test_contacts(); test_oled();
    test_settings_screens();
    test_assign_smooth_edit();
    test_home_scroll(); test_home_body_and_status(); test_large_oled();
    test_scroll_clipping(); test_home_line_width();
    test_home_time_rate_rounding();
    test_home_time_rate_hysteresis();
    test_mode_switches(); test_glide_preview(); test_home_mode_labels();
    test_mod_display();
    test_fixed_header_and_bottom_rows();
    test_panic_replaces_scroll_frame(); test_encoder_scroll_endpoints();
    test_scroll_transfer_budget();
    return 0;
}
