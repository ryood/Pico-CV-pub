/* 製品と同じ押鍵管理、ARP、GateとPitchの状態遷移をホストで確認する。 */
#include <assert.h>
#include <string.h>
#include "arp.h"
#include "note_manager.h"
#include "note_playback.h"
#include "midi_control.h"
#include "midi_input.h"
#include "ui.h"

static const pitch_cv_config_t config = {36, 2.0f, 0.0f, 5.0f};

static void init(arp_t *arp, note_output_t *out)
{
    arp_init(arp);
    note_playback_init(out, &config);
    assert(!arp->enabled && arp_storage_stopped(arp, out));
    assert(!arp_set_enabled(arp, out, true, 8192).gate_changed);
}

static void assert_on(note_output_t *out, note_output_action_t a, uint8_t note, uint64_t now)
{
    assert(a.gate_changed && a.gate_high && a.pitch_changed && a.note == note);
    (void)note_output_select_pitch(out, a.note, false, GLIDE_OFF, 0,
        GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 8192, now);
    assert(note_output_is_playing(out) && !out->glide.moving);
}

static void assert_off(note_output_action_t a)
{
    assert(a.gate_changed && !a.gate_high && !a.pitch_changed);
}

static void test_clock(void)
{
    const unsigned request[] = {0, 120, 1000};
    const unsigned bpm[] = {40, 120, 240};
    const uint32_t period[] = {750000, 250000, 125000};
    for (unsigned i = 0; i < 3; ++i) {
        arp_t arp;
        note_output_t out;
        init(&arp, &out);
        arp_set_bpm(&arp, request[i]);
        assert(arp.bpm == bpm[i]);
        assert_on(&out, arp_note_on(&arp, &out, 60, 100), 60, 100);
        uint64_t fall = 100u + period[i] / 2u;
        uint64_t rise = 100u + period[i];
        assert(!arp_poll(&arp, &out, 8192, fall - 1).gate_changed);
        assert_off(arp_poll(&arp, &out, 8192, fall));
        assert(!arp_storage_stopped(&arp, &out));
        assert(!arp_poll(&arp, &out, 8192, rise - 1).gate_changed);
        assert_on(&out, arp_poll(&arp, &out, 8192, rise), 60, rise);
    }
}

static void test_up_and_mode(void)
{
    arp_t arp;
    note_output_t out;
    init(&arp, &out);
    assert_on(&out, arp_note_on(&arp, &out, 67, 0), 67, 0);
    assert(!arp_note_on(&arp, &out, 60, 1).gate_changed);
    assert(!arp_note_on(&arp, &out, 64, 2).gate_changed);
    assert(!arp_note_on(&arp, &out, 64, 3).pitch_changed);
    assert(note_manager_active_count() == 3);
    assert_off(arp_poll(&arp, &out, 8192, 125000));
    assert_on(&out, arp_poll(&arp, &out, 8192, 250000), 60, 250000);
    assert(!arp_note_off(&arp, &out, 64, 8192).gate_changed);
    assert(!arp_note_on(&arp, &out, 62, 250001).gate_changed);
    assert_off(arp_poll(&arp, &out, 8192, 375000));
    assert_on(&out, arp_poll(&arp, &out, 8192, 500000), 62, 500000);
    assert_off(arp_poll(&arp, &out, 8192, 625000));
    assert_on(&out, arp_poll(&arp, &out, 8192, 750000), 67, 750000);
    assert(!arp_note_off(&arp, &out, 99, 8192).gate_changed);
    assert(!arp_note_off(&arp, &out, 60, 8192).gate_changed);
    assert(!arp_note_off(&arp, &out, 62, 8192).gate_changed);
    assert_off(arp_note_off(&arp, &out, 67, 8192));
    assert(arp_storage_stopped(&arp, &out) && !arp_due(&arp, &out, 1000000));
    assert_on(&out, arp_note_on(&arp, &out, 55, 1000000), 55, 1000000);
    assert_off(arp_set_enabled(&arp, &out, false, 8192));
    assert(!arp.enabled && arp_storage_stopped(&arp, &out));
    assert_on(&out, note_playback_on(&out, 60, NOTE_OUTPUT_RETRIGGER, 5000, 2000000), 60, 2000000);
    (void)note_playback_on(&out, 64, NOTE_OUTPUT_RETRIGGER, 5000, 2001000);
    assert(out.pending);
    (void)arp_set_enabled(&arp, &out, true, 8192);
    assert(arp.enabled && arp_storage_stopped(&arp, &out));
    assert(!note_output_poll(&out, 2006000).gate_changed);
    assert_on(&out, arp_note_on(&arp, &out, 72, 2007000), 72, 2007000);
}

static void test_tempo_and_late_poll(void)
{
    arp_t arp;
    note_output_t out;
    init(&arp, &out);
    assert_on(&out, arp_note_on(&arp, &out, 60, 0), 60, 0);
    arp_set_bpm(&arp, 240);
    assert(!arp_poll(&arp, &out, 8192, 62499).gate_changed);
    assert_off(arp_poll(&arp, &out, 8192, 125000));
    assert(!arp_poll(&arp, &out, 8192, 249999).gate_changed);
    assert_on(&out, arp_poll(&arp, &out, 8192, 251000), 60, 251000);
    assert(!arp_poll(&arp, &out, 8192, 313499).gate_changed);
    assert_off(arp_poll(&arp, &out, 8192, 313500));
    assert(arp.step_us == 375000);
    assert(!arp_poll(&arp, &out, 8192, 949999).gate_changed);
    assert(arp.step_us == 1000000);
    assert_on(&out, arp_poll(&arp, &out, 8192, 1251000), 60, 1251000);
    assert(!arp_poll(&arp, &out, 8192, 1251000).gate_changed);
    assert(arp.step_us == 1375000);
}

static void test_external_stops(void)
{
    for (unsigned test = 0; test < 36; ++test) {
        unsigned reason = test % 6;
        bool gliding = test >= 12 && test < 18;
        bool full_gate = test >= 18;
        bool tied = test >= 24 && test < 30;
        bool sliding = test >= 30;
        uint64_t stop_us = full_gate ? 250000u : gliding ? 400000u : 200000u;
        arp_t arp;
        note_output_t out;
        midi_control_t control;
        midi_control_init(&control);
        init(&arp, &out);
        if (test >= 6) arp_set_mode(&arp, ARP_MODE_DIATONIC);
        if (!gliding) arp_set_rhythm(&arp, RHYTHM_ACCENT_1);
        if (full_gate) arp_set_gate_length(&arp, 100);
        if (tied) arp_set_rhythm(&arp, RHYTHM_ACID_2);
        if (sliding) arp_set_rhythm(&arp, RHYTHM_SLIDE_1);
        assert_on(&out, arp_note_on(&arp, &out, 60, 0), 60, 0);
        if (full_gate) {
            note_output_action_t action = arp_poll(&arp, &out, 8192, stop_us);
            assert(out.pending == (!tied && !sliding));
            assert(out.gate_high == (tied || sliding) && action.slide == sliding);
            (void)arp_set_hold(&arp, &out, true, 8192);
            assert(!arp_note_off(&arp, &out, 60, 8192).gate_changed);
            assert(arp.hold && arp.held_count == 1 && !note_manager_has_active_notes());
        } else {
            assert_off(arp_poll(&arp, &out, 8192, 125000));
        }
        if (gliding) {
            note_output_action_t next = arp_poll(&arp, &out, 8192, 250000);
            assert(next.gate_changed && next.gate_high && next.pitch_changed && next.note == 64);
            (void)note_output_select_arp_pitch(&out, next.note, GLIDE_ALWAYS, 1000,
                GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, 8192, 250000);
            assert_off(arp_poll(&arp, &out, 8192, 375000));
            assert(out.glide.moving);
        }
        assert(arp.running && arp.accent == (!gliding && !full_gate) && !arp_storage_stopped(&arp, &out));
        /* mainの停止通知と同じ入口を用い、GPIO/受信キューだけを省く。 */
        switch (reason) {
        case 0:
            (void)note_playback_clear(&out, control.bend); /* CC123 */
            break;
        case 1: {
            midi_event_t cc120 = {MIDI_EVENT_CONTROL_CHANGE, 0, 120, 0, 0};
            note_output_action_t action;
            assert(midi_control_all_sound_off(&control, &cc120, &out, &action));
            break;
        }
        case 2:
            (void)midi_control_panic(&control, &out);
            break;
        case 3:
        case 4: {
            midi_input_t input = {.source = MIDI_INPUT_USB};
            assert(midi_input_update(&input, reason == 3 ? MIDI_INPUT_TRS : MIDI_INPUT_USB,
                                     reason == 4));
            (void)midi_control_stop_input(&control, &out);
            break;
        }
        default: {
            midi_control_settings_t settings = control.settings;
            settings.channel = 2;
            (void)midi_control_apply(&control, settings, &out, stop_us);
            break;
        }
        }
        arp_cancel(&arp);
        if (test >= 6) arp_set_diatonic(&arp, (arp_diatonic_t){.outside = ARP_OOS_UP});
        assert(arp.enabled && arp_storage_stopped(&arp, &out));
        assert(!arp.hold && !arp.held_count && !out.pending);
        assert(!out.glide.moving && !out.glide.active && !arp.accent);
        assert(!arp_poll(&arp, &out, 8192, stop_us + 100000u).gate_changed && !out.gate_high);
        uint64_t restart_us = stop_us + 150000u;
        assert_on(&out, arp_note_on(&arp, &out, 72, restart_us), 72, restart_us);
        assert(arp.step_us == restart_us + 250000u);
    }
}

static void test_aux_and_pitch_contract(void)
{
    arp_t arp;
    arp_init(&arp);
    int32_t filtered = -1;
    arp_sample_tempo(&arp, &filtered, 0);
    assert(arp.bpm == 40);
    for (unsigned i = 0; i < 100; ++i) arp_sample_tempo(&arp, &filtered, 4095);
    assert(arp.bpm == 240);
    for (unsigned i = 0; i < 100; ++i) arp_sample_tempo(&arp, &filtered, 0);
    assert(arp.bpm == 40);
    ui_input_t input = {.sw_aux = {true, true, 0}};
    assert(!ui_aux_pressed(&input, false, 1));
    assert(!ui_aux_pressed(&input, true, 2));
    assert(!ui_aux_pressed(&input, false, 3));
    assert(!ui_aux_pressed(&input, false, 20002));
    assert(ui_aux_pressed(&input, false, 20003));
    assert(!ui_aux_pressed(&input, false, 60000));
    assert(!ui_aux_pressed(&input, true, 60001));
    assert(!ui_aux_pressed(&input, true, 80001));
    assert(!ui_aux_pressed(&input, false, 90001));
    assert(ui_aux_pressed(&input, false, 110001));

    note_output_t out;
    note_output_init(&out, &config);
    assert(!note_output_select(&out, 60, false, false, 0, 0).gate_changed);
    assert(!out.gate_high && !out.pending && !note_output_is_playing(&out));
    assert_on(&out, note_output_select(&out, 60, true, false, 0, 1), 60, 1);
    assert_off(note_output_stop(&out, 8192));
    assert(!note_output_select(&out, 60, false, true, 5000, 2).gate_changed);
    assert(!note_output_poll(&out, 5002).gate_changed);
}


static uint8_t next_step(arp_t *arp, note_output_t *out)
{
    uint64_t rise = arp->step_us;
    assert_off(arp_poll(arp, out, 8192, arp->gate_off_us));
    note_output_action_t a = arp_poll(arp, out, 8192, rise);
    assert_on(out, a, a.note, rise);
    return a.note;
}

static void test_pattern_sequences(void)
{
    static const struct {
        arp_pattern_t pattern;
        uint8_t held[3];
        uint8_t expected[9];
    } cases[] = {
        {ARP_PATTERN_UP, {60,67,64}, {60,64,67,60,64,67,60,64,67}},
        {ARP_PATTERN_DOWN, {67,60,64}, {67,64,60,67,64,60,67,64,60}},
        {ARP_PATTERN_UP_DOWN, {60,67,64}, {60,64,67,64,60,64,67,64,60}},
        {ARP_PATTERN_UP_DOWN_2, {60,67,64}, {60,64,67,67,64,60,60,64,67}},
        {ARP_PATTERN_AS_PLAYED, {64,60,67}, {64,60,67,64,60,67,64,60,67}},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        arp_t arp;
        note_output_t out;
        init(&arp, &out);
        arp_set_pattern(&arp, cases[i].pattern);
        assert_on(&out, arp_note_on(&arp, &out, cases[i].held[0], 0), cases[i].expected[0], 0);
        for (unsigned n = 1; n < 3; ++n)
            assert(!arp_note_on(&arp, &out, cases[i].held[n], n).gate_changed);
        for (unsigned n = 1; n < 9; ++n)
            assert(next_step(&arp, &out) == cases[i].expected[n]);
    }
}

static void test_pattern_small_and_maximum(void)
{
    uint8_t random_trace[64];
    for (unsigned pattern = 0; pattern < ARP_PATTERN_COUNT; ++pattern) {
        arp_t arp;
        note_output_t out;
        init(&arp, &out);
        arp_set_pattern(&arp, (arp_pattern_t)pattern);
        uint8_t first = pattern == ARP_PATTERN_DOWN ? 127 : 0;
        uint8_t other = first == 0 ? 127 : 0;
        assert_on(&out, arp_note_on(&arp, &out, first, 0), first, 0);
        assert(next_step(&arp, &out) == first);
        assert(!arp_note_on(&arp, &out, other, 250001).gate_changed);
        if (pattern != ARP_PATTERN_RANDOM) {
            assert(next_step(&arp, &out) == other);
            assert(next_step(&arp, &out) == (pattern == ARP_PATTERN_UP_DOWN_2 ? other : first));
            assert(next_step(&arp, &out) == (pattern == ARP_PATTERN_UP_DOWN_2 ? first : other));
        } else {
            bool same = false;
            bool both = false;
            uint8_t previous = first;
            for (unsigned i = 0; i < sizeof random_trace; ++i) {
                uint8_t note = next_step(&arp, &out);
                assert(note == 0 || note == 127);
                same |= previous == note;
                both |= note == other;
                random_trace[i] = note;
                previous = note;
            }
            assert(same && both);
            init(&arp, &out);
            arp_set_pattern(&arp, ARP_PATTERN_RANDOM);
            assert_on(&out, arp_note_on(&arp, &out, first, 0), first, 0);
            (void)arp_note_on(&arp, &out, other, 1);
            for (unsigned i = 0; i < sizeof random_trace; ++i)
                assert(next_step(&arp, &out) == random_trace[i]);
        }

        init(&arp, &out);
        arp_set_pattern(&arp, (arp_pattern_t)pattern);
        assert_on(&out, arp_note_on(&arp, &out, first, 0), first, 0);
        for (unsigned i = 0; i < 128; ++i) (void)arp_note_on(&arp, &out, (uint8_t)i, 1);
        assert(note_manager_active_count() == 128);
        assert(!arp_note_on(&arp, &out, 128, 2).gate_changed);
        for (unsigned i = 0; i < 128; ++i) {
            uint8_t note = next_step(&arp, &out);
            if (pattern == ARP_PATTERN_DOWN) assert(note == (i < 127 ? 126 - i : 127));
            else if (pattern == ARP_PATTERN_UP_DOWN) assert(note == (i < 127 ? i + 1 : 126));
            else if (pattern == ARP_PATTERN_UP_DOWN_2) assert(note == (i < 127 ? i + 1 : 127));
            else if (pattern != ARP_PATTERN_RANDOM) assert(note == (i + 1) % 128);
            else assert(note < 128);
        }
    }
}

static void test_pattern_changes_and_releases(void)
{
    arp_t arp;
    note_output_t out;
    init(&arp, &out);
    assert_on(&out, arp_note_on(&arp, &out, 60, 0), 60, 0);
    (void)arp_note_on(&arp, &out, 67, 1);
    (void)arp_note_on(&arp, &out, 64, 2);
    arp_set_pattern(&arp, ARP_PATTERN_DOWN);
    assert(arp.gate_off_us == 125000 && arp.step_us == 250000 && out.gate_high);
    assert(next_step(&arp, &out) == 67);
    arp_set_pattern(&arp, ARP_PATTERN_AS_PLAYED);
    assert(next_step(&arp, &out) == 60);
    assert(next_step(&arp, &out) == 67);
    (void)arp_note_on(&arp, &out, 67, 750001);
    assert(next_step(&arp, &out) == 60);
    assert(next_step(&arp, &out) == 64);
    (void)arp_note_off(&arp, &out, 64, 8192);
    (void)arp_note_on(&arp, &out, 72, 1250001);
    assert(next_step(&arp, &out) == 60);
    arp_set_pattern(&arp, ARP_PATTERN_UP_DOWN_2);
    assert(next_step(&arp, &out) == 60);
    assert(next_step(&arp, &out) == 67);
    assert(next_step(&arp, &out) == 72);
    (void)arp_note_off(&arp, &out, 72, 8192);
    assert(next_step(&arp, &out) == 67);
    (void)arp_note_off(&arp, &out, 67, 8192);
    assert_off(arp_note_off(&arp, &out, 60, 8192));
    assert(!arp_poll(&arp, &out, 8192, 3000000).gate_changed);
    assert_on(&out, arp_note_on(&arp, &out, 60, 3000001), 60, 3000001);
    (void)arp_note_on(&arp, &out, 67, 3000002);
    assert(next_step(&arp, &out) == 67);
}


static void test_rate_periods(void)
{
    static const uint16_t steps[] = {1, 2, 3, 4, 6, 8};
    static const uint16_t requests[] = {1, 137, 999};
    static const uint16_t bpm[] = {40, 137, 240};
    for (unsigned rate = 0; rate < ARP_RATE_COUNT; ++rate) {
        for (unsigned tempo = 0; tempo < sizeof bpm / sizeof bpm[0]; ++tempo) {
            arp_t arp;
            note_output_t out;
            init(&arp, &out);
            assert(arp.rate == ARP_RATE_EIGHTH);
            arp_set_rate(&arp, (arp_rate_t)rate);
            arp_set_rate(&arp, ARP_RATE_COUNT);
            assert(arp.rate == (arp_rate_t)rate);
            arp_set_bpm(&arp, requests[tempo]);
            const uint32_t divisor = (uint32_t)bpm[tempo] * steps[rate];
            const uint64_t origin = 123;
            assert_on(&out, arp_note_on(&arp, &out, 60, origin), 60, origin);
            for (uint64_t step = 0; step < 32; ++step) {
                uint64_t now = origin + step * 60000000u / divisor;
                uint64_t next = origin + (step + 1) * 60000000u / divisor;
                assert(arp.step_us == next);
                assert(arp.gate_off_us == now + (next - now) / 2);
                assert(!arp_poll(&arp, &out, 8192, arp.gate_off_us - 1).gate_changed);
                assert_off(arp_poll(&arp, &out, 8192, arp.gate_off_us));
                assert(!arp_poll(&arp, &out, 8192, next - 1).gate_changed);
                assert_on(&out, arp_poll(&arp, &out, 8192, next), 60, next);
            }
        }
    }
}

static void test_rate_change_preserves_sequence_and_deadlines(void)
{
    arp_t arp;
    note_output_t out;
    init(&arp, &out);
    arp_set_pattern(&arp, ARP_PATTERN_UP_DOWN);
    assert_on(&out, arp_note_on(&arp, &out, 60, 0), 60, 0);
    (void)arp_note_on(&arp, &out, 64, 1);
    (void)arp_note_on(&arp, &out, 67, 2);
    assert(next_step(&arp, &out) == 64);
    assert(next_step(&arp, &out) == 67);
    arp_set_bpm(&arp, 240);
    arp_set_rate(&arp, ARP_RATE_THIRTY_SECOND);
    assert(arp.gate_off_us == 625000 && arp.step_us == 750000);
    assert(!arp_poll(&arp, &out, 8192, 624999).gate_changed);
    assert_off(arp_poll(&arp, &out, 8192, 625000));
    assert(!arp_poll(&arp, &out, 8192, 749999).gate_changed);
    assert_on(&out, arp_poll(&arp, &out, 8192, 750000), 64, 750000);
    assert(arp.step_us == 781250 && arp.gate_off_us == 765625);
    assert(next_step(&arp, &out) == 60);

    assert_off(arp_poll(&arp, &out, 8192, arp.gate_off_us));
    arp_set_rate(&arp, ARP_RATE_QUARTER);
    assert(arp.step_us == 812500);
    assert_on(&out, arp_poll(&arp, &out, 8192, 812500), 64, 812500);
    assert(arp.step_us == 1062500 && arp.gate_off_us == 937500);
}

static void test_fractional_grid_after_delay(void)
{
    arp_t arp;
    note_output_t out;
    init(&arp, &out);
    arp_set_bpm(&arp, 137);
    arp_set_rate(&arp, ARP_RATE_SIXTEENTH_TRIPLET);
    const uint64_t divisor = 137 * 6;
    const uint64_t origin = 123;
    assert_on(&out, arp_note_on(&arp, &out, 60, origin), 60, origin);
    (void)arp_note_on(&arp, &out, 64, origin + 1);
    (void)arp_note_on(&arp, &out, 67, origin + 2);
    assert_off(arp_poll(&arp, &out, 8192, arp.gate_off_us));

    uint64_t slot = 3275;
    uint64_t grid = origin + slot * 60000000u / divisor;
    uint64_t next = origin + (slot + 1) * 60000000u / divisor;
    assert(!arp_poll(&arp, &out, 8192, grid + (next - grid) / 2).gate_changed);
    assert(arp.step_us == next);

    slot += 7;
    grid = origin + slot * 60000000u / divisor;
    next = origin + (slot + 1) * 60000000u / divisor;
    assert_on(&out, arp_poll(&arp, &out, 8192, grid + 123), 64, grid + 123);
    assert(arp.step_us == next && arp.gate_off_us == grid + 123 + (next - grid) / 2);
    assert(!arp_poll(&arp, &out, 8192, grid + 123).gate_changed);
    assert(next_step(&arp, &out) == 67);
}

static void test_shortest_rate_at_capacity(void)
{
    arp_t arp;
    note_output_t out;
    init(&arp, &out);
    arp_set_bpm(&arp, 240);
    arp_set_rate(&arp, ARP_RATE_THIRTY_SECOND);
    assert_on(&out, arp_note_on(&arp, &out, 0, 0), 0, 0);
    for (unsigned i = 1; i < 128; ++i) (void)arp_note_on(&arp, &out, (uint8_t)i, 1);
    assert(note_manager_active_count() == 128);
    for (unsigned step = 1; step <= 128; ++step) {
        assert(arp.step_us == step * 31250u);
        assert(arp.gate_off_us == (step - 1) * 31250u + 15625u);
        assert(next_step(&arp, &out) == step % 128);
    }
    assert_off(arp_set_enabled(&arp, &out, false, 8192));
    assert(arp_storage_stopped(&arp, &out));
    assert(!arp_poll(&arp, &out, 8192, 129 * 31250u).gate_changed);
    assert(arp.rate == ARP_RATE_THIRTY_SECOND);
}

static void test_chord_definitions_and_patterns(void)
{
    static const uint8_t tones[ARP_CHORD_COUNT][4] = {
        {60,64,67}, {60,63,67}, {60,63,66}, {60,64,68}, {60,62,67}, {60,65,67},
        {60,64,67,70}, {60,64,67,71}, {60,63,67,70}, {60,64,67,69}, {60,63,67,69},
        {60,67}
    };
    for (unsigned type = 0; type < ARP_CHORD_COUNT; ++type) {
        unsigned count = type == ARP_CHORD_POWER ? 2u : type < ARP_CHORD_7TH ? 3u : 4u;
        for (unsigned pattern = 0; pattern < ARP_PATTERN_COUNT; ++pattern) {
            arp_t arp;
            note_output_t out;
            init(&arp, &out);
            assert(arp.mode == ARP_MODE_NORMAL && arp.chord == ARP_CHORD_MAJOR);
            arp_set_mode(&arp, ARP_MODE_CHORD);
            arp_set_chord(&arp, (arp_chord_t)type);
            arp_set_pattern(&arp, (arp_pattern_t)pattern);
            note_output_action_t first = arp_note_on(&arp, &out, 60, 0);
            assert_on(&out, first, first.note, 0);
            for (unsigned step = 0; step < 24; ++step) {
                uint8_t note = step == 0 ? first.note : next_step(&arp, &out);
                unsigned pos = step % count;
                switch (pattern) {
                case ARP_PATTERN_DOWN: pos = count - 1 - pos; break;
                case ARP_PATTERN_UP_DOWN:
                    pos = step % (2 * count - 2);
                    if (pos >= count) pos = 2 * count - 2 - pos;
                    break;
                case ARP_PATTERN_UP_DOWN_2:
                    pos = step % (2 * count);
                    if (pos >= count) pos = 2 * count - 1 - pos;
                    break;
                case ARP_PATTERN_RANDOM:
                    for (pos = 0; pos < count && tones[type][pos] != note; ++pos) {}
                    assert(pos < count);
                    break;
                default: break;
                }
                assert(note == tones[type][pos]);
                assert(note_manager_active_count() == 1);
            }
        }
    }
}

static void test_chord_boundaries_and_live_changes(void)
{
    arp_t arp;
    note_output_t out;
    init(&arp, &out);
    arp_set_mode(&arp, ARP_MODE_CHORD);
    arp_set_chord(&arp, ARP_CHORD_MAJ7);
    arp_set_pattern(&arp, ARP_PATTERN_DOWN);
    assert_on(&out, arp_note_on(&arp, &out, 0, 0), 11, 0);
    assert(!arp_note_on(&arp, &out, 124, 1).gate_changed);
    assert(arp.gate_off_us == 125000 && arp.step_us == 250000);
    assert(next_step(&arp, &out) == 124);
    assert(next_step(&arp, &out) == 124);
    assert(!arp_note_on(&arp, &out, 127, 500001).gate_changed);
    assert(!arp_note_on(&arp, &out, 0, 500002).gate_changed);
    assert(next_step(&arp, &out) == 11);
    assert(!arp_note_off(&arp, &out, 0, 8192).gate_changed);
    assert(next_step(&arp, &out) == 127);
    assert(!arp_note_off(&arp, &out, 127, 8192).gate_changed);
    arp_set_chord(&arp, ARP_CHORD_MINOR);
    assert(arp.gate_off_us == 1125000 && arp.step_us == 1250000);
    assert(next_step(&arp, &out) == 127);
    assert(next_step(&arp, &out) == 124);

    assert(!arp_note_on(&arp, &out, 60, 1500001).gate_changed);
    arp_set_mode(&arp, ARP_MODE_NORMAL);
    assert(arp.gate_off_us == 1625000 && arp.step_us == 1750000);
    assert(note_manager_active_count() == 2 && next_step(&arp, &out) == 124);
    arp_set_mode(&arp, ARP_MODE_CHORD);
    assert(next_step(&arp, &out) == 67);
    arp_set_chord(&arp, ARP_CHORD_AUG);
    assert(arp.gate_off_us == 2125000 && arp.step_us == 2250000);
    assert(next_step(&arp, &out) == 68);
    assert(!arp_note_off(&arp, &out, 60, 8192).gate_changed);
    assert_off(arp_note_off(&arp, &out, 124, 8192));
    arp_set_chord(&arp, ARP_CHORD_MAJOR);
    arp_set_mode(&arp, ARP_MODE_NORMAL);
    assert(arp.step_us == 0 && arp.gate_off_us == 0 && arp_storage_stopped(&arp, &out));
    assert(!arp_poll(&arp, &out, 8192, 2500000).gate_changed);
}

static void test_diatonic_tones(void)
{
    /* Cを基準にした各次数。オクターブ越えと減五度の第7和音も含む。 */
    static const uint8_t tones[ARP_SCALE_COUNT][7][4] = {
        {{60,64,67,71}, {62,65,69,72}, {64,67,71,74}, {65,69,72,76},
         {67,71,74,77}, {69,72,76,79}, {71,74,77,81}},
        {{60,63,67,70}, {62,65,68,72}, {63,67,70,74}, {65,68,72,75},
         {67,70,74,77}, {68,72,75,79}, {70,74,77,80}}
    };
    for (unsigned key = 0; key < ARP_KEY_COUNT; ++key) {
        for (unsigned scale = 0; scale < ARP_SCALE_COUNT; ++scale) {
            for (unsigned degree = 0; degree < 7; ++degree) {
                for (unsigned voicing = 0; voicing < ARP_VOICING_COUNT; ++voicing) {
                    arp_t arp;
                    note_output_t out;
                    init(&arp, &out);
                    arp_set_mode(&arp, ARP_MODE_DIATONIC);
                    arp_set_diatonic(&arp, (arp_diatonic_t){(uint8_t)key, (arp_scale_t)scale,
                                                          (arp_voicing_t)voicing, ARP_OOS_IGNORE});
                    const uint8_t *expected = tones[scale][degree];
                    uint8_t root = (uint8_t)(expected[0] + key);
                    assert_on(&out, arp_note_on(&arp, &out, root, 0), root, 0);
                    for (unsigned n = 1; n < voicing + 3; ++n)
                        assert(next_step(&arp, &out) == expected[n] + key);
                    assert(next_step(&arp, &out) == expected[0] + key);
                    assert(note_manager_active_count() == 1);
                }
            }
        }
    }
}

static void test_diatonic_patterns(void)
{
    static const uint8_t expected[ARP_PATTERN_COUNT][6] = {
        {60,64,67,60,64,67}, {67,64,60,67,64,60}, {60,64,67,64,60,64},
        {60,64,67,67,64,60}, {0}, {60,64,67,60,64,67}
    };
    for (unsigned pattern = 0; pattern < ARP_PATTERN_COUNT; ++pattern) {
        arp_t arp;
        note_output_t out;
        init(&arp, &out);
        arp_set_mode(&arp, ARP_MODE_DIATONIC);
        arp_set_pattern(&arp, (arp_pattern_t)pattern);
        note_output_action_t first = arp_note_on(&arp, &out, 60, 0);
        assert_on(&out, first, first.note, 0);
        for (unsigned n = 0; n < 6; ++n) {
            uint8_t note = n ? next_step(&arp, &out) : first.note;
            if (pattern == ARP_PATTERN_RANDOM)
                assert(note == 60 || note == 64 || note == 67);
            else
                assert(note == expected[pattern][n]);
        }
    }
}

static void test_diatonic_held_and_limits(void)
{
    arp_t arp;
    note_output_t out;
    init(&arp, &out);
    arp_set_mode(&arp, ARP_MODE_DIATONIC);
    assert(!arp_note_on(&arp, &out, 61, 0).gate_changed && !arp.running);
    assert_on(&out, arp_note_on(&arp, &out, 60, 10), 60, 10);
    assert(!arp_note_on(&arp, &out, 63, 11).gate_changed);
    assert(next_step(&arp, &out) == 64);
    assert(!arp_note_on(&arp, &out, 62, 250011).gate_changed);
    assert(next_step(&arp, &out) == 62);
    assert(!arp_note_off(&arp, &out, 62, 8192).gate_changed);
    assert(next_step(&arp, &out) == 60);
    assert_off(arp_note_off(&arp, &out, 60, 8192));
    assert(!arp.running && !arp.step_us && note_manager_active_count() == 2);

    arp_diatonic_t options = {.outside = ARP_OOS_DOWN};
    arp_set_diatonic(&arp, options);
    assert_on(&out, arp_poll(&arp, &out, 8192, 800000), 62, 800000);
    assert(!arp_note_on(&arp, &out, 62, 800001).gate_changed);
    assert(next_step(&arp, &out) == 65);
    assert(!arp_note_off(&arp, &out, 62, 8192).gate_changed);
    assert(next_step(&arp, &out) == 69); /* 同じ実効ルートなので継続 */
    assert(!arp_note_off(&arp, &out, 63, 8192).gate_changed);
    assert(next_step(&arp, &out) == 60);

    init(&arp, &out);
    arp_set_mode(&arp, ARP_MODE_DIATONIC);
    options.key = 2; /* D majorでは0より下への補正は範囲外 */
    arp_set_diatonic(&arp, options);
    assert(!arp_note_on(&arp, &out, 0, 0).gate_changed);
    options.outside = ARP_OOS_UP;
    arp_set_diatonic(&arp, options);
    assert_on(&out, arp_poll(&arp, &out, 8192, 10), 1, 10);
    assert_off(arp_note_off(&arp, &out, 0, 8192));
    options.key = 4; /* E majorでは127より上への補正は範囲外 */
    arp_set_diatonic(&arp, options);
    assert(!arp_note_on(&arp, &out, 127, 20).gate_changed);
    options.outside = ARP_OOS_DOWN;
    arp_set_diatonic(&arp, options);
    assert_on(&out, arp_poll(&arp, &out, 8192, 30), 126, 30);
    assert(next_step(&arp, &out) == 126);
}

static void test_diatonic_live_edits(void)
{
    arp_t arp;
    note_output_t out;
    init(&arp, &out);
    arp_set_mode(&arp, ARP_MODE_DIATONIC);
    assert_on(&out, arp_note_on(&arp, &out, 64, 0), 64, 0);
    arp_diatonic_t options = {.key = 7};
    arp_set_diatonic(&arp, options); /* C majorとG majorでE minorの3音は同じ */
    assert(!arp_poll(&arp, &out, 8192, 1).gate_changed);
    assert(arp.gate_off_us == 125000 && arp.step_us == 250000);
    assert(next_step(&arp, &out) == 67);
    options.voicing = ARP_VOICING_SEVENTH;
    arp_set_diatonic(&arp, options);
    options.scale = ARP_SCALE_NATURAL_MINOR;
    arp_set_diatonic(&arp, options); /* G natural minorではEが無効 */
    assert(!arp_poll(&arp, &out, 8192, 250001).gate_changed);
    assert(arp.gate_off_us == 375000 && arp.step_us == 0);
    assert_off(arp_poll(&arp, &out, 8192, 375000));
    assert(!arp.running && !arp.step_us);
    options.outside = ARP_OOS_UP;
    arp_set_diatonic(&arp, options);
    assert_on(&out, arp_poll(&arp, &out, 8192, 400000), 65, 400000);
    assert(arp.step_us == 650000 && !arp_storage_stopped(&arp, &out));
    assert(next_step(&arp, &out) == 69);
    options.key = 0;
    options.scale = ARP_SCALE_MAJOR;
    arp_set_diatonic(&arp, options);
    assert(arp.step_us == 900000);
    assert(next_step(&arp, &out) == 64);
    assert(next_step(&arp, &out) == 67);
    assert(next_step(&arp, &out) == 71);
    assert(next_step(&arp, &out) == 74);
    assert_off(arp_set_enabled(&arp, &out, false, 8192));
    options.outside = ARP_OOS_IGNORE;
    arp_set_diatonic(&arp, options);
    assert(!arp_due(&arp, &out, 3000000) && arp_storage_stopped(&arp, &out));
}

static void test_diatonic_recovery_before_gate_fall(void)
{
    arp_t arp;
    note_output_t out;
    init(&arp, &out);
    arp_set_mode(&arp, ARP_MODE_DIATONIC);
    assert_on(&out, arp_note_on(&arp, &out, 64, 0), 64, 0);
    arp_set_diatonic(&arp, (arp_diatonic_t){.scale = ARP_SCALE_NATURAL_MINOR});
    assert(!arp_poll(&arp, &out, 8192, 100).gate_changed);
    assert(arp.step_us == 0 && arp.gate_off_us == 125000 && !arp_storage_stopped(&arp, &out));
    arp_set_diatonic(&arp, (arp_diatonic_t){.outside = ARP_OOS_UP});
    assert(!arp_poll(&arp, &out, 8192, 200).gate_changed);
    assert_off(arp_poll(&arp, &out, 8192, 125000));
    assert_on(&out, arp_poll(&arp, &out, 8192, 125001), 64, 125001);
    assert(arp.step_us == 375001);
}

static void test_rhythm_presets(void)
{
    static const char *const names[] = {
        "STRAIGHT", "PULSE", "OFFBEAT", "DOUBLE", "TRIPLE",
        "ACID 1", "ACID 2", "ACID 3", "ACID 4", "PSY 1", "PSY 2", "PSY 3",
        "METAL 1", "METAL 2", "METAL 3", "SLIDE 1", "SLIDE 2", "SLIDE 3", "SLIDE 4",
        "ACCENT 1", "ACCENT 2", "ACCENT 3", "ACCENT 4", "ACCENT 5"
    };
    static const char *const sequences[] = {
        "NNNN", "NRNR", "RRNR", "NNRR", "NNNR", "NNRNNRNR", "NTNRNNRN",
        "NRNNTRNN", "NTRNNTNR", "RNNN", "RNRN", "RNNR", "NTNN", "NNNT", "NNNNNNRR",
        "NSNN", "NNNS", "NSRNNSNR", "NSSRNTNS",
        "ANNN", "ANAN", "ANNANNAN", "ASNRASNR", "AXNRNSAR"
    };
    assert(RHYTHM_COUNT >= sizeof names / sizeof names[0]);
    for (unsigned id = 0; id < sizeof names / sizeof names[0]; ++id) {
        const rhythm_preset_t *preset = rhythm_preset((rhythm_id_t)id);
        unsigned length = (unsigned)strlen(sequences[id]);
        assert(strcmp(preset->name, names[id]) == 0);
        assert(preset->length == length);
        bool has_note = false;
        for (unsigned pos = 0; pos < 2u * length; ++pos) {
            char expected = sequences[id][pos % length];
            rhythm_step_t step = rhythm_step(preset, pos);
            assert(step == (expected != 'T' && expected != 'R' ? RHYTHM_NOTE :
                            expected == 'T' ? RHYTHM_TIE : RHYTHM_REST));
            unsigned attributes = 0;
            if (expected == 'S' || expected == 'X') attributes |= RHYTHM_ATTR_SLIDE;
            if (expected == 'A' || expected == 'X') attributes |= RHYTHM_ATTR_ACCENT;
            assert(rhythm_attributes(preset, pos) == attributes);
            has_note |= step == RHYTHM_NOTE;
        }
        assert(has_note);
    }
    const uint8_t flags[16] = {[3] = RHYTHM_ATTR_SLIDE};
    const uint8_t steps[] = {
        RHYTHM_TIE, RHYTHM_TIE, RHYTHM_TIE, RHYTHM_NOTE,
        RHYTHM_NOTE, RHYTHM_REST, RHYTHM_NOTE, RHYTHM_NOTE,
        RHYTHM_NOTE, RHYTHM_NOTE, RHYTHM_NOTE, RHYTHM_NOTE,
        RHYTHM_REST, RHYTHM_NOTE, RHYTHM_NOTE, RHYTHM_NOTE
    };
    const rhythm_preset_t boundary = {"TEST", steps, sizeof steps, flags};
    assert(rhythm_note_length(&boundary, 15) == 4);
    assert(rhythm_note_length(&boundary, 0) == 0);
    assert(rhythm_attributes(&boundary, 15 + rhythm_note_length(&boundary, 15)) == RHYTHM_ATTR_SLIDE);
}

static void test_rhythm_and_pitch_cycles(void)
{
    for (unsigned mode = 0; mode < ARP_MODE_COUNT; ++mode) {
        arp_t arp;
        note_output_t out;
        init(&arp, &out);
        arp_set_mode(&arp, (arp_mode_t)mode);
        arp_set_rhythm(&arp, RHYTHM_PULSE);
        static const uint8_t notes[] = {60, 64, 67};
        assert_on(&out, arp_note_on(&arp, &out, notes[0], 0), notes[0], 0);
        if (mode == ARP_MODE_NORMAL) {
            assert(!arp_note_on(&arp, &out, 64, 10).gate_changed);
            assert(!arp_note_on(&arp, &out, 67, 11).gate_changed);
        }
        for (unsigned n = 1; n <= 6; ++n) {
            uint64_t grid = (uint64_t)n * 500000u;
            assert_off(arp_poll(&arp, &out, 8192, grid - 375000u));
            note_output_action_t rest = arp_poll(&arp, &out, 8192, grid - 250000u);
            assert(!rest.gate_changed && !rest.pitch_changed && !out.gate_high);
            assert(!arp_storage_stopped(&arp, &out));
            assert_on(&out, arp_poll(&arp, &out, 8192, grid), notes[n % 3], grid);
        }
    }
}

static void test_rhythm_start_tie_and_stop(void)
{
    arp_t arp;
    note_output_t out;
    init(&arp, &out);
    arp_set_rhythm(&arp, RHYTHM_OFFBEAT);
    assert(!arp_note_on(&arp, &out, 60, 100).gate_changed);
    assert(arp.running && !arp_storage_stopped(&arp, &out));
    assert(!arp_poll(&arp, &out, 8192, 250100).gate_changed);
    assert(!arp_poll(&arp, &out, 8192, 500099).gate_changed);
    assert_on(&out, arp_poll(&arp, &out, 8192, 500100), 60, 500100);
    assert_off(arp_poll(&arp, &out, 8192, 625100));
    assert(!arp_poll(&arp, &out, 8192, 750100).gate_changed);
    (void)arp_note_off(&arp, &out, 60, 8192);
    assert(!arp_due(&arp, &out, 1000100) && arp_storage_stopped(&arp, &out));

    arp_set_rhythm(&arp, RHYTHM_METAL_1);
    arp_set_bpm(&arp, 150);
    arp_set_rate(&arp, ARP_RATE_SIXTEENTH);
    assert_on(&out, arp_note_on(&arp, &out, 60, 1100000), 60, 1100000);
    assert(arp.step_us == 1200000 && arp.gate_off_us == 1200000);
    assert(!arp_poll(&arp, &out, 8192, 1199999).gate_changed);
    assert_off(arp_poll(&arp, &out, 8192, 1200000));
    note_output_action_t tie = arp_poll(&arp, &out, 8192, 1200000);
    assert(!tie.pitch_changed && !tie.gate_changed && arp.last_note == 60);
    assert(arp.step_us == 1300000 && !arp_storage_stopped(&arp, &out));
    (void)arp_set_enabled(&arp, &out, false, 8192);
    assert(!arp_due(&arp, &out, 1500000) && arp_storage_stopped(&arp, &out));
}

static void test_rhythm_change_and_overlap(void)
{
    arp_t arp;
    note_output_t out;
    init(&arp, &out);
    arp_set_mode(&arp, ARP_MODE_CHORD);
    arp_set_rhythm(&arp, RHYTHM_METAL_2);
    assert_on(&out, arp_note_on(&arp, &out, 60, 0), 60, 0);
    assert(next_step(&arp, &out) == 64);
    assert_off(arp_poll(&arp, &out, 8192, 375000));
    assert_on(&out, arp_poll(&arp, &out, 8192, 520000), 67, 520000);
    assert(arp.gate_off_us == 770000 && arp.step_us == 750000);
    arp_set_rhythm(&arp, RHYTHM_STRAIGHT);
    arp_set_bpm(&arp, 240);
    arp_set_rate(&arp, ARP_RATE_SIXTEENTH);
    assert(arp.gate_off_us == 770000 && arp.step_us == 750000);
    note_output_action_t low = arp_poll(&arp, &out, 8192, 750000);
    assert(low.gate_changed && !low.gate_high && low.pitch_changed && low.note == 60);
    assert(out.pending && arp.step_us == 812500 && arp.gate_off_us == 781350);
    assert(!arp_poll(&arp, &out, 8192, 750099).gate_changed);
    note_output_action_t high = arp_poll(&arp, &out, 8192, 750200);
    assert(high.gate_changed && high.gate_high && !high.pitch_changed);
    assert(!arp_poll(&arp, &out, 8192, 770000).gate_changed);
    assert(arp.gate_off_us == 781450);
    assert_off(arp_poll(&arp, &out, 8192, 781450));
    assert_on(&out, arp_poll(&arp, &out, 8192, 812500), 64, 812500);

    arp_set_rhythm(&arp, RHYTHM_PULSE);
    assert(arp.rhythm_position == 0 && arp.step_us == 875000);
    assert_off(arp_note_off(&arp, &out, 60, 8192));
    assert(!arp_due(&arp, &out, 875000) && arp_storage_stopped(&arp, &out));
}

static void test_rhythm_cut_or_cancel_overlap(void)
{
    for (unsigned rest = 0; rest < 2; ++rest) {
        arp_t arp;
        note_output_t out;
        init(&arp, &out);
        arp_set_rhythm(&arp, RHYTHM_OFFBEAT);
        assert(!arp_note_on(&arp, &out, 60, 0).gate_changed);
        arp_set_rhythm(&arp, RHYTHM_METAL_1);
        assert_on(&out, arp_poll(&arp, &out, 8192, 270000), 60, 270000);
        assert(arp.gate_off_us == 520000 && arp.step_us == 500000);
        arp_set_rhythm(&arp, rest ? RHYTHM_OFFBEAT : RHYTHM_STRAIGHT);
        note_output_action_t action = arp_poll(&arp, &out, 8192, 500000);
        assert(action.gate_changed && !action.gate_high);
        assert(action.pitch_changed == !rest && out.pending == !rest);
        if (rest) assert(arp.gate_off_us == 0 && !arp_storage_stopped(&arp, &out));
        (void)arp_note_off(&arp, &out, 60, 8192);
        assert(!out.pending && !arp_due(&arp, &out, 750000));
        assert(arp_storage_stopped(&arp, &out));
    }
}

static void test_rhythm_late_and_source_change(void)
{
    arp_t arp;
    note_output_t out;
    init(&arp, &out);
    arp_set_mode(&arp, ARP_MODE_CHORD);
    arp_set_rhythm(&arp, RHYTHM_PULSE);
    assert_on(&out, arp_note_on(&arp, &out, 60, 0), 60, 0);
    assert(!arp_note_on(&arp, &out, 62, 100).gate_changed);
    assert(arp.rhythm_position == 1);
    assert_off(arp_poll(&arp, &out, 8192, 750000));
    assert(!arp_poll(&arp, &out, 8192, 750000).gate_changed);
    assert(arp.rhythm_position == 0 && arp.last_note == 60 && arp.step_us == 1000000);
    arp_set_mode(&arp, ARP_MODE_DIATONIC);
    assert(arp.rhythm_position == 0 && arp.step_us == 1000000);
    assert_on(&out, arp_poll(&arp, &out, 8192, 1000000), 62, 1000000);
}

static glide_output_t apply_arp_pitch(note_output_t *out, note_output_action_t action,
    uint8_t note, uint32_t mode, uint32_t ms, uint16_t bend, uint64_t now)
{
    assert(action.gate_changed && action.gate_high && action.pitch_changed && action.note == note);
    return note_output_select_arp_pitch(out, action.note, mode, ms,
                                       GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, bend, now);
}

static void test_arp_glide_modes(void)
{
    const uint32_t cubic_ms = glide_time_control_map(2047.5f, GLIDE_POT_MAPPING_CUBIC);
    assert(cubic_ms == 625);
    for (unsigned arp_mode = 0; arp_mode < ARP_MODE_COUNT; ++arp_mode) {
        for (unsigned glide_mode = GLIDE_OFF; glide_mode <= GLIDE_LEGATO_ONLY; ++glide_mode) {
            arp_t arp;
            note_output_t out;
            init(&arp, &out);
            arp_set_mode(&arp, (arp_mode_t)arp_mode);
            (void)apply_arp_pitch(&out, arp_note_on(&arp, &out, 60, 0), 60,
                                  glide_mode, 1000, 8192, 0);
            assert(!out.glide.moving);
            if (arp_mode == ARP_MODE_NORMAL)
                assert(!arp_note_on(&arp, &out, 64, 1).gate_changed);
            assert_off(arp_poll(&arp, &out, 8192, 125000));
            uint16_t held = out.glide.last_code;
            glide_output_t pitch = apply_arp_pitch(&out, arp_poll(&arp, &out, 8192, 250000),
                                                   64, glide_mode, cubic_ms, 8192, 250000);
            if (out.glide.moving) assert(out.glide.duration_us == 625000);
            assert(arp.step_us == 500000 && arp.gate_off_us == 375000);
            assert(out.glide.moving == (glide_mode == GLIDE_ALWAYS));
            assert((pitch.code == held) == (glide_mode == GLIDE_ALWAYS));
            if (arp_mode == ARP_MODE_NORMAL)
                assert(!arp_note_off(&arp, &out, 64, 8192).gate_changed);
            assert_off(arp_note_off(&arp, &out, 60, 8192));
            assert(!out.glide.moving && !out.glide.active && !arp_due(&arp, &out, 500000));
        }
    }
}

static void test_arp_glide_rest_bend_and_retarget(void)
{
    arp_t arp;
    note_output_t out;
    init(&arp, &out);
    arp_set_mode(&arp, ARP_MODE_CHORD);
    arp_set_rhythm(&arp, RHYTHM_PULSE);
    (void)apply_arp_pitch(&out, arp_note_on(&arp, &out, 60, 0), 60, GLIDE_ALWAYS, 1000, 8192, 0);
    assert_off(arp_poll(&arp, &out, 8192, 125000));
    assert(!arp_poll(&arp, &out, 8192, 250000).gate_changed);
    (void)apply_arp_pitch(&out, arp_poll(&arp, &out, 8192, 500000), 64,
                          GLIDE_ALWAYS, 1000, 8192, 500000);
    uint16_t regular = note_output_update_pitch(&out, 8192, 600000, true).code;
    assert(note_output_update_pitch(&out, 12288, 600000, true).code > regular);
    assert(note_output_update_pitch(&out, 8192, 600000, true).code == regular);
    assert_off(arp_poll(&arp, &out, 8192, 625000));
    assert(out.glide.moving && !out.gate_high);
    note_output_action_t rest = arp_poll(&arp, &out, 8192, 750000);
    assert(!rest.gate_changed && !rest.pitch_changed && out.glide.start_us == 500000);
    uint16_t bent = note_output_update_pitch(&out, 12288, 999000, false).code;
    glide_output_t next = apply_arp_pitch(&out, arp_poll(&arp, &out, 12288, 1000000), 67,
                                          GLIDE_ALWAYS, 1000, 12288, 1000000);
    assert(next.code == bent && out.glide.start_us == 1000000 && out.glide.moving);
    assert(note_output_update_pitch(&out, 8192, 1000000, true).code < bent);
    assert_off(arp_note_off(&arp, &out, 60, 8192));
    assert(!out.glide.moving && arp_storage_stopped(&arp, &out));
}

static void test_arp_glide_tie_repeat_and_zero(void)
{
    arp_t arp;
    note_output_t out;
    init(&arp, &out);
    arp_set_rhythm(&arp, RHYTHM_METAL_1);
    (void)apply_arp_pitch(&out, arp_note_on(&arp, &out, 60, 0), 60, GLIDE_ALWAYS, 1000, 8192, 0);
    assert(!arp_note_on(&arp, &out, 64, 1).gate_changed);
    assert_off(arp_poll(&arp, &out, 8192, 250000));
    assert(!arp_poll(&arp, &out, 8192, 250000).gate_changed);
    arp_set_rhythm(&arp, RHYTHM_METAL_2);
    arp_set_rhythm(&arp, RHYTHM_METAL_1);
    (void)apply_arp_pitch(&out, arp_poll(&arp, &out, 8192, 500000), 64,
                          GLIDE_ALWAYS, 1000, 8192, 500000);
    assert(!arp_note_off(&arp, &out, 60, 8192).gate_changed);
    assert_off(arp_poll(&arp, &out, 8192, 750000));
    note_output_action_t tie = arp_poll(&arp, &out, 8192, 750000);
    assert(!tie.gate_changed && !tie.pitch_changed && out.glide.moving);
    uint16_t gliding = note_output_update_pitch(&out, 8192, 751000, false).code;
    assert(gliding > 0 && out.glide.last_note == 64);
    (void)apply_arp_pitch(&out, arp_poll(&arp, &out, 8192, 1000000), 64,
                          GLIDE_ALWAYS, 400, 8192, 1000000);
    assert(out.glide.moving && out.glide.duration_us == 1000000 && out.glide.start_us == 500000);
    assert_off(arp_poll(&arp, &out, 8192, 1125000));
    (void)apply_arp_pitch(&out, arp_poll(&arp, &out, 8192, 1250000), 64,
                          GLIDE_ALWAYS, 0, 8192, 1250000);
    assert(!out.glide.moving);
    assert_off(arp_set_enabled(&arp, &out, false, 8192));
    assert(!arp_due(&arp, &out, 1500000) && !out.glide.active);
}

static void test_octaves_modes_and_patterns(void)
{
    static const uint8_t tones[] = {36,40,43,48,52,55,60,64,67,72,76,79};
    for (unsigned mode = 0; mode < ARP_MODE_COUNT; ++mode) {
        for (unsigned octaves = 1; octaves <= ARP_MAX_OCTAVES; ++octaves) {
            for (unsigned pattern = 0; pattern < ARP_PATTERN_COUNT; ++pattern) {
                arp_t arp;
                note_output_t out;
                init(&arp, &out);
                assert(arp.octaves == 1);
                arp_set_mode(&arp, (arp_mode_t)mode);
                arp_set_pattern(&arp, (arp_pattern_t)pattern);
                arp_set_octaves(&arp, octaves);
                unsigned stride = mode == ARP_MODE_NORMAL ? 3u : 1u;
                unsigned count = octaves * 3u / stride;
                note_output_action_t first = arp_note_on(&arp, &out, 36, 0);
                assert_on(&out, first, first.note, 0);
                for (unsigned n = 0; n < count * 3; ++n) {
                    uint8_t note = n ? next_step(&arp, &out) : first.note;
                    unsigned index = n % count;
                    if (pattern == ARP_PATTERN_DOWN) index = count - 1u - index;
                    if (pattern == ARP_PATTERN_UP_DOWN && count > 1) {
                        unsigned period = 2 * count - 2;
                        index = n % period;
                        if (index >= count) index = period - index;
                    }
                    if (pattern == ARP_PATTERN_UP_DOWN_2) {
                        index = n % (2 * count);
                        if (index >= count) index = 2 * count - 1u - index;
                    }
                    if (pattern == ARP_PATTERN_RANDOM) {
                        for (index = 0; index < count && tones[index * stride] != note; ++index) {}
                        assert(index < count);
                    }
                    assert(note == tones[index * stride]);
                }
                assert(note_manager_active_count() == 1);
            }
        }
    }
}

static void test_octave_bounds_and_load(void)
{
    arp_t arp;
    note_output_t out;
    init(&arp, &out);
    arp_set_octaves(&arp, 2);
    arp_set_pattern(&arp, ARP_PATTERN_AS_PLAYED);
    assert_on(&out, arp_note_on(&arp, &out, 60, 0), 60, 0);
    assert(!arp_note_on(&arp, &out, 48, 1).gate_changed);
    assert(next_step(&arp, &out) == 48);
    assert(next_step(&arp, &out) == 72);
    assert(next_step(&arp, &out) == 60);

    const uint8_t roots[] = {0, 23, 24, 73, 74, 127};
    const uint8_t next[] = {36, 47, 36, 85, 74, 127};
    for (unsigned i = 0; i < sizeof roots; ++i) {
        init(&arp, &out);
        arp_set_octaves(&arp, 4);
        assert_on(&out, arp_note_on(&arp, &out, roots[i], 0), roots[i], 0);
        assert(next_step(&arp, &out) == next[i]);
    }

    init(&arp, &out);
    arp_set_octaves(&arp, 4);
    assert_on(&out, arp_note_on(&arp, &out, 0, 0), 0, 0);
    for (unsigned note = 1; note < 128; ++note)
        assert(!arp_note_on(&arp, &out, (uint8_t)note, 1).gate_changed);
    assert(note_manager_active_count() == 128);
    for (unsigned note = 1; note < 128; ++note) assert(next_step(&arp, &out) == note);
    assert(next_step(&arp, &out) == 0);
    assert_off(arp_set_enabled(&arp, &out, false, 8192));
    arp_set_octaves(&arp, 2);
    assert(!arp_due(&arp, &out, 40000000) && arp_storage_stopped(&arp, &out));
}

static void test_octave_edit_preserves_clock_and_glide(void)
{
    arp_t arp;
    note_output_t out;
    init(&arp, &out);
    arp_set_rhythm(&arp, RHYTHM_PULSE);
    arp_set_octaves(&arp, 2);
    (void)apply_arp_pitch(&out, arp_note_on(&arp, &out, 48, 0), 48, GLIDE_ALWAYS, 1000, 8192, 0);
    assert_off(arp_poll(&arp, &out, 8192, 125000));
    assert(!arp_poll(&arp, &out, 8192, 250000).pitch_changed);
    (void)apply_arp_pitch(&out, arp_poll(&arp, &out, 8192, 500000), 60,
                          GLIDE_ALWAYS, 1000, 8192, 500000);
    uint8_t phase = arp.rhythm_position;
    arp_set_octaves(&arp, 3);
    assert(arp.gate_off_us == 625000 && arp.step_us == 750000 && arp.rhythm_position == phase);
    assert_off(arp_poll(&arp, &out, 8192, 625000));
    assert(!arp_poll(&arp, &out, 8192, 750000).pitch_changed);
    assert(out.glide.moving && out.glide.last_note == 60);
    uint16_t previous = note_output_update_pitch(&out, 8192, 999000, false).code;
    glide_output_t retarget = apply_arp_pitch(&out, arp_poll(&arp, &out, 8192, 1000000), 72,
                                              GLIDE_ALWAYS, 1000, 8192, 1000000);
    assert(retarget.code == previous && out.glide.moving);
    arp_set_octaves(&arp, 1);
    assert_off(arp_poll(&arp, &out, 8192, 1125000));
    assert(!arp_poll(&arp, &out, 8192, 1250000).pitch_changed);
    assert_on(&out, arp_poll(&arp, &out, 8192, 1500000), 48, 1500000);
    assert_off(arp_note_off(&arp, &out, 48, 8192));
    assert(!arp_due(&arp, &out, 3000000) && arp_storage_stopped(&arp, &out));
}

static glide_output_t apply_slide(note_output_t *out, note_output_action_t action,
                                  uint32_t mode, uint32_t ms, uint16_t bend, uint64_t now)
{
    assert(action.slide && action.pitch_changed && !action.gate_changed && out->gate_high);
    assert(!out->pending);
    return note_output_select_arp_pitch(out, action.note, action.slide ? GLIDE_ALWAYS : mode,
        ms, GLIDE_TIME_CONSTANT, GLIDE_CURVE_LINEAR, bend, now);
}

static void test_slide_modes_and_patterns(void)
{
    for (unsigned mode = 0; mode < ARP_MODE_COUNT; ++mode) {
        for (unsigned pattern = 0; pattern < ARP_PATTERN_COUNT; ++pattern) {
            arp_t arp;
            note_output_t out;
            init(&arp, &out);
            arp_set_mode(&arp, (arp_mode_t)mode);
            arp_set_pattern(&arp, (arp_pattern_t)pattern);
            arp_set_octaves(&arp, 2);
            arp_set_rhythm(&arp, RHYTHM_SLIDE_1);
            note_output_action_t first = arp_note_on(&arp, &out, 36, 0);
            assert_on(&out, first, first.note, 0);
            assert(!arp_due(&arp, &out, 125000));
            note_output_action_t second = arp_poll(&arp, &out, 8192, 250000);
            (void)apply_slide(&out, second, GLIDE_OFF, 1000, 8192, 250000);
            assert(arp.last_note == second.note && arp.step_us == 500000);
            if (pattern != ARP_PATTERN_RANDOM) {
                assert(first.note != second.note);
                assert(out.glide.moving);
            }
            assert_off(arp_poll(&arp, &out, 8192, 375000));
            note_output_action_t third = arp_poll(&arp, &out, 8192, 500000);
            assert(!third.slide && third.pitch_changed && third.gate_high && third.gate_changed);
            assert_off(arp_note_off(&arp, &out, 36, 8192));
            assert(!arp.slide_link && !arp_due(&arp, &out, 750000));
        }
    }
}

static void test_slide_chain_and_rhythm_change(void)
{
    for (unsigned glide_mode = GLIDE_OFF; glide_mode <= GLIDE_LEGATO_ONLY; ++glide_mode) {
        arp_t arp;
        note_output_t out;
        init(&arp, &out);
        arp_set_mode(&arp, ARP_MODE_CHORD);
        arp_set_rhythm(&arp, RHYTHM_SLIDE_4);
        assert_on(&out, arp_note_on(&arp, &out, 60, 0), 60, 0);
        note_output_action_t first = arp_poll(&arp, &out, 8192, 250000);
        assert(first.note == 64);
        (void)apply_slide(&out, first, glide_mode, 1000, 8192, 250000);
        assert(out.glide.moving);
        uint16_t base = note_output_update_pitch(&out, 8192, 400000, true).code;
        assert(note_output_update_pitch(&out, 12288, 400000, true).code > base);
        note_output_action_t second = arp_poll(&arp, &out, 12288, 500000);
        assert(second.note == 67);
        (void)apply_slide(&out, second, glide_mode, 0, 12288, 500000);
        assert(!out.glide.moving && out.gate_high);
        assert_off(arp_poll(&arp, &out, 12288, 625000));
        assert(!arp_poll(&arp, &out, 12288, 750000).pitch_changed);
        assert_on(&out, arp_poll(&arp, &out, 8192, 1000000), 60, 1000000);
        assert_off(arp_poll(&arp, &out, 8192, 1250000));
        assert(!arp_poll(&arp, &out, 8192, 1250000).pitch_changed); /* TIE */
        assert_on(&out, arp_poll(&arp, &out, 8192, 1500000), 64, 1500000);
        assert(arp.slide_link && !arp_due(&arp, &out, 1625000));
        arp_set_rhythm(&arp, RHYTHM_STRAIGHT);
        assert(!arp.slide_link && arp.step_us == 1750000);
        assert_off(arp_poll(&arp, &out, 8192, 1700000));
        note_output_action_t next = arp_poll(&arp, &out, 8192, 1750000);
        assert(!next.slide);
        assert_on(&out, next, 67, 1750000);
    }
}

static void test_slide_cycle_fallback_and_stop(void)
{
    arp_t arp;
    note_output_t out;
    init(&arp, &out);
    arp_set_rhythm(&arp, RHYTHM_SLIDE_1);
    assert_on(&out, arp_note_on(&arp, &out, 60, 0), 60, 0);
    (void)apply_slide(&out, arp_poll(&arp, &out, 8192, 250000), GLIDE_OFF, 500, 8192, 250000);
    assert_off(arp_set_enabled(&arp, &out, false, 8192));
    assert(!arp.slide_link && !out.glide.active && !arp_due(&arp, &out, 1500000));

    init(&arp, &out);
    arp_set_rhythm(&arp, RHYTHM_SLIDE_2);
    assert_on(&out, arp_note_on(&arp, &out, 60, 0), 60, 0);
    assert(next_step(&arp, &out) == 60);
    assert(next_step(&arp, &out) == 60);
    assert(!arp_due(&arp, &out, 625000));
    (void)apply_slide(&out, arp_poll(&arp, &out, 8192, 750000), GLIDE_OFF, 500, 8192, 750000);
    assert(next_step(&arp, &out) == 60); /* 末尾SLIDEから先頭の通常NOTE */
    assert_off(arp_note_off(&arp, &out, 60, 8192));

    init(&arp, &out);
    arp_set_rhythm(&arp, RHYTHM_SLIDE_3);
    assert_on(&out, arp_note_on(&arp, &out, 60, 0), 60, 0);
    (void)apply_slide(&out, arp_poll(&arp, &out, 8192, 250000), GLIDE_OFF, 500, 8192, 250000);
    assert_off(arp_poll(&arp, &out, 8192, 375000));
    assert(!arp_poll(&arp, &out, 8192, 500000).pitch_changed); /* REST */
    /* 遅延で先行NOTEを飛ばしたSLIDEは通常NOTEとして発音する。 */
    note_output_action_t fallback = arp_poll(&arp, &out, 8192, 1250000);
    assert(!fallback.slide);
    assert_on(&out, fallback, 60, 1250000);
}

static void test_accent_lifetime(void)
{
    arp_t arp;
    note_output_t out;
    midi_control_t midi;
    midi_control_init(&midi);
    init(&arp, &out);
    arp_set_mode(&arp, ARP_MODE_CHORD);
    arp_set_rhythm(&arp, RHYTHM_ACCENT_5);
    assert_on(&out, arp_note_on(&arp, &out, 60, 0), 60, 0);
    assert(arp.accent && out.gate_high);
    assert(midi_control_assign_with_accent(&midi, ACCENT_ADD, 25, arp.running, arp.accent) == 1024);
    assert(midi_control_assign_with_accent(&midi, ACCENT_OFF, 25, arp.running, arp.accent) == 0);
    note_output_action_t both = arp_poll(&arp, &out, 8192, 250000);
    assert(both.slide && both.pitch_changed && both.note == 64 && !both.gate_changed && arp.accent);
    assert_off(arp_poll(&arp, &out, 8192, 375000));
    assert(arp.accent && !out.gate_high);
    note_output_action_t note = arp_poll(&arp, &out, 8192, 500000);
    assert(note.gate_high && !note.slide && !arp.accent);
    assert_off(arp_poll(&arp, &out, 8192, 625000));
    assert(!arp_poll(&arp, &out, 8192, 750000).pitch_changed && !arp.accent && arp.running);
    midi.assign_value = 127;
    assert(midi_control_assign_with_accent(&midi, ACCENT_SCALED, 25, arp.running, arp.accent) == 3071);
    arp_set_rhythm(&arp, RHYTHM_ACCENT_1);
    assert(arp_poll(&arp, &out, 8192, 1000000).pitch_changed && arp.accent);
    arp_set_rhythm(&arp, RHYTHM_ACCENT_2);
    assert(!arp.accent && arp.step_us == 1250000);
    assert_off(arp_poll(&arp, &out, 8192, 1125000));
    assert(arp_poll(&arp, &out, 8192, 1250000).pitch_changed && arp.accent);
    assert_off(arp_note_off(&arp, &out, 60, 8192));
    assert(!arp.accent && !arp.running && !arp_due(&arp, &out, 1500000));
    assert(midi_control_assign_with_accent(&midi, ACCENT_SCALED, 25, arp.running, arp.accent) == 4095);

    init(&arp, &out);
    arp_set_rhythm(&arp, RHYTHM_ACCENT_1);
    assert_on(&out, arp_note_on(&arp, &out, 60, 0), 60, 0);
    /* 実験プリセットにないACCENT直後のTIEを、継続中のステップとして与える。 */
    arp.rhythm = RHYTHM_METAL_1;
    assert_off(arp_poll(&arp, &out, 8192, 125000));
    assert(!arp_poll(&arp, &out, 8192, 250000).pitch_changed && arp.accent);
    arp_poll(&arp, &out, 8192, 675000); /* 遅延でNOTEが欠落 */
    assert(!arp.accent);
    (void)arp_set_enabled(&arp, &out, false, 8192);
    assert(!arp.running && !arp.accent);
    midi.assign_value = 64;
    const uint16_t base = midi_control_assign_output(&midi);
    assert(midi_control_assign_with_accent(&midi, ACCENT_ADD, 25, arp.running, arp.accent) == base);

    init(&arp, &out);
    arp_set_rhythm(&arp, RHYTHM_ACID_2);
    assert_on(&out, arp_note_on(&arp, &out, 60, 0), 60, 0);
    for (uint64_t now = 0; now <= 4000000; now += 125000) {
        (void)arp_poll(&arp, &out, 8192, now);
        assert(arp.running && !arp.accent);
        assert(midi_control_assign_with_accent(&midi, ACCENT_ADD, 25, arp.running, arp.accent) == base);
    }
}

static void test_gate_length_and_tie(void)
{
    for (unsigned percent = 5; percent <= 100; percent += 5) {
        arp_t arp;
        note_output_t out;
        init(&arp, &out);
        assert(arp.gate_length == 50);
        arp_set_gate_length(&arp, percent);
        arp_set_gate_length(&arp, 0);
        arp_set_gate_length(&arp, 26);
        arp_set_gate_length(&arp, 105);
        assert(arp.gate_length == percent);
        arp_set_bpm(&arp, 150);
        arp_set_rate(&arp, ARP_RATE_SIXTEENTH);
        arp_set_rhythm(&arp, RHYTHM_ACID_2);
        assert_on(&out, arp_note_on(&arp, &out, 60, 0), 60, 0);
        uint64_t end = 200000u * percent / 100u;
        assert(arp.gate_off_us == end && arp.step_us == 100000);
        if (end <= 100000) assert_off(arp_poll(&arp, &out, 8192, end));
        assert(!arp_poll(&arp, &out, 8192, 100000).pitch_changed);
        assert(out.gate_high == (end > 100000) && arp.step_us == 200000);
        if (end > 100000 && end < 200000) assert_off(arp_poll(&arp, &out, 8192, end));
        note_output_action_t next = arp_poll(&arp, &out, 8192, 200000);
        assert(next.pitch_changed && next.gate_changed && next.gate_high == (percent < 100));
    }
}

static void test_gate_length_fast_live_edit_and_stop(void)
{
    arp_t arp;
    note_output_t out;
    init(&arp, &out);
    arp_set_bpm(&arp, 240);
    arp_set_rate(&arp, ARP_RATE_THIRTY_SECOND);
    arp_set_gate_length(&arp, 100);
    assert_on(&out, arp_note_on(&arp, &out, 60, 0), 60, 0);
    assert(arp.gate_off_us == 31250);
    note_output_action_t low = arp_poll(&arp, &out, 8192, 31250);
    assert(low.gate_changed && !low.gate_high && low.pitch_changed && out.pending);
    assert(out.deadline_us == 31350 && arp.gate_off_us == 62500 && arp.step_us == 62500);
    assert(!arp_poll(&arp, &out, 8192, 31349).gate_changed);
    assert(arp_poll(&arp, &out, 8192, 31350).gate_high);
    arp_set_gate_length(&arp, 5);
    assert(arp.gate_off_us == 62500 && arp.step_us == 62500 && arp.rhythm_position == 2);
    low = arp_poll(&arp, &out, 8192, 62500);
    assert(low.gate_changed && !low.gate_high && low.pitch_changed && out.pending);
    assert(out.deadline_us == 62600 && arp.gate_off_us == 64162);
    assert(arp_poll(&arp, &out, 8192, 62600).gate_high);
    assert_off(arp_poll(&arp, &out, 8192, 64162));
    assert(!arp_storage_stopped(&arp, &out));
    arp_set_gate_length(&arp, 100);
    assert_on(&out, arp_poll(&arp, &out, 8192, 93750), 60, 93750);
    assert(arp_poll(&arp, &out, 8192, 125000).pitch_changed && out.pending);
    (void)arp_note_off(&arp, &out, 60, 8192);
    assert(!out.pending && !out.gate_high && arp_storage_stopped(&arp, &out));
    assert(!arp_due(&arp, &out, 200000));
}

static void test_gate_length_slide_and_expired_retrigger(void)
{
    arp_t arp;
    note_output_t out;
    init(&arp, &out);
    arp_set_gate_length(&arp, 5);
    arp_set_rhythm(&arp, RHYTHM_ACCENT_5);
    assert_on(&out, arp_note_on(&arp, &out, 60, 0), 60, 0);
    assert(arp.accent && !arp_poll(&arp, &out, 8192, 12500).gate_changed);
    arp_set_gate_length(&arp, 100);
    note_output_action_t slide = arp_poll(&arp, &out, 8192, 250000);
    assert(slide.slide && slide.pitch_changed && !slide.gate_changed && arp.accent);
    note_output_action_t low = arp_poll(&arp, &out, 8192, 500000);
    assert(low.gate_changed && !low.gate_high && low.pitch_changed && out.pending && !arp.accent);
    /* RESTまでポーリングがなければ、期限切れの予約を立ち上げない。 */
    assert(!arp_poll(&arp, &out, 8192, 750000).gate_changed);
    assert(!out.pending && !out.gate_high);
    assert(!arp_poll(&arp, &out, 8192, 750000).pitch_changed);
    assert(arp.step_us == 1000000 && !arp_storage_stopped(&arp, &out));
}

static void test_full_gate_fractional_clock_and_live_changes(void)
{
    arp_t arp;
    note_output_t out;
    init(&arp, &out);
    arp_set_bpm(&arp, 137);
    arp_set_rate(&arp, ARP_RATE_EIGHTH_TRIPLET);
    arp_set_gate_length(&arp, 100);
    arp_set_rhythm(&arp, RHYTHM_METAL_1);
    assert_on(&out, arp_note_on(&arp, &out, 60, 0), 60, 0);
    assert(arp.gate_off_us == 120000000u / 411);
    assert(!arp_poll(&arp, &out, 8192, arp.step_us).pitch_changed);
    uint64_t boundary = arp.step_us;
    assert(arp.gate_off_us == boundary);
    arp_set_bpm(&arp, 240);
    arp_set_rate(&arp, ARP_RATE_THIRTY_SECOND);
    arp_set_rhythm(&arp, RHYTHM_STRAIGHT);
    assert(arp.step_us == boundary && arp.gate_off_us == boundary);
    assert(arp_poll(&arp, &out, 8192, boundary).pitch_changed && out.pending);
    assert(arp.step_us == boundary + 31250);
    uint64_t missed = arp.step_us + 20000;
    assert(!arp_poll(&arp, &out, 8192, missed).gate_changed && !out.pending);
    assert(!arp_poll(&arp, &out, 8192, missed).pitch_changed);
    assert(arp.step_us == boundary + 62500 && !out.gate_high);
    assert_on(&out, arp_poll(&arp, &out, 8192, arp.step_us), 60, boundary + 62500);
}

static void test_gate_length_rhythm_cycles(void)
{
    for (unsigned mode = 0; mode < ARP_MODE_COUNT; ++mode) {
        for (unsigned rhythm = 0; rhythm < RHYTHM_COUNT; ++rhythm) {
            for (unsigned percent = 5; percent <= 100; percent += 95) {
                arp_t arp;
                note_output_t out;
                init(&arp, &out);
                arp_set_mode(&arp, (arp_mode_t)mode);
                arp_set_pattern(&arp, (arp_pattern_t)(rhythm % ARP_PATTERN_COUNT));
                arp_set_rate(&arp, (arp_rate_t)(rhythm % ARP_RATE_COUNT));
                arp_set_octaves(&arp, 1u + rhythm % ARP_MAX_OCTAVES);
                arp_set_rhythm(&arp, (rhythm_id_t)rhythm);
                arp_set_gate_length(&arp, percent);
                const rhythm_preset_t *preset = rhythm_preset(arp.rhythm);
                note_output_action_t action = arp_note_on(&arp, &out, 60, 0);
                assert(action.pitch_changed == (rhythm_step(preset, 0) == RHYTHM_NOTE));
                for (unsigned position = 1; position <= 2u * preset->length; ++position) {
                    uint64_t grid = arp.step_us;
                    if (out.pending) {
                        assert(out.deadline_us < grid);
                        assert(arp_poll(&arp, &out, 8192, out.deadline_us).gate_high);
                    }
                    if (!arp.slide_link && arp.gate_off_us && arp.gate_off_us < grid)
                        assert_off(arp_poll(&arp, &out, 8192, arp.gate_off_us));
                    rhythm_step_t step = rhythm_step(preset, position);
                    action = arp_poll(&arp, &out, 8192, grid);
                    if (arp.step_us == grid) {
                        assert_off(action);
                        action = arp_poll(&arp, &out, 8192, grid);
                    }
                    assert(arp.step_us > grid && action.pitch_changed == (step == RHYTHM_NOTE));
                    if (step == RHYTHM_REST) assert(!out.gate_high && !out.pending);
                    if (action.slide) assert(out.gate_high && !out.pending && !action.gate_changed);
                }
            }
        }
    }
}

static void test_hold_replace_and_release_order(void)
{
    arp_t arp;
    note_output_t out;
    init(&arp, &out);
    assert(!arp.hold);
    arp_set_pattern(&arp, ARP_PATTERN_AS_PLAYED);
    assert(!arp_set_hold(&arp, &out, true, 8192).gate_changed);
    assert(arp.hold && !arp.running && !arp_due(&arp, &out, 1000));
    assert(arp_storage_stopped(&arp, &out));
    assert_on(&out, arp_note_on(&arp, &out, 64, 0), 64, 0);
    (void)arp_note_on(&arp, &out, 60, 10);
    (void)arp_note_on(&arp, &out, 67, 11);
    (void)arp_note_on(&arp, &out, 64, 12);
    assert(!arp_note_off(&arp, &out, 64, 8192).gate_changed);
    assert(!arp_note_off(&arp, &out, 67, 8192).gate_changed);
    assert(!arp_note_off(&arp, &out, 60, 8192).gate_changed);
    assert(!note_manager_has_active_notes() && arp.held_count == 3);
    assert(next_step(&arp, &out) == 60);
    assert(next_step(&arp, &out) == 67);
    assert(next_step(&arp, &out) == 64);

    uint64_t grid = arp.step_us;
    uint64_t end = arp.gate_off_us;
    assert(!arp_note_on(&arp, &out, 72, end - 2).gate_changed);
    assert(!arp_note_off(&arp, &out, 60, 8192).gate_changed);
    assert(arp.held_count == 1 && arp.step_us == grid && arp.gate_off_us == end);
    assert(next_step(&arp, &out) == 72);
    (void)arp_note_on(&arp, &out, 76, grid + 1);
    assert(!arp_set_hold(&arp, &out, false, 8192).gate_changed);
    assert(arp.running && !arp.held_count && note_manager_active_count() == 2);
    assert(next_step(&arp, &out) == 76);
    assert(!arp_note_off(&arp, &out, 76, 8192).gate_changed);
    assert(next_step(&arp, &out) == 72);
    assert_off(arp_note_off(&arp, &out, 72, 8192));
    assert(!arp.running && arp_storage_stopped(&arp, &out));
}

static void test_hold_generated_modes_and_live_changes(void)
{
    arp_t arp;
    note_output_t out;
    init(&arp, &out);
    arp_set_mode(&arp, ARP_MODE_CHORD);
    assert_on(&out, arp_note_on(&arp, &out, 60, 0), 60, 0);
    uint64_t grid = arp.step_us;
    uint64_t end = arp.gate_off_us;
    assert(!arp_set_hold(&arp, &out, true, 8192).gate_changed);
    assert(grid == arp.step_us && end == arp.gate_off_us);
    (void)arp_note_off(&arp, &out, 60, 8192);
    arp_set_chord(&arp, ARP_CHORD_MINOR);
    arp_set_octaves(&arp, 2);
    assert(next_step(&arp, &out) == 60);
    assert(next_step(&arp, &out) == 63);
    assert(next_step(&arp, &out) == 67);
    assert(next_step(&arp, &out) == 72);
    grid = arp.step_us;
    end = arp.gate_off_us;
    arp_set_bpm(&arp, 240);
    arp_set_rate(&arp, ARP_RATE_THIRTY_SECOND);
    arp_set_mode(&arp, ARP_MODE_DIATONIC);
    assert(arp.step_us == grid && arp.gate_off_us == end);
    assert(next_step(&arp, &out) == 60);
    assert(arp.step_us == grid + 31250);
    assert(next_step(&arp, &out) == 64);
    grid = arp.step_us;
    (void)arp_note_on(&arp, &out, 61, grid - 2);
    (void)arp_note_off(&arp, &out, 61, 8192);
    assert_off(arp_poll(&arp, &out, 8192, arp.gate_off_us));
    assert(!arp.running && arp.hold && arp.held_count == 1);
    arp_set_diatonic(&arp, (arp_diatonic_t){.outside = ARP_OOS_UP});
    assert_on(&out, arp_poll(&arp, &out, 8192, grid), 62, grid);
    assert_off(arp_set_hold(&arp, &out, false, 8192));
    assert(!arp.running && !arp.held_count && !arp_due(&arp, &out, grid + 1000000));
    assert(!arp_set_hold(&arp, &out, true, 8192).gate_changed && !arp.running);
    assert(!arp_due(&arp, &out, grid + 2000000));
    assert(!arp_set_enabled(&arp, &out, false, 8192).gate_changed && !arp.hold);
}

static void test_hold_slide_retrigger_and_rest(void)
{
    arp_t arp;
    note_output_t out;
    init(&arp, &out);
    arp_set_mode(&arp, ARP_MODE_CHORD);
    arp_set_rhythm(&arp, RHYTHM_ACCENT_5);
    arp_set_gate_length(&arp, 100);
    (void)arp_set_hold(&arp, &out, true, 8192);
    assert_on(&out, arp_note_on(&arp, &out, 60, 0), 60, 0);
    (void)arp_note_off(&arp, &out, 60, 8192);
    note_output_action_t slide = arp_poll(&arp, &out, 8192, 250000);
    assert(slide.note == 64 && arp.accent);
    const uint32_t cubic_ms = glide_time_control_map(2047.5f, GLIDE_POT_MAPPING_CUBIC);
    (void)apply_slide(&out, slide, GLIDE_OFF, cubic_ms, 8192, 250000);
    assert(out.glide.moving && out.glide.duration_us == 625000);
    (void)arp_poll(&arp, &out, 8192, 500000);
    assert(out.pending && !arp.accent);
    (void)arp_poll(&arp, &out, 8192, 500100);
    assert_off(arp_poll(&arp, &out, 8192, 750000));
    (void)arp_poll(&arp, &out, 8192, 750000);
    assert(!arp_storage_stopped(&arp, &out) && !out.gate_high && !note_manager_has_active_notes());
    assert_on(&out, arp_poll(&arp, &out, 8192, 1000000), 60, 1000000);
    assert_off(arp_set_enabled(&arp, &out, false, 8192));
    assert(!arp.hold && !arp.held_count && !arp_due(&arp, &out, 2000000));
}

static void test_hold_off_cancels_old_pitch_reservation(void)
{
    arp_t arp;
    note_output_t out;
    init(&arp, &out);
    arp_set_mode(&arp, ARP_MODE_CHORD);
    arp_set_gate_length(&arp, 100);
    (void)arp_set_hold(&arp, &out, true, 8192);
    assert_on(&out, arp_note_on(&arp, &out, 60, 0), 60, 0);
    (void)arp_note_on(&arp, &out, 67, 100);
    (void)arp_note_off(&arp, &out, 67, 8192);
    note_output_action_t retrigger = arp_poll(&arp, &out, 8192, 250000);
    assert(retrigger.pitch_changed && retrigger.note == 67 && out.pending);
    /* 最新の保持音と物理押鍵が一致しても、再上昇予約は一つ前の組を参照し得る。 */
    (void)arp_note_on(&arp, &out, 62, 250010);
    assert(!arp_set_hold(&arp, &out, false, 8192).gate_changed);
    assert(!out.pending && !out.gate_high && arp.step_us == 500000);
    assert(!arp_due(&arp, &out, 250100));
    assert_on(&out, arp_poll(&arp, &out, 8192, 500000), 62, 500000);
}

static void init_external(arp_t *arp, note_output_t *out)
{
    init(arp, out);
    assert(arp->clock_source == ARP_CLOCK_INTERNAL);
    assert(!arp_receive_clock(arp, out, 8192, 1).gate_changed && !arp->external.seen_clock);
    (void)arp_set_clock_source(arp, out, ARP_CLOCK_EXTERNAL, 8192);
}

static note_output_action_t tick(arp_t *arp, note_output_t *out, uint64_t now)
{
    assert(!arp_receive_clock(arp, out, 8192, now).gate_changed);
    return arp_poll(arp, out, 8192, now);
}

static void test_external_rates_and_source_order(void)
{
    static const uint8_t divisions[] = {24, 12, 8, 6, 4, 3};
    for (unsigned rate = 0; rate < ARP_RATE_COUNT; ++rate) {
        arp_t arp;
        note_output_t out;
        init_external(&arp, &out);
        arp_set_rate(&arp, (arp_rate_t)rate);
        assert(!arp_note_on(&arp, &out, 60, 0).gate_changed);
        assert(!tick(&arp, &out, 1000).pitch_changed && !arp.running);
        (void)arp_start_external(&arp, &out, 8192, 2000);
        assert_on(&out, tick(&arp, &out, 21000), 60, 21000);
        arp_set_rate(&arp, ARP_RATE_THIRTY_SECOND);
        uint64_t boundary = 21000;
        for (unsigned n = 1; n < divisions[rate]; ++n) {
            boundary += 20000;
            assert(!tick(&arp, &out, boundary).pitch_changed);
        }
        boundary += 20000;
        assert(tick(&arp, &out, boundary).pitch_changed);
        assert(arp.external.clocks_until_step == 3);
        assert(!arp_poll(&arp, &out, 8192, boundary + 80000).pitch_changed);
    }

    arp_t arp;
    note_output_t out;
    init_external(&arp, &out);
    arp_set_rate(&arp, ARP_RATE_THIRTY_SECOND);
    arp_set_pattern(&arp, ARP_PATTERN_UP);
    (void)arp_start_external(&arp, &out, 8192, 0);
    assert(!tick(&arp, &out, 1000).pitch_changed);
    (void)arp_note_on(&arp, &out, 60, 2000);
    (void)arp_receive_clock(&arp, &out, 8192, 21000);
    (void)arp_receive_clock(&arp, &out, 8192, 41000);
    (void)arp_receive_clock(&arp, &out, 8192, 61000);
    (void)arp_note_on(&arp, &out, 67, 61001);
    assert_on(&out, arp_poll(&arp, &out, 8192, 61001), 60, 61001);
    for (uint64_t now = 81000; now <= 181000; now += 20000)
        (void)arp_receive_clock(&arp, &out, 8192, now);
    assert(arp.external.skipped_boundary && arp.external.candidate_valid);
    (void)arp_stop_external(&arp, &out, 8192);
    assert(!arp_poll(&arp, &out, 8192, 181001).pitch_changed && !out.gate_high);
}

static void test_external_estimate_and_output(void)
{
    arp_t arp;
    note_output_t out;
    init_external(&arp, &out);
    unsigned bpm;
    assert(!arp_external_bpm(&arp, &bpm));
    arp_set_rate(&arp, ARP_RATE_THIRTY_SECOND);
    arp_set_gate_length(&arp, 5);
    (void)arp_note_on(&arp, &out, 60, 0);
    (void)arp_start_external(&arp, &out, 8192, 0);
    assert_on(&out, tick(&arp, &out, 1000), 60, 1000);
    assert(arp.gate_off_us == 4124);
    assert_off(arp_poll(&arp, &out, 8192, 4124));
    (void)tick(&arp, &out, 21000);
    (void)tick(&arp, &out, 21001);
    assert(arp_external_bpm(&arp, &bpm) && bpm == 125);
    arp_set_gate_length(&arp, 100);
    assert_on(&out, tick(&arp, &out, 61000), 60, 61000);
    (void)tick(&arp, &out, 71000);
    (void)tick(&arp, &out, 81000);
    assert(arp_external_bpm(&arp, &bpm) && bpm > 125);
    note_output_action_t low = tick(&arp, &out, 91000);
    assert(low.pitch_changed && low.gate_changed && !low.gate_high && out.pending);
    assert(arp_poll(&arp, &out, 8192, 91100).gate_high);
    assert_off(arp_poll(&arp, &out, 8192, arp.gate_off_us));
    assert(arp.external.ticks == 7);
    assert(!arp_poll(&arp, &out, 8192, 341000).gate_high && arp.external.transport == ARP_EXT_LOST);
    assert(!tick(&arp, &out, 350000).pitch_changed);
}

static void test_external_rhythm_and_gate(void)
{
    for (unsigned percent = 5; percent <= 100; percent += 5) {
        arp_t arp;
        note_output_t out;
        init_external(&arp, &out);
        arp_set_rate(&arp, ARP_RATE_THIRTY_SECOND);
        arp_set_rhythm(&arp, RHYTHM_ACID_2);
        arp_set_gate_length(&arp, percent);
        (void)tick(&arp, &out, 0);
        (void)tick(&arp, &out, 20000);
        (void)arp_note_on(&arp, &out, 60, 20001);
        (void)arp_start_external(&arp, &out, 8192, 20001);
        assert_on(&out, tick(&arp, &out, 40000), 60, 40000);
        uint64_t end = percent == 100 ? 180000u : 40000u + 120000u * percent / 100u;
        assert(arp.gate_off_us == end);
        for (uint64_t now = 60000; now <= 140000; now += 20000)
            assert(!tick(&arp, &out, now).pitch_changed);
        if (out.gate_high && end < 160000) assert_off(arp_poll(&arp, &out, 8192, end));
        assert(tick(&arp, &out, 160000).pitch_changed);
    }

    arp_t arp;
    note_output_t out;
    init_external(&arp, &out);
    arp_set_rate(&arp, ARP_RATE_THIRTY_SECOND);
    arp_set_rhythm(&arp, RHYTHM_ACCENT_5);
    arp_set_gate_length(&arp, 100);
    (void)arp_note_on(&arp, &out, 60, 0);
    (void)arp_start_external(&arp, &out, 8192, 0);
    assert_on(&out, tick(&arp, &out, 0), 60, 0);
    assert(arp.accent && arp.slide_link);
    (void)tick(&arp, &out, 20000);
    (void)tick(&arp, &out, 40000);
    note_output_action_t slide = tick(&arp, &out, 60000);
    assert(slide.slide && slide.pitch_changed && !slide.gate_changed && !out.pending);
    (void)tick(&arp, &out, 80000);
    (void)tick(&arp, &out, 100000);
    assert(tick(&arp, &out, 120000).pitch_changed && out.pending);
    assert(arp_poll(&arp, &out, 8192, 120100).gate_high);
    (void)tick(&arp, &out, 140000);
    (void)tick(&arp, &out, 160000);
    assert_off(tick(&arp, &out, 180000));
    assert(!arp.accent && !arp_storage_stopped(&arp, &out));
    assert(!arp_poll(&arp, &out, 8192, 430000).gate_high && arp.external.transport == ARP_EXT_LOST);
    assert(!out.pending && !arp.slide_link && !out.glide.moving);
}

static void test_external_hold_and_clock_switch(void)
{
    arp_t arp;
    note_output_t out;
    init_external(&arp, &out);
    arp_set_rate(&arp, ARP_RATE_THIRTY_SECOND);
    (void)arp_set_hold(&arp, &out, true, 8192);
    (void)arp_note_on(&arp, &out, 64, 0);
    (void)arp_note_off(&arp, &out, 64, 8192);
    (void)arp_start_external(&arp, &out, 8192, 0);
    assert_on(&out, tick(&arp, &out, 20000), 64, 20000);
    assert(!arp_storage_stopped(&arp, &out) && !note_manager_has_active_notes());
    assert_off(arp_set_clock_source(&arp, &out, ARP_CLOCK_INTERNAL, 8192));
    assert(!arp.hold && !arp.held_count && arp.external.transport == ARP_EXT_WAIT_CLOCK && !out.pending);
    assert(!arp_poll(&arp, &out, 8192, 1000000).pitch_changed);
}

static void test_external_transport_resume(void)
{
    arp_t arp;
    note_output_t out;
    init_external(&arp, &out);
    arp_set_rate(&arp, ARP_RATE_THIRTY_SECOND);
    arp_set_mode(&arp, ARP_MODE_CHORD);
    arp_set_rhythm(&arp, RHYTHM_ACID_2);
    arp_set_gate_length(&arp, 100);
    (void)arp_note_on(&arp, &out, 60, 0);
    arp_continue_external(&arp, 0);
    assert(!tick(&arp, &out, 0).pitch_changed);
    assert(arp_external_status(&arp) == ARP_EXT_WAIT_START);
    (void)arp_start_external(&arp, &out, 8192, 10000);
    assert(arp_external_status(&arp) == ARP_EXT_WAIT_CLOCK);
    assert_on(&out, tick(&arp, &out, 20000), 60, 20000);
    assert(!tick(&arp, &out, 40000).pitch_changed);
    assert(arp.external.clocks_until_step == 2 && arp.rhythm_position == 1);
    assert_off(arp_stop_external(&arp, &out, 8192));
    assert(arp_external_status(&arp) == ARP_EXT_STOPPED);
    assert(note_manager_active_count() == 1 && !out.pending && !out.glide.moving);
    assert(!tick(&arp, &out, 60000).pitch_changed && arp.external.clocks_until_step == 2);
    assert(!tick(&arp, &out, 80000).pitch_changed && arp.rhythm_position == 1);
    arp_continue_external(&arp, 90000);
    assert(!tick(&arp, &out, 100000).pitch_changed && arp.external.clocks_until_step == 1);
    assert(!tick(&arp, &out, 120000).pitch_changed && !out.gate_high && arp.rhythm_position == 2);
    (void)tick(&arp, &out, 140000);
    (void)tick(&arp, &out, 160000);
    assert_on(&out, tick(&arp, &out, 180000), 64, 180000);
    assert_off(arp_start_external(&arp, &out, 8192, 190000));
    assert(arp.external.ticks == 0 && arp.rhythm_position == 0);
    assert_on(&out, tick(&arp, &out, 200000), 60, 200000);
}

static void test_external_transport_hold_and_loss(void)
{
    arp_t arp;
    note_output_t out;
    init_external(&arp, &out);
    arp_set_rate(&arp, ARP_RATE_THIRTY_SECOND);
    arp_set_gate_length(&arp, 100);
    arp_set_hold(&arp, &out, true, 8192);
    (void)arp_note_on(&arp, &out, 60, 0);
    (void)arp_note_off(&arp, &out, 60, 8192);
    (void)arp_start_external(&arp, &out, 8192, 0);
    assert_on(&out, tick(&arp, &out, 20000), 60, 20000);
    (void)tick(&arp, &out, 40000);
    (void)tick(&arp, &out, 60000);
    assert(tick(&arp, &out, 80000).pitch_changed && out.pending);
    (void)arp_stop_external(&arp, &out, 8192);
    assert(!out.pending && !arp_poll(&arp, &out, 8192, 80100).gate_high);
    assert(arp.hold && arp.held_count == 1 && !arp_storage_stopped(&arp, &out));
    (void)arp_note_on(&arp, &out, 67, 90000);
    (void)arp_note_off(&arp, &out, 67, 8192);
    assert(arp.held_count == 1 && arp.held_notes[0] == 67);
    assert(!tick(&arp, &out, 100000).pitch_changed);
    arp_continue_external(&arp, 110000);
    (void)tick(&arp, &out, 120000);
    (void)tick(&arp, &out, 140000);
    assert_on(&out, tick(&arp, &out, 160000), 67, 160000);
    assert_off(arp_poll(&arp, &out, 8192, 410000));
    assert(arp_external_status(&arp) == ARP_EXT_LOST && arp.hold && arp.held_count == 1);
    assert(!tick(&arp, &out, 430000).pitch_changed && arp_external_status(&arp) == ARP_EXT_LOST);
    (void)arp_set_hold(&arp, &out, false, 8192);
    assert(!arp.held_count && !arp_storage_stopped(&arp, &out));
    (void)arp_note_on(&arp, &out, 72, 440000);
    arp_continue_external(&arp, 450000);
    (void)tick(&arp, &out, 460000);
    (void)tick(&arp, &out, 480000);
    assert_on(&out, tick(&arp, &out, 500000), 72, 500000);
    assert_off(arp_set_enabled(&arp, &out, false, 8192));
    assert(arp_storage_stopped(&arp, &out) && arp_external_status(&arp) == ARP_EXT_WAIT_CLOCK);
}

static void test_external_transport_repress(void)
{
    arp_t arp;
    note_output_t out;
    init_external(&arp, &out);
    arp_set_rate(&arp, ARP_RATE_THIRTY_SECOND);
    (void)arp_start_external(&arp, &out, 8192, 0);
    assert(!tick(&arp, &out, 10000).pitch_changed);
    assert(!arp_note_on(&arp, &out, 60, 10001).pitch_changed);
    assert(!tick(&arp, &out, 30000).pitch_changed);
    assert(!tick(&arp, &out, 50000).pitch_changed);
    assert_on(&out, tick(&arp, &out, 70000), 60, 70000);
    assert_off(arp_note_off(&arp, &out, 60, 8192));
    assert(arp.external.clocks_until_step == 3 && arp.rhythm_position == 0);
    assert(!arp_note_on(&arp, &out, 62, 70001).pitch_changed);
    assert(!tick(&arp, &out, 90000).pitch_changed);
    assert(!tick(&arp, &out, 110000).pitch_changed);
    assert_on(&out, tick(&arp, &out, 130000), 62, 130000);
}

static void test_merge_hold_and_arp(void)
{
    arp_t arp;
    note_output_t out;
    for (unsigned mode = ARP_MODE_NORMAL; mode < ARP_MODE_COUNT; ++mode) {
        init(&arp, &out);
        arp_set_mode(&arp, (arp_mode_t)mode);
        arp_set_bpm(&arp, 120);
        assert_on(&out, arp_note_on_from(MIDI_INPUT_USB, &arp, &out, 60, 0), 60, 0);
        assert(arp.voice_origin == MIDI_INPUT_USB && arp.voice_note == 60);
        (void)arp_set_hold(&arp, &out, true, 8192);
        (void)arp_note_on_from(MIDI_INPUT_TRS, &arp, &out, 64, 1000);
        (void)arp_note_off_from(MIDI_INPUT_USB, &arp, &out, 60, 8192);
        (void)arp_note_off_from(MIDI_INPUT_TRS, &arp, &out, 64, 8192);
        assert(arp.held_count == 2 && !arp_storage_stopped(&arp, &out));
        out.pending = true;
        arp.slide_link = true;
        arp.accent = true;
        assert_off(arp_release_source(&arp, &out, MIDI_INPUT_USB, 8192));
        assert(arp.hold && arp.held_count == 1 && arp.held_notes[0] == 64);
        assert(!out.pending && !arp.slide_link && !arp.accent);
        note_output_action_t next = arp_poll(&arp, &out, 8192, 250000);
        assert(next.pitch_changed && arp.voice_origin == MIDI_INPUT_TRS && arp.voice_note == 64);
        arp_cancel(&arp);
        (void)note_playback_clear(&out, 8192);
        assert(!arp.hold && !arp.held_presses.count && arp_storage_stopped(&arp, &out));
    }

    init(&arp, &out);
    (void)arp_note_on_from(MIDI_INPUT_USB, &arp, &out, 60, 0);
    (void)arp_note_on_from(MIDI_INPUT_TRS, &arp, &out, 60, 1);
    (void)arp_set_hold(&arp, &out, true, 8192);
    assert(arp.held_count == 1 && arp.held_presses.count == 2);
    assert(!arp_release_source(&arp, &out, MIDI_INPUT_USB, 8192).gate_changed);
    assert(arp.voice_origin == MIDI_INPUT_TRS && arp.held_count == 1 && out.gate_high);
}

static void test_merge_release_and_controls(void)
{
    note_output_t out;
    note_playback_init(&out, &config);
    (void)note_playback_on_from(MIDI_INPUT_TRS, &out, 60, NOTE_OUTPUT_RETRIGGER, 1000, 0);
    (void)note_playback_on_from(MIDI_INPUT_USB, &out, 64, NOTE_OUTPUT_RETRIGGER, 1000, 100);
    assert(out.pending && !note_playback_is_stopped(&out));
    note_output_action_t fallback = note_playback_release_source(&out, MIDI_INPUT_USB, 8192);
    assert(!out.pending && fallback.note == 60 && fallback.gate_high && fallback.pitch_changed);
    assert(!note_output_poll(&out, 1100).gate_changed);

    midi_control_t midi;
    midi_control_init(&midi);
    midi_event_t event = {MIDI_EVENT_PITCH_BEND, 0, 0, 0, 12000};
    assert(midi_control_receive_from(&midi, MIDI_INPUT_USB, &event));
    assert(midi.port_bend[MIDI_INPUT_USB] == 12000 && midi.port_bend[MIDI_INPUT_TRS] == 8192);
    assert(midi.bend == 8192);
    for (unsigned source = ASSIGN_CC1; source <= ASSIGN_VELOCITY; ++source) {
        midi.settings.assign_source = source;
        midi.settings.assign_cc = 74;
        event = (midi_event_t){source == ASSIGN_VELOCITY ? MIDI_EVENT_NOTE_ON : MIDI_EVENT_CONTROL_CHANGE,
            0, source == ASSIGN_CC1 ? 1 : source == ASSIGN_CC ? 74 : 60, 40, 0};
        assert(midi_control_receive_from(&midi, MIDI_INPUT_TRS, &event));
        event.data2 = 90;
        assert(midi_control_receive_from(&midi, MIDI_INPUT_USB, &event));
        assert(midi.assign_value == 90);
        midi_control_release_source(&midi, MIDI_INPUT_USB);
        assert(midi.assign_value == 40 && midi.port_bend[MIDI_INPUT_USB] == 8192);
        midi_control_release_source(&midi, MIDI_INPUT_TRS);
        assert(midi.assign_value == 0);
    }
    (void)midi_control_panic(&midi, &out);
    assert(note_playback_is_stopped(&out));
}

static void test_merge_clock_master(void)
{
    arp_t arp;
    note_output_t out;
    init(&arp, &out);
    (void)arp_set_clock_source(&arp, &out, ARP_CLOCK_EXTERNAL, 8192);
    (void)arp_note_on_from(MIDI_INPUT_TRS, &arp, &out, 60, 0);
    assert(!arp_route_realtime(&arp, MIDI_INPUT_TRS, MIDI_EVENT_CLOCK, 1000));
    assert(!arp_route_realtime(&arp, MIDI_INPUT_USB, MIDI_EVENT_CONTINUE, 1000));
    assert(arp_route_realtime(&arp, MIDI_INPUT_USB, MIDI_EVENT_START, 2000));
    (void)arp_start_external(&arp, &out, 8192, 2000);

    assert(!arp_route_realtime(&arp, MIDI_INPUT_TRS, MIDI_EVENT_START, 2001));
    assert(!arp_route_realtime(&arp, MIDI_INPUT_TRS, MIDI_EVENT_STOP, 2001));
    assert(!arp_route_realtime(&arp, MIDI_INPUT_TRS, MIDI_EVENT_CONTINUE, 2001));
    for (unsigned tick = 0; tick < 6; ++tick) {
        uint64_t time = 3000u + tick * 20000u;
        assert(!arp_route_realtime(&arp, MIDI_INPUT_TRS, MIDI_EVENT_CLOCK, time));
        assert(!arp_route_realtime(&arp, MIDI_INPUT_TRS, MIDI_EVENT_CLOCK, time + 9000u));
        assert(arp_route_realtime(&arp, MIDI_INPUT_USB, MIDI_EVENT_CLOCK, time));
        (void)arp_receive_clock(&arp, &out, 8192, time);
        note_output_action_t step = arp_poll(&arp, &out, 8192, time);
        if (tick == 0) {
            assert(step.pitch_changed && step.note == 60 && arp.voice_origin == MIDI_INPUT_TRS);
        }
    }
    assert(arp.external.ticks == 6 && arp.external.interval_us == 20000u);
    assert(arp_route_realtime(&arp, MIDI_INPUT_USB, MIDI_EVENT_STOP, 104000));
    (void)arp_stop_external(&arp, &out, 8192);
    assert(!arp_route_realtime(&arp, MIDI_INPUT_TRS, MIDI_EVENT_CONTINUE, 105000));
    assert(arp_route_realtime(&arp, MIDI_INPUT_USB, MIDI_EVENT_CONTINUE, 105000));
    arp_continue_external(&arp, 105000);
    (void)arp_stop_external(&arp, &out, 8192);
    assert(arp_route_realtime(&arp, MIDI_INPUT_TRS, MIDI_EVENT_START, 106000));
    (void)arp_start_external(&arp, &out, 8192, 106000);
    assert(arp.external.master == MIDI_INPUT_TRS && arp.external.ticks == 0 && !arp.external.interval_us);
    (void)arp_poll(&arp, &out, 8192, 500000);
    assert(!arp.external.master_valid && arp_external_status(&arp) == ARP_EXT_LOST);
    assert(!arp_route_realtime(&arp, MIDI_INPUT_USB, MIDI_EVENT_CLOCK, 501000));
    assert(!arp_route_realtime(&arp, MIDI_INPUT_TRS, MIDI_EVENT_CONTINUE, 501000));
    assert(arp_route_realtime(&arp, MIDI_INPUT_USB, MIDI_EVENT_START, 502000));
    (void)arp_start_external(&arp, &out, 8192, 502000);
    (void)arp_external_port_lost(&arp, &out, MIDI_INPUT_USB, 8192);
    assert(!arp.external.master_valid && !out.gate_high && !out.pending);
    assert(note_manager_active_count() == 1 && note_manager_active_notes()[0] == 60);
    assert(arp_route_realtime(&arp, MIDI_INPUT_TRS, MIDI_EVENT_START, 503000));
    arp_cancel(&arp);
    assert(!arp.external.master_valid && !arp.external.master_lost);
}

int main(void)
{
    test_external_transport_resume();
    test_external_transport_hold_and_loss();
    test_external_transport_repress();
    test_external_rates_and_source_order();
    test_external_estimate_and_output();
    test_external_rhythm_and_gate();
    test_external_hold_and_clock_switch();
    test_hold_replace_and_release_order();
    test_hold_generated_modes_and_live_changes();
    test_hold_slide_retrigger_and_rest();
    test_hold_off_cancels_old_pitch_reservation();
    test_gate_length_and_tie();
    test_gate_length_fast_live_edit_and_stop();
    test_gate_length_slide_and_expired_retrigger();
    test_full_gate_fractional_clock_and_live_changes();
    test_gate_length_rhythm_cycles();
    test_accent_lifetime();
    test_slide_modes_and_patterns();
    test_slide_chain_and_rhythm_change();
    test_slide_cycle_fallback_and_stop();
    test_octaves_modes_and_patterns();
    test_octave_bounds_and_load();
    test_octave_edit_preserves_clock_and_glide();
    test_arp_glide_modes();
    test_arp_glide_rest_bend_and_retarget();
    test_arp_glide_tie_repeat_and_zero();
    test_rhythm_presets();
    test_rhythm_and_pitch_cycles();
    test_rhythm_start_tie_and_stop();
    test_rhythm_change_and_overlap();
    test_rhythm_cut_or_cancel_overlap();
    test_rhythm_late_and_source_change();
    test_diatonic_recovery_before_gate_fall();
    test_diatonic_tones();
    test_diatonic_patterns();
    test_diatonic_held_and_limits();
    test_diatonic_live_edits();
    test_chord_definitions_and_patterns();
    test_chord_boundaries_and_live_changes();
    test_merge_hold_and_arp();
    test_merge_clock_master();
    test_merge_release_and_controls();
    test_clock();
    test_rate_periods();
    test_rate_change_preserves_sequence_and_deadlines();
    test_fractional_grid_after_delay();
    test_shortest_rate_at_capacity();
    test_pattern_sequences();
    test_pattern_small_and_maximum();
    test_pattern_changes_and_releases();
    test_up_and_mode();
    test_tempo_and_late_poll();
    test_external_stops();
    test_aux_and_pitch_contract();
    return 0;
}
