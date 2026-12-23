/* 設定切替・Channel選別とCV保持、Gate予約取消をホスト検証する。 */
#include <assert.h>
#include "midi_control.h"
#include "note_playback.h"
#include "note_manager.h"
#include "ui.h"

static void test_assign(void)
{
    midi_control_t s;
    midi_control_init(&s);
    pitch_cv_config_t config = {36, 2, 0, 5};
    note_output_t n;
    note_playback_init(&n, &config);
    unsigned previous = 0;
    for (unsigned value = 0; value <= 127; ++value) {
        unsigned code = midi_control_assign_code(value);
        assert(code >= previous && code <= 4095);
        assert(code * 127u + 63u >= value * 4095u);
        assert(code * 127u <= value * 4095u + 63u);
        previous = code;
    }
    assert(midi_control_assign_code(0) == 0);
    assert(midi_control_assign_code(64) == 2064);
    assert(midi_control_assign_code(127) == 4095);
    assert(midi_control_assign_code(UINT32_MAX) == 4095);
    midi_event_t e = {MIDI_EVENT_CONTROL_CHANGE, 0, 1, 64, 0};
    assert(midi_control_receive(&s, &e) && s.assign_value == 64);
    e.data1 = 123;
    assert(midi_control_receive(&s, &e) && s.assign_value == 64);
    e.type = MIDI_EVENT_NOTE_OFF;
    assert(midi_control_receive(&s, &e) && s.assign_value == 64);
    midi_control_settings_t request = {2, 1, ASSIGN_VELOCITY, 1};
    (void)midi_control_apply(&s, request, &n, 0);
    assert(s.assign_value == 0);
    e = (midi_event_t){MIDI_EVENT_NOTE_ON, 0, 60, 100, 0};
    assert(midi_control_receive(&s, &e) && s.assign_value == 100);
    e.data2 = 0;
    (void)midi_control_receive(&s, &e);
    assert(s.assign_value == 100);
    e.type = MIDI_EVENT_NOTE_OFF;
    (void)midi_control_receive(&s, &e);
    assert(s.assign_value == 100);
    request.assign_source = ASSIGN_CC;
    request.assign_cc = 119;
    (void)midi_control_apply(&s, request, &n, 0);
    assert(s.assign_value == 0);
    e = (midi_event_t){MIDI_EVENT_CONTROL_CHANGE, 0, 119, 127, 0};
    (void)midi_control_receive(&s, &e);
    assert(s.assign_value == 127);
    request.assign_cc = 0;
    (void)midi_control_apply(&s, request, &n, 0);
    assert(s.assign_value == 0);
    e.data1 = 0;
    (void)midi_control_receive(&s, &e);
    assert(s.assign_value == 127);
    request.assign_source = ASSIGN_OFF;
    (void)midi_control_apply(&s, request, &n, 0);
    (void)midi_control_receive(&s, &e);
    assert(s.assign_value == 0);
}

static void test_assign_iir_step_response(void)
{
    const uint32_t modes[] = {ASSIGN_IIR_10_MS, ASSIGN_IIR_20_MS, ASSIGN_IIR_30_MS,
                              ASSIGN_IIR_50_MS, ASSIGN_IIR_100_MS};
    const unsigned time_constants_ms[] = {10, 20, 30, 50, 100};
    for (unsigned i = 0; i < sizeof(modes) / sizeof(modes[0]); ++i) {
        midi_control_t state;
        midi_control_init(&state);
        midi_control_assign_set_iir(&state, modes[i]);
        midi_event_t event = {MIDI_EVENT_CONTROL_CHANGE, 0, 1, 127, 0};
        assert(midi_control_receive(&state, &event));
        assert(state.mod_value == 127 && midi_control_assign_output(&state) == 0);

        unsigned previous = 0;
        for (unsigned tick = 0; tick < 2000; ++tick) {
            midi_control_assign_tick(&state);
            unsigned code = midi_control_assign_output(&state);
            assert(code >= previous && code <= 4095);
            if (tick + 1 == time_constants_ms[i]) assert(code >= 2587 && code <= 2590);
            previous = code;
        }
        assert(previous == 4095);

        event.data2 = 0;
        assert(midi_control_receive(&state, &event));
        assert(state.mod_value == 0 && midi_control_assign_output(&state) == 4095);
        for (unsigned tick = 0; tick < 2000; ++tick) {
            midi_control_assign_tick(&state);
            unsigned code = midi_control_assign_output(&state);
            assert(code <= previous);
            if (tick + 1 == time_constants_ms[i]) assert(code >= 1505 && code <= 1508);
            previous = code;
        }
        assert(previous == 0 && state.assign_filtered_q16 == 0);
    }
}

static void test_assign_iir_bypass_and_reset(void)
{
    midi_control_t state;
    midi_control_init(&state);
    pitch_cv_config_t config = {36, 2, 0, 5};
    note_output_t notes;
    note_playback_init(&notes, &config);
    midi_event_t event = {MIDI_EVENT_CONTROL_CHANGE, 0, 1, 0, 0};
    for (unsigned value = 0; value <= 127; ++value) {
        event.data2 = (uint8_t)value;
        assert(midi_control_receive(&state, &event));
        assert(midi_control_assign_output(&state) == midi_control_assign_code(value));
    }

    midi_control_assign_set_iir(&state, ASSIGN_IIR_50_MS);
    assert(midi_control_assign_output(&state) == 4095);
    event.data2 = 64;
    assert(midi_control_receive(&state, &event));
    midi_control_assign_tick(&state);
    unsigned filtered = midi_control_assign_output(&state);
    assert(filtered > 2064 && filtered < 4095);
    midi_control_assign_set_iir(&state, ASSIGN_IIR_10_MS);
    assert(midi_control_assign_output(&state) == filtered);
    midi_control_assign_set_iir(&state, ASSIGN_IIR_OFF);
    assert(midi_control_assign_output(&state) == 2064);

    midi_control_assign_set_iir(&state, ASSIGN_IIR_50_MS);
    (void)midi_control_panic(&state, &notes);
    midi_control_assign_tick(&state);
    assert(state.mod_value == 64 && midi_control_assign_output(&state) == 0);

    assert(midi_control_receive(&state, &event));
    midi_control_assign_tick(&state);
    assert(midi_control_assign_output(&state) > 0);
    midi_event_t cc120 = {MIDI_EVENT_CONTROL_CHANGE, 0, 120, 0, 0};
    note_output_action_t action;
    assert(midi_control_all_sound_off(&state, &cc120, &notes, &action));
    midi_control_assign_tick(&state);
    assert(midi_control_assign_output(&state) == 0);

    assert(midi_control_receive(&state, &event));
    midi_control_assign_tick(&state);
    assert(midi_control_assign_output(&state) > 0);
    midi_control_settings_t request = state.settings;
    request.channel = 2;
    (void)midi_control_apply(&state, request, &notes, 0);
    assert(!midi_control_receive(&state, &event));
    midi_control_assign_tick(&state);
    assert(state.mod_value == 0 && midi_control_assign_output(&state) == 0);

    event.channel = 1;
    assert(midi_control_receive(&state, &event));
    midi_control_assign_tick(&state);
    assert(midi_control_assign_output(&state) > 0);
    request.assign_source = ASSIGN_CC;
    (void)midi_control_apply(&state, request, &notes, 0);
    assert(midi_control_assign_output(&state) == 0);
    assert(midi_control_receive(&state, &event));
    assert(midi_control_assign_output(&state) == 2064);
    request.assign_cc = 74;
    (void)midi_control_apply(&state, request, &notes, 0);
    assert(midi_control_assign_output(&state) == 0);
    request.assign_source = ASSIGN_CC1;
    (void)midi_control_apply(&state, request, &notes, 0);
    midi_control_assign_tick(&state);
    assert(state.mod_value == 64 && midi_control_assign_output(&state) == 0);
}

static void test_range_and_channel(void)
{
    const unsigned ranges[] = {1, 2, 5, 7, 12};
    for (unsigned i = 0; i < 5; ++i) {
        midi_control_t s;
        midi_control_init(&s);
        pitch_cv_config_t config = {36, 2, 0, 5};
        note_output_t n;
        note_playback_init(&n, &config);
        midi_control_settings_t request = {ranges[i], 1, ASSIGN_CC1, 1};
        s.bend = 16383;
        (void)midi_control_apply(&s, request, &n, 0);
        assert(!n.glide.has_note && n.glide.last_code == 0);
        (void)note_output_select_pitch(&n, 60, false, 0, 0, 0, 0, s.bend, 0);
        assert(n.glide.last_code == pitch_cv_voltage_to_dac_code(2.0f + (float)ranges[i]/12));
        (void)note_output_select_pitch(&n, 72, true, GLIDE_ALWAYS, 1000, 0, 0, s.bend, 0);
        uint64_t start = n.glide.start_us, duration = n.glide.duration_us;
        (void)note_playback_on(&n, 60, 0, 0, 0);
        request.bend_range = ranges[i] == 12 ? 1 : 12;
        (void)midi_control_apply(&s, request, &n, 500000);
        assert(n.glide.active && n.glide.moving && n.gate_high);
        assert(n.glide.start_us == start && n.glide.duration_us == duration);
        (void)note_playback_clear(&n, s.bend);
        float stopped = n.glide.stopped_voltage;
        request.bend_range = ranges[i];
        (void)midi_control_apply(&s, request, &n, 600000);
        assert(n.glide.stopped_voltage == stopped && !n.glide.moving);
        assert(n.glide.last_code == pitch_cv_voltage_to_dac_code(
            pitch_cv_limit_voltage(&n.glide.config, stopped + (float)ranges[i]/12)));
        (void)note_playback_on(&n, 60, NOTE_OUTPUT_LEGATO, 0, 600000);
        (void)note_playback_on(&n, 62, NOTE_OUTPUT_RETRIGGER, 100000, 600000);
        assert(n.pending);
        unsigned held = n.glide.last_code;
        request.channel = 16;
        request.bend_range = 7;
        s.assign_value = 100;
        midi_control_action_t out = midi_control_apply(&s, request, &n, 610000);
        assert(!out.pitch.changed && n.glide.last_code == held);
        assert(s.bend == 8192 && s.assign_value == 0);
        assert(n.glide.stopped_voltage == pitch_cv_dac_code_to_voltage((uint16_t)held));
        assert(!n.glide.active && !n.glide.moving && !n.pending && !n.gate_high);
        assert(!note_manager_has_active_notes());
        assert(!note_output_poll(&n, 900000).gate_changed);
        assert(note_output_update_pitch(&n, s.bend, 900000, true).code == held);
    }
}

static void test_filter_and_invalid(void)
{
    midi_control_t s;
    midi_control_init(&s);
    pitch_cv_config_t config = {36, 2, 0, 5};
    note_output_t n;
    note_playback_init(&n, &config);
    for (unsigned channel = 1; channel <= 16; ++channel) {
        midi_control_settings_t request = {2, channel, ASSIGN_CC1, 1};
        (void)midi_control_apply(&s, request, &n, 0);
        for (unsigned incoming = 0; incoming < 16; ++incoming) {
            for (unsigned type = MIDI_EVENT_NOTE_OFF; type <= MIDI_EVENT_PITCH_BEND; ++type) {
                midi_event_t e = {(midi_event_type_t)type, (uint8_t)incoming, 1, 127, 0};
                s.bend = 8192;
                s.assign_value = 0;
                bool accepted = midi_control_receive(&s, &e);
                assert(accepted == (incoming + 1 == channel));
                if (!accepted) assert(s.bend == 8192 && s.assign_value == 0);
            }
        }
    }
    midi_control_settings_t bad = {UINT32_MAX, 0, UINT32_MAX, 120};
    (void)midi_control_apply(&s, bad, &n, 0);
    assert(s.settings.bend_range == 2 && s.settings.channel == 1);
    assert(s.settings.assign_source == ASSIGN_CC1 && s.settings.assign_cc == 1);
    assert(!n.glide.has_note && n.glide.last_code == 0);
    /* 他Channelもparserへ通し、Running Statusの解析を維持する。 */
    midi_parser_t parser;
    midi_parser_init(&parser);
    const uint8_t bytes[] = {0xB1, 1, 127, 1, 64, 0xB0, 1, 0xF8, 64};
    unsigned count = 0;
    midi_event_t e;
    for (unsigned i = 0; i < sizeof(bytes); ++i) {
        if (midi_parser_process_byte(&parser, bytes[i], &e) &&
            midi_control_receive(&s, &e)) ++count;
    }
    assert(count == 1 && s.assign_value == 64);
}

static void test_channel_during_glide_and_saturation(void)
{
    for (unsigned high = 0; high < 2; ++high) {
        midi_control_t s;
        midi_control_init(&s);
        pitch_cv_config_t config = {36, 2, 0, 5};
        note_output_t n;
        note_playback_init(&n, &config);
        s.bend = high ? 16383 : 0;
        (void)note_output_select_pitch(&n, high ? 127 : 0, false, 0, 0, 0, 0, s.bend, 0);
        assert(n.glide.last_code == (high ? 4095 : 0));
        (void)note_output_select_pitch(&n, 60, true, GLIDE_ALWAYS, 1000, 0, 0, s.bend, 0);
        (void)note_playback_on(&n, 60, 0, 0, 0);
        assert(n.glide.moving);
        unsigned held = n.glide.last_code;
        midi_control_settings_t request = {12, 2, ASSIGN_OFF, 1};
        (void)midi_control_apply(&s, request, &n, 200000);
        assert(n.glide.last_code == held && !n.glide.moving && !n.glide.active);
        assert(!n.gate_high && !note_manager_has_active_notes());
        assert(note_output_update_pitch(&n, 8192, 2000000, true).code == held);
        /* 新Channelの初回ノートで演奏を再開できる。 */
        midi_event_t e = {MIDI_EVENT_NOTE_ON, 1, 60, 100, 0};
        assert(midi_control_receive(&s, &e));
        assert(note_playback_on(&n, e.data1, 0, 0, 2000000).gate_high);
        (void)note_output_select_pitch(&n, 60, false, GLIDE_OFF, 0, 0, 0, s.bend, 2000000);
        assert(n.glide.last_code == 2000 && n.gate_high);
    }
}

static void test_panic_and_cc120(void)
{
    for (unsigned use_cc=0; use_cc<2; ++use_cc) {
        for (unsigned pending=0; pending<2; ++pending) {
            midi_control_t s;
            midi_control_init(&s);
            pitch_cv_config_t config={36,2,0,5};
            note_output_t n;
            note_playback_init(&n, &config);
            s.bend=12000;
            s.assign_value=127;
            s.mod_value=45;
            s.assign_filtered_q16=100u << 16;
            (void)note_playback_on(&n,60,0,0,0);
            (void)note_output_select_pitch(&n,60,false,0,0,0,0,s.bend,0);
            (void)note_playback_on(&n,72,pending?NOTE_OUTPUT_RETRIGGER:NOTE_OUTPUT_LEGATO,5000,1000);
            (void)note_output_select_pitch(&n,72,true,GLIDE_ALWAYS,1000,0,0,s.bend,1000);
            (void)note_output_update_pitch(&n,s.bend,2000,false);
            uint16_t held=n.glide.last_code;
            midi_control_settings_t settings=s.settings;
            note_output_action_t out;
            if (use_cc) {
                midi_event_t e={MIDI_EVENT_CONTROL_CHANGE,1,120,0,0};
                assert(!midi_control_receive(&s,&e));
                assert(!midi_control_all_sound_off(&s,&e,&n,&out));
                assert(n.glide.active && s.assign_value==127 && note_manager_has_active_notes());
                e.channel=0;
                assert(midi_control_receive(&s,&e));
                assert(midi_control_all_sound_off(&s,&e,&n,&out));
            } else out=midi_control_panic(&s,&n);
            assert(!out.pitch_changed && !out.gate_high);
            assert(!n.glide.active && !n.glide.moving && n.glide.last_code==held);
            assert(!n.pending && !n.gate_high && !note_manager_has_active_notes());
            assert(s.bend==12000 && s.assign_value==0);
            assert(s.mod_value==45 && s.assign_filtered_q16==0);
            assert(s.settings.channel==settings.channel && s.settings.assign_source==settings.assign_source);
            assert(s.settings.assign_cc==settings.assign_cc && s.settings.bend_range==settings.bend_range);
            assert(!note_output_poll(&n,999999).gate_changed);
            assert(!note_output_update_pitch(&n,s.bend,999999,false).changed);
            float stopped=n.glide.stopped_voltage;
            (void)midi_control_panic(&s,&n);
            assert(n.glide.stopped_voltage==stopped && n.glide.last_code==held);
            assert(note_output_update_pitch(&n,s.bend,999999,true).code==held);
            midi_event_t bend={MIDI_EVENT_PITCH_BEND,0,0,0,8192};
            assert(midi_control_receive(&s,&bend));
            uint16_t expected=pitch_cv_voltage_to_dac_code(pitch_cv_limit_voltage(&n.glide.config,stopped));
            assert(note_output_update_pitch(&n,s.bend,1000000,true).code==expected);
            assert(n.glide.stopped_voltage==stopped);
            assert(note_playback_on(&n,64,0,0,1000001).gate_high);
            (void)note_output_select_pitch(&n,64,false,0,0,0,0,s.bend,1000001);
            assert(n.glide.active && n.gate_high && note_manager_has_active_notes());
            assert(!note_output_poll(&n,1000002).gate_changed && !n.pending);
        }
    }
    /* CC123はPANIC入口を通らず、Assign値とBendを従来どおり保持する。 */
    midi_control_t s;
    midi_control_init(&s);
    pitch_cv_config_t config={36,2,0,5};
    note_output_t n;
    note_playback_init(&n, &config);
    s.assign_value=100; s.bend=10000; s.mod_value=42;
    (void)note_playback_on(&n,60,0,0,0);
    (void)note_output_select_pitch(&n,60,false,0,0,0,0,s.bend,0);
    (void)note_playback_on(&n,72,NOTE_OUTPUT_RETRIGGER,5000,1000);
    (void)note_output_select_pitch(&n,72,true,GLIDE_ALWAYS,1000,0,0,s.bend,1000);
    assert(n.pending && n.glide.moving);
    const uint16_t held = n.glide.last_code;
    midi_event_t cc123={MIDI_EVENT_CONTROL_CHANGE,0,123,0,0};
    note_output_action_t out;
    assert(midi_control_receive(&s,&cc123));
    assert(!midi_control_all_sound_off(&s,&cc123,&n,&out));
    (void)note_playback_clear(&n, s.bend);
    assert(s.assign_value==100 && s.bend==10000 && s.mod_value==42);
    assert(!n.gate_high && !n.pending && !n.glide.active && !n.glide.moving);
    assert(n.glide.last_code==held && !note_manager_has_active_notes());
    const float stopped = n.glide.stopped_voltage;
    s.bend=8192;
    assert(note_output_update_pitch(&n,s.bend,5999,true).changed);
    const uint16_t bent = n.glide.last_code;
    assert(midi_control_receive(&s,&cc123));
    assert(!note_playback_clear(&n, s.bend).gate_changed);
    assert(n.glide.stopped_voltage==stopped && n.glide.last_code==bent);
    assert(!note_output_poll(&n,6000).gate_changed);
    assert(note_playback_on(&n,60,NOTE_OUTPUT_RETRIGGER,5000,6001).gate_high);
    assert(!note_output_poll(&n,7000).gate_changed && !n.pending);
    /* 起動直後のPANICでも停止基準を新規作成しない。 */
    note_output_init(&n, &config);
    (void)midi_control_panic(&s,&n);
    assert(!n.glide.has_note && n.glide.last_code==0);
}

static void test_ui_common_apply(void)
{
    midi_control_t s;
    midi_control_init(&s);
    pitch_cv_config_t config={36,2,0,5};
    note_output_t n;
    note_playback_init(&n, &config);
    (void)note_playback_on(&n,60,0,0,0);
    (void)note_output_select_pitch(&n,60,false,0,0,0,0,s.bend,0);
    (void)note_playback_on(&n,72,NOTE_OUTPUT_RETRIGGER,5000,1000);
    (void)note_output_select_pitch(&n,72,true,GLIDE_ALWAYS,1000,0,0,s.bend,1000);
    uint64_t deadline=n.deadline_us, start=n.glide.start_us, duration=n.glide.duration_us;
    ui_settings_t request={{2,1,ASSIGN_CC1,1},GLIDE_ALWAYS,1,2,100000,1,ASSIGN_IIR_OFF,MIDI_INPUT_TRS};
    request=ui_settings_validate(request);
    (void)midi_control_apply(&s,request.midi,&n,2000);
    assert(n.pending && n.deadline_us==deadline && n.glide.start_us==start && n.glide.duration_us==duration);
    /* UIからChannel確定しても、既存共通処理で解除/予約取消される。 */
    ui_t ui={.screen=UI_EDIT,.selected=0,.candidate=2};
    assert(ui_step(&ui,(ui_event_t){.enter=true},&request));
    request.midi.bend_range=12;
    s.bend=12000;
    s.mod_value=42;
    s.assign_value=100;
    s.assign_filtered_q16=55u << 16;
    const uint16_t held=n.glide.last_code;
    midi_control_action_t out=midi_control_apply(&s,request.midi,&n,2500);
    assert(!out.pitch.changed && !n.pending && !n.glide.moving && !n.glide.active);
    assert(!note_manager_has_active_notes() && s.settings.channel==2);
    assert(!n.gate_high && n.glide.last_code==held && s.settings.bend_range==12);
    assert(n.glide.config.bend_range_semitones==12.0f && s.bend==8192);
    assert(s.assign_value==0 && s.assign_filtered_q16==0 && s.mod_value==0);
    assert(n.glide.stopped_voltage==pitch_cv_dac_code_to_voltage(held));
    assert(!note_output_poll(&n,deadline).gate_changed);
}

static void test_accent_assign_mix(void)
{
    midi_control_t midi;
    midi_control_init(&midi);
    const unsigned levels[] = {0, 25, 100};
    const uint8_t values[] = {0, 64, 127};
    for (unsigned i = 0; i < sizeof values; ++i) {
        midi_event_t cc = {MIDI_EVENT_CONTROL_CHANGE, 0, 1, values[i], 0};
        assert(midi_control_receive(&midi, &cc));
        uint16_t base = midi_control_assign_output(&midi);
        for (unsigned l = 0; l < sizeof levels / sizeof levels[0]; ++l) {
            unsigned level = levels[l];
            unsigned gain = (4095u * level + 50u) / 100u;
            unsigned low = ((4095u - gain) * base + 2047u) / 4095u;
            unsigned add = base + gain;
            assert(midi_control_assign_with_accent(&midi, ACCENT_OFF, level, true, true) == base);
            assert(midi_control_assign_with_accent(&midi, ACCENT_ADD, level, true, false) == base);
            assert(midi_control_assign_with_accent(&midi, ACCENT_ADD, level, true, true) ==
                   (add > 4095 ? 4095 : add));
            unsigned high = low + gain;
            assert(midi_control_assign_with_accent(&midi, ACCENT_SCALED, level, true, true) == high);
            assert(midi_control_assign_with_accent(&midi, ACCENT_SCALED, level, true, false) == low);
            assert(midi_control_assign_with_accent(&midi, ACCENT_SCALED, level, false, true) == base);
        }
        assert(midi.assign_value == values[i] && midi_control_assign_output(&midi) == base);
    }
    midi.settings.assign_source = ASSIGN_CC;
    midi.settings.assign_cc = 74;
    midi_event_t custom = {MIDI_EVENT_CONTROL_CHANGE, 0, 74, 0, 0};
    assert(midi_control_receive(&midi, &custom));
    assert(midi_control_assign_with_accent(&midi, ACCENT_ADD, 25, true, true) == 1024);
    midi.settings.assign_source = ASSIGN_VELOCITY;
    midi_event_t note = {MIDI_EVENT_NOTE_ON, 0, 60, 127, 0};
    assert(midi_control_receive(&midi, &note));
    assert(midi_control_assign_with_accent(&midi, ACCENT_SCALED, 25, true, true) == 4095);
    assert(midi_control_assign_with_accent(&midi, ACCENT_SCALED, 25, true, false) == 3071);
    midi.settings.assign_source = ASSIGN_OFF;
    midi.assign_value = 0;
    assert(midi_control_assign_with_accent(&midi, ACCENT_ADD, 100, true, true) == 0);
}

int main(void)
{
    test_accent_assign_mix();
    test_assign();
    test_assign_iir_step_response();
    test_assign_iir_bypass_and_reset();
    test_range_and_channel();
    test_filter_and_invalid();
    test_channel_during_glide_and_saturation();
    test_panic_and_cc120();
    test_ui_common_apply();
    return 0;
}
